// PC tests of the parts that do not depend on the ESP32: catalogue, loader.ini and card storage.
#include "btshare.h"
#include "hid.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sstream>
#include <string>
#include <vector>
#include "catalog.h"
#include "config.h"
#include "menu.h"
#include "store.h"
#include "flashsync.h"
#include "fingerprint.h"
#include "binfile.h"
#include "files.h"
#include "zipedit.h"
#include "releases.h"
#include "offers.h"
#include "versions.h"
#include "pad.h"
#include "layout.h"
#include "net_i18n.h"
#include "video.h"
#include "sha256.h"

static int failures = 0;
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d: %s\n", __LINE__, #x); ++failures; } } while (0)

static void write(std::string const & path, std::string const & data) {
  FILE * f = fopen(path.c_str(), "wb");
  if (!f) { printf("cannot write %s\n", path.c_str()); exit(2); }
  fwrite(data.data(), 1, data.size(), f);
  fclose(f);
}

static std::string read(std::string const & path) {
  std::string s;
  FILE * f = fopen(path.c_str(), "rb");
  if (!f) return s;
  int c;
  while ((c = fgetc(f)) != EOF) s += (char)c;
  fclose(f);
  return s;
}

static bool exists(std::string const & path) { struct stat st; return stat(path.c_str(), &st) == 0; }

// versions of an emulator folder, in menu order, separated by '|'
static std::string order(std::vector<Emulator> const & list, const char * key) {
  std::string s;
  for (auto const & e : list)
    if (e.key == key)
      for (auto const & v : e.versions) s += (s.empty() ? "" : "|") + v.version;
  return s;
}

static void files(std::string const & dir, const char * prefix, const char * list) {
  std::stringstream in(list);
  std::string v;
  while (std::getline(in, v, '|')) write(dir + "/" + prefix + v + ".bin", "x");
}

static void testCatalog() {
  createFolders();
  std::string emu = SD_ROOT "/.loader/firmwares";
  CHECK(exists(emu + "/espectrum") && exists(emu + "/cpcesp") && exists(emu + "/mspx"));
  mkdir((emu + "/espectrum/Releases").c_str(), 0777);
  mkdir((emu + "/espectrum/Prereleases").c_str(), 0777);
  const char * pre = "1.0beta1|1.0beta2|1.0beta3|1.0beta4|1.0beta5.1|1.0beta5.2|1.0beta5.3|1.0beta5|1.0rc1|"
                     "1.0rc1.hotfix1.villena|1.0rc1.villena|1.0rc2|1.0rc3|1.3.pr3|1.3.pr6|1.4.pr1|1.5.pr1|1.5.pr2|"
                     "1.5.pr3|1.5.pr4|1.5.rc1|1.5.rc2.1|1.5.rc3|1.5.rc4|1.5.rc5|1.5.rc6";
  files(emu + "/espectrum/Prereleases", "ESPectrum.", pre);
  files(emu + "/espectrum/Releases", "ESPectrum.", "1.0|1.1|1.2|1.3.2|1.4.11");
  write(emu + "/espectrum/Prereleases/firmware-1.4pr2-1.4pr3.upg", "x");
  files(emu + "/cpcesp", "CPCESP.", "0.84.1 alpha|0.85|0.85.pr1|0.85.pr2|0.85.pr3|0.86.pr1|0.90.pr1.1|0.90.pr1.2|"
                                    "0.90.pr1|0.90.pr2|0.90.pr3|0.90.pr4|0.90.pr5|0.90.pr8|0.90.pr9");
  write(emu + "/cpcesp/CPCESP 0.84.bin", "x");
  files(emu + "/mspx", "MSPX.", "0.1.alpha|0.27.683.1.alpha|0.27.683.alpha");

  std::vector<Emulator> list = scanCatalog();
  CHECK(list.size() == 3);
  CHECK(list[0].key == "espectrum" && list[1].key == "cpcesp" && list[2].key == "mspx");
  CHECK(order(list, "espectrum") ==
        "1.5.rc6|1.5.rc5|1.5.rc4|1.5.rc3|1.5.rc2.1|1.5.rc1|1.5.pr4|1.5.pr3|1.5.pr2|1.5.pr1|1.4.11|1.4.pr1|1.3.2|"
        "1.3.pr6|1.3.pr3|1.2|1.1|1.0|1.0rc3|1.0rc2|1.0rc1.hotfix1.villena|1.0rc1|1.0rc1.villena|1.0beta5.3|"
        "1.0beta5.2|1.0beta5.1|1.0beta5|1.0beta4|1.0beta3|1.0beta2|1.0beta1");
  CHECK(order(list, "cpcesp") ==
        "0.90.pr9|0.90.pr8|0.90.pr5|0.90.pr4|0.90.pr3|0.90.pr2|0.90.pr1.2|0.90.pr1.1|0.90.pr1|0.86.pr1|0.85|"
        "0.85.pr3|0.85.pr2|0.85.pr1|0.84.1 alpha|0.84");
  CHECK(order(list, "mspx") == "0.27.683.1.alpha|0.27.683.alpha|0.1.alpha");
  CHECK(list[0].versions[defaultVersion(list[0])].version == "1.4.11");
  CHECK(list[1].versions[defaultVersion(list[1])].version == "0.85");
  CHECK(list[2].versions[defaultVersion(list[2])].version == "0.27.683.1.alpha");
  CHECK(list[2].versions[0].stage == STAGE_ALPHA && list[0].versions[defaultVersion(list[0])].stage == STAGE_STABLE);

  // a file in a subfolder joins the same emulator
  mkdir(SD_ROOT "/.loader/firmwares/cpcesp/Betas", 0777);
  write(SD_ROOT "/.loader/firmwares/cpcesp/Betas/CPCESP.1.1.beta2.bin", "x");
  list = scanCatalog();
  CHECK(list.size() == 3 && list[1].key == "cpcesp" && list[1].versions.size() == 17);
  CHECK(list[1].versions[0].version == "1.1.beta2" && list[1].versions[0].stage == STAGE_BETA);
  CHECK(list[1].versions[0].id == "cpcesp/CPCESP.1.1.beta2");
  remove(SD_ROOT "/.loader/firmwares/cpcesp/Betas/CPCESP.1.1.beta2.bin");
  list = scanCatalog();
  CHECK(list[1].versions[0].id == "cpcesp/CPCESP.0.90.pr9");
  CHECK(emulatorKey(list[1].versions[0].id) == "cpcesp");

  // a partition table with SPIFFS marks the image as not compatible
  std::string old(0x8040, '\0');
  const char entry[4] = { (char)0xAA, 0x50, 0x01, (char)0x82 };
  old.replace(0x8000, 4, entry, 4);
  write(emu + "/mspx/MSPX.0.0.1.bin", old);
  list = scanCatalog();
  CHECK(!isCompatible(list[2].versions.back()));
  CHECK(isCompatible(list[2].versions.front()));
  // an image that cannot be read now (gone, no memory to decompress it) is not marked unusable
  Version gone = list[2].versions.front();
  gone.path += ".gone";
  gone.compat = -1;
  CHECK(isCompatible(gone) && gone.compat == -1);
}

static void testConfig() {
  Config c;
  c.load();
  CHECK(exists(SD_ROOT "/loader.ini") && c.created && c.videoAuto && !c.verify && c.scanSeconds == 3);
  Config c2;
  c2.load();
  CHECK(!c2.created);
  CHECK(c.autoboot == 3 && c.video == VIDEO_VGA && c.lang == LANG_EN && !c.log && c.videoTry < 0);

  write(SD_ROOT "/loader.ini", "; my note\r\n[loader]\r\n autoboot = 8 ; slow TV\r\nVIDEO=CRT\r\nlanguage=es\r\nlog=1\r\n");
  Config d;
  d.load();
  CHECK(d.autoboot == 8 && d.video == VIDEO_CRT && !d.videoAuto && d.lang == LANG_ES && d.log);

  d.videoTry = VIDEO_VGA;
  CHECK(d.save());
  Config e;
  e.load();
  CHECK(e.videoTry == VIDEO_VGA && e.video == VIDEO_CRT);
  e.videoTry = -1;
  e.lang = LANG_FR;
  CHECK(e.save());
  std::string text = read(SD_ROOT "/loader.ini");
  CHECK(text.find("; my note") != std::string::npos);
  CHECK(text.find("video_try") == std::string::npos);
  CHECK(text.find("language=fr") != std::string::npos);

  write(SD_ROOT "/loader.ini", "autoboot=99999\nvideo=hdmi\nlanguage=xx\n");
  Config f;
  f.load();
  CHECK(f.autoboot == 600 && f.video == VIDEO_VGA && f.videoAuto && f.lang == LANG_EN);  // video=hdmi: invalid, stays auto

  write(SD_ROOT "/loader.ini", "video=CRT768\nvideo_sync=0\n");
  Config h;
  h.load();
  CHECK(h.video == V_CRT768 && !h.videoSync);
  h.videoSync = true;
  CHECK(h.save() && read(SD_ROOT "/loader.ini").find("video_sync=1") != std::string::npos);
  write(SD_ROOT "/loader.ini", "video=AUTO\nscan_seconds=1\n");
  h.load();
  CHECK(h.videoAuto && h.scanSeconds == 2);
  CHECK(h.save() && read(SD_ROOT "/loader.ini").find("video=auto") != std::string::npos);
  h.video = V_CRT384; h.videoAuto = false;
  CHECK(h.save() && read(SD_ROOT "/loader.ini").find("video=crt384") != std::string::npos);
  write(SD_ROOT "/loader.ini", "video=vga720x576_50\n");
  h.load();
  CHECK(h.video == V_VGA720X576_50);
  write(SD_ROOT "/loader.ini", "video=4\n");
  h.load();
  CHECK(h.video == V_VGA400_50);
  CHECK(h.save() && read(SD_ROOT "/loader.ini").find("video=vga400_50") != std::string::npos);

  CHECK(videoFromKeys(1, 'Q') == V_VGA384_60 && videoFromKeys(3, 'Q') == V_VGA720_60);
  CHECK(videoFromKeys(2, 'W') == V_VGA400_50 && videoFromKeys(1, 'E') == 6 && videoFromKeys(2, 'E') == 7);
  CHECK(videoFromKeys(3, 'E') == V_CRT768 && videoFromKeys(4, 'W') == V_VGA720X576_50 && videoFromKeys(4, 'Q') == -1 && videoFromKeys(0, 'Q') == -1 && videoFromKeys(1, 'Z') == -1);
  CHECK(emulatorVideoMode("cpcesp", "1.0", V_CRT768) == 8 && emulatorVideoMode("cpcesp", "1.0", V_VGA720X576_50) == 9);
  CHECK(!strcmp(emulatorNamespace("espectrum", "1.4.15"), "storage") && !strcmp(emulatorNamespace("espectrum", "1.4.pr1"), "storage"));
  CHECK(!strcmp(emulatorNamespace("espectrum", "1.5.pr4"), "espectrum") && !strcmp(emulatorNamespace("espectrum", "1.5.rc6"), "espectrum"));
  CHECK(!strcmp(emulatorNamespace("cpcesp", "1.0"), "cpcesp") && !strcmp(emulatorNamespace("mspx", "0.1.alpha"), "espectrum"));
  CHECK(emulatorVideoMode("cpcesp", "0.84", V_CRT384) == -1 && emulatorVideoMode("cpcesp", "0.84.1 alpha", V_CRT768) == 8);
  CHECK(emulatorVideoMode("cpcesp", "0.90.pr9", V_VGA720X576_50) == V_VGA720_50 && emulatorVideoMode("cpcesp", "0.90.pr9", 4) == 4);
  CHECK(sameReleaseLine("1.5.rc5", "1.5.rc6") && !sameReleaseLine("1.4.15", "1.5.rc6"));
  CHECK(!sameReleaseLine("0.90.pr9", "1.0") && sameReleaseLine("1.0", "1.0.1") && !sameReleaseLine("-", "1.0"));
  CHECK(versionOfId("espectrum/ESPectrum.1.4.15") == "1.4.15" && versionOfId("cpcesp/CPCESP 0.84.1 alpha") == "0.84.1 alpha");
  CHECK(versionBefore("0.90.pr4", "0.90.pr5") && versionBefore("0.90.pr1.2", "0.90.pr5") &&
        versionBefore("0.84.1 alpha", "0.90.pr5") && versionBefore("0.86.pr1", "0.90.pr5"));
  CHECK(!versionBefore("0.90.pr5", "0.90.pr5") && !versionBefore("0.90.pr9", "0.90.pr5") &&
        !versionBefore("0.90", "0.90.pr5") && !versionBefore("1.0", "0.90.pr5") && !versionBefore("-", "1.0"));
  CHECK(std::string(emulatorNamespace("cpcesp", "0.90.pr4")) == "storage" &&
        std::string(emulatorNamespace("cpcesp", "0.84.1 alpha")) == "storage" &&
        std::string(emulatorNamespace("cpcesp", "0.90.pr5")) == "cpcesp" &&
        std::string(emulatorNamespace("cpcesp", "1.0")) == "cpcesp");
  CHECK(releaseBefore("0.84", "0.84.1") && !releaseBefore("0.84.1 alpha", "0.84.1") && !releaseBefore("-", "1.0"));
  CHECK(emulatorVideoMode("espectrum", "1.4.15", V_CRT768) == 2 && emulatorVideoMode("espectrum", "1.4.15", V_VGA720X576_50) == 1);
  CHECK(emulatorVideoMode("espectrum", "1.4.15", V_VGA720_60) == 0 && emulatorVideoMode("espectrum", "1.4.15", V_VGA384_50) == 1);
  CHECK(emulatorVideoMode("mspx", "0.1.alpha", V_CRT384) == 2 && emulatorVideoMode("amiga", "1", 0) == -1);

  // values of the options screen
  {
    Config o;
    o.load();
    o.autoboot = 10; o.scanSeconds = 7; o.centerX = -5; o.centerY = 12; o.updatePrereleases = true;
    CHECK(o.save());
    Config o2;
    o2.load();
    CHECK(o2.autoboot == 10 && o2.scanSeconds == 7 && o2.centerX == -5 && o2.centerY == 12 && o2.updatePrereleases);
  }

  // network names and passwords keep ; and #
  write(SD_ROOT "/loader.ini", "wifi_ssid=Casa;Wifi \nwifi_password=p#a;s=s\nwifi_mode=AP\nhostname=zx\nkeyboard=es\n");
  Config w;
  w.load();
  CHECK(w.wifiSsid == "Casa;Wifi " && w.wifiPassword == "p#a;s=s" && w.wifiAccessPoint && w.hostname == "zx" && w.keyboard == "es");
  w.wifiPassword = "new;pass#1";
  w.wifiAccessPoint = false;
  CHECK(w.save());
  Config w2;
  w2.load();
  CHECK(w2.wifiPassword == "new;pass#1" && !w2.wifiAccessPoint && w2.wifiSsid == "Casa;Wifi ");

  // the reference file is larger than 4 KB: keys at its end must survive a save
  {
    std::string ref = read("tools/loader.ini.example");
    CHECK(ref.size() > 4096);
    write(SD_ROOT "/loader.ini", ref);
    Config r; r.load(); CHECK(!r.log); r.log = true; CHECK(r.save());
    Config r2; r2.load();
    CHECK(r2.log && r2.sdKHz == 19000);
    CHECK(read(SD_ROOT "/loader.ini").size() >= ref.size());  // nothing lost
  }
  write(SD_ROOT "/loader.ini", "filter=Stable\ndefault = cpcesp/CPCESP 0.84.1 alpha ; fixed\ncenter_x=-99\ncenter_y=5\n");
  Config g;
  g.load();
  CHECK(g.filter == FILTER_STABLE && g.defaultBoot == "cpcesp/CPCESP 0.84.1 alpha");
  CHECK(g.centerX == -16 && g.centerY == 5);
  g.filter = FILTER_RC;
  CHECK(g.save());
  text = read(SD_ROOT "/loader.ini");
  CHECK(text.find("filter=rc") != std::string::npos);
  CHECK(text.find("default = cpcesp/CPCESP 0.84.1 alpha ; fixed") != std::string::npos);
}

static void testMenu() {
  std::vector<Emulator> list = scanCatalog();   // the files created by testCatalog
  Emulator const & zx = list[0];
  Emulator const & msx = list[2];

  CHECK(visibleVersions(zx, FILTER_ALL, "", "").size() == zx.versions.size());
  std::vector<int> stable = visibleVersions(zx, FILTER_STABLE, "", "");
  CHECK(stable.size() == 5 && zx.versions[stable[0]].version == "1.4.11");
  CHECK(visibleVersions(zx, FILTER_STABLE, zx.versions[0].id, "").size() == 6);  // the loaded one stays
  CHECK(visibleVersions(msx, FILTER_STABLE, "", "").size() == 1);  // only the test file 0.0.1
  CHECK(visibleVersions(msx, FILTER_RC, "", "").empty());  // nothing of that kind: nothing shown
  CHECK(visibleVersions(msx, FILTER_RC, msx.versions[0].id, "").size() == 1);  // but the loaded one
  CHECK(visibleVersions(msx, FILTER_ALPHA, "", "").size() == msx.versions.size() - 1);  // 0.0.1 is stable
  std::vector<int> rc = visibleVersions(zx, FILTER_RC, "", "");
  CHECK(rc.size() == 11 && zx.versions[rc[0]].version == "1.5.rc6" && zx.versions[rc.back()].version == "1.0rc1.villena");
  CHECK(visibleVersions(zx, FILTER_PRERELEASE, "", "").size() == 7 && visibleVersions(zx, FILTER_BETA, "", "").size() == 8);
  CHECK(zx.versions[0].stage == STAGE_RC && list[1].versions[0].stage == STAGE_PRERELEASE);

  std::vector<int> v = { 2, 5, 9 };
  CHECK(snapVersion(v, 5) == 5 && snapVersion(v, 3) == 5 && snapVersion(v, 0) == 2 && snapVersion(v, 20) == 9);
  CHECK(stepVersion(v, 9, 1, true) == 2 && stepVersion(v, 2, -1, true) == 9);
  CHECK(stepVersion(v, 5, 10, false) == 9 && stepVersion(v, 5, -10, false) == 2);

  int e = -1, n = -1;
  CHECK(findVersion(list, "CPCESP", e, n) && e == 1 && n == -1);
  CHECK(findVersion(list, "espectrum/1.4.11", e, n) && e == 0 && zx.versions[n].version == "1.4.11");
  CHECK(findVersion(list, "espectrum/espectrum.1.2", e, n) && zx.versions[n].version == "1.2");
  CHECK(!findVersion(list, "espectrum/9.9", e, n) && !findVersion(list, "amiga", e, n));

  CHECK(rememberedVersion(zx) == -1);
  rememberVersion(zx.versions[7].id);
  CHECK(rememberedVersion(zx) == 7 && rememberedVersion(msx) == -1);

  isCompatible(msx.versions.front());
  isCompatible(msx.versions.back());
  saveCompatCache(list);
  std::vector<Emulator> again = scanCatalog();
  CHECK(again[2].versions.back().compat == 0 && again[2].versions.front().compat == 1);
}

static SaveResult save(std::string const & path, std::string const & data, bool keep = true) {
  return storeSave(path, data.size(),
                   [&](uint32_t o, uint8_t * d, uint32_t n) { memcpy(d, data.data() + o, n); return true; },
                   keep, [](int) {});
}

static void testStore() {
  CHECK(crc32Update(0, "123456789", 9) == 0xCBF43926u);

  std::string p = SD_ROOT "/nvs.bin", chosen;
  std::string one(10000, 'a'), two(10000, 'b'), three(10000, 'c');
  Sum sum;
  CHECK(storeFind(p, 10000, chosen, sum) == FOUND_NONE);
  CHECK(save(p, one) == SAVE_OK);
  CHECK(storeFind(p, 10000, chosen, sum) == FOUND_CURRENT && read(chosen) == one);
  CHECK(save(p, two) == SAVE_OK);
  CHECK(read(p) == two && read(p + ".prev") == one);
  CHECK(save(p, two) == SAVE_UNCHANGED);               // unchanged: nothing written, the previous copy stays
  CHECK(read(p + ".prev") == one);

  std::string bad = two;
  bad[5000] = 'z';
  write(p, bad);                                       // corrupted on the card
  CHECK(storeFind(p, 10000, chosen, sum) == FOUND_PREVIOUS && read(chosen) == one);
  CHECK(save(p, two) == SAVE_OK && read(p) == two);    // same data, damaged file: written again
  CHECK(read(p + ".prev") == one);
  write(p, bad);
  CHECK(save(p, three) == SAVE_OK);                    // the damaged copy must not replace the good one
  CHECK(read(p) == three && read(p + ".prev") == one);

  write(p, "short");
  write(p + ".prev", bad);
  CHECK(storeFind(p, 10000, chosen, sum) == FOUND_DAMAGED);

  remove(p.c_str());                                   // interrupted rotation: only the previous copy
  CHECK(save(p, one) == SAVE_OK && save(p, two) == SAVE_OK);
  remove(p.c_str());
  CHECK(storeFind(p, 10000, chosen, sum) == FOUND_PREVIOUS && read(chosen) == one);

  // a copy written by loader 0.0.1 has no .crc
  std::string q = SD_ROOT "/old.bin";
  write(q, one);
  CHECK(storeFind(q, 10000, chosen, sum) == FOUND_CURRENT);
  CHECK(storeFind(q, 20000, chosen, sum) == FOUND_DAMAGED);
  CHECK(save(q, two) == SAVE_OK && read(q + ".prev") == one);
  CHECK(storeFind(q + ".prev", 10000, chosen, sum) == FOUND_CURRENT && exists(q + ".prev.crc"));

  // a failing source leaves the existing copy alone
  CHECK(storeSave(q, 10000, [](uint32_t, uint8_t *, uint32_t) { return false; }, true, [](int) {}) == SAVE_SOURCE_ERROR);
  CHECK(read(q) == two && !exists(q + ".tmp"));
  CHECK(save(SD_ROOT "/missing/x.bin", one) == SAVE_WRITE_ERROR);
}

// simulated NOR flash: erase sets 0xFF, write can only clear bits
struct FakeFlash {
  std::string data;
  int erases = 0, blockErases = 0, writes = 0;
  bool bad = false;
  explicit FakeFlash(size_t size) : data(size, (char)0xFF) {}
  FlashIo io() {
    return {
      (uint32_t)data.size(),
      [this](uint32_t o, void * d, uint32_t n) { memcpy(d, data.data() + o, n); return true; },
      [this](uint32_t o, uint32_t n) {
        if (o % 4096 || n % 4096) bad = true;
        memset(&data[o], 0xFF, n); ++erases; if (n == 65536) ++blockErases; return true; },
      [this](uint32_t o, const void * d, uint32_t n) {
        for (uint32_t i = 0; i < n; ++i) data[o + i] &= ((const char *)d)[i];
        ++writes; return true; },
    };
  }
};

static SyncResult sync(FakeFlash & f, std::string const & src, SyncStats & st) {
  st = SyncStats();
  return flashSync(f.io(), src.size(), [&](uint32_t o, uint8_t * d, uint32_t n) {
    memcpy(d, src.data() + o, n); return true; }, [](int) {}, st);
}

static void testFlashSync() {
  const size_t SIZE = 256 * 1024;
  std::string a(200000, 0), b;
  for (size_t i = 0; i < a.size(); ++i) a[i] = (char)(i * 7 + i / 4096);
  FakeFlash f(SIZE);
  SyncStats st;
  f.data.replace(0, 1000, 1000, 'q');                          // dirty flash
  CHECK(sync(f, a, st) == SYNC_OK && f.data.compare(0, a.size(), a) == 0);

  int writes = f.writes, erases = f.erases;
  CHECK(sync(f, a, st) == SYNC_OK && st.same == 49 && st.written == 0);
  CHECK(f.writes == writes && f.erases == erases);              // identical: untouched

  b = a;
  b[70000] ^= 0x55;                                             // one byte in one sector
  CHECK(sync(f, b, st) == SYNC_OK && f.data.compare(0, b.size(), b) == 0);
  CHECK(st.written == 1 && st.blocksErased == 0 && st.sectorsErased <= 1);

  b = a;
  for (size_t i = 65536; i < 65536 * 2; ++i) b[i] = ~b[i];       // a whole block differs
  CHECK(sync(f, b, st) == SYNC_OK && f.data.compare(0, b.size(), b) == 0);
  CHECK(st.blocksErased == 1 && st.sectorsErased == 0);

  std::string empty(SIZE, (char)0xFF), nvs = empty;              // settings: mostly erased
  nvs.replace(0, 3000, 3000, 'n');
  FakeFlash g(SIZE);
  g.data = a + std::string(SIZE - a.size(), 'x');
  writes = g.writes;
  CHECK(sync(g, nvs, st) == SYNC_OK && g.data == nvs);
  CHECK(g.writes - writes == 1);                                 // only the sector with data is written
  CHECK(sync(g, empty, st) == SYNC_OK && g.data == empty);
  CHECK(!f.bad && !g.bad);

  CHECK(flashSync(f.io(), 1000, [](uint32_t, uint8_t *, uint32_t) { return false; }, [](int) {}, st) == SYNC_SOURCE_ERROR);
  CHECK(flashSync(f.io(), SIZE + 1, [](uint32_t, uint8_t *, uint32_t) { return true; }, [](int) {}, st) == SYNC_FLASH_ERROR);
}

static void hex(const uint8_t * d, char * out) { for (int i = 0; i < 32; ++i) sprintf(out + i * 2, "%02x", d[i]); }

static void testFingerprint() {
  uint8_t d[32]; char h[65];
  Sha256 a; a.update("abc", 3); a.final(d); hex(d, h);
  CHECK(std::string(h) == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
  Sha256 b; std::string m(1000000, 'a');
  for (size_t i = 0; i < m.size(); i += 777) b.update(m.data() + i, std::min<size_t>(777, m.size() - i));
  b.final(d); hex(d, h);
  CHECK(std::string(h) == "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

  // CPCESP 1.0 from the database, by its digest
  uint8_t cpc[32];
  const char * x = "cd20f7a06d38189fc9be879b51c40712ca25e1d508fb31348deae5a5e6bda3f8";
  for (int i = 0; i < 32; ++i) { unsigned v; sscanf(x + i * 2, "%2x", &v); cpc[i] = v; }
  CHECK(dbFind(cpc) && std::string(dbFind(cpc)->version) == "1.0" && dbFind(cpc)->official);
  Version v = { "cpcesp/copy", "copy", "", STAGE_STABLE, -1, CHECK_PENDING, nullptr };
  classify(v, cpc);
  CHECK(v.check == CHECK_OFFICIAL && v.shown() == "1.0");
  Version w = { "mspx/copy", "copy", "", STAGE_STABLE, -1, CHECK_PENDING, nullptr };
  classify(w, cpc);                                    // right file, wrong folder
  CHECK(w.check == CHECK_MISMATCH && !w.dbVersion);
  Version named = { "cpcesp/CPCESP.0.85", "0.85", "", STAGE_STABLE, -1, CHECK_PENDING, nullptr };
  classify(named, d);                                  // name of a known version, other contents
  CHECK(named.check == CHECK_MISMATCH && named.shown() == "0.85");
  Version other = { "cpcesp/mine", "9.9", "", STAGE_STABLE, -1, CHECK_PENDING, nullptr };
  classify(other, d);
  CHECK(other.check == CHECK_UNKNOWN);

  // the worker finishes the files and the cache restores the result
  std::vector<Emulator> list = scanCatalog();
  FingerprintWorker fw;
  int steps = 0;
  while (!fw.idle(list) && steps < 10000) { fw.step(list, nullptr, 3); ++steps; }
  CHECK(fw.idle(list));
  // the test files carry real version names with other contents
  for (auto const & e : list) for (auto const & v : e.versions)
    CHECK(v.check == (v.version == "0.0.1" ? CHECK_UNKNOWN : CHECK_MISMATCH));
  write(list[1].versions[0].path, std::string("changed"));
  std::vector<Emulator> again = scanCatalog();
  loadFingerprints(again);
  CHECK(again[1].versions[0].check == CHECK_PENDING && again[1].versions[1].check == CHECK_MISMATCH);
  CHECK(again[1].versions[1].features == 0);  // restored from the cache too

  // what an image needs, found in its text even across two pieces of the read
  std::string dir = SD_ROOT "/.loader/firmwares/mspx";
  std::string image(10000, 'x');
  image.replace(4096 - 4, 8, "MCP23017");                      // split over the first 4 KB piece
  image.replace(7000, 28, "Failed to init external RAM!");
  write(dir + "/MSPX.9.0.alpha.bin", image);
  write(dir + "/MSPX.9.1.alpha.bin", std::string(5000, 'y'));
  std::vector<Emulator> scanned = scanCatalog();
  FingerprintWorker worker;
  for (int n = 0; !worker.idle(scanned) && n < 10000; ++n) worker.step(scanned, nullptr, 4096);
  Version const * needs = nullptr, * plain = nullptr;
  for (auto const & v : scanned[2].versions) {
    if (v.version == "9.0.alpha") needs = &v;
    if (v.version == "9.1.alpha") plain = &v;
  }
  CHECK(needs && plain && needs->features == (FEATURE_NEEDS_PSRAM | FEATURE_MCP_KEYBOARD) && plain->features == 0);
  hostBoard = HostBoard();
  CHECK(problem(*needs) == PROBLEM_NONE && problem(*plain) == PROBLEM_NONE);  // board not known
  hostBoard.psramKB = 0;
  CHECK(problem(*needs) == PROBLEM_PSRAM && !bootable(*needs) && problem(*plain) == PROBLEM_NONE);
  hostBoard.psramKB = 4096;
  hostBoard.espectrumPlus = true;
  CHECK(problem(*needs) == PROBLEM_NONE && problem(*plain) == PROBLEM_KEYBOARD && bootable(*plain));
  hostBoard = HostBoard();
  remove((dir + "/MSPX.9.0.alpha.bin").c_str());
  remove((dir + "/MSPX.9.1.alpha.bin").c_str());
}

static void testZip() {
  std::string dir = ZIPS, data = read(dir + "/image.bin"), other = read(dir + "/other.bin");
  std::vector<ZipEntry> entries;
  CHECK(!zipEntries(dir + "/broken.zip", entries) && !zipEntries(dir + "/missing.zip", entries));
  CHECK(zipEntries(dir + "/deflated.zip", entries) && entries.size() == 3);
  CHECK(entries[1].name == "1.0/MSPX.0.30.alpha.bin" && entries[1].method == 8 && zipSupported(entries[1]));
  CHECK(zipEntries(dir + "/encrypted.zip", entries) && entries.size() == 1 && !zipSupported(entries[0]));

  // the same bytes as the original, read in order, skipping ahead and going back
  for (const char * zip : { "stored.zip", "deflated.zip" }) {
    BinFile f;
    std::string entry = std::string(zip) == "stored.zip" ? "image.bin" : "1.0/MSPX.0.30.alpha.bin";
    CHECK(f.open(dir + "/" + zip, entry) && f.size() == data.size());
    std::string got(data.size(), '\0');
    bool ok = true;
    for (uint32_t o = 0; o < data.size(); o += 4096) {
      uint32_t n = std::min<uint32_t>(4096, data.size() - o);
      ok = ok && f.read(o, &got[o], n);
    }
    CHECK(ok && got == data);
    char a[100], b[100];
    CHECK(f.read(250000, a, 100) && !memcmp(a, data.data() + 250000, 100));
    CHECK(f.read(0x8000, b, 100) && !memcmp(b, data.data() + 0x8000, 100));   // back
    CHECK(f.read(299990, a, 10) && !memcmp(a, data.data() + 299990, 10));     // the end
    CHECK(!f.read(299995, a, 10) && !f.read(400000, a, 1));                   // past it
  }
  BinFile g;
  CHECK(g.open(dir + "/deflated.zip", "MSPX.0.31.alpha.bin") && g.size() == other.size());
  std::string got(other.size(), '\0');
  CHECK(g.read(0, &got[0], other.size()) && got == other);
  CHECK(!g.open(dir + "/deflated.zip", "nothing.bin") && !g.open(dir + "/encrypted.zip", "image.bin"));
  BinFile plain;
  CHECK(plain.open(dir + "/image.bin") && plain.size() == data.size() && plain.read(1000, &got[0], 50) &&
        !memcmp(got.data(), data.data() + 1000, 50));

  // flash written straight from a compressed entry
  FakeFlash flash(512 * 1024);
  SyncStats st;
  BinFile src;
  CHECK(src.open(dir + "/deflated.zip", "1.0/MSPX.0.30.alpha.bin"));
  CHECK(flashSync(flash.io(), data.size(), [&](uint32_t o, uint8_t * d, uint32_t n) { return src.read(o, d, n); },
                  [](int) {}, st) == SYNC_OK);
  CHECK(flash.data.compare(0, data.size(), data) == 0);

  // in the catalogue each .bin of a zip is a version, named after the .bin
  std::string mspx = SD_ROOT "/.loader/firmwares/mspx/";
  write(mspx + "pack.zip", read(dir + "/deflated.zip"));
  write(mspx + "locked.zip", read(dir + "/encrypted.zip"));
  std::vector<Emulator> list = scanCatalog();
  Emulator const & m = list[2];
  int found = 0;
  for (auto const & v : m.versions) {
    if (v.version == "0.31.alpha") { ++found; CHECK(v.entry == "MSPX.0.31.alpha.bin" && v.id == "mspx/MSPX.0.31.alpha"); }
    if (v.version == "0.30.alpha") { ++found; CHECK(v.entry == "1.0/MSPX.0.30.alpha.bin" && isCompatible(v)); }
    if (v.id == "mspx/image") { ++found; CHECK(v.compat == 0 && !isCompatible(v)); }  // encrypted: listed, not usable
  }
  CHECK(found == 3 && m.versions[0].version == "0.31.alpha");
  remove((mspx + "pack.zip").c_str());
  remove((mspx + "locked.zip").c_str());
}

static void testFiles() {
  const std::string F = SD_ROOT "/.loader/firmwares";
  CHECK(firmwarePath("espectrum/a.bin", true) == F + "/espectrum/a.bin");
  CHECK(firmwarePath("mspx/a/b/c/x.ZIP", true) == F + "/mspx/a/b/c/x.ZIP");
  CHECK(firmwarePath("mspx/a/b/c/d/x.bin", true).empty());  // 4 folders
  CHECK(firmwarePath("other/x.bin", true).empty());
  CHECK(firmwarePath("espectrum/../x.bin", true).empty());
  CHECK(firmwarePath("espectrum/.x.bin", true).empty());
  CHECK(firmwarePath("espectrum//x.bin", true).empty());
  CHECK(firmwarePath("espectrum/x.txt", true).empty());
  CHECK(firmwarePath("espectrum/x.txt", false) == F + "/espectrum/x.txt");
  CHECK(firmwarePath("espectrum/a:b.bin", true).empty());
  CHECK(firmwarePath("espectrum/x.bin" UPLOAD_SUFFIX, false).empty());
  CHECK(firmwarePath("espectrum", false).empty());

  std::string p = firmwarePath("cpcesp/new/deep/x.bin", true);
  CHECK(makeParents(p));
  write(p, std::string("\xE9\x04\x02\x20", 4) + std::string(300, 'x'));
  CHECK(checkContent(p, "x.bin") == CONTENT_OK);
  write(p + UPLOAD_SUFFIX, "partial");
  std::vector<FileInfo> l = listFirmwares("cpcesp");
  bool seen = false, partial = false;
  for (auto const & i : l) { seen |= i.path == "cpcesp/new/deep/x.bin" && i.size == 304; partial |= i.path.find(UPLOAD_SUFFIX) != std::string::npos; }
  CHECK(seen && !partial);
  removePartial("cpcesp");
  CHECK(!exists(p + UPLOAD_SUFFIX));
  CHECK(remove(p.c_str()) == 0);
  removeEmptyParents(p);
  CHECK(!exists(F + "/cpcesp/new") && exists(F + "/cpcesp"));

  std::string bad = F + "/mspx/bad.bin";
  write(bad, "hello");
  CHECK(checkContent(bad, "bad.bin") == CONTENT_NOT_FIRMWARE);
  std::string merged(0x9000, '\xFF');
  merged[0x1000] = '\xE9'; merged[0x8000] = '\xAA'; merged[0x8001] = '\x50';
  write(bad, merged);
  CHECK(checkContent(bad, "bad.bin") == CONTENT_OK);
  remove(bad.c_str());
  CHECK(checkContent(ZIPS "/deflated.zip", "deflated.zip") == CONTENT_OK);
  CHECK(checkContent(ZIPS "/broken.zip", "broken.zip") == CONTENT_NOT_FIRMWARE);
  CHECK(checkContent(ZIPS "/encrypted.zip", "e.zip") == CONTENT_NO_BIN_IN_ZIP);

  // a small app image: header, two segments, padding with the checksum, digest
  std::string app(24, 0);
  app[0] = (char)0xE9; app[1] = 2; app[23] = 1;
  std::string desc(256, 0);
  desc[0] = 0x32; desc[1] = 0x54; desc[2] = (char)0xCD; desc[3] = (char)0xAB;
  memcpy(&desc[16], "1.2.3", 5);
  memcpy(&desc[48], "loader-network", 14);
  auto segment = [](std::string const & data) { uint32_t h[2] = { 0x3f400020, (uint32_t) data.size() }; return std::string((char *) h, 8) + data; };
  app += segment(desc) + segment(std::string(1000, 'x'));
  app += std::string((app.size() / 16 + 1) * 16 - app.size(), 0);
  Sha256 sh; uint8_t dg[32];
  sh.update(app.data(), app.size()); sh.final(dg);
  std::string image = app + std::string((char *) dg, 32);
  std::string ap = SD_ROOT "/app.bin";
  write(ap, image + std::string(500, (char)0xFF));  // padded, as when read back from flash
  AppInfo ai;
  CHECK(checkApp(ap, ai) && ai.project == "loader-network" && ai.version == "1.2.3" && ai.length == image.size());
  image[300] ^= 1;
  write(ap, image);
  CHECK(!checkApp(ap, ai));
  write(ap, image.substr(0, 600));
  CHECK(!checkApp(ap, ai));
  remove(ap.c_str());

  // one entry of a zip renamed or deleted; the others copied as they are
  {
    std::string src = ZIPS "/deflated.zip", a = SD_ROOT "/a.zip", b = SD_ROOT "/b.zip";
    std::string data = read(ZIPS "/image.bin"), other = read(ZIPS "/other.bin");
    int last = -1;
    CHECK(zipRewrite(src, "MSPX.0.31.alpha.bin", "beta/MSPX.0.32.bin", a, [&](int pc) { last = pc; }) && last == 100);
    std::vector<ZipEntry> z;
    CHECK(zipEntries(a, z) && z.size() == 3 && z[2].name == "beta/MSPX.0.32.bin" && z[0].name == "notes.txt");
    BinFile f;
    std::string got(other.size(), 0);
    CHECK(f.open(a, "beta/MSPX.0.32.bin") && f.size() == other.size() && f.read(0, &got[0], got.size()) && got == other);
    f.close();
    CHECK(zipRewrite(a, "notes.txt", "", b, nullptr));
    CHECK(zipEntries(b, z) && z.size() == 2 && z[0].name == "1.0/MSPX.0.30.alpha.bin");
    got.assign(data.size(), 0);
    CHECK(f.open(b, "1.0/MSPX.0.30.alpha.bin") && f.read(0, &got[0], got.size()) && got == data);
    f.close();
    CHECK(!zipRewrite(b, "missing.bin", "", a, nullptr));
    CHECK(!zipRewrite(b, "1.0/MSPX.0.30.alpha.bin", "beta/MSPX.0.32.bin", a, nullptr));  // name taken
    CHECK(!zipRewrite(ZIPS "/broken.zip", "x", "", a, nullptr));
    CHECK(zipEntries(ZIPS "/comment.zip", z) && z.size() == 1 && z[0].name == "a/MSPX.0.40.alpha.bin");
    CHECK(zipRewrite(ZIPS "/comment.zip", "a/MSPX.0.40.alpha.bin", "b.bin", a, nullptr) && zipEntries(a, z) &&
          z.size() == 1 && z[0].name == "b.bin" &&
          read(a).substr(read(a).size() - 3000) == read(ZIPS "/comment.zip").substr(read(ZIPS "/comment.zip").size() - 3000));
    CHECK(zipRewrite(ZIPS "/stored.zip", "image.bin", "", a, nullptr) && zipEntries(a, z) && z.empty());
    remove(a.c_str()); remove(b.c_str());
    CHECK(zipEntryName("a/b.bin") && !zipEntryName("../b.bin") && !zipEntryName("/b.bin") &&
          !zipEntryName("a//b.bin") && !zipEntryName("a\\b.bin") && !zipEntryName(""));
  }
  CHECK(decimal(0) == "0" && decimal(7948206080LL) == "7948206080" && decimal(-1735000000) == "-1735000000");
  CHECK(urlDecode("a%20b+c%2Fd%zz") == "a b c/d%zz");
  CHECK(jsonString("a\"b\\c\n") == "\"a\\\"b\\\\c\\u000a\"");
}

static void testReleases() {
  // the parts of a GitHub answer that matter, with others around that use the same keys
  std::string json = R"([
    {"url":"https://api.github.com/x","tag_name":"v1.5.0-rc1","name":"ignored \"quoted\" \u00e9",
     "author":{"name":"someone","size":3},"draft":false,"prerelease":true,"published_at":"2026-03-01T11:30:05Z",
     "assets":[{"url":"u","name":"ESPectrum.1.5.0.bin","uploader":{"name":"bot"},"size":1878064,
                "digest":"sha256:2a42cf5d","browser_download_url":"https://github.com/o/r/releases/download/v1.5.0-rc1/ESPectrum.1.5.0.bin"},
               {"name":"firmware.upg","size":12,"digest":null,"browser_download_url":"https://x/f.upg"}],
     "body":"notes with [brackets] and {braces}, \n escaped"},
    {"tag_name":"0.84.1","prerelease":false,"draft":true,"assets":[]}
  ])";
  for (size_t piece : { (size_t) 1, (size_t) 7, json.size() }) {
    ReleaseParser p;
    for (size_t i = 0; i < json.size(); i += piece) p.feed(json.data() + i, std::min(piece, json.size() - i));
    CHECK(p.ok() && p.releases.size() == 2);
    if (p.releases.size() != 2) continue;
    Release const & r = p.releases[0];
    CHECK(r.tag == "v1.5.0-rc1" && r.prerelease && !r.draft && r.assets.size() == 2 && r.published == "2026-03-01");
    if (r.assets.size() == 2) {
      CHECK(r.assets[0].name == "ESPectrum.1.5.0.bin" && r.assets[0].size == 1878064 && r.assets[0].sha256 == "2a42cf5d");
      CHECK(r.assets[0].url == "https://github.com/o/r/releases/download/v1.5.0-rc1/ESPectrum.1.5.0.bin");
      CHECK(r.assets[1].name == "firmware.upg" && r.assets[1].sha256.empty());
    }
    CHECK(p.releases[1].tag == "0.84.1" && p.releases[1].draft && p.releases[1].assets.empty());
  }
  ReleaseParser bad;
  bad.feed("{\"message\":\"Not Found\"}", 25);  // an error answer is an object
  CHECK(!bad.ok());
}

static void testOffers() {
  CHECK(compareVersions("v1.4.15", "1.4.11") > 0 && compareVersions("1.2.0-beta1", "1.2.0") < 0);
  CHECK(compareVersions("1.2.0-beta2", "1.2.0-beta1") > 0 && compareVersions("v1.1.0", "1.1.0") == 0);
  CHECK(versionOfAsset("ESPectrum.1.4.15.bin", "espectrum") == "1.4.15" && versionOfAsset("CPCESP-1.0.zip", "cpcesp") == "1.0");
  CHECK(versionOfAsset("other.bin", "cpcesp") == "other" && versionOfAsset("ESPectrum1.0rc1.hotfix1.bin", "espectrum") == "1.0rc1.hotfix1");

  auto release = [](const char * tag, bool pre, std::vector<std::string> names) {
    Release r; r.tag = tag; r.prerelease = pre;
    for (auto const & n : names) { ReleaseAsset a; a.name = n; a.size = 1; a.url = "https://x/" + n; r.assets.push_back(a); }
    return r;
  };
  Installed have;
  have.loader = "1.4.0";
  have.files[TARGET_ESPECTRUM].insert("espectrum.1.4.11.bin");
  // one file per version, loader-<version>.bin; the files of the versions with two apps (before
  // 1.4.0: loader-update-, network-) and the full image are for another partition table or for USB
  std::vector<Release> mine = { release("v1.5.0-beta1", true, { "loader-1.5.0-beta1.bin", "loader-full-1.5.0-beta1.bin", "sd.zip" }),
                                release("v1.4.0", false, { "loader-full-1.4.0.bin", "loader-1.4.0.bin" }),
                                release("v1.3.1", false, { "loader-full-1.3.1.bin", "loader-update-1.3.1.bin", "network-1.3.1.bin" }) };
  std::vector<Offer> o = offersOf("bmo00/loader-retroespmachine", TARGET_LOADER, mine, false, have);
  CHECK(o.size() == 1 && o[0].target == TARGET_LOADER && o[0].version == "1.4.0" && o[0].state == OFFER_INSTALLED);
  o = offersOf("bmo00/loader-retroespmachine", TARGET_LOADER, mine, true, have);
  CHECK(o.size() == 2 && o[0].version == "1.5.0-beta1" && o[0].state == OFFER_NEW && o[0].prerelease && o[1].state == OFFER_INSTALLED);
  have.loader = "1.5.0";
  o = offersOf("bmo00/loader-retroespmachine", TARGET_LOADER, mine, true, have);
  CHECK(o.size() == 2 && o[0].state == OFFER_OLDER && o[1].state == OFFER_OLDER);
  std::vector<Release> zx = { release("v1.4.15", false, { "ESPectrum.1.4.15.bin", "firmware.upg", "firmware.bin" }),
                              release("v1.4.11", false, { "ESPectrum.1.4.11.bin", "firmware.upg" }) };
  zx[1].draft = true;
  o = offersOf("EremusOne/ESPectrum", TARGET_ESPECTRUM, zx, false, have);
  CHECK(o.size() == 1 && o[0].version == "1.4.15" && o[0].state == OFFER_NEW && o[0].asset == "ESPectrum.1.4.15.bin");
  CHECK(o.size() == 1 && offerUrl(o[0]) == "https://github.com/EremusOne/ESPectrum/releases/download/v1.4.15/ESPectrum.1.4.15.bin");
  zx[1].draft = false;
  o = offersOf("EremusOne/ESPectrum", TARGET_ESPECTRUM, zx, false, have);
  CHECK(o.size() == 2 && o[1].state == OFFER_ON_CARD);
}

static void testHid() {
  HidReport a, b, c;
  const uint8_t none[6] = {}, one[6] = { 0, 0x04, 0, 0, 0, 0 }, two[6] = { 0x05, 0x04, 0, 0, 0, 0 }, roll[6] = { 1, 1, 1, 1, 1, 1 };
  CHECK(hidReport(0, none, 6, a) && a.count == 0);
  CHECK(hidReport(0x02, two, 6, b) && b.count == 2 && b.modifiers == 2);
  CHECK(!hidReport(0, roll, 6, c));
  CHECK(hidReport(0, nullptr, 0, c) && c.count == 0);
  std::string log;
  auto record = [&](uint8_t usage, bool down) { char t[8]; snprintf(t, sizeof(t), "%c%02X ", down ? '+' : '-', usage); log += t; };
  hidChanges(a, b, record);
  CHECK(log == "+E1 +05 +04 ");  // left shift, 'b', 'a'
  log.clear();
  CHECK(hidReport(0, one, 6, c));
  hidChanges(b, c, record);
  CHECK(log == "-E1 -05 ");  // ups before downs, and 'a' stays down
  log.clear();
  hidChanges(c, c, record);
  CHECK(log.empty());
}

static void testBtShare() {
  char kind = 0;
  int index = -1;
  CHECK(btTagKey("42544C0F", kind, index) && kind == 'L' && index == 15);
  CHECK(btTagKey("42544403", kind, index) && kind == 'D' && index == 3);
  CHECK(!btTagKey("534D4952", kind, index) && !btTagKey("42544C0", kind, index) && !btTagKey("bp32", kind, index));
  CHECK(btKeyName('L', 2) == "42544C02" && btKeyName('D', 0) == "42544400");
  // records: seq_nr little endian, then the address (link keys) or addr_type and the address (LE)
  auto make = [](char kind, uint32_t seq, uint8_t last) {
    std::vector<uint8_t> d(kind == 'L' ? BT_LINK_KEY_SIZE : BT_LE_ENTRY_SIZE, 0x5A);
    for (int b = 0; b < 4; ++b) d[b] = seq >> (8 * b);
    int at = kind == 'L' ? 4 : 8;
    const uint8_t a[6] = { 0x98, 0xB6, 0xE9, 0x00, 0x00, last };
    memcpy(&d[at], a, 6);
    BtRecord r;
    CHECK(btRecord(kind, d.data(), d.size(), r));
    return r;
  };
  BtRecord r = make('L', 0x01020304, 7);
  CHECK(r.kind == 'L' && r.seq == 0x01020304 && r.addr[0] == 0x98 && r.addr[5] == 7 && r.data.size() == 32);
  CHECK(make('D', 9, 3).addr[5] == 3);
  std::vector<uint8_t> odd(100);
  CHECK(!btRecord('D', odd.data(), odd.size(), r) && !btRecord('L', odd.data(), 31, r) && !btRecord('X', odd.data(), 32, r));
  // the newest of each kind, one per address, numbered again
  std::vector<BtRecord> all;
  for (int i = 1; i <= 6; ++i) all.push_back(make('L', i * 10, i));
  all.push_back(make('L', 5, 6));      // an older key of pad 6
  all.push_back(make('D', 40, 9));
  std::vector<BtRecord> kept = btKeep(all, 4);
  CHECK(kept.size() == 5);
  CHECK(kept[0].kind == 'L' && kept[0].addr[5] == 6 && kept[0].seq == 4 && kept[0].data[0] == 4);
  CHECK(kept[3].addr[5] == 3 && kept[3].seq == 1);
  CHECK(kept[4].kind == 'D' && kept[4].addr[5] == 9 && kept[4].seq == 1 && kept[4].data[0] == 1);
  CHECK(btWithout(kept, kept[0].addr).size() == 4);
  // MAC text as ESPectrum writes it
  uint8_t a[6];
  CHECK(btMacText(kept[0].addr) == "98:B6:E9:00:00:06");
  CHECK(btMacParse("98:b6:e9:00:00:06", a) && a[0] == 0x98 && a[5] == 6);
  CHECK(!btMacParse("", a) && !btMacParse("98:B6:E9:00:00", a) && !btMacParse("98-B6-E9-00-00-06", a));
  // slots of ESPectrum (joystick 1, joystick 2, keyboard): a device no longer there frees its slot,
  // free slots take the newest pads, and a keyboard of the loader the keyboard slot
  std::string slot[3] = { "", "98:B6:E9:00:00:03", "" };
  btSlots(slot, kept, { "98:B6:E9:00:00:06" });
  CHECK(slot[0] == "98:B6:E9:00:00:05" && slot[1] == "98:B6:E9:00:00:03" && slot[2] == "98:B6:E9:00:00:06");
  std::string gone[3] = { "98:B6:E9:00:00:01", "garbage", "98:b6:e9:00:00:04" };
  btSlots(gone, kept, {});
  CHECK(gone[0] == "98:B6:E9:00:00:06" && gone[1] == "98:B6:E9:00:00:05" && gone[2] == "98:B6:E9:00:00:04");
  std::string moved[3] = { "98:B6:E9:00:00:06", "", "" };  // a keyboard found in a joystick slot
  btSlots(moved, kept, { "98:B6:E9:00:00:06" });
  CHECK(moved[0] == "98:B6:E9:00:00:05" && moved[1] == "98:B6:E9:00:00:04" && moved[2] == "98:B6:E9:00:00:06");
  std::string none[3] = { "", "", "" };
  btSlots(none, std::vector<BtRecord>(), {});
  CHECK(none[0].empty() && none[1].empty() && none[2].empty());
}

static void testPads() {
  int pad;
  PadButton b;
  // ESPjoy: 0xE2 0x40..0x4B pad 1, 0x4C..0x57 pad 2, in PadButton order
  CHECK(espjoyButton(0x40, pad, b) && pad == 0 && b == PAD_LEFT);
  CHECK(espjoyButton(0x46, pad, b) && pad == 0 && b == PAD_A);
  CHECK(espjoyButton(0x4B, pad, b) && pad == 0 && b == PAD_Z);
  CHECK(espjoyButton(0x4C, pad, b) && pad == 1 && b == PAD_LEFT);
  CHECK(espjoyButton(0x50, pad, b) && pad == 1 && b == PAD_START);
  CHECK(espjoyButton(0x57, pad, b) && pad == 1 && b == PAD_Z);
  CHECK(!espjoyButton(0x3F, pad, b) && !espjoyButton(0x58, pad, b) && !espjoyButton(0x75, pad, b));
  // what each button does on the screens
  CHECK(padKey(PAD_UP) == PADKEY_UP && padKey(PAD_DOWN) == PADKEY_DOWN);
  CHECK(padKey(PAD_LEFT) == PADKEY_LEFT && padKey(PAD_RIGHT) == PADKEY_RIGHT);
  CHECK(padKey(PAD_A) == PADKEY_ENTER && padKey(PAD_X) == PADKEY_ENTER);
  CHECK(padKey(PAD_B) == PADKEY_ESCAPE && padKey(PAD_C) == PADKEY_ESCAPE && padKey(PAD_Y) == PADKEY_ESCAPE);
  CHECK(padKey(PAD_START) == PADKEY_OPTIONS && padKey(PAD_MODE) == PADKEY_WIFI && padKey(PAD_Z) == PADKEY_SCREENSHOT);
  CHECK(padKey(PAD_BUTTONS) == PADKEY_NONE && std::string(padButtonName(PAD_A)) == "A");
  // Bluetooth pads (Bluepad32 values): D-pad, the left stick past half its travel, buttons
  auto bit = [](PadButton b) { return (uint16_t)(1 << b); };
  CHECK(btPadMask(0, 0, 0, 0, 0) == 0);
  CHECK(btPadMask(1, 0, 0, 0, 0) == bit(PAD_UP) && btPadMask(2, 0, 0, 0, 0) == bit(PAD_DOWN));
  CHECK(btPadMask(4, 0, 0, 0, 0) == bit(PAD_RIGHT) && btPadMask(8, 0, 0, 0, 0) == bit(PAD_LEFT));
  CHECK(btPadMask(0, 0, 0, -400, 0) == bit(PAD_LEFT) && btPadMask(0, 0, 0, 400, 0) == bit(PAD_RIGHT));
  CHECK(btPadMask(0, 0, 0, 0, -400) == bit(PAD_UP) && btPadMask(0, 0, 0, 0, 400) == bit(PAD_DOWN));
  CHECK(btPadMask(0, 0, 0, 200, -200) == 0);  // a stick that does not rest at the centre
  CHECK(btPadMask(0, 1, 0, 0, 0) == bit(PAD_A) && btPadMask(0, 2, 0, 0, 0) == bit(PAD_B));
  CHECK(btPadMask(0, 4, 0, 0, 0) == bit(PAD_X) && btPadMask(0, 8, 0, 0, 0) == bit(PAD_Y));
  CHECK(btPadMask(0, 0x30, 1, 0, 0) == 0);  // shoulder buttons and the system button: nothing
  CHECK(btPadMask(0, 0, 2, 0, 0) == bit(PAD_MODE) && btPadMask(0, 0, 4, 0, 0) == bit(PAD_START) && btPadMask(0, 0, 8, 0, 0) == bit(PAD_Z));
  CHECK(btPadMask(5, 3, 0, 0, 0) == (bit(PAD_UP) | bit(PAD_RIGHT) | bit(PAD_A) | bit(PAD_B)));
}

// Every text fits its place on the screen, in every language and with every keyboard: what was
// checked by eye on the previews. Widths in characters of the small font (6 pixels) unless said.
static void testTextWidths() {
  int bad = 0;  // the texts that do not fit, all of them listed
  auto fits = [&](const char * what, Lang l, std::string const & text, int chars) {
    if (textChars(text) <= chars) return;
    printf("  too long (%d > %d) %s [%s]: %s\n", textChars(text), chars, what, LANG_CODE[l], text.c_str());
    ++bad;
  };
  auto fill = [](const char * format, const char * value) {
    std::string s = format;
    size_t at = s.find('%');
    if (at != std::string::npos) s.replace(at, 2, value);
    return s;
  };
  for (int li = 0; li < LANG_COUNT; ++li) {
    Lang l = (Lang) li;
    // keys grid of the menu: 316 pixels, at least 4 between columns
    for (int k = 0; k < 4; ++k) {
      KeysGrid g = keysGrid(l, k & 1, k & 2);
      if (g.width + 3 * 4 > 316) { printf("  keys grid too wide (%d) [%s] keyboard %d\n", g.width, LANG_CODE[l], k); ++bad; }
    }
    // big font (8 pixels, 40 characters): titles and the countdown in place of the subtitle
    for (Str s : { S_SELECT, S_OPTIONS, S_KEYS, S_VIDEO_TITLE }) fits("title", l, STRINGS[s][l], 40);
    fits("countdown", l, fill(STRINGS[S_AUTOBOOT][l], "30"), 40);
    // options: checkboxes from x 44 to the right of the row (308); values: text from x 26, the longest
    // value of the row ("< ... >") right-aligned at 300, at least 4 pixels between them
    for (Str s : { S_OPT_VERIFY, S_OPT_SYNC, S_OPT_JOYSYNC, S_OPT_LOG, S_OPT_PRERELEASES }) fits("option", l, STRINGS[s][l], 44);
    std::string off = STRINGS[S_OFF][l];
    struct { Str label; std::string value; } rows[] = {
      { S_OPT_LANGUAGE, "Português" }, { S_OPT_AUTOBOOT, textChars(off) > 4 ? off : std::string("30 s") },
      { S_OPT_SAVER, fill(STRINGS[S_MINUTES][l], "60") }, { S_OPT_SCAN, "10 s" },
      { S_OPT_CENTER_X, "-16" }, { S_OPT_CENTER_Y, "-16" } };
    for (auto const & r : rows) {
      int value = textChars("< " + r.value + " >") * 6;
      fits("option with value", l, STRINGS[r.label][l], (300 - value - 4 - 26) / 6);
    }
    // help (F1): from x 96; rows with a joystick button stop at its column (x 280)
    for (int r = 0; r < 13; ++r) {
      bool button = r == 0 || r == 1 || r == 4 || r == 9 || r == 11;
      fits("help row", l, STRINGS[S_H_EMULATOR + r][l], button ? (280 - 96) / 6 : (318 - 96) / 6);
    }
    // Bluetooth screen: rows from x 44 to 300, a pad with its name (24) and its state at the right
    fits("title", l, STRINGS[S_H_BLUETOOTH][l], 40);
    fits("option", l, STRINGS[S_H_BLUETOOTH][l], (288 - 26) / 6);
    fits("bluetooth row", l, std::string(STRINGS[S_BT_PAIR][l]) + " 60 s", (300 - 44) / 6);
    fits("bluetooth row", l, STRINGS[S_BT_NONE][l], (300 - 44) / 6);
    fits("bluetooth row", l, std::string("Bluetooth ") + STRINGS[S_BT_STARTING][l], (300 - 44) / 6);
    fits("bluetooth pad", l, std::string(STRINGS[S_BT_CONNECTED][l]) + " (2)", (300 - 16 - 44) / 6 - 24 - 1);  // and its battery
    fits("bluetooth pad", l, STRINGS[S_BT_NOT_CONNECTED][l], (300 - 44) / 6 - 24 - 1);
    fits("bluetooth row", l, STRINGS[S_BT_SHARE][l], (300 - 44) / 6);
    fits("bluetooth heading", l, STRINGS[S_BT_PAIRED][l], 48);
    for (Str s : { S_BT_PAIR_HINT, S_BT_NO_PSRAM, S_BT_FAILED }) fits("bluetooth state", l, STRINGS[s][l], 53);
    fits("question", l, STRINGS[S_BT_Q_FORGET][l], 33);
    // start-up rows: label from x 40, a dot, value up to 18 characters ending at x 280 (8 pixels each)
    for (Str s : { S_SPLASH_CARD, S_SPLASH_BOARD, S_SPLASH_VIDEO, S_SPLASH_EMULATORS, S_SPLASH_VERSIONS })
      fits("start-up row", l, STRINGS[s][l], (240 - 8 - 16 * 8) / 8);
    // lines of help at the bottom, small font across the screen, with every keyboard
    for (int k = 0; k < 4; ++k) {
      for (Str s : { S_OPT_HELP, S_VIDEO_HELP, S_VIDEO_BOOTKEYS, S_H_CLOSE, S_BT_HELP, S_BT_HELP_FORGET }) fits("help line", l, keyNames(STRINGS[s][l], k & 1, k & 2), 53);
      for (NStr s : { N_HELP, N_LIST_HELP, N_VERSIONS_HELP, N_INPUT_HELP }) fits("network help line", l, keyNames(NSTRINGS[s][l], k & 1, k & 2), 53);
      fits("yes / no", l, keyNames(STRINGS[S_YES_NO][l], k & 1, k & 2), 40);
    }
    // steps of the search for versions (network app): title 13, state 19 characters (8 pixels)
    fits("search step", l, NSTRINGS[N_SCAN_CLOCK][l], 13);
    for (NStr s : { N_SCAN_WAITING, N_SCAN_CONNECTING, N_SCAN_ERROR }) fits("search state", l, NSTRINGS[s][l], 19);
    fits("search state", l, fill(NSTRINGS[N_SCAN_RECEIVING][l], "1023 KB"), 19);
    char found[64];
    snprintf(found, sizeof(found), NSTRINGS[N_SCAN_FOUND][l], 99, 99);
    fits("search state", l, found, 19);
  }
  CHECK(bad == 0);
}

int main() {
  testCatalog();
  testConfig();
  testMenu();
  testStore();
  testFlashSync();
  testFingerprint();
  testZip();
  testFiles();
  testReleases();
  testOffers();
  testPads();
  testBtShare();
  testHid();
  testTextWidths();
  printf(failures ? "%d checks failed\n" : "all tests passed\n", failures);
  return failures != 0;
}
