#include <ControllerCore.h>   // biblioteka ControllerCore 1.1.0 (watchdog, Wi-Fi, OTA, RTC, sesja MQTT, diagnostyka)
#include <WiFi.h>
#include <PubSubClient.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <Adafruit_AHTX0.h>
#include <Adafruit_BMP280.h>
#include <esp_timer.h>
#include <Wire.h>
#include <math.h>
#include <ctype.h>

// =====================================================
// ESP32 POOL CONTROLLER 5.3R
// Sesja MQTT (polaczenie, synchronizacja, kolejka polecen) i discovery encji projektu pochodza
// z biblioteki ControllerCore 1.1.0 (zainstaluj ControllerCore-1.1.0.zip), razem z watchdogiem,
// Wi-Fi, OTA, reset/RTC, diagnostyka i self-diagnostyka.
// Platforma docelowa: ESP32-WROOM-32U, Arduino-ESP32 3.x
// Przekazniki pomp: aktywne HIGH (HIGH=ON, LOW=OFF).
//
// Zachowanie pomp po resecie:
//  - POWERON / reset przyciskiem EN: pompy OFF.
//  - WDT / PANIC / BROWNOUT / SOFTWARE (np. OTA): powrot do ostatniego stanu (pamiec RTC).
//  - 3 awaryjne restarty bez 10 min stabilnej pracy: pompy OFF.
// Tematy MQTT, unique_id i encje HA bez zmian wzgledem 5.0R.
// Zmiana wzgledem 5.0R: kolejka polecen ma 12 miejsc (bylo 8).
// =====================================================

constexpr const char* FW_VERSION = "5.3R";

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

// ---------------- POMPY ----------------
bool pumpSandState = false;
bool pumpCirculationState = false;
const char* pumpRestoreInfo = "POWER_OFF"; // co zrobiono z pompami po starcie (encja pump_restore)
constexpr unsigned long PUMP_RESTORE_STAGGER_MS = 2500UL; // odstep miedzy rozruchem pomp
constexpr uint8_t MAX_UNEXPECTED_RESETS = 3;              // 3. awaryjny restart -> pompy OFF
constexpr uint32_t STABLE_RUN_MS = 10UL * 60UL * 1000UL;  // 10 min stabilnej pracy zeruje licznik awarii

// ---------------- CZUJNIKI ----------------
OneWire oneWire(ONE_WIRE_BUS);
DallasTemperature waterSensors(&oneWire);
Adafruit_AHTX0 aht;
Adafruit_BMP280 bmp;
WiFiClient espClient;
PubSubClient client(espClient);
CcMqttSession mqtt(client);   // sesja MQTT + kolejka polecen (ControllerCore 1.1.0)
CcHaDiscovery ha;             // builder discovery encji projektu

DeviceAddress czujnikPrzedKolektorem = { 0x28, 0x4F, 0x47, 0xB2, 0x00, 0x00, 0x00, 0x61 };
DeviceAddress czujnikZaKolektorem   = { 0x28, 0xC8, 0x44, 0x77, 0xB0, 0x24, 0x06, 0x63 };

bool ahtAvailable = false;
bool bmpAvailable = false;
bool dsBeforeAvailable = false;
bool dsAfterAvailable = false;
bool dsConversionPending = false;
unsigned long dsConversionStarted = 0;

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

// ---------------- BIBLIOTEKA ControllerCore ----------------
CcWifi wifi;
CcOta ota;
CcRtcState rtc;           // w polu value() przechowujemy maske pomp (bit0 = piaskowa, bit1 = obiegowa)
CcSelfDiag selfDiag;
CcDiagnostics diag;

// ---------------- INTERWALY ----------------
constexpr uint32_t WDT_TIMEOUT_MS = 15000UL;
constexpr unsigned long SENSOR_INTERVAL_MS = 15000UL;
constexpr unsigned long DS_CONVERSION_WAIT_MS = 800UL;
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
constexpr uint32_t SELFDIAG_HEAP_LOW_B      = 100000; // wolny heap ponizej = LOW_HEAP
constexpr uint32_t SELFDIAG_MAX_BLOCK_LOW_B = 70000;  // najwiekszy ciagly blok ponizej = FRAGMENTED
constexpr uint32_t SELFDIAG_LOOP_MAX_MS     = 4000;   // jedna iteracja loop() dluzej = SLOW_LOOP (WDT = 15 s)
constexpr uint8_t  SELFDIAG_LEAK_STREAK_H   = 6;      // tyle godzin z rzedu nowych minimow heap = HEAP_LEAK
constexpr uint32_t SELFDIAG_LEAK_MIN_DROP_B = 2000;   // i spadek minimum o co najmniej tyle bajtow

// ---------------- TEMATY V3.1 ----------------
const char* CMD_SAND_TOPIC = "kolektor/cmd/piaskowa";
const char* CMD_CIRC_TOPIC = "kolektor/cmd/obiegowa";
const char* STATE_SAND_TOPIC = "kolektor/state/piaskowa";
const char* STATE_CIRC_TOPIC = "kolektor/state/obiegowa";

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
// POLECENIA MQTT - format ON/OFF; kolejka i callback w CcMqttSession
// =====================================================
bool parsePumpCommand(uint8_t, const uint8_t* payload, unsigned int length, bool& on) {
  if (CcMqttSession::payloadEquals(payload, length, "ON")) { on = true; return true; }
  if (CcMqttSession::payloadEquals(payload, length, "OFF")) { on = false; return true; }
  return false;
}

// Wykonanie polecenia z kolejki (biblioteka wywoluje maks. raz na obieg loop(), tylko przy gotowej sesji).
void executePumpCommand(uint8_t pump, bool on) {
  setPump(pump, on, true);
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

bool publishDiscovery() {
  bool ok = true;
  ok &= publishDiscoveryEntity("sensor", "temp_przed", "Temperatura przed kolektorem", "kolektor/temp_przed", nullptr, "temperature", "°C", "measurement");
  ok &= publishDiscoveryEntity("sensor", "temp_za", "Temperatura za kolektorem", "kolektor/temp_za", nullptr, "temperature", "°C", "measurement");
  ok &= publishDiscoveryEntity("switch", "pompa_piaskowa", "Pompa Piaskowa", STATE_SAND_TOPIC, CMD_SAND_TOPIC);
  ok &= publishDiscoveryEntity("switch", "pompa_obiegowa", "Pompa Obiegowa", STATE_CIRC_TOPIC, CMD_CIRC_TOPIC);
  ok &= publishDiscoveryEntity("binary_sensor", "deszcz_bin", "Wykrywanie deszczu", "kolektor/deszcz/stan", nullptr, "moisture");
  ok &= publishDiscoveryEntity("sensor", "deszcz_analog", "Intensywnosc deszczu", "kolektor/deszcz/analog", nullptr, nullptr, "%");
  ok &= publishDiscoveryEntity("sensor", "swiatlo_analog", "Natezenie swiatla", "kolektor/swiatlo/stan", nullptr, nullptr, "%");
  ok &= publishDiscoveryEntity("sensor", "aht_temp", "Temperatura powietrza", "kolektor/aht/temp", nullptr, "temperature", "°C", "measurement");
  ok &= publishDiscoveryEntity("sensor", "aht_humidity", "Wilgotnosc powietrza", "kolektor/aht/humidity", nullptr, "humidity", "%", "measurement");
  ok &= publishDiscoveryEntity("sensor", "bmp_pressure", "Cisnienie atmosferyczne", "kolektor/bmp/pressure", nullptr, "pressure", "hPa", "measurement");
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

bool validWaterTemperature(float value) {
  return isfinite(value) && value != DEVICE_DISCONNECTED_C && value != 85.0f && value >= -55.0f && value <= 125.0f;
}

void startSensorCycle(unsigned long now) {
  lastSensorCycle = now;
  waterSensors.requestTemperatures();
  dsConversionStarted = now;
  dsConversionPending = true;

  rainPercent = readPercent(RAIN_ANALOG);
  lightPercent = readPercent(LIGHT_ANALOG);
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
  return ok;
}

void finishWaterTemperatureConversion() {
  if (!dsConversionPending || millis() - dsConversionStarted < DS_CONVERSION_WAIT_MS) return;
  dsConversionPending = false;

  float before = waterSensors.getTempC(czujnikPrzedKolektorem);
  float after = waterSensors.getTempC(czujnikZaKolektorem);
  dsBeforeAvailable = validWaterTemperature(before);
  dsAfterAvailable = validWaterTemperature(after);
  if (dsBeforeAvailable) tempBefore = before;
  else {
    tempBefore = NAN;
    Serial.println("[CZUJNIK] Brak poprawnego odczytu DS18B20 przed kolektorem.");
  }
  if (dsAfterAvailable) tempAfter = after;
  else {
    tempAfter = NAN;
    Serial.println("[CZUJNIK] Brak poprawnego odczytu DS18B20 za kolektorem.");
  }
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

  ccWatchdog.begin(WDT_TIMEOUT_MS);

  analogReadResolution(12);
  pinMode(RAIN_DIGITAL, INPUT);
  Wire.begin(I2C_SDA_PIN, I2C_SCL_PIN);
  Wire.setTimeOut(50);

  waterSensors.begin();
  waterSensors.setResolution(czujnikPrzedKolektorem, 12);
  waterSensors.setResolution(czujnikZaKolektorem, 12);
  waterSensors.setWaitForConversion(false);
  dsBeforeAvailable = waterSensors.isConnected(czujnikPrzedKolektorem);
  dsAfterAvailable = waterSensors.isConnected(czujnikZaKolektorem);
  Serial.printf("[DS18B20] Przed: %s | za: %s\n", dsBeforeAvailable ? "OK" : "BRAK", dsAfterAvailable ? "OK" : "BRAK");

  ahtAvailable = aht.begin();
  if (!ahtAvailable) Serial.println("[AHT20] Brak czujnika.");
  bmpAvailable = bmp.begin(0x77);
  if (!bmpAvailable) Serial.println("[BMP280] Brak czujnika pod adresem 0x77.");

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
  mqtt.addCommandTopic(CMD_SAND_TOPIC);   // indeks 0 = pompa piaskowa
  mqtt.addCommandTopic(CMD_CIRC_TOPIC);   // indeks 1 = pompa obiegowa
  mqtt.onParse(parsePumpCommand);
  mqtt.onExecute(executePumpCommand);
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
  diagnostics(millis());
  rtc.loop();                          // po 10 min stabilnej pracy zeruje licznik awarii
  selfDiag.endLoop(ota.spentMs());     // aktualizacja OTA nie jest "wolna petla"
  ccServiceProblemFlag(diag, selfDiag, mqtt.publisher(), mqtt.ready());
  ccWatchdog.feed();
  delay(5);
}
