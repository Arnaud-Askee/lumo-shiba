#pragma once

#include <Arduino_GFX_Library.h>
#include <stddef.h>

// Foto-module (#19): JPEG's uit LittleFS (/photos/*.jpg, 466x466) tonen.
// De foto's staan in data/photos/ (niet in git) en gaan naar de board met
//   pio run -t uploadfs
// Voorbereiden: tools/make_photo.ps1.
namespace photos {

// Mount LittleFS en lijst /photos/*.jpg (alfabetisch). Faalt stil: dan
// is count() 0 en toont het scherm "geen foto's".
void begin();

size_t count();

// Verandert bij elke wijziging van de lijst (scherm opnieuw tekenen).
uint32_t version();

// Verrassingen (#41): /photos/s1.jpg .. s3.jpg blijven onzichtbaar (lijst,
// aantal en gebruikt geheugen) tot de telefoon ze vrijgeeft. Bit 0 = s1. Alleen in
// RAM: welke gevonden zijn weet de telefoon, niet de hond.
constexpr uint8_t SURPRISES = 3;
void setUnlocked(uint8_t mask);

// Beheer via de app (#38). Namen zonder map, bv. "u0001.jpg"; ook de nog
// verborgen verrassingen.
struct Entry { char name[24]; uint32_t size; };
size_t allCount();
bool   entry(size_t i, Entry& out);
bool   remove(const char* name);
int    indexOf(const char* name);                    // index voor draw(), of -1
uint8_t* read(const char* name, size_t& len);        // PSRAM; zelf heap_caps_free()

// Geheugen voor foto's (LittleFS), in bytes. usedBytes() telt de nog
// verborgen verrassingen niet mee.
size_t totalBytes();
size_t usedBytes();

// Foto opslaan (via de app, BLE). Controleert de JPEG (max 466x466,
// veelvoud van 16) en de vrije ruimte. Geeft de index van de nieuwe foto
// of -1. slot 1..SURPRISES = verrassing (vervangt de vorige); geeft dan 0.
int add(const uint8_t* data, size_t len, uint8_t slot = 0);

// Decodeer foto `index` gecentreerd in gfx (meestal de canvas; die moet
// al gewist zijn). Geeft false als lezen of decoderen faalt.
bool draw(Arduino_GFX* gfx, size_t index);

// Een JPEG uit het geheugen (bv. de muziekhoes, #28) tekenen met de
// linkerbovenhoek op (x, y). Deelt de decoder met draw().
bool drawJpeg(Arduino_GFX* gfx, const uint8_t* data, size_t len, int x, int y);

}  // namespace photos
