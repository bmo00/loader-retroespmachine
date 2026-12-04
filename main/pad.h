// Joysticks (game pads) on the screens of the loader and the network app. Plain C++, tested on the PC.
// Every source reports the buttons of pad 1 or 2: today a DB9 to PS/2 adapter (ESPjoy) on a PS/2
// port (input.h), later Bluetooth pads. The screens get the keys they already know (padKey), so a
// new source needs no change in them.
//   D-pad: cursor keys   A, X: ENTER   B, C, Y: ESC   START: O (options)   MODE: W (WiFi)
//   Z: Print Screen (screenshot, capture.h)
#pragma once
#include <stdint.h>

enum PadButton { PAD_LEFT, PAD_RIGHT, PAD_UP, PAD_DOWN, PAD_START, PAD_MODE, PAD_A, PAD_B, PAD_C, PAD_X, PAD_Y, PAD_Z,
                 PAD_BUTTONS };

// what a button does on the screens
enum PadKey { PADKEY_NONE, PADKEY_LEFT, PADKEY_RIGHT, PADKEY_UP, PADKEY_DOWN, PADKEY_ENTER, PADKEY_ESCAPE,
              PADKEY_OPTIONS, PADKEY_WIFI, PADKEY_SCREENSHOT };

PadKey padKey(PadButton b);
const char * padButtonName(PadButton b);  // for the log: "left", "A"...

// ESPjoy: scancodes 0xE2 0x40..0x57 (0xE2 0xF0 code when released), 12 buttons of pad 1, then 12
// of pad 2, in PadButton order. pad: 0 or 1. false if the code is not a joystick one.
bool espjoyButton(uint8_t code, int & pad, PadButton & button);
