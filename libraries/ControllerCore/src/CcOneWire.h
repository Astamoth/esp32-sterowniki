#pragma once
#include "CcConfig.h"

// Minimalna magistrala 1-Wire (1.2.0). Wlasna implementacja, bo biblioteka OneWire 2.3.8 nie kompiluje sie na ESP32-C6.
// Zweryfikowana na plytce nanoESP32-C6 (test 2c): szukanie ROM, CRC, odczyt DS18B20.
// Interfejs abstrakcyjny pozwala testowac logike czujnikow na komputerze (atrapa magistrali).

struct CcOwSearch {
  uint8_t rom[8] = {0};
  int lastDiscrepancy = 0;
  bool lastDevice = false;
};

class CcOneWireBus {
 public:
  virtual ~CcOneWireBus() {}
  virtual bool reset() = 0;                       // true = jest impuls obecnosci, linia wrocila do stanu wysokiego
  virtual void writeByte(uint8_t v) = 0;
  virtual uint8_t readByte() = 0;
  virtual bool searchNext(CcOwSearch& s) = 0;     // kolejny ROM (algorytm Maxim AN187); false = koniec lub blad

  void matchRom(const uint8_t* rom) { writeByte(0x55); for (int i = 0; i < 8; i++) writeByte(rom[i]); }
  static uint8_t crc8(const uint8_t* d, int n);
};

// Implementacja na pinie GPIO: bit-banging, otwarty dren, zewnetrzny rezystor podciagajacy 4,7 kOhm do 3V3.
// Czasy bitow chronione sekcja krytyczna (kilkadziesiat mikrosekund), pelna transakcja odczytu czujnika trwa ok. 10-15 ms.
class CcOneWireGpio : public CcOneWireBus {
 public:
  void begin(int pin);
  bool reset() override;
  void writeByte(uint8_t v) override;
  uint8_t readByte() override;
  bool searchNext(CcOwSearch& s) override;
 private:
  void writeBit(int b);
  int readBit();
  int _pin = -1;
};
