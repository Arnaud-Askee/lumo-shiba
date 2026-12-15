#include "net.h"

#include <Arduino.h>
#include <ArduinoJson.h>
#include <DNSServer.h>
#include <HTTPClient.h>
#include <Preferences.h>
#include <WebServer.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include <math.h>
#include <sys/time.h>

namespace net {
namespace {

constexpr uint32_t SYNC_EVERY_MS       = 30UL * 60 * 1000;   // weer + tijd elke 30 min
constexpr uint32_t RETRY_MS            = 5UL * 60 * 1000;    // na een mislukte sync
constexpr uint32_t FIRST_SYNC_DELAY_MS = 20000;  // na boot: eerst ESP-SR laten initialiseren (intern RAM)
constexpr uint32_t CONNECT_TIMEOUT_MS  = 15000;
constexpr uint32_t NTP_TIMEOUT_MS      = 8000;
constexpr uint32_t PORTAL_TIMEOUT_MS   = 5UL * 60 * 1000;    // portaal sluit vanzelf

portMUX_TYPE g_mux = portMUX_INITIALIZER_UNLOCKED;
Status   g_status{};
Weather  g_weather{};
volatile uint32_t g_version     = 0;
volatile bool     g_want_portal = false;
volatile bool     g_radio_wanted  = false;
volatile bool     g_radio_granted = false;
volatile bool     g_radio_portal  = false;
constexpr uint32_t RADIO_WAIT_MS = 60 * 1000;   // max wachten op BLE-uit
volatile bool     g_stop_portal = false;
volatile bool     g_want_sync   = false;
volatile bool     g_rtc_pending = false;

// Alleen in de task gebruikt (en in begin() voordat de task start).
String g_ssid, g_pass;
float  g_lat = NAN, g_lon = NAN;

template <typename F>
void locked(F f) {
  portENTER_CRITICAL(&g_mux);
  f();
  g_version = g_version + 1;
  portEXIT_CRITICAL(&g_mux);
}

void setState(State s) { locked([&] { g_status.state = s; }); }

void loadCredentials() {
  Preferences p;
  if (p.begin("wifi", true)) {
    g_ssid = p.getString("ssid", "");
    g_pass = p.getString("pass", "");
    p.end();
  }
}

void saveCredentials(const String& ssid, const String& pass) {
  Preferences p;
  p.begin("wifi", false);
  p.putString("ssid", ssid);
  p.putString("pass", pass);
  p.end();
  g_ssid = ssid;
  g_pass = pass;
}

void wifiOff() {
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

bool connectSta() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(g_ssid.c_str(), g_pass.c_str());
  const uint32_t t0 = millis();
  while (WiFi.status() != WL_CONNECTED) {
    if (millis() - t0 > CONNECT_TIMEOUT_MS) return false;
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  return true;
}

// Locatie + huidige UTC-offset (incl. zomertijd) op basis van het publieke
// IP-adres. ip-api.com: gratis voor niet-commercieel gebruik, alleen HTTP.
bool geolocate(int32_t& offset_s) {
  HTTPClient http;
  http.setTimeout(8000);
  if (!http.begin("http://ip-api.com/json/?fields=status,city,lat,lon,offset")) return false;
  const int code = http.GET();
  bool ok = false;
  if (code == 200) {
    JsonDocument doc;
    if (!deserializeJson(doc, http.getString()) && doc["status"] == "success") {
      g_lat    = doc["lat"].as<float>();
      g_lon    = doc["lon"].as<float>();
      offset_s = doc["offset"].as<int32_t>();
      const char* city = doc["city"] | "";
      locked([&] { strlcpy(g_status.city, city, sizeof(g_status.city)); });
      ok = true;
    }
  }
  http.end();
  Serial.printf("[net] geolocatie %s (%d)\n", ok ? "ok" : "mislukt", code);
  return ok;
}

// NTP (UTC) en daarna naar Lumo's naieve lokale tijd: UTC + offset.
bool syncTime(int32_t offset_s) {
  sntp_set_sync_status(SNTP_SYNC_STATUS_RESET);
  configTime(0, 0, "pool.ntp.org", "time.google.com");
  const uint32_t t0 = millis();
  while (sntp_get_sync_status() != SNTP_SYNC_STATUS_COMPLETED) {
    if (millis() - t0 > NTP_TIMEOUT_MS) {
      esp_sntp_stop();
      Serial.println("[net] NTP mislukt");
      return false;
    }
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  // SNTP stoppen: anders zet een latere resync de klok terug op UTC.
  esp_sntp_stop();
  timeval tv;
  gettimeofday(&tv, nullptr);
  tv.tv_sec += offset_s;
  settimeofday(&tv, nullptr);
  g_rtc_pending = true;
  Serial.printf("[net] tijd gezet (UTC%+ld min)\n", (long)(offset_s / 60));
  return true;
}

// Open-Meteo: gratis, geen sleutel, niet-commercieel, CC-BY 4.0.
bool fetchWeather() {
  if (isnan(g_lat) || isnan(g_lon)) return false;
  char url[256];
  snprintf(url, sizeof(url),
           "http://api.open-meteo.com/v1/forecast?latitude=%.3f&longitude=%.3f"
           "&current=temperature_2m,weather_code,is_day"
           "&daily=temperature_2m_max,temperature_2m_min"
           "&timezone=auto&forecast_days=1",
           g_lat, g_lon);
  // Gewoon HTTP: weerdata zijn publiek, en een TLS-handshake vraagt ~40 KB
  // intern RAM dat er naast de spraakherkenning (#16) niet meer is.
  HTTPClient http;
  http.setTimeout(10000);
  if (!http.begin(url)) return false;
  const int code = http.GET();
  bool ok = false;
  if (code == 200) {
    JsonDocument doc;
    if (!deserializeJson(doc, http.getString())) {
      Weather w{};
      w.valid   = true;
      w.temp    = doc["current"]["temperature_2m"].as<float>();
      w.code    = doc["current"]["weather_code"].as<int16_t>();
      w.is_day  = doc["current"]["is_day"].as<int>() == 1;
      w.tmax    = doc["daily"]["temperature_2m_max"][0].as<float>();
      w.tmin    = doc["daily"]["temperature_2m_min"][0].as<float>();
      w.updated = time(nullptr);
      locked([&] { g_weather = w; });
      Serial.printf("[net] weer %.1f C (min %.1f max %.1f) code %d\n",
                    w.temp, w.tmin, w.tmax, w.code);
      ok = true;
    }
  }
  http.end();
  if (!ok) Serial.printf("[net] weer mislukt (%d)\n", code);
  return ok;
}

bool syncOnce() {
  setState(State::CONNECTING);
  Serial.printf("[net] verbinden met %s...\n", g_ssid.c_str());
  bool ok = false;
  if (connectSta()) {
    int32_t offset = 0;
    if (geolocate(offset)) syncTime(offset);
    ok = fetchWeather();
  } else {
    Serial.println("[net] verbinden mislukt");
  }
  wifiOff();
  const time_t now = time(nullptr);
  locked([&] {
    g_status.state   = State::IDLE;
    g_status.last_ok = ok;
    if (ok) g_status.last_sync = now;
  });
  return ok;
}

// --- Configuratie-portaal ---------------------------------------------------

String htmlEscape(const String& s) {
  String o;
  o.reserve(s.length() + 8);
  for (char c : s) {
    switch (c) {
      case '&': o += "&amp;";  break;
      case '<': o += "&lt;";   break;
      case '>': o += "&gt;";   break;
      case '"': o += "&quot;"; break;
      case '\'': o += "&#39;"; break;
      default:  o += c;
    }
  }
  return o;
}

const char PAGE_HEAD[] =
    "<!DOCTYPE html><html lang=fr><head><meta charset=utf-8>"
    "<meta name=viewport content='width=device-width,initial-scale=1'>"
    "<title>Lumo Wi-Fi</title><style>"
    "body{font-family:system-ui,sans-serif;max-width:420px;margin:24px auto;padding:0 16px;"
    "background:#111;color:#eee}h1{color:#f0a040}label{display:block;margin:14px 0 6px}"
    "select,input,button{width:100%;box-sizing:border-box;padding:10px;font-size:16px;"
    "border-radius:8px;border:1px solid #555;background:#222;color:#eee}"
    "button{background:#f0a040;color:#111;border:0;margin-top:20px;font-weight:bold}"
    "</style></head><body><h1>Lumo &middot; Wi-Fi</h1>";

void runPortal() {
  // Netwerken scannen voordat het AP opgaat.
  WiFi.mode(WIFI_STA);
  const int n = WiFi.scanNetworks();
  String options;
  String seen = "\n";
  for (int i = 0; i < n; i++) {
    const String ssid = WiFi.SSID(i);
    if (ssid.isEmpty() || seen.indexOf("\n" + ssid + "\n") >= 0) continue;
    seen += ssid + "\n";
    const String e = htmlEscape(ssid);
    options += "<option value=\"" + e + "\"" + (ssid == g_ssid ? " selected" : "") +
               ">" + e + " (" + String(WiFi.RSSI(i)) + " dBm)</option>";
  }
  WiFi.scanDelete();

  uint8_t mac[6];
  WiFi.macAddress(mac);
  char ap_name[20], ap_pass[12];
  snprintf(ap_name, sizeof(ap_name), "Lumo-%02X%02X", mac[4], mac[5]);
  snprintf(ap_pass, sizeof(ap_pass), "%08lu", (unsigned long)(esp_random() % 100000000UL));

  WiFi.mode(WIFI_AP);
  WiFi.softAP(ap_name, ap_pass);
  const IPAddress ip = WiFi.softAPIP();

  DNSServer dns;
  dns.start(53, "*", ip);   // elke naam -> Lumo: telefoons openen de pagina vanzelf
  WebServer server(80);
  bool saved = false;

  server.on("/", HTTP_GET, [&] {
    String page = PAGE_HEAD;
    page += "<form method=post action=/save><label>R&eacute;seau</label><select name=ssid>";
    page += options;
    page += "</select><label>Ou nom du r&eacute;seau</label><input name=other placeholder='(facultatif)'>"
            "<label>Mot de passe</label><input name=pass type=password>"
            "<button>Enregistrer</button></form></body></html>";
    server.send(200, "text/html", page);
  });
  server.on("/save", HTTP_POST, [&] {
    String ssid = server.arg("other");
    ssid.trim();
    if (ssid.isEmpty()) ssid = server.arg("ssid");
    if (ssid.isEmpty()) {
      server.send(400, "text/plain", "SSID manquant");
      return;
    }
    saveCredentials(ssid, server.arg("pass"));
    server.send(200, "text/html",
                String(PAGE_HEAD) + "<p>Enregistr&eacute; : <b>" + htmlEscape(ssid) +
                    "</b>.</p><p>Lumo se connecte. Vous pouvez fermer cette page.</p></body></html>");
    saved = true;
    Serial.printf("[net] netwerk opgeslagen: %s\n", ssid.c_str());
  });
  // Captive-portal detectie (Android /generate_204, Apple /hotspot-detect...):
  // alles omleiden naar de formulierpagina.
  server.onNotFound([&] {
    server.sendHeader("Location", String("http://") + ip.toString() + "/", true);
    server.send(302, "text/plain", "");
  });
  server.begin();

  locked([&] {
    g_status.state = State::PORTAL;
    strlcpy(g_status.ap_name, ap_name, sizeof(g_status.ap_name));
    strlcpy(g_status.ap_pass, ap_pass, sizeof(g_status.ap_pass));
  });
  Serial.printf("[net] portaal %s op %s\n", ap_name, ip.toString().c_str());

  const uint32_t t0 = millis();
  uint32_t saved_ms = 0;
  while (!g_stop_portal && millis() - t0 < PORTAL_TIMEOUT_MS) {
    dns.processNextRequest();
    server.handleClient();
    if (saved && !saved_ms) saved_ms = millis();
    if (saved_ms && millis() - saved_ms > 1500) break;   // antwoord laten aankomen
    vTaskDelay(pdMS_TO_TICKS(5));
  }
  server.stop();
  dns.stop();
  WiFi.softAPdisconnect(true);
  wifiOff();
  g_stop_portal = false;

  const String ssid = g_ssid;
  locked([&] {
    g_status.state = ssid.isEmpty() ? State::NOT_CONFIGURED : State::IDLE;
    strlcpy(g_status.ssid, ssid.c_str(), sizeof(g_status.ssid));
    if (saved) g_status.last_sync = 0;
  });
  if (saved) g_want_sync = true;
  Serial.println("[net] portaal gesloten");
}

// Vraagt de radio aan loop() (die zet BLE uit). false = niet gekregen.
bool acquireRadio(bool portal) {
  g_radio_portal  = portal;
  g_radio_granted = false;
  g_radio_wanted  = true;
  const uint32_t t0 = millis();
  while (!g_radio_granted) {
    if (millis() - t0 > RADIO_WAIT_MS) {
      g_radio_wanted = false;
      Serial.println("[net] radio niet vrij (app verbonden) -- later opnieuw");
      return false;
    }
    vTaskDelay(pdMS_TO_TICKS(100));
  }
  return true;
}

void releaseRadio() {
  g_radio_wanted  = false;
  g_radio_granted = false;
}

// Telefoon als gateway (#10): BLE staat altijd aan en Wi-Fi past daar niet
// naast in het interne RAM. Dus geen automatische sync meer: alleen op verzoek
// (portaal, "wifi sync"). Daarna herstart Lumo om BLE schoon terug te krijgen
// (na Wi-Fi is het interne RAM te gefragmenteerd voor een BLE-herstart).
constexpr bool AUTO_SYNC = false;

void restartAfterWifi() {
  Serial.println("[net] Wi-Fi klaar -- herstart om Bluetooth terug te krijgen");
  vTaskDelay(pdMS_TO_TICKS(1500));
  ESP.restart();
}

void task(void*) {
  uint32_t next_sync = millis() + FIRST_SYNC_DELAY_MS;
  for (;;) {
    if (g_want_portal) {
      g_want_portal = false;
      if (acquireRadio(true)) {
        runPortal();
        if (g_want_sync && acquireRadio(false)) syncOnce();   // net ingesteld
        restartAfterWifi();
      }
      continue;
    }
    const bool due = AUTO_SYNC && (int32_t)(millis() - next_sync) >= 0;
    if (g_ssid.isEmpty()) {
      g_want_sync = false;
    } else if (due || g_want_sync) {
      g_want_sync = false;
      if (acquireRadio(false)) {
        next_sync = millis() + (syncOnce() ? SYNC_EVERY_MS : RETRY_MS);
        restartAfterWifi();
      } else {
        next_sync = millis() + RETRY_MS;
      }
    }
    vTaskDelay(pdMS_TO_TICKS(200));
  }
}

}  // namespace

void begin() {
  loadCredentials();
  locked([&] {
    g_status.state = g_ssid.isEmpty() ? State::NOT_CONFIGURED : State::IDLE;
    strlcpy(g_status.ssid, g_ssid.c_str(), sizeof(g_status.ssid));
  });
  WiFi.mode(WIFI_OFF);
  xTaskCreatePinnedToCore(task, "net", 12288, nullptr, 1, nullptr, 0);
}

Status status() {
  Status s;
  portENTER_CRITICAL(&g_mux);
  s = g_status;
  portEXIT_CRITICAL(&g_mux);
  return s;
}

Weather weather() {
  Weather w;
  portENTER_CRITICAL(&g_mux);
  w = g_weather;
  portEXIT_CRITICAL(&g_mux);
  return w;
}

uint32_t version() { return g_version; }

void setWeatherFromApp(const Weather& w, const char* city) {
  const time_t now = time(nullptr);
  locked([&] {
    g_weather = w;
    g_weather.updated = now;
    if (city && city[0]) strlcpy(g_status.city, city, sizeof(g_status.city));
    g_status.last_ok   = true;
    g_status.last_sync = now;
  });
  Serial.printf("[net] weer van de app: %.1f C (min %.1f max %.1f) code %d\n",
                w.temp, w.tmin, w.tmax, w.code);
}

void startPortal() { g_stop_portal = false; g_want_portal = true; }
void stopPortal()  { g_want_portal = false; g_stop_portal = true; }
void requestSync() { g_want_sync = true; }
bool radioWanted()  { return g_radio_wanted; }
bool portalWanted() { return g_radio_wanted && g_radio_portal; }
void grantRadio()   { g_radio_granted = true; }

bool takeRtcSavePending() {
  if (!g_rtc_pending) return false;
  g_rtc_pending = false;
  return true;
}

}  // namespace net
