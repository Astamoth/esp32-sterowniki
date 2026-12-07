#include <ControllerCore.h>   // biblioteka ControllerCore >= 1.6.0 (3.6R: CcApp, wspolny schemat tematow)
#include <WiFi.h>
#include <PubSubClient.h>
#include <ctype.h>
#include <esp_timer.h>

// =====================================================
// ESP32 IRRIGATION CONTROLLER 3.6R
// Wymaga ControllerCore 1.6.0: fasada CcApp (licznik startow, watchdog, Wi-Fi, OTA, self-diagnostyka, diagnostyka HA,
// discovery, sesja MQTT, konsola) i wspolny schemat tematow (#27, #63).
// Sterowanie zaworami BEZ zmian wzgledem 2.2R: blokada, break-before-make, limit 30 min,
// awaryjne zamkniecie po 5 min bez lacznosci.
// 3.6R (#63): NOWY SCHEMAT tematow i encji (prefiks "nawadnianie" zamiast "esp32_irrigation_controller_v2"):
// stan zaworu nawadnianie/zawor_01 (open/closed), polecenie nawadnianie/zawor_01/set (OPEN/CLOSE), dostepnosc
// nawadnianie/status, unique_id esp32_nawadnianie_zawor_01. Nowe urzadzenie w HA ("Sterownik nawadniania"); stare usun
// recznie. Stan zaworow publikowany przez CcMqttSession (wczesniej wprost przez klienta MQTT).
// Konsola: Serial albo nawadnianie/konsola (encje, usun <typ> <klucz>, discovery).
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

constexpr const char* FW_VERSION = "3.6R";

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
// Prefiks tematow i identyfikatorow (#63): stan nawadnianie/<klucz>, dostepnosc nawadnianie/status,
// unique_id esp32_nawadnianie_<klucz>.
const char* DEVICE_PREFIX = "nawadnianie";
const char* DEVICE_NAME = "Sterownik nawadniania";
const char* DEVICE_MODEL = "ESP32-WROOM-32U · 10 sekcji";
const char* OTA_HOSTNAME = "nawadnianie-esp32";   // nazwa w Arduino IDE (Narzedzia > Port > sieciowe)
const char* MQTT_CLIENT_ID = "ESP32_IRRIGATION_CONTROLLER_V2";   // bez zmian (moze byc uzyty w ACL brokera)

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
// Diagnostyka do HA i log co 5 min: CcApp (CcAppConfig::diagnosticsIntervalMs).

// ---------------- OBIEKTY ----------------
CcApp app;                      // 3.6R (#27): Wi-Fi, OTA, self-diagnostyka, diagnostyka, discovery, sesja MQTT, konsola
CcMqttSession& mqtt = app.mqtt;
CcWifi& wifi = app.wifi;
CcSelfDiag& selfDiag = app.selfDiag;
CcDiagnostics& diag = app.diag;
int valveCmd[RELAY_COUNT];      // indeks tematu polecenia kazdego zaworu (z app.addCommand)

// ---------------- SELF-DIAGNOSTYKA: PROGI (dobrane z wykresow HA, 23-26.11.2026) ----------------
// Dane z pracy 3.2R: wolny heap ok. 210 kB, minimum od startu 194 kB, najwiekszy blok ok. 110 kB (bez wycieku, stale),
// petla ok. 55 ms, wyskoki do ok. 340-600 ms przy starcie i rozlaczeniu Wi-Fi.
// Prog petli: nie nizej niz ok. 4 s, bo nieudane polaczenie z brokerem MQTT blokuje petle do ok. 3 s (limit polaczenia
// TCP); WDT = 15 s, wiec 4 s jest nadal ponizej 1/3 WDT.
constexpr int16_t  SELFDIAG_WEAK_RSSI_DBM  = -80;      // WEAK_WIFI: RSSI ponizej tego przez 5 min = problem (0 = wylaczone)
// Pozostale progi self-diagnostyki: domyslne z biblioteki 1.4.0 (blok 70 kB, petla 4 s, wyciek 6 h / 2 kB).
constexpr uint32_t SELFDIAG_HEAP_LOW_B      = 120000; // wolny heap ponizej = LOW_HEAP

// =====================================================
// KLUCZE ENCJI (3.6R, #63): zawor_01 .. zawor_10
// =====================================================
void valveKey(char* buffer, size_t bufferSize, uint8_t index) {
  snprintf(buffer, bufferSize, "zawor_%02u", (unsigned)(index + 1));
}

// =====================================================
// PUBLIKACJA STANU (przez CcMqttSession: nawadnianie/zawor_NN, retained, log bledu w bibliotece)
// =====================================================
bool publishValveState(uint8_t index) {
  if (index >= RELAY_COUNT || !mqtt.connected()) return false;
  char key[16];
  valveKey(key, sizeof(key), index);
  return app.publishText(key, relayState[index] ? "open" : "closed");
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
  if (mqtt.connected()) {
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
void executeValveCommand(uint8_t topicIndex, bool open) {
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    if (valveCmd[i] != (int)topicIndex) continue;
    if (open) openValve(i);
    else closeValve(i);
    return;
  }
}

// =====================================================
// HOME ASSISTANT DISCOVERY (3.6R, #63: homeassistant/valve/nawadnianie/zawor_NN/config)
// Encje diagnostyczne biblioteki (uptime, heap, Wi-Fi, reset, self-diag, MQTT) publikuje CcApp po zaworach.
// =====================================================
bool publishDiscovery() {
  Serial.println("[HA] Publikowanie konfiguracji Discovery...");
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    ccWatchdog.feed();
    char key[16];
    char valveName[32];
    valveKey(key, sizeof(key), i);
    snprintf(valveName, sizeof(valveName), "Zawór %u", (unsigned)(i + 1));

    CcHaEntity valve = CcHaDiscovery::entity("valve", key, valveName, true);
    // MQTT Valve: polecenia OPEN/CLOSE, raportowane stany open/closed.
    valve.payloadOpen = "OPEN";
    valve.payloadClose = "CLOSE";
    valve.stateOpen = "open";
    valve.stateClosed = "closed";
    valve.optimistic = 0;
    valve.reportsPosition = 0;
    valve.deviceClass = "water";
    if (!app.publishEntity(valve)) {
      Serial.printf("[HA] Blad publikacji Discovery zaworu %u\n", (unsigned)(i + 1));
      return false;
    }
  }
  Serial.println("[HA] Discovery zaworow opublikowane.");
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
  bool mqttConnected = mqtt.connected();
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
// DIAGNOSTYKA - log szeregowy co 5 min (CcApp wywoluje przed publikacja diagnostyki do HA; jej brak nie blokuje zaworow)
// =====================================================
void logDiagnostics() {
  Serial.println();
  Serial.printf("----- DIAGNOSTYKA ESP32 %s -----\n", FW_VERSION);
  Serial.printf("Uptime: %llu s\n", (unsigned long long)(esp_timer_get_time() / 1000000ULL));
  Serial.printf("Wolny heap: %u B\n", (unsigned)ESP.getFreeHeap());
  Serial.printf("Minimalny wolny heap: %u B\n", (unsigned)ESP.getMinFreeHeap());
  Serial.printf("Najwiekszy wolny blok: %u B\n", (unsigned)ESP.getMaxAllocHeap());
  Serial.printf("Wi-Fi: %s | reconnecty: %lu\n", wifi.connected() ? "OK" : "BRAK", (unsigned long)wifi.reconnectCount());
  Serial.printf("MQTT: %s | reconnecty: %lu\n", mqtt.connected() ? "OK" : "BRAK", (unsigned long)mqtt.reconnectCount());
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
  // Konfiguracja ControllerCore (CcApp, #27). Licznik startow w domyslnej przestrzeni NVS ("cc"/"boots", jak od 3.x).
  CcAppConfig cfg;
  cfg.prefix = DEVICE_PREFIX;
  cfg.deviceName = DEVICE_NAME;
  cfg.model = DEVICE_MODEL;
  cfg.swVersion = FW_VERSION;
  cfg.watchdogMs = WDT_TIMEOUT_MS;
  cfg.wifi.ssid = WIFI_SSID;
  cfg.wifi.password = WIFI_PASSWORD;
  cfg.wifi.reconnectIntervalMs = 30000;  // proba co 30 s (jak w sterowniku basenu)
  cfg.wifi.fullRestartEvery = 5;         // co 5. proba pelny restart radia
  cfg.wifi.disableModemSleep = true;     // stabilniejszy MQTT
  cfg.ota.hostname = OTA_HOSTNAME;
  cfg.ota.password = OTA_PASSWORD;
  cfg.ota.placeholderPassword = "ZMIEN_HASLO_OTA";
  cfg.selfDiag.heapLowBytes = SELFDIAG_HEAP_LOW_B;
  cfg.selfDiag.weakRssiDbm = SELFDIAG_WEAK_RSSI_DBM;
  cfg.mqtt.server = MQTT_SERVER;
  cfg.mqtt.port = MQTT_PORT;
  cfg.mqtt.clientId = MQTT_CLIENT_ID;
  cfg.mqtt.user = MQTT_USER;
  cfg.mqtt.password = MQTT_PASSWORD;

  app.beginBoot(cfg);   // licznik startow (log z powodem resetu) i watchdog

  app.ota.onStart([]() {
    // Aktualizacja konczy sie restartem (zawory i tak zamkna sie w setup()); zamykamy je od razu.
    mqtt.clearQueue();
    for (uint8_t i = 0; i < RELAY_COUNT; i++) closeValve(i);
  });
  // Moduly ControllerCore: Wi-Fi, OTA, self-diagnostyka, diagnostyka, discovery, sesja MQTT, konsola.
  app.begin(cfg);
  for (uint8_t i = 0; i < RELAY_COUNT; i++) {
    char key[16];
    valveKey(key, sizeof(key), i);
    valveCmd[i] = app.addCommand(key);   // nawadnianie/zawor_NN/set (OPEN/CLOSE)
  }
  mqtt.onParse(parseValveCommand);
  mqtt.onExecute(executeValveCommand);
  mqtt.onSync(syncValveStates);
  app.onDiscovery(publishDiscovery);
  app.onDiagnosticsLog(logDiagnostics);

  Serial.println("[START] Inicjalizacja zakonczona.");
  Serial.println("[START] Sterownik gotowy do pracy.");
}

// =====================================================
// LOOP
// =====================================================
void loop() {
  // Self-diagnostyka, Wi-Fi, OTA, sesja MQTT (polaczenie, synchronizacja, discovery, kolejka polecen: maks. 1 na obieg)
  // i konsola.
  app.loopBegin();

  // Czas biezacy (millis), nie z poczatku obiegu: polecenie OPEN wykonane w loopBegin() ustawia czas otwarcia pozniej
  // niz poczatek obiegu i roznica "now - czas otwarcia" bylaby ujemna (przepelnienie = natychmiastowe zamkniecie).
  checkValveTimers(millis());
  checkCommunication(millis());

  // Diagnostyka co 5 min, RSSI, koniec pomiaru petli (bez OTA), "Problem sterownika", watchdog.
  app.loopEnd();
  delay(10);
}
