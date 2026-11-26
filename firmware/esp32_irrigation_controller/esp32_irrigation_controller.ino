#include <ControllerCore.h>   // biblioteka ControllerCore 1.1.0 (watchdog, Wi-Fi, OTA, sesja MQTT, diagnostyka)
#include <WiFi.h>
#include <PubSubClient.h>
#include <ctype.h>
#include <esp_timer.h>

// =====================================================
// ESP32 IRRIGATION CONTROLLER 3.4R
// Sesja MQTT (polaczenie, synchronizacja, kolejka polecen) i discovery zaworow pochodza z biblioteki
// ControllerCore 1.1.0 (zainstaluj ControllerCore-1.1.0.zip), razem z watchdogiem, Wi-Fi, OTA,
// reset/licznikiem startow, diagnostyka i self-diagnostyka.
// Sterowanie zaworami BEZ zmian wzgledem 2.2R: blokada, break-before-make, limit 30 min,
// awaryjne zamkniecie po 5 min bez lacznosci. Tematy MQTT, unique_id i nazwy encji HA bez zmian.
// ESP32-WROOM-32U | Arduino-ESP32 3.x
// 10 zaworow 24 V AC, przekazniki aktywne LOW
//
// Zmiana wzgledem 3.1R: polecenie, ktore przyjdzie przed gotowa sesja MQTT, jest odrzucane i liczone
// (encja "Odrzucone polecenia"); wczesniej czekalo w kolejce i wykonywalo sie po resynchronizacji.
// Warunek wykonania polecenia to wylacznie "sesja gotowa".
//
// Ujednolicone ze sterownikiem basenu: watchdog 15 s (reconfigure), Wi-Fi (reconnect co 30 s,
// pelny restart radia co 5. probe, bez modem-sleep), OTA z haslem (na starcie aktualizacji zawory sa
// zamykane), powod resetu i licznik startow, self-diagnostyka z flaga "Problem sterownika".
// Po resecie wszystkie zawory sa zamkniete (stan bezpieczny), bez przywracania stanu.
// =====================================================

constexpr const char* FW_VERSION = "3.4R";

// ===================================================================
// WIFI / MQTT / OTA - dane z biblioteki CcSecrets (wspolne dla wszystkich kontrolerow)
// ===================================================================
// Plik z haslami jest TYLKO na komputerze: Dokumenty/Arduino/libraries/CcSecrets/ (szablon: templates/CcSecrets w repozytorium).
// Include jest bezwarunkowy: gdy biblioteki brakuje, kompilacja konczy sie bledem zamiast po cichu uzyc pustych danych.
#include <CcSecrets.h>
const char* WIFI_SSID     = CC_WIFI_SSID;
const char* WIFI_PASSWORD = CC_WIFI_PASSWORD;
const char* MQTT_SERVER   = CC_MQTT_SERVER;
constexpr uint16_t MQTT_PORT = CC_MQTT_PORT;
const char* MQTT_USER     = CC_MQTT_USER;
const char* MQTT_PASSWORD = CC_MQTT_PASSWORD;
const char* OTA_PASSWORD  = CC_OTA_PASSWORD;

// ===================================================================
// IDENTYFIKATORY URZADZENIA (inne w kazdym kontrolerze)
// ===================================================================
const char* OTA_HOSTNAME = "nawadnianie-esp32";   // nazwa w Arduino IDE (Narzedzia > Port > sieciowe)
const char* MQTT_CLIENT_ID = "ESP32_IRRIGATION_CONTROLLER_V2";
const char* BASE_TOPIC = "esp32_irrigation_controller_v2/valve/";
const char* AVAILABILITY_TOPIC = "esp32_irrigation_controller_v2/status";
const char* DEVICE_IDENTIFIER = "esp32_irrigation_controller_v2";

// ---------------- ZAWORY ----------------
constexpr uint8_t RELAY_COUNT = 10;
const uint8_t relayPins[RELAY_COUNT] = { 22, 23, 25, 26, 27, 18, 19, 21, 4, 13 };
bool relayState[RELAY_COUNT] = { false };
unsigned long valveOpenTime[RELAY_COUNT] = { 0 };
constexpr unsigned long MAX_OPEN_TIME_MS = 30UL * 60UL * 1000UL;
constexpr unsigned long VALVE_SWITCH_DELAY_MS = 100UL;

// ---------------- BEZPIECZENSTWO ----------------
constexpr unsigned long MAX_DISCONNECT_TIME_MS = 5UL * 60UL * 1000UL;
bool isDisconnected = false;
bool emergencyShutdownTriggered = false;
unsigned long disconnectStartTime = 0;

// ---------------- WATCHDOG ----------------
constexpr uint32_t WDT_TIMEOUT_MS = 15000; // jak w sterowniku basenu; ustawiany przez reconfigure

// ---------------- DIAGNOSTYKA ----------------
unsigned long lastDiagnosticTime = 0;
constexpr unsigned long DIAGNOSTIC_INTERVAL_MS = 5UL * 60UL * 1000UL;

// ---------------- OBIEKTY ----------------
WiFiClient espClient;
PubSubClient client(espClient);
CcMqttSession mqtt(client);   // sesja MQTT + kolejka polecen (ControllerCore 1.1.0)
CcHaDiscovery ha;             // builder discovery encji projektu

CcWifi wifi;
CcOta ota;
CcSelfDiag selfDiag;
CcDiagnostics diag;

// ---------------- SELF-DIAGNOSTYKA: PROGI (dobrane z wykresow HA, 23-26.11.2026) ----------------
// Dane z pracy 3.2R: wolny heap ok. 210 kB, minimum od startu 194 kB, najwiekszy blok ok. 110 kB (bez wycieku, stale),
// petla ok. 55 ms, wyskoki do ok. 340-600 ms przy starcie i rozlaczeniu Wi-Fi.
// Prog petli: nie nizej niz ok. 4 s, bo nieudane polaczenie z brokerem MQTT blokuje petle do ok. 3 s (limit polaczenia
// TCP); WDT = 15 s, wiec 4 s jest nadal ponizej 1/3 WDT.
constexpr uint32_t SELFDIAG_HEAP_LOW_B      = 120000; // wolny heap ponizej = LOW_HEAP
constexpr uint32_t SELFDIAG_MAX_BLOCK_LOW_B = 70000;  // najwiekszy ciagly blok ponizej = FRAGMENTED
constexpr uint32_t SELFDIAG_LOOP_MAX_MS     = 4000;   // jedna iteracja loop() dluzej = SLOW_LOOP (WDT = 15 s)
constexpr uint8_t  SELFDIAG_LEAK_STREAK_H   = 6;      // tyle godzin z rzedu nowych minimow heap = HEAP_LEAK
constexpr uint32_t SELFDIAG_LEAK_MIN_DROP_B = 2000;   // i spadek minimum o co najmniej tyle bajtow

// =====================================================
// TEMATY MQTT
// =====================================================
void makeTopic(char* buffer, size_t bufferSize, uint8_t index, const char* suffix) {
  if (buffer == nullptr || bufferSize == 0 || index >= RELAY_COUNT) return;
  snprintf(buffer, bufferSize, "%s%02u/%s", BASE_TOPIC, (unsigned)(index + 1), suffix);
}

// =====================================================
// PUBLIKACJA STANU
// =====================================================
bool publishValveState(uint8_t index) {
  if (index >= RELAY_COUNT || !client.connected()) return false;
  char topic[112];
  makeTopic(topic, sizeof(topic), index, "state");
  bool result = client.publish(topic, relayState[index] ? "open" : "closed", true);
  if (!result) Serial.printf("[MQTT] Blad publikacji stanu zaworu %u\n", (unsigned)(index + 1));
  return result;
}

// =====================================================
// ZAMYKANIE POJEDYNCZEGO ZAWORU
// =====================================================
void closeValve(uint8_t index, bool publishState = true) {
  if (index >= RELAY_COUNT) return;
  Serial.printf("[INFO] Zamykanie zaworu %u\n", (unsigned)(index + 1));
  bool wasOpen = relayState[index];
  digitalWrite(relayPins[index], HIGH);
  relayState[index] = false;
  valveOpenTime[index] = 0;
  if (wasOpen && publishState) publishValveState(index);
  Serial.printf("[INFO] Zawor %u ZAMKNIETY.\n", (unsigned)(index + 1));
}

// =====================================================
// AWARYJNE ZAMYKANIE WSZYSTKICH ZAWOROW
// =====================================================
void emergencyShutdown() {
  if (emergencyShutdownTriggered) return;
  emergencyShutdownTriggered = true;
  mqtt.clearQueue();
  Serial.println();
  Serial.println("================================");
  Serial.println("[ALARM] AWARYJNE ZAMYKANIE!");
  Serial.println("[ALARM] Brak Wi-Fi lub MQTT przez 5 minut.");
  Serial.println("================================");

  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    closeValve(i, false);
    ccWatchdog.feed();
  }
  if (client.connected()) {
    for (uint8_t i = 0; i < RELAY_COUNT; i++) {
      publishValveState(i);
      ccWatchdog.feed();
    }
  }
  Serial.println("[ALARM] Wszystkie zawory ustawione na OFF.");
}

// =====================================================
// OTWIERANIE ZAWORU
// =====================================================
void openValve(uint8_t index) {
  if (index >= RELAY_COUNT) return;

  // Powtorne OPEN nie moze przedluzyc czasu otwarcia.
  if (relayState[index]) {
    Serial.printf("[INFO] Zawor %u jest juz otwarty; timer bez zmian.\n", (unsigned)(index + 1));
    publishValveState(index);
    return;
  }

  Serial.printf("[INFO] Otwieranie zaworu %u\n", (unsigned)(index + 1));
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    if (i != index && relayState[i]) closeValve(i);
  }

  // Krotki break-before-make. To jedyne celowe opoznienie sterowania zaworem.
  delay(VALVE_SWITCH_DELAY_MS);
  ccWatchdog.feed();

  // Ponowna kontrola blokady po czasie przelaczenia.
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    if (i != index && relayState[i]) {
      Serial.println("[SAFETY] Przerwano otwieranie: inny zawor nadal ma stan ON.");
      return;
    }
  }

  valveOpenTime[index] = millis();
  digitalWrite(relayPins[index], LOW);
  relayState[index] = true;
  publishValveState(index);
  Serial.printf("[INFO] Zawor %u OTWARTY.\n", (unsigned)(index + 1));
}

// =====================================================
// KOLEJKA POLECEN MQTT
// =====================================================
// Format polecenia zaworu: OPEN/CLOSE (wielkosc liter bez znaczenia), maks. 8 bajtow.
bool parseValveCommand(uint8_t, const uint8_t* payload, unsigned int length, bool& open) {
  if (length > 8) return false;
  bool commandOPEN = CcMqttSession::payloadEqualsIgnoreCase(payload, length, "OPEN");
  bool commandCLOSE = CcMqttSession::payloadEqualsIgnoreCase(payload, length, "CLOSE");
  if (!commandOPEN && !commandCLOSE) return false;
  open = commandOPEN;
  return true;
}

// Wykonanie polecenia z kolejki (biblioteka wywoluje maks. raz na obieg loop(), tylko przy gotowej sesji).
void executeValveCommand(uint8_t index, bool open) {
  if (open) openValve(index);
  else closeValve(index);
}

// =====================================================
// HOME ASSISTANT DIAGNOSTICS (ControllerCore: CcDiagnostics)
// Dotychczasowe 6 encji ma niezmienione tematy, unique_id, nazwy, ikony i klasy jak w 2.2R.
// =====================================================
void setupDiagnostics() {
  CcDeviceInfo info;
  info.topicPrefix = "esp32_irrigation_controller_v2";   // .../diagnostics/<klucz>
  info.objectPrefix = "irrigation_controller_v2";        // homeassistant/sensor/irrigation_controller_v2_<klucz>/config
  info.uniquePrefix = "esp32_irrigation_v2";             // unique_id: esp32_irrigation_v2_<klucz>
  info.availabilityTopic = AVAILABILITY_TOPIC;
  info.deviceIdentifier = DEVICE_IDENTIFIER;
  info.deviceName = "Sterownik Nawadniania ESP32";
  info.manufacturer = "DIY Project";
  info.model = "ESP32-WROOM-32U Irrigation 10CH";
  info.swVersion = FW_VERSION;
  diag.begin(info);
  ha.begin(info);

  // Z biblioteki: uptime, free_heap, min_free_heap, max_alloc_heap, wifi_reconnects, wifi_rssi,
  // wifi_disconnect_reason, reset_reason, boot_count, loop_max_ms, problem_reason, problem.
  // (Brak "Pompy po ostatnim resecie" - w tym sterowniku nie ma pomp; zawory zawsze startuja zamkniete.)
  ccAddSystemEntries(diag);
  ccAddWifiEntries(diag, wifi);
  ccAddResetEntries(diag, nullptr);
  ccAddSelfDiagEntries(diag, selfDiag);

  ccAddMqttEntries(diag, mqtt);   // mqtt_reconnects, dropped_commands

  diag.setYield([]() { ccWatchdog.feed(); });                // karmienie watchdoga miedzy publikacjami
  diag.setAfterStates([]() { selfDiag.resetLoopWindow(); }); // okno "najdluzszej petli" od ostatniej publikacji
}

// =====================================================
// HOME ASSISTANT DISCOVERY
// =====================================================
bool publishDiscovery() {
  Serial.println("[HA] Publikowanie konfiguracji Discovery...");
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    ccWatchdog.feed();
    char commandTopic[112];
    char stateTopic[112];
    char uniqueId[64];
    char defaultEntityId[64];
    char objectId[64];
    char valveName[32];
    makeTopic(commandTopic, sizeof(commandTopic), i, "set");
    makeTopic(stateTopic, sizeof(stateTopic), i, "state");
    snprintf(uniqueId, sizeof(uniqueId), "esp32_irrigation_v2_valve_%02u", (unsigned)(i + 1));
    snprintf(defaultEntityId, sizeof(defaultEntityId), "valve.irrigation_valve_%02u", (unsigned)(i + 1));
    snprintf(objectId, sizeof(objectId), "irrigation_controller_v2_valve_%02u", (unsigned)(i + 1));
    snprintf(valveName, sizeof(valveName), "Zawor %u", (unsigned)(i + 1));

    CcHaEntity valve;
    valve.component = "valve";
    valve.objectId = objectId;
    valve.name = valveName;
    valve.uniqueId = uniqueId;
    valve.defaultEntityId = defaultEntityId;
    valve.commandTopic = commandTopic;
    valve.stateTopic = stateTopic;
    // MQTT Valve: polecenia OPEN/CLOSE, raportowane stany open/closed.
    valve.payloadOpen = "OPEN";
    valve.payloadClose = "CLOSE";
    valve.stateOpen = "open";
    valve.stateClosed = "closed";
    valve.optimistic = 0;
    valve.reportsPosition = 0;
    valve.deviceClass = "water";
    if (!ha.publish(valve, mqtt.publisher())) {
      Serial.printf("[HA] Blad publikacji Discovery zaworu %u\n", (unsigned)(i + 1));
      return false;
    }
  }
  if (!diag.publishDiscovery(mqtt.publisher())) { // encje diagnostyczne
    Serial.println("[HA] Blad publikacji Discovery diagnostyki.");
    return false;
  }
  Serial.println("[HA] Discovery zaworow i encji diagnostycznych opublikowane.");
  return true;
}

// =====================================================
// SESJA MQTT - hooki dla CcMqttSession
// =====================================================
// Najpierw publikujemy wszystkie stany zaworow. Dopiero pelna synchronizacja pozwala oglosic sterownik jako online.
bool syncValveStates() {
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    if (!publishValveState(i)) {
      Serial.printf("[MQTT] Synchronizacja przerwana na stanie zaworu %u.\n", (unsigned)(i + 1));
      return false;
    }
    ccWatchdog.feed();
  }
  return true;
}

// Po udanej synchronizacji: diagnostyka HA (best-effort).
void onSessionReady() {
  diag.publishStates(mqtt.publisher());
  lastDiagnosticTime = millis();
}

// =====================================================
// MONITOROWANIE CZASU PRACY ZAWOROW
// =====================================================
void checkValveTimers(unsigned long now) {
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    if (relayState[i] && (now - valveOpenTime[i] >= MAX_OPEN_TIME_MS)) {
      Serial.printf("[BEZPIECZENSTWO] Zawor %u przekroczyl 30 minut!\n", (unsigned)(i + 1));
      closeValve(i);
      Serial.printf("[BEZPIECZENSTWO] Zawor %u automatycznie zamkniety.\n", (unsigned)(i + 1));
    }
  }
}

// =====================================================
// MONITOROWANIE KOMUNIKACJI
// Odliczanie trwa, gdy choc jedno z polaczen jest niedostepne.
// =====================================================
void checkCommunication(unsigned long now) {
  bool wifiConnected = wifi.connected();
  bool mqttConnected = client.connected();
  // Sesja jest uznawana za gotowa dopiero po synchronizacji 10 stanow zaworow.
  bool communicationOK = wifiConnected && mqttConnected && mqtt.ready();

  if (!communicationOK) {
    if (!isDisconnected) {
      isDisconnected = true;
      disconnectStartTime = now;
      // Nie wykonuj po reconnect polecen zakolejkowanych przed utrata lacznosci.
      mqtt.clearQueue();
      Serial.println();
      Serial.println("[ALARM] Utrata Wi-Fi lub MQTT.");
      Serial.println("[INFO] Rozpoczeto odliczanie 5 minut.");
    }
    if (!emergencyShutdownTriggered && (now - disconnectStartTime >= MAX_DISCONNECT_TIME_MS)) {
      emergencyShutdown();
    }
  } else if (isDisconnected) {
    unsigned long disconnectedTime = now - disconnectStartTime;
    Serial.printf("[INFO] Komunikacja odzyskana. Czas: %lu sekund.\n", disconnectedTime / 1000UL);
    isDisconnected = false;
    // Nie odtwarzamy poprzedniego stanu zaworow.
    emergencyShutdownTriggered = false;
    Serial.println("[INFO] Sterownik wznowil normalna prace; zawory pozostaja OFF po shutdown.");
  }
}

// =====================================================
// DIAGNOSTYKA
// =====================================================
void diagnostics(unsigned long now) {
  if (now - lastDiagnosticTime < DIAGNOSTIC_INTERVAL_MS) return;
  lastDiagnosticTime = now;

  Serial.println();
  Serial.printf("----- DIAGNOSTYKA ESP32 %s -----\n", FW_VERSION);
  Serial.printf("Uptime: %llu s\n", (unsigned long long)(esp_timer_get_time() / 1000000ULL));
  Serial.printf("Wolny heap: %u B\n", (unsigned)ESP.getFreeHeap());
  Serial.printf("Minimalny wolny heap: %u B\n", (unsigned)ESP.getMinFreeHeap());
  Serial.printf("Najwiekszy wolny blok: %u B\n", (unsigned)ESP.getMaxAllocHeap());
  Serial.printf("Wi-Fi: %s | reconnecty: %lu\n", wifi.connected() ? "OK" : "BRAK", (unsigned long)wifi.reconnectCount());
  Serial.printf("MQTT: %s | reconnecty: %lu\n", client.connected() ? "OK" : "BRAK", (unsigned long)mqtt.reconnectCount());
  Serial.printf("Kolejka MQTT: %u/%u | odrzucone polecenia: %lu\n", mqtt.queueCount(), CcMqttSession::queueSize(), (unsigned long)mqtt.droppedCount());
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    Serial.printf("Zawor %u: %s\n", (unsigned)(i + 1), relayState[i] ? "ON" : "OFF");
  }
  Serial.printf("Powod resetu: %s | licznik startow: %lu\n", CcReset::reasonText(), (unsigned long)CcReset::bootCount());
  {
    char discReason[40];
    wifi.formatDisconnectReason(discReason, sizeof(discReason));
    Serial.printf("RSSI: %d dBm | ostatnie rozlaczenie Wi-Fi: %s\n", wifi.rssi(), discReason);
    char reason[48];
    selfDiag.reasonText(reason, sizeof(reason));
    Serial.printf("Self-diag: %s (%s) | najdluzsza petla: %lu ms\n",
                  selfDiag.active() ? "PROBLEM" : "OK", reason, (unsigned long)selfDiag.loopWindowMax());
  }
  Serial.println("---------------------------------");

  // Diagnostyka HA jest best-effort: jej brak nie blokuje zaworow.
  if (client.connected() && mqtt.ready()) {
    if (!diag.publishStates(mqtt.publisher())) {
      Serial.println("[MQTT] Niepelna publikacja diagnostyki; kolejna proba za 5 minut.");
    }
  }
}

// =====================================================
// SETUP
// =====================================================
void setup() {
  // Bezpieczny stan wyjsc: HIGH (zawory zamkniete). Ustawiany jako PIERWSZA rzecz,
  // przed Serial i opoznieniem, aby wyjscia nie "plywaly" podczas startu.
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    pinMode(relayPins[i], OUTPUT);
    digitalWrite(relayPins[i], HIGH);
    relayState[i] = false;
    valveOpenTime[i] = 0;
  }

  Serial.begin(115200);
  delay(2000); // Przerwa, żeby serial monitor zaczął pokazywać dane
  Serial.println();
  Serial.println("================================");
  Serial.printf(" ESP32 IRRIGATION CONTROLLER %s\n", FW_VERSION);
  Serial.println("================================");
  Serial.println("[START] Wszystkie wyjscia ustawione na OFF.");
  CcReset::incrementBootCount();
  Serial.printf("[START] Powod resetu: %s | licznik startow: %lu\n", CcReset::reasonText(), (unsigned long)CcReset::bootCount());

  ccWatchdog.begin(WDT_TIMEOUT_MS);

  CcWifiConfig wifiConfig;
  wifiConfig.ssid = WIFI_SSID;
  wifiConfig.password = WIFI_PASSWORD;
  wifiConfig.reconnectIntervalMs = 30000;  // proba co 30 s (jak w sterowniku basenu)
  wifiConfig.fullRestartEvery = 5;         // co 5. proba pelny restart radia
  wifiConfig.disableModemSleep = true;     // stabilniejszy MQTT
  wifi.begin(wifiConfig);

  CcOtaConfig otaConfig;
  otaConfig.hostname = OTA_HOSTNAME;
  otaConfig.password = OTA_PASSWORD;
  otaConfig.placeholderPassword = "ZMIEN_HASLO_OTA";
  ota.onStart([]() {
    // Aktualizacja konczy sie restartem (zawory i tak zamkna sie w setup()); zamykamy je od razu.
    mqtt.clearQueue();
    for (uint8_t i = 0; i < RELAY_COUNT; i++) closeValve(i);
  });
  ota.begin(otaConfig);

  CcSelfDiagConfig selfDiagConfig;
  selfDiagConfig.heapLowBytes = SELFDIAG_HEAP_LOW_B;
  selfDiagConfig.maxBlockLowBytes = SELFDIAG_MAX_BLOCK_LOW_B;
  selfDiagConfig.loopMaxMs = SELFDIAG_LOOP_MAX_MS;
  selfDiagConfig.leakStreakHours = SELFDIAG_LEAK_STREAK_H;
  selfDiagConfig.leakMinDropBytes = SELFDIAG_LEAK_MIN_DROP_B;
  selfDiag.begin(selfDiagConfig);

  setupDiagnostics();

  CcMqttConfig mqttConfig;
  mqttConfig.server = MQTT_SERVER;
  mqttConfig.port = MQTT_PORT;
  mqttConfig.clientId = MQTT_CLIENT_ID;
  mqttConfig.user = MQTT_USER;
  mqttConfig.password = MQTT_PASSWORD;
  mqttConfig.availabilityTopic = AVAILABILITY_TOPIC;
  mqtt.begin(mqttConfig);
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    char topic[112];
    makeTopic(topic, sizeof(topic), i, "set");
    mqtt.addCommandTopic(topic);
  }
  mqtt.onParse(parseValveCommand);
  mqtt.onExecute(executeValveCommand);
  mqtt.onSync(syncValveStates);
  mqtt.onDiscovery(publishDiscovery);
  mqtt.onSessionReady(onSessionReady);

  Serial.println("[START] Inicjalizacja zakonczona.");
  Serial.println("[START] Sterownik gotowy do pracy.");
}

// =====================================================
// LOOP
// =====================================================
void loop() {
  selfDiag.beginLoop();
  unsigned long now = millis();

  checkValveTimers(now);
  wifi.loop(now);
  ota.loop();

  // Polaczenie, synchronizacja, discovery i kolejka polecen (maks. 1 polecenie na obieg, FIFO) w CcMqttSession.
  mqtt.loop(now, wifi.connected());

  checkCommunication(millis());
  diagnostics(millis());
  selfDiag.endLoop(ota.spentMs());   // aktualizacja OTA nie jest "wolna petla"
  ccServiceProblemFlag(diag, selfDiag, mqtt.publisher(), mqtt.ready());
  ccWatchdog.feed();
  delay(10);
}
