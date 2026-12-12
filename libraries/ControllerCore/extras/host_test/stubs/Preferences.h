#pragma once
#include "Arduino.h"
#include <map>
#include <string>
#include <vector>
#include <cstring>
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
  static std::map<std::string, std::vector<uint8_t>> bytes;   // #73: klucze z tablica bajtow (np. adres ROM)
  size_t getBytesLength(const char* k) { auto it = bytes.find(ns + "/" + k); return it == bytes.end() ? 0 : it->second.size(); }
  size_t getBytes(const char* k, void* buf, size_t n) {
    auto it = bytes.find(ns + "/" + k);
    if (it == bytes.end() || it->second.size() > n) return 0;
    memcpy(buf, it->second.data(), it->second.size()); return it->second.size(); }
  size_t putBytes(const char* k, const void* v, size_t n) {
    if (failWrite) return 0; bytes[ns + "/" + k].assign((const uint8_t*)v, (const uint8_t*)v + n); writes++; return n; }
  bool remove(const char* k) { std::string key = ns + "/" + k; bool had = db.erase(key) + bytes.erase(key) > 0; if (had) writes++; return had; }
  void end() {}
  static void reset() { db.clear(); bytes.clear(); failBegin = failWrite = false; writes = 0; }
};
