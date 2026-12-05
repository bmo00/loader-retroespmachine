// Bluetooth pads in the menu: the controller of ESP-IDF with BTstack and Bluepad32 as the host
// (components/btstack and components/bluepad32, tools/get_components.sh).
// Pads (two) and a keyboard, whose keys go to the menu as those of a PS/2 one.
// Only on boards with PSRAM and only in the menu: everywhere else it is never started and its
// memory goes back to the heap. A pad is accepted while pairing (the Bluetooth screen) or when it
// was paired before; its buttons arrive as those of pad 1 or 2 (pad.h, inputPadButton).
// The pairings live in the NVS partition of the loader (ldrnvs), not in the settings of the
// emulator loaded.
#pragma once
#include <stdint.h>

enum BtStatus {
  BT_NO_PSRAM,  // the board has no PSRAM: not available
  BT_OFF,       // turned off (bluetooth=off in loader.ini), or stopped to flash an emulator
  BT_FAILED,    // the last start with Bluetooth ended in a crash: left off for this one
  BT_STARTING,
  BT_ON
};

enum { BT_PADS_MAX = 4, BT_NAME_CHARS = 24 };
enum { BT_SEAT_KEYBOARD = 2 };
struct BtPad {
  uint8_t addr[6];
  char name[BT_NAME_CHARS + 1];
  int seat;       // connected: pad 0 or 1, or BT_SEAT_KEYBOARD; -1 when it is not
  bool keyboard;  // a keyboard (known once it connected here, or from ESPectrum)
  int battery;    // percent in steps of 10 while connected, -1 when not known
};

// once, at start-up. wanted: bluetooth=on and this is the menu. Without PSRAM, or when not wanted,
// the memory kept for Bluetooth is given back for good (until the next restart). espectrum: the
// namespace of the ESPectrum in the flash when the pairings are shared with it (btshare.h), or
// null: if it ran since it got them, the pairings it has now become those of the loader.
void bluetoothBegin(bool wanted, bool psram, const char * espectrum);
// before booting ESPectrum (Bluetooth stopped): it gets the pairings of the loader and its free
// joystick slots take those pads (space: its namespace in the partition nvs)
void bluetoothShareToEspectrum(const char * space);
BtStatus bluetoothStatus();
// the pads paired, connected or not; returns how many
int bluetoothPads(BtPad out[BT_PADS_MAX]);
// changes when a pad connects, leaves, is paired or forgotten, or the status changes
int bluetoothRevision();
// pairing: for some seconds any pad that is found is accepted and remembered; it ends by itself
// when one is, or with bluetoothPair(false)
void bluetoothPair(bool on);
int bluetoothPairingLeft();  // seconds left of the pairing, 0 when not pairing
// disconnects the pad and deletes its keys
void bluetoothForget(const uint8_t addr[6]);
// disconnects the pads and turns the radio off, before flashing or restarting; Bluetooth stays off
// until the next start. Returns whether it was running.
bool bluetoothStop();
