#pragma once
// Uplyw czasu z millis() (1.7.0, #82 R-1): jedno miejsce dla pulapek z #71 i #82 B-1.
//
// Zasady:
//  - Czas zawsze w uint32_t. Zwykla roznica bez znaku (now - since) jest poprawna, gdy "since" nigdy nie jest pozniejsze
//    niz "now" (wtedy dziala tez przez przepelnienie millis()); tak licza szkice.
//  - Ze znakiem (funkcje nizej) tylko wtedy, gdy znacznik moze byc "z przyszlosci" w tym samym obiegu: szkic podaje "now"
//    z poczatku loop(), a znacznik ustawilo pozniej polecenie MQTT albo flush() z millis(). Znacznik pozniejszy niz now
//    = czas jeszcze nie minal (wiek 0).
//  - Roznica ze znakiem jest jednoznaczna tylko do ok. 24,8 dnia. Znacznik, ktory moze stac dluzej (ostatni zapis licznika,
//    ostatni blad, ostatnia dana), trzeba w kazdym obiegu dociagac przez ccHoldAge(): po CC_TIME_HOLD_MS (ok. 12,4 dnia)
//    przestaje sie starzec. Okresy porownywane z takim znacznikiem musza byc krotsze niz CC_TIME_HOLD_MS.
#include <stdint.h>

static const uint32_t CC_TIME_HOLD_MS = 0x40000000UL;   // 2^30 ms, ok. 12,4 dnia

// Wiek znacznika w ms; znacznik pozniejszy niz now (ten sam obieg) = 0.
inline uint32_t ccAgeMs(uint32_t now, uint32_t since) {
  int32_t d = (int32_t)(now - since);
  return d < 0 ? 0 : (uint32_t)d;
}

// Minelo co najmniej ms od znacznika (znacznik z przyszlosci: nie minelo, takze dla ms = 0).
inline bool ccElapsed(uint32_t now, uint32_t since, uint32_t ms) {
  int32_t d = (int32_t)(now - since);
  return d >= 0 && (uint32_t)d >= ms;
}

// Znacznik starszy niz CC_TIME_HOLD_MS przesuwa sie tak, by mial dokladnie CC_TIME_HOLD_MS (wywolywac w kazdym obiegu).
inline void ccHoldAge(uint32_t now, uint32_t& since) {
  if ((int32_t)(now - since) > (int32_t)CC_TIME_HOLD_MS) since = now - CC_TIME_HOLD_MS;
}
