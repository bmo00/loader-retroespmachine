// Keyboards that send HID reports (Bluetooth): what changed between two reports. Plain C++, tested
// on the PC; input.cpp turns the usage codes into the keys of the screens.
#pragma once
#include <stdint.h>
#include <functional>

// usage codes of the HID keyboard page: 0x04 'a'... 0x28 ENTER...; the modifiers (a bit each in the
// report) as 0xE0 left CTRL... 0xE7 right GUI
enum { HID_LEFT_SHIFT = 0xE1, HID_RIGHT_SHIFT = 0xE5, HID_MAX_KEYS = 10 };

struct HidReport {
  uint8_t modifiers = 0;
  uint8_t keys[HID_MAX_KEYS] = {};
  int count = 0;
};

// a report from what the keyboard sent: zeros dropped; false when it says too many keys are down
// (codes 1 to 3), a report to ignore
bool hidReport(uint8_t modifiers, const uint8_t * keys, int count, HidReport & out);
// change(usage, down) for each key that went up, then for each one that went down
void hidChanges(HidReport const & before, HidReport const & now, std::function<void(uint8_t, bool)> const & change);
