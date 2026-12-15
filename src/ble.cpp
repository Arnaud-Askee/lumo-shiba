#include "ble.h"

#include <BLE2902.h>
#include <BLEDevice.h>
#include <BLEServer.h>
#include <esp_mac.h>

namespace ble {
namespace {

constexpr char SERVICE_UUID[]  = "5b1a0000-6c75-4d6f-9e2a-8f3c1d2e4b70";
constexpr char INFO_UUID[]     = "5b1a0001-6c75-4d6f-9e2a-8f3c1d2e4b70";
constexpr char SETTINGS_UUID[] = "5b1a0002-6c75-4d6f-9e2a-8f3c1d2e4b70";
constexpr char TIME_UUID[]     = "5b1a0003-6c75-4d6f-9e2a-8f3c1d2e4b70";
constexpr char WEATHER_UUID[]  = "5b1a0004-6c75-4d6f-9e2a-8f3c1d2e4b70";

bool               g_active   = false;
BLEServer*         g_server   = nullptr;
BLECharacteristic* g_info     = nullptr;
BLECharacteristic* g_settings = nullptr;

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

class ServerCb : public BLEServerCallbacks {
  void onConnect(BLEServer*) override {
    g_connected = true;
    Serial.println("[ble] app verbonden");
  }
  void onDisconnect(BLEServer* s) override {
    g_connected = false;
    Serial.println("[ble] app los -- opnieuw adverteren");
    s->startAdvertising();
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
  snprintf(name, sizeof(name), "Lumo-%02X%02X", mac[4], mac[5]);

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
  svc->start();

  BLEAdvertising* adv = BLEDevice::getAdvertising();
  adv->addServiceUUID(SERVICE_UUID);
  adv->setScanResponse(true);
  BLEDevice::startAdvertising();
  g_active = true;
  Serial.printf("[ble] aan als %s (intern %u -> %u)\n", name, (unsigned)before,
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

// Wi-Fi en BLE passen niet samen in het interne RAM (naast ESP-SR): voor een
// Wi-Fi-sync gaat BLE even helemaal uit. deinit() ruimt server en
// characteristics op; begin() bouwt alles opnieuw.
void end() {
  if (!g_active) return;
  const uint32_t before = heap_caps_get_free_size(MALLOC_CAP_INTERNAL);
  g_active    = false;
  g_info      = nullptr;
  g_settings  = nullptr;
  g_server    = nullptr;
  g_connected = false;
  BLEDevice::deinit(false);
  Serial.printf("[ble] uit (intern %u -> %u)\n", (unsigned)before,
                (unsigned)heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
}

bool active() { return g_active; }
bool connected() { return g_active && g_connected; }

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

bool takeTime(uint32_t& out) {
  if (!g_rx_time_set) return false;
  portENTER_CRITICAL(&g_mux);
  out = g_rx_time;
  g_rx_time_set = false;
  portEXIT_CRITICAL(&g_mux);
  return true;
}

}  // namespace ble
