#include "web.h"
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <errno.h>
#include <utime.h>
#include <mutex>
#include "esp_http_server.h"
#include "esp_ota_ops.h"
#include "ff.h"
#include "files.h"
#include "store.h"
#include "catalog.h"
#include "update.h"
#include "zipedit.h"
#include "github.h"
#include "updates.h"
#include "sha256.h"
#include "binfile.h"
#include "esp_heap_caps.h"
#include "logger.h"
#include "sdcard.h"
#include "esp_wifi.h"
#include "esp_timer.h"

// page.html, compressed when built (main/CMakeLists.txt)
extern const char PAGE_START[] asm("_binary_page_html_gz_start");
extern const char PAGE_END[] asm("_binary_page_html_gz_end");

static httpd_handle_t server = nullptr;
static Lang language = LANG_EN;
static std::string boardName;

void webSetBoard(std::string const & name) { boardName = name; }

static std::string updateRepo;
void webSetUpdateRepo(std::string const & repo) { updateRepo = repo; }
static std::mutex activityLock;
static Activity activity;
static std::recursive_mutex card;
static const int CHUNK = 4096;
// a piece of a transfer, reserved only while a request needs it: the memory is for TLS otherwise
struct Piece {
  char * data = (char *) malloc(CHUNK);
  ~Piece() { free(data); }
};

void cardLock()   { card.lock(); }
void cardUnlock() { card.unlock(); }

static int cardKHz = 19000;
static int remounts = 0;

// The card can stop answering while WiFi sends (seen on a TTGO VGA32 during downloads): it is
// mounted again. Called with the card locked.
static bool remount(const char * why) {
  ++remounts;
  sdUnmount();
  vTaskDelay(pdMS_TO_TICKS(100));
  bool ok = sdMount(cardKHz);
  LOG("web: card mounted again (%s, %d times): %s", why, remounts, ok ? "ok" : "FAILED");
  return ok;
}

// checked before each request: a card that stopped answering is mounted again
static void cardCheck() {
  struct stat st;
  if (stat(LOADER_DIR, &st) != 0) remount("not answering");
}

static void event(NStr what, std::string const & name) {
  std::lock_guard<std::mutex> g(activityLock);
  activity.events.push_back({ what, name });
  if (activity.events.size() > 3) activity.events.erase(activity.events.begin());
  ++activity.serial;
}

static void working(NStr doing, std::string const & name, uint32_t done, uint32_t total) {
  std::lock_guard<std::mutex> g(activityLock);
  activity.doing = doing;
  activity.name = name;
  activity.done = done;
  activity.total = total;
  ++activity.serial;
}

Activity webActivity() {
  std::lock_guard<std::mutex> g(activityLock);
  return activity;
}

static std::string query(httpd_req_t * r, const char * key) {
  size_t n = httpd_req_get_url_query_len(r);
  if (!n) return "";
  std::string q(n + 1, 0), v(n + 1, 0);
  if (httpd_req_get_url_query_str(r, &q[0], n + 1) != ESP_OK) return "";
  if (httpd_query_key_value(q.c_str(), key, &v[0], n + 1) != ESP_OK) return "";
  return urlDecode(v.c_str());
}

static esp_err_t json(httpd_req_t * r, std::string const & body, const char * status = "200 OK") {
  httpd_resp_set_status(r, status);
  httpd_resp_set_type(r, "application/json");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  return httpd_resp_send(r, body.data(), body.size());
}

static esp_err_t error(httpd_req_t * r, const char * status, const char * code) {
  return json(r, std::string("{\"error\":\"") + code + "\"}", status);
}

static std::string baseName(std::string const & p) { return p.substr(p.rfind('/') + 1); }

static bool exists(std::string const & p) { struct stat st; return stat(p.c_str(), &st) == 0; }

static void space(uint64_t & freeBytes, uint64_t & total) {
  FATFS * fs;
  DWORD clusters;
  freeBytes = total = 0;
  if (f_getfree("0:", &clusters, &fs) != FR_OK) return;
  uint64_t cluster = (uint64_t) fs->csize * 512;
  freeBytes = clusters * cluster;
  total = (uint64_t)(fs->n_fatent - 2) * cluster;
}

static esp_err_t page(httpd_req_t * r) {
  httpd_resp_set_type(r, "text/html; charset=utf-8");
  httpd_resp_set_hdr(r, "Content-Encoding", "gzip");
  return httpd_resp_send(r, PAGE_START, PAGE_END - PAGE_START);
}

static esp_err_t info(httpd_req_t * r) {
  uint64_t freeBytes, total;
  cardLock();
  cardCheck();
  space(freeBytes, total);
  cardUnlock();
  static const char * const TITLE[] = { "ESPectrum", "CPCESP", "MSPX" };
  std::string s = "{\"version\":" + jsonString(esp_ota_get_app_description()->version) +
                  ",\"board\":" + jsonString(boardName) +
                  ",\"lang\":\"" + LANG_CODE[language] + "\",\"free\":" + decimal(freeBytes) +
                  ",\"total\":" + decimal(total) + ",\"emulators\":[";
  for (int i = 0; i < EMULATOR_KEY_COUNT; ++i)
    s += std::string(i ? "," : "") + "{\"key\":\"" + EMULATOR_KEYS[i] + "\",\"title\":\"" + TITLE[i] + "\"}";
  return json(r, s + "]}");
}

static esp_err_t list(httpd_req_t * r) {
  cardLock();
  cardCheck();
  std::vector<FileInfo> files = listFirmwares(query(r, "emu"));
  cardUnlock();
  std::string s = "[";
  for (size_t i = 0; i < files.size(); ++i) {
    s += std::string(i ? "," : "") + "{\"path\":" + jsonString(files[i].path) + ",\"size\":" +
         decimal(files[i].size) + ",\"time\":" + decimal(files[i].time);
    // the entries of a zip, as a subtree
    std::vector<ZipEntry> entries;
    std::string const & p = files[i].path;
    if (p.size() > 4 && strcasecmp(p.c_str() + p.size() - 4, ".zip") == 0) {
      cardLock();
      bool ok = zipEntries(FIRMWARES_DIR "/" + p, entries);
      cardUnlock();
      if (ok) {
        s += ",\"entries\":[";
        for (size_t k = 0; k < entries.size(); ++k)
          s += std::string(k ? "," : "") + "{\"name\":" + jsonString(entries[k].name) + ",\"size\":" +
               decimal(entries[k].size) + ",\"ok\":" + (zipSupported(entries[k]) ? "true" : "false") + "}";
        s += "]";
      }
    }
    s += "}";
  }
  return json(r, s + "]");
}

// Writes the body of the request to a file. ESP_OK when complete; otherwise the answer was sent or
// the connection is to be closed, and the file is removed.
// CRC32 of a file on the card, read back; mounted again if the card stops answering
static bool cardCrc(std::string const & path, uint32_t & crc) {
  Piece piece;
  char * buffer = piece.data;
  if (!buffer) return false;
  for (int attempt = 0; attempt < 3; ++attempt) {
    FILE * f = fopen(path.c_str(), "rb");
    crc = 0;
    size_t n;
    bool ok = f != nullptr;
    while (ok && (n = fread(buffer, 1, CHUNK, f)) > 0) crc = crc32Update(crc, buffer, n);
    if (f) { ok = ok && !ferror(f); fclose(f); }
    if (ok) return true;
    remount("read back");
  }
  return false;
}

static std::string hex(uint32_t v) { char t[9]; snprintf(t, sizeof(t), "%08x", (unsigned) v); return t; }

static esp_err_t receive(httpd_req_t * r, std::string const & part, std::string const & name, NStr doing = N_RECEIVING) {
  Piece piece;
  char * buffer = piece.data;
  if (!buffer) { error(r, "500 Internal Server Error", "memory"); return ESP_ERR_INVALID_STATE; }
  uint64_t freeBytes, total;
  space(freeBytes, total);
  if (r->content_len + 65536 > freeBytes) { error(r, "507 Insufficient Storage", "space"); return ESP_ERR_INVALID_STATE; }
  FILE * f = fopen(part.c_str(), "wb");
  if (!f) { error(r, "500 Internal Server Error", "write"); return ESP_ERR_INVALID_STATE; }
  LOG("web: receiving %s, %u bytes", name.c_str(), (unsigned) r->content_len);
  size_t left = r->content_len;
  uint32_t received = 0;  // CRC32 of what came over the network
  int timeouts = 0, writeRetries = 0;
  bool ok = true;
  working(doing, name, 0, r->content_len);
  while (left > 0) {
    int n = httpd_req_recv(r, buffer, std::min<size_t>(left, CHUNK));
    if (n == HTTPD_SOCK_ERR_TIMEOUT && ++timeouts < 5) continue;
    if (n <= 0) { ok = false; break; }
    if (fwrite(buffer, 1, n, f) != (size_t) n) {
      // the card stopped answering: mounted again, and the piece written again at its place
      long at = r->content_len - left;
      fclose(f);
      LOG("web: write error at %ld", at);
      if (++writeRetries > 3 || !remount("write error") || !(f = fopen(part.c_str(), "r+b")) ||
          fseek(f, at, SEEK_SET) != 0 || fwrite(buffer, 1, n, f) != (size_t) n) {
        if (f) fclose(f);
        f = nullptr;
        ok = false;
        break;
      }
    }
    received = crc32Update(received, buffer, n);
    timeouts = 0;
    left -= n;
    working(doing, name, r->content_len - left, r->content_len);
  }
  if (f) ok = fclose(f) == 0 && ok;
  working(N_COUNT, "", 0, 0);
  if (ok) {
    // the CRC32 the page computed, what arrived, and what the card holds now must be the same
    std::string want = query(r, "crc");
    uint32_t stored = 0;
    const char * bad = nullptr;
    if (!want.empty() && strtoul(want.c_str(), nullptr, 16) != received) bad = "crc_net";
    else if (!cardCrc(part, stored) || stored != received) bad = "crc_card";
    LOG("web: %s CRC32 page %s, received %s, on the card %s", name.c_str(), want.empty() ? "-" : want.c_str(),
        hex(received).c_str(), hex(stored).c_str());
    if (!bad) return ESP_OK;
    remove(part.c_str());
    event(N_REJECTED, name);
    json(r, std::string("{\"error\":\"") + bad + "\",\"received\":\"" + hex(received) + "\",\"card\":\"" +
            hex(stored) + "\"}", "422 Unprocessable Entity");
    return ESP_ERR_INVALID_STATE;
  }
  remove(part.c_str());
  event(N_REJECTED, name);
  LOG("web: %s not received", name.c_str());
  if (left > 0) return ESP_FAIL;  // closes the connection
  error(r, "500 Internal Server Error", "write");
  return ESP_ERR_INVALID_STATE;  // answered
}

static esp_err_t upload(httpd_req_t * r) {
  std::string rel = query(r, "path"), path = firmwarePath(rel, true), name = baseName(rel);
  if (path.empty()) return error(r, "400 Bad Request", "path");
  bool replace = query(r, "replace") == "1";
  long mtime = atol(query(r, "mtime").c_str());
  std::lock_guard<std::recursive_mutex> g(card);
  cardCheck();
  if (exists(path) && !replace) return error(r, "409 Conflict", "exists");
  std::string part = path + UPLOAD_SUFFIX;
  if (!makeParents(path)) return error(r, "500 Internal Server Error", "write");
  esp_err_t e = receive(r, part, name);
  if (e != ESP_OK) {
    removeEmptyParents(path);
    return e == ESP_FAIL ? ESP_FAIL : ESP_OK;
  }
  Content c = checkContent(part, name);
  if (c != CONTENT_OK) {
    remove(part.c_str());
    removeEmptyParents(path);
    event(N_REJECTED, name);
    LOG("web: %s rejected, content %d", rel.c_str(), (int) c);
    return error(r, "422 Unprocessable Entity", c == CONTENT_NO_BIN_IN_ZIP ? "zip" : "content");
  }
  // the loader notices replaced files by size and date: the date of the original file is kept
  if (mtime > 0) { struct utimbuf t = { mtime, mtime }; utime(part.c_str(), &t); }
  remove(path.c_str());
  if (rename(part.c_str(), path.c_str()) != 0) return error(r, "500 Internal Server Error", "write");
  event(N_RECEIVED, name);
  LOG("web: %s received", rel.c_str());
  return json(r, "{}");
}

static void restartSoon() {
  std::lock_guard<std::mutex> g(activityLock);
  activity.restart = true;
  ++activity.serial;
}

// loader-<v>.bin, checked whole before anything is replaced
// the answer to a loader image received (installSystem), and what follows
static esp_err_t systemAnswer(httpd_req_t * r, SystemResult res, AppInfo const & app) {
  switch (res) {
    case SYSTEM_REJECTED:
      event(N_REJECTED, app.project.empty() ? std::string("update") : app.project + " " + app.version);
      return error(r, "422 Unprocessable Entity", app.project.empty() ? "content" : "project");
    case SYSTEM_FAILED:
      event(N_LOADER_FAILED, app.version);
      return error(r, "500 Internal Server Error", "write");
    case SYSTEM_SAVED:
    default:
      // the menu installs it and comes back here: the page waits for the new version
      event(N_LOADER_UPDATED, app.version);
      json(r, std::string("{\"kind\":\"loader\",\"version\":") + jsonString(app.version) + "}");
      restartSoon();
      return ESP_OK;
  }
}

static esp_err_t updateApp(httpd_req_t * r) {
  std::lock_guard<std::recursive_mutex> g(card);
  cardCheck();
  std::string part = LOADER_DIR "/update" UPLOAD_SUFFIX;
  // what the page says it sends, only for the screen: the image itself is checked below
  std::string shown = query(r, "version").substr(0, 32);
  esp_err_t e = receive(r, part, shown.empty() ? std::string("update") : shown, shown.empty() ? N_RECEIVING : N_RECEIVING_LOADER);
  if (e != ESP_OK) return e == ESP_FAIL ? ESP_FAIL : ESP_OK;
  long mtime = atol(query(r, "mtime").c_str());
  if (mtime > 0) { struct utimbuf t = { mtime, mtime }; utime(part.c_str(), &t); }
  AppInfo app;
  working(N_UPDATING, shown, 0, 0);
  SystemResult res = installSystem(part, app);
  working(N_COUNT, "", 0, 0);
  return systemAnswer(r, res, app);
}

// deletes (newName empty) or renames an entry of a zip, through a new copy of the zip
static esp_err_t rewriteZip(httpd_req_t * r, std::string const & path, std::string const & entry,
                            std::string const & newName) {
  struct stat st;
  if (stat(path.c_str(), &st) != 0) return error(r, "404 Not Found", "missing");
  uint64_t freeBytes, total;
  space(freeBytes, total);
  if ((uint64_t) st.st_size + 65536 > freeBytes) return error(r, "507 Insufficient Storage", "space");
  std::string tmp = path + UPLOAD_SUFFIX, name = baseName(path);
  LOG("web: %s %s in %s%s%s", newName.empty() ? "deleting" : "renaming", entry.c_str(), path.c_str(),
      newName.empty() ? "" : " to ", newName.c_str());
  working(N_REWRITING, name, 0, 100);
  bool ok = zipRewrite(path, entry, newName, tmp, [&](int pc) { working(N_REWRITING, name, pc, 100); });
  working(N_COUNT, "", 0, 0);
  if (!ok) { remove(tmp.c_str()); return error(r, "422 Unprocessable Entity", "zipedit"); }
  std::vector<ZipEntry> left;
  bool empty = zipEntries(tmp, left) && left.empty();
  remove(path.c_str());
  if (empty) {  // nothing left in it
    remove(tmp.c_str());
    removeEmptyParents(path);
  } else if (rename(tmp.c_str(), path.c_str()) != 0) return error(r, "500 Internal Server Error", "write");
  event(newName.empty() ? N_DELETED : N_RENAMED, baseName(newName.empty() ? entry : newName));
  return json(r, "{}");
}

static esp_err_t erase(httpd_req_t * r) {
  std::string rel = query(r, "path"), path = firmwarePath(rel, false), entry = query(r, "entry");
  if (path.empty()) return error(r, "400 Bad Request", "path");
  std::lock_guard<std::recursive_mutex> g(card);
  cardCheck();
  if (!entry.empty()) return rewriteZip(r, path, entry, "");
  if (remove(path.c_str()) != 0) return error(r, "404 Not Found", "missing");
  removeEmptyParents(path);
  event(N_DELETED, baseName(rel));
  LOG("web: %s deleted", rel.c_str());
  return json(r, "{}");
}

static esp_err_t move(httpd_req_t * r) {
  std::string rel = query(r, "path"), path = firmwarePath(rel, false);
  std::string to = query(r, "to"), target = firmwarePath(to, false), entry = query(r, "entry");
  if (!entry.empty()) {  // to: the new name inside the zip
    if (path.empty() || !zipEntryName(to)) return error(r, "400 Bad Request", "path");
    std::lock_guard<std::recursive_mutex> g(card);
  cardCheck();
    return rewriteZip(r, path, entry, to);
  }
  if (path.empty() || target.empty()) return error(r, "400 Bad Request", "path");
  std::lock_guard<std::recursive_mutex> g(card);
  cardCheck();
  if (!exists(path)) return error(r, "404 Not Found", "missing");
  if (exists(target)) return error(r, "409 Conflict", "exists");
  if (!makeParents(target) || rename(path.c_str(), target.c_str()) != 0) {
    removeEmptyParents(target);
    return error(r, "500 Internal Server Error", "write");
  }
  removeEmptyParents(path);
  event(N_RENAMED, baseName(to));
  LOG("web: %s renamed to %s", rel.c_str(), to.c_str());
  return json(r, "{}");
}

// A file, or the data of an entry of a zip as it is stored: decompressing needs about 44 KB in one
// piece, more than this app has, so the page decompresses it (headers X-Zip-Method, X-Zip-Size,
// X-Zip-Crc) and checks its CRC32.
static esp_err_t download(httpd_req_t * r) {
  Piece piece;
  char * buffer = piece.data;
  if (!buffer) return error(r, "500 Internal Server Error", "memory");
  std::string rel = query(r, "path"), path = firmwarePath(rel, false), entry = query(r, "entry");
  if (path.empty()) return error(r, "400 Bad Request", "path");
  std::lock_guard<std::recursive_mutex> g(card);
  cardCheck();
  uint32_t start = 0, length = 0;
  char method[8], size[16], crc[16];
  if (!entry.empty()) {
    ZipData d;
    if (!zipData(path, entry, d)) return error(r, "404 Not Found", "missing");
    start = d.start;
    length = d.compressed;
    snprintf(method, sizeof(method), "%u", (unsigned) d.method);
    snprintf(size, sizeof(size), "%u", (unsigned) d.size);
    snprintf(crc, sizeof(crc), "%08x", (unsigned) d.crc);
    httpd_resp_set_hdr(r, "X-Zip-Method", method);
    httpd_resp_set_hdr(r, "X-Zip-Size", size);
    httpd_resp_set_hdr(r, "X-Zip-Crc", crc);
  } else {
    struct stat st;
    if (stat(path.c_str(), &st) != 0) return error(r, "404 Not Found", "missing");
    length = st.st_size;
  }
  FILE * f = fopen(path.c_str(), "rb");
  if (!f) return error(r, "404 Not Found", "missing");
  std::string name = baseName(entry.empty() ? rel : entry), disposition = "attachment; filename=\"";
  for (char c : name) disposition += c == '"' ? '_' : c;
  disposition += "\"";
  httpd_resp_set_type(r, "application/octet-stream");
  httpd_resp_set_hdr(r, "Content-Disposition", disposition.c_str());
  LOG("web: sending %s%s%s, %u bytes, %u bytes free", rel.c_str(), entry.empty() ? "" : " : ", entry.c_str(),
      (unsigned) length, (unsigned) esp_get_free_heap_size());
  esp_err_t e = ESP_OK;
  uint32_t sent = 0, shown = 0;
  int retries = 0;
  bool positioned = false;
  while (e == ESP_OK && sent < length) {
    uint32_t n = std::min<uint32_t>(CHUNK, length - sent);
    if (!positioned) positioned = fseek(f, start + sent, SEEK_SET) == 0;
    if (!positioned || fread(buffer, 1, n, f) != n) {
      // the card stopped answering: mounted again, and the file read again from where it was
      LOG("web: read error at %u", (unsigned) sent);
      fclose(f);
      f = nullptr;
      positioned = false;
      if (++retries > 3 || !remount("read error") || !(f = fopen(path.c_str(), "rb"))) { e = ESP_FAIL; break; }
      continue;
    }
    e = httpd_resp_send_chunk(r, buffer, n);
    if (e != ESP_OK) { LOG("web: send error 0x%x at %u, %u bytes free", (unsigned) e, (unsigned) sent, (unsigned) esp_get_free_heap_size()); break; }
    sent += n;
    if (sent - shown >= 65536 || sent == length) { working(N_SENDING, name, sent, length); shown = sent; }
  }
  if (f) fclose(f);
  working(N_COUNT, "", 0, 0);
  if (e != ESP_OK) return ESP_FAIL;
  LOG("web: %s sent, lowest free memory %u bytes", name.c_str(), (unsigned) heap_caps_get_minimum_free_size(MALLOC_CAP_8BIT));
  event(N_SENT, name);
  return httpd_resp_send_chunk(r, nullptr, 0);
}

static esp_err_t sendLog(httpd_req_t * r) {
  Piece piece;
  char * buffer = piece.data;
  if (!buffer) return error(r, "500 Internal Server Error", "memory");
  std::lock_guard<std::recursive_mutex> g(card);
  cardCheck();
  httpd_resp_set_type(r, "text/plain; charset=utf-8");
  httpd_resp_set_hdr(r, "Cache-Control", "no-store");
  for (const char * name : { SD_ROOT "/loader.old.log", SD_ROOT "/loader.log" }) {
    FILE * f = fopen(name, "rb");
    if (!f) continue;
    size_t n;
    while ((n = fread(buffer, 1, CHUNK, f)) > 0)
      if (httpd_resp_send_chunk(r, buffer, n) != ESP_OK) { fclose(f); return ESP_FAIL; }
    fclose(f);
  }
  return httpd_resp_send_chunk(r, nullptr, 0);
}

static bool validRepo(std::string const & r) {
  size_t slash = r.find('/');
  if (slash == std::string::npos || slash == 0 || slash + 1 == r.size() || r.size() > 100) return false;
  for (size_t i = 0; i < r.size(); ++i)
    if (i != slash && !isalnum((unsigned char) r[i]) && !strchr("._-", r[i])) return false;
  return true;
}

static std::string statsJson(HttpsStats const & s) {
  return "{\"status\":" + decimal(s.status) + ",\"bytes\":" + decimal(s.bytes) + ",\"ms\":" + decimal(s.ms) +
         ",\"lowest_free\":" + decimal(s.lowestFree) + ",\"lowest_block\":" + decimal(s.lowestBlock) + "}";
}

// Updates from GitHub, phase 1: whether HTTPS fits on the board. Lists the releases of a
// repository, downloads one file (the first whose name contains 'asset') checking its SHA-256
// against the one GitHub gives, and with save=1 also writes it to the card, reads it back and
// deletes it. Answers with times, speed and the lowest free memory.
static esp_err_t githubTest(httpd_req_t * r) {
  std::string repo = query(r, "repo"), want = query(r, "asset");
  if (repo.empty()) repo = updateRepo;
  if (want.empty()) want = ".bin";
  bool save = query(r, "save") == "1";
  int count = atoi(query(r, "count").c_str());
  if (count < 1 || count > 10) count = 3;
  if (!validRepo(repo)) return error(r, "400 Bad Request", "repo");
  std::string out;
  uint32_t before = esp_get_free_heap_size();
  LOG("github test: %s, %u bytes free", repo.c_str(), (unsigned) before);
  runWithTlsStack([&]() {
    int64_t t = esp_timer_get_time();
    bool clock = githubClock(15000);
    int clockMs = (esp_timer_get_time() - t) / 1000;
    out = "{\"repo\":" + jsonString(repo) + ",\"free_before\":" + decimal(before) + ",\"clock\":" +
          (clock ? "true" : "false") + ",\"clock_ms\":" + decimal(clockMs);
    if (!clock) { out += ",\"error\":\"clock\"}"; return; }
    std::vector<Release> releases;
    HttpsStats api;
    std::string err;
    bool listed = githubReleases(repo, count, releases, api, err);
    out += ",\"api\":" + statsJson(api) + ",\"releases\":[";
    for (size_t i = 0; i < releases.size(); ++i)
      out += std::string(i ? "," : "") + "{\"tag\":" + jsonString(releases[i].tag) + ",\"prerelease\":" +
             (releases[i].prerelease ? "true" : "false") + ",\"assets\":" + decimal(releases[i].assets.size()) + "}";
    out += "]";
    LOG("github test: releases %s, %d found, %d ms, lowest free %u", listed ? "ok" : err.c_str(), (int) releases.size(),
        api.ms, (unsigned) api.lowestFree);
    if (!listed) { out += ",\"error\":" + jsonString("releases: " + err) + "}"; return; }
    ReleaseAsset const * asset = nullptr;
    for (auto const & rel : releases)
      for (auto const & a : rel.assets)
        if (!asset && !rel.draft && a.name.find(want) != std::string::npos) asset = &a;
    if (!asset) { out += ",\"error\":\"no asset\"}"; return; }
    // download: SHA-256 and CRC32 of what arrives, and the file on the card with save=1
    Sha256 sha;
    uint32_t crc = 0;
    FILE * f = nullptr;
    std::string part = LOADER_DIR "/github" UPLOAD_SUFFIX;
    if (save) { cardLock(); f = fopen(part.c_str(), "wb"); cardUnlock(); }
    HttpsStats dl;
    bool written = true;
    bool got = httpsGet(asset->url, "application/octet-stream", [&](const uint8_t * d, size_t n) {
      sha.update(d, n);
      crc = crc32Update(crc, d, n);
      if (f) { cardLock(); written = fwrite(d, 1, n, f) == n && written; cardUnlock(); }
      working(N_DOWNLOADING, asset->name, dl.bytes, asset->size);
      return true;
    }, dl, err);
    working(N_COUNT, "", 0, 0);
    uint8_t digest[32];
    sha.final(digest);
    char hexDigest[65];
    for (int i = 0; i < 32; ++i) snprintf(hexDigest + i * 2, 3, "%02x", digest[i]);
    bool shaOk = !asset->sha256.empty() && asset->sha256 == hexDigest;
    uint32_t stored = 0;
    bool readBack = false;
    if (f) {
      cardLock();
      written = fclose(f) == 0 && written;
      readBack = written && cardCrc(part, stored) && stored == crc;
      remove(part.c_str());
      cardUnlock();
    }
    int kbs = dl.ms ? (int)((uint64_t) dl.bytes * 1000 / 1024 / dl.ms) : 0;
    out += ",\"asset\":" + jsonString(asset->name) + ",\"size\":" + decimal(asset->size) + ",\"download\":" +
           statsJson(dl) + ",\"kb_per_s\":" + decimal(kbs) + ",\"sha256\":\"" + hexDigest + "\",\"sha256_github\":" +
           jsonString(asset->sha256) + ",\"sha256_ok\":" + (shaOk ? "true" : "false");
    if (save) out += std::string(",\"saved_and_read_back\":") + (readBack ? "true" : "false");
    if (!got) out += ",\"error\":" + jsonString("download: " + err);
    out += "}";
    LOG("github test: %s %s, %u bytes in %d ms (%d KB/s), sha256 %s, lowest free %u, lowest block %u",
        asset->name.c_str(), got ? "downloaded" : err.c_str(), (unsigned) dl.bytes, dl.ms, kbs,
        shaOk ? "ok" : asset->sha256.empty() ? "not given" : "WRONG", (unsigned) dl.lowestFree, (unsigned) dl.lowestBlock);
  });
  return json(r, out);
}

static std::string offersJson() {
  ScanResult res;
  if (updatesState() != SCAN_RUNNING) res = updatesResult();  // while it runs: only its steps
  std::string s = "{\"running\":" + std::string(updatesState() == SCAN_RUNNING ? "true" : "false") + ",\"fresh\":" +
                  decimal(res.fresh) + ",\"offers\":[";
  for (size_t i = 0; i < res.offers.size(); ++i) {
    Offer const & o = res.offers[i];
    s += std::string(i ? "," : "") + "{\"id\":" + decimal(i) + ",\"target\":\"" + TARGET_KEY[o.target] + "\",\"repo\":" +
         jsonString(o.repo) + ",\"tag\":" + jsonString(o.tag) + ",\"version\":" + jsonString(o.version) + ",\"asset\":" +
         jsonString(o.asset) + ",\"size\":" + decimal(o.size) + ",\"date\":" + jsonString(o.published) +
         ",\"prerelease\":" + (o.prerelease ? "true" : "false") + ",\"sha256\":" + (o.sha256.empty() ? "false" : "true") +
         ",\"state\":\"" + OFFER_STATE_KEY[o.state] + "\"}";
  }
  s += "],\"errors\":[";
  for (size_t i = 0; i < res.errors.size(); ++i) s += std::string(i ? "," : "") + jsonString(res.errors[i]);
  // the steps of the search running (or of the last one)
  static const char * const STEP_KEY[] = { "waiting", "working", "done", "failed" };
  s += "],\"steps\":[";
  std::vector<ScanStep> steps = updatesSteps();
  for (size_t i = 0; i < steps.size(); ++i)
    s += std::string(i ? "," : "") + "{\"what\":\"" + (steps[i].kind == TARGET_COUNT ? "clock" : TARGET_KEY[steps[i].kind]) +
         "\",\"repo\":" + jsonString(steps[i].repo) + ",\"state\":\"" + STEP_KEY[steps[i].state] + "\",\"bytes\":" +
         decimal(steps[i].bytes) + ",\"offers\":" + decimal(steps[i].offers) + ",\"fresh\":" + decimal(steps[i].fresh) + "}";
  return s + "]}";
}

static esp_err_t versionsScan(httpd_req_t * r) {
  // peek=1: what was found already (and the steps of a search running), without searching
  if (query(r, "peek") == "1") return json(r, offersJson());
  if (query(r, "cached") != "1" || updatesState() == SCAN_NONE) updatesScan();
  // start=1: answers at once; the page follows the search with peek=1
  if (query(r, "start") == "1") return json(r, offersJson());
  while (updatesState() == SCAN_RUNNING) vTaskDelay(pdMS_TO_TICKS(200));
  return json(r, offersJson());
}

static esp_err_t versionsGet(httpd_req_t * r) {
  std::string id = query(r, "id");
  if (id.empty() || updatesState() == SCAN_RUNNING) return error(r, "400 Bad Request", "id");
  size_t index = strtoul(id.c_str(), nullptr, 10);
  std::string name, version, err;
  {
    // only what is needed: the whole list stays out of the memory left for TLS
    ScanResult res = updatesResult();
    if (index >= res.offers.size()) return error(r, "404 Not Found", "missing");
    name = res.offers[index].asset;
    version = res.offers[index].version;
  }
  GetResult got = updatesGet(index, [&](uint32_t done, uint32_t total) {
    working(N_DOWNLOADING, name, done, total); }, err);
  working(N_COUNT, "", 0, 0);
  switch (got) {
    case GET_SAVED: event(N_RECEIVED, name); return json(r, "{\"done\":\"saved\"}");
    case GET_UPDATE_SAVED:
      event(N_LOADER_UPDATED, version);
      json(r, "{\"done\":\"update\"}");
      restartSoon();
      return ESP_OK;
    default:
      event(N_REJECTED, name);
      return error(r, "500 Internal Server Error", err == "sha256" ? "sha256" : err == "content" ? "content" : "download");
  }
}

bool webStart(Lang lang, int kHz) {
  language = lang;
  cardKHz = kHz;
  logCardLock(cardLock, cardUnlock);
  httpd_config_t c = HTTPD_DEFAULT_CONFIG();
  c.stack_size = 6144;
  c.core_id = 0;  // with WiFi: core 1 generates the picture (see github.cpp)
  c.max_uri_handlers = 13;
  c.lru_purge_enable = true;
  c.recv_wait_timeout = 10;
  c.send_wait_timeout = 10;
  if (httpd_start(&server, &c) != ESP_OK) return false;
  const httpd_uri_t uris[] = {
    { "/", HTTP_GET, page, nullptr },
    { "/api/info", HTTP_GET, info, nullptr },
    { "/api/list", HTTP_GET, list, nullptr },
    { "/api/upload", HTTP_POST, upload, nullptr },
    { "/api/delete", HTTP_POST, erase, nullptr },
    { "/api/rename", HTTP_POST, move, nullptr },
    { "/api/download", HTTP_GET, download, nullptr },
    { "/api/system", HTTP_POST, updateApp, nullptr },
    { "/api/log", HTTP_GET, sendLog, nullptr },
    { "/api/github/test", HTTP_GET, githubTest, nullptr },
    { "/api/github/scan", HTTP_GET, versionsScan, nullptr },
    { "/api/github/get", HTTP_POST, versionsGet, nullptr },
  };
  for (auto const & u : uris) httpd_register_uri_handler(server, &u);
  return true;
}

void webStop() {
  if (server) httpd_stop(server);
  server = nullptr;
}
