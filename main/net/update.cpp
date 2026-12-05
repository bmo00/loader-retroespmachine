#include "update.h"
#include <stdio.h>
#include "esp_ota_ops.h"
#include "catalog.h"
#include "logger.h"
#include "versions.h"

SystemResult installSystem(std::string const & part, AppInfo & app) {
  bool ok = checkApp(part, app);
  const esp_partition_t * p = esp_partition_find_first(ESP_PARTITION_TYPE_APP, ESP_PARTITION_SUBTYPE_APP_FACTORY, nullptr);
  // a loader for this partition table (older ones were two apps), that fits
  bool loader = ok && app.project == LOADER_PROJECT &&
                parseVersion(app.version).release >= parseVersion(LOADER_MIN_VERSION).release;
  if (!loader || !p || app.length > p->size) {
    remove(part.c_str());
    LOG("update rejected, %s %s", ok ? app.project.c_str() : "not a complete app image", ok ? app.version.c_str() : "");
    return SYSTEM_REJECTED;
  }
  remove(UPDATE_BIN);
  if (rename(part.c_str(), UPDATE_BIN) != 0) return SYSTEM_FAILED;
  FILE * f = fopen(NETWORK_START, "wb");
  if (f) fclose(f);
  LOG("loader %s received, restarting to install it", app.version.c_str());
  return SYSTEM_SAVED;
}
