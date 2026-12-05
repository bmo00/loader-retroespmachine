// Firmware swapping: save settings, flash from SD, restore settings.
#pragma once
#include <string>
#include "catalog.h"
#include "i18n.h"

struct SwapUi {
  // a step, with a line under it saying what it works on
  virtual void step(Str s, std::string const & detail = "") = 0;
  virtual const char * translate(Str s) = 0;  // in the language of the screen
  virtual void progress(int percent) = 0;
  // asks whether the settings of another version must be copied
  virtual bool confirmCopy(std::string const & fromId) = 0;
  virtual bool confirm(Str question) = 0;
  // shows a message for a moment
  virtual void notice(Str s) = 0;
};

struct Failure {
  Str message;
  std::string detail;  // file or error code, shown under the message
};
inline bool failed(Failure const & f) { return f.message != S_COUNT; }  // S_COUNT: no error

// Id of the firmware currently in the emulator slot, empty if none
std::string loadedId();

// Deletes the saved settings of a version (not a saved firmware).
Failure resetSettings(Version const & version);

// A new version of the loader (UPDATE_BIN) cannot be written over the one running: it goes through
// the emulator slot.
//   1. the version running, from the loader partition: saves the settings of the emulator loaded and
//      forgets it, flashes UPDATE_BIN into esp0 and starts it from there
//   2. the new version, running from esp0: copies itself to the loader partition, makes it the boot
//      partition again and restarts (to the WiFi mode if NETWORK_START is there)
// A power cut during 2 leaves esp0 complete: the bootloader starts it when the loader partition
// does not hold a valid app, and 2 runs again. The emulator is flashed again when it is booted.
// Call at start-up with the screen ready. Returns when there is nothing to install (no file, the
// same build, or a file that is not a loader for this partition table, which is removed) or on
// failure.
Failure updateLoader(SwapUi & ui);

// Boots the given firmware. Only returns on failure.
// videoMode: loader mode to set in the emulator settings, -1 to leave them alone.
// videoMode >= 0: set in the emulator (video_sync); joystick: turn on the joystick adapter in
// ESPectrum if one was found (joystick_sync)
// joystick: joystick_sync; bluetooth: the pairings to ESPectrum (bluetooth_share)
Failure launch(Version const & version, SwapUi & ui, int videoMode, bool joystick, bool bluetooth);
// namespace of the settings of an ESPectrum version now in the flash; null for other emulators
const char * espectrumSpace(std::string const & id);
