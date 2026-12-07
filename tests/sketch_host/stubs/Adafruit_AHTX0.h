#pragma once
#include "Arduino.h"
struct sensors_event_t { float temperature = 0; float relative_humidity = 0; };
struct Adafruit_AHTX0 {
  bool begin() { return false; }   // brak czujnika
  bool getEvent(sensors_event_t*, sensors_event_t*) { return false; }
};
