// =====================================================
// ESP32-C6 CO CONTROLLER 1.1R  (sterownik pompy obiegowej CO, kuchnia kaflowa z plaszczem wodnym)
// =====================================================
// Plytka: nanoESP32-C6 v1.0. Biblioteki: ControllerCore 1.3.0, PubSubClient, LovyanGFX 1.3.0.
// Arduino IDE (Narzedzia): Plytka "ESP32C6 Dev Module", USB CDC On Boot: Enabled,
//   Partition Scheme: wybierz schemat z OTA i ok. 1,9 MB na aplikacje (np. "Minimal SPIFFS (1.9MB APP with OTA...)"),
//   bo firmware z LovyanGFX i Wi-Fi jest wiekszy od domyslnej partycji.
// Wymaga biblioteki CcSecrets (wspolny plik z haslami: Dokumenty/Arduino/libraries/CcSecrets/src/CcSecrets.h).
//
// EKRAN (1.1R): odczyty z basenu przez MQTT (tylko odczyt tematow kolektor/aht/temp, aht/humidity, bmp/pressure i status):
//   wiersz 1 = temperatura i wilgotnosc z basenu, wiersz 2 = cisnienie, wiersz 3 = "piec CO {zasilanie} C ({nastawa} C)".
//   Dioda RGB na plytce: czerwona = Problem sterownika, niebieska = brak Wi-Fi/MQTT, zielona = OK (priorytet: czerwona > niebieska).
//   Brak danych ("--") gdy basen jest offline, odczyt jest nieznany albo starszy niz 2 min. Nie wplywa na sterowanie pompa.
//   Uzytkownik MQTT sterownika CO musi miec prawo odczytu tych tematow.
//
// STEROWANIE (autonomiczne, bez Wi-Fi/MQTT/HA) - zob. CoPumpLogic.h:
//   SENSOR_FAIL > MANUAL > ANTI_SEIZE > TEMPERATURE (>= nastawa; trwa do nastawa - 2 K) > MIN_RUN (60 s) > OFF
//   Po restarcie pompa OFF do pierwszego waznego odczytu; reczne wlaczenie po restarcie wylaczone.
//   Awaria czujnika zasilania = 3 kolejne nieudane odczyty (co 5 s) -> pompa ON + push (flaga "Problem sterownika").
//   OVERHEAT (>= 80 C) tylko flaga problemu + push, nie powod pracy pompy.
//   Ochrona przed zakleszczeniem: po 7 dobach bez pracy pompy 60 s pracy (liczy sie tylko czas zasilania).
//
// CZUJNIKI DS18B20 na jednej magistrali (GPIO2, jeden rezystor 4,7 k do 3V3):
//   * ZASILANIE: przypisanie przy pierwszym uruchomieniu. Jesli na magistrali jest DOKLADNIE JEDEN czujnik
//     i nie ma zapisanego adresu, zostaje zapamietany (NVS) jako czujnik zasilania.
//   * POWROT: kazdy inny czujnik znaleziony przy starcie. Gdy go nie ma (zaslepka), encje powrotu i DeltaT
//     w ogole nie sa tworzone, a brak czujnika powrotu NIE jest awaria. Po podlaczeniu drugiego czujnika
//     wystarczy zrestartowac sterownik (przycisk EN lub OTA).
//   * Dwa czujniki przy pierwszym uruchomieniu (brak zapisanego adresu) = nie wiadomo, ktory jest zasilaniem:
//     SENSOR_FAIL (pompa ON). Podlacz wtedy tylko czujnik zasilania i zrestartuj.
// =====================================================

#include <ControllerCore.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <Preferences.h>
#include <math.h>
#include "CoPumpLogic.h"
#include "CoTrend.h"
#include "CoPresence.h"
#include "CoDisplay.h"

constexpr const char* FW_VERSION = "1.3R";

// WEAK_WIFI (ControllerCore 1.4): RSSI ponizej tej wartosci przez 5 min = "Problem sterownika" (0 = wylaczone).
constexpr int16_t SELFDIAG_WEAK_RSSI_DBM = -80;

// ===================================================================
// WIFI / MQTT / OTA
// ===================================================================
// Dane dostepowe z biblioteki CcSecrets (wspolny plik z haslami dla wszystkich kontrolerow, zob. extras/CcSecrets).
// Uwaga: include musi byc bezwarunkowy (w #if __has_include IDE nie znajdzie biblioteki).
#include <CcSecrets.h>
const char* WIFI_SSID     = CC_WIFI_SSID;
const char* WIFI_PASSWORD = CC_WIFI_PASSWORD;
const char* MQTT_SERVER   = CC_MQTT_SERVER;
constexpr uint16_t MQTT_PORT = CC_MQTT_PORT;
const char* MQTT_USER     = CC_MQTT_USER;
const char* MQTT_PASSWORD = CC_MQTT_PASSWORD;
const char* OTA_PASSWORD  = CC_OTA_PASSWORD;

// ===================================================================
// IDENTYFIKATORY URZADZENIA
// ===================================================================
const char* OTA_HOSTNAME = "co-pompa";
const char* MQTT_CLIENT_ID = "ESP32_CO";
const char* AVAILABILITY_TOPIC = "co/status";
const char* DEVICE_IDENTIFIER = "esp32_co_01";

// ---------------- GPIO (nanoESP32-C6) ----------------
constexpr uint8_t RELAY_PIN   = 0;    // HIGH = pompa ON (styk NO: reset/brak zasilania = OFF)
constexpr uint8_t ONE_WIRE_PIN = 2;   // DS18B20
constexpr uint8_t TFT_SCK = 21, TFT_MOSI = 19, TFT_CS = 18, TFT_DC = 22, TFT_RST = 23;
constexpr uint8_t TFT_LED = 1;        // podswietlenie (wprost na wyprowadzenie LED wyswietlacza); HIGH = wlaczone
constexpr uint8_t PRESENCE_PIN = 6;   // LD2410B, wyjscie OUT (3,3 V, HIGH = obecnosc); pin 1 sensora (ticket #54)
constexpr uint32_t BACKLIGHT_OFF_DELAY_MS = 10000UL;   // brak obecnosci przez tyle = podswietlenie wylaczone
constexpr uint8_t TFT_T_CS = 10;      // dotyk nieaktywny: HIGH
constexpr uint8_t TFT_T_IRQ = 11;

// ---------------- TEMATY MQTT ----------------
const char* CMD_MANUAL_TOPIC     = "co/cmd/reczne";
const char* STATE_MANUAL_TOPIC   = "co/state/reczne";
const char* CMD_SETPOINT_TOPIC   = "co/cmd/nastawa";
const char* STATE_SETPOINT_TOPIC = "co/state/nastawa";
const char* STATE_SUPPLY_TOPIC   = "co/temp_zasilanie";
const char* STATE_RETURN_TOPIC   = "co/temp_powrot";
const char* STATE_DELTA_TOPIC    = "co/delta_t";
const char* STATE_TREND_TOPIC    = "co/trend_zasilania";   // C/min; "None" = brak trendu (ticket #52)
const char* STATE_PUMP_TOPIC     = "co/pompa/powod";

// ---------------- PARAMETRY ----------------
constexpr uint32_t WDT_TIMEOUT_MS = 15000UL;
constexpr uint32_t SENSOR_PUBLISH_MS = 5000UL;                 // publikacja pomiarow (co probke)
constexpr uint32_t PUMP_PUBLISH_MS = 60000UL;                  // cykliczna publikacja stanu pompy
constexpr unsigned long DIAGNOSTIC_INTERVAL_MS = 5UL * 60UL * 1000UL;
constexpr uint32_t SUPPLY_RESCAN_MS = 30000UL;                 // ponawianie przypisania czujnika zasilania
constexpr int32_t SETPOINT_DEFAULT = 300, SETPOINT_MIN = 200, SETPOINT_MAX = 400;   // 0,1 C

// Progi self-diagnostyki (poczatkowe dla C6; po kilku dniach dostroj do wykresow heap z HA).

// ---------------- OBIEKTY ----------------
WiFiClient espClient;
PubSubClient client(espClient);
CcMqttSession mqtt(client);
CcHaDiscovery ha;
CcWifi wifi;
CcOta ota;
CcSelfDiag selfDiag;
CcDiagnostics diag;
CcSettings settings;
CcCounter idleCounter;
CcOneWireGpio bus;
CcDs18b20 ds;
CoPumpLogic logic;
CoDisplay display(TFT_SCK, TFT_MOSI, TFT_DC, TFT_CS, TFT_RST);

// Dioda RGB na plytce (WS2812): czerwony = "Problem sterownika", niebieski = brak Wi-Fi lub sesji MQTT, zielony = wszystko OK.
// Niska jasnosc (nie razi w pomieszczeniu). Zapis tylko przy zmianie stanu. Nie wplywa na sterowanie pompa.
#ifdef RGB_BUILTIN
constexpr int STATUS_LED_PIN = RGB_BUILTIN;   // nanoESP32-C6: dioda na GPIO8 (rdzen Arduino-ESP32 3.x ma neopixelWrite())
#else
constexpr int STATUS_LED_PIN = 8;
#endif
constexpr uint8_t STATUS_LED_LEVEL = 25;      // 0..255
uint8_t statusLedState = 255;                 // 0 = czerwony, 1 = niebieski, 2 = zielony, 255 = jeszcze nie ustawiona
void updateStatusLed() {
  uint8_t st = selfDiag.active() ? 0 : ((wifi.connected() && mqtt.ready()) ? 2 : 1);
  if (st == statusLedState) return;
  statusLedState = st;
  neopixelWrite(STATUS_LED_PIN, st == 0 ? STATUS_LED_LEVEL : 0, st == 2 ? STATUS_LED_LEVEL : 0, st == 1 ? STATUS_LED_LEVEL : 0);
}

// Odczyty z basenu (tylko do wyswietlania)
constexpr uint32_t POOL_STALE_MS = 120000UL;   // basen publikuje co ok. 15 s
CcRemoteValue poolTemp(POOL_STALE_MS), poolHum(POOL_STALE_MS), poolPress(POOL_STALE_MS);
int extPoolTemp = -1, extPoolHum = -1, extPoolPress = -1, extPoolStatus = -1;
void onExternalTopic(uint8_t i, const uint8_t* p, unsigned n) {
  uint32_t now = millis();
  if (i == extPoolTemp) poolTemp.onPayload(p, n, now);
  else if (i == extPoolHum) poolHum.onPayload(p, n, now);
  else if (i == extPoolPress) poolPress.onPayload(p, n, now);
  else if (i == extPoolStatus) {
    bool online = CcMqttSession::payloadEquals(p, n, "online");
    poolTemp.setSourceOnline(online); poolHum.setSourceOnline(online); poolPress.setSourceOnline(online);
  }
}

int kSetpoint = -1;
int flagSensorFail = -1, flagOverheat = -1;
bool manualOverride = false;        // po restarcie zawsze wylaczone
bool relayState = false;
CoReason lastPublishedReason = CoReason::Off;
bool reasonPublishedOnce = false;

// Trend temperatury zasilania (#52): tylko informacja (encja HA i kolor cyfr), nie wplywa na sterowanie pompa.
TrendCalc supplyTrend;
TrendHysteresis supplyTrendDir;
PresenceBacklight presence;   // podswietlenie wg obecnosci (#54); bez czujnika (OUT nigdy HIGH) ekran swieci
bool backlightOn = true;
int supplyIdx = -1, returnIdx = -1;
bool supplyAssigned = false, returnPresent = false, supplyAmbiguous = false;
uint8_t supplyRom[8] = {0};
char supplyRomText[28] = "NONE";

uint32_t lastSensorPublish = 0, lastPumpPublish = 0, lastDiagnosticTime = 0, lastSupplyScan = 0;

// =====================================================
// CZUJNIKI: przypisanie rol po adresach ROM
// =====================================================
static bool romEquals(const uint8_t* a, const uint8_t* b) { return memcmp(a, b, 8) == 0; }

static bool loadSupplyRom(uint8_t* rom) {
  Preferences p;
  if (!p.begin("co", false)) return false;
  bool ok = p.getBytesLength("sup_rom") == 8 && p.getBytes("sup_rom", rom, 8) == 8;
  p.end();
  return ok;
}

static void saveSupplyRom(const uint8_t* rom) {
  Preferences p;
  if (p.begin("co", false)) { p.putBytes("sup_rom", rom, 8); p.end(); }
}

// Przypisuje czujnik zasilania (jesli jeszcze nie przypisany). Zwraca true, gdy jest przypisany.
bool assignSupply() {
  if (supplyAssigned) return true;
  supplyAmbiguous = false;
  if (loadSupplyRom(supplyRom)) {
    // zapisany adres: uzywamy go nawet, gdy czujnika chwilowo nie widac (wtedy zadziala SENSOR_FAIL)
    supplyIdx = ds.addSensor(supplyRom);
    supplyAssigned = supplyIdx >= 0;
  } else {
    int found = ds.scan();
    if (found == 1) {
      memcpy(supplyRom, ds.foundRom(0), 8);
      saveSupplyRom(supplyRom);
      supplyIdx = ds.addSensor(supplyRom);
      supplyAssigned = supplyIdx >= 0;
      CC_LOG("[CZUJNIK] Zapamietano czujnik zasilania.\n");
    } else if (found > 1) {
      supplyAmbiguous = true;
      CC_LOG("[CZUJNIK] Znaleziono %d czujniki, brak zapisanego adresu zasilania. Podlacz tylko czujnik zasilania i zrestartuj.\n", found);
    } else {
      CC_LOG("[CZUJNIK] Nie znaleziono czujnika zasilania.\n");
    }
  }
  if (supplyAssigned) {
    CcDs18b20::formatRom(supplyRom, supplyRomText, sizeof(supplyRomText));
    CC_LOG("[CZUJNIK] Zasilanie: %s\n", supplyRomText);
  }
  return supplyAssigned;
}

// Czujnik powrotu: dowolny inny DS18B20 znaleziony przy starcie (zaslepka, gdy go nie ma).
void assignReturn() {
  if (!supplyAssigned) return;
  int found = ds.foundCount() > 0 ? ds.foundCount() : ds.scan();
  for (int i = 0; i < found; i++) {
    const uint8_t* rom = ds.foundRom(i);
    if (rom && !romEquals(rom, supplyRom)) {
      returnIdx = ds.addSensor(rom);
      returnPresent = returnIdx >= 0;
      char t[28]; CcDs18b20::formatRom(rom, t, sizeof(t));
      CC_LOG("[CZUJNIK] Powrot: %s\n", t);
      return;
    }
  }
  CC_LOG("[CZUJNIK] Czujnik powrotu: brak (zaslepka).\n");
}

const char* supplyStatus() {
  if (supplyAmbiguous) return "AMBIGUOUS";
  if (!supplyAssigned) return "UNASSIGNED";
  if (ds.failed(supplyIdx)) return "FAIL";
  return ds.valid(supplyIdx) ? "OK" : "WAIT";
}
const char* returnStatus() {
  if (!returnPresent) return "NOT_CONNECTED";
  if (ds.failed(returnIdx)) return "FAIL";
  return ds.valid(returnIdx) ? "OK" : "WAIT";
}

// =====================================================
// PUBLIKACJA MQTT
// =====================================================
bool pubSetpoint() {
  char b[20]; int32_t v = settings.get(kSetpoint);
  snprintf(b, sizeof(b), "%ld.%ld", (long)(v / 10), (long)(v % 10));
  return mqtt.publish(STATE_SETPOINT_TOPIC, b);
}
bool pubManual() { return mqtt.publish(STATE_MANUAL_TOPIC, manualOverride ? "ON" : "OFF"); }
bool pubPump() {
  bool ok = mqtt.publish(STATE_PUMP_TOPIC, coReasonText(logic.reason()));
  if (ok) { lastPublishedReason = logic.reason(); reasonPublishedOnce = true; lastPumpPublish = millis(); }
  return ok;
}
static void fmtTemp(char* b, size_t n, bool valid, float v) {
  if (valid) snprintf(b, n, "%.1f", (double)v); else snprintf(b, n, "None");   // "None" = nieznany stan w HA
}
bool pubMeasurements() {
  char b[16];
  bool sv = supplyAssigned && ds.valid(supplyIdx);
  float s = sv ? ds.value(supplyIdx) : 0;
  fmtTemp(b, sizeof(b), sv, s);
  bool ok = mqtt.publish(STATE_SUPPLY_TOPIC, b);
  if (supplyTrend.valid()) snprintf(b, sizeof(b), "%.2f", (double)supplyTrend.perMin()); else snprintf(b, sizeof(b), "None");
  ok &= mqtt.publish(STATE_TREND_TOPIC, b);
  if (returnPresent) {
    bool rv = ds.valid(returnIdx);
    float r = rv ? ds.value(returnIdx) : 0;
    fmtTemp(b, sizeof(b), rv, r);
    ok &= mqtt.publish(STATE_RETURN_TOPIC, b);
    fmtTemp(b, sizeof(b), sv && rv, s - r);
    ok &= mqtt.publish(STATE_DELTA_TOPIC, b);
  }
  return ok;
}
bool syncStates() {
  return pubManual() && pubSetpoint() && pubPump() && pubMeasurements();
}

// =====================================================
// DISCOVERY
// =====================================================
bool publishEntity(const CcHaEntity& e) { return ha.publish(e, mqtt.publisher()); }

bool publishDiscovery() {
  bool ok = true;
  CcHaEntity e;

  e = CcHaEntity(); e.component = "switch"; e.nodeId = "co"; e.objectId = "pompa_reczne"; e.uniqueId = "esp32_co_pompa_reczne";
  e.name = "Pompa CO reczne wlaczenie"; e.stateTopic = STATE_MANUAL_TOPIC; e.commandTopic = CMD_MANUAL_TOPIC;
  e.payloadOn = "ON"; e.payloadOff = "OFF"; e.stateOn = "ON"; e.stateOff = "OFF"; e.icon = "mdi:pump";
  ok &= publishEntity(e);

  e = CcHaEntity(); e.component = "number"; e.nodeId = "co"; e.objectId = "nastawa"; e.uniqueId = "esp32_co_nastawa";
  e.name = "Temperatura zalaczania pompy CO"; e.stateTopic = STATE_SETPOINT_TOPIC; e.commandTopic = CMD_SETPOINT_TOPIC;
  e.unit = "°C"; e.deviceClass = "temperature"; e.mode = "box"; e.icon = "mdi:thermometer-chevron-up";
  e.hasRange = true; e.minValue = SETPOINT_MIN / 10.0f; e.maxValue = SETPOINT_MAX / 10.0f; e.step = 0.1f;
  ok &= publishEntity(e);

  e = CcHaEntity(); e.component = "sensor"; e.nodeId = "co"; e.objectId = "temp_zasilanie"; e.uniqueId = "esp32_co_temp_zasilanie";
  e.name = "Temperatura zasilania CO"; e.stateTopic = STATE_SUPPLY_TOPIC; e.unit = "°C"; e.deviceClass = "temperature";
  e.stateClass = "measurement"; e.precision = 1;
  ok &= publishEntity(e);

  e = CcHaEntity(); e.component = "sensor"; e.nodeId = "co"; e.objectId = "trend_zasilania"; e.uniqueId = "esp32_co_trend_zasilania";
  e.name = "Trend temperatury zasilania CO"; e.stateTopic = STATE_TREND_TOPIC; e.unit = "°C/min";
  e.stateClass = "measurement"; e.precision = 2; e.icon = "mdi:chart-line-variant";
  ok &= publishEntity(e);

  if (returnPresent) {   // zaslepka: bez czujnika powrotu nie tworzymy encji powrotu i DeltaT
    e = CcHaEntity(); e.component = "sensor"; e.nodeId = "co"; e.objectId = "temp_powrot"; e.uniqueId = "esp32_co_temp_powrot";
    e.name = "Temperatura powrotu CO"; e.stateTopic = STATE_RETURN_TOPIC; e.unit = "°C"; e.deviceClass = "temperature";
    e.stateClass = "measurement"; e.precision = 1;
    ok &= publishEntity(e);

    e = CcHaEntity(); e.component = "sensor"; e.nodeId = "co"; e.objectId = "delta_t"; e.uniqueId = "esp32_co_delta_t";
    e.name = "Roznica temperatur zasilanie-powrot"; e.stateTopic = STATE_DELTA_TOPIC; e.unit = "K";
    e.stateClass = "measurement"; e.precision = 1; e.icon = "mdi:thermometer-lines";
    ok &= publishEntity(e);
  }

  e = CcHaEntity(); e.component = "sensor"; e.nodeId = "co"; e.objectId = "pompa_powod"; e.uniqueId = "esp32_co_pompa_powod";
  e.name = "Stan i powod pracy pompy CO"; e.stateTopic = STATE_PUMP_TOPIC; e.entityCategory = "diagnostic"; e.icon = "mdi:pump";
  ok &= publishEntity(e);

  if (!diag.publishDiscovery(mqtt.publisher())) ok = false;
  return ok;
}

void setupDiagnostics() {
  CcDeviceInfo info;
  info.topicPrefix = "co";                  // co/diagnostics/<klucz>
  info.objectPrefix = "co";
  info.uniquePrefix = "esp32_co";
  info.availabilityTopic = AVAILABILITY_TOPIC;
  info.deviceIdentifier = DEVICE_IDENTIFIER;
  info.deviceName = "Sterownik pompy CO";
  info.manufacturer = "DIY";
  info.model = "ESP32-C6 CO Controller";
  info.swVersion = FW_VERSION;
  diag.begin(info);
  ha.begin(info);

  ccAddSystemEntries(diag);
  ccAddWifiEntries(diag, wifi);
  ccAddResetEntries(diag, nullptr);
  ccAddSelfDiagEntries(diag, selfDiag);
  ccAddMqttEntries(diag, mqtt);

  CcEntry e;
  e = CcEntry(); e.key = "supply_sensor"; e.name = "Czujnik zasilania CO"; e.icon = "mdi:thermometer";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%s", supplyStatus()); };
  diag.add(e);
  e = CcEntry(); e.key = "return_sensor"; e.name = "Czujnik powrotu CO"; e.icon = "mdi:thermometer";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%s", returnStatus()); };
  diag.add(e);
  e = CcEntry(); e.key = "supply_rom"; e.name = "Adres czujnika zasilania"; e.icon = "mdi:identifier";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%s", supplyRomText); };
  diag.add(e);
  e = CcEntry(); e.key = "idle_hours"; e.name = "Postoj pompy CO"; e.unit = "h"; e.icon = "mdi:timer-sand";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%lu", (unsigned long)(logic.idleSeconds() / 3600UL)); };
  diag.add(e);

  diag.setYield([]() { ccWatchdog.feed(); });
  diag.setAfterStates([]() { selfDiag.resetLoopWindow(); });
}

// =====================================================
// POLECENIA MQTT
// =====================================================
bool parseOnOff(uint8_t, const uint8_t* payload, unsigned int length, bool& on) {
  if (CcMqttSession::payloadEquals(payload, length, "ON")) { on = true; return true; }
  if (CcMqttSession::payloadEquals(payload, length, "OFF")) { on = false; return true; }
  return false;
}

void executeBool(uint8_t index, bool on) {
  if (index == 0) {   // reczne wlaczenie
    manualOverride = on;
    CC_LOG("[POMPA] Reczne wlaczenie: %s\n", on ? "ON" : "OFF");
    pubManual();
  }
}

void executeNumber(uint8_t index, float value) {
  if (index != 1) return;   // nastawa
  long tenths = lroundf(value * 10.0f);
  if (settings.set((uint8_t)kSetpoint, (int32_t)tenths, millis())) {
    CC_LOG("[NASTAWA] %ld.%ld C\n", tenths / 10, tenths % 10);
  } else {
    CC_LOG("[NASTAWA] Odrzucono wartosc poza zakresem %.2f\n", (double)value);
  }
  pubSetpoint();   // zawsze: potwierdza przyjeta wartosc albo cofa suwak w HA
}

void onSessionReady() {
  diag.publishStates(mqtt.publisher());
  lastDiagnosticTime = millis();
  CC_LOG("[MQTT] Sesja zsynchronizowana.\n");
}

// =====================================================
// STEROWANIE
// =====================================================
void controlStep(uint32_t now) {
  CoLogicInput in;
  bool supplyOk = supplyAssigned && ds.valid(supplyIdx);
  in.sensorFail = !supplyAssigned || ds.failed(supplyIdx);   // brak przypisanego czujnika = awaria
  in.haveTemp = supplyOk;
  in.tempTenths = supplyOk ? (int32_t)lroundf(ds.value(supplyIdx) * 10.0f) : 0;
  in.manual = manualOverride;
  in.setpointTenths = settings.get((uint8_t)kSetpoint);
  logic.update(now, in);

  bool on = logic.pumpOn();
  if (on != relayState) {
    digitalWrite(RELAY_PIN, on ? HIGH : LOW);
    relayState = on;
    CC_LOG("[POMPA] %s (%s)\n", on ? "ON" : "OFF", coReasonText(logic.reason()));
  }
  if (mqtt.ready() && (!reasonPublishedOnce || logic.reason() != lastPublishedReason)) pubPump();

  selfDiag.setAppFlag((uint8_t)flagSensorFail, in.sensorFail);
  selfDiag.setAppFlag((uint8_t)flagOverheat, logic.overheat());

  idleCounter.set(logic.idleSeconds());
}

void diagnostics(unsigned long now) {
  if (now - lastDiagnosticTime < DIAGNOSTIC_INTERVAL_MS) return;
  lastDiagnosticTime = now;
  CC_LOG("----- DIAGNOSTYKA CO %s -----\n", FW_VERSION);
  CC_LOG("Wolny heap: %u B | minimum: %u B | najwiekszy blok: %u B\n",
         (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  CC_LOG("Wi-Fi: %s | MQTT: %s | sesja: %s\n", wifi.connected() ? "OK" : "BRAK", client.connected() ? "OK" : "BRAK", mqtt.ready() ? "GOTOWA" : "NIEGOTOWA");
  CC_LOG("Pompa: %s (%s) | czujnik zasilania: %s | powrotu: %s | postoj: %lu h\n", relayState ? "ON" : "OFF",
         coReasonText(logic.reason()), supplyStatus(), returnStatus(), (unsigned long)(logic.idleSeconds() / 3600UL));
  if (mqtt.ready() && !diag.publishStates(mqtt.publisher())) CC_LOG("[MQTT] Niepelna publikacja diagnostyki.\n");
}

// =====================================================
// SETUP / LOOP
// =====================================================
void setup() {
  // Stan bezpieczny PIERWSZY: pompa OFF, dotyk nieaktywny, podswietlenie wlaczone.
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);
  pinMode(TFT_T_CS, OUTPUT);
  digitalWrite(TFT_T_CS, HIGH);
  pinMode(TFT_T_IRQ, INPUT_PULLUP);
  pinMode(TFT_LED, OUTPUT);
  digitalWrite(TFT_LED, HIGH);
  pinMode(PRESENCE_PIN, INPUT_PULLDOWN);   // niepodlaczony sensor = LOW (ekran i tak swieci, dopoki OUT nie da HIGH)
  presence.offDelayMs = BACKLIGHT_OFF_DELAY_MS;
  presence.begin(millis());

  ccSerialBegin(115200);
  delay(300);
  CC_LOG("\n========================================\n ESP32-C6 CO CONTROLLER %s (ControllerCore %s)\n========================================\n",
         FW_VERSION, CC_VERSION);

  CcReset::incrementBootCount("co", "boots");
  CC_LOG("[START] Powod resetu: %s | licznik startow: %lu | pompa OFF do pierwszego odczytu.\n",
         CcReset::reasonText(), (unsigned long)CcReset::bootCount());
  ccWatchdog.begin(WDT_TIMEOUT_MS);

  settings.begin("co", 10000);
  kSetpoint = settings.add("on_temp", SETPOINT_DEFAULT, SETPOINT_MIN, SETPOINT_MAX);
  settings.load();
  idleCounter.begin("co", "idle_s", 3600000UL);
  idleCounter.load();
  CC_LOG("[START] Nastawa: %ld.%ld C | postoj pompy: %lu h\n", (long)(settings.get(kSetpoint) / 10),
         (long)(settings.get(kSetpoint) % 10), (unsigned long)(idleCounter.get() / 3600UL));

  bus.begin(ONE_WIRE_PIN);
  ds.begin(bus);
  assignSupply();
  assignReturn();
  lastSupplyScan = millis();
  ccWatchdog.feed();

  logic.begin(CoLogicParams(), idleCounter.get(), millis());
  display.begin();   // blad wyswietlacza nie moze zatrzymac sterowania
  ccWatchdog.feed();

  CcWifiConfig wifiConfig;
  wifiConfig.ssid = WIFI_SSID;
  wifiConfig.password = WIFI_PASSWORD;
  wifi.begin(wifiConfig);

  CcOtaConfig otaConfig;
  otaConfig.hostname = OTA_HOSTNAME;
  otaConfig.password = OTA_PASSWORD;
  otaConfig.placeholderPassword = "ZMIEN_HASLO_OTA";
  ota.begin(otaConfig);

  CcSelfDiagConfig sd;
  sd.weakRssiDbm = SELFDIAG_WEAK_RSSI_DBM;
  selfDiag.begin(sd);
  flagSensorFail = selfDiag.addAppFlag("SENSOR_FAIL");
  flagOverheat = selfDiag.addAppFlag("OVERHEAT");

  setupDiagnostics();

  CcMqttConfig mc;
  mc.server = MQTT_SERVER;
  mc.port = MQTT_PORT;
  mc.clientId = MQTT_CLIENT_ID;
  mc.user = MQTT_USER;
  mc.password = MQTT_PASSWORD;
  mc.availabilityTopic = AVAILABILITY_TOPIC;
  mqtt.begin(mc);
  mqtt.addCommandTopic(CMD_MANUAL_TOPIC);                          // indeks 0: reczne wlaczenie (ON/OFF)
  mqtt.addCommandTopic(CMD_SETPOINT_TOPIC, CcCmdKind::Number);     // indeks 1: nastawa (liczba)
  extPoolTemp = mqtt.addExternalTopic("kolektor/aht/temp");        // odczyty basenu (tylko odczyt)
  extPoolHum = mqtt.addExternalTopic("kolektor/aht/humidity");
  extPoolPress = mqtt.addExternalTopic("kolektor/bmp/pressure");
  extPoolStatus = mqtt.addExternalTopic("kolektor/status");
  mqtt.onExternal(onExternalTopic);
  mqtt.onParse(parseOnOff);
  mqtt.onExecute(executeBool);
  mqtt.onExecuteNumber(executeNumber);
  mqtt.onSync(syncStates);
  mqtt.onDiscovery(publishDiscovery);
  mqtt.onSessionReady(onSessionReady);

  lastDiagnosticTime = millis();
  CC_LOG("[START] Inicjalizacja zakonczona.\n");
}

void loop() {
  selfDiag.beginLoop();
  uint32_t now = millis();

  wifi.loop(now);
  ota.loop();
  mqtt.loop(now, wifi.connected());

  // Sterowanie pompa: zawsze, rowniez bez Wi-Fi/MQTT.
  if (!supplyAssigned && now - lastSupplyScan >= SUPPLY_RESCAN_MS) {   // czujnik zasilania podlaczony pozniej
    lastSupplyScan = now;
    assignSupply();
    if (supplyAssigned) assignReturn();
  }
  ds.loop(now);
  if (supplyAssigned && !ds.failed(supplyIdx)) {
    if (ds.takeNewSample(supplyIdx)) supplyTrend.addSample(now, ds.value(supplyIdx));   // kazdy nowy wazny odczyt (ok. co 5 s)
  } else {
    supplyTrend.reset();   // brak czujnika lub awaria: brak trendu
  }
  controlStep(now);
  settings.loop(now);
  idleCounter.loop(now);

  {
    CoScreen sc;
    sc.poolTempValid = poolTemp.valid(now);   sc.poolTempC = (int32_t)lroundf(poolTemp.value());
    sc.poolHumValid = poolHum.valid(now);     sc.poolHumPct = (int32_t)lroundf(poolHum.value());
    sc.pressValid = poolPress.valid(now);     sc.pressHpa = (int32_t)lroundf(poolPress.value());
    sc.supplyValid = supplyAssigned && ds.valid(supplyIdx);
    sc.supplyTenths = sc.supplyValid ? (int32_t)lroundf(ds.value(supplyIdx) * 10.0f) : 0;
    sc.setpointTenths = settings.get((uint8_t)kSetpoint);
    sc.pumpOn = relayState;
    sc.trendDir = supplyTrendDir.update(supplyTrend.valid(), supplyTrend.perMin());   // kolor cyfr zasilania (z histereza)
    sc.ctrlOk = !selfDiag.active();   // czerwona ikona przy kazdym problemie (self-diagnostyka, SENSOR_FAIL, OVERHEAT)
    sc.wifiOk = wifi.connected();
    sc.mqttOk = mqtt.ready();
    display.update(now, sc);
  }
  updateStatusLed();
  {   // podswietlenie wg obecnosci (#54); nie wplywa na sterowanie pompa
    bool on = presence.update(now, digitalRead(PRESENCE_PIN) == HIGH);
    if (on != backlightOn) {
      backlightOn = on;
      digitalWrite(TFT_LED, on ? HIGH : LOW);
      CC_LOG("[EKRAN] Podswietlenie %s (obecnosc: %s)\n", on ? "WLACZONE" : "WYLACZONE", on ? "TAK" : "NIE");
    }
  }

  if (mqtt.ready()) {
    if (now - lastSensorPublish >= SENSOR_PUBLISH_MS) { lastSensorPublish = now; pubMeasurements(); }
    if (now - lastPumpPublish >= PUMP_PUBLISH_MS) pubPump();
  }
  diagnostics(now);

  selfDiag.reportRssi(millis(), wifi.rssi(), wifi.connected());

  selfDiag.endLoop(ota.spentMs());
  ccServiceProblemFlag(diag, selfDiag, mqtt.publisher(), mqtt.ready());
  ccWatchdog.feed();
  delay(5);
}
