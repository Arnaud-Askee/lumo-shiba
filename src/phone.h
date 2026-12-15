#pragma once

#include <Arduino.h>
#include <time.h>

// Gegevens die de telefoon-app via BLE doorgeeft (#23, #28): agenda,
// mails en de muziek die op de telefoon speelt. Alleen in RAM, nooit in
// de seriele log (privacy): de log meldt alleen aantallen.
namespace phone {

constexpr size_t MAX_EVENTS = 5;

struct Event {
  time_t start;        // lokale tijd (naief, zoals TIME)
  time_t end;
  bool   all_day;
  char   title[40];    // ASCII, al ingekort door de app
};

struct Agenda {
  bool    valid;
  uint8_t count;
  Event   ev[MAX_EVENTS];
};

struct Mail {
  bool     valid;
  uint16_t unread;     // aantal mail-meldingen op de telefoon
  char     from[32];
  char     subject[48];
  uint32_t id;         // verandert bij een nieuwe mail
};

struct Media {
  bool     valid;
  bool     playing;
  char     title[48];
  char     artist[48];
  uint32_t art_id;     // 0 = geen hoes; anders id van de JPEG op ART
};

// JSON van de app toepassen. Geven true als er iets zichtbaars veranderde.
bool applyAgenda(const String& json);
// new_mail: er kwam een mail bij (id veranderd en aantal niet gedaald).
bool applyNotif(const String& json, bool& new_mail);
// track_started: nieuw nummer of hervat na pauze.
bool applyMedia(const String& json, bool& track_started);

const Agenda& agenda();
const Mail&   mail();
const Media&  media();

// Teller die ophoogt bij elke wijziging (scherm opnieuw tekenen).
uint32_t version();

// Hoes: laatst ontvangen JPEG (zie ble::takeArt).
void setArt(const uint8_t* data, size_t len, uint32_t id);
bool hasArt();   // er is een hoes en die hoort bij het huidige nummer
const uint8_t* artData();
size_t artLen();

}  // namespace phone
