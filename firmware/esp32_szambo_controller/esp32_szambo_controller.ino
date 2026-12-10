// =====================================================
// ESP32 SZAMBO CONTROLLER 1.0R  (pomiar poziomu szamba, #68)
// =====================================================
// Plytka: ESP-WROOM-32 (Arduino IDE: "ESP32 Dev Module", Arduino-ESP32 3.x). Biblioteki: ControllerCore 1.6.0, PubSubClient.
// Wymaga biblioteki CcSecrets (wspolny plik z haslami: Dokumenty/Arduino/libraries/CcSecrets/src/CcSecrets.h).
//
// CZUJNIK: wodoodporny ultradzwiekowy RCWL-1655 w trybie GPIO (zgodny z HC-SR04: Trig/Echo).
//   VCC -> 3V3 (wtedy Echo ma 3,3 V; przy zasilaniu 5 V Echo MUSI miec dzielnik, np. 1k szeregowo + 2k do GND),
//   GND -> GND, Trig -> PIN_TRIG, Echo -> PIN_ECHO. Martwa strefa ok. 20 cm, zasieg ok. 4 m.
//   Glowica we wlazie nad zbiornikiem, ok. 25 cm nad maksymalnym poziomem cieczy. Bez kompensacji temperatury.
//
// DZIALANIE (firmware tylko mierzy, filtruje i publikuje; alarmy i automatyzacje w HA):
//   - co MEASURE_INTERVAL_MS blok SAMPLES_PER_BLOCK strzalow co SAMPLE_GAP_MS (jeden strzal na obieg loop()),
//   - filtr (SzamboLevel.h): odrzucenie brakow echa i wartosci poza DIST_MIN_CM..DIST_MAX_CM, mediana, srednia z probek
//     w pasie +-SPREAD_CM wokol mediany; blok dobry, gdy w pasie jest co najmniej MIN_GOOD_SAMPLES probek,
//   - wynik -> szambo/odleglosc, szambo/poziom, szambo/napelnienie, szambo/objetosc (retained),
//   - bledny blok: wynik NIE jest publikowany ponownie (w HA zostaje ostatni z jego czasem), proba po RETRY_INTERVAL_MS;
//     FAIL_BLOCKS_LIMIT kolejnych bledow = flaga LEVEL_FAIL ("Problem sterownika") i puste stany pomiarow,
//   - pierwszy blok zaraz po starcie (nie czeka na Wi-Fi/MQTT); wynik idzie w synchronizacji sesji.
//   Zbiornik o stalym przekroju: objetosc = napelnienie * TANK_CAPACITY_M3 (inny ksztalt = krzywa, osobny ticket).
// Konsola (Serial albo szambo/konsola): zmierz | surowe | pomiar | encje | usun <typ> <klucz> | discovery | pomoc
// =====================================================

#include <ControllerCore.h>   // biblioteka ControllerCore >= 1.6.0 (CcApp, wspolny schemat tematow)
#include <WiFi.h>
#include <PubSubClient.h>
#include <string.h>
#include "SzamboLevel.h"

constexpr const char* FW_VERSION = "1.0R";

// ===================================================================
// WIFI / MQTT / OTA - dane z biblioteki CcSecrets (wspolne dla wszystkich kontrolerow)
// ===================================================================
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
// IDENTYFIKATORY URZADZENIA
// ===================================================================
// Stan szambo/<klucz>, diagnostyka szambo/diagnostics/<klucz>, dostepnosc szambo/status, unique_id esp32_szambo_<klucz>.
const char* DEVICE_PREFIX  = "szambo";
const char* DEVICE_NAME    = "Sterownik szamba";
const char* DEVICE_MODEL   = "ESP-WROOM-32 · RCWL-1655";
const char* OTA_HOSTNAME   = "szambo-esp32";   // nazwa w Arduino IDE (Narzedzia > Port > sieciowe)
const char* MQTT_CLIENT_ID = "ESP32_SZAMBO_CONTROLLER";

// ===================================================================
// PINY
// ===================================================================
constexpr uint8_t PIN_TRIG = 26;   // wyjscie: impuls wyzwalajacy 10 us
constexpr uint8_t PIN_ECHO = 27;   // wejscie: impuls echa (3,3 V!)

// ===================================================================
// ZBIORNIK (do poprawy po pomiarze tasma)
// ===================================================================
constexpr float SENSOR_TO_FULL_CM = 25.0f;    // glowica czujnika -> maksymalny poziom cieczy
constexpr float TANK_HEIGHT_CM    = 120.0f;   // maksymalny poziom cieczy -> dno
constexpr float TANK_CAPACITY_M3  = 10.0f;    // pojemnosc przy maksymalnym poziomie

// ===================================================================
// POMIAR: CZASY I PROGI
// ===================================================================
constexpr uint32_t MEASURE_INTERVAL_MS = 60UL * 60UL * 1000UL;   // blok pomiarowy co 1 h
constexpr uint32_t RETRY_INTERVAL_MS   = 10UL * 60UL * 1000UL;   // po blednym bloku nastepna proba po 10 min
constexpr uint32_t FIRST_BLOCK_DELAY_MS = 5000;                  // pierwszy blok po starcie
constexpr uint8_t  SAMPLES_PER_BLOCK   = 15;                     // strzalow w bloku
constexpr uint32_t SAMPLE_GAP_MS       = 100;                    // odstep strzalow (wygasniecie poglosu w zbiorniku)
constexpr uint32_t ECHO_TIMEOUT_US     = 30000;                  // limit pulseIn (ok. 5 m); brak echa = 0
constexpr float    SOUND_SPEED_MPS     = 343.0f;                 // ok. 20 C (bez kompensacji temperatury)
constexpr float    DIST_MIN_CM         = 20.0f;                  // martwa strefa czujnika
constexpr float    DIST_MAX_CM         = SENSOR_TO_FULL_CM + TANK_HEIGHT_CM + 30.0f;   // dalej niz dno + 30 cm = odrzucone
constexpr float    SPREAD_CM           = 3.0f;                   // pas wokol mediany
constexpr uint8_t  MIN_GOOD_SAMPLES    = 8;                      // min. probek w pasie (z 15)
constexpr uint8_t  FAIL_BLOCKS_LIMIT   = 6;                      // kolejne bledne bloki -> LEVEL_FAIL (ok. 1 h przy 10 min)

// ---------------- WATCHDOG / SELF-DIAGNOSTYKA ----------------
constexpr uint32_t WDT_TIMEOUT_MS = 15000;
constexpr int16_t  SELFDIAG_WEAK_RSSI_DBM = -80;   // WEAK_WIFI: RSSI ponizej przez 5 min = problem (0 = wylaczone)

// ---------------- KLUCZE ENCJI ----------------
const char* K_DISTANCE = "odleglosc";
const char* K_LEVEL    = "poziom";
const char* K_PERCENT  = "napelnienie";
const char* K_VOLUME   = "objetosc";

static_assert(SAMPLES_PER_BLOCK <= SZ_MAX_SAMPLES, "za duzo probek w bloku");
static_assert(MIN_GOOD_SAMPLES <= SAMPLES_PER_BLOCK, "MIN_GOOD_SAMPLES > SAMPLES_PER_BLOCK");

// ---------------- OBIEKTY ----------------
CcApp app;
CcMqttSession& mqtt = app.mqtt;
CcWifi& wifi = app.wifi;
CcSelfDiag& selfDiag = app.selfDiag;
CcDiagnostics& diag = app.diag;
int flagLevelFail = -1;

// ---------------- STAN POMIARU ----------------
SzFilterParams filterParams;
SzTank tank;
SzFailCounter failCounter;
float samples[SAMPLES_PER_BLOCK];
uint8_t sampleCount = 0;
bool blockActive = false;
uint32_t nextBlockAt = 0;       // millis() startu nastepnego bloku
uint32_t lastShotAt = 0;
SzBlockResult lastBlock;        // ostatni blok (dobry albo bledny)
SzBlockResult lastGood;         // ostatni dobry blok
SzLevel lastLevel;
bool haveGood = false;
bool publishPending = false;    // wynik albo puste stany czekaja na gotowa sesje
uint32_t blockCounter = 0;

// =====================================================
// CZUJNIK
// =====================================================
float shotCm() {
  digitalWrite(PIN_TRIG, LOW);
  delayMicroseconds(4);
  digitalWrite(PIN_TRIG, HIGH);
  delayMicroseconds(10);
  digitalWrite(PIN_TRIG, LOW);
  uint32_t us = pulseIn(PIN_ECHO, HIGH, ECHO_TIMEOUT_US);
  return szEchoToCm(us, SOUND_SPEED_MPS);
}

void startBlock(uint32_t now) {
  blockActive = true;
  sampleCount = 0;
  lastShotAt = now - SAMPLE_GAP_MS;   // pierwszy strzal od razu
}

void finishBlock(uint32_t now) {
  blockActive = false;
  blockCounter++;
  lastBlock = szFilterBlock(samples, sampleCount, filterParams);
  bool flagChanged = failCounter.update(lastBlock.ok());

  if (lastBlock.ok()) {
    lastGood = lastBlock;
    lastLevel = szLevelFromDistance(lastBlock.distanceCm, tank);
    haveGood = true;
    publishPending = true;
    nextBlockAt = now + MEASURE_INTERVAL_MS;
    CC_LOG("[POMIAR] #%lu OK: %.1f cm | poziom %.1f cm | %.1f %% | %.2f m3 | probki %u/%u\n",
           (unsigned long)blockCounter, (double)lastBlock.distanceCm, (double)lastLevel.levelCm,
           (double)lastLevel.percent, (double)lastLevel.volumeM3, (unsigned)lastBlock.good, (unsigned)lastBlock.total);
  } else {
    nextBlockAt = now + RETRY_INTERVAL_MS;
    if (failCounter.failed()) publishPending = true;   // puste stany (przy kazdym bledzie po progu; retained = None)
    CC_LOG("[POMIAR] #%lu BLAD %s: echo %u, w zakresie %u, w pasie %u z %u | kolejne bledy: %u/%u\n",
           (unsigned long)blockCounter, szStatusText(lastBlock.status), (unsigned)lastBlock.echoes,
           (unsigned)lastBlock.inRange, (unsigned)lastBlock.good, (unsigned)lastBlock.total,
           (unsigned)failCounter.consecutive, (unsigned)FAIL_BLOCKS_LIMIT);
  }
  if (flagChanged) {
    CC_LOG("[POMIAR] Awaria czujnika poziomu: %s\n", failCounter.failed() ? "TAK (LEVEL_FAIL)" : "koniec");
  }
  if (flagLevelFail >= 0) selfDiag.setAppFlag((uint8_t)flagLevelFail, failCounter.failed());
  app.publishDiagnosticsNow();   // stan pomiaru, probki, bledy (tylko przy gotowej sesji)
}

// Jeden krok pomiaru na obieg loop(): co najwyzej jeden strzal (pulseIn maks. ECHO_TIMEOUT_US).
void measureStep() {
  uint32_t now = millis();
  if (!blockActive) {
    if ((int32_t)(now - nextBlockAt) >= 0) startBlock(now);
    else return;
  }
  if (now - lastShotAt < SAMPLE_GAP_MS) return;
  lastShotAt = now;
  samples[sampleCount++] = shotCm();
  if (sampleCount >= SAMPLES_PER_BLOCK) finishBlock(millis());
}

// =====================================================
// PUBLIKACJA
// =====================================================
// Ostatni dobry wynik tylko, gdy ostatni blok byl dobry (blad pojedynczego bloku nie odswieza starego wyniku);
// po progu bledow puste stany (HA: "nieznany"); w pozostalych przypadkach nic (zostaje retained).
bool pubMeasurements() {
  if (lastBlock.ok()) {
    return app.publishFloat(K_DISTANCE, lastGood.distanceCm, true, 1) &&
           app.publishFloat(K_LEVEL, lastLevel.levelCm, true, 1) &&
           app.publishFloat(K_PERCENT, lastLevel.percent, true, 1) &&
           app.publishFloat(K_VOLUME, lastLevel.volumeM3, true, 2);
  }
  if (failCounter.failed()) {
    return app.publishNone(K_DISTANCE) && app.publishNone(K_LEVEL) &&
           app.publishNone(K_PERCENT) && app.publishNone(K_VOLUME);
  }
  return true;
}

void publishStep() {
  if (!publishPending || !mqtt.ready()) return;
  if (pubMeasurements()) publishPending = false;
}

bool syncStates() {
  bool ok = pubMeasurements();
  if (ok) publishPending = false;
  return ok;
}

// =====================================================
// DISCOVERY (homeassistant/<typ>/szambo/<klucz>/config; diagnostyke biblioteki CcApp publikuje po tych encjach)
// =====================================================
bool publishDiscovery() {
  bool ok = true;
  CcHaEntity e;
  e = CcHaDiscovery::measurement(K_DISTANCE, "Odległość do lustra cieczy", "distance", "cm", 1);
  e.icon = "mdi:arrow-expand-vertical";
  ok &= app.publishEntity(e);
  e = CcHaDiscovery::measurement(K_LEVEL, "Poziom cieczy", "distance", "cm", 1);
  e.icon = "mdi:waves-arrow-up";
  ok &= app.publishEntity(e);
  e = CcHaDiscovery::measurement(K_PERCENT, "Napełnienie szamba", nullptr, "%", 0);
  e.icon = "mdi:storage-tank";
  ok &= app.publishEntity(e);
  e = CcHaDiscovery::measurement(K_VOLUME, "Objętość ścieków", "volume_storage", "m³", 2);
  e.icon = "mdi:storage-tank-outline";
  ok &= app.publishEntity(e);
  return ok;
}

// Encje diagnostyczne szkicu (biblioteczne dodaje CcApp).
void setupDiagnostics() {
  CcEntry e;
  e = CcEntry(); e.key = "stan_pomiaru"; e.name = "Stan pomiaru"; e.icon = "mdi:check-network-outline";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%s", szStatusText(lastBlock.status)); };
  diag.add(e);
  e = CcEntry(); e.key = "probki_pomiaru"; e.name = "Poprawne próbki pomiaru"; e.icon = "mdi:counter";
  e.stateClass = "measurement";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%u", (unsigned)lastBlock.good); };
  diag.add(e);
  e = CcEntry(); e.key = "bledy_pomiaru"; e.name = "Kolejne błędne pomiary"; e.icon = "mdi:alert-circle-outline";
  e.stateClass = "measurement";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%u", (unsigned)failCounter.consecutive); };
  diag.add(e);
}

// =====================================================
// KONSOLA: wlasne polecenia
// =====================================================
bool consoleCommand(const char* cmd, const char* args, const CcConsole::ReplyFn& reply) {
  char line[64];
  if (strcmp(cmd, "zmierz") == 0) {
    if (blockActive) { reply("pomiar: blok juz trwa"); return true; }
    nextBlockAt = millis();
    reply("pomiar: blok rozpoczety, wynik w logu i w HA za ok. 2 s (surowe = probki)");
    return true;
  }
  if (strcmp(cmd, "surowe") == 0) {
    if (sampleCount == 0) { reply("surowe: brak probek"); return true; }
    snprintf(line, sizeof(line), "surowe: %u probek (cm, -1 = brak echa)", (unsigned)sampleCount);
    reply(line);
    for (uint8_t i = 0; i < sampleCount; i += 5) {
      size_t n = 0;
      line[0] = '\0';
      for (uint8_t j = i; j < sampleCount && j < i + 5; j++) {
        n += snprintf(line + n, sizeof(line) - n, "%s%.1f", j > i ? " " : "", (double)samples[j]);
        if (n >= sizeof(line)) break;
      }
      reply(line);
    }
    return true;
  }
  if (strcmp(cmd, "pomiar") == 0) {
    snprintf(line, sizeof(line), "pomiar: %s, probki %u/%u, bledy %u/%u", szStatusText(lastBlock.status),
             (unsigned)lastBlock.good, (unsigned)lastBlock.total, (unsigned)failCounter.consecutive, (unsigned)FAIL_BLOCKS_LIMIT);
    reply(line);
    if (haveGood) {
      snprintf(line, sizeof(line), "ostatni dobry: %.1f cm, %.1f cm, %.1f %%, %.2f m3", (double)lastGood.distanceCm,
               (double)lastLevel.levelCm, (double)lastLevel.percent, (double)lastLevel.volumeM3);
      reply(line);
    }
    return true;
  }
  if (strcmp(cmd, "pomoc") == 0 || strcmp(cmd, "help") == 0) {
    reply("szambo: zmierz | surowe | pomiar");
    return false;   // dalej lista polecen wbudowanych
  }
  return false;
}

// =====================================================
// DIAGNOSTYKA - log szeregowy co 5 min (CcApp wywoluje przed publikacja diagnostyki do HA)
// =====================================================
void logDiagnostics() {
  CC_LOG("----- DIAGNOSTYKA SZAMBO %s -----\n", FW_VERSION);
  CC_LOG("Wolny heap: %u B | minimum: %u B | najwiekszy blok: %u B\n",
         (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMinFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
  CC_LOG("Wi-Fi: %s | MQTT: %s | sesja: %s\n", wifi.connected() ? "OK" : "BRAK", mqtt.connected() ? "OK" : "BRAK",
         mqtt.ready() ? "GOTOWA" : "NIEGOTOWA");
  CC_LOG("Pomiar: %s | probki %u/%u | kolejne bledy %u/%u | nastepny blok za %lu s\n", szStatusText(lastBlock.status),
         (unsigned)lastBlock.good, (unsigned)lastBlock.total, (unsigned)failCounter.consecutive, (unsigned)FAIL_BLOCKS_LIMIT,
         blockActive ? 0UL : (unsigned long)((nextBlockAt - millis()) / 1000UL));
}

// =====================================================
// SETUP / LOOP
// =====================================================
void setup() {
  // Stan bezpieczny: Trig w stanie niskim, Echo jako wejscie (sterownik nie ma wyjsc wykonawczych).
  pinMode(PIN_TRIG, OUTPUT);
  digitalWrite(PIN_TRIG, LOW);
  pinMode(PIN_ECHO, INPUT);

  ccSerialBegin(115200);
  delay(300);
  CC_LOG("\n========================================\n ESP32 SZAMBO CONTROLLER %s (ControllerCore %s)\n========================================\n",
         FW_VERSION, CC_VERSION);

  filterParams.minCm = DIST_MIN_CM;
  filterParams.maxCm = DIST_MAX_CM;
  filterParams.spreadCm = SPREAD_CM;
  filterParams.minGood = MIN_GOOD_SAMPLES;
  tank.sensorToFullCm = SENSOR_TO_FULL_CM;
  tank.heightCm = TANK_HEIGHT_CM;
  tank.capacityM3 = TANK_CAPACITY_M3;
  failCounter.limit = FAIL_BLOCKS_LIMIT;

  CcAppConfig cfg;
  cfg.prefix = DEVICE_PREFIX;
  cfg.deviceName = DEVICE_NAME;
  cfg.model = DEVICE_MODEL;
  cfg.swVersion = FW_VERSION;
  cfg.bootNamespace = "szambo";
  cfg.bootKey = "boots";
  cfg.watchdogMs = WDT_TIMEOUT_MS;
  cfg.wifi.ssid = WIFI_SSID;
  cfg.wifi.password = WIFI_PASSWORD;
  cfg.wifi.reconnectIntervalMs = 30000;
  cfg.wifi.fullRestartEvery = 5;
  cfg.wifi.disableModemSleep = true;
  cfg.ota.hostname = OTA_HOSTNAME;
  cfg.ota.password = OTA_PASSWORD;
  cfg.ota.placeholderPassword = "ZMIEN_HASLO_OTA";
  cfg.selfDiag.weakRssiDbm = SELFDIAG_WEAK_RSSI_DBM;
  cfg.mqtt.server = MQTT_SERVER;
  cfg.mqtt.port = MQTT_PORT;
  cfg.mqtt.clientId = MQTT_CLIENT_ID;
  cfg.mqtt.user = MQTT_USER;
  cfg.mqtt.password = MQTT_PASSWORD;

  app.beginBoot(cfg);   // licznik startow (log z powodem resetu) i watchdog
  CC_LOG("[START] Zbiornik: glowica %.0f cm nad maksimum, wysokosc %.0f cm, %.1f m3. Pierwszy pomiar za %lu s.\n",
         (double)SENSOR_TO_FULL_CM, (double)TANK_HEIGHT_CM, (double)TANK_CAPACITY_M3,
         (unsigned long)(FIRST_BLOCK_DELAY_MS / 1000UL));
  nextBlockAt = millis() + FIRST_BLOCK_DELAY_MS;

  // Moduly ControllerCore: Wi-Fi, OTA, self-diagnostyka, diagnostyka, discovery, sesja MQTT, konsola.
  app.begin(cfg);
  flagLevelFail = selfDiag.addAppFlag("LEVEL_FAIL");
  setupDiagnostics();
  mqtt.onSync(syncStates);
  app.onDiscovery(publishDiscovery);
  app.onDiagnosticsLog(logDiagnostics);
  app.console.onCommand(consoleCommand);

  CC_LOG("[START] Inicjalizacja zakonczona.\n");
}

void loop() {
  app.loopBegin();   // self-diag, Wi-Fi, OTA, sesja MQTT, konsola
  measureStep();     // millis() biezace: "zmierz" z konsoli ustawia nextBlockAt w loopBegin()
  publishStep();
  app.loopEnd();     // diagnostyka co 5 min, RSSI, pomiar petli, "Problem sterownika", watchdog
  delay(5);
}
