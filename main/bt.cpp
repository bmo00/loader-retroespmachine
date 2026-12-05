#include "bt.h"
#include "pad.h"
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

// input.h (not included: FabGL and BTstack headers in one file): a button of pad 0 or 1
void inputPadButton(int pad, PadButton b, bool down);

// the values btPadMask (pad.h) is written for
static_assert(DPAD_UP == 1 && DPAD_DOWN == 2 && DPAD_RIGHT == 4 && DPAD_LEFT == 8, "D-pad bits of Bluepad32");
static_assert(BUTTON_A == 1 && BUTTON_B == 2 && BUTTON_X == 4 && BUTTON_Y == 8, "button bits of Bluepad32");
static_assert(MISC_BUTTON_SELECT == 2 && MISC_BUTTON_START == 4 && MISC_BUTTON_CAPTURE == 8, "misc bits of Bluepad32");
static_assert(CONFIG_BLUEPAD32_MAX_DEVICES == 2, "pads 1 and 2");

#define BT_PARTITION "ldrnvs"   // also in the patches of BTstack and Bluepad32
#define BT_NAMESPACE "loader"
#define BT_KEY "btpads"
static const int PAIR_SECONDS = 60;
static const uint32_t GUARD = 0x42544F4Eu;

// set while Bluetooth runs: found again after a crash, the next start leaves Bluetooth off, so a
// fault in it cannot keep the menu from starting
static RTC_NOINIT_ATTR uint32_t guard;

struct Saved { uint8_t addr[6]; char name[BT_NAME_CHARS + 1]; };
static Saved known[BT_PADS_MAX];
static int knownCount = 0;
static int seatOf[BT_PADS_MAX];    // of known[i]: 0, 1 or -1
static uint16_t held[2];            // buttons down of each seat (PadButton bits)
static SemaphoreHandle_t lock;      // known, knownCount, seatOf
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
  for (int j = i; j < knownCount - 1; ++j) { known[j] = known[j + 1]; seatOf[j] = seatOf[j + 1]; }
  --knownCount;
}

static void release(int seat) {
  for (int b = 0; b < PAD_BUTTONS; ++b) if (held[seat] >> b & 1) inputPadButton(seat, (PadButton) b, false);
  held[seat] = 0;
}

static void onInit(int, const char **) {}

static void onInitComplete() {
  uni_virtual_device_set_enabled(false);  // the mouse some pads carry would take the seat of a pad
  uni_bt_start_scanning_and_autoconnect_unsafe();
  uni_bt_allow_incoming_connections(true);
  status = BT_ON;
  ++revision;
}

static uni_error_t onDiscovered(bd_addr_t addr, const char *, uint16_t cod, uint8_t) {
  // pads only: keyboards and mice are not used here
  uint16_t minor = cod & UNI_BT_COD_MINOR_MASK;
  if ((minor & (UNI_BT_COD_MINOR_KEYBOARD | UNI_BT_COD_MINOR_MICE)) && !(minor & (UNI_BT_COD_MINOR_GAMEPAD | UNI_BT_COD_MINOR_JOYSTICK)))
    return UNI_ERROR_IGNORE_DEVICE;
  xSemaphoreTake(lock, portMAX_DELAY);
  bool wanted = find(addr) >= 0;
  xSemaphoreGive(lock);
  return wanted || pairing() ? UNI_ERROR_SUCCESS : UNI_ERROR_IGNORE_DEVICE;
}

static void onConnected(uni_hid_device_t *) {}

static uni_error_t onReady(uni_hid_device_t * d) {
  int seat = uni_hid_device_get_idx_for_instance(d);
  if (!uni_hid_device_is_gamepad(d) || seat < 0 || seat > 1) return UNI_ERROR_IGNORE_DEVICE;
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
      save();
      pairUntil = 0;
    }
  }
  if (i >= 0) seatOf[i] = seat;
  xSemaphoreGive(lock);
  if (evict) dropKeys(evicted);
  if (i < 0) return UNI_ERROR_IGNORE_DEVICE;  // not paired here and not pairing: Bluepad32 disconnects it
  held[seat] = 0;
  if (d->report_parser.set_player_leds) d->report_parser.set_player_leds(d, 1 << seat);
  ++revision;
  return UNI_ERROR_SUCCESS;
}

static void onDisconnected(uni_hid_device_t * d) {
  int seat = uni_hid_device_get_idx_for_instance(d);
  xSemaphoreTake(lock, portMAX_DELAY);
  int i = find(d->conn.btaddr);
  if (i >= 0) seatOf[i] = -1;
  xSemaphoreGive(lock);
  if (seat >= 0 && seat <= 1) release(seat);
  ++revision;
}

static void onData(uni_hid_device_t * d, uni_controller_t * ctl) {
  int seat = uni_hid_device_get_idx_for_instance(d);
  if (ctl->klass != UNI_CONTROLLER_CLASS_GAMEPAD || seat < 0 || seat > 1) return;
  uni_gamepad_t const & g = ctl->gamepad;
  uint16_t now = btPadMask(g.dpad, g.buttons, g.misc_buttons, g.axis_x, g.axis_y), changed = now ^ held[seat];
  held[seat] = now;
  for (int b = 0; b < PAD_BUTTONS; ++b) if (changed >> b & 1) inputPadButton(seat, (PadButton) b, now >> b & 1);
}

static const uni_property_t * onProperty(uni_property_idx_t) { return nullptr; }
static void onOob(uni_platform_oob_event_t, void *) {}

static void forgetNow(void *) {
  uni_hid_device_t * d = uni_hid_device_get_instance_for_address(forgetAddr);
  if (d) {
    int seat = uni_hid_device_get_idx_for_instance(d);
    if (seat >= 0 && seat <= 1) release(seat);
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

void bluetoothBegin(bool wanted, bool psram) {
  lock = xSemaphoreCreateMutex();
  for (int & s : seatOf) s = -1;
  esp_reset_reason_t reason = esp_reset_reason();
  bool crashed = guard == GUARD && (reason == ESP_RST_PANIC || reason == ESP_RST_INT_WDT || reason == ESP_RST_TASK_WDT ||
                                    reason == ESP_RST_WDT || reason == ESP_RST_BROWNOUT);
  guard = 0;
  if (!psram) status = BT_NO_PSRAM;
  else if (!wanted) status = BT_OFF;
  else if (crashed) status = BT_FAILED;
  else status = BT_STARTING;
  if (psram && wanted) load();  // the list for the screen, also after a crash
  if (status != BT_STARTING) {
    // the 56 KB kept for the controller and the static memory of its libraries, back to the heap
    esp_bt_mem_release(ESP_BT_MODE_BTDM);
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
int bluetoothRevision() { return revision; }

int bluetoothPads(BtPad out[BT_PADS_MAX]) {
  if (!lock) return 0;
  xSemaphoreTake(lock, portMAX_DELAY);
  int n = knownCount;
  for (int i = 0; i < n; ++i) {
    memcpy(out[i].addr, known[i].addr, 6);
    memcpy(out[i].name, known[i].name, sizeof(out[i].name));
    out[i].seat = seatOf[i];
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
