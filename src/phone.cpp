#include "phone.h"

#include <ArduinoJson.h>

namespace phone {
namespace {

Agenda   g_agenda{};
Mail     g_mail{};
Media    g_media{};
uint32_t g_version = 1;

const uint8_t* g_art     = nullptr;
size_t         g_art_len = 0;
uint32_t       g_art_id  = 0;

void copyStr(char* dst, size_t cap, const char* src) {
  strlcpy(dst, src ? src : "", cap);
}

}  // namespace

bool applyAgenda(const String& json) {
  JsonDocument d;
  if (deserializeJson(d, json)) {
    Serial.println("[phone] AGENDA: ongeldige JSON");
    return false;
  }
  Agenda a{};
  a.valid = true;
  for (JsonObject e : d["ev"].as<JsonArray>()) {
    if (a.count >= MAX_EVENTS) break;
    Event& ev  = a.ev[a.count++];
    ev.start   = (time_t)(e["s"] | 0UL);
    ev.end     = (time_t)(e["e"] | 0UL);
    ev.all_day = (e["a"] | 0) != 0;
    copyStr(ev.title, sizeof(ev.title), e["t"] | "");
  }
  const bool changed = memcmp(&a, &g_agenda, sizeof(a)) != 0;
  if (changed) {
    g_agenda = a;
    g_version++;
  }
  Serial.printf("[phone] agenda: %u afspraken\n", (unsigned)a.count);
  return changed;
}

bool applyNotif(const String& json, bool& new_mail) {
  new_mail = false;
  JsonDocument d;
  if (deserializeJson(d, json)) {
    Serial.println("[phone] NOTIF: ongeldige JSON");
    return false;
  }
  Mail m{};
  m.valid  = true;
  m.unread = (uint16_t)(d["n"] | 0);
  m.id     = d["id"] | 0UL;
  copyStr(m.from, sizeof(m.from), d["from"] | "");
  copyStr(m.subject, sizeof(m.subject), d["subj"] | "");
  // Nieuwe mail: ander id dan de vorige keer, en niet bij de eerste
  // synchronisatie na het verbinden (dan was hij er al).
  new_mail = g_mail.valid && m.id != 0 && m.id != g_mail.id && m.unread >= g_mail.unread;
  const bool changed = memcmp(&m, &g_mail, sizeof(m)) != 0;
  if (changed) {
    g_mail = m;
    g_version++;
  }
  Serial.printf("[phone] mails: %u%s\n", (unsigned)m.unread, new_mail ? " (nieuw)" : "");
  return changed;
}

bool applyMedia(const String& json, bool& track_started) {
  track_started = false;
  JsonDocument d;
  if (deserializeJson(d, json)) {
    Serial.println("[phone] MEDIA: ongeldige JSON");
    return false;
  }
  Media m{};
  m.valid   = true;
  m.playing = d["playing"] | false;
  m.art_id  = d["art"] | 0UL;
  copyStr(m.title, sizeof(m.title), d["title"] | "");
  copyStr(m.artist, sizeof(m.artist), d["artist"] | "");
  const bool new_track = strcmp(m.title, g_media.title) != 0 ||
                         strcmp(m.artist, g_media.artist) != 0;
  track_started = m.playing && m.title[0] && (new_track || !g_media.playing);
  const bool changed = memcmp(&m, &g_media, sizeof(m)) != 0;
  if (changed) {
    g_media = m;
    g_version++;
  }
  Serial.printf("[phone] muziek: %s\n", m.playing ? "speelt" : "pauze");
  return changed;
}

const Agenda& agenda() { return g_agenda; }
const Mail&   mail() { return g_mail; }
const Media&  media() { return g_media; }
uint32_t      version() { return g_version; }

void setArt(const uint8_t* data, size_t len, uint32_t id) {
  g_art     = data;
  g_art_len = len;
  g_art_id  = id;
  g_version++;
  Serial.printf("[phone] hoes ontvangen (%u bytes)\n", (unsigned)len);
}

bool hasArt() {
  return g_art && g_art_len && g_art_id != 0 && g_art_id == g_media.art_id;
}
const uint8_t* artData() { return g_art; }
size_t         artLen() { return g_art_len; }

}  // namespace phone
