#include "layout.h"
#include <ctype.h>
#include <string.h>
#include <algorithm>
#include "config.h"

int textChars(const char * s) {
  int n = 0;
  for (; *s; ++s) n += ((unsigned char) *s & 0xC0) != 0x80;
  return n;
}

std::string keyNames(const char * text, bool membrane, bool pad) {
  std::string s = text;
  if (!membrane && !pad) return s;
  static const char * const MEMBRANE[][2] = { { "ESC", "BREAK" }, { "F1", "EDIT" }, { "TAB", "EXT" }, { nullptr, nullptr } };
  static const char * const PAD[][2] = { { "ENTER", "A" }, { "ENTRÉE", "A" }, { "INVIO", "A" }, { "ESC", "B" },
    { "SPACE", "A" }, { "ESPACIO", "A" }, { "ESPAÇO", "A" }, { "SPAZIO", "A" }, { "ESPACE", "A" }, { nullptr, nullptr } };
  // with a joystick the membrane still names F1 and TAB
  static const char * const PAD_MEMBRANE[][2] = { { "F1", "EDIT" }, { "TAB", "EXT" }, { nullptr, nullptr } };
  auto replace = [&](const char * const (*names)[2]) {
    for (; names[0][0]; ++names) {
      const char * from = names[0][0], * to = names[0][1];
      for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; ) {
        size_t end = at + strlen(from);
        bool word = (at == 0 || !isalnum((unsigned char) s[at - 1])) && (end >= s.size() || !isalnum((unsigned char) s[end]));
        if (word) { s.replace(at, strlen(from), to); at += strlen(to); }
        else at = end;
      }
    }
  };
  if (pad) { replace(PAD); if (membrane) replace(PAD_MEMBRANE); }
  else replace(MEMBRANE);
  return s;
}

const char * filterName(Lang lang, int f) {
  switch (f) {
    case FILTER_ALL:        return STRINGS[S_F_FILTER][lang];
    case FILTER_STABLE:     return STRINGS[S_STAGE_STABLE][lang];
    case FILTER_RC:         return "RC";
    case FILTER_PRERELEASE: return "PR";
    case FILTER_BETA:       return STRINGS[S_STAGE_BETA][lang];
    default:                return STRINGS[S_STAGE_ALPHA][lang];
  }
}

KeysGrid keysGrid(Lang lang, bool membrane, bool pad) {
  KeysGrid g;
  const char * key[CELLS] = { "", "", pad ? "A" : lang == LANG_FR ? "ENTRÉE" : "ENTER", membrane && !pad ? "EDIT" : "F1",
                              "V", pad ? "START" : "O", pad ? "MODE" : "W", "F" };
  const char * label[CELLS] = { STRINGS[S_H_EMULATOR][lang], STRINGS[S_H_VERSION][lang], STRINGS[S_H_BOOT][lang],
                                STRINGS[S_F_HELP][lang], STRINGS[S_F_VIDEO][lang], STRINGS[S_H_OPTIONS][lang], "WiFi", "" };
  std::copy(key, key + CELLS, g.key);
  std::copy(label, label + CELLS, g.label);
  auto keyWidth = [&](int c) { return c == CELL_EMULATOR || c == CELL_VERSION ? 14 : textChars(key[c]) * 6; };
  g.filterChars = 0;  // the grid does not move when the filter changes
  for (int f = 0; f < FILTER_COUNT; ++f) g.filterChars = std::max(g.filterChars, textChars(filterName(lang, f)));
  int keyW[4], cellW[4];
  g.width = 0;
  for (int c = 0; c < 4; ++c) {
    int top = c, bottom = c + 4;
    keyW[c] = std::max(keyWidth(top), keyWidth(bottom));
    int labels = std::max(textChars(label[top]), bottom == CELL_FILTER ? g.filterChars : textChars(label[bottom]));
    cellW[c] = keyW[c] + 4 + labels * 6;
    g.width += cellW[c];
  }
  int gap = std::max(4, (316 - g.width) / 3), x = 2 + std::max(0, (316 - g.width - 3 * gap) / 2);
  for (int c = 0; c < 4; ++c) {
    g.keyX[c] = x;
    g.labelX[c] = x + keyW[c] + 4;
    x += cellW[c] + gap;
  }
  return g;
}
