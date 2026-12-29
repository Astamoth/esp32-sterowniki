// Testy ControllerCore 1.3.0: tematy zewnetrzne (tylko odczyt) w CcMqttSession i CcRemoteValue.
#include <vector>
#include <string>
#include <cstdio>
#include "ControllerCore.h"

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("  FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

static WiFiClient net;
static PubSubClient client(net);
static CcMqttSession mqtt(client);
// 1.8.0 (#105): polaczenie w jednym obiegu, start sesji w nastepnym.
static void connectAt(uint32_t t) { mqtt.loop(t, true); mqtt.loop(t, true); }
static std::vector<std::string> g_ext;
static void deliver(const char* topic, const char* payload) { client.cb((char*)topic, (byte*)payload, (unsigned)strlen(payload)); }

static bool hasLog(const char* needle) {
  for (auto& l : g_mqttLog) if (l.find(needle) != std::string::npos) return true;
  return false;
}

static void testExternalTopics() {
  printf("[test] tematy zewnetrzne\n");
  g_mqttLog.clear(); client._c = false; g_brokerUp = true; g_millis = 0;
  CcMqttConfig c; c.server = "10.0.0.1"; c.availabilityTopic = "co/status";
  mqtt.begin(c);
  int cmd = mqtt.addCommandTopic("co/cmd/x");
  int e0 = mqtt.addExternalTopic("kolektor/aht/temp");
  int e1 = mqtt.addExternalTopic("kolektor/status");
  CHECK(cmd == 0 && e0 == 0 && e1 == 1);
  CHECK(mqtt.addExternalTopic(nullptr) == -1);
  char longTopic[200]; memset(longTopic, 'a', 199); longTopic[199] = 0;
  CHECK(mqtt.addExternalTopic(longTopic) == -1);
  for (int i = 2; i < CC_MQTT_MAX_EXTERNAL_TOPICS; i++) CHECK(mqtt.addExternalTopic("x/y") == i);
  CHECK(mqtt.addExternalTopic("za/duzo") == -1);
  mqtt.onParse([](uint8_t, const uint8_t*, unsigned, bool&) { return false; });
  mqtt.onExecute([](uint8_t, bool) {});
  mqtt.onExternal([](uint8_t i, const uint8_t* p, unsigned n) {
    g_ext.push_back(std::to_string(i) + ":" + std::string((const char*)p, n)); });
  mqtt.onSync([]() { return true; });
  // przed polaczeniem/gotowa sesja temat zewnetrzny jest obslugiwany (retained przychodzi zaraz po subskrypcji)
  deliver("kolektor/aht/temp", "21.50");
  CHECK(g_ext.size() == 1 && g_ext[0] == "0:21.50" && mqtt.droppedCount() == 0);
  connectAt(5000);
  CHECK(mqtt.ready());
  CHECK(hasLog("SUB\tkolektor/aht/temp") && hasLog("SUB\tkolektor/status") && hasLog("SUB\tco/cmd/x"));
  // retained tematow zewnetrznych NIE jest czyszczone (czyszczone sa tylko polecenia)
  CHECK(!hasLog("PUB\tkolektor/aht/temp") );
  g_ext.clear();
  deliver("kolektor/status", "online"); deliver("kolektor/aht/temp", "unknown");
  CHECK(g_ext.size() == 2 && g_ext[0] == "1:online" && g_ext[1] == "0:unknown");
  deliver("nieznany/temat", "1");
  CHECK(g_ext.size() == 2 && mqtt.droppedCount() == 1);
  // blad subskrypcji tematu zewnetrznego = sesja niegotowa
  g_failSubscribe = true; client._c = false; connectAt(20000);
  g_failSubscribe = false;
  CHECK(!mqtt.ready());
}

static void testRemoteValue() {
  printf("[test] CcRemoteValue\n");
  CcRemoteValue v(1000);
  CHECK(!v.valid(0) && v.ageMs(0) == 0xFFFFFFFFUL);
  CHECK(v.onPayload((const uint8_t*)"21.50", 5, 100));
  CHECK(v.valid(100) && v.value() == 21.5f && v.ageMs(600) == 500);
  CHECK(v.valid(1100) && !v.valid(1101));               // swiezosc: do staleMs wlacznie
  CHECK(v.onPayload((const uint8_t*)"-3", 2, 5000) && v.valid(5000) && v.value() == -3.0f);
  CHECK(!v.onPayload((const uint8_t*)"unknown", 7, 5100) && !v.valid(5100));   // "unknown" = brak danych
  CHECK(v.onPayload((const uint8_t*)"1013.2", 6, 5200) && v.valid(5200));
  CHECK(!v.onPayload((const uint8_t*)"", 0, 5300) && !v.valid(5300));
  CHECK(!v.onPayload((const uint8_t*)"nan", 3, 5300) && !v.valid(5300));
  // zrodlo offline: brak danych; po powrocie online liczy sie najnowsza odebrana liczba
  v.onPayload((const uint8_t*)"20", 2, 6000);
  v.setSourceOnline(false); CHECK(!v.valid(6000));
  v.onPayload((const uint8_t*)"20", 2, 6100); CHECK(!v.valid(6100));
  v.setSourceOnline(true); CHECK(v.valid(6100));   // liczba odebrana w trakcie offline jest swieza po powrocie online
  v.onPayload((const uint8_t*)"22", 2, 6200); CHECK(v.valid(6200) && v.value() == 22.0f);
  // przepelnienie millis()
  CcRemoteValue w(1000);
  w.onPayload((const uint8_t*)"5", 1, 0xFFFFFF00UL);
  CHECK(w.valid((uint32_t)(0xFFFFFF00UL + 500)) && w.valid(100) && !w.valid(2000));
  // odczyt przyszedl kilka ms po chwili "now" z poczatku obiegu: nie moze byc uznany za stary
  CcRemoteValue x(1000); x.onPayload((const uint8_t*)"7", 1, 1010);
  CHECK(x.valid(1000) && x.ageMs(1000) == 0);
  w.setStaleMs(5000); CHECK(w.valid(2000));
}

int main() {
  testExternalTopics(); testRemoteValue();
  printf("\nPASS: %d  FAIL: %d\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
