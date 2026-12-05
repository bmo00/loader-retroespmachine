#include "bt.h"
#include "pad.h"
#include "btshare.h"
#include "logger.h"
#include "netmem.h"
#include <vector>
#include <initializer_list>
#include <string>
#include <atomic>
#include <string.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"
#include "esp_attr.h"
#include "esp_bt.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "nvs.h"
#include "nvs_flash.h"
#include "sdkconfig.h"
extern "C" {
#include <uni.h>
#include "uni_virtual_device.h"
#include "btstack_port_esp32.h"
}

// input.h (not included: FabGL and BTstack headers in one file): a button of pad 0 or 1, the keys
// of a Bluetooth keyboard
void inputPadButton(int pad, PadButton b, bool down);
void inputHidKeys(uint8_t modifiers, const uint8_t * keys, int count);

// the values btPadMask (pad.h) is written for
static_assert(DPAD_UP == 1 && DPAD_DOWN == 2 && DPAD_RIGHT == 4 && DPAD_LEFT == 8, "D-pad bits of Bluepad32");
static_assert(BUTTON_A == 1 && BUTTON_B == 2 && BUTTON_X == 4 && BUTTON_Y == 8, "button bits of Bluepad32");
static_assert(MISC_BUTTON_SELECT == 2 && MISC_BUTTON_START == 4 && MISC_BUTTON_CAPTURE == 8, "misc bits of Bluepad32");
static_assert(CONFIG_BLUEPAD32_MAX_DEVICES == 3, "pads 1 and 2 and a keyboard");
static const int DEVICES = CONFIG_BLUEPAD32_MAX_DEVICES;

#define BT_PARTITION "ldrnvs"   // also in the patches of BTstack and Bluepad32
#define BT_NAMESPACE "loader"
#define BT_KEY "btpads"
static const int PAIR_SECONDS = 60;
static const uint32_t GUARD = 0x42544F4Eu;
static size_t releasedHost = 0;  // static memory of BTstack and Bluepad32 given to the heap

// set while Bluetooth runs: found again after a crash, the next start leaves Bluetooth off, so a
// fault in it cannot keep the menu from starting
static RTC_NOINIT_ATTR uint32_t guard;

struct Saved { uint8_t addr[6]; char name[BT_NAME_CHARS + 1]; uint8_t keyboard; };
static Saved known[BT_PADS_MAX];
static int knownCount = 0;
static int seatOf[BT_PADS_MAX];     // of known[i]: pad 0 or 1, BT_SEAT_KEYBOARD, -1 not connected
static int batteryOf[BT_PADS_MAX];  // of known[i]: percent, -1 not known
static SemaphoreHandle_t lock;      // known, knownCount, seatOf, batteryOf
// in the task of BTstack, by device of Bluepad32
static int deviceSeat[DEVICES];      // as seatOf, -1 none
static uint8_t deviceBattery[DEVICES];  // last value reported (0: not available)
static uint16_t held[2];             // buttons down of each pad (PadButton bits)
static std::atomic<int> status(BT_OFF), revision(0);
static std::atomic<uint32_t> pairUntil(0);  // seconds since start-up; 0: not pairing
static std::atomic<bool> loopReady(false), stopped(false);
static struct uni_platform platform;
static btstack_context_callback_registration_t forgetCall, stopCall;
static bd_addr_t forgetAddr;

static uint32_t nowS() { return (uint32_t)(esp_timer_get_time() / 1000000); }
static bool pairing() { uint32_t until = pairUntil; return until && nowS() < until; }

static int find(const uint8_t * addr) {
  for (int i = 0; i < knownCount; ++i) if (memcmp(known[i].addr, addr, 6) == 0) return i;
  return -1;
}

static void load() {
  nvs_handle_t h;
  if (nvs_flash_init_partition(BT_PARTITION) != ESP_OK) return;
  if (nvs_open_from_partition(BT_PARTITION, BT_NAMESPACE, NVS_READONLY, &h) != ESP_OK) return;
  size_t size = sizeof(known);
  if (nvs_get_blob(h, BT_KEY, known, &size) == ESP_OK && size % sizeof(Saved) == 0) knownCount = size / sizeof(Saved);
  for (int i = 0; i < knownCount; ++i) known[i].name[BT_NAME_CHARS] = 0;
  nvs_close(h);
}

static void save() {
  nvs_handle_t h;
  if (nvs_open_from_partition(BT_PARTITION, BT_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return;
  if (nvs_set_blob(h, BT_KEY, known, knownCount * sizeof(Saved)) == ESP_OK) nvs_commit(h);
  nvs_close(h);
}

// --- pairings shared with ESPectrum (btshare.h); Bluetooth is not running while these run

#define BTSTACK_NAMESPACE "BTstack"
#define SHARED_KEY "btshared"  // in BT_NAMESPACE: ESPectrum got the pairings at its last boot
static const char * const SM_KEYS[2] = { "534D4952", "534D4552" };  // SMIR, SMER

struct Side {
  std::vector<BtRecord> records;
  uint8_t sm[2][BT_SM_KEY_SIZE];
  bool hasSm[2] = { false, false };
};

static void readSide(const char * part, Side & side) {
  std::vector<std::string> keys;
  for (nvs_iterator_t it = nvs_entry_find(part, BTSTACK_NAMESPACE, NVS_TYPE_BLOB); it; it = nvs_entry_next(it)) {
    nvs_entry_info_t info;
    nvs_entry_info(it, &info);
    keys.push_back(info.key);
  }
  nvs_handle_t h;
  if (keys.empty() || nvs_open_from_partition(part, BTSTACK_NAMESPACE, NVS_READONLY, &h) != ESP_OK) return;
  uint8_t buf[BT_LE_ENTRY_SIZE > BT_LINK_KEY_SIZE ? BT_LE_ENTRY_SIZE : BT_LINK_KEY_SIZE];
  for (auto const & key : keys) {
    size_t size = 0;
    if (nvs_get_blob(h, key.c_str(), nullptr, &size) != ESP_OK || size > sizeof(buf)) continue;
    if (nvs_get_blob(h, key.c_str(), buf, &size) != ESP_OK) continue;
    char kind;
    int index;
    BtRecord r;
    for (int k = 0; k < 2; ++k)
      if (key == SM_KEYS[k] && size == BT_SM_KEY_SIZE) { memcpy(side.sm[k], buf, size); side.hasSm[k] = true; }
    if (btTagKey(key.c_str(), kind, index) && btRecord(kind, buf, size, r)) side.records.push_back(r);
  }
  nvs_close(h);
}

// the records of one side become these
static bool writeSide(const char * part, Side const & side) {
  std::vector<std::string> keys;
  for (nvs_iterator_t it = nvs_entry_find(part, BTSTACK_NAMESPACE, NVS_TYPE_BLOB); it; it = nvs_entry_next(it)) {
    nvs_entry_info_t info;
    nvs_entry_info(it, &info);
    keys.push_back(info.key);
  }
  nvs_handle_t h;
  if (nvs_open_from_partition(part, BTSTACK_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return false;
  esp_err_t e = ESP_OK;
  for (auto const & key : keys) {
    char kind;
    int index;
    if (btTagKey(key.c_str(), kind, index)) nvs_erase_key(h, key.c_str());
  }
  int next[2] = { 0, 0 };
  for (auto const & r : side.records)
    if (e == ESP_OK) e = nvs_set_blob(h, btKeyName(r.kind, next[r.kind == 'D']++).c_str(), r.data.data(), r.data.size());
  for (int k = 0; k < 2; ++k)
    if (side.hasSm[k] && e == ESP_OK) e = nvs_set_blob(h, SM_KEYS[k], side.sm[k], BT_SM_KEY_SIZE);
  if (e == ESP_OK) e = nvs_commit(h);
  nvs_close(h);
  if (e != ESP_OK) LOG("Bluetooth pairings: writing %s failed (0x%x)", part, (unsigned) e);
  return e == ESP_OK;
}

static std::string readText(nvs_handle_t h, const char * key) {
  char t[32] = "";
  size_t size = sizeof(t);
  if (nvs_get_str(h, key, t, &size) != ESP_OK) return "";
  return t;
}

static void setShared(bool on) {
  nvs_handle_t h;
  if (nvs_open_from_partition(BT_PARTITION, BT_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return;
  if ((on ? nvs_set_u8(h, SHARED_KEY, 1) : nvs_erase_key(h, SHARED_KEY)) == ESP_OK) nvs_commit(h);
  nvs_close(h);
}

static bool shared() {
  nvs_handle_t h;
  uint8_t v = 0;
  if (nvs_open_from_partition(BT_PARTITION, BT_NAMESPACE, NVS_READONLY, &h) != ESP_OK) return false;
  nvs_get_u8(h, SHARED_KEY, &v);
  nvs_close(h);
  return v != 0;
}

// the keyboard ESPectrum keeps for itself
static bool espectrumKeyboard(const char * space, uint8_t addr[6]) {
  nvs_handle_t h;
  if (nvs_open_from_partition("nvs", space, NVS_READONLY, &h) != ESP_OK) return false;
  std::string t = readText(h, "btKbdMAC");
  nvs_close(h);
  return btMacParse(t, addr);
}

void bluetoothShareToEspectrum(const char * space) {
  if (nvs_flash_init_partition(BT_PARTITION) != ESP_OK || nvs_flash_init_partition("nvs") != ESP_OK) return;
  Side out, esp;
  readSide(BT_PARTITION, out);
  // the identity keys for BLE (SMIR, SMER): those of ESPectrum win, the loader takes them when it
  // comes back; its own only go where ESPectrum has none
  readSide("nvs", esp);
  for (int k = 0; k < 2; ++k) out.hasSm[k] = out.hasSm[k] && !esp.hasSm[k];
  if (writeSide("nvs", out)) {
    // its slots (Joystick 1, Joystick 2, Keyboard) take the pads and the keyboard paired here
    std::vector<std::string> keyboards;
    for (int i = 0; i < knownCount; ++i) if (known[i].keyboard) keyboards.push_back(btMacText(known[i].addr));
    nvs_handle_t h;
    if (nvs_open_from_partition("nvs", space, NVS_READWRITE, &h) == ESP_OK) {
      static const char * const KEY[3] = { "btGP1MAC", "btGP2MAC", "btKbdMAC" };
      std::string slot[3], was[3];
      for (int s = 0; s < 3; ++s) was[s] = slot[s] = readText(h, KEY[s]);
      btSlots(slot, out.records, keyboards);
      bool changed = false;
      for (int s = 0; s < 3; ++s)
        if (slot[s] != was[s] && nvs_set_str(h, KEY[s], slot[s].c_str()) == ESP_OK) changed = true;
      if (changed) nvs_commit(h);
      nvs_close(h);
      LOG("Bluetooth pairings to ESPectrum: %d records, slots %s %s %s%s", (int) out.records.size(),
          slot[0].empty() ? "-" : "joy1", slot[1].empty() ? "-" : "joy2", slot[2].empty() ? "-" : "kbd", changed ? " (changed)" : "");
    }
    setShared(true);
  }
  nvs_flash_deinit_partition("nvs");
}

static void shareFromEspectrum(const char * space) {
  if (nvs_flash_init_partition("nvs") != ESP_OK) return;
  Side esp;
  readSide("nvs", esp);
  uint8_t kbd[6];
  bool hasKbd = espectrumKeyboard(space, kbd);
  nvs_flash_deinit_partition("nvs");
  esp.records = btKeep(esp.records, BT_ROOM);
  if (!writeSide(BT_PARTITION, esp)) return;
  // the list follows: names kept, a new one named by its address until it connects here
  Saved now[BT_PADS_MAX];
  int n = 0;
  for (auto const & r : esp.records) {
    bool listed = false;
    for (int j = 0; j < n; ++j) if (!memcmp(now[j].addr, r.addr, 6)) listed = true;
    if (listed || n == BT_PADS_MAX) continue;
    memcpy(now[n].addr, r.addr, 6);
    int old = find(r.addr);
    snprintf(now[n].name, sizeof(now[n].name), "%s", old >= 0 ? known[old].name : btMacText(r.addr).c_str());
    now[n].keyboard = (old >= 0 && known[old].keyboard) || (hasKbd && !memcmp(r.addr, kbd, 6));
    ++n;
  }
  memcpy(known, now, sizeof(now));
  knownCount = n;
  save();
  setShared(false);
  LOG("Bluetooth pairings from ESPectrum: %d records, %d devices", (int) esp.records.size(), n);
}

// --- in the task of BTstack

static void dropKeys(bd_addr_t addr) {
  gap_drop_link_key_for_bd_addr(addr);
  for (int i = 0; i < le_device_db_max_count(); ++i) {
    int type = BD_ADDR_TYPE_UNKNOWN;
    bd_addr_t a;
    sm_key_t irk;
    le_device_db_info(i, &type, a, irk);
    if (type != BD_ADDR_TYPE_UNKNOWN && memcmp(a, addr, 6) == 0) le_device_db_remove(i);
  }
}

static void remove(int i) {  // with the lock
  for (int j = i; j < knownCount - 1; ++j) { known[j] = known[j + 1]; seatOf[j] = seatOf[j + 1]; batteryOf[j] = batteryOf[j + 1]; }
  --knownCount;
}

// what a device was let go of: its buttons or keys up
static void release(int idx) {
  int seat = deviceSeat[idx];
  if (seat == 0 || seat == 1) {
    for (int b = 0; b < PAD_BUTTONS; ++b) if (held[seat] >> b & 1) inputPadButton(seat, (PadButton) b, false);
    held[seat] = 0;
  } else if (seat == BT_SEAT_KEYBOARD) inputHidKeys(0, nullptr, 0);
  deviceSeat[idx] = -1;
  deviceBattery[idx] = 0;
}

static void onInit(int, const char **) {}

static void onInitComplete() {
  uni_virtual_device_set_enabled(false);  // the mouse some pads carry would take the place of a pad
  uni_bt_start_scanning_and_autoconnect_unsafe();
  uni_bt_allow_incoming_connections(true);
  status = BT_ON;
  ++revision;
}

static uni_error_t onDiscovered(bd_addr_t addr, const char *, uint16_t cod, uint8_t) {
  // pads and keyboards; not mice
  uint16_t minor = cod & UNI_BT_COD_MINOR_MASK;
  if ((minor & UNI_BT_COD_MINOR_MICE) && !(minor & (UNI_BT_COD_MINOR_GAMEPAD | UNI_BT_COD_MINOR_JOYSTICK | UNI_BT_COD_MINOR_KEYBOARD)))
    return UNI_ERROR_IGNORE_DEVICE;
  xSemaphoreTake(lock, portMAX_DELAY);
  bool wanted = find(addr) >= 0;
  xSemaphoreGive(lock);
  return wanted || pairing() ? UNI_ERROR_SUCCESS : UNI_ERROR_IGNORE_DEVICE;
}

static void onConnected(uni_hid_device_t *) {}

static uni_error_t onReady(uni_hid_device_t * d) {
  int idx = uni_hid_device_get_idx_for_instance(d);
  bool keyboard = uni_hid_device_is_keyboard(d);
  if (idx < 0 || idx >= DEVICES || (!keyboard && !uni_hid_device_is_gamepad(d))) return UNI_ERROR_IGNORE_DEVICE;
  // a pad takes pad 1 or 2, whichever is free; one keyboard at a time
  int seat = -1;
  for (int s : keyboard ? std::initializer_list<int>{ BT_SEAT_KEYBOARD } : std::initializer_list<int>{ 0, 1 }) {
    bool taken = false;
    for (int j = 0; j < DEVICES; ++j) if (j != idx && deviceSeat[j] == s) taken = true;
    if (!taken) { seat = s; break; }
  }
  if (seat < 0) return UNI_ERROR_IGNORE_DEVICE;
  bd_addr_t evicted;
  bool evict = false;
  xSemaphoreTake(lock, portMAX_DELAY);
  int i = find(d->conn.btaddr);
  if (i < 0 && pairing()) {
    if (knownCount == BT_PADS_MAX) {
      // no room: the oldest one that is not connected leaves
      for (int j = 0; j < knownCount && !evict; ++j)
        if (seatOf[j] < 0) { memcpy(evicted, known[j].addr, 6); remove(j); evict = true; }
    }
    if (knownCount < BT_PADS_MAX) {
      i = knownCount++;
      memcpy(known[i].addr, d->conn.btaddr, 6);
      const char * name = uni_hid_device_has_name(d) ? d->name : bd_addr_to_str(d->conn.btaddr);
      strncpy(known[i].name, name, BT_NAME_CHARS);
      known[i].name[BT_NAME_CHARS] = 0;
      known[i].keyboard = keyboard;
      batteryOf[i] = -1;
      save();
      pairUntil = 0;
    }
  }
  if (i >= 0) {
    seatOf[i] = seat;
    // one that came from ESPectrum is listed by its address until its name and kind are known
    uint8_t a[6];
    bool named = btMacParse(known[i].name, a) && uni_hid_device_has_name(d);
    if (named) {
      strncpy(known[i].name, d->name, BT_NAME_CHARS);
      known[i].name[BT_NAME_CHARS] = 0;
    }
    if (named || known[i].keyboard != keyboard) {
      known[i].keyboard = keyboard;
      save();
    }
  }
  xSemaphoreGive(lock);
  if (evict) dropKeys(evicted);
  if (i < 0) return UNI_ERROR_IGNORE_DEVICE;  // not paired here and not pairing: Bluepad32 disconnects it
  deviceSeat[idx] = seat;
  deviceBattery[idx] = 0;
  if (seat != BT_SEAT_KEYBOARD) {
    held[seat] = 0;
    // the pad says it is in: its number on the lights, a short buzz
    if (d->report_parser.set_player_leds) d->report_parser.set_player_leds(d, 1 << seat);
    if (d->report_parser.play_dual_rumble) d->report_parser.play_dual_rumble(d, 0, 150, 160, 80);
  }
  ++revision;
  return UNI_ERROR_SUCCESS;
}

static void onDisconnected(uni_hid_device_t * d) {
  int idx = uni_hid_device_get_idx_for_instance(d);
  xSemaphoreTake(lock, portMAX_DELAY);
  int i = find(d->conn.btaddr);
  if (i >= 0) { seatOf[i] = -1; batteryOf[i] = -1; }
  xSemaphoreGive(lock);
  if (idx >= 0 && idx < DEVICES) release(idx);
  ++revision;
}

// the battery level as the screen shows it: in steps of 10 %, so small changes do not redraw it
static void battery(uni_hid_device_t * d, int idx, uint8_t value) {
  if (value == deviceBattery[idx]) return;
  deviceBattery[idx] = value;
  int percent = value == UNI_CONTROLLER_BATTERY_NOT_AVAILABLE ? -1 : (value - 1) * 100 / 254;
  if (percent >= 0) percent = (percent + 5) / 10 * 10;
  xSemaphoreTake(lock, portMAX_DELAY);
  int i = find(d->conn.btaddr);
  bool changed = i >= 0 && batteryOf[i] != percent;
  if (changed) batteryOf[i] = percent;
  xSemaphoreGive(lock);
  if (changed) ++revision;
}

static void onData(uni_hid_device_t * d, uni_controller_t * ctl) {
  int idx = uni_hid_device_get_idx_for_instance(d);
  if (idx < 0 || idx >= DEVICES || deviceSeat[idx] < 0) return;
  battery(d, idx, ctl->battery);
  int seat = deviceSeat[idx];
  if (ctl->klass == UNI_CONTROLLER_CLASS_GAMEPAD && (seat == 0 || seat == 1)) {
    uni_gamepad_t const & g = ctl->gamepad;
    uint16_t now = btPadMask(g.dpad, g.buttons, g.misc_buttons, g.axis_x, g.axis_y), changed = now ^ held[seat];
    held[seat] = now;
    for (int b = 0; b < PAD_BUTTONS; ++b) if (changed >> b & 1) inputPadButton(seat, (PadButton) b, now >> b & 1);
  } else if (ctl->klass == UNI_CONTROLLER_CLASS_KEYBOARD && seat == BT_SEAT_KEYBOARD)
    inputHidKeys(ctl->keyboard.modifiers, ctl->keyboard.pressed_keys, UNI_KEYBOARD_PRESSED_KEYS_MAX);
}

static const uni_property_t * onProperty(uni_property_idx_t) { return nullptr; }
static void onOob(uni_platform_oob_event_t, void *) {}

static void forgetNow(void *) {
  uni_hid_device_t * d = uni_hid_device_get_instance_for_address(forgetAddr);
  if (d) {
    int idx = uni_hid_device_get_idx_for_instance(d);
    if (idx >= 0 && idx < DEVICES) release(idx);
    uni_hid_device_disconnect(d);
    uni_hid_device_delete(d);
  }
  dropKeys(forgetAddr);
  xSemaphoreTake(lock, portMAX_DELAY);
  int i = find(forgetAddr);
  if (i >= 0) { remove(i); save(); }
  xSemaphoreGive(lock);
  ++revision;
}

static void stopNow(void *) {
  uni_bt_stop_scanning_unsafe();
  uni_bt_allow_incoming_connections(false);
  hci_power_control(HCI_POWER_OFF);  // closes the connections first
  stopped = true;
}

static void task(void *) {
  btstack_init();
  uni_platform_set_custom(&platform);
  uni_init(0, nullptr);
  loopReady = true;
  btstack_run_loop_execute();  // does not return
  vTaskDelete(nullptr);
}

// --- from the menu

void bluetoothBegin(bool wanted, bool psram, const char * espectrum) {
  lock = xSemaphoreCreateMutex();
  for (int & s : seatOf) s = -1;
  for (int & b : batteryOf) b = -1;
  for (int & s : deviceSeat) s = -1;
  esp_reset_reason_t reason = esp_reset_reason();
  bool crashed = guard == GUARD && (reason == ESP_RST_PANIC || reason == ESP_RST_INT_WDT || reason == ESP_RST_TASK_WDT ||
                                    reason == ESP_RST_WDT || reason == ESP_RST_BROWNOUT);
  guard = 0;
  if (!psram) status = BT_NO_PSRAM;
  else if (!wanted) status = BT_OFF;
  else if (crashed) status = BT_FAILED;
  else status = BT_STARTING;
  if (psram && wanted) {
    load();  // the list for the screen, also after a crash
    if (espectrum && shared()) shareFromEspectrum(espectrum);  // ESPectrum ran since it got them
  }
  if (status != BT_STARTING) {
    // the 56 KB kept for the controller and the static memory of its libraries and of the host
    // (BTstack, Bluepad32), back to the heap
    esp_bt_mem_release(ESP_BT_MODE_BTDM);
    releasedHost = btHostMemoryRelease();
    LOG("Bluetooth not started (status %d): %u bytes of its host given to the heap", (int) status.load(), (unsigned) releasedHost);
    return;
  }
  guard = GUARD;
  platform.name = "loader";
  platform.init = onInit;
  platform.on_init_complete = onInitComplete;
  platform.on_device_discovered = onDiscovered;
  platform.on_device_connected = onConnected;
  platform.on_device_disconnected = onDisconnected;
  platform.on_device_ready = onReady;
  platform.on_controller_data = onData;
  platform.get_property = onProperty;
  platform.on_oob_event = onOob;
  xTaskCreate(task, "bt", 8192, nullptr, 5, nullptr);
}

BtStatus bluetoothStatus() { return (BtStatus) status.load(); }
int bluetoothRevision() {
  // the end of a pairing that ran out is a change too
  uint32_t until = pairUntil;
  if (until && nowS() >= until && pairUntil.compare_exchange_strong(until, 0)) ++revision;
  return revision;
}

int bluetoothPads(BtPad out[BT_PADS_MAX]) {
  if (!lock) return 0;
  xSemaphoreTake(lock, portMAX_DELAY);
  int n = knownCount;
  for (int i = 0; i < n; ++i) {
    memcpy(out[i].addr, known[i].addr, 6);
    memcpy(out[i].name, known[i].name, sizeof(out[i].name));
    out[i].seat = seatOf[i];
    out[i].keyboard = known[i].keyboard;
    out[i].battery = batteryOf[i];
  }
  xSemaphoreGive(lock);
  return n;
}

void bluetoothPair(bool on) {
  pairUntil = on && status == BT_ON ? nowS() + PAIR_SECONDS : 0;
  ++revision;
}

int bluetoothPairingLeft() {
  uint32_t until = pairUntil, now = nowS();
  return until > now ? (int)(until - now) : 0;
}

void bluetoothForget(const uint8_t addr[6]) {
  if (status == BT_ON && loopReady) {
    memcpy(forgetAddr, addr, 6);
    forgetCall.callback = forgetNow;
    btstack_run_loop_execute_on_main_thread(&forgetCall);
    return;
  }
  // Bluetooth is not running: only the list; its keys are of no use without it
  if (!lock) return;
  xSemaphoreTake(lock, portMAX_DELAY);
  int i = find(addr);
  if (i >= 0) { remove(i); save(); }
  xSemaphoreGive(lock);
  ++revision;
}

bool bluetoothStop() {
  if (status != BT_ON && status != BT_STARTING) return false;
  for (int i = 0; i < 200 && !loopReady; ++i) vTaskDelay(pdMS_TO_TICKS(10));
  if (loopReady) {
    stopCall.callback = stopNow;
    btstack_run_loop_execute_on_main_thread(&stopCall);
    for (int i = 0; i < 100 && !stopped; ++i) vTaskDelay(pdMS_TO_TICKS(10));
    vTaskDelay(pdMS_TO_TICKS(300));  // the pads are told and the radio stops
  }
  pairUntil = 0;
  status = BT_OFF;
  guard = 0;
  ++revision;
  return true;
}
