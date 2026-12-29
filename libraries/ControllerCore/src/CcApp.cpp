#if __has_include(<PubSubClient.h>)
#include "CcApp.h"
#include <esp_timer.h>

uint32_t CcApp::beginBoot(const CcAppConfig& cfg) {
  _bootNs = cfg.bootNamespace;
  _bootKey = cfg.bootKey;
  uint32_t boots = CcReset::incrementBootCount(cfg.bootNamespace, cfg.bootKey);
  CC_LOG("[START] Powod resetu: %s | licznik startow: %lu\n", CcReset::reasonText(), (unsigned long)boots);
  ccWatchdog.begin(cfg.watchdogMs);
  return boots;
}

bool CcApp::begin(const CcAppConfig& cfg) {
  bool ok = device.begin(cfg.prefix, cfg.deviceName, cfg.model, cfg.swVersion, cfg.manufacturer);

  wifi.begin(cfg.wifi);
  ota.begin(cfg.ota);
  selfDiag.begin(cfg.selfDiag);
  // 1.7.0 (#74): watchdog nieaktywny (blad konfiguracji TWDT w beginBoot) = "Problem sterownika" z NO_WDT.
  selfDiag.setHeldFlag(CcSelfDiag::NoWdt, !ccWatchdog.enabled());

  diag.begin(device.info());
  ha.begin(device.info());
  if (cfg.standardEntries) {
    const CcStdNames& n = cfg.stdNames;
    ccAddSystemEntries(diag, n);
    ccAddWifiEntries(diag, wifi, n);
    ccAddResetEntries(diag, nullptr, n);
    ccAddSelfDiagEntries(diag, selfDiag, n);
    ccAddMqttEntries(diag, mqtt, n);
  }
  CcSelfDiag* sd = &selfDiag;
  diag.setYield([]() { ccWatchdog.feed(); });                    // karmienie watchdoga miedzy publikacjami
  diag.setAfterStates([sd]() { sd->resetLoopWindow(); });        // okno "najdluzszej petli" od ostatniej publikacji

  CcMqttConfig mc = cfg.mqtt;
  mc.availabilityTopic = device.info().availabilityTopic;
  net.setConnectionTimeout(mc.connectTimeoutMs);   // 1.8.0 (#105)
  net.setWriteTimeout(mc.writeTimeoutMs);
  mqtt.begin(mc);
  mqtt.onDiscovery([this]() { return discoveryHook(); });
  mqtt.onSessionReady([this]() { readyHook(); });

  _console = cfg.console;
  _consoleAdded = false;
  snprintf(_consoleTopic, sizeof(_consoleTopic), "%s/konsola", device.prefix());
  snprintf(_consoleReply, sizeof(_consoleReply), "%s/konsola/odp", device.prefix());
  console.begin(ha, diag, mqtt.publisher());
  console.setReplyTopic(_consoleReply);
  console.setDiscovery([this]() { return mqtt.ready() && discoveryHook(); });
  console.setSystemCommands([this](const char* c, const char* a, const CcConsole::ReplyFn& r) { return systemCommand(c, a, r); },
                            " | zeruj_licznik tak");

  _diagIntervalMs = cfg.diagnosticsIntervalMs;
  _lastDiag = millis();
  return ok;
}

int CcApp::addCommand(const char* key, CcCmdKind kind) {
  char topic[CC_MQTT_MAX_TOPIC_LEN];
  if (!CcDevice::validKey(key) || !device.commandTopic(key, topic, sizeof(topic))) {
    CC_LOG("[CC] Invalid command key: %s\n", key ? key : "?");
    return -1;
  }
  return mqtt.addCommandTopic(topic, kind);
}

bool CcApp::discoveryHook() {
  bool ok = true;
  if (_discovery && !_discovery()) ok = false;
  if (!diag.publishDiscovery(mqtt.publisher())) ok = false;   // encje diagnostyczne biblioteki
  return ok;
}

void CcApp::readyHook() {
  diag.publishStates(mqtt.publisher());   // best-effort
  _lastDiag = millis();
  if (_ready) _ready();
}

uint32_t CcApp::loopBegin() {
  selfDiag.beginLoop();
  uint32_t now = millis();
  if (_console && !_consoleAdded) {
    // Temat konsoli rejestrowany po poleceniach szkicu: indeksy polecen szkicu zaczynaja sie od 0.
    _consoleAdded = true;
    if (mqtt.addCommandTopic(_consoleTopic, CcCmdKind::Line) >= 0) {
      CcConsole* c = &console;
      mqtt.onLine([c](uint8_t, const char* line) { c->submit(line, true); });
    }
  }
  wifi.loop(now);
  ota.loop();
  mqtt.loop(now, wifi.connected());
  if (_console) {
    console.pollSerial();
    console.loop();
  }
  return now;
}

void CcApp::loopEnd() {
  uint32_t now = millis();
  if (_diagIntervalMs && now - _lastDiag >= _diagIntervalMs) {
    _lastDiag = now;
    logDiagnostics();
    if (mqtt.ready() && !diag.publishStates(mqtt.publisher())) CC_LOG("[MQTT] Niepelna publikacja diagnostyki.\n");
  }
  selfDiag.reportRssi(millis(), wifi.rssi(), wifi.connected());
  selfDiag.endLoop(ota.spentMs());   // aktualizacja OTA nie jest "wolna petla"
  ccServiceProblemFlag(diag, selfDiag, mqtt.publisher(), mqtt.ready());
  ccWatchdog.feed();
}

void CcApp::logDiagnostics() {
  const CcDeviceInfo& di = device.info();
  CC_LOG("----- DIAGNOSTYKA %s %s (ControllerCore %s) -----\n", device.prefix(), di.swVersion, CC_VERSION);
  CC_LOG("Uptime: %llu s | powod resetu: %s | licznik startow: %lu\n", (unsigned long long)(esp_timer_get_time() / 1000000LL),
         CcReset::reasonText(), (unsigned long)CcReset::bootCount());
  CC_LOG("Heap: wolny %u B | minimum %u B | najwiekszy blok %u B\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(),
         (unsigned)ESP.getMaxAllocHeap());
  char disc[40];
  wifi.formatDisconnectReason(disc, sizeof(disc));
  CC_LOG("Wi-Fi: %s | RSSI %d dBm | reconnecty %lu | ostatnie rozlaczenie: %s\n", wifi.connected() ? "OK" : "BRAK", wifi.rssi(),
         (unsigned long)wifi.reconnectCount(), disc);
  CC_LOG("MQTT: %s | sesja %s | reconnecty %lu | kolejka %u/%u | odrzucone polecenia %lu\n", mqtt.connected() ? "OK" : "BRAK",
         mqtt.ready() ? "GOTOWA" : "NIEGOTOWA", (unsigned long)mqtt.reconnectCount(), (unsigned)mqtt.queueCount(),
         (unsigned)CcMqttSession::queueSize(), (unsigned long)mqtt.droppedCount());
  char reason[64];
  selfDiag.reasonText(reason, sizeof(reason));
  CC_LOG("Self-diag: %s (%s) | najdluzsza petla %lu ms\n", selfDiag.active() ? "PROBLEM" : "OK", reason,
         (unsigned long)selfDiag.loopWindowMax());
  if (_diagLog) _diagLog();
  CC_LOG("-----\n");
}

// 1.7.0 (#67): zerowanie licznika startow (po fazie testow). "tak" chroni przed przypadkowym wyslaniem.
bool CcApp::systemCommand(const char* cmd, const char* args, const CcConsole::ReplyFn& reply) {
  if (strcmp(cmd, "zeruj_licznik") != 0) return false;
  if (strcmp(args, "tak") != 0) {
    reply("zerowanie licznika startow: wyslij \"zeruj_licznik tak\"");
    return true;
  }
  if (!CcReset::resetBootCount(_bootNs, _bootKey)) {
    reply("BLAD: nie udalo sie wyzerowac licznika startow (NVS)");
    return true;
  }
  if (mqtt.ready()) diag.publishEntry("boot_count", mqtt.publisher());
  reply("licznik startow wyzerowany (nastepny start = 1)");
  return true;
}

void CcApp::publishDiagnosticsNow() {
  if (mqtt.ready()) diag.publishStates(mqtt.publisher());
}

bool CcApp::publishText(const char* key, const char* text) {
  char t[CC_MQTT_MAX_TOPIC_LEN];
  return CcDevice::validKey(key) && device.stateTopic(key, t, sizeof(t)) && mqtt.publish(t, text, true);
}
bool CcApp::publishFloat(const char* key, float value, bool valid, uint8_t decimals) {
  char t[CC_MQTT_MAX_TOPIC_LEN];
  return CcDevice::validKey(key) && device.stateTopic(key, t, sizeof(t)) && mqtt.publishFloat(t, value, valid, decimals);
}
bool CcApp::publishInt(const char* key, long value, bool valid) {
  char t[CC_MQTT_MAX_TOPIC_LEN];
  return CcDevice::validKey(key) && device.stateTopic(key, t, sizeof(t)) && mqtt.publishInt(t, value, valid);
}
bool CcApp::publishOnOff(const char* key, bool on) {
  char t[CC_MQTT_MAX_TOPIC_LEN];
  return CcDevice::validKey(key) && device.stateTopic(key, t, sizeof(t)) && mqtt.publishOnOff(t, on);
}
bool CcApp::publishNone(const char* key) {
  char t[CC_MQTT_MAX_TOPIC_LEN];
  return CcDevice::validKey(key) && device.stateTopic(key, t, sizeof(t)) && mqtt.publishNone(t);
}
#endif
