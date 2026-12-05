// What the GitHub releases offer: for each release, the file the loader can use and its version,
// and how it compares with what the board has. Plain C++, tested on the PC (tests/).
//   loader repository (update_repo): loader-<version>.bin -> the loader (menu and WiFi mode in one
//                                    app; the loader-update- and network- files of the versions
//                                    before 1.4.0 are for another partition table: not offered)
//   emulator repositories:           the .bin and .zip files named after the emulator (not
//                                    firmware.upg or firmware.bin, the emulator's own update), version
//                                    from the name: "ESPectrum.1.4.15.bin" -> 1.4.15
#pragma once
#include <stdint.h>
#include <set>
#include <string>
#include <vector>
#include "releases.h"

enum Target { TARGET_LOADER, TARGET_ESPECTRUM, TARGET_CPCESP, TARGET_MSPX, TARGET_COUNT };
static const char * const TARGET_KEY[TARGET_COUNT] = { "loader", "espectrum", "cpcesp", "mspx" };

enum OfferState {
  OFFER_NEW,        // newer than the loader running / not on the card
  OFFER_ON_CARD,    // an emulator file with that name is on the card already
  OFFER_INSTALLED,  // the same version as the loader running
  OFFER_OLDER,      // older than the loader running
};
static const char * const OFFER_STATE_KEY[] = { "new", "on_card", "installed", "older" };

struct Offer {
  Target target;
  std::string repo, tag, version, asset, sha256, published;  // the address: offerUrl()
  uint32_t size = 0;
  bool prerelease = false;
  OfferState state = OFFER_NEW;
};

// What the board has, to give each offer its state
struct Installed {
  std::string loader;                            // version running
  std::set<std::string> files[TARGET_COUNT];     // emulator file names on the card, lower case
};

// The offers of one repository, newest first. emulator: TARGET_ESPECTRUM... or TARGET_LOADER for
// the loader repository. Drafts are skipped, and
// prereleases unless 'prereleases'.
std::vector<Offer> offersOf(std::string const & repo, Target emulator, std::vector<Release> const & releases,
                            bool prereleases, Installed const & have);

// version of an emulator file: its name without the emulator name and the extension
std::string versionOfAsset(std::string const & name, const char * emulator);

// download address of an offer: https://github.com/<repo>/releases/download/<tag>/<file>
std::string offerUrl(Offer const & o);
