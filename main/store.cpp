#include "store.h"
#include <new>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>

#define BLOCK 4096
// the block of a copy, only while it is read or written: its memory is free the rest of the time
struct Block {
  uint8_t * data = new (std::nothrow) uint8_t[BLOCK];
  ~Block() { delete[] data; }
};

static bool readSum(std::string const & path, Sum & sum);

#ifdef ESP_PLATFORM
#include "esp_rom_crc.h"
// the ESP32 has it in ROM: no table in RAM
uint32_t crc32Update(uint32_t crc, const void * data, size_t len) {
  return esp_rom_crc32_le(crc, (const uint8_t *) data, len);
}
#else
uint32_t crc32Update(uint32_t crc, const void * data, size_t len) {
  static uint32_t table[256];
  if (!table[1])
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = c & 1 ? 0xEDB88320u ^ (c >> 1) : c >> 1;
      table[i] = c;
    }
  const uint8_t * p = (const uint8_t *) data;
  crc = ~crc;
  while (len--) crc = table[(crc ^ *p++) & 0xFF] ^ (crc >> 8);
  return ~crc;
}
#endif

static bool exists(std::string const & path) { struct stat st; return stat(path.c_str(), &st) == 0; }

static bool sumFile(std::string const & path, Sum & sum, Progress const * progress, uint32_t expected, int from = 70) {
  Block b;
  uint8_t * block = b.data;
  FILE * f = block ? fopen(path.c_str(), "rb") : nullptr;
  if (!f) return false;
  sum.size = 0; sum.crc = 0;
  size_t r; int shown = -1;
  while ((r = fread(block, 1, BLOCK, f)) > 0) {
    sum.crc = crc32Update(sum.crc, block, r);
    sum.size += r;
    if (progress && expected) {
      int pc = from + (int)((uint64_t)sum.size * (100 - from) / expected);
      if (pc != shown && pc <= 100) (*progress)(shown = pc);
    }
  }
  bool ok = !ferror(f);
  fclose(f);
  return ok;
}

bool fileSum(std::string const & path, Sum & sum) { return sumFile(path, sum, nullptr, 0); }

static bool readSum(std::string const & path, Sum & sum) {
  FILE * f = fopen((path + ".crc").c_str(), "rb");
  if (!f) return false;
  unsigned long size = 0, crc = 0;
  bool ok = fscanf(f, "%lu %lx", &size, &crc) == 2;
  fclose(f);
  sum.size = size; sum.crc = crc;
  return ok;
}

static bool writeSum(std::string const & path, Sum const & sum) {
  FILE * f = fopen((path + ".crc").c_str(), "wb");
  if (!f) return false;
  bool ok = fprintf(f, "%lu %08lx\n", (unsigned long)sum.size, (unsigned long)sum.crc) > 0;
  return (fclose(f) == 0) && ok;
}

static bool valid(std::string const & path, uint32_t expectedSize, Sum & actual) {
  if (!fileSum(path, actual) || actual.size == 0) return false;
  if (expectedSize && actual.size != expectedSize) return false;
  if (!exists(path + ".crc")) return true;  // written before checksums existed
  Sum stored;
  return readSum(path, stored) && stored == actual;
}

static void removeCopy(std::string const & path) {
  remove(path.c_str());
  remove((path + ".crc").c_str());
}

// FAT cannot rename over an existing file
static bool move(std::string const & from, std::string const & to) {
  remove(to.c_str());
  return rename(from.c_str(), to.c_str()) == 0;
}

SaveResult storeSave(std::string const & path, uint32_t size, Reader const & read,
                     bool keepPrevious, Progress const & progress) {
  std::string tmp = path + ".tmp", prev = path + ".prev";
  int shown = -1;
  Block b;
  uint8_t * block = b.data;
  if (!block) return SAVE_SOURCE_ERROR;

  // reading the source is cheap compared with writing the card: skip copies that did not change
  Sum wanted = { size, 0 };
  for (uint32_t o = 0; o < size; o += BLOCK) {
    uint32_t n = size - o < BLOCK ? size - o : BLOCK;
    if (!read(o, block, n)) return SAVE_SOURCE_ERROR;
    wanted.crc = crc32Update(wanted.crc, block, n);
    int pc = (int)((uint64_t)(o + n) * 20 / size);
    if (pc != shown) progress(shown = pc);
  }
  Sum stored, actual;
  if (readSum(path, stored) && stored == wanted && sumFile(path, actual, &progress, size, 20) && actual == wanted) {
    progress(100);
    return SAVE_UNCHANGED;
  }

  FILE * f = fopen(tmp.c_str(), "wb");
  if (!f) return SAVE_WRITE_ERROR;
  SaveResult result = SAVE_OK;
  Sum again = { size, 0 };
  for (uint32_t o = 0; result == SAVE_OK && o < size; o += BLOCK) {
    uint32_t n = size - o < BLOCK ? size - o : BLOCK;
    if (!read(o, block, n)) result = SAVE_SOURCE_ERROR;
    else {
      again.crc = crc32Update(again.crc, block, n);
      if (fwrite(block, 1, n, f) != n) result = SAVE_WRITE_ERROR;
    }
    int pc = 20 + (int)((uint64_t)(o + n) * 50 / size);
    if (pc != shown) progress(shown = pc);
  }
  if (fclose(f) != 0 && result == SAVE_OK) result = SAVE_WRITE_ERROR;
  if (result == SAVE_OK && !(again == wanted)) result = SAVE_SOURCE_ERROR;  // the source changed meanwhile
  // read back from the card
  Sum written;
  if (result == SAVE_OK && (!sumFile(tmp, written, &progress, size) || !(written == wanted)))
    result = SAVE_VERIFY_ERROR;
  if (result == SAVE_OK && !writeSum(tmp, wanted)) result = SAVE_WRITE_ERROR;
  if (result != SAVE_OK) { removeCopy(tmp); return result; }

  Sum current;
  if (exists(path)) {
    if (!valid(path, 0, current)) removeCopy(path);        // never push a damaged copy over a good one
    else if (current == wanted) {                          // unchanged: keep the previous copy as it is
      bool ok = move(tmp + ".crc", path + ".crc");
      remove(tmp.c_str());
      return ok ? SAVE_OK : SAVE_WRITE_ERROR;
    } else if (keepPrevious) {
      removeCopy(prev);
      if (exists(path + ".crc") ? !move(path + ".crc", prev + ".crc") : !writeSum(prev, current)) return SAVE_WRITE_ERROR;
      if (!move(path, prev)) return SAVE_WRITE_ERROR;
    } else removeCopy(path);
  }
  return move(tmp + ".crc", path + ".crc") && move(tmp, path) ? SAVE_OK : SAVE_WRITE_ERROR;
}

Found storeFind(std::string const & path, uint32_t expectedSize, std::string & chosen, Sum & sum) {
  std::string prev = path + ".prev";
  if (valid(path, expectedSize, sum))  { chosen = path; return FOUND_CURRENT; }
  if (valid(prev, expectedSize, sum))  { chosen = prev; return FOUND_PREVIOUS; }
  return exists(path) || exists(prev) ? FOUND_DAMAGED : FOUND_NONE;
}
