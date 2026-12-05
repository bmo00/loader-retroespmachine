#include "hid.h"

bool hidReport(uint8_t modifiers, const uint8_t * keys, int count, HidReport & out) {
  out = HidReport();
  out.modifiers = modifiers;
  for (int i = 0; i < count && keys; ++i) {
    if (keys[i] >= 1 && keys[i] <= 3) return false;  // roll over: no key is known
    if (keys[i] && out.count < HID_MAX_KEYS) out.keys[out.count++] = keys[i];
  }
  return true;
}

static bool has(HidReport const & r, uint8_t usage) {
  if (usage >= 0xE0 && usage <= 0xE7) return r.modifiers >> (usage - 0xE0) & 1;
  for (int i = 0; i < r.count; ++i) if (r.keys[i] == usage) return true;
  return false;
}

void hidChanges(HidReport const & before, HidReport const & now, std::function<void(uint8_t, bool)> const & change) {
  for (int pass = 0; pass < 2; ++pass) {  // 0: up, 1: down
    HidReport const & from = pass ? now : before, & other = pass ? before : now;
    for (int b = 0; b < 8; ++b)
      if ((from.modifiers >> b & 1) && !has(other, 0xE0 + b)) change(0xE0 + b, pass == 1);
    for (int i = 0; i < from.count; ++i)
      if (!has(other, from.keys[i])) change(from.keys[i], pass == 1);
  }
}
