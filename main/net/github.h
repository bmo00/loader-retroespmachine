// HTTPS with GitHub from the WiFi mode: clock from SNTP (needed to check certificates), the
// releases of a repository and downloads, read a piece at a time. The certificates of the main
// authorities are built in (ESP-IDF bundle). Runs in a task of its own, created for each job: the
// TLS handshake needs more stack than the web server task has.
#pragma once
#include <stdint.h>
#include <functional>
#include <string>
#include <vector>
#include "releases.h"

struct HttpsStats {
  int status = 0;              // HTTP status of the last answer
  uint32_t bytes = 0;          // body bytes read
  int ms = 0;                  // time of the whole request, redirections included
  uint32_t lowestFree = 0;     // lowest free memory seen while it ran
  uint32_t lowestBlock = 0;    // lowest largest free block seen
};

// sets the clock with SNTP if it is not set yet; false if no answer within timeoutMs
bool githubClock(int timeoutMs);

// GET over HTTPS following redirections (GitHub sends downloads to another host). The body goes
// to sink a piece at a time; sink returns false to stop. error: what failed, for the log.
bool httpsGet(std::string const & url, const char * accept,
              std::function<bool(const uint8_t * data, size_t length)> const & sink,
              HttpsStats & stats, std::string & error);

// the newest releases of "owner/repo"
bool githubReleases(std::string const & repo, int count, std::vector<Release> & out,
                    HttpsStats & stats, std::string & error);

// runs job in a task with a stack big enough for TLS and waits for it
void runWithTlsStack(std::function<void()> const & job);
