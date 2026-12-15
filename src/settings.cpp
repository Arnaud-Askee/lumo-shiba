#include "settings.h"

#include <Arduino.h>
#include <Preferences.h>

namespace {
Preferences       prefs;
constexpr char    NS[]           = "lumo";
constexpr uint32_t DEBOUNCE_MS   = 1500;
}

Settings settings;

void Settings::begin() {
  prefs.begin(NS, false);
  _volume      = prefs.getUChar ("vol",   85);
  _eye_color   = prefs.getUShort("color", 0xFD20);
  // "lang_v2": nieuwe key zodat het eerder opgeslagen NL (0) genegeerd wordt
  // en Shiba standaard in het Frans (3 = i18n::Lang::FR) opstart.
  _language    = prefs.getUChar ("lang_v2", 3);
  _orientation = prefs.getUChar ("rot",   1);
  _pupil_style = prefs.getUChar ("pupil", 1) != 0;
  _brightness  = prefs.getUChar ("bright", 180);
  prefs.end();
  Serial.printf("[settings] geladen: vol=%u color=0x%04X lang=%u rot=%u pupil=%u\n",
                _volume, _eye_color, _language, _orientation, _pupil_style);
}

void Settings::tick(uint32_t now_ms) {
  if (_dirty && now_ms - _last_change_ms >= DEBOUNCE_MS) {
    flush();
  }
}

void Settings::flush() {
  prefs.begin(NS, false);
  prefs.putUChar ("vol",   _volume);
  prefs.putUShort("color", _eye_color);
  prefs.putUChar ("lang_v2", _language);
  prefs.putUChar ("rot",   _orientation);
  prefs.putUChar ("pupil", _pupil_style ? 1 : 0);
  prefs.putUChar ("bright", _brightness);
  prefs.end();
  _dirty = false;
  Serial.printf("[settings] opgeslagen: vol=%u color=0x%04X lang=%u rot=%u pupil=%u\n",
                _volume, _eye_color, _language, _orientation, _pupil_style);
}

void Settings::setVolume(uint8_t v) {
  if (v == _volume) return;
  _volume = v;
  _dirty = true;
  _last_change_ms = millis();
}

void Settings::setEyeColor(uint16_t c) {
  if (c == _eye_color) return;
  _eye_color = c;
  _dirty = true;
  _last_change_ms = millis();
}

void Settings::setLanguage(uint8_t l) {
  if (l == _language) return;
  _language = l;
  _dirty = true;
  _last_change_ms = millis();
}

void Settings::setOrientation(uint8_t r) {
  r &= 0x03;   // clamp 0..3
  if (r == _orientation) return;
  _orientation = r;
  _dirty = true;
  _last_change_ms = millis();
}

void Settings::setBrightness(uint8_t b) {
  if (b < 20) b = 20;
  if (b == _brightness) return;
  _brightness = b;
  _dirty = true;
  _last_change_ms = millis();
}

void Settings::setPupilStyle(bool on) {
  if (on == _pupil_style) return;
  _pupil_style = on;
  _dirty = true;
  _last_change_ms = millis();
}
