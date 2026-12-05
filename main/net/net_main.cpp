// WiFi mode of the loader: firmware files over WiFi, without taking the card out, and versions
// from GitHub. The same app as the menu, which starts it with the W key through a restart (restart.h),
// so it has all the memory; ESC, F12 or CTRL+ALT+DEL restart into the menu. It never touches the NVS
// partition, which holds the emulator settings.
#include "bt.h"
#include <stdio.h>
#include "esp_ota_ops.h"
#include "esp_random.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "fabgl.h"
#include "catalog.h"
#include "config.h"
#include "files.h"
#include "logger.h"
#include "netui.h"
#include "restart.h"
#include "sdcard.h"
#include "board.h"
#include "input.h"
#include "capture.h"
#include "zxkeyboard.h"
#include "update.h"
#include "updates.h"
#include "web.h"
#include "wifi.h"

// Clock of the card while WiFi is on. On a TTGO VGA32 the card gives read errors at 19 MHz, and at
// 6-10 MHz while WiFi sends (measured with /api/readtest and downloads); 4 MHz had none.
#define CARD_KHZ 4000

static fabgl::PS2Controller PS2;
// the screen and settings of the WiFi mode, made when it starts: in the menu (the same app) they take
// no memory
struct NetState { NetUi ui; Config config; };
static NetState * net;
static int keyboard = 0;

static void waitKey() {
  bool down = false;
  PS2.keyboard()->emptyVirtualKeyQueue();
  do PS2.keyboard()->getNextVirtualKey(&down, 200); while (!down && !webActivity().restart);
}

static bool save() {
  cardLock();
  bool ok = net->config.save();
  cardUnlock();
  if (!ok) { net->ui.message(N_ERR_SAVE, RED); waitKey(); }
  return ok;
}

static void startAccessPoint() {
  if (net->config.apPassword.size() < 8 || net->config.apPassword.size() > 63) {
    // no characters that look alike
    static const char ALPHABET[] = "abcdefghjkmnpqrstuvwxyz23456789";
    net->config.apPassword.clear();
    for (int i = 0; i < 10; ++i) net->config.apPassword += ALPHABET[esp_random() % (sizeof(ALPHABET) - 1)];
    save();
  }
  wifiAccessPoint(net->config.apPassword);
}

// network list and password; false if nothing changed
static bool chooseNetwork() {
  for (;;) {
    net->ui.message(N_SCANNING);
    std::vector<Network> found = wifiScan();
    int c = net->ui.chooseNetwork(found, net->config.wifiAccessPoint ? "" : net->config.wifiSsid);
    if (webActivity().restart) return false;  // a new version of this app arrived: install it
    if (c == NetUi::CHOOSE_SCAN) continue;
    if (c < 0) return false;
    if (c == NetUi::CHOOSE_OWN) {
      net->config.wifiAccessPoint = true;
      save();
      startAccessPoint();
      return true;
    }
    std::string ssid, password;
    bool open = false;
    if (c == NetUi::CHOOSE_HIDDEN) {
      if (!net->ui.input(NSTRINGS[N_NAME_PROMPT][net->ui.lang], ssid, 32, false, keyboard) || ssid.empty()) continue;
    } else {
      ssid = found[c].ssid;
      open = found[c].open;
    }
    if (ssid == net->config.wifiSsid) password = net->config.wifiPassword;
    if (!open && !net->ui.input(format(NSTRINGS[N_PASS_PROMPT][net->ui.lang], ssid.c_str()), password, 63, true, keyboard))
      continue;
    net->config.wifiSsid = ssid;
    net->config.wifiPassword = open ? "" : password;
    net->config.wifiAccessPoint = false;
    net->config.keyboard = KEYBOARDS[keyboard].code;
    save();
    wifiJoin(net->config.wifiSsid, net->config.wifiPassword);
    return true;
  }
}

[[noreturn]] static void backToMenu();

// U key: the versions on GitHub, and getting the one chosen
static void versionsScreen() {
  if (wifiStatus().state != WIFI_CONNECTED) {
    net->ui.message(N_NO_INTERNET, AMBER);
    vTaskDelay(pdMS_TO_TICKS(2500));
    return;
  }
  bool search = updatesState() != SCAN_DONE;
  int sel = 0;
  for (;;) {
    if (search) {
      updatesScan();
      bool full = true;
      while (updatesState() == SCAN_RUNNING) {
        net->ui.searching(updatesSteps(), full);
        full = false;
        vTaskDelay(pdMS_TO_TICKS(200));
      }
      net->ui.searching(updatesSteps(), full);  // how it ended, a moment
      vTaskDelay(pdMS_TO_TICKS(800));
      search = false;
    }
    PS2.keyboard()->emptyVirtualKeyQueue();
    int c = net->ui.chooseOffer(updatesResult(), sel);
    if (c < 0 || webActivity().restart) return;
    if (c == NetUi::CHOOSE_SCAN) { search = true; continue; }
    sel = c;
    Offer o = updatesResult().offers[c];
    net->ui.message(format(NSTRINGS[N_DOWNLOADING][net->ui.lang], o.asset.c_str()));
    std::string err;
    int64_t start = esp_timer_get_time() / 1000, shown = 0;
    GetResult got = updatesGet(c, [&](uint32_t done, uint32_t total) {
      int64_t now = esp_timer_get_time() / 1000;
      if (now - shown < 250 && done < total) return;  // four times a second is enough
      shown = now;
      net->ui.transfer(done, total, (int)(now - start));
    }, err);
    if (got == GET_UPDATE_SAVED) backToMenu();  // the menu installs it and comes back here
    if (got == GET_FAILED) {
      net->ui.message(format(NSTRINGS[N_GET_FAILED][net->ui.lang], (o.asset + " (" + err + ")").c_str()), RED);
      vTaskDelay(pdMS_TO_TICKS(3000));
    }
  }
}

[[noreturn]] static void backToMenu() {
  net->ui.message(N_BACK);
  LOG("WiFi mode: back to the menu");
  webStop();  // waits for a transfer in progress
  // nothing may write the log while the card is unmounted: WiFi events would, from their own task
  logToCard(false);
  wifiEnd();
  cardLock();
  sdUnmount();
  zxStop();
  fabgl::PS2Controller::end();
  restartToMenu();
}

void networkMain() {
  bluetoothBegin(false, false, nullptr);  // no Bluetooth in the WiFi mode: its memory back to the heap, before anything asks for some
  net = new NetState;  // never freed: the WiFi mode ends with a restart
  BoardInfo board = detectBoard();  // before PS/2: it uses GPIO 26 and 27 for a moment
  inputBegin(PS2, board);  // keyboard and joysticks (ESPjoy)
  if (board.zxKeyboard || board.mcpKeyboard) zxStart(PS2.keyboard(), board.zxKeyboard ? ZX_SHIFT_REGISTER : ZX_MCP23017);
  if (!sdMount(CARD_KHZ)) restartToMenu();  // the loader asks for the card
  net->config.load();
  logToCard(net->config.log);
  if (net->config.ps2Port2) inputStartPort1();  // second PS/2 port, unless ps2_port2=off
  // reset reason (esp_system.h): 1 power on, 3 software, 4 panic, 5-7 watchdogs, 9 brownout
  LOG("WiFi mode %s, %u bytes free, reset reason %d", esp_ota_get_app_description()->version,
      (unsigned) esp_get_free_heap_size(), (int) esp_reset_reason());
  board.sdMiso = sdMisoPin();
  classifyBoard(board);
  LOG("%s", boardSummary(board).c_str());
  webSetBoard(boardName(board) ? boardName(board) : "");
  webSetUpdateRepo(net->config.updateRepo);
  UpdateSettings us;
  us.loaderRepo = net->config.updateRepo;
  for (int i = 0; i < 3; ++i) us.emulatorRepo[i] = net->config.emulatorRepo[i];
  us.prereleases = net->config.updatePrereleases;
  updatesConfigure(us);
  net->ui.lang = net->config.lang;
  net->ui.membrane = board.zxKeyboard || board.mcpKeyboard;
  net->ui.board = boardShortName(board.board) ? boardShortName(board.board) : "";
  net->ui.keyboard = inputKeyboard();
  net->ui.begin(&PS2, net->config.video, net->config.centerX, net->config.centerY);
  net->ui.loadImages();
  captureLock(cardLock, cardUnlock);  // screenshots share the card with the web server
  keyboard = keyboardFor(net->config.keyboard, net->config.lang);
  PS2.keyboard()->setLayout(KEYBOARDS[keyboard].layout);
  for (auto e : EMULATOR_KEYS) removePartial(e);  // left by an interrupted transfer
  remove(LOADER_DIR "/update" UPLOAD_SUFFIX);

  if (!wifiBegin(net->config.hostname) || !webStart(net->config.lang, CARD_KHZ)) {
    LOG("WiFi mode: wifi or web server failed, %u bytes free", (unsigned) esp_get_free_heap_size());
    net->ui.message(N_NO_MEMORY, RED);
    waitKey();
    backToMenu();
  }
  if (net->config.wifiAccessPoint) startAccessPoint();
  else if (!net->config.wifiSsid.empty()) wifiJoin(net->config.wifiSsid, net->config.wifiPassword);
  else chooseNetwork();
  LOG("WiFi mode ready, %u bytes free", (unsigned) esp_get_free_heap_size());

  bool full = true;
  uint32_t serial = ~0u;
  WifiStatus last;
  int64_t redraw = 0;
  PS2.keyboard()->emptyVirtualKeyQueue();
  for (;;) {
    WifiStatus w = wifiStatus();
    Activity a = webActivity();
    static int pads = 0;
    if (inputPads() != pads) {
      for (int p = 0; p < 2; ++p) if ((inputPads() & ~pads) >> p & 1) LOG("joystick %d found (ESPjoy)", p + 1);
      pads = inputPads();
      net->ui.pads = pads;
      full = true;
    }
    if (inputKeyboard() != net->ui.keyboard) { net->ui.keyboard = inputKeyboard(); full = true; }
    if (inputPadLast() != net->ui.pad) { net->ui.pad = inputPadLast(); full = true; }  // key names of what was used
    int64_t now = esp_timer_get_time() / 1000;
    bool changed = w.state != last.state || w.ip != last.ip || w.ssid != last.ssid || w.lost != last.lost;
    // update_check=start: one search once the network is joined
    static bool searched = false;
    if (!searched && net->config.updateCheck == 2 && w.state == WIFI_CONNECTED) { searched = true; updatesScan(); }
    ScanState vs = updatesState();
    uint32_t rserial;
    int fresh;
    updatesSummary(rserial, fresh);
    uint32_t vserial = rserial * 4 + vs;
    static uint32_t shownVersions = ~0u;
    if (vserial != shownVersions) { shownVersions = vserial; changed = true; }
    if (full || changed || (a.serial != serial && now >= redraw)) {
      net->ui.status(w, net->config.apPassword, net->config.hostname, a, full, net->config.updateCheck ? net->ui.versionsLine(vs, fresh) : "");
      full = false;
      last = w;
      serial = a.serial;
      redraw = now + 200;  // progress at most five times a second
    }
    if (a.restart) {
      vTaskDelay(pdMS_TO_TICKS(1500));  // the page gets its answer
      backToMenu();
    }
    bool down = false;
    auto k = PS2.keyboard()->getNextVirtualKey(&down, 100);
    if (k == fabgl::VK_NONE || !down) continue;
    auto kb = PS2.keyboard();
    bool ctrlAlt = (kb->isVKDown(fabgl::VK_LCTRL) || kb->isVKDown(fabgl::VK_RCTRL)) &&
                   (kb->isVKDown(fabgl::VK_LALT) || kb->isVKDown(fabgl::VK_RALT));
    if (k == fabgl::VK_ESCAPE || k == fabgl::VK_F12 ||
        (ctrlAlt && (k == fabgl::VK_DELETE || k == fabgl::VK_KP_DELETE)))
      backToMenu();
    if ((k == fabgl::VK_u || k == fabgl::VK_U) && net->config.updateCheck) {
      versionsScreen();
      full = true;
      PS2.keyboard()->emptyVirtualKeyQueue();
    }
    if (k == fabgl::VK_n || k == fabgl::VK_N) {
      chooseNetwork();
      PS2.keyboard()->setLayout(KEYBOARDS[keyboard].layout);
      full = true;
      PS2.keyboard()->emptyVirtualKeyQueue();
    }
  }
}
