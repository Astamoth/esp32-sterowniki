#pragma once
// Automatyka pompy obiegowej kolektora (ticket #57), bez zaleznosci od Arduino: testowana na komputerze.
//
// Dwa etapy decyzji w trybie AUTO:
//  1. Start od naslonecznienia (panel PV + INA219): flaga "slonce" wlacza sie, gdy W/m2 >= sunStartWm2
//     nieprzerwanie przez sunConfirmMs; gasnie ponizej sunStartWm2 - sunHystWm2.
//  2. Kontynuacja od dT (za - przed kolektorem): po starcie przeplukanie (flushMs, dT ignorowane),
//     potem dT < dtMinTenths nieprzerwanie przez dtStopConfirmMs = stop i blokada startu
//     (lockoutMs[0..2], kolejne nieudane starty wydluzaja blokade, dalej ostatnia wartosc).
//     Licznik blokad wraca do zera po udanej pracy (goodRunMs po przeplukaniu bez zatrzymania) i po zmianie trybu.
//  - Brak dT (awaria DS18B20) w trakcie pracy: decyduje tylko flaga "slonce" (stop bez blokady, gdy zgasnie).
//  - Brak PV (awaria INA219): pompa nie startuje (stan NO_PV); pracujaca pompa dalej zalezy od dT.
//  - Naslonecznienie nie zatrzymuje pracujacej pompy, gdy dT jest dobre (wieczorem zatrzymuje ja spadek dT).
// Tryby RECZNIE ON / RECZNIE OFF zastepuja automatyke. Wejscie w AUTO: pompa ON = przeplukanie i dT
// (jak swiezy start), pompa OFF = czekanie na slonce; blokada kasowana.
// Po resecie: begin() z pompa przywrocona z RTC (ON -> przeplukanie, OFF -> czekanie). Blokada tylko w RAM.
// setParams() (#92): nowe progi z HA w trakcie pracy, bez zmiany stanu (tryb, stan, blokada i jej czas zostaja);
// trwajace przeplukanie, potwierdzenie slonca i odliczanie niskiego dT licza sie dalej od swojego poczatku.
// dT w dziesiatych czesciach K (0,5 K = 5), naslonecznienie w W/m2, czas w ms (roznice odporne na przepelnienie).
#include <stdint.h>

enum class SolarMode : uint8_t { Auto = 0, ManualOn, ManualOff };
enum class SolarState : uint8_t { Wait = 0, NoPv, Flush, Run, Lockout, ManualOn, ManualOff };

inline const char* solarModeText(SolarMode m) {
  switch (m) {
    case SolarMode::ManualOn:  return "reczne ON";
    case SolarMode::ManualOff: return "reczne OFF";
    default:                   return "auto";
  }
}

inline const char* solarStateText(SolarState s) {
  switch (s) {
    case SolarState::NoPv:      return "BRAK_PV";
    case SolarState::Flush:     return "PRZEPLUKANIE";
    case SolarState::Run:       return "PRACA";
    case SolarState::Lockout:   return "BLOKADA";
    case SolarState::ManualOn:  return "RECZNIE_ON";
    case SolarState::ManualOff: return "RECZNIE_OFF";
    default:                    return "CZEKA";
  }
}

struct SolarParams {
  int32_t sunStartWm2 = 300;
  int32_t sunHystWm2 = 100;
  uint32_t sunConfirmMs = 120000UL;
  uint32_t flushMs = 180000UL;
  int32_t dtMinTenths = 5;
  uint32_t dtStopConfirmMs = 180000UL;
  uint32_t goodRunMs = 1200000UL;
  uint32_t lockoutMs[3] = { 600000UL, 1200000UL, 2400000UL };
};

struct SolarInput {
  bool havePv = false;      // wazny odczyt INA219
  int32_t wm2 = 0;
  bool haveDt = false;      // oba DS18B20 wazne
  int32_t dtTenths = 0;     // za - przed
};

class PoolSolarLogic {
 public:
  // pumpOn = stan pompy po restorePumpsAfterReset(); tryb po resecie zawsze AUTO.
  void begin(const SolarParams& p, bool pumpOn, uint32_t now) {
    _p = p;
    _mode = SolarMode::Auto;
    _sun = false; _sunAbove = false; _sunAboveSince = now;
    _level = 0;
    enterAuto(pumpOn, now);
  }

  // Nowe parametry (#92) dzialaja od nastepnego update(); stan automatyki bez zmian.
  void setParams(const SolarParams& p) { _p = p; }
  const SolarParams& params() const { return _p; }

  // Zmiana trybu; pumpOn = aktualny stan przekaznika.
  void setMode(SolarMode m, bool pumpOn, uint32_t now) {
    _mode = m;
    _level = 0;
    if (m == SolarMode::ManualOn) { _state = SolarState::ManualOn; _pump = true; }
    else if (m == SolarMode::ManualOff) { _state = SolarState::ManualOff; _pump = false; }
    else enterAuto(pumpOn, now);
  }

  void update(uint32_t now, const SolarInput& in) {
    updateSun(now, in);
    if (_mode != SolarMode::Auto) return;

    if (_state == SolarState::Lockout && now - _since >= _lockDur) _state = SolarState::Wait;

    if (_state == SolarState::Wait || _state == SolarState::NoPv) {
      _pump = false;
      if (!in.havePv) { _state = SolarState::NoPv; return; }
      _state = SolarState::Wait;
      if (_sun) startFlush(now);
      return;
    }
    if (_state == SolarState::Flush && now - _since >= _p.flushMs) {
      _state = SolarState::Run; _since = now; _lowActive = false; _goodDone = false;   // ocena od razu po przeplukaniu
    }
    if (_state == SolarState::Run) evaluateRun(now, in);
  }

  bool pumpOn() const { return _pump; }
  SolarMode mode() const { return _mode; }
  SolarState state() const { return _state; }
  bool sun() const { return _sun; }
  uint8_t lockoutLevel() const { return _level; }
  uint32_t lockoutRemainingMs(uint32_t now) const {
    if (_state != SolarState::Lockout) return 0;
    uint32_t el = now - _since;
    return el >= _lockDur ? 0 : _lockDur - el;
  }

 private:
  void enterAuto(bool pumpOn, uint32_t now) {
    if (pumpOn) startFlush(now);
    else { _state = SolarState::Wait; _pump = false; }
  }

  void startFlush(uint32_t now) { _state = SolarState::Flush; _since = now; _pump = true; }

  void updateSun(uint32_t now, const SolarInput& in) {
    if (!in.havePv) { _sun = false; _sunAbove = false; return; }
    if (in.wm2 >= _p.sunStartWm2) {
      if (!_sunAbove) { _sunAbove = true; _sunAboveSince = now; }
      if (now - _sunAboveSince >= _p.sunConfirmMs) _sun = true;
    } else {
      _sunAbove = false;
      if (in.wm2 < _p.sunStartWm2 - _p.sunHystWm2) _sun = false;
    }
  }

  void evaluateRun(uint32_t now, const SolarInput& in) {
    if (!_goodDone && now - _since >= _p.goodRunMs) { _goodDone = true; _level = 0; }
    if (!in.haveDt) {
      _lowActive = false;
      if (!_sun) { _state = SolarState::Wait; _pump = false; }   // praca tylko od slonca, stop bez blokady
      return;
    }
    if (in.dtTenths < _p.dtMinTenths) {
      if (!_lowActive) { _lowActive = true; _lowSince = now; }
      if (now - _lowSince >= _p.dtStopConfirmMs) stopWithLockout(now);
    } else {
      _lowActive = false;
    }
  }

  void stopWithLockout(uint32_t now) {
    _lockDur = _p.lockoutMs[_level < 2 ? _level : 2];
    if (_level < 2) _level++;
    _state = SolarState::Lockout;
    _since = now;
    _pump = false;
    _lowActive = false;
  }

  SolarParams _p;
  SolarMode _mode = SolarMode::Auto;
  SolarState _state = SolarState::Wait;
  bool _pump = false;
  bool _sun = false, _sunAbove = false;
  uint32_t _sunAboveSince = 0;
  uint32_t _since = 0;          // poczatek biezacego stanu (przeplukanie / praca / blokada)
  uint32_t _lockDur = 0;
  uint8_t _level = 0;           // ile blokad z rzedu (0..2)
  bool _lowActive = false;
  uint32_t _lowSince = 0;
  bool _goodDone = false;
};
