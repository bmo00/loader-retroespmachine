// The menu never starts WiFi: the WiFi mode is the same app after a restart. So the static memory
// (.bss) of the WiFi code (lwIP, net80211, pp, mDNS, wpa_supplicant and the GitHub download buffer,
// grouped by main/linker.lf) goes to the heap at the start of the menu, as ESP-IDF does with the
// memory of Bluetooth. A piece is given only if it is still all zero (nothing used it); nothing of
// the WiFi code may run in the menu after this.
#pragma once
#include <stddef.h>

// returns the bytes given to the heap
size_t netMemoryRelease();
// the same for the static memory of BTstack and Bluepad32, where Bluetooth does not start (bt.cpp)
size_t btHostMemoryRelease();
