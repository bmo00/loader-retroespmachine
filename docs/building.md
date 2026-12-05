# Building

Back to the [README](../README.md).

## Firmware
ESP-IDF 4.4.8 with Arduino-ESP32 2.0.17, FabGL, Bluepad32 4.2.0 and its BTstack as components, which
`tools/get_components.sh` downloads and patches (`patches/`):

    bash tools/get_components.sh
    npm install playwright && npx playwright install chromium
    node tools/make_assets.js
    idf.py build

- `tools/make_assets.js` downloads the logos and flags from the official sites and writes
  `main/generated/assets.inc`. They belong to their authors and only appear in this repository in
  the screenshots of `docs/images`; without them the firmware builds and the menu shows text.
- The WiFi mode is in `main/net/`; its page, `main/net/page.html`, is built into the app compressed.
- `sdkconfig.defaults`: one binary for every board, with PSRAM support and the Bluetooth controller
  (see [Memory](technical.md#memory)); WiFi data kept out of NVS and small WiFi and TLS buffers;
  newlib-nano formatting, no IDF log or error name strings and silent assertions, to keep the image
  small.
- `main/linker.lf` groups the static memory of the WiFi code and of the Bluetooth host, which the menu
  gives to the heap (`main/netmem.cpp`).

### Patches
| Patch | Why |
|---|---|
| `fabgl-keyboard-boot-keys.patch` | removes the "set scancode set 2" command FabGL sends after resetting the keyboard; many keyboards forget the keys held down after it (ESPectrum's FabGL does the same) |
| `fabgl-keyboard-joystick.patch` | the codes of DB9 to PS/2 adapters (ESPjoy) as joystick keys |
| `fabgl-drawing-out-of-iram.patch` | the drawing code of the 64 colour controller out of IRAM, which the Bluetooth controller needs |
| `btstack-*.patch`, `bluepad32-*.patch` | only what pads and keyboards need is built (no audio, mesh, console or boards of Bluepad32), small buffers reserved when Bluetooth starts, the keys in the `ldrnvs` partition instead of the settings of the emulator |

## Tests and CI
- `tests/run.sh` builds the parts that do not depend on the ESP32 (catalogue, `loader.ini`, card
  storage, flash writing, fingerprints, video modes, zip reading, file names of the web page, pads,
  keyboard reports, Bluetooth pairings shared with ESPectrum) for the PC and runs them, with the copy
  of miniz in ESP-IDF for inflate and zips made by `tests/make_zips.py`. It uses `c++`, or
  `CXX="python -m ziglang c++"` after `pip install ziglang`. `testTextWidths` checks that every text
  fits its place in every language and with every keyboard (from `main/layout.h`).
- Every push and pull request runs `.github/workflows/ci.yml`: the components, the PC tests, the
  build and `tools/check_sizes.py`, which compares binary size, static RAM (also what is left in the
  menu) and IRAM with [`tools/size_budget.json`](../tools/size_budget.json) and with the latest
  release (table in the job summary; a limit passed fails the run).

## Releases
Built by `.github/workflows/release.yml` (Actions -> Release -> Run workflow), from a branch, tag or
commit. The version is `version.txt`, the tag `v<version>`, and the description of the release is the
section of that version in [`CHANGELOG.md`](../CHANGELOG.md) (`tools/release_notes.py`). The optional
`version` input names the run ("Release 1.0.0") and must match `version.txt`. An existing release is
only rebuilt with the `replace` option.

## Tools
| Tool | Use |
|---|---|
| `tools/check_firmware.py <files or folders>` | which emulator images (`.bin`, or inside `.zip`) fit the emulator slot |
| `tools/video_modes.py <files or folders>` | prints the video mode table, size and SHA-256 of each image (`.bin`, or inside `.zip`) |
| `tools/make_db.py add <folders>` | adds images to the fingerprint database; `tools/make_db.py` regenerates `main/firmware_db.inc` |
| `tools/preview.js` | renders the screens into `out/preview` (the images in `docs/images` come from it; `PREVIEW_VERSION=1.4.0` sets the version shown) |
| `tools/web_preview.js [language]` | serves the web page with a simulated API, tests uploads, renames and deletions in a browser and saves `out/preview/web-<language>.png` |
| `tools/demo_preview.sh` | renders frames of the thanks screen into `out/preview/demo.png` |
| `tools/check_sizes.py` | sizes after a build, against the limits and the latest release |
| `tools/release_notes.py <version>` | prints the section of `CHANGELOG.md` for a version |

Tools only used to build, test or make the screenshots (not in the firmware):

| Tool | Use | License |
|---|---|---|
| [esptool](https://github.com/espressif/esptool) | merging the release images | GPL v2 |
| [Playwright](https://github.com/microsoft/playwright) and Chromium | artwork, screenshots, web page tests | Apache 2.0, BSD 3-clause |
| [Zig](https://ziglang.org) (`ziglang` package) | C++ compiler of the PC tests in the release workflow | MIT |
| GitHub Actions: `actions/checkout`, `actions/setup-node`, `softprops/action-gh-release` | release workflow | MIT |
