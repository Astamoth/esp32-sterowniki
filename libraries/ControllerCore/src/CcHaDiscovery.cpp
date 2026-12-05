#include "CcHaDiscovery.h"
#include "CcJsonWriter.h"

bool CcHaDiscovery::build(const CcHaEntity& e, char* topic, size_t topicSize, char* json, size_t jsonSize) const {
  if (!e.component || !e.objectId || !e.name) return false;
  if (e.nodeId && *e.nodeId) {
    snprintf(topic, topicSize, "%s/%s/%s/%s/config", _info.discoveryPrefix, e.component, e.nodeId, e.objectId);
  } else {
    snprintf(topic, topicSize, "%s/%s/%s/config", _info.discoveryPrefix, e.component, e.objectId);
  }

  CcJsonWriter w(json, jsonSize);
  w.beginObject();
  w.kv("name", e.name);
  w.kv("unique_id", e.uniqueId);
  w.kv("default_entity_id", e.defaultEntityId);
  w.kv("state_topic", e.stateTopic);
  w.kv("command_topic", e.commandTopic);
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

bool CcHaDiscovery::publish(const CcHaEntity& e, const CcPublishFn& publish) const {
  char topic[160];
  char json[896];   // 1.2.0: wiecej pol (number, state_on/off)
  if (!build(e, topic, sizeof(topic), json, sizeof(json))) {
    CC_LOG("[HA] Discovery build failed: %s\n", e.objectId ? e.objectId : "?");
    return false;
  }
  if (!publish(topic, json, true)) {
    CC_LOG("[HA] Discovery publish failed: %s\n", e.objectId);
    return false;
  }
  return true;
}
