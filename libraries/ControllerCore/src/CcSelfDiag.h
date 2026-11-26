#pragma once
#include "CcConfig.h"

struct CcSelfDiagConfig {
  uint32_t heapLowBytes = 50000;        // wolny heap ponizej = LOW_HEAP
  uint32_t maxBlockLowBytes = 30000;    // najwiekszy ciagly blok ponizej = FRAGMENTED
  uint32_t loopMaxMs = 6000;            // jedna iteracja loop() dluzej = SLOW_LOOP (ustaw ~1/3 timeoutu WDT)
  uint8_t  leakStreakHours = 6;         // tyle godzin z rzedu nowych minimow heap = HEAP_LEAK
  uint32_t leakMinDropBytes = 2000;     // i spadek minimum o co najmniej tyle bajtow
  uint32_t heapCheckMs = 10000;
  uint32_t hourMs = 60UL * 60UL * 1000UL;        // (do testow mozna skrocic)
  uint32_t clearHoldMs = 15UL * 60UL * 1000UL;   // flaga gasnie po tylu ms bez naruszen
};

// Self-diagnostyka: progi pamieci / dlugosci petli / trend wycieku -> flaga problemu z histereza.
// Uzycie:  selfDiag.beginLoop();  ...praca loop()...  selfDiag.endLoop(ota.spentMs());
class CcSelfDiag {
 public:
  enum : uint8_t { LowHeap = 1, Fragmented = 2, HeapLeak = 4, SlowLoop = 8 };

  void begin(const CcSelfDiagConfig& cfg = CcSelfDiagConfig());
  void beginLoop();                              // na poczatku loop()
  void endLoop(uint32_t excludedMs = 0);         // na koncu loop(); excludedMs = np. czas OTA
  void update(uint32_t now, uint32_t loopWorkMs);// (publiczne dla testow)

  bool active() const { return _active || _appMask != 0; }
  uint16_t mask() const { return (uint16_t)(_mask | ((uint16_t)_appMask << 8)); }   // 1.2.0: bity 8..15 = flagi aplikacyjne
  void reasonText(char* out, size_t size) const; // "OK" albo "LOW_HEAP,SLOW_LOOP"

  bool changed() const { return _changed; }      // zmiana do opublikowania
  void markPublished() { _changed = false; }

  uint32_t loopWindowMax() const { return _loopWindowMax; }
  void resetLoopWindow() { _loopWindowMax = 0; }

  void onChange(std::function<void(bool active, uint16_t mask)> cb) { _onChange = cb; }

  // 1.2.0: flagi aplikacyjne (np. SENSOR_FAIL, OVERHEAT) zglaszane przez projekt. Nazwa trafia do "Opis problemu sterownika"
  // (zalecane krotkie, wielkie litery; lacznie z flagami biblioteki tekst musi zmiescic sie w 63 znakach).
  // Flaga trwa tak dlugo, jak ustawia ja projekt (bez wlasnej histerezy), i jest uwzgledniona w active()/changed().
  int addAppFlag(const char* name);                 // indeks 0..7 albo -1; wywolaj po begin()
  void setAppFlag(uint8_t index, bool on);
  bool appFlag(uint8_t index) const { return index < _appCount && (_appMask & (1u << index)); }

 private:
  void registerProblem(uint8_t flag, uint32_t now, const char* why);
  void notify() { if (_onChange) _onChange(active(), mask()); }

  CcSelfDiagConfig _cfg;
  bool _active = false;
  bool _changed = false;
  uint8_t _mask = 0;
  bool _leakSuspected = false;
  uint32_t _lastViolation = 0;
  uint32_t _lastHeapCheck = 0;
  uint32_t _lastHourly = 0;
  uint32_t _loopStart = 0;
  uint32_t _loopWindowMax = 0;
  uint32_t _lastHourMinHeap = 0;
  uint32_t _streakStartMinHeap = 0;
  uint8_t _streak = 0;
  uint8_t _appMask = 0;
  uint8_t _appCount = 0;
  const char* _appNames[8] = {nullptr};
  std::function<void(bool, uint16_t)> _onChange;
};
