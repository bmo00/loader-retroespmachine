# loader-retroespmachine

Boot menu for ESP32 boards with VGA and an SD card slot (Lilygo TTGO VGA32, ESPectrum, ESPectrum+,
Olimex ESP32-SBC-FabGL, RobGo-RG+; see [Boards](#boards)) that runs the emulators of
[www.retroespmachine.com](https://www.retroespmachine.com): ESPectrum (ZX Spectrum), CPCESP (Amstrad
CPC) and MSPX (MSX).

The emulator images are kept on the SD card. Choosing one flashes it into the emulator slot of the
board, restores the settings it had the last time it ran and starts it. Pressing the reset button or
powering the board on returns to the menu. New images can also be sent over WiFi from a browser or
downloaded from GitHub, without taking the card out. Keyboards (PS/2, the ZX Spectrum membrane,
Bluetooth), DB9 joysticks and Bluetooth pads work in the menu.

<img src="docs/images/menu.png" width="480" alt="Main menu">

## Contents
- [Installation](#installation)
- [SD card](#sd-card)
- [Menu](#menu)
  - [Options](#options-o)
- [Keyboards and controllers](#keyboards-and-controllers)
  - [Joysticks (ESPjoy)](#joysticks-espjoy)
  - [Bluetooth (B)](#bluetooth-b)
- [Boards](#boards)
- [WiFi transfer](#wifi-transfer)
- [Video modes](#video-modes)
- [Emulator settings](#emulator-settings)
- [loader.ini](#loaderini)
- [Limitations](#limitations)
- [Licenses](#licenses)
- [Thanks](#thanks)

More in `docs/`: [how the loader works](docs/technical.md) (flash layout, updates, memory, web API),
[emulator settings](docs/emulator-settings.md) and [building](docs/building.md).

## Installation
The files are in the [releases](../../releases); `<version>` is the number of the release. Back up
the board first:

    esptool.py --chip esp32 read_flash 0 0x400000 backup.bin

Installation (erases the whole flash):

    esptool.py --chip esp32 erase_flash
    esptool.py --chip esp32 --baud 460800 write_flash 0x0 loader-full-<version>.bin

Then unzip `sd.zip` in the root of the card (FAT32) and copy the emulator images into their folders.
The loader version is shown in the bottom right corner of the menu.

**Coming from 1.3.1 or older**: the partition table changed in 1.4.0 (the menu and the WiFi transfer
are one app now), so those boards need this full installation once, over USB. The card stays as it
is: emulator images, saved settings and `loader.ini` are kept (the emulator loaded is flashed again
when it is booted). The old loaders do not offer the new versions.

Updates from 1.4.0 on keep the settings: from the web page of the WiFi transfer or from GitHub,
without a USB cable (see [WiFi transfer](#wifi-transfer)), or over USB:

    esptool.py --chip esp32 --baud 460800 write_flash 0x220000 loader-<version>.bin

| File | Address | Use |
|---|---|---|
| `loader-full-<version>.bin` | `0x0` | installation, after `erase_flash` |
| `loader-<version>.bin` | `0x220000` | updates (over WiFi, or USB) |
| `bootloader.bin` | `0x1000` | only when a release changes the bootloader |
| `loader.ini.example` | | every option of `loader.ini` |
| `sd.zip` | | folders for the SD card |

## SD card
The loader needs an SD card (a microSD card works through an adapter on boards with a full-size
slot): the emulator images and their saved settings are kept there. Without it the loader waits with
this message and starts as soon as a card is inserted.

<img src="docs/images/sd.png" width="480" alt="Insert the SD card">

What you put on the card (unzip `sd.zip` of the release in its root to get the folders):

    /
    |-- loader.ini                      settings; optional, created on the first start
    `-- .loader/
        `-- firmwares/                  the emulator images, as .bin or .zip files
            |-- espectrum/              ESPectrum images, e.g. ESPectrum.1.4.11.bin
            |-- cpcesp/                 CPCESP images, e.g. CPCESP-1.0.bin, CPCESP.0.85.zip
            `-- mspx/                   MSPX images, e.g. MSPX.0.27.683.alpha.bin

The firmware folders may contain subfolders (for example `Releases/` and `Prereleases/`), up to three
levels. Files other than `.bin` and `.zip` (such as `.upg`) are ignored. Any other folder inside
`/.loader/firmwares` gets its own entry in the menu.

What the loader writes there by itself (do not edit; it can be deleted to start again):

    .loader/
    |-- settings/<emulator>/<version>/  settings saved for each version (nvs.bin), and the image if
    |                                   the emulator changed it (app.bin)
    |-- settings/<emulator>/            last (version saved last), selected (version booted last),
    |                                   arch (CPCESP model)
    |-- cache/                          fingerprints, compatibility and what each image needs;
    |                                   rebuilt when missing
    |-- screenshots/                    screen-0001.bmp... (Print Screen)
    `-- update.bin                      a new loader waiting to be installed (see WiFi transfer)
    loader.log                          messages, with log=1 (loader.old.log, the previous ones)

**File names**: `<emulator><separator><version>.bin`, case insensitive, with `-`, `_`, `.` or a space
as separator. The official names work as they are:

    ESPectrum.1.5.rc2.1.bin    CPCESP 0.84.1 alpha.bin    CPCESP-1.0.bin    MSPX.0.27.683.alpha.bin

**Zip files**: images may also be kept compressed in `.zip` files, alone or several in one file. Each
`.bin` inside a zip is a version of the emulator of the folder, named after that `.bin` (its folder
inside the zip does not matter). It is decompressed while it is flashed (nothing is written to the
card); entries stored or compressed with deflate are supported. Fingerprints and saved settings
follow the name of the `.bin`, so moving an image into a zip keeps them.

**Release kinds** come from the version text, and versions are sorted newest first; within the same
number the order is stable, release candidate, prerelease, beta, alpha (a `hotfix` goes before the
plain build). The newest stable version that can run is preselected, unless another one was booted
last.

| Text in the version | `alpha` | `beta` | `pr`, `pre` | `rc` | none of them |
|---|---|---|---|---|---|
| Kind | alpha | beta | prerelease | release candidate | stable |

### What can run
An emulator runs from the emulator slot of the flash, **1920 KB** (1 966 080 bytes), the same size and
place as in the official images. What counts is the app inside the file: the official downloads are
whole flash images (bootloader, partition table and app), so the file is bigger than what is flashed.
For example ESPectrum 1.5.pr4 is a file of 2042 KB with an app of 1786 KB, and CPCESP 0.90.pr5 965 KB
with 709 KB. A bigger app is not flashed: booting it says *Firmware too big for the slot*, with both
sizes. `tools/check_firmware.py` tells beforehand which images fit.

The loader also reads each image and marks, next to its version, what keeps it from running on the
board:

| Mark | When | Boots |
|---|---|---|
| `old partitions` (red) | the image has a SPIFFS partition and another partition table (ESPectrum 1.0 and earlier) | no |
| `needs PSRAM` (red) | the image stops at start-up without PSRAM and the board has none | no |
| `no ZX keyboard` (amber) | the board is an ESPectrum+ and the image does not read its membrane keyboard: only a PS/2 keyboard works | yes |
| `not compatible` (red) | a zip entry that is encrypted or not stored nor deflated, or a ZIP64 file | no |

## Menu
<img src="docs/images/help.png" width="480" alt="Help screen (F1) with the keys and the joystick buttons">

| Key | Action |
|---|---|
| Left / Right | Emulator |
| Up / Down | Version |
| Page Up / Page Down | 10 versions up or down |
| Home / End | Newest / oldest version |
| Enter | Boot the selected version |
| Delete | Delete the saved settings of the selected version (asks first) |
| F | Filter: all, stable, release candidate, prerelease, beta, alpha (the cards count the versions it lets through) |
| V | [Video modes](#video-modes) |
| O | [Options](#options-o) |
| W | [WiFi transfer](#wifi-transfer) |
| B | [Bluetooth](#bluetooth-b) |
| C | Thanks screen |
| Print Screen | Screenshot to `/.loader/screenshots/` (any screen, also in the WiFi mode; the top left corner flashes when it is saved) |
| F1 | Help |
| Ctrl+Alt+Delete, F12 | Restart the loader |

When an emulator is already loaded, or `default=` is set in `loader.ini`, it starts after `autoboot`
seconds unless a key is pressed; the countdown shows in place of "Select an emulator".

Under the version box, the main keys and what they do, with the filter in use (amber when it hides
versions); the arrows of the box light up when the version changes. Below a Spectrum stripe, the
foot: the keyboard and joysticks found, the board, the Bluetooth mark, the loader version, the video
mode and the site.

**Version box.** The first line is the version selected; the second one says, separated by dashes:

| Part | Meaning |
|---|---|
| `11/31` | position among the versions shown, and how many; `4/9 (31)` when the filter hides some |
| `stable`, `release candidate`, `prerelease`, `beta`, `alpha` | kind of version |
| `needs PSRAM`, `old partitions`, `no ZX keyboard` | see [What can run](#what-can-run) |
| `loaded` (green) | the version now in the flash: it boots at once, without flashing |
| mark | with *Verify firmwares*, the fingerprint of the image (below) |

A thin bar on the right of the box shows where the version is among the ones shown.

**Fingerprints.** The loader computes the SHA-256 of each image while the menu waits for keys and
compares it with a database of 54 known images (official downloads and the pre-releases given to
beta testers and patrons). A file in the database is shown with its real version, whatever its name.
Details in [docs/technical.md](docs/technical.md#fingerprints).

| Mark | Meaning |
|---|---|
| green tick | verified: a confirmed copy (official download, or an image supplied for this project) |
| amber tick | known, not confirmed yet |
| red cross | not verified: not in the database, or the contents differ from the version its name says (asks before booting) |
| grey dots | not computed yet |

### Options (O)
<img src="docs/images/options.png" width="480" alt="Options screen">

| Option | Values |
|---|---|
| Language | English, Español, Português, Italiano, Français |
| Verify firmwares (SHA-256 fingerprint) | on / off |
| Apply the video mode to the emulators | on / off ([emulator settings](#emulator-settings)) |
| Turn on the DB9 joystick in ESPectrum | on / off ([joysticks](#joysticks-espjoy)) |
| Write the log file (`/loader.log`) | on / off |
| Offer test versions from GitHub | on / off (prereleases among the versions from GitHub) |
| Auto boot | off, 1, 2, 3, 5, 10, 15 or 30 seconds |
| Screen saver | off, 1, 2, 5, 10, 15, 30 or 60 minutes without a key in the menu: the logo moves over a black screen; any key brings the menu back and does nothing else |
| Seconds on each mode (video search) | 2 to 10 |
| Picture position, horizontal and vertical (CRT) | -16 to 16; the picture moves while it is changed. Only in the CRT modes |
| Bluetooth controllers | opens [their screen](#bluetooth-b) |

Leaving the screen saves the options to [`loader.ini`](#loaderini) and applies them at once.

## Keyboards and controllers
- **PS/2 keyboard** on the first PS/2 port (the USB-A socket on ESPectrum boards). Its mark shows at
  the foot of the menu when it answers at start-up or when one of its keys arrives.
- **ZX Spectrum membrane** on ESPectrum and ESPectrum+ boards, together with a PS/2 keyboard. The
  screens name its keys (BREAK, EDIT, EXT):

  | Membrane | Does |
  |---|---|
  | CAPS SHIFT + 5 6 7 8 | arrows (repeated while held) |
  | ENTER, SPACE | Enter, space |
  | CAPS SHIFT + SPACE (BREAK) | back, cancel (ESC) |
  | CAPS SHIFT + 0 (DELETE) | delete a character; in the menu, delete the saved settings |
  | CAPS SHIFT + 1 (EDIT) | help (F1) |
  | CAPS SHIFT + SYMBOL SHIFT (EXTEND MODE) | show or hide a password (TAB) |
  | letters and digits, CAPS SHIFT for capitals | the same |
  | SYMBOL SHIFT + key | the red symbol of the 48K (`! @ # $ % & ' ( ) _ < > ; " = + - ^ : ? / * , .`) |

- **DB9 joysticks** through a DB9 to PS/2 adapter, and **Bluetooth pads and keyboards** on boards
  with PSRAM (below).

A joystick or pad does what these keys do; while it is the last thing used, the texts name its
buttons (A, B, START, MODE instead of ENTER, ESC, O, W), and the help (F1) adds a column with them.

| DB9 joystick | Bluetooth pad | Does |
|---|---|---|
| directions | D-pad or left stick | arrows |
| A (fire), X | A (the lower button), X | Enter: boot, choose, yes |
| B, C, Y | B (the right one), Y | ESC: back, cancel, no |
| START | START | options (O) |
| MODE | SELECT | WiFi transfer (W) |
| Z | CAPTURE | screenshot (Print Screen) |

### Joysticks (ESPjoy)
DB9 joysticks (Atari, Mega Drive with 3 or 6 buttons) work in the menu and in the WiFi mode through
a DB9 to PS/2 adapter such as the ESPjoy, which ESPectrum supports too: two joysticks, each one with
its own codes. It is found by its first button pressed (it does not answer as a keyboard does); then
a joystick shows after the board name at the foot of the menu, one for each joystick.

| Board | Where the adapter goes |
|---|---|
| Lilygo TTGO VGA32 and the other boards with two PS/2 ports | second PS/2 port (the mouse one, GPIO 26/27), the keyboard stays on the first; or the first port alone |
| ESPectrum, ESPectrum+ | the PS/2 port (USB-A socket, GPIO 32/33): the membrane is the keyboard |

With *Turn on the DB9 joystick in ESPectrum* (`joystick_sync=1`), booting ESPectrum after the loader
found the adapter sets its *second PS/2 device* to *keyboard / DB9 adapter* if it was *none*, as
choosing it in its own menu would. `ps2_port2=off` keeps the loader away from the second port.

### Bluetooth (B)
On boards with PSRAM, two Bluetooth pads (classic Bluetooth and BLE: Xbox, DualShock, DualSense,
Switch, 8BitDo and the others [Bluepad32](https://github.com/ricardoquesada/bluepad32) supports) and
a Bluetooth keyboard work in the menu. **B**, or the last row of the options, opens their screen:

<img src="docs/images/bluetooth.png" width="480" alt="Bluetooth screen">

| Row | ENTER |
|---|---|
| Bluetooth | on or off (`bluetooth`); the menu restarts to apply it |
| Share the pairings with ESPectrum | on or off (`bluetooth_share`), see below |
| Pair a new controller | for 60 seconds any pad or keyboard in pairing mode is accepted and remembered |
| each device paired (up to 4): its icon, name, *connected (1)* or *(2)* (the pad number; a keyboard has none) and its battery when the device tells it, or *not connected* | forget it (asks first): it is disconnected and its keys deleted |

- A device that was paired connects by itself when it is turned on; any other one is ignored outside
  the pairing, which goes on in the menu after leaving the screen, until a device is paired or the
  60 seconds end. A pad shows its number on its lights and buzzes briefly when it connects.
- At the foot of the menu, left of the version, the Bluetooth mark: grey when it is on, cyan with the
  number of devices connected, amber while pairing.
- Before an emulator is flashed or started the devices are disconnected and the radio stops, so they
  are free for the emulator.
- **Shared with ESPectrum 1.5**, which uses the same Bluetooth software: when ESPectrum is booted it
  gets the pairings of the loader, and its free *Joystick 1*, *Joystick 2* and *Keyboard* slots take
  those devices; when the loader starts after ESPectrum ran, it takes the ones paired there. A device
  forgotten on one side is forgotten on the other at the next change. Bluetooth itself is not turned
  on in ESPectrum: that stays its own setting. Details in
  [docs/technical.md](docs/technical.md#bluetooth-pairings).
- Boards without PSRAM (some ESPectrum boards) run the same binary: Bluetooth is never started there
  and its memory is given back; the screen says so. Should a start with Bluetooth end in a crash, the
  next one leaves it off and says so on this screen.

## Boards
Found at start-up, in this order:

| Board | How it is recognised |
|---|---|
| ESPectrum+ | its keyboard chip (MCP23017) answers on the I2C bus |
| RobGo-RG+ | the card answers on the Olimex pins and the board sends a clock on GPIO 2 |
| Olimex ESP32-SBC-FabGL | the card answers on its pins (MISO on GPIO 35) |
| ESPectrum (Antonio Villena), with or without PSRAM | a ZX Spectrum membrane keyboard is connected to the board |
| Lilygo TTGO VGA32 | the card answers on its pins (MISO on GPIO 2); also with no card on older ESP32 chips |

The name is shown in the bottom left corner of the menu and on the web page; the values read are in
the log (`board ...` line). The RobGo-RG (without +) is not told apart from the other boards.

## WiFi transfer
W restarts the loader in its WiFi mode, which shows how to reach the board and what it receives.
Firmware files are managed from a web page in any browser of the same network, at
`http://retroespmachine.local` or at the address on the screen. The name is announced with mDNS and
can be changed with `hostname` in `loader.ini`; Windows 10 and later, macOS, iOS and Linux with Avahi
resolve it, while some Android versions and networks that block multicast do not: then use the
address. ESC, F12 or Ctrl+Alt+Delete go back to the menu.

<img src="docs/images/wifi.png" width="480" alt="WiFi transfer screen">

The page has one tab per emulator and works on the folders of the card:
- **Upload** `.bin` and `.zip` files (choose them or drop them on the page), optionally into a
  subfolder. Each file is checked (an app image, or a zip with a `.bin` the loader can read) before it
  replaces the old one, which is asked first. The date of the original file is kept, so the loader
  notices a replaced image. Partial files of an interrupted transfer are deleted the next time the
  WiFi mode starts.
- **Download**, **rename** (also into another folder, up to three levels) and **delete**. Empty
  folders are removed.
- **Zip files** open as a subtree with the files inside. Each one can be downloaded (decompressed as
  it is sent), renamed or deleted: the zip is copied with that change, the other entries untouched; a
  zip left empty is deleted.

<img src="docs/images/web.png" width="640" alt="Web page">

<img src="docs/images/web-zip.png" width="640" alt="Entries of a zip">

### Updates of the loader
The *Loader update* part of the page shows the version running and takes the file of a release,
`loader-<version>.bin` (the page reads its version and asks first). The board installs it through the
emulator slot: it restarts twice and comes back to the WiFi mode, about a minute in all; the page
waits for it. The emulator that was loaded is flashed again the next time it is booted, and a power
cut in the middle is recovered at the next start. Copying the file to the card as
`/.loader/update.bin` installs it the same way. See [Loader updates](docs/technical.md#loader-updates).

### Versions from GitHub
The WiFi mode looks for new versions in the releases on GitHub, over HTTPS: the loader in
`update_repo`, and the emulator images in `repo_espectrum` (EremusOne/ESPectrum), `repo_cpcesp`
(EremusOne/CPCESP_alpha) and `repo_mspx` (none yet). It lists them by emulator, with their version,
date, size, repository and state: *new*, *on the card*, *installed* or *older* than the one running.
Getting one downloads it while checking the SHA-256 that GitHub gives; emulator images are saved to
their folder with their official name, and a new loader is installed as above.

- **On the screen**: U opens the list; Enter gets the selected version, R searches again. While it
  searches, each step shows what it is doing, and a download shows its size and speed.
- **On the web page**: *Look for versions*, a button for each version, and *Get all the new ones* for
  the emulator images.
- `update_check=start` searches when the WiFi mode joins the network. `update_channel=prerelease` (or
  *Offer test versions from GitHub* in the options) also offers prereleases; so does a board that runs
  one already.

Only files named after the emulator are offered (not `firmware.upg` or `firmware.bin`, the update
files of the emulators themselves). It needs a network with Internet access (not the own network of
the board); downloads run at about 100 KB/s. Versions on Patreon are not looked for: download them
and upload them with the page.

<img src="docs/images/versions.png" width="480" alt="Versions on GitHub, on the screen">

<img src="docs/images/web-versions.png" width="640" alt="Versions on GitHub, on the web page">

### Network
The first time, and with N, the screen lists the networks around; Enter on one asks for its password,
typed with the keyboard (Tab shows or hides it, F2 changes the keyboard layout). *Other network* is
for hidden networks: its name is typed too. *Own network* starts an access point
`retroespmachine-XXXX` (WPA2) for places without WiFi; its password is generated, saved as
`ap_password` and shown on the screen, and the page is at `http://192.168.4.1`. The choice is saved
in `loader.ini` (`wifi_ssid`, `wifi_password`, `wifi_mode`), where it can also be written by hand;
names with characters other than plain ASCII can only be written there.

<img src="docs/images/networks.png" width="480" alt="List of networks">

**Safety.** The page has no password: anyone on the same network can change the files of the card,
so use it on your own network or the own network of the board. The WiFi password is stored in plain
text in `loader.ini`. The WiFi mode does not use the NVS partition, so the settings of the loaded
emulator are not touched.

## Video modes
The loader uses the video modes of CPCESP 1.0: the same numbers, the same keys to hold at power on
and the same timing.

| # | Keys | Mode | Horizontal | Vertical |
|---|---|---|---|---|
| 0 | 1+Q | VGA 384x288 60Hz | 35.4 kHz | 59.1 Hz |
| 1 | 2+Q | VGA 400x300 60Hz | 37.9 kHz | 60.3 Hz |
| 2 | 3+Q | VGA 720x288 60Hz | 35.8 kHz | 60.0 Hz |
| 3 | 1+W | VGA 384x288 50Hz | 31.3 kHz | 50.1 Hz |
| 4 | 2+W | VGA 400x300 50Hz | 31.3 kHz | 50.1 Hz |
| 5 | 3+W | VGA 720x288 50Hz | 31.3 kHz | 50.1 Hz |
| 6 | 1+E | CRT 384x288 50Hz | 15.6 kHz | 50.1 Hz |
| 7 | 2+E | CRT 384x288 50Hz (same as 6) | 15.6 kHz | 50.1 Hz |
| 8 | 3+E | CRT 768x288 50Hz | 15.6 kHz | 50.1 Hz |
| 9 | 4+W | VGA 720x576 50Hz | 31.3 kHz | 50.1 Hz |

The menu is drawn in a 320x240 area in the middle of the screen; in the CRT modes it can be moved
with *Picture position* in the options.

<img src="docs/images/video-modes.png" width="480" alt="List of video modes">

How the mode is chosen:
- **Keys held at power on** select the mode at once.
- **V** opens the list of modes. The chosen one restarts the loader and is kept if Enter is pressed
  within 10 seconds; otherwise the previous mode returns.
- **Mode search**: with `video=auto` (the default, so also on the first start) or holding V alone at
  power on, the modes are shown one after another, `scan_seconds` each, starting with the most
  compatible ones. Enter keeps the mode on screen.

## Emulator settings
Each version keeps its own settings: before another one is flashed, the settings of the running
emulator are saved to the card, and they are restored when it is booted again. The first time a
version is booted, the loader offers the settings of the last version used of the same emulator
(same first two version numbers); Delete in the menu removes them.

Before booting, the loader can also write into the settings of the emulator the video mode of the
menu (*Apply the video mode to the emulators*), the DB9 joystick in ESPectrum (*Turn on the DB9
joystick in ESPectrum*) and the Bluetooth pairings in ESPectrum 1.5 (*Share the pairings with
ESPectrum*). Which keys, values and versions: [docs/emulator-settings.md](docs/emulator-settings.md).

## loader.ini
Created on the first start; it can be edited on a PC (comments are kept), and the loader writes
the values changed from the menu. [`tools/loader.ini.example`](tools/loader.ini.example) describes
every option.

| Option | Values | Default |
|---|---|---|
| `autoboot` | seconds before booting the loaded or default version, 0 to wait for a key | 3 |
| `default` | `espectrum`, `espectrum/1.4.11`, `cpcesp/CPCESP 0.84.1 alpha`... (empty: the loaded one) | empty |
| `video` | `auto`, `vga384_60`, `vga400_60`, `vga720_60`, `vga384_50`, `vga400_50`, `vga720_50`, `crt384`, `crt384_2e`, `crt768`, `vga720x576_50`, or the number | `auto` |
| `scan_seconds` | time on each mode during the mode search, 2 to 10 | 3 |
| `center_x`, `center_y` | position of the menu in the CRT modes, -16 to 16 | 0 |
| `video_sync` | 1 writes the video mode into the emulator settings | 1 |
| `joystick_sync` | 1 turns the joystick adapter on in ESPectrum when the loader found one | 1 |
| `bluetooth` | 1 starts Bluetooth in the menu, on boards with PSRAM | 1 |
| `bluetooth_share` | 1 shares the Bluetooth pairings with ESPectrum 1.5 | 1 |
| `ps2_port2` | `auto` listens on the second PS/2 port where it is free, `off` leaves it alone | `auto` |
| `screensaver` | minutes without a key before the screen saver, 0 never | 5 |
| `language` | `en`, `es`, `pt`, `it`, `fr` | `en` |
| `filter` | `all`, `stable`, `rc`, `prerelease`, `beta`, `alpha` | `all` |
| `verify` | 1 checks the SHA-256 fingerprint of each image | 0 |
| `sd_khz` | SD card clock in kHz, 400 to 40000; 19000 is the value ESPectrum uses | 19000 |
| `log` | 1 writes `/loader.log` (the WiFi mode too) | 0 |
| `wifi_ssid`, `wifi_password` | network to join; the value is everything after `=`, `;` and `#` included | empty |
| `wifi_mode` | `station` (join `wifi_ssid`) or `ap` (own network) | `station` |
| `ap_password` | password of the own network, 8 to 63 characters; generated if empty | empty |
| `hostname` | name on the network, announced with mDNS: `http://<hostname>.local` | `retroespmachine` |
| `keyboard` | layout for typing: `us`, `uk`, `es`, `it`, `fr`, `de`, `be`, `no` (empty: from the language) | empty |
| `update_repo` | GitHub repository (`owner/repo`) of the releases of the loader | `bmo00/loader-retroespmachine` |
| `repo_espectrum`, `repo_cpcesp`, `repo_mspx` | GitHub repositories of the emulators (empty: none) | `EremusOne/ESPectrum`, `EremusOne/CPCESP_alpha`, empty |
| `update_channel` | `stable`, or `prerelease` to be offered prereleases too | `stable` |
| `update_check` | `off`, `manual` (U key, web page) or `start` (also when the WiFi mode starts) | `manual` |

## Limitations
- An emulator app can take at most 1920 KB (see [What can run](#what-can-run)).
- The emulators cannot update themselves from their own menus: there is no second app slot for them
  (the loader takes that room). To update one, add the new image to the card, send it over WiFi or
  get it from GitHub.
- Updating the loader over WiFi uses the emulator slot: the emulator loaded is flashed again the next
  time it is booted.
- WiFi transfer uses 2.4 GHz networks (the ESP32 has no 5 GHz radio).
- ESPectrum 1.0 and earlier cannot run with this partition layout.
- Bluetooth needs a board with PSRAM and only works in the menu, not in the WiFi mode. The loader
  keeps 4 devices: when it takes the pairings of ESPectrum, older ones beyond 4 are left out (and so
  forgotten by ESPectrum at its next boot). Other emulators get no pairings.
- The second PS/2 port (GPIO 26/27) is only used on boards where those pins are free: not on ESPectrum
  (membrane) or ESPectrum+ (MCP23017), where keyboard or ESPjoy go on the first port.

## Licenses
This project is licensed under the GNU General Public License version 3 ([`LICENSE`](LICENSE)).

Software built into the firmware:

| Component | Use | License |
|---|---|---|
| [ESP-IDF](https://github.com/espressif/esp-idf) 4.4.8 | framework; `bootloader_components/main` is based on its bootloader | Apache 2.0 |
| [FabGL](https://github.com/fdivitto/FabGL) (commit 484eeac) | VGA output, fonts, PS/2 keyboard; patched by `patches/fabgl-*.patch` | GPL v3 |
| [Arduino-ESP32](https://github.com/espressif/arduino-esp32) 2.0.17 | needed by FabGL | LGPL 2.1 |
| [Bluepad32](https://github.com/ricardoquesada/bluepad32) 4.2.0 | Bluetooth pads and keyboards; patched by `patches/bluepad32-*.patch` | Apache 2.0 |
| [BTstack](https://github.com/bluekitchen/btstack) 1.6.2 (the one Bluepad32 4.2.0 brings) | Bluetooth host; patched by `patches/btstack-*.patch` | BlueKitchen license: free for personal, non-commercial use |
| mbedTLS, lwIP, FatFs, wpa_supplicant, mDNS, esp_http_server (in ESP-IDF) | TLS support, network stack, card file system, WiFi, `.local` name, web server | Apache 2.0, BSD 3-clause, FatFs (BSD style), BSD, Apache 2.0, Apache 2.0 |
| tinfl / miniz (in the ESP32 ROM; for the PC tests, the copy in ESP-IDF's esptool) | inflate of zip entries | MIT |

BTstack may only be redistributed for personal benefit and not for any commercial purpose (its
[license](https://github.com/bluekitchen/btstack/blob/master/LICENSE)); that applies to the binaries
of this project too, on top of the GPL. ESPectrum ships it the same way.

Code written after other projects:

| Source | What | License |
|---|---|---|
| [ESPectrum](https://github.com/EremusOne/ZX-ESPectrum-IDF) | board detection, reading the ZX Spectrum membrane (shift register and MCP23017), the hard reset used to start the emulators, SD card clock setting | GPL v3 |
| CPCESP, ESPectrum and MSPX images | video mode tables, NVS namespaces and keys (read from the official images, `tools/video_modes.py`) | facts about the images; the images are not included |

The tools used to build, test and make the screenshots, with their licenses, are in
[docs/building.md](docs/building.md#tools).

Artwork: the logos of RetroESPMachine and CPCESP and the flags are downloaded from
[retroespmachine.com](https://www.retroespmachine.com), and the ESPectrum logo from
[zxespectrum.speccy.org](https://zxespectrum.speccy.org), by `tools/make_assets.js` when building;
the MSPX logo is drawn by the script after the original. They belong to their authors and appear in
this repository only in the screenshots of `docs/images`. The firmware fingerprint database
(`tools/firmware_db.csv`) holds SHA-256 digests of the emulator images, not the images.

## Thanks
To Eremus, author of ESPectrum, CPCESP and MSPX: this loader only exists because of his work. And to
everyone who helped build them, the patrons, donors, beta testers and the RetroESPMachine community.
The C key shows a small demo dedicated to them (`main/demo.cpp`).

Emulator images are not included.
