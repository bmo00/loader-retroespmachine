#include "bt.h"
#include "swap.h"
#include <new>
#include <memory>
#include "input.h"
#include <string.h>
#include <sys/stat.h>
#include <algorithm>
#include "catalog.h"
#include "logger.h"
#include "store.h"
#include "flashsync.h"
#include "binfile.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "video.h"
#include "versions.h"
#include "restart.h"
#include "fabgl.h"
#include "zxkeyboard.h"
#include "esp_ota_ops.h"
#include "esp_image_format.h"
#include "esp_system.h"

#define BLK 4096
static const uint32_t MAGIC = 0x3152444C;           // "LDR1"
enum { FLASHING = 1, READY = 2 };

struct State {
  uint32_t magic, phase;
  char name[64];
  uint8_t sha[32];              // hash of the app as it was flashed
  uint32_t srcSize, srcMtime;   // source file, to detect updates
};
struct Info { uint32_t srcSize, srcMtime; };


static const Failure NO_FAILURE = { S_COUNT, "" };

static Failure fail(Str message, std::string const & detail) {
  LOG("error: %s (%s)", STRINGS[message][LANG_EN], detail.c_str());
  return { message, detail };
}
// the image has no table of error names: the code, as in esp_err.h
static std::string errName(esp_err_t e) { char t[16]; snprintf(t, sizeof(t), "0x%x", (unsigned) e); return t; }
static Failure fail(Str message, esp_err_t e) { return fail(message, errName(e)); }

static const esp_partition_t * part(esp_partition_type_t t, esp_partition_subtype_t s, const char * label) {
  return esp_partition_find_first(t, s, label);
}
static const esp_partition_t * nvsPart()   { return part(ESP_PARTITION_TYPE_DATA, ESP_PARTITION_SUBTYPE_DATA_NVS, "nvs"); }
static const esp_partition_t * statePart() { return part(ESP_PARTITION_TYPE_DATA, (esp_partition_subtype_t)0x40, "ldrstate"); }
static const esp_partition_t * slot0()     { return part(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_OTA_0, nullptr); }

static bool readState(State & s) {
  if (esp_partition_read(statePart(), 0, &s, sizeof(s)) != ESP_OK || s.magic != MAGIC) return false;
  s.name[sizeof(s.name) - 1] = 0;
  return true;
}
static esp_err_t writeState(State const & s) {
  esp_err_t e = esp_partition_erase_range(statePart(), 0, BLK);
  return e != ESP_OK ? e : esp_partition_write(statePart(), 0, &s, sizeof(s));
}

// what the screen shows of a version id: "espectrum/ESPectrum.1.5.rc6" -> "ESPectrum.1.5.rc6"
static std::string shortName(std::string const & id) { return id.substr(id.find('/') + 1); }

static std::string dataDir(std::string const & id) { return SETTINGS_DIR "/" + id; }
// remembers the last saved version of each emulator
static std::string lastPath(std::string const & id) { return SETTINGS_DIR "/" + emulatorKey(id) + "/last"; }

// creates settings/<emulator>/<version>
static void makeDataDir(std::string const & id) {
  mkdir(LOADER_DIR, 0777);
  mkdir(SETTINGS_DIR, 0777);
  mkdir(dataDir(emulatorKey(id)).c_str(), 0777);
  mkdir(dataDir(id).c_str(), 0777);
}

static bool srcInfo(std::string const & path, Info & i) {
  struct stat st;
  if (stat(path.c_str(), &st) != 0) return false;
  i.srcSize = st.st_size; i.srcMtime = st.st_mtime;
  return true;
}

static bool writeText(std::string const & path, std::string const & text) {
  FILE * f = fopen(path.c_str(), "wb");
  if (!f) return false;
  bool ok = fwrite(text.data(), 1, text.size(), f) == text.size();
  return (fclose(f) == 0) && ok;
}

static std::string readText(std::string const & path) {
  char t[64] = {0};
  FILE * f = fopen(path.c_str(), "rb");
  if (!f) return "";
  size_t n = fread(t, 1, sizeof(t) - 1, f);
  fclose(f);
  return std::string(t, n);
}

// releases the keyboard and starts the firmware in the emulator slot
[[noreturn]] static void startFirmware() {
  zxStop();
  fabgl::PS2Controller::end();
  vTaskDelay(pdMS_TO_TICKS(20));
  restartIntoFirmware();
}

static int64_t nowMs() { return esp_timer_get_time() / 1000; }

static FlashIo flashOf(const esp_partition_t * p) {
  return {
    p->size,
    [p](uint32_t o, void * d, uint32_t n) { return esp_partition_read(p, o, d, n) == ESP_OK; },
    [p](uint32_t o, uint32_t n) { return esp_partition_erase_range(p, o, n) == ESP_OK; },
    [p](uint32_t o, const void * d, uint32_t n) { return esp_partition_write(p, o, d, n) == ESP_OK; },
  };
}

static void logSync(const char * what, SyncStats const & s, int64_t since) {
  LOG("%s: %u sectors same, %u written, %u block + %u sector erases, %d ms", what, (unsigned)s.same,
      (unsigned)s.written, (unsigned)s.blocksErased, (unsigned)s.sectorsErased, (int)(nowMs() - since));
}

static Progress progressOf(SwapUi & ui) { return [&ui](int pc) { ui.progress(pc); }; }

static Failure saved(SaveResult r, std::string const & path, int64_t since) {
  if (r == SAVE_OK || r == SAVE_UNCHANGED) {
    LOG("%s %s in %d ms", path.c_str(), r == SAVE_OK ? "saved" : "unchanged", (int)(nowMs() - since));
    return NO_FAILURE;
  }
  std::string file = path.substr(sizeof(SD_ROOT) - 1);
  return fail(r == SAVE_VERIFY_ERROR ? S_ERR_SDCHECK : r == SAVE_SOURCE_ERROR ? S_ERR_READ : S_ERR_SAVE, file);
}

static Failure partToStore(const esp_partition_t * p, uint32_t len, std::string const & path,
                           bool keepPrevious, SwapUi & ui) {
  int64_t t = nowMs();
  Reader read = [p](uint32_t o, uint8_t * d, uint32_t n) { return esp_partition_read(p, o, d, n) == ESP_OK; };
  return saved(storeSave(path, len, read, keepPrevious, progressOf(ui)), path, t);
}

static Failure fileToStore(std::string const & from, uint32_t len, std::string const & path, SwapUi & ui) {
  int64_t t = nowMs();
  FILE * in = fopen(from.c_str(), "rb");
  if (!in) return fail(S_ERR_READ, from);
  Reader read = [in](uint32_t o, uint8_t * d, uint32_t n) {
    return fseek(in, o, SEEK_SET) == 0 && fread(d, 1, n, in) == n;
  };
  SaveResult r = storeSave(path, len, read, true, progressOf(ui));
  fclose(in);
  return saved(r, path, t);
}

static bool namespaceUsed(const char * space) {
  if (nvs_flash_init_partition("nvs") != ESP_OK) return false;
  nvs_iterator_t it = nvs_entry_find("nvs", space, NVS_TYPE_ANY);
  bool used = it != nullptr;
  if (it) nvs_release_iterator(it);
  nvs_flash_deinit_partition("nvs");
  return used;
}

// Namespace by version; if it is empty but the other ESPectrum one holds settings, that one.
static const char * videoSpace(std::string const & emulator, std::string const & version) {
  const char * space = emulatorNamespace(emulator.c_str(), version);
  if (space && emulator == "espectrum" && !namespaceUsed(space)) {
    const char * other = strcmp(space, "storage") == 0 ? "espectrum" : "storage";
    if (namespaceUsed(other)) space = other;
  }
  return space;
}

// Reads "videomode" from the emulator settings now in the NVS partition; -1 if missing, -2 on error.
static int readVideo(const char * space, nvs_type_t * typeOut = nullptr) {
  esp_err_t e = nvs_flash_init_partition("nvs");
  if (e != ESP_OK) { LOG("video: NVS not usable (%s)", errName(e).c_str()); return -2; }
  int value = -1;
  nvs_type_t type = NVS_TYPE_ANY;
  for (nvs_iterator_t it = nvs_entry_find("nvs", space, NVS_TYPE_ANY); it; it = nvs_entry_next(it)) {
    nvs_entry_info_t info;
    nvs_entry_info(it, &info);
    if (strcmp(info.key, "videomode") == 0) { type = info.type; nvs_release_iterator(it); break; }
  }
  nvs_handle_t h;
  if (type != NVS_TYPE_ANY && nvs_open_from_partition("nvs", space, NVS_READONLY, &h) == ESP_OK) {
    uint8_t u8; int8_t i8;
    if (type == NVS_TYPE_U8 && nvs_get_u8(h, "videomode", &u8) == ESP_OK) value = u8;
    else if (type == NVS_TYPE_I8 && nvs_get_i8(h, "videomode", &i8) == ESP_OK) value = i8;
    else value = -2;
    nvs_close(h);
  }
  nvs_flash_deinit_partition("nvs");
  if (typeOut) *typeOut = type;
  return value;
}

// A string from the emulator settings now in the NVS partition, empty if missing.
static std::string readNvsString(const char * space, const char * key) {
  std::string value;
  if (nvs_flash_init_partition("nvs") != ESP_OK) return value;
  nvs_handle_t h;
  if (nvs_open_from_partition("nvs", space, NVS_READONLY, &h) == ESP_OK) {
    char text[32];
    size_t len = sizeof(text);
    if (nvs_get_str(h, key, text, &len) == ESP_OK) value = text;
    nvs_close(h);
  }
  nvs_flash_deinit_partition("nvs");
  return value;
}

// CPCESP treats settings without "arch" (the CPC model) as a first start: it saves its defaults
// and stops reading, so the video mode set by the loader would be lost. The loader then also sets
// "arch": the last one CPCESP used (any version, in settings/cpcesp/arch), or 6128.
#define CPCESP_ARCH SETTINGS_DIR "/cpcesp/arch"

// Saves the NVS and, if the emulator modified itself (update or custom ROM), its app.
static Failure saveCurrent(State const & s, SwapUi & ui) {
  std::string d = dataDir(s.name);
  makeDataDir(s.name);
  LOG("saving settings of %s", s.name);
  ui.step(S_SAVING, shortName(s.name));
  Failure f = partToStore(nvsPart(), nvsPart()->size, d + "/nvs.bin", true, ui);
  if (failed(f)) return f;
  if (!writeText(lastPath(s.name), s.name)) return fail(S_ERR_SAVE, lastPath(s.name));
  // shows in the log whether the emulator kept or changed the video mode it was given
  const char * space = videoSpace(emulatorKey(s.name), versionOfId(s.name));
  if (space) {
    nvs_type_t type = NVS_TYPE_ANY;
    int left = readVideo(space, &type);
    LOG("%s left videomode %d (type %d) in %s", s.name, left, (int) type, space);
    if (emulatorKey(s.name) == "cpcesp") {
      std::string arch = readNvsString(space, "arch");
      if (!arch.empty()) writeText(CPCESP_ARCH, arch);
    }
  }
  const esp_partition_t * run = esp_ota_get_boot_partition();
  if (!run || run->subtype == ESP_PARTITION_SUBTYPE_APP_FACTORY) return NO_FAILURE;
  esp_partition_pos_t pos = { run->address, run->size };
  esp_image_metadata_t meta;
  if (esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &pos, &meta) != ESP_OK) return NO_FAILURE;
  uint8_t sha[32];
  esp_err_t e = esp_partition_get_sha256(run, sha);
  if (e != ESP_OK) return fail(S_ERR_VERIFY, e);
  if (memcmp(sha, s.sha, 32) == 0) return NO_FAILURE;
  LOG("the firmware modified itself, saving %u bytes", (unsigned)meta.image_len);
  ui.step(S_SAVING_FW, shortName(s.name));
  f = partToStore(run, meta.image_len, d + "/app.bin", false, ui);
  if (failed(f)) return f;
  Info i = { s.srcSize, s.srcMtime };
  std::string info((const char *)&i, sizeof(i));
  return writeText(d + "/app.info", info) ? NO_FAILURE : fail(S_ERR_SAVE, d + "/app.info");
}

// Offset of the app: first app partition of a merged image, 0 for a bare app
static uint32_t appOffset(BinFile & f) {
  uint8_t e[32];
  for (uint32_t o = 0x8000; o + 32 <= f.size() && f.read(o, e, 32) && e[0] == 0xAA && e[1] == 0x50; o += 32)
    if (e[2] == 0x00) { uint32_t off; memcpy(&off, e + 4, 4); return off; }
  return 0;
}

// Length of the app image, read from its segment headers (merged images may be padded to 4 MB)
static uint32_t imageLength(BinFile & f, uint32_t start) {
  uint8_t h[24];
  if (!f.read(start, h, 24) || h[0] != 0xE9) return 0;
  uint32_t pos = start + 24;
  for (int i = 0; i < h[1]; ++i) {
    uint32_t seg[2];
    if (!f.read(pos, seg, 8) || seg[1] > f.size()) return 0;
    pos += 8 + seg[1];
  }
  uint32_t len = ((pos - start) / 16 + 1) * 16 + (h[23] ? 32 : 0);
  return start + len <= f.size() ? len : 0;
}

static std::string fileName(std::string const & path, std::string const & entry) {
  std::string const & s = entry.empty() ? path : entry;
  return s.substr(s.rfind('/') + 1);
}

// Checks that the file holds an app that fits in the partition, before anything is touched
static Failure inspect(std::string const & path, std::string const & entry, uint32_t & start, uint32_t & len,
                       const esp_partition_t * p = slot0()) {
  BinFile f;
  if (!f.open(path, entry)) return fail(S_ERR_MISSING, fileName(path, entry));
  start = appOffset(f);
  len = imageLength(f, start);
  if (!len) return fail(S_ERR_IMAGE, fileName(path, entry));
  if (len > p->size)
    return fail(S_ERR_TOO_BIG, std::to_string(len / 1024) + " KB > " + std::to_string(p->size / 1024) + " KB");
  return NO_FAILURE;
}

static Failure flashApp(std::string const & path, std::string const & entry, uint32_t start, uint32_t len,
                        SwapUi & ui, const esp_partition_t * p = slot0()) {
  BinFile f;
  if (!f.open(path, entry)) return fail(S_ERR_READ, fileName(path, entry));
  int64_t t = nowMs();
  // read forwards only: a zip entry is decompressed once
  Reader source = [&f, start](uint32_t o, uint8_t * d, uint32_t n) { return f.read(start + o, d, n); };
  SyncStats stats;
  SyncResult r = flashSync(flashOf(p), len, source, progressOf(ui), stats);
  f.close();
  logSync("flash", stats, t);
  if (r == SYNC_SOURCE_ERROR) return fail(S_ERR_READ, path);
  if (r != SYNC_OK) return fail(S_ERR_FLASH, std::string("write"));
  t = nowMs();
  esp_partition_pos_t pos = { p->address, p->size };
  esp_image_metadata_t meta;
  esp_err_t e = esp_image_verify(ESP_IMAGE_VERIFY, &pos, &meta);
  LOG("image verified in %d ms", (int)(nowMs() - t));
  return e == ESP_OK ? NO_FAILURE : fail(S_ERR_VERIFY, e);
}

// Writes the chosen copy to the NVS partition and reads it back. Empty path: empty NVS.
static Failure restoreNvs(std::string const & path, Sum const & sum, SwapUi & ui) {
  const esp_partition_t * p = nvsPart();
  int64_t t = nowMs();
  FILE * f = nullptr;
  if (!path.empty() && !(f = fopen(path.c_str(), "rb"))) return fail(S_ERR_NVS, path);
  // no copy: empty settings, all 0xFF
  Reader source = [f](uint32_t o, uint8_t * d, uint32_t n) {
    if (!f) { memset(d, 0xFF, n); return true; }
    return fseek(f, o, SEEK_SET) == 0 && fread(d, 1, n, f) == n;
  };
  SyncStats stats;
  SyncResult r = flashSync(flashOf(p), p->size, source, progressOf(ui), stats);
  if (f) fclose(f);
  logSync("settings", stats, t);
  if (r == SYNC_SOURCE_ERROR) return fail(S_ERR_NVS, path);
  if (r != SYNC_OK) return fail(S_ERR_NVS, std::string("write"));
  if (path.empty()) return NO_FAILURE;
  // the settings as written, read back (a block of memory only while it is read)
  std::unique_ptr<uint8_t[]> buf(new (std::nothrow) uint8_t[BLK]);
  if (!buf) return fail(S_ERR_NVS, std::string("memory"));
  uint32_t crc = 0;
  for (uint32_t i = 0; i < p->size; i += BLK) {
    if (esp_partition_read(p, i, buf.get(), BLK) != ESP_OK) return fail(S_ERR_NVS, std::string("read"));
    crc = crc32Update(crc, buf.get(), BLK);
  }
  return crc == sum.crc ? NO_FAILURE : fail(S_ERR_NVS, std::string("CRC"));
}

// The state is only valid if an emulator was booted since the last full flash of the board:
// flashing the loader from USB clears otadata, so the boot partition is the loader again.
static bool readLoaded(State & s) {
  const esp_partition_t * boot = esp_ota_get_boot_partition();
  return readState(s) && s.phase == READY && boot && boot->subtype != ESP_PARTITION_SUBTYPE_APP_FACTORY;
}

std::string loadedId() {
  State s;
  return readLoaded(s) ? s.name : "";
}

// Writes "videomode" in the emulator settings, now in the NVS partition, and reads it back.
// False if it could not be set; the NVS is never erased here.
static bool syncVideo(Version const & version, int mode) {
  std::string const & id = version.id;
  std::string emulator = emulatorKey(id);
  int value = emulatorVideoMode(emulator.c_str(), version.shown(), mode);
  const char * space = videoSpace(emulator, version.shown());
  if (value < 0 || !space) return true;  // unknown emulator: nothing to do
  nvs_type_t type;
  int old = readVideo(space, &type);
  LOG("video sync %s: namespace %s, videomode %d (type %d), wanted %d", emulator.c_str(), space, old, (int)type, value);
  if (old == -2) return false;
  std::string seed;
  if (emulator == "cpcesp" && readNvsString(space, "arch").empty()) {
    seed = readText(CPCESP_ARCH);
    if (seed.empty() || seed.size() > 8) seed = "6128";
    LOG("video sync cpcesp: first start, setting arch=%s so the video mode is read", seed.c_str());
  }
  if (old == value && seed.empty()) return true;
  if (type != NVS_TYPE_ANY && type != NVS_TYPE_U8 && type != NVS_TYPE_I8) return false;
  esp_err_t e = nvs_flash_init_partition("nvs");
  nvs_handle_t h;
  if (e == ESP_OK) {
    e = nvs_open_from_partition("nvs", space, NVS_READWRITE, &h);
    if (e == ESP_OK) {
      e = type == NVS_TYPE_I8 ? nvs_set_i8(h, "videomode", value) : nvs_set_u8(h, "videomode", value);
      if (e == ESP_OK && !seed.empty()) e = nvs_set_str(h, "arch", seed.c_str());
      if (e == ESP_OK) e = nvs_commit(h);
      nvs_close(h);
    }
    nvs_flash_deinit_partition("nvs");
  }
  int now = readVideo(space);
  LOG("video sync %s: %s, read back %d", emulator.c_str(), errName(e).c_str(), now);
  return e == ESP_OK && now == value;
}

// ESPectrum reads a joystick adapter (ESPjoy) as its "second PS/2 device" (PS2Dev2: 0 none,
// 1 keyboard / DB9 adapter, 2 mouse). On the TTGO VGA32 and similar boards 1 opens the second port;
// on ESPectrum boards, which have the membrane, 1 opens the only PS/2 port. When the loader saw a
// joystick where ESPectrum would need it (or, on ESPectrum boards, a PS/2 keyboard), 0 becomes 1;
// any other value is the user's choice and stays.
static void syncJoystick(Version const & version) {
  if (emulatorKey(version.id) != "espectrum") return;
  bool wanted = hostBoard.zxBoard ? (inputPadPorts() & 1) || inputKeyboard() : (inputPadPorts() & 2) != 0;
  if (!wanted) return;
  const char * space = videoSpace("espectrum", version.shown());
  if (!space || nvs_flash_init_partition("nvs") != ESP_OK) return;
  nvs_handle_t h;
  esp_err_t e = nvs_open_from_partition("nvs", space, NVS_READWRITE, &h);
  if (e == ESP_OK) {
    uint8_t old = 0;
    esp_err_t r = nvs_get_u8(h, "PS2Dev2", &old);
    if ((r == ESP_OK && old == 0) || r == ESP_ERR_NVS_NOT_FOUND) {
      e = nvs_set_u8(h, "PS2Dev2", 1);
      if (e == ESP_OK) e = nvs_commit(h);
      LOG("joystick sync espectrum: PS2Dev2 %d -> 1, %s", r == ESP_OK ? old : -1, errName(e).c_str());
    } else LOG("joystick sync espectrum: PS2Dev2 is %d, left as it is", r == ESP_OK ? old : -1);
    nvs_close(h);
  }
  nvs_flash_deinit_partition("nvs");
}

Failure resetSettings(Version const & version) {
  std::string nvs = dataDir(version.id) + "/nvs.bin";
  LOG("reset settings of %s", version.id.c_str());
  for (const char * suffix : { "", ".crc", ".prev", ".prev.crc", ".tmp", ".tmp.crc" }) {
    std::string path = nvs + suffix;
    struct stat st;
    if (remove(path.c_str()) != 0 && stat(path.c_str(), &st) == 0) return fail(S_ERR_SAVE, path);
  }
  // if it is the loaded one, its settings are also in the flash and would be saved again
  if (version.id == loadedId()) {
    esp_err_t e = esp_partition_erase_range(nvsPart(), 0, nvsPart()->size);
    if (e != ESP_OK) return fail(S_ERR_NVS, e);
  }
  return NO_FAILURE;
}

const char * espectrumSpace(std::string const & id) {
  return emulatorKey(id) == "espectrum" ? videoSpace("espectrum", versionOfId(id)) : nullptr;
}

static void syncBluetooth(Version const & version) {
  if (emulatorKey(version.id) != "espectrum") return;
  const char * space = videoSpace("espectrum", version.shown());
  if (space) bluetoothShareToEspectrum(space);
}

Failure launch(Version const & version, SwapUi & ui, int videoMode, bool joystick, bool bluetooth) {
  std::string const & name = version.id;
  int64_t started = nowMs();
  LOG("boot %s", name.c_str());
  ui.step(S_WAIT, shortName(name));  // checks and card access below take a moment
  Info src;
  if (!srcInfo(version.path, src)) return fail(S_ERR_MISSING, name);
  version.compat = -1;  // read again: the file may have been replaced
  if (!isCompatible(version)) return fail(S_ERR_COMPAT, std::string("SPIFFS"));
  if (problem(version) == PROBLEM_PSRAM) return fail(S_ERR_PSRAM, shortName(name));
  uint32_t start, len;
  Failure f = inspect(version.path, version.entry, start, len);
  if (failed(f)) return f;

  State s; bool have = readLoaded(s);
  if (have && name == s.name && src.srcSize == s.srcSize && src.srcMtime == s.srcMtime) {
    ui.step(S_STARTING, shortName(name));  // already in the emulator slot
    if (videoMode >= 0 && !syncVideo(version, videoMode)) ui.notice(S_VIDEO_SYNC_FAIL);
    if (joystick) syncJoystick(version);
    if (bluetooth) syncBluetooth(version);
    startFirmware();
  }
  // if saving fails nothing else is touched
  if (have) {
    f = saveCurrent(s, ui);
    if (failed(f)) return f;
  }

  const uint32_t nvsSize = nvsPart()->size;
  std::string nvs = dataDir(name) + "/nvs.bin", chosen;
  Sum sum = { 0, 0 };
  Found found = storeFind(nvs, nvsSize, chosen, sum);

  // first run of this version: offer the settings of the last one used of the same emulator
  std::string last = readText(lastPath(name)), from;
  Sum fromSum;
  if (found == FOUND_NONE && !last.empty() && last != name &&
      sameReleaseLine(versionOfId(last), version.version)) {
    Found other = storeFind(dataDir(last) + "/nvs.bin", nvsSize, from, fromSum);
    if ((other == FOUND_CURRENT || other == FOUND_PREVIOUS) && ui.confirmCopy(last)) {
      makeDataDir(name);
      ui.step(S_COPYING, std::string(ui.translate(S_FROM)) + " " + shortName(last));
      f = fileToStore(from, fromSum.size, nvs, ui);
      if (failed(f)) return f;
      found = storeFind(nvs, nvsSize, chosen, sum);
      if (found != FOUND_CURRENT) return fail(S_ERR_SDCHECK, name);
    }
  }

  // every choice is made before the flash is touched
  if (found == FOUND_PREVIOUS) {
    LOG("settings of %s are damaged, using the previous copy", name.c_str());
    ui.notice(S_USING_PREV);
  } else if (found == FOUND_DAMAGED) {
    LOG("no good copy of the settings of %s", name.c_str());
    if (!ui.confirm(S_Q_NVS_DAMAGED)) return fail(S_CANCELLED, name);
    chosen.clear();
  } else if (found == FOUND_NONE) chosen.clear();

  // use the saved app only if the source file has not changed since
  std::string path = version.path, entry = version.entry;
  Info i;
  std::string info = readText(dataDir(name) + "/app.info");
  if (info.size() == sizeof(i)) {
    memcpy(&i, info.data(), sizeof(i));
    if (i.srcSize == src.srcSize && i.srcMtime == src.srcMtime) {
      std::string app;
      Sum appSum;
      Found a = storeFind(dataDir(name) + "/app.bin", 0, app, appSum);
      if (a == FOUND_CURRENT || a == FOUND_PREVIOUS) {
        path = app;
        entry.clear();
        f = inspect(path, entry, start, len);
        if (failed(f)) return f;
      } else if (a == FOUND_DAMAGED) {
        if (!ui.confirm(S_Q_APP_DAMAGED)) return fail(S_CANCELLED, name);
      }
    }
  }

  State n = {};
  n.magic = MAGIC; n.phase = FLASHING;
  strlcpy(n.name, name.c_str(), sizeof(n.name));
  n.srcSize = src.srcSize; n.srcMtime = src.srcMtime;
  // nothing is saved while in FLASHING state, so a power cut cannot overwrite good copies
  esp_err_t e = writeState(n);
  if (e != ESP_OK) return fail(S_ERR_FLASH, e);
  LOG("flashing %u KB from %s%s%s", (unsigned)(len / 1024), path.c_str(), entry.empty() ? "" : " : ", entry.c_str());
  // what is flashed, and from where: a zip, or the copy saved after the emulator updated itself
  std::string source = shortName(name);
  if (path != version.path) source += std::string(" (") + ui.translate(S_SAVED_COPY) + ")";
  else if (!entry.empty()) source += std::string(", ") + ui.translate(S_FROM) + " " + fileName(path, "");
  ui.step(S_FLASHING, source);
  f = flashApp(path, entry, start, len, ui);
  if (failed(f)) return f;
  ui.step(chosen.empty() ? S_SETTINGS_EMPTY : S_RESTORING, shortName(name));
  f = restoreNvs(chosen, sum, ui);
  if (failed(f)) return f;
  if (videoMode >= 0 && !syncVideo(version, videoMode)) ui.notice(S_VIDEO_SYNC_FAIL);
  if (joystick) syncJoystick(version);
  if (bluetooth) syncBluetooth(version);
  e = esp_partition_get_sha256(slot0(), n.sha);
  if (e != ESP_OK) return fail(S_ERR_VERIFY, e);
  n.phase = READY;
  e = writeState(n);
  if (e == ESP_OK) e = esp_ota_set_boot_partition(slot0());
  if (e != ESP_OK) return fail(S_ERR_FLASH, e);
  LOG("starting %s, swap took %d ms", name.c_str(), (int)(nowMs() - started));
  ui.step(S_STARTING, shortName(name));
  startFirmware();
  return NO_FAILURE;
}

// ---- a new version of the loader, through the emulator slot (swap.h)

static const esp_partition_t * loaderPart() { return part(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr); }

static bool sameBuild(esp_app_desc_t const & a, esp_app_desc_t const & b) {
  return strcmp(a.version, b.version) == 0 && memcmp(a.app_elf_sha256, b.app_elf_sha256, 32) == 0;
}

// step 2: this is the new version, running from esp0, where the version before left it
static Failure installFromSlot(SwapUi & ui) {
  const esp_partition_t * from = slot0(), * to = loaderPart();
  esp_image_metadata_t meta;
  esp_partition_pos_t pos = { from->address, from->size };
  if (!to || esp_image_verify(ESP_IMAGE_VERIFY_SILENT, &pos, &meta) != ESP_OK || meta.image_len > to->size)
    return fail(S_ERR_IMAGE, std::string("esp0"));
  const char * version = esp_ota_get_app_description()->version;
  LOG("update: copying %s from esp0 to the loader partition, %u KB", version, (unsigned)(meta.image_len / 1024));
  ui.step(S_UPD_INSTALL, std::string("v") + version);
  int64_t t = nowMs();
  Reader source = [from](uint32_t o, uint8_t * d, uint32_t n) { return esp_partition_read(from, o, d, n) == ESP_OK; };
  SyncStats stats;
  SyncResult r = flashSync(flashOf(to), meta.image_len, source, progressOf(ui), stats);
  logSync("loader", stats, t);
  if (r != SYNC_OK) return fail(S_ERR_FLASH, std::string("loader"));
  // checks the copy and clears otadata: the loader partition boots, no emulator is selected
  esp_err_t e = esp_ota_set_boot_partition(to);
  if (e != ESP_OK) return fail(S_ERR_VERIFY, e);
  esp_partition_erase_range(from, 0, BLK);  // esp0 holds no app again: nothing is loaded
  remove(UPDATE_BIN);
  bool network = remove(NETWORK_START) == 0;
  LOG("update: %s installed, restarting%s", version, network ? " to the WiFi mode" : "");
  if (network) restartToNetwork();
  restartToMenu();
}

Failure updateLoader(SwapUi & ui) {
  const esp_partition_t * running = esp_ota_get_running_partition();
  if (running && running->subtype == ESP_PARTITION_SUBTYPE_APP_OTA_0) return installFromSlot(ui);

  // step 1. The description of an app follows its image header and first segment header
  esp_app_desc_t file;
  struct stat st;
  bool there = stat(UPDATE_BIN, &st) == 0, app = false;
  if (there) {
    BinFile f;
    app = f.open(UPDATE_BIN) && f.read(32, &file, sizeof(file)) && file.magic_word == ESP_APP_DESC_MAGIC_WORD;
  }
  // the WiFi mode waits for the board to come back, also when there was nothing to install
  auto nothing = [](Failure const & f) {
    remove(UPDATE_BIN);
    if (remove(NETWORK_START) == 0 && !failed(f)) restartToNetwork();
    return f;
  };
  if (!there) return nothing(NO_FAILURE);
  const esp_app_desc_t * mine = esp_ota_get_app_description();
  // only loaders for this partition table (LOADER_MIN_VERSION on): others would not find their parts
  if (!app || strcmp(file.project_name, LOADER_PROJECT) != 0 ||
      parseVersion(file.version).release < parseVersion(LOADER_MIN_VERSION).release)
    return nothing(fail(S_ERR_UPDATE, app ? std::string(file.version) : std::string("update.bin")));
  if (sameBuild(*mine, file)) {
    LOG("update: %s is the version running already", file.version);
    return nothing(NO_FAILURE);
  }
  uint32_t start = 0, len = 0;
  Failure f = inspect(UPDATE_BIN, "", start, len, loaderPart());  // fits the loader partition, and so esp0
  if (failed(f)) return nothing(f);
  LOG("update: %s > %s, %u KB, through esp0", mine->version, file.version, (unsigned)(len / 1024));
  ui.step(S_UPD_INSTALL, std::string(mine->version) + " > " + file.version);
  // the emulator loaded gives its place: its settings are saved first, and it is flashed again when
  // it is booted
  State s;
  if (readLoaded(s)) {
    f = saveCurrent(s, ui);
    if (failed(f)) return nothing(f);
    esp_err_t e = esp_partition_erase_range(statePart(), 0, BLK);
    if (e != ESP_OK) return nothing(fail(S_ERR_FLASH, e));
    LOG("update: %s saved, no longer loaded", s.name);
    ui.step(S_UPD_INSTALL, std::string(mine->version) + " > " + file.version);
  }
  f = flashApp(UPDATE_BIN, "", start, len, ui, slot0());
  if (failed(f)) return nothing(f);
  esp_err_t e = esp_ota_set_boot_partition(slot0());  // checks the image
  if (e != ESP_OK) return nothing(fail(S_ERR_VERIFY, e));
  LOG("update: starting %s from esp0", file.version);
  startFirmware();
}
