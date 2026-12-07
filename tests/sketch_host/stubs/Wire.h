#pragma once
// Atrapa Wire (I2C) do przebiegu szkicow na komputerze: brak urzadzen na magistrali (NACK).
#include "Arduino.h"
struct TwoWire {
  bool begin(int = -1, int = -1, uint32_t = 0) { return true; }
  void end() {}
  void setTimeOut(uint16_t) {}
  void beginTransmission(uint8_t) {}
  size_t write(uint8_t) { return 1; }
  uint8_t endTransmission(bool = true) { return 2; }
  uint8_t requestFrom(int, int) { return 0; }
  int read() { return -1; }
};
extern TwoWire Wire;
