#pragma once

#include <Arduino.h>

// Bluetooth Low Energy voor de Android-app (#10).
//
// GATT-service "Vulc" (UUID-basis 5b1a0000-6c75-4d6f-9e2a-8f3c1d2e4b70):
//   ...0001 INFO      read          JSON: fw, batterij, laden, foto's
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
//                                   0x01 met een extra byte slot 1..3 =
//                                   verrassing (#41) i.p.v. gewone foto
//   ...000A CTL       write/notify  foto's beheren, verrassingen, schatten (#38, #41)
//     app -> hond:  0x01                      lijst van foto's
//                   0x02 naam                 foto ophalen
//                   0x03 naam                 foto wissen
//                   0x04 naam                 foto tonen
//                   0x05 mask:u8              vrijgegeven verrassingen; stuurt de
//                                             app/het relais na elke verbinding
//                   0x06 maand dag tekst      bericht van de dag (leeg = wissen)
//                   0x07                      lijst van berichten
//     hond -> app:  0x10 id                   schat gevonden, zie Treasure
//                   0x81 i n size:u32 naam    een foto uit de lijst (n = 0: leeg)
//                   0x82 off:u32 data         stuk van een foto
//                   0x83 size:u32 naam        begin van een foto
//                   0x84 opdracht ok          resultaat
//                   0x87 i n maand dag tekst  een bericht (n = 0: geen)
//
// De BLE-callbacks draaien in de NimBLE-task. Ze zetten alleen data klaar;
// toepassen (I2C, scherm, NVS) gebeurt in loop() via de take*()-functies.
namespace ble {

void begin();                       // naam "Vulc-XXXX"
// Pas zichtbaar worden als ESP-SR geladen is (#36): de telefoon verbindt
// binnen een seconde opnieuw, en een verbinding midden in het laden kreeg geen
// geheugen meer ("BLE_INIT: Malloc failed"). Daarna antwoordde de GATT-server
// niet meer tot een herstart. Geldt ook voor latere begin()'s.
void allowAdvertising();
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
bool takePhoto(const uint8_t*& data, size_t& len, uint8_t& slot);
void photoDone();

// CTL: opdracht van de app (ruwe bytes), op te halen in loop().
constexpr size_t CTL_MAX = 64;
bool takeCtl(uint8_t* out, size_t& len);

// Notify op CTL. false = nu geen plaats (of niet verbonden): later opnieuw.
bool sendCtl(const uint8_t* data, size_t len);
size_t ctlPayload();     // hoeveel bytes er in een notify passen
void fastLink(bool on);  // korte connectie-interval tijdens een overdracht
bool ctlReady();         // de telefoon heeft op deze verbinding al iets gevraagd

}  // namespace ble
