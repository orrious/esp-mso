#include "correction.hpp"
#include "cJSON.h"
#include "nvs.h"
#include <atomic>
#include <cmath>
#include <cstring>
namespace {
std::atomic<unsigned> revision{1};
extern const char defaults[] asm("_binary_profiles_json_start");
const cJSON *field(const cJSON *obj, const char *key) {
  return cJSON_GetObjectItemCaseSensitive(obj, key);
}
bool number(const cJSON *obj) {
  return cJSON_IsNumber(obj) && std::isfinite(obj->valuedouble);
}
bool valid(const cJSON *root) {
  if (!cJSON_IsObject(root) || !root->child)
    return false;
  const cJSON *sn, *entry;
  cJSON_ArrayForEach(sn, root) {
    if (!cJSON_IsObject(sn) || strlen(sn->string) != 19 ||
        sn->string[0] != '4' || strspn(sn->string, "0123456789") != 19)
      return false;
    cJSON_ArrayForEach(entry, sn) {
      if (!strcmp(entry->string, "clock_ppm")) {
        if (!number(entry) || fabs(entry->valuedouble) > 10000)
          return false;
        continue;
      }
      int probe = !strcmp(entry->string, "1")    ? 1
                  : !strcmp(entry->string, "10") ? 10
                                                 : 0;
      const auto enabled = field(entry, "enabled");
      if (!probe || !cJSON_IsObject(entry) ||
          (enabled && !cJSON_IsBool(enabled)))
        return false;
      if (cJSON_IsFalse(enabled))
        continue;
      auto g = field(entry, "gain"), o = field(entry, "offset");
      if (!number(g) || !number(o) || g->valuedouble <= .5 ||
          g->valuedouble >= 1.5 || fabs(o->valuedouble) > .25 * probe)
        return false;
    }
  }
  return true;
}
} // namespace
bool valid_profiles(const char *text) {
  // Bound parser recursion on the HTTP task stack.
  int depth = 0;
  for (auto s = text; *s; s++) {
    if ((*s == '{' || *s == '[') && ++depth > 6)
      return false;
    if ((*s == '}' || *s == ']') && --depth < 0)
      return false;
  }
  auto root = cJSON_ParseWithOpts(text, nullptr, true);
  bool ok = valid(root);
  cJSON_Delete(root);
  return ok;
}
void profiles_changed() { ++revision; }
Correction device_correction(const char *serial, int probe) {
  // Only the panel task reads this cache. HTTP updates invalidate it after
  // commit.
  static Correction saved;
  static unsigned seen;
  static char previous[20];
  static int scale;
  unsigned rev = revision.load();
  if (!*serial)
    return {};
  if (rev == seen && scale == probe && !strcmp(previous, serial))
    return saved;
  static char buf[3073];
  const char *text = defaults;
  nvs_handle_t store;
  if (nvs_open("esp_mso", NVS_READONLY, &store) == ESP_OK) {
    size_t n = sizeof buf;
    if (nvs_get_str(store, "profiles", buf, &n) == ESP_OK)
      text = buf;
    nvs_close(store);
  }
  auto root = cJSON_Parse(text);
  saved = {};
  if (valid(root)) {
    auto item = field(root, serial);
    auto entry = field(item, probe == 10 ? "10" : "1");
    if (entry && !cJSON_IsFalse(field(entry, "enabled"))) {
      saved.gain = field(entry, "gain")->valuedouble;
      saved.offset = field(entry, "offset")->valuedouble;
      saved.hasVoltage = true;
    }
    if (auto ppm = field(item, "clock_ppm")) {
      saved.ppm = ppm->valuedouble;
      saved.hasClock = true;
    }
  }
  cJSON_Delete(root);
  memcpy(previous, serial, 20);
  scale = probe;
  seen = rev;
  return saved;
}
