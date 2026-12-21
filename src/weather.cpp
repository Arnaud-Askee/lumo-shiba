#include "weather.h"

#include <Arduino.h>

namespace weather {
namespace {
Weather  g_weather{};
uint32_t g_version = 0;
}  // namespace

const Weather& get() { return g_weather; }
uint32_t version() { return g_version; }

void set(const Weather& w, const char* city) {
  char keep[sizeof(g_weather.city)];
  strlcpy(keep, city && city[0] ? city : g_weather.city, sizeof(keep));
  g_weather = w;
  strlcpy(g_weather.city, keep, sizeof(g_weather.city));
  g_weather.updated = time(nullptr);
  g_version++;
  Serial.printf("[weer] %.1f C (min %.1f max %.1f) code %d\n", w.temp, w.tmin, w.tmax, w.code);
}

}  // namespace weather
