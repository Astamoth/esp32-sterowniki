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
