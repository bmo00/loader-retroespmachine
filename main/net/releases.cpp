#include "releases.h"
#include <stdlib.h>
#include <string.h>

// Paths kept (depth counts containers: the array of releases is 1):
//   [i].tag_name, [i].prerelease, [i].draft                     depth 2
//   [i].assets[j].name, .size, .digest, .browser_download_url   depth 4, inside the key "assets"

void ReleaseParser::open(char c) {
  bool array = c == '[';
  if (depth == 0) {
    if (!array) { failed = true; return; }
    started = true;
  }
  if (depth == 1 && !array) releases.push_back(Release());
  // an asset: an object inside the array "assets" of a release
  if (depth == 3 && !array && stack.size() >= 3 && stack[1].key == "assets" && !releases.empty())
    releases.back().assets.push_back(ReleaseAsset());
  if (!stack.empty()) stack.back().key = key;  // the key that holds this container
  stack.push_back({ array, "" });
  ++depth;
  key.clear();
  expectKey = !array;
}

void ReleaseParser::close() {
  if (stack.empty()) { failed = true; return; }
  stack.pop_back();
  --depth;
  key.clear();
  expectKey = false;
}

void ReleaseParser::value(std::string const & text, bool isString) {
  if (depth == 2 && !releases.empty()) {
    Release & r = releases.back();
    if (key == "tag_name" && isString) r.tag = text;
    else if (key == "prerelease") r.prerelease = text == "true";
    else if (key == "draft") r.draft = text == "true";
    else if (key == "published_at" && isString) r.published = text.substr(0, 10);
  } else if (depth == 4 && stack.size() >= 4 && stack[1].key == "assets" && !releases.empty() &&
             !releases.back().assets.empty()) {
    ReleaseAsset & a = releases.back().assets.back();
    if (key == "name" && isString) a.name = text;
    else if (key == "size" && !isString) a.size = strtoul(text.c_str(), nullptr, 10);
    else if (key == "digest" && isString && text.compare(0, 7, "sha256:") == 0) a.sha256 = text.substr(7);
    else if (key == "browser_download_url" && isString) a.url = text;
  }
}

static void utf8(std::string & s, unsigned c) {
  if (c < 0x80) s += (char) c;
  else if (c < 0x800) { s += (char)(0xC0 | c >> 6); s += (char)(0x80 | (c & 0x3F)); }
  else { s += (char)(0xE0 | c >> 12); s += (char)(0x80 | ((c >> 6) & 0x3F)); s += (char)(0x80 | (c & 0x3F)); }
}

void ReleaseParser::feed(const char * data, size_t length) {
  for (size_t i = 0; i < length && !failed; ++i) {
    char c = data[i];
    switch (state) {
      case STRING:
        if (c == '\\') state = ESCAPE;
        else if (c == '"') {
          state = IDLE;
          if (expectKey) key = token;
          else value(token, true);
        } else if (token.size() < 512) token += c;  // long texts (release notes) are not needed whole
        break;
      case ESCAPE: {
        static const char FROM[] = "\"\\/bfnrt", TO[] = "\"\\/\b\f\n\r\t";
        const char * p = strchr(FROM, c);
        if (c == 'u') { state = UNICODE; unicodeLeft = 4; unicode = 0; break; }
        if (p && token.size() < 512) token += TO[p - FROM];
        state = STRING;
        break;
      }
      case UNICODE: {
        unsigned d = c >= '0' && c <= '9' ? c - '0' : (c | 32) >= 'a' && (c | 32) <= 'f' ? (c | 32) - 'a' + 10 : 16;
        if (d > 15) { failed = true; break; }
        unicode = unicode * 16 + d;
        if (--unicodeLeft == 0) { if (token.size() < 512) utf8(token, unicode); state = STRING; }
        break;
      }
      case SCALAR:
        if (strchr(",]} \t\r\n", c)) {
          state = IDLE;
          value(token, false);
          --i;  // the delimiter is handled as structure
        } else if (token.size() < 64) token += c;
        break;
      case IDLE:
        if (c == '"') { state = STRING; token.clear(); }
        else if (c == '{' || c == '[') open(c);
        else if (c == '}' || c == ']') close();
        else if (c == ':') expectKey = false;
        else if (c == ',') { if (!stack.empty() && !stack.back().array) { expectKey = true; key.clear(); } }
        else if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {}
        else { state = SCALAR; token.assign(1, c); }
        break;
    }
  }
}
