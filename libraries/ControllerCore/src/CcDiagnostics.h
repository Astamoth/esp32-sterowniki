#pragma once
#include "CcConfig.h"

// Transport-agnostic: biblioteka nie zna klienta MQTT. Projekt przekazuje funkcje publikujaca, np.
//   [](const char* t, const char* p, bool r){ return mqtt.publish(t, p, r); }
using CcPublishFn = std::function<bool(const char* topic, const char* payload, bool retain)>;
using CcValueFn = std::function<void(char* out, size_t size)>;

#ifndef CC_DIAG_MAX_ENTRIES
#define CC_DIAG_MAX_ENTRIES 32
#endif

struct CcDeviceInfo {
  const char* discoveryPrefix = "homeassistant";
  const char* topicPrefix = "device";        // stan: <topicPrefix>/diagnostics/<key>
  const char* objectPrefix = "device";       // discovery: <discoveryPrefix>/<sensor|binary_sensor>/<objectPrefix>_<key>/config
  const char* uniquePrefix = "esp32_device"; // unique_id: <uniquePrefix>_<key>
  const char* availabilityTopic = "device/status";
  const char* deviceIdentifier = "esp32_device";
  const char* deviceName = "ESP32 Device";
  const char* manufacturer = "DIY";
  const char* model = "ESP32";
  const char* swVersion = "1.0.0";
  // 1.6.0 (#63): wspolny schemat. Gdy ustawione, discovery idzie na <discoveryPrefix>/<typ>/<nodeId>/<key>/config
  // (encje diagnostyczne i encje z kluczem CcHaEntity::key). nullptr = jak w 1.5 (<objectPrefix>_<key>).
  const char* nodeId = nullptr;
};

// 1.6.0 (#63): urzadzenie wg wspolnego schematu tematow. Z prefiksu (np. "basen", "co", "nawadnianie") wylicza:
//   stan <prefiks>/<klucz>, polecenie <prefiks>/<klucz>/set, diagnostyka <prefiks>/diagnostics/<klucz>,
//   dostepnosc <prefiks>/status, unique_id esp32_<prefiks>_<klucz>, identyfikator urzadzenia esp32_<prefiks>,
//   discovery <discoveryPrefix>/<typ>/<prefiks>/<klucz>/config.
// info() wskazuje na bufory tego obiektu: obiekt musi zyc do konca programu (zwykle globalny) i nie jest kopiowany.
#ifndef CC_PREFIX_MAX
#define CC_PREFIX_MAX 24
#endif
#ifndef CC_KEY_MAX
#define CC_KEY_MAX 32
#endif
class CcDevice {
 public:
  CcDevice() = default;
  CcDevice(const CcDevice&) = delete;
  CcDevice& operator=(const CcDevice&) = delete;

  // Ciagi name/model/swVersion/manufacturer musza miec trwala zywotnosc (literaly). Zwraca false, gdy prefiks jest pusty,
  // za dlugi albo ma znaki spoza [a-z0-9_].
  bool begin(const char* prefix, const char* name, const char* model, const char* swVersion, const char* manufacturer = "DIY");
  const CcDeviceInfo& info() const { return _info; }
  const char* prefix() const { return _prefix; }
  bool stateTopic(const char* key, char* out, size_t size) const;     // <prefiks>/<klucz>
  bool commandTopic(const char* key, char* out, size_t size) const;   // <prefiks>/<klucz>/set
  bool uniqueId(const char* key, char* out, size_t size) const;       // esp32_<prefiks>_<klucz>
  static bool validKey(const char* key);                               // [a-z0-9_], 1..CC_KEY_MAX-1 znakow

 private:
  char _prefix[CC_PREFIX_MAX] = "device";
  char _unique[CC_PREFIX_MAX + 8] = "esp32_device";
  char _avail[CC_PREFIX_MAX + 8] = "device/status";
  CcDeviceInfo _info;
};

// Lancuchy w CcEntry musza miec trwala zywotnosc (literaly).
struct CcEntry {
  const char* key = nullptr;
  const char* name = nullptr;
  const char* unit = nullptr;
  const char* deviceClass = nullptr;
  const char* stateClass = nullptr;
  const char* icon = nullptr;
  bool binary = false;                 // binary_sensor (ON/OFF)
  bool diagnosticCategory = true;      // entity_category: diagnostic
  CcValueFn value;                     // wypelnia aktualna wartosc tekstowa
};

// Rejestr encji diagnostycznych dla Home Assistant (MQTT discovery + stany).
class CcDiagnostics {
 public:
  void begin(const CcDeviceInfo& info);
  bool add(const CcEntry& entry);
  size_t count() const { return _count; }
  const CcEntry* entry(size_t i) const { return i < _count ? &_entries[i] : nullptr; }   // 1.6.0
  const CcEntry* find(const char* key) const;                                             // 1.6.0
  const CcDeviceInfo& info() const { return _info; }                                       // 1.6.0

  bool publishDiscovery(const CcPublishFn& publish);          // retained config dla wszystkich encji
  bool publishStates(const CcPublishFn& publish);             // retained stany wszystkich encji
  bool publishEntry(const char* key, const CcPublishFn& publish); // jedna encja (np. "problem")

  void setYield(std::function<void()> cb) { _yield = cb; }                // np. karmienie watchdoga
  void setAfterStates(std::function<void()> cb) { _afterStates = cb; }    // np. selfDiag.resetLoopWindow()

  // (publiczne dla testow)
  bool buildDiscovery(const CcEntry& e, char* topic, size_t topicSize, char* json, size_t jsonSize) const;
  void stateTopic(const CcEntry& e, char* out, size_t size) const;

 private:
  bool publishOne(const CcEntry& e, const CcPublishFn& publish);

  CcDeviceInfo _info;
  CcEntry _entries[CC_DIAG_MAX_ENTRIES];
  size_t _count = 0;
  std::function<void()> _yield;
  std::function<void()> _afterStates;
};
