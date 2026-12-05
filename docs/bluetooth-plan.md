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

## Decided (2026-12-05) and open

- The BTstack licence is accepted. One app for the menu and the network transfer.
- Boards without PSRAM (some ESPectrum boards) keep working, without Bluetooth; Bluetooth is for
  boards with PSRAM.
- Proposed: two builds of the same sources and the same layout, `psram` (Bluetooth, PSRAM used for
  the Bluetooth, WiFi and TLS memory) and `nopsram` (the one-app measurement above). One binary for
  both cannot keep the static memory of the Bluetooth code in PSRAM (ESP-IDF 4.4 does not allow
  `SPIRAM_ALLOW_BSS_SEG_EXTERNAL_MEMORY` with `SPIRAM_IGNORE_NOTFOUND`), so boards without PSRAM
  would pay for it. The `nopsram` build runs on any board; updates choose the build by the PSRAM
  detected.
- To measure first: ESP32 chips before revision 3 need `SPIRAM_CACHE_WORKAROUND` to use PSRAM
  (off today), which adds code in flash and IRAM, where the `psram` build has little room.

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
