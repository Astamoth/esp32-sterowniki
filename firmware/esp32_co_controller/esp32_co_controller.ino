// =====================================================
// ESP32-C6 CO CONTROLLER 1.6R  (sterownik pompy obiegowej CO, kuchnia kaflowa z plaszczem wodnym)
// =====================================================
// Plytka: nanoESP32-C6 v1.0. Biblioteki: ControllerCore 1.8.0, PubSubClient, LovyanGFX 1.3.0.
// Arduino IDE (Narzedzia): Plytka "ESP32C6 Dev Module", USB CDC On Boot: Enabled,
//   Partition Scheme: wybierz schemat z OTA i ok. 1,9 MB na aplikacje (np. "Minimal SPIFFS (1.9MB APP with OTA...)"),
//   bo firmware z LovyanGFX i Wi-Fi jest wiekszy od domyslnej partycji.
// Wymaga biblioteki CcSecrets (wspolny plik z haslami: Dokumenty/Arduino/libraries/CcSecrets/src/CcSecrets.h).
//
// 1.6R (#101): dotyk (XPT2046): dotkniecie nastawy na ekranie otwiera ekran nastawy (duze cyfry, strzalki w gore i w dol,
//   krok SETPOINT_STEP); po SETPOINT_EDIT_TIMEOUT_MS bez dotyku zapis ta sama sciezka co polecenie z HA i powrot. Przy wygaszonym
//   ekranie dotyk tylko budzi. Wymaga kalibracji (TOUCH_CALIBRATION ze szkicu firmware/esp32_co_touch_calibration).
// 1.6R (#96): koniec OTA zapisuje zmieniona nastawe do NVS od razu (zmiana sprzed < 10 s nie przepada przy restarcie).
// 1.6R (#104): trend zasilania w HA (co/trend_zasilania) w C/h z 1 miejscem po przecinku (bylo C/min, 2 miejsca); temat i unique_id
//   bez zmian. Obliczanie trendu i progi koloru cyfr na ekranie nadal w C/min.
// 1.6R (#105): ControllerCore 1.8.0: zanik i powrot Wi-Fi nie blokuja petli (limit wysylania MQTT, start sesji w osobnym obiegu).
//   Kod szkicu bez zmian.
// 1.5R (#89): podswietlenie od startu wg czujnika obecnosci (bez stanu "wlaczone do pierwszego impulsu": po restarcie bez ruchu
//   gasnie po BACKLIGHT_OFF_DELAY_MS, skroconym z 10 s do 5 s); przelacznik HA "Podswietlenie ekranu CO" (co/podswietlenie):
//   ON = swieci zawsze, po restarcie OFF.
// 1.5R (#85): "Stan i powod pracy pompy CO" (co/pompa_powod) jako zwykly sensor, nie diagnostyczny; temat i unique_id bez zmian.
// 1.5R: ControllerCore 1.7.0; stan pompy publikowany co PUMP_PUBLISH_MS liczone od millis() (#71);
//   polecenia konsoli czujniki i czujnik_zasilania (#73); awaria czujnika powrotu = SENSOR_FAIL (bez wplywu na pompe),
//   przy bledzie odczytu DS18B20 temperatura nie jest publikowana, od 3. bledu None (#78).
//   Poprawki z przegladu wydania (#82): komentarz WEAK_WIFI (D-2); polecenie czujniki po podlaczeniu czujnikow
//   dopiero po starcie pokazuje odczyty (D-3); regula "blad odczytu DS18B20 = bez publikacji" z CcDs18b20::stale() (R-2).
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
//     w ogole nie sa tworzone, a brak czujnika powrotu przy starcie NIE jest awaria (awaria
//     czujnika powrotu wykrytego przy starcie = SENSOR_FAIL, #78, pompa bez zmian). Po podlaczeniu drugiego czujnika
//     wystarczy zrestartowac sterownik (przycisk EN lub OTA).
//   * Dwa czujniki przy pierwszym uruchomieniu (brak zapisanego adresu) = nie wiadomo, ktory jest zasilaniem:
//     SENSOR_FAIL (pompa ON). Podlacz wtedy tylko czujnik zasilania i zrestartuj.
//   * WYMIANA czujnika zasilania (#73, konsola: Serial albo co/konsola): "czujniki" = lista z magistrali (adres, temperatura,
//     rola), "czujnik_zasilania <adres> tak" = zapis nowego adresu i restart, "czujnik_zasilania zapomnij tak" = skasowanie
//     adresu i restart (dalej przypisanie automatyczne). Przed restartem zapis nastawy i licznika postoju.
// =====================================================

#include <ControllerCore.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <Preferences.h>
#include <math.h>
#include "CoPumpLogic.h"
#include "CoTrend.h"
#include "CoPresence.h"
#include "CoSetpointEdit.h"
#include "CoDisplay.h"

constexpr const char* FW_VERSION = "1.6R";

// WEAK_WIFI: prog RSSI z ControllerCore (domyslnie -80 dBm od 1.7.0, CcSelfDiagConfig::weakRssiDbm); szkic go nie ustawia.

// ===================================================================
// WIFI / MQTT / OTA
// ===================================================================
// Dane dostepowe z biblioteki CcSecrets (wspolny plik z haslami dla wszystkich kontrolerow, zob. templates/CcSecrets w repozytorium).
// Uwaga: include musi byc bezwarunkowy (w #if __has_include IDE nie znajdzie biblioteki).
#include <CcSecrets.h>
#include <CcSecretsConfig.h>   // ccConfigFromSecrets(cfg): Wi-Fi, MQTT, haslo OTA (ControllerCore 1.7.0)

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
constexpr uint8_t TFT_SCK = 21, TFT_MOSI = 19, TFT_MISO = 20, TFT_CS = 18, TFT_DC = 22, TFT_RST = 23;   // MISO: tylko dotyk
constexpr uint8_t TFT_LED = 1;        // podswietlenie (wprost na wyprowadzenie LED wyswietlacza); HIGH = wlaczone
constexpr uint8_t PRESENCE_PIN = 6;   // LD2410B, wyjscie OUT (3,3 V, HIGH = obecnosc); pin 1 sensora (ticket #54)
constexpr uint32_t BACKLIGHT_OFF_DELAY_MS = 5000UL;    // brak obecnosci przez tyle = podswietlenie wylaczone; LD2410B sam
                                                       // trzyma OUT ok. 5 s po ruchu, wiec efektywnie ok. 10 s (#89)
constexpr uint8_t TFT_T_CS = 10;      // dotyk XPT2046 (#101); do inicjalizacji ekranu HIGH (nieaktywny na wspolnej magistrali)
constexpr uint8_t TFT_T_IRQ = 11;     // LOW = nacisk (odczyt panelu tylko wtedy)
// Kalibracja dotyku (#101): 8 wartosci wypisanych przez szkic firmware/esp32_co_touch_calibration. Same zera = dotyk wylaczony.
const uint16_t TOUCH_CALIBRATION[8] = {233, 3917, 238, 229, 3799, 3875, 3866, 252};

// ---------------- KLUCZE ENCJI (1.4R, #63): stan co/<klucz>, polecenie co/<klucz>/set ----------------
const char* K_MANUAL   = "pompa_reczne";      // switch (polecenie ON/OFF)
const char* K_SETPOINT = "nastawa";           // number (polecenie liczbowe)
const char* K_SUPPLY   = "temp_zasilanie";
const char* K_RETURN   = "temp_powrot";
const char* K_DELTA    = "delta_t";
const char* K_TREND    = "trend_zasilania";   // C/h (#104); "None" = brak trendu (ticket #52)
const char* K_PUMP     = "pompa_powod";
const char* K_BACKLIGHT = "podswietlenie";    // switch: override podswietlenia (#89)
int cmdManual = -1, cmdSetpoint = -1, cmdBacklight = -1;         // indeksy tematow polecen (z app.addCommand)

// Odczyty z basenu (tylko do wyswietlania): tematy sterownika basenu 5.6R (#63).
const char* POOL_TEMP_TOPIC   = "basen/temp_powietrza";
const char* POOL_HUM_TOPIC    = "basen/wilgotnosc";
const char* POOL_PRESS_TOPIC  = "basen/cisnienie";
const char* POOL_STATUS_TOPIC = "basen/status";

// ---------------- PARAMETRY ----------------
constexpr uint32_t WDT_TIMEOUT_MS = 15000UL;
constexpr uint32_t SENSOR_PUBLISH_MS = 5000UL;                 // publikacja pomiarow (co probke)
constexpr uint32_t PUMP_PUBLISH_MS = 60000UL;                  // cykliczna publikacja stanu pompy
constexpr float TREND_MIN_PER_HOUR = 60.0f;                    // #104: trend liczony w C/min (CoTrend.h), do HA w C/h
// Diagnostyka do HA i log co 5 min: CcApp (CcAppConfig::diagnosticsIntervalMs).
constexpr uint32_t SUPPLY_RESCAN_MS = 30000UL;                 // ponawianie przypisania czujnika zasilania
constexpr uint32_t SERVICE_RESTART_DELAY_MS = 1000UL;          // #73: restart po poleceniu czujnik_zasilania (odpowiedz konsoli zdazy wyjsc)
constexpr int32_t SETPOINT_DEFAULT = 300, SETPOINT_MIN = 200, SETPOINT_MAX = 400;   // 0,1 C
constexpr int32_t SETPOINT_STEP = 5;                           // #101: krok strzalek na ekranie nastawy (0,1 C)
constexpr uint32_t SETPOINT_EDIT_TIMEOUT_MS = 10000UL;         // #101: tyle bez dotyku = zapis nastawy i powrot do ekranu glownego
constexpr uint32_t SETPOINT_REPEAT_DELAY_MS = 600UL;           // #101: przytrzymanie strzalki: pierwsze powtorzenie po tylu ms
constexpr uint32_t SETPOINT_REPEAT_MS = 250UL;                 //        kolejne co tyle ms
constexpr uint32_t TOUCH_STUCK_MS = 20000UL;                   // #101: nacisk dluzszy = zawieszony dotyk (ignorowany do puszczenia)
constexpr uint8_t TOUCH_PRESS_SAMPLES = 3;                     // #101: tyle kolejnych probek z dotykiem = nacisk (odpornosc na zaklocenia)
constexpr uint8_t TOUCH_RELEASE_SAMPLES = 3;                   //        tyle kolejnych probek bez dotyku = puszczenie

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
CoDisplay display(TFT_SCK, TFT_MOSI, TFT_MISO, TFT_DC, TFT_CS, TFT_RST, TFT_T_CS, TFT_T_IRQ);
SetpointEdit setpointEdit;      // #101: ekran nastawy z dotyku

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
PresenceBacklight presence;   // podswietlenie wg obecnosci (#54, #89); bez czujnika (OUT nigdy HIGH) gasnie po starcie
bool backlightOn = true;
bool backlightForced = false;   // #89: przelacznik "Podswietlenie ekranu CO" (ON = swieci zawsze); po restarcie zawsze OFF
int supplyIdx = -1, returnIdx = -1;
bool supplyAssigned = false, returnPresent = false, supplyAmbiguous = false;
uint8_t supplyRom[8] = {0};
uint8_t returnRom[8] = {0};
int8_t foundIdx[CcDs18b20::MaxSensors * 2];    // #73: indeks w ds dla czujnikow z ostatniego wyszukiwania (-1 = bez odczytu)
bool foundRegistered = false;
bool restartPending = false;                     // #73: restart serwisowy po zmianie adresu czujnika zasilania
uint32_t restartRequestedAt = 0;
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
      memcpy(returnRom, rom, 8);
      char t[28]; CcDs18b20::formatRom(rom, t, sizeof(t));
      CC_LOG("[CZUJNIK] Powrot: %s\n", t);
      return;
    }
  }
  CC_LOG("[CZUJNIK] Czujnik powrotu: brak (zaslepka).\n");
}

// #73: pozostale czujniki z ostatniego wyszukiwania dostaja odczyt tylko do podgladu w poleceniu "czujniki"
// (np. nowy czujnik zasilania po wymianie). Nie wplywaja na sterowanie. Raz, bo addSensor tylko dopisuje.
// #82 (D-3): bez czujnikow przy starcie flaga zostaje false, wiec rejestracja odbedzie sie po pozniejszym przypisaniu.
void registerFound() {
  if (foundRegistered || ds.foundCount() == 0) return;
  foundRegistered = true;
  memset(foundIdx, -1, sizeof(foundIdx));
  for (int i = 0; i < ds.foundCount() && i < (int)sizeof(foundIdx); i++) {
    const uint8_t* rom = ds.foundRom(i);
    if (supplyAssigned && romEquals(rom, supplyRom)) foundIdx[i] = (int8_t)supplyIdx;
    else if (returnPresent && romEquals(rom, returnRom)) foundIdx[i] = (int8_t)returnIdx;
    else foundIdx[i] = (int8_t)ds.addSensor(rom);   // -1, gdy brak miejsca
  }
}

// =====================================================
// KONSOLA (#73): wymiana czujnika zasilania bez kasowania NVS z komputera
// =====================================================
// Adres "28:FF:01:..." (separator ':' lub '-' albo bez), rodzina 0x28 i poprawne CRC.
static bool parseRom(const char* text, uint8_t* rom) {
  int n = 0, nib = -1;
  for (const char* c = text; *c; c++) {
    int v;
    if (*c >= '0' && *c <= '9') v = *c - '0';
    else if (*c >= 'a' && *c <= 'f') v = *c - 'a' + 10;
    else if (*c >= 'A' && *c <= 'F') v = *c - 'A' + 10;
    else if (*c == ':' || *c == '-') continue;
    else return false;
    if (nib < 0) { nib = v; continue; }
    if (n >= 8) return false;
    rom[n++] = (uint8_t)(nib << 4 | v);
    nib = -1;
  }
  return n == 8 && nib < 0 && rom[0] == 0x28 && CcOneWireBus::crc8(rom, 7) == rom[7];
}

static int foundIndexOf(const uint8_t* rom) {
  for (int i = 0; i < ds.foundCount(); i++)
    if (romEquals(ds.foundRom(i), rom)) return i;
  return -1;
}

void requestServiceRestart(const CcConsole::ReplyFn& reply) {
  reply("restart sterownika za 1 s (pompa OFF do pierwszego odczytu, nastawa i postoj zachowane)");
  restartPending = true;
  restartRequestedAt = millis();
}

void serviceRestart() {
  restartPending = false;
  settings.flush();
  idleCounter.flush();
  CC_LOG("[CZUJNIK] Restart serwisowy (zmiana czujnika zasilania).\n");
  ESP.restart();
}

bool consoleCommand(const char* cmd, const char* args, const CcConsole::ReplyFn& reply) {
  char line[80], rom[28];
  if (strcmp(cmd, "czujniki") == 0) {
    uint8_t saved[8];
    bool haveSaved = loadSupplyRom(saved);
    if (haveSaved) CcDs18b20::formatRom(saved, rom, sizeof(rom)); else snprintf(rom, sizeof(rom), "brak");
    snprintf(line, sizeof(line), "czujniki: %d na magistrali (od startu), zapisany adres zasilania: %s", ds.foundCount(), rom);
    reply(line);
    for (int i = 0; i < ds.foundCount(); i++) {
      const uint8_t* r = ds.foundRom(i);
      int idx = i < (int)sizeof(foundIdx) && foundRegistered ? foundIdx[i] : -1;
      const char* role = (supplyAssigned && romEquals(r, supplyRom)) ? "zasilanie"
                       : (returnPresent && romEquals(r, returnRom)) ? "powrot" : "nieprzypisany";
      CcDs18b20::formatRom(r, rom, sizeof(rom));
      if (idx >= 0 && ds.valid(idx)) snprintf(line, sizeof(line), "%s: %.1f C, %s", rom, (double)ds.value(idx), role);
      else snprintf(line, sizeof(line), "%s: brak odczytu, %s", rom, role);
      reply(line);
    }
    if (haveSaved && foundIndexOf(saved) < 0) {
      CcDs18b20::formatRom(saved, rom, sizeof(rom));
      snprintf(line, sizeof(line), "%s: brak na magistrali, zasilanie (zapisany)", rom);
      reply(line);
    }
    return true;
  }
  if (strcmp(cmd, "czujnik_zasilania") == 0) {
    char a[64], *word2 = nullptr;
    snprintf(a, sizeof(a), "%s", args ? args : "");
    char* sp = strchr(a, ' ');
    if (sp) { *sp = '\0'; word2 = sp + 1; while (*word2 == ' ') word2++; }
    bool confirmed = word2 && strcmp(word2, "tak") == 0;
    if (!a[0] || !confirmed) {
      reply("czujnik_zasilania: wyslij \"czujnik_zasilania <adres> tak\" albo \"czujnik_zasilania zapomnij tak\" (adresy: czujniki)");
      return true;
    }
    if (strcmp(a, "zapomnij") == 0) {
      Preferences p;
      if (p.begin("co", false)) { p.remove("sup_rom"); p.end(); }
      CC_LOG("[CZUJNIK] Zapomniano adres czujnika zasilania.\n");
      reply("czujnik_zasilania: zapomniany; po restarcie przypisanie automatyczne, gdy na magistrali jest dokladnie jeden czujnik");
      requestServiceRestart(reply);
      return true;
    }
    uint8_t r[8];
    if (!parseRom(a, r)) { reply("czujnik_zasilania: niepoprawny adres (oczekiwano 28:XX:XX:XX:XX:XX:XX:XX z poprawnym CRC)"); return true; }
    if (foundIndexOf(r) < 0) { reply("czujnik_zasilania: adresu nie ma na magistrali (lista: czujniki)"); return true; }
    if (supplyAssigned && romEquals(r, supplyRom)) { reply("czujnik_zasilania: to juz jest czujnik zasilania"); return true; }
    saveSupplyRom(r);
    CcDs18b20::formatRom(r, rom, sizeof(rom));
    CC_LOG("[CZUJNIK] Nowy adres czujnika zasilania: %s\n", rom);
    snprintf(line, sizeof(line), "czujnik_zasilania: zapisano %s", rom);
    reply(line);
    requestServiceRestart(reply);
    return true;
  }
  if (strcmp(cmd, "pomoc") == 0 || strcmp(cmd, "help") == 0) {
    reply("co: czujniki | czujnik_zasilania <adres> tak | czujnik_zasilania zapomnij tak");
    return false;   // dalej lista polecen wbudowanych
  }
  return false;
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
bool pubBacklight() { return app.publishOnOff(K_BACKLIGHT, backlightForced); }
bool pubPump() {
  bool ok = app.publishText(K_PUMP, coReasonText(logic.reason()));
  if (ok) { lastPublishedReason = logic.reason(); reasonPublishedOnce = true; lastPumpPublish = millis(); }
  return ok;
}
// #78 (N-9): przy bledzie odczytu (1-2 z rzedu, wartosc jeszcze wazna dla sterowania) nie publikujemy: HA zostaje
// z ostatnim dobrym odczytem i jego czasem; od 3. bledu "None" i SENSOR_FAIL.
static bool dsStale(int idx) { return idx >= 0 && ds.stale(idx); }   // regula w CcDs18b20::stale() (#82, R-2)

bool pubMeasurements() {
  bool sv = supplyAssigned && ds.valid(supplyIdx);
  float s = sv ? ds.value(supplyIdx) : 0;
  bool staleS = supplyAssigned && dsStale(supplyIdx);
  bool ok = true;
  if (!staleS) ok &= app.publishFloat(K_SUPPLY, s, sv, 1);
  ok &= app.publishFloat(K_TREND, supplyTrend.perMin() * TREND_MIN_PER_HOUR, supplyTrend.valid(), 1);
  if (returnPresent) {
    bool rv = ds.valid(returnIdx);
    float r = rv ? ds.value(returnIdx) : 0;
    bool staleR = dsStale(returnIdx);
    if (!staleR) ok &= app.publishFloat(K_RETURN, r, rv, 1);
    if (!staleS && !staleR) ok &= app.publishFloat(K_DELTA, s - r, sv && rv, 1);
  }
  return ok;
}
bool syncStates() {
  return pubManual() && pubBacklight() && pubSetpoint() && pubPump() && pubMeasurements();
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

  e = CcHaDiscovery::entity("switch", K_BACKLIGHT, "Podświetlenie ekranu CO", true);   // #89: ON = swieci zawsze, OFF = wg obecnosci
  e.payloadOn = "ON"; e.payloadOff = "OFF"; e.stateOn = "ON"; e.stateOff = "OFF"; e.icon = "mdi:monitor-shimmer";
  ok &= app.publishEntity(e);

  e = CcHaDiscovery::entity("number", K_SETPOINT, "Temperatura załączania pompy CO", true);
  e.unit = "°C"; e.deviceClass = "temperature"; e.mode = "box"; e.icon = "mdi:thermometer-chevron-up";
  e.hasRange = true; e.minValue = SETPOINT_MIN / 10.0f; e.maxValue = SETPOINT_MAX / 10.0f; e.step = 0.1f;
  ok &= app.publishEntity(e);

  ok &= app.publishEntity(CcHaDiscovery::measurement(K_SUPPLY, "Temperatura zasilania CO", "temperature", "°C", 1));

  e = CcHaDiscovery::measurement(K_TREND, "Trend temperatury zasilania CO", nullptr, "°C/h", 1);
  e.icon = "mdi:chart-line-variant";
  ok &= app.publishEntity(e);

  if (returnPresent) {   // zaslepka: bez czujnika powrotu nie tworzymy encji powrotu i DeltaT
    ok &= app.publishEntity(CcHaDiscovery::measurement(K_RETURN, "Temperatura powrotu CO", "temperature", "°C", 1));
    e = CcHaDiscovery::measurement(K_DELTA, "Różnica temperatur zasilanie-powrót", nullptr, "K", 1);
    e.icon = "mdi:thermometer-lines";
    ok &= app.publishEntity(e);
  }

  e = CcHaDiscovery::entity("sensor", K_PUMP, "Stan i powód pracy pompy CO");
  e.icon = "mdi:pump";   // #85: stan pompy to sensor (jedyna encja CO mowiaca, czy pompa pracuje), nie diagnostyka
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
  } else if ((int)index == cmdBacklight) {   // #89: override podswietlenia (tylko ekran, nie sterowanie)
    backlightForced = on;
    CC_LOG("[EKRAN] Podswietlenie stale: %s\n", on ? "ON" : "OFF");
    pubBacklight();
  }
}

// Jedna sciezka zmiany nastawy dla HA i dotyku (#101): zakres sprawdza CcSettings, zapis do NVS po opoznieniu, publikacja zawsze
// (potwierdza przyjeta wartosc albo cofa suwak w HA; bez sesji MQTT stan wyjdzie przy synchronizacji).
void applySetpoint(int32_t tenths, const char* source) {
  if (settings.set((uint8_t)kSetpoint, tenths, millis())) {
    CC_LOG("[NASTAWA] %s: %ld.%ld C\n", source, (long)(tenths / 10), (long)(tenths % 10));
  } else {
    CC_LOG("[NASTAWA] %s: odrzucono wartosc poza zakresem %ld (0,1 C)\n", source, (long)tenths);
  }
  pubSetpoint();
}

void executeNumber(uint8_t index, float value) {
  if ((int)index != cmdSetpoint) return;   // nastawa
  applySetpoint((int32_t)lroundf(value * 10.0f), "HA");
}

// Dotyk (#101): jedna probka na obieg. Ekran nastawy zmienia tylko wartosc robocza; nastawe zapisuje applySetpoint().
// Odczyt panelu tylko przy T_IRQ = LOW (bez nacisku magistrala SPI zostaje dla ekranu).
void touchStep(uint32_t now) {
  int16_t x = 0, y = 0;
  bool touched = digitalRead(TFT_T_IRQ) == LOW && display.touch(x, y);
  CoEditEvent ev = setpointEdit.update(now, touched, x, y, backlightOn, settings.get((uint8_t)kSetpoint));
  switch (ev) {
    case CoEditEvent::Wake:   CC_LOG("[DOTYK] Wybudzenie ekranu (x=%d y=%d)\n", x, y); break;
    case CoEditEvent::Opened: CC_LOG("[DOTYK] Ekran nastawy (x=%d y=%d)\n", x, y); break;
    case CoEditEvent::Commit: applySetpoint(setpointEdit.value(), "dotyk"); break;
    case CoEditEvent::Closed: CC_LOG("[DOTYK] Ekran nastawy zamkniety bez zmiany\n"); break;
    case CoEditEvent::Stuck:  CC_LOG("[DOTYK] Nacisk dluzszy niz %lu s: ekran nastawy zamkniety bez zapisu, dotyk ignorowany do puszczenia\n",
                                     (unsigned long)(setpointEdit.stuckMs / 1000UL)); break;
    default: break;
  }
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

  // #78: awaria czujnika powrotu tez = SENSOR_FAIL, ale o pompie decyduje tylko czujnik zasilania (in.sensorFail)
  selfDiag.setAppFlag((uint8_t)flagSensorFail, in.sensorFail || (returnPresent && ds.failed(returnIdx)));
  selfDiag.setAppFlag((uint8_t)flagOverheat, logic.overheat());

  idleCounter.set(logic.idleSeconds());
}

// Log szeregowy co 5 min (CcApp wywoluje przed publikacja diagnostyki do HA).
void logDiagnostics() {
  CC_LOG("Pompa: %s (%s) | czujnik zasilania: %s | powrotu: %s | postoj: %lu h\n", relayState ? "ON" : "OFF",
         coReasonText(logic.reason()), supplyStatus(), returnStatus(), (unsigned long)(logic.idleSeconds() / 3600UL));
}

// =====================================================
// SETUP / LOOP
// =====================================================
void setup() {
  // Stan bezpieczny PIERWSZY: pompa OFF, dotyk nieaktywny do inicjalizacji ekranu, podswietlenie wlaczone (bez obecnosci gasnie po BACKLIGHT_OFF_DELAY_MS, #89).
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);
  pinMode(TFT_T_CS, OUTPUT);
  digitalWrite(TFT_T_CS, HIGH);
  pinMode(TFT_T_IRQ, INPUT_PULLUP);
  pinMode(TFT_LED, OUTPUT);
  digitalWrite(TFT_LED, HIGH);
  pinMode(PRESENCE_PIN, INPUT_PULLDOWN);   // niepodlaczony sensor = LOW (brak obecnosci: ekran gasnie po BACKLIGHT_OFF_DELAY_MS, #89)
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
  ccConfigFromSecrets(cfg);   // Wi-Fi, MQTT i haslo OTA z CcSecrets; reszta Wi-Fi i WEAK_WIFI (-80 dBm) to domyslne biblioteki
  cfg.ota.hostname = OTA_HOSTNAME;
  cfg.mqtt.clientId = MQTT_CLIENT_ID;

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
  registerFound();
  lastSupplyScan = millis();
  ccWatchdog.feed();

  logic.begin(CoLogicParams(), idleCounter.get(), millis());
  display.begin(TOUCH_CALIBRATION);   // blad wyswietlacza nie moze zatrzymac sterowania
  setpointEdit.stepTenths = SETPOINT_STEP;
  setpointEdit.minTenths = SETPOINT_MIN;
  setpointEdit.maxTenths = SETPOINT_MAX;
  setpointEdit.timeoutMs = SETPOINT_EDIT_TIMEOUT_MS;
  setpointEdit.repeatDelayMs = SETPOINT_REPEAT_DELAY_MS;
  setpointEdit.repeatMs = SETPOINT_REPEAT_MS;
  setpointEdit.stuckMs = TOUCH_STUCK_MS;
  setpointEdit.pressSamples = TOUCH_PRESS_SAMPLES;
  setpointEdit.releaseSamples = TOUCH_RELEASE_SAMPLES;
  CC_LOG("[START] Dotyk: %s\n", display.touchEnabled() ? "wlaczony" : "wylaczony (brak kalibracji TOUCH_CALIBRATION)");
  ccWatchdog.feed();

  // Moduly ControllerCore: Wi-Fi, OTA, self-diagnostyka, diagnostyka, discovery, sesja MQTT, konsola.
  app.begin(cfg);
  flagSensorFail = selfDiag.addAppFlag("SENSOR_FAIL");
  flagOverheat = selfDiag.addAppFlag("OVERHEAT");
  setupDiagnostics();
  cmdManual = app.addCommand(K_MANUAL);                          // co/pompa_reczne/set (ON/OFF)
  cmdSetpoint = app.addCommand(K_SETPOINT, CcCmdKind::Number);   // co/nastawa/set (liczba)
  cmdBacklight = app.addCommand(K_BACKLIGHT);                    // co/podswietlenie/set (ON/OFF, #89)
  extPoolTemp = mqtt.addExternalTopic(POOL_TEMP_TOPIC);          // odczyty basenu (tylko odczyt)
  extPoolHum = mqtt.addExternalTopic(POOL_HUM_TOPIC);
  extPoolPress = mqtt.addExternalTopic(POOL_PRESS_TOPIC);
  extPoolStatus = mqtt.addExternalTopic(POOL_STATUS_TOPIC);
  mqtt.onExternal(onExternalTopic);
  mqtt.onParse(parseOnOff);
  mqtt.onExecute(executeBool);
  mqtt.onExecuteNumber(executeNumber);
  mqtt.onSync(syncStates);
  app.ota.onEnd([]() { settings.flush(); });   // #96: zmiana nastawy sprzed < 10 s nie przepada przy restarcie po OTA
  app.onDiscovery(publishDiscovery);
  app.onSessionReady(onSessionReady);
  app.onDiagnosticsLog(logDiagnostics);
  app.console.onCommand(consoleCommand);   // #73: czujniki, czujnik_zasilania

  CC_LOG("[START] Inicjalizacja zakonczona.\n");
}

void loop() {
  // Self-diagnostyka, Wi-Fi, OTA, sesja MQTT i konsola.
  uint32_t now = app.loopBegin();

  // Sterowanie pompa: zawsze, rowniez bez Wi-Fi/MQTT.
  if (!supplyAssigned && now - lastSupplyScan >= SUPPLY_RESCAN_MS) {   // czujnik zasilania podlaczony pozniej
    lastSupplyScan = now;
    assignSupply();
    if (supplyAssigned) { assignReturn(); registerFound(); }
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

  touchStep(now);   // #101: ekran nastawy (podswietlenie sprzed tej probki: dotyk przy wygaszonym ekranie tylko budzi)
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
    sc.editing = setpointEdit.editing();
    sc.editTenths = setpointEdit.value();
    sc.editCanUp = setpointEdit.canUp();
    sc.editCanDown = setpointEdit.canDown();
    display.update(now, sc);
  }
  updateStatusLed();
  {   // podswietlenie wg obecnosci albo stale (#54, #89); nie wplywa na sterowanie pompa
    // #101: nacisk i otwarty ekran nastawy licza sie jak obecnosc (ekran nie gasnie w trakcie edycji; dotyk budzi)
    bool touchActive = setpointEdit.activePress() || setpointEdit.editing();   // zawieszony nacisk sie nie liczy (#102, U-1)
    bool on = presence.update(now, digitalRead(PRESENCE_PIN) == HIGH || touchActive, backlightForced);
    if (on != backlightOn) {
      backlightOn = on;
      digitalWrite(TFT_LED, on ? HIGH : LOW);
      CC_LOG("[EKRAN] Podswietlenie %s (obecnosc: %s, stale: %s)\n", on ? "WLACZONE" : "WYLACZONE",
             presence.presenceOn() ? "TAK" : "NIE", backlightForced ? "ON" : "OFF");
    }
  }

  if (mqtt.ready()) {
    if (now - lastSensorPublish >= SENSOR_PUBLISH_MS) { lastSensorPublish = now; pubMeasurements(); }
    if (millis() - lastPumpPublish >= PUMP_PUBLISH_MS) pubPump();   // millis(): pubPump() w synchronizacji ustawia czas pozniejszy niz now (#71)
  }

  // Diagnostyka co 5 min, RSSI, koniec pomiaru petli (bez OTA), "Problem sterownika", watchdog.
  app.loopEnd();
  if (restartPending && millis() - restartRequestedAt >= SERVICE_RESTART_DELAY_MS) serviceRestart();   // #73
  delay(5);
}
