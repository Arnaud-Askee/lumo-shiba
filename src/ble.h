#pragma once

#include <Arduino.h>

// Bluetooth Low Energy voor de Android-app (#10).
//
// GATT-service "Lumo" (UUID-basis 5b1a0000-6c75-4d6f-9e2a-8f3c1d2e4b70):
//   ...0001 INFO      read          JSON: fw, batterij, laden, foto's, wifi
//   ...0002 SETTINGS  read/write/notify  JSON: eye_color (RGB565), volume
//                                   0-100, lang (fr/en/nl/es), orientation
//                                   0-3, brightness 20-255
//   ...0003 TIME      write         uint32 LE: lokale tijd (Unix, naief)
//   ...0004 WEATHER   write         JSON: temp, tmin, tmax, code (WMO),
//                                   is_day, city -- de app is de gateway
//   ...0005 AGENDA    write         JSON: {"ev":[{s,e,a,t}]} komende afspraken
//                                   (#23), s/e lokale tijd, a = hele dag
//   ...0006 NOTIF     write         JSON: {n, from, subj, id} mails (#23)
//   ...0007 MEDIA     write         JSON: {playing, title, artist, art}
//                                   muziek op de telefoon (#28)
//   ...0008 ART       write         hoes als JPEG, in stukken (#28):
//                                   0x01 id:u32 size:u32 = start
//                                   0x02 offset:u32 data... = data
//                                   0x03 id:u32 = klaar
//   ...0009 PHOTO     write         foto toevoegen aan het geheugen (JPEG),
//                                   zelfde stukken als ART maar zonder id:
//                                   0x01 size:u32 / 0x02 offset:u32 data /
//                                   0x03 = klaar. Resultaat in INFO
//                                   (up_n telt op, up_ok), plus fs_total
//                                   en fs_used in bytes.
//
// De BLE-callbacks draaien in de NimBLE-task. Ze zetten alleen data klaar;
// toepassen (I2C, scherm, NVS) gebeurt in loop() via de take*()-functies.
namespace ble {

void begin();                       // naam "Lumo-XXXX"
// Pas zichtbaar worden als ESP-SR geladen is (#36): de telefoon verbindt
// binnen een seconde opnieuw, en een verbinding midden in het laden kreeg geen
// geheugen meer ("BLE_INIT: Malloc failed"). Daarna antwoordde de GATT-server
// niet meer tot een herstart. Geldt ook voor latere begin()'s.
void allowAdvertising();
void end();                         // BLE helemaal uit (geeft ~90 KB intern RAM vrij)
bool active();
bool connected();

// Waakhond: zonder verbinding moet de chien adverteren. Zo niet, opnieuw
// starten (en loggen). Uit loop() aanroepen, af en toe.
void keepAdvertising();
void printDiag();

// Door loop() aangeleverde JSON (bij lezen / notify naar de app).
void publishInfo(const String& json);
void publishSettings(const String& json);   // notify als er een app luistert

// Van de app ontvangen, op te halen in loop(). true = er was iets.
bool takeSettings(String& json_out);
bool takeTime(uint32_t& local_epoch_out);
bool takeWeather(String& json_out);
bool takeAgenda(String& json_out);
bool takeNotif(String& json_out);
bool takeMedia(String& json_out);

// Laatst volledig ontvangen hoes (JPEG in PSRAM). De buffer blijft geldig
// tot de volgende takeArt() die true geeft.
bool takeArt(const uint8_t*& data, size_t& len, uint32_t& id);

// Volledig ontvangen foto (JPEG in PSRAM). Na verwerken photoDone()
// aanroepen: pas dan wordt een volgende upload aangenomen.
bool takePhoto(const uint8_t*& data, size_t& len);
void photoDone();

}  // namespace ble
