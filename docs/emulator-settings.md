# Emulator settings

What the loader keeps and changes of the settings of each emulator. Back to the [README](../README.md).

## Saved settings
- Before flashing another version, the NVS partition of the running emulator is saved to
  `/.loader/settings/<emulator>/<version>/nvs.bin`. If the emulator changed its own image, the image
  is saved too (`app.bin`) and used instead of the file on the card, until that file changes.
- Every copy is read back and checked (size and CRC32) before it replaces the previous one, which is
  kept as `nvs.bin.prev`. A damaged copy is replaced by the previous one; if neither is valid, the
  loader asks before starting with empty settings. Copies that did not change are not written again.
- The first time a version is booted, the loader offers the settings of the last version used of the
  same emulator, when both have the same first two version numbers (1.5.rc5 and 1.5.rc6).
- Delete in the menu removes the saved settings of a version.

Flashing reads the image once, from start to end, and writes only the flash sectors that differ
from it; when the first sector of a 64 KB block changes, the whole block is erased.

## What the loader writes before booting
Each emulator keeps its settings in the NVS partition, in a namespace of its own. Before starting
it, the loader may write:

| Option | Emulators | What |
|---|---|---|
| *Apply the video mode to the emulators* (`video_sync=1`) | all | `videomode`, an unsigned 8 bit integer (tables below) |
| *Turn on the DB9 joystick in ESPectrum* (`joystick_sync=1`) | ESPectrum | `PS2Dev2` from 0 (*none*) to 1 (*keyboard / DB9 adapter*), when the loader found the adapter where ESPectrum needs it (second port on the TTGO VGA32; the PS/2 port on ESPectrum boards, where a PS/2 keyboard counts too). Any other value, a mouse for example, is left as it is |
| *Share the pairings with ESPectrum* (`bluetooth_share=1`) | ESPectrum 1.5 | the Bluetooth pairings and the slots `btGP1MAC`, `btGP2MAC`, `btKbdMAC` (see [Bluetooth pairings](technical.md#bluetooth-pairings)) |

### Namespaces
| Emulator | Versions | Namespace |
|---|---|---|
| ESPectrum | 1.1 to 1.4.x | `storage` |
| ESPectrum | 1.5 | `espectrum` |
| CPCESP | 0.84.1 to 0.90.pr4 | `storage` |
| CPCESP | 0.90.pr5 and later | `cpcesp` |
| MSPX | all | `espectrum` |

### Video mode written for each loader mode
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

## Notes per emulator
- **CPCESP** treats settings without the key `arch` (the CPC model) as a first start: it saves its
  defaults and does not read the rest, `videomode` included. When `arch` is missing, the loader
  writes it too: the model used last by any CPCESP version (`settings/cpcesp/arch`), or `6128`.
  CPCESP 1.0 also keeps a settings version in `version` (1000099).
- **ESPectrum 1.5** starts with clean settings: the settings of 1.4 versions are not offered to it.
- **MSPX** uses the C-BIOS included in the image unless an MSX BIOS is on the card
  (`/.mspx/rom/msx1p.rom` or `msx1n.rom`).

## Keys at power on in the emulators
| Emulator | Digit | Letter |
|---|---|---|
| CPCESP | resolution: 1 384x288, 2 400x300, 3 720/768 wide (4+W: 720x576) | Q VGA 60 Hz, W VGA 50 Hz, E CRT |
| ESPectrum | 1 VGA 60 Hz, 2 VGA 50 Hz, 3 CRT | Q 4:3, W 16:9 |

ESPectrum also deletes all its settings with 0+Z.
