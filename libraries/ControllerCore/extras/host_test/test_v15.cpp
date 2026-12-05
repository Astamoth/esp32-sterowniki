// Testy ControllerCore 1.5.0: encje select w CcHaDiscovery (#60).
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

int main() {
  testSelect();
  printf("%d OK, %d FAIL\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
