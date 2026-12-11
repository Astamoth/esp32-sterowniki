// =====================================================
// ESP32-C6 CO CONTROLLER 1.5R  (sterownik pompy obiegowej CO, kuchnia kaflowa z plaszczem wodnym)
// =====================================================
// Plytka: nanoESP32-C6 v1.0. Biblioteki: ControllerCore 1.7.0, PubSubClient, LovyanGFX 1.3.0.
// Arduino IDE (Narzedzia): Plytka "ESP32C6 Dev Module", USB CDC On Boot: Enabled,
//   Partition Scheme: wybierz schemat z OTA i ok. 1,9 MB na aplikacje (np. "Minimal SPIFFS (1.9MB APP with OTA...)"),
//   bo firmware z LovyanGFX i Wi-Fi jest wiekszy od domyslnej partycji.
// Wymaga biblioteki CcSecrets (wspolny plik z haslami: Dokumenty/Arduino/libraries/CcSecrets/src/CcSecrets.h).
//
// 1.5R: ControllerCore 1.7.0; stan pompy publikowany co PUMP_PUBLISH_MS liczone od millis() (#71).
// 1.4R (#27, #63): ControllerCore 1.6.0 (CcApp, wspolny schemat). Tematy: stan co/<klucz>, polecenie co/<klucz>/set,
//   diagnostyka co/diagnostics/<klucz>; unique_id esp32_co_<klucz>. Zmienione: co/pompa_reczne (bylo co/state/reczne,
//   co/cmd/reczne), co/nastawa (co/state/nastawa, co/cmd/nastawa), co/pompa_powod (co/pompa/powod). Konsola: Serial albo co/konsola.
// EKRAN (1.1R): odczyty z basenu przez MQTT (od 1.4R tylko odczyt tematow basen/temp_powietrza, basen/wilgotnosc, basen/cisnienie i basen/status):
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

constexpr const char* FW_VERSION = "1.5R";

// WEAK_WIFI (ControllerCore 1.4): RSSI ponizej tej wartosci przez 5 min = "Problem sterownika" (0 = wylaczone).
constexpr int16_t SELFDIAG_WEAK_RSSI_DBM = -80;

// ===================================================================
// WIFI / MQTT / OTA
// ===================================================================
// Dane dostepowe z biblioteki CcSecrets (wspolny plik z haslami dla wszystkich kontrolerow, zob. templates/CcSecrets w repozytorium).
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
// Prefiks tematow i identyfikatorow (#63): stan co/<klucz>, dostepnosc co/status, unique_id esp32_co_<klucz>.
const char* DEVICE_PREFIX = "co";
const char* DEVICE_NAME = "Sterownik pompy CO";
const char* DEVICE_MODEL = "nanoESP32-C6 · pompa obiegowa CO, ekran";
const char* OTA_HOSTNAME = "co-pompa";
const char* MQTT_CLIENT_ID = "ESP32_CO";

// ---------------- GPIO (nanoESP32-C6) ----------------
constexpr uint8_t RELAY_PIN   = 0;    // HIGH = pompa ON (styk NO: reset/brak zasilania = OFF)
constexpr uint8_t ONE_WIRE_PIN = 2;   // DS18B20
constexpr uint8_t TFT_SCK = 21, TFT_MOSI = 19, TFT_CS = 18, TFT_DC = 22, TFT_RST = 23;
constexpr uint8_t TFT_LED = 1;        // podswietlenie (wprost na wyprowadzenie LED wyswietlacza); HIGH = wlaczone
constexpr uint8_t PRESENCE_PIN = 6;   // LD2410B, wyjscie OUT (3,3 V, HIGH = obecnosc); pin 1 sensora (ticket #54)
constexpr uint32_t BACKLIGHT_OFF_DELAY_MS = 10000UL;   // brak obecnosci przez tyle = podswietlenie wylaczone
constexpr uint8_t TFT_T_CS = 10;      // dotyk nieaktywny: HIGH
constexpr uint8_t TFT_T_IRQ = 11;

// ---------------- KLUCZE ENCJI (1.4R, #63): stan co/<klucz>, polecenie co/<klucz>/set ----------------
const char* K_MANUAL   = "pompa_reczne";      // switch (polecenie ON/OFF)
const char* K_SETPOINT = "nastawa";           // number (polecenie liczbowe)
const char* K_SUPPLY   = "temp_zasilanie";
const char* K_RETURN   = "temp_powrot";
const char* K_DELTA    = "delta_t";
const char* K_TREND    = "trend_zasilania";   // C/min; "None" = brak trendu (ticket #52)
const char* K_PUMP     = "pompa_powod";
int cmdManual = -1, cmdSetpoint = -1;         // indeksy tematow polecen (z app.addCommand)

// Odczyty z basenu (tylko do wyswietlania): tematy sterownika basenu 5.6R (#63).
const char* POOL_TEMP_TOPIC   = "basen/temp_powietrza";
const char* POOL_HUM_TOPIC    = "basen/wilgotnosc";
const char* POOL_PRESS_TOPIC  = "basen/cisnienie";
const char* POOL_STATUS_TOPIC = "basen/status";

// ---------------- PARAMETRY ----------------
constexpr uint32_t WDT_TIMEOUT_MS = 15000UL;
constexpr uint32_t SENSOR_PUBLISH_MS = 5000UL;                 // publikacja pomiarow (co probke)
constexpr uint32_t PUMP_PUBLISH_MS = 60000UL;                  // cykliczna publikacja stanu pompy
// Diagnostyka do HA i log co 5 min: CcApp (CcAppConfig::diagnosticsIntervalMs).
constexpr uint32_t SUPPLY_RESCAN_MS = 30000UL;                 // ponawianie przypisania czujnika zasilania
constexpr int32_t SETPOINT_DEFAULT = 300, SETPOINT_MIN = 200, SETPOINT_MAX = 400;   // 0,1 C

// Progi self-diagnostyki (poczatkowe dla C6; po kilku dniach dostroj do wykresow heap z HA).

// ---------------- OBIEKTY ----------------
CcApp app;                      // 1.4R (#27): Wi-Fi, OTA, self-diagnostyka, diagnostyka, discovery, sesja MQTT, konsola
CcMqttSession& mqtt = app.mqtt;
CcWifi& wifi = app.wifi;
CcSelfDiag& selfDiag = app.selfDiag;
CcDiagnostics& diag = app.diag;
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

uint32_t lastSensorPublish = 0, lastPumpPublish = 0, lastSupplyScan = 0;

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
// PUBLIKACJA MQTT (CcApp: co/<klucz>, retained, brak wartosci = None)
// =====================================================
bool pubSetpoint() { return app.publishFloat(K_SETPOINT, settings.get(kSetpoint) / 10.0f, true, 1); }
bool pubManual() { return app.publishOnOff(K_MANUAL, manualOverride); }
bool pubPump() {
  bool ok = app.publishText(K_PUMP, coReasonText(logic.reason()));
  if (ok) { lastPublishedReason = logic.reason(); reasonPublishedOnce = true; lastPumpPublish = millis(); }
  return ok;
}
bool pubMeasurements() {
  bool sv = supplyAssigned && ds.valid(supplyIdx);
  float s = sv ? ds.value(supplyIdx) : 0;
  bool ok = app.publishFloat(K_SUPPLY, s, sv, 1);
  ok &= app.publishFloat(K_TREND, supplyTrend.perMin(), supplyTrend.valid(), 2);
  if (returnPresent) {
    bool rv = ds.valid(returnIdx);
    float r = rv ? ds.value(returnIdx) : 0;
    ok &= app.publishFloat(K_RETURN, r, rv, 1);
    ok &= app.publishFloat(K_DELTA, s - r, sv && rv, 1);
  }
  return ok;
}
bool syncStates() {
  return pubManual() && pubSetpoint() && pubPump() && pubMeasurements();
}

// =====================================================
// DISCOVERY (1.4R, #63: homeassistant/<typ>/co/<klucz>/config; diagnostyke biblioteki CcApp publikuje po tych encjach)
// =====================================================
bool publishDiscovery() {
  bool ok = true;
  CcHaEntity e;

  e = CcHaDiscovery::entity("switch", K_MANUAL, "Pompa CO ręczne włączenie", true);
  e.payloadOn = "ON"; e.payloadOff = "OFF"; e.stateOn = "ON"; e.stateOff = "OFF"; e.icon = "mdi:pump";
  ok &= app.publishEntity(e);

  e = CcHaDiscovery::entity("number", K_SETPOINT, "Temperatura załączania pompy CO", true);
  e.unit = "°C"; e.deviceClass = "temperature"; e.mode = "box"; e.icon = "mdi:thermometer-chevron-up";
  e.hasRange = true; e.minValue = SETPOINT_MIN / 10.0f; e.maxValue = SETPOINT_MAX / 10.0f; e.step = 0.1f;
  ok &= app.publishEntity(e);

  ok &= app.publishEntity(CcHaDiscovery::measurement(K_SUPPLY, "Temperatura zasilania CO", "temperature", "°C", 1));

  e = CcHaDiscovery::measurement(K_TREND, "Trend temperatury zasilania CO", nullptr, "°C/min", 2);
  e.icon = "mdi:chart-line-variant";
  ok &= app.publishEntity(e);

  if (returnPresent) {   // zaslepka: bez czujnika powrotu nie tworzymy encji powrotu i DeltaT
    ok &= app.publishEntity(CcHaDiscovery::measurement(K_RETURN, "Temperatura powrotu CO", "temperature", "°C", 1));
    e = CcHaDiscovery::measurement(K_DELTA, "Różnica temperatur zasilanie-powrót", nullptr, "K", 1);
    e.icon = "mdi:thermometer-lines";
    ok &= app.publishEntity(e);
  }

  e = CcHaDiscovery::entity("sensor", K_PUMP, "Stan i powód pracy pompy CO");
  e.entityCategory = "diagnostic"; e.icon = "mdi:pump";
  ok &= app.publishEntity(e);
  return ok;
}

// Encje diagnostyczne projektu (biblioteczne dodaje CcApp).
void setupDiagnostics() {
  CcEntry e;
  e = CcEntry(); e.key = "czujnik_zasilania"; e.name = "Czujnik zasilania CO"; e.icon = "mdi:thermometer";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%s", supplyStatus()); };
  diag.add(e);
  e = CcEntry(); e.key = "czujnik_powrotu"; e.name = "Czujnik powrotu CO"; e.icon = "mdi:thermometer";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%s", returnStatus()); };
  diag.add(e);
  e = CcEntry(); e.key = "adres_czujnika_zasilania"; e.name = "Adres czujnika zasilania"; e.icon = "mdi:identifier";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%s", supplyRomText); };
  diag.add(e);
  e = CcEntry(); e.key = "postoj_pompy"; e.name = "Postój pompy CO"; e.unit = "h"; e.icon = "mdi:timer-sand";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%lu", (unsigned long)(logic.idleSeconds() / 3600UL)); };
  diag.add(e);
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
  if ((int)index == cmdManual) {   // reczne wlaczenie
    manualOverride = on;
    CC_LOG("[POMPA] Reczne wlaczenie: %s\n", on ? "ON" : "OFF");
    pubManual();
  }
}

void executeNumber(uint8_t index, float value) {
  if ((int)index != cmdSetpoint) return;   // nastawa
  long tenths = lroundf(value * 10.0f);
  if (settings.set((uint8_t)kSetpoint, (int32_t)tenths, millis())) {
    CC_LOG("[NASTAWA] %ld.%ld C\n", tenths / 10, tenths % 10);
  } else {
    CC_LOG("[NASTAWA] Odrzucono wartosc poza zakresem %.2f\n", (double)value);
  }
  pubSetpoint();   // zawsze: potwierdza przyjeta wartosc albo cofa suwak w HA
}

void onSessionReady() {   // diagnostyke HA publikuje CcApp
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

// Log szeregowy co 5 min (CcApp wywoluje przed publikacja diagnostyki do HA).
void logDiagnostics() {
  CC_LOG("----- DIAGNOSTYKA CO %s -----\n", FW_VERSION);
  CC_LOG("Wolny heap: %u B | minimum: %u B | najwiekszy blok: %u B\n",
         (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  CC_LOG("Wi-Fi: %s | MQTT: %s | sesja: %s\n", wifi.connected() ? "OK" : "BRAK", mqtt.connected() ? "OK" : "BRAK", mqtt.ready() ? "GOTOWA" : "NIEGOTOWA");
  CC_LOG("Pompa: %s (%s) | czujnik zasilania: %s | powrotu: %s | postoj: %lu h\n", relayState ? "ON" : "OFF",
         coReasonText(logic.reason()), supplyStatus(), returnStatus(), (unsigned long)(logic.idleSeconds() / 3600UL));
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

  // Konfiguracja ControllerCore (CcApp, #27). Licznik startow w przestrzeni NVS "co"/"boots" (jak od 1.0R).
  CcAppConfig cfg;
  cfg.prefix = DEVICE_PREFIX;
  cfg.deviceName = DEVICE_NAME;
  cfg.model = DEVICE_MODEL;
  cfg.swVersion = FW_VERSION;
  cfg.bootNamespace = "co";
  cfg.bootKey = "boots";
  cfg.watchdogMs = WDT_TIMEOUT_MS;
  cfg.wifi.ssid = WIFI_SSID;
  cfg.wifi.password = WIFI_PASSWORD;
  cfg.ota.hostname = OTA_HOSTNAME;
  cfg.ota.password = OTA_PASSWORD;
  cfg.selfDiag.weakRssiDbm = SELFDIAG_WEAK_RSSI_DBM;
  cfg.mqtt.server = MQTT_SERVER;
  cfg.mqtt.port = MQTT_PORT;
  cfg.mqtt.clientId = MQTT_CLIENT_ID;
  cfg.mqtt.user = MQTT_USER;
  cfg.mqtt.password = MQTT_PASSWORD;

  app.beginBoot(cfg);   // licznik startow (log z powodem resetu) i watchdog
  CC_LOG("[START] Pompa OFF do pierwszego odczytu.\n");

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

  // Moduly ControllerCore: Wi-Fi, OTA, self-diagnostyka, diagnostyka, discovery, sesja MQTT, konsola.
  app.begin(cfg);
  flagSensorFail = selfDiag.addAppFlag("SENSOR_FAIL");
  flagOverheat = selfDiag.addAppFlag("OVERHEAT");
  setupDiagnostics();
  cmdManual = app.addCommand(K_MANUAL);                          // co/pompa_reczne/set (ON/OFF)
  cmdSetpoint = app.addCommand(K_SETPOINT, CcCmdKind::Number);   // co/nastawa/set (liczba)
  extPoolTemp = mqtt.addExternalTopic(POOL_TEMP_TOPIC);          // odczyty basenu (tylko odczyt)
  extPoolHum = mqtt.addExternalTopic(POOL_HUM_TOPIC);
  extPoolPress = mqtt.addExternalTopic(POOL_PRESS_TOPIC);
  extPoolStatus = mqtt.addExternalTopic(POOL_STATUS_TOPIC);
  mqtt.onExternal(onExternalTopic);
  mqtt.onParse(parseOnOff);
  mqtt.onExecute(executeBool);
  mqtt.onExecuteNumber(executeNumber);
  mqtt.onSync(syncStates);
  app.onDiscovery(publishDiscovery);
  app.onSessionReady(onSessionReady);
  app.onDiagnosticsLog(logDiagnostics);

  CC_LOG("[START] Inicjalizacja zakonczona.\n");
}

void loop() {
  // Self-diagnostyka, Wi-Fi, OTA, sesja MQTT i konsola.
  uint32_t now = app.loopBegin();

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
    if (millis() - lastPumpPublish >= PUMP_PUBLISH_MS) pubPump();   // millis(): pubPump() w synchronizacji ustawia czas pozniejszy niz now (#71)
  }

  // Diagnostyka co 5 min, RSSI, koniec pomiaru petli (bez OTA), "Problem sterownika", watchdog.
  app.loopEnd();
  delay(5);
}
