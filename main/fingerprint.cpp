#include "fingerprint.h"
#include <new>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

static const DbEntry DB[] = {
#include "firmware_db.inc"
};

#define CACHE CACHE_DIR "/sha256.cache"

// ---- SHA-256 (FIPS 180-4)
const DbEntry * dbFind(const uint8_t sha[32]) {
  for (auto const & e : DB)
    if (memcmp(e.sha, sha, 32) == 0) return &e;
  return nullptr;
}

void classify(Version const & v, const uint8_t sha[32]) {
  std::string emulator = emulatorKey(v.id);
  const DbEntry * e = dbFind(sha);
  v.dbVersion = nullptr;
  if (e && emulator == e->emulator) {
    v.check = e->official ? CHECK_OFFICIAL : CHECK_KNOWN;
    v.dbVersion = e->version;
    return;
  }
  // a file in the wrong folder, or one whose name gives a version the database knows otherwise
  bool named = e != nullptr;
  for (auto const & d : DB)
    if (emulator == d.emulator && v.version == d.version) named = true;
  v.check = named ? CHECK_MISMATCH : CHECK_UNKNOWN;
}

// ---- cache: one line per file, "<size> <mtime> <sha256> <path>"; later lines win
static bool stamp(std::string const & path, unsigned long & size, unsigned long & mtime) {
  struct stat st;
  if (stat(path.c_str(), &st) != 0) return false;
  size = st.st_size; mtime = st.st_mtime;
  return true;
}

static bool fromHex(const char * s, uint8_t out[32]) {
  for (int i = 0; i < 32; ++i) {
    unsigned int b;
    if (sscanf(s + i * 2, "%2x", &b) != 1) return false;
    out[i] = b;
  }
  return true;
}

// texts that tell what an image needs
static const struct { const char * text; int feature; } MARKS[] = {
  { "Failed to init external RAM!", FEATURE_NEEDS_PSRAM },
  { "MCP23017", FEATURE_MCP_KEYBOARD },
};

void loadFingerprints(std::vector<Emulator> & list) {
  FILE * f = fopen(CACHE, "rb");
  if (!f) return;
  char line[400];
  while (fgets(line, sizeof(line), f)) {
    unsigned long size, mtime;
    char hex[65];
    int used = 0, features = 0;
    if (sscanf(line, "%lu %lu %64s %d %n", &size, &mtime, hex, &features, &used) != 4 || !used) continue;
    std::string path = line + used;
    while (!path.empty() && (path.back() == '\n' || path.back() == '\r')) path.pop_back();
    uint8_t sha[32];
    if (!fromHex(hex, sha)) continue;
    for (auto & m : list)
      for (auto & v : m.versions) {
        unsigned long s, t;
        if (v.key() == path && stamp(v.path, s, t) && s == size && t == mtime) { classify(v, sha); v.features = features; }
      }
  }
  fclose(f);
}

static void remember(Version const & v, const uint8_t sha[32], int features) {
  unsigned long size, mtime;
  if (!stamp(v.path, size, mtime)) return;
  mkdir(LOADER_DIR, 0777);
  mkdir(CACHE_DIR, 0777);
  FILE * f = fopen(CACHE, "ab");
  if (!f) return;
  fprintf(f, "%lu %lu ", size, mtime);
  for (int i = 0; i < 32; ++i) fprintf(f, "%02x", sha[i]);
  fprintf(f, " %d %s\n", features, v.key().c_str());
  fclose(f);
}

// ---- worker
bool FingerprintWorker::idle(std::vector<Emulator> const & list) const {
  if (current) return false;
  for (auto const & m : list)
    for (auto const & v : m.versions)
      if (v.check == CHECK_PENDING || v.features < 0) return false;
  return true;
}

// texts looked for may span two pieces: the end of a piece stays before the next one
static const size_t TAIL = 32, PIECE = 4096;

void FingerprintWorker::stop() {
  file.close();
  current = nullptr;
  delete[] buffer;
  buffer = nullptr;
}

Version const * FingerprintWorker::step(std::vector<Emulator> const & list, Version const * preferred, size_t budget) {
  if (!current) {
    auto pending = [](Version const & v) { return v.check == CHECK_PENDING || v.features < 0; };
    if (preferred && pending(*preferred)) current = preferred;
    for (auto const & m : list)
      for (auto const & v : m.versions)
        if (!current && pending(v)) current = &v;
    if (!current) return nullptr;
    sha = Sha256();
    offset = 0;
    found = 0;
    tailLength = 0;
    buffer = new (std::nothrow) uint8_t[TAIL + PIECE];
    if (!buffer) { current = nullptr; return nullptr; }  // no memory now: tried again in a later step
    if (!file.open(current->path, current->entry)) {
      delete[] buffer;
      buffer = nullptr;
      current->check = CHECK_UNKNOWN;
      current->features = 0;
      current = nullptr;
      return nullptr;
    }
  }
  // the digest is of the .bin, also when it is inside a zip
  size_t done = 0;
  bool error = false;
  while (done < budget && offset < file.size()) {
    uint32_t n = file.size() - offset < PIECE ? file.size() - offset : PIECE;
    uint8_t * piece = buffer + tailLength;  // read right after the end of the previous piece
    if (!file.read(offset, piece, n)) { error = true; break; }
    sha.update(piece, n);
    // the texts, also when one is split between two pieces
    uint8_t * joined = buffer;
    size_t total = tailLength + n;
    for (auto const & m : MARKS) {
      size_t len = strlen(m.text);
      if (found & m.feature) continue;
      for (size_t i = 0; i + len <= total; ++i)
        if (joined[i] == (uint8_t) m.text[0] && memcmp(joined + i, m.text, len) == 0) { found |= m.feature; break; }
    }
    tailLength = total < TAIL ? total : TAIL;
    memmove(buffer, joined + total - tailLength, tailLength);
    offset += n;
    done += n;
  }
  if (!error && offset < file.size()) return nullptr;  // more to read
  Version const * v = current;
  stop();
  if (error) { v->check = CHECK_UNKNOWN; v->features = 0; return v; }
  uint8_t digest[32];
  sha.final(digest);
  classify(*v, digest);
  v->features = found;
  remember(*v, digest, found);
  return v;
}
