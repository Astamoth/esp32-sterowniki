#pragma once
// Atrapa czujnika ultradzwiekowego dla szkicu szamba (tests/sketch_host): echo ok. 85 cm z szumem +-1 cm,
// co 7. strzal bez echa i co 11. odbicie od sciany wlazu (35 cm). Wynik bloku: ok. 85 cm (filtr odrzuca odstajace).
// g_szNoEcho = true: czujnik odlaczony (brak echa) - scenariusz awarii w driver_szambo.cpp.
#include <stdint.h>
inline bool g_szNoEcho = false;
inline unsigned long pulseIn(int, int, unsigned long = 1000000UL) {
  static uint32_t n = 0;
  n++;
  if (g_szNoEcho) return 0;
  if (n % 7 == 0) return 0;
  if (n % 11 == 0) return 2041;              // ok. 35 cm
  return 4956 + (long)(n % 3) * 58 - 58;     // ok. 85 cm +-1 cm
}
