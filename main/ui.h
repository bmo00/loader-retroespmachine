// Screens of the loader. tools/preview.js mirrors this layout.
#pragma once
#include <string>
#include <vector>
#include "screen.h"
#include "catalog.h"
#include "config.h"
#include "swap.h"

class Ui : public Screen, public SwapUi {
public:
  void help();
  void credits();  // thanks demo, until a key is pressed
  void countdown(int seconds);  // the auto boot countdown, or "Select an emulator" when 0
  void versionArrows(int lit);  // lit: 2 up, 3 down (white), -1 none
  void positionBar(int at, int count);
  void scanScreen(int seconds);  // "can you see this?" screen of the mode search
  // asks to keep the current video mode; false on ESC or after a timeout
  bool confirmVideoMode();
  int chooseVideo();  // list of video modes; -1 if cancelled
  // language, checkboxes and values of loader.ini; changes them in place (the picture moves at once)
  void options(Config & c);
  // Bluetooth pads (bt.h): on or off, pair one, the pads paired and forget one; from the options
  // or with B. Turning Bluetooth on or off saves loader.ini and restarts the menu.
  void bluetooth(Config & c);
  void loadImages(std::vector<Emulator> const & list);
  void message(Str s);
  // start-up screen: what is ready, one row at a time (value empty: still working on it)
  void splash();
  // screen saver: the logo moving over black until a key (the key does nothing else)
  void screensaver();
  void splashRow(int row, Str label, std::string const & value, RGB888 color = GREEN);
  // full: whole screen; otherwise only what changed (cards, version box), without clearing
  void menu(std::vector<Emulator> const & list, std::vector<int> const & ver, int sel,
            std::string const & loaded, int countdown, bool full = true);
  void error(Failure const & f);

  void step(Str s, std::string const & detail = "") override;
  const char * translate(Str s) override { return tr(s); }
  void progress(int percent) override;
  bool confirmCopy(std::string const & fromId) override;
  bool confirm(Str question) override;
  void notice(Str s) override;

  Filter filter = FILTER_ALL;
  bool videoSync = true;  // checkbox of the video screen
  bool verify = true;     // show fingerprint checks
  std::string pinned;  // version shown whatever the filter says (default= in loader.ini)

private:
  bool yesNo();
  void icon(int x, int y, int kind, RGB888 color);
  int cardKey[3] = { -1, -1, -1 };  // what each card slot shows, to redraw only changes
  int barDrawn = -1;                // progress bar (Screen::bar)
  int subtitle = -1;                // countdown shown in place of the subtitle (0: the subtitle)
  int filterX = -1, filterChars_ = 0, filterShown = -1;  // the filter cell of the grid
  bool arrowsShown = false;         // the version box has arrows (more than one version)
  void keysGrid();
  void filterCell();

  Image flags[LANG_COUNT];
  std::vector<Image> art;  // one per emulator
};
