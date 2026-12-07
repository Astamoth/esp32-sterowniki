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
  // 1.6.0 (#63): klucz encji we wspolnym schemacie (CcDeviceInfo::nodeId ustawione, np. przez CcDevice). Z kluczem builder
  // uzupelnia puste pola: objectId = key, nodeId = info.nodeId, unique_id = <uniquePrefix>_<key>,
  // state_topic = <topicPrefix>/<key>, a gdy command = true takze command_topic = <topicPrefix>/<key>/set.
  const char* key = nullptr;
  bool command = false;
};

#ifndef CC_HA_MAX_ENTITIES
#define CC_HA_MAX_ENTITIES 24   // 1.6.0: rejestr encji opublikowanych przez szkic (polecenie konsoli "encje")
#endif

// 1.6.0 (#63): wpis rejestru encji (kopie tekstow, bo klucz bywa w buforze na stosie, np. zawor_01).
struct CcHaRecord {
  char component[16];
  char objectId[CC_KEY_MAX];
  char stateTopic[64];
  char uniqueId[48];
};

// Generyczny builder konfiguracji discovery. Blok "device", dostepnosc (availability) i prefix discovery
// pochodza z CcDeviceInfo (te same dane co w CcDiagnostics).
class CcHaDiscovery {
 public:
  void begin(const CcDeviceInfo& info) { _info = info; _recordCount = 0; }
  bool build(const CcHaEntity& e, char* topic, size_t topicSize, char* json, size_t jsonSize) const;
  bool publish(const CcHaEntity& e, const CcPublishFn& publish);   // retained; 1.6.0: udana publikacja trafia do rejestru

  // 1.6.0 (#63): skroty budowy encji we wspolnym schemacie (szkic podaje klucz, nazwe i typ; reszte pol ustawia w miejscu uzycia).
  // Ciagi musza zyc do konca publish() (zwykle literaly).
  static CcHaEntity entity(const char* component, const char* key, const char* name, bool command = false);
  // sensor z state_class: measurement
  static CcHaEntity measurement(const char* key, const char* name, const char* deviceClass, const char* unit, int8_t precision = -1);

  // Rejestr encji (bez powtorzen: ten sam typ i object_id = jeden wpis). Encje diagnostyczne sa w CcDiagnostics.
  size_t recordCount() const { return _recordCount; }
  const CcHaRecord* record(size_t i) const { return i < _recordCount ? &_records[i] : nullptr; }
  const CcDeviceInfo& info() const { return _info; }

 private:
  void remember(const CcHaEntity& e);
  CcDeviceInfo _info;
  CcHaRecord _records[CC_HA_MAX_ENTITIES];
  size_t _recordCount = 0;
  bool _recordsFullLogged = false;
};
