#include "wifi.h"
#include <string.h>
#include <algorithm>
#include <mutex>
#include "esp_wifi.h"
#include "esp_netif.h"
#include "esp_event.h"
#include "mdns.h"
#include "logger.h"

static std::mutex lock;
static WifiStatus status;
static int attempts = 0;
static bool scanning = false;  // no reconnection while a scan runs
static esp_netif_t * sta = nullptr, * ap = nullptr;

static const int ATTEMPTS = 5;  // before giving up on a network never joined

static void onEvent(void *, esp_event_base_t base, int32_t id, void * data) {
  std::lock_guard<std::mutex> g(lock);
  if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
    if (status.state == WIFI_CONNECTING) esp_wifi_connect();
  } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
    status.reason = ((wifi_event_sta_disconnected_t *) data)->reason;
    status.ip.clear();
    if (status.state == WIFI_CONNECTED) {
      status.state = WIFI_CONNECTING; status.lost = true; attempts = 0;
      LOG("wifi: connection lost, reason %d", status.reason);
    }
    if (status.state != WIFI_CONNECTING || scanning) return;
    // once connected it keeps trying; a network never joined is given up after a few attempts
    if (status.lost || ++attempts < ATTEMPTS) esp_wifi_connect();
    else {
      status.state = WIFI_FAILED;
      LOG("wifi: could not join %s, reason %d", status.ssid.c_str(), status.reason);
    }
  } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
    char ip[16];
    esp_ip4addr_ntoa(&((ip_event_got_ip_t *) data)->ip_info.ip, ip, sizeof(ip));
    status.ip = ip;
    status.state = WIFI_CONNECTED;
    status.lost = false;
    attempts = 0;
    LOG("wifi: joined %s, address %s", status.ssid.c_str(), ip);
  }
}

bool wifiBegin(std::string const & hostname) {
  if (esp_netif_init() != ESP_OK || esp_event_loop_create_default() != ESP_OK) return false;
  sta = esp_netif_create_default_wifi_sta();
  ap = esp_netif_create_default_wifi_ap();
  esp_netif_set_hostname(sta, hostname.c_str());
  wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
  cfg.nvs_enable = 0;  // the NVS partition belongs to the emulator
  esp_err_t e = esp_wifi_init(&cfg);
  if (e != ESP_OK) { LOG("wifi: init failed, 0x%x", (unsigned) e); return false; }
  esp_wifi_set_storage(WIFI_STORAGE_RAM);
  esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, onEvent, nullptr);
  esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, onEvent, nullptr);
  if (mdns_init() == ESP_OK) {
    mdns_hostname_set(hostname.c_str());
    mdns_instance_name_set("RETROESPMachine loader");
    mdns_service_add(nullptr, "_http", "_tcp", 80, nullptr, 0);
  }
  return true;
}

void wifiJoin(std::string const & ssid, std::string const & password) {
  esp_wifi_stop();
  {
    std::lock_guard<std::mutex> g(lock);
    status = WifiStatus();
    status.state = WIFI_CONNECTING;
    status.ssid = ssid;
    attempts = 0;
  }
  wifi_config_t c = {};
  strlcpy((char *) c.sta.ssid, ssid.c_str(), sizeof(c.sta.ssid));
  strlcpy((char *) c.sta.password, password.c_str(), sizeof(c.sta.password));
  c.sta.threshold.authmode = WIFI_AUTH_OPEN;  // any security the network offers
  c.sta.scan_method = WIFI_ALL_CHANNEL_SCAN;  // finds hidden networks too
  c.sta.sort_method = WIFI_CONNECT_AP_BY_SIGNAL;
  esp_wifi_set_mode(WIFI_MODE_STA);
  esp_wifi_set_config(WIFI_IF_STA, &c);
  esp_wifi_set_ps(WIFI_PS_NONE);  // faster transfers
  LOG("wifi: joining %s", ssid.c_str());
  esp_wifi_start();  // connects on WIFI_EVENT_STA_START
}

void wifiAccessPoint(std::string const & password) {
  esp_wifi_stop();
  uint8_t mac[6];
  esp_read_mac(mac, ESP_MAC_WIFI_SOFTAP);
  char name[33];
  snprintf(name, sizeof(name), "retroespmachine-%02X%02X", mac[4], mac[5]);
  wifi_config_t c = {};
  strlcpy((char *) c.ap.ssid, name, sizeof(c.ap.ssid));
  c.ap.ssid_len = strlen(name);
  strlcpy((char *) c.ap.password, password.c_str(), sizeof(c.ap.password));
  c.ap.authmode = WIFI_AUTH_WPA2_PSK;
  c.ap.channel = 6;
  c.ap.max_connection = 4;
  esp_wifi_set_mode(WIFI_MODE_AP);
  esp_wifi_set_config(WIFI_IF_AP, &c);
  esp_wifi_start();
  esp_netif_ip_info_t info;
  char ip[16] = "192.168.4.1";
  if (esp_netif_get_ip_info(ap, &info) == ESP_OK) esp_ip4addr_ntoa(&info.ip, ip, sizeof(ip));
  std::lock_guard<std::mutex> g(lock);
  status = WifiStatus();
  status.state = WIFI_ACCESS_POINT;
  status.ssid = name;
  status.ip = ip;
  LOG("wifi: own network %s, address %s", name, ip);
}

std::vector<Network> wifiScan() {
  WifiState was;
  {
    std::lock_guard<std::mutex> g(lock);
    was = status.state;
    scanning = true;
  }
  // a scan needs the station interface: added to the own network for a moment
  if (was == WIFI_ACCESS_POINT) esp_wifi_set_mode(WIFI_MODE_APSTA);
  else if (was == WIFI_OFF || was == WIFI_FAILED) { esp_wifi_set_mode(WIFI_MODE_STA); esp_wifi_start(); }
  else if (was == WIFI_CONNECTING) esp_wifi_disconnect();
  std::vector<Network> out;
  wifi_scan_config_t sc = {};
  sc.show_hidden = false;
  if (esp_wifi_scan_start(&sc, true) == ESP_OK) {
    uint16_t n = 32;
    wifi_ap_record_t * rec = new wifi_ap_record_t[n];
    if (esp_wifi_scan_get_ap_records(&n, rec) == ESP_OK)
      for (int i = 0; i < n; ++i) {
        std::string ssid((const char *) rec[i].ssid);
        if (ssid.empty()) continue;
        auto same = std::find_if(out.begin(), out.end(), [&](Network const & x) { return x.ssid == ssid; });
        if (same == out.end()) out.push_back({ ssid, rec[i].rssi, rec[i].authmode == WIFI_AUTH_OPEN });
        else same->rssi = std::max(same->rssi, (int) rec[i].rssi);
      }
    delete[] rec;
  }
  std::sort(out.begin(), out.end(), [](Network const & a, Network const & b) { return a.rssi > b.rssi; });
  if (was == WIFI_ACCESS_POINT) esp_wifi_set_mode(WIFI_MODE_AP);
  {
    std::lock_guard<std::mutex> g(lock);
    scanning = false;
    if (status.state == WIFI_CONNECTING) { attempts = 0; esp_wifi_connect(); }
  }
  LOG("wifi: %d networks found", (int) out.size());
  return out;
}

WifiStatus wifiStatus() {
  std::lock_guard<std::mutex> g(lock);
  return status;
}

void wifiEnd() {
  esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, onEvent);
  esp_event_handler_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, onEvent);
  mdns_free();
  esp_wifi_stop();
}
