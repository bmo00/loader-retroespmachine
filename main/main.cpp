// Boot menu for the TTGO VGA32.
// Video mode at power on: hold 1, 2 or 3 with Q (VGA 60 Hz), W (VGA 50 Hz) or E (CRT), or 4+W
// (VGA 720x576 50Hz), as in CPCESP. V alone, the first start or video=auto: try the modes in turn.
// Keys: arrows, PgUp/PgDn, Home/End, ENTER, DEL reset settings, F filter, O options (language,
//       checks, log), C thanks to Eremus, CTRL+ALT+DEL or F12 restart,
//       V video mode (VGA / CRT 15 kHz), W firmware files over WiFi (WiFi mode), F1 help.
// SD layout: /loader.ini                          settings
//            /.loader/firmwares/<emulator>/*.bin  firmware files, official names work as they are
//            /.loader/settings/<emulator>/...      settings saved for each firmware
//            /.loader/cache/                      fingerprints and compatibility
//            /.loader/update.bin                  a new version of the loader, installed at start-up
#include "esp_heap_caps.h"
#include "netmem.h"
#include "bt.h"
#include <stdio.h>
#include <algorithm>
#include "esp_ota_ops.h"
#include "esp_timer.h"
#include "fabgl.h"
#include "catalog.h"
#include "config.h"
#include "logger.h"
#include "menu.h"
#include "fingerprint.h"
#include "sdcard.h"
#include "board.h"
#include "input.h"
#include "zxkeyboard.h"
#include "restart.h"
#include "swap.h"
#include "ui.h"

static fabgl::PS2Controller PS2;
static Ui ui;
static Config config;

static int64_t nowMs() { return esp_timer_get_time() / 1000; }

static bool mountCard() { return sdMount(19000); }

// remounts with the clock of loader.ini, back to the safe one if the card does not answer
static void setCardClock(int kHz) {
  if (kHz != 19000) {
    sdUnmount();
    if (!sdMount(kHz)) {
      LOG("SD clock %d kHz failed, using 19000", kHz);
      if (!mountCard()) restartToMenu();
    }
  }
  LOG("SD clock %d kHz", sdClockKHz());
}

// The video mode is only set once per boot: switching it while running proved unreliable,
// so the loader restarts into itself instead.
static void startVideo(VideoMode mode) {
  int64_t t = nowMs();
  ui.begin(&PS2, mode, config.centerX, config.centerY);
  LOG("video mode %d ready in %d ms, %u bytes free", mode, (int)(nowMs() - t), (unsigned)esp_get_free_heap_size());
}

// moves the selected version to one the filter shows; true if it had to show a message
static bool applyFilter(std::vector<Emulator> const & list, std::vector<int> & ver, int sel, std::string const & loaded) {
  Emulator const & e = list[sel];
  bool message = false;  // the filter no longer reads the files
  ver[sel] = snapVersion(visibleVersions(e, ui.filter, loaded, ui.pinned), ver[sel]);
  saveCompatCache(list);
  return message;
}

static void waitKey() {
  bool down = false;
  PS2.keyboard()->emptyVirtualKeyQueue();
  do PS2.keyboard()->getNextVirtualKey(&down, -1); while (!down);
}

// Tries the modes one by one, the most compatible first, until ENTER is pressed.
static VideoMode scanVideo() {
  static const VideoMode ORDER[] = { V_VGA400_60, V_VGA720X576_50, V_VGA384_60, V_VGA384_50, V_VGA400_50,
                                     V_VGA720_60, V_VGA720_50, V_CRT384, V_CRT768 };
  const int n = sizeof(ORDER) / sizeof(ORDER[0]);
  ui.begin(&PS2, ORDER[0], config.centerX, config.centerY);
  ui.loadImages({});
  PS2.keyboard()->emptyVirtualKeyQueue();
  for (int i = 0; ; i = (i + 1) % n) {
    if (i) ui.setMode(ORDER[i], config.centerX, config.centerY);
    LOG("video scan: %s", VIDEO_INFO[ORDER[i]].key);
    int64_t end = nowMs() + config.scanSeconds * 1000;
    for (int shown = -1; ; ) {
      int left = (int)((end - nowMs() + 999) / 1000);
      if (left <= 0) break;
      if (left != shown) ui.scanScreen(shown = left);
      bool down = false;
      auto k = PS2.keyboard()->getNextVirtualKey(&down, 100);
      if (down && (k == fabgl::VK_RETURN || k == fabgl::VK_KP_ENTER)) return ORDER[i];
    }
  }
}

static void tryVideoMode(int mode) {
  if (mode < 0 || mode == config.video || (mode == V_CRT384 && config.video == V_CRT384_2E)) return;
  config.videoTry = mode;
  if (config.save()) restartToMenu();
  config.videoTry = -1;
}

#define SCAN_KEY -2

// Keys held at power on, as in the emulators: 1, 2 or 3 and Q, W or E, or 4+W. -1 if none,
// SCAN_KEY if V alone: look for a mode.
static int bootKeys(int64_t until) {
  auto kb = PS2.keyboard();
  int digit = 0; char letter = 0;
  std::string seen;  // for the log: what the keyboard sent
  do {
    bool down = false;
    fabgl::VirtualKey k;
    while ((k = kb->getNextVirtualKey(&down, 0)) != fabgl::VK_NONE) {
      if (!down) continue;
      if (seen.size() < 60) seen += std::to_string((int)k) + " ";
      if (k == fabgl::VK_1) digit = 1;
      else if (k == fabgl::VK_2) digit = 2;
      else if (k == fabgl::VK_3) digit = 3;
      else if (k == fabgl::VK_4) digit = 4;
      else if (k == fabgl::VK_q || k == fabgl::VK_Q) letter = 'Q';
      else if (k == fabgl::VK_w || k == fabgl::VK_W) letter = 'W';
      else if (k == fabgl::VK_e || k == fabgl::VK_E) letter = 'E';
      else if (k == fabgl::VK_v || k == fabgl::VK_V) letter = 'V';
    }
    if (kb->isVKDown(fabgl::VK_1)) digit = 1;
    if (kb->isVKDown(fabgl::VK_2)) digit = 2;
    if (kb->isVKDown(fabgl::VK_3)) digit = 3;
    if (kb->isVKDown(fabgl::VK_4)) digit = 4;
    if (digit && letter && letter != 'V') {
      LOG("boot keys: %d+%c (keys %s)", digit, letter, seen.c_str());
      return videoFromKeys(digit, letter);
    }
    vTaskDelay(pdMS_TO_TICKS(10));
  } while (nowMs() < until);
  LOG("boot keys: none complete, keyboard %s, keys seen: %s", kb->isKeyboardAvailable() ? "ok" : "not answering",
      seen.empty() ? "none" : seen.c_str());
  return letter == 'V' || kb->isVKDown(fabgl::VK_v) || kb->isVKDown(fabgl::VK_V) ? SCAN_KEY : -1;
}

RTC_NOINIT_ATTR uint32_t loaderMode;
void networkMain();  // net/net_main.cpp: the WiFi mode, never returns

extern "C" void app_main() {
  if (loaderMode == LOADER_MODE_NETWORK) {
    loaderMode = 0;  // a reset from there comes back to the menu
    networkMain();
  }
  loaderMode = 0;
  size_t netFreed = netMemoryRelease();  // the menu: the static memory of the WiFi code to the heap
  BoardInfo board = detectBoard();  // before PS/2: it uses GPIO 26 and 27 for a moment
  inputBegin(PS2, board);  // keyboard and joysticks (ESPjoy)
  if (board.zxKeyboard || board.mcpKeyboard) zxStart(PS2.keyboard(), board.zxKeyboard ? ZX_SHIFT_REGISTER : ZX_MCP23017);  // the membrane too, into the same queue
  int64_t keyboardStart = nowMs();

  if (!mountCard()) {
    // without a card the settings are unknown: show the message in VGA, then restart
    startVideo(VIDEO_VGA);
    ui.message(S_INSERT_SD);
    do vTaskDelay(pdMS_TO_TICKS(1000)); while (!mountCard());
    restartToMenu();
  }
  config.load();
  ui.lang = config.lang;
  ui.filter = config.filter;
  ui.videoSync = config.videoSync;
  ui.verify = config.verify;
  logToCard(config.log);
  if (config.ps2Port2) inputStartPort1();  // second PS/2 port, unless ps2_port2=off
  setCardClock(config.sdKHz);
  LOG("version %s, autoboot %d s, video %d, try %d", esp_ota_get_app_description()->version,
      config.autoboot, config.video, config.videoTry);
  LOG("memory: %u bytes of the WiFi code given to the heap, %u free", (unsigned) netFreed, (unsigned) esp_get_free_heap_size());
  board.sdMiso = sdMisoPin();
  classifyBoard(board);
  ui.board = boardShortName(board.board) ? boardShortName(board.board) : "";
  ui.membrane = board.zxKeyboard || board.mcpKeyboard;
  ui.keyboard = inputKeyboard();  // port 0 answered its reset (port 1 may tell later)
  LOG("PS/2 keyboard %s", ui.keyboard ? "found" : "not found yet");
  hostBoard.psramKB = board.psramKB;
  hostBoard.espectrumPlus = board.board == BOARD_ESPECTRUM_PLUS;
  hostBoard.zxBoard = board.zxKeyboard || board.mcpKeyboard;
  LOG("%s", boardSummary(board).c_str());

  // the keys win over everything and need no confirmation: they are the way back to a picture
  int forced = bootKeys(keyboardStart + 1500);
  bool scan = forced == SCAN_KEY || (forced < 0 && config.videoTry < 0 && (config.created || config.videoAuto));
  if (forced >= 0) {
    LOG("video mode %s forced with %s", VIDEO_INFO[forced].key, VIDEO_INFO[forced].keys);
    config.video = (VideoMode)forced;
    config.videoAuto = false;
    config.videoTry = -1;
    config.save();
  }

  bool trying = config.videoTry >= 0;
  VideoMode mode = trying ? (VideoMode)config.videoTry : config.video;
  if (trying) {
    // forget the trial before showing it: a reset or power cut goes back to the old mode
    config.videoTry = -1;
    config.save();
  }
  if (scan) {
    mode = scanVideo();
    LOG("video mode %s chosen in the search", VIDEO_INFO[mode].key);
    config.video = mode;
    config.videoAuto = false;
    config.save();
  } else startVideo(mode);
  ui.splash();
  {
    uint64_t bytes = sdCapacity();
    char size[24];
    if (bytes >= 1000000000ull) snprintf(size, sizeof(size), "%u GB", (unsigned)((bytes + 500000000ull) / 1000000000ull));
    else snprintf(size, sizeof(size), "%u MB", (unsigned)(bytes / 1000000));
    ui.splashRow(0, S_SPLASH_CARD, bytes ? size : "OK");
  }
  ui.splashRow(1, S_SPLASH_BOARD, ui.board.empty() ? STRINGS[S_BOARD_SHORT_UNKNOWN][ui.lang] : ui.board, CYAN);
  ui.splashRow(2, S_SPLASH_VIDEO, VIDEO_INFO[mode].name, CYAN);
  ui.splashRow(3, S_SPLASH_EMULATORS, "");

  // everything is read before asking about the video mode, so the menu appears right after the answer
  int64_t t = nowMs();
  createFolders();
  std::vector<Emulator> list = scanCatalog();
  LOG("%d emulators found in %d ms", (int)list.size(), (int)(nowMs() - t));
  while (list.empty()) {
    ui.message(S_NO_BIN);
    vTaskDelay(pdMS_TO_TICKS(5000));
    list = scanCatalog();
  }
  {
    int versions = 0;
    for (auto const & e : list) versions += e.versions.size();
    ui.splashRow(3, S_SPLASH_EMULATORS, std::to_string(list.size()));
    ui.splashRow(4, S_SPLASH_VERSIONS, std::to_string(versions));
  }
  ui.loadImages(list);

  // preselect what is currently flashed
  std::string loaded = loadedId();
  std::vector<int> ver(list.size(), 0);
  int sel = 0; bool found = false;
  for (int i = 0; i < (int)list.size(); ++i) {
    int last = rememberedVersion(list[i]);
    ver[i] = last >= 0 ? last : defaultVersion(list[i]);
    for (int j = 0; j < (int)list[i].versions.size(); ++j)
      if (list[i].versions[j].id == loaded) { sel = i; ver[i] = j; found = true; }
  }
  // default= in loader.ini wins over the loaded firmware
  if (!config.defaultBoot.empty()) {
    int e, v;
    if (findVersion(list, config.defaultBoot, e, v)) {
      sel = e;
      if (v >= 0) ver[e] = v;
      ui.pinned = list[e].versions[ver[e]].id;
      found = true;
    } else LOG("default=%s not found", config.defaultBoot.c_str());
  }
  loadFingerprints(list);  // fingerprints and what each image needs, always
  applyFilter(list, ver, sel, loaded);
  LOG("card read in %d ms, loaded: %s", (int)(nowMs() - t), loaded.empty() ? "none" : loaded.c_str());

  // a new version of the loader left on the card by the WiFi mode (or the second step of its
  // installation): it only comes back when there is nothing to install, or on failure
  {
    ui.menu(list, ver, sel, loaded, 0);
    Failure f = updateLoader(ui);
    if (failed(f)) { ui.error(f); waitKey(); }
    loaded = loadedId();  // none after the first step of an update that failed later
  }

  // Bluetooth pads, or their memory back to the heap; after the update above, which writes the
  // flash and restarts
  bluetoothBegin(config.bluetooth, board.psramKB > 0, config.bluetoothShare ? espectrumSpace(loaded) : nullptr);

  if (trying) {
    ui.menu(list, ver, sel, loaded, 0);
    PS2.keyboard()->emptyVirtualKeyQueue();
    if (!ui.confirmVideoMode()) restartToMenu();
  }

  // auto boot only if something is already loaded or default= is set, and not right after changing the video mode
  int countdown = found && !trying ? config.autoboot : 0;
  int64_t deadline = nowMs() + countdown * 1000;
  ui.menu(list, ver, sel, loaded, countdown);
  if (trying) {
    config.video = mode;
    config.videoAuto = false;
    config.save();
  }
  // keys pressed while the screen was busy must not trigger anything now
  PS2.keyboard()->emptyVirtualKeyQueue();
  deadline = nowMs() + countdown * 1000;

  FingerprintWorker fingerprints;
  int64_t arrowUntil = 0;  // an arrow of the version box is lit until then
  int64_t lastKey = nowMs();  // for the screen saver
  int64_t activityAt = nowMs() + 5000;  // the PS/2 ports in the log
  int loggedKeys[2] = { -1, -1 };
  int btLogged = -1, btState = -1;  // Bluetooth changes in the log and at the foot
  for (;;) {
    bool down = false;
    // fingerprints are computed in small steps while no key is waiting
    bool working = !fingerprints.idle(list);
    int wait = working ? 0 : countdown > 0 ? 100 : -1;
    if (arrowUntil) wait = std::max<int>(0, std::min<int64_t>(wait < 0 ? 1000 : wait, arrowUntil - nowMs()));
    // the screen saver after screensaver= minutes without a key (not while counting down to a boot)
    int64_t saverAt = config.screensaver && countdown <= 0 ? lastKey + config.screensaver * 60000LL : 0;
    if (saverAt) wait = std::max<int>(0, std::min<int64_t>(wait < 0 ? saverAt - nowMs() : wait, saverAt - nowMs()));
    wait = wait < 0 ? 5000 : std::min(wait, 5000);
    fabgl::VirtualKey k = PS2.keyboard()->getNextVirtualKey(&down, wait);
    if (nowMs() >= activityAt) {
      // what reached each PS/2 port, even when no key gets to the menu (diagnosis of adapters)
      activityAt = nowMs() + 5000;
      for (int p = 0; p < 2; ++p) {
        int keys, pads, last;
        inputActivity(p, keys, pads, last);
        if (keys != loggedKeys[p]) {
          loggedKeys[p] = keys;
          LOG("PS/2 port %d: %d keys since start-up, %d from a joystick, last %d", p, keys, pads, last);
        }
      }
    }
    if (bluetoothRevision() != btLogged) {
      btLogged = bluetoothRevision();
      BtPad pads[BT_PADS_MAX];
      int n = bluetoothPads(pads), on = 0;
      for (int i = 0; i < n; ++i) on += pads[i].seat >= 0;
      BtStatus st = bluetoothStatus();
      int mark = st == BT_ON || st == BT_STARTING ? (bluetoothPairingLeft() > 0 ? 2 : 1) : 0;
      int state = (int) st * 10000 + mark * 1000 + n * 10 + on;  // what the log says, not the batteries
      if (state != btState) {
        btState = state;
        for (int i = 0; i < n; ++i)
          if (pads[i].seat >= 0) LOG("Bluetooth %s %s: %s", pads[i].keyboard ? "keyboard" : "pad",
                                     pads[i].keyboard ? "" : std::to_string(pads[i].seat + 1).c_str(), pads[i].name);
        LOG("Bluetooth status %d%s, %d paired, %d connected, %u bytes free, largest block %u", (int) st,
            mark == 2 ? " (pairing)" : "", n, on, (unsigned) esp_get_free_heap_size(),
            (unsigned) heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
      }
      // the mark at the foot of the menu
      if (mark != ui.btMark || on != ui.btConnected) {
        ui.btMark = mark;
        ui.btConnected = on;
        ui.menu(list, ver, sel, loaded, countdown, true);
      }
    }
    if (arrowUntil && nowMs() >= arrowUntil) { arrowUntil = 0; ui.versionArrows(-1); }
    if (k != fabgl::VK_NONE) lastKey = nowMs();
    else if (saverAt && nowMs() >= saverAt) {
      LOG("screen saver");
      ui.screensaver();
      lastKey = nowMs();
      ui.menu(list, ver, sel, loaded, 0, true);
      continue;
    }
    if (working && k == fabgl::VK_NONE) {
      Version const & shown = list[sel].versions[ver[sel]];
      Version const * finished = fingerprints.step(list, &shown);
      if (finished) {
        LOG("fingerprint %s: %d%s%s", finished->id.c_str(), finished->check,
            finished->dbVersion ? " " : "", finished->dbVersion ? finished->dbVersion : "");
        if (finished == &shown) ui.menu(list, ver, sel, loaded, countdown, false);
      }
    }
    // a joystick shows itself with its first button: logged and marked at the foot of the menu
    // and the texts name the keys of what was used last, joystick or keyboard
    if (inputPads() != ui.pads || inputPadLast() != ui.pad || inputKeyboard() != ui.keyboard) {
      int fresh = inputPads() & ~ui.pads;
      for (int p = 0; p < 2; ++p) if (fresh >> p & 1) LOG("joystick %d found (ESPjoy)", p + 1);
      ui.pads = inputPads();
      ui.pad = inputPadLast();
      if (inputKeyboard() && !ui.keyboard) LOG("PS/2 keyboard found");
      ui.keyboard = inputKeyboard();
      ui.menu(list, ver, sel, loaded, countdown, true);
    }
    bool boot = false;
    static int logged = 0;  // the first keys, to check keyboards (PS/2 and membrane)
    if (k != fabgl::VK_NONE && logged < 12) { ++logged; LOG("key %d %s", (int)k, down ? "down" : "up"); }
    if (k != fabgl::VK_NONE && down) {
      countdown = 0;
      int n = list.size();
      bool partial = false;  // the menu only redraws what changed
      std::vector<int> visible = visibleVersions(list[sel], ui.filter, loaded, ui.pinned);
      auto move = [&](int delta, bool wrap) { ver[sel] = stepVersion(visible, ver[sel], delta, wrap); };
      switch (k) {
        case fabgl::VK_LEFT:  sel = (sel + n - 1) % n; partial = !applyFilter(list, ver, sel, loaded); break;
        case fabgl::VK_RIGHT: sel = (sel + 1) % n;     partial = !applyFilter(list, ver, sel, loaded); break;
        case fabgl::VK_UP:    move(-1, true); partial = true; break;
        case fabgl::VK_DOWN:  move(1, true);  partial = true; break;
        case fabgl::VK_PAGEUP:   case fabgl::VK_KP_PAGEUP:   move(-10, false); partial = true; break;
        case fabgl::VK_PAGEDOWN: case fabgl::VK_KP_PAGEDOWN: move(10, false);  partial = true; break;
        case fabgl::VK_HOME: case fabgl::VK_KP_HOME: move(-(int)visible.size(), false); partial = true; break;
        case fabgl::VK_END:  case fabgl::VK_KP_END:  move(visible.size(), false);       partial = true; break;
        case fabgl::VK_f: case fabgl::VK_F:
          ui.filter = config.filter = (Filter)((ui.filter + 1) % FILTER_COUNT);
          config.save();
          partial = !applyFilter(list, ver, sel, loaded);
          break;
        case fabgl::VK_F12: restartToMenu();  // ESP32 reset, as in ESPectrum
        case fabgl::VK_v: case fabgl::VK_V: {
          int chosen = ui.chooseVideo();
          if (ui.videoSync != config.videoSync) { config.videoSync = ui.videoSync; config.save(); }
          tryVideoMode(chosen);
          break;
        }
        case fabgl::VK_F1: ui.help(); waitKey(); break;
        case fabgl::VK_w: case fabgl::VK_W:
          fingerprints.stop();
          ui.step(S_NET_START);
          LOG("WiFi mode");
          restartToNetwork();  // the same app, started again with all the memory for WiFi
        case fabgl::VK_c: case fabgl::VK_C: ui.credits(); break;
        case fabgl::VK_b: case fabgl::VK_B: ui.bluetooth(config); break;
        case fabgl::VK_o: case fabgl::VK_O: {
          bool wasVerify = config.verify;
          ui.options(config);
          // saved and applied at once
          ui.lang = config.lang;
          ui.verify = config.verify;
          ui.videoSync = config.videoSync;
          logToCard(config.log);
          if (!config.save()) { ui.error({ S_ERR_SAVE, "loader.ini" }); waitKey(); }
          LOG("options: language %s, verify %d, video sync %d, joystick sync %d, log %d, prereleases %d, autoboot %d, "
              "screen saver %d min, scan %d s, center %d %d", LANG_CODE[config.lang], config.verify, config.videoSync,
              config.joystickSync, config.log, config.updatePrereleases, config.autoboot, config.screensaver,
              config.scanSeconds, config.centerX, config.centerY);
          (void) wasVerify;  // fingerprints are always computed; verify only shows them
          break;
        }
        case fabgl::VK_DELETE: case fabgl::VK_KP_DELETE: case fabgl::VK_BACKSPACE:  // DELETE on the membrane
          // CTRL+ALT+DEL restarts the loader, as ESPectrum does with the ESP32
          if ((PS2.keyboard()->isVKDown(fabgl::VK_LCTRL) || PS2.keyboard()->isVKDown(fabgl::VK_RCTRL)) &&
              (PS2.keyboard()->isVKDown(fabgl::VK_LALT) || PS2.keyboard()->isVKDown(fabgl::VK_RALT)))
            restartToMenu();
          if (ui.confirm(S_Q_RESET)) {
            Failure f = resetSettings(list[sel].versions[ver[sel]]);
            if (failed(f)) { ui.error(f); waitKey(); }
            else ui.notice(S_RESET_DONE);
          }
          break;
        case fabgl::VK_RETURN: case fabgl::VK_KP_ENTER: boot = true; break;
        default: break;
      }
      if (!boot) {
        PS2.keyboard()->emptyVirtualKeyQueue();
        ui.menu(list, ver, sel, loaded, 0, !partial);
        // the arrow of the way the version moved lights up for a moment, so the key is seen
        bool upKey = k == fabgl::VK_UP || k == fabgl::VK_PAGEUP || k == fabgl::VK_KP_PAGEUP || k == fabgl::VK_HOME || k == fabgl::VK_KP_HOME;
        bool downKey = k == fabgl::VK_DOWN || k == fabgl::VK_PAGEDOWN || k == fabgl::VK_KP_PAGEDOWN || k == fabgl::VK_END || k == fabgl::VK_KP_END;
        if (upKey || downKey) { ui.versionArrows(upKey ? 2 : 3); arrowUntil = nowMs() + 150; }
      }
    } else if (countdown > 0) {
      // measured against the clock, so key releases or slow redraws cannot stall it
      int left = (int)((deadline - nowMs() + 999) / 1000);
      if (left <= 0) { countdown = 0; boot = true; }
      else if (left != countdown) { countdown = left; ui.countdown(countdown); }
    }
    if (boot && visibleVersions(list[sel], ui.filter, loaded, ui.pinned).empty()) {  // nothing of the filter's kind
      boot = false;
      ui.menu(list, ver, sel, loaded, 0);
    }
    if (boot && config.verify && list[sel].versions[ver[sel]].check == CHECK_MISMATCH && !ui.confirm(S_Q_MISMATCH)) {
      boot = false;
      ui.menu(list, ver, sel, loaded, 0);
    }
    if (boot) {
      fingerprints.stop();  // the card is needed for flashing
      rememberVersion(list[sel].versions[ver[sel]].id);
      // the pads are let go and the radio stops: the flash is written with nothing else running
      bool radio = bluetoothStop();
      if (radio) LOG("Bluetooth stopped");
      ui.error(launch(list[sel].versions[ver[sel]], ui, config.videoSync ? config.video : -1, config.joystickSync,
                      config.bluetoothShare && radio));  // only returns on failure
      // Bluetooth only comes back with a restart: after a key, or by itself (the pad cannot press one now)
      int64_t until = radio ? nowMs() + 20000 : 0;
      do { k = PS2.keyboard()->getNextVirtualKey(&down, radio ? 500 : -1); } while (!(down && k != fabgl::VK_NONE) && (!radio || nowMs() < until));
      if (radio) restartToMenu();
      loaded = loadedId();
      PS2.keyboard()->emptyVirtualKeyQueue();
      ui.menu(list, ver, sel, loaded, 0);
    }
  }
}
