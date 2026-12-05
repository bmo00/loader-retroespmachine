// Firmware catalogue built from the files on the card, one folder per emulator:
//   /.loader/firmwares/espectrum/ESPectrum.1.5.rc2.1.bin
//   /.loader/firmwares/cpcesp/CPCESP 0.84.1 alpha.bin
//   /.loader/firmwares/mspx/MSPX.0.27.683.alpha.bin
// Zip files are read too: each .bin inside one is a version, named after that .bin.
// Subfolders (Releases, Prereleases...) are read too, up to three levels; other extensions (.upg)
// are ignored and any other folder gets its own entry.
#pragma once
#include <string>
#include <vector>
#include "versions.h"

#ifndef SD_ROOT
#define SD_ROOT "/sd"
#endif
// Folders of the loader on the card:
//   firmwares/<emulator>/           images, copied by the user
//   settings/<emulator>/<version>/  settings saved for each version; settings/<emulator>/ also holds
//                                   "last", "selected" and, for cpcesp, "arch"
//   cache/                          fingerprints and compatibility, rebuilt when missing
#define LOADER_DIR    SD_ROOT "/.loader"
#define FIRMWARES_DIR LOADER_DIR "/firmwares"
#define SETTINGS_DIR  LOADER_DIR "/settings"
#define CACHE_DIR     LOADER_DIR "/cache"
// a new version of the loader, checked and left there by the WiFi mode (or copied by hand): the
// menu installs it at its next start (swap.h, updateLoader)
#define UPDATE_BIN    LOADER_DIR "/update.bin"
#define NETWORK_START LOADER_DIR "/network.start"  // go to the WiFi mode once the update is installed
#define LOADER_PROJECT  "esp32-loader"             // project name in the app description
// first version with one app for the menu and the WiFi mode in a 1856 KB partition: older ones are
// for another partition table and are never installed
#define LOADER_MIN_VERSION "1.4.0"

// kind of release, from the version text: "alpha", "beta", "pr"/"pre" (prerelease), "rc"
// (release candidate); nothing of that is a stable release. The order is the sort order.
enum Stage { STAGE_ALPHA, STAGE_BETA, STAGE_PRERELEASE, STAGE_RC, STAGE_STABLE, STAGE_COUNT };

// fingerprint check (see fingerprint.h); PENDING until computed or when checks are off
enum Check { CHECK_PENDING, CHECK_UNKNOWN, CHECK_KNOWN, CHECK_OFFICIAL, CHECK_MISMATCH };

struct Version {
  std::string id;       // "<emulator>/<file name without .bin>"; also its data folder
  std::string version;  // text shown to the user
  std::string path;     // full path of the file (.bin or .zip)
  signed char stage;    // Stage
  mutable signed char compat;  // cache of isCompatible(): -1 not read yet
  mutable signed char check;   // Check
  mutable const char * dbVersion;  // version name from the fingerprint database, or nullptr
  std::string entry;    // name of the .bin inside the zip; empty for a plain .bin
  mutable signed char features;  // FEATURE_* found in the image; -1 not read yet (fingerprint.h)
  // identifies the image in the caches: the path, plus the entry for zips
  std::string key() const { return entry.empty() ? path : path + "#" + entry; }
  // what the menu shows and what decides emulator-specific behaviour
  std::string shown() const { return dbVersion ? std::string(dbVersion) : version; }
};

struct Emulator {
  std::string key;      // "espectrum", "cpcesp", "mspx" or the stem of an unknown file
  std::string title;
  std::string system;
  std::vector<Version> versions;  // newest first
};

std::vector<Emulator> scanCatalog();
// false for old images that need SPIFFS; reads the file the first time (see saveCompatCache)
bool isCompatible(Version const & v);

// What an image needs, found in its text while its fingerprint is computed (fingerprint.h)
enum { FEATURE_NEEDS_PSRAM = 1,   // stops at start-up without PSRAM ("Failed to init external RAM!")
       FEATURE_MCP_KEYBOARD = 2 };  // reads the membrane keyboard of the ESPectrum+ ("MCP23017")

// the board the loader runs on, as far as images care (set at start-up)
// psramKB -1: not known; zxBoard: ESPectrum or ESPectrum+ (membrane, no second PS/2 port)
struct HostBoard { int psramKB = -1; bool espectrumPlus = false; bool zxBoard = false; };
extern HostBoard hostBoard;

// Why a version cannot run on this board, or only partly
enum Problem { PROBLEM_NONE,
               PROBLEM_LAYOUT,     // old partition layout with SPIFFS: not flashed
               PROBLEM_PSRAM,      // needs PSRAM and the board has none: not flashed
               PROBLEM_KEYBOARD }; // ESPectrum+ and the image does not read its keyboard: PS/2 only
Problem problem(Version const & v);
inline bool bootable(Version const & v) { Problem p = problem(v); return p == PROBLEM_NONE || p == PROBLEM_KEYBOARD; }
// stores the answers on the card, if any file had to be read
void saveCompatCache(std::vector<Emulator> const & list);
std::string emulatorKey(std::string const & id);
// creates /.loader/firmwares and one folder per known emulator, if missing
void createFolders();
// version text of an id, "espectrum/ESPectrum.1.4.15" -> "1.4.15"
std::string versionOfId(std::string const & id);
// newest compatible stable version, or the newest one
int defaultVersion(Emulator const & e);
