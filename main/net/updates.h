// Versions from GitHub in the WiFi mode: looks through the repositories of loader.ini in a task
// of its own (TLS needs its stack), keeps what it found, and gets one of them on request:
// emulator files go to their folder, the loader and this app are installed (update.h). Only offers
// from the last search can be downloaded, so the board never fetches an address given from outside.
#pragma once
#include <functional>
#include <string>
#include <vector>
#include "offers.h"

struct UpdateSettings {
  std::string loaderRepo;
  std::string emulatorRepo[3];  // espectrum, cpcesp, mspx; empty: none
  bool prereleases = false;
};
void updatesConfigure(UpdateSettings const & s);

enum ScanState { SCAN_NONE, SCAN_RUNNING, SCAN_DONE };
void updatesScan();  // starts a search in the background, unless one is running
ScanState updatesState();
struct ScanResult {
  std::vector<Offer> offers;           // by target, newest first
  std::vector<std::string> errors;     // "<repo>: <what failed>"
  int fresh = 0;                       // offers that are new
  uint32_t serial = 0;                 // changes with each search
};
ScanResult updatesResult();
// of the last search, without copying its list: serial and how many offers are new
void updatesSummary(uint32_t & serial, int & fresh);

// what the search is doing, to show it while it runs: the clock first, then each repository
enum StepState { STEP_WAITING, STEP_WORKING, STEP_DONE, STEP_FAILED };
struct ScanStep {
  Target kind = TARGET_LOADER;  // TARGET_COUNT: the clock (pool.ntp.org)
  std::string repo;
  StepState state = STEP_WAITING;
  uint32_t bytes = 0;           // received so far
  int offers = 0, fresh = 0;    // when done
};
std::vector<ScanStep> updatesSteps();

// GET_SAVED: an emulator file, in its folder; GET_UPDATE_SAVED: a new loader, left for the menu to
// install after a restart
enum GetResult { GET_SAVED, GET_UPDATE_SAVED, GET_FAILED };
// downloads offer 'index' of the last search, checking its SHA-256, and saves or installs it.
// Blocks (the work runs in the TLS task). progress: bytes so far and total; error: why it failed
GetResult updatesGet(size_t index, std::function<void(uint32_t done, uint32_t total)> const & progress,
                     std::string & error);
