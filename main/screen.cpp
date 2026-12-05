#include "screen.h"
#include "capture.h"
#include "layout.h"
#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include <algorithm>
#include <vector>
#include "esp_ota_ops.h"

// UTF-8 to Latin-1 (the fonts used are codepage 1252)
std::string latin1(std::string const & s) {
  std::string out;
  for (size_t i = 0; i < s.size(); ++i) {
    uint8_t c = s[i];
    if (c < 0x80) out += (char)c;
    else if ((c == 0xC2 || c == 0xC3) && i + 1 < s.size()) out += (char)(((c & 3) << 6) | (s[++i] & 0x3F));
    else { out += '?'; while (i + 1 < s.size() && (s[i + 1] & 0xC0) == 0x80) ++i; }
  }
  return out;
}

std::string format(const char * fmt, const char * a) { char t[128]; snprintf(t, sizeof(t), fmt, a); return t; }
std::string format(const char * fmt, int a)          { char t[128]; snprintf(t, sizeof(t), fmt, a); return t; }

// Artwork built into the firmware by tools/make_assets.js (main/generated/assets.inc).
// Format of each image: "IMG2", uint16 width, uint16 height, then (count, value) byte pairs that
// expand to width*height RGBA2222 pixels.
struct Asset { const char * name; const uint8_t * data; unsigned size; };
#if __has_include("generated/assets.inc")
#include "generated/assets.inc"
#else
static const Asset ASSETS[] = { { "", nullptr, 0 } };  // built without artwork: text only
#endif

Image loadImage(std::string const & name) {
  Image img;
  for (auto const & a : ASSETS) {
    if (!a.data || name != a.name || a.size < 8 || memcmp(a.data, "IMG2", 4) != 0) continue;
    uint16_t dim[2];
    memcpy(dim, a.data + 4, 4);
    if (!dim[0] || !dim[1] || dim[0] > 320 || dim[1] > 100) break;
    img.w = dim[0]; img.h = dim[1]; img.data = a.data; img.size = a.size;
    break;
  }
  return img;
}

// reads the (count, value) pairs of an image one pixel at a time
struct Pixels {
  Image const & img;
  unsigned at = 8;
  int left = 0;
  uint8_t value = 0;
  explicit Pixels(Image const & i) : img(i) {}
  bool next(uint8_t & v) {
    while (!left) {
      if (at + 1 >= img.size) return false;
      left = img.data[at]; value = img.data[at + 1]; at += 2;
    }
    --left;
    v = value;
    return true;
  }
};

bool expandImage(Image const & img, uint8_t * out) {
  Pixels p(img);
  for (int i = 0; i < img.w * img.h; ++i) if (!p.next(out[i])) return false;
  return true;
}

void Screen::begin(fabgl::PS2Controller * p, VideoMode m, int centerX, int centerY) {
  ps2 = p;
  // the screens wait for each drawing to finish, so a few queued primitives are enough (FabGL
  // reserves 1024 by default, some KB of RAM)
  fabgl::BitmappedDisplayController::queueSize = 64;
  vga.begin();
  captureBegin(&vga);  // Print Screen saves the picture (capture.h)
  setMode(m, centerX, centerY);
}

void Screen::setMode(VideoMode m, int centerX, int centerY) {
  mode = m;
  // in the CRT modes the 320x240 layout moves inside a bigger area with center_x / center_y
  vga.setResolution(VIDEO_SIGNAL[m].modeline, VIDEO_SIGNAL[m].w, VIDEO_SIGNAL[m].h);
  setOrigin(centerX, centerY);
  clear();
}

void Screen::setOrigin(int centerX, int centerY) {
  ox = (VIDEO_SIGNAL[mode].w - 320) / 2 + centerX * (VIDEO_SIGNAL[mode].w > 320);
  oy = (VIDEO_SIGNAL[mode].h - 240) / 2 + centerY * (VIDEO_SIGNAL[mode].h > 240);
}

void Screen::clear() {
  fabgl::Canvas cv(&vga);
  cv.setBrushColor(BLACK);
  cv.fillRectangle(0, 0, cv.getWidth() - 1, cv.getHeight() - 1);
  cv.waitCompletion(false);
}

void Screen::text(int x, int y, std::string const & s, RGB888 color, bool small) {
  fabgl::Canvas cv(&vga);
  cv.selectFont(small ? &fabgl::FONT_6x10 : &fabgl::FONT_8x13);
  cv.setGlyphOptions(GlyphOptions().FillBackground(false));
  cv.setPenColor(color);
  cv.drawText(ox + x, oy + y, latin1(s).c_str());
  cv.waitCompletion(false);
}

void Screen::line(int x, int y, int chars, std::string const & s, RGB888 color, bool small) {
  std::string t = latin1(s);
  if ((int) t.size() > chars) t.resize(chars);
  int left = (chars - (int) t.size()) / 2;
  t = std::string(left, ' ') + t + std::string(chars - left - t.size(), ' ');
  fabgl::Canvas cv(&vga);
  cv.selectFont(small ? &fabgl::FONT_6x10 : &fabgl::FONT_8x13);
  cv.setGlyphOptions(GlyphOptions().FillBackground(true));
  cv.setBrushColor(BLACK);
  cv.setPenColor(color);
  cv.drawText(ox + x, oy + y, t.c_str());
  cv.waitCompletion(false);
}

void Screen::centered(int cx, int y, std::string const & s, RGB888 color, bool small) {
  text(cx - (int)latin1(s).size() * (small ? 6 : 8) / 2, y, s, color, small);
}

void Screen::box(int x, int y, int w, int h, RGB888 fill, RGB888 border, int thickness) {
  x += ox; y += oy;
  fabgl::Canvas cv(&vga);
  cv.setBrushColor(border);
  cv.fillRectangle(x, y, x + w - 1, y + h - 1);
  cv.setBrushColor(fill);
  cv.fillRectangle(x + thickness, y + thickness, x + w - 1 - thickness, y + h - 1 - thickness);
  cv.waitCompletion(false);
}

void Screen::image(int x, int y, Image const & img, bool opaque) {
  if (!img.data) return;
  fabgl::Canvas cv(&vga);
  cv.waitCompletion(false);  // nothing queued: the pixels go straight into the frame buffer
  uint8_t raw[64];           // RGB222 -> signal byte
  for (int i = 0; i < 64; ++i) raw[i] = vga.createRawPixel(RGB222(i & 3, i >> 2 & 3, i >> 4 & 3));
  Pixels p(img);
  for (int row = 0; row < img.h; ++row) {
    uint8_t * line = (uint8_t *) vga.getScanline(oy + y + row);
    for (int col = 0; col < img.w; ++col) {
      uint8_t v;
      if (!p.next(v)) return;
      if (v >> 6) line[(ox + x + col) ^ 2] = raw[v & 63];  // alpha 0: transparent
      else if (opaque) line[(ox + x + col) ^ 2] = raw[0];
    }
  }
}

// dir: 0 left, 1 right, 2 up, 3 down
void Screen::triangle(int cx, int cy, int dir, RGB888 color) {
  for (int i = 0; i < 5; ++i) {
    int o = (dir == 0 || dir == 2) ? i - 2 : 2 - i;
    if (dir < 2) box(cx + o, cy - i, 1, 2 * i + 1, color, color, 0);
    else         box(cx - i, cy + o, 2 * i + 1, 1, color, color, 0);
  }
}

// loader version (version.txt), in the bottom right corner
void Screen::version() {
  std::string v = std::string("v") + esp_ota_get_app_description()->version;
  text(318 - v.size() * 6, 229, v, GREY, true);
}

void Screen::panel() {
  box(20, 70, 280, 110, BLACK, CYAN, 2);
}

void Screen::fitted(int y, std::string const & s, RGB888 color) {
  centered(160, y, s, color, latin1(s).size() > 33);
}

void Screen::checkbox(int x, int y, bool on) {
  box(x, y, 10, 10, BLACK, WHITE);
  if (on) box(x + 2, y + 2, 6, 6, GREEN, GREEN, 0);
}

std::string Screen::keys(const char * text) { return keyNames(text, membrane, pad); }

const char * Screen::tr(Str s) {
  if (!membrane && !pad) return STRINGS[s][lang];
  // with other key names: built once per string, language and keyboard; the table only exists
  // with the membrane or a joystick (the WiFi mode needs its memory for HTTPS)
  struct Entry { std::string text; int key = 0; };
  static Entry * cache = new Entry[S_COUNT];
  Entry & e = cache[s];
  int key = lang * 4 + membrane * 2 + pad + 1;
  if (e.key != key) { e.text = keys(STRINGS[s][lang]); e.key = key; }
  return e.text.c_str();
}

int Screen::wrapped(int y, std::string const & s, RGB888 color, int lines, int chars) {
  // pieces end after a space, '/', '.', '_' or '-'; a line takes whole pieces while they fit
  std::string rest = s;
  int used = 0;
  while (!rest.empty() && used < lines) {
    std::string l = latin1(rest);
    size_t take = l.size();
    if (take > (size_t) chars) {
      take = 0;
      for (size_t i = 0; i < (size_t) chars; ++i)
        if (strchr(" /._-", l[i])) take = i + 1;
      if (!take) take = chars;
      if (used == lines - 1) take = chars;  // the last line: as much as fits
    }
    // back from Latin-1 positions to UTF-8 ones
    size_t at = 0;
    for (size_t k = 0; k < take && at < rest.size(); ++k)
      do ++at; while (at < rest.size() && (rest[at] & 0xC0) == 0x80);
    std::string piece = rest.substr(0, at);
    rest = rest.substr(at);
    if (used == lines - 1 && !rest.empty())  // does not fit: the end is cut
      piece = piece.substr(0, piece.size() - std::min<size_t>(piece.size(), 3)) + "...";
    while (!piece.empty() && piece.back() == ' ') piece.pop_back();
    centered(160, y + used * 10, piece, color, true);
    ++used;
  }
  return used;
}

void Screen::bar(int x, int y, int w, int h, int percent, int & drawn) {
  if (percent < 0) percent = 0;
  if (percent > 100) percent = 100;
  if (drawn < 0) { box(x, y, w, h, BLACK, WHITE); drawn = 0; }
  int inner = w - 4, fill = inner * percent / 100;
  if (fill > drawn) box(x + 2 + drawn, y + 2, fill - drawn, h - 4, GREEN, GREEN, 0);
  else if (fill < drawn) box(x + 2 + fill, y + 2, drawn - fill, h - 4, BLACK, BLACK, 0);
  drawn = fill;
}

// 7x9 joystick: knob, stick and base
void Screen::padMark(int x, int y) {
  box(x + 2, y, 3, 2, CYAN, CYAN, 0);
  box(x + 3, y + 2, 1, 4, GREY, GREY, 0);
  box(x, y + 6, 7, 3, CYAN, CYAN, 0);
  box(x + 5, y + 5, 1, 1, RED, RED, 0);  // fire button
}

// 12x7 keyboard: frame, three rows of keys
void Screen::keyboardMark(int x, int y) {
  box(x, y, 12, 7, BLACK, CYAN);
  for (int r = 0; r < 2; ++r)
    for (int k = 0; k < 4; ++k) box(x + 2 + k * 2 + r, y + 2 + r * 2, 1, 1, GREY, GREY, 0);
  box(x + 3, y + 5, 6, 1, GREY, GREY, 0);  // space bar
}

// the Bluetooth rune, 7x9
void Screen::bluetoothMark(int x, int y, RGB888 color) {
  static const uint8_t ROWS[9] = { 0x08, 0x0C, 0x2A, 0x1C, 0x08, 0x1C, 0x2A, 0x0C, 0x08 };  // bit 6 is x
  for (int r = 0; r < 9; ++r)
    for (int c = 0; c < 7; ++c) if (ROWS[r] >> (6 - c) & 1) box(x + c, y + r, 1, 1, color, color, 0);
}

// 11x6 battery: frame, tip, fill in steps of 10 %
void Screen::batteryMark(int x, int y, int percent) {
  RGB888 c = percent <= 20 ? RED : percent <= 40 ? AMBER : GREEN;
  box(x, y, 10, 6, BLACK, GREY);
  box(x + 10, y + 2, 1, 2, GREY, GREY, 0);
  int w = (percent * 8 + 50) / 100;
  if (w > 0) box(x + 1, y + 1, w, 4, c, c, 0);
}

void Screen::foot() {
  const RGB888 stripes[4] = { RED, YELLOW, GREEN, CYAN };
  box(0, 214, 320, 26, BLACK, BLACK, 0);
  for (int i = 0; i < 4; ++i) box(0, 214 + i, 320, 1, stripes[i], stripes[i], 0);
  int x = 34;  // the marks end there, right before the board name
  for (int p = 1; p >= 0; --p)
    if (pads >> p & 1) { x -= 7; padMark(x, 220); x -= 3; }
  if (keyboard) { x -= 12; keyboardMark(x, 221); }
  text(38, 220, board.empty() ? tr(S_BOARD_SHORT_UNKNOWN) : board, WHITE, true);
  text(38, 230, VIDEO_INFO[mode].name, GREY, true);
  text(318 - 19 * 6, 230, "retroespmachine.com", CYAN, true);
  std::string v = std::string("v") + esp_ota_get_app_description()->version;
  int vx = 318 - (int) v.size() * 6;
  text(vx, 220, v, GREY, true);
  if (btMark) {
    // grey: on, nothing connected; cyan with the count: connected; amber: pairing
    RGB888 c = btMark == 2 ? AMBER : btConnected ? CYAN : GREY;
    int x = vx - 6 - (btConnected ? 7 : 0) - 7;
    bluetoothMark(x, 219, c);
    if (btConnected) text(x + 9, 220, std::to_string(btConnected), c, true);
  }
}
