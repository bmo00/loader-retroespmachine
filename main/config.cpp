#include <algorithm>
#include "config.h"
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#include <string>
#include "catalog.h"

#define INI SD_ROOT "/loader.ini"
#define TMP SD_ROOT "/loader.tmp"

static const char * const FILTER_KEY[FILTER_COUNT] = { "all", "stable", "rc", "prerelease", "beta", "alpha" };

static const char * const TEMPLATE =
  "; RETROESPMachine loader settings\n"
  "[loader]\n"
  "; seconds before booting the loaded firmware (0 = wait for a key)\n"
  "autoboot=3\n"
  "; vga384_60 vga400_60 vga720_60 vga384_50 vga400_50 vga720_50 crt384 crt768 vga720x576_50,\n"
  "; or auto (try the modes one by one until ENTER is pressed)\n"
  "video=auto\n"
  "; seconds on each mode while trying them\n"
  "scan_seconds=3\n"
  "; 1 also sets the video mode in the emulators\n"
  "video_sync=1\n"
  "; 1 turns on the joystick adapter (ESPjoy) in ESPectrum when the loader found one\n"
  "joystick_sync=1\n"
  "; minutes without a key before the screen saver (0 = never)\n"
  "screensaver=5\n"
  "; Bluetooth pads in the menu, on boards with PSRAM: 1 or 0\n"
  "bluetooth=1\n"
  "; 1 shares the Bluetooth pairings with ESPectrum 1.5\n"
  "bluetooth_share=1\n"
  "; second PS/2 port (GPIO 26/27, joystick adapter or keyboard): auto or off\n"
  "ps2_port2=auto\n"
  "; 1 checks the firmware fingerprints (SHA-256)\n"
  "verify=0\n"
  "; en, es, pt, it or fr\n"
  "language=en\n"
  "; 1 writes messages to /loader.log\n"
  "log=0\n"
  "; versions shown: all, stable, rc, prerelease, beta or alpha (also the F key)\n"
  "filter=all\n"
  "; fixed auto boot, e.g. espectrum or espectrum/1.4.11 (empty = last loaded)\n"
  "default=\n"
  "; picture position in CRT mode, from -16 to 16\n"
  "center_x=0\n"
  "center_y=0\n"
  "; SD card clock in kHz (19000 is safe; up to 40000 may be faster on good cards)\n"
  "sd_khz=19000\n"
  "; WiFi transfer (W key): network to join, or wifi_mode=ap for an own network. Everything after\n"
  "; the = of wifi_ssid and wifi_password is part of the value, ; and # included\n"
  "wifi_ssid=\n"
  "wifi_password=\n"
  "wifi_mode=station\n"
  "; password of the own network (wifi_mode=ap), 8 to 63 characters; generated if empty\n"
  "ap_password=\n"
  "; name of the board on the network: http://<hostname>.local\n"
  "hostname=retroespmachine\n"
  "; keyboard layout for typing passwords: us, uk, es, it, fr, de (empty: from the language)\n"
  "keyboard=\n"
  "; GitHub repository (owner/repo) of the releases of the menu and the WiFi mode\n"
  "update_repo=bmo00/loader-retroespmachine\n"
  "; GitHub repositories of the emulators (empty: none)\n"
  "repo_espectrum=EremusOne/ESPectrum\n"
  "repo_cpcesp=EremusOne/CPCESP_alpha\n"
  "repo_mspx=\n"
  "; stable or prerelease (prereleases are offered too)\n"
  "update_channel=stable\n"
  "; off, manual (U key in the WiFi mode, button of the web page) or start (also when it starts)\n"
  "update_check=manual\n";

static std::string trim(std::string const & s) {
  size_t a = 0, b = s.size();
  while (a < b && isspace((unsigned char)s[a])) ++a;
  while (b > a && isspace((unsigned char)s[b - 1])) --b;
  return s.substr(a, b - a);
}

// keys whose value is everything after the =, comment characters included (network names and passwords)
static bool rawKey(std::string const & key) {
  return key == "wifi_ssid" || key == "wifi_password" || key == "ap_password";
}

// splits "key = value ; comment"; false for comments, sections and empty lines
static bool parse(std::string const & line, std::string & key, std::string & value) {
  std::string s = trim(line.substr(0, line.find_first_of(";#")));
  size_t eq = s.find('=');
  if (eq == std::string::npos) return false;
  key = trim(s.substr(0, eq));
  for (auto & c : key) c = tolower((unsigned char)c);
  if (rawKey(key)) {
    value = line.substr(line.find('=') + 1);
    while (!value.empty() && (value.back() == '\r' || value.back() == '\n')) value.pop_back();
  } else value = trim(s.substr(eq + 1));
  return true;
}

static std::string readAll(const char * path) {
  std::string s;
  FILE * f = fopen(path, "rb");
  if (!f) return s;
  char b[128]; size_t r;
  while ((r = fread(b, 1, sizeof(b), f)) > 0 && s.size() < 65536) s.append(b, r);  // the reference file is ~6 KB
  fclose(f);
  return s;
}

// names of loader.ini, the old "vga" and "crt", or the number used by CPCESP
static int videoIndex(std::string const & v) {
  for (int i = 0; i < VIDEO_COUNT; ++i)
    if (strcasecmp(v.c_str(), VIDEO_INFO[i].key) == 0) return i;
  if (strcasecmp(v.c_str(), "vga") == 0) return VIDEO_VGA;
  if (strcasecmp(v.c_str(), "crt") == 0) return VIDEO_CRT;
  if (v.size() == 1 && v[0] >= '0' && v[0] <= '9' && v[0] - '0' < VIDEO_COUNT) return v[0] - '0';
  return -1;
}

static int offset(std::string const & v) {
  int n = atoi(v.c_str());
  return n < -16 ? -16 : (n > 16 ? 16 : n);
}

void Config::load() {
  struct stat st;
  if (stat(INI, &st) != 0) {
    // recover from an interrupted save, or start from the template
    if (stat(TMP, &st) == 0) rename(TMP, INI);
    else {
      FILE * f = fopen(INI, "wb");
      if (f) { fputs(TEMPLATE, f); fclose(f); }
      created = true;
    }
  }
  std::string text = readAll(INI), key, value;
  for (size_t p = 0; p < text.size(); ) {
    size_t e = text.find('\n', p);
    if (e == std::string::npos) e = text.size();
    if (parse(text.substr(p, e - p), key, value)) {
      if (key == "autoboot") {
        int n = atoi(value.c_str());
        autoboot = n < 0 ? 0 : (n > 600 ? 600 : n);
      } else if (key == "video") {
        if (videoIndex(value) >= 0) { video = (VideoMode)videoIndex(value); videoAuto = false; }
        else if (strcasecmp(value.c_str(), "auto") == 0) videoAuto = true;
      } else if (key == "video_try") {
        videoTry = videoIndex(value);
      } else if (key == "scan_seconds") {
        int n = atoi(value.c_str());
        scanSeconds = n < 2 ? 2 : (n > 10 ? 10 : n);
      } else if (key == "verify") {
        verify = atoi(value.c_str()) != 0;
      } else if (key == "joystick_sync") {
        joystickSync = atoi(value.c_str()) != 0;
      } else if (key == "bluetooth") {
        bluetooth = atoi(value.c_str()) != 0;
      } else if (key == "bluetooth_share") {
        bluetoothShare = atoi(value.c_str()) != 0;
      } else if (key == "screensaver") {
        screensaver = std::max(0, std::min(60, atoi(value.c_str())));
      } else if (key == "ps2_port2") {
        ps2Port2 = value != "off" && value != "0";
      } else if (key == "video_sync") {
        videoSync = atoi(value.c_str()) != 0;
      } else if (key == "log") {
        log = atoi(value.c_str()) != 0;
      } else if (key == "filter") {
        for (int i = 0; i < FILTER_COUNT; ++i)
          if (strcasecmp(value.c_str(), FILTER_KEY[i]) == 0) filter = (Filter)i;
        if (!strcasecmp(value.c_str(), "release_candidate")) filter = FILTER_RC;
        if (!strcasecmp(value.c_str(), "compatible")) filter = FILTER_ALL;  // older loaders
      } else if (key == "default") {
        defaultBoot = value;
      } else if (key == "center_x") {
        centerX = offset(value);
      } else if (key == "center_y") {
        centerY = offset(value);
      } else if (key == "wifi_ssid") {
        wifiSsid = value;
      } else if (key == "wifi_password") {
        wifiPassword = value;
      } else if (key == "wifi_mode") {
        wifiAccessPoint = strcasecmp(value.c_str(), "ap") == 0;
      } else if (key == "ap_password") {
        apPassword = value;
      } else if (key == "hostname") {
        // letters, digits and '-' only, as mDNS names
        std::string h;
        for (char c : value) if (isalnum((unsigned char)c) || c == '-') h += tolower((unsigned char)c);
        if (!h.empty()) hostname = h.substr(0, 32);
      } else if (key == "update_repo") {
        if (!value.empty()) updateRepo = value;
      } else if (key == "repo_espectrum") {
        emulatorRepo[0] = value;
      } else if (key == "repo_cpcesp") {
        emulatorRepo[1] = value;
      } else if (key == "repo_mspx") {
        emulatorRepo[2] = value;
      } else if (key == "update_channel") {
        updatePrereleases = strcasecmp(value.c_str(), "prerelease") == 0;
      } else if (key == "update_check") {
        updateCheck = strcasecmp(value.c_str(), "off") == 0 ? 0 : strcasecmp(value.c_str(), "start") == 0 ? 2 : 1;
      } else if (key == "keyboard") {
        keyboard = value;
      } else if (key == "sd_khz") {
        int n = atoi(value.c_str());
        sdKHz = n < 400 ? 400 : (n > 40000 ? 40000 : n);
      } else if (key == "language") {
        for (int i = 0; i < LANG_COUNT; ++i)
          if (strcasecmp(value.c_str(), LANG_CODE[i]) == 0) lang = (Lang)i;
      }
    }
    p = e + 1;
  }
}

bool Config::save() const {
  const int KEYS = 21;
  const char * keys[KEYS] = { "autoboot", "video", "video_try", "language", "log", "filter", "video_sync", "verify",
                              "wifi_ssid", "wifi_password", "wifi_mode", "ap_password", "keyboard",
                              "scan_seconds", "center_x", "center_y", "update_channel", "joystick_sync", "screensaver",
                              "bluetooth", "bluetooth_share" };
  char number[12], scan[12], cx[12], cy[12], saver[12];
  snprintf(saver, sizeof(saver), "%d", screensaver);
  snprintf(number, sizeof(number), "%d", autoboot);
  snprintf(scan, sizeof(scan), "%d", scanSeconds);
  snprintf(cx, sizeof(cx), "%d", centerX);
  snprintf(cy, sizeof(cy), "%d", centerY);
  const char * values[KEYS] = { number, videoAuto ? "auto" : VIDEO_INFO[video].key, videoTry >= 0 ? VIDEO_INFO[videoTry].key : nullptr,
                                LANG_CODE[lang], log ? "1" : "0", FILTER_KEY[filter],
                                videoSync ? "1" : "0", verify ? "1" : "0",
                                wifiSsid.c_str(), wifiPassword.c_str(), wifiAccessPoint ? "ap" : "station",
                                apPassword.c_str(), keyboard.c_str(), scan, cx, cy,
                                updatePrereleases ? "prerelease" : "stable", joystickSync ? "1" : "0", saver,
                                bluetooth ? "1" : "0", bluetoothShare ? "1" : "0" };
  bool done[KEYS] = {};

  std::string text = readAll(INI), out, key, value;
  for (size_t p = 0; p < text.size(); ) {
    size_t e = text.find('\n', p);
    if (e == std::string::npos) e = text.size();
    std::string line = text.substr(p, e - p);
    p = e + 1;
    int found = -1;
    if (parse(line, key, value))
      for (int i = 0; i < KEYS; ++i)
        if (key == keys[i]) found = i;
    if (found < 0) out += line + "\n";
    else if (!done[found]) {
      done[found] = true;
      if (values[found]) out += std::string(keys[found]) + "=" + values[found] + "\n";
    }
  }
  for (int i = 0; i < KEYS; ++i)
    if (!done[i] && values[i]) out += std::string(keys[i]) + "=" + values[i] + "\n";

  FILE * f = fopen(TMP, "wb");
  if (!f) return false;
  bool ok = fwrite(out.data(), 1, out.size(), f) == out.size();
  ok = (fclose(f) == 0) && ok;
  if (!ok) return false;
  remove(INI);
  return rename(TMP, INI) == 0;
}
