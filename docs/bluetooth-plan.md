# Bluetooth controllers: plan

Bluetooth pads (as ESPectrum 1.5 does with Bluepad32) in the loader menu and, if memory allows, in
the network app. This file records what was measured and the order of the work. Measured on
2026-12-05 with ESP-IDF 4.4.8, Bluepad32 4.2.0 (the last one for ESP-IDF 4.4) and its BTstack.

## What Bluetooth costs

Both apps were built with Bluepad32 started at boot (a measurement copy, not this repository):
controller in dual mode (classic and BLE, as ESPectrum: BLE is needed for the current Xbox pads),
2 pads, no console, BTstack configured for pads only (below).

| | loader now | loader + BT | network app now | network app + BT |
|---|---|---|---|---|
| binary | 383 KB | 742 KB (+359) | 951 KB | 1264 KB (+313) |
| partition | 512 KB | **does not fit** | 1344 KB | fits (8 % free) |
| static RAM | 13.3 KB | 50 KB (+37) | 37.9 KB | 72 KB (+34) |
| RAM kept by the BT controller | - | 56 KB | - | 56 KB |
| IRAM (of 128 KB) | 74 KB | 123.5 KB | 105 KB | 121 KB (*) |

(*) Only with `CONFIG_ESP32_WIFI_IRAM_OPT=n`, `CONFIG_ESP32_WIFI_RX_IRAM_OPT=n` and
`CONFIG_LWIP_IRAM_OPTIMIZATION=n`; otherwise it overflows by 12.8 KB.

Free memory today, for reference: the menu of an ESPectrum board without PSRAM in a CRT mode has
123-134 KB free (its frame buffer is 352x272 = 95.7 KB; 320x240 = 76.8 KB in the VGA modes). The
network app has 80 KB free when ready and about 10 KB at the lowest point of an HTTPS download.

So Bluetooth takes about 93 KB before it runs (56 reserved + 37 static) plus what it allocates while
running (task stacks, connections): about 110 KB in all.
- Loader: possible on boards without PSRAM only with less memory for the screen (phase 1).
- Network app: not together with WiFi and HTTPS; with the web transfer only if the screen stops needing a frame buffer
  (phase 1.4).

The BTstack options that matter (from the generic ESP32 port configuration, which enables mesh,
audio and 20 buffers of 1 KB): no mesh, HFP, SCO, ERTM or LE data length extension; 4 incoming ACL
buffers of 1 KB instead of 20 (`hci_ringbuffer_storage` 22 KB -> 4 KB); 4 link keys and 4 LE device
entries; the mesh, audio and dhcp sources out of the component. `ENABLE_LE_PERIPHERAL` and
`ENABLE_PRINTF_HEXDUMP` must stay (this BTstack and Bluepad32 do not build without them). That took
the static RAM from 86 to 67 KB and the binary from 774 to 742 KB. Classic only (no BLE) does not
build with Bluepad32 4.2 and would keep the 56 KB of the controller anyway.

## One app for the menu and the network transfer

Measured without Bluetooth (a temporary build with the network sources linked into the loader):

| | loader + network app today | one app | one app + BT (estimate) |
|---|---|---|---|
| binary | 383 + 951 = 1334 KB | 1009 KB | about 1350 KB |
| room | 512 + 1344 KB | 1856 KB | 1856 KB |
| static RAM | 13.3 / 37.9 KB | 39.5 KB | about 75 KB |
| IRAM (of 128 KB) | 74 / 105 KB | 110 KB | about 126 KB, very tight |

Without PSRAM, one app does not mean everything on at once (estimates from the free memory
measured: 80 KB with WiFi ready, 10 KB at the lowest point of an HTTPS download, about 110 KB for
Bluetooth):
- menu with Bluetooth pads: possible, little left (the static RAM of the network code has to be
  made dynamic, and zip files need 36 KB while their fingerprint is computed);
- WiFi web transfer with Bluetooth: only with a screen without frame buffer (phase 1.4);
- GitHub search or download (HTTPS) with Bluetooth: no, not even then.
So the modes keep restarting into a clean memory, and Bluetooth is off in the WiFi mode.

Layout: `nvs`, `otadata`, `esp0` and `ldrstate` as now; `loader` (factory) at 0x220000, 0x1D0000
long; no `esp1`. An app cannot overwrite itself, so updating it needs `esp0` as the staging place:
write the new app there, start it, copy it to `loader`, start `loader`; the emulator is flashed
again at its next boot. The bootloader has to boot `esp0` if `loader` is incomplete (power cut).

## Decided (2026-12-05)

- The BTstack licence is accepted. One app for the menu and the network transfer.
- **One binary for every board**, which decides at start-up:
  - no PSRAM (some ESPectrum boards): Bluetooth is never started and its memory goes back to the
    heap at once (`esp_bt_mem_release(ESP_BT_MODE_BTDM)`: the 56 KB kept for the controller and the
    static memory of its libraries); everything else works as today;
  - PSRAM: Bluetooth on, with the memory of BTstack and Bluepad32 taken from PSRAM.
- The PSRAM fix for ESP32 chips before revision 3 (`SPIRAM_CACHE_WORKAROUND`) is how the code is
  compiled, not something chosen at start-up: the binary is built with it and runs on every
  revision (the boards at hand are revision 1). Revision 3 chips only carry code a bit bigger.

Measured for that binary (menu + network, PSRAM fix, Bluetooth controller of ESP-IDF linked; BTstack
and Bluepad32 not yet, about 310 KB more of flash and no IRAM):

| build | binary | IRAM (of 128 KB) |
|---|---|---|
| one app | 1009 KB | 110 KB |
| + PSRAM fix (libc in IRAM, the default) | 1063 KB | 125 KB |
| + PSRAM fix with libc in flash, BT controller, WiFi code in flash | 1210 KB | 129.7 KB: no room |
| + FreeRTOS and ring buffer non-ISR functions in flash, FabGL drawing out of IRAM | 1212 KB | **106 KB** |

What makes it fit:
- `SPIRAM_CACHE_LIB*_IN_IRAM=n` (the libc of the PSRAM fix in flash): 15 KB of IRAM.
- `ESP32_WIFI_IRAM_OPT=n`, `ESP32_WIFI_RX_IRAM_OPT=n`, `LWIP_IRAM_OPTIMIZATION=n`: WiFi a bit slower.
- `FREERTOS_PLACE_FUNCTIONS_INTO_FLASH=y`, `RINGBUF_PLACE_FUNCTIONS_INTO_FLASH=y`.
- A FabGL patch: `vgacontroller.cpp` and `displaycontroller.cpp` without `IRAM_ATTR` (16 KB). The
  64 colour controller registers its interrupt without `ESP_INTR_FLAG_IRAM`, so it never runs
  while the flash is being written and its code does not need to be in IRAM.

Still to do for boards without PSRAM to lose nothing: the big static buffers of BTstack and
Bluepad32 (`hci_ringbuffer_storage`, `g_devices`...) allocated when Bluetooth starts, by patch.

Not measured yet (needs the boards): the free memory with PSRAM while WiFi, HTTPS and Bluetooth run
together; if it is not enough, Bluetooth stops in the WiFi mode.

## What ESPectrum does to save memory, and what is taken from it

From its public sources (1.4.15) and `sdkconfig.psram`:

| ESPectrum | Here |
|---|---|
| `SPIRAM_USE_MALLOC`, allocations over 16 KB go to PSRAM by themselves, 32 KB kept internal, WiFi and lwIP buffers in PSRAM when there is one, `SPIRAM_IGNORE_NOTFOUND` | taken: the one binary uses PSRAM without code of its own for it (TLS buffers, zip window, BTstack) |
| PSRAM on revision 1 chips without `SPIRAM_CACHE_WORKAROUND` | not taken for now: the fix costs 55 KB of flash, which there is room for, and no IRAM with its libc in flash |
| `FREERTOS_PLACE_FUNCTIONS_INTO_FLASH` | taken (8 KB of IRAM) |
| Buffers in the IRAM left over (`MALLOC_CAP_32BIT`: 36 KB for saved screen areas, audio) | kept in mind: 22 KB of IRAM stay free, usable for data read as 32 bit words |
| Big blocks reserved once at start and in pieces (frame buffer line by line, memory pages of 16 KB) | FabGL already reserves the frame buffer in pieces; TLS keeps its buffers for the whole connection |
| Buffers only while they are used, tables in flash | done in 1.2.0 and 1.3.2 (static RAM of the loader 13.3 KB) |
| No Arduino core, assertions off, small system task stacks | to measure: FabGL here needs Arduino.h; lwIP with IPv6 only because of Arduino |

## Decisions to take first

1. **Licence.** Bluepad32 is Apache 2.0, but BTstack (BlueKitchen) allows redistribution "solely
   for personal benefit and not for any commercial purpose". That is an extra restriction next to
   the GPL v3 of the loader. ESPectrum ships it that way. The alternative is Bluedroid, the
   Bluetooth host of ESP-IDF (Apache 2.0), which is much bigger in flash and RAM. To decide before
   any code goes in.
2. **Flash layout.** The loader with Bluetooth (742 KB) does not fit in its 512 KB. `esp0` (1920 KB)
   stays where the emulators expect it, so the room has to come from `esp1`:
   - a) loader 832 KB and `esp1` 1024 KB: Bluetooth in the loader only; the network app (951 KB
     today) must stay under 1024 KB.
   - b) one app for the menu and the network transfer (and Bluetooth) in 1856 KB, without `esp1`:
     the shared code (FabGL, screens, card, settings) once instead of twice (table above).
     The modes still restart into a clean memory, as W does today. Emulators can no longer update
     themselves into `esp1` (the big ones do not fit there today anyway).
   Either one changes the partition table: boards need the full image flashed once over USB.
3. **Bluetooth in the network app**: without PSRAM, at most the web transfer, after phase 1.4;
   never during HTTPS.

## State

- 1.4.0 (branch `feature/1.4.0`), written and building, **not tried on a board yet**:
  - the one app, the new partition table and the update through the emulator slot;
  - the PSRAM policy (`SPIRAM_USE_MALLOC`, the fix for chips before revision 3) and the IRAM savings
    above;
  - Bluetooth in the menu (`main/bt.cpp`): Bluepad32 4.2.0 and BTstack as components
    (`tools/get_components.sh`, `patches/btstack-*.patch`, `patches/bluepad32-*.patch`), started
    only with PSRAM and `bluetooth=1`, otherwise `esp_bt_mem_release`; the pairings and the list of
    pads in the `ldrnvs` partition; the screen to pair and forget pads; the radio stopped before
    flashing; a guard that leaves Bluetooth off for one start after a crash with it on.
- Measured with everything in: binary 1414 KB of 1856, IRAM 106.7 of 128 KB, static RAM 55.7 KB
  (39.4 before: 10.2 KB belong to the controller libraries and are released where Bluetooth is not
  started; BTstack and Bluepad32 keep 5.4 KB, their big buffers being reserved when they start, in
  PSRAM).
- Phase 6 written (`main/btshare.cpp`, tested on the PC with records shaped as in the sample of
  `out/nvs`): ESPectrum 1.5.rc6 has Bluepad32 4.2.0 and BTstack 1.6.2, the same as here, with the
  stock configuration (16 link keys, so its first key is at index 15, and LE entries of 60 bytes).
  Its Bluetooth menu binds pads to *Joystick 1*, *Joystick 2* and *Keyboard* by address
  (`btGP1MAC`, `btGP2MAC`, `btKbdMAC`, "%02X:..." text), which the loader fills.
- Static RAM of the network code in the menu: its .bss (lwIP, net80211, pp, mDNS, wpa_supplicant,
  the GitHub buffer, 17.1 KB in one block) goes to the heap at the start of the menu
  (`main/linker.lf`, `main/netmem.cpp`), only if still all zero; nm shows that the Bluetooth
  controller, PHY and coexistence libraries reference nothing in them. The screen and settings of
  the WiFi mode are made when it starts. Static RAM left in the menu: 37.5 KB with Bluetooth, 30.1 KB
  without (it was 39.4 KB before Bluetooth).
- Bluetooth keyboard (3 devices in Bluepad32: two pads and a keyboard; HID reports to FabGL keys in
  `main/input.cpp`, the changes between reports in `main/hid.cpp`, tested), battery and a short
  buzz on connection, the mark at the foot. Where Bluetooth does not start, the .bss of BTstack and
  Bluepad32 goes to the heap too: static RAM left in the menu 38.2 KB with Bluetooth, 24.9 KB
  without.
- Next: try it on the boards (free memory in the log when a pad connects; a pad paired in the
  loader working in ESPectrum and back).

## Phases

0. **Done** (1.3.2): buffers of fingerprints, copies and the settings check only while used
   (static RAM of the loader from 29.7 to 13.3 KB); these measurements; size limits in CI.
1. **Memory for the screen and for Bluetooth** (no Bluetooth yet; each step checked on the boards):
   1. CRT modes with a 320x240 frame buffer, the picture moved with the timings instead of a bigger
      buffer: 19 KB less in those modes.
   2. Boards with PSRAM: BTstack and Bluepad32 allocations in PSRAM (TTGO VGA32, ESPectrum with
      PSRAM): most of the cost leaves the internal RAM there.
   3. Memory in the log at the points that matter (menu, Bluetooth on, flashing).
   4. Screen without a frame buffer: lines drawn while they are sent (FabGL VGADirectController)
      from a compact screen (a 1 bit layer with a colour pair per cell, as the Spectrum does, plus a
      small 64 colour layer for the logo and the artwork). About 65-85 KB less: room for Bluetooth
      with the web transfer (not with HTTPS). The biggest step: a prototype first, measuring the
      time per line.
2. **Flash layout** as decided (2), with the way to move to it (README, full image once, the loader
   refusing updates over WiFi built for the other layout).
3. **Bluetooth in the menu**: Bluepad32 4.2.0 and BTstack as components with the configuration
   above and the Bluepad32 patch; the pads go through `inputPadButton` (the input layer is ready);
   Bluetooth stopped and its memory returned (`esp_bt_controller_mem_release`) before an emulator
   is flashed, so the swap keeps all its memory.
4. **Pairing**: Options row (Bluetooth on or off), a screen to pair a pad for some seconds, the list
   of pads with forget. The keys in a settings area of the loader, not in the settings of the
   emulator loaded. Import the pairings of ESPectrum 1.5 (BTstack keys in its namespace `BTstack`,
   see the sample in `out/nvs/`; the format has to match between BTstack versions).
5. **Bluetooth in the network app** (decision 3).
6. **ESPectrum**: as `joystick_sync`, write its Bluetooth settings (`BTMode`, `btGP1MAC`,
   `btGP2MAC`) and keys so a pad paired in the loader works in ESPectrum.
7. Tests, size limits (IRAM too: the loader with Bluetooth is at 123.5 of 128 KB), README.

## Risks

- IRAM almost full in the loader with Bluetooth: new code there has to stay in flash.
- Moving pairings between the loader and ESPectrum depends on both using compatible BTstack
  versions.
- WiFi and Bluetooth together on one radio need coexistence, more memory and give slower WiFi.
