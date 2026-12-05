#include "offers.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include "versions.h"

static std::string lower(std::string s) {
  for (auto & c : s) c = tolower((unsigned char) c);
  return s;
}

static bool endsWith(std::string const & s, const char * end) {
  size_t n = strlen(end);
  return s.size() >= n && strcasecmp(s.c_str() + s.size() - n, end) == 0;
}

std::string versionOfAsset(std::string const & name, const char * emulator) {
  std::string stem = name.substr(0, name.rfind('.'));
  size_t n = strlen(emulator);
  if (stem.size() > n && strncasecmp(stem.c_str(), emulator, n) == 0) {
    if (strchr("-_. ", stem[n])) return stem.substr(n + 1);
    if (isdigit((unsigned char) stem[n])) return stem.substr(n);  // "ESPectrum1.0rc1"
  }
  return stem;
}

static OfferState againstRunning(std::string const & version, std::string const & running) {
  if (running.empty()) return OFFER_NEW;
  int c = compareVersions(version, running);
  return c > 0 ? OFFER_NEW : c == 0 ? OFFER_INSTALLED : OFFER_OLDER;
}

std::vector<Offer> offersOf(std::string const & repo, Target emulator, std::vector<Release> const & releases,
                            bool prereleases, Installed const & have) {
  std::vector<Offer> out;
  for (auto const & r : releases) {
    if (r.draft || (r.prerelease && !prereleases)) continue;
    for (auto const & a : r.assets) {
      Offer o;
      o.repo = repo; o.tag = r.tag; o.asset = a.name; o.sha256 = a.sha256;
      o.published = r.published; o.size = a.size; o.prerelease = r.prerelease;
      if (emulator == TARGET_LOADER) {
        // loader-<version>.bin: the version starts with a digit (not loader-full- or loader-update-)
        static const char PREFIX[] = "loader-";
        size_t n = sizeof(PREFIX) - 1;
        if (strncmp(a.name.c_str(), PREFIX, n) != 0 || !endsWith(a.name, ".bin") || !isdigit((unsigned char) a.name[n])) continue;
        o.target = TARGET_LOADER;
        o.version = a.name.substr(n, a.name.size() - n - 4);
        o.state = againstRunning(o.version, have.loader);
      } else {
        // the images of the emulator: its name first (not firmware.upg or firmware.bin, its own update)
        if ((!endsWith(a.name, ".bin") && !endsWith(a.name, ".zip")) ||
            strncasecmp(a.name.c_str(), TARGET_KEY[emulator], strlen(TARGET_KEY[emulator])) != 0) continue;
        o.target = emulator;
        o.version = versionOfAsset(a.name, TARGET_KEY[emulator]);
        o.state = have.files[emulator].count(lower(a.name)) ? OFFER_ON_CARD : OFFER_NEW;
      }
      out.push_back(o);
    }
  }
  return out;
}

static std::string escaped(std::string const & s) {
  // tags and file names are simple, but a space or '+' must not break the address
  std::string out;
  for (unsigned char c : s) {
    if (isalnum(c) || strchr("-._~", c)) out += (char) c;
    else { char t[4]; snprintf(t, sizeof(t), "%%%02X", c); out += t; }
  }
  return out;
}

std::string offerUrl(Offer const & o) {
  return "https://github.com/" + o.repo + "/releases/download/" + escaped(o.tag) + "/" + escaped(o.asset);
}
