#pragma once
// Wspolne pomocnicze dla driverow tests/sketch_host (#72): tryb czasu z zmiennych srodowiska, dziennik MQTT, polecenia.
//   SH_TICK=<ms>   kazde wywolanie millis() przesuwa czas o tyle ms (0 = czas stoi w obrebie obiegu, jak dotad),
//   SH_START=<ms>  czas startu (np. 4294927295 = 40 s przed przepelnieniem millis()).
#include <ControllerCore.h>
#include <string>
#include <vector>
#include <cstdio>
#include <cstdlib>

void setup();
void loop();
extern CcApp app;

inline int g_shFails = 0;
#define SH_CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); g_shFails++; } } while (0)

inline void shTimeInit() {
  const char* t = getenv("SH_TICK");
  const char* s = getenv("SH_START");
  if (t) g_millisTick = (uint32_t)strtoul(t, nullptr, 10);
  if (s) g_millis = (uint32_t)strtoul(s, nullptr, 10);
  printf("[SH] czas: start %lu ms, przyrost na wywolanie millis(): %lu ms\n", (unsigned long)g_millis, (unsigned long)g_millisTick);
}

inline void shDeliver(const std::string& t, const std::string& p) {
  app.client.cb((char*)t.c_str(), (byte*)p.c_str(), (unsigned)p.size());
}

// Praca szkicu przez ms (czas atrapy; odporne na przepelnienie).
inline void shRunMs(uint32_t ms) { uint32_t end = g_millis + ms; while ((int32_t)(g_millis - end) < 0) loop(); }

inline size_t shCountPub(const std::string& topic, const std::string& payload, size_t from) {
  size_t n = 0;
  std::string pfx = "PUB\t" + topic + "\t" + payload;
  for (size_t i = from; i < g_mqttLog.size(); i++)
    if (g_mqttLog[i].rfind(pfx, 0) == 0) n++;
  return n;
}
inline std::string shLast(const std::string& topic) {
  std::string pfx = "PUB\t" + topic + "\t", v = "?";
  for (const std::string& l : g_mqttLog)
    if (l.rfind(pfx, 0) == 0) { v = l.substr(pfx.size()); v = v.substr(0, v.find('\t')); }
  return v;
}

// Start: Wi-Fi i broker dostepne, setup(), praca do gotowej sesji.
inline bool shStart() {
  g_wifiStatus = WL_CONNECTED;
  g_brokerUp = true;
  g_dropConn = false;
  setup();
  for (int i = 0; i < 20000 && !app.ready(); i++) loop();
  return app.ready();
}

// Utrata i powrot brokera MQTT (Wi-Fi bez zmian).
inline void shBrokerDown() { g_brokerUp = false; g_dropConn = true; }
inline void shBrokerUp() { g_brokerUp = true; g_dropConn = false; }
