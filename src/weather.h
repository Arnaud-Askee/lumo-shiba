#pragma once

#include <stdint.h>
#include <time.h>

// Weer (#21): komt via Bluetooth van de telefoon (app of relais). Wi-Fi is
// weggehaald (#39); de telefoon is de enige gateway. Alles loopt in loop().
namespace weather {

struct Weather {
  bool    valid;
  float   temp;         // graden C, nu
  float   tmin, tmax;   // vandaag
  int16_t code;         // WMO weather code
  bool    is_day;
  time_t  updated;      // lokale tijd
  char    city[40];
};

const Weather& get();
void set(const Weather& w, const char* city);   // zet ook `updated`
uint32_t version();   // telt op bij elke wijziging (scherm hertekenen)

}  // namespace weather
