// Screenshots: Print Screen (or button Z of a joystick, pad.h) saves the picture on the screen as
// /.loader/screenshots/screen-NNNN.bmp (8 bits, the 64 colours of the screen). It works on any
// screen: a task of its own takes it, then inverts a corner for a moment to show it was taken.
#pragma once
#include <functional>
#include "fabgl.h"

void captureBegin(fabgl::VGAController * vga);  // Screen::begin calls it
// around the card access, for the network app (it shares the card with its web server)
void captureLock(std::function<void()> lock, std::function<void()> unlock);
void captureRequest();  // from any task; one at a time
