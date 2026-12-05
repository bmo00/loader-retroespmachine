# Changelog

## [1.4.0] - unreleased

**The partition table changes: boards with 1.3.1 or older need `loader-full` flashed once over USB.**
The card stays as it is.

### Added
- **Bluetooth controllers** in the menu, on boards with PSRAM (Bluepad32 and BTstack): two pads at a
  time, classic Bluetooth and BLE. A screen (B, or the last row of the options) turns Bluetooth on
  or off, pairs a pad (60 seconds), lists the pads paired with their state and forgets one. Paired
  pads connect by themselves; others are ignored outside the pairing. The pads are let go before an
  emulator is flashed or started. `bluetooth=` in `loader.ini`.
- **Bluetooth keyboard** in the menu, besides the two pads; its keys do what those of a PS/2 one do.
- The Bluetooth screen shows an icon for each pad or keyboard and its **battery** when the device
  tells it; a pad shows its number on its lights and **buzzes briefly** when it connects.
- **Bluetooth mark at the foot** of the menu, left of the version: on, the number of devices
  connected, or pairing (a pairing goes on in the menu after leaving the Bluetooth screen).
- **Pairings shared with ESPectrum 1.5** (same Bluepad32 and BTstack): ESPectrum gets the pads paired
  in the loader when it is booted, with its free joystick and keyboard slots set to them, and the loader takes
  the ones paired in ESPectrum when it comes back. `bluetooth_share=` in `loader.ini`, and a row in
  the Bluetooth screen.
- One binary for every board: without PSRAM Bluetooth is never started and its memory goes back to
  the heap; with PSRAM, big allocations (TLS, zip window, WiFi buffers) go there by themselves.
- Where Bluetooth does not start (no PSRAM, turned off, WiFi mode), the static memory of BTstack and
  Bluepad32 goes to the heap too: about 6 KB more.
- About 18 KB more free memory in the menu: the static memory of the WiFi code (lwIP, WiFi driver,
  mDNS, WPA, the GitHub download buffer) goes to the heap there, since the menu never starts WiFi;
  the screen and settings of the WiFi mode are only made when it starts.
- A partition for the settings of the loader that live in the flash (`ldrnvs`, 48 KB taken from
  `ldrstate`): the Bluetooth pairings, apart from the settings of the emulators.

### Changed
- **One app** for the menu and the WiFi transfer, in a partition of 1856 KB (it was two apps, 512 and
  1344 KB): W restarts it in its WiFi mode, with all the memory for WiFi, and leaving comes back to
  the menu. No `network.bin` on the card any more, and nothing to install when W is pressed.
- **Updates of the loader** are one file, `loader-<version>.bin`, from the web page or from GitHub.
  The new version goes through the emulator slot (a running app cannot write over itself): the board
  restarts twice and comes back to the WiFi mode in about a minute; a power cut in the middle is
  recovered at the next start. The emulator loaded is flashed again when it is booted. The file can
  also be copied to the card as `/.loader/update.bin`.
- The emulators can no longer update themselves from their own menus (their second app slot is now
  part of the loader): new images come from the card, the web page or GitHub.
- 16 KB more free memory in the menu: the buffers of fingerprints, saved copies and the settings
  check are only reserved while they are used.
- FreeRTOS functions that are not called from interrupts live in flash (8 KB of IRAM free), as
  ESPectrum does.

### Internal
- The log says every 5 seconds, when it changed, how many keys each PS/2 port delivered and how many
  came from a joystick: to find why a joystick adapter does not reach the menu on some boards.
- CI checks the IRAM used too, which has to leave room for the Bluetooth controller
  (`docs/bluetooth-plan.md`).

## [1.3.1] - 2026-12-04

### Added
- **Screenshots**: Print Screen (or Z on a joystick) saves the screen as a BMP in
  `/.loader/screenshots/`, on any screen of the loader and the network app.
- **Screen saver**: after some minutes without a key in the menu (5 by default, `screensaver`, also
  in Options), the logo moves over a black screen; any key brings the menu back.
- **Joystick in ESPectrum**: when the loader found a joystick adapter, booting ESPectrum turns it on
  in its settings (second PS/2 device: keyboard / DB9 adapter), unless another device is chosen
  there. `joystick_sync`, also in Options.
- `ps2_port2=off` keeps the loader away from the second PS/2 port.
- Version box: a thin bar on its right shows where the version is among the ones shown.

### Changed
- The network app has the same foot as the menu: Spectrum stripe, keyboard and joysticks, board,
  video mode, site and version.
- Options has two more rows (joystick in ESPectrum, screen saver), a bit closer together.
- Less static memory: the table of texts with other key names (membrane, joystick) is only made
  when it is needed.

### Internal
- Every push and pull request is checked on GitHub Actions: FabGL patches, PC tests, build of both
  apps and sizes against `tools/size_budget.json` and the latest release.
- A PC test checks that every text fits its place on the screen in every language and with every
  keyboard.

## [1.3.0] - 2026-12-04

### Added
- **Joysticks**: DB9 joysticks work in the loader and in the network app through a DB9 to PS/2
  adapter such as the ESPjoy, two at a time. The adapter goes on the second PS/2 port (TTGO VGA32 and
  other boards with two) or on the PS/2 / USB-A port of any board, ESPectrum and ESPectrum+ included.
  - Directions move, A boots or accepts, B goes back, START opens the options and MODE the WiFi
    transfer.
  - Each joystick is found with its first button and marked at the foot of the menu.
  - While the joystick is in use, the texts name its buttons (A, B, START, MODE) and the help (F1)
    shows them in a column of their own.
- **Keyboard mark**: a PS/2 keyboard shows at the foot of the menu once it answers or is used.

### Changed
- **New menu layout**: the keys and what they do in a grid of two rows, aligned in every language;
  the filter in use in its own cell (F), amber when it hides versions. Below a Spectrum stripe, the
  foot: keyboard and joysticks, board and loader version, video mode and site.
- The auto boot countdown shows in place of "Select an emulator".
- The arrows of the version box light up when the version changes, so a key press is seen.

### Fixed
- The options and video mode screens no longer flicker: only the lines that change are redrawn.

## [1.2.0] - 2026-12-04

### Added
- **Versions from GitHub**: the network app looks for new versions of the loader, the network app and
  the emulators in GitHub releases (`update_repo`, `repo_espectrum`, `repo_cpcesp`, `repo_mspx` in
  `loader.ini`) and lists them by emulator with their state (new, on the card, installed). One key or
  button downloads a version over HTTPS, checking its SHA-256, and saves or installs it. U key on the
  screen, *Look for versions* on the web page; optionally a search when the network app starts.

### Changed
- Start-up screen: the logo and what is ready (SD card and its size, board, video mode, emulators,
  versions) instead of "Reading the SD card".
- The search for versions shows each step on the screen and on the web page (clock, each repository
  with the KB received and what it found), and a download from the screen its size and speed.
- Less memory and flash used: the artwork is drawn straight from flash, buffers are reserved only
  while they are used, the CRC32 comes from the ROM and the web page is stored compressed. The
  network app is 40 KB smaller and keeps the 64 colour screen while it downloads over HTTPS.
- Release workflow: GitHub Actions on Node 24; releases can be drafts and prereleases (versions such
  as 1.2.0-beta1).

### Fixed
- A version in a zip file was shown as "old layout" for good when it could not be read once (no
  memory to decompress it): it is read again later. Versions marked by mistake are checked again.
- The fingerprint mark of a version line too long for the box stayed on the screen.
- The flag of the language went out of its row in the options (now 21x14).
- A search for versions right after another one could fail to connect for lack of memory: the
  last result is let go when a new search starts.

## [1.1.0] - 2026-12-04

### Added
- **Zip files**: emulator images can be kept in `.zip` files, alone or several in one file. Each
  `.bin` inside is a version, decompressed while it is flashed.
- **Network app** (W key): a web page to upload, download, rename and delete firmware files, also
  the `.bin` files inside a zip, without taking the card out, and to update the loader and the
  network app itself. Every transfer is checked (CRC32 of what is sent and of what the card holds).
  It joins a WiFi network chosen on the screen (hidden ones too) or starts an own one.
- **Board detection**: Lilygo TTGO VGA32, ESPectrum (with or without PSRAM), ESPectrum+, Olimex
  ESP32-SBC-FabGL and RobGo-RG+, shown in the menu. Versions that cannot run on the board are marked:
  old partition layout, PSRAM needed on a board without it, or no support for the ESPectrum+
  keyboard.
- **Keyboards**: the ZX Spectrum membrane keyboard of the ESPectrum and ESPectrum+ boards works
  together with a PS/2 keyboard, and the screens name its keys (BREAK, EDIT).
- **Options**: auto boot time, time on each mode of the video search and position of the picture in
  the CRT modes can be changed on the options screen, without editing `loader.ini`.

### Changed
- The messages while a version is flashed say what is flashed and from where (zip, copy saved by
  the emulator), and long file names use two lines.
- The fingerprint check is shown as a mark (green tick, red cross) instead of a word.
- The filter shows only the versions of the chosen kind; the cards count them.

### Fixed
- Video mode of CPCESP up to 0.90.pr4, which keeps its settings in another place than later
  versions: those versions started in VGA, out of sync on a CRT.

## [1.0.0] - 2026-12-04

First release of the boot menu for the TTGO VGA32, for the ESPectrum, CPCESP and MSPX emulators.

### Emulators and firmware images
- Images kept on the microSD card in `/.loader/firmwares/espectrum`, `cpcesp` and `mspx`, with
  subfolders; the official file names work as they are.
- Several versions of each emulator, sorted newest first, and release kinds read from the version
  text: stable, release candidate, prerelease, beta and alpha.
- Flashing from the card into the emulator slot, writing only the sectors that change; switching
  emulators takes about 8 to 15 seconds.
- Images that cannot run with the partition layout (ESPectrum 1.0 and earlier) are marked and not
  flashed.

### Settings of the emulators
- The settings (NVS) of each version are saved to `/.loader/settings/<emulator>/<version>` and
  restored when it runs again, including images an emulator updated itself.
- Every copy on the card is read back and checked; the previous copy is kept and used if the current
  one is damaged.
- The settings of the previous version of the same release line can be copied to a new one.
- Delete removes the saved settings of a version.

### Video
- The ten video modes of CPCESP 1.0, VGA at 60 and 50 Hz and CRT at 15 kHz, with its timings and its
  keys held at power on (1/2/3 + Q/W/E, 4+W).
- Automatic search of a mode the screen shows, on the first start or holding V at power on.
- The mode of the menu written into the settings of the emulator before it starts (CPCESP,
  ESPectrum 1.1 to 1.5, MSPX), so it starts with the same kind of signal.

### Menu
- Graphical menu at 320x240 with the artwork of the emulators, in English, Spanish, Portuguese,
  Italian and French.
- Version navigation (arrows, Page Up/Down, Home/End), filter by release kind, automatic boot of the
  loaded or a fixed version, help screen and restart with Ctrl+Alt+Delete or F12.
- Options screen: language, fingerprint check, video mode in the emulators and log file.
- `loader.ini` with every setting, updated from the menu.
- Optional SHA-256 check of the images against a database of 54 known firmwares.
- Thanks screen for Eremus, with 8-bit style effects.

### Tools
- `check_firmware.py`, `video_modes.py` and `make_db.py` to inspect the images and the database.
