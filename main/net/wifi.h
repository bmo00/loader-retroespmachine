// WiFi for the WiFi mode: join a network (visible or hidden) or start an own one.
// Nothing is stored in the NVS partition, which holds the settings of the emulator.
#pragma once
#include <string>
#include <vector>

enum WifiState { WIFI_OFF, WIFI_CONNECTING, WIFI_CONNECTED, WIFI_FAILED, WIFI_ACCESS_POINT };

struct WifiStatus {
  WifiState state = WIFI_OFF;
  std::string ssid;      // network joined, or the own one
  std::string ip;        // empty until there is an address
  int reason = 0;        // last disconnection reason (esp_wifi_types.h), for the log
  bool lost = false;     // was connected and is trying again
};

struct Network { std::string ssid; int rssi; bool open; };

bool wifiBegin(std::string const & hostname);  // false if there is no memory for it
void wifiJoin(std::string const & ssid, std::string const & password);
void wifiAccessPoint(std::string const & password);  // name from the MAC address
std::vector<Network> wifiScan();  // strongest first, one entry per name
WifiStatus wifiStatus();
void wifiEnd();
