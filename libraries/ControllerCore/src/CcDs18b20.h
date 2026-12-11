#pragma once
#include "CcOneWire.h"

// Czujniki temperatury DS18B20 na jednej magistrali (1.2.0). Nieblokujaco: co intervalMs startuje konwersje u wszystkich
// czujnikow naraz (SKIP ROM), po convertMs odczytuje kazdy po adresie (MATCH ROM) z kontrola CRC.
// Odczyt jest NIEWAZNY, gdy: brak impulsu obecnosci, blad CRC, same 0xFF, -127 C, 85 C (wartosc po resecie czujnika)
// albo wartosc poza -55..125 C. Kazdy niewazny odczyt zwieksza licznik kolejnych bledow; wazny zeruje go.
// Role czujnikow ("zasilanie", "powrot") przypisuje projekt po unikalnych adresach ROM.
struct CcDs18b20Config {
  uint32_t intervalMs = 5000;    // odstep miedzy konwersjami
  uint32_t convertMs = 800;      // czas konwersji 12-bit: maks. 750 ms
  uint8_t failLimit = 3;         // tyle kolejnych bledow = czujnik uznany za uszkodzony (failed())
};

class CcDs18b20 {
 public:
  static const uint8_t MaxSensors = 4;


  using Config = CcDs18b20Config;
  void begin(CcOneWireBus& bus, const Config& cfg = Config());
  int scan();                                       // wyszukuje DS18B20 (rodzina 0x28); zwraca liczbe; wolne (ok. 100 ms) - tylko w setup()
  int foundCount() const { return _found; }
  const uint8_t* foundRom(uint8_t i) const { return i < _found ? _foundRoms[i] : nullptr; }
  static void formatRom(const uint8_t* rom, char* out, size_t size);   // "28:FF:..."

  int addSensor(const uint8_t rom[8]);              // rejestruje czujnik po adresie (nie musi byc obecny); indeks albo -1
  void loop(uint32_t now);                          // wywoluj w kazdym obiegu loop()

  bool valid(uint8_t i) const { return i < _count && _s[i].valid; }          // jest wazny odczyt
  float value(uint8_t i) const { return i < _count ? _s[i].value : 0.0f; }   // ostatni wazny odczyt
  uint8_t failStreak(uint8_t i) const { return i < _count ? _s[i].failStreak : 0; }
  bool failed(uint8_t i) const { return i < _count && _s[i].failStreak >= _cfg.failLimit; }
  // 1.7.0 (#82, R-2): ostatni odczyt byl bledny, ale wartosc jeszcze wazna (przed failLimit). Szkic nie publikuje wtedy
  // temperatury (HA zostaje z ostatnim dobrym odczytem, #78 N-9); od failLimit valid() = false i "None".
  bool stale(uint8_t i) const { return valid(i) && _s[i].failStreak > 0; }
  uint32_t ageMs(uint8_t i, uint32_t now) const;    // czas od ostatniego waznego odczytu (UINT32_MAX = nigdy)
  bool takeNewSample(uint8_t i);                    // true raz po kazdym nowym waznym odczycie (do reakcji bez odpytywania)
  uint32_t readCount() const { return _cycles; }    // zakonczone cykle odczytu

 private:
  struct Sensor { uint8_t rom[8]; float value; bool valid; uint8_t failStreak; bool fresh; uint32_t okAt; bool everOk; };
  void startConversion(uint32_t now);
  void readAll(uint32_t now);
  bool readOne(Sensor& s, float& out);
  void noteFail(Sensor& s);

  CcOneWireBus* _bus = nullptr;
  Config _cfg;
  Sensor _s[MaxSensors];
  uint8_t _count = 0;
  uint8_t _foundRoms[MaxSensors * 2][8];
  uint8_t _found = 0;
  bool _converting = false;
  uint32_t _startedAt = 0;
  uint32_t _lastStart = 0;
  bool _started = false;
  uint32_t _cycles = 0;
};
