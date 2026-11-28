#pragma once
// Podswietlenie ekranu CO sterowane czujnikiem obecnosci (LD2410B, wyjscie OUT), ticket #54.
// Logika bez sprzetu (testy na komputerze). Zasada: podswietlenie WLACZONE na starcie i tak dlugo, az czujnik choc raz da stan wysoki
// (brak czujnika albo przerwany przewod nie gasi ekranu); potem gasnie po offDelayMs ciaglego braku obecnosci.
#include <stdint.h>

class PresenceBacklight {
 public:
  uint32_t offDelayMs = 10000UL;   // brak obecnosci przez tyle = gasimy

  void begin(uint32_t now) { _on = true; _seen = false; _lastHigh = now; }

  // outHigh = stan wyjscia OUT (HIGH = obecnosc). Zwraca, czy podswietlenie ma byc wlaczone.
  bool update(uint32_t now, bool outHigh) {
    if (outHigh) { _seen = true; _lastHigh = now; _on = true; }
    else if (_seen && (uint32_t)(now - _lastHigh) >= offDelayMs) _on = false;
    return _on;
  }
  bool on() const { return _on; }
  bool presenceSeen() const { return _seen; }

 private:
  bool _on = true, _seen = false;
  uint32_t _lastHigh = 0;
};
