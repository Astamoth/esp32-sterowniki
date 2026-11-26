// Test regresji (B-13): deterministyczny scenariusz sesji MQTT i self-diagnostyki, ktorego caly slad (log biblioteki + dziennik
// atrapy PubSubClient) jest porownywany z zapisanym wzorcem golden_trace.txt. Wzorzec pochodzi z ostatniego wydania
// (1.3.0). Zmiana sladu = zmiana zachowania biblioteki: albo blad, albo swiadoma zmiana (wtedy odswiez wzorzec: UPDATE_GOLDEN=1 sh run.sh
// i opisz zmiane w CHANGELOG).
#include <vector>
#include <string>
#include <cstdio>
#include "ControllerCore.h"

static WiFiClient net;
static PubSubClient client(net);
static CcMqttSession mqtt(client);
static CcSelfDiag sd;

static void dump(const char* label) {
  printf("## t=%lu %s\n", (unsigned long)g_millis, label);
  for (auto& l : g_mqttLog) printf("  %s\n", l.c_str());
  g_mqttLog.clear();
}
static void deliver(const char* t, const char* p) { client.cb((char*)t, (byte*)p, (unsigned)strlen(p)); }

int main() {
  g_millis = 0; g_brokerUp = true;
  CcMqttConfig c; c.server = "192.168.1.10"; c.port = 1883; c.clientId = "GOLD"; c.availabilityTopic = "gold/status";
  mqtt.begin(c);
  mqtt.addCommandTopic("gold/cmd/a"); mqtt.addCommandTopic("gold/cmd/b");
  mqtt.addExternalTopic("inny/temp");
  mqtt.onParse([](uint8_t, const uint8_t* p, unsigned n, bool& on) {
    if (CcMqttSession::payloadEquals(p, n, "ON")) { on = true; return true; }
    if (CcMqttSession::payloadEquals(p, n, "OFF")) { on = false; return true; }
    return false; });
  mqtt.onExecute([](uint8_t i, bool on) { printf("  EXEC %d %s\n", i, on ? "ON" : "OFF"); });
  mqtt.onExternal([](uint8_t i, const uint8_t* p, unsigned n) { printf("  EXT %d %.*s\n", i, (int)n, (const char*)p); });
  mqtt.onSync([]() { g_mqttLog.push_back("HOOK\tsync"); return mqtt.publish("gold/state", "x", true); });
  mqtt.onDiscovery([]() { g_mqttLog.push_back("HOOK\tdiscovery"); return true; });
  mqtt.onSessionReady([]() { g_mqttLog.push_back("HOOK\tready"); });
  dump("begin");
  for (uint32_t t = 0; t <= 30000; t += 1000) {
    g_millis = t; mqtt.loop(t, true);
    if (t == 5000) dump("pierwsze polaczenie");
    if (t == 8000) { deliver("gold/cmd/a", "ON"); deliver("inny/temp", "21.5"); deliver("gold/cmd/b", "bzdura"); }
    if (t == 9000) dump("polecenia");
    if (t == 12000) g_dropConn = true;
    if (t == 13000) { g_dropConn = false; }
    if (t == 20000) dump("utrata i powrot polaczenia");
  }
  g_millis = 31000; mqtt.loop(31000, false); dump("brak Wi-Fi");
  printf("reconnects=%lu dropped=%lu ready=%d\n", (unsigned long)mqtt.reconnectCount(), (unsigned long)mqtt.droppedCount(), (int)mqtt.ready());

  // self-diag z jawnymi progami (wynik nie zalezy od domyslnych)
  CcSelfDiagConfig cfg; cfg.heapLowBytes = 100000; cfg.maxBlockLowBytes = 70000; cfg.loopMaxMs = 4000;
  cfg.leakStreakHours = 3; cfg.leakMinDropBytes = 2000; cfg.hourMs = 10000; cfg.clearHoldMs = 20000;
  g_millis = 100000; sd.begin(cfg);
  int f = sd.addAppFlag("SENSOR_FAIL");
  char buf[64];
  auto show = [&](const char* what) {
    sd.reasonText(buf, sizeof buf);
    printf("SD t=%lu %s active=%d mask=0x%04X reason=%s changed=%d\n", (unsigned long)g_millis, what, (int)sd.active(), (unsigned)sd.mask(), buf, (int)sd.changed());
    sd.markPublished();
  };
  show("start");
  g_millis += 1000; sd.update(g_millis, 5000); show("wolna petla");
  g_millis += 10000; g_freeHeap = 90000; sd.update(g_millis, 10); show("maly heap");
  g_millis += 10000; g_freeHeap = 200000; g_maxAlloc = 50000; sd.update(g_millis, 10); show("fragmentacja");
  g_maxAlloc = 110000;
  sd.setAppFlag(f, true); show("flaga aplikacyjna");
  for (int i = 0; i < 4; i++) { g_millis += 10000; sd.update(g_millis, 10); }
  show("po 40 s");
  sd.setAppFlag(f, false);
  for (int i = 0; i < 4; i++) { g_millis += 10000; sd.update(g_millis, 10); }
  show("koniec");
  // wyciek: nowe minima co godzine
  g_minHeap = 190000;
  for (int i = 0; i < 6; i++) { g_millis += 10000; g_minHeap -= 3000; sd.update(g_millis, 10); }
  show("wyciek");
  return 0;
}
