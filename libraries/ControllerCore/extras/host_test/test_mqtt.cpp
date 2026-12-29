// Testy CcMqttSession, CcHaDiscovery oraz pojedynczych encji diagnostycznych (1.1.0).
#include <vector>
#include <string>
#include <cstdio>
#include "ControllerCore.h"
#include "esp_timer.h"

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("  FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

static WiFiClient net;
static PubSubClient client(net);
static CcMqttSession mqtt(client);
// 1.8.0 (#105): polaczenie w jednym obiegu, start sesji w nastepnym.
static void connectAt(uint32_t t) { mqtt.loop(t, true); mqtt.loop(t, true); }
static std::vector<std::string> g_exec;     // wykonane polecenia: "idx:ON"
static bool g_syncOk = true, g_discoveryOk = true;
static int g_readyCalls = 0;

static void resetWorld() {
  g_mqttLog.clear(); g_exec.clear(); g_failPublishContains.clear(); g_failSubscribe = false;
  g_brokerUp = true; g_dropConn = false; g_syncOk = true; g_discoveryOk = true; g_readyCalls = 0;
  client._c = false;
}
static void setupSession() {
  CcMqttConfig c;
  c.server = "192.168.1.10"; c.port = 1883; c.clientId = "TEST_CLIENT"; c.availabilityTopic = "test/status";
  mqtt.begin(c);
  mqtt.addCommandTopic("test/cmd/a");
  mqtt.addCommandTopic("test/cmd/b");
  mqtt.onParse([](uint8_t, const uint8_t* p, unsigned n, bool& on) {
    if (CcMqttSession::payloadEquals(p, n, "ON")) { on = true; return true; }
    if (CcMqttSession::payloadEquals(p, n, "OFF")) { on = false; return true; }
    return false; });
  mqtt.onExecute([](uint8_t i, bool on) { g_exec.push_back(std::to_string(i) + (on ? ":ON" : ":OFF")); });
  mqtt.onSync([]() { g_mqttLog.push_back("HOOK\tsync"); return g_syncOk && mqtt.publish("test/state", "x", true); });
  mqtt.onDiscovery([]() { g_mqttLog.push_back("HOOK\tdiscovery"); return g_discoveryOk; });
  mqtt.onSessionReady([]() { g_readyCalls++; g_mqttLog.push_back("HOOK\tready"); });
}
static void deliver(const char* topic, const char* payload) {
  client.cb((char*)topic, (byte*)payload, (unsigned)strlen(payload));
}
static std::string join(const std::vector<std::string>& v) { std::string s; for (auto& x : v) s += x + "|"; return s; }

static void testConnectSequence() {
  printf("[test] sesja: kolejnosc polaczenia\n");
  resetWorld(); g_millis = 0; setupSession();
  CHECK(mqtt.addCommandTopic("0123456789012345678901234567890123456789012345678901234567890123456789012345678901234567890123456789") == -1); // za dlugi
  std::vector<std::string> cfg = g_mqttLog;
  CHECK(cfg.size() == 4 && cfg[0] == "CFG\tserver\t192.168.1.10:1883" && cfg[1] == "CFG\tbuffer\t1024" &&
        cfg[2] == "CFG\tkeepalive\t30" && cfg[3] == "CFG\tsockettimeout\t2");
  g_mqttLog.clear();
  mqtt.loop(4000, true);                          // za wczesnie
  CHECK(g_mqttLog.empty() && !mqtt.ready());
  mqtt.loop(5000, true);                          // obieg 1: tylko polaczenie (LWT: qos 1, retained)
  CHECK(g_mqttLog.size() == 1 && g_mqttLog[0] == "CONNECT\tTEST_CLIENT\ttest/status\t1\t1\toffline\tok");
  CHECK(mqtt.connected() && !mqtt.ready());
  g_mqttLog.clear();
  mqtt.loop(5005, true);                          // obieg 2: start sesji od razu, bez czekania reconnectIntervalMs
  std::vector<std::string> expect = {
    "PUB\ttest/cmd/a\t\t1", "PUB\ttest/cmd/b\t\t1",                  // czyszczenie retained PRZED subskrypcja
    "SUB\ttest/cmd/a", "SUB\ttest/cmd/b",
    "HOOK\tsync", "PUB\ttest/state\tx\t1",
    "PUB\ttest/status\tonline\t1",                                   // online dopiero po synchronizacji stanow
    "HOOK\tdiscovery", "HOOK\tready" };
  if (g_mqttLog != expect) { printf("  got: %s\n", join(g_mqttLog).c_str()); }
  CHECK(g_mqttLog == expect);
  CHECK(mqtt.ready() && mqtt.reconnectCount() == 0);                 // pierwsze polaczenie nie jest reconnectem
}

static void testCommands() {
  printf("[test] sesja: polecenia i kolejka\n");
  resetWorld(); g_millis = 0; setupSession();
  deliver("test/cmd/a", "ON");                                       // przed gotowa sesja
  CHECK(mqtt.droppedCount() == 1 && mqtt.queueCount() == 0);
  connectAt(5000);
  CHECK(mqtt.ready());
  deliver("test/cmd/a", "ON"); deliver("test/cmd/b", "OFF");
  CHECK(mqtt.queueCount() == 2);
  mqtt.loop(5010, true); CHECK(g_exec.size() == 1 && g_exec[0] == "0:ON");    // maks. 1 polecenie na obieg
  mqtt.loop(5020, true); CHECK(g_exec.size() == 2 && g_exec[1] == "1:OFF");   // FIFO
  mqtt.loop(5030, true); CHECK(g_exec.size() == 2);
  deliver("test/cmd/a", "on");     CHECK(mqtt.droppedCount() == 2);  // zly format (parse zwraca false)
  deliver("test/cmd/a", "TOGGLE"); CHECK(mqtt.droppedCount() == 3);
  deliver("zly/temat", "ON");      CHECK(mqtt.droppedCount() == 4);  // nieznany temat
  CHECK(mqtt.queueCount() == 0);
  client.cb(nullptr, nullptr, 0);  CHECK(mqtt.droppedCount() == 5);
  // przepelnienie: rozmiar 12
  CHECK(CcMqttSession::queueSize() == 12);
  for (int i = 0; i < 14; i++) deliver("test/cmd/a", (i % 2) ? "OFF" : "ON");
  CHECK(mqtt.queueCount() == 12 && mqtt.droppedCount() == 7);
  g_exec.clear();
  for (int i = 0; i < 12; i++) mqtt.loop(5100 + i * 10, true);
  CHECK(g_exec.size() == 12 && g_exec[0] == "0:ON" && g_exec[1] == "0:OFF");
  // funkcje pomocnicze
  CHECK(CcMqttSession::payloadEqualsIgnoreCase((const uint8_t*)"oPeN", 4, "OPEN"));
  CHECK(!CcMqttSession::payloadEqualsIgnoreCase((const uint8_t*)"OPENX", 5, "OPEN"));
  CHECK(!CcMqttSession::payloadEquals((const uint8_t*)"on", 2, "ON"));
}

static void testLossAndReconnect() {
  printf("[test] sesja: utrata lacznosci i reconnect\n");
  resetWorld(); g_millis = 0; setupSession();
  connectAt(5000); CHECK(mqtt.ready());
  deliver("test/cmd/a", "ON"); CHECK(mqtt.queueCount() == 1);
  g_dropConn = true;                                                  // broker znika
  mqtt.loop(5010, true);
  CHECK(!mqtt.ready() && mqtt.queueCount() == 0);                    // kolejka wyczyszczona, brak wykonania starego polecenia
  CHECK(g_exec.empty());
  g_mqttLog.clear();
  mqtt.loop(9000, true); CHECK(g_mqttLog.empty());                   // proba dopiero po 5 s od poprzedniej
  g_dropConn = false;
  connectAt(10010);
  CHECK(mqtt.ready() && mqtt.reconnectCount() == 1);                 // udany reconnect policzony
  // Wi-Fi znika: brak prob polaczenia, sesja niegotowa, kolejka pusta
  deliver("test/cmd/b", "ON"); g_mqttLog.clear();
  mqtt.loop(20000, false);
  CHECK(!mqtt.ready() && mqtt.queueCount() == 0 && g_mqttLog.empty());
  CHECK(mqtt.droppedCount() == 0);
  deliver("test/cmd/b", "ON"); CHECK(mqtt.droppedCount() == 1);      // niegotowa sesja: odrzucone
  // polaczenie nieudane: broker down
  g_brokerUp = false; client._c = false; g_dropConn = false;
  mqtt.loop(30000, true);
  CHECK(!mqtt.connected() && !mqtt.ready());
}

static void testSyncAndDiscoveryFailures() {
  printf("[test] sesja: bledy synchronizacji, discovery, czyszczenia retained\n");
  // synchronizacja stanow nieudana -> sesja niegotowa, ponowienie po 5 s, brak "online"
  resetWorld(); g_millis = 0; setupSession();
  g_failPublishContains = "test/state";
  connectAt(5000);
  CHECK(mqtt.connected() && !mqtt.ready());
  bool online = false; for (auto& l : g_mqttLog) if (l == "PUB\ttest/status\tonline\t1") online = true;
  CHECK(!online);
  g_failPublishContains.clear(); g_mqttLog.clear();
  mqtt.loop(7000, true); CHECK(!mqtt.ready());                       // za wczesnie
  mqtt.loop(10000, true); CHECK(mqtt.ready());                       // ponowiona synchronizacja
  // discovery niekompletne -> ponawiane co 30 s, bez rozlaczania
  resetWorld(); g_millis = 0; setupSession(); g_discoveryOk = false;
  connectAt(5000);
  CHECK(mqtt.ready() && g_readyCalls == 1);
  g_mqttLog.clear();
  mqtt.loop(20000, true); CHECK(g_mqttLog.empty());                   // przed 30 s
  mqtt.loop(35000, true);
  CHECK(!g_mqttLog.empty() && g_mqttLog[0] == "HOOK\tdiscovery");    // ponowienie
  g_discoveryOk = true; g_mqttLog.clear();
  mqtt.loop(65000, true); CHECK(g_mqttLog.size() == 1);              // udane, pending zdjete
  g_mqttLog.clear(); mqtt.loop(100000, true); CHECK(g_mqttLog.empty());
  CHECK(g_readyCalls == 1);                                           // onSessionReady tylko po synchronizacji
  // czyszczenie retained nieudane -> rozlaczenie, brak subskrypcji
  resetWorld(); g_millis = 0; setupSession(); g_failPublishContains = "test/cmd/b";
  connectAt(5000);
  bool sub = false, disc = false;
  for (auto& l : g_mqttLog) { if (l.rfind("SUB", 0) == 0) sub = true; if (l == "DISCONNECT") disc = true; }
  CHECK(!sub && disc && !mqtt.connected() && !mqtt.ready());
  // subskrypcja nieudana -> rozlaczenie
  resetWorld(); g_millis = 0; setupSession(); g_failSubscribe = true;
  connectAt(5000);
  CHECK(!mqtt.connected() && !mqtt.ready());
}

static void testDiscovery() {
  printf("[test] CcHaDiscovery\n");
  CcDeviceInfo info;
  info.availabilityTopic = "kolektor/status"; info.deviceIdentifier = "esp32_kolektor_01";
  info.deviceName = "Sterownik Basenu i Kolektora"; info.manufacturer = "DIY"; info.model = "ESP32 Pool Controller"; info.swVersion = "9.9";
  CcHaDiscovery ha; ha.begin(info);
  FILE* f = fopen("/tmp/cc_ha.jsonl", "w");
  auto dump = [&](const CcHaEntity& e, std::string* topicOut = nullptr) {
    char t[160], j[768]; bool ok = ha.build(e, t, sizeof(t), j, sizeof(j));
    CHECK(ok); fprintf(f, "%s\t%s\n", t, j); if (topicOut) *topicOut = t; return std::string(j); };
  std::string topic;
  CcHaEntity sensor; sensor.component = "sensor"; sensor.nodeId = "kolektor"; sensor.objectId = "temp_przed";
  sensor.name = "Temperatura przed kolektorem"; sensor.uniqueId = "temp_przed"; sensor.stateTopic = "kolektor/temp_przed";
  sensor.deviceClass = "temperature"; sensor.unit = "°C"; sensor.stateClass = "measurement";
  std::string j1 = dump(sensor, &topic);
  CHECK(topic == "homeassistant/sensor/kolektor/temp_przed/config");
  CHECK(j1.find("\"unit_of_measurement\":\"°C\"") != std::string::npos);
  CHECK(j1.find("command_topic") == std::string::npos && j1.find("optimistic") == std::string::npos);
  CcHaEntity sw; sw.component = "switch"; sw.nodeId = "kolektor"; sw.objectId = "pompa_piaskowa"; sw.name = "Pompa Piaskowa";
  sw.uniqueId = "pompa_piaskowa"; sw.stateTopic = "kolektor/state/piaskowa"; sw.commandTopic = "kolektor/cmd/piaskowa";
  sw.payloadOn = "ON"; sw.payloadOff = "OFF"; sw.optimistic = 0;
  std::string j2 = dump(sw);
  CHECK(j2.find("\"optimistic\":false") != std::string::npos && j2.find("\"payload_on\":\"ON\"") != std::string::npos);
  CcHaEntity valve; valve.component = "valve"; valve.objectId = "irrigation_controller_v2_valve_01"; valve.name = "Zawor 1";
  valve.uniqueId = "esp32_irrigation_v2_valve_01"; valve.defaultEntityId = "valve.irrigation_valve_01";
  valve.commandTopic = "v/01/set"; valve.stateTopic = "v/01/state"; valve.payloadOpen = "OPEN"; valve.payloadClose = "CLOSE";
  valve.stateOpen = "open"; valve.stateClosed = "closed"; valve.optimistic = 0; valve.reportsPosition = 0; valve.deviceClass = "water";
  std::string j3 = dump(valve, &topic);
  CHECK(topic == "homeassistant/valve/irrigation_controller_v2_valve_01/config");
  CHECK(j3.find("\"reports_position\":false") != std::string::npos && j3.find("\"payload_close\":\"CLOSE\"") != std::string::npos);
  CcHaEntity bin; bin.component = "binary_sensor"; bin.nodeId = "kolektor"; bin.objectId = "deszcz_bin"; bin.name = "Wykrywanie deszczu";
  bin.uniqueId = "deszcz_bin"; bin.stateTopic = "kolektor/deszcz/stan"; bin.deviceClass = "moisture";
  dump(bin);
  CcHaEntity quote; quote.component = "sensor"; quote.objectId = "q"; quote.name = "Nazwa \"w cudzyslowie\" i \\ ukosnik"; quote.stateTopic = "s";
  dump(quote);
  fclose(f);
  // publish + bledy
  std::vector<std::pair<std::string, std::string>> out;
  CcPublishFn sink = [&](const char* t, const char* p, bool r) { out.push_back({ t, p }); return r; };
  CHECK(ha.publish(sensor, sink) && out.size() == 1);
  CcHaEntity bad; CHECK(!ha.publish(bad, sink));                      // brak objectId / name
  CcPublishFn fail = [](const char*, const char*, bool) { return false; };
  CHECK(!ha.publish(sensor, fail));
}

static void testStdEntries() {
  printf("[test] pojedyncze encje diagnostyczne\n");
  g_freeHeap = 1234; g_millis = 0;
  CcDiagnostics d; CcDeviceInfo info; d.begin(info);
  CHECK(ccAddUptimeEntry(d) && ccAddFreeHeapEntry(d) && d.count() == 2);
  resetWorld(); setupSession(); connectAt(5000);
  ccAddMqttEntries(d, mqtt);
  CHECK(d.count() == 4);
  std::vector<std::pair<std::string, std::string>> out;
  CcPublishFn sink = [&](const char* t, const char* p, bool) { out.push_back({ t, p }); return true; };
  deliver("zly", "ON");                                               // 1 odrzucone
  d.publishStates(sink);
  bool okHeap = false, okDrop = false, okRec = false;
  for (auto& m : out) {
    if (m.first == "device/diagnostics/free_heap" && m.second == "1234") okHeap = true;
    if (m.first == "device/diagnostics/dropped_commands" && m.second == "1") okDrop = true;
    if (m.first == "device/diagnostics/mqtt_reconnects" && m.second == "0") okRec = true;
  }
  CHECK(okHeap && okDrop && okRec);
  // ccServiceProblemFlag
  CcSelfDiag sd; sd.begin();
  CcDiagnostics d2; d2.begin(info); ccAddProblemReasonEntry(d2, sd); ccAddProblemEntry(d2, sd);
  out.clear();
  sd.update(1000, 99999);                                              // wolna petla -> flaga
  ccServiceProblemFlag(d2, sd, sink, false);
  CHECK(out.empty() && sd.changed());                                 // sesja niegotowa: nic nie wysylamy
  ccServiceProblemFlag(d2, sd, sink, true);
  CHECK(out.size() == 2 && !sd.changed());
  bool on = false, why = false;
  for (auto& m : out) { if (m.second == "ON") on = true; if (m.second == "SLOW_LOOP") why = true; }
  CHECK(on && why);
  out.clear(); ccServiceProblemFlag(d2, sd, sink, true); CHECK(out.empty());
}

int main() {
  testConnectSequence(); testCommands(); testLossAndReconnect(); testSyncAndDiscoveryFailures(); testDiscovery(); testStdEntries();
  printf("\nPASS: %d  FAIL: %d\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
