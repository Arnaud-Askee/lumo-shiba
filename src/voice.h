#pragma once

#include <stdint.h>

// Spraakherkenning (#16) met ESP-SR (Espressif): MultiNet7 (Engels) draait
// continu in commando-modus, zonder wake word. Woorden worden als tekst
// opgegeven (geen training); alles gebeurt op de chip, zonder internet.
// Vereist de partitietabel esp_sr_16.csv en een eenmalige flash van het
// model:  pio run -t uploadmodel
namespace voice {

enum class Command : int8_t {
  NONE  = -1,
  VULK  = 0,   // de naam van de hond
  STICK = 1,   // botten-animatie
  PHOTOS  = 2, // "photos"  -> foto-scherm
  CLOCK   = 3, // "heure"   -> klok
  WEATHER = 4, // "meteo"   -> weer
  HUG     = 5, // "calin"   -> regen van hartjes (#25)
  WALK    = 6, // "balade"  -> shiba wandelt over een pad (#26)
  SCREAM  = 7, // "chouchoute" -> shiba-kop zoals de emoji 😱 (#29)
  PIPI    = 8, // "pipi"    -> shiba voor de bezette wc (#42)
  SIT     = 9, // "assis"   -> zit en wacht op snoepjes (#43)
  CHEESE  = 10, // "fromage" -> stukken kaas draaien rond zijn kop (#46)
  KISS    = 11, // "bisou"   -> kus op het scherm (#48)
  SLEEP   = 12, // "dodo"    -> gaapt en valt in slaap (#48)
  COFFEE  = 13, // "cafe"    -> drinkt koffie, klaarwakker (#48)
  DANCE   = 14, // "danse"   -> danst (#48)
  KIBBLE  = 15, // "croquette" -> eet zijn bak leeg (#48)
  FOX     = 16, // "renard"  -> haalt zijn knuffelvos (#49)
};

// Start op de achtergrond zodra de audio-codecs klaar zijn. Mislukt ESP-SR
// (bv. geen model in flash), dan valt het terug op alleen klap-detectie.
void begin();

// Laatst herkend commando (een keer), of NONE.
Command take();

bool running();
bool settled();   // laden klaar (gelukt of mislukt): het geheugen is weer rustig

// Diagnose naar serial (commando "voice").
void printStatus();

// Diagnose: 3 s ruwe mic-opname als base64 naar serial (commando "rec").
void record();

}  // namespace voice
