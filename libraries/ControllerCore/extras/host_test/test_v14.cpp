// Testy ControllerCore 1.4.0: backoff polaczenia z brokerem (B-21), domyslne progi (B-22), WEAK_WIFI (B-19).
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

static int connectAttempts() { int n = 0; for (auto& l : g_mqttLog) if (l.rfind("CONNECT", 0) == 0) n++; return n; }

static void setup(uint32_t base = 5000, uint32_t maxMs = 30000) {
  g_mqttLog.clear(); client._c = false; g_brokerUp = true; g_dropConn = false; g_failSubscribe = false; g_millis = 0;
  CcMqttConfig c; c.server = "10.0.0.1"; c.availabilityTopic = "t/status";
  c.reconnectIntervalMs = base; c.reconnectMaxMs = maxMs;
  mqtt.begin(c);
  mqtt.addCommandTopic("t/cmd");
  mqtt.onParse([](uint8_t, const uint8_t*, unsigned, bool&) { return false; });
  mqtt.onExecute([](uint8_t, bool) {});
  mqtt.onSync([]() { return true; });
}

static void testBackoff() {
  printf("[test] backoff polaczenia (B-21)\n");
  setup();
  g_brokerUp = false;
  CHECK(mqtt.currentReconnectIntervalMs() == 5000 && mqtt.connectFailures() == 0);
  mqtt.loop(5000, true);  CHECK(connectAttempts() == 1 && mqtt.connectFailures() == 1);   // 1. proba po 5 s
  CHECK(mqtt.currentReconnectIntervalMs() == 15000);
  mqtt.loop(19999, true); CHECK(connectAttempts() == 1);                                   // za wczesnie (15 s od proby)
  mqtt.loop(20000, true); CHECK(connectAttempts() == 2 && mqtt.connectFailures() == 2);
  CHECK(mqtt.currentReconnectIntervalMs() == 30000);
  mqtt.loop(49999, true); CHECK(connectAttempts() == 2);
  mqtt.loop(50000, true); CHECK(connectAttempts() == 3);
  CHECK(mqtt.currentReconnectIntervalMs() == 30000);                                       // sufit
  mqtt.loop(80000, true); CHECK(connectAttempts() == 4 && mqtt.connectFailures() == 4);
  // broker wraca: polaczenie, licznik zerowany, kolejne zerwanie znowu probuje po 5 s
  g_brokerUp = true;
  connectAt(110000);
  CHECK(mqtt.connected() && mqtt.ready() && mqtt.connectFailures() == 0 && mqtt.currentReconnectIntervalMs() == 5000);
  g_dropConn = true; mqtt.loop(111000, true); g_dropConn = false; g_mqttLog.clear();
  mqtt.loop(114999, true); CHECK(connectAttempts() == 0);                                  // 5 s od udanego polaczenia (110000)
  mqtt.loop(115000, true); CHECK(connectAttempts() == 1);
}

static void testBackoffOff() {
  printf("[test] backoff wylaczony (reconnectMaxMs = 0)\n");
  setup(5000, 0); g_brokerUp = false;
  mqtt.loop(5000, true); mqtt.loop(10000, true); mqtt.loop(15000, true);
  CHECK(connectAttempts() == 3 && mqtt.currentReconnectIntervalMs() == 5000);
  // sufit nizszy niz baza nie skraca odstepu ponizej bazy
  setup(5000, 1000); g_brokerUp = false;
  mqtt.loop(5000, true); CHECK(mqtt.currentReconnectIntervalMs() == 5000);
  // blad subskrypcji po udanym connect() tez liczy sie jako niepowodzenie
  setup(); g_failSubscribe = true;
  connectAt(5000); CHECK(!mqtt.ready() && mqtt.connectFailures() == 1);
  g_failSubscribe = false; connectAt(20000); CHECK(mqtt.ready() && mqtt.connectFailures() == 0);
}

static void testDefaults() {
  printf("[test] domyslne progi (B-22)\n");
  CcSelfDiagConfig d;
  CHECK(d.heapLowBytes == 100000 && d.maxBlockLowBytes == 70000 && d.loopMaxMs == 4000);
  CHECK(d.leakStreakHours == 6 && d.leakMinDropBytes == 2000);
  CHECK(d.weakRssiDbm == -80);   // 1.7.0: WEAK_WIFI domyslnie ponizej -80 dBm (#75)
  CcMqttConfig m; CHECK(m.reconnectIntervalMs == 5000 && m.reconnectMaxMs == 30000);
}

static void testWeakWifi() {
  printf("[test] WEAK_WIFI (B-19)\n");
  CcSelfDiag sd; CcSelfDiagConfig c;
  c.weakRssiDbm = -80; c.weakRssiHoldMs = 60000; c.heapCheckMs = 10000; c.clearHoldMs = 30000;
  g_millis = 0; g_freeHeap = 200000; g_maxAlloc = 110000; g_minHeap = 190000;
  sd.begin(c);
  char buf[64];
  // wylaczone: brak reakcji
  CcSelfDiag off; off.begin(CcSelfDiagConfig()); off.reportRssi(100000, -95, true); CHECK(!off.active());
  // slaby sygnal krocej niz prog czasu: brak flagi
  for (uint32_t t = 10000; t <= 60000; t += 10000) sd.reportRssi(t, -85, true);
  CHECK(!sd.active());                       // 50 s slabego sygnalu (od t=10000) < 60 s
  sd.reportRssi(70000, -85, true);
  CHECK(sd.active() && (sd.mask() & CcSelfDiag::WeakWifi));
  sd.reasonText(buf, sizeof buf); CHECK(std::string(buf) == "WEAK_WIFI");
  CHECK(sd.changed()); sd.markPublished();
  // poprawa sygnalu: flaga gasnie po clearHoldMs bez naruszen
  sd.reportRssi(80000, -70, true); sd.update(80000, 10);
  CHECK(sd.active());
  sd.reportRssi(100000, -70, true); sd.update(100000, 10);
  sd.reportRssi(110000, -70, true); sd.update(110000, 10);
  CHECK(!sd.active());
  // chwilowa poprawa przerywa odliczanie
  CcSelfDiag s2; s2.begin(c); g_millis = 0;
  for (uint32_t t = 10000; t <= 50000; t += 10000) s2.reportRssi(t, -90, true);
  s2.reportRssi(60000, -60, true);           // dobry odczyt: odliczanie od zera
  for (uint32_t t = 70000; t <= 120000; t += 10000) s2.reportRssi(t, -90, true);
  CHECK(!s2.active());                       // od t=70000 do 120000 = 50 s < 60 s
  s2.reportRssi(130000, -90, true); CHECK(s2.active());
  // brak polaczenia to nie slaby sygnal
  CcSelfDiag s3; s3.begin(c);
  for (uint32_t t = 10000; t <= 200000; t += 10000) s3.reportRssi(t, -100, false);
  CHECK(!s3.active());
  // wspolistnienie z flagami aplikacyjnymi
  CcSelfDiag s4; s4.begin(c); int f = s4.addAppFlag("SENSOR_FAIL"); s4.setAppFlag(f, true);
  for (uint32_t t = 10000; t <= 80000; t += 10000) s4.reportRssi(t, -90, true);
  s4.reasonText(buf, sizeof buf); CHECK(std::string(buf) == "WEAK_WIFI,SENSOR_FAIL");
  CHECK(s4.mask() == (uint16_t)(CcSelfDiag::WeakWifi | 0x0100));
}

int main() {
  testBackoff(); testBackoffOff(); testDefaults(); testWeakWifi();
  printf("\nPASS: %d  FAIL: %d\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
