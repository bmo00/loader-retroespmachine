#include "github.h"
#include <time.h>
#include "esp_http_client.h"
#include "esp_crt_bundle.h"
#include "esp_heap_caps.h"
#include "esp_sntp.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "freertos/task.h"
#include "logger.h"

#define USER_AGENT "retroespmachine-loader"
#define TLS_STACK  12288

static bool clockSet() { return time(nullptr) > 1700000000; }  // after November 2023

bool githubClock(int timeoutMs) {
  if (clockSet()) return true;
  static bool started = false;
  if (!started) {
    sntp_setoperatingmode(SNTP_OPMODE_POLL);
    sntp_setservername(0, "pool.ntp.org");
    sntp_init();
    started = true;
  }
  for (int waited = 0; waited < timeoutMs && !clockSet(); waited += 100) vTaskDelay(pdMS_TO_TICKS(100));
  return clockSet();
}

static void sample(HttpsStats & s) {
  uint32_t f = esp_get_free_heap_size(), b = heap_caps_get_largest_free_block(MALLOC_CAP_8BIT);
  if (!s.lowestFree || f < s.lowestFree) s.lowestFree = f;
  if (!s.lowestBlock || b < s.lowestBlock) s.lowestBlock = b;
}

static std::string hexError(const char * what, esp_err_t e) {
  char t[64];
  snprintf(t, sizeof(t), "%s 0x%x", what, (unsigned) e);
  return t;
}

bool httpsGet(std::string const & url, const char * accept,
              std::function<bool(const uint8_t *, size_t)> const & sink, HttpsStats & stats, std::string & error) {
  int64_t start = esp_timer_get_time();
  sample(stats);
  esp_http_client_config_t c = {};
  c.url = url.c_str();
  c.crt_bundle_attach = esp_crt_bundle_attach;
  c.user_agent = USER_AGENT;
  c.timeout_ms = 15000;
  c.buffer_size = 2048;
  c.buffer_size_tx = 1024;
  esp_http_client_handle_t h = esp_http_client_init(&c);
  if (!h) { error = "no memory for the client"; return false; }
  if (accept) esp_http_client_set_header(h, "Accept", accept);
  bool ok = false;
  static uint8_t piece[2048];
  for (int hops = 0; hops < 5; ++hops) {
    esp_err_t e = esp_http_client_open(h, 0);
    sample(stats);
    if (e != ESP_OK) { error = hexError("connect", e); break; }
    esp_http_client_fetch_headers(h);
    stats.status = esp_http_client_get_status_code(h);
    if (stats.status == 301 || stats.status == 302 || stats.status == 303 || stats.status == 307 || stats.status == 308) {
      // the body of a redirection is read and dropped, then the new address is opened
      while (esp_http_client_read(h, (char *) piece, sizeof(piece)) > 0) {}
      esp_http_client_set_redirection(h);
      continue;
    }
    if (stats.status != 200) { error = "HTTP " + std::to_string(stats.status); break; }
    ok = true;
    for (;;) {
      int n = esp_http_client_read(h, (char *) piece, sizeof(piece));
      if (n < 0) { error = "read"; ok = false; break; }
      if (n == 0) break;
      stats.bytes += n;
      sample(stats);
      if (!sink(piece, n)) { error = "stopped"; ok = false; break; }
    }
    break;
  }
  esp_http_client_close(h);
  esp_http_client_cleanup(h);
  stats.ms = (esp_timer_get_time() - start) / 1000;
  return ok;
}

bool githubReleases(std::string const & repo, int count, std::vector<Release> & out, HttpsStats & stats,
                    std::string & error) {
  ReleaseParser p;
  std::string url = "https://api.github.com/repos/" + repo + "/releases?per_page=" + std::to_string(count);
  bool ok = httpsGet(url, "application/vnd.github+json",
                     [&](const uint8_t * d, size_t n) { p.feed((const char *) d, n); return true; }, stats, error);
  if (ok && !p.ok()) { ok = false; error = "unexpected answer"; }
  if (ok) out = p.releases;
  return ok;
}

struct Job { std::function<void()> const * work; SemaphoreHandle_t done; };

static void jobTask(void * arg) {
  Job * j = (Job *) arg;
  (*j->work)();
  xSemaphoreGive(j->done);
  vTaskDelete(nullptr);
}

void runWithTlsStack(std::function<void()> const & job) {
  Job j = { &job, xSemaphoreCreateBinary() };
  if (!j.done) return;
  // on core 0, with WiFi: core 1 generates the picture in an interrupt (FabGL), which TLS
  // work there could delay (flicker)
  if (xTaskCreatePinnedToCore(jobTask, "github", TLS_STACK, &j, 5, nullptr, 0) == pdPASS) xSemaphoreTake(j.done, portMAX_DELAY);
  else LOG("github: no memory for the task");
  vSemaphoreDelete(j.done);
}
