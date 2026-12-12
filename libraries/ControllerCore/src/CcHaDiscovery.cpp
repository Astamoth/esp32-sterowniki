#include "CcHaDiscovery.h"
#include "CcJsonWriter.h"
#include <string.h>

// 1.6.0 (#63): pola wyliczane z klucza (wspolny schemat). Bez klucza = pola encji bez zmian (jak w 1.5).
struct CcHaResolved {
  const char* objectId;
  const char* nodeId;
  const char* uniqueId;
  const char* stateTopic;
  const char* commandTopic;
  char uid[64];
  char st[96];
  char cmd[96];
};

static bool ccHaResolve(const CcHaEntity& e, const CcDeviceInfo& info, CcHaResolved& r) {
  r.objectId = e.objectId;
  r.nodeId = e.nodeId;
  r.uniqueId = e.uniqueId;
  r.stateTopic = e.stateTopic;
  r.commandTopic = e.commandTopic;
  if (!e.key) return true;
  if (!*e.key) return false;
  if (!r.objectId) r.objectId = e.key;
  if (!r.nodeId) r.nodeId = info.nodeId;
  if (!r.uniqueId) {
    int n = snprintf(r.uid, sizeof(r.uid), "%s_%s", info.uniquePrefix, e.key);
    if (n <= 0 || (size_t)n >= sizeof(r.uid)) return false;
    r.uniqueId = r.uid;
  }
  if (!r.stateTopic) {
    int n = snprintf(r.st, sizeof(r.st), "%s/%s", info.topicPrefix, e.key);
    if (n <= 0 || (size_t)n >= sizeof(r.st)) return false;
    r.stateTopic = r.st;
  }
  if (e.command && !r.commandTopic) {
    int n = snprintf(r.cmd, sizeof(r.cmd), "%s/%s/set", info.topicPrefix, e.key);
    if (n <= 0 || (size_t)n >= sizeof(r.cmd)) return false;
    r.commandTopic = r.cmd;
  }
  return true;
}

bool CcHaDiscovery::build(const CcHaEntity& e, char* topic, size_t topicSize, char* json, size_t jsonSize) const {
  CcHaResolved r;
  if (!e.component || !e.name || !ccHaResolve(e, _info, r) || !r.objectId) return false;
  int tn;
  if (r.nodeId && *r.nodeId) {
    tn = snprintf(topic, topicSize, "%s/%s/%s/%s/config", _info.discoveryPrefix, e.component, r.nodeId, r.objectId);
  } else {
    tn = snprintf(topic, topicSize, "%s/%s/%s/config", _info.discoveryPrefix, e.component, r.objectId);
  }
  if (tn <= 0 || (size_t)tn >= topicSize) return false;

  CcJsonWriter w(json, jsonSize);
  w.beginObject();
  w.kv("name", e.name);
  w.kv("unique_id", r.uniqueId);
  w.kv("default_entity_id", e.defaultEntityId);
  w.kv("state_topic", r.stateTopic);
  w.kv("command_topic", r.commandTopic);
  w.kv("availability_topic", _info.availabilityTopic);
  w.kv("payload_available", "online");
  w.kv("payload_not_available", "offline");
  w.kv("payload_on", e.payloadOn);
  w.kv("payload_off", e.payloadOff);
  w.kv("payload_open", e.payloadOpen);
  w.kv("payload_close", e.payloadClose);
  w.kv("state_open", e.stateOpen);
  w.kv("state_closed", e.stateClosed);
  w.kv("state_on", e.stateOn);
  w.kv("state_off", e.stateOff);
  w.kv("mode", e.mode);
  if (e.hasRange) {
    // liczba miejsc po przecinku wynika z kroku (0,1 -> 1 miejsce)
    auto isWhole = [](float v) { return fabsf(v - roundf(v)) < 0.001f; };
    uint8_t dec = isWhole(e.step) ? 0 : (isWhole(e.step * 10.0f) ? 1 : 2);
    w.kvNum("min", e.minValue, dec);
    w.kvNum("max", e.maxValue, dec);
    w.kvNum("step", e.step, dec);
  }
  if (e.options && e.optionCount > 0) {
    w.beginArrayKey("options");
    for (uint8_t i = 0; i < e.optionCount; i++) w.item(e.options[i]);
    w.endArray();
  }
  if (e.precision >= 0) w.kvInt("suggested_display_precision", e.precision);
  if (e.optimistic >= 0) w.kvBool("optimistic", e.optimistic != 0);
  if (e.reportsPosition >= 0) w.kvBool("reports_position", e.reportsPosition != 0);
  w.kv("entity_category", e.entityCategory);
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

bool CcHaDiscovery::publish(const CcHaEntity& e, const CcPublishFn& publish) {
  char topic[160];
  char json[896];   // 1.2.0: wiecej pol (number, state_on/off)
  const char* id = e.objectId ? e.objectId : (e.key ? e.key : "?");
  if (!build(e, topic, sizeof(topic), json, sizeof(json))) {
    CC_LOG("[HA] Discovery build failed: %s\n", id);
    return false;
  }
  if (!publish(topic, json, true)) {
    // #77: rozmiar wiadomosci (naglowek 5 B + 2 B dlugosci tematu + temat + JSON) do porownania z CcMqttConfig::bufferSize
    CC_LOG("[HA] Discovery publish failed: %s (%u B: temat %u + JSON %u)\n", id,
           (unsigned)(7 + strlen(topic) + strlen(json)), (unsigned)strlen(topic), (unsigned)strlen(json));
    return false;
  }
  remember(e);
  return true;
}

void CcHaDiscovery::remember(const CcHaEntity& e) {
  CcHaResolved r;
  if (!ccHaResolve(e, _info, r) || !r.objectId) return;
  for (size_t i = 0; i < _recordCount; i++) {
    if (strcmp(_records[i].component, e.component) == 0 && strcmp(_records[i].objectId, r.objectId) == 0) return;
  }
  if (_recordCount >= CC_HA_MAX_ENTITIES) {
    if (!_recordsFullLogged) CC_LOG("[HA] Entity registry full (%u).\n", (unsigned)CC_HA_MAX_ENTITIES);
    _recordsFullLogged = true;
    return;
  }
  CcHaRecord& rec = _records[_recordCount++];
  snprintf(rec.component, sizeof(rec.component), "%s", e.component);
  snprintf(rec.objectId, sizeof(rec.objectId), "%s", r.objectId);
  snprintf(rec.stateTopic, sizeof(rec.stateTopic), "%s", r.stateTopic ? r.stateTopic : "-");
  snprintf(rec.uniqueId, sizeof(rec.uniqueId), "%s", r.uniqueId ? r.uniqueId : "-");
}

CcHaEntity CcHaDiscovery::entity(const char* component, const char* key, const char* name, bool command) {
  CcHaEntity e;
  e.component = component;
  e.key = key;
  e.name = name;
  e.command = command;
  return e;
}

CcHaEntity CcHaDiscovery::measurement(const char* key, const char* name, const char* deviceClass, const char* unit, int8_t precision) {
  CcHaEntity e = entity("sensor", key, name);
  e.deviceClass = deviceClass;
  e.unit = unit;
  e.stateClass = "measurement";
  e.precision = precision;
  return e;
}
