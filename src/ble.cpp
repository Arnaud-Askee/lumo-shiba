#include "ble.h"

#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <esp_heap_caps.h>
#include <esp_mac.h>
#include <host/ble_gap.h>
#include <host/ble_gatt.h>
#include <host/ble_hs.h>

namespace ble {
namespace {

constexpr char SERVICE_UUID[]  = "5b1a0000-6c75-4d6f-9e2a-8f3c1d2e4b70";
constexpr char PHOTO_UUID[]    = "5b1a0009-6c75-4d6f-9e2a-8f3c1d2e4b70";
constexpr char CTL_UUID[]      = "5b1a000a-6c75-4d6f-9e2a-8f3c1d2e4b70";
constexpr char INFO_UUID[]     = "5b1a0001-6c75-4d6f-9e2a-8f3c1d2e4b70";
constexpr char SETTINGS_UUID[] = "5b1a0002-6c75-4d6f-9e2a-8f3c1d2e4b70";
constexpr char TIME_UUID[]     = "5b1a0003-6c75-4d6f-9e2a-8f3c1d2e4b70";
constexpr char WEATHER_UUID[]  = "5b1a0004-6c75-4d6f-9e2a-8f3c1d2e4b70";
constexpr char AGENDA_UUID[]   = "5b1a0005-6c75-4d6f-9e2a-8f3c1d2e4b70";
constexpr char NOTIF_UUID[]    = "5b1a0006-6c75-4d6f-9e2a-8f3c1d2e4b70";
constexpr char MEDIA_UUID[]    = "5b1a0007-6c75-4d6f-9e2a-8f3c1d2e4b70";
constexpr char ART_UUID[]      = "5b1a0008-6c75-4d6f-9e2a-8f3c1d2e4b70";

bool               g_active   = false;
BLEServer*         g_server   = nullptr;
BLECharacteristic* g_info     = nullptr;
BLECharacteristic* g_settings = nullptr;
BLECharacteristic* g_ctl      = nullptr;

portMUX_TYPE  g_mux = portMUX_INITIALIZER_UNLOCKED;
volatile bool g_connected = false;

// Ontvangen van de app (NimBLE-task) -> opgehaald door loop().
constexpr size_t RX_MAX = 512;
char          g_rx_settings[RX_MAX + 1];
bool          g_rx_settings_set = false;
char          g_rx_weather[RX_MAX + 1];
bool          g_rx_weather_set = false;
uint32_t      g_rx_time = 0;
bool          g_rx_time_set = false;

// JSON-berichten (agenda, mail, muziek): zelfde patroon als SETTINGS.
struct JsonSlot {
  char buf[RX_MAX + 1];
  bool set = false;
};
JsonSlot g_rx_agenda, g_rx_notif, g_rx_media;

void storeJson(JsonSlot& slot, const String& v) {
  if (v.length() == 0 || v.length() > RX_MAX) return;
  portENTER_CRITICAL(&g_mux);
  memcpy(slot.buf, v.c_str(), v.length());
  slot.buf[v.length()] = 0;
  slot.set = true;
  portEXIT_CRITICAL(&g_mux);
}

bool takeJson(JsonSlot& slot, String& out) {
  if (!slot.set) return false;
  char buf[RX_MAX + 1];
  portENTER_CRITICAL(&g_mux);
  memcpy(buf, slot.buf, sizeof(buf));
  slot.set = false;
  portEXIT_CRITICAL(&g_mux);
  out = buf;
  return true;
}

class JsonCb : public BLECharacteristicCallbacks {
 public:
  explicit JsonCb(JsonSlot& slot) : slot_(slot) {}
  void onWrite(BLECharacteristic* c) override { storeJson(slot_, c->getValue()); }
 private:
  JsonSlot& slot_;
};

// Hoes (#28): drie PSRAM-buffers die van rol wisselen (alleen pointers
// verwisselen onder de mux, nooit 40 KB kopieren in een kritieke sectie).
//   rx      : wordt gevuld door de NimBLE-task
//   ready   : laatste complete hoes, nog niet opgehaald
//   shown   : van loop() (takeArt)
constexpr size_t ART_MAX = 48 * 1024;
uint8_t* g_art_rx    = nullptr;
uint8_t* g_art_ready = nullptr;
uint8_t* g_art_shown = nullptr;
size_t   g_art_rx_len = 0, g_art_rx_size = 0, g_art_ready_len = 0;
uint32_t g_art_rx_id = 0, g_art_ready_id = 0;
bool     g_art_rx_ok = false, g_art_ready_set = false;

uint32_t rdU32(const uint8_t* b) {
  return (uint32_t)b[0] | ((uint32_t)b[1] << 8) | ((uint32_t)b[2] << 16) |
         ((uint32_t)b[3] << 24);
}

class ArtCb : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    if (!g_art_rx) return;
    String v = c->getValue();
    const uint8_t* b = (const uint8_t*)v.c_str();
    const size_t n = v.length();
    if (n < 5) return;
    switch (b[0]) {
      case 0x01:   // start: id, totale grootte
        g_art_rx_id   = rdU32(b + 1);
        g_art_rx_size = n >= 9 ? rdU32(b + 5) : 0;
        g_art_rx_len  = 0;
        g_art_rx_ok   = g_art_rx_size > 0 && g_art_rx_size <= ART_MAX;
        break;
      case 0x02: {  // data op offset (moet aansluiten)
        const uint32_t off = rdU32(b + 1);
        const size_t   len = n - 5;
        if (!g_art_rx_ok || off != g_art_rx_len || off + len > g_art_rx_size) {
          g_art_rx_ok = false;
          return;
        }
        memcpy(g_art_rx + off, b + 5, len);
        g_art_rx_len += len;
        break;
      }
      case 0x03:   // klaar
        if (g_art_rx_ok && rdU32(b + 1) == g_art_rx_id &&
            g_art_rx_len == g_art_rx_size) {
          portENTER_CRITICAL(&g_mux);
          uint8_t* t      = g_art_ready;
          g_art_ready     = g_art_rx;
          g_art_rx        = t;
          g_art_ready_len = g_art_rx_len;
          g_art_ready_id  = g_art_rx_id;
          g_art_ready_set = true;
          portEXIT_CRITICAL(&g_mux);
        }
        g_art_rx_ok = false;
        break;
    }
  }
};

// Foto-upload: een vaste PSRAM-buffer. Tijdens het wegschrijven door loop()
// (g_photo_ready) worden nieuwe uploads genegeerd; de app wacht op INFO.
constexpr size_t PHOTO_MAX = 256 * 1024;
uint8_t*       g_photo_buf   = nullptr;
size_t         g_photo_size  = 0;
size_t         g_photo_len   = 0;
uint8_t        g_photo_slot  = 0;
bool           g_photo_ok    = false;
volatile bool  g_photo_ready = false;

class PhotoCb : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    if (!g_photo_buf || g_photo_ready) return;
    String v = c->getValue();
    const uint8_t* b = (const uint8_t*)v.c_str();
    const size_t n = v.length();
    if (n < 1) return;
    switch (b[0]) {
      case 0x01:   // start: totale grootte
        if (n < 5) return;
        g_photo_size = rdU32(b + 1);
        g_photo_len  = 0;
        g_photo_slot = n >= 6 ? b[5] : 0;
        g_photo_ok   = g_photo_size > 0 && g_photo_size <= PHOTO_MAX;
        break;
      case 0x02: {  // data op offset (moet aansluiten)
        if (n < 5) return;
        const uint32_t off = rdU32(b + 1);
        const size_t   len = n - 5;
        if (!g_photo_ok || off != g_photo_len || off + len > g_photo_size) {
          g_photo_ok = false;
          return;
        }
        memcpy(g_photo_buf + off, b + 5, len);
        g_photo_len += len;
        break;
      }
      case 0x03:   // klaar
        if (g_photo_ok && g_photo_len == g_photo_size) g_photo_ready = true;
        g_photo_ok = false;
        break;
    }
  }
};

// CTL: kleine wachtrij, de app en het relais kunnen tegelijk iets vragen.
struct CtlMsg { uint8_t len; uint8_t data[CTL_MAX]; };
constexpr uint8_t CTL_QUEUE = 6;
CtlMsg            g_ctl_q[CTL_QUEUE];
volatile uint8_t  g_ctl_head = 0, g_ctl_count = 0;
volatile bool     g_ctl_ready = false;

class CtlCb : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    String v = c->getValue();
    if (v.length() == 0 || v.length() > CTL_MAX) return;
    portENTER_CRITICAL(&g_mux);
    if (g_ctl_count < CTL_QUEUE) {
      CtlMsg& m = g_ctl_q[(g_ctl_head + g_ctl_count) % CTL_QUEUE];
      m.len = (uint8_t)v.length();
      memcpy(m.data, v.c_str(), m.len);
      g_ctl_count = g_ctl_count + 1;
    }
    portEXIT_CRITICAL(&g_mux);
    g_ctl_ready = true;
  }
};

bool              g_adv_allowed  = false;
volatile bool     g_link_alive   = false;   // de telefoon wisselde een MTU uit
volatile uint32_t g_link_up_ms   = 0;
volatile uint16_t g_link_handle  = 0;

class ServerCb : public BLEServerCallbacks {
  // De appli en het relais vragen allebei meteen een MTU: blijft die uit, dan
  // is de verbinding dood (zie keepAdvertising()).
  void onConnect(BLEServer*, ble_gap_conn_desc* d) override {
    g_link_handle = d->conn_handle;
    g_link_alive  = false;
    g_link_up_ms  = millis();
  }
  void onMtuChanged(BLEServer*, ble_gap_conn_desc*, uint16_t) override {
    g_link_alive = true;
  }
  void onConnect(BLEServer*) override {
    g_connected = true;
    Serial.println("[ble] app verbonden");
  }
  void onDisconnect(BLEServer* s) override {
    g_connected = false;
    g_ctl_ready = false;
    Serial.println("[ble] app los -- opnieuw adverteren");
    if (g_adv_allowed) s->startAdvertising();
  }
};

class SettingsCb : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    String v = c->getValue();
    if (v.length() == 0 || v.length() > RX_MAX) return;
    // Geen malloc in een kritieke sectie: vaste buffer + memcpy.
    portENTER_CRITICAL(&g_mux);
    memcpy(g_rx_settings, v.c_str(), v.length());
    g_rx_settings[v.length()] = 0;
    g_rx_settings_set = true;
    portEXIT_CRITICAL(&g_mux);
  }
};

class WeatherCb : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    String v = c->getValue();
    if (v.length() == 0 || v.length() > RX_MAX) return;
    portENTER_CRITICAL(&g_mux);
    memcpy(g_rx_weather, v.c_str(), v.length());
    g_rx_weather[v.length()] = 0;
    g_rx_weather_set = true;
    portEXIT_CRITICAL(&g_mux);
  }
};

class TimeCb : public BLECharacteristicCallbacks {
  void onWrite(BLECharacteristic* c) override {
    String v = c->getValue();
    if (v.length() != 4) return;
    const uint8_t* b = (const uint8_t*)v.c_str();
    const uint32_t t = (uint32_t)b[0] | ((uint32_t)b[1] << 8) |
                       ((uint32_t)b[2] << 16) | ((uint32_t)b[3] << 24);
    portENTER_CRITICAL(&g_mux);
    g_rx_time     = t;
    g_rx_time_set = true;
    portEXIT_CRITICAL(&g_mux);
  }
};

}  // namespace

void begin() {
  uint8_t mac[6] = {};
  esp_read_mac(mac, ESP_MAC_BT);
  char name[16];
  snprintf(name, sizeof(name), "Vulc-%02X%02X", mac[4], mac[5]);

  if (g_active) return;
  const uint32_t before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  Serial.printf("[ble] start (intern vrij %u, grootste blok %u)\n", (unsigned)before,
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  Serial.flush();
  BLEDevice::init(name);
  Serial.println("[ble] init klaar");
  BLEDevice::setMTU(247);
  g_server = BLEDevice::createServer();
  g_server->setCallbacks(new ServerCb());

  BLEService* svc = g_server->createService(SERVICE_UUID);
  g_info = svc->createCharacteristic(INFO_UUID, BLECharacteristic::PROPERTY_READ);
  g_info->setValue("{}");
  g_settings = svc->createCharacteristic(
      SETTINGS_UUID, BLECharacteristic::PROPERTY_READ |
                     BLECharacteristic::PROPERTY_WRITE |
                     BLECharacteristic::PROPERTY_NOTIFY);
  g_settings->addDescriptor(new BLE2902());
  g_settings->setCallbacks(new SettingsCb());
  g_settings->setValue("{}");
  BLECharacteristic* tm = svc->createCharacteristic(
      TIME_UUID, BLECharacteristic::PROPERTY_WRITE);
  tm->setCallbacks(new TimeCb());
  BLECharacteristic* wx = svc->createCharacteristic(
      WEATHER_UUID, BLECharacteristic::PROPERTY_WRITE);
  wx->setCallbacks(new WeatherCb());
  svc->createCharacteristic(AGENDA_UUID, BLECharacteristic::PROPERTY_WRITE)
      ->setCallbacks(new JsonCb(g_rx_agenda));
  svc->createCharacteristic(NOTIF_UUID, BLECharacteristic::PROPERTY_WRITE)
      ->setCallbacks(new JsonCb(g_rx_notif));
  svc->createCharacteristic(MEDIA_UUID, BLECharacteristic::PROPERTY_WRITE)
      ->setCallbacks(new JsonCb(g_rx_media));
  // Hoes-buffers een keer in PSRAM (blijven ook na end() bestaan).
  if (!g_art_rx) {
    g_art_rx    = (uint8_t*)heap_caps_malloc(ART_MAX, MALLOC_CAP_SPIRAM);
    g_art_ready = (uint8_t*)heap_caps_malloc(ART_MAX, MALLOC_CAP_SPIRAM);
    g_art_shown = (uint8_t*)heap_caps_malloc(ART_MAX, MALLOC_CAP_SPIRAM);
  }
  svc->createCharacteristic(ART_UUID, BLECharacteristic::PROPERTY_WRITE)
      ->setCallbacks(new ArtCb());
  if (!g_photo_buf) {
    g_photo_buf = (uint8_t*)heap_caps_malloc(PHOTO_MAX, MALLOC_CAP_SPIRAM);
  }
  svc->createCharacteristic(PHOTO_UUID, BLECharacteristic::PROPERTY_WRITE)
      ->setCallbacks(new PhotoCb());
  g_ctl = svc->createCharacteristic(
      CTL_UUID, BLECharacteristic::PROPERTY_WRITE | BLECharacteristic::PROPERTY_NOTIFY);
  g_ctl->setCallbacks(new CtlCb());
  svc->start();

  BLEAdvertising* adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(SERVICE_UUID);
  adv->setScanResponse(true);
  if (g_adv_allowed) BLEDevice::startAdvertising();
  g_active = true;
  Serial.printf("[ble] aan als %s (intern %u -> %u)\n", name, (unsigned)before,
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

bool active() { return g_active; }
bool connected() { return g_active && g_connected; }

void allowAdvertising() {
  if (g_adv_allowed) return;
  g_adv_allowed = true;
  if (!g_active) return;
  Serial.printf("[ble] zichtbaar (intern vrij %u, grootste blok %u)\n",
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
                (unsigned)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
  BLEDevice::startAdvertising();
}

void keepAdvertising() {
  if (!g_active || !g_server || !g_adv_allowed) return;
  if (g_server->getConnectedCount() > 0) {
    if (!g_link_alive && millis() - g_link_up_ms > 20000) {
      Serial.println("[ble] verbinding antwoordt niet -> verbreken");
      g_link_up_ms = millis();
      g_server->disconnect(g_link_handle);
    }
    return;
  }
  BLEAdvertising* adv = BLEDevice::getAdvertising();
  if (adv && !adv->isAdvertising()) {
    Serial.println("[ble] niet verbonden en niet adverterend -> opnieuw adverteren");
    g_connected = false;
    BLEDevice::startAdvertising();
  }
}

void printDiag() {
  if (!g_active || !g_server) {
    Serial.println("[ble] uit");
    return;
  }
  BLEAdvertising* adv = BLEDevice::getAdvertising();
  Serial.printf("[ble] actief, verbonden-vlag %d, verbindingen %u, leeft %d, adverteert %d\n",
                (int)g_connected, (unsigned)g_server->getConnectedCount(),
                (int)g_link_alive,
                adv ? (int)adv->isAdvertising() : -1);
}

void publishInfo(const String& json) {
  if (g_info) g_info->setValue(json);
}

void publishSettings(const String& json) {
  if (!g_settings) return;
  g_settings->setValue(json);
  if (g_connected) g_settings->notify();
}

bool takeSettings(String& out) {
  if (!g_rx_settings_set) return false;
  char buf[RX_MAX + 1];
  portENTER_CRITICAL(&g_mux);
  memcpy(buf, g_rx_settings, sizeof(buf));
  g_rx_settings_set = false;
  portEXIT_CRITICAL(&g_mux);
  out = buf;
  return true;
}

bool takeWeather(String& out) {
  if (!g_rx_weather_set) return false;
  char buf[RX_MAX + 1];
  portENTER_CRITICAL(&g_mux);
  memcpy(buf, g_rx_weather, sizeof(buf));
  g_rx_weather_set = false;
  portEXIT_CRITICAL(&g_mux);
  out = buf;
  return true;
}

bool takeAgenda(String& out) { return takeJson(g_rx_agenda, out); }
bool takeNotif(String& out) { return takeJson(g_rx_notif, out); }
bool takeMedia(String& out) { return takeJson(g_rx_media, out); }

bool takeArt(const uint8_t*& data, size_t& len, uint32_t& id) {
  if (!g_art_ready_set) return false;
  portENTER_CRITICAL(&g_mux);
  uint8_t* t      = g_art_shown;
  g_art_shown     = g_art_ready;
  g_art_ready     = t;
  len             = g_art_ready_len;
  id              = g_art_ready_id;
  g_art_ready_set = false;
  portEXIT_CRITICAL(&g_mux);
  data = g_art_shown;
  return true;
}

bool takeTime(uint32_t& out) {
  if (!g_rx_time_set) return false;
  portENTER_CRITICAL(&g_mux);
  out = g_rx_time;
  g_rx_time_set = false;
  portEXIT_CRITICAL(&g_mux);
  return true;
}

bool takeCtl(uint8_t* out, size_t& len) {
  if (!g_ctl_count) return false;
  portENTER_CRITICAL(&g_mux);
  const CtlMsg& m = g_ctl_q[g_ctl_head];
  len = m.len;
  memcpy(out, m.data, m.len);
  g_ctl_head  = (g_ctl_head + 1) % CTL_QUEUE;
  g_ctl_count = g_ctl_count - 1;
  portEXIT_CRITICAL(&g_mux);
  return true;
}

bool ctlReady() { return g_connected && g_ctl_ready; }

void fastLink(bool on) {
  static uint16_t normal = 0;   // interval van daarvoor, om terug te zetten
  if (!g_connected) { normal = 0; return; }
  ble_gap_conn_desc d;
  if (on == (normal != 0) || ble_gap_conn_find(g_link_handle, &d) != 0) return;
  ble_gap_upd_params p = {};
  p.itvl_min = p.itvl_max = on ? 12 : normal;   // x 1,25 ms
  p.latency             = d.conn_latency;
  p.supervision_timeout = d.supervision_timeout;
  normal = on ? d.conn_itvl : 0;
  if (on) ble_gap_set_data_len(g_link_handle, 251, 2120);   // grotere radiopakketten
  ble_gap_update_params(g_link_handle, &p);
}

size_t ctlPayload() {
  const uint16_t mtu = g_connected ? ble_att_mtu(g_link_handle) : 23;
  return mtu > 23 ? mtu - 3 : 20;
}

// Rechtstreeks via NimBLE: BLECharacteristic::notify() meldt niet dat de
// buffers vol zijn, en dan missen er stukken van een foto.
bool sendCtl(const uint8_t* data, size_t len) {
  if (!g_connected || !g_ctl) return false;
  if (os_msys_num_free() < 6) return false;   // ruimte laten voor de rest van BLE
  os_mbuf* om = ble_hs_mbuf_from_flat(data, len);
  if (!om) return false;
  return ble_gatts_notify_custom(g_link_handle, g_ctl->getHandle(), om) == 0;
}

bool takePhoto(const uint8_t*& data, size_t& len, uint8_t& slot) {
  if (!g_photo_ready) return false;
  slot = g_photo_slot;
  data = g_photo_buf;
  len  = g_photo_len;
  return true;
}

void photoDone() { g_photo_ready = false; }

}  // namespace ble
