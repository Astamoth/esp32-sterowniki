// Testy ControllerCore 1.5.0: encje select w CcHaDiscovery (#60), kolejnosc publikacji "Problem sterownika" (#47).
#include <vector>
#include <string>
#include <cstdio>
#include <cstring>
#include "ControllerCore.h"

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("  FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

static void testSelect() {
  printf("[test] discovery: select z opcjami (#60)\n");
  CcDeviceInfo info; info.deviceIdentifier = "esp32_kolektor_01"; info.deviceName = "Sterownik Basenu i Kolektora";
  info.manufacturer = "DIY"; info.model = "ESP32 Pool Controller"; info.swVersion = "5.5R"; info.availabilityTopic = "kolektor/status";
  CcHaDiscovery ha; ha.begin(info);
  static const char* const opts[] = { "auto", "reczne ON", "reczne OFF" };
  CcHaEntity e; e.component = "select"; e.nodeId = "kolektor"; e.objectId = "tryb"; e.uniqueId = "kolektor_tryb";
  e.name = "Tryb pompy obiegowej"; e.stateTopic = "kolektor/automatyka/tryb"; e.commandTopic = "kolektor/cmd/tryb";
  e.options = opts; e.optionCount = 3;
  char topic[160], json[896];
  CHECK(ha.build(e, topic, sizeof(topic), json, sizeof(json)));
  CHECK(strcmp(topic, "homeassistant/select/kolektor/tryb/config") == 0);
  CHECK(strstr(json, "\"options\":[\"auto\",\"reczne ON\",\"reczne OFF\"]") != nullptr);
  FILE* f = fopen("/tmp/cc_ha15.jsonl", "w");
  fprintf(f, "%s\t%s\n", topic, json);

  // bez opcji (lub optionCount = 0): brak klucza, JSON jak w 1.4.0
  char json2[896];
  e.optionCount = 0;
  CHECK(ha.build(e, topic, sizeof(topic), json2, sizeof(json2)));
  CHECK(strstr(json2, "options") == nullptr);
  e.options = nullptr; e.optionCount = 3;
  CHECK(ha.build(e, topic, sizeof(topic), json2, sizeof(json2)));
  CHECK(strstr(json2, "options") == nullptr);
  fprintf(f, "%s\t%s\n", "homeassistant/select/bez_opcji/config", json2);
  fclose(f);

  // za maly bufor: build zwraca false
  char small[64];
  e.options = opts;
  CHECK(!ha.build(e, topic, sizeof(topic), small, sizeof(small)));
}

static WiFiClient net;
static PubSubClient client(net);
static CcMqttSession mqtt(client);
static CcDeviceInfo g_info;
static CcDiagnostics g_diag;   // globalne jak w szkicach: hook przed online trzyma wskazniki
static CcSelfDiag g_sd;

static int idx(const std::vector<std::string>& v, const std::string& prefix) {
  for (size_t i = 0; i < v.size(); i++) if (v[i].rfind(prefix, 0) == 0) return (int)i;
  return -1;
}

static void testProblemOrder() {
  printf("[test] ccServiceProblemFlag: opis przed flaga (#47)\n");
  CcDeviceInfo info; info.topicPrefix = "dev";
  CcSelfDiag sd; sd.begin();
  CcDiagnostics d; d.begin(info); ccAddProblemReasonEntry(d, sd); ccAddProblemEntry(d, sd);
  std::vector<std::string> out;
  CcPublishFn sink = [&](const char* t, const char*, bool) { out.push_back(t); return true; };
  sd.update(1000, 99999);
  ccServiceProblemFlag(d, sd, sink, true);
  CHECK(out.size() == 2 && out[0] == "dev/diagnostics/problem_reason" && out[1] == "dev/diagnostics/problem");
  CHECK(!sd.changed());
  // blad publikacji opisu: flagi nie wysylamy, zmiana zostaje do ponowienia
  CcSelfDiag sd2; sd2.begin();
  CcDiagnostics d2; d2.begin(info); ccAddProblemReasonEntry(d2, sd2); ccAddProblemEntry(d2, sd2);
  sd2.update(1000, 99999);
  out.clear();
  CcPublishFn failReason = [&](const char* t, const char*, bool) { out.push_back(t); return std::string(t).find("problem_reason") == std::string::npos; };
  ccServiceProblemFlag(d2, sd2, failReason, true);
  CHECK(out.size() == 1 && sd2.changed());
}

static void testProblemBeforeOnline() {
  printf("[test] sesja: Problem sterownika przed online (#47)\n");
  g_info.topicPrefix = "kolektor"; g_info.availabilityTopic = "kolektor/status";
  g_sd.begin();
  g_diag.begin(g_info);
  ccAddSelfDiagEntries(g_diag, g_sd);   // rejestruje hook przed online
  g_mqttLog.clear(); client._c = false; g_brokerUp = true; g_millis = 0;
  CcMqttConfig c; c.server = "10.0.0.1"; c.availabilityTopic = "kolektor/status";
  mqtt.begin(c);
  mqtt.onSync([]() { g_mqttLog.push_back("HOOK\tsync"); return true; });
  mqtt.loop(5000, true); mqtt.loop(5005, true);   // polaczenie, potem start sesji (1.8.0, #105)
  CHECK(mqtt.ready());
  int sync = idx(g_mqttLog, "HOOK\tsync");
  int reason = idx(g_mqttLog, "PUB\tkolektor/diagnostics/problem_reason\t");
  int flag = idx(g_mqttLog, "PUB\tkolektor/diagnostics/problem\t");
  int online = idx(g_mqttLog, "PUB\tkolektor/status\tonline");
  CHECK(sync >= 0 && reason > sync && flag > reason && online > flag);
  CHECK(flag >= 0 && g_mqttLog[flag] == "PUB\tkolektor/diagnostics/problem\tOFF\t1");   // swiezy stan, retained

  // blad publikacji flagi: brak online, ponowienie przy nastepnej probie
  client._c = false; g_mqttLog.clear(); g_failPublishContains = "diagnostics/problem";
  mqtt.loop(20000, true); mqtt.loop(20005, true);
  CHECK(!mqtt.ready() && idx(g_mqttLog, "PUB\tkolektor/status\tonline") < 0);
  g_failPublishContains.clear();
  for (uint32_t t = 25000; t <= 60000 && !mqtt.ready(); t += 5000) mqtt.loop(t, true);
  CHECK(mqtt.ready());
  CcMqttSession::setBeforeOnline(nullptr);
}

int main() {
  testSelect(); testProblemOrder(); testProblemBeforeOnline();
  printf("%d OK, %d FAIL\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
