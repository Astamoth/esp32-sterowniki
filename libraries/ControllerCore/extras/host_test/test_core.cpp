// Testy logiki ControllerCore na komputerze (z atrapami API ESP32).
#include <vector>
#include <string>
#include "ControllerCore.h"
#include "esp_task_wdt.h"
#include "Preferences.h"
#include "ArduinoOTA.h"
#include "esp_timer.h"
#include <cstdlib>
#include <cstdio>

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("  FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

static void testWatchdog() {
  printf("[test] watchdog\n");
  CcWatchdog w;
  w.feed();                       // bez begin: bez efektu
  CHECK(g_wdtResets == 0);
  g_wdtInitialized = 1; g_wdtSubscribed = 0;
  CHECK(w.begin(15000));
  CHECK(g_wdtTimeout == 15000);   // reconfigure zadzialal (a nie zostal domyslny 5 s)
  CHECK(g_wdtSubscribed == 1);
  w.feed();
  CHECK(g_wdtResets == 1);
  // TWDT nieistniejacy -> init
  CcWatchdog w2; g_wdtInitialized = 0; g_wdtSubscribed = 0; g_wdtTimeout = 0;
  CHECK(w2.begin(12000));
  CHECK(g_wdtTimeout == 12000);
}

static void testRtc() {
  printf("[test] rtc / reset decisions\n");
  CcRtcState rtc;
  // POWERON -> cold start
  g_resetReason = ESP_RST_POWERON; rtc.begin();
  CHECK(rtc.decision() == CcRestoreDecision::ColdStart);
  CHECK(strcmp(rtc.decisionText(), "POWER_OFF") == 0);
  rtc.setValue(3);
  // restart programowy -> restore, nie liczy sie jako awaria
  g_resetReason = ESP_RST_SW; rtc.begin();
  CHECK(rtc.decision() == CcRestoreDecision::Restore);
  CHECK(rtc.value() == 3);
  CHECK(rtc.unexpectedResets() == 0);
  // 1. i 2. awaria -> restore
  g_resetReason = ESP_RST_TASK_WDT; rtc.begin();
  CHECK(rtc.decision() == CcRestoreDecision::Restore && rtc.value() == 3 && rtc.unexpectedResets() == 1);
  g_resetReason = ESP_RST_PANIC; rtc.begin();
  CHECK(rtc.decision() == CcRestoreDecision::Restore && rtc.unexpectedResets() == 2);
  // 3. awaria -> petla restartow, stan bezpieczny
  g_resetReason = ESP_RST_BROWNOUT; rtc.begin();
  CHECK(rtc.decision() == CcRestoreDecision::CrashLoop);
  CHECK(rtc.value() == 0);
  CHECK(strcmp(rtc.decisionText(), "CRASH_LOOP_OFF") == 0);
  // 10 min stabilnej pracy zeruje licznik
  g_timerUs = 0; rtc.loop(); CHECK(rtc.unexpectedResets() == 3);
  g_timerUs = 601LL * 1000000LL; rtc.loop(); CHECK(rtc.unexpectedResets() == 0);
  // po zerowaniu awaria znowu przywraca
  rtc.setValue(2);
  g_resetReason = ESP_RST_INT_WDT; rtc.begin();
  CHECK(rtc.decision() == CcRestoreDecision::Restore && rtc.value() == 2);
  // reset przyciskiem EN -> cold start i kasowanie
  g_resetReason = ESP_RST_EXT; rtc.begin();
  CHECK(rtc.decision() == CcRestoreDecision::ColdStart && rtc.value() == 0);
  // uszkodzone RTC (np. losowe dane) -> InvalidRtc
  rtc.setValue(3);
  extern void ccTestCorruptRtc();
  ccTestCorruptRtc();
  g_resetReason = ESP_RST_PANIC; rtc.begin();
  CHECK(rtc.decision() == CcRestoreDecision::InvalidRtc && rtc.value() == 0);
  // klasyfikacja
  CHECK(CcReset::isUnexpected(ESP_RST_BROWNOUT) && !CcReset::isUnexpected(ESP_RST_SW));
  CHECK(CcReset::isRestorable(ESP_RST_SW) && !CcReset::isRestorable(ESP_RST_POWERON));
  CHECK(strcmp(CcReset::reasonText(ESP_RST_TASK_WDT), "TASK_WDT") == 0);
  // licznik startow
  Preferences::reset(); Preferences::db["pool/boots"] = 4;
  CHECK(CcReset::incrementBootCount("pool", "boots") == 5);
  CHECK(CcReset::bootCount() == 5);
}

static void testSelfDiag() {
  printf("[test] self-diag\n");
  g_freeHeap = 200000; g_minHeap = 190000; g_maxAlloc = 110000; g_millis = 0;
  CcSelfDiagConfig c;                 // domyslne progi
  CcSelfDiag sd; sd.begin(c);
  int notifications = 0; sd.onChange([&](bool, uint8_t) { notifications++; });
  char r[48];
  uint32_t t = 0;
  for (int i = 0; i < 100; i++) { t += 1000; sd.update(t, 40); }
  CHECK(!sd.active()); sd.reasonText(r, sizeof(r)); CHECK(strcmp(r, "OK") == 0);
  CHECK(sd.loopWindowMax() == 40);

  // wolna petla
  t += 1000; sd.update(t, 7000);
  CHECK(sd.active() && (sd.mask() & CcSelfDiag::SlowLoop) && sd.changed());
  sd.markPublished(); CHECK(!sd.changed());
  // niski heap
  g_freeHeap = 40000;
  for (int i = 0; i < 12; i++) { t += 1000; sd.update(t, 40); }
  sd.reasonText(r, sizeof(r)); CHECK(strcmp(r, "LOW_HEAP,SLOW_LOOP") == 0);
  CHECK(sd.changed());
  // fragmentacja
  g_freeHeap = 200000; g_maxAlloc = 20000;
  for (int i = 0; i < 12; i++) { t += 1000; sd.update(t, 40); }
  CHECK(sd.mask() & CcSelfDiag::Fragmented);
  // histereza: nie gasnie przed 15 min, gasnie po 15 min bez naruszen
  g_maxAlloc = 110000; sd.markPublished();
  for (int i = 0; i < 14 * 60; i++) { t += 1000; sd.update(t, 40); }
  CHECK(sd.active());
  for (int i = 0; i < 2 * 60; i++) { t += 1000; sd.update(t, 40); }
  CHECK(!sd.active() && sd.mask() == 0 && sd.changed());
  CHECK(notifications >= 4);
  // okno maksimum petli
  sd.resetLoopWindow(); CHECK(sd.loopWindowMax() == 0);

  // wyciek: nowe minimum heap co godzine przez 6+ godzin, lacznie >= 2000 B
  CcSelfDiag leak; g_millis = 0; leak.begin(c);
  g_minHeap = 190000; uint32_t lt = 0;
  for (int h = 0; h < 9; h++) {
    for (int s = 0; s < 360; s++) { lt += 10000; leak.update(lt, 40); }
    g_minHeap -= 600;               // minimum spada o 600 B na godzine
  }
  CHECK(leak.mask() & CcSelfDiag::HeapLeak);
  // stabilne minimum -> brak flagi
  CcSelfDiag stable; stable.begin(c); g_minHeap = 190000; lt = 0;
  for (int h = 0; h < 9; h++) for (int s = 0; s < 360; s++) { lt += 10000; stable.update(lt, 40); }
  CHECK(!stable.active());
  // endLoop odejmuje czas OTA
  g_freeHeap = 200000; g_minHeap = 190000;
  CcSelfDiag sd2; g_millis = 100000; sd2.begin(c);
  sd2.beginLoop(); g_millis += 9000; sd2.endLoop(8800);
  CHECK(!sd2.active() && sd2.loopWindowMax() == 200);
  sd2.beginLoop(); g_millis += 9000; sd2.endLoop(0);
  CHECK(sd2.active());
}

static void testWifi() {
  printf("[test] wifi\n");
  g_millis = 1000; g_wifiStatus = WL_DISCONNECTED; g_beginCalls = 0; g_reconnectCalls = 0; g_disconnectCalls = 0;
  CcWifi w; CcWifiConfig cfg; cfg.ssid = "x"; cfg.password = "y";
  w.begin(cfg);
  CHECK(g_beginCalls == 1 && g_eventCb != nullptr);
  g_wifiStatus = WL_CONNECTED; w.loop(g_millis);
  CHECK(w.connected() && w.reconnectCount() == 0);   // pierwsze polaczenie nie jest "reconnectem"
  // zdarzenie rozlaczenia
  arduino_event_info_t info; info.wifi_sta_disconnected.reason = 201;
  g_eventCb(ARDUINO_EVENT_WIFI_STA_DISCONNECTED, info);
  char buf[48]; w.formatDisconnectReason(buf, sizeof(buf)); CHECK(strcmp(buf, "201 NO_AP_FOUND") == 0);
  // utrata Wi-Fi: proby co 30 s, co 5. pelny restart radia (nieblokujacy)
  g_wifiStatus = WL_DISCONNECTED;
  uint32_t t = g_millis;
  for (int i = 1; i <= 4; i++) { t += 30000; w.loop(t); }
  CHECK(g_reconnectCalls == 4 && g_disconnectCalls == 0);
  t += 30000; w.loop(t);                 // 5. proba -> disconnect(true)
  CHECK(g_disconnectCalls == 1 && g_beginCalls == 1);
  t += 50; w.loop(t); CHECK(g_beginCalls == 1);   // jeszcze za wczesnie
  t += 60; w.loop(t); CHECK(g_beginCalls == 2);   // po 100 ms radio wystartowalo ponownie
  // powrot Wi-Fi -> licznik reconnectow
  g_wifiStatus = WL_CONNECTED; w.loop(t + 10);
  CHECK(w.reconnectCount() == 1);
  CHECK(CcWifi::reasonName(200) != nullptr && strcmp(CcWifi::reasonName(999 & 0xFF), "OTHER") == 0);
}

static void testOta() {
  printf("[test] ota\n");
  g_wifiStatus = WL_CONNECTED;
  CcOta bad; CcOtaConfig c; c.password = "ZMIEN_HASLO_OTA";   // domyslny wzorzec (1.7.0)
  bad.begin(c); bad.loop();
  CHECK(!bad.enabled() && !bad.active() && ArduinoOTA.beginCalls == 0);   // placeholder = OTA wylaczone
  c.password = "short"; bad.begin(c); bad.loop(); CHECK(!bad.enabled());
  c.password = ""; bad.begin(c); bad.loop(); CHECK(!bad.enabled());

  CcOta ota; c.password = "bardzo-tajne-haslo"; ota.begin(c);
  CHECK(ota.enabled());
  bool started = false, ended = false; uint8_t err = 255;
  ota.onStart([&] { started = true; }); ota.onEnd([&] { ended = true; }); ota.onError([&](uint8_t e) { err = e; });
  ota.loop();
  CHECK(ota.active() && ArduinoOTA.beginCalls == 1 && ArduinoOTA.handleCalls == 1);
  // OTA karmi watchdoga w trakcie transferu
  CcWatchdog dummy; g_wdtInitialized = 1; g_wdtSubscribed = 0;
  ccWatchdog.begin(15000);
  int before = g_wdtResets;
  ArduinoOTA.startCb(); ArduinoOTA.progCb(10, 100); ArduinoOTA.progCb(60, 100); ArduinoOTA.endCb();
  CHECK(started && ended && ota.inProgress() && g_wdtResets >= before + 4);
  ArduinoOTA.errCb(OTA_END_ERROR); CHECK(err == OTA_END_ERROR && !ota.inProgress());
  // utrata Wi-Fi wstrzymuje OTA, powrot uruchamia ponownie
  g_wifiStatus = WL_DISCONNECTED; ota.loop(); CHECK(!ota.active() && ArduinoOTA.endCalls == 1);
  g_wifiStatus = WL_CONNECTED; ota.loop(); CHECK(ota.active() && ArduinoOTA.beginCalls == 2);
}

static std::vector<std::pair<std::string, std::string>> g_published;
static void testDiagnostics() {
  printf("[test] diagnostics\n");
  g_freeHeap = 221916; g_minHeap = 204176; g_maxAlloc = 110580; g_timerUs = 33600LL * 1000000LL;
  g_wifiStatus = WL_CONNECTED;
  CcWifi wifi; CcWifiConfig wc; wc.ssid = "a"; wc.password = "b"; wifi.begin(wc);
  CcRtcState rtc; g_resetReason = ESP_RST_POWERON; rtc.begin();
  CcSelfDiag sd; sd.begin();
  CcDiagnostics diag;
  CcDeviceInfo info;
  info.topicPrefix = "kolektor"; info.objectPrefix = "kolektor"; info.uniquePrefix = "esp32_kolektor";
  info.availabilityTopic = "kolektor/status"; info.deviceIdentifier = "esp32_kolektor_controller";
  info.deviceName = "Sterownik Basenu i Kolektora"; info.model = "ESP32 Pool Controller"; info.swVersion = "4.6R";
  diag.begin(info);
  ccAddSystemEntries(diag); ccAddWifiEntries(diag, wifi); ccAddResetEntries(diag, &rtc); ccAddSelfDiagEntries(diag, sd);
  CcEntry custom; custom.key = "dropped_commands"; custom.name = "Odrzucone \"polecenia\""; custom.stateClass = "total_increasing";
  custom.value = [](char* o, size_t s) { snprintf(o, s, "%u", 0u); };
  CHECK(diag.add(custom));
  CHECK(diag.count() == 14);
  int yields = 0, after = 0; diag.setYield([&] { yields++; }); diag.setAfterStates([&] { after++; });

  g_published.clear();
  CcPublishFn sink = [](const char* t, const char* p, bool retain) {
    g_published.push_back({ t, p }); return retain; };
  CHECK(diag.publishDiscovery(sink));
  CHECK(g_published.size() == 14 && yields == 14);
  FILE* f = fopen("/tmp/cc_discovery.jsonl", "w");
  bool sawBinary = false, sawUptimeTopic = false;
  for (auto& m : g_published) {
    fprintf(f, "%s\t%s\n", m.first.c_str(), m.second.c_str());
    if (m.first == "homeassistant/binary_sensor/kolektor_problem/config") sawBinary = true;
    if (m.first == "homeassistant/sensor/kolektor_uptime/config") sawUptimeTopic = true;
  }
  fclose(f);
  CHECK(sawBinary && sawUptimeTopic);

  g_published.clear();
  CHECK(diag.publishStates(sink));
  CHECK(g_published.size() == 14 && after == 1);
  bool okUptime = false, okRssi = false, okProblem = false, okRestore = false;
  for (auto& m : g_published) {
    if (m.first == "kolektor/diagnostics/uptime" && m.second == "33600") okUptime = true;
    if (m.first == "kolektor/diagnostics/wifi_rssi" && m.second == "-55") okRssi = true;
    if (m.first == "kolektor/diagnostics/problem" && m.second == "OFF") okProblem = true;
    if (m.first == "kolektor/diagnostics/restore_decision" && m.second == "POWER_OFF") okRestore = true;
  }
  CHECK(okUptime && okRssi && okProblem && okRestore);
  g_published.clear();
  CHECK(diag.publishEntry("problem", sink) && g_published.size() == 1);
  CHECK(!diag.publishEntry("nie_ma", sink));
}

int main() {
  testWatchdog(); testRtc(); testSelfDiag(); testWifi(); testOta(); testDiagnostics();
  printf("\nPASS: %d  FAIL: %d\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
