// A new version of the loader received over WiFi (web.cpp, updates.cpp). The app cannot write over
// itself: the image, checked whole, is left as UPDATE_BIN with NETWORK_START, and after a restart
// the menu installs it through the emulator slot and comes back to the WiFi mode (swap.h,
// updateLoader).
#pragma once
#include <string>
#include "files.h"

enum SystemResult {
  SYSTEM_SAVED,     // saved as UPDATE_BIN with NETWORK_START: restart to install it
  SYSTEM_REJECTED,  // not a whole image of a loader for this partition table (app.project says what)
  SYSTEM_FAILED,    // card error
};
// A loader image received into 'part' (on the card): checked whole, then left for the menu.
// app: what the image is, filled in.
SystemResult installSystem(std::string const & part, AppInfo & app);
