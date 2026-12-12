#pragma once
// Atrapa Wire (I2C) do przebiegu szkicow na komputerze. Domyslnie brak urzadzen na magistrali (NACK).
// Scenariusze (#82) moga wlaczyc INA219 pod 0x40 (rejestry 16-bit, wskaznik rejestru jak w ukladzie) i bledy transmisji.
#include "Arduino.h"
inline bool g_inaPresent = false, g_inaBad = false;
inline uint16_t g_inaRegs[8] = {0};
struct TwoWire {
  bool begin(int = -1, int = -1, uint32_t = 0) { return true; }
  void end() {}
  void setTimeOut(uint16_t) {}
  void beginTransmission(uint8_t a) { _addr = a; _n = 0; }
  size_t write(uint8_t b) { if (_n < 3) _buf[_n++] = b; return 1; }
  uint8_t endTransmission(bool = true) {
    if (!inaOk()) return 2;
    if (_n >= 1) _ptr = _buf[0] & 7;
    if (_n == 3) g_inaRegs[_ptr] = (uint16_t)(_buf[1] << 8 | _buf[2]);
    return 0;
  }
  uint8_t requestFrom(int a, int q) { _addr = (uint8_t)a; _rd = 0; return inaOk() ? (uint8_t)q : 0; }
  int read() { uint16_t v = g_inaRegs[_ptr]; return _rd++ == 0 ? v >> 8 : v & 0xFF; }
 private:
  bool inaOk() const { return _addr == 0x40 && g_inaPresent && !g_inaBad; }
  uint8_t _addr = 0, _n = 0, _buf[3] = {0}, _ptr = 0, _rd = 0;
};
extern TwoWire Wire;
