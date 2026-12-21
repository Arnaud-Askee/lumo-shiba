#include "days.h"

#include <Preferences.h>

namespace days {
namespace {

struct Entry {
  uint8_t month;   // 0 = leeg
  uint8_t day;
  char    text[MAX_TEXT + 1];
};
Entry g_entries[MAX_ENTRIES] = {};

void save() {
  Preferences p;
  p.begin("days", false);
  p.putBytes("list", g_entries, sizeof(g_entries));
  p.end();
}

}  // namespace

void begin() {
  Preferences p;
  if (!p.begin("days", true)) return;   // nog nooit iets opgeslagen
  if (p.getBytesLength("list") == sizeof(g_entries)) {
    p.getBytes("list", g_entries, sizeof(g_entries));
  }
  p.end();
  for (auto& e : g_entries) e.text[MAX_TEXT] = '\0';
}

bool set(uint8_t month, uint8_t day, const char* text) {
  if (month < 1 || month > 12 || day < 1 || day > 31) return false;
  if (strlen(text) > MAX_TEXT) return false;
  Entry* slot = nullptr;
  for (auto& e : g_entries) {
    if (e.month == month && e.day == day) { slot = &e; break; }
    if (e.month == 0 && !slot) slot = &e;
  }
  if (!slot) return false;
  if (text[0] == '\0') {
    *slot = {};
  } else {
    slot->month = month;
    slot->day   = day;
    strlcpy(slot->text, text, sizeof(slot->text));
  }
  save();
  return true;
}

void clear() {
  for (auto& e : g_entries) e = {};
  save();
}

bool get(size_t i, uint8_t& month, uint8_t& day, const char*& text) {
  for (const auto& e : g_entries) {
    if (!e.month) continue;
    if (i-- == 0) {
      month = e.month;
      day   = e.day;
      text  = e.text;
      return true;
    }
  }
  return false;
}

void print() {
  for (const auto& e : g_entries) {
    if (e.month) Serial.printf("[dag] %02u/%02u \"%s\"\n", e.day, e.month, e.text);
  }
}

const char* textFor(uint8_t month, uint8_t day) {
  for (const auto& e : g_entries) {
    if (e.month == month && e.day == day) return e.text;
  }
  return nullptr;
}

}  // namespace days
