# How the loader works

Flash layout, the two modes of the app, loader updates, fingerprints, Bluetooth pairings, memory and
the web API. Back to the [README](../README.md).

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
unchanged; that also fixes the room of an emulator app at 1920 KB. Emulators are started with a reset
of the RTC domain too, as ESPectrum does for its own hard reset. The partition table is
`partitions.csv`.

## Menu and WiFi mode
The menu and the WiFi mode are one app (`main/` and `main/net/`). W restarts it with a mark in RTC
memory that selects the WiFi mode, so WiFi, the web server and HTTPS start with all the memory;
leaving it, or any reset, comes back to the menu. Only one of the two runs at a time.

## Loader updates
A running app cannot write over itself, so a new loader (`/.loader/update.bin`, saved by the web page
or the GitHub download, or copied by hand) goes through the emulator slot:

1. The menu saves the settings of the emulator loaded, writes the new version into `esp0` and starts
   it from there.
2. The new version copies itself to the loader partition, verifies it and restarts. It comes back to
   the WiFi mode when the update came from there (marker `/.loader/network.start`).

The emulator that was loaded is flashed again the next time it is booted. If the power fails during
step 2, the bootloader finds that the loader partition does not hold a complete app and starts the
copy in `esp0`, which does step 2 again. Only images of this project (`esp32-loader`) from 1.4.0 on
are accepted: the `loader-update` and `network` files of older versions are refused.

## Fingerprints
The loader computes the SHA-256 of each image while the menu waits for keys (the selected version
first), caches it in `/.loader/cache/sha256.cache` and compares it with a database built into the
firmware ([`tools/firmware_db.csv`](../tools/firmware_db.csv)). With *Verify firmwares* (`verify=1`)
the result is shown next to the version. A file in the database is shown with its real version,
whatever its name.

The database holds 54 confirmed images: the ESPectrum releases on GitHub, CPCESP 0.84.1 and 0.85
(repository CPCESP_alpha), CPCESP 1.0 and MSPX 0.1 alpha from the web pages, and the pre-releases
distributed to beta testers and patrons (ESPectrum 1.3.pr3 to 1.5.rc6, CPCESP 0.84 to 0.90.pr9, MSPX
0.27.683). `tools/make_db.py add` adds more as *known* (amber tick); changing their source to
`official` in the CSV confirms them.

The partition table of each image is read when its version is first shown; the texts that tell what
it needs (`Failed to init external RAM!`, `MCP23017`) are searched together with the fingerprint, and
both are cached in `/.loader/cache`.

## Bluetooth pairings
BTstack keeps the keys in the NVS namespace `BTstack`, Bluepad32 its properties in `bp32`, and the
loader its list of devices (names, keyboard or pad) in `loader`, all in the `ldrnvs` partition, apart
from the settings of the emulators.

ESPectrum 1.5 runs the same Bluepad32 (4.2.0) and BTstack (1.6.2), so the records are the same (link
keys of 32 bytes, LE entries of 60 bytes), and the board has one Bluetooth address, so the key of a
device serves both (`main/btshare.cpp`):
- **When ESPectrum is booted**, the records in its namespace `BTstack` become those of the loader
  (a device forgotten in the loader is forgotten there too) and its free slots (`btGP1MAC`,
  `btGP2MAC`, `btKbdMAC`, addresses as `00:1A:2B:3C:4D:5E`) take the pads and the keyboard, newest
  first; slots of devices no longer paired are freed. Its BLE identity keys (`SMIR`, `SMER`) are kept;
  the loader only writes its own where ESPectrum has none.
- **When the loader starts after ESPectrum ran** (it only does after the step above), its records
  become those of ESPectrum: the 4 newest devices, with its BLE identity keys.

Bluetooth itself is not turned on in ESPectrum: that stays its own setting. A start with Bluetooth
that ends in a crash (panic, watchdog, brownout) leaves it off for the next start, so a fault in it
cannot keep the menu from starting.

## Memory
One binary runs on every board. It is built with PSRAM support (used when there is one, with the fix
for ESP32 chips before revision 3) and with the Bluetooth controller:
- With PSRAM, allocations of 16 KB or more go there by themselves (TLS buffers, the zip window), and
  those of WiFi and lwIP when they can; the buffers of BTstack and Bluepad32 too.
- Where Bluetooth does not start (no PSRAM, turned off, WiFi mode), the 56 KB kept for its
  controller and the static memory of its libraries and of BTstack and Bluepad32 go back to the heap.
- The menu never starts WiFi, so it gives the static memory of the WiFi code (lwIP, the WiFi driver,
  mDNS, WPA, the GitHub download buffer, 17 KB) to the heap (`main/linker.lf`, `main/netmem.cpp`).

Static RAM left in the menu: about 38 KB with Bluetooth, 25 KB without; `tools/check_sizes.py`
reports it for every build. The 64 colour frame buffer takes 77 KB (320x240) in the VGA modes and
96 KB (352x272) in the CRT modes.

HTTPS needs about 50 KB of memory, next to the frame buffer. To leave it, the WiFi mode keeps its
buffers small and reserves them only while they are used, draws the artwork straight from flash,
keeps the TLS buffers for the whole connection (so a long download does not fragment the memory)
and only builds the TLS features GitHub needs; the web page is stored compressed.

## Web API
Used by the page of the WiFi mode (paths relative to `/.loader/firmwares`):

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
