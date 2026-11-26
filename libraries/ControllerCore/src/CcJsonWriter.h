#pragma once
#include "CcConfig.h"

// Minimalny, bezpieczny wzgledem przepelnienia generator JSON (bez zaleznosci od ArduinoJson).
// Escapuje znaki " i \ ; znaki UTF-8 przechodza bez zmian. Wartosci null/puste pomijane przez kv().
class CcJsonWriter {
 public:
  CcJsonWriter(char* buf, size_t size) : _buf(buf), _size(size) { if (_size) _buf[0] = 0; }

  void beginObject() { comma(); put('{'); push(); }
  void endObject() { pop(); put('}'); }
  void beginObjectKey(const char* k) { key(k); put('{'); push(); }
  void beginArrayKey(const char* k) { key(k); put('['); push(); }
  void endArray() { pop(); put(']'); }
  void item(const char* v) { comma(); string(v); }
  void kv(const char* k, const char* v) {
    if (!v || !*v) return;
    key(k);
    string(v);
  }
  void kvBool(const char* k, bool v) {   // 1.1.0: prawdziwy JSON boolean (true/false)
    key(k);
    raw(v ? "true" : "false");
  }

  void kvInt(const char* k, long v) {            // 1.2.0: liczba calkowita
    char t[24]; snprintf(t, sizeof(t), "%ld", v);
    key(k); raw(t);
  }
  void kvNum(const char* k, double v, uint8_t decimals) {   // 1.2.0: liczba z ustalona liczba miejsc po przecinku
    char t[32]; snprintf(t, sizeof(t), "%.*f", (int)decimals, v);
    key(k); raw(t);
  }

  bool ok() const { return !_overflow && _depth == 0 && _len > 0; }
  size_t length() const { return _len; }

 private:
  void put(char c) {
    if (_len + 1 < _size) { _buf[_len++] = c; _buf[_len] = 0; }
    else _overflow = true;
  }
  void raw(const char* s) { for (; *s; s++) put(*s); }
  void comma() {
    if (_needComma[_depth]) put(',');
    _needComma[_depth] = true;
  }
  void key(const char* k) { comma(); string(k); put(':'); }
  void string(const char* s) {
    put('"');
    for (; s && *s; s++) {
      unsigned char c = (unsigned char)*s;
      if (c == '"' || c == '\\') { put('\\'); put((char)c); }
      else if (c < 0x20) put(' ');
      else put((char)c);
    }
    put('"');
  }
  void push() { if (_depth < 7) { _depth++; _needComma[_depth] = false; } else _overflow = true; }
  void pop() { if (_depth > 0) _depth--; }

  char* _buf;
  size_t _size;
  size_t _len = 0;
  uint8_t _depth = 0;
  bool _needComma[8] = {false};
  bool _overflow = false;
};
