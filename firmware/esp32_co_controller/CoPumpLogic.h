#pragma once
// Logika pompy CO (bez zaleznosci od Arduino: testowana na komputerze).
// Kolejnosc regul (pierwsza spelniona wygrywa):
//   1 awaria czujnika zasilania -> ON (SENSOR_FAIL)      5 temp > nastawa - histereza i pompa pracuje -> ON (TEMPERATURE)
//   2 reczne wlaczenie          -> ON (MANUAL)           6 pompa pracuje krocej niz minRun -> ON (MIN_RUN)
//   3 ochrona przed zakleszczeniem trwa -> ON (ANTI_SEIZE)  7 inaczej OFF
//   4 temp >= nastawa           -> ON (TEMPERATURE)
// Brak waznego odczytu (np. zaraz po restarcie) = pompa OFF, dopoki nie ma odczytu albo awarii czujnika.
// OVERHEAT (>= 80 C) NIE jest powodem pracy pompy, tylko flaga dla "Problem sterownika".
// Temperatury w dziesiatych czesciach stopnia (30,5 C = 305), czas w ms.
#include <stdint.h>

enum class CoReason : uint8_t { Off = 0, SensorFail, Manual, AntiSeize, Temperature, MinRun };

inline const char* coReasonText(CoReason r) {
  switch (r) {
    case CoReason::SensorFail:  return "SENSOR_FAIL";
    case CoReason::Manual:      return "MANUAL";
    case CoReason::AntiSeize:   return "ANTI_SEIZE";
    case CoReason::Temperature: return "TEMPERATURE";
    case CoReason::MinRun:      return "MIN_RUN";
    default:                    return "OFF";
  }
}

struct CoLogicParams {
  int32_t hysteresisTenths = 20;          // 2 K
  uint32_t minRunMs = 60000UL;            // minimalny czas pracy
  int32_t overheatOnTenths = 800;         // 80 C: flaga przegrzania
  int32_t overheatOffTenths = 780;        // gasnie ponizej 78 C (histereza flagi)
  uint32_t antiSeizeAfterS = 7UL * 86400UL;   // 7 dob bez pracy pompy (liczy sie tylko czas zasilania)
  uint32_t antiSeizeRunMs = 60000UL;      // czas ochrony przed zakleszczeniem
};

struct CoLogicInput {
  bool sensorFail = false;      // 3 kolejne nieudane odczyty czujnika zasilania
  bool haveTemp = false;        // jest wazny odczyt
  int32_t tempTenths = 0;
  bool manual = false;
  int32_t setpointTenths = 300;
};

class CoPumpLogic {
 public:
  void begin(const CoLogicParams& p, uint32_t idleSecondsLoaded, uint32_t now) {
    _p = p; _idleS = idleSecondsLoaded; _idleRemMs = 0; _last = now;
    _on = false; _reason = CoReason::Off; _over = false; _as = false; _onSince = now; _asStart = now;
  }

  void update(uint32_t now, const CoLogicInput& in) {
    uint32_t dt = now - _last;
    _last = now;
    if (!_on) {                                   // czas bezczynnosci liczymy tylko, gdy pompa stoi
      _idleRemMs += dt;
      while (_idleRemMs >= 1000) { _idleRemMs -= 1000; if (_idleS < 0xFFFFFFFFUL) _idleS++; }
    }
    // flaga przegrzania z histereza; bez waznego odczytu gasnie
    if (in.haveTemp && !in.sensorFail) {
      if (in.tempTenths >= _p.overheatOnTenths) _over = true;
      else if (in.tempTenths < _p.overheatOffTenths) _over = false;
    } else {
      _over = false;
    }
    if (_as && (uint32_t)(now - _asStart) >= _p.antiSeizeRunMs) _as = false;

    bool want = false;
    CoReason r = CoReason::Off;
    if (in.sensorFail) { want = true; r = CoReason::SensorFail; }
    else if (in.manual) { want = true; r = CoReason::Manual; }
    else if (_as) { want = true; r = CoReason::AntiSeize; }
    else if (!in.haveTemp) { want = false; r = CoReason::Off; }
    else if (in.tempTenths >= in.setpointTenths) { want = true; r = CoReason::Temperature; }
    else if (_on && in.tempTenths > in.setpointTenths - _p.hysteresisTenths) { want = true; r = CoReason::Temperature; }
    else if (_on && (uint32_t)(now - _onSince) < _p.minRunMs) { want = true; r = CoReason::MinRun; }
    else if (!_on && _idleS >= _p.antiSeizeAfterS) {   // pompa stoi za dlugo: krotkie uruchomienie
      _as = true; _asStart = now; want = true; r = CoReason::AntiSeize;
    }

    if (want && !_on) _onSince = now;
    _on = want;
    _reason = r;
    if (_on) { _idleS = 0; _idleRemMs = 0; }      // kazda praca pompy zeruje licznik bezczynnosci
  }

  bool pumpOn() const { return _on; }
  CoReason reason() const { return _reason; }
  bool overheat() const { return _over; }
  uint32_t idleSeconds() const { return _idleS; }

 private:
  CoLogicParams _p;
  uint32_t _idleS = 0, _idleRemMs = 0, _last = 0, _onSince = 0, _asStart = 0;
  bool _on = false, _over = false, _as = false;
  CoReason _reason = CoReason::Off;
};
