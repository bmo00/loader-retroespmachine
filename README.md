# loader-retroespmachine

Boot menu for ESP32 boards with VGA and an SD card slot (Lilygo TTGO VGA32, ESPectrum, ESPectrum+,
Olimex ESP32-SBC-FabGL, RobGo-RG+; see [Boards](#boards)) that runs the emulators of
[www.retroespmachine.com](https://www.retroespmachine.com): ESPectrum (ZX Spectrum), CPCESP (Amstrad
CPC) and MSPX (MSX).

The emulator images are kept on the SD card. Choosing one flashes it into the emulator slot of
the board, restores the settings it had the last time it ran and starts it. Pressing the reset button
or powering the board on returns to the menu. New images can also be sent over WiFi from a browser,
without taking the card out.

<img src="docs/images/menu.png" width="480" alt="Main menu">

## Contents
- [Installation](#installation)
- [SD card](#sd-card)
- [Menu](#menu)
  - [Boards](#boards)
  - [Joysticks (ESPjoy)](#joysticks-espjoy)
  - [Bluetooth controllers (B)](#bluetooth-controllers-b)
- [WiFi transfer](#wifi-transfer)
  - [Updates over WiFi](#updates-over-wifi)
  - [Versions from GitHub](#versions-from-github)
- [Video modes](#video-modes)
- [Emulator settings](#emulator-settings)
- [loader.ini](#loaderini)
- [Saved settings](#saved-settings)
- [Fingerprints](#fingerprints)
- [Flash layout](#flash-layout)
- [Building](#building)
- [Tools](#tools)
- [Limitations](#limitations)
- [Licenses](#licenses)
- [Thanks](#thanks)

## Installation
The files are in the [releases](../../releases); `<version>` is the number of the release. Back up
the board first:

    esptool.py --chip esp32 read_flash 0 0x400000 backup.bin

Installation (erases the whole flash):

    esptool.py --chip esp32 erase_flash
    esptool.py --chip esp32 --baud 460800 write_flash 0x0 loader-full-<version>.bin

**Coming from 1.3.1 or older**: the partition table changed in 1.4.0 (the menu and the WiFi transfer
are one app now), so those boards need this full installation once, over USB. The card stays as it
is: emulator images, saved settings and `loader.ini` are kept (the emulator loaded is flashed again
when it is booted). The old loaders do not offer the new versions.

Updates from 1.4.0 on, keeping the settings: from the web page of the WiFi transfer or from GitHub,
without a USB cable (see [Updates over WiFi](#updates-over-wifi)), or over USB:

    esptool.py --chip esp32 --baud 460800 write_flash 0x220000 loader-<version>.bin

| File | Address | Use |
|---|---|---|
| `loader-full-<version>.bin` | `0x0` | installation, after `erase_flash` |
| `loader-<version>.bin` | `0x220000` | updates (over WiFi, or USB) |
| `bootloader.bin` | `0x1000` | only when a release changes the bootloader |
| `loader.ini.example` | | every option of `loader.ini` |
| `sd.zip` | | folders for the SD card |

Then unzip `sd.zip` in the root of the card (FAT32) and copy the emulator images into their folders.
The loader version is shown in the bottom right corner of the menu.

## SD card
The loader needs an SD card (a microSD card works through an adapter on boards with a full-size
slot): the emulator images and their saved settings are kept there. Without it
the loader waits with this message and starts as soon as a card is inserted.

<img src="docs/images/sd.png" width="480" alt="Insert the SD card">

What you put on the card (unzip `sd.zip` of the release in its root to get the folders):

    /
    |-- loader.ini                      settings; optional, created on the first start
    `-- .loader/
        `-- firmwares/                  the emulator images, as .bin or .zip files
            |-- espectrum/              ESPectrum images, e.g. ESPectrum.1.4.11.bin
            |-- cpcesp/                 CPCESP images, e.g. CPCESP-1.0.bin, CPCESP.0.85.zip
            `-- mspx/                   MSPX images, e.g. MSPX.0.27.683.alpha.bin

What the loader writes there by itself (do not edit; it can be deleted to start again):

    .loader/
    |-- settings/<emulator>/<version>/  settings saved for each version (nvs.bin), and the image if
    |                                   the emulator updated itself (app.bin)
    |-- settings/<emulator>/            last (version saved last), selected (version booted last),
    |                                   arch (CPCESP model)
    |-- cache/                          fingerprints, compatibility and what each image needs;
    |                                   rebuilt when missing
    `-- loader.bin                      last loader received over WiFi, kept to repair the loader
    loader.log                          messages, with log=1 (loader.old.log, the previous ones)

The firmware folders may contain subfolders (for example `Releases/` and `Prereleases/`), up to three
levels. Files other than `.bin` and `.zip` (such as `.upg`) are ignored. Any other folder inside
`/.loader/firmwares` gets its own entry in the menu.

### Zip files
Images may also be kept compressed in `.zip` files, alone or several in one file. Each `.bin` inside
a zip is a version of the emulator of the folder, named after that `.bin` (its folder inside the zip
does not matter). The image is decompressed while it is flashed, with the inflate code of the ESP32
ROM and about 44 KB of memory; nothing is written to the card. Entries stored or compressed with
deflate are supported; encrypted entries and ZIP64 files are listed as not compatible. Fingerprints
and compatibility are those of the `.bin` inside, and the saved settings follow its name, so moving
an image into a zip keeps them.

### File names
`<emulator><separator><version>.bin`, case insensitive, with `-`, `_`, `.` or a space as separator.
The official names work as they are:

    ESPectrum.1.5.rc2.1.bin    CPCESP 0.84.1 alpha.bin    CPCESP-1.0.bin    MSPX.0.27.683.alpha.bin

### Release kinds
The kind of release comes from the version text:

| Text in the version | Kind |
|---|---|
| `alpha` | alpha |
| `beta` | beta |
| `pr`, `pre` | prerelease |
| `rc` | release candidate |
| none of them | stable |

Versions are sorted by their numbers, newest first. Within the same number the order is stable,
release candidate, prerelease, beta, alpha; a `hotfix` goes before the plain build. The newest
stable version that can run is preselected, unless another one was booted last.

### Compatibility
The loader reads each image and marks, next to its version, what keeps it from running on the board:

| Mark | When | Boots |
|---|---|---|
| old partitions (red) | the image has a SPIFFS partition and another partition table (ESPectrum 1.0 and earlier), which this layout does not have | no |
| needs PSRAM (red) | the image stops at start-up without PSRAM (it contains the ESP-IDF message `Failed to init external RAM!`) and the board has none | no |
| no ZX keyboard (amber) | the board is an ESPectrum+ and the image does not read its membrane keyboard (no `MCP23017` in it): only a PS/2 keyboard works | yes |
| not compatible (red) | a zip entry that is encrypted or not stored nor deflated, or a ZIP64 file | no |

### Size limit
An emulator runs from the emulator slot, `esp0`: **1920 KB (1 966 080 bytes)**, the same size and
place as in the official images (see [Flash layout](#flash-layout)). What counts is the app inside
the file, not the file: the official downloads are whole flash images (bootloader, partition table
and app at 0x40000), so the file is bigger than what is flashed.

| Image | File | App |
|---|---|---|
| ESPectrum 1.5.pr4 | 2042 KB | 1786 KB |
| ESPectrum 1.5.rc6 | 1834 KB | 1578 KB |
| CPCESP 0.90.pr5 | 965 KB | 709 KB |

A bigger app is not flashed: booting it says *Firmware too big for the slot*, with its size and the
room (`2010 KB > 1920 KB`), and nothing is touched. `tools/check_firmware.py` reports it too. The
emulators cannot get more room: the rest of the flash holds the loader.

The partition table is read when the version is first shown; the texts are searched while the menu
waits for keys, together with the fingerprint (see [Fingerprints](#fingerprints)), and both are
cached in `/.loader/cache`. `tools/check_firmware.py` reports which images fit (see [Tools](#tools)).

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
| F | Filter: all, stable, release candidate, prerelease, beta, alpha (the cards count the versions it lets through; an emulator with none says so) |
| V | Video modes |
| O | Options |
| C | Thanks screen |
| Print Screen | Screenshot: `/.loader/screenshots/screen-0001.bmp`, `-0002`... (any screen, also in the WiFi mode; the top left corner flashes when it is saved) |
| W | WiFi transfer |
| B | Bluetooth controllers |
| F1 | Help |
| Ctrl+Alt+Delete, F12 | Restart the loader |

When an emulator is already loaded, or `default=` is set in `loader.ini`, it starts after
`autoboot` seconds unless a key is pressed; the countdown shows in place of "Select an emulator".

Under the version box, the main keys and what they do, with the filter in use (amber when it hides
versions); the arrows of the box light up when the version changes. Below a Spectrum stripe, the
foot: keyboard and joysticks found, board, the Bluetooth mark and the loader version, video mode and
site.

#### Version box
The first line is the version selected; the second one says, separated by dashes:

| Part | Meaning |
|---|---|
| `11/31` | position among the versions shown, and how many; `4/9 (31)` when the filter hides some |
| `stable`, `release candidate`, `prerelease`, `beta`, `alpha` | kind of version, from its name |
| `needs PSRAM` (red) | the image needs PSRAM and the board has none: it is not flashed |
| `old partitions` (red) | an old image with a SPIFFS partition (ESPectrum 1.0 and earlier): it is not flashed |
| `no ZX keyboard` (amber) | on an ESPectrum+, the image does not read its keyboard: it boots, with a PS/2 keyboard only |
| `loaded` (green) | the version now in the flash: it boots at once, without flashing |
| mark | with *Verify firmwares*, the fingerprint of the image (see [Fingerprints](#fingerprints)) |

On the right of the box, a thin bar shows where the version is among the ones shown.

| Mark | Meaning |
|---|---|
| green tick | verified: a confirmed copy (official download, or an image supplied for this project) |
| amber tick | known, not confirmed yet |
| red cross | not verified: not in the database, or the contents differ from the version its name says (asks before booting) |
| grey dots | not computed yet: the loader works on it while the menu waits |

### Options (O)
<img src="docs/images/options.png" width="480" alt="Options screen">

| Option | Values |
|---|---|
| Language | English, Español, Português, Italiano, Français |
| Verify firmwares (SHA-256 fingerprint) | on / off |
| Apply the video mode to the emulators | on / off |
| Turn on the DB9 joystick in ESPectrum | on / off (`joystick_sync`, see [Joysticks](#joysticks-espjoy)) |
| Write the log file (`/loader.log`) | on / off |
| Offer test versions from GitHub | on / off (`update_channel`: prereleases among the [versions from GitHub](#versions-from-github)) |
| Auto boot | off, 1, 2, 3, 5, 10, 15 or 30 seconds (`autoboot`) |
| Screen saver | off, 1, 2, 5, 10, 15, 30 or 60 minutes without a key in the menu (`screensaver`): the logo moves over a black screen; any key brings the menu back and does nothing else |
| Seconds on each mode (video search) | 2 to 10 (`scan_seconds`) |
| Picture position, horizontal and vertical (CRT) | -16 to 16 (`center_x`, `center_y`); the picture moves while it is changed. Only in the CRT modes |
| Bluetooth controllers | opens [their screen](#bluetooth-controllers-b) |

Leaving the screen saves the options to `loader.ini` and applies them at once. The board the loader
runs on is shown in the bottom left corner of the menu (see [Boards](#boards)).

### Boards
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

#### ZX Spectrum keyboard
On the ESPectrum and ESPectrum+ boards the membrane keyboard works in the loader and in the network
app, together with a PS/2 keyboard, and the screens name its keys (BREAK, EDIT, EXT):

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

#### Joysticks (ESPjoy)
DB9 joysticks (Atari, Mega Drive with 3 or 6 buttons) work in the menu and in the WiFi mode through
a DB9 to PS/2 adapter such as the ESPjoy, which ESPectrum supports too: two joysticks, each one with
its own codes. It is found by its first button pressed (it does not answer as a keyboard does); the
log says `joystick 1 found (ESPjoy)` and a joystick shows after the board name at the foot of the
menu, one for each joystick; a PS/2 keyboard has its mark too, before them (found when it answers at
start-up or when one of its keys arrives). While the joystick is the last thing used, the texts name its buttons
(A, B, START, MODE instead of ENTER, ESC, O, W); a key of the keyboard brings the keys back. The
help (F1) adds a column with the buttons of the joystick.

| Board | Where the adapter goes |
|---|---|
| Lilygo TTGO VGA32 and the other boards with two PS/2 ports | second PS/2 port (the mouse one, GPIO 26/27), the keyboard stays on the first; or the first port alone |
| ESPectrum, ESPectrum+ | the PS/2 port (USB-A socket, GPIO 32/33): the membrane is the keyboard |

| Joystick | Does |
|---|---|
| directions | arrows |
| A (fire), X | Enter: boot, choose, yes |
| B, C, Y | ESC: back, cancel, no |
| START | options (O) |
| MODE | WiFi transfer (W) |
| Z | screenshot (Print Screen) |

With *Turn on the DB9 joystick in ESPectrum* (`joystick_sync=1`), booting ESPectrum after the loader
found the adapter where ESPectrum needs it (second port on the TTGO VGA32, the PS/2 port on ESPectrum
boards, where a PS/2 keyboard counts too) sets its *second PS/2 device* (`PS2Dev2`) to *keyboard / DB9
adapter* if it was *none*. Any other value, a mouse for example, is left as it is. ESPectrum then
reads the joystick as it would after choosing it in its own menu. `ps2_port2=off` keeps the loader
away from the second port.


#### Bluetooth controllers (B)
On boards with PSRAM, Bluetooth pads work in the menu (classic Bluetooth and BLE: Xbox, DualShock,
DualSense, Switch, 8BitDo and the others [Bluepad32](https://github.com/ricardoquesada/bluepad32)
supports), two at a time, and a Bluetooth keyboard, whose keys do what those of a PS/2 one do.
**B**, or the last row of the options, opens their screen:

<img src="docs/images/bluetooth.png" width="480" alt="Bluetooth controllers screen">

<img src="docs/images/bluetooth.png" width="480" alt="Bluetooth controllers screen">

| Row | ENTER |
|---|---|
| Bluetooth | on or off (`bluetooth` in `loader.ini`); the menu restarts to apply it |
| Share the pairings with ESPectrum | on or off (`bluetooth_share`), see below |
| Pair a new controller | for 60 seconds any pad in pairing mode is accepted and remembered |
| each pad or keyboard paired (up to 4 in all): its icon, name and *connected (1)* or *(2)* (the pad number; a keyboard has none) with its battery when the device tells it, or *not connected* | forget it (asks first): it is disconnected and its keys deleted |

A device that was paired connects by itself when it is turned on; any other one is ignored outside
the pairing, which goes on in the menu after leaving the screen until a device is paired or the 60
seconds end. A pad shows its number on its lights and buzzes briefly when it connects.

At the foot of the menu, left of the version, the Bluetooth mark: grey when it is on, cyan with the
number of devices connected, amber while pairing. Its buttons do what those of a DB9 joystick do: D-pad or left stick the arrows, A (the
lower button) and X ENTER, B (the right one) and Y ESC, START the options, SELECT the WiFi transfer, CAPTURE a
screenshot. Before an emulator is flashed or started the pads are disconnected and the radio stops,
so they are free for the emulator.

**Shared with ESPectrum 1.5**, which uses the same Bluetooth software (Bluepad32 4.2.0, BTstack
1.6.2): the board has one Bluetooth address, so the key of a pad serves both. When ESPectrum is
booted it gets the pairings of the loader (a pad or keyboard forgotten in the loader is forgotten
there too) and its free *Joystick 1*, *Joystick 2* and *Keyboard* slots take those
devices, newest first; slots of devices no longer paired are freed. When the loader starts after
ESPectrum ran, it takes the pairings ESPectrum has then (the 4 newest devices), so one paired in
ESPectrum works in the menu too, listed by its address until it connects. Bluetooth itself is
not turned on in ESPectrum: that stays its own setting.

Boards without PSRAM (some ESPectrum boards) run the same binary: Bluetooth is never started there
and its memory is given back, and the screen says so. Should a start with Bluetooth end in a crash,
the next one leaves it off and says so on this screen. The pairings are kept in the flash
(`ldrnvs`), apart from the settings of the emulators.

## WiFi transfer
W restarts the loader in its WiFi mode (the same app, started again so that WiFi has all the memory),
which shows how to reach the board and what it receives. Firmware files
are managed from a web page in any browser of the same network, at `http://retroespmachine.local`
or at the address on the screen. The name is announced with mDNS (multicast DNS, the `.local` names
of Bonjour and Avahi) and can be changed with `hostname` in `loader.ini`; Windows 10 and later, macOS,
iOS and Linux with Avahi resolve it, while some Android versions and networks that block multicast
do not: then use the address.
ESC, F12 or Ctrl+Alt+Delete go back to the menu.

<img src="docs/images/wifi.png" width="480" alt="WiFi transfer screen">

The page has one tab per emulator and works on the folders of the card:
- **Upload** `.bin` and `.zip` files (choose them or drop them on the page), optionally into a
  subfolder. Each file is written as `<name>.upload`, checked (an app image, or a zip with a `.bin`
  the loader can read) and only then renamed, replacing the old file if confirmed. The date of the
  original file is kept, so the loader notices a replaced image. Partial files of an interrupted
  transfer are deleted the next time the WiFi mode starts.
- **Download**, **rename** (also into another folder, up to three levels) and **delete**. Empty
  folders are removed.
- **Zip files** open as a subtree with the files inside. Each one can be downloaded (decompressed
  as it is sent), renamed or deleted: the zip is copied to a new file with that change, the other
  entries untouched (their compressed data is not decompressed), and replaces the old one; a zip
  left empty is deleted.

<img src="docs/images/web-zip.png" width="640" alt="Entries of a zip">

<img src="docs/images/web.png" width="640" alt="Web page">

### Updates over WiFi
The *Loader update* part of the page shows the version running and takes the file of a release,
`loader-<version>.bin` (the page reads the version from the file and asks first; older versions from
1.4.0 on are accepted too). The file is saved as `/.loader/update.bin` and checked whole (image
header, segments and the SHA-256 that ESP-IDF appends). A running app cannot write over itself, so
the new version goes through the emulator slot:

1. The board restarts into the menu, which saves the settings of the emulator loaded, writes the new
   version into `esp0` and starts it from there.
2. The new version copies itself to the loader partition, verifies it and restarts. It comes back to
   the WiFi mode (marker `/.loader/network.start`); the page waits for it, about a minute in all.

The emulator that was loaded is flashed again the next time it is booted. If the power fails during
step 2, the bootloader finds that the loader partition does not hold a complete app and starts the
copy in `esp0`, which does step 2 again. Copying `loader-<version>.bin` to the card as
`/.loader/update.bin` by hand installs it the same way at the next start. Files that are not a
loader for this partition table (the `loader-update` and `network` files of the versions before
1.4.0) are refused.

### Versions from GitHub
The WiFi mode looks for new versions in the releases of GitHub repositories, over HTTPS: the
loader in `update_repo`, and the emulator images in `repo_espectrum`
(EremusOne/ESPectrum), `repo_cpcesp` (EremusOne/CPCESP_alpha) and `repo_mspx` (none yet). It lists
them by emulator, with their version, date, size, repository and state: *new*, *on the card*,
*installed* or *older* than the one running. Getting one downloads it while checking the SHA-256
that GitHub gives (older releases have none: then only the checks of an upload are made); emulator
images are saved to their folder with their official name, and a new loader is installed as in
[Updates over WiFi](#updates-over-wifi).

- **On the screen**: U opens the list; Enter gets the selected version, R searches again. While it
  searches, each step shows what it is doing (clock, then each repository: connecting, KB received,
  how many versions are new), and a download shows its size and speed.
- **On the web page**: *Look for versions* (with the same steps while it searches), a button for
  each version, and *Get all the new ones* for the emulator images.
- With `update_check=start` the search runs when the WiFi mode joins the network, and the screen
  says how many versions are new. `update_channel=prerelease` (or *Offer test versions from GitHub* in the options of the loader) also
  offers prereleases; so does a board that runs one already (a version such as 1.2.0-beta1).

Only files named after the emulator are offered (not `firmware.upg` or `firmware.bin`, the update
files of the emulators themselves), and only what the last search found can be downloaded. It needs
a network with Internet access (not the own network of the board); downloads run at about
100 KB/s. Versions on Patreon are not looked for: download them and upload them with the page.

<img src="docs/images/versions.png" width="480" alt="Versions on GitHub, on the screen">

<img src="docs/images/web-versions.png" width="640" alt="Versions on GitHub, on the web page">

HTTPS needs about 50 KB of memory, next to the 77 KB of the 64 colour screen. To leave it, the
WiFi mode keeps its buffers small and reserves them only while they are used, draws the artwork
straight from flash, keeps the TLS buffers for the whole connection (so a long download does not
fragment the memory) and only builds the TLS features GitHub needs; the web page is stored
compressed.

**Network.** The first time, and with N, the screen lists the networks around; Enter on one asks for
its password, typed with the PS/2 keyboard (Tab shows or hides it, F2 changes the keyboard layout).
*Other network* is for hidden networks: its name is typed too. *Own network* starts an access point
`retroespmachine-XXXX` (WPA2) for places without WiFi; its password is generated, saved as
`ap_password` and shown on the screen, and the page is at `http://192.168.4.1`. The choice is saved
in `loader.ini` (`wifi_ssid`, `wifi_password`, `wifi_mode`), where it can also be written by hand;
names with characters other than plain ASCII can only be written there.

<img src="docs/images/networks.png" width="480" alt="List of networks">

**Safety.** The page has no password: anyone on the same network can change the files of the card,
so use it on your own network or the own network of the board. The WiFi password is stored in plain
text in `loader.ini`. The WiFi mode does not use the NVS partition (WiFi and radio calibration data
stay in memory), so the settings of the loaded emulator are not touched.

**How it runs.** The menu and the WiFi mode are one app (`main/` and `main/net/`). W restarts it with
a mark in RTC memory that selects the WiFi mode, so WiFi, the web server and HTTPS start with all the
memory; leaving it, or any reset, comes back to the menu. Only one of the two runs at a time.

API, used by the page (paths relative to `/.loader/firmwares`):

| Request | Use |
|---|---|
| `GET /api/info` | version, language, free space, emulators |
| `GET /api/list?emu=<emulator>` | files of an emulator, with the entries of each zip |
| `POST /api/upload?path=<path>&mtime=<seconds>[&replace=1]` | the body is the file |
| `GET /api/download?path=<path>[&entry=<name>]` | the file, or an entry of a zip decompressed |
| `POST /api/rename?path=<path>&to=<path>` | rename or move |
| `POST /api/rename?path=<zip>&entry=<name>&to=<name>` | rename an entry of a zip |
| `POST /api/delete?path=<path>[&entry=<name>]` | delete a file, or an entry of a zip |
| `GET /api/github/scan[?peek=1]` | looks for versions on GitHub (`peek`: the last result, without searching) |
| `POST /api/github/get?id=<n>` | gets version `n` of the last search: saves an emulator image, or a new loader to be installed after a restart |
| `GET /api/github/test?repo=<owner/repo>[&asset=<text>][&save=1]` | HTTPS test (development): lists the releases of the repository (`update_repo` by default), downloads the first file whose name contains `asset` (`.bin` by default) checking its SHA-256, and with `save=1` writes it to the card, reads it back and deletes it; answers with times, speed and the lowest free memory |
| `GET /api/log` | `/loader.old.log` and `/loader.log` (with `log=1`), for diagnosis |
| `POST /api/system?mtime=<seconds>` | the body is `loader-<version>.bin`; the board restarts to install it |

## Video modes
The loader uses the video modes of CPCESP 1.0: the same numbers, the same keys to hold at power on and
the same timing (read from the official image with `tools/video_modes.py`).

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

The menu is drawn in a 320x240 area in the middle of the screen (352x272 in the CRT modes, which
leaves room for `center_x` and `center_y`). The 720 and 768 pixel wide modes are drawn with half the
pixels at half the pixel clock, which gives the same signal.

<img src="docs/images/video-modes.png" width="480" alt="List of video modes">

How the mode is chosen:
- **Keys held at power on** select the mode at once.
- **V** opens the list of modes. The chosen one restarts the loader and is kept if Enter is pressed
  within 10 seconds; otherwise the previous mode returns.
- **Mode search**: with `video=auto` (the default, so also on the first start) or holding V alone at
  power on, the modes are shown one after another, `scan_seconds` each, starting with the most
  compatible ones. Enter keeps the mode on screen.

## Emulator settings
Each emulator keeps its settings in the NVS partition, in a namespace of its own. With the option
*Apply the video mode to the emulators* (`video_sync=1`), the loader writes the key `videomode`
(an unsigned 8 bit integer) before starting the emulator.

### Namespaces
| Emulator | Versions | Namespace |
|---|---|---|
| ESPectrum | 1.1 to 1.4.x | `storage` |
| ESPectrum | 1.5 | `espectrum` |
| CPCESP | 0.84.1 to 0.90.pr4 | `storage` |
| CPCESP | 0.90.pr5 and later | `cpcesp` |
| MSPX | all | `espectrum` |

### Value written for each loader mode
| Loader mode | CPCESP 1.0 | CPCESP 0.84.1 to 0.90 | ESPectrum, MSPX |
|---|---|---|---|
| 0 VGA 384x288 60Hz | 0 | 0 | 0 |
| 1 VGA 400x300 60Hz | 1 | 1 | 0 |
| 2 VGA 720x288 60Hz | 2 | 2 | 0 |
| 3 VGA 384x288 50Hz | 3 | 3 | 1 |
| 4 VGA 400x300 50Hz | 4 | 4 | 1 |
| 5 VGA 720x288 50Hz | 5 | 5 | 1 |
| 6 CRT 384x288 50Hz | 6 | 6 | 2 |
| 7 CRT 384x288 50Hz | 7 | 7 | 2 |
| 8 CRT 768x288 50Hz | 8 | 8 | 2 |
| 9 VGA 720x576 50Hz | 9 | 5 | 1 |

`videomode` in ESPectrum and MSPX: 0 standard VGA at 60 Hz, 1 VGA at the frequency of the emulated
machine (50 Hz, or 60 Hz for NTSC machines), 2 CRT at 15 kHz. Their resolution is their own setting
(`asp169` in ESPectrum: 320x240 4:3 or 360x200 16:9) and is not changed. CPCESP 0.84 uses another
table of modes, so its settings are left unchanged.

### Notes per emulator
- **CPCESP** treats settings without the key `arch` (the CPC model) as a first start: it saves its
  defaults and does not read the rest, `videomode` included. When `arch` is missing, the loader
  writes it too: the model used last by any CPCESP version (`settings/cpcesp/arch`), or `6128`. CPCESP 1.0 also keeps a
  settings version in `version` (1000099).
- **ESPectrum 1.5** starts with clean settings: the settings of 1.4 versions are not offered to it.
- **MSPX** uses the C-BIOS included in the image unless an MSX BIOS is on the card
  (`/.mspx/rom/msx1p.rom` or `msx1n.rom`).

### Keys at power on in the emulators
| Emulator | Digit | Letter |
|---|---|---|
| CPCESP | resolution: 1 384x288, 2 400x300, 3 720/768 wide (4+W: 720x576) | Q VGA 60 Hz, W VGA 50 Hz, E CRT |
| ESPectrum | 1 VGA 60 Hz, 2 VGA 50 Hz, 3 CRT | Q 4:3, W 16:9 |

ESPectrum also deletes all its settings with 0+Z.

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
| `video_sync` | 1 writes the video mode into the emulator settings | 1 |
| `joystick_sync` | 1 turns the joystick adapter on in ESPectrum when the loader found one | 1 |
| `screensaver` | minutes without a key before the screen saver, 0 never | 5 |
| `bluetooth` | 1 starts Bluetooth for pads in the menu, on boards with PSRAM | 1 |
| `bluetooth_share` | 1 shares the Bluetooth pairings with ESPectrum 1.5 | 1 |
| `ps2_port2` | `auto` listens on the second PS/2 port where it is free, `off` leaves it alone | `auto` |
| `center_x`, `center_y` | position of the menu in the CRT modes, -16 to 16 | 0 |
| `language` | `en`, `es`, `pt`, `it`, `fr` | `en` |
| `filter` | `all`, `stable`, `rc`, `prerelease`, `beta`, `alpha` | `all` |
| `verify` | 1 checks the SHA-256 fingerprint of each image | 0 |
| `sd_khz` | SD card clock in kHz, 400 to 40000; 19000 is the value ESPectrum uses | 19000 |
| `log` | 1 writes `/loader.log` (the WiFi mode too) | 0 |
| `wifi_ssid`, `wifi_password` | network to join; the value is everything after `=`, `;` and `#` included | empty |
| `wifi_mode` | `station` (join `wifi_ssid`) or `ap` (own network) | `station` |
| `ap_password` | password of the own network, 8 to 63 characters; generated if empty | empty |
| `hostname` | name on the network, announced with mDNS: `http://<hostname>.local` | `retroespmachine` |
| `update_repo` | GitHub repository (`owner/repo`) of the releases of the loader | `bmo00/loader-retroespmachine` |
| `repo_espectrum`, `repo_cpcesp`, `repo_mspx` | GitHub repositories of the emulators (empty: none) | `EremusOne/ESPectrum`, `EremusOne/CPCESP_alpha`, empty |
| `update_channel` | `stable`, or `prerelease` to be offered prereleases too | `stable` |
| `update_check` | `off`, `manual` (U key, web page) or `start` (also when the WiFi mode starts) | `manual` |
| `keyboard` | layout for typing: `us`, `uk`, `es`, `it`, `fr`, `de`, `be`, `no` (empty: from the language) | empty |

## Saved settings
- Before flashing another version, the NVS partition of the running emulator is saved to
  `/.loader/settings/<emulator>/<version>/nvs.bin`. If the emulator modified its own image (for example with
  its update function), the image is saved too and used instead of the file on the card, until that
  file changes.
- Every copy is read back and checked (size and CRC32) before it replaces the previous one, which is
  kept as `nvs.bin.prev`. A damaged copy is replaced by the previous one; if neither is valid, the
  loader asks before starting with empty settings. Copies that did not change are not written again.
- The first time a version is booted, the loader offers the settings of the last version used of the
  same emulator, when both have the same first two version numbers (1.5.rc5 and 1.5.rc6).
- Delete in the menu removes the saved settings of a version.

Flashing reads the image once, from start to end, and writes only the flash sectors that differ
from it; when the first sector of a 64 KB block changes, the whole block is erased.

## Fingerprints
The loader computes the SHA-256 of each image while the menu waits for keys (the selected version
first), caches it in `/.loader/cache/sha256.cache` and compares it with a database built into the
firmware ([`tools/firmware_db.csv`](tools/firmware_db.csv)). With *Verify firmwares* (`verify=1`) the
result is shown next to the version.

The database holds 54 confirmed images: the ESPectrum releases on GitHub, CPCESP 0.84.1 and 0.85
(repository CPCESP_alpha), CPCESP 1.0 and MSPX 0.1 alpha from the web pages, and the pre-releases
distributed to beta testers and patrons (ESPectrum 1.3.pr3 to 1.5.rc6, CPCESP 0.84 to 0.90.pr9, MSPX
0.27.683). `tools/make_db.py add` adds more as known; changing their source to `official` in the CSV
confirms them.

| Mark | Meaning |
|---|---|
| green tick | verified: a confirmed copy (official download, or an image supplied for this project) |
| amber tick | known: added with `tools/make_db.py add`, not confirmed yet |
| red cross | not verified: not in the database, or the name or the folder says a version of the database but the contents differ (the loader asks before booting it) |
| grey dots | not computed yet |

A file in the database is shown with its real version, whatever its name.

## Flash layout

    address    partition        size      contents
    0x000000  +----------------+---------+
              | (reserved)     |    4 KB |
    0x001000  +----------------+---------+
              | bootloader     |   28 KB | opens the menu on power on, reset button or loader restart
    0x008000  +----------------+---------+
              | partition table|    4 KB |
    0x009000  +----------------+---------+
              | nvs            |  212 KB | settings of the loaded emulator
    0x03E000  +----------------+---------+
              | otadata        |    8 KB | app started after other resets
    0x040000  +----------------+---------+
              | esp0           | 1920 KB | emulator slot
    0x220000  +----------------+---------+
              | loader         | 1856 KB | the menu and the WiFi mode (factory partition)
    0x3F0000  +----------------+---------+
              | ldrstate       |   16 KB | what is loaded in esp0
    0x3F4000  +----------------+---------+
              | ldrnvs         |   48 KB | settings of the loader kept in the flash: Bluetooth pairings
    0x400000  +----------------+---------+

`nvs`, `otadata` and `esp0` have the offsets of the official emulator images, so their apps run
unchanged. Emulators are started with a reset of the RTC domain too, as ESPectrum does for its own
hard reset. The partition table is `partitions.csv`.

## Building
ESP-IDF 4.4.8 with Arduino-ESP32 2.0.17, FabGL, Bluepad32 4.2.0 and its BTstack as components, which
`tools/get_components.sh` downloads and patches (`patches/`):

    bash tools/get_components.sh
    npm install playwright && npx playwright install chromium
    node tools/make_assets.js
    idf.py build                 # the loader

- `patches/fabgl-keyboard-boot-keys.patch` removes the "set scancode set 2" command FabGL sends after
  resetting the keyboard; many keyboards forget the keys held down after it (ESPectrum's FabGL does
  the same).
- `patches/fabgl-drawing-out-of-iram.patch` moves the drawing code of the 64 colour controller out of
  IRAM, which the Bluetooth controller needs.
- `patches/btstack-*.patch` and `patches/bluepad32-*.patch`: only what pads need is built (no audio,
  mesh, console or boards of Bluepad32), small buffers reserved when Bluetooth starts, and the keys
  in the `ldrnvs` partition instead of the settings of the emulator.
- `main/linker.lf` groups the static memory of the WiFi code, which the menu gives to the heap
  (`main/netmem.cpp`); `tools/check_sizes.py` reports the static RAM left in the menu.
- One binary for every board: `sdkconfig.defaults` builds it with PSRAM support (used when there is
  one, with the fix for ESP32 chips before revision 3) and with the Bluetooth controller, whose memory
  goes back to the heap where it is not started.
- `tools/make_assets.js` downloads the logos and flags from the official sites and writes
  `main/generated/assets.inc`. They belong to their authors and only appear in this repository in
  the screenshots of `docs/images`; without them the firmware builds and the menu shows text.
- The WiFi mode is in `main/net/` (its page, `main/net/page.html`, is built into the app compressed);
  `sdkconfig.defaults` keeps WiFi data out of NVS and makes the WiFi and TLS buffers small.
- `sdkconfig.defaults` selects newlib-nano formatting, no IDF log or error name strings and silent
  assertions, to keep the image small.
- Every push and pull request runs `.github/workflows/ci.yml`: the FabGL patches, the PC tests (also
  `testTextWidths`, which checks that every text fits its place in every language and with every
  keyboard, from `main/layout.h`), the build and `tools/check_sizes.py`, which compares
  binary size, static RAM and IRAM with [`tools/size_budget.json`](tools/size_budget.json) and with the
  latest release (table in the job summary; a limit passed fails the run).
- Releases are built by the GitHub Actions workflow `.github/workflows/release.yml` (Actions ->
  Release -> Run workflow), from a branch, tag or commit. The version is `version.txt`, the tag
  `v<version>`, and the description of the release is the section of that version in
  [`CHANGELOG.md`](CHANGELOG.md) (`tools/release_notes.py`). The optional `version` input names the
  run ("Release 1.0.0") and must match `version.txt`. An existing release is only rebuilt with the
  `replace` option.
- `tests/run.sh` builds the parts that do not depend on the ESP32 (catalogue, `loader.ini`, card
  storage, flash writing, fingerprints, video modes, zip reading, file names of the web page) for the PC and runs them, with the
  copy of miniz in ESP-IDF for inflate and zips made by `tests/make_zips.py`. It uses `c++`, or
  `CXX="python -m ziglang c++"` after `pip install ziglang`.

## Tools
| Tool | Use |
|---|---|
| `tools/check_firmware.py <files or folders>` | which emulator images (`.bin`, or inside `.zip`) fit the emulator slot |
| `tools/video_modes.py <files or folders>` | prints the video mode table, size and SHA-256 of each image (`.bin`, or inside `.zip`) |
| `tools/make_db.py add <folders>` | adds images to the fingerprint database; `tools/make_db.py` regenerates `main/firmware_db.inc` |
| `tools/preview.js` | renders the menu and WiFi screens into `out/preview` (the images in `docs/images` come from it) |
| `tools/web_preview.js [language]` | serves the web page with a simulated API, tests uploads, renames and deletions in a browser and saves `out/preview/web-<language>.png` |
| `tools/demo_preview.sh` | renders frames of the thanks screen into `out/preview/demo.png` |
| `tools/release_notes.py <version>` | prints the section of `CHANGELOG.md` for a version |

## Limitations
- An emulator app can take at most 1920 KB (see [Size limit](#size-limit)).
- The emulators cannot update themselves from their own menus: there is no second app slot for them
  (the loader takes that room). To update one, add the new image to the card, send it over WiFi or
  get it from GitHub.
- Updating the loader over WiFi uses the emulator slot: the emulator loaded is flashed again the
  next time it is booted.
- WiFi transfer uses 2.4 GHz networks (the ESP32 has no 5 GHz radio).
- ESPectrum 1.0 and earlier cannot run with this partition layout.
- Bluetooth pads need a board with PSRAM and only work in the menu, not in the WiFi mode. The loader
  keeps 4 pads: when it takes the pairings of ESPectrum, older ones beyond 4 are left out (and so
  forgotten by ESPectrum at its next boot). Other emulators get no pairings.
- The second PS/2 port (GPIO 26/27) is only used on boards where those pins are free: not on ESPectrum
  (membrane) or ESPectrum+ (MCP23017), where keyboard or ESPjoy go on the first port.

## Licenses
This project is licensed under the GNU General Public License version 3 ([`LICENSE`](LICENSE)).

Software built into the firmware:

| Component | Use | License |
|---|---|---|
| [ESP-IDF](https://github.com/espressif/esp-idf) 4.4.8 | framework; `bootloader_components/main` is based on its bootloader | Apache 2.0 |
| [FabGL](https://github.com/fdivitto/FabGL) (commit 484eeac) | VGA output, fonts, PS/2 keyboard; patched by `patches/*.patch` | GPL v3 |
| [Arduino-ESP32](https://github.com/espressif/arduino-esp32) 2.0.17 | needed by FabGL | LGPL 2.1 |
| [Bluepad32](https://github.com/ricardoquesada/bluepad32) 4.2.0 | Bluetooth pads; patched by `patches/bluepad32-*.patch` | Apache 2.0 |
| [BTstack](https://github.com/bluekitchen/btstack) (the one Bluepad32 4.2.0 brings) | Bluetooth host; patched by `patches/btstack-*.patch` | BlueKitchen license: free for personal, non-commercial use |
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

Tools, only to build, test or make the screenshots (not in the firmware):

| Tool | Use | License |
|---|---|---|
| [esptool](https://github.com/espressif/esptool) | merging the release images | GPL v2 |
| [Playwright](https://github.com/microsoft/playwright) and Chromium | artwork, screenshots, web page tests | Apache 2.0, BSD 3-clause |
| [Zig](https://ziglang.org) (`ziglang` package) | C++ compiler of the PC tests in the release workflow | MIT |
| GitHub Actions: `actions/checkout`, `actions/setup-node`, `softprops/action-gh-release` | release workflow | MIT |

Artwork: the logos of RetroESPMachine and CPCESP and the flags are downloaded from
[retroespmachine.com](https://www.retroespmachine.com), and the ESPectrum logo from
[zxespectrum.speccy.org](https://zxespectrum.speccy.org), by `tools/make_assets.js` when building;
the MSPX logo is drawn by the script after the original. They belong to their authors and appear in
this repository only in the screenshots of `docs/images`.
The firmware fingerprint database (`tools/firmware_db.csv`) holds SHA-256 digests of the emulator
images, not the images.

## Thanks
To Eremus, author of ESPectrum, CPCESP and MSPX: this loader only exists because of his work. And to
everyone who helped build them, the patrons, donors, beta testers and the RetroESPMachine community.
The C key shows a small demo dedicated to them (`main/demo.cpp`).

Emulator images are not included.
