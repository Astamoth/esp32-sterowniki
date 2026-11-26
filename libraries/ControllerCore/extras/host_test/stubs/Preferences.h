#pragma once
#include "Arduino.h"
#include <map>
#include <string>
// Atrapa NVS: wiele kluczy w wielu przestrzeniach nazw + wstrzykiwanie bledow.
struct Preferences {
  static std::map<std::string, int64_t> db;
  static bool failBegin, failWrite;
  static int writes;
  std::string ns;
  bool begin(const char* n, bool) { if (failBegin) return false; ns = n; return true; }
  uint32_t getUInt(const char* k, uint32_t def) { auto it = db.find(ns + "/" + k); return it == db.end() ? def : (uint32_t)it->second; }
  int32_t getInt(const char* k, int32_t def) { auto it = db.find(ns + "/" + k); return it == db.end() ? def : (int32_t)it->second; }
  size_t putUInt(const char* k, uint32_t v) { if (failWrite) return 0; db[ns + "/" + k] = v; writes++; return 4; }
  size_t putInt(const char* k, int32_t v) { if (failWrite) return 0; db[ns + "/" + k] = v; writes++; return 4; }
  size_t getBytesLength(const char*) { return 0; }
  size_t getBytes(const char*, void*, size_t) { return 0; }
  size_t putBytes(const char*, const void*, size_t n) { return n; }
  void end() {}
  static void reset() { db.clear(); failBegin = failWrite = false; writes = 0; }
};
