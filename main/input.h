// Keyboards and joysticks, for the menu and the WiFi mode.
//   PS/2 port 0 (GPIO 33/32, the keyboard port, the USB-A one on ESPectrum boards): a keyboard or
//     an ESPjoy
//   PS/2 port 1 (GPIO 26/27, the mouse port of the TTGO VGA32): an ESPjoy (or a second keyboard),
//     only on boards where those GPIO are free (not ESPectrum: membrane, not ESPectrum+: MCP23017)
// The joystick buttons become the keys of pad.h in the keyboard queue, which every screen reads.
// An ESPjoy does not answer the reset of a keyboard, so it is found when its first code arrives.
#pragma once
#include "fabgl.h"
#include "board.h"
#include "pad.h"

// port 0 at once (the boot keys need it); port 1 is only prepared
void inputBegin(fabgl::PS2Controller & ps2, BoardInfo const & board);
// listens on port 1 too, if the board has it free (ps2_port2 in loader.ini, known later)
void inputStartPort1();

// pads seen so far: bit 0 pad 1, bit 1 pad 2
int inputPads();
// ports where a joystick was seen: bit 0 port 0, bit 1 port 1
int inputPadPorts();
// for the log: keys delivered by a port since start-up, how many from a joystick, the last one
void inputActivity(int port, int & keys, int & pads, int & last);
// a PS/2 keyboard is there: it answered its reset at start-up, or one of its keys arrived since
bool inputKeyboard();
// the last key came from a joystick (true) or from a keyboard: the screens name its keys
bool inputPadLast();
// a keyboard that does not go through the PS/2 ports (the ZX membrane) was used
void inputKeyboardUsed();

// a source other than PS/2 (Bluetooth) reports a button of pad 0 or 1
void inputPadButton(int pad, PadButton b, bool down);
// a Bluetooth keyboard sent a report (hid.h): its keys go to the screens as those of a PS/2 one;
// count 0 lets every key go
void inputHidKeys(uint8_t modifiers, const uint8_t * keys, int count);
