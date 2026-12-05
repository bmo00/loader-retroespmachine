#include <stdlib.h>
#include "files.h"
#include <stdio.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#include <algorithm>
#include <functional>
#include "catalog.h"
#include "binfile.h"
#include "sha256.h"

static bool endsWith(std::string const & s, const char * end) {
  size_t n = strlen(end);
  if (s.size() < n) return false;
  for (size_t i = 0; i < n; ++i)
    if (tolower((unsigned char)s[s.size() - n + i]) != end[i]) return false;
  return true;
}

static std::vector<std::string> split(std::string const & s) {
  std::vector<std::string> parts;
  size_t from = 0;
  for (;;) {
    size_t slash = s.find('/', from);
    parts.push_back(s.substr(from, slash == std::string::npos ? std::string::npos : slash - from));
    if (slash == std::string::npos) return parts;
    from = slash + 1;
  }
}

static bool knownEmulator(std::string const & e) {
  for (auto k : EMULATOR_KEYS) if (e == k) return true;
  return false;
}

std::string firmwarePath(std::string const & relative, bool firmware) {
  std::vector<std::string> parts = split(relative);
  if (parts.size() < 2 || parts.size() > 5 || !knownEmulator(parts[0])) return "";
  for (size_t i = 1; i < parts.size(); ++i) {
    std::string const & p = parts[i];
    if (p.empty() || p.size() > 120 || p[0] == '.' || p.back() == ' ' || p.back() == '.') return "";
    for (unsigned char c : p)
      if (c < 32 || strchr("\\:*?\"<>|", c)) return "";
  }
  std::string const & name = parts.back();
  if (endsWith(name, UPLOAD_SUFFIX)) return "";
  if (firmware && !endsWith(name, ".bin") && !endsWith(name, ".zip")) return "";
  return FIRMWARES_DIR "/" + relative;
}

static void walk(std::string const & dir, std::string const & rel, int depth,
                 std::function<void(std::string const &, std::string const &, struct stat const &)> const & f) {
  DIR * d = opendir(dir.c_str());
  if (!d) return;
  while (struct dirent * e = readdir(d)) {
    if (e->d_name[0] == '.') continue;
    std::string abs = dir + "/" + e->d_name, r = rel + "/" + e->d_name;
    struct stat st;
    if (stat(abs.c_str(), &st) != 0) continue;
    if (S_ISDIR(st.st_mode)) { if (depth < 3) walk(abs, r, depth + 1, f); }
    else f(abs, r, st);
  }
  closedir(d);
}

std::vector<FileInfo> listFirmwares(std::string const & emulator) {
  std::vector<FileInfo> out;
  if (!knownEmulator(emulator)) return out;
  walk(FIRMWARES_DIR "/" + emulator, emulator, 0, [&](std::string const &, std::string const & r, struct stat const & st) {
    if (!endsWith(r, UPLOAD_SUFFIX)) out.push_back({ r, (uint32_t)st.st_size, (int64_t)st.st_mtime });
  });
  std::sort(out.begin(), out.end(), [](FileInfo const & a, FileInfo const & b) { return a.path < b.path; });
  return out;
}

void removePartial(std::string const & emulator) {
  walk(FIRMWARES_DIR "/" + emulator, emulator, 0, [](std::string const & abs, std::string const & r, struct stat const &) {
    if (endsWith(r, UPLOAD_SUFFIX)) remove(abs.c_str());
  });
}

bool makeParents(std::string const & absolute) {
  for (size_t at = sizeof(FIRMWARES_DIR); (at = absolute.find('/', at)) != std::string::npos; ++at) {
    std::string dir = absolute.substr(0, at);
    struct stat st;
    if (stat(dir.c_str(), &st) == 0) { if (!S_ISDIR(st.st_mode)) return false; }
    else if (mkdir(dir.c_str(), 0777) != 0) return false;
  }
  return true;
}

void removeEmptyParents(std::string const & absolute) {
  std::string dir = absolute;
  for (;;) {
    dir = dir.substr(0, dir.rfind('/'));
    // the emulator folder itself stays
    if (dir.size() <= sizeof(FIRMWARES_DIR) || dir.find('/', sizeof(FIRMWARES_DIR)) == std::string::npos) return;
    if (rmdir(dir.c_str()) != 0) return;  // not empty
  }
}

Content checkContent(std::string const & absolute, std::string const & name) {
  if (endsWith(name, ".zip")) {
    std::vector<ZipEntry> entries;
    if (!zipEntries(absolute, entries)) return CONTENT_NOT_FIRMWARE;
    for (auto const & e : entries)
      if (zipSupported(e) && endsWith(e.name, ".bin")) return CONTENT_OK;
    return CONTENT_NO_BIN_IN_ZIP;
  }
  uint8_t head[4] = {0}, boot[1] = {0}, table[2] = {0};
  FILE * f = fopen(absolute.c_str(), "rb");
  if (!f) return CONTENT_NOT_FIRMWARE;
  bool ok = fread(head, 1, 4, f) == 4 && head[0] == 0xE9 && head[1] > 0 && head[1] <= 16;
  // merged image: bootloader at 0x1000 and partition table at 0x8000
  if (!ok && fseek(f, 0x1000, SEEK_SET) == 0 && fread(boot, 1, 1, f) == 1 && boot[0] == 0xE9 &&
      fseek(f, 0x8000, SEEK_SET) == 0 && fread(table, 1, 2, f) == 2 && table[0] == 0xAA && table[1] == 0x50)
    ok = true;
  fclose(f);
  return ok ? CONTENT_OK : CONTENT_NOT_FIRMWARE;
}

std::string urlDecode(std::string const & s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '+') out += ' ';
    else if (s[i] == '%' && i + 2 < s.size() && isxdigit((unsigned char)s[i + 1]) && isxdigit((unsigned char)s[i + 2])) {
      out += (char) strtol(s.substr(i + 1, 2).c_str(), nullptr, 16);
      i += 2;
    } else out += s[i];
  }
  return out;
}

std::string jsonString(std::string const & s) {
  std::string out = "\"";
  for (unsigned char c : s) {
    if (c == '"' || c == '\\') { out += '\\'; out += c; }
    else if (c < 32) { char t[8]; snprintf(t, sizeof(t), "\\u%04x", c); out += t; }
    else out += c;
  }
  return out + "\"";
}

bool checkApp(std::string const & path, AppInfo & info) {
  FILE * f = fopen(path.c_str(), "rb");
  if (!f) return false;
  uint8_t h[24 + 8 + 80];  // image header, first segment header, start of the app description
  bool ok = fread(h, 1, sizeof(h), f) == sizeof(h) && h[0] == 0xE9 && h[1] > 0 && h[1] <= 16 && h[23] == 1;
  uint32_t magic;
  memcpy(&magic, h + 32, 4);
  ok = ok && magic == 0xABCD5432;  // ESP_APP_DESC_MAGIC_WORD
  uint32_t pos = 24;
  for (int i = 0; ok && i < h[1]; ++i) {
    uint32_t seg[2];
    ok = fseek(f, pos, SEEK_SET) == 0 && fread(seg, 4, 2, f) == 2 && seg[1] < 0x400000;
    pos += 8 + seg[1];
  }
  // checksum byte at the end of a 16 byte boundary, then the digest
  uint32_t length = (pos / 16 + 1) * 16 + 32;
  Sha256 sha;
  // the web server task has a small stack: the buffer is reserved only while it runs
  const uint32_t BUF = 4096;
  uint8_t * buf = (uint8_t *) malloc(BUF), want[32], got[32];
  ok = ok && buf && fseek(f, 0, SEEK_SET) == 0;
  for (uint32_t done = 0; ok && done < length - 32; ) {
    uint32_t n = std::min<uint32_t>(BUF, length - 32 - done);
    ok = fread(buf, 1, n, f) == n;
    sha.update(buf, n);
    done += n;
  }
  free(buf);
  ok = ok && fread(want, 1, 32, f) == 32;
  fclose(f);
  if (!ok) return false;
  sha.final(got);
  if (memcmp(got, want, 32) != 0) return false;
  info.version = std::string((const char *) h + 32 + 16, strnlen((const char *) h + 32 + 16, 32));
  info.project = std::string((const char *) h + 32 + 48, strnlen((const char *) h + 32 + 48, 32));
  info.length = length;
  return true;
}

std::string decimal(int64_t n) {
  uint64_t u = n < 0 ? 0 - (uint64_t) n : (uint64_t) n;
  std::string s;
  do { s.insert(s.begin(), (char)('0' + u % 10)); u /= 10; } while (u);
  return n < 0 ? "-" + s : s;
}
