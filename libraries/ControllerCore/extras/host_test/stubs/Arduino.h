#pragma once
// Minimalne atrapy API Arduino-ESP32 do testow na komputerze (nie do uzycia na ESP32).
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cmath>
#include <functional>
#include <string>

typedef uint8_t byte;
extern uint32_t g_millis;
// g_millisTick > 0: kazde wywolanie millis() przesuwa czas o tyle ms (jak na ESP32, gdzie czas plynie w trakcie obiegu).
// Domyslnie 0 (czas stoi w obrebie obiegu, zmienia go tylko delay()); tryb > 0 wykrywa bledy typu "now z poczatku obiegu
// kontra millis() pozniej" (np. polecenie MQTT wykonane w loopBegin(), #72).
extern uint32_t g_millisTick;
inline uint32_t millis() { uint32_t v = g_millis; g_millis += g_millisTick; return v; }
inline void delay(uint32_t ms) { g_millis += ms; }

#define LOW 0
#define HIGH 1
#define OUTPUT_OPEN_DRAIN 0x12
#define INPUT_PULLUP 0x05
#define OUTPUT 0x03
#define INPUT 0x01
#define INPUT_PULLDOWN 0x09
inline int analogRead(int) { return 4095; }
inline void analogReadResolution(int) {}
inline long map(long x, long in_min, long in_max, long out_min, long out_max) { return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min; }
#ifndef constrain
#define constrain(amt, low, high) ((amt) < (low) ? (low) : ((amt) > (high) ? (high) : (amt)))
#endif
inline void neopixelWrite(int, uint8_t, uint8_t, uint8_t) {}
extern int g_pinMode[64], g_pinLevel[64];
inline void pinMode(int p, int m) { g_pinMode[p] = m; }
inline void digitalWrite(int p, int v) { g_pinLevel[p] = v; }
inline int digitalRead(int p) { return g_pinLevel[p]; }
inline void delayMicroseconds(uint32_t) {}
typedef int portMUX_TYPE;
#define portMUX_INITIALIZER_UNLOCKED 0
#define portENTER_CRITICAL(x) ((void)(x))
#define portEXIT_CRITICAL(x) ((void)(x))

struct SerialClass {
  int g_txTimeout = -1;
  void begin(unsigned long) {}
  explicit operator bool() const { return true; }
  void setTxTimeoutMs(uint32_t ms) { g_txTimeout = (int)ms; }
  const char* input = nullptr;   // 1.6.0: dane "wpisane" w Serial Monitor (testy konsoli)
  size_t inputPos = 0;
  bool capture = false;          // testy logow: kopia wyjscia printf (CC_LOG) w "captured"
  std::string captured;
  int available() { return (input && input[inputPos]) ? (int)strlen(input + inputPos) : 0; }
  int read() { return (input && input[inputPos]) ? (unsigned char)input[inputPos++] : -1; }
  void println(const char* s = "") { ::printf("%s\n", s); }   // szkice na komputerze (tests/sketch_host)
  void print(const char* s) { ::printf("%s", s); }
  int printf(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
    va_list a; va_start(a, fmt);
    if (capture) { char buf[256]; va_list c; va_copy(c, a); vsnprintf(buf, sizeof(buf), fmt, c); va_end(c); captured += buf; }
    int n = vprintf(fmt, a); va_end(a); return n;
  }
};
extern SerialClass Serial;

struct EspClass {
  uint32_t getFreeHeap();
  uint32_t getMinFreeHeap();
  uint32_t getMaxAllocHeap();
  void restart();   // atrapa: tylko licznik g_restarts (#73)
};
extern EspClass ESP;
extern uint32_t g_freeHeap, g_minHeap, g_maxAlloc;
extern int g_restarts;
