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

// Geheugen voor foto's (LittleFS), in bytes.
size_t totalBytes();
size_t usedBytes();

// Foto opslaan (via de app, BLE). Controleert de JPEG (max 466x466,
// veelvoud van 16) en de vrije ruimte. Geeft de index van de nieuwe foto
// of -1.
int add(const uint8_t* data, size_t len);

// Decodeer foto `index` gecentreerd in gfx (meestal de canvas; die moet
// al gewist zijn). Geeft false als lezen of decoderen faalt.
bool draw(Arduino_GFX* gfx, size_t index);

// Een JPEG uit het geheugen (bv. de muziekhoes, #28) tekenen met de
// linkerbovenhoek op (x, y). Deelt de decoder met draw().
bool drawJpeg(Arduino_GFX* gfx, const uint8_t* data, size_t len, int x, int y);

}  // namespace photos
