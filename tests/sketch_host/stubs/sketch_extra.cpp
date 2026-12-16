#include "Wire.h"
TwoWire Wire;

// Atrapa dotyku i ekranu CO (#101): driver_co.cpp ustawia nacisk (i T_IRQ = LOW), szkic czyta przez CoDisplay::touch().
#include <stdint.h>
bool g_touchDown = false;
int16_t g_touchX = 0, g_touchY = 0;
bool shTouch(int16_t& x, int16_t& y) {
  if (!g_touchDown) return false;
  x = g_touchX; y = g_touchY;
  return true;
}
bool shScreenEditing = false;
int32_t shScreenEditTenths = 0;
