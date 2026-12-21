#pragma once

#include <Arduino_GFX_Library.h>
#include <stdint.h>

// Animaties over het hele scherm (466x466), opgebouwd uit eenvoudige vormen.
// Alle functies tekenen alleen een frame; tijd en verloop beheert main.cpp.
namespace scenes {

// "Pipi" (#42): shiba staat te wachten voor een bezette wc.
void drawPipi(Arduino_GFX* g, uint32_t t);

// "Assis" (#43): shiba gaat zitten en wacht. eat_ms = ms sinds het laatste
// snoepje is gegeven, of -1 als hij niet eet.
constexpr int32_t TREAT_FLY_MS = 360;    // snoepje vliegt naar zijn bek
constexpr int32_t TREAT_MS     = 1500;   // vliegen + opeten
void drawSit(Arduino_GFX* g, uint32_t t, int32_t eat_ms);

// Ondersteboven (#41): misselijke groene kop, zoals de emoji.
void drawSick(Arduino_GFX* g, uint32_t t);

// Kerstboompje onder de ogen (#44). (cx, top) = punt van de ster; past in
// TREE_W x TREE_H rond cx. De lampjes wisselen elke TREE_BLINK_MS.
constexpr int16_t  TREE_W        = 104;
constexpr int16_t  TREE_H        = 112;
constexpr uint32_t TREE_BLINK_MS = 600;
void drawTree(Arduino_GFX* g, int16_t cx, int16_t top, uint32_t t);

// #48 (scenes2.cpp). Duur beheert main.cpp.
void drawKiss(Arduino_GFX* g, uint32_t t);
void drawSleep(Arduino_GFX* g, uint32_t t);
void drawCoffee(Arduino_GFX* g, uint32_t t);
void drawDance(Arduino_GFX* g, uint32_t t);
void drawKibble(Arduino_GFX* g, uint32_t t);
void drawFox(Arduino_GFX* g, uint32_t t);                 // #49: haalt zijn knuffel
void drawDizzy(Arduino_GFX* g, uint32_t t);
void drawPeek(Arduino_GFX* g, uint32_t t, bool hidden);   // hidden: hand nog op het scherm
void drawSneeze(Arduino_GFX* g, uint32_t t);              // bovenop de ogen

}  // namespace scenes
