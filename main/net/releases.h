// Releases of a GitHub repository, read from the JSON of GET /repos/<owner>/<repo>/releases as it
// arrives, a piece at a time: the answer can be bigger than the memory left (release notes).
// Only the fields the loader uses are kept. Plain C++, tested on the PC (tests/).
#pragma once
#include <stdint.h>
#include <string>
#include <vector>

struct ReleaseAsset {
  std::string name;
  uint32_t size = 0;
  std::string sha256;  // hex, from "digest": "sha256:..."; empty for older releases
  std::string url;     // browser_download_url
};

struct Release {
  std::string tag;
  std::string published;  // date, "2026-03-01"
  bool prerelease = false, draft = false;
  std::vector<ReleaseAsset> assets;
};

class ReleaseParser {
public:
  void feed(const char * data, size_t length);
  bool ok() const { return !failed && depth == 0 && started; }  // a whole array was read
  std::vector<Release> releases;

private:
  void value(std::string const & text, bool isString);  // a scalar at the current place
  void open(char c);
  void close();
  // where the parser is: one entry per open container
  struct Level { bool array; std::string key; };
  std::vector<Level> stack;
  int depth = 0;
  bool started = false, failed = false;
  // token being read
  enum { IDLE, STRING, ESCAPE, UNICODE, SCALAR } state = IDLE;
  std::string token;
  int unicodeLeft = 0;
  unsigned unicode = 0;
  std::string key;          // last key read in the current object
  bool expectKey = false;   // in an object, before the ':'
};
