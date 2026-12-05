// Firmware files on the card as the web page sees them: paths relative to /.loader/firmwares,
// "<emulator>/<up to 3 folders>/<name>". Plain C++ and stdio, tested on the PC (tests/).
#pragma once
#include <stdint.h>
#include <string>
#include <vector>

static const char * const EMULATOR_KEYS[] = { "espectrum", "cpcesp", "mspx" };  // as in catalog.cpp
static const int EMULATOR_KEY_COUNT = 3;

#define UPLOAD_SUFFIX ".upload"  // file being received; renamed when complete and checked

struct FileInfo { std::string path; uint32_t size; int64_t time; };

// Absolute path of a relative one, or empty if it is not allowed: unknown emulator, "." or ".."
// or hidden parts, more than 3 folders, characters FAT does not take. firmware: the name must
// end in .bin or .zip.
std::string firmwarePath(std::string const & relative, bool firmware);
// files of an emulator, folders included, sorted by path; hidden and partial files are left out
std::vector<FileInfo> listFirmwares(std::string const & emulator);
// creates the folders of a path
bool makeParents(std::string const & absolute);
// removes the empty folders of a path, up to the emulator folder
void removeEmptyParents(std::string const & absolute);
// deletes the partial files of an interrupted upload
void removePartial(std::string const & emulator);

enum Content { CONTENT_OK, CONTENT_NOT_FIRMWARE, CONTENT_NO_BIN_IN_ZIP };
// a .bin must be an app image (bare or merged); a .zip must hold a .bin the loader can read
Content checkContent(std::string const & absolute, std::string const & name);

// An app image as ESP-IDF builds it (header, segments, padding, SHA-256 appended), checked whole.
struct AppInfo { std::string project, version; uint32_t length = 0; };
bool checkApp(std::string const & path, AppInfo & info);

std::string urlDecode(std::string const & s);
std::string jsonString(std::string const & s);  // quoted and escaped
// 64 bit numbers as text: the printf of newlib-nano (std::to_string) has no %lld
std::string decimal(int64_t n);
