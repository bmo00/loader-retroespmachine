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

// Points otadata back to the emulator if the network app was the last one started.
void repairBoot();

// Starts the network app in esp1, installing it first from /.loader/network.bin if that file is a
// different build. Only returns on failure.
Failure startNetwork(SwapUi & ui);

// Boots the given firmware. Only returns on failure.
// videoMode: loader mode to set in the emulator settings, -1 to leave them alone.
// videoMode >= 0: set in the emulator (video_sync); joystick: turn on the joystick adapter in
// ESPectrum if one was found (joystick_sync)
Failure launch(Version const & version, SwapUi & ui, int videoMode, bool joystick);
