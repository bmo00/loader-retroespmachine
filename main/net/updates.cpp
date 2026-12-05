#include "updates.h"
#include <ctype.h>
#include <stdio.h>
#include <algorithm>
#include <mutex>
#include "esp_ota_ops.h"
#include "esp_heap_caps.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "binfile.h"
#include "catalog.h"
#include "files.h"
#include "github.h"
#include "logger.h"
#include "sha256.h"
#include "update.h"
#include "web.h"

static std::mutex lock;
static UpdateSettings settings;
static ScanResult result;
static volatile ScanState state = SCAN_NONE;
static std::vector<ScanStep> steps;
static HttpsStats * live = nullptr;  // of the request running, for its bytes

std::vector<ScanStep> updatesSteps() {
  std::lock_guard<std::mutex> g(lock);
  std::vector<ScanStep> s = steps;
  for (auto & x : s) if (x.state == STEP_WORKING && live) x.bytes = live->bytes;
  return s;
}

static void setStep(size_t i, StepState st, int offers = 0, int fresh = 0) {
  std::lock_guard<std::mutex> g(lock);
  if (i >= steps.size()) return;
  steps[i].state = st;
  steps[i].offers = offers;
  steps[i].fresh = fresh;
  if (live) steps[i].bytes = live->bytes;
}

void updatesConfigure(UpdateSettings const & s) { settings = s; }

ScanState updatesState() { return state; }

void updatesSummary(uint32_t & serial, int & fresh) {
  std::lock_guard<std::mutex> g(lock);
  serial = result.serial;
  fresh = result.fresh;
}

ScanResult updatesResult() {
  std::lock_guard<std::mutex> g(lock);
  return result;
}

static std::string lower(std::string s) {
  for (auto & c : s) c = tolower((unsigned char) c);
  return s;
}

// what the board has: versions running and emulator files on the card (zip entries too)
static Installed installed() {
  Installed h;
  h.loader = esp_ota_get_app_description()->version;
  cardLock();
  for (int e = 0; e < 3; ++e) {
    std::set<std::string> & names = h.files[TARGET_ESPECTRUM + e];
    for (auto const & f : listFirmwares(EMULATOR_KEYS[e])) {
      std::string name = f.path.substr(f.path.rfind('/') + 1);
      names.insert(lower(name));
      std::vector<ZipEntry> entries;
      if (name.size() > 4 && lower(name.substr(name.size() - 4)) == ".zip" && zipEntries(FIRMWARES_DIR "/" + f.path, entries))
        for (auto const & z : entries) names.insert(lower(z.name.substr(z.name.rfind('/') + 1)));
    }
  }
  cardUnlock();
  return h;
}

static void scan() {
  ScanResult r;
  struct { std::string repo; Target kind; } sources[] = {
    { settings.loaderRepo, TARGET_LOADER },
    { settings.emulatorRepo[0], TARGET_ESPECTRUM },
    { settings.emulatorRepo[1], TARGET_CPCESP },
    { settings.emulatorRepo[2], TARGET_MSPX },
  };
  {
    // the last result goes now: its memory is for TLS (a search running offers nothing)
    std::lock_guard<std::mutex> g(lock);
    uint32_t serial = result.serial;
    result = ScanResult();
    result.serial = serial;
    steps.clear();
    ScanStep clock;
    clock.kind = TARGET_COUNT;
    clock.repo = "pool.ntp.org";
    steps.push_back(clock);
    for (auto const & s : sources)
      if (!s.repo.empty()) { ScanStep x; x.kind = s.kind; x.repo = s.repo; steps.push_back(x); }
  }
  setStep(0, STEP_WORKING);
  Installed have = installed();
  if (!githubClock(15000)) {
    r.errors.push_back("clock: no answer from pool.ntp.org");
    setStep(0, STEP_FAILED);
  } else {
    setStep(0, STEP_DONE);
    size_t step = 0;
    for (auto const & s : sources) {
      if (s.repo.empty()) continue;
      ++step;
      std::vector<Release> releases;
      HttpsStats stats;
      std::string err;
      { std::lock_guard<std::mutex> g(lock); live = &stats; }
      setStep(step, STEP_WORKING);
      bool ok = githubReleases(s.repo, 10, releases, stats, err);
      if (!ok) {
        setStep(step, STEP_FAILED);
        { std::lock_guard<std::mutex> g(lock); live = nullptr; }
        r.errors.push_back(s.repo + ": " + err);
        LOG("versions: %s failed, %s", s.repo.c_str(), err.c_str());
        continue;
      }
      // prereleases too with update_channel=prerelease, or when the board runs one already (a beta)
      bool pre = settings.prereleases || have.loader.find('-') != std::string::npos;
      std::vector<Offer> o = offersOf(s.repo, s.kind, releases, pre, have);
      int fresh = 0;
      for (auto const & x : o) if (x.state == OFFER_NEW) ++fresh;
      setStep(step, STEP_DONE, o.size(), fresh);
      { std::lock_guard<std::mutex> g(lock); live = nullptr; }
      LOG("versions: %s, %d releases, %d files, lowest free %u", s.repo.c_str(), (int) releases.size(), (int) o.size(),
          (unsigned) stats.lowestFree);
      r.offers.insert(r.offers.end(), o.begin(), o.end());
    }
  }
  // loader and WiFi mode first, then the emulators, as in TARGET order; newest first in each
  std::stable_sort(r.offers.begin(), r.offers.end(), [](Offer const & a, Offer const & b) { return a.target < b.target; });
  for (auto const & o : r.offers) if (o.state == OFFER_NEW) ++r.fresh;
  std::lock_guard<std::mutex> g(lock);
  r.serial = result.serial + 1;
  result = r;
}

static void scanTask(void *) {
  runWithTlsStack([] { scan(); });
  state = SCAN_DONE;
  vTaskDelete(nullptr);
}

void updatesScan() {
  if (state == SCAN_RUNNING) return;
  state = SCAN_RUNNING;
  if (xTaskCreatePinnedToCore(scanTask, "versions", 3072, nullptr, 4, nullptr, 0) != pdPASS) state = SCAN_DONE;
}

GetResult updatesGet(size_t index, std::function<void(uint32_t, uint32_t)> const & progress, std::string & error) {
  Offer o;
  {
    std::lock_guard<std::mutex> g(lock);
    if (index >= result.offers.size()) { error = "no such offer"; return GET_FAILED; }
    o = result.offers[index];
  }
  bool emulator = o.target >= TARGET_ESPECTRUM;
  std::string dest = emulator ? std::string(FIRMWARES_DIR "/") + TARGET_KEY[o.target] + "/" + o.asset : "";
  std::string part = emulator ? dest + UPLOAD_SUFFIX : std::string(LOADER_DIR "/update" UPLOAD_SUFFIX);
  if (emulator && firmwarePath(std::string(TARGET_KEY[o.target]) + "/" + o.asset, true).empty()) {
    error = "file name not allowed";
    return GET_FAILED;
  }
  GetResult res = GET_FAILED;
  LOG("versions: getting %s, %u bytes free, largest block %u", o.asset.c_str(), (unsigned) esp_get_free_heap_size(),
      (unsigned) heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  runWithTlsStack([&]() {
    cardLock();
    if (emulator) makeParents(dest);
    FILE * f = fopen(part.c_str(), "wb");
    cardUnlock();
    if (!f) { error = "write"; return; }
    Sha256 sha;
    bool written = true;
    HttpsStats stats;
    bool got = httpsGet(offerUrl(o), "application/octet-stream", [&](const uint8_t * d, size_t n) {
      sha.update(d, n);
      cardLock();
      written = fwrite(d, 1, n, f) == n && written;
      cardUnlock();
      progress(stats.bytes, o.size);
      return written;
    }, stats, error);
    cardLock();
    written = fclose(f) == 0 && written;
    cardUnlock();
    uint8_t digest[32];
    sha.final(digest);
    char hex[65];
    for (int i = 0; i < 32; ++i) snprintf(hex + i * 2, 3, "%02x", digest[i]);
    LOG("versions: %s %s, %u bytes in %d ms, sha256 %s, lowest free %u, lowest block %u", o.asset.c_str(),
        got ? "downloaded" : error.c_str(), (unsigned) stats.bytes, stats.ms,
        o.sha256.empty() ? "not given" : o.sha256 == hex ? "ok" : "WRONG", (unsigned) stats.lowestFree, (unsigned) stats.lowestBlock);
    cardLock();
    if (!got || !written) { if (error.empty()) error = "write"; remove(part.c_str()); }
    else if (!o.sha256.empty() && o.sha256 != hex) { error = "sha256"; remove(part.c_str()); }
    else if (emulator) {
      Content c = checkContent(part, o.asset);
      if (c != CONTENT_OK) { error = "content"; remove(part.c_str()); }
      else {
        remove(dest.c_str());
        if (rename(part.c_str(), dest.c_str()) == 0) res = GET_SAVED; else error = "write";
      }
    } else {
      AppInfo app;
      SystemResult s = installSystem(part, app);
      if (s == SYSTEM_SAVED) res = GET_UPDATE_SAVED;
      else error = s == SYSTEM_REJECTED ? "content" : "write";
    }
    cardUnlock();
  });
  if (res != GET_FAILED) {
    // the offer is now on the card or installed
    std::lock_guard<std::mutex> g(lock);
    if (index < result.offers.size() && result.offers[index].state == OFFER_NEW) {
      result.offers[index].state = emulator ? OFFER_ON_CARD : OFFER_INSTALLED;
      --result.fresh;
    }
  }
  return res;
}
