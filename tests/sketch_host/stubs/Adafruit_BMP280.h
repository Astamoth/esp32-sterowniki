#pragma once
#include "Arduino.h"
// Atrapa BMP280: domyslnie brak czujnika. Scenariusze (#82) wlaczaja czujnik i bledne odczyty.
inline bool g_bmpPresent = false, g_bmpBad = false;
inline float g_bmpPa = 101320.0f;
struct Adafruit_BMP280 {
  bool begin(uint8_t = 0x77) { return g_bmpPresent; }
  float readPressure() { return (g_bmpPresent && !g_bmpBad) ? g_bmpPa : NAN; }
};
