// Przebieg szkicu na komputerze (atrapy Arduino, Wi-Fi, MQTT, czujnikow): setup(), sesja MQTT, kilkadziesiat sekund
// pracy, polecenia z discovery i konsola. Dziennik MQTT trafia do pliku; sprawdza go check.py.
// Nie zastepuje kompilacji pod ESP32 ani testu na sprzecie: sprawdza tematy, encje i kolejnosc publikacji.
#include <ControllerCore.h>
#include <string>
#include <vector>
#include <cstdio>
#include <cstring>

void setup();
void loop();
extern CcApp app;

static void deliver(const std::string& t, const std::string& p) {
  app.client.cb((char*)t.c_str(), (byte*)p.c_str(), (unsigned)p.size());
}

static std::string field(const std::string& json, const char* key) {
  std::string k = std::string("\"") + key + "\":\"";
  size_t a = json.find(k);
  if (a == std::string::npos) return "";
  a += k.size();
  size_t b = json.find('"', a);
  return json.substr(a, b - a);
}

int main(int argc, char** argv) {
  const char* out = argc > 1 ? argv[1] : "/tmp/sketch_mqtt.log";
  g_wifiStatus = WL_CONNECTED;
  g_brokerUp = true;
  setup();
  for (int i = 0; i < 20000 && !app.ready(); i++) loop();
  if (!app.ready()) { printf("FAIL: sesja MQTT niegotowa\n"); return 1; }
  for (int i = 0; i < 14000; i++) loop();   // ok. 70 s pracy (delay w loop)

  // polecenia: dla kazdej encji z command_topic typowy payload
  std::vector<std::pair<std::string, std::string>> cmds;
  for (const std::string& line : g_mqttLog) {
    if (line.rfind("PUB\thomeassistant/", 0) != 0) continue;
    size_t t1 = line.find('\t', 4);
    std::string topic = line.substr(4, t1 - 4);
    std::string json = line.substr(t1 + 1);
    std::string ct = field(json, "command_topic");
    if (ct.empty()) continue;
    std::string payload = "ON";
    if (topic.find("/valve/") != std::string::npos) payload = "OPEN";
    else if (topic.find("/select/") != std::string::npos) payload = "reczne OFF";
    else if (topic.find("/number/") != std::string::npos) payload = "25.5";
    bool dup = false;
    for (auto& c : cmds) if (c.first == ct) dup = true;
    if (!dup) cmds.push_back({ct, payload});
  }
  for (auto& c : cmds) {
    g_mqttLog.push_back("MARK\t" + c.first + "\t" + c.second);
    deliver(c.first, c.second);
    for (int i = 0; i < 50; i++) loop();
  }
  // konsola przez MQTT
  char topic[64];
  snprintf(topic, sizeof(topic), "%s/konsola", app.device.prefix());
  g_mqttLog.push_back("MARK\tkonsola");
  deliver(topic, "encje");
  for (int i = 0; i < 5; i++) loop();

  FILE* f = fopen(out, "w");
  for (const std::string& line : g_mqttLog) fprintf(f, "%s\n", line.c_str());
  fclose(f);
  printf("przebieg OK: %u wpisow w dzienniku MQTT, polecen: %u\n", (unsigned)g_mqttLog.size(), (unsigned)cmds.size());
  return 0;
}
