#pragma once

#include <stdint.h>
#include <time.h>

// Wi-Fi (#20) + weer (#21).
//
// Een achtergrond-task (core 0) doet alles wat blokkeert, zodat de ogen
// blijven animeren:
//   - configuratie-portaal: Lumo opent een AP "Lumo-XXXX" (WPA2, wachtwoord
//     op het scherm); een webpagina op 192.168.4.1 kiest het netwerk en
//     bewaart SSID + wachtwoord in NVS;
//   - elke SYNC_EVERY: kort verbinden, locatie + UTC-offset via IP-geolocatie
//     (ip-api.com), tijd via NTP, weer via Open-Meteo, daarna Wi-Fi uit.
//
// Tijd-conventie van Lumo: de systeemtijd is "naieve lokale tijd" (TZ = UTC,
// zoals het tijd-scherm hem zet). Na NTP zetten we dus UTC + offset.
// De RTC wordt NIET vanuit de task geschreven (I2C-bus gedeeld met touch en
// IMU): main ziet takeRtcSavePending() en schrijft hem zelf.
namespace net {

enum class State : uint8_t {
  NOT_CONFIGURED,   // nog geen netwerk opgeslagen
  IDLE,             // geconfigureerd, wacht op de volgende sync
  CONNECTING,       // sync bezig
  PORTAL,           // configuratie-portaal actief
};

struct Status {
  State    state;
  bool     last_ok;          // laatste sync gelukt
  time_t   last_sync;        // lokale tijd van de laatste geslaagde sync (0 = nooit)
  char     ssid[33];
  char     city[40];
  char     ap_name[20];      // portaal
  char     ap_pass[12];      // portaal
};

struct Weather {
  bool     valid;
  float    temp;             // graden C, nu
  float    tmin, tmax;       // vandaag
  int16_t  code;             // WMO weather code
  bool     is_day;
  time_t   updated;          // lokale tijd
};

void begin();

// Kopie van de huidige status / het laatste weer (thread-safe).
Status  status();
Weather weather();

// Teller die ophoogt bij elke wijziging van status of weer: om schermen
// alleen te hertekenen als er iets veranderde.
uint32_t version();

void startPortal();   // configuratie-portaal openen (vanuit het Wi-Fi-scherm)
void stopPortal();
void requestSync();   // zo snel mogelijk syncen (bv. "wifi sync" via serial)

// Radio-arbitrage met BLE (intern RAM): de net-task vraagt de radio aan
// voor een sync of het portaal; loop() zet BLE uit en geeft hem dan vrij.
// portalWanted(): de gebruiker vroeg het portaal (dan ook bij een
// verbonden app de radio afstaan).
bool radioWanted();
bool portalWanted();
void grantRadio();

// true (een keer) als de systeemtijd net via NTP gezet is: main schrijft
// dan de RTC.
bool takeRtcSavePending();

// Telefoon als gateway (#10): het weer (en de plaats) komt van de app via BLE.
void setWeatherFromApp(const Weather& w, const char* city);

}  // namespace net
