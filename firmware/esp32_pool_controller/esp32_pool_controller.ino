#include <ControllerCore.h>   // biblioteka ControllerCore >= 1.7.0 (5.8R)
#include <WiFi.h>
#include <PubSubClient.h>
#include <Adafruit_AHTX0.h>
#include <Adafruit_BMP280.h>
#include <Wire.h>
#include <math.h>
#include <ctype.h>
#include "PoolSolarLogic.h"   // automatyka pompy obiegowej (ticket #57), testy: tests/pool_solar_logic

// =====================================================
// ESP32 POOL CONTROLLER 5.8R
// Wymaga ControllerCore 1.7.0: fasada CcApp (licznik startow, watchdog, Wi-Fi, OTA, self-diagnostyka, diagnostyka HA,
// discovery, sesja MQTT, konsola) i wspolny schemat tematow (#27, #63).
// Platforma docelowa: ESP32-WROOM-32U, Arduino-ESP32 3.x
// Przekazniki pomp: aktywne HIGH (HIGH=ON, LOW=OFF).
//
// Zachowanie pomp po resecie:
//  - POWERON / reset przyciskiem EN: pompy OFF.
//  - WDT / PANIC / BROWNOUT / SOFTWARE (np. OTA): powrot do ostatniego stanu (pamiec RTC).
//  - 3 awaryjne restarty bez 10 min stabilnej pracy: pompy OFF.
// 5.8R (#92): prog startu naslonecznienia, kalibracja panelu PV, minimalny zysk dT i czas przeplukania ustawiane w HA
//   (number w kategorii config, NVS "pool", zapis 10 s po zmianie; domyslnie dotychczasowe stale). Zmiana dziala od razu,
//   bez zmiany stanu automatyki (PoolSolarLogic::setParams). Progi czujnika deszczu jako stale RAIN_ON_PCT / RAIN_OFF_PCT.
// 5.7R (#75): czasy w uint32_t (bez zmiany dzialania na ESP32), logi przez CC_LOG, bez nadmiarowych sprawdzen MQTT.
// 5.7R (#78): awaria DS18B20, AHT20, BMP280 lub INA219 = SENSOR_FAIL ("Problem sterownika"); przy bledzie odczytu DS18B20
//   temperatura nie jest publikowana (HA zostaje z ostatnim dobrym odczytem), od 3. bledu None.
// 5.7R (#82): poprawki z przegladu wydania: komentarz WEAK_WIFI (D-2); wspolna obsluga bledu odczytu I2C (R-3);
//   przy bledzie odczytu AHT20, BMP280 i INA219 brak publikacji jak dla DS18B20, od 3. bledu None (D-1);
//   regula "blad odczytu DS18B20 = bez publikacji" z CcDs18b20::stale() (R-2).
// 5.7R (#85): "Pompy po ostatnim resecie" jako encja diagnostyczna (mowi o resecie sterownika, nie o swiecie);
//   temat i unique_id bez zmian.
// 5.6R (#63): NOWY SCHEMAT tematow i encji (prefiks "basen" zamiast "kolektor"): stan basen/<klucz>, polecenie
// basen/<klucz>/set, diagnostyka basen/diagnostics/<klucz>, dostepnosc basen/status, unique_id esp32_basen_<klucz>.
// Nowe urzadzenie w HA ("Sterownik basenu"); stare encje i urzadzenie usun recznie (MQTT Explorer / HA).
// Mapowanie starych tematow: README sterownika basenu. Konsola: Serial albo basen/konsola (encje, usun <typ> <klucz>).
// 5.5R (ticket #13): DS18B20 przez CcDs18b20 z ControllerCore (biblioteki OneWire i DallasTemperature nie sa juz potrzebne);
// pojedynczy blad odczytu nie kasuje temperatury (do 2 kolejnych bledow zostaje ostatnia wartosc).
// 5.5R (ticket #57): fotorezystor (GPIO 35) i encja "Natezenie swiatla" usuniete.
// 5.5R (ticket #57): automatyka pompy obiegowej w sterowniku: start od naslonecznienia (panel PV + INA219 na I2C),
// po przeplukaniu kontynuacja od dT za-przed kolektorem, blokada ponownego startu 10/20/40 min (tylko RAM).
// Tryb pracy auto / reczne ON / reczne OFF (select w HA, po resecie zawsze auto). Przelacznik "Pompa Obiegowa"
// i temat kolektor/cmd/obiegowa usuniete; czy pompa pracuje, widac w stanie automatyki. Automatyka dziala bez Wi-Fi i MQTT.
// =====================================================

constexpr const char* FW_VERSION = "5.8R";

// WEAK_WIFI: prog RSSI z ControllerCore (domyslnie -80 dBm od 1.7.0, CcSelfDiagConfig::weakRssiDbm); szkic go nie ustawia.

// ===================================================================
// WIFI / MQTT / OTA - dane z biblioteki CcSecrets (wspolne dla wszystkich kontrolerow)
// ===================================================================
// Plik z haslami jest TYLKO na komputerze: Dokumenty/Arduino/libraries/CcSecrets/ (szablon: templates/CcSecrets w repozytorium).
// Include jest bezwarunkowy: gdy biblioteki brakuje, kompilacja konczy sie bledem zamiast po cichu uzyc pustych danych.
#include <CcSecrets.h>
#include <CcSecretsConfig.h>   // ccConfigFromSecrets(cfg): Wi-Fi, MQTT, haslo OTA (ControllerCore 1.7.0)

// ===================================================================
// IDENTYFIKATORY URZADZENIA (inne w kazdym kontrolerze)
// ===================================================================
// Prefiks tematow i identyfikatorow (#63): stan basen/<klucz>, dostepnosc basen/status, unique_id esp32_basen_<klucz>.
const char* DEVICE_PREFIX = "basen";
const char* DEVICE_NAME = "Sterownik basenu";
const char* DEVICE_MODEL = "ESP32-WROOM-32U · pompy basenu i kolektora, pogoda";
const char* OTA_HOSTNAME = "kolektor-basen";   // nazwa w Arduino IDE (Narzedzia > Port > sieciowe)
const char* MQTT_CLIENT_ID = "ESP32_Kolektor"; // bez zmian (moze byc uzyty w ACL brokera)

// ---------------- GPIO ----------------
constexpr uint8_t ONE_WIRE_BUS   = 4;
constexpr uint8_t RELAY_PIASKOWA = 25; // HIGH=ON
constexpr uint8_t RELAY_OBIEGOWA = 26; // HIGH=ON
constexpr uint8_t RAIN_DIGITAL   = 32; // Odczyt diagnostyczny; logika procentowa jak v3.1
constexpr uint8_t RAIN_ANALOG    = 34;
// GPIO 35 (dawny fotorezystor) wolny od 5.5R: naslonecznienie mierzy panel PV (ticket #57).
constexpr uint8_t I2C_SDA_PIN    = 21;
constexpr uint8_t I2C_SCL_PIN    = 22;

// ---------------- AUTOMATYKA POMPY OBIEGOWEJ (ticket #57) ----------------
constexpr uint8_t INA219_ADDR = 0x40;                       // panel PV w zwarciu na boczniku 0,1 Ohm modulu INA219
// Ustawienia z HA (#92): wartosc domyslna (dawna stala), zakres; NVS "pool". Kalibracja PV = prad zwarcia panelu przy
// 1000 W/m2 (naslonecznienie = prad * 1000 / kalibracja). Dolny prog 150: flaga "slonce" gasnie najnizej przy 50 W/m2.
constexpr int32_t CFG_SUN_DEFAULT_WM2 = 300, CFG_SUN_MIN_WM2 = 150, CFG_SUN_MAX_WM2 = 800;           // prog startu
constexpr int32_t CFG_PV_DEFAULT_MA = 115, CFG_PV_MIN_MA = 50, CFG_PV_MAX_MA = 300;                  // kalibracja PV
constexpr int32_t CFG_DT_DEFAULT_TENTHS = 5, CFG_DT_MIN_TENTHS = 2, CFG_DT_MAX_TENTHS = 30;          // min. zysk za-przed, 0,1 K
constexpr int32_t CFG_FLUSH_DEFAULT_MIN = 3, CFG_FLUSH_MIN_MIN = 1, CFG_FLUSH_MAX_MIN = 10;          // przeplukanie (dT ignorowane)
constexpr int32_t SUN_HYST_WM2 = 100;                       // flaga "slonce" gasnie ponizej progu - 100 W/m2 (strefa martwa)
constexpr uint32_t SUN_CONFIRM_MS = 2UL * 60UL * 1000UL;    // prog musi byc spelniony nieprzerwanie tyle czasu
constexpr uint32_t DT_STOP_CONFIRM_MS = 3UL * 60UL * 1000UL; // zysk ponizej minimum tyle czasu = stop
constexpr uint32_t GOOD_RUN_MS = 20UL * 60UL * 1000UL;      // praca z zyskiem tyle czasu zeruje licznik blokad
constexpr uint32_t LOCKOUT1_MS = 10UL * 60UL * 1000UL;      // blokady po kolejnych nieudanych startach
constexpr uint32_t LOCKOUT2_MS = 20UL * 60UL * 1000UL;
constexpr uint32_t LOCKOUT3_MS = 40UL * 60UL * 1000UL;

// ---------------- POMPY ----------------
bool pumpSandState = false;
bool pumpCirculationState = false;
const char* pumpRestoreInfo = "POWER_OFF"; // co zrobiono z pompami po starcie (encja pump_restore)
constexpr uint32_t PUMP_RESTORE_STAGGER_MS = 2500UL; // odstep miedzy rozruchem pomp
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

const uint8_t czujnikPrzedKolektorem[8] = { 0x28, 0x4F, 0x47, 0xB2, 0x00, 0x00, 0x00, 0x61 };
const uint8_t czujnikZaKolektorem[8]   = { 0x28, 0xC8, 0x44, 0x77, 0xB0, 0x24, 0x06, 0x63 };

bool ahtAvailable = false;
bool bmpAvailable = false;
bool dsBeforeAvailable = false;
int flagSensorFail = -1;          // #78: awaria ktoregokolwiek czujnika -> SENSOR_FAIL ("Problem sterownika"), bez wplywu na sterowanie
char sensorFailText[48] = "";    // #78: ostatnio zgloszona lista (log tylko przy zmianie)
bool dsAfterAvailable = false;

float tempBefore = NAN;
float tempAfter = NAN;
float airTemperature = NAN;
float airHumidity = NAN;
float pressureHPa = NAN;
int rainPercent = -1;
bool rainDetected = false;
bool rainStateInitialized = false;

// Czujnik deszczu (#92): histereza stanu "deszcz" w % odczytu analogowego; wlasciwosc czujnika, bez encji w HA.
// Deszcz tylko informuje (HA), nie wplywa na pompy.
constexpr int RAIN_ON_PCT = 7;    // powyzej: deszcz
constexpr int RAIN_OFF_PCT = 5;   // ponizej: brak deszczu; po starcie stan od tego progu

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
CcApp app;                      // 5.6R (#27): Wi-Fi, OTA, self-diagnostyka, diagnostyka, discovery, sesja MQTT, konsola
CcMqttSession& mqtt = app.mqtt;
CcWifi& wifi = app.wifi;
CcSelfDiag& selfDiag = app.selfDiag;
CcDiagnostics& diag = app.diag;
CcSettings settings;      // #92: ustawienia automatyki z HA (NVS "pool")
int sSun = -1, sPv = -1, sDt = -1, sFlush = -1;   // indeksy w settings
CcRtcState rtc;           // w polu value() przechowujemy maske pomp (bit0 = piaskowa, bit1 = obiegowa)

// ---------------- INTERWALY ----------------
constexpr uint32_t WDT_TIMEOUT_MS = 15000UL;
constexpr uint32_t SENSOR_INTERVAL_MS = 15000UL;
constexpr uint32_t DS_CONVERSION_WAIT_MS = 800UL;     // konwersja 12-bit: maks. 750 ms
constexpr uint8_t DS_FAIL_LIMIT = 3;                  // tyle kolejnych bledow = czujnik niedostepny (wczesniej trzymana ostatnia wartosc)
constexpr uint32_t SENSOR_INIT_RETRY_INTERVAL_MS = 60000UL;
// Diagnostyka do HA i log co 5 min: CcApp (CcAppConfig::diagnosticsIntervalMs).

uint32_t lastSensorCycle = 0;
uint32_t lastSensorInitRetry = 0;

// ---------------- SELF-DIAGNOSTYKA: PROGI (dobrane z wykresow HA, 22-26.11.2026) ----------------
// Dane z pracy 5.1R: wolny heap ok. 204 kB, minimum od startu 158 kB (kroki w dol tylko w pierwszych ok. 1,5 doby, potem
// stale), najwiekszy blok ok. 110 kB (stale), petla ok. 47 ms, wyskoki do ok. 90-142 ms.
// Prog petli: nie nizej niz ok. 4 s, bo nieudane polaczenie z brokerem MQTT blokuje petle do ok. 3 s (limit polaczenia
// TCP); WDT = 15 s, wiec 4 s jest nadal ponizej 1/3 WDT.

// ---------------- KLUCZE ENCJI (5.6R, #63): stan basen/<klucz>, polecenie basen/<klucz>/set ----------------
const char* K_SAND = "pompa_piaskowa";         // switch (polecenie ON/OFF)
const char* K_CIRC = "pompa_obiegowa";         // binary_sensor: czy pompa obiegowa pracuje
const char* K_MODE = "tryb_obiegowej";         // select (polecenie tekstowe)
const char* K_SOLAR = "automatyka_stan";
const char* K_LOCKOUT = "automatyka_blokada";
const char* K_IRRADIANCE = "naslonecznienie";
const char* K_PV_CURRENT = "pv_prad";
const char* K_DT = "zysk_dt";
const char* K_TEMP_BEFORE = "temp_przed";
const char* K_TEMP_AFTER = "temp_za";
const char* K_RAIN = "deszcz";                 // binary_sensor
const char* K_RAIN_PCT = "deszcz_procent";
const char* K_AIR_TEMP = "temp_powietrza";     // tez na ekranie sterownika CO
const char* K_AIR_HUM = "wilgotnosc";          // tez na ekranie sterownika CO
const char* K_PRESSURE = "cisnienie";          // tez na ekranie sterownika CO
const char* K_CFG_SUN = "prog_slonca";         // number config (#92)
const char* K_CFG_PV = "kalibracja_pv";        // number config (#92)
const char* K_CFG_DT = "min_zysk_dt";          // number config (#92), K z krokiem 0,1
const char* K_CFG_FLUSH = "czas_przeplukania"; // number config (#92)
int cmdSand = -1, cmdMode = -1;                // indeksy tematow polecen (z app.addCommand)
int cmdSun = -1, cmdPv = -1, cmdDt = -1, cmdFlush = -1;

// =====================================================
// PUBLIKACJA MQTT – retained state (CcApp: basen/<klucz>, brak wartosci = None)
// =====================================================
bool publishPumpStates() {
  bool a = app.publishOnOff(K_SAND, pumpSandState);
  bool b = app.publishOnOff(K_CIRC, pumpCirculationState);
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
    CC_LOG("[POMPA] Piaskowa: %s\n", turnOn ? "ON" : "OFF");
    if (publishState) app.publishOnOff(K_SAND, turnOn);
  } else if (pump == 1) {
    digitalWrite(RELAY_OBIEGOWA, turnOn ? HIGH : LOW);
    pumpCirculationState = turnOn;
    savePumpsToRtc();
    CC_LOG("[POMPA] Obiegowa: %s\n", turnOn ? "ON" : "OFF");
    if (publishState) app.publishOnOff(K_CIRC, turnOn);
  }
}

// Decyzja o pompach po starcie; rtc.begin() juz ja podjelo na podstawie powodu resetu.
void restorePumpsAfterReset() {
  switch (rtc.decision()) {
    case CcRestoreDecision::ColdStart:
      pumpRestoreInfo = "POWER_OFF";
      CC_LOG("[START] Zasilanie/reset reczny: pompy zostaja OFF.\n");
      return;
    case CcRestoreDecision::InvalidRtc:
      pumpRestoreInfo = "RTC_INVALID_OFF";
      CC_LOG("[START] Brak poprawnych danych RTC: pompy zostaja OFF.\n");
      return;
    case CcRestoreDecision::CrashLoop:
      pumpRestoreInfo = "CRASH_LOOP_OFF";
      CC_LOG("[START] %u awaryjne restarty z rzedu: pompy zostaja OFF.\n", (unsigned)rtc.unexpectedResets());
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
  CC_LOG("[START] Przywracanie pomp po resecie (%s), maska=%u.\n", CcReset::reasonText(), (unsigned)mask);
  if (mask & 1) setPump(0, true, false);
  if ((mask & 1) && (mask & 2)) delay(PUMP_RESTORE_STAGGER_MS); // ogranicz prad rozruchowy
  if (mask & 2) setPump(1, true, false);
}

// =====================================================
// AUTOMATYKA POMPY OBIEGOWEJ (ticket #57) - logika w PoolSolarLogic.h, tu tylko wejscia/wyjscia
// =====================================================
SolarParams solarParams() {
  SolarParams p;
  p.sunStartWm2 = settings.get((uint8_t)sSun);
  p.sunHystWm2 = SUN_HYST_WM2;
  p.sunConfirmMs = SUN_CONFIRM_MS;
  p.flushMs = (uint32_t)settings.get((uint8_t)sFlush) * 60000UL;
  p.dtMinTenths = settings.get((uint8_t)sDt);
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
  uint32_t lockMin = lockoutMinutes();
  bool ok = app.publishText(K_MODE, solarModeText(solar.mode()));
  ok &= app.publishText(K_SOLAR, solarStateText(solar.state()));
  ok &= app.publishInt(K_LOCKOUT, (long)lockMin);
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
    CC_LOG("[AUTO] Pompa obiegowa -> %s (%s)\n", solar.pumpOn() ? "ON" : "OFF", solarStateText(solar.state()));
    setPump(1, solar.pumpOn(), true);
  }
  if (solar.state() != lastPublishedSolarState || solar.mode() != lastPublishedMode ||
      lockoutMinutes() != lastPublishedLockoutMin) {
    solarPublishPending = true;
  }
}

// Wywolywane w kazdym obiegu loop(), rowniez bez Wi-Fi/MQTT.
void updateSolar(uint32_t now) {
  SolarInput in;
  in.havePv = pvAvailable && pvValid;
  in.wm2 = irradianceWm2;
  in.haveDt = dsBeforeAvailable && dsAfterAvailable && isfinite(tempBefore) && isfinite(tempAfter);
  in.dtTenths = in.haveDt ? (int32_t)lroundf((tempAfter - tempBefore) * 10.0f) : 0;
  solar.update(now, in);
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
// Jedyny temat ON/OFF to pompa piaskowa. Pompa obiegowa od 5.5R tylko przez tryb (select).
void executePumpCommand(uint8_t index, bool on) {
  if ((int)index == cmdSand) setPump(0, on, true);
}

// Polecenie trybu z encji HA: "auto" / "reczne ON" / "reczne OFF".
void executeModeCommand(uint8_t index, const char* text) {
  if ((int)index != cmdMode) return;
  SolarMode m;
  if (strcmp(text, solarModeText(SolarMode::Auto)) == 0) m = SolarMode::Auto;
  else if (strcmp(text, solarModeText(SolarMode::ManualOn)) == 0) m = SolarMode::ManualOn;
  else if (strcmp(text, solarModeText(SolarMode::ManualOff)) == 0) m = SolarMode::ManualOff;
  else {
    CC_LOG("[AUTO] Nieznany tryb: %s\n", text);
    solarPublishPending = true;   // HA dostanie z powrotem obecny tryb
    return;
  }
  solar.setMode(m, pumpCirculationState, millis());
  CC_LOG("[AUTO] Tryb: %s\n", solarModeText(m));
  applySolarDecision();
}

// =====================================================
// USTAWIENIA AUTOMATYKI Z HA (#92)
// =====================================================
void logSettings() {
  CC_LOG("[USTAWIENIA] Prog startu %ld W/m2 | kalibracja PV %ld mA | min. zysk dT %ld.%ld K | przeplukanie %ld min\n",
         (long)settings.get((uint8_t)sSun), (long)settings.get((uint8_t)sPv), (long)(settings.get((uint8_t)sDt) / 10),
         (long)(settings.get((uint8_t)sDt) % 10), (long)settings.get((uint8_t)sFlush));
}

bool publishSetting(int s) {
  if (s == sSun) return app.publishInt(K_CFG_SUN, settings.get((uint8_t)sSun));
  if (s == sPv) return app.publishInt(K_CFG_PV, settings.get((uint8_t)sPv));
  if (s == sDt) return app.publishFloat(K_CFG_DT, settings.get((uint8_t)sDt) / 10.0f, true, 1);
  if (s == sFlush) return app.publishInt(K_CFG_FLUSH, settings.get((uint8_t)sFlush));
  return false;
}

bool publishSettings() {
  bool ok = publishSetting(sSun);
  ok &= publishSetting(sPv);
  ok &= publishSetting(sDt);
  ok &= publishSetting(sFlush);
  return ok;
}

// Zla wartosc (poza zakresem) jest odrzucana; stan publikujemy zawsze, wiec pole w HA wraca do obecnej (wzorzec #90).
// Wartosc nieliczbowa odrzuca juz CcMqttSession. Nowe progi dzialaja od razu, bez zmiany stanu automatyki.
void executeNumber(uint8_t index, float value) {
  int s = -1;
  float scale = 1.0f;
  if ((int)index == cmdSun) s = sSun;
  else if ((int)index == cmdPv) s = sPv;
  else if ((int)index == cmdDt) { s = sDt; scale = 10.0f; }
  else if ((int)index == cmdFlush) s = sFlush;
  if (s < 0) return;

  float scaled = value * scale;
  long v = (scaled > -1e6f && scaled < 1e6f) ? lroundf(scaled) : -1;   // lroundf poza zakresem long = UB; -1 = poza kazdym zakresem
  if (!settings.inRange((uint8_t)s, (int32_t)v)) {
    CC_LOG("[USTAWIENIA] Odrzucono %.2f (poza zakresem)\n", (double)value);
  } else if ((int32_t)v != settings.get((uint8_t)s) && settings.set((uint8_t)s, (int32_t)v, millis())) {
    solar.setParams(solarParams());
    logSettings();
  }
  publishSetting(s);
}

// =====================================================
// DIAGNOSTYKA HA – encje biblioteczne (CcApp) + encje projektu
// =====================================================
// Z biblioteki (CcApp): uptime, free_heap, min_free_heap, max_alloc_heap, wifi_reconnects, wifi_rssi,
// wifi_disconnect_reason, reset_reason, boot_count, loop_max_ms, problem_reason, problem, mqtt_reconnects, dropped_commands.
void setupDiagnostics() {
  CcEntry e;
  e = CcEntry(); e.key = "pompy_po_resecie"; e.name = "Pompy po ostatnim resecie"; e.icon = "mdi:pump";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%s", pumpRestoreInfo); };
  diag.add(e);
}

// =====================================================
// HOME ASSISTANT DISCOVERY – encje projektu (5.6R, #63: homeassistant/<typ>/basen/<klucz>/config)
// =====================================================
// Temat stanu, polecenia i unique_id wylicza biblioteka z klucza. Diagnostyke biblioteki CcApp publikuje po tych encjach.
// Ustawienie (#92): number w kategorii config, pole do wpisania. scale = ile jednostek NVS na jednostke w HA
// (dT: 10, czyli dziesiate czesci K i krok 0,1). Wzorzec jak configNumber() w szkicu szamba (#90); przeniesienie do
// ControllerCore to osobny ticket (README, YAGNI: drugi uzytkownik).
CcHaEntity configNumber(const char* key, const char* name, const char* deviceClass, const char* unit, const char* icon,
                        int32_t minV, int32_t maxV, int32_t scale) {
  CcHaEntity e = CcHaDiscovery::entity("number", key, name, true);
  e.entityCategory = "config"; e.mode = "box"; e.deviceClass = deviceClass; e.unit = unit; e.icon = icon;
  e.hasRange = true; e.minValue = (float)minV / scale; e.maxValue = (float)maxV / scale; e.step = 1.0f / scale;
  return e;
}

bool publishDiscovery() {
  bool ok = true;
  CcHaEntity e;

  ok &= app.publishEntity(CcHaDiscovery::measurement(K_TEMP_BEFORE, "Temperatura przed kolektorem", "temperature", "°C", 1));
  ok &= app.publishEntity(CcHaDiscovery::measurement(K_TEMP_AFTER, "Temperatura za kolektorem", "temperature", "°C", 1));

  e = CcHaDiscovery::entity("switch", K_SAND, "Pompa piaskowa", true);
  e.payloadOn = "ON"; e.payloadOff = "OFF"; e.stateOn = "ON"; e.stateOff = "OFF"; e.optimistic = 0; e.icon = "mdi:pump";
  ok &= app.publishEntity(e);

  e = CcHaDiscovery::entity("binary_sensor", K_CIRC, "Pompa obiegowa");
  e.deviceClass = "running"; e.icon = "mdi:pump";
  ok &= app.publishEntity(e);

  e = CcHaDiscovery::entity("binary_sensor", K_RAIN, "Wykrywanie deszczu");
  e.deviceClass = "moisture";
  ok &= app.publishEntity(e);

  e = CcHaDiscovery::entity("sensor", K_RAIN_PCT, "Intensywność deszczu");
  e.unit = "%"; e.icon = "mdi:weather-rainy";
  ok &= app.publishEntity(e);

  ok &= app.publishEntity(CcHaDiscovery::measurement(K_AIR_TEMP, "Temperatura powietrza", "temperature", "°C", 1));
  ok &= app.publishEntity(CcHaDiscovery::measurement(K_AIR_HUM, "Wilgotność powietrza", "humidity", "%", 0));
  ok &= app.publishEntity(CcHaDiscovery::measurement(K_PRESSURE, "Ciśnienie atmosferyczne", "pressure", "hPa", 0));

  // panel PV i automatyka pompy obiegowej (#57)
  ok &= app.publishEntity(CcHaDiscovery::measurement(K_IRRADIANCE, "Nasłonecznienie", "irradiance", "W/m²", 0));
  ok &= app.publishEntity(CcHaDiscovery::measurement(K_PV_CURRENT, "Prąd panelu PV", "current", "mA", 1));

  e = CcHaDiscovery::measurement(K_DT, "Zysk kolektora dT", nullptr, "K", 1);
  e.icon = "mdi:thermometer-lines";
  ok &= app.publishEntity(e);

  // Stan automatyki; z niego wynika tez powod pracy pompy (PRZEPLUKANIE / PRACA / RECZNIE_ON).
  e = CcHaDiscovery::entity("sensor", K_SOLAR, "Stan automatyki pompy obiegowej");
  e.icon = "mdi:state-machine";
  ok &= app.publishEntity(e);

  e = CcHaDiscovery::entity("sensor", K_LOCKOUT, "Blokada startu pompy obiegowej");
  e.unit = "min"; e.icon = "mdi:timer-lock-outline";
  ok &= app.publishEntity(e);

  // Tryb pracy (select): opcje = teksty solarModeText(), polecenie tekstowe na basen/tryb_obiegowej/set.
  static const char* const MODE_OPTIONS[] = {
    solarModeText(SolarMode::Auto), solarModeText(SolarMode::ManualOn), solarModeText(SolarMode::ManualOff) };
  e = CcHaDiscovery::entity("select", K_MODE, "Tryb pompy obiegowej", true);
  e.icon = "mdi:pump";
  e.options = MODE_OPTIONS; e.optionCount = 3;
  ok &= app.publishEntity(e);

  // Ustawienia automatyki (#92), kategoria config.
  ok &= app.publishEntity(configNumber(K_CFG_SUN, "Próg startu nasłonecznienia", "irradiance", "W/m²", "mdi:white-balance-sunny",
                                       CFG_SUN_MIN_WM2, CFG_SUN_MAX_WM2, 1));
  ok &= app.publishEntity(configNumber(K_CFG_PV, "Prąd panelu PV przy 1000 W/m²", "current", "mA", "mdi:solar-panel",
                                       CFG_PV_MIN_MA, CFG_PV_MAX_MA, 1));
  ok &= app.publishEntity(configNumber(K_CFG_DT, "Minimalny zysk dT", nullptr, "K", "mdi:thermometer-chevron-up",
                                       CFG_DT_MIN_TENTHS, CFG_DT_MAX_TENTHS, 10));
  ok &= app.publishEntity(configNumber(K_CFG_FLUSH, "Czas przepłukania", "duration", "min", "mdi:timer-outline",
                                       CFG_FLUSH_MIN_MIN, CFG_FLUSH_MAX_MIN, 1));
  return ok;
}

// =====================================================
// CZUJNIKI – pomiary niezalezne od MQTT
// =====================================================
// Odzyskanie magistrali I2C (np. czujnik trzyma SDA w stanie niskim)
void recoverI2CBus() {
  CC_LOG("[I2C] Odzyskiwanie magistrali.\n");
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

// #82 (R-3): wspolna obsluga blednego odczytu czujnika I2C (AHT20, BMP280, INA219). Od I2C_FAIL_LIMIT kolejnych bledow
// czujnik jest niedostepny (ponowna inicjalizacja przez retryUnavailableI2CSensors()), a magistrala odzyskiwana.
void noteI2CReadFail(const char* name, uint8_t& failCount, bool& available) {
  CC_LOG("[CZUJNIK] Niepoprawny odczyt %s.\n", name);
  if (++failCount < I2C_FAIL_LIMIT) return;
  failCount = 0;
  available = false;
  recoverI2CBus();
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
    CC_LOG("[INA219] Konfiguracja 0x%04X zamiast 0x%04X: ponowny zapis.\n", (unsigned)config, (unsigned)INA219_CONFIG);
    ina219Write(INA219_REG_CONFIG, INA219_CONFIG);
    pvConfigRewrites++;
  }
  uint16_t raw = 0;
  if (ina219Read(INA219_REG_SHUNT, raw)) {
    pvCurrentMa = (int16_t)raw * 0.1f;   // ze znakiem: ujemny prad = odwrotnie podlaczony panel
    float wm2 = pvCurrentMa * 1000.0f / (float)settings.get((uint8_t)sPv);   // kalibracja z HA (#92), zakres >= 50 mA
    irradianceWm2 = wm2 > 0.0f ? (int32_t)lroundf(wm2) : 0;
    pvValid = true;
    pvFailCount = 0;
  } else {
    pvValid = false;
    pvCurrentMa = NAN;
    noteI2CReadFail("INA219", pvFailCount, pvAvailable);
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

void startSensorCycle(uint32_t now) {
  lastSensorCycle = now;

  rainPercent = readPercent(RAIN_ANALOG);
  readPv();
  int rainDigitalRaw = digitalRead(RAIN_DIGITAL);
  (void)rainDigitalRaw; // Zachowany odczyt pinu; prog deszczu bazuje na analogowym % jak w v3.1.

  // Histereza: wlacz powyzej RAIN_ON_PCT, wylacz ponizej RAIN_OFF_PCT; ogranicza migotanie stanu.
  if (!rainStateInitialized) {
    rainDetected = rainPercent > RAIN_OFF_PCT;
    rainStateInitialized = true;
  } else if (!rainDetected && rainPercent > RAIN_ON_PCT) {
    rainDetected = true;
  } else if (rainDetected && rainPercent < RAIN_OFF_PCT) {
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
      noteI2CReadFail("AHT20", ahtFailCount, ahtAvailable);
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
      noteI2CReadFail("BMP280", bmpFailCount, bmpAvailable);
    }
  } else {
    pressureHPa = NAN;
  }
}

// Precyzja liczb (5.6R): temperatury 2 miejsca (jak w 5.5R; HA wyswietla 1), wilgotnosc i cisnienie 1, PV jak w 5.5R.
// #78 (N-9): przy bledzie odczytu DS18B20 (1-2 z rzedu, wartosc jeszcze wazna dla sterowania) nie publikujemy:
// HA zostaje z ostatnim dobrym odczytem i jego czasem; od DS_FAIL_LIMIT bledow "None".
bool dsStale(int8_t idx) { return idx >= 0 && waterSensors.stale(idx); }   // regula w CcDs18b20::stale() (#82, R-2)
// #82 (D-1): ta sama zasada dla czujnikow I2C (AHT20, BMP280, INA219): przy bledzie odczytu (1-2 z rzedu) bez publikacji,
// od I2C_FAIL_LIMIT bledow czujnik niedostepny i "None". Sterowanie bez zmian (PoolSolarLogic dostaje brak PV od razu).
bool i2cStale(bool available, uint8_t failCount) { return available && failCount > 0; }

bool publishCurrentSensorStates() {
  bool ok = true;
  bool staleBefore = dsStale(dsBeforeIdx), staleAfter = dsStale(dsAfterIdx);
  if (!staleBefore) ok &= app.publishFloat(K_TEMP_BEFORE, tempBefore, dsBeforeAvailable, 2);
  if (!staleAfter) ok &= app.publishFloat(K_TEMP_AFTER, tempAfter, dsAfterAvailable, 2);
  if (rainPercent >= 0) {
    ok &= app.publishInt(K_RAIN_PCT, rainPercent);
    ok &= app.publishOnOff(K_RAIN, rainDetected);
  }
  if (!i2cStale(ahtAvailable, ahtFailCount)) {
    ok &= app.publishFloat(K_AIR_TEMP, airTemperature, ahtAvailable, 2);
    ok &= app.publishFloat(K_AIR_HUM, airHumidity, ahtAvailable, 1);
  }
  if (!i2cStale(bmpAvailable, bmpFailCount)) ok &= app.publishFloat(K_PRESSURE, pressureHPa, bmpAvailable, 1);

  // panel PV i zysk kolektora (#57)
  if (!i2cStale(pvAvailable, pvFailCount)) {
    bool pvOk = pvAvailable && pvValid;
    ok &= app.publishFloat(K_PV_CURRENT, pvCurrentMa, pvOk, 1);
    ok &= app.publishInt(K_IRRADIANCE, (long)irradianceWm2, pvOk);
  }
  bool dtOk = dsBeforeAvailable && dsAfterAvailable;
  if (!staleBefore && !staleAfter) ok &= app.publishFloat(K_DT, tempAfter - tempBefore, dtOk, 2);
  return ok;
}

// DS18B20 (CcDs18b20, ticket #13): konwersja co SENSOR_INTERVAL_MS, odczyt po DS_CONVERSION_WAIT_MS z kontrola CRC.
// Do DS_FAIL_LIMIT - 1 kolejnych bledow zostaje ostatnia wazna wartosc; potem czujnik niedostepny ("None" w HA).
void updateWaterSensor(int8_t idx, const char* label, float& temp, bool& available) {
  available = idx >= 0 && waterSensors.valid(idx);
  temp = available ? waterSensors.value(idx) : NAN;
  if (idx >= 0 && waterSensors.failStreak(idx) > 0) {
    CC_LOG("[CZUJNIK] DS18B20 %s: blad odczytu (%u z rzedu)%s.\n", label, (unsigned)waterSensors.failStreak(idx),
                  available ? ", zostaje ostatnia wartosc (bez publikacji)" : "");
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

void retryUnavailableI2CSensors(uint32_t now) {
  if (now - lastSensorInitRetry < SENSOR_INIT_RETRY_INTERVAL_MS) return;
  lastSensorInitRetry = now;
  if (!ahtAvailable) {
    ahtAvailable = aht.begin();
    if (ahtAvailable) CC_LOG("[AHT20] Czujnik ponownie wykryty.\n");
  }
  if (!bmpAvailable) {
    bmpAvailable = bmp.begin(0x77);
    if (bmpAvailable) CC_LOG("[BMP280] Czujnik ponownie wykryty.\n");
  }
  if (!pvAvailable) {
    pvAvailable = ina219Begin();
    if (pvAvailable) CC_LOG("[INA219] Modul ponownie wykryty.\n");
  }
}

// #78: SENSOR_FAIL, gdy niedostepny ktorykolwiek czujnik (DS18B20 po DS_FAIL_LIMIT bledach, I2C po I2C_FAIL_LIMIT albo brak
// przy starcie). Tylko informacja: sterowanie reaguje na brak danych samo (PoolSolarLogic: brak PV / brak dT).
void updateSensorFlag() {
  char t[sizeof(sensorFailText)] = "";
  auto add = [&](bool fail, const char* name) {
    if (fail) snprintf(t + strlen(t), sizeof(t) - strlen(t), "%s%s", t[0] ? ", " : "", name);
  };
  add(dsBeforeIdx < 0 || waterSensors.failed(dsBeforeIdx), "DS przed");
  add(dsAfterIdx < 0 || waterSensors.failed(dsAfterIdx), "DS za");
  add(!ahtAvailable, "AHT20");
  add(!bmpAvailable, "BMP280");
  add(!pvAvailable, "INA219");
  if (strcmp(t, sensorFailText) != 0) {
    CC_LOG("[CZUJNIK] Awaria czujnikow: %s\n", t[0] ? t : "brak");
    snprintf(sensorFailText, sizeof(sensorFailText), "%s", t);
  }
  if (flagSensorFail >= 0) selfDiag.setAppFlag((uint8_t)flagSensorFail, t[0] != '\0');
}

void processSensorMeasurements(uint32_t now) {
  retryUnavailableI2CSensors(now);
  if (now - lastSensorCycle >= SENSOR_INTERVAL_MS) startSensorCycle(now);
  finishWaterTemperatureConversion();
  updateSensorFlag();
}

// =====================================================
// SESJA MQTT - hooki dla CcMqttSession
// =====================================================
// Najpierw stany pomp i czujnikow; dopiero pelna synchronizacja pozwala oglosic sterownik jako online.
bool syncPoolStates() {
  if (!publishPumpStates()) return false;
  if (!publishCurrentSensorStates()) return false;
  if (!publishSolarStates()) return false;
  if (!publishSettings()) return false;
  return true;
}

// Po udanej synchronizacji (diagnostyke HA publikuje CcApp).
void onSessionReady() {
  CC_LOG("[MQTT] Sesja zsynchronizowana; stany pomp zachowane.\n");
}

// =====================================================
// DIAGNOSTYKA - log szeregowy co 5 min (CcApp wywoluje przed publikacja diagnostyki do HA)
// =====================================================
void logDiagnostics() {
  CC_LOG("Pompa piaskowa: %s | obiegowa: %s\n", pumpSandState ? "ON" : "OFF", pumpCirculationState ? "ON" : "OFF");
  CC_LOG("Automatyka: tryb %s | stan %s | slonce %s | PV %s %.1f mA = %ld W/m2 | blokada %lu min (poziom %u) | INA219 konfig. przywrocona: %lu\n",
                solarModeText(solar.mode()), solarStateText(solar.state()), solar.sun() ? "TAK" : "NIE",
                (pvAvailable && pvValid) ? "OK" : "BRAK", pvCurrentMa, (long)irradianceWm2,
                (unsigned long)lockoutMinutes(), (unsigned)solar.lockoutLevel(), (unsigned long)pvConfigRewrites);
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

  ccSerialBegin(115200);
  delay(300);
  CC_LOG("\n");
  CC_LOG("========================================\n");
  CC_LOG(" ESP32 POOL CONTROLLER %s\n", FW_VERSION);
  CC_LOG("========================================\n");
  CC_LOG("[START] Stan poczatkowy: obie pompy OFF.\n");

  // Konfiguracja ControllerCore (CcApp, #27). Licznik startow w tej samej przestrzeni NVS co w 4.x ("pool"/"boots").
  CcAppConfig cfg;
  cfg.prefix = DEVICE_PREFIX;
  cfg.deviceName = DEVICE_NAME;
  cfg.model = DEVICE_MODEL;
  cfg.swVersion = FW_VERSION;
  cfg.bootNamespace = "pool";
  cfg.bootKey = "boots";
  cfg.watchdogMs = WDT_TIMEOUT_MS;
  ccConfigFromSecrets(cfg);   // Wi-Fi, MQTT i haslo OTA z CcSecrets; reszta Wi-Fi i WEAK_WIFI (-80 dBm) to domyslne biblioteki
  cfg.ota.hostname = OTA_HOSTNAME;
  cfg.mqtt.clientId = MQTT_CLIENT_ID;

  app.beginBoot(cfg);   // licznik startow (log z powodem resetu) i watchdog
  rtc.begin(MAX_UNEXPECTED_RESETS, STABLE_RUN_MS);  // przed pierwszym setValue()
  restorePumpsAfterReset();
  // Ustawienia automatyki z NVS (#92); bez NVS dzialaja wartosci domyslne (dawne stale).
  settings.begin("pool");
  sSun = settings.add("sun_wm2", CFG_SUN_DEFAULT_WM2, CFG_SUN_MIN_WM2, CFG_SUN_MAX_WM2);
  sPv = settings.add("pv_ma", CFG_PV_DEFAULT_MA, CFG_PV_MIN_MA, CFG_PV_MAX_MA);
  sDt = settings.add("dt_min", CFG_DT_DEFAULT_TENTHS, CFG_DT_MIN_TENTHS, CFG_DT_MAX_TENTHS);
  sFlush = settings.add("flush_min", CFG_FLUSH_DEFAULT_MIN, CFG_FLUSH_MIN_MIN, CFG_FLUSH_MAX_MIN);
  if (!settings.load()) CC_LOG("[USTAWIENIA] NVS niedostepny: wartosci domyslne.\n");
  logSettings();
  // Automatyka po resecie: tryb auto; pompa przywrocona ON = przeplukanie i dT, OFF = czekanie na slonce.
  solar.begin(solarParams(), pumpCirculationState, millis());
  CC_LOG("[AUTO] Start automatyki: %s\n", solarStateText(solar.state()));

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
      CC_LOG("[DS18B20] Znaleziony %s%s\n", text, isBefore ? " (przed kolektorem)" : isAfter ? " (za kolektorem)" : " (nieprzypisany)");
    }
    CC_LOG("[DS18B20] Przed: %s | za: %s\n", before ? "OK" : "BRAK", after ? "OK" : "BRAK");
  }

  ahtAvailable = aht.begin();
  if (!ahtAvailable) CC_LOG("[AHT20] Brak czujnika.\n");
  bmpAvailable = bmp.begin(0x77);
  if (!bmpAvailable) CC_LOG("[BMP280] Brak czujnika pod adresem 0x77.\n");
  pvAvailable = ina219Begin();
  CC_LOG("[INA219] Panel PV: %s\n", pvAvailable ? "OK" : "BRAK (automatyka nie wystartuje od slonca)");

  // Moduly ControllerCore: Wi-Fi, OTA, self-diagnostyka, diagnostyka, discovery, sesja MQTT, konsola.
  app.begin(cfg);
  flagSensorFail = selfDiag.addAppFlag("SENSOR_FAIL");   // #78
  setupDiagnostics();
  cmdSand = app.addCommand(K_SAND);                     // basen/pompa_piaskowa/set (ON/OFF)
  cmdMode = app.addCommand(K_MODE, CcCmdKind::Text);    // basen/tryb_obiegowej/set (auto / reczne ON / reczne OFF)
  cmdSun = app.addCommand(K_CFG_SUN, CcCmdKind::Number);       // basen/prog_slonca/set (liczba, #92)
  cmdPv = app.addCommand(K_CFG_PV, CcCmdKind::Number);         // basen/kalibracja_pv/set
  cmdDt = app.addCommand(K_CFG_DT, CcCmdKind::Number);         // basen/min_zysk_dt/set (K)
  cmdFlush = app.addCommand(K_CFG_FLUSH, CcCmdKind::Number);   // basen/czas_przeplukania/set (min)
  mqtt.onParse(parsePumpCommand);
  mqtt.onExecuteNumber(executeNumber);
  app.ota.onEnd([]() { settings.flush(); });   // #92 (U-1): zmiana z HA sprzed < 10 s nie przepada przy restarcie po OTA
  mqtt.onExecute(executePumpCommand);
  mqtt.onExecuteText(executeModeCommand);
  mqtt.onSync(syncPoolStates);
  app.onDiscovery(publishDiscovery);
  app.onSessionReady(onSessionReady);
  app.onDiagnosticsLog(logDiagnostics);

  lastSensorCycle = millis() - SENSOR_INTERVAL_MS; // pierwszy pomiar bez czekania 15 s
  CC_LOG("[START] Inicjalizacja zakonczona.\n");
}

// =====================================================
// LOOP – zadania cykliczne, bez zaleznosci pomiarow od MQTT
// =====================================================
void loop() {
  // Self-diagnostyka, Wi-Fi, OTA, sesja MQTT (polaczenie, synchronizacja, discovery, kolejka polecen) i konsola.
  app.loopBegin();

  processSensorMeasurements(millis()); // zawsze, rowniez bez Wi-Fi/MQTT
  updateSolar(millis());               // automatyka pompy obiegowej, tez bez Wi-Fi/MQTT
  rtc.loop();                          // po 10 min stabilnej pracy zeruje licznik awarii
  settings.loop(millis());             // zapis zmienionych ustawien do NVS 10 s po ostatniej zmianie (#92)

  // Diagnostyka co 5 min, RSSI, koniec pomiaru petli (bez OTA), "Problem sterownika", watchdog.
  app.loopEnd();
  delay(5);
}
