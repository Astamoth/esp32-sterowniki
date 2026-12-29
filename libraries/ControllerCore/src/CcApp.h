#pragma once
// 1.6.0 (#27): fasada CcApp - jedno miejsce, ktore spina licznik startow, watchdog, Wi-Fi, OTA, self-diagnostyke,
// diagnostyke HA, discovery, sesje MQTT i konsole (#63) w tej samej kolejnosci we wszystkich sterownikach.
// Szkic zostaje przy swojej logice (czujniki, pompy, zawory, ekran) i ma dostep do modulow przez pola publiczne.
//
// Uzycie (szkic):
//   CcApp app;                                  // globalnie; tylko JEDNA instancja (sesja MQTT ma jedna instancje)
//   CcMqttSession& mqtt = app.mqtt;             // opcjonalnie: dotychczasowe nazwy w szkicu
//   setup():  stan bezpieczny wyjsc -> Serial -> app.beginBoot(cfg) -> (rzeczy szkicu przed siecia, np. przywrocenie pomp)
//             -> app.begin(cfg) -> wlasne encje diagnostyczne (app.diag.add), polecenia (app.addCommand),
//             hooki sesji (app.mqtt.onParse/onExecute/onSync...), app.onDiscovery/onSessionReady/onDiagnosticsLog
//   loop():   uint32_t now = app.loopBegin(); ...logika szkicu...; app.loopEnd(); delay(5);
// Uwaga: app.mqtt.onDiscovery() i app.mqtt.onSessionReady() ustawia CcApp - szkic uzywa app.onDiscovery()/app.onSessionReady().
#include "CcConfig.h"
#include <WiFi.h>
#include <PubSubClient.h>
#include "CcNetClient.h"
#include "CcWatchdog.h"
#include "CcWifi.h"
#include "CcOta.h"
#include "CcReset.h"
#include "CcSelfDiag.h"
#include "CcDiagnostics.h"
#include "CcHaDiscovery.h"
#include "CcMqttSession.h"
#include "CcConsole.h"
#include "CcStdEntries.h"

struct CcAppConfig {
  // Urzadzenie wg wspolnego schematu (#63): prefiks tematow i dane do bloku "device" w HA (literaly).
  const char* prefix = "device";             // np. "basen", "co", "nawadnianie"
  const char* deviceName = "ESP32 Device";
  const char* model = "ESP32";
  const char* manufacturer = "DIY";
  const char* swVersion = "1.0.0";

  // Licznik startow w NVS (przestrzen i klucz; ta sama para = kontynuacja liczenia).
  const char* bootNamespace = "cc";
  const char* bootKey = "boots";
  uint32_t watchdogMs = 15000;

  uint32_t diagnosticsIntervalMs = 5UL * 60UL * 1000UL;   // cykliczna publikacja diagnostyki (0 = wylaczona)
  bool standardEntries = true;   // encje diagnostyczne biblioteki: system, Wi-Fi, reset, self-diag, MQTT
  CcStdNames stdNames = ccStdNamesPl();   // ich nazwy w HA (domyslnie z polskimi znakami)
  bool console = true;           // konsola: Serial + <prefiks>/konsola (odpowiedz <prefiks>/konsola/odp)

  // Konfiguracje modulow bez zmian. mqtt.availabilityTopic jest nadpisywany: <prefiks>/status.
  CcWifiConfig wifi;
  CcOtaConfig ota;
  CcSelfDiagConfig selfDiag;
  CcMqttConfig mqtt;
};

class CcApp {
 public:
  using BoolFn = std::function<bool()>;
  using VoidFn = std::function<void()>;

  CcApp() : client(net), mqtt(client) {}
  CcApp(const CcApp&) = delete;
  CcApp& operator=(const CcApp&) = delete;

  // Moduly (pola publiczne; szkic korzysta z nich wprost).
  CcNetClient net;   // 1.8.0 (#105): wysylanie z limitem czasu
  PubSubClient client;
  CcMqttSession mqtt;
  CcWifi wifi;
  CcOta ota;
  CcSelfDiag selfDiag;
  CcDiagnostics diag;
  CcHaDiscovery ha;
  CcConsole console;
  CcDevice device;

  // Krok 1: licznik startow (log z powodem resetu) i watchdog. Zwraca nowa wartosc licznika.
  uint32_t beginBoot(const CcAppConfig& cfg);
  // Krok 2: urzadzenie, Wi-Fi, OTA, self-diagnostyka, diagnostyka (encje standardowe, karmienie watchdoga), discovery,
  // sesja MQTT, konsola. Hooki ota.onStart() itp. ustaw przed begin() albo po nim (begin ich nie kasuje).
  bool begin(const CcAppConfig& cfg);

  // Polecenie na <prefiks>/<klucz>/set. Zwraca indeks tematu dla hookow sesji albo -1. Po begin(), przed pierwszym loopBegin().
  int addCommand(const char* key, CcCmdKind kind = CcCmdKind::Bool);

  // Hooki szkicu.
  void onDiscovery(BoolFn fn) { _discovery = fn; }        // encje szkicu; diagnostyke biblioteki CcApp publikuje po nim
  void onSessionReady(VoidFn fn) { _ready = fn; }         // po publikacji diagnostyki przy gotowej sesji
  // Log szeregowy co diagnosticsIntervalMs (przed publikacja). 1.7.0 (#75, A-2): wspolna czesc (uptime, reset, heap, Wi-Fi,
  // MQTT, kolejka, self-diag) wypisuje CcApp; hook szkicu dopisuje tylko swoje linie (pompy, zawory, czujniki).
  void onDiagnosticsLog(VoidFn fn) { _diagLog = fn; }
  void logDiagnostics();   // wspolna czesc + hook szkicu (wywolywane przez loopEnd(); mozna tez recznie)

  // Petla: logika szkicu miedzy loopBegin() a loopEnd() (pomiar najdluzszej petli obejmuje szkic).
  uint32_t loopBegin();   // self-diag, Wi-Fi, OTA, sesja MQTT, konsola; zwraca now z poczatku obiegu
  void loopEnd();         // diagnostyka cykliczna, RSSI, koniec pomiaru petli (bez OTA), "Problem sterownika", watchdog

  // Publikacja stanu po kluczu: <prefiks>/<klucz> (retained, brak wartosci = None).
  bool publishText(const char* key, const char* text);
  bool publishFloat(const char* key, float value, bool valid = true, uint8_t decimals = 1);
  bool publishInt(const char* key, long value, bool valid = true);
  bool publishOnOff(const char* key, bool on);
  bool publishNone(const char* key);
  bool publishEntity(const CcHaEntity& e) { return ha.publish(e, mqtt.publisher()); }
  bool stateTopic(const char* key, char* out, size_t size) const { return device.stateTopic(key, out, size); }

  bool ready() const { return mqtt.ready(); }
  void publishDiagnosticsNow();   // np. po zmianie wartosci diagnostycznej; best-effort, tylko przy gotowej sesji

 private:
  bool discoveryHook();
  void readyHook();

  BoolFn _discovery;
  VoidFn _ready, _diagLog;
  bool systemCommand(const char* cmd, const char* args, const CcConsole::ReplyFn& reply);
  const char* _bootNs = "cc";
  const char* _bootKey = "boots";
  bool _console = true;
  bool _consoleAdded = false;
  uint32_t _diagIntervalMs = 0;
  uint32_t _lastDiag = 0;
  char _consoleTopic[CC_PREFIX_MAX + 12] = "";
  char _consoleReply[CC_PREFIX_MAX + 16] = "";
};
