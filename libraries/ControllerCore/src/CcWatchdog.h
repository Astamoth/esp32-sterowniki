#pragma once
#include "CcConfig.h"

// Task watchdog dla zadania loop(). Na Arduino-ESP32 3.x TWDT jest zwykle juz zainicjalizowany
// (domyslnie 5 s), dlatego uzywamy esp_task_wdt_reconfigure(), a init tylko gdy TWDT nie istnieje.
class CcWatchdog {
 public:
  bool begin(uint32_t timeoutMs = 15000);
  void feed();                       // bezpieczne takze gdy watchdog nie jest aktywny
  bool enabled() const { return _enabled; }
  uint32_t timeoutMs() const { return _timeoutMs; }
 private:
  bool _enabled = false;
  uint32_t _timeoutMs = 0;
};

// Globalna instancja - moduly biblioteki karmia watchdoga przez nia.
extern CcWatchdog ccWatchdog;
