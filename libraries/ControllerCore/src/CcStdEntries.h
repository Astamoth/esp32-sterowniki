#pragma once
#include "CcConfig.h"
#include "CcDiagnostics.h"
#include "CcWifi.h"
#include "CcReset.h"
#include "CcRtcState.h"
#include "CcSelfDiag.h"
#if __has_include(<PubSubClient.h>)
#include "CcMqttSession.h"
#define CC_STD_ENTRIES_HAS_MQTT 1
#endif
#include <esp_timer.h>

// Gotowe encje diagnostyczne. Obiekty przekazane przez referencje musza zyc dluzej niz diag
// (zwykle sa globalne). Klucze zgodne z firmware 4.5R / 2.2R (te same tematy MQTT i unique_id).
// Od 1.1.0 kazda encje mozna dodac osobno (ccAdd<Nazwa>Entry); zestawy ccAdd...Entries dzialaja jak w 1.0.0.

// Nazwy widoczne w HA (domyslnie po polsku) - mozna nadpisac.
struct CcStdNames {
  const char* uptime = "Uptime sterownika";
  const char* freeHeap = "Wolny heap";
  const char* minFreeHeap = "Minimalny wolny heap";
  const char* maxAllocHeap = "Najwiekszy wolny blok pamieci";
  const char* wifiReconnects = "Reconnect Wi-Fi";
  const char* wifiRssi = "Sila sygnalu Wi-Fi";
  const char* wifiDisconnectReason = "Powod ostatniego rozlaczenia Wi-Fi";
  const char* resetReason = "Powod ostatniego resetu";
  const char* bootCount = "Licznik startow";
  const char* restoreDecision = "Decyzja po ostatnim resecie";
  const char* loopMax = "Najdluzsza petla loop";
  const char* problemReason = "Opis problemu sterownika";
  const char* problem = "Problem sterownika";
  const char* mqttReconnects = "Reconnect MQTT";           // 1.1.0
  const char* droppedCommands = "Odrzucone polecenia";     // 1.1.0
};

// 1.6.0 (#63): nazwy z polskimi znakami (HA przyjmuje UTF-8); domyslne w CcApp. CcStdNames() bez zmian (ASCII, jak w 1.5).
inline CcStdNames ccStdNamesPl() {
  CcStdNames n;
  n.uptime = "Czas pracy sterownika";
  n.freeHeap = "Wolny heap";
  n.minFreeHeap = "Minimalny wolny heap";
  n.maxAllocHeap = "Największy wolny blok pamięci";
  n.wifiReconnects = "Ponowne połączenia Wi-Fi";
  n.wifiRssi = "Siła sygnału Wi-Fi";
  n.wifiDisconnectReason = "Powód ostatniego rozłączenia Wi-Fi";
  n.resetReason = "Powód ostatniego resetu";
  n.bootCount = "Licznik startów";
  n.restoreDecision = "Decyzja po ostatnim resecie";
  n.loopMax = "Najdłuższa pętla loop";
  n.problemReason = "Opis problemu sterownika";
  n.problem = "Problem sterownika";
  n.mqttReconnects = "Ponowne połączenia MQTT";
  n.droppedCommands = "Odrzucone polecenia";
  return n;
}

// ---------------- pojedyncze encje (1.1.0) ----------------
inline bool ccAddUptimeEntry(CcDiagnostics& d, const CcStdNames& n = CcStdNames()) {
  CcEntry e; e.key = "uptime"; e.name = n.uptime; e.unit = "s"; e.deviceClass = "duration"; e.icon = "mdi:timer-outline";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%llu", (unsigned long long)(esp_timer_get_time() / 1000000LL)); };
  return d.add(e);
}
inline bool ccAddFreeHeapEntry(CcDiagnostics& d, const CcStdNames& n = CcStdNames()) {
  CcEntry e; e.key = "free_heap"; e.name = n.freeHeap; e.unit = "B"; e.stateClass = "measurement"; e.icon = "mdi:memory";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%u", (unsigned)ESP.getFreeHeap()); };
  return d.add(e);
}
inline bool ccAddMinFreeHeapEntry(CcDiagnostics& d, const CcStdNames& n = CcStdNames()) {
  CcEntry e; e.key = "min_free_heap"; e.name = n.minFreeHeap; e.unit = "B"; e.stateClass = "measurement"; e.icon = "mdi:memory";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%u", (unsigned)ESP.getMinFreeHeap()); };
  return d.add(e);
}
inline bool ccAddMaxAllocHeapEntry(CcDiagnostics& d, const CcStdNames& n = CcStdNames()) {
  CcEntry e; e.key = "max_alloc_heap"; e.name = n.maxAllocHeap; e.unit = "B"; e.stateClass = "measurement"; e.icon = "mdi:memory";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%u", (unsigned)ESP.getMaxAllocHeap()); };
  return d.add(e);
}
inline bool ccAddWifiReconnectsEntry(CcDiagnostics& d, CcWifi& wifi, const CcStdNames& n = CcStdNames()) {
  CcEntry e; e.key = "wifi_reconnects"; e.name = n.wifiReconnects; e.stateClass = "total_increasing"; e.icon = "mdi:wifi-sync";
  e.value = [&wifi](char* o, size_t s) { snprintf(o, s, "%lu", (unsigned long)wifi.reconnectCount()); };
  return d.add(e);
}
inline bool ccAddWifiRssiEntry(CcDiagnostics& d, CcWifi& wifi, const CcStdNames& n = CcStdNames()) {
  CcEntry e; e.key = "wifi_rssi"; e.name = n.wifiRssi; e.unit = "dBm"; e.deviceClass = "signal_strength"; e.stateClass = "measurement";
  e.value = [&wifi](char* o, size_t s) { snprintf(o, s, "%d", wifi.rssi()); };
  return d.add(e);
}
inline bool ccAddWifiDisconnectReasonEntry(CcDiagnostics& d, CcWifi& wifi, const CcStdNames& n = CcStdNames()) {
  CcEntry e; e.key = "wifi_disconnect_reason"; e.name = n.wifiDisconnectReason; e.icon = "mdi:wifi-alert";
  e.value = [&wifi](char* o, size_t s) { wifi.formatDisconnectReason(o, s); };
  return d.add(e);
}
inline bool ccAddResetReasonEntry(CcDiagnostics& d, const CcStdNames& n = CcStdNames()) {
  CcEntry e; e.key = "reset_reason"; e.name = n.resetReason; e.icon = "mdi:restart-alert";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%s", CcReset::reasonText()); };
  return d.add(e);
}
inline bool ccAddBootCountEntry(CcDiagnostics& d, const CcStdNames& n = CcStdNames()) {
  CcEntry e; e.key = "boot_count"; e.name = n.bootCount; e.stateClass = "total_increasing"; e.icon = "mdi:restart";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%lu", (unsigned long)CcReset::bootCount()); };
  return d.add(e);
}
inline bool ccAddRestoreDecisionEntry(CcDiagnostics& d, CcRtcState& rtc, const CcStdNames& n = CcStdNames()) {
  CcEntry e; e.key = "restore_decision"; e.name = n.restoreDecision; e.icon = "mdi:restore-alert";
  e.value = [&rtc](char* o, size_t s) { snprintf(o, s, "%s", rtc.decisionText()); };
  return d.add(e);
}
inline bool ccAddLoopMaxEntry(CcDiagnostics& d, CcSelfDiag& sd, const CcStdNames& n = CcStdNames()) {
  CcEntry e; e.key = "loop_max_ms"; e.name = n.loopMax; e.unit = "ms"; e.stateClass = "measurement"; e.icon = "mdi:timer-sand";
  e.value = [&sd](char* o, size_t s) { snprintf(o, s, "%lu", (unsigned long)sd.loopWindowMax()); };
  return d.add(e);
}
inline bool ccAddProblemReasonEntry(CcDiagnostics& d, CcSelfDiag& sd, const CcStdNames& n = CcStdNames()) {
  CcEntry e; e.key = "problem_reason"; e.name = n.problemReason; e.icon = "mdi:alert-circle-outline";
  e.value = [&sd](char* o, size_t s) { sd.reasonText(o, s); };
  return d.add(e);
}
inline bool ccAddProblemEntry(CcDiagnostics& d, CcSelfDiag& sd, const CcStdNames& n = CcStdNames()) {
  CcEntry e; e.key = "problem"; e.name = n.problem; e.binary = true; e.deviceClass = "problem";
  e.value = [&sd](char* o, size_t s) { snprintf(o, s, "%s", sd.active() ? "ON" : "OFF"); };
  return d.add(e);
}
#ifdef CC_STD_ENTRIES_HAS_MQTT
inline bool ccAddMqttReconnectsEntry(CcDiagnostics& d, CcMqttSession& mqtt, const CcStdNames& n = CcStdNames()) {
  CcEntry e; e.key = "mqtt_reconnects"; e.name = n.mqttReconnects; e.stateClass = "total_increasing"; e.icon = "mdi:lan-connect";
  e.value = [&mqtt](char* o, size_t s) { snprintf(o, s, "%lu", (unsigned long)mqtt.reconnectCount()); };
  return d.add(e);
}
inline bool ccAddDroppedCommandsEntry(CcDiagnostics& d, CcMqttSession& mqtt, const CcStdNames& n = CcStdNames()) {
  CcEntry e; e.key = "dropped_commands"; e.name = n.droppedCommands; e.stateClass = "total_increasing"; e.icon = "mdi:counter";
  e.value = [&mqtt](char* o, size_t s) { snprintf(o, s, "%lu", (unsigned long)mqtt.droppedCount()); };
  return d.add(e);
}
// mqtt_reconnects, dropped_commands
inline void ccAddMqttEntries(CcDiagnostics& d, CcMqttSession& mqtt, const CcStdNames& n = CcStdNames()) {
  ccAddMqttReconnectsEntry(d, mqtt, n);
  ccAddDroppedCommandsEntry(d, mqtt, n);
}
#endif

// ---------------- zestawy (jak w 1.0.0) ----------------
// uptime, free_heap, min_free_heap, max_alloc_heap
inline void ccAddSystemEntries(CcDiagnostics& d, const CcStdNames& n = CcStdNames()) {
  ccAddUptimeEntry(d, n);
  ccAddFreeHeapEntry(d, n);
  ccAddMinFreeHeapEntry(d, n);
  ccAddMaxAllocHeapEntry(d, n);
}
// wifi_reconnects, wifi_rssi, wifi_disconnect_reason
inline void ccAddWifiEntries(CcDiagnostics& d, CcWifi& wifi, const CcStdNames& n = CcStdNames()) {
  ccAddWifiReconnectsEntry(d, wifi, n);
  ccAddWifiRssiEntry(d, wifi, n);
  ccAddWifiDisconnectReasonEntry(d, wifi, n);
}
// reset_reason, boot_count  (+ opcjonalnie restore_decision; rtc moze byc nullptr)
inline void ccAddResetEntries(CcDiagnostics& d, CcRtcState* rtc = nullptr, const CcStdNames& n = CcStdNames()) {
  ccAddResetReasonEntry(d, n);
  ccAddBootCountEntry(d, n);
  if (rtc) ccAddRestoreDecisionEntry(d, *rtc, n);
}
// 1.5.0 (#47): opis przyczyny PRZED flaga, zeby automatyzacja uruchomiona na "on" widziala aktualny opis.
inline bool ccPublishProblemState(CcDiagnostics& d, CcSelfDiag& sd, const CcPublishFn& publish) {
  if (!d.publishEntry("problem_reason", publish) || !d.publishEntry("problem", publish)) return false;
  sd.markPublished();
  return true;
}

// loop_max_ms, problem_reason, problem (binary_sensor)
// 1.5.0 (#47): rejestruje tez publikacje stanu "Problem sterownika" w synchronizacji sesji MQTT przed "online",
// zeby HA po resecie nie pokazal starego "on" z retained.
inline void ccAddSelfDiagEntries(CcDiagnostics& d, CcSelfDiag& sd, const CcStdNames& n = CcStdNames()) {
  ccAddLoopMaxEntry(d, sd, n);
  ccAddProblemReasonEntry(d, sd, n);
  ccAddProblemEntry(d, sd, n);
#ifdef CC_STD_ENTRIES_HAS_MQTT
  CcDiagnostics* dp = &d;
  CcSelfDiag* sp = &sd;
  CcMqttSession::setBeforeOnline([dp, sp](const CcPublishFn& publish) { return ccPublishProblemState(*dp, *sp, publish); });
#endif
}

// Flaga "Problem sterownika" jest wysylana od razu po zmianie (1.1.0). Wywoluj w loop() po selfDiag.endLoop().
inline void ccServiceProblemFlag(CcDiagnostics& d, CcSelfDiag& sd, const CcPublishFn& publish, bool sessionReady) {
  if (!sd.changed() || !sessionReady) return;
  ccPublishProblemState(d, sd, publish);   // 1.5.0 (#47): opis przed flaga
}
