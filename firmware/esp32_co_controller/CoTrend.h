#pragma once
// Trend temperatury zasilania CO (ticket #52): nachylenie prostej dopasowanej metoda najmniejszych kwadratow do probek z ostatnich 5 minut.
// Wynik w C/min. Logika bez sprzetu (testy na komputerze). NIE steruje pompa: tylko encja HA i kolor cyfr na ekranie.
#include <stdint.h>

class TrendCalc {
 public:
  static constexpr int kMaxSamples = 64;
  uint32_t windowMs = 300000UL;      // okno: 5 min
  uint32_t maxGapMs = 45000UL;       // przerwa miedzy probkami dluzsza niz to = zerowanie (nie liczymy trendu przez dziure)
  uint32_t minSpanMs = 180000UL;     // trend wazny po zapelnieniu okna w >= 60% (3 min)
  uint8_t minSamples = 36;           // i po co najmniej tylu probkach (60% z 60)

  void reset() { _head = 0; _count = 0; _slopePerMin = 0.0f; _valid = false; }

  // Dodaj probke (nowy wazny odczyt). now = millis().
  void addSample(uint32_t now, float tempC) {
    if (_count > 0 && (uint32_t)(now - _t[last()]) > maxGapMs) reset();
    if (_count == kMaxSamples) pop();
    _t[(_head + _count) % kMaxSamples] = now;
    _v[(_head + _count) % kMaxSamples] = tempC;
    _count++;
    while (_count > 0 && (uint32_t)(now - _t[_head]) > windowMs) pop();
    compute(now);
  }

  bool valid() const { return _valid; }
  float perMin() const { return _valid ? _slopePerMin : 0.0f; }   // C/min (dodatni = rosnie)
  int samples() const { return _count; }

 private:
  int last() const { return (_head + _count - 1) % kMaxSamples; }
  void pop() { _head = (_head + 1) % kMaxSamples; _count--; }

  void compute(uint32_t now) {
    (void)now;
    _valid = false;
    if (_count < (int)minSamples) return;
    uint32_t t0 = _t[_head];
    uint32_t span = (uint32_t)(_t[last()] - t0);
    if (span < minSpanMs) return;
    float sx = 0, sy = 0;
    for (int i = 0; i < _count; i++) {
      int k = (_head + i) % kMaxSamples;
      sx += (uint32_t)(_t[k] - t0) / 1000.0f;
      sy += _v[k];
    }
    float mx = sx / _count, my = sy / _count;
    float sxx = 0, sxy = 0;
    for (int i = 0; i < _count; i++) {
      int k = (_head + i) % kMaxSamples;
      float dx = (uint32_t)(_t[k] - t0) / 1000.0f - mx;
      sxx += dx * dx;
      sxy += dx * (_v[k] - my);
    }
    if (sxx <= 0.0f) return;
    _slopePerMin = (sxy / sxx) * 60.0f;
    _valid = true;
  }

  uint32_t _t[kMaxSamples];
  float _v[kMaxSamples];
  int _head = 0, _count = 0;
  float _slopePerMin = 0.0f;
  bool _valid = false;
};

// Kolor cyfr temperatury zasilania z histereza: wlaczenie przy |trend| > 0,10 C/min, powrot do bialego dopiero ponizej 0,07.
enum class TrendDir : uint8_t { Flat = 0, Rising = 1, Falling = 2 };

class TrendHysteresis {
 public:
  float onThreshold = 0.10f;
  float offThreshold = 0.07f;
  TrendDir update(bool valid, float perMin) {
    if (!valid) { _d = TrendDir::Flat; return _d; }
    switch (_d) {
      case TrendDir::Flat:
        if (perMin > onThreshold) _d = TrendDir::Rising;
        else if (perMin < -onThreshold) _d = TrendDir::Falling;
        break;
      case TrendDir::Rising:
        if (perMin < -onThreshold) _d = TrendDir::Falling;
        else if (perMin < offThreshold) _d = TrendDir::Flat;
        break;
      case TrendDir::Falling:
        if (perMin > onThreshold) _d = TrendDir::Rising;
        else if (perMin > -offThreshold) _d = TrendDir::Flat;
        break;
    }
    return _d;
  }
  TrendDir dir() const { return _d; }
 private:
  TrendDir _d = TrendDir::Flat;
};
