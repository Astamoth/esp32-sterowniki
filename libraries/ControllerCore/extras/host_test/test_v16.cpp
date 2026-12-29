// Testy ControllerCore 1.6.0: wspolny schemat tematow i encji, helpery publikacji, konsola (#63), fasada CcApp (#27).
#include <vector>
#include <string>
#include <cstdio>
#include <cstring>
#include "ControllerCore.h"
#include "Preferences.h"
extern uint32_t g_wdtTimeout;

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("  FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

static int idx(const std::vector<std::string>& v, const std::string& prefix) {
  for (size_t i = 0; i < v.size(); i++) if (v[i].rfind(prefix, 0) == 0) return (int)i;
  return -1;
}
static int countPrefix(const std::vector<std::string>& v, const std::string& prefix) {
  int n = 0;
  for (auto& s : v) if (s.rfind(prefix, 0) == 0) n++;
  return n;
}

// Jedna sesja MQTT w programie: ta z fasady.
static CcApp app;

static void testDevice() {
  printf("[test] CcDevice: schemat z prefiksu\n");
  CcDevice d;
  CHECK(!d.begin("Basen", "x", "y", "1"));          // wielkie litery
  CHECK(!d.begin("", "x", "y", "1"));
  CHECK(!d.begin("basen/x", "x", "y", "1"));
  CHECK(!d.begin("a_bardzo_dlugi_prefiks_ponad_limit", "x", "y", "1"));
  CHECK(d.begin("basen", "Sterownik basenu", "ESP32-WROOM-32U", "5.6R"));
  const CcDeviceInfo& i = d.info();
  CHECK(strcmp(i.availabilityTopic, "basen/status") == 0);
  CHECK(strcmp(i.uniquePrefix, "esp32_basen") == 0 && strcmp(i.deviceIdentifier, "esp32_basen") == 0);
  CHECK(strcmp(i.nodeId, "basen") == 0 && strcmp(i.topicPrefix, "basen") == 0);
  CHECK(strcmp(i.manufacturer, "DIY") == 0 && strcmp(i.swVersion, "5.6R") == 0);
  char t[64];
  CHECK(d.stateTopic("temp_przed", t, sizeof(t)) && strcmp(t, "basen/temp_przed") == 0);
  CHECK(d.commandTopic("pompa_piaskowa", t, sizeof(t)) && strcmp(t, "basen/pompa_piaskowa/set") == 0);
  CHECK(d.uniqueId("zawor_01", t, sizeof(t)) && strcmp(t, "esp32_basen_zawor_01") == 0);
  CHECK(!d.stateTopic("temp_przed", t, 8));          // za maly bufor
  CHECK(CcDevice::validKey("zawor_01") && !CcDevice::validKey("Zawor") && !CcDevice::validKey("a b") && !CcDevice::validKey(""));
}

static void testDiagSchema() {
  printf("[test] diagnostyka: discovery we wspolnym schemacie\n");
  CcDevice d; d.begin("co", "Sterownik pompy CO", "nanoESP32-C6", "1.4R");
  CcDiagnostics diag; diag.begin(d.info());
  ccAddUptimeEntry(diag);
  ccAddProblemEntry(diag, app.selfDiag);
  char topic[160], json[640], st[96];
  CHECK(diag.buildDiscovery(*diag.entry(0), topic, sizeof(topic), json, sizeof(json)));
  CHECK(strcmp(topic, "homeassistant/sensor/co/uptime/config") == 0);
  CHECK(strstr(json, "\"unique_id\":\"esp32_co_uptime\"") && strstr(json, "\"state_topic\":\"co/diagnostics/uptime\""));
  CHECK(strstr(json, "\"availability_topic\":\"co/status\"") && strstr(json, "\"identifiers\":[\"esp32_co\"]"));
  CHECK(diag.buildDiscovery(*diag.entry(1), topic, sizeof(topic), json, sizeof(json)));
  CHECK(strcmp(topic, "homeassistant/binary_sensor/co/problem/config") == 0);
  diag.stateTopic(*diag.find("problem"), st, sizeof(st));
  CHECK(strcmp(st, "co/diagnostics/problem") == 0);
  CHECK(diag.find("brak") == nullptr && diag.entry(5) == nullptr);
  // bez nodeId: jak w 1.5
  CcDeviceInfo old; old.objectPrefix = "kolektor";
  CcDiagnostics d2; d2.begin(old); ccAddUptimeEntry(d2);
  CHECK(d2.buildDiscovery(*d2.entry(0), topic, sizeof(topic), json, sizeof(json)));
  CHECK(strcmp(topic, "homeassistant/sensor/kolektor_uptime/config") == 0);
}

static void testEntities() {
  printf("[test] encje z klucza, rejestr\n");
  CcDevice d; d.begin("basen", "Sterownik basenu", "ESP32-WROOM-32U", "5.6R");
  CcHaDiscovery ha; ha.begin(d.info());
  char topic[160], json[896];
  CcHaEntity e = CcHaDiscovery::entity("switch", "pompa_piaskowa", "Pompa piaskowa", true);
  e.payloadOn = "ON"; e.payloadOff = "OFF";
  CHECK(ha.build(e, topic, sizeof(topic), json, sizeof(json)));
  CHECK(strcmp(topic, "homeassistant/switch/basen/pompa_piaskowa/config") == 0);
  CHECK(strstr(json, "\"unique_id\":\"esp32_basen_pompa_piaskowa\""));
  CHECK(strstr(json, "\"state_topic\":\"basen/pompa_piaskowa\""));
  CHECK(strstr(json, "\"command_topic\":\"basen/pompa_piaskowa/set\""));
  FILE* f = fopen("/tmp/cc_ha16.jsonl", "w");
  fprintf(f, "%s\t%s\n", topic, json);

  CcHaEntity m = CcHaDiscovery::measurement("cisnienie", "Ciśnienie atmosferyczne", "pressure", "hPa", 1);
  CHECK(ha.build(m, topic, sizeof(topic), json, sizeof(json)));
  CHECK(strcmp(topic, "homeassistant/sensor/basen/cisnienie/config") == 0);
  CHECK(strstr(json, "\"state_class\":\"measurement\"") && strstr(json, "\"suggested_display_precision\":1"));
  CHECK(strstr(json, "command_topic") == nullptr);
  CHECK(strstr(json, "Ciśnienie atmosferyczne") != nullptr);   // UTF-8 bez zmian
  fprintf(f, "%s\t%s\n", topic, json);
  fclose(f);

  // pola podane wprost maja pierwszenstwo
  CcHaEntity o = CcHaDiscovery::entity("sensor", "x", "X");
  o.stateTopic = "inny/temat"; o.uniqueId = "wlasne_id";
  CHECK(ha.build(o, topic, sizeof(topic), json, sizeof(json)));
  CHECK(strstr(json, "\"state_topic\":\"inny/temat\"") && strstr(json, "\"unique_id\":\"wlasne_id\""));
  // pusty klucz = blad
  CcHaEntity bad = CcHaDiscovery::entity("sensor", "", "X");
  CHECK(!ha.build(bad, topic, sizeof(topic), json, sizeof(json)));

  // rejestr: tylko udane publikacje, bez powtorzen
  int fails = 0;
  CcPublishFn ok = [](const char*, const char*, bool) { return true; };
  CcPublishFn fail = [&fails](const char*, const char*, bool) { fails++; return false; };
  CHECK(!ha.publish(e, fail) && ha.recordCount() == 0 && fails == 1);
  CHECK(ha.publish(e, ok) && ha.publish(e, ok) && ha.publish(m, ok));
  CHECK(ha.recordCount() == 2);
  CHECK(strcmp(ha.record(0)->component, "switch") == 0 && strcmp(ha.record(0)->objectId, "pompa_piaskowa") == 0);
  CHECK(strcmp(ha.record(0)->stateTopic, "basen/pompa_piaskowa") == 0 && strcmp(ha.record(0)->uniqueId, "esp32_basen_pompa_piaskowa") == 0);
  // klucz w buforze na stosie (np. zawor_01): rejestr trzyma kopie
  {
    char key[16]; snprintf(key, sizeof(key), "zawor_%02u", 1u);
    CcHaEntity v = CcHaDiscovery::entity("valve", key, "Zawór 1", true);
    CHECK(ha.publish(v, ok));
    key[0] = 'X';
  }
  CHECK(ha.recordCount() == 3 && strcmp(ha.record(2)->objectId, "zawor_01") == 0);
  ha.begin(d.info());
  CHECK(ha.recordCount() == 0);
}

static void testPublishHelpers() {
  printf("[test] helpery publikacji (None, liczby, ON/OFF)\n");
  app.client._c = true; g_brokerUp = true; g_dropConn = false;
  g_mqttLog.clear();
  CHECK(app.mqtt.publishFloat("t/a", 21.456f, true, 1));
  CHECK(app.mqtt.publishFloat("t/b", 21.4f, false, 1));
  CHECK(app.mqtt.publishFloat("t/c", NAN, true, 2));
  CHECK(app.mqtt.publishFloat("t/d", -0.5f, true, 2));
  CHECK(app.mqtt.publishInt("t/e", -42));
  CHECK(app.mqtt.publishInt("t/f", 7, false));
  CHECK(app.mqtt.publishOnOff("t/g", true) && app.mqtt.publishOnOff("t/h", false));
  CHECK(app.mqtt.publishNone("t/i"));
  CHECK(g_mqttLog.size() == 9);
  CHECK(g_mqttLog[0] == "PUB\tt/a\t21.5\t1");
  CHECK(g_mqttLog[1] == "PUB\tt/b\tNone\t1");
  CHECK(g_mqttLog[2] == "PUB\tt/c\tNone\t1");
  CHECK(g_mqttLog[3] == "PUB\tt/d\t-0.50\t1");
  CHECK(g_mqttLog[4] == "PUB\tt/e\t-42\t1");
  CHECK(g_mqttLog[5] == "PUB\tt/f\tNone\t1");
  CHECK(g_mqttLog[6] == "PUB\tt/g\tON\t1" && g_mqttLog[7] == "PUB\tt/h\tOFF\t1");
  CHECK(g_mqttLog[8] == "PUB\tt/i\tNone\t1");
  app.client._c = false;
  CHECK(!app.mqtt.publishFloat("t/a", 1.0f));   // bez polaczenia: false
}

static void deliver(const char* topic, const char* payload) {
  app.client.cb((char*)topic, (byte*)payload, (unsigned)strlen(payload));
}

static std::vector<std::string> g_order;

static void testApp() {
  printf("[test] CcApp: start, polecenia, kolejnosc sesji, konsola MQTT\n");
  Preferences::reset();
  Preferences::db["pool/boots"] = 41;
  g_millis = 0; g_mqttLog.clear(); g_wifiStatus = WL_CONNECTED; g_brokerUp = true; g_dropConn = false; app.client._c = false;
  CcAppConfig cfg;
  cfg.prefix = "basen"; cfg.deviceName = "Sterownik basenu"; cfg.model = "ESP32-WROOM-32U"; cfg.swVersion = "5.6R";
  cfg.bootNamespace = "pool"; cfg.bootKey = "boots"; cfg.watchdogMs = 15000;
  cfg.mqtt.server = "10.0.0.1"; cfg.mqtt.clientId = "ESP32_Basen";
  cfg.mqtt.availabilityTopic = "ignorowany/status";
  CHECK(app.beginBoot(cfg) == 42 && Preferences::db["pool/boots"] == 42);
  CHECK(g_wdtTimeout == 15000);
  CHECK(app.begin(cfg));
  CHECK(app.diag.count() == 14);   // encje standardowe: system 4, Wi-Fi 3, reset 2, self-diag 3, MQTT 2
  int iSand = app.addCommand("pompa_piaskowa");
  int iMode = app.addCommand("tryb_obiegowej", CcCmdKind::Text);
  CHECK(iSand == 0 && iMode == 1);
  CHECK(app.addCommand("Zly Klucz") == -1);
  std::vector<std::pair<int, bool>> exec;
  app.mqtt.onParse([](uint8_t, const uint8_t* p, unsigned n, bool& on) {
    if (CcMqttSession::payloadEquals(p, n, "ON")) { on = true; return true; }
    if (CcMqttSession::payloadEquals(p, n, "OFF")) { on = false; return true; }
    return false; });
  app.mqtt.onExecute([&exec](uint8_t i, bool on) { exec.push_back({i, on}); });
  app.mqtt.onSync([]() { g_order.push_back("sync"); return app.publishOnOff("pompa_piaskowa", false); });
  app.onDiscovery([]() {
    g_order.push_back("discovery");
    CcHaEntity e = CcHaDiscovery::entity("switch", "pompa_piaskowa", "Pompa piaskowa", true);
    return app.publishEntity(e); });
  app.onSessionReady([]() { g_order.push_back("ready"); });
  int logs = 0;
  app.onDiagnosticsLog([&logs]() { logs++; });

  // pierwszy obieg: konsola dopisana po poleceniach szkicu, polaczenie, czyszczenie retained, discovery, diagnostyka
  // (1.8.0, #105: polaczenie w pierwszym obiegu, start sesji w nastepnym)
  g_millis = 5990; app.loopBegin();
  CHECK(app.mqtt.connected() && !app.ready());
  g_millis = 6000;
  uint32_t now = app.loopBegin();
  CHECK(now == 6000);
  CHECK(app.ready());
  int conn = idx(g_mqttLog, "CONNECT\tESP32_Basen\tbasen/status\t1\t1\toffline\tok");
  int clr0 = idx(g_mqttLog, "PUB\tbasen/pompa_piaskowa/set\t\t1");
  int clrK = idx(g_mqttLog, "PUB\tbasen/konsola\t\t1");
  int subK = idx(g_mqttLog, "SUB\tbasen/konsola");
  int st = idx(g_mqttLog, "PUB\tbasen/pompa_piaskowa\tOFF\t1");
  int online = idx(g_mqttLog, "PUB\tbasen/status\tonline\t1");
  int disc = idx(g_mqttLog, "PUB\thomeassistant/switch/basen/pompa_piaskowa/config\t");
  int ddisc = idx(g_mqttLog, "PUB\thomeassistant/sensor/basen/uptime/config\t");
  int dstate = idx(g_mqttLog, "PUB\tbasen/diagnostics/uptime\t");
  CHECK(conn >= 0 && clr0 > conn && clrK > clr0 && subK > clrK);
  CHECK(st > subK && online > st && disc > online && ddisc > disc && dstate > ddisc);
  CHECK(g_order.size() == 3 && g_order[0] == "sync" && g_order[1] == "discovery" && g_order[2] == "ready");
  app.loopEnd();
  CHECK(logs == 0);

  // polecenie szkicu: indeks 0
  deliver("basen/pompa_piaskowa/set", "ON");
  g_millis = 6100; app.loopBegin(); app.loopEnd();
  CHECK(exec.size() == 1 && exec[0].first == iSand && exec[0].second);

  // konsola przez MQTT: odpowiedz linia po linii na basen/konsola/odp (bez retained)
  g_mqttLog.clear();
  deliver("basen/konsola", "encje");
  CHECK(countPrefix(g_mqttLog, "PUB\tbasen/konsola/odp") == 0);   // nie w callbacku
  g_millis = 6200; app.loopBegin(); app.loopEnd();
  CHECK(idx(g_mqttLog, "PUB\tbasen/konsola/odp\tencje: 15 (sterownik 1, diagnostyka 14)\t0") >= 0);
  CHECK(idx(g_mqttLog, "PUB\tbasen/konsola/odp\tswitch pompa_piaskowa | basen/pompa_piaskowa | esp32_basen_pompa_piaskowa\t0") >= 0);
  CHECK(idx(g_mqttLog, "PUB\tbasen/konsola/odp\tbinary_sensor problem | basen/diagnostics/problem | esp32_basen_problem\t0") >= 0);
  CHECK(countPrefix(g_mqttLog, "PUB\tbasen/konsola/odp\t") == 16);

  g_mqttLog.clear();
  deliver("basen/konsola", "usun sensor stary_czujnik");
  g_millis = 6300; app.loopBegin(); app.loopEnd();
  CHECK(idx(g_mqttLog, "PUB\thomeassistant/sensor/basen/stary_czujnik/config\t\t1") >= 0);
  CHECK(idx(g_mqttLog, "PUB\tbasen/stary_czujnik\t\t1") >= 0);
  CHECK(idx(g_mqttLog, "PUB\tbasen/konsola/odp\tusunieto: homeassistant/sensor/basen/stary_czujnik/config, basen/stary_czujnik\t0") >= 0);

  // encja diagnostyczna: stan w diagnostics/
  g_mqttLog.clear();
  deliver("basen/konsola", "usun sensor uptime");
  g_millis = 6400; app.loopBegin(); app.loopEnd();
  CHECK(idx(g_mqttLog, "PUB\tbasen/diagnostics/uptime\t\t1") >= 0);

  // bledna skladnia, nieznane polecenie, zbyt dluga linia, linia ze znakiem sterujacym
  g_mqttLog.clear();
  uint32_t dropped = app.mqtt.droppedCount();
  deliver("basen/konsola", "usun sensor");
  g_millis = 6500; app.loopBegin(); app.loopEnd();
  CHECK(idx(g_mqttLog, "PUB\tbasen/konsola/odp\tskladnia: usun <typ> <klucz>") >= 0);
  deliver("basen/konsola", "usun sensor Zly/Klucz");
  g_millis = 6600; app.loopBegin(); app.loopEnd();
  CHECK(countPrefix(g_mqttLog, "PUB\thomeassistant/") == 0);
  deliver("basen/konsola", "reset");
  g_millis = 6700; app.loopBegin(); app.loopEnd();
  CHECK(idx(g_mqttLog, "PUB\tbasen/konsola/odp\tnieznane polecenie: reset (pomoc = lista)\t0") >= 0);
  std::string longLine(70, 'a');
  deliver("basen/konsola", longLine.c_str());
  deliver("basen/konsola", "encje\n");
  CHECK(app.mqtt.droppedCount() == dropped + 2);

  // ponowna publikacja discovery z konsoli
  g_mqttLog.clear(); g_order.clear();
  deliver("basen/konsola", "discovery");
  g_millis = 6750; app.loopBegin(); app.loopEnd();
  CHECK(g_order.size() == 1 && g_order[0] == "discovery");
  CHECK(idx(g_mqttLog, "PUB\thomeassistant/sensor/basen/uptime/config\t") >= 0);
  CHECK(idx(g_mqttLog, "PUB\tbasen/konsola/odp\tdiscovery opublikowane\t0") >= 0);

  // polecenie szkicu przez hook
  app.console.onCommand([](const char* cmd, const char* args, const CcConsole::ReplyFn& reply) {
    if (strcmp(cmd, "wersja") != 0) return false;
    char t[48]; snprintf(t, sizeof(t), "5.6R [%s]", args); reply(t); return true; });
  g_mqttLog.clear();
  deliver("basen/konsola", "  wersja   x y  ");
  g_millis = 6800; app.loopBegin(); app.loopEnd();
  CHECK(idx(g_mqttLog, "PUB\tbasen/konsola/odp\t5.6R [x y]\t0") >= 0);

  // Serial: odpowiedz tylko w logu (bez MQTT); linia konczona \n, \r ignorowane
  g_mqttLog.clear();
  Serial.input = "pomoc\r\nusun switch pompa_piaskowa\n"; Serial.inputPos = 0;
  g_millis = 6900; app.loopBegin(); app.loopEnd();
  CHECK(countPrefix(g_mqttLog, "PUB\tbasen/konsola/odp") == 0);
  // jedna linia na obieg: druga ("usun") czeka w buforze Serial i wykonuje sie w nastepnym obiegu
  CHECK(countPrefix(g_mqttLog, "PUB\thomeassistant/switch/basen/pompa_piaskowa/config") == 0);
  g_millis = 7000; app.loopBegin(); app.loopEnd();
  Serial.input = nullptr;
  // "usun" z Serial publikuje (stan z rejestru), odpowiedz tylko w logu
  CHECK(idx(g_mqttLog, "PUB\thomeassistant/switch/basen/pompa_piaskowa/config\t\t1") >= 0);
  CHECK(idx(g_mqttLog, "PUB\tbasen/pompa_piaskowa\t\t1") >= 0);
  CHECK(countPrefix(g_mqttLog, "PUB\tbasen/konsola/odp") == 0);

  // przed gotowa sesja: linia konsoli odrzucona
  app.client._c = false;
  g_mqttLog.clear();
  dropped = app.mqtt.droppedCount();
  g_millis = 7200; app.loopBegin(); app.loopEnd();   // rozlaczenie wykryte
  CHECK(!app.ready());
  deliver("basen/konsola", "encje");
  CHECK(app.mqtt.droppedCount() == dropped + 1);
  g_brokerUp = false;

  // diagnostyka cykliczna: log + publikacja tylko przy gotowej sesji
  g_millis = 6000 + 5UL * 60UL * 1000UL + 10; app.loopBegin(); app.loopEnd();
  CHECK(logs == 1);
  g_brokerUp = true;
}

static void testPublishByKey() {
  printf("[test] CcApp: publikacja po kluczu\n");
  app.client._c = true;
  g_mqttLog.clear();
  CHECK(app.publishFloat("temp_przed", 24.25f, true, 2));
  CHECK(app.publishInt("naslonecznienie", 512));
  CHECK(app.publishText("automatyka_stan", "PRACA"));
  CHECK(app.publishNone("zysk_dt"));
  CHECK(app.publishFloat("cisnienie", 1013.2f, false));
  CHECK(!app.publishText("", "x") && !app.publishText("Zly/klucz", "x"));
  CHECK(g_mqttLog.size() == 5);
  CHECK(g_mqttLog[0] == "PUB\tbasen/temp_przed\t24.25\t1");
  CHECK(g_mqttLog[1] == "PUB\tbasen/naslonecznienie\t512\t1");
  CHECK(g_mqttLog[2] == "PUB\tbasen/automatyka_stan\tPRACA\t1");
  CHECK(g_mqttLog[3] == "PUB\tbasen/zysk_dt\tNone\t1");
  CHECK(g_mqttLog[4] == "PUB\tbasen/cisnienie\tNone\t1");
  char t[64];
  CHECK(app.stateTopic("x", t, sizeof(t)) && strcmp(t, "basen/x") == 0);
  app.client._c = false;
}

static void testConsoleStandalone() {
  printf("[test] CcConsole bez fasady: znaki z Serial, slot, usun\n");
  CcDevice d; d.begin("nawadnianie", "Sterownik nawadniania", "ESP32-WROOM-32U", "3.6R");
  CcDiagnostics diag; diag.begin(d.info());
  CcHaDiscovery ha; ha.begin(d.info());
  std::vector<std::string> out;
  CcConsole c; c.begin(ha, diag, [&out](const char* t, const char* p, bool r) { out.push_back(std::string(t) + "|" + p + "|" + (r ? "1" : "0")); return true; });
  c.setReplyTopic("nawadnianie/konsola/odp");
  // znaki po kolei, zbyt dluga linia odrzucona w calosci
  std::string longLine(80, 'x');
  for (char ch : longLine) c.feedChar(ch);
  c.feedChar('\n');
  c.loop();
  CHECK(out.empty());
  for (const char* p = "usun valve zawor_10\n"; *p; p++) c.feedChar(*p);
  c.loop();
  CHECK(out.size() == 2 && out[0] == "homeassistant/valve/nawadnianie/zawor_10/config||1" && out[1] == "nawadnianie/zawor_10||1");
  // MQTT: odpowiedz na temat
  out.clear();
  CHECK(c.submit("pomoc", true));
  CHECK(!c.submit("pomoc", true));   // slot zajety
  c.loop();
  CHECK(out.size() == 1 && out[0] == "nawadnianie/konsola/odp|polecenia: encje | usun <typ> <klucz> | pomoc|0");
  // polska litera w poleceniu: "usuń"
  out.clear();
  c.execute("usu\xC5\x84 sensor a", false);
  CHECK(out.size() == 2);
}

int main() {
  testDevice();
  testDiagSchema();
  testEntities();
  testPublishHelpers();
  testApp();
  testPublishByKey();
  testConsoleStandalone();
  printf("%d OK, %d FAIL\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
