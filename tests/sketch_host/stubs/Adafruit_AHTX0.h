#pragma once
#include "Arduino.h"
// Atrapa AHT20: domyslnie brak czujnika. Scenariusze (#82) wlaczaja czujnik i bledne odczyty.
inline bool g_ahtPresent = false, g_ahtBad = false;
inline float g_ahtTemp = 21.5f, g_ahtHum = 55.0f;
struct sensors_event_t { float temperature = 0; float relative_humidity = 0; };
struct Adafruit_AHTX0 {
  bool begin() { return g_ahtPresent; }
  bool getEvent(sensors_event_t* h, sensors_event_t* t) {
    if (!g_ahtPresent || g_ahtBad) return false;   // pola zostaja wyzerowane: szkic wykrywa niewypelniony odczyt
    h->relative_humidity = g_ahtHum; t->temperature = g_ahtTemp;
    return true;
  }
};
