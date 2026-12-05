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

uint16_t btPadMask(uint8_t dpad, uint16_t buttons, uint8_t misc, int axisX, int axisY) {
  const int HALF = 256;
  uint16_t m = 0;
  if ((dpad & 1) || axisY < -HALF) m |= 1 << PAD_UP;
  if ((dpad & 2) || axisY > HALF)  m |= 1 << PAD_DOWN;
  if ((dpad & 4) || axisX > HALF)  m |= 1 << PAD_RIGHT;
  if ((dpad & 8) || axisX < -HALF) m |= 1 << PAD_LEFT;
  if (buttons & 1) m |= 1 << PAD_A;
  if (buttons & 2) m |= 1 << PAD_B;
  if (buttons & 4) m |= 1 << PAD_X;
  if (buttons & 8) m |= 1 << PAD_Y;
  if (misc & 2) m |= 1 << PAD_MODE;
  if (misc & 4) m |= 1 << PAD_START;
  if (misc & 8) m |= 1 << PAD_Z;
  return m;
}
