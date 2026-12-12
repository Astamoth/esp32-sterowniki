#pragma once
// 1.3.0: odczyt liczby z cudzego tematu MQTT (np. temperatura z innego sterownika) z kontrola swiezosci.
// Uzycie: wartosc.onPayload(payload, length, now) w hooku CcMqttSession::onExternal(); wartosc.valid(now) przy odczycie.
// "Brak danych" gdy: nie przyszla jeszcze zadna poprawna liczba, payload to nie liczba ("unknown", "unavailable", pusty),
// dane starsze niz staleMs albo zrodlo jest offline (setSourceOnline(false), np. z tematu dostepnosci).
#include "CcConfig.h"
#include "CcMqttSession.h"
#include "CcTime.h"

class CcRemoteValue {
 public:
  explicit CcRemoteValue(uint32_t staleMs = 120000UL) : _staleMs(staleMs) {}

  void setStaleMs(uint32_t ms) { _staleMs = ms; }

  // Zwraca true, gdy payload byl poprawna liczba.
  bool onPayload(const uint8_t* payload, unsigned int length, uint32_t now) {
    float v = 0;
    if (!CcMqttSession::parseNumber(payload, length, v)) { _valid = false; return false; }
    _value = v;
    _lastMs = now;
    _valid = true;
    return true;
  }

  // Dostepnosc zrodla (np. "online"/"offline" z tematu statusu). Offline = brak danych do czasu nowej liczby.
  void setSourceOnline(bool online) {
    _online = online;
    if (!online) _valid = false;
  }

  bool valid(uint32_t now) const { return _valid && _online && age(now) <= _staleMs; }
  float value() const { return _value; }
  uint32_t ageMs(uint32_t now) const { return _valid ? age(now) : 0xFFFFFFFFUL; }

 private:
  // Wiek w ms; gdy odczyt przyszedl juz PO chwili "now" (czas pobrany na poczatku obiegu loop()), wiek = 0.
  // #82: znacznik dociagany (CcTime.h), inaczej po ok. 24,8 dnia bez danych wiek wracalby do 0 i stara wartosc
  // znow bylaby "wazna". Wiek rosnie najwyzej do CC_TIME_HOLD_MS (ok. 12,4 dnia); staleMs musi byc krotsze.
  uint32_t age(uint32_t now) const { ccHoldAge(now, _lastMs); return ccAgeMs(now, _lastMs); }
  float _value = 0;
  mutable uint32_t _lastMs = 0;
  uint32_t _staleMs;
  bool _valid = false;
  bool _online = true;
};
