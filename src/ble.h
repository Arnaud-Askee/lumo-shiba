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
//
// De BLE-callbacks draaien in de NimBLE-task. Ze zetten alleen data klaar;
// toepassen (I2C, scherm, NVS) gebeurt in loop() via de take*()-functies.
namespace ble {

void begin();                       // naam "Lumo-XXXX", start adverteren
void end();                         // BLE helemaal uit (geeft ~90 KB intern RAM vrij)
bool active();
bool connected();

// Door loop() aangeleverde JSON (bij lezen / notify naar de app).
void publishInfo(const String& json);
void publishSettings(const String& json);   // notify als er een app luistert

// Van de app ontvangen, op te halen in loop(). true = er was iets.
bool takeSettings(String& json_out);
bool takeTime(uint32_t& local_epoch_out);
bool takeWeather(String& json_out);

}  // namespace ble
