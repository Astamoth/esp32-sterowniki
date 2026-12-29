#include "CcMqttSession.h"
#include "CcWatchdog.h"
#include <ctype.h>
#include <stdlib.h>
#include <math.h>

CcMqttSession* CcMqttSession::s_instance = nullptr;
CcMqttSession::BeforeOnlineFn CcMqttSession::s_beforeOnline;

void CcMqttSession::onMessageStatic(char* topic, uint8_t* payload, unsigned int length) {
  if (s_instance) s_instance->onMessage(topic, payload, length);
}

void CcMqttSession::begin(const CcMqttConfig& cfg) {
  _cfg = cfg;
  s_instance = this;
  _topicCount = 0;
  _extCount = 0;
  _sessionReady = false;
  _discoveryPending = false;
  _startPending = false;
  _wasConnected = false;
  _connectedOnce = false;
  _connectFails = 0;
  _reconnects = 0;
  _dropped = 0;
  clearQueue();
  _client.setServer(_cfg.server, _cfg.port);
  _client.setCallback(onMessageStatic);
  _client.setBufferSize(_cfg.bufferSize);
  _client.setKeepAlive(_cfg.keepAliveSec);
  _client.setSocketTimeout(_cfg.socketTimeoutSec);
  _nowMs = millis();
  _lastReconnect = _nowMs;
}

int CcMqttSession::addCommandTopic(const char* topic, CcCmdKind kind) {
  if (!topic || _topicCount >= CC_MQTT_MAX_COMMAND_TOPICS || strlen(topic) >= CC_MQTT_MAX_TOPIC_LEN) {
    CC_LOG("[MQTT] Cannot add command topic.\n");
    return -1;
  }
  strcpy(_topics[_topicCount], topic);
  _kinds[_topicCount] = (uint8_t)kind;
  return _topicCount++;
}

int CcMqttSession::addExternalTopic(const char* topic) {
  if (!topic || _extCount >= CC_MQTT_MAX_EXTERNAL_TOPICS || strlen(topic) >= CC_MQTT_MAX_TOPIC_LEN) {
    CC_LOG("[MQTT] Cannot add external topic.\n");
    return -1;
  }
  strcpy(_extTopics[_extCount], topic);
  return _extCount++;
}

void CcMqttSession::clearQueue() {
  _head = 0;
  _tail = 0;
  _count = 0;
}

bool CcMqttSession::publish(const char* topic, const char* payload, bool retain) {
  if (!_client.connected()) return false;
  bool ok = _client.publish(topic, payload, retain);
  if (!ok) CC_LOG("[MQTT] Publish failed: %s\n", topic);
  return ok;
}

bool CcMqttSession::publishFloat(const char* topic, float value, bool valid, uint8_t decimals) {
  if (!valid || !isfinite(value)) return publishNone(topic);
  char payload[24];
  snprintf(payload, sizeof(payload), "%.*f", (int)decimals, (double)value);
  return publish(topic, payload, true);
}

bool CcMqttSession::publishInt(const char* topic, long value, bool valid) {
  if (!valid) return publishNone(topic);
  char payload[24];
  snprintf(payload, sizeof(payload), "%ld", value);
  return publish(topic, payload, true);
}

CcPublishFn CcMqttSession::publisher() {
  return [this](const char* topic, const char* payload, bool retain) {
    if (!_client.connected()) return false;
    return (bool)_client.publish(topic, payload, retain);
  };
}

bool CcMqttSession::payloadEquals(const uint8_t* payload, unsigned int length, const char* expected) {
  size_t n = strlen(expected);
  if (length != n) return false;
  return memcmp(payload, expected, n) == 0;
}

bool CcMqttSession::payloadEqualsIgnoreCase(const uint8_t* payload, unsigned int length, const char* expected) {
  size_t n = strlen(expected);
  if (length != n) return false;
  for (unsigned int i = 0; i < length; i++) {
    if (toupper((unsigned char)payload[i]) != toupper((unsigned char)expected[i])) return false;
  }
  return true;
}

bool CcMqttSession::parseNumber(const uint8_t* payload, unsigned int length, float& out) {
  if (!payload || length == 0 || length >= 24) return false;
  char buf[24];
  for (unsigned int i = 0; i < length; i++) {
    char ch = (char)payload[i];
    bool allowed = (ch >= '0' && ch <= '9') || ch == '.' || ch == '-' || ch == '+' || ch == 'e' || ch == 'E';
    if (!allowed) return false;   // m.in. przecinek dziesietny, spacje, "nan", "inf", zapis szesnastkowy
    buf[i] = ch;
  }
  buf[length] = 0;
  char* end = nullptr;
  float v = strtof(buf, &end);
  if (end == buf || *end != 0 || !isfinite(v)) return false;
  out = v;
  return true;
}

// ---------------- polecenia ----------------
bool CcMqttSession::enqueue(const Command& c) {
  if (_count >= CC_MQTT_QUEUE_SIZE) {
    _dropped++;
    CC_LOG("[MQTT] Command queue full; command dropped.\n");
    return false;
  }
  _queue[_tail] = c;
  _tail = (uint8_t)((_tail + 1) % CC_MQTT_QUEUE_SIZE);
  _count++;
  return true;
}

void CcMqttSession::onMessage(char* topic, uint8_t* payload, unsigned int length) {
  // Tematy zewnetrzne (tylko odczyt): obslugiwane od razu, takze przed gotowa sesja.
  if (topic != nullptr && payload != nullptr && _external) {
    for (uint8_t i = 0; i < _extCount; i++) {
      if (strcmp(topic, _extTopics[i]) == 0) { _external(i, payload, length); return; }
    }
  }
  // Przed gotowa sesja polecenia sa odrzucane (stare polecenie nie wykona sie z opoznieniem).
  if (topic == nullptr || payload == nullptr || !_sessionReady) {
    _dropped++;
    return;
  }
  int index = -1;
  for (uint8_t i = 0; i < _topicCount; i++) {
    if (strcmp(topic, _topics[i]) == 0) { index = i; break; }
  }
  if (index >= 0 && _kinds[index] == (uint8_t)CcCmdKind::Line) {   // 1.6.0: konsola, bez kolejki
    bool ok = _line && length > 0 && length < CC_MQTT_LINE_MAX;
    for (unsigned int i = 0; ok && i < length; i++) if (payload[i] < 0x20) ok = false;
    if (!ok) {
      _dropped++;
      CC_LOG("[MQTT] Invalid console line; dropped.\n");
      return;
    }
    char line[CC_MQTT_LINE_MAX];
    memcpy(line, payload, length);
    line[length] = 0;
    _line((uint8_t)index, line);
    return;
  }
  if (index >= 0 && _kinds[index] != (uint8_t)CcCmdKind::Bool) {
    Command c;
    memset(&c, 0, sizeof(c));
    c.index = (uint8_t)index;
    c.kind = _kinds[index];
    if (c.kind == (uint8_t)CcCmdKind::Number) {
      if (!_executeNumber || !parseNumber(payload, length, c.number)) {
        _dropped++;
        CC_LOG("[MQTT] Invalid numeric command; dropped.\n");
        return;
      }
      CC_LOG("[MQTT] Queued command: topic %d -> %.3f\n", index, (double)c.number);
    } else {
      bool ok = _executeText && length > 0 && length < CC_MQTT_TEXT_MAX;
      for (unsigned int i = 0; ok && i < length; i++) if (payload[i] < 0x20) ok = false;
      if (!ok) {
        _dropped++;
        CC_LOG("[MQTT] Invalid text command; dropped.\n");
        return;
      }
      memcpy(c.text, payload, length);
      CC_LOG("[MQTT] Queued command: topic %d -> text\n", index);
    }
    enqueue(c);
    return;
  }
  bool on = false;
  if (!_parse || !_parse((uint8_t)(index < 0 ? 0 : index), payload, length, on)) {
    _dropped++;
    CC_LOG("[MQTT] Invalid command payload; dropped.\n");
    return;
  }
  if (index < 0) {
    _dropped++;
    CC_LOG("[MQTT] Command from unknown topic; dropped.\n");
    return;
  }
  CC_LOG("[MQTT] Queued command: topic %d -> %s\n", index, on ? "ON" : "OFF");
  Command c;
  memset(&c, 0, sizeof(c));
  c.index = (uint8_t)index;
  c.kind = (uint8_t)CcCmdKind::Bool;
  c.on = on;
  enqueue(c);
}

void CcMqttSession::processQueue() {
  if (!_sessionReady || !_client.connected() || _count == 0) return;
  Command c = _queue[_head];
  _head = (uint8_t)((_head + 1) % CC_MQTT_QUEUE_SIZE);
  _count--;
  // maks. jedno polecenie na obieg loop(), FIFO
  if (c.kind == (uint8_t)CcCmdKind::Number) { if (_executeNumber) _executeNumber(c.index, c.number); }
  else if (c.kind == (uint8_t)CcCmdKind::Text) { if (_executeText) _executeText(c.index, c.text); }
  else if (_execute) _execute(c.index, c.on);
}

bool CcMqttSession::clearRetainedCommands() {
  CC_LOG("[MQTT] Clearing retained commands...\n");
  for (uint8_t i = 0; i < _topicCount; i++) {
    if (!_client.publish(_topics[i], "", true)) {
      CC_LOG("[MQTT] Could not clear retained command: %s\n", _topics[i]);
      return false;
    }
    ccWatchdog.feed();
  }
  return true;
}

bool CcMqttSession::subscribeCommandTopics() {
  for (uint8_t i = 0; i < _topicCount; i++) {
    if (!_client.subscribe(_topics[i])) {
      CC_LOG("[MQTT] Subscribe failed: %s\n", _topics[i]);
      return false;
    }
  }
  CC_LOG("[MQTT] Command topics subscribed.\n");
  return true;
}

bool CcMqttSession::subscribeExternalTopics() {
  for (uint8_t i = 0; i < _extCount; i++) {
    if (!_client.subscribe(_extTopics[i])) {
      CC_LOG("[MQTT] Subscribe failed: %s\n", _extTopics[i]);
      return false;
    }
  }
  if (_extCount) CC_LOG("[MQTT] External topics subscribed: %u.\n", (unsigned)_extCount);
  return true;
}

// ---------------- sesja ----------------
void CcMqttSession::trackEvents() {
  bool now = _client.connected();
  if (now && !_wasConnected && _connectedOnce) {
    _reconnects++;
    CC_LOG("[MQTT] Reconnected. Count: %lu\n", (unsigned long)_reconnects);
  }
  if (now) _connectedOnce = true;
  _wasConnected = now;
}

bool CcMqttSession::synchronize() {
  if (!_client.connected()) return false;
  _sessionReady = false;
  clearQueue();

  // Najpierw stany (hook projektu). Dopiero pelna synchronizacja pozwala oglosic sterownik jako online.
  if (_sync && !_sync()) {
    CC_LOG("[MQTT] State sync failed; session not ready.\n");
    return false;
  }
  if (s_beforeOnline && !s_beforeOnline(publisher())) {   // 1.5.0 (#47)
    CC_LOG("[MQTT] Pre-online publish failed; session not ready.\n");
    return false;
  }
  if (!_client.publish(_cfg.availabilityTopic, "online", true)) {
    CC_LOG("[MQTT] Could not publish online status.\n");
    return false;
  }
  _sessionReady = true;
  CC_LOG("[MQTT] Session synchronized.\n");

  if (_discovery && !_discovery()) {
    _discoveryPending = true;
    _lastDiscoveryAttempt = _nowMs;
    CC_LOG("[HA] Discovery incomplete; will retry.\n");
  } else {
    _discoveryPending = false;
  }
  if (!_client.connected()) {   // 1.8.0 (#105): zerwane w trakcie discovery
    _sessionReady = false;
    CC_LOG("[MQTT] Connection lost during discovery; session not ready.\n");
    return false;
  }
  if (_ready) _ready();
  return true;
}

uint32_t CcMqttSession::currentReconnectIntervalMs() const {
  // 1.4.0: po kolejnych niepowodzeniach odstep rosnie: 1x, 3x, 6x bazowego (domyslnie 5 s, 15 s, 30 s), nie wiecej niz reconnectMaxMs.
  uint32_t base = _cfg.reconnectIntervalMs;
  if (_cfg.reconnectMaxMs == 0 || _connectFails == 0) return base;
  uint32_t mult = (_connectFails == 1) ? 3 : 6;
  uint64_t v = (uint64_t)base * mult;
  if (v > _cfg.reconnectMaxMs) v = _cfg.reconnectMaxMs;
  return (v < base) ? base : (uint32_t)v;
}

void CcMqttSession::reconnect() {
  if (_client.connected()) return;
  _sessionReady = false;
  clearQueue();
  CC_LOG("[MQTT] Connecting to broker %s:%u...\n", _cfg.server ? _cfg.server : "?", (unsigned)_cfg.port);
  ccWatchdog.feed();
  bool ok = _client.connect(_cfg.clientId, _cfg.user, _cfg.password,
                            _cfg.availabilityTopic, 1, true, "offline");
  ccWatchdog.feed();
  if (!ok) {
    countFailure();
    CC_LOG("[MQTT] Connection failed: %d (attempt %lu, next in %lu ms)\n", _client.state(),
           (unsigned long)_connectFails, (unsigned long)currentReconnectIntervalMs());
    return;
  }
  CC_LOG("[MQTT] Connected.\n");
  trackEvents();
  // 1.8.0 (#105): start sesji w nastepnym obiegu, zeby czasy laczenia i wysylania nie sumowaly sie w jednym obiegu.
  _startPending = true;
}

void CcMqttSession::startSession() {
  // Czyszczenie retained przed subskrypcja chroni przed odtworzeniem starego polecenia.
  if (!clearRetainedCommands()) {
    CC_LOG("[MQTT] Retained cleanup incomplete; disconnecting.\n");
    _client.disconnect();
    countFailure();
    return;
  }
  if (!subscribeCommandTopics() || !subscribeExternalTopics()) {
    _client.disconnect();
    countFailure();
    return;
  }
  // Jesli synchronizacja sie nie powiedzie przy dzialajacym polaczeniu, sesja pozostaje niegotowa; maintain() ponowi ja.
  synchronize();
  if (_client.connected()) _connectFails = 0;
  else countFailure();   // zerwane w trakcie startu: nastepna proba z wydluzanym odstepem, nie co 5 s
}

void CcMqttSession::maintain(uint32_t now) {
  if (!_client.connected()) {
    _sessionReady = false;
    return;
  }
  if (!_sessionReady && now - _lastReconnect >= _cfg.reconnectIntervalMs) {
    _lastReconnect = now;
    synchronize();
  }
  if (_discoveryPending && now - _lastDiscoveryAttempt >= _cfg.discoveryRetryMs) {
    _lastDiscoveryAttempt = now;
    if (_discovery && _discovery()) {
      _discoveryPending = false;
      CC_LOG("[HA] Discovery retry succeeded.\n");
    }
  }
}

void CcMqttSession::loop(uint32_t now, bool wifiUp) {
  _nowMs = now;
  if (wifiUp) {
    if (_client.connected()) {
      _client.loop();
      if (_startPending && _client.connected()) {
        _startPending = false;
        startSession();
      } else {
        maintain(now);
      }
      processQueue();
    } else {
      if (_startPending) {   // zerwane miedzy polaczeniem a startem sesji
        _startPending = false;
        countFailure();
      }
      _sessionReady = false;
      clearQueue();   // nie wykonujemy starych polecen po przerwie lacznosci
      if (now - _lastReconnect >= currentReconnectIntervalMs()) {
        _lastReconnect = now;
        reconnect();
      }
    }
  } else {
    _sessionReady = false;
    clearQueue();
  }
  trackEvents();
}
