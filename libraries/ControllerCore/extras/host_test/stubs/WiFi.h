#pragma once
#include "Arduino.h"
typedef enum { WL_IDLE_STATUS = 0, WL_NO_SSID_AVAIL = 1, WL_CONNECTED = 3, WL_DISCONNECTED = 6 } wl_status_t;
typedef enum { WIFI_OFF = 0, WIFI_STA = 1 } wifi_mode_t;
typedef enum { ARDUINO_EVENT_WIFI_STA_DISCONNECTED = 5, ARDUINO_EVENT_OTHER = 99 } arduino_event_id_t;
typedef union { struct { uint8_t reason; } wifi_sta_disconnected; } arduino_event_info_t;

struct StubIp { struct Str { const char* c_str() const { return "192.168.1.50"; } }; Str toString() const { return Str(); } };
struct WiFiClass {
  StubIp localIP() { return StubIp(); }
  wl_status_t status();
  int RSSI();
  void persistent(bool) {}
  bool mode(wifi_mode_t) { g_modeCalls++; return true; }
  bool setSleep(bool) { return true; }
  void setAutoReconnect(bool) {}
  void begin(const char*, const char*);
  bool reconnect();
  bool disconnect(bool wifioff = false, bool eraseap = false);
  void onEvent(void (*cb)(arduino_event_id_t, arduino_event_info_t), arduino_event_id_t id);
  static int g_modeCalls;
};
extern WiFiClass WiFi;
// stan sterowany przez testy
extern wl_status_t g_wifiStatus;
extern int g_beginCalls, g_reconnectCalls, g_disconnectCalls;
extern void (*g_eventCb)(arduino_event_id_t, arduino_event_info_t);
struct WiFiClient {};
