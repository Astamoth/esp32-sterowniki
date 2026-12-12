#pragma once
// Podswietlenie ekranu CO sterowane czujnikiem obecnosci (LD2410B, wyjscie OUT), tickety #54, #89.
// Logika bez sprzetu (testy na komputerze). Zasady (#89):
//  - czujnik steruje od startu: start liczy sie jak chwila obecnosci, wiec po restarcie bez ruchu ekran gasnie po offDelayMs
//    (po zaniku zasilania pod nieobecnosc domownikow ekran nie swieci bez konca);
//  - override (przelacznik "Podswietlenie ekranu CO" w HA): ON = swieci zawsze; licznik braku obecnosci liczy dalej niezaleznie,
//    wiec po OFF ekran gasnie od razu, jesli od ostatniej obecnosci minelo offDelayMs.
// Awarii LD2410B nie da sie wykryc (#78): przy martwym czujniku obejscie to override ON.
#include <stdint.h>

class PresenceBacklight {
 public:
  uint32_t offDelayMs = 5000UL;    // brak obecnosci przez tyle = gasimy (szkic ustawia BACKLIGHT_OFF_DELAY_MS)

  void begin(uint32_t now) { _lastHigh = now; _presenceOn = true; }

  // outHigh = stan wyjscia OUT (HIGH = obecnosc), forceOn = override. Zwraca, czy podswietlenie ma byc wlaczone.
  bool update(uint32_t now, bool outHigh, bool forceOn) {
    if (outHigh) { _lastHigh = now; _presenceOn = true; }
    else if (_presenceOn && (uint32_t)(now - _lastHigh) >= offDelayMs) _presenceOn = false;   // flaga: bez przekrecenia po 49 dniach
    return forceOn || _presenceOn;
  }
  bool presenceOn() const { return _presenceOn; }

 private:
  bool _presenceOn = true;
  uint32_t _lastHigh = 0;
};
