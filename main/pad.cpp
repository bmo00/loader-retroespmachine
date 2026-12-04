#include "pad.h"

PadKey padKey(PadButton b) {
  static const PadKey KEYS[PAD_BUTTONS] = {
    PADKEY_LEFT, PADKEY_RIGHT, PADKEY_UP, PADKEY_DOWN,  // D-pad
    PADKEY_OPTIONS, PADKEY_WIFI,                         // START, MODE
    PADKEY_ENTER, PADKEY_ESCAPE, PADKEY_ESCAPE,          // A, B, C
    PADKEY_ENTER, PADKEY_ESCAPE, PADKEY_SCREENSHOT,      // X, Y, Z
  };
  return b >= 0 && b < PAD_BUTTONS ? KEYS[b] : PADKEY_NONE;
}

const char * padButtonName(PadButton b) {
  static const char * const NAMES[PAD_BUTTONS] = { "left", "right", "up", "down", "start", "mode",
                                                   "A", "B", "C", "X", "Y", "Z" };
  return b >= 0 && b < PAD_BUTTONS ? NAMES[b] : "?";
}

bool espjoyButton(uint8_t code, int & pad, PadButton & button) {
  if (code < 0x40 || code >= 0x40 + 2 * PAD_BUTTONS) return false;
  pad = (code - 0x40) / PAD_BUTTONS;
  button = (PadButton)((code - 0x40) % PAD_BUTTONS);
  return true;
}
