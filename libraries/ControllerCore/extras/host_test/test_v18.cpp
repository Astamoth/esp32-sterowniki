// Testy ControllerCore 1.8.0 (#105): limit czasu wysylania (CcNetClient na prawdziwym gniezdzie), polaczenie i start sesji
// w osobnych obiegach, odstep prob po zerwaniu w trakcie startu, osobne gasniecie flag self-diagnostyki.
#include <vector>
#include <string>
#include <cstdio>
#include <chrono>
#include <csignal>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#include "ControllerCore.h"

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("  FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

static long realMs(const std::function<void()>& fn) {
  auto t = std::chrono::steady_clock::now(); fn();
  return (long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t).count();
}

static void testNetClient() {
  printf("[test] CcNetClient: limit wysylania\n");
  signal(SIGPIPE, SIG_IGN);
  CcNetClient c;
  CHECK(c.writeTimeout() == 2000);
  uint8_t msg[512]; memset(msg, 'x', sizeof(msg));
  CHECK(c.write(msg, sizeof(msg)) == 0 && c.stops == 0);            // brak polaczenia: od razu 0
  int sv[2]; CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
  int small = 4096; setsockopt(sv[0], SOL_SOCKET, SO_SNDBUF, &small, sizeof(small));
  c.sock = sv[0]; c.setWriteTimeout(200);
  CHECK(c.write(msg, sizeof(msg)) == sizeof(msg) && c.stops == 0);  // dzialajace lacze
  uint8_t in[512]; CHECK(read(sv[1], in, sizeof(in)) == (ssize_t)sizeof(in) && memcmp(in, msg, sizeof(in)) == 0);
  CHECK(c.write((uint8_t)'a') == 1);
  // druga strona nie odbiera: bufor pelny, jedna wiadomosc czeka najwyzej limit, potem stop()
  while (send(sv[0], msg, 64, MSG_DONTWAIT) > 0) {}
  size_t sent = 1; long ms = realMs([&] { sent = c.write(msg, sizeof(msg)); });
  CHECK(sent < sizeof(msg) && ms >= 150 && ms < 1500);
  CHECK(c.stops == 1 && c.fd() < 0);
  ms = realMs([&] { for (int i = 0; i < 50; i++) sent += c.write(msg, sizeof(msg)); });
  CHECK(ms < 100 && c.stops == 1);                                   // kolejne publikacje nie czekaja
  close(sv[0]); close(sv[1]);
  // druga strona zamknieta: blad od razu
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0);
  close(sv[1]); c.sock = sv[0];
  ms = realMs([&] { sent = c.write(msg, sizeof(msg)); });
  CHECK(sent == 0 && c.stops == 2 && ms < 100);
  close(sv[0]);
}

static CcApp app;
static void testAppLimits() {
  printf("[test] CcApp: limity sieci ponizej progu SLOW_LOOP\n");
  CcAppConfig cfg; cfg.prefix = "test"; cfg.mqtt.server = "10.0.0.1";
  app.begin(cfg);
  CHECK(app.net.connTimeout == 1500 && app.net.writeTimeout() == 2000);
  CHECK(cfg.mqtt.connectTimeoutMs + cfg.mqtt.socketTimeoutSec * 1000UL < cfg.selfDiag.loopMaxMs);
}

static WiFiClient net;
static PubSubClient client(net);
static CcMqttSession mqtt(client);
static int g_ready = 0;
static int count(const char* pfx) { int n = 0; for (auto& l : g_mqttLog) if (l.rfind(pfx, 0) == 0) n++; return n; }
static void setup() {
  g_mqttLog.clear(); client._c = false; g_brokerUp = true; g_dropConn = false; g_failSubscribe = false; g_millis = 0; g_ready = 0;
  g_failPublishContains.clear(); g_stallPublishContains.clear();
  CcMqttConfig c; c.server = "10.0.0.1"; c.availabilityTopic = "t/status";
  mqtt.begin(c);
  mqtt.addCommandTopic("t/cmd");
  mqtt.onSync([]() { return mqtt.publish("t/state", "x"); });
  mqtt.onDiscovery([]() { return mqtt.publish("ha/a", "1") && mqtt.publish("ha/b", "1"); });
  mqtt.onSessionReady([]() { g_ready++; });
}

static void testSessionStart() {
  printf("[test] sesja: start w osobnym obiegu, zerwanie w trakcie\n");
  // zerwanie w discovery: sesja niegotowa, bez onSessionReady, odstep prob 15 s i 30 s zamiast 5 s
  setup(); g_stallPublishContains = "ha/a";
  mqtt.loop(5000, true); CHECK(mqtt.connected() && !mqtt.ready() && mqtt.connectFailures() == 0);
  mqtt.loop(5005, true); CHECK(!mqtt.connected() && !mqtt.ready() && g_ready == 0 && mqtt.connectFailures() == 1);
  CHECK(count("STALL") == 1 && count("PUB\tha/b") == 0);
  mqtt.loop(19999, true); CHECK(count("CONNECT") == 1);
  mqtt.loop(20000, true); mqtt.loop(20005, true); CHECK(count("CONNECT") == 2 && mqtt.connectFailures() == 2);
  mqtt.loop(49999, true); CHECK(count("CONNECT") == 2);
  g_stallPublishContains.clear();
  mqtt.loop(50000, true); mqtt.loop(50005, true);
  CHECK(mqtt.ready() && g_ready == 1 && mqtt.connectFailures() == 0 && mqtt.currentReconnectIntervalMs() == 5000);

  // zerwanie miedzy polaczeniem a startem sesji: nic nie wysylamy, liczone jako nieudana proba
  setup();
  mqtt.loop(5000, true); g_dropConn = true;
  mqtt.loop(5005, true); g_dropConn = false;
  CHECK(!mqtt.ready() && mqtt.connectFailures() == 1 && count("PUB") == 0 && count("SUB") == 0);
  mqtt.loop(20000, true); CHECK(!mqtt.ready());
  mqtt.loop(20005, true); CHECK(mqtt.ready() && count("SUB\tt/cmd") == 1);

  // krotki zanik Wi-Fi miedzy obiegami, polaczenie TCP przetrwalo: subskrypcje nie moga przepasc
  setup();
  mqtt.loop(5000, true); mqtt.loop(5005, false);
  CHECK(!mqtt.ready() && count("SUB") == 0);
  mqtt.loop(5010, true); CHECK(mqtt.ready() && count("SUB\tt/cmd") == 1 && count("CONNECT") == 1);
}

static void testFlags(uint32_t t0) {
  printf("[test] self-diag: kazda flaga gasnie osobno (start %lu)\n", (unsigned long)t0);
  g_freeHeap = 200000; g_maxAlloc = 110000; g_minHeap = 190000; g_millis = t0;
  CcSelfDiagConfig c; c.weakRssiHoldMs = 20000; c.clearHoldMs = 60000;
  CcSelfDiag sd; sd.begin(c);
  int notified = 0; sd.onChange([&](bool, uint16_t) { notified++; });
  char buf[64];
  auto run = [&](uint32_t from, uint32_t to, int rssi) {
    for (uint32_t t = from; t <= to; t += 10000) { sd.reportRssi(t0 + t, rssi, true); sd.update(t0 + t, 10); } };
  run(10000, 40000, -90);
  sd.update(t0 + 41000, 9000);                                       // jedna wolna petla
  sd.reasonText(buf, sizeof buf); CHECK(std::string(buf) == "SLOW_LOOP,WEAK_WIFI" && notified == 2);
  sd.markPublished();
  run(50000, 100000, -90); CHECK((sd.mask() & CcSelfDiag::SlowLoop) && !sd.changed());
  run(110000, 110000, -90);                                          // 69 s od wolnej petli, slaby sygnal trwa
  sd.reasonText(buf, sizeof buf); CHECK(std::string(buf) == "WEAK_WIFI" && sd.active() && sd.changed() && notified == 3);
  sd.markPublished();
  run(120000, 160000, -60); CHECK(sd.active());                      // 50 s od ostatniego slabego odczytu
  run(170000, 170000, -60); CHECK(!sd.active() && sd.changed() && notified == 4);
}

int main() {
  testNetClient(); testAppLimits(); testSessionStart(); testFlags(0); testFlags(4294967295UL - 60000UL);
  printf("\nPASS: %d  FAIL: %d\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
