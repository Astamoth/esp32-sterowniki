// =====================================================
// TEST 4: ESP32-S3 + ControllerCore 1.4.0 (szkic testowy, NIE sterownik) - ticket #58
// =====================================================
// Cel: sprawdzic na plytce ESP32-S3, ze ControllerCore dziala bez zmian w bibliotece:
//   Serial USB, wlasny 1-Wire (CcOneWireGpio) + DS18B20, heap vs progi self-diagnostyki, Wi-Fi, OTA,
//   sesja MQTT i discovery HA, reset WDT / panic / restart programowy i odtworzenie stanu z RTC (CcRtcState).
// Wynik: co SUMMARY_INTERVAL_MS (i po poleceniu "status") podsumowanie na Serial:
//   [ OK ] = dziala, [BLAD] = problem, [CZEKA] = jeszcze nie ustalone, [ -- ] = nie testowano / brak sprzetu.
//
// Arduino IDE (Narzedzia):
//   Plytka: "ESP32S3 Dev Module" | USB Mode: "Hardware CDC and JTAG" | USB CDC On Boot: "Enabled"
//   PSRAM: "Disabled" (sterowniki go nie uzywaja; heap jak w docelowym firmware)
//   Partition Scheme: "Minimal SPIFFS (1.9MB APP with OTA/190KB SPIFFS)" (dwie partycje aplikacji = OTA)
//   Flash Size: "4MB" (domyslne; wystarcza tez na plytkach 8/16 MB). Upload Mode: "UART0 / Hardware CDC".
//   Kabel do gniazda "USB" (natywne USB), nie "COM"/"UART". Gdy wgrywanie nie startuje: przytrzymaj BOOT, nacisnij RST.
// Biblioteki: ControllerCore 1.4.0, PubSubClient, CcSecrets (Dokumenty/Arduino/libraries/CcSecrets).
//
// Polecenia z monitora portu (115200, zakonczenie linii: dowolne):
//   help, status, scan, on, off, serial, restart, wdt, panic
// Te same testy resetu z Home Assistant: pole tekstowe "Polecenie testowe S3" -> RESTART / WDT / PANIC.
//
// Test resetu: szkic wlacza wyjscie testowe (zapis w RTC), zapamietuje oczekiwanie w pamieci RTC i wywoluje reset.
// Po starcie sprawdza powod resetu (SOFTWARE / TASK_WDT / PANIC) i decyzje CcRtcState (RESTORED, wyjscie znow ON).
// Trzeci awaryjny reset (WDT/PANIC) w ciagu 10 min daje CRASH_LOOP_OFF i wyjscie OFF - to tez wynik poprawny.
// =====================================================

#include <ControllerCore.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <esp_attr.h>
#include <esp_system.h>

#if !defined(CONFIG_IDF_TARGET_ESP32S3)
#error "Ten szkic jest dla ESP32-S3: wybierz plytke ESP32S3 Dev Module"
#endif
#if defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT && defined(ARDUINO_USB_MODE) && !ARDUINO_USB_MODE
#warning "USB Mode = USB-OTG (TinyUSB). Zalecane: USB Mode = Hardware CDC and JTAG"
#endif

constexpr const char* FW_VERSION = "1.0";

// Dane dostepowe: wspolny plik CcSecrets (include bezwarunkowy, inaczej IDE nie znajdzie biblioteki).
#include <CcSecrets.h>

// ===================================================================
// PINY (ESP32-S3). Unikamy: 26-37 (flash/PSRAM), 0/3/45/46 (strapping), 19/20 (USB), 43/44 (UART0).
// ===================================================================
constexpr uint8_t ONE_WIRE_PIN = 4;        // DS18B20, rezystor 4,7 kOhm do 3V3
constexpr uint8_t TEST_OUTPUT_PIN = 5;     // wyjscie testowe (np. dioda + 1 kOhm do GND), HIGH = ON
constexpr bool STATUS_LED_ENABLED = true;  // dioda RGB (WS2812) na plytce; false = nie uzywaj
constexpr uint8_t STATUS_LED_PIN = 48;     // DevKitC-1 v1.0: GPIO48; DevKitC-1 v1.1: GPIO38
constexpr uint8_t STATUS_LED_LEVEL = 20;   // jasnosc 0..255

// ===================================================================
// CZASY I PROGI
// ===================================================================
constexpr uint32_t WDT_TIMEOUT_MS = 15000UL;
constexpr uint32_t SENSOR_PUBLISH_MS = 10000UL;       // publikacja temperatur DS18B20
constexpr uint32_t DIAG_PUBLISH_MS = 60000UL;         // publikacja encji diagnostycznych (sterowniki: 5 min)
constexpr uint32_t SUMMARY_INTERVAL_MS = 60000UL;     // podsumowanie testu na Serial
constexpr uint32_t TEST_ACTION_DELAY_MS = 1000UL;     // od polecenia do resetu (czas na wyslanie logu i MQTT)
constexpr uint32_t WIFI_WAIT_MS = 30000UL;            // po tym czasie brak Wi-Fi = BLAD
constexpr uint32_t MQTT_WAIT_MS = 60000UL;            // po tym czasie brak sesji MQTT = BLAD
constexpr uint32_t SERIAL_TEST_BYTES = 1024;          // test zapisu na Serial (polecenie "serial" i przy starcie)
constexpr uint32_t SERIAL_TEST_MAX_MS = 200UL;        // zapis 1 KB dluzej = BLAD (blokujacy port)
constexpr uint32_t DS_LOOP_MAX_US = 30000UL;          // jedna obsluga magistrali 1-Wire dluzej = BLAD (oczekiwane 10-15 ms)
constexpr int16_t SELFDIAG_WEAK_RSSI_DBM = -80;       // WEAK_WIFI jak w sterowniku CO
const CcSelfDiagConfig SELFDIAG_DEFAULTS{};             // progi heap / blok / petla z biblioteki (100 kB / 70 kB / 4 s)

// ===================================================================
// IDENTYFIKATORY I TEMATY MQTT
// ===================================================================
const char* OTA_HOSTNAME = "s3-test";
const char* MQTT_CLIENT_ID = "ESP32_S3_TEST";
const char* AVAILABILITY_TOPIC = "s3test/status";
const char* DEVICE_IDENTIFIER = "esp32_s3_test";
const char* CMD_OUTPUT_TOPIC = "s3test/cmd/wyjscie";
const char* STATE_OUTPUT_TOPIC = "s3test/state/wyjscie";
const char* CMD_TEST_TOPIC = "s3test/cmd/test";
const char* STATE_TEMP_PREFIX = "s3test/temp/ds";      // + numer czujnika 0..3

// ===================================================================
// TYPY (przed funkcjami: automatyczne prototypy Arduino musza je widziec)
// ===================================================================
enum S3TestKind : uint32_t { TEST_NONE = 0, TEST_RESTART = 1, TEST_WDT = 2, TEST_PANIC = 3 };

// Oczekiwanie zapisane przed resetem testowym (pamiec RTC, przezywa reset programowy, WDT i panic).
struct S3TestMarker { uint32_t magic; uint32_t kind; uint32_t expectValue; uint32_t check; };
// Wyniki testow od wlaczenia zasilania (bit = rodzaj testu).
struct S3TestHistory { uint32_t magic; uint32_t passMask; uint32_t failMask; uint32_t check; };

constexpr uint32_t S3_MARKER_MAGIC = 0x53335431UL;    // "S3T1"
constexpr uint32_t S3_HISTORY_MAGIC = 0x53334831UL;   // "S3H1"

static RTC_NOINIT_ATTR S3TestMarker s3Marker;
static RTC_NOINIT_ATTR S3TestHistory s3History;

// ===================================================================
// OBIEKTY
// ===================================================================
WiFiClient espClient;
PubSubClient client(espClient);
CcMqttSession mqtt(client);
CcHaDiscovery ha;
CcWifi wifi;
CcOta ota;
CcRtcState rtc;            // value() = stan wyjscia testowego (1 = ON)
CcSelfDiag selfDiag;
CcDiagnostics diag;
CcOneWireGpio bus;
CcDs18b20 ds;

// ===================================================================
// STAN TESTU
// ===================================================================
bool outputOn = false;
char chipText[64] = "";
const char* serialModeText = "";
char resetTestText[64] = "nie testowano";
uint32_t serialTestMs = 0;
bool serialTestDone = false;

int dsCount = 0;                         // czujniki znalezione przy starcie (maks. CcDs18b20::MaxSensors)
uint32_t dsOk[CcDs18b20::MaxSensors] = {0};
uint32_t dsFail[CcDs18b20::MaxSensors] = {0};
uint32_t dsLastCycles = 0;
uint32_t dsLoopMaxUs = 0;
bool onewirePresence = false;
int flagOneWire = -1;
char dsTopics[CcDs18b20::MaxSensors][32];
char dsObjectIds[CcDs18b20::MaxSensors][24];
char dsUniqueIds[CcDs18b20::MaxSensors][40];
char dsNames[CcDs18b20::MaxSensors][40];
char dsRomText[CcDs18b20::MaxSensors][28];

uint32_t bootMs = 0;
uint32_t wifiConnectedAtMs = 0;          // 0 = jeszcze nie polaczono
uint32_t mqttReadyAtMs = 0;              // 0 = sesja jeszcze nie byla gotowa
bool discoveryOk = false;
uint32_t heapAtReady = 0, blockAtReady = 0;
uint32_t loopMaxMs = 0;                  // najdluzsza petla od startu (bez czasu OTA)
uint32_t loopStartMs = 0;

uint32_t lastSensorPublish = 0, lastDiagPublish = 0, lastSummary = 0;
S3TestKind pendingTest = TEST_NONE;
uint32_t pendingAt = 0;
uint8_t statusLedState = 255;

char serialLine[32];
uint8_t serialLen = 0;

// =====================================================
// POMOCNICZE
// =====================================================
static uint32_t markerCheck(const S3TestMarker& m) { return m.magic ^ (m.kind * 0x9E3779B1UL) ^ (m.expectValue << 8) ^ 0x5A5AC3C3UL; }
static uint32_t historyCheck(const S3TestHistory& h) { return h.magic ^ (h.passMask * 0x85EBCA6BUL) ^ (h.failMask << 12) ^ 0x3C3CA5A5UL; }
static bool markerValid() { return s3Marker.magic == S3_MARKER_MAGIC && s3Marker.check == markerCheck(s3Marker); }
static bool historyValid() { return s3History.magic == S3_HISTORY_MAGIC && s3History.check == historyCheck(s3History); }
static void clearMarker() { memset(&s3Marker, 0, sizeof(s3Marker)); }
static void commitHistory() { s3History.magic = S3_HISTORY_MAGIC; s3History.check = historyCheck(s3History); }

static const char* testName(uint32_t kind) {
  switch (kind) {
    case TEST_RESTART: return "RESTART";
    case TEST_WDT: return "WDT";
    case TEST_PANIC: return "PANIC";
    default: return "?";
  }
}

static esp_reset_reason_t expectedReason(uint32_t kind) {
  switch (kind) {
    case TEST_RESTART: return ESP_RST_SW;
    case TEST_WDT: return ESP_RST_TASK_WDT;
    default: return ESP_RST_PANIC;
  }
}

static const char* historyText(uint32_t kind) {
  uint32_t bit = 1UL << kind;
  if (s3History.failMask & bit) return "FAIL";
  if (s3History.passMask & bit) return "PASS";
  return "--";
}

void setOutput(bool on) {
  digitalWrite(TEST_OUTPUT_PIN, on ? HIGH : LOW);
  outputOn = on;
  rtc.setValue(on ? 1 : 0);
  if (mqtt.ready()) mqtt.publish(STATE_OUTPUT_TOPIC, on ? "ON" : "OFF");
}

void updateStatusLed() {
  if (!STATUS_LED_ENABLED) return;
  uint8_t st = selfDiag.active() ? 0 : ((wifi.connected() && mqtt.ready()) ? 2 : 1);
  if (st == statusLedState) return;
  statusLedState = st;
  neopixelWrite(STATUS_LED_PIN, st == 0 ? STATUS_LED_LEVEL : 0, st == 2 ? STATUS_LED_LEVEL : 0, st == 1 ? STATUS_LED_LEVEL : 0);
}

// =====================================================
// TEST: INFORMACJE O UKLADZIE I PORCIE SZEREGOWYM
// =====================================================
void describeChip() {
  snprintf(chipText, sizeof(chipText), "%s r%u %ux%luMHz F%luMB P%luKB", ESP.getChipModel(), (unsigned)ESP.getChipRevision(),
           (unsigned)ESP.getChipCores(), (unsigned long)ESP.getCpuFreqMHz(), (unsigned long)(ESP.getFlashChipSize() / (1024UL * 1024UL)),
           (unsigned long)(ESP.getPsramSize() / 1024UL));
#if defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT
#if defined(ARDUINO_USB_MODE) && ARDUINO_USB_MODE
  serialModeText = "USB HWCDC (Hardware CDC and JTAG)";
#else
  serialModeText = "USB OTG TinyUSB CDC";
#endif
#else
  serialModeText = "UART0 (gniazdo COM, GPIO43/44)";
#endif
}

void serialWriteTest() {
  static const char line[] = "...............................................................\n";   // 64 B
  uint32_t lines = SERIAL_TEST_BYTES / (sizeof(line) - 1);
  uint32_t t0 = millis();
  for (uint32_t i = 0; i < lines; i++) Serial.print(line);
  serialTestMs = millis() - t0;
  serialTestDone = true;
  CC_LOG("[TEST] Zapis %lu B na Serial: %lu ms (prog %lu ms)\n", (unsigned long)(lines * (sizeof(line) - 1)),
         (unsigned long)serialTestMs, (unsigned long)SERIAL_TEST_MAX_MS);
}

// =====================================================
// TEST: RESET I RTC
// =====================================================
// Wywolywane w setup() po rtc.begin(): ocena testu resetu zapisanego przed restartem.
void evaluateResetTest() {
  esp_reset_reason_t r = esp_reset_reason();
  if (!CcReset::isRestorable(r) || !historyValid()) {   // zimny start: historia od nowa
    memset(&s3History, 0, sizeof(s3History));
    commitHistory();
  }
  if (!markerValid()) {
    if (CcReset::isRestorable(r)) {
      snprintf(resetTestText, sizeof(resetTestText), "nieplanowany %s, %s", CcReset::reasonText(r), rtc.decisionText());
      CC_LOG("[TEST] Nieplanowany reset %s (decyzja %s).\n", CcReset::reasonText(r), rtc.decisionText());
    }
    clearMarker();
    return;
  }

  uint32_t kind = s3Marker.kind;
  uint32_t expect = s3Marker.expectValue;
  clearMarker();
  if (!CcReset::isRestorable(r)) {   // np. przycisk EN albo USB w trakcie testu
    snprintf(resetTestText, sizeof(resetTestText), "%s przerwany (%s)", testName(kind), CcReset::reasonText(r));
    CC_LOG("[TEST] Test %s przerwany resetem %s.\n", testName(kind), CcReset::reasonText(r));
    return;
  }

  bool reasonOk = (r == expectedReason(kind));
  bool restored = rtc.decision() == CcRestoreDecision::Restore && rtc.value() == expect;
  bool crashLoop = rtc.decision() == CcRestoreDecision::CrashLoop && rtc.value() == 0;
  bool decisionOk = restored || (kind != TEST_RESTART && crashLoop);
  bool pass = reasonOk && decisionOk;

  snprintf(resetTestText, sizeof(resetTestText), "%s %s (%s, %s, wyj=%lu)", testName(kind), pass ? "PASS" : "FAIL",
           CcReset::reasonText(r), rtc.decisionText(), (unsigned long)rtc.value());
  if (kind <= TEST_PANIC) {
    if (pass) s3History.passMask |= (1UL << kind); else s3History.failMask |= (1UL << kind);
    commitHistory();
  }
  CC_LOG("[TEST] Reset %s: %s | powod %s (oczekiwany %s) | decyzja %s | wartosc RTC %lu (oczekiwana %lu) | awarie z rzedu %u\n",
         testName(kind), pass ? "PASS" : "FAIL", CcReset::reasonText(r), CcReset::reasonText(expectedReason(kind)),
         rtc.decisionText(), (unsigned long)rtc.value(), (unsigned long)(crashLoop ? 0 : expect), (unsigned)rtc.unexpectedResets());
}

void requestTest(S3TestKind kind) {
  if (pendingTest != TEST_NONE) { CC_LOG("[TEST] Test %s juz zaplanowany.\n", testName(pendingTest)); return; }
  setOutput(true);                       // stan do odtworzenia po resecie
  s3Marker.magic = S3_MARKER_MAGIC;
  s3Marker.kind = kind;
  s3Marker.expectValue = rtc.value();
  s3Marker.check = markerCheck(s3Marker);
  pendingTest = kind;
  pendingAt = millis() + TEST_ACTION_DELAY_MS;
  snprintf(resetTestText, sizeof(resetTestText), "%s: reset za chwile", testName(kind));
  if (mqtt.ready()) diag.publishEntry("reset_test", mqtt.publisher());
  CC_LOG("[TEST] %s: wyjscie testowe ON, reset za %lu ms. Oczekiwany powod: %s.\n", testName(kind),
         (unsigned long)TEST_ACTION_DELAY_MS, CcReset::reasonText(expectedReason(kind)));
  if (kind == TEST_WDT) CC_LOG("[TEST] WDT: petla zatrzyma sie bez karmienia watchdoga; reset po ok. %lu s.\n",
                               (unsigned long)(WDT_TIMEOUT_MS / 1000UL));
}

void runPendingTest(uint32_t now) {
  if (pendingTest == TEST_NONE || (int32_t)(now - pendingAt) < 0) return;
  S3TestKind kind = pendingTest;
  pendingTest = TEST_NONE;
  if (kind == TEST_RESTART) {
    CC_LOG("[TEST] ESP.restart()\n");
    delay(100);
    ESP.restart();
  } else if (kind == TEST_WDT) {
    uint32_t t0 = millis(), lastLog = t0;
    while (true) {                       // bez ccWatchdog.feed(): task watchdog musi zresetowac uklad
      delay(10);
      if (millis() - lastLog >= 1000UL) {
        lastLog = millis();
        CC_LOG("[TEST] WDT: %lu s bez karmienia\n", (unsigned long)((lastLog - t0) / 1000UL));
      }
    }
  } else if (kind == TEST_PANIC) {
    CC_LOG("[TEST] abort()\n");
    delay(100);
    abort();
  }
}

// =====================================================
// TEST: 1-WIRE / DS18B20
// =====================================================
void scanOneWire(bool registerSensors) {
  onewirePresence = bus.reset();
  int found = ds.scan();
  CC_LOG("[1WIRE] GPIO%u: impuls obecnosci %s, DS18B20: %d\n", (unsigned)ONE_WIRE_PIN, onewirePresence ? "TAK" : "NIE", found);
  for (int i = 0; i < found; i++) {
    char t[28];
    CcDs18b20::formatRom(ds.foundRom(i), t, sizeof(t));
    CC_LOG("[1WIRE]   [%d] %s\n", i, t);
    if (registerSensors && dsCount < CcDs18b20::MaxSensors && ds.addSensor(ds.foundRom(i)) >= 0) {
      snprintf(dsTopics[dsCount], sizeof(dsTopics[0]), "%s%d", STATE_TEMP_PREFIX, dsCount);
      snprintf(dsObjectIds[dsCount], sizeof(dsObjectIds[0]), "temp_ds%d", dsCount);
      snprintf(dsUniqueIds[dsCount], sizeof(dsUniqueIds[0]), "esp32_s3_test_temp_ds%d", dsCount);
      snprintf(dsNames[dsCount], sizeof(dsNames[0]), "Temperatura DS18B20 nr %d", dsCount + 1);
      snprintf(dsRomText[dsCount], sizeof(dsRomText[0]), "%s", t);
      dsCount++;
    }
  }
  if (!onewirePresence) CC_LOG("[1WIRE] Brak czujnikow: sprawdz pull-up 4,7k do 3V3, GND i przewod danych.\n");
}

void serviceOneWire(uint32_t now) {
  uint32_t t0 = micros();
  ds.loop(now);
  uint32_t dt = micros() - t0;
  if (dt > dsLoopMaxUs) dsLoopMaxUs = dt;

  if (ds.readCount() == dsLastCycles) return;   // nowy cykl odczytu zakonczony
  dsLastCycles = ds.readCount();
  bool anyFailed = false;
  for (int i = 0; i < dsCount; i++) {
    if (ds.takeNewSample(i)) dsOk[i]++; else dsFail[i]++;
    if (ds.failed(i)) anyFailed = true;
  }
  selfDiag.setAppFlag((uint8_t)flagOneWire, anyFailed);
}

void oneWireText(char* o, size_t s) {
  if (dsCount == 0) { snprintf(o, s, "%s", onewirePresence ? "brak DS18B20" : "brak czujnikow"); return; }
  uint32_t ok = 0, fail = 0;
  for (int i = 0; i < dsCount; i++) { ok += dsOk[i]; fail += dsFail[i]; }
  snprintf(o, s, "%d czujn., OK %lu, bledy %lu, max %lu us", dsCount, (unsigned long)ok, (unsigned long)fail, (unsigned long)dsLoopMaxUs);
}

// =====================================================
// PUBLIKACJA MQTT
// =====================================================
bool pubOutput() { return mqtt.publish(STATE_OUTPUT_TOPIC, outputOn ? "ON" : "OFF"); }

bool pubTemperatures() {
  bool ok = true;
  for (int i = 0; i < dsCount; i++) {
    char b[16];
    if (ds.valid(i)) snprintf(b, sizeof(b), "%.2f", (double)ds.value(i)); else snprintf(b, sizeof(b), "None");
    ok &= mqtt.publish(dsTopics[i], b);
  }
  return ok;
}

bool syncStates() { return pubOutput() && pubTemperatures(); }

bool publishDiscovery() {
  bool ok = true;
  CcHaEntity e;

  e = CcHaEntity(); e.component = "switch"; e.nodeId = "s3test"; e.objectId = "wyjscie"; e.uniqueId = "esp32_s3_test_wyjscie";
  e.name = "Wyjscie testowe S3"; e.stateTopic = STATE_OUTPUT_TOPIC; e.commandTopic = CMD_OUTPUT_TOPIC;
  e.payloadOn = "ON"; e.payloadOff = "OFF"; e.stateOn = "ON"; e.stateOff = "OFF"; e.icon = "mdi:led-on";
  ok &= ha.publish(e, mqtt.publisher());

  e = CcHaEntity(); e.component = "text"; e.nodeId = "s3test"; e.objectId = "polecenie"; e.uniqueId = "esp32_s3_test_polecenie";
  e.name = "Polecenie testowe S3 (RESTART, WDT, PANIC)"; e.commandTopic = CMD_TEST_TOPIC; e.icon = "mdi:console";
  e.entityCategory = "config";
  ok &= ha.publish(e, mqtt.publisher());

  for (int i = 0; i < dsCount; i++) {
    e = CcHaEntity(); e.component = "sensor"; e.nodeId = "s3test"; e.objectId = dsObjectIds[i]; e.uniqueId = dsUniqueIds[i];
    e.name = dsNames[i]; e.stateTopic = dsTopics[i]; e.unit = "°C"; e.deviceClass = "temperature";
    e.stateClass = "measurement"; e.precision = 1;
    ok &= ha.publish(e, mqtt.publisher());
  }

  if (!diag.publishDiscovery(mqtt.publisher())) ok = false;
  discoveryOk = ok;
  CC_LOG("[HA] Discovery: %s\n", ok ? "OK" : "niepelne (ponowienie za 30 s)");
  return ok;
}

void setupDiagnostics() {
  CcDeviceInfo info;
  info.topicPrefix = "s3test";              // s3test/diagnostics/<klucz>
  info.objectPrefix = "s3test";
  info.uniquePrefix = "esp32_s3_test";
  info.availabilityTopic = AVAILABILITY_TOPIC;
  info.deviceIdentifier = DEVICE_IDENTIFIER;
  info.deviceName = "Test ESP32-S3";
  info.manufacturer = "DIY";
  info.model = "ESP32-S3 test ControllerCore";
  info.swVersion = FW_VERSION;
  diag.begin(info);
  ha.begin(info);

  ccAddSystemEntries(diag);
  ccAddWifiEntries(diag, wifi);
  ccAddResetEntries(diag, &rtc);
  ccAddSelfDiagEntries(diag, selfDiag);
  ccAddMqttEntries(diag, mqtt);

  CcEntry e;
  e = CcEntry(); e.key = "chip"; e.name = "Uklad"; e.icon = "mdi:chip";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%s", chipText); };
  diag.add(e);
  e = CcEntry(); e.key = "serial_mode"; e.name = "Port szeregowy"; e.icon = "mdi:usb";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%s", serialModeText); };
  diag.add(e);
  e = CcEntry(); e.key = "chip_temp"; e.name = "Temperatura ukladu"; e.unit = "°C"; e.deviceClass = "temperature";
  e.stateClass = "measurement"; e.icon = "mdi:thermometer";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%.1f", (double)temperatureRead()); };
  diag.add(e);
  e = CcEntry(); e.key = "onewire"; e.name = "Magistrala 1-Wire"; e.icon = "mdi:thermometer-probe";
  e.value = [](char* o, size_t s) { oneWireText(o, s); };
  diag.add(e);
  e = CcEntry(); e.key = "reset_test"; e.name = "Wynik testu resetu"; e.icon = "mdi:restart-alert";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%s", resetTestText); };
  diag.add(e);

  diag.setYield([]() { ccWatchdog.feed(); });
  diag.setAfterStates([]() { selfDiag.resetLoopWindow(); });
}

// =====================================================
// POLECENIA (MQTT i Serial)
// =====================================================
bool parseOnOff(uint8_t, const uint8_t* payload, unsigned int length, bool& on) {
  if (CcMqttSession::payloadEquals(payload, length, "ON")) { on = true; return true; }
  if (CcMqttSession::payloadEquals(payload, length, "OFF")) { on = false; return true; }
  return false;
}

void executeBool(uint8_t index, bool on) {
  if (index != 0) return;
  CC_LOG("[MQTT] Wyjscie testowe: %s\n", on ? "ON" : "OFF");
  setOutput(on);
}

bool startTestByName(const char* t) {
  if (strcasecmp(t, "restart") == 0) { requestTest(TEST_RESTART); return true; }
  if (strcasecmp(t, "wdt") == 0) { requestTest(TEST_WDT); return true; }
  if (strcasecmp(t, "panic") == 0) { requestTest(TEST_PANIC); return true; }
  return false;
}

void executeText(uint8_t index, const char* text) {
  if (index != 1) return;
  CC_LOG("[MQTT] Polecenie testowe: %s\n", text);
  if (!startTestByName(text)) CC_LOG("[MQTT] Nieznane polecenie (dozwolone: RESTART, WDT, PANIC).\n");
}

void printHelp() {
  CC_LOG("Polecenia: help | status | scan (1-Wire) | on / off (wyjscie testowe) | serial (test zapisu)\n");
  CC_LOG("           restart | wdt | panic (test resetu i odtworzenia stanu z RTC)\n");
}

void printSummary();

void handleSerialCommand(const char* cmd) {
  CC_LOG("> %s\n", cmd);
  if (strcasecmp(cmd, "help") == 0 || strcmp(cmd, "?") == 0) printHelp();
  else if (strcasecmp(cmd, "status") == 0) printSummary();
  else if (strcasecmp(cmd, "scan") == 0) scanOneWire(false);
  else if (strcasecmp(cmd, "on") == 0) setOutput(true);
  else if (strcasecmp(cmd, "off") == 0) setOutput(false);
  else if (strcasecmp(cmd, "serial") == 0) serialWriteTest();
  else if (!startTestByName(cmd)) CC_LOG("Nieznane polecenie. Wpisz help.\n");
}

void serviceSerialInput() {
  int budget = 64;   // ograniczenie pracy na jeden obieg petli
  while (budget-- > 0 && Serial.available() > 0) {
    int c = Serial.read();
    if (c < 0) break;
    if (c == '\r' || c == '\n') {
      if (serialLen > 0) {
        serialLine[serialLen] = 0;
        serialLen = 0;
        handleSerialCommand(serialLine);
      }
    } else if (serialLen < sizeof(serialLine) - 1) {
      serialLine[serialLen++] = (char)c;
    }
  }
}

void onSessionReady() {
  if (mqttReadyAtMs == 0) {
    mqttReadyAtMs = millis();
    heapAtReady = ESP.getFreeHeap();
    blockAtReady = ESP.getMaxAllocHeap();
    CC_LOG("[TEST] Sesja MQTT gotowa po %lu ms od startu. Heap: %u B, blok: %u B.\n", (unsigned long)(mqttReadyAtMs - bootMs),
           (unsigned)heapAtReady, (unsigned)blockAtReady);
  }
  diag.publishStates(mqtt.publisher());
  lastDiagPublish = millis();
}

// =====================================================
// PODSUMOWANIE
// =====================================================
static const char* mark(int st) {   // 1 = OK, 0 = BLAD, 2 = CZEKA, 3 = nie testowano
  switch (st) {
    case 1: return "[ OK ]";
    case 0: return "[BLAD]";
    case 2: return "[CZEKA]";
    default: return "[ -- ]";
  }
}

void printSummary() {
  uint32_t now = millis();
  uint32_t up = now - bootMs;
  uint32_t heap = ESP.getFreeHeap(), block = ESP.getMaxAllocHeap(), minHeap = ESP.getMinFreeHeap();
  char reason[64];
  selfDiag.reasonText(reason, sizeof(reason));

  CC_LOG("\n===== TEST ESP32-S3 %s (ControllerCore %s), czas pracy %lu s =====\n", FW_VERSION, CC_VERSION, (unsigned long)(up / 1000UL));
  CC_LOG("%s Uklad: %s\n", mark(strstr(chipText, "ESP32-S3") ? 1 : 0), chipText);
  CC_LOG("%s Serial: %s; zapis %lu B: %lu ms\n", mark(!serialTestDone ? 3 : (serialTestMs <= SERIAL_TEST_MAX_MS ? 1 : 0)),
         serialModeText, (unsigned long)SERIAL_TEST_BYTES, (unsigned long)serialTestMs);
  CC_LOG("%s Watchdog: %s, %lu ms\n", mark(ccWatchdog.enabled() ? 1 : 0), ccWatchdog.enabled() ? "aktywny" : "NIEAKTYWNY",
         (unsigned long)ccWatchdog.timeoutMs());
  bool heapOk = heap >= SELFDIAG_DEFAULTS.heapLowBytes && block >= SELFDIAG_DEFAULTS.maxBlockLowBytes;
  CC_LOG("%s Heap: wolny %u B (prog %lu), blok %u B (prog %lu), minimum %u B, PSRAM wolny %u B\n", mark(heapOk ? 1 : 0),
         (unsigned)heap, (unsigned long)SELFDIAG_DEFAULTS.heapLowBytes, (unsigned)block, (unsigned long)SELFDIAG_DEFAULTS.maxBlockLowBytes,
         (unsigned)minHeap, (unsigned)ESP.getFreePsram());
  CC_LOG("%s Petla: najdluzsza %lu ms (prog %lu ms), self-diag: %s\n", mark(loopMaxMs < SELFDIAG_DEFAULTS.loopMaxMs ? 1 : 0),
         (unsigned long)loopMaxMs, (unsigned long)SELFDIAG_DEFAULTS.loopMaxMs, reason);

  int wifiSt = wifi.connected() ? 1 : (up < WIFI_WAIT_MS && wifiConnectedAtMs == 0 ? 2 : 0);
  if (wifiConnectedAtMs) {
    CC_LOG("%s Wi-Fi: %s, polaczono po %lu ms, RSSI %d dBm, IP %s, reconnecty %lu\n", mark(wifiSt), wifi.connected() ? "polaczone" : "ROZLACZONE",
           (unsigned long)(wifiConnectedAtMs - bootMs), wifi.rssi(), WiFi.localIP().toString().c_str(), (unsigned long)wifi.reconnectCount());
  } else {
    char r[32];
    wifi.formatDisconnectReason(r, sizeof(r));
    CC_LOG("%s Wi-Fi: brak polaczenia (ostatni powod: %s)\n", mark(wifiSt), r);
  }
  CC_LOG("%s OTA: %s (%s.local, port 3232)\n", mark(!ota.enabled() ? 0 : (ota.active() ? 1 : 2)),
         !ota.enabled() ? "WYLACZONE (brak hasla w CcSecrets)" : (ota.active() ? "nasluchuje" : "czeka na Wi-Fi"), OTA_HOSTNAME);
  int mqttSt = mqtt.ready() ? 1 : (up < MQTT_WAIT_MS && mqttReadyAtMs == 0 ? 2 : 0);
  CC_LOG("%s MQTT: sesja %s, reconnecty %lu, nieudane proby %lu, odrzucone polecenia %lu\n", mark(mqttSt),
         mqtt.ready() ? "gotowa" : "NIEGOTOWA", (unsigned long)mqtt.reconnectCount(), (unsigned long)mqtt.connectFailures(),
         (unsigned long)mqtt.droppedCount());
  CC_LOG("%s Discovery HA: %s\n", mark(mqttReadyAtMs == 0 ? 2 : (discoveryOk ? 1 : 0)), discoveryOk ? "opublikowane" : "brak");

  char ow[64];
  oneWireText(ow, sizeof(ow));
  bool dsGood = dsCount > 0 && dsLoopMaxUs <= DS_LOOP_MAX_US;
  for (int i = 0; i < dsCount; i++) if (ds.failed(i) || (dsOk[i] == 0 && ds.readCount() >= 2)) dsGood = false;
  CC_LOG("%s DS18B20 (GPIO%u): %s\n", mark(dsCount == 0 ? 3 : (dsGood ? 1 : 0)), (unsigned)ONE_WIRE_PIN, ow);
  for (int i = 0; i < dsCount; i++) {
    const char* rom = dsRomText[i];
    if (ds.valid(i)) CC_LOG("       [%d] %s  %.2f C  OK %lu  bledy %lu\n", i, rom, (double)ds.value(i), (unsigned long)dsOk[i], (unsigned long)dsFail[i]);
    else CC_LOG("       [%d] %s  brak waznego odczytu  OK %lu  bledy %lu\n", i, rom, (unsigned long)dsOk[i], (unsigned long)dsFail[i]);
  }
  bool anyTest = (s3History.passMask | s3History.failMask) != 0;
  CC_LOG("%s Reset/RTC: RESTART %s | WDT %s | PANIC %s | ostatni: %s\n", mark(!anyTest ? 3 : (s3History.failMask ? 0 : 1)),
         historyText(TEST_RESTART), historyText(TEST_WDT), historyText(TEST_PANIC), resetTestText);
  CC_LOG("       Powod resetu: %s | decyzja RTC: %s | licznik startow: %lu | wyjscie testowe: %s | temp. ukladu %.1f C\n",
         CcReset::reasonText(), rtc.decisionText(), (unsigned long)CcReset::bootCount(), outputOn ? "ON" : "OFF", (double)temperatureRead());
  CC_LOG("===== (wpisz help, aby zobaczyc polecenia) =====\n\n");
}

// =====================================================
// SETUP / LOOP
// =====================================================
void setup() {
  // Stan bezpieczny PIERWSZY: wyjscie testowe OFF.
  pinMode(TEST_OUTPUT_PIN, OUTPUT);
  digitalWrite(TEST_OUTPUT_PIN, LOW);

  ccSerialBegin(115200);
  delay(300);
  bootMs = millis();
  describeChip();
  CC_LOG("\n========================================\n TEST ESP32-S3 %s (ControllerCore %s)\n========================================\n",
         FW_VERSION, CC_VERSION);
  CC_LOG("[START] %s | Serial: %s\n", chipText, serialModeText);
#ifdef ESP_ARDUINO_VERSION_STR
  CC_LOG("[START] Arduino-ESP32 %s, ESP-IDF %s\n", ESP_ARDUINO_VERSION_STR, ESP.getSdkVersion());
#else
  CC_LOG("[START] ESP-IDF %s\n", ESP.getSdkVersion());
#endif

  CcReset::incrementBootCount("s3test", "boots");
  CC_LOG("[START] Powod resetu: %s | licznik startow: %lu\n", CcReset::reasonText(), (unsigned long)CcReset::bootCount());

  // RTC: decyzja o przywroceniu wyjscia testowego (jak w sterownikach), potem ocena testu resetu.
  rtc.begin();
  if (rtc.decision() == CcRestoreDecision::Restore && rtc.value() == 1) {
    digitalWrite(TEST_OUTPUT_PIN, HIGH);
    outputOn = true;
  }
  CC_LOG("[START] Decyzja RTC: %s | wyjscie testowe: %s\n", rtc.decisionText(), outputOn ? "ON (przywrocone)" : "OFF");
  evaluateResetTest();

  ccWatchdog.begin(WDT_TIMEOUT_MS);
  serialWriteTest();

  bus.begin(ONE_WIRE_PIN);
  ds.begin(bus);
  scanOneWire(true);
  ccWatchdog.feed();

  CcWifiConfig wifiConfig;
  wifiConfig.ssid = CC_WIFI_SSID;
  wifiConfig.password = CC_WIFI_PASSWORD;
  wifi.begin(wifiConfig);

  CcOtaConfig otaConfig;
  otaConfig.hostname = OTA_HOSTNAME;
  otaConfig.password = CC_OTA_PASSWORD;
  otaConfig.placeholderPassword = "ZMIEN_HASLO_OTA";
  ota.onStart([]() { digitalWrite(TEST_OUTPUT_PIN, LOW); outputOn = false; rtc.setValue(0); });   // przed aktualizacja: stan bezpieczny
  ota.begin(otaConfig);

  CcSelfDiagConfig sd;
  sd.weakRssiDbm = SELFDIAG_WEAK_RSSI_DBM;
  selfDiag.begin(sd);
  flagOneWire = selfDiag.addAppFlag("ONEWIRE_FAIL");

  setupDiagnostics();

  CcMqttConfig mc;
  mc.server = CC_MQTT_SERVER;
  mc.port = CC_MQTT_PORT;
  mc.clientId = MQTT_CLIENT_ID;
  mc.user = CC_MQTT_USER;
  mc.password = CC_MQTT_PASSWORD;
  mc.availabilityTopic = AVAILABILITY_TOPIC;
  mqtt.begin(mc);
  mqtt.addCommandTopic(CMD_OUTPUT_TOPIC);                   // indeks 0: wyjscie testowe (ON/OFF)
  mqtt.addCommandTopic(CMD_TEST_TOPIC, CcCmdKind::Text);    // indeks 1: RESTART / WDT / PANIC
  mqtt.onParse(parseOnOff);
  mqtt.onExecute(executeBool);
  mqtt.onExecuteText(executeText);
  mqtt.onSync(syncStates);
  mqtt.onDiscovery(publishDiscovery);
  mqtt.onSessionReady(onSessionReady);

  updateStatusLed();
  lastSummary = millis();
  CC_LOG("[START] Inicjalizacja zakonczona. Podsumowanie co %lu s.\n", (unsigned long)(SUMMARY_INTERVAL_MS / 1000UL));
  printHelp();
}

void loop() {
  selfDiag.beginLoop();
  uint32_t now = millis();
  loopStartMs = now;

  wifi.loop(now);
  if (wifiConnectedAtMs == 0 && wifi.connected()) {
    wifiConnectedAtMs = millis();
    CC_LOG("[TEST] Wi-Fi polaczone po %lu ms od startu.\n", (unsigned long)(wifiConnectedAtMs - bootMs));
  }
  ota.loop();
  rtc.loop();
  mqtt.loop(now, wifi.connected());

  serviceOneWire(now);
  serviceSerialInput();
  runPendingTest(millis());
  updateStatusLed();

  if (mqtt.ready()) {
    if (now - lastSensorPublish >= SENSOR_PUBLISH_MS) { lastSensorPublish = now; pubTemperatures(); }
    if (now - lastDiagPublish >= DIAG_PUBLISH_MS) {
      lastDiagPublish = now;
      if (!diag.publishStates(mqtt.publisher())) CC_LOG("[MQTT] Niepelna publikacja diagnostyki.\n");
    }
  }
  if (now - lastSummary >= SUMMARY_INTERVAL_MS) { lastSummary = now; printSummary(); }

  selfDiag.reportRssi(millis(), wifi.rssi(), wifi.connected());

  uint32_t work = millis() - loopStartMs;
  uint32_t otaMs = ota.spentMs();
  work = work > otaMs ? work - otaMs : 0;
  if (work > loopMaxMs) loopMaxMs = work;

  selfDiag.endLoop(otaMs);
  ccServiceProblemFlag(diag, selfDiag, mqtt.publisher(), mqtt.ready());
  ccWatchdog.feed();
  delay(5);
}
