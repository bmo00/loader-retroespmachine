// Texts and their places on the screen that do not need the screen itself, so the PC tests can
// check that every text fits in every language and with every keyboard (tests/test.cpp).
#pragma once
#include <string>
#include "i18n.h"

// characters a UTF-8 text takes on the screen (one per character: the fonts are Latin-1)
int textChars(const char * utf8);
inline int textChars(std::string const & s) { return textChars(s.c_str()); }

// the text with the key names of the keyboard in use: the membrane (ESC BREAK, F1 EDIT, TAB EXT) or
// a joystick (ENTER and SPACE A, ESC B); whole words only
std::string keyNames(const char * text, bool membrane, bool pad);

// short name of a filter of the menu (Filter, stable, RC, PR, beta, alpha)
const char * filterName(Lang lang, int filter);

// The keys grid of the menu: two rows of four cells, key then what it does, each column as wide as
// its longest key and text, the space left shared between the columns.
enum { CELL_EMULATOR, CELL_VERSION, CELL_BOOT, CELL_HELP, CELL_VIDEO, CELL_OPTIONS, CELL_WIFI, CELL_FILTER, CELLS };
struct KeysGrid {
  const char * key[CELLS];    // "" for the arrows (drawn, 14 pixels)
  const char * label[CELLS];  // "" for the filter: filterName()
  int keyX[4], labelX[4];     // per column, in pixels
  int filterChars;            // room for the longest filter name
  int width;                  // pixels the columns take, without the space between them
};
KeysGrid keysGrid(Lang lang, bool membrane, bool pad);
