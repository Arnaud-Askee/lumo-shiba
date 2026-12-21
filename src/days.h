#pragma once

#include <Arduino.h>

// Berichten die een hele dag onder de ogen staan (#41), elk jaar op dezelfde
// datum. Alleen in NVS: persoonlijke datums en teksten horen niet in de code.
namespace days {

constexpr size_t MAX_ENTRIES = 6;
constexpr size_t MAX_TEXT    = 20;   // past op het ronde scherm in tekstgrootte 3

void begin();
bool set(uint8_t month, uint8_t day, const char* text);   // lege tekst = wissen
void clear();
bool get(size_t i, uint8_t& month, uint8_t& day, const char*& text);   // i-de ingevulde
void print();                                             // naar serial

// Bericht voor deze datum, of nullptr. Blijft geldig tot de volgende set().
const char* textFor(uint8_t month, uint8_t day);

}  // namespace days
