// Video modes of the loader. They follow the numbering and the timing table of CPCESP 1.0
// ("videomode" in its settings; table read from the official image, see tools/video_modes.py),
// so the same number and the same boot keys mean the same signal in the loader and in CPCESP.
#pragma once
#include <string>

enum VideoMode {
  V_VGA384_60, V_VGA400_60, V_VGA720_60,  // 1+Q 2+Q 3+Q
  V_VGA384_50, V_VGA400_50, V_VGA720_50,  // 1+W 2+W 3+W
  V_CRT384, V_CRT384_2E, V_CRT768,        // 1+E 2+E 3+E (CPCESP repeats CRT 384x288 for 2+E)
  V_VGA720X576_50,                        // 4+W (CPCESP 1.0: the most standard mode for HDMI converters)
  VIDEO_COUNT,
  VIDEO_VGA = V_VGA400_60,                // default, and what "video=vga" means
  VIDEO_CRT = V_CRT384,                   // what "video=crt" means
};

struct VideoInfo {
  const char * key;   // value in loader.ini
  const char * name;  // as CPCESP shows it
  const char * keys;  // keys held at power on
};

extern const VideoInfo VIDEO_INFO[VIDEO_COUNT];

// FabGL modeline of each mode and the size of the area the screens are drawn in
struct VideoSignal { const char * modeline; int w, h; };
extern const VideoSignal VIDEO_SIGNAL[VIDEO_COUNT];

// mode for a digit (1-4) and a letter (Q, W, E) held at power on, -1 if not valid
int videoFromKeys(int digit, char letter);

// NVS namespace where a version of an emulator keeps its settings, nullptr if unknown.
// ESPectrum moved from "storage" (up to 1.4) to "espectrum" (1.5); MSPX uses "espectrum".
const char * emulatorNamespace(const char * emulator, std::string const & version);

// value of "videomode" for a version of an emulator, -1 if the loader does not know how it
// stores it (see the table in docs/emulator-settings.md)
int emulatorVideoMode(const char * emulator, std::string const & version, int mode);
