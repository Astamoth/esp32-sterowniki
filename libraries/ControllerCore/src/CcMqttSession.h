#pragma once
#include "CcConfig.h"
#include "CcDiagnostics.h"   // CcPublishFn
#include <PubSubClient.h>

#ifndef CC_MQTT_QUEUE_SIZE
#define CC_MQTT_QUEUE_SIZE 12          // rozmiar kolejki polecen (wspolny dla wszystkich kontrolerow)
#endif
#ifndef CC_MQTT_MAX_COMMAND_TOPICS
#define CC_MQTT_MAX_COMMAND_TOPICS 16  // maks. liczba tematow polecen
#endif
#ifndef CC_MQTT_MAX_TOPIC_LEN
#define CC_MQTT_MAX_TOPIC_LEN 96       // maks. dlugosc tematu polecenia (z zerem konczacym)
#endif

#ifndef CC_MQTT_MAX_EXTERNAL_TOPICS
#define CC_MQTT_MAX_EXTERNAL_TOPICS 8  // 1.3.0: maks. liczba tematow zewnetrznych tylko do odczytu
#endif

#ifndef CC_MQTT_TEXT_MAX
#define CC_MQTT_TEXT_MAX 24            // 1.2.0: maks. dlugosc polecenia tekstowego (z zerem konczacym)
#endif

// 1.2.0: rodzaj polecenia na danym temacie. Bool = jak dotad (onParse + onExecute).
// Number = liczba zmiennoprzecinkowa (kropka dziesietna), Text = krotki tekst bez znakow sterujacych.
// 1.6.0 (#63): Line = linia konsoli (do CC_MQTT_LINE_MAX - 1 znakow), przekazywana od razu do onLine() bez kolejki.
enum class CcCmdKind : uint8_t { Bool = 0, Number = 1, Text = 2, Line = 3 };

#ifndef CC_MQTT_LINE_MAX
#define CC_MQTT_LINE_MAX 64            // 1.6.0: maks. dlugosc linii konsoli (z zerem konczacym)
#endif

struct CcMqttConfig {
  const char* server = "";
  uint16_t port = 1883;
  const char* clientId = "esp32-controller";
  const char* user = nullptr;          // przekazywane do PubSubClient bez zmian (nullptr = anonimowo)
  const char* password = nullptr;
  const char* availabilityTopic = "device/status";   // LWT "offline" (qos 1, retained) i "online" po synchronizacji
  uint16_t bufferSize = 1024;
  uint16_t keepAliveSec = 30;
  uint16_t socketTimeoutSec = 2;         // oczekiwanie na odpowiedz brokera (CONNACK)
  // 1.8.0 (#105): limity klienta sieciowego, ustawia je CcApp (CcNetClient). TCP 1,5 s + CONNACK 2 s < prog SLOW_LOOP (4 s).
  uint32_t connectTimeoutMs = 1500;      // nawiazanie polaczenia TCP
  uint32_t writeTimeoutMs = 2000;        // wyslanie jednej wiadomosci; po przekroczeniu polaczenie jest zrywane
  uint32_t reconnectIntervalMs = 5000;   // odstep prob polaczenia i ponowienia synchronizacji
  uint32_t reconnectMaxMs = 30000;       // 1.4.0: gorna granica odstepu po kolejnych nieudanych polaczeniach (5 s, 15 s, 30 s, ...); 0 = bez wydluzania
  uint32_t discoveryRetryMs = 30000;     // odstep ponowien discovery
};

// Sesja MQTT wspolna dla kontrolerow: polaczenie z LWT, czyszczenie retained polecen przed subskrypcja,
// kolejnosc synchronizacji, ponawianie discovery, licznik reconnectow oraz kolejka polecen (FIFO, 1 polecenie na obieg).
//
// Polecenie = { indeks tematu, wlacz/wylacz }. Format payloadu (ON/OFF, OPEN/CLOSE, ...) i wykonanie
// dostarcza projekt przez hooki onParse() i onExecute().
// Polecenia przed gotowa sesja sa ODRZUCANE i liczone (dropped). Wykonanie wymaga gotowej sesji.
// Tylko JEDNA instancja w programie.
class CcMqttSession {
 public:
  using ParseFn = std::function<bool(uint8_t index, const uint8_t* payload, unsigned int length, bool& on)>;
  using ExecuteFn = std::function<void(uint8_t index, bool on)>;
  using ExecuteNumberFn = std::function<void(uint8_t index, float value)>;   // 1.2.0
  using ExecuteTextFn = std::function<void(uint8_t index, const char* text)>; // 1.2.0
  using ExternalFn = std::function<void(uint8_t index, const uint8_t* payload, unsigned int length)>;   // 1.3.0
  using LineFn = std::function<void(uint8_t index, const char* line)>;   // 1.6.0
  using BoolFn = std::function<bool()>;
  using VoidFn = std::function<void()>;

  explicit CcMqttSession(PubSubClient& client) : _client(client) {}

  void begin(const CcMqttConfig& cfg);
  int addCommandTopic(const char* topic, CcCmdKind kind = CcCmdKind::Bool);   // zwraca indeks (0..) albo -1; wywolaj po begin(), przed loop()

  // 1.3.0: temat zewnetrzny tylko do odczytu (np. odczyty z innego sterownika). Subskrypcja po polaczeniu, retained NIE jest
  // czyszczone. Wiadomosci trafiaja do onExternal(index, payload, length) takze przed gotowa sesja (retained przychodzi zaraz
  // po subskrypcji). Zwraca indeks (0..) albo -1; wywolaj po begin(), przed loop().
  int addExternalTopic(const char* topic);
  void onExternal(ExternalFn fn) { _external = fn; }

  // Hooki projektu
  void onParse(ParseFn fn) { _parse = fn; }        // false = polecenie odrzucone (liczone)
  void onExecute(ExecuteFn fn) { _execute = fn; }  // wywolywane maks. raz na obieg loop(), tylko gdy sesja gotowa
  void onExecuteNumber(ExecuteNumberFn fn) { _executeNumber = fn; }   // polecenia Number (poprawnie sparsowana, skonczona liczba)
  void onExecuteText(ExecuteTextFn fn) { _executeText = fn; }         // polecenia Text
  // 1.6.0 (#63): polecenia Line (konsola). Wywolywane w callbacku klienta MQTT, tylko przy gotowej sesji; odbiorca kopiuje
  // linie i wykonuje ja poza callbackiem (CcConsole). Pusta, za dluga albo ze znakami sterujacymi = odrzucona (dropped).
  void onLine(LineFn fn) { _line = fn; }
  void onSync(BoolFn fn) { _sync = fn; }           // opublikuj aktualne stany; false = synchronizacja nieudana (ponowienie)
  void onDiscovery(BoolFn fn) { _discovery = fn; } // opublikuj discovery; false = ponowienie co discoveryRetryMs
  void onSessionReady(VoidFn fn) { _ready = fn; }
  // 1.5.0 (#47): publikacja wywolywana w synchronizacji po onSync projektu, a przed "online" (false = synchronizacja
  // nieudana, ponowienie jak dla stanow projektu). Statyczny, bo sesja ma jedna instancje; rejestruje go
  // ccAddSelfDiagEntries() (stan "Problem sterownika" przed online).
  using BeforeOnlineFn = std::function<bool(const CcPublishFn& publish)>;
  static void setBeforeOnline(BeforeOnlineFn fn) { s_beforeOnline = fn; }  // po udanej synchronizacji i probie discovery (np. publikacja diagnostyki)

  void loop(uint32_t now, bool wifiUp);            // wywoluj w kazdym obiegu loop(); przekaz czas z poczatku obiegu

  bool connected() { return _client.connected(); }
  bool ready() const { return _sessionReady; }
  uint32_t connectFailures() const { return _connectFails; }   // 1.4.0: kolejne nieudane proby (0 po sukcesie); 1.8.0: takze zerwane w trakcie startu sesji
  uint32_t currentReconnectIntervalMs() const;                // 1.4.0: odstep do nastepnej proby polaczenia
  uint32_t reconnectCount() const { return _reconnects; }   // udane reconnecty (pierwsze polaczenie nie jest liczone)
  uint32_t droppedCount() const { return _dropped; }
  uint8_t queueCount() const { return _count; }
  static constexpr uint8_t queueSize() { return (uint8_t)CC_MQTT_QUEUE_SIZE; }
  void clearQueue();

  bool publish(const char* topic, const char* payload, bool retain = true);  // z logiem bledu

  // 1.6.0 (#63): jeden sposob publikacji stanow we wszystkich sterownikach (retained, log bledu w publish()).
  // Brak wartosci = "None" (stan nieznany w HA, bez ostrzezenia przy encji liczbowej).
  bool publishNone(const char* topic) { return publish(topic, "None", true); }
  bool publishFloat(const char* topic, float value, bool valid = true, uint8_t decimals = 1);   // valid=false lub nie-liczba = None
  bool publishInt(const char* topic, long value, bool valid = true);
  bool publishOnOff(const char* topic, bool on) { return publish(topic, on ? "ON" : "OFF", true); }
  CcPublishFn publisher();                                                    // dla CcDiagnostics / CcHaDiscovery

  // Pomocnicze dla hookow onParse()
  static bool payloadEquals(const uint8_t* payload, unsigned int length, const char* expected);
  static bool payloadEqualsIgnoreCase(const uint8_t* payload, unsigned int length, const char* expected);
  static bool parseNumber(const uint8_t* payload, unsigned int length, float& out);   // 1.2.0: scisle (tylko cyfry . + - e E)

 private:
  struct Command { uint8_t index; uint8_t kind; bool on; float number; char text[CC_MQTT_TEXT_MAX]; };

  static void onMessageStatic(char* topic, uint8_t* payload, unsigned int length);
  void onMessage(char* topic, uint8_t* payload, unsigned int length);
  bool enqueue(const Command& c);
  void processQueue();
  void trackEvents();
  bool clearRetainedCommands();
  bool subscribeCommandTopics();
  bool subscribeExternalTopics();
  bool synchronize();
  void reconnect();
  void startSession();
  void countFailure() { if (_connectFails < 0xFFFFFFFFUL) _connectFails++; }
  void maintain(uint32_t now);

  static CcMqttSession* s_instance;
  static BeforeOnlineFn s_beforeOnline;

  PubSubClient& _client;
  CcMqttConfig _cfg;
  char _topics[CC_MQTT_MAX_COMMAND_TOPICS][CC_MQTT_MAX_TOPIC_LEN];
  uint8_t _kinds[CC_MQTT_MAX_COMMAND_TOPICS] = {0};
  uint8_t _topicCount = 0;
  char _extTopics[CC_MQTT_MAX_EXTERNAL_TOPICS][CC_MQTT_MAX_TOPIC_LEN];
  uint8_t _extCount = 0;
  ExternalFn _external;
  LineFn _line;
  Command _queue[CC_MQTT_QUEUE_SIZE];
  uint8_t _head = 0, _tail = 0, _count = 0;

  ParseFn _parse;
  ExecuteFn _execute;
  ExecuteNumberFn _executeNumber;
  ExecuteTextFn _executeText;
  BoolFn _sync, _discovery;
  VoidFn _ready;

  bool _sessionReady = false;
  bool _discoveryPending = false;
  bool _startPending = false;          // 1.8.0 (#105): polaczono, start sesji w nastepnym obiegu loop()
  bool _wasConnected = false;
  bool _connectedOnce = false;
  uint32_t _nowMs = 0;                 // czas z ostatniego loop(now) - jedyne zrodlo czasu sesji
  uint32_t _lastReconnect = 0;
  uint32_t _lastDiscoveryAttempt = 0;
  uint32_t _reconnects = 0;
  uint32_t _connectFails = 0;
  uint32_t _dropped = 0;
};
