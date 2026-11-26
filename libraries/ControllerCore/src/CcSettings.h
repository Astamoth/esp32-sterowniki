#pragma once
#include "CcConfig.h"

// Trwale ustawienia liczbowe w NVS (1.2.0): wartosc domyslna, zakres, walidacja, zapis tylko przy zmianie
// i z opoznieniem po ostatniej zmianie (ochrona pamieci flash przed zapisem przy kazdym kliknieciu suwaka).
// Wartosci sa liczbami calkowitymi (np. temperatura w dziesiatych czesciach stopnia: 30,5 C = 305).
//
// Uzycie:
//   CcSettings settings;  settings.begin("co");  int kTemp = settings.add("on_temp", 300, 200, 400);
//   settings.load();   ...   settings.set(kTemp, 305, now);   ...   settings.loop(now);   // w loop()
class CcSettings {
 public:
  static const uint8_t MaxItems = 8;

  void begin(const char* nvsNamespace, uint32_t commitDelayMs = 10000);
  int add(const char* key, int32_t defaultValue, int32_t minValue, int32_t maxValue);   // indeks albo -1; przed load()
  bool load();                                   // false = NVS niedostepny (dzialaja wartosci domyslne)

  int32_t get(uint8_t i) const { return i < _count ? _items[i].value : 0; }
  bool set(uint8_t i, int32_t value, uint32_t now);   // false = poza zakresem lub zly indeks (bez zmiany)
  bool inRange(uint8_t i, int32_t value) const { return i < _count && value >= _items[i].minV && value <= _items[i].maxV; }

  void loop(uint32_t now);                       // zapisuje zmienione wartosci po uplywie opoznienia
  bool flush();                                  // zapis natychmiast (np. przed restartem); true = nic nie czeka

  bool dirty() const;
  uint32_t writeCount() const { return _writes; }       // liczba zapisanych wartosci (do testow i diagnostyki)
  uint32_t rejectedCount() const { return _rejected; }  // odrzucone (poza zakresem)
  uint32_t errorCount() const { return _errors; }       // nieudane zapisy do NVS

 private:
  struct Item { char key[16]; int32_t value, stored, defaultV, minV, maxV; bool dirty; uint32_t changedAt; };
  bool commit(uint32_t now);
  char _ns[16] = "cc";
  uint32_t _delay = 10000;
  Item _items[MaxItems];
  uint8_t _count = 0;
  uint32_t _writes = 0, _rejected = 0, _errors = 0;
  uint32_t _lastFail = 0;
  bool _failed = false;
};

// Trwaly licznik (np. sekundy bezczynnosci pompy) z okresowym zapisem do NVS. Zapis tylko gdy wartosc sie zmienila
// i minal okres (domyslnie godzina), wiec flash zuzywa sie wolno. Po utracie zasilania tracimy najwyzej jeden okres.
class CcCounter {
 public:
  void begin(const char* nvsNamespace, const char* key, uint32_t commitIntervalMs = 3600000UL);
  bool load();                                   // false = NVS niedostepny (start od 0)
  uint32_t get() const { return _value; }
  void set(uint32_t v) { if (v != _value) { _value = v; _dirty = true; } }
  void add(uint32_t n) { if (n) { _value += n; _dirty = true; } }
  void reset() { set(0); }
  void loop(uint32_t now);
  bool flush();
  uint32_t writeCount() const { return _writes; }
  uint32_t errorCount() const { return _errors; }

 private:
  bool commit(uint32_t now);
  char _ns[16] = "cc";
  char _key[16] = "cnt";
  uint32_t _interval = 3600000UL;
  uint32_t _value = 0, _stored = 0, _lastCommit = 0;
  bool _dirty = false;
  uint32_t _writes = 0, _errors = 0;
};
