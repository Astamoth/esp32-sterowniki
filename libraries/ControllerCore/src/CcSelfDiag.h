#pragma once
#include "CcConfig.h"

struct CcSelfDiagConfig {
  uint32_t heapLowBytes = 100000;       // wolny heap ponizej = LOW_HEAP (1.4.0: 100 kB, z danych z pracy basenu i nawadniania)
  uint32_t maxBlockLowBytes = 70000;    // najwiekszy ciagly blok ponizej = FRAGMENTED
  uint32_t loopMaxMs = 4000;            // jedna iteracja loop() dluzej = SLOW_LOOP (4 s; niedostepny broker blokuje connect() do 1,5 s, z CONNACK do 3,5 s; WDT 15 s)
  uint8_t  leakStreakHours = 6;         // tyle godzin z rzedu nowych minimow heap = HEAP_LEAK
  uint32_t leakMinDropBytes = 2000;     // i spadek minimum o co najmniej tyle bajtow
  uint32_t heapCheckMs = 10000;
  uint32_t hourMs = 60UL * 60UL * 1000UL;        // (do testow mozna skrocic)
  int16_t  weakRssiDbm = -80;           // 1.4.0: RSSI ponizej tej wartosci przez weakRssiHoldMs = WEAK_WIFI; 0 = wylaczone (1.7.0: domyslnie -80, #75)
  uint32_t weakRssiHoldMs = 5UL * 60UL * 1000UL;
  uint32_t clearHoldMs = 15UL * 60UL * 1000UL;   // flaga gasnie po tylu ms bez naruszen (1.8.0, #105: kazda flaga osobno)
};

// Self-diagnostyka: progi pamieci / dlugosci petli / trend wycieku -> flaga problemu z histereza.
// Uzycie:  selfDiag.beginLoop();  ...praca loop()...  selfDiag.endLoop(ota.spentMs());
class CcSelfDiag {
 public:
  enum : uint8_t { LowHeap = 1, Fragmented = 2, HeapLeak = 4, SlowLoop = 8, WeakWifi = 16, NoWdt = 32 };

  void begin(const CcSelfDiagConfig& cfg = CcSelfDiagConfig());
  void beginLoop();                              // na poczatku loop()
  void endLoop(uint32_t excludedMs = 0);         // na koncu loop(); excludedMs = np. czas OTA
  void update(uint32_t now, uint32_t loopWorkMs);// (publiczne dla testow)

  // 1.4.0: wywoluj cyklicznie (np. co obieg loop()) z biezacym RSSI; przy weakRssiDbm = 0 nic nie robi.
  // Brak polaczenia nie jest slabym sygnalem (to osobna sprawa: dostepnosc w HA).
  void reportRssi(uint32_t now, int rssiDbm, bool connected);

  bool active() const { return _mask != 0 || _appMask != 0 || _heldMask != 0; }
  uint16_t mask() const { return (uint16_t)((_mask | _heldMask) | ((uint16_t)_appMask << 8)); }   // 1.2.0: bity 8..15 = flagi aplikacyjne
  void reasonText(char* out, size_t size) const; // "OK" albo "LOW_HEAP,SLOW_LOOP"

  bool changed() const { return _changed; }      // zmiana do opublikowania
  void markPublished() { _changed = false; }

  uint32_t loopWindowMax() const { return _loopWindowMax; }
  void resetLoopWindow() { _loopWindowMax = 0; }

  void onChange(std::function<void(bool active, uint16_t mask)> cb) { _onChange = cb; }

  // 1.2.0: flagi aplikacyjne (np. SENSOR_FAIL, OVERHEAT) zglaszane przez projekt. Nazwa trafia do "Opis problemu sterownika"
  // (zalecane krotkie, wielkie litery; lacznie z flagami biblioteki tekst musi zmiescic sie w 63 znakach).
  // Flaga trwa tak dlugo, jak ustawia ja projekt (bez wlasnej histerezy), i jest uwzgledniona w active()/changed().
  // 1.7.0 (#74): flaga biblioteczna trzymana tak dlugo, jak ustawia ja wywolujacy (bez histerezy), np. NoWdt z CcApp.
  void setHeldFlag(uint8_t flag, bool on);

  int addAppFlag(const char* name);                 // indeks 0..7 albo -1; wywolaj po begin()
  void setAppFlag(uint8_t index, bool on);
  bool appFlag(uint8_t index) const { return index < _appCount && (_appMask & (1u << index)); }

 private:
  void registerProblem(uint8_t flag, uint32_t now, const char* why);
  void notify() { if (_onChange) _onChange(active(), mask()); }

  CcSelfDiagConfig _cfg;
  bool _changed = false;
  uint8_t _mask = 0;
  uint8_t _heldMask = 0;   // 1.7.0 (#74)
  bool _leakSuspected = false;
  static constexpr uint8_t TIMED_FLAGS = 5;          // flagi z histereza: LowHeap..WeakWifi (NoWdt jest w _heldMask)
  uint32_t _lastViolation[TIMED_FLAGS] = {0};         // 1.8.0 (#105): czas ostatniego naruszenia kazdej flagi
  uint32_t _lastHeapCheck = 0;
  uint32_t _lastHourly = 0;
  uint32_t _lastRssiCheck = 0;
  uint32_t _weakSince = 0;
  bool _weakSeen = false;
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
