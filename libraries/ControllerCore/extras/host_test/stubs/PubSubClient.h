#pragma once
// Atrapa PubSubClient do testow na komputerze: dziennik zdarzen + wstrzykiwanie bledow.
#include "Arduino.h"
#include "WiFi.h"
#include <vector>
#include <string>
extern std::vector<std::string> g_mqttLog;
extern bool g_brokerUp, g_dropConn;
extern std::string g_failPublishContains;   // publikacje z tematem zawierajacym ten tekst koncza sie niepowodzeniem
extern bool g_failSubscribe;
// 1.8.0 (#105): czas sieci. g_connectMs: ile trwa connect() (udany i nieudany). g_stallPublishContains: publikacja z tym tekstem
// w temacie blokuje g_stallMs i zrywa polaczenie (jak CcNetClient po przekroczeniu limitu wysylania).
extern uint32_t g_connectMs, g_stallMs;
extern std::string g_stallPublishContains;

struct PubSubClient {
  bool _c = false;
  size_t _buf = 256;   // jak MQTT_MAX_PACKET_SIZE w PubSubClient, do setBufferSize()
  void (*cb)(char*, byte*, unsigned int) = nullptr;
  PubSubClient(WiFiClient&) {}
  bool connected() { if (g_dropConn) _c = false; return _c; }
  bool publish(const char* t, const char* p, bool r = false) {
    if (!connected()) return false;
    size_t need = 5 + 2 + strlen(t) + strlen(p);   // #77: jak PubSubClient::publish(): naglowek + dlugosc tematu + temat + payload
    if (need > _buf) { g_mqttLog.push_back(std::string("DROP\t") + t + "\t" + std::to_string(need) + "\t" + std::to_string(_buf)); return false; }
    if (!g_failPublishContains.empty() && std::string(t).find(g_failPublishContains) != std::string::npos) return false;
    if (!g_stallPublishContains.empty() && std::string(t).find(g_stallPublishContains) != std::string::npos) {
      g_millis += g_stallMs; _c = false; g_mqttLog.push_back(std::string("STALL\t") + t); return false; }
    g_mqttLog.push_back(std::string("PUB\t") + t + "\t" + p + "\t" + (r ? "1" : "0")); return true; }
  bool subscribe(const char* t) { if (g_failSubscribe) return false; g_mqttLog.push_back(std::string("SUB\t") + t); return true; }
  bool connect(const char* id, const char* user, const char* pass, const char* will, int qos, bool ret, const char* msg) {
    (void)user; (void)pass;
    g_millis += g_connectMs;
    _c = g_brokerUp && !g_dropConn;
    g_mqttLog.push_back(std::string("CONNECT\t") + id + "\t" + will + "\t" + std::to_string(qos) + "\t" + (ret ? "1" : "0") + "\t" + msg + "\t" + (_c ? "ok" : "fail"));
    return _c; }
  void disconnect() { _c = false; g_mqttLog.push_back("DISCONNECT"); }
  void setServer(const char* s, uint16_t p) { g_mqttLog.push_back(std::string("CFG\tserver\t") + s + ":" + std::to_string(p)); }
  void setCallback(void (*f)(char*, byte*, unsigned int)) { cb = f; }
  bool setBufferSize(int n) { _buf = (size_t)n; g_mqttLog.push_back("CFG\tbuffer\t" + std::to_string(n)); return true; }
  void setKeepAlive(int n) { g_mqttLog.push_back("CFG\tkeepalive\t" + std::to_string(n)); }
  void setSocketTimeout(int n) { g_mqttLog.push_back("CFG\tsockettimeout\t" + std::to_string(n)); }
  int state() { return -2; }
  bool loop() { return connected(); }
};
