#include "CcDiagnostics.h"
#include "CcJsonWriter.h"

void CcDiagnostics::begin(const CcDeviceInfo& info) {
  _info = info;
  _count = 0;
}

bool CcDiagnostics::add(const CcEntry& entry) {
  if (!entry.key || !entry.name || !entry.value || _count >= CC_DIAG_MAX_ENTRIES) {
    CC_LOG("[DIAG] Cannot add entry.\n");
    return false;
  }
  _entries[_count++] = entry;
  return true;
}

void CcDiagnostics::stateTopic(const CcEntry& e, char* out, size_t size) const {
  snprintf(out, size, "%s/diagnostics/%s", _info.topicPrefix, e.key);
}

bool CcDiagnostics::buildDiscovery(const CcEntry& e, char* topic, size_t topicSize,
                                   char* json, size_t jsonSize) const {
  char stTopic[128];
  char uniqueId[96];
  stateTopic(e, stTopic, sizeof(stTopic));
  snprintf(uniqueId, sizeof(uniqueId), "%s_%s", _info.uniquePrefix, e.key);
  snprintf(topic, topicSize, "%s/%s/%s_%s/config", _info.discoveryPrefix,
           e.binary ? "binary_sensor" : "sensor", _info.objectPrefix, e.key);

  CcJsonWriter w(json, jsonSize);
  w.beginObject();
  w.kv("name", e.name);
  w.kv("unique_id", uniqueId);
  w.kv("state_topic", stTopic);
  w.kv("availability_topic", _info.availabilityTopic);
  w.kv("payload_available", "online");
  w.kv("payload_not_available", "offline");
  if (e.binary) {
    w.kv("payload_on", "ON");
    w.kv("payload_off", "OFF");
  }
  if (e.diagnosticCategory) w.kv("entity_category", "diagnostic");
  w.kv("unit_of_measurement", e.unit);
  w.kv("device_class", e.deviceClass);
  w.kv("state_class", e.stateClass);
  w.kv("icon", e.icon);
  w.beginObjectKey("device");
  w.beginArrayKey("identifiers");
  w.item(_info.deviceIdentifier);
  w.endArray();
  w.kv("name", _info.deviceName);
  w.kv("manufacturer", _info.manufacturer);
  w.kv("model", _info.model);
  w.kv("sw_version", _info.swVersion);
  w.endObject();
  w.endObject();
  return w.ok();
}

bool CcDiagnostics::publishDiscovery(const CcPublishFn& publish) {
  bool allOk = true;
  for (size_t i = 0; i < _count; i++) {
    char topic[160];
    char json[640];
    if (!buildDiscovery(_entries[i], topic, sizeof(topic), json, sizeof(json))) {
      CC_LOG("[DIAG] Discovery too large: %s\n", _entries[i].key);
      allOk = false;
    } else if (!publish(topic, json, true)) {
      CC_LOG("[DIAG] Discovery publish failed: %s\n", _entries[i].key);
      allOk = false;
    }
    if (_yield) _yield();
  }
  return allOk;
}

bool CcDiagnostics::publishOne(const CcEntry& e, const CcPublishFn& publish) {
  char topic[128];
  char value[64];
  value[0] = 0;
  stateTopic(e, topic, sizeof(topic));
  e.value(value, sizeof(value));
  return publish(topic, value, true);
}

bool CcDiagnostics::publishStates(const CcPublishFn& publish) {
  bool allOk = true;
  for (size_t i = 0; i < _count; i++) {
    if (!publishOne(_entries[i], publish)) allOk = false;
    if (_yield) _yield();
  }
  if (_afterStates) _afterStates();
  return allOk;
}

bool CcDiagnostics::publishEntry(const char* key, const CcPublishFn& publish) {
  for (size_t i = 0; i < _count; i++) {
    if (strcmp(_entries[i].key, key) == 0) return publishOne(_entries[i], publish);
  }
  return false;
}
