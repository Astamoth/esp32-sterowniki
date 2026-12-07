#pragma once
// Minimalne atrapy API Arduino-ESP32 do testow na komputerze (nie do uzycia na ESP32).
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include <cstring>
#include <cmath>
#include <functional>

typedef uint8_t byte;
extern uint32_t g_millis;
inline uint32_t millis() { return g_millis; }
inline void delay(uint32_t ms) { g_millis += ms; }

#define LOW 0
#define HIGH 1
#define OUTPUT_OPEN_DRAIN 0x12
#define INPUT_PULLUP 0x05
#define OUTPUT 0x03
#define INPUT 0x01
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
  int available() { return (input && input[inputPos]) ? (int)strlen(input + inputPos) : 0; }
  int read() { return (input && input[inputPos]) ? (unsigned char)input[inputPos++] : -1; }
  int printf(const char* fmt, ...) __attribute__((format(printf, 2, 3))) {
    va_list a; va_start(a, fmt); int n = vprintf(fmt, a); va_end(a); return n;
  }
};
extern SerialClass Serial;

struct EspClass {
  uint32_t getFreeHeap();
  uint32_t getMinFreeHeap();
  uint32_t getMaxAllocHeap();
};
extern EspClass ESP;
extern uint32_t g_freeHeap, g_minHeap, g_maxAlloc;
