#include "CcOneWire.h"

static portMUX_TYPE s_owMux = portMUX_INITIALIZER_UNLOCKED;   // jak w tescie 2c (zweryfikowane na C6)

uint8_t CcOneWireBus::crc8(const uint8_t* d, int n) {
  uint8_t crc = 0;
  while (n--) {
    uint8_t b = *d++;
    for (int i = 0; i < 8; i++) {
      uint8_t mix = (crc ^ b) & 1;
      crc >>= 1;
      if (mix) crc ^= 0x8C;
      b >>= 1;
    }
  }
  return crc;
}

void CcOneWireGpio::begin(int pin) {
  _pin = pin;
  pinMode(_pin, OUTPUT_OPEN_DRAIN);
  digitalWrite(_pin, HIGH);   // otwarty dren: HIGH = zwolnienie linii
}

bool CcOneWireGpio::reset() {
  digitalWrite(_pin, LOW);
  delayMicroseconds(480);
  bool present;
  portENTER_CRITICAL(&s_owMux);
  digitalWrite(_pin, HIGH);
  delayMicroseconds(70);
  present = (digitalRead(_pin) == LOW);
  portEXIT_CRITICAL(&s_owMux);
  delayMicroseconds(410);
  return present && (digitalRead(_pin) == HIGH);   // linia musi wrocic do stanu wysokiego (brak zwarcia)
}

void CcOneWireGpio::writeBit(int b) {
  portENTER_CRITICAL(&s_owMux);
  digitalWrite(_pin, LOW);
  delayMicroseconds(b ? 6 : 60);
  digitalWrite(_pin, HIGH);
  delayMicroseconds(b ? 64 : 10);
  portEXIT_CRITICAL(&s_owMux);
}

int CcOneWireGpio::readBit() {
  int v;
  portENTER_CRITICAL(&s_owMux);
  digitalWrite(_pin, LOW);
  delayMicroseconds(3);
  digitalWrite(_pin, HIGH);
  delayMicroseconds(10);
  v = digitalRead(_pin);
  delayMicroseconds(53);
  portEXIT_CRITICAL(&s_owMux);
  return v;
}

void CcOneWireGpio::writeByte(uint8_t v) { for (int i = 0; i < 8; i++) { writeBit(v & 1); v >>= 1; } }

uint8_t CcOneWireGpio::readByte() {
  uint8_t v = 0;
  for (int i = 0; i < 8; i++) v |= (uint8_t)(readBit() << i);
  return v;
}

bool CcOneWireGpio::searchNext(CcOwSearch& s) {
  if (s.lastDevice) return false;
  if (!reset()) { s.lastDiscrepancy = 0; s.lastDevice = false; return false; }
  int lastZero = 0, bitNum = 1;
  uint8_t mask = 1;
  int idx = 0;
  writeByte(0xF0);
  do {
    int idBit = readBit();
    int cmpBit = readBit();
    if (idBit == 1 && cmpBit == 1) return false;   // brak urzadzen / blad
    int dir;
    if (idBit != cmpBit) {
      dir = idBit;
    } else {
      if (bitNum < s.lastDiscrepancy) dir = (s.rom[idx] & mask) ? 1 : 0;
      else dir = (bitNum == s.lastDiscrepancy) ? 1 : 0;
      if (dir == 0) lastZero = bitNum;
    }
    if (dir) s.rom[idx] |= mask; else s.rom[idx] &= (uint8_t)~mask;
    writeBit(dir);
    bitNum++;
    mask = (uint8_t)(mask << 1);
    if (mask == 0) { idx++; mask = 1; }
  } while (idx < 8);
  s.lastDiscrepancy = lastZero;
  if (lastZero == 0) s.lastDevice = true;
  return crc8(s.rom, 7) == s.rom[7];
}
