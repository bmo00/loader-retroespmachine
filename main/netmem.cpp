#include "netmem.h"
#include <stdint.h>
#include <algorithm>
#include "esp_heap_caps_init.h"

#define PIECE(name) extern "C" uint32_t _loader_##name##_start, _loader_##name##_end;
PIECE(lwip_bss) PIECE(lwip_common) PIECE(net80211_bss) PIECE(net80211_common) PIECE(mdns_bss) PIECE(mdns_common)
PIECE(wpa_bss) PIECE(wpa_common) PIECE(github_bss) PIECE(github_common) PIECE(pp_bss) PIECE(pp_common)
#undef PIECE
#define PIECE(name) extern "C" uint32_t _loaderbt_##name##_start, _loaderbt_##name##_end;
PIECE(btstack_bss) PIECE(btstack_common) PIECE(bluepad32_bss) PIECE(bluepad32_common)
#undef PIECE

struct Area { intptr_t start, end; };

static bool zero(Area const & a) {
  for (const uint32_t * p = (const uint32_t *) a.start; (intptr_t) p < a.end; ++p) if (*p) return false;
  return true;
}

// gives the areas that are still all zero to the heap; the ones that touch each other as one region
// (fewer heap regions, less overhead)
static size_t release(Area * areas, int n) {
  std::sort(areas, areas + n, [](Area const & a, Area const & b) { return a.start < b.start; });
  size_t given = 0;
  for (int i = 0; i < n; ) {
    Area run = areas[i];
    bool clean = zero(run);
    int j = i + 1;
    for (; j < n && areas[j].start == run.end; ++j) {
      clean = clean && zero(areas[j]);
      run.end = areas[j].end;
    }
    i = j;
    // the heap wants a region of some size; tiny ones are not worth it
    if (clean && run.end - run.start >= 1024 && heap_caps_add_region(run.start, run.end) == ESP_OK) given += run.end - run.start;
  }
  return given;
}

size_t netMemoryRelease() {
#define AREA(name) { (intptr_t) &_loader_##name##_start, (intptr_t) &_loader_##name##_end }
  Area areas[] = { AREA(lwip_bss), AREA(lwip_common), AREA(net80211_bss), AREA(net80211_common), AREA(mdns_bss),
                   AREA(mdns_common), AREA(wpa_bss), AREA(wpa_common), AREA(github_bss), AREA(github_common),
                   AREA(pp_bss), AREA(pp_common) };
#undef AREA
  return release(areas, sizeof(areas) / sizeof(areas[0]));
}

size_t btHostMemoryRelease() {
#define AREA(name) { (intptr_t) &_loaderbt_##name##_start, (intptr_t) &_loaderbt_##name##_end }
  Area areas[] = { AREA(btstack_bss), AREA(btstack_common), AREA(bluepad32_bss), AREA(bluepad32_common) };
#undef AREA
  return release(areas, sizeof(areas) / sizeof(areas[0]));
}
