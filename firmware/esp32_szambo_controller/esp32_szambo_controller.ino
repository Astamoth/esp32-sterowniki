// =====================================================
// ESP32 SZAMBO CONTROLLER 1.0R  (pomiar poziomu szamba, #68)
// =====================================================
// 1.0R (#90): konfiguracja zbiornika i interwalu pomiaru z HA, bez encji diagnostycznych probek i bledow.
// Plytka: ESP-WROOM-32 (Arduino IDE: "ESP32 Dev Module", Arduino-ESP32 3.x). Biblioteki: ControllerCore 1.7.0, PubSubClient.
// Wymaga biblioteki CcSecrets (wspolny plik z haslami: Dokumenty/Arduino/libraries/CcSecrets/src/CcSecrets.h).
//
// CZUJNIK: wodoodporny ultradzwiekowy RCWL-1655 w trybie GPIO (zgodny z HC-SR04: Trig/Echo).
//   VCC -> 3V3 (wtedy Echo ma 3,3 V; przy zasilaniu 5 V Echo MUSI miec dzielnik, np. 1k szeregowo + 2k do GND),
//   GND -> GND, Trig -> PIN_TRIG, Echo -> PIN_ECHO. Martwa strefa ok. 20 cm, zasieg ok. 4 m.
//   Glowica we wlazie nad zbiornikiem, ok. 30 cm nad poziomem 100 % (min. DIST_MIN_CM = 20 cm). Bez kompensacji temperatury.
//
// KONFIGURACJA Z HA (#90, encje config, zapis w NVS 10 s po ostatniej zmianie, domyslnie stale z CFG_*_DEFAULT):
//   odleglosc_dna (cm, glowica -> dno), poziom_100 (cm cieczy nad dnem przy 100 %), pojemnosc (L przy 100 %),
//   interwal_pomiaru (min). Wymagane: odleglosc_dna - poziom_100 >= DIST_MIN_CM; zla wartosc odrzucona, pole w HA wraca.
//
// DZIALANIE (firmware tylko mierzy, filtruje i publikuje; alarmy i automatyzacje w HA):
//   - co interwal_pomiaru blok SAMPLES_PER_BLOCK strzalow co SAMPLE_GAP_MS (jeden strzal na obieg loop()),
//   - filtr (SzamboLevel.h): odrzucenie brakow echa i wartosci poza DIST_MIN_CM..(dno + DIST_MAX_MARGIN_CM), mediana, srednia z probek
//     w pasie +-SPREAD_CM wokol mediany; blok dobry, gdy w pasie jest co najmniej MIN_GOOD_SAMPLES probek,
//   - wynik -> szambo/odleglosc, szambo/poziom, szambo/napelnienie, szambo/objetosc (retained),
//   - bledny blok: wynik NIE jest publikowany ponownie (w HA zostaje ostatni z jego czasem), proba po RETRY_INTERVAL_MS;
//     FAIL_BLOCKS_LIMIT kolejnych bledow = flaga SENSOR_FAIL ("Problem sterownika") i puste stany pomiarow,
//   - pierwszy blok zaraz po starcie (nie czeka na Wi-Fi/MQTT); wynik idzie w synchronizacji sesji.
//   - po zmianie geometrii z HA: przeliczenie z ostatniej dobrej odleglosci i publikacja od razu (tylko gdy ostatni
//     blok byl dobry; samej odleglosci nie publikujemy ponownie, to stary pomiar),
//   Zbiornik o stalym przekroju: objetosc = napelnienie * pojemnosc (inny ksztalt = krzywa, osobny ticket).
// Konsola (Serial albo szambo/konsola): zmierz | surowe | pomiar | encje | usun <typ> <klucz> | discovery | pomoc
// =====================================================

#include <ControllerCore.h>   // biblioteka ControllerCore >= 1.7.0 (CcApp, wspolny schemat tematow)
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
#include <CcSecretsConfig.h>   // ccConfigFromSecrets(cfg): Wi-Fi, MQTT, haslo OTA (ControllerCore 1.7.0)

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
// ZBIORNIK I INTERWAL: ustawienia z HA (#90) - wartosci domyslne i zakresy (calkowite)
// ===================================================================
constexpr int32_t CFG_BOTTOM_DEFAULT_CM   = 145;     // glowica -> dno (25 cm nad 100 % + 120 cm)
constexpr int32_t CFG_BOTTOM_MIN_CM       = 50;
constexpr int32_t CFG_BOTTOM_MAX_CM       = 400;     // zasieg RCWL-1655
constexpr int32_t CFG_FULL_DEFAULT_CM     = 120;     // poziom cieczy nad dnem przy 100 %
constexpr int32_t CFG_FULL_MIN_CM         = 10;
constexpr int32_t CFG_FULL_MAX_CM         = 380;
constexpr int32_t CFG_CAPACITY_DEFAULT_L  = 10000;   // pojemnosc przy 100 %
constexpr int32_t CFG_CAPACITY_MIN_L      = 100;
constexpr int32_t CFG_CAPACITY_MAX_L      = 50000;
constexpr int32_t CFG_INTERVAL_DEFAULT_MIN = 60;     // blok pomiarowy co 1 h (wyzwalacz SMS w HA zaklada 1 h, #79)
constexpr int32_t CFG_INTERVAL_MIN_MIN    = 15;
constexpr int32_t CFG_INTERVAL_MAX_MIN    = 120;
constexpr uint32_t CFG_COMMIT_DELAY_MS    = 10000;   // zapis do NVS po ostatniej zmianie (ochrona flash)

// ===================================================================
// POMIAR: CZASY I PROGI
// ===================================================================
constexpr uint32_t RETRY_INTERVAL_MS   = 10UL * 60UL * 1000UL;   // po blednym bloku nastepna proba po 10 min
constexpr uint32_t FIRST_BLOCK_DELAY_MS = 5000;                  // pierwszy blok po starcie
constexpr uint8_t  SAMPLES_PER_BLOCK   = 15;                     // strzalow w bloku
constexpr uint32_t SAMPLE_GAP_MS       = 100;                    // odstep strzalow (wygasniecie poglosu w zbiorniku)
constexpr uint32_t ECHO_TIMEOUT_US     = 30000;                  // limit pulseIn (ok. 5 m); brak echa = 0
constexpr float    SOUND_SPEED_MPS     = 343.0f;                 // ok. 20 C (bez kompensacji temperatury)
constexpr int32_t  DIST_MIN_CM         = 20;                     // martwa strefa czujnika (tez min. glowica -> 100 %)
constexpr int32_t  DIST_MAX_MARGIN_CM  = 30;                     // dalej niz dno + 30 cm = odrzucone
constexpr float    SPREAD_CM           = 3.0f;                   // pas wokol mediany
constexpr uint8_t  MIN_GOOD_SAMPLES    = 8;                      // min. probek w pasie (z 15)
constexpr uint8_t  FAIL_BLOCKS_LIMIT   = 6;                      // kolejne bledne bloki -> SENSOR_FAIL (ok. 1 h przy 10 min)

// ---------------- WATCHDOG / SELF-DIAGNOSTYKA ----------------
constexpr uint32_t WDT_TIMEOUT_MS = 15000;

// ---------------- KLUCZE ENCJI ----------------
const char* K_DISTANCE = "odleglosc";
const char* K_LEVEL    = "poziom";
const char* K_PERCENT  = "napelnienie";
const char* K_VOLUME   = "objetosc";
const char* K_CFG_BOTTOM   = "odleglosc_dna";      // number, config (#90)
const char* K_CFG_FULL     = "poziom_100";
const char* K_CFG_CAPACITY = "pojemnosc";
const char* K_CFG_INTERVAL = "interwal_pomiaru";

static_assert(SAMPLES_PER_BLOCK <= SZ_MAX_SAMPLES, "za duzo probek w bloku");
static_assert(MIN_GOOD_SAMPLES <= SAMPLES_PER_BLOCK, "MIN_GOOD_SAMPLES > SAMPLES_PER_BLOCK");
static_assert(CFG_BOTTOM_DEFAULT_CM - CFG_FULL_DEFAULT_CM >= DIST_MIN_CM, "domyslna geometria w martwej strefie");
static_assert((CFG_BOTTOM_MAX_CM + DIST_MAX_MARGIN_CM) * 20000.0 / 343.0 < ECHO_TIMEOUT_US, "zakres poza limitem pulseIn");

// ---------------- OBIEKTY ----------------
CcApp app;
CcMqttSession& mqtt = app.mqtt;
CcWifi& wifi = app.wifi;
CcSelfDiag& selfDiag = app.selfDiag;
CcDiagnostics& diag = app.diag;
int flagSensorFail = -1;

// ---------------- USTAWIENIA (#90) ----------------
CcSettings settings;
int sBottom = -1, sFull = -1, sCapacity = -1, sInterval = -1;          // indeksy w settings
int cmdBottom = -1, cmdFull = -1, cmdCapacity = -1, cmdInterval = -1;  // indeksy polecen (z app.addCommand)

// ---------------- STAN POMIARU ----------------
SzFilterParams filterParams;
SzTank tank;
SzFailCounter failCounter;
float samples[SAMPLES_PER_BLOCK];
uint8_t sampleCount = 0;
bool blockActive = false;
uint32_t nextBlockAt = 0;       // millis() startu nastepnego bloku
uint32_t lastShotAt = 0;
uint32_t lastBlockAt = 0;       // millis() konca ostatniego bloku
SzBlockResult lastBlock;        // ostatni blok (dobry albo bledny)
SzBlockResult lastGood;         // ostatni dobry blok
SzLevel lastLevel;
bool haveGood = false;
bool publishPending = false;    // wynik albo puste stany czekaja na gotowa sesje
uint32_t blockCounter = 0;

// =====================================================
// USTAWIENIA: geometria i interwal (#90)
// =====================================================
uint32_t measureIntervalMs() { return (uint32_t)settings.get((uint8_t)sInterval) * 60000UL; }

// Geometria z ustawien -> przeliczenie i granica filtra (od razu, takze dla bloku w toku: filtr liczy sie na koncu bloku).
void applyGeometry() {
  tank.bottomCm = (float)settings.get((uint8_t)sBottom);
  tank.fullCm = (float)settings.get((uint8_t)sFull);
  tank.capacityL = (float)settings.get((uint8_t)sCapacity);
  filterParams.maxCm = tank.bottomCm + (float)DIST_MAX_MARGIN_CM;
}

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
  lastBlockAt = now;
  lastBlock = szFilterBlock(samples, sampleCount, filterParams);
  bool flagChanged = failCounter.update(lastBlock.ok());

  if (lastBlock.ok()) {
    lastGood = lastBlock;
    lastLevel = szLevelFromDistance(lastBlock.distanceCm, tank);
    haveGood = true;
    publishPending = true;
    nextBlockAt = now + measureIntervalMs();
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
    CC_LOG("[POMIAR] Awaria czujnika poziomu: %s\n", failCounter.failed() ? "TAK (SENSOR_FAIL)" : "koniec");
  }
  if (flagSensorFail >= 0) selfDiag.setAppFlag((uint8_t)flagSensorFail, failCounter.failed());
  app.publishDiagnosticsNow();   // stan pomiaru (tylko przy gotowej sesji)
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
bool pubLevel() {   // wielkosci zalezne od geometrii
  return app.publishFloat(K_LEVEL, lastLevel.levelCm, true, 1) &&
         app.publishFloat(K_PERCENT, lastLevel.percent, true, 1) &&
         app.publishFloat(K_VOLUME, lastLevel.volumeM3, true, 2);
}

bool pubMeasurements() {
  if (lastBlock.ok()) return app.publishFloat(K_DISTANCE, lastGood.distanceCm, true, 1) && pubLevel();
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

bool pubConfig() {
  return app.publishInt(K_CFG_BOTTOM, settings.get((uint8_t)sBottom)) &&
         app.publishInt(K_CFG_FULL, settings.get((uint8_t)sFull)) &&
         app.publishInt(K_CFG_CAPACITY, settings.get((uint8_t)sCapacity)) &&
         app.publishInt(K_CFG_INTERVAL, settings.get((uint8_t)sInterval));
}

bool syncStates() {
  bool ok = pubConfig() && pubMeasurements();
  if (ok) publishPending = false;
  return ok;
}

// =====================================================
// DISCOVERY (homeassistant/<typ>/szambo/<klucz>/config; diagnostyke biblioteki CcApp publikuje po tych encjach)
// =====================================================
// Ustawienie (#90): number w kategorii config, pole do wpisania, liczby calkowite.
CcHaEntity configNumber(const char* key, const char* name, const char* deviceClass, const char* unit, const char* icon,
                        int32_t minV, int32_t maxV) {
  CcHaEntity e = CcHaDiscovery::entity("number", key, name, true);
  e.entityCategory = "config"; e.mode = "box"; e.deviceClass = deviceClass; e.unit = unit; e.icon = icon;
  e.hasRange = true; e.minValue = (float)minV; e.maxValue = (float)maxV; e.step = 1;
  return e;
}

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
  ok &= app.publishEntity(configNumber(K_CFG_BOTTOM, "Odległość czujnika od dna", "distance", "cm", "mdi:arrow-collapse-down",
                                       CFG_BOTTOM_MIN_CM, CFG_BOTTOM_MAX_CM));
  ok &= app.publishEntity(configNumber(K_CFG_FULL, "Poziom cieczy przy 100 %", "distance", "cm", "mdi:arrow-collapse-up",
                                       CFG_FULL_MIN_CM, CFG_FULL_MAX_CM));
  ok &= app.publishEntity(configNumber(K_CFG_CAPACITY, "Pojemność przy 100 %", "volume_storage", "L", "mdi:storage-tank",
                                       CFG_CAPACITY_MIN_L, CFG_CAPACITY_MAX_L));
  ok &= app.publishEntity(configNumber(K_CFG_INTERVAL, "Interwał pomiaru", "duration", "min", "mdi:timer-outline",
                                       CFG_INTERVAL_MIN_MIN, CFG_INTERVAL_MAX_MIN));
  return ok;
}

// Encje diagnostyczne szkicu (biblioteczne dodaje CcApp). Liczby probek i kolejnych bledow tylko w konsoli (pomiar) i logu (#90).
void setupDiagnostics() {
  CcEntry e;
  e = CcEntry(); e.key = "stan_pomiaru"; e.name = "Stan pomiaru"; e.icon = "mdi:check-network-outline";
  e.value = [](char* o, size_t s) { snprintf(o, s, "%s", szStatusText(lastBlock.status)); };
  diag.add(e);
}

// =====================================================
// POLECENIA: ustawienia z HA (#90)
// =====================================================
// Zla wartosc (zakres albo uklad pol) jest odrzucana; stan publikujemy zawsze, wiec pole w HA wraca do obecnej.
// Wartosc nieliczbowa odrzuca juz CcMqttSession (licznik odrzuconych polecen), bez wywolania tej funkcji i bez publikacji.
void executeNumber(uint8_t index, float value) {
  int s = -1;
  const char* key = nullptr;
  if ((int)index == cmdBottom) { s = sBottom; key = K_CFG_BOTTOM; }
  else if ((int)index == cmdFull) { s = sFull; key = K_CFG_FULL; }
  else if ((int)index == cmdCapacity) { s = sCapacity; key = K_CFG_CAPACITY; }
  else if ((int)index == cmdInterval) { s = sInterval; key = K_CFG_INTERVAL; }
  if (s < 0) return;

  long v = (value > -1e6f && value < 1e6f) ? lroundf(value) : -1;   // lroundf poza zakresem long = UB; -1 = poza kazdym zakresem
  int32_t bottom = (s == sBottom) ? (int32_t)v : settings.get((uint8_t)sBottom);
  int32_t full = (s == sFull) ? (int32_t)v : settings.get((uint8_t)sFull);
  bool geometry = (s == sBottom || s == sFull || s == sCapacity);
  bool changed = (int32_t)v != settings.get((uint8_t)s);
  if (!settings.inRange((uint8_t)s, (int32_t)v)) {
    CC_LOG("[USTAWIENIA] %s: odrzucono %.2f (poza zakresem)\n", key, (double)value);
  } else if (!szGeometryValid(bottom, full, DIST_MIN_CM)) {
    CC_LOG("[USTAWIENIA] %s: odrzucono %ld (glowica %ld cm nad poziomem 100 %%, min. %ld cm)\n", key, v,
           (long)(bottom - full), (long)DIST_MIN_CM);
  } else if (changed && settings.set((uint8_t)s, (int32_t)v, millis())) {
    CC_LOG("[USTAWIENIA] %s = %ld\n", key, v);
    if (geometry) {
      applyGeometry();
      if (haveGood) lastLevel = szLevelFromDistance(lastGood.distanceCm, tank);
      if (lastBlock.ok() && mqtt.ready()) pubLevel();   // przeliczony wynik ostatniego dobrego bloku; inaczej nic
    } else if (lastBlock.ok() && !blockActive) {
      nextBlockAt = szNextBlockAt(lastBlockAt, measureIntervalMs(), millis());
    }
  }
  app.publishInt(key, settings.get((uint8_t)s));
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
  CC_LOG("Pomiar: %s | probki %u/%u | kolejne bledy %u/%u | nastepny blok za %lu s\n", szStatusText(lastBlock.status),
         (unsigned)lastBlock.good, (unsigned)lastBlock.total, (unsigned)failCounter.consecutive, (unsigned)FAIL_BLOCKS_LIMIT,
         blockActive ? 0UL : (unsigned long)((nextBlockAt - millis()) / 1000UL));
}

// =====================================================
// SETUP / LOOP
// =====================================================
// Ustawienia z NVS (#90). Uklad pol sprawdzamy tez po odczycie (uszkodzony zapis): wtedy geometria domyslna.
void loadSettings() {
  settings.begin("szambo", CFG_COMMIT_DELAY_MS);
  sBottom = settings.add("dno_cm", CFG_BOTTOM_DEFAULT_CM, CFG_BOTTOM_MIN_CM, CFG_BOTTOM_MAX_CM);
  sFull = settings.add("pelny_cm", CFG_FULL_DEFAULT_CM, CFG_FULL_MIN_CM, CFG_FULL_MAX_CM);
  sCapacity = settings.add("pojemnosc_l", CFG_CAPACITY_DEFAULT_L, CFG_CAPACITY_MIN_L, CFG_CAPACITY_MAX_L);
  sInterval = settings.add("interwal_min", CFG_INTERVAL_DEFAULT_MIN, CFG_INTERVAL_MIN_MIN, CFG_INTERVAL_MAX_MIN);
  settings.load();
  if (!szGeometryValid(settings.get((uint8_t)sBottom), settings.get((uint8_t)sFull), DIST_MIN_CM)) {
    CC_LOG("[USTAWIENIA] Zly uklad geometrii w NVS (dno %ld, 100 %% %ld cm); domyslne.\n",
           (long)settings.get((uint8_t)sBottom), (long)settings.get((uint8_t)sFull));
    settings.set((uint8_t)sBottom, CFG_BOTTOM_DEFAULT_CM, millis());
    settings.set((uint8_t)sFull, CFG_FULL_DEFAULT_CM, millis());
  }
  applyGeometry();
}

void setup() {
  // Stan bezpieczny: Trig w stanie niskim, Echo jako wejscie (sterownik nie ma wyjsc wykonawczych).
  pinMode(PIN_TRIG, OUTPUT);
  digitalWrite(PIN_TRIG, LOW);
  pinMode(PIN_ECHO, INPUT);

  ccSerialBegin(115200);
  delay(300);
  CC_LOG("\n========================================\n ESP32 SZAMBO CONTROLLER %s (ControllerCore %s)\n========================================\n",
         FW_VERSION, CC_VERSION);

  filterParams.minCm = (float)DIST_MIN_CM;
  filterParams.spreadCm = SPREAD_CM;
  filterParams.minGood = MIN_GOOD_SAMPLES;
  failCounter.limit = FAIL_BLOCKS_LIMIT;

  CcAppConfig cfg;
  cfg.prefix = DEVICE_PREFIX;
  cfg.deviceName = DEVICE_NAME;
  cfg.model = DEVICE_MODEL;
  cfg.swVersion = FW_VERSION;
  cfg.bootNamespace = "szambo";
  cfg.bootKey = "boots";
  cfg.watchdogMs = WDT_TIMEOUT_MS;
  ccConfigFromSecrets(cfg);   // Wi-Fi, MQTT i haslo OTA z CcSecrets; reszta Wi-Fi i WEAK_WIFI (-80 dBm) to domyslne biblioteki
  cfg.ota.hostname = OTA_HOSTNAME;
  cfg.mqtt.clientId = MQTT_CLIENT_ID;

  app.beginBoot(cfg);   // licznik startow (log z powodem resetu) i watchdog
  loadSettings();
  CC_LOG("[START] Zbiornik: dno %ld cm od glowicy, 100 %% = %ld cm, %ld L, pomiar co %ld min. Pierwszy pomiar za %lu s.\n",
         (long)settings.get((uint8_t)sBottom), (long)settings.get((uint8_t)sFull), (long)settings.get((uint8_t)sCapacity),
         (long)settings.get((uint8_t)sInterval), (unsigned long)(FIRST_BLOCK_DELAY_MS / 1000UL));
  nextBlockAt = millis() + FIRST_BLOCK_DELAY_MS;

  // Moduly ControllerCore: Wi-Fi, OTA, self-diagnostyka, diagnostyka, discovery, sesja MQTT, konsola.
  app.begin(cfg);
  flagSensorFail = selfDiag.addAppFlag("SENSOR_FAIL");
  setupDiagnostics();
  cmdBottom = app.addCommand(K_CFG_BOTTOM, CcCmdKind::Number);       // szambo/odleglosc_dna/set (liczba)
  cmdFull = app.addCommand(K_CFG_FULL, CcCmdKind::Number);           // szambo/poziom_100/set
  cmdCapacity = app.addCommand(K_CFG_CAPACITY, CcCmdKind::Number);   // szambo/pojemnosc/set
  cmdInterval = app.addCommand(K_CFG_INTERVAL, CcCmdKind::Number);   // szambo/interwal_pomiaru/set
  mqtt.onExecuteNumber(executeNumber);
  mqtt.onSync(syncStates);
  app.onDiscovery(publishDiscovery);
  app.onDiagnosticsLog(logDiagnostics);
  app.console.onCommand(consoleCommand);

  CC_LOG("[START] Inicjalizacja zakonczona.\n");
}

void loop() {
  app.loopBegin();   // self-diag, Wi-Fi, OTA, sesja MQTT, konsola
  settings.loop(millis());   // zapis zmienionych ustawien do NVS po CFG_COMMIT_DELAY_MS
  measureStep();     // millis() biezace: "zmierz" z konsoli ustawia nextBlockAt w loopBegin()
  publishStep();
  app.loopEnd();     // diagnostyka co 5 min, RSSI, pomiar petli, "Problem sterownika", watchdog
  delay(5);
}
