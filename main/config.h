// User settings, stored in /loader.ini at the root of the card.
#pragma once
#include <string>
#include "i18n.h"

#include "video.h"
// versions shown: all, or one kind of release (Stage = STAGE_STABLE + FILTER_STABLE - filter)
enum Filter { FILTER_ALL, FILTER_STABLE, FILTER_RC, FILTER_PRERELEASE, FILTER_BETA, FILTER_ALPHA, FILTER_COUNT };

struct Config {
  int autoboot = 3;              // seconds before booting the loaded firmware, 0 disables it
  VideoMode video = VIDEO_VGA;
  bool videoAuto = true;         // video=auto (default): look for a mode at start-up
  int scanSeconds = 3;           // time on each mode while looking for one, 2 to 10
  bool created = false;          // loader.ini did not exist: first start
  bool videoSync = true;         // also set this video mode in the emulators
  bool joystickSync = true;      // turn on the joystick adapter in ESPectrum when one was found
  int screensaver = 5;           // minutes without a key before the screen saver, 0 off
  bool bluetooth = true;         // Bluetooth pads in the menu, where the board has PSRAM
  bool bluetoothShare = true;    // the pairings go to ESPectrum and come back (btshare.h)
  bool ps2Port2 = true;          // ps2_port2=auto: listen on the second PS/2 port where it is free
  bool verify = false;           // check firmware fingerprints
  int videoTry = -1;             // mode waiting for confirmation, set by the V key
  Lang lang = LANG_EN;
  bool log = false;              // also write messages to /loader.log
  Filter filter = FILTER_ALL;    // which versions the menu shows
  std::string defaultBoot;       // fixed auto boot, empty for the loaded firmware
  int centerX = 0, centerY = 0;  // picture position in CRT mode, -16 to 16
  int sdKHz = 19000;             // SD card clock; 19000 is what ESPectrum uses on this board
  // WiFi transfer (WiFi mode)
  std::string wifiSsid, wifiPassword;
  bool wifiAccessPoint = false;  // own network instead of joining one
  std::string apPassword;        // of the own network; generated the first time it is used
  std::string hostname = "retroespmachine";
  std::string keyboard;          // layout for typing: us, uk, es, it, fr, de; empty: from the language
  std::string updateRepo = "bmo00/loader-retroespmachine";  // GitHub "owner/repo" of the loader releases
  // GitHub repositories of the emulators (espectrum, cpcesp, mspx); empty: none
  std::string emulatorRepo[3] = { "EremusOne/ESPectrum", "EremusOne/CPCESP_alpha", "" };
  bool updatePrereleases = false;  // update_channel=prerelease: also offer prereleases
  int updateCheck = 1;             // 0 off, 1 manual (U key, button), 2 when the WiFi mode starts

  void load();                   // creates the file if it does not exist
  bool save() const;             // keeps the comments written by the user
};
