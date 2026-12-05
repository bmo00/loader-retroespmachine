#include "ui.h"
#include "menu.h"
#include "layout.h"
#include "demo.h"
#include "bt.h"
#include "restart.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <new>
#include "esp_heap_caps.h"
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include "esp_timer.h"
#include "esp_ota_ops.h"

void Ui::loadImages(std::vector<Emulator> const & list) {
  if (!logo.data) {  // may be called first without emulators (video mode search)
    logo = loadImage("logo");
    for (int i = 0; i < LANG_COUNT; ++i) flags[i] = loadImage(std::string("flag_") + LANG_CODE[i]);
  }
  for (auto const & e : list) art.push_back(loadImage(e.key));
}








void Ui::message(Str s) {
  clear();
  image((320 - logo.w) / 2, 14, logo);
  centered(160, 110, tr(s), WHITE, true);
  version();
}


// Keys and what they do, two rows of four columns above the stripe (layout.h): keys in cyan, then
// the function. The filter is shown in its cell, amber when on.
void Ui::keysGrid() {
  KeysGrid g = ::keysGrid(lang, membrane, pad);
  box(0, 186, 320, 27, BLACK, BLACK, 0);
  for (int cell = 0; cell < CELLS; ++cell) {
    int c = cell % 4, y = cell >= 4 ? 202 : 190, x = g.keyX[c];
    if (cell == CELL_EMULATOR) { triangle(x + 3, y + 4, 0, CYAN); triangle(x + 11, y + 4, 1, CYAN); }
    else if (cell == CELL_VERSION) { triangle(x + 3, y + 4, 2, CYAN); triangle(x + 11, y + 4, 3, CYAN); }
    else text(x, y, g.key[cell], CYAN, true);
    if (cell != CELL_FILTER) text(g.labelX[c], y, g.label[cell], GREY, true);
  }
  filterX = g.labelX[3];
  filterChars_ = g.filterChars;
  filterShown = -1;
}

// the filter cell, when the filter changes
void Ui::filterCell() {
  if (filterShown == filter || filterX < 0) return;
  filterShown = filter;
  line(filterX, 202, filterChars_, "", GREY, true);
  text(filterX, 202, filterName(lang, filter), filter == FILTER_ALL ? GREY : AMBER, true);
}

// "Select an emulator", or the auto boot countdown in its place
void Ui::countdown(int seconds) {
  if (subtitle == seconds) return;
  subtitle = seconds;
  line(0, 48, 40, seconds > 0 ? format(tr(S_AUTOBOOT), seconds) : std::string(tr(S_SELECT)), seconds > 0 ? YELLOW : GREY, false);
}

// where the version shown is among them: a thin bar on the right of the version box, the part lit
// in amber; nothing with one version or none
void Ui::positionBar(int at, int count) {
  const int X = 307, Y = 155, H = 27;
  if (count < 2) { box(X, Y, 3, H, BLACK, BLACK, 0); return; }
  int thumb = std::max(3, H / count);
  int top = Y + (H - thumb) * at / (count - 1);
  box(X, Y, 3, H, RGB888(85, 85, 85), RGB888(85, 85, 85), 0);
  box(X, top, 3, thumb, AMBER, AMBER, 0);
}

// the arrows of the version box: lit (white) for a moment when the version changes
void Ui::versionArrows(int lit) {
  RGB888 base = arrowsShown ? AMBER : BLACK;
  triangle(14, 162, 2, lit == 2 ? WHITE : base);
  triangle(14, 174, 3, lit == 3 ? WHITE : base);
}


void Ui::screensaver() {
  if (!logo.data) return;
  fabgl::Canvas cv(&vga);
  int w = cv.getWidth(), h = cv.getHeight();
  cv.setBrushColor(BLACK);
  cv.clear();
  cv.waitCompletion(false);
  // whole screen coordinates (image() adds the origin of the layout)
  int x = (w - logo.w) / 2, y = (h - logo.h) / 2, dx = 1, dy = 1;
  ps2->keyboard()->emptyVirtualKeyQueue();
  for (;;) {
    image(x - ox, y - oy, logo, true);
    bool down = false;
    auto k = ps2->keyboard()->getNextVirtualKey(&down, 40);
    if (k != fabgl::VK_NONE && down) break;
    // one pixel a step; the opaque image covers its old place but for the line it leaves
    if (x + dx < 0 || x + dx + logo.w > w) dx = -dx;
    if (y + dy < 0 || y + dy + logo.h > h) dy = -dy;
    cv.fillRectangle(dx > 0 ? x : x + logo.w - 1, y, dx > 0 ? x : x + logo.w - 1, y + logo.h - 1);
    cv.fillRectangle(x, dy > 0 ? y : y + logo.h - 1, x + logo.w - 1, dy > 0 ? y : y + logo.h - 1);
    cv.waitCompletion(false);
    x += dx;
    y += dy;
  }
  ps2->keyboard()->emptyVirtualKeyQueue();  // the key up, and anything else pressed
}

void Ui::splash() {
  clear();
  const RGB888 stripes[4] = { RED, YELLOW, GREEN, CYAN };
  for (int i = 0; i < 4; ++i) {
    box(0, i * 2, 320, 2, stripes[i], stripes[i], 0);
    box(0, 216 + i * 2, 320, 2, stripes[3 - i], stripes[3 - i], 0);
  }
  image((320 - logo.w) / 2, 14, logo);
  centered(160, 50, tr(S_SPLASH_TITLE), AMBER);
  box(28, 72, 264, 130, BLACK, RGB888(85, 85, 85), 1);
  version();
}

void Ui::splashRow(int row, Str label, std::string const & value, RGB888 color) {
  // "label ........ value": the value at the right, dots between them
  const int X0 = 40, X1 = 280, y = 82 + row * 22;
  std::string name = latin1(tr(label)), shown = latin1(value.empty() ? "..." : value);
  if (shown.size() > 18) shown.resize(18);
  int vx = X1 - (int) shown.size() * 8, dx = X0 + (int) name.size() * 8 + 8;
  box(X0, y, X1 - X0, 13, BLACK, BLACK, 0);
  text(X0, y, tr(label), WHITE);
  if (vx - 8 > dx) text(dx, y, std::string((vx - 8 - dx) / 8, '.'), RGB888(85, 85, 85));
  text(vx, y, shown, value.empty() ? AMBER : color);
}

void Ui::menu(std::vector<Emulator> const & list, std::vector<int> const & ver, int sel,
              std::string const & loaded, int seconds, bool full) {
  if (full) {
    clear();
    const RGB888 stripes[4] = { RED, YELLOW, GREEN, CYAN };
    for (int i = 0; i < 4; ++i) box(0, i * 2, 320, 2, stripes[i], stripes[i], 0);
    image((320 - logo.w) / 2, 14, logo);
    subtitle = -1;  // drawn below, with the countdown if there is one
    box(4, 151, 312, 34, BLACK, AMBER);
    keysGrid();
    foot();
    for (auto & k : cardKey) k = -1;
  }

  // three cards, scrolling if there are more emulators; only the ones that changed are drawn
  int count = list.size();
  int first = std::max(0, std::min(sel - 1, count - 3));
  int shown = std::min(count, 3);
  int x0 = (320 - (shown * 100 + (shown - 1) * 4)) / 2;
  for (int i = 0; i < shown; ++i) {
    int n = first + i, x = x0 + i * 104;
    bool on = n == sel;
    Emulator const & e = list[n];
    int nv = visibleVersions(e, filter, loaded, pinned).size();  // what the filter lets through
    int key = ((n * 2 + on) * FILTER_COUNT + filter) * 1000 + nv;
    if (cardKey[i] == key) continue;
    cardKey[i] = key;
    box(x, 66, 100, 80, on ? DARK : BLACK, on ? CYAN : RGB888(85, 85, 85), on ? 3 : 1);
    if (art[n].data) image(x + (100 - art[n].w) / 2, 72 + (32 - art[n].h) / 2, art[n]);
    else centered(x + 50, 82, e.title.substr(0, 11), WHITE);
    centered(x + 50, 112, e.system, on ? WHITE : GREY, true);
    centered(x + 50, 128, format(tr(nv == 1 ? S_VERSIONS_ONE : S_VERSIONS_MANY), nv), on ? CYAN : GREY, true);
  }
  triangle(1, 106, 0, first > 0 ? WHITE : BLACK);
  triangle(318, 106, 1, first + shown < count ? WHITE : BLACK);

  // version box: its lines are written over the old ones
  Emulator const & e = list[sel];
  Version const & v = e.versions[ver[sel]];
  std::vector<int> visible = visibleVersions(e, filter, loaded, pinned);
  arrowsShown = visible.size() > 1;
  versionArrows(-1);
  const char * kindName = tr((Str)(S_STAGE_ALPHA + STAGE_STABLE + FILTER_STABLE - filter));
  if (visible.empty()) {  // nothing of this kind for this emulator
    line(24, 155, 34, format(tr(S_NO_VERSIONS), kindName), AMBER, false);
    line(22, 171, 47, "", GREY, true);
    positionBar(0, 0);
    countdown(seconds);
    filterCell();
    return;
  }
  line(24, 155, 34, std::string(tr(S_VERSION)) + ": " + v.shown().substr(0, 24), WHITE, false);
  char pos[40];
  int at = std::find(visible.begin(), visible.end(), ver[sel]) - visible.begin();
  positionBar(at, visible.size());
  if (visible.size() < e.versions.size())
    snprintf(pos, sizeof(pos), "%d/%d (%d)", at + 1, (int)visible.size(), (int)e.versions.size());
  else
    snprintf(pos, sizeof(pos), "%d/%d", at + 1, (int)visible.size());
  // second line in pieces of different colours: position, kind, loaded, fingerprint
  // icon: 0 none, 1 tick, 2 cross, 3 dots (fingerprint: verified, known, unknown or wrong, pending)
  struct Piece { std::string text; RGB888 color; int icon; };
  std::vector<Piece> pieces;
  pieces.push_back({ pos, GREY, 0 });
  Problem p = problem(v);
  static const Str PROBLEM_TEXT[] = { S_COUNT, S_OLD_LAYOUT, S_NEEDS_PSRAM, S_NO_ZX_KEYBOARD };
  if (p == PROBLEM_NONE) pieces.push_back({ tr((Str)(S_STAGE_ALPHA + v.stage)), GREY, 0 });
  else pieces.push_back({ tr(PROBLEM_TEXT[p]), p == PROBLEM_KEYBOARD ? AMBER : RED, 0 });
  if (v.id == loaded) pieces.push_back({ tr(S_LOADED), GREEN, 0 });
  if (verify) {
    static const int ICON[] = { 3, 2, 1, 1, 2 };  // by Check
    static const RGB888 ICON_COLOR[] = { GREY, RED, AMBER, GREEN, RED };
    pieces.push_back({ "  ", ICON_COLOR[(int)v.check], ICON[(int)v.check] });
  }
  // small font, inside the box and right of the arrows (x 10-18), which it would cover
  const int X0 = 22, CHARS = 47;
  int length = 0;
  for (size_t i = 0; i < pieces.size(); ++i) length += latin1(pieces[i].text).size() + (i ? 5 : 0);
  if (length > CHARS) length = CHARS;
  int x = X0, left = (CHARS - length) / 2;
  line(x, 171, left, "", GREY, true);
  x += left * 6;
  // the mark goes last and always whole: a line too long loses text, not the mark (a mark cut at
  // the end was drawn past the part of the line that is cleared, and stayed on the screen)
  const int END = X0 + CHARS * 6;
  int markWidth = verify ? (5 + 2) * 6 : 0;
  for (size_t i = 0; i < pieces.size(); ++i) {
    bool mark = pieces[i].icon != 0;
    int end = mark ? END : END - markWidth;
    if (i) {
      if (x + 30 > end) continue;
      line(x, 171, 5, "-", GREY, true);
      x += 30;
    }
    int n = std::min<int>(latin1(pieces[i].text).size(), (end - x) / 6);
    if (n <= 0) continue;
    line(x, 171, n, pieces[i].text, pieces[i].color, true);
    if (mark) icon(x + 2, 172, pieces[i].icon, pieces[i].color);
    x += n * 6;
  }
  if (x < END) line(x, 171, (END - x) / 6, "", GREY, true);

  countdown(seconds);
  filterCell();
}

// 8x8 marks for the fingerprint: 1 tick, 2 cross, 3 dots
void Ui::icon(int x, int y, int kind, RGB888 color) {
  if (kind == 1) {
    static const int TICK[][2] = { {0,4},{1,5},{2,6},{3,5},{4,4},{5,3},{6,2},{7,1} };
    for (auto const & p : TICK) box(x + p[0], y + p[1], 1, 2, color, color, 0);
  } else if (kind == 2) {
    for (int i = 0; i < 7; ++i) { box(x + i, y + i, 2, 1, color, color, 0); box(x + 6 - i, y + i, 2, 1, color, color, 0); }
  } else for (int i = 0; i < 3; ++i) box(x + i * 3, y + 6, 1, 1, color, color, 0);
}

void Ui::scanScreen(int seconds) {
  clear();
  // a frame on the edge of the drawing area shows whether the picture is complete
  box(0, 0, 320, 240, BLACK, WHITE, 2);
  image((320 - logo.w) / 2, 16, logo);
  centered(160, 62, tr(S_SCAN_TITLE), GREY, true);
  centered(160, 100, VIDEO_INFO[mode].name, CYAN);
  centered(160, 120, VIDEO_INFO[mode].keys, GREY, true);
  fitted(150, tr(S_SCAN_PRESS), YELLOW);
  box(40, 186, 240, 12, BLACK, BLACK, 0);
  centered(160, 186, format(tr(S_SCAN_NEXT), seconds), GREY, true);
  version();
}


void Ui::credits() {
  // only allocated while it runs: the menu needs the memory for the screen
  Demo * demo = new (std::nothrow) Demo;
  printf("loader: demo needs %u bytes, %s (largest free block %u)\n", (unsigned) sizeof(Demo),
         demo ? "ok" : "not enough memory", (unsigned) heap_caps_get_largest_free_block(MALLOC_CAP_8BIT));
  if (!demo) return;
  demo->begin(fabgl::FONT_8x13.data, lang);
  uint8_t lut[64];
  for (int i = 0; i < 64; ++i) lut[i] = vga.createRawPixel(RGB222(i & 3, i >> 2 & 3, i >> 4 & 3));
  clear();
  ps2->keyboard()->emptyVirtualKeyQueue();
  int lx = ox + (320 - logo.w) / 2;
  uint8_t * logoPixels = logo.data ? (uint8_t *) malloc(logo.w * logo.h) : nullptr;
  if (logoPixels && !expandImage(logo, logoPixels)) { free(logoPixels); logoPixels = nullptr; }
  int64_t start = esp_timer_get_time();
  for (;;) {
    demo->frame((esp_timer_get_time() - start) / 1000);
    // straight into the frame buffer: chunky pixels doubled, logo on top at full resolution
    for (int y = 0; y < 240; ++y) {
      uint8_t * row = vga.getScanline(oy + y);
      const uint8_t * src = demo->px + (y >> 1) * Demo::W;
      for (int x = 0; x < 320; ++x) row[(ox + x) ^ 2] = lut[src[x >> 1]];
      if (logoPixels && y >= 6 && y < 6 + logo.h) {
        const uint8_t * l = logoPixels + (y - 6) * logo.w;
        for (int x = 0; x < logo.w; ++x)
          if (l[x] >> 6) row[(lx + x) ^ 2] = lut[l[x] & 63];
      }
    }
    bool down = false;
    auto k = ps2->keyboard()->getNextVirtualKey(&down, 0);
    if (k != fabgl::VK_NONE && down) break;
    vTaskDelay(1);  // lets the idle task run
  }
  delete demo;
  free(logoPixels);
  clear();
}

void Ui::help() {
  clear();
  centered(160, 10, tr(S_KEYS), AMBER);
  static const char * const KEY[] = { "", "", "PgUp PgDn", "Home End", "ENTER", membrane ? "DELETE" : "DEL", "F",
                                      "Ctrl+Alt+Del", "V", "O", "C", "W", "B" };
  for (int i = 0; i < 13; ++i) {
    int y = 28 + i * 14;
    if (i < 2) {
      triangle(20, y + 5, i == 0 ? 0 : 2, CYAN);
      triangle(32, y + 5, i == 0 ? 1 : 3, CYAN);
    } else text(16, y, KEY[i], CYAN, true);
    text(96, y, tr((Str)(S_H_EMULATOR + i)), WHITE, true);
  }
  // with a joystick: its buttons in a column on the right, under a joystick
  if (pads) {
    padMark(296, 11);
    triangle(290, 33, 0, AMBER); triangle(302, 33, 1, AMBER);  // emulator: left, right
    triangle(290, 47, 2, AMBER); triangle(302, 47, 3, AMBER);  // version: up, down
    static const struct { int row; const char * button; } BUTTONS[] = { { 4, "A" }, { 9, "START" }, { 11, "MODE" } };
    for (auto const & b : BUTTONS) text(310 - (int) strlen(b.button) * 6, 28 + b.row * 14, b.button, AMBER, true);
  }
  centered(160, 212, tr(S_H_CLOSE), GREY, true);
  version();
}



void Ui::step(Str s, std::string const & detail) {
  panel();
  barDrawn = -1;  // the panel covered it
  fitted(82, tr(s), WHITE);
  if (!detail.empty()) wrapped(98, detail, CYAN);  // two lines, so file names do not leave the panel
}

void Ui::notice(Str s) {
  panel();
  if (latin1(tr(s)).size() <= 33) fitted(118, tr(s), AMBER);
  else wrapped(114, tr(s), AMBER);
  vTaskDelay(pdMS_TO_TICKS(2500));
}

void Ui::progress(int percent) {
  bar(40, 124, 240, 18, percent, barDrawn);
  line(136, 150, 6, format("%d%%", percent), WHITE, false);  // over its own background: no flicker
}

bool Ui::yesNo() {
  centered(160, 142, tr(S_YES_NO), AMBER);
  ps2->keyboard()->emptyVirtualKeyQueue();  // only keys pressed after seeing the question
  for (;;) {
    bool down = false;
    auto k = ps2->keyboard()->getNextVirtualKey(&down, -1);
    if (!down) continue;
    bool yes = k == fabgl::VK_RETURN || k == fabgl::VK_KP_ENTER;
    if (yes || k == fabgl::VK_ESCAPE) {
      step(S_WAIT);  // answer the key press at once
      return yes;
    }
  }
}

bool Ui::confirmCopy(std::string const & fromId) {
  std::string from = fromId.substr(fromId.find('/') + 1);
  panel();
  wrapped(92, format(tr(S_COPY_Q), from.c_str()), WHITE);
  return yesNo();
}

bool Ui::confirm(Str question) {
  panel();
  if (latin1(tr(question)).size() <= 33) fitted(96, tr(question), WHITE);
  else wrapped(92, tr(question), WHITE);
  return yesNo();
}

bool Ui::confirmVideoMode() {
  panel();
  centered(160, 92, tr(S_KEEP_MODE), WHITE);
  centered(160, 118, VIDEO_INFO[mode].name, CYAN);
  centered(160, 142, tr(S_YES_NO), AMBER);
  // measured against the clock, so key releases cannot restart the count
  int64_t deadline = esp_timer_get_time() + 10 * 1000000LL;
  for (int shown = -1; ; ) {
    int left = (int)((deadline - esp_timer_get_time() + 999999) / 1000000);
    if (left <= 0) return false;
    if (left != shown) {
      shown = left;
      box(140, 162, 40, 12, BLACK, BLACK, 0);
      centered(160, 163, format("%d s", left), GREY, true);
      printf("loader: confirm video mode, %d s left\n", left);
    }
    bool down = false;
    auto k = ps2->keyboard()->getNextVirtualKey(&down, 100);
    if (k == fabgl::VK_NONE || !down) continue;
    if (k == fabgl::VK_RETURN || k == fabgl::VK_KP_ENTER) return true;
    if (k == fabgl::VK_ESCAPE) return false;
  }
}


void Ui::options(Config & c) {
  enum { LANGUAGE, VERIFY, SYNC, JOYSYNC, LOG_FILE, PRERELEASES, AUTOBOOT, SAVER, SCAN, CENTER_X, CENTER_Y, BLUETOOTH, ROWS };
  // checkboxes first, then values; each row with its text
  static const Str LABEL[ROWS] = { S_OPT_LANGUAGE, S_OPT_VERIFY, S_OPT_SYNC, S_OPT_JOYSYNC, S_OPT_LOG, S_OPT_PRERELEASES,
                                   S_OPT_AUTOBOOT, S_OPT_SAVER, S_OPT_SCAN, S_OPT_CENTER_X, S_OPT_CENTER_Y,
                                   S_H_BLUETOOTH };
  static const int AUTOBOOT_STEPS[] = { 0, 1, 2, 3, 5, 10, 15, 30 };
  static const int SAVER_STEPS[] = { 0, 1, 2, 5, 10, 15, 30, 60 };
  bool crt = VIDEO_SIGNAL[mode].w > 320;  // the position only moves the picture in the CRT modes
  bool * value[ROWS] = { nullptr, &c.verify, &c.videoSync, &c.joystickSync, &c.log, &c.updatePrereleases };
  int sel = 0;
  // the next step up or down; a value from loader.ini between two steps goes to one of them
  auto step = [](int now, const int * steps, int count, int dir) {
    int at = 0;
    while (at < count - 1 && steps[at] < now) ++at;
    if (steps[at] == now) at = (at + count + dir) % count;
    else if (dir < 0) at = at > 0 ? at - 1 : 0;
    return steps[at];
  };
  // one row, over its own background: moving or changing a value only redraws the rows involved
  auto row = [&](int i) {
    int y = 30 + i * 15;  // the frames of two rows share a line
    bool usable = crt || (i != CENTER_X && i != CENTER_Y);
    if (i == sel) box(12, y - 4, 296, 16, DARK, CYAN);
    else box(12, y - 4, 296, 16, BLACK, BLACK, 0);
    if (i == LANGUAGE) {
      image(24, y - 3, flags[c.lang]);  // 14 high, inside the 14 of the row
      text(56, y + 1, tr(S_OPT_LANGUAGE), WHITE, true);
    } else if (i <= PRERELEASES) {
      checkbox(26, y, *value[i]);
      text(44, y + 1, tr(LABEL[i]), *value[i] ? WHITE : GREY, true);
      return;
    } else text(26, y + 1, tr(LABEL[i]), usable ? WHITE : GREY, true);
    if (i == BLUETOOTH) { triangle(294, y + 5, 1, CYAN); return; }  // its own screen
    std::string v;
    if (i == LANGUAGE) v = LANG_NAME[c.lang];
    else if (i == AUTOBOOT) v = c.autoboot ? format("%d s", c.autoboot) : tr(S_OFF);
    else if (i == SAVER) v = c.screensaver ? format(tr(S_MINUTES), c.screensaver) : tr(S_OFF);
    else if (i == SCAN) v = format("%d s", c.scanSeconds);
    else v = format("%+d", i == CENTER_X ? c.centerX : c.centerY);
    v = "< " + v + " >";
    text(300 - (int)latin1(v).size() * 6, y + 1, v, usable ? CYAN : GREY, true);
  };
  bool full = true;
  for (;;) {
    if (full) {
      // the language (every text) or the position of the picture changed: all again
      lang = c.lang;  // the screen itself follows the language being chosen
      setOrigin(c.centerX, c.centerY);
      clear();
      centered(160, 10, tr(S_OPTIONS), AMBER);
      for (int i = 0; i < ROWS; ++i) row(i);
      centered(160, 212, tr(S_OPT_HELP), GREY, true);
      version();
      full = false;
    }
    bool down = false;
    auto k = ps2->keyboard()->getNextVirtualKey(&down, -1);
    if (!down) continue;
    bool change = k == fabgl::VK_SPACE || k == fabgl::VK_RETURN || k == fabgl::VK_KP_ENTER;
    int dir = k == fabgl::VK_LEFT ? -1 : (k == fabgl::VK_RIGHT || change) ? 1 : 0;
    int was = sel;
    if (k == fabgl::VK_UP) sel = (sel + ROWS - 1) % ROWS;
    else if (k == fabgl::VK_DOWN) sel = (sel + 1) % ROWS;
    else if (k == fabgl::VK_ESCAPE || k == fabgl::VK_o || k == fabgl::VK_O) return;
    else if (sel >= VERIFY && sel <= PRERELEASES) { if (change) *value[sel] = !*value[sel]; }
    else if (sel == BLUETOOTH) { if (!change && k != fabgl::VK_RIGHT) continue; bluetooth(c); full = true; }
    else if (!dir) continue;
    else if (sel == LANGUAGE) { c.lang = (Lang)((c.lang + LANG_COUNT + dir) % LANG_COUNT); full = true; }
    else if (sel == AUTOBOOT) c.autoboot = step(c.autoboot, AUTOBOOT_STEPS, 8, dir);
    else if (sel == SAVER) c.screensaver = step(c.screensaver, SAVER_STEPS, 8, dir);
    else if (sel == SCAN) c.scanSeconds = std::max(2, std::min(10, c.scanSeconds + dir));
    else if (crt && sel == CENTER_X) { c.centerX = std::max(-16, std::min(16, c.centerX + dir)); full = true; }
    else if (crt && sel == CENTER_Y) { c.centerY = std::max(-16, std::min(16, c.centerY + dir)); full = true; }
    if (full) continue;
    if (was != sel) row(was);
    row(sel);
  }
}

void Ui::bluetooth(Config & c) {
  enum { ENABLE, SHARE, PAIR, FIRST_PAD };
  BtPad list[BT_PADS_MAX];
  int count = 0, sel = 0, revision = -1, left = -1;
  BtStatus status = bluetoothStatus();
  auto rowY = [](int i) { return i < FIRST_PAD ? 34 + i * 16 : 112 + (i - FIRST_PAD) * 16; };
  auto row = [&](int i) {
    int y = rowY(i);
    if (i == sel) box(12, y - 4, 296, 16, DARK, CYAN);
    else box(12, y - 4, 296, 16, BLACK, BLACK, 0);
    if (i == ENABLE) {
      bool usable = status != BT_NO_PSRAM;
      checkbox(26, y, usable && c.bluetooth);
      text(44, y + 1, "Bluetooth", usable && c.bluetooth ? WHITE : GREY, true);
      if (status == BT_STARTING) text(300 - textChars(tr(S_BT_STARTING)) * 6, y + 1, tr(S_BT_STARTING), AMBER, true);
    } else if (i == SHARE) {
      bool usable = status != BT_NO_PSRAM && c.bluetooth;
      checkbox(26, y, usable && c.bluetoothShare);
      text(44, y + 1, tr(S_BT_SHARE), usable && c.bluetoothShare ? WHITE : GREY, true);
    } else if (i == PAIR) {
      text(44, y + 1, tr(S_BT_PAIR), status == BT_ON ? WHITE : GREY, true);
      if (left > 0) { std::string t = format("%d s", left); text(300 - (int) t.size() * 6, y + 1, t, AMBER, true); }
    } else {
      BtPad const & p = list[i - FIRST_PAD];
      bool on = p.seat >= 0;
      if (p.keyboard) keyboardMark(26, y + 1);
      else padMark(28, y);
      text(44, y + 1, p.name, on ? WHITE : GREY, true);
      // state at the right: connected (with the pad number), its battery when known
      std::string t = !on ? std::string(tr(S_BT_NOT_CONNECTED))
                    : p.seat == BT_SEAT_KEYBOARD ? std::string(tr(S_BT_CONNECTED))
                    : std::string(tr(S_BT_CONNECTED)) + " (" + std::to_string(p.seat + 1) + ")";
      int tx = 300 - textChars(t) * 6;
      if (on && p.battery >= 0) { tx -= 16; batteryMark(289, y + 1, p.battery); }
      text(tx, y + 1, t, on ? GREEN : GREY, true);
    }
  };
  // what is going on, and the keys of the row
  auto foot = [&]() {
    box(0, 188, 320, 14, BLACK, BLACK, 0);
    if (status == BT_NO_PSRAM) centered(160, 190, tr(S_BT_NO_PSRAM), AMBER, true);
    else if (status == BT_FAILED) centered(160, 190, tr(S_BT_FAILED), RED, true);
    else if (left > 0) centered(160, 190, tr(S_BT_PAIR_HINT), AMBER, true);
    box(0, 210, 320, 12, BLACK, BLACK, 0);
    centered(160, 212, tr(sel >= FIRST_PAD ? S_BT_HELP_FORGET : S_BT_HELP), GREY, true);
  };
  auto draw = [&]() {
    clear();
    centered(160, 10, tr(S_H_BLUETOOTH), AMBER);
    text(26, 92, tr(S_BT_PAIRED), CYAN, true);
    if (!count) text(44, rowY(FIRST_PAD) + 1, tr(S_BT_NONE), GREY, true);
    for (int i = 0; i < FIRST_PAD + count; ++i) row(i);
    foot();
    version();
  };
  for (;;) {
    // pads come and go, and the pairing counts down, while the screen waits for a key
    int now = bluetoothRevision(), seconds = bluetoothPairingLeft();
    if (now != revision) {
      revision = now;
      left = seconds;
      status = bluetoothStatus();
      count = bluetoothPads(list);
      if (sel >= FIRST_PAD + count) sel = FIRST_PAD + count - 1;
      draw();
    } else if (seconds != left) {
      bool hint = (seconds > 0) != (left > 0);
      left = seconds;
      row(PAIR);
      if (hint) foot();
    }
    bool down = false;
    auto k = ps2->keyboard()->getNextVirtualKey(&down, 250);
    if (k == fabgl::VK_NONE || !down) continue;
    int was = sel, rows = FIRST_PAD + count;
    if (k == fabgl::VK_UP) sel = (sel + rows - 1) % rows;
    else if (k == fabgl::VK_DOWN) sel = (sel + 1) % rows;
    // a pairing goes on in the menu until it ends (the mark at the foot says so)
    else if (k == fabgl::VK_ESCAPE || k == fabgl::VK_b || k == fabgl::VK_B) return;
    else if (k == fabgl::VK_RETURN || k == fabgl::VK_KP_ENTER || k == fabgl::VK_SPACE) {
      if (sel == ENABLE && status != BT_NO_PSRAM) {
        // on or off for good needs its memory back, or kept: saved, and the menu starts again
        c.bluetooth = !c.bluetooth;
        c.save();
        step(S_WAIT);
        restartToMenu();
      } else if (sel == SHARE && status != BT_NO_PSRAM && c.bluetooth) {
        c.bluetoothShare = !c.bluetoothShare;
        c.save();
        row(SHARE);
      } else if (sel == PAIR && status == BT_ON) bluetoothPair(left <= 0);
      else if (sel >= FIRST_PAD) {
        bool yes = confirm(S_BT_Q_FORGET);
        if (yes) {
          bluetoothForget(list[sel - FIRST_PAD].addr);
          for (int i = 0; i < 20 && bluetoothRevision() == revision; ++i) vTaskDelay(pdMS_TO_TICKS(50));
        }
        revision = -1;  // everything again, over the question
      }
      continue;
    }
    if (was != sel) { row(was); row(sel); foot(); }
  }
}

int Ui::chooseVideo() {
  int sel = mode;
  // a mode per line; 2+E is the same mode as 1+E: shown on that line
  auto line = [&](int i) {
    if (i == V_CRT384_2E) i = V_CRT384;
    int y = 36 + (i > V_CRT384_2E ? i - 1 : i) * 15;
    bool on = i == sel || (i == V_CRT384 && sel == V_CRT384_2E);
    bool current = i == mode || (i == V_CRT384 && mode == V_CRT384_2E);
    if (on) box(24, y - 2, 272, 14, DARK, CYAN);
    else box(24, y - 2, 272, 14, BLACK, BLACK, 0);
    text(36, y, i == V_CRT384 ? "1+E 2+E" : VIDEO_INFO[i].keys, on ? CYAN : GREY, true);
    text(96, y, VIDEO_INFO[i].name, current ? GREEN : WHITE, true);
  };
  // checkbox: write the mode into the emulator settings before booting
  auto sync = [&]() {
    box(28, 176, 264, 12, BLACK, BLACK, 0);
    checkbox(30, 178, videoSync);
    text(48, 179, tr(S_VIDEO_SYNC), videoSync ? WHITE : GREY, true);
  };
  clear();
  centered(160, 14, tr(S_VIDEO_TITLE), AMBER);
  for (int i = 0; i < VIDEO_COUNT; ++i) if (i != V_CRT384_2E) line(i);
  sync();
  centered(160, 198, tr(S_VIDEO_HELP), GREY, true);
  centered(160, 212, tr(S_VIDEO_BOOTKEYS), GREY, true);
  version();
  for (;;) {
    bool down = false;
    auto k = ps2->keyboard()->getNextVirtualKey(&down, -1);
    if (!down) continue;
    if (sel == V_CRT384_2E) sel = V_CRT384;
    int was = sel;
    if (k == fabgl::VK_UP) sel = (sel + VIDEO_COUNT - 1) % VIDEO_COUNT;
    else if (k == fabgl::VK_DOWN) sel = (sel + 1) % VIDEO_COUNT;
    if (sel == V_CRT384_2E) sel = k == fabgl::VK_UP ? V_CRT384 : V_CRT768;
    else if (k == fabgl::VK_RETURN || k == fabgl::VK_KP_ENTER) return sel;
    else if (k == fabgl::VK_ESCAPE) return -1;
    else if (k == fabgl::VK_a || k == fabgl::VK_A || k == fabgl::VK_SPACE) { videoSync = !videoSync; sync(); }
    if (was != sel) { line(was); line(sel); }
  }
}

void Ui::error(Failure const & f) {
  panel();
  if (latin1(tr(f.message)).size() <= 33) fitted(88, tr(f.message), RED);
  else wrapped(84, tr(f.message), RED);
  wrapped(110, f.detail, WHITE);  // file names over two lines
  centered(160, 150, tr(S_PRESS_KEY), GREY);
}
