#pragma once
#include "CcConfig.h"
#include "CcDiagnostics.h"   // CcDeviceInfo, CcPublishFn

// Opis encji Home Assistant (MQTT discovery). Pola nullptr sa pomijane; ciagi musza miec trwala zywotnosc
// albo przynajmniej zyc do konca wywolania build()/publish().
struct CcHaEntity {
  const char* component = "sensor";   // sensor / switch / binary_sensor / valve / ...
  const char* nodeId = nullptr;       // opcjonalny segment tematu: <prefix>/<component>/<nodeId>/<objectId>/config
  const char* objectId = nullptr;     // wymagane
  const char* name = nullptr;
  const char* uniqueId = nullptr;
  const char* defaultEntityId = nullptr;
  const char* stateTopic = nullptr;
  const char* commandTopic = nullptr;
  const char* payloadOn = nullptr;
  const char* payloadOff = nullptr;
  const char* payloadOpen = nullptr;
  const char* payloadClose = nullptr;
  const char* stateOpen = nullptr;
  const char* stateClosed = nullptr;
  const char* deviceClass = nullptr;
  const char* unit = nullptr;
  const char* stateClass = nullptr;
  const char* icon = nullptr;
  const char* entityCategory = nullptr;
  const char* stateOn = nullptr;      // 1.2.0: "state_on" / "state_off" dla switch (stan odczytywany z state_topic)
  const char* stateOff = nullptr;
  const char* mode = nullptr;         // 1.2.0: number: "box" / "slider" / "auto"
  bool hasRange = false;              // 1.2.0: number: min/max/step ponizej sa wysylane tylko gdy true
  float minValue = 0, maxValue = 0, step = 1;
  int8_t precision = -1;              // 1.2.0: suggested_display_precision (-1 = pomin); tez dla sensor
  int8_t optimistic = -1;             // -1 = pomin, 0 = false, 1 = true
  int8_t reportsPosition = -1;        // -1 = pomin, 0 = false, 1 = true
  const char* const* options = nullptr;   // 1.5.0: select: lista opcji ("options"); wysylana tylko gdy optionCount > 0
  uint8_t optionCount = 0;
};

// Generyczny builder konfiguracji discovery. Blok "device", dostepnosc (availability) i prefix discovery
// pochodza z CcDeviceInfo (te same dane co w CcDiagnostics).
class CcHaDiscovery {
 public:
  void begin(const CcDeviceInfo& info) { _info = info; }
  bool build(const CcHaEntity& e, char* topic, size_t topicSize, char* json, size_t jsonSize) const;
  bool publish(const CcHaEntity& e, const CcPublishFn& publish) const;   // retained
 private:
  CcDeviceInfo _info;
};
