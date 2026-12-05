// Firmware fingerprints: SHA-256 of each .bin compared with a database built into the loader
// (tools/firmware_db.csv), and what each image needs (FEATURE_*, catalog.h), found in its text in
// the same read. The results are cached on the card, and the work is done in small steps while
// the menu waits for keys. Plain C++, tested on the PC (tests/).
#pragma once
#include <stdint.h>
#include <string>
#include <vector>
#include "catalog.h"
#include "binfile.h"
#include "sha256.h"

struct DbEntry {
  uint8_t sha[32];
  const char * emulator;
  const char * version;
  bool official;  // same file as the official download
};

const DbEntry * dbFind(const uint8_t sha[32]);

// Sets check and dbVersion of a version from its digest
void classify(Version const & v, const uint8_t sha[32]);

// Applies the cached digests of files that did not change since
void loadFingerprints(std::vector<Emulator> & list);

// Computes pending digests a piece at a time: the preferred version first, then the rest.
class FingerprintWorker {
public:
  FingerprintWorker() = default;
  FingerprintWorker(FingerprintWorker const &) = delete;
  FingerprintWorker & operator=(FingerprintWorker const &) = delete;
  ~FingerprintWorker() { stop(); }
  // Works for about 'budget' bytes. Returns the version finished in this step, or nullptr.
  Version const * step(std::vector<Emulator> const & list, Version const * preferred, size_t budget = 32768);
  bool idle(std::vector<Emulator> const & list) const;  // nothing left to do
  void stop();  // closes the open file (before flashing)
private:
  Version const * current = nullptr;
  BinFile file;
  uint32_t offset = 0;
  Sha256 sha;
  int found = 0;           // FEATURE_* seen so far
  size_t tailLength = 0;   // end of the previous piece, kept at the start of the buffer
  uint8_t * buffer = nullptr;  // only while a file is hashed: tail, then the piece read
};
