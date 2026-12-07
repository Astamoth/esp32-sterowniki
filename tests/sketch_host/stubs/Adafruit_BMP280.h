#pragma once
#include "Arduino.h"
struct Adafruit_BMP280 {
  bool begin(uint8_t = 0x77) { return false; }   // brak czujnika
  float readPressure() { return NAN; }
};
