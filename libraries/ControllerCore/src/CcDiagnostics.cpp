#include "CcDiagnostics.h"
#include "CcJsonWriter.h"
#include <string.h>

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
  if (_info.nodeId && *_info.nodeId) {   // 1.6.0 (#63): wspolny schemat
    snprintf(topic, topicSize, "%s/%s/%s/%s/config", _info.discoveryPrefix,
             e.binary ? "binary_sensor" : "sensor", _info.nodeId, e.key);
  } else {
    snprintf(topic, topicSize, "%s/%s/%s_%s/config", _info.discoveryPrefix,
             e.binary ? "binary_sensor" : "sensor", _info.objectPrefix, e.key);
  }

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
      CC_LOG("[DIAG] Discovery publish failed: %s (%u B: temat %u + JSON %u)\n", _entries[i].key,  // #77
             (unsigned)(7 + strlen(topic) + strlen(json)), (unsigned)strlen(topic), (unsigned)strlen(json));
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

const CcEntry* CcDiagnostics::find(const char* key) const {
  if (!key) return nullptr;
  for (size_t i = 0; i < _count; i++) {
    if (strcmp(_entries[i].key, key) == 0) return &_entries[i];
  }
  return nullptr;
}

// ---------------- CcDevice (1.6.0, #63) ----------------
static bool ccTokenValid(const char* s, size_t maxLen) {
  if (!s || !*s) return false;
  size_t n = 0;
  for (; s[n]; n++) {
    char c = s[n];
    if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_')) return false;
  }
  return n < maxLen;
}

bool CcDevice::validKey(const char* key) { return ccTokenValid(key, CC_KEY_MAX); }

bool CcDevice::begin(const char* prefix, const char* name, const char* model, const char* swVersion, const char* manufacturer) {
  if (!ccTokenValid(prefix, CC_PREFIX_MAX)) {
    CC_LOG("[CC] Invalid device prefix.\n");
    return false;
  }
  snprintf(_prefix, sizeof(_prefix), "%s", prefix);
  snprintf(_unique, sizeof(_unique), "esp32_%s", prefix);
  snprintf(_avail, sizeof(_avail), "%s/status", prefix);
  _info = CcDeviceInfo();
  _info.topicPrefix = _prefix;
  _info.objectPrefix = _prefix;
  _info.nodeId = _prefix;
  _info.uniquePrefix = _unique;
  _info.deviceIdentifier = _unique;
  _info.availabilityTopic = _avail;
  _info.deviceName = name;
  _info.model = model;
  _info.swVersion = swVersion;
  _info.manufacturer = manufacturer;
  return true;
}

bool CcDevice::stateTopic(const char* key, char* out, size_t size) const {
  if (!key || !out || !size) return false;
  int n = snprintf(out, size, "%s/%s", _prefix, key);
  return n > 0 && (size_t)n < size;
}

bool CcDevice::commandTopic(const char* key, char* out, size_t size) const {
  if (!key || !out || !size) return false;
  int n = snprintf(out, size, "%s/%s/set", _prefix, key);
  return n > 0 && (size_t)n < size;
}

bool CcDevice::uniqueId(const char* key, char* out, size_t size) const {
  if (!key || !out || !size) return false;
  int n = snprintf(out, size, "%s_%s", _unique, key);
  return n > 0 && (size_t)n < size;
}
