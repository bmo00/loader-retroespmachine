#include "netui.h"
#include <algorithm>

const KeyboardChoice KEYBOARDS[] = {
  { "us", "US", &fabgl::USLayout },          { "uk", "UK", &fabgl::UKLayout },
  { "es", "Español", &fabgl::SpanishLayout }, { "it", "Italiano", &fabgl::ItalianLayout },
  { "fr", "Français", &fabgl::FrenchLayout }, { "de", "Deutsch", &fabgl::GermanLayout },
  { "be", "Belge", &fabgl::BelgianLayout },   { "no", "Norsk", &fabgl::NorwegianLayout },
};
const int KEYBOARD_COUNT = sizeof(KEYBOARDS) / sizeof(KEYBOARDS[0]);

int keyboardFor(std::string const & code, Lang lang) {
  for (int i = 0; i < KEYBOARD_COUNT; ++i) if (code == KEYBOARDS[i].code) return i;
  static const int BY_LANG[LANG_COUNT] = { 0, 2, 0, 3, 4 };  // there is no Portuguese layout
  return BY_LANG[lang];
}

// next key down; false if the app must restart (a new version of it arrived over the web)
bool NetUi::nextKey(fabgl::VirtualKeyItem & item) {
  for (;;) {
    if (webActivity().restart) return false;
    if (ps2->keyboard()->getNextVirtualKey(&item, 200) && item.down) return true;
  }
}

const char * NetUi::t(NStr s) {
  if (!membrane && !pad) return NSTRINGS[s][lang];
  // the texts with the key names of the membrane or the joystick, made once: only when needed
  struct Entry { std::string text; int key = 0; };
  static Entry * cache = new Entry[N_COUNT];
  Entry & e = cache[s];
  int key = lang * 4 + membrane * 2 + pad + 1;
  if (e.key != key) { e.text = keys(NSTRINGS[s][lang]); e.key = key; }
  return e.text.c_str();
}

void NetUi::frame(std::string const & title) {
  clear();
  const RGB888 stripes[4] = { RED, YELLOW, GREEN, CYAN };
  for (int i = 0; i < 4; ++i) box(0, i * 2, 320, 2, stripes[i], stripes[i], 0);
  image((320 - logo.w) / 2, 14, logo);
  centered(160, 48, title, AMBER);
  foot();
}

void NetUi::message(NStr s, RGB888 color) { message(std::string(t(s)), color); }

void NetUi::message(std::string const & text, RGB888 color) {
  frame(t(N_TITLE));
  messageBar = -1;
  if (latin1(text).size() <= 33) fitted(110, text, color);
  else wrapped(106, text, color);
}

static const char * const TARGET_TITLE[TARGET_COUNT] = { "Loader", "Network", "ESPectrum", "CPCESP", "MSPX" };

// "640 KB", "1.6 MB"
static std::string size(uint32_t n) {
  char b[16];
  if (n < 1000000) snprintf(b, sizeof(b), "%u KB", (unsigned)((n + 512) / 1024));
  else snprintf(b, sizeof(b), "%u.%u MB", (unsigned)(n / 1048576), (unsigned)(n % 1048576 * 10 / 1048576));
  return b;
}

std::string NetUi::versionsLine(ScanState state, int fresh) {
  if (state == SCAN_RUNNING) {
    // the step running and how far: "Looking for versions: CPCESP (3/5)"
    std::vector<ScanStep> steps = updatesSteps();
    for (size_t i = 0; i < steps.size(); ++i)
      if (steps[i].state == STEP_WORKING) {
        std::string what = steps[i].kind == TARGET_COUNT ? t(N_SCAN_CLOCK) : TARGET_TITLE[steps[i].kind];
        return format(t(N_SEARCHING_IN), (what + " (" + std::to_string(i + 1) + "/" + std::to_string(steps.size()) + ")").c_str());
      }
    return t(N_SEARCHING);
  }
  if (state != SCAN_DONE) return "";
  return fresh ? format(t(N_FOUND_NEW), fresh) : std::string(t(N_NONE_NEW));
}

int NetUi::chooseOffer(ScanResult const & r, int sel) {
  static const char * const TITLE[TARGET_COUNT] = { "Loader", "Network", "ESPectrum", "CPCESP", "MSPX" };
  static const NStr STATE[] = { N_STATE_NEW, N_STATE_ON_CARD, N_STATE_INSTALLED, N_STATE_OLDER };
  static const RGB888 STATE_COLOR[] = { GREEN, GREY, CYAN, GREY };
  int count = r.offers.size();
  const int ROWS = 10;
  if (sel >= count) sel = 0;
  for (;;) {
    clear();
    centered(160, 8, t(N_VERSIONS), AMBER);
    if (!count) centered(160, 60, t(N_VERSIONS_EMPTY), GREY, true);
    for (size_t e = 0; e < r.errors.size() && e < 2; ++e) centered(160, 22 + e * 10, r.errors[e].substr(0, 52), RED, true);
    int first = std::max(0, std::min(sel - ROWS / 2, count - ROWS));
    for (int row = 0; row < ROWS && first + row < count; ++row) {
      int i = first + row, y = 44 + row * 15;
      Offer const & o = r.offers[i];
      bool on = i == sel;
      if (on) box(8, y - 3, 304, 14, DARK, CYAN);
      text(14, y, TITLE[o.target], on ? WHITE : GREY, true);
      std::string v = o.version + (o.prerelease ? " *" : "");
      text(80, y, v.substr(0, 24), on ? WHITE : GREY, true);
      std::string st = t(STATE[o.state]);
      text(306 - (int) latin1(st).size() * 6, y, st, STATE_COLOR[o.state], true);
    }
    if (first > 0) triangle(160, 37, 2, WHITE);
    if (first + ROWS < count) triangle(160, 196, 3, WHITE);
    centered(160, 204, t(N_VERSIONS_HELP), GREY, true);
    foot();
    fabgl::VirtualKeyItem item;
    if (!nextKey(item)) return -1;
    auto k = item.vk;
    if (k == fabgl::VK_UP && count) sel = (sel + count - 1) % count;
    else if (k == fabgl::VK_DOWN && count) sel = (sel + 1) % count;
    else if (k == fabgl::VK_PAGEUP) sel = std::max(0, sel - ROWS);
    else if (k == fabgl::VK_PAGEDOWN && count) sel = std::min(count - 1, sel + ROWS);
    else if (k == fabgl::VK_r || k == fabgl::VK_R) return CHOOSE_SCAN;
    else if (k == fabgl::VK_ESCAPE) return -1;
    else if ((k == fabgl::VK_RETURN || k == fabgl::VK_KP_ENTER) && count) return sel;
  }
}

void NetUi::status(WifiStatus const & w, std::string const & apPassword, std::string const & hostname,
                   Activity const & a, bool full, std::string const & versions) {
  RGB888 versionsColor = versions.find_first_of("123456789") != std::string::npos ? GREEN : GREY;
  if (full) {
    statusBar = -1;
    frame(t(N_TITLE));
    centered(160, 203, t(N_HELP), GREY, true);
  }
  const int CHARS = 53;  // small font, whole width
  std::string first, second, state;
  RGB888 color = WHITE;
  switch (w.state) {
    case WIFI_ACCESS_POINT:
      first = format(t(N_OWN_NETWORK), w.ssid.c_str());
      second = format(t(N_PASSWORD), apPassword.c_str());
      break;
    case WIFI_CONNECTING:
      state = w.lost ? t(N_RECONNECTING) : format(t(N_CONNECTING), w.ssid.c_str());
      color = YELLOW;
      break;
    case WIFI_CONNECTED: state = format(t(N_CONNECTED), w.ssid.c_str()); color = GREEN; break;
    case WIFI_FAILED: state = format(t(N_FAILED), w.ssid.c_str()); color = RED; break;
    case WIFI_OFF: state = t(N_NO_NETWORK); color = AMBER; break;
  }
  if (w.state == WIFI_ACCESS_POINT) {
    line(0, 68, CHARS, first, WHITE, true);
    line(0, 80, CHARS, second, YELLOW, true);
  } else {
    line(0, 68, CHARS, state, color, true);
    line(0, 80, CHARS, "", WHITE, true);
  }
  bool reachable = !w.ip.empty();
  line(0, 98, CHARS, reachable ? t(N_OPEN_BROWSER) : "", GREY, true);
  line(0, 112, 40, reachable ? "http://" + hostname + ".local" : "", CYAN, false);
  line(0, 128, 40, reachable ? "http://" + w.ip : "", WHITE, false);

  // transfer in progress and the last things done
  if (a.doing != N_COUNT) {
    line(0, 150, CHARS, format(t(a.doing), a.name.c_str()), a.doing == N_UPDATING ? YELLOW : WHITE, true);
    int pc = a.total ? (int)((uint64_t) a.done * 100 / a.total) : 0;
    bar(40, 163, 240, 8, pc, statusBar);
  } else {
    line(0, 150, CHARS, versions, versionsColor, true);
    if (statusBar >= 0 || full) { box(40, 163, 240, 8, BLACK, BLACK, 0); statusBar = -1; }
  }
  for (int i = 0; i < 3; ++i) {
    int k = (int) a.events.size() - 3 + i;
    std::string s;
    RGB888 c = GREY;
    if (k >= 0) {
      s = format(t(a.events[k].what), a.events[k].name.c_str());
      if (a.events[k].what == N_REJECTED || a.events[k].what == N_LOADER_FAILED) c = RED;
      else if (k == (int) a.events.size() - 1) c = GREEN;
    }
    line(0, 172 + i * 10, CHARS, s, c, true);
  }
}

void NetUi::progress(int percent) { bar(40, 140, 240, 12, percent, messageBar); }

void NetUi::transfer(uint32_t done, uint32_t total, int ms) {
  progress(total ? (int)((uint64_t) done * 100 / total) : 0);
  std::string s = size(done) + (total ? " / " + size(total) : "");
  if (ms > 500) s += "   " + std::to_string((unsigned)((uint64_t) done * 1000 / ms / 1024)) + " KB/s";
  line(40, 158, 30, s, GREY, false);
}

void NetUi::searching(std::vector<ScanStep> const & steps, bool full) {
  if (full) {
    frame(t(N_SEARCHING));
    box(20, 64, 280, 148, BLACK, RGB888(85, 85, 85), 1);
  }
  // per step: title and state, the repository under them in small letters
  for (size_t i = 0; i < steps.size() && i < 5; ++i) {
    ScanStep const & st = steps[i];
    int y = 70 + i * 29;
    std::string title = st.kind == TARGET_COUNT ? t(N_SCAN_CLOCK) : TARGET_TITLE[st.kind];
    std::string state;
    RGB888 color = GREY;
    char b[64];
    switch (st.state) {
      case STEP_WAITING: state = t(N_SCAN_WAITING); break;
      case STEP_WORKING:
        state = st.bytes ? format(t(N_SCAN_RECEIVING), size(st.bytes).c_str()) : std::string(t(N_SCAN_CONNECTING));
        color = AMBER;
        break;
      case STEP_DONE:
        if (st.kind == TARGET_COUNT) { state = "OK"; color = GREEN; break; }
        snprintf(b, sizeof(b), t(N_SCAN_FOUND), st.fresh, st.offers);
        state = b;
        color = st.fresh ? GREEN : CYAN;
        break;
      case STEP_FAILED: state = t(N_SCAN_ERROR); color = RED; break;
    }
    line(30, y, 13, title, WHITE, false);
    int n = latin1(state).size();
    line(134, y, 19, std::string(std::max(0, 19 - n), ' ') + state, color, false);
    line(30, y + 14, 44, st.repo, GREY, true);
  }
}

// signal strength as four bars
static int bars(int rssi) { return rssi > -55 ? 4 : rssi > -65 ? 3 : rssi > -75 ? 2 : 1; }

int NetUi::chooseNetwork(std::vector<Network> const & list, std::string const & current) {
  int count = list.size() + 2, sel = 0;
  for (int i = 0; i < (int) list.size(); ++i) if (list[i].ssid == current) sel = i;
  const int ROWS = 9;
  for (;;) {
    clear();
    centered(160, 10, t(N_NETWORKS), AMBER);
    if (list.empty()) centered(160, 30, t(N_NONE_FOUND), GREY, true);
    int first = std::max(0, std::min(sel - ROWS / 2, count - ROWS));
    for (int r = 0; r < ROWS && first + r < count; ++r) {
      int i = first + r, y = 46 + r * 16;
      bool on = i == sel;
      if (on) box(12, y - 3, 296, 15, DARK, CYAN);
      if (i < (int) list.size()) {
        Network const & n = list[i];
        text(24, y, n.ssid.substr(0, 34), n.ssid == current ? GREEN : on ? WHITE : GREY, true);
        for (int b = 0; b < 4; ++b)
          box(268 + b * 5, y + 8 - b * 2, 3, 2 + b * 2, b < bars(n.rssi) ? WHITE : RGB888(85, 85, 85),
              b < bars(n.rssi) ? WHITE : RGB888(85, 85, 85), 0);
        if (!n.open) {  // padlock
          box(254, y + 3, 7, 6, AMBER, AMBER, 0);
          box(255, y, 5, 4, on ? DARK : BLACK, AMBER, 1);
        }
      } else text(24, y, t(i == (int) list.size() ? N_HIDDEN : N_ACCESS_POINT), CYAN, true);
    }
    if (first > 0) triangle(160, 38, 2, WHITE);
    if (first + ROWS < count) triangle(160, 192, 3, WHITE);
    centered(160, 204, t(N_LIST_HELP), GREY, true);
    foot();
    fabgl::VirtualKeyItem item;
    if (!nextKey(item)) return -1;
    auto k = item.vk;
    if (k == fabgl::VK_UP) sel = (sel + count - 1) % count;
    else if (k == fabgl::VK_DOWN) sel = (sel + 1) % count;
    else if (k == fabgl::VK_PAGEUP) sel = std::max(0, sel - ROWS);
    else if (k == fabgl::VK_PAGEDOWN) sel = std::min(count - 1, sel + ROWS);
    else if (k == fabgl::VK_r || k == fabgl::VK_R) return CHOOSE_SCAN;
    else if (k == fabgl::VK_ESCAPE) return -1;
    else if (k == fabgl::VK_RETURN || k == fabgl::VK_KP_ENTER)
      return sel < (int) list.size() ? sel : sel == (int) list.size() ? CHOOSE_HIDDEN : CHOOSE_OWN;
  }
}

bool NetUi::input(std::string const & title, std::string & value, size_t maxLength, bool secret, int & keyboard) {
  std::string s = value;
  bool shown = !secret;
  ps2->keyboard()->setLayout(KEYBOARDS[keyboard].layout);
  clear();
  centered(160, 40, title, AMBER, latin1(title).size() > 38);
  centered(160, 150, t(N_INPUT_HELP), GREY, true);
  ps2->keyboard()->emptyVirtualKeyQueue();
  for (;;) {
    // the end of the text stays visible
    const int CHARS = 36;
    std::string v = shown ? s : std::string(s.size(), '*');
    if ((int) v.size() > CHARS - 1) v = v.substr(v.size() - (CHARS - 1));
    box(10, 96, 300, 24, BLACK, CYAN, 2);
    text(16, 102, v + "_", WHITE);
    line(0, 170, 53, format(t(N_LAYOUT), KEYBOARDS[keyboard].name), GREY, true);
    foot();
    fabgl::VirtualKeyItem item;
    if (!nextKey(item)) return false;
    switch (item.vk) {
      case fabgl::VK_RETURN: case fabgl::VK_KP_ENTER: value = s; return true;
      case fabgl::VK_ESCAPE: return false;
      case fabgl::VK_BACKSPACE: if (!s.empty()) s.pop_back(); break;
      case fabgl::VK_TAB: shown = !shown; break;
      case fabgl::VK_F2:
        keyboard = (keyboard + 1) % KEYBOARD_COUNT;
        ps2->keyboard()->setLayout(KEYBOARDS[keyboard].layout);
        break;
      default:
        // printable ASCII only: names with other characters can be written in loader.ini
        if (item.ASCII >= 32 && item.ASCII < 127 && s.size() < maxLength) s += (char) item.ASCII;
        break;
    }
  }
}
