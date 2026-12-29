#include "Arduino.h"
#include "WiFi.h"
#include "ArduinoOTA.h"
#include "Preferences.h"
#include "esp_task_wdt.h"
#include "esp_system.h"
#include "esp_timer.h"

uint32_t g_millis = 0;
uint32_t g_millisTick = 0;
int g_pinMode[64], g_pinLevel[64];
SerialClass Serial;
EspClass ESP;
uint32_t g_freeHeap = 200000, g_minHeap = 190000, g_maxAlloc = 110000;
uint32_t EspClass::getFreeHeap() { return g_freeHeap; }
uint32_t EspClass::getMinFreeHeap() { return g_minHeap; }
uint32_t EspClass::getMaxAllocHeap() { return g_maxAlloc; }
int g_restarts = 0;
void EspClass::restart() { g_restarts++; }

WiFiClass WiFi;
wl_status_t g_wifiStatus = WL_DISCONNECTED;
int g_beginCalls = 0, g_reconnectCalls = 0, g_disconnectCalls = 0;
int WiFiClass::g_modeCalls = 0;
void (*g_eventCb)(arduino_event_id_t, arduino_event_info_t) = nullptr;
wl_status_t WiFiClass::status() { return g_wifiStatus; }
int WiFiClass::RSSI() { return -55; }
void WiFiClass::begin(const char*, const char*) { g_beginCalls++; }
bool WiFiClass::reconnect() { g_reconnectCalls++; return true; }
bool WiFiClass::disconnect(bool, bool) { g_disconnectCalls++; return true; }
void WiFiClass::onEvent(void (*cb)(arduino_event_id_t, arduino_event_info_t), arduino_event_id_t) { g_eventCb = cb; }

ArduinoOTAClass ArduinoOTA;
std::map<std::string, int64_t> Preferences::db;
std::map<std::string, std::vector<uint8_t>> Preferences::bytes;
bool Preferences::failBegin = false, Preferences::failWrite = false;
int Preferences::writes = 0;
int g_wdtInitialized = 1, g_wdtSubscribed = 0, g_wdtResets = 0;
uint32_t g_wdtTimeout = 5000;
int g_wdtFail = 0;
esp_reset_reason_t g_resetReason = ESP_RST_POWERON;
int64_t g_timerUs = 0;

#include "PubSubClient.h"
std::vector<std::string> g_mqttLog;
bool g_brokerUp = true, g_dropConn = false, g_failSubscribe = false;
std::string g_failPublishContains;
uint32_t g_connectMs = 0, g_stallMs = 2000;
std::string g_stallPublishContains;
