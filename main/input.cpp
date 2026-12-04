#include "input.h"
#include "capture.h"
#include <atomic>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static fabgl::Keyboard * port0 = nullptr;  // port 0: its queue is the one the screens read
static std::atomic<int> seen(0);
static std::atomic<bool> padLast(false);
static std::atomic<bool> keyboard(false);
static std::atomic<int> padPorts(0);
// what each port delivered, for the log (inputActivity)
static std::atomic<int> keysIn[2], padsIn[2], lastIn[2];

static void count(int port, fabgl::VirtualKey vk) {
  ++keysIn[port];
  lastIn[port] = vk;
  if (vk >= fabgl::VK_JOY1LEFT && vk <= fabgl::VK_JOY2Z) ++padsIn[port];
}
static bool port1Free = false, port1Started = false;

static fabgl::VirtualKey keyOf(PadButton b) {
  switch (padKey(b)) {
    case PADKEY_LEFT:    return fabgl::VK_LEFT;
    case PADKEY_RIGHT:   return fabgl::VK_RIGHT;
    case PADKEY_UP:      return fabgl::VK_UP;
    case PADKEY_DOWN:    return fabgl::VK_DOWN;
    case PADKEY_ENTER:   return fabgl::VK_RETURN;
    case PADKEY_ESCAPE:  return fabgl::VK_ESCAPE;
    case PADKEY_OPTIONS: return fabgl::VK_O;
    case PADKEY_WIFI:    return fabgl::VK_W;
    case PADKEY_SCREENSHOT: return fabgl::VK_PRINTSCREEN;
    default:             return fabgl::VK_NONE;
  }
}

// a joystick key of FabGL (patches/fabgl-keyboard-joystick.patch) as the key of the screens; other
// keys as they are. Runs in the task of a keyboard: no logging here (small stack, card access).
static fabgl::VirtualKey translateKey(fabgl::VirtualKey vk);

// Print Screen (keyboard, or Z of a joystick): a screenshot, never a key for the screens
static fabgl::VirtualKey translate(fabgl::VirtualKey vk, bool down) {
  fabgl::VirtualKey k = translateKey(vk);
  if (k != fabgl::VK_PRINTSCREEN) return k;
  if (down) captureRequest();
  return fabgl::VK_NONE;
}

static fabgl::VirtualKey translateKey(fabgl::VirtualKey vk) {
  if (vk < fabgl::VK_JOY1LEFT || vk > fabgl::VK_JOY2Z) {
    if (vk != fabgl::VK_NONE) { padLast = false; keyboard = true; }
    return vk;
  }
  int n = vk - fabgl::VK_JOY1LEFT;
  seen |= 1 << (n / PAD_BUTTONS);
  padLast = true;
  return keyOf((PadButton)(n % PAD_BUTTONS));
}

void inputPadButton(int pad, PadButton b, bool down) {
  if (pad < 0 || pad > 1 || !port0) return;
  seen |= 1 << pad;
  padLast = true;
  fabgl::VirtualKey vk = keyOf(b);
  if (vk == fabgl::VK_PRINTSCREEN) { if (down) captureRequest(); }
  else if (vk != fabgl::VK_NONE) port0->injectVirtualKey(vk, down);
}

int inputPads() { return seen; }
bool inputKeyboard() { return keyboard; }
bool inputPadLast() { return padLast; }
void inputKeyboardUsed() { padLast = false; }

// the keyboard of port 1 answers its reset slowly or never (an ESPjoy does not): started apart, so
// the screens do not wait for it
static void port1Task(void * p) {
  fabgl::Keyboard * second = (fabgl::Keyboard *) p;
  // its keys go to the queue of port 0; nothing is kept in its own
  second->onVirtualKey = [](fabgl::VirtualKey * vk, bool down) {
    count(1, *vk);
    if (*vk >= fabgl::VK_JOY1LEFT && *vk <= fabgl::VK_JOY2Z) padPorts |= 2;
    fabgl::VirtualKey k = translate(*vk, down);
    if (k != fabgl::VK_NONE && port0) port0->injectVirtualKey(k, down);
    *vk = fabgl::VK_NONE;
  };
  second->begin(true, false, 1);
  if (second->isKeyboardAvailable()) keyboard = true;  // a keyboard, not an ESPjoy: it answered
  vTaskDelete(nullptr);
}

void inputBegin(fabgl::PS2Controller & ps2, BoardInfo const & board) {
  // GPIO 26/27 hold the membrane on ESPectrum boards and the MCP23017 (27) on ESPectrum+
  bool port1 = port1Free = !board.zxKeyboard && !board.mcpKeyboard;
  if (port1) ps2.begin(GPIO_NUM_33, GPIO_NUM_32, GPIO_NUM_26, GPIO_NUM_27);
  else ps2.begin(GPIO_NUM_33, GPIO_NUM_32);
  port0 = new fabgl::Keyboard;
  ps2.setKeyboard(port0);
  port0->onVirtualKey = [](fabgl::VirtualKey * vk, bool down) {
    count(0, *vk);
    if (*vk >= fabgl::VK_JOY1LEFT && *vk <= fabgl::VK_JOY2Z) padPorts |= 1;
    *vk = translate(*vk, down);
  };
  port0->begin(true, true, 0);
  if (port0->isKeyboardAvailable()) keyboard = true;
}

void inputStartPort1() {
  if (!port1Free || port1Started) return;
  port1Started = true;
  xTaskCreate(port1Task, "port1", 3072, new fabgl::Keyboard, 5, nullptr);
}

int inputPadPorts() { return padPorts; }

void inputActivity(int port, int & keys, int & pads, int & last) {
  keys = keysIn[port & 1];
  pads = padsIn[port & 1];
  last = lastIn[port & 1];
}
