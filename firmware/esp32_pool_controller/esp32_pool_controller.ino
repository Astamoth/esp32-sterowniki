#include <ControllerCore.h>   // biblioteka ControllerCore >= 1.5.0 (5.5R: encja select trybu pompy obiegowej)
#include <WiFi.h>
#include <PubSubClient.h>
#include <Adafruit_AHTX0.h>
#include <Adafruit_BMP280.h>
#include <esp_timer.h>
#include <Wire.h>
#include <math.h>
#include <ctype.h>
#include "PoolSolarLogic.h"   // automatyka pompy obiegowej (ticket #57), testy: tests/pool_solar_logic

// =====================================================
// ESP32 POOL CONTROLLER 5.5R
// Sesja MQTT (polaczenie, synchronizacja, kolejka polecen) i discovery encji projektu pochodza
// z biblioteki ControllerCore 1.1.0 (zainstaluj ControllerCore-1.1.0.zip), razem z watchdogiem,
// Wi-Fi, OTA, reset/RTC, diagnostyka i self-diagnostyka.
// 5.5R wymaga ControllerCore 1.5.0 (pole options w CcHaEntity).
// Platforma docelowa: ESP32-WROOM-32U, Arduino-ESP32 3.x
// Przekazniki pomp: aktywne HIGH (HIGH=ON, LOW=OFF).
//
// Zachowanie pomp po resecie:
//  - POWERON / reset przyciskiem EN: pompy OFF.
//  - WDT / PANIC / BROWNOUT / SOFTWARE (np. OTA): powrot do ostatniego stanu (pamiec RTC).
//  - 3 awaryjne restarty bez 10 min stabilnej pracy: pompy OFF.
// Tematy MQTT, unique_id i encje HA z 5.0R bez zmian, poza przelacznikiem "Pompa Obiegowa" (5.5R: usuniety). Nowe encje z prefiksem kolektor_.
// Zmiana wzgledem 5.0R: kolejka polecen ma 12 miejsc (bylo 8).
// 5.5R (ticket #13): DS18B20 przez CcDs18b20 z ControllerCore (biblioteki OneWire i DallasTemperature nie sa juz potrzebne);
// pojedynczy blad odczytu nie kasuje temperatury (do 2 kolejnych bledow zostaje ostatnia wartosc).
// 5.5R (ticket #57): automatyka pompy obiegowej w sterowniku: start od naslonecznienia (panel PV + INA219 na I2C),
// po przeplukaniu kontynuacja od dT za-przed kolektorem, blokada ponownego startu 10/20/40 min (tylko RAM).
// Tryb pracy auto / reczne ON / reczne OFF (select w HA, po resecie zawsze auto). Przelacznik "Pompa Obiegowa"
// i temat kolektor/cmd/obiegowa usuniete; stan przekaznika jako binary_sensor. Automatyka dziala bez Wi-Fi i MQTT.
// =====================================================

constexpr const char* FW_VERSION = "5.5R";

// WEAK_WIFI (ControllerCore 1.4): RSSI ponizej tej wartosci przez 5 min = "Problem sterownika" (0 = wylaczone).
constexpr int16_t SELFDIAG_WEAK_RSSI_DBM = -80;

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
const char* OTA_HOSTNAME = "kolektor-basen";   // nazwa w Arduino IDE (Narzedzia > Port > sieciowe)
const char* MQTT_CLIENT_ID = "ESP32_Kolektor"; // Zachowano ID v3.1
const char* AVAILABILITY_TOPIC = "kolektor/status";
const char* DEVICE_IDENTIFIER = "esp32_kolektor_01"; // Zachowano identyfikator v3.1

// ---------------- GPIO ----------------
constexpr uint8_t ONE_WIRE_BUS   = 4;
constexpr uint8_t RELAY_PIASKOWA = 25; // HIGH=ON
constexpr uint8_t RELAY_OBIEGOWA = 26; // HIGH=ON
constexpr uint8_t RAIN_DIGITAL   = 32; // Odczyt diagnostyczny; logika procentowa jak v3.1
constexpr uint8_t RAIN_ANALOG    = 34;
constexpr uint8_t LIGHT_ANALOG   = 35;
constexpr uint8_t I2C_SDA_PIN    = 21;
constexpr uint8_t I2C_SCL_PIN    = 22;

// ---------------- AUTOMATYKA POMPY OBIEGOWEJ (ticket #57) ----------------
// Wartosci startowe; do korekty po pomiarach (zapisac w tickecie #57).
constexpr uint8_t INA219_ADDR = 0x40;                       // panel PV w zwarciu na boczniku 0,1 Ohm modulu INA219
constexpr float PV_WM2_PER_MA = 1000.0f / 115.0f;           // kalibracja: W/m2 na 1 mA (prad zwarcia ok. 115 mA przy 1000 W/m2)
constexpr int32_t SUN_START_WM2 = 300;                      // prog startu
constexpr int32_t SUN_HYST_WM2 = 100;                       // flaga "slonce" gasnie ponizej 300 - 100 = 200 W/m2
constexpr uint32_t SUN_CONFIRM_MS = 2UL * 60UL * 1000UL;    // prog musi byc spelniony nieprzerwanie tyle czasu
constexpr uint32_t FLUSH_MS = 3UL * 60UL * 1000UL;          // przeplukanie po starcie (dT ignorowane)
constexpr int32_t DT_MIN_TENTHS = 5;                        // minimalny zysk za-przed: 0,5 K
constexpr uint32_t DT_STOP_CONFIRM_MS = 3UL * 60UL * 1000UL; // zysk ponizej minimum tyle czasu = stop
constexpr uint32_t GOOD_RUN_MS = 20UL * 60UL * 1000UL;      // praca z zyskiem tyle czasu zeruje licznik blokad
constexpr uint32_t LOCKOUT1_MS = 10UL * 60UL * 1000UL;      // blokady po kolejnych nieudanych startach
constexpr uint32_t LOCKOUT2_MS = 20UL * 60UL * 1000UL;
constexpr uint32_t LOCKOUT3_MS = 40UL * 60UL * 1000UL;

// ---------------- POMPY ----------------
bool pumpSandState = false;
bool pumpCirculationState = false;
const char* pumpRestoreInfo = "POWER_OFF"; // co zrobiono z pompami po starcie (encja pump_restore)
constexpr unsigned long PUMP_RESTORE_STAGGER_MS = 2500UL; // odstep miedzy rozruchem pomp
constexpr uint8_t MAX_UNEXPECTED_RESETS = 3;              // 3. awaryjny restart -> pompy OFF
constexpr uint32_t STABLE_RUN_MS = 10UL * 60UL * 1000UL;  // 10 min stabilnej pracy zeruje licznik awarii

// ---------------- CZUJNIKI ----------------
CcOneWireGpio oneWireBus;      // 5.5R (#13): wlasny 1-Wire i DS18B20 z ControllerCore zamiast OneWire + DallasTemperature
CcDs18b20 waterSensors;
int8_t dsBeforeIdx = -1;
int8_t dsAfterIdx = -1;
uint32_t dsLastReadCount = 0;
Adafruit_AHTX0 aht;
Adafruit_BMP280 bmp;
WiFiClient espClient;
PubSubClient client(espClient);
CcMqttSession mqtt(client);   // sesja MQTT + kolejka polecen (ControllerCore 1.1.0)
CcHaDiscovery ha;             // builder discovery encji projektu

const uint8_t czujnikPrzedKolektorem[8] = { 0x28, 0x4F, 0x47, 0xB2, 0x00, 0x00, 0x00, 0x61 };
const uint8_t czujnikZaKolektorem[8]   = { 0x28, 0xC8, 0x44, 0x77, 0xB0, 0x24, 0x06, 0x63 };

bool ahtAvailable = false;
bool bmpAvailable = false;
bool dsBeforeAvailable = false;
bool dsAfterAvailable = false;

float tempBefore = NAN;
float tempAfter = NAN;
float airTemperature = NAN;
float airHumidity = NAN;
float pressureHPa = NAN;
int rainPercent = -1;
int lightPercent = -1;
bool rainDetected = false;
bool rainStateInitialized = false;

constexpr uint8_t I2C_FAIL_LIMIT = 3;
uint8_t ahtFailCount = 0;
uint8_t bmpFailCount = 0;

// INA219 (panel PV)
bool pvAvailable = false;
bool pvValid = false;          // ostatni odczyt poprawny
float pvCurrentMa = NAN;
int32_t irradianceWm2 = 0;
uint8_t pvFailCount = 0;
uint32_t pvConfigRewrites = 0;   // ile razy przywrocono konfiguracje INA219 (log diagnostyczny)

// Automatyka pompy obiegowej
PoolSolarLogic solar;
SolarState lastPublishedSolarState = SolarState::Wait;
uint32_t lastPublishedLockoutMin = 0xFFFFFFFFUL;
SolarMode lastPublishedMode = SolarMode::Auto;
bool solarPublishPending = true;

// ---------------- BIBLIOTEKA ControllerCore ----------------
CcWifi wifi;
CcOta ota;
CcRtcState rtc;           // w polu value() przechowujemy maske pomp (bit0 = piaskowa, bit1 = obiegowa)
CcSelfDiag selfDiag;
CcDiagnostics diag;

// ---------------- INTERWALY ----------------
constexpr uint32_t WDT_TIMEOUT_MS = 15000UL;
constexpr unsigned long SENSOR_INTERVAL_MS = 15000UL;
constexpr uint32_t DS_CONVERSION_WAIT_MS = 800UL;     // konwersja 12-bit: maks. 750 ms
constexpr uint8_t DS_FAIL_LIMIT = 3;                  // tyle kolejnych bledow = czujnik niedostepny (wczesniej trzymana ostatnia wartosc)
constexpr unsigned long DIAGNOSTIC_INTERVAL_MS = 5UL * 60UL * 1000UL;
constexpr unsigned long SENSOR_INIT_RETRY_INTERVAL_MS = 60000UL;

unsigned long lastSensorCycle = 0;
unsigned long lastDiagnosticTime = 0;
unsigned long lastSensorInitRetry = 0;

// ---------------- SELF-DIAGNOSTYKA: PROGI (dobrane z wykresow HA, 22-26.11.2026) ----------------
// Dane z pracy 5.1R: wolny heap ok. 204 kB, minimum od startu 158 kB (kroki w dol tylko w pierwszych ok. 1,5 doby, potem
// stale), najwiekszy blok ok. 110 kB (stale), petla ok. 47 ms, wyskoki do ok. 90-142 ms.
// Prog petli: nie nizej niz ok. 4 s, bo nieudane polaczenie z brokerem MQTT blokuje petle do ok. 3 s (limit polaczenia
// TCP); WDT = 15 s, wiec 4 s jest nadal ponizej 1/3 WDT.

// ---------------- TEMATY V3.1 ----------------
const char* CMD_SAND_TOPIC = "kolektor/cmd/piaskowa";
const char* STATE_SAND_TOPIC = "kolektor/state/piaskowa";
const char* STATE_CIRC_TOPIC = "kolektor/state/obiegowa";

// ---------------- TEMATY 5.5R (ticket #57) ----------------
const char* CMD_MODE_TOPIC = "kolektor/cmd/tryb";
const char* STATE_MODE_TOPIC = "kolektor/automatyka/tryb";
const char* STATE_SOLAR_TOPIC = "kolektor/automatyka/stan";
const char* STATE_LOCKOUT_TOPIC = "kolektor/automatyka/blokada";
const char* STATE_IRRADIANCE_TOPIC = "kolektor/pv/naslonecznienie";
const char* STATE_PV_CURRENT_TOPIC = "kolektor/pv/prad";
const char* STATE_DT_TOPIC = "kolektor/dt";

// =====================================================
// PUBLIKACJA MQTT – retained state
// =====================================================
bool publishText(const char* topic, const char* payload, bool retained = true) {
  if (!client.connected()) return false;
  bool ok = client.publish(topic, payload, retained);
  if (!ok) Serial.printf("[MQTT] Blad publikacji: %s\n", topic);
  return ok;
}

bool publishPumpStates() {
  if (!client.connected()) return false;
  bool a = publishText(STATE_SAND_TOPIC, pumpSandState ? "ON" : "OFF");
  bool b = publishText(STATE_CIRC_TOPIC, pumpCirculationState ? "ON" : "OFF");
  return a && b;
}

// =====================================================
// POMPY + STAN W PAMIECI RTC (ControllerCore: CcRtcState)
// =====================================================
void savePumpsToRtc() {
  rtc.setValue((uint32_t)((pumpSandState ? 1 : 0) | (pumpCirculationState ? 2 : 0)));
}

void setPump(uint8_t pump, bool turnOn, bool publishState = true) {
  if (pump == 0) {
    digitalWrite(RELAY_PIASKOWA, turnOn ? HIGH : LOW);
    pumpSandState = turnOn;
    savePumpsToRtc();
    Serial.printf("[POMPA] Piaskowa: %s\n", turnOn ? "ON" : "OFF");
    if (publishState && client.connected()) publishText(STATE_SAND_TOPIC, turnOn ? "ON" : "OFF");
  } else if (pump == 1) {
    digitalWrite(RELAY_OBIEGOWA, turnOn ? HIGH : LOW);
    pumpCirculationState = turnOn;
    savePumpsToRtc();
    Serial.printf("[POMPA] Obiegowa: %s\n", turnOn ? "ON" : "OFF");
    if (publishState && client.connected()) publishText(STATE_CIRC_TOPIC, turnOn ? "ON" : "OFF");
  }
}

// Decyzja o pompach po starcie; rtc.begin() juz ja podjelo na podstawie powodu resetu.
void restorePumpsAfterReset() {
  switch (rtc.decision()) {
    case CcRestoreDecision::ColdStart:
      pumpRestoreInfo = "POWER_OFF";
      Serial.println("[START] Zasilanie/reset reczny: pompy zostaja OFF.");
      return;
    case CcRestoreDecision::InvalidRtc:
      pumpRestoreInfo = "RTC_INVALID_OFF";
      Serial.println("[START] Brak poprawnych danych RTC: pompy zostaja OFF.");
      return;
    case CcRestoreDecision::CrashLoop:
      pumpRestoreInfo = "CRASH_LOOP_OFF";
      Serial.printf("[START] %u awaryjne restarty z rzedu: pompy zostaja OFF.\n", (unsigned)rtc.unexpectedResets());
      return;
    case CcRestoreDecision::Restore:
      break;
  }

  uint32_t mask = rtc.value() & 0x03;
  if (mask == 0) {
    pumpRestoreInfo = "NONE_TO_RESTORE";
    return;
  }
  pumpRestoreInfo = "RESTORED";
  Serial.printf("[START] Przywracanie pomp po resecie (%s), maska=%u.\n", CcReset::reasonText(), (unsigned)mask);
  if (mask & 1) setPump(0, true, false);
  if ((mask & 1) && (mask & 2)) delay(PUMP_RESTORE_STAGGER_MS); // ogranicz prad rozruchowy
  if (mask & 2) setPump(1, true, false);
}

// =====================================================
// AUTOMATYKA POMPY OBIEGOWEJ (ticket #57) - logika w PoolSolarLogic.h, tu tylko wejscia/wyjscia
// =====================================================
SolarParams solarParams() {
  SolarParams p;
  p.sunStartWm2 = SUN_START_WM2;
  p.sunHystWm2 = SUN_HYST_WM2;
  p.sunConfirmMs = SUN_CONFIRM_MS;
  p.flushMs = FLUSH_MS;
  p.dtMinTenths = DT_MIN_TENTHS;
  p.dtStopConfirmMs = DT_STOP_CONFIRM_MS;
  p.goodRunMs = GOOD_RUN_MS;
  p.lockoutMs[0] = LOCKOUT1_MS;
  p.lockoutMs[1] = LOCKOUT2_MS;
  p.lockoutMs[2] = LOCKOUT3_MS;
  return p;
}

uint32_t lockoutMinutes() {
  uint32_t ms = solar.lockoutRemainingMs(millis());
  return (ms + 59999UL) / 60000UL;   // w gore: "1 min" do samego konca blokady
}

// Stan automatyki do HA (tryb, stan, pozostala blokada). Tylko przez CcMqttSession.
bool publishSolarStates() {
  if (!client.connected()) return false;
  char value[12];
  uint32_t lockMin = lockoutMinutes();
  snprintf(value, sizeof(value), "%lu", (unsigned long)lockMin);
  bool ok = mqtt.publish(STATE_MODE_TOPIC, solarModeText(solar.mode()));
  ok &= mqtt.publish(STATE_SOLAR_TOPIC, solarStateText(solar.state()));
  ok &= mqtt.publish(STATE_LOCKOUT_TOPIC, value);
  if (ok) {
    lastPublishedMode = solar.mode();
    lastPublishedSolarState = solar.state();
    lastPublishedLockoutMin = lockMin;
    solarPublishPending = false;
  }
  return ok;
}

// Przekaznik idzie za decyzja automatyki (takze w trybach recznych).
void applySolarDecision() {
  if (solar.pumpOn() != pumpCirculationState) {
    Serial.printf("[AUTO] Pompa obiegowa -> %s (%s)\n", solar.pumpOn() ? "ON" : "OFF", solarStateText(solar.state()));
    setPump(1, solar.pumpOn(), true);
  }
  if (solar.state() != lastPublishedSolarState || solar.mode() != lastPublishedMode ||
      lockoutMinutes() != lastPublishedLockoutMin) {
    solarPublishPending = true;
  }
}

// Wywolywane w kazdym obiegu loop(), rowniez bez Wi-Fi/MQTT.
void updateSolar(unsigned long now) {
  SolarInput in;
  in.havePv = pvAvailable && pvValid;
  in.wm2 = irradianceWm2;
  in.haveDt = dsBeforeAvailable && dsAfterAvailable && isfinite(tempBefore) && isfinite(tempAfter);
  in.dtTenths = in.haveDt ? (int32_t)lroundf((tempAfter - tempBefore) * 10.0f) : 0;
  solar.update((uint32_t)now, in);
  applySolarDecision();
  if (solarPublishPending && mqtt.ready()) publishSolarStates();
}

// =====================================================
// POLECENIA MQTT - format ON/OFF; kolejka i callback w CcMqttSession
// =====================================================
bool parsePumpCommand(uint8_t, const uint8_t* payload, unsigned int length, bool& on) {
  if (CcMqttSession::payloadEquals(payload, length, "ON")) { on = true; return true; }
  if (CcMqttSession::payloadEquals(payload, length, "OFF")) { on = false; return true; }
  return false;
}

// Wykonanie polecenia z kolejki (biblioteka wywoluje maks. raz na obieg loop(), tylko przy gotowej sesji).
// Jedyny temat ON/OFF to pompa piaskowa (indeks 0). Pompa obiegowa od 5.5R tylko przez tryb (select).
void executePumpCommand(uint8_t pump, bool on) {
  if (pump == 0) setPump(0, on, true);
}

// Polecenie trybu z encji HA: "auto" / "reczne ON" / "reczne OFF".
void executeModeCommand(uint8_t, const char* text) {
  SolarMode m;
  if (strcmp(text, solarModeText(SolarMode::Auto)) == 0) m = SolarMode::Auto;
  else if (strcmp(text, solarModeText(SolarMode::ManualOn)) == 0) m = SolarMode::ManualOn;
  else if (strcmp(text, solarModeText(SolarMode::ManualOff)) == 0) m = SolarMode::ManualOff;
  else {
    Serial.printf("[AUTO] Nieznany tryb: %s\n", text);
    solarPublishPending = true;   // HA dostanie z powrotem obecny tryb
    return;
  }
  solar.setMode(m, pumpCirculationState, millis());
  Serial.printf("[AUTO] Tryb: %s\n", solarModeText(m));
  applySolarDecision();
}

// =====================================================
// DIAGNOSTYKA HA – encje biblioteczne + encje projektu
// =====================================================
void setupDiagnostics() {
  CcDeviceInfo info;
  info.topicPrefix = "kolektor";            // kolektor/diagnostics/<klucz>
  info.objectPrefix = "kolektor";           // homeassistant/sensor/kolektor_<klucz>/config
  info.uniquePrefix = "esp32_kolektor";     // unique_id: esp32_kolektor_<klucz>
  info.availabilityTopic = AVAILABILITY_TOPIC;
  info.deviceIdentifier = DEVICE_IDENTIFIER;
  info.deviceName = "Sterownik Basenu i Kolektora";
  info.manufacturer = "DIY";
  info.model = "ESP32 Pool Controller";
  info.swVersion = FW_VERSION;
  diag.begin(info);
  ha.begin(info);

  // Z biblioteki: uptime, free_heap, min_free_heap, max_alloc_heap, wifi_reconnects, wifi_rssi,
  // wifi_disconnect_reason, reset_reason, boot_count, loop_max_ms, problem_reason, problem.
  ccAddSystemEntries(diag);
  ccAddWifiEntries(diag, wifi);
  ccAddResetEntries(diag, nullptr);
  ccAddSelfDiagEntries(diag, selfDiag);

  ccAddMqttEntries(diag, mqtt);   // mqtt_reconnects, dropped_commands

  // Encje specyficzne dla projektu.
  CcEntry e;
  e = CcEntry(); e.key = "pump_restore"; e.name = "Pompy po ostatnim resecie"; e.icon = "mdi:pump";
  e.diagnosticCategory = false;   // 5.5R: w sensorach, nie w diagnostyce
  e.value = [](char* o, size_t s) { snprintf(o, s, "%s", pumpRestoreInfo); };
  diag.add(e);

  diag.setYield([]() { ccWatchdog.feed(); });                              // karmienie watchdoga miedzy publikacjami
  diag.setAfterStates([]() { selfDiag.resetLoopWindow(); }); // okno "najdluzszej petli" od ostatniej publikacji
}

// =====================================================
// HOME ASSISTANT DISCOVERY – encje projektu (jak w 4.5R)
// =====================================================
bool publishDiscoveryEntity(const char* component, const char* uniqueId,
                            const char* name, const char* stateTopic,
                            const char* commandTopic = nullptr,
                            const char* deviceClass = nullptr,
                            const char* unit = nullptr,
                            const char* stateClass = nullptr) {
  CcHaEntity e;
  e.component = component;
  e.nodeId = "kolektor";            // homeassistant/<component>/kolektor/<uniqueId>/config
  e.objectId = uniqueId;
  e.uniqueId = uniqueId;
  e.name = name;
  e.stateTopic = stateTopic;
  if (commandTopic) {
    e.commandTopic = commandTopic;
    e.payloadOn = "ON";
    e.payloadOff = "OFF";
    e.optimistic = 0;
  }
  e.deviceClass = deviceClass;
  e.unit = unit;
  e.stateClass = stateClass;
  return ha.publish(e, mqtt.publisher());
}

// 5.5R (ticket #57): encje automatyki pompy obiegowej i panelu PV.
bool publishSolarDiscovery() {
  bool ok = true;
  CcHaEntity e;

  e = CcHaEntity(); e.component = "sensor"; e.nodeId = "kolektor"; e.objectId = "naslonecznienie"; e.uniqueId = "kolektor_naslonecznienie";
  e.name = "Naslonecznienie"; e.stateTopic = STATE_IRRADIANCE_TOPIC; e.deviceClass = "irradiance"; e.unit = "W/m²";
  e.stateClass = "measurement"; e.precision = 0;
  ok &= ha.publish(e, mqtt.publisher());

  e = CcHaEntity(); e.component = "sensor"; e.nodeId = "kolektor"; e.objectId = "pv_prad"; e.uniqueId = "kolektor_pv_prad";
  e.name = "Prad panelu PV"; e.stateTopic = STATE_PV_CURRENT_TOPIC; e.deviceClass = "current"; e.unit = "mA";
  e.stateClass = "measurement"; e.precision = 1;
  ok &= ha.publish(e, mqtt.publisher());

  e = CcHaEntity(); e.component = "sensor"; e.nodeId = "kolektor"; e.objectId = "zysk_dt"; e.uniqueId = "kolektor_zysk_dt";
  e.name = "Zysk kolektora dT"; e.stateTopic = STATE_DT_TOPIC; e.unit = "K";
  e.stateClass = "measurement"; e.precision = 1; e.icon = "mdi:thermometer-lines";
  ok &= ha.publish(e, mqtt.publisher());

  e = CcHaEntity(); e.component = "sensor"; e.nodeId = "kolektor"; e.objectId = "automatyka_stan"; e.uniqueId = "kolektor_automatyka_stan";
  e.name = "Stan automatyki pompy obiegowej"; e.stateTopic = STATE_SOLAR_TOPIC; e.icon = "mdi:state-machine";
  ok &= ha.publish(e, mqtt.publisher());

  e = CcHaEntity(); e.component = "sensor"; e.nodeId = "kolektor"; e.objectId = "automatyka_blokada"; e.uniqueId = "kolektor_automatyka_blokada";
  e.name = "Blokada startu pompy obiegowej"; e.stateTopic = STATE_LOCKOUT_TOPIC; e.unit = "min"; e.icon = "mdi:timer-lock-outline";
  ok &= ha.publish(e, mqtt.publisher());

  // Stan przekaznika pompy obiegowej (tylko odczyt; ten sam temat co dawny przelacznik).
  e = CcHaEntity(); e.component = "binary_sensor"; e.nodeId = "kolektor"; e.objectId = "pompa_obiegowa_stan"; e.uniqueId = "kolektor_pompa_obiegowa_stan";
  e.name = "Pompa Obiegowa"; e.stateTopic = STATE_CIRC_TOPIC; e.payloadOn = "ON"; e.payloadOff = "OFF";
  e.deviceClass = "running"; e.icon = "mdi:pump";
  ok &= ha.publish(e, mqtt.publisher());

  // Tryb pracy (select, ControllerCore 1.5.0): opcje = teksty solarModeText(), polecenie tekstowe na CMD_MODE_TOPIC.
  static const char* const MODE_OPTIONS[] = {
    solarModeText(SolarMode::Auto), solarModeText(SolarMode::ManualOn), solarModeText(SolarMode::ManualOff) };
  e = CcHaEntity(); e.component = "select"; e.nodeId = "kolektor"; e.objectId = "tryb_obiegowej"; e.uniqueId = "kolektor_tryb_obiegowej";
  e.name = "Tryb pompy obiegowej"; e.stateTopic = STATE_MODE_TOPIC; e.commandTopic = CMD_MODE_TOPIC; e.icon = "mdi:pump";
  e.options = MODE_OPTIONS; e.optionCount = 3;
  ok &= ha.publish(e, mqtt.publisher());
  return ok;
}

bool publishDiscovery() {
  bool ok = true;
  ok &= publishDiscoveryEntity("sensor", "temp_przed", "Temperatura przed kolektorem", "kolektor/temp_przed", nullptr, "temperature", "°C", "measurement");
  ok &= publishDiscoveryEntity("sensor", "temp_za", "Temperatura za kolektorem", "kolektor/temp_za", nullptr, "temperature", "°C", "measurement");
  ok &= publishDiscoveryEntity("switch", "pompa_piaskowa", "Pompa Piaskowa", STATE_SAND_TOPIC, CMD_SAND_TOPIC);
  // 5.5R: przelacznik "Pompa Obiegowa" usuniety (sterowanie przez tryb); pusty retained config usuwa encje z HA.
  ok &= mqtt.publish("homeassistant/switch/kolektor/pompa_obiegowa/config", "", true);
  ok &= publishDiscoveryEntity("binary_sensor", "deszcz_bin", "Wykrywanie deszczu", "kolektor/deszcz/stan", nullptr, "moisture");
  ok &= publishDiscoveryEntity("sensor", "deszcz_analog", "Intensywnosc deszczu", "kolektor/deszcz/analog", nullptr, nullptr, "%");
  ok &= publishDiscoveryEntity("sensor", "swiatlo_analog", "Natezenie swiatla", "kolektor/swiatlo/stan", nullptr, nullptr, "%");
  ok &= publishDiscoveryEntity("sensor", "aht_temp", "Temperatura powietrza", "kolektor/aht/temp", nullptr, "temperature", "°C", "measurement");
  ok &= publishDiscoveryEntity("sensor", "aht_humidity", "Wilgotnosc powietrza", "kolektor/aht/humidity", nullptr, "humidity", "%", "measurement");
  ok &= publishDiscoveryEntity("sensor", "bmp_pressure", "Cisnienie atmosferyczne", "kolektor/bmp/pressure", nullptr, "pressure", "hPa", "measurement");
  ok &= publishSolarDiscovery();
  if (!diag.publishDiscovery(mqtt.publisher())) ok = false; // encje diagnostyczne z biblioteki
  return ok;
}

// =====================================================
// CZUJNIKI – pomiary niezalezne od MQTT
// =====================================================
// Odzyskanie magistrali I2C (np. czujnik trzyma SDA w stanie niskim)
void recoverI2CBus() {
  Serial.println("[I2C] Odzyskiwanie magistrali.");
  Wire.end();
  pinMode(I2C_SDA_PIN, INPUT_PULLUP);
  pinMode(I2C_SCL_PIN, OUTPUT_OPEN_DRAIN);
  digitalWrite(I2C_SCL_PIN, HIGH);
  for (uint8_t i = 0; i < 9 && digitalRead(I2C_SDA_PIN) == LOW; i++) {
    digitalWrite(I2C_SCL_PIN, LOW);  delayMicroseconds(10);
    digitalWrite(I2C_SCL_PIN, HIGH); delayMicroseconds(10);
  }
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setTimeOut(50);
}

// INA219: odczyt rejestrow przez Wire (bez dodatkowej biblioteki).
// Konfiguracja: zakres 16 V, PGA /1 (+-40 mV), bocznik usredniany 128 probek (68 ms), tryb: tylko bocznik, ciagly.
// Rejestr napiecia bocznika ma zawsze LSB 10 uV; przy 0,1 Ohm daje to 0,1 mA.
constexpr uint16_t INA219_CONFIG = 0x01FD;
constexpr uint8_t INA219_REG_CONFIG = 0x00;
constexpr uint8_t INA219_REG_SHUNT = 0x01;

bool ina219Write(uint8_t reg, uint16_t value) {
  Wire.beginTransmission(INA219_ADDR);
  Wire.write(reg);
  Wire.write((uint8_t)(value >> 8));
  Wire.write((uint8_t)(value & 0xFF));
  return Wire.endTransmission() == 0;
}

bool ina219Read(uint8_t reg, uint16_t& value) {
  Wire.beginTransmission(INA219_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission() != 0) return false;
  if (Wire.requestFrom((int)INA219_ADDR, 2) != 2) return false;
  uint8_t hi = Wire.read();
  uint8_t lo = Wire.read();
  value = ((uint16_t)hi << 8) | lo;
  return true;
}

// Zapis konfiguracji i odczyt kontrolny (wykrycie modulu).
bool ina219Begin() {
  uint16_t readBack = 0;
  return ina219Write(INA219_REG_CONFIG, INA219_CONFIG) && ina219Read(INA219_REG_CONFIG, readBack) && readBack == INA219_CONFIG;
}

void readPv() {
  if (!pvAvailable) {
    pvValid = false;
    pvCurrentMa = NAN;
    return;
  }
  // Po chwilowym zaniku zasilania modulu INA219 wraca do konfiguracji domyslnej (bez usredniania 128 probek):
  // kontrola rejestru konfiguracji przy kazdym odczycie i ponowny zapis, gdy sie nie zgadza.
  uint16_t config = 0;
  if (ina219Read(INA219_REG_CONFIG, config) && config != INA219_CONFIG) {
    Serial.printf("[INA219] Konfiguracja 0x%04X zamiast 0x%04X: ponowny zapis.\n", (unsigned)config, (unsigned)INA219_CONFIG);
    ina219Write(INA219_REG_CONFIG, INA219_CONFIG);
    pvConfigRewrites++;
  }
  uint16_t raw = 0;
  if (ina219Read(INA219_REG_SHUNT, raw)) {
    pvCurrentMa = (int16_t)raw * 0.1f;   // ze znakiem: ujemny prad = odwrotnie podlaczony panel
    float wm2 = pvCurrentMa * PV_WM2_PER_MA;
    irradianceWm2 = wm2 > 0.0f ? (int32_t)lroundf(wm2) : 0;
    pvValid = true;
    pvFailCount = 0;
  } else {
    pvValid = false;
    pvCurrentMa = NAN;
    Serial.println("[CZUJNIK] Niepoprawny odczyt INA219.");
    if (++pvFailCount >= I2C_FAIL_LIMIT) {
      pvFailCount = 0;
      pvAvailable = false;   // ponowna inicjalizacja przez retryUnavailableI2CSensors()
      recoverI2CBus();
    }
  }
}

int readPercent(uint8_t pin) {
  uint32_t sum = 0;
  constexpr uint8_t SAMPLES = 8;
  for (uint8_t i = 0; i < SAMPLES; i++) {
    sum += analogRead(pin);
  }
  int raw = (int)(sum / SAMPLES);
  int percent = map(raw, 4095, 0, 0, 100);
  return constrain(percent, 0, 100);
}

void startSensorCycle(unsigned long now) {
  lastSensorCycle = now;

  rainPercent = readPercent(RAIN_ANALOG);
  lightPercent = readPercent(LIGHT_ANALOG);
  readPv();
  int rainDigitalRaw = digitalRead(RAIN_DIGITAL);
  (void)rainDigitalRaw; // Zachowany odczyt pinu; prog deszczu bazuje na analogowym % jak w v3.1.

  // Histereza: wlacz przy >7%, wylacz przy <5%; ogranicza migotanie stanu.
  if (!rainStateInitialized) {
    rainDetected = rainPercent > 5;
    rainStateInitialized = true;
  } else if (!rainDetected && rainPercent > 7) {
    rainDetected = true;
  } else if (rainDetected && rainPercent < 5) {
    rainDetected = false;
  }

  if (ahtAvailable) {
    sensors_event_t humidityEvent = {}, tempEvent = {}; // zerowane: wykrycie niewypelnionego odczytu
    aht.getEvent(&humidityEvent, &tempEvent);
    bool unfilled = (tempEvent.temperature == 0.0f && humidityEvent.relative_humidity == 0.0f);
    if (!unfilled && isfinite(tempEvent.temperature) && tempEvent.temperature >= -40.0f && tempEvent.temperature <= 85.0f &&
        isfinite(humidityEvent.relative_humidity) && humidityEvent.relative_humidity >= 0.0f && humidityEvent.relative_humidity <= 100.0f) {
      airTemperature = tempEvent.temperature;
      airHumidity = humidityEvent.relative_humidity;
      ahtFailCount = 0;
    } else {
      airTemperature = NAN;
      airHumidity = NAN;
      Serial.println("[CZUJNIK] Niepoprawny odczyt AHT20.");
      if (++ahtFailCount >= I2C_FAIL_LIMIT) {
        ahtFailCount = 0;
        ahtAvailable = false; // ponowna inicjalizacja przez retryUnavailableI2CSensors()
        recoverI2CBus();
      }
    }
  } else {
    airTemperature = NAN;
    airHumidity = NAN;
  }

  if (bmpAvailable) {
    float pressure = bmp.readPressure() / 100.0f;
    if (isfinite(pressure) && pressure > 500.0f && pressure < 1200.0f) {
      pressureHPa = pressure;
      bmpFailCount = 0;
    } else {
      pressureHPa = NAN;
      Serial.println("[CZUJNIK] Niepoprawny odczyt BMP280.");
      if (++bmpFailCount >= I2C_FAIL_LIMIT) {
        bmpFailCount = 0;
        bmpAvailable = false;
        recoverI2CBus();
      }
    }
  } else {
    pressureHPa = NAN;
  }
}

bool publishFloat(const char* topic, float value, bool valid) {
  if (!valid || !isfinite(value)) return publishText(topic, "unknown");
  char payload[24];
  snprintf(payload, sizeof(payload), "%.2f", value);
  return publishText(topic, payload);
}

bool publishCurrentSensorStates() {
  if (!client.connected()) return false;
  bool ok = true;
  ok &= publishFloat("kolektor/temp_przed", tempBefore, dsBeforeAvailable);
  ok &= publishFloat("kolektor/temp_za", tempAfter, dsAfterAvailable);
  if (rainPercent >= 0) {
    char value[8]; snprintf(value, sizeof(value), "%d", rainPercent);
    ok &= publishText("kolektor/deszcz/analog", value);
    ok &= publishText("kolektor/deszcz/stan", rainDetected ? "ON" : "OFF");
  }
  if (lightPercent >= 0) {
    char value[8]; snprintf(value, sizeof(value), "%d", lightPercent);
    ok &= publishText("kolektor/swiatlo/stan", value);
  }
  ok &= publishFloat("kolektor/aht/temp", airTemperature, ahtAvailable && isfinite(airTemperature));
  ok &= publishFloat("kolektor/aht/humidity", airHumidity, ahtAvailable && isfinite(airHumidity));
  ok &= publishFloat("kolektor/bmp/pressure", pressureHPa, bmpAvailable && isfinite(pressureHPa));

  // 5.5R (ticket #57): panel PV i zysk kolektora
  char value[16];
  bool pvOk = pvAvailable && pvValid && isfinite(pvCurrentMa);
  if (pvOk) snprintf(value, sizeof(value), "%.1f", pvCurrentMa);
  ok &= mqtt.publish(STATE_PV_CURRENT_TOPIC, pvOk ? value : "unknown");
  if (pvOk) snprintf(value, sizeof(value), "%ld", (long)irradianceWm2);
  ok &= mqtt.publish(STATE_IRRADIANCE_TOPIC, pvOk ? value : "unknown");
  bool dtOk = dsBeforeAvailable && dsAfterAvailable && isfinite(tempBefore) && isfinite(tempAfter);
  if (dtOk) snprintf(value, sizeof(value), "%.2f", tempAfter - tempBefore);
  ok &= mqtt.publish(STATE_DT_TOPIC, dtOk ? value : "unknown");
  return ok;
}

// DS18B20 (CcDs18b20, ticket #13): konwersja co SENSOR_INTERVAL_MS, odczyt po DS_CONVERSION_WAIT_MS z kontrola CRC.
// Do DS_FAIL_LIMIT - 1 kolejnych bledow zostaje ostatnia wazna wartosc; potem czujnik niedostepny ("unknown").
void updateWaterSensor(int8_t idx, const char* label, float& temp, bool& available) {
  available = idx >= 0 && waterSensors.valid(idx);
  temp = available ? waterSensors.value(idx) : NAN;
  if (idx >= 0 && waterSensors.failStreak(idx) > 0) {
    Serial.printf("[CZUJNIK] DS18B20 %s: blad odczytu (%u z rzedu)%s.\n", label, (unsigned)waterSensors.failStreak(idx),
                  available ? ", zostaje ostatnia wartosc" : "");
  }
}

void finishWaterTemperatureConversion() {
  waterSensors.loop(millis());
  if (waterSensors.readCount() == dsLastReadCount) return;   // brak nowego cyklu odczytu
  dsLastReadCount = waterSensors.readCount();
  updateWaterSensor(dsBeforeIdx, "przed kolektorem", tempBefore, dsBeforeAvailable);
  updateWaterSensor(dsAfterIdx, "za kolektorem", tempAfter, dsAfterAvailable);
  if (mqtt.ready()) publishCurrentSensorStates();
}

void retryUnavailableI2CSensors(unsigned long now) {
  if (now - lastSensorInitRetry < SENSOR_INIT_RETRY_INTERVAL_MS) return;
  lastSensorInitRetry = now;
  if (!ahtAvailable) {
    ahtAvailable = aht.begin();
    if (ahtAvailable) Serial.println("[AHT20] Czujnik ponownie wykryty.");
  }
  if (!bmpAvailable) {
    bmpAvailable = bmp.begin(0x77);
    if (bmpAvailable) Serial.println("[BMP280] Czujnik ponownie wykryty.");
  }
  if (!pvAvailable) {
    pvAvailable = ina219Begin();
    if (pvAvailable) Serial.println("[INA219] Modul ponownie wykryty.");
  }
}

void processSensorMeasurements(unsigned long now) {
  retryUnavailableI2CSensors(now);
  if (now - lastSensorCycle >= SENSOR_INTERVAL_MS) startSensorCycle(now);
  finishWaterTemperatureConversion();
}

// =====================================================
// SESJA MQTT - hooki dla CcMqttSession
// =====================================================
// Najpierw stany pomp i czujnikow; dopiero pelna synchronizacja pozwala oglosic sterownik jako online.
bool syncPoolStates() {
  if (!publishPumpStates()) return false;
  if (!publishCurrentSensorStates()) return false;
  if (!publishSolarStates()) return false;
  return true;
}

// Po udanej synchronizacji: diagnostyka HA (best-effort).
void onSessionReady() {
  diag.publishStates(mqtt.publisher());
  lastDiagnosticTime = millis();
  Serial.println("[MQTT] Sesja zsynchronizowana; stany pomp zachowane.");
}

// =====================================================
// DIAGNOSTYKA (log szeregowy + cykliczna publikacja)
// =====================================================
void diagnostics(unsigned long now) {
  if (now - lastDiagnosticTime < DIAGNOSTIC_INTERVAL_MS) return;
  lastDiagnosticTime = now;
  Serial.printf("----- DIAGNOSTYKA POOL CONTROLLER %s -----\n", FW_VERSION);
  Serial.printf("Uptime: %llu s\n", (unsigned long long)(esp_timer_get_time() / 1000000ULL));
  Serial.printf("Wolny heap: %u B | minimum: %u B\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap());
  Serial.printf("Wi-Fi: %s | reconnecty: %lu\n", wifi.connected() ? "OK" : "BRAK", (unsigned long)wifi.reconnectCount());
  Serial.printf("MQTT: %s | sesja: %s | reconnecty: %lu\n", client.connected() ? "OK" : "BRAK", mqtt.ready() ? "GOTOWA" : "NIEGOTOWA", (unsigned long)mqtt.reconnectCount());
  Serial.printf("Pompa piaskowa: %s | obiegowa: %s\n", pumpSandState ? "ON" : "OFF", pumpCirculationState ? "ON" : "OFF");
  Serial.printf("Automatyka: tryb %s | stan %s | slonce %s | PV %s %.1f mA = %ld W/m2 | blokada %lu min (poziom %u) | INA219 konfig. przywrocona: %lu\n",
                solarModeText(solar.mode()), solarStateText(solar.state()), solar.sun() ? "TAK" : "NIE",
                (pvAvailable && pvValid) ? "OK" : "BRAK", pvCurrentMa, (long)irradianceWm2,
                (unsigned long)lockoutMinutes(), (unsigned)solar.lockoutLevel(), (unsigned long)pvConfigRewrites);
  Serial.printf("Kolejka: %u/%u | odrzucone: %lu\n", mqtt.queueCount(), CcMqttSession::queueSize(), (unsigned long)mqtt.droppedCount());
  Serial.printf("Powod resetu: %s | licznik startow: %lu\n", CcReset::reasonText(), (unsigned long)CcReset::bootCount());
  {
    char discReason[40];
    wifi.formatDisconnectReason(discReason, sizeof(discReason));
    Serial.printf("RSSI: %d dBm | ostatnie rozlaczenie Wi-Fi: %s\n", wifi.rssi(), discReason);
    char reason[48];
    selfDiag.reasonText(reason, sizeof(reason));
    Serial.printf("Self-diag: %s (%s) | najdluzsza petla: %lu ms | najwiekszy blok: %u B\n",
                  selfDiag.active() ? "PROBLEM" : "OK", reason,
                  (unsigned long)selfDiag.loopWindowMax(), (unsigned)ESP.getMaxAllocHeap());
  }
  Serial.println("--------------------------------------------");
  if (mqtt.ready() && !diag.publishStates(mqtt.publisher())) Serial.println("[MQTT] Niepelna publikacja diagnostyki.");
}

// =====================================================
// SETUP
// =====================================================
void setup() {
  // Stan bezpieczny PIERWSZY, przed Serial/delay. HIGH=ON, LOW=OFF.
  pinMode(RELAY_PIASKOWA, OUTPUT);
  pinMode(RELAY_OBIEGOWA, OUTPUT);
  digitalWrite(RELAY_PIASKOWA, LOW);
  digitalWrite(RELAY_OBIEGOWA, LOW);
  pumpSandState = false;
  pumpCirculationState = false;

  Serial.begin(115200);
  delay(300);
  Serial.println();
  Serial.println("========================================");
  Serial.printf(" ESP32 POOL CONTROLLER %s\n", FW_VERSION);
  Serial.println("========================================");
  Serial.println("[START] Stan poczatkowy: obie pompy OFF.");

  // Licznik startow w tej samej przestrzeni NVS co w 4.x ("pool"/"boots") - kontynuacja liczenia.
  CcReset::incrementBootCount("pool", "boots");
  Serial.printf("[START] Powod resetu: %s | licznik startow: %lu\n", CcReset::reasonText(), (unsigned long)CcReset::bootCount());
  rtc.begin(MAX_UNEXPECTED_RESETS, STABLE_RUN_MS);  // przed pierwszym setValue()
  restorePumpsAfterReset();
  // Automatyka po resecie: tryb auto; pompa przywrocona ON = przeplukanie i dT, OFF = czekanie na slonce.
  solar.begin(solarParams(), pumpCirculationState, millis());
  Serial.printf("[AUTO] Start automatyki: %s\n", solarStateText(solar.state()));

  ccWatchdog.begin(WDT_TIMEOUT_MS);

  analogReadResolution(12);
  pinMode(RAIN_DIGITAL, INPUT);
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setTimeOut(50);

  oneWireBus.begin(ONE_WIRE_BUS);
  CcDs18b20Config dsConfig;
  dsConfig.intervalMs = SENSOR_INTERVAL_MS;
  dsConfig.convertMs = DS_CONVERSION_WAIT_MS;
  dsConfig.failLimit = DS_FAIL_LIMIT;
  waterSensors.begin(oneWireBus, dsConfig);
  dsBeforeIdx = (int8_t)waterSensors.addSensor(czujnikPrzedKolektorem);
  dsAfterIdx = (int8_t)waterSensors.addSensor(czujnikZaKolektorem);
  {
    // Jednorazowe skanowanie (ok. 100 ms): log adresow ROM na magistrali, diagnostyka montazu.
    int found = waterSensors.scan();
    bool before = false, after = false;
    for (int i = 0; i < found; i++) {
      const uint8_t* rom = waterSensors.foundRom(i);
      char text[28];
      CcDs18b20::formatRom(rom, text, sizeof(text));
      bool isBefore = memcmp(rom, czujnikPrzedKolektorem, 8) == 0;
      bool isAfter = memcmp(rom, czujnikZaKolektorem, 8) == 0;
      before |= isBefore; after |= isAfter;
      Serial.printf("[DS18B20] Znaleziony %s%s\n", text, isBefore ? " (przed kolektorem)" : isAfter ? " (za kolektorem)" : " (nieprzypisany)");
    }
    Serial.printf("[DS18B20] Przed: %s | za: %s\n", before ? "OK" : "BRAK", after ? "OK" : "BRAK");
  }

  ahtAvailable = aht.begin();
  if (!ahtAvailable) Serial.println("[AHT20] Brak czujnika.");
  bmpAvailable = bmp.begin(0x77);
  if (!bmpAvailable) Serial.println("[BMP280] Brak czujnika pod adresem 0x77.");
  pvAvailable = ina219Begin();
  Serial.printf("[INA219] Panel PV: %s\n", pvAvailable ? "OK" : "BRAK (automatyka nie wystartuje od slonca)");

  // Moduly ControllerCore
  CcWifiConfig wifiConfig;
  wifiConfig.ssid = WIFI_SSID;
  wifiConfig.password = WIFI_PASSWORD;
  wifiConfig.reconnectIntervalMs = 30000;  // proba co 30 s
  wifiConfig.fullRestartEvery = 5;         // co 5. proba pelny restart radia
  wifi.begin(wifiConfig);

  CcOtaConfig otaConfig;
  otaConfig.hostname = OTA_HOSTNAME;
  otaConfig.password = OTA_PASSWORD;
  otaConfig.placeholderPassword = "ZMIEN_HASLO_OTA";
  ota.begin(otaConfig);

  CcSelfDiagConfig selfDiagConfig;
  selfDiagConfig.weakRssiDbm = SELFDIAG_WEAK_RSSI_DBM;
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
  mqtt.addCommandTopic(CMD_SAND_TOPIC);   // indeks 0 = pompa piaskowa
  mqtt.addCommandTopic(CMD_MODE_TOPIC, CcCmdKind::Text);   // indeks 1 = tryb pompy obiegowej (5.5R: bez tematu ON/OFF obiegowej)
  mqtt.onParse(parsePumpCommand);
  mqtt.onExecute(executePumpCommand);
  mqtt.onExecuteText(executeModeCommand);
  mqtt.onSync(syncPoolStates);
  mqtt.onDiscovery(publishDiscovery);
  mqtt.onSessionReady(onSessionReady);

  lastSensorCycle = millis() - SENSOR_INTERVAL_MS; // pierwszy pomiar bez czekania 15 s
  lastDiagnosticTime = millis();
  Serial.println("[START] Inicjalizacja zakonczona.");
}

// =====================================================
// LOOP – zadania cykliczne, bez zaleznosci pomiarow od MQTT
// =====================================================
void loop() {
  selfDiag.beginLoop();
  unsigned long now = millis();

  wifi.loop(now);
  ota.loop();

  // Polaczenie, synchronizacja, discovery i kolejka polecen (maks. 1 polecenie na obieg, FIFO) w CcMqttSession.
  mqtt.loop(now, wifi.connected());

  processSensorMeasurements(millis()); // zawsze, rowniez bez Wi-Fi/MQTT
  updateSolar(millis());               // automatyka pompy obiegowej, tez bez Wi-Fi/MQTT
  diagnostics(millis());
  rtc.loop();                          // po 10 min stabilnej pracy zeruje licznik awarii
  selfDiag.reportRssi(millis(), wifi.rssi(), wifi.connected());
  selfDiag.endLoop(ota.spentMs());     // aktualizacja OTA nie jest "wolna petla"
  ccServiceProblemFlag(diag, selfDiag, mqtt.publisher(), mqtt.ready());
  ccWatchdog.feed();
  delay(5);
}
