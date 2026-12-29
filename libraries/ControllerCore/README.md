# ControllerCore 1.8.0

Wspólne moduły niezawodności dla kontrolerów ESP32 (Arduino-ESP32 3.x), wydzielone z firmware
„ESP32 Pool Controller” i „ESP32 10CH Valve Controller”.
Zakres 1.2.0: **watchdog, Wi-Fi, OTA, RTC i reset, sesja MQTT z kolejką poleceń (ON/OFF, liczby, tekst), discovery HA (w tym `number`), diagnostyka, self-diagnostyka z flagami aplikacyjnymi, ustawienia i liczniki w NVS, czujniki DS18B20, zgodność z ESP32-C6**.
Jedyna zależność: **PubSubClient** (JSON generowany wewnętrznie, bez ArduinoJson).

## Moduły

| Plik | Klasa / funkcje | Co robi |
|---|---|---|
| `CcWatchdog` | `ccWatchdog.begin(ms)`, `feed()` | `esp_task_wdt_reconfigure()` (timeout faktycznie ustawiony), rejestracja zadania loop |
| `CcWifi` | `begin`, `loop(now)`, `reconnectCount`, `lastDisconnectReason` | Nieblokujący reconnect → pełny restart radia co N prób, bez modem-sleep |
| `CcOta` | `begin`, `loop`, `spentMs`, `onStart/onEnd/onError` | ArduinoOTA z hasłem (bez hasła OTA wyłączone), karmi watchdoga |
| `CcReset` | `reasonText`, `isUnexpected`, `incrementBootCount` | Powód resetu i licznik startów w NVS |
| `CcRtcState` | `begin`, `loop`, `decision`, `value`, `setValue` | Stan wyjść w pamięci RTC, ochrona przed pętlą restartów |
| `CcSelfDiag` | `beginLoop`, `endLoop`, `active`, `reasonText`, `changed` | Progi heap / bloku / pętli, trend wycieku, histereza |
| **`CcMqttSession`** | `begin`, `addCommandTopic`, hooki, `loop(now, wifiUp)`, `ready`, `publisher` | Sesja MQTT + kolejka poleceń (1.1.0) |
| **`CcHaDiscovery`** | `begin`, `build`, `publish`, struktura `CcHaEntity` | Generyczny builder discovery encji HA (1.1.0) |
| **`CcSettings`**, **`CcCounter`** | `add`, `load`, `get`, `set`, `loop`, `flush` | Trwałe ustawienia i liczniki w NVS, zapis tylko przy zmianie (1.2.0) |
| **`CcOneWire`**, **`CcDs18b20`** | `begin`, `scan`, `addSensor`, `loop`, `valid`, `value`, `failed` | Własny 1-Wire (działa na ESP32-C6) i nieblokujący odczyt DS18B20 po adresach (1.2.0) |
| `CcDiagnostics` | `begin`, `add`, `publishDiscovery`, `publishStates`, `publishEntry` | Rejestr encji diagnostycznych HA, niezależny od klienta MQTT |
| `CcStdEntries.h` | `ccAdd<Nazwa>Entry`, `ccAdd...Entries`, `ccServiceProblemFlag` | Gotowe encje (pojedynczo lub zestawami) i publikacja flagi problemu |
| **`CcDevice`** | `begin(prefiks, nazwa, opis, wersja)`, `stateTopic`, `commandTopic` | Wspólny schemat tematów i identyfikatorów (1.6.0) |
| **`CcConsole`** | `pollSerial`, `submit`, `loop`, `onCommand` | Konsola poleceń z Serial i MQTT: `encje`, `usun` (1.6.0) |
| **`CcApp`** | `beginBoot`, `begin`, `addCommand`, `loopBegin`, `loopEnd`, `publish...` | Fasada: jedna kolejność startu i pętli we wszystkich sterownikach (1.6.0) |

## Sesja MQTT (`CcMqttSession`)

Biblioteka prowadzi połączenie z brokerem i kolejkę poleceń. Projekt podaje tylko pięć hooków:

| Hook | Zadanie projektu |
|---|---|
| `onParse(index, payload, length, on&)` | Rozpoznaj format polecenia (ON/OFF, OPEN/CLOSE, ...). `false` = odrzucone (liczone). |
| `onExecute(index, on)` | Wykonaj polecenie (maks. 1 na obieg `loop()`, FIFO, tylko przy gotowej sesji). |
| `onSync()` | Opublikuj aktualne stany. `false` = synchronizacja nieudana (sesja niegotowa, ponowienie po `reconnectIntervalMs`). |
| `onDiscovery()` | Opublikuj discovery. `false` = ponowienie co `discoveryRetryMs`. |
| `onSessionReady()` | Po udanej synchronizacji (np. publikacja diagnostyki). |

Kolejność po połączeniu: `CONNECT (LWT offline, qos 1, retained)` → wyczyszczenie retained na tematach poleceń →
subskrypcje → `onSync` → `online` → sesja gotowa → `onDiscovery` → `onSessionReady`.

Zasady:
- **Polecenie przed gotową sesją jest odrzucane i liczone** (`droppedCount()`), nie czeka w kolejce.
- Kolejka ma 12 miejsc (`CC_MQTT_QUEUE_SIZE`); po przepełnieniu polecenia są odrzucane i liczone.
- Po utracie łączności lub Wi-Fi kolejka jest czyszczona.
- `loop(now, wifiUp)` wywołuj w każdym obiegu, przekazując **czas z początku obiegu** (`now`); sesja nie używa własnego `millis()`.
- Tematy poleceń: do 16 (`CC_MQTT_MAX_COMMAND_TOPICS`), każdy do 95 znaków (`CC_MQTT_MAX_TOPIC_LEN`). `addCommandTopic()` kopiuje ciąg i zwraca indeks.
- Jedna instancja `CcMqttSession` w programie.

## Builder discovery (`CcHaDiscovery`)

```cpp
CcHaDiscovery ha;
ha.begin(deviceInfo);                       // ta sama struktura CcDeviceInfo co w CcDiagnostics
CcHaEntity e;
e.component = "switch"; e.nodeId = "kolektor"; e.objectId = "pompa_piaskowa";   // homeassistant/switch/kolektor/pompa_piaskowa/config
e.uniqueId = "pompa_piaskowa"; e.name = "Pompa Piaskowa";
e.stateTopic = "kolektor/state/piaskowa"; e.commandTopic = "kolektor/cmd/piaskowa";
e.payloadOn = "ON"; e.payloadOff = "OFF"; e.optimistic = 0;                     // false
ha.publish(e, mqtt.publisher());
```
Bez `nodeId` temat ma postać `homeassistant/<component>/<objectId>/config` (np. dla zaworów). Pola `nullptr` są pomijane.
Dostępne pola: `defaultEntityId`, `payloadOpen/Close`, `stateOpen/Closed`, `reportsPosition`, `deviceClass`, `unit`, `stateClass`, `icon`, `entityCategory`.

## Diagnostyka

Zestawy (jak w 1.0.0): `ccAddSystemEntries`, `ccAddWifiEntries`, `ccAddResetEntries`, `ccAddSelfDiagEntries`, `ccAddMqttEntries`.
Od 1.1.0 każdą encję można dodać osobno (gdy projekt ma mieć dokładnie określony zestaw): `ccAddUptimeEntry`, `ccAddFreeHeapEntry`,
`ccAddMinFreeHeapEntry`, `ccAddMaxAllocHeapEntry`, `ccAddWifiReconnectsEntry`, `ccAddWifiRssiEntry`, `ccAddWifiDisconnectReasonEntry`,
`ccAddResetReasonEntry`, `ccAddBootCountEntry`, `ccAddRestoreDecisionEntry`, `ccAddLoopMaxEntry`, `ccAddProblemReasonEntry`,
`ccAddProblemEntry`, `ccAddMqttReconnectsEntry`, `ccAddDroppedCommandsEntry`.
Flaga problemu: w `loop()` po `selfDiag.endLoop()` wywołaj `ccServiceProblemFlag(diag, selfDiag, mqtt.publisher(), mqtt.ready())`.

## Szybki start

Pełny przykład: `examples/BasicController` (jeden przekaźnik, wszystkie moduły). Szkielet:

```cpp
#include <ControllerCore.h>
#include <PubSubClient.h>

CcNetClient net; PubSubClient client(net);
CcMqttSession mqtt(client); CcWifi wifi; CcOta ota; CcRtcState rtc; CcSelfDiag selfDiag; CcDiagnostics diag; CcHaDiscovery ha;

void setup() {
  pinMode(RELAY, OUTPUT); digitalWrite(RELAY, LOW);   // stan bezpieczny NAJPIERW
  CcReset::incrementBootCount();
  rtc.begin();                                         // przed pierwszym setValue()
  ccWatchdog.begin(15000);
  // wifi.begin(), ota.begin(), selfDiag.begin(), diag.begin()/ha.begin(), ccAdd...Entries(),
  // net.setConnectionTimeout()/setWriteTimeout() z CcMqttConfig, mqtt.begin(), mqtt.addCommandTopic(), mqtt.onParse/onExecute/onSync/onDiscovery/onSessionReady
}

void loop() {
  selfDiag.beginLoop();
  unsigned long now = millis();
  wifi.loop(now); ota.loop(); rtc.loop();
  mqtt.loop(now, wifi.connected());
  // ... logika projektu ...
  selfDiag.endLoop(ota.spentMs());
  ccServiceProblemFlag(diag, selfDiag, mqtt.publisher(), mqtt.ready());
  ccWatchdog.feed();
}
```

## Zasady wspólne

- **Jedna instancja** `CcWifi`, `CcRtcState` i `CcMqttSession` w programie.
- `rtc.begin()` wywołuj **raz, na początku `setup()`**, przed pierwszym `setValue()`.
- Decyzje po resecie: `POWERON` / reset EN → `ColdStart`; `PANIC`, `WDT`, `BROWNOUT`, `SOFTWARE` → `Restore`; 3. awaryjny restart z rzędu → `CrashLoop`.
- Ciągi znaków w `CcEntry`, `CcDeviceInfo` i `CcHaEntity` muszą żyć do końca wywołania (zwykle literały).
- Logi biblioteki po angielsku (`[WDT]`, `[WIFI]`, `[OTA]`, `[RTC]`, `[SELFDIAG]`, `[MQTT]`, `[HA]`). Wyciszenie: `#define CC_LOG(...)` przed `#include <ControllerCore.h>`.
- Nazwy encji w HA są domyślnie po polsku (`CcStdNames`) i można je nadpisać.

## Migracja szkiców na 1.1.0

Szkice 5.0R i 3.1R działają bez zmian. Aby przejść na `CcMqttSession` i `CcHaDiscovery`:

| W szkicu | W bibliotece |
|---|---|
| `enqueueCommand` / `mqttCallback` / `processCommandQueue` / `clearCommandQueue` | `onParse` + `onExecute` + `mqtt.clearQueue()` |
| `reconnectMQTT` / `synchronizeMqttSession` / `maintainMqttSession` / `trackMqttEvents` | `mqtt.loop(now, wifi.connected())` + `onSync` / `onDiscovery` / `onSessionReady` |
| `clearRetainedCommands` / `subscribe...Topics` | `mqtt.addCommandTopic()` (wykonywane automatycznie) |
| Własne wpisy `mqtt_reconnects`, `dropped_commands` | `ccAddMqttEntries(diag, mqtt)` |
| `serviceSelfDiagnostics()` | `ccServiceProblemFlag(...)` |
| `publishDiscoveryEntity` / blok discovery z ArduinoJson | `CcHaEntity` + `ha.publish(e, mqtt.publisher())` |

Zmiany zachowania opisano w `CHANGELOG.md` (polecenie przed gotową sesją jest odrzucane; kolejka 12).

## Testy na komputerze

`sh extras/host_test/run.sh` kompiluje bibliotekę z atrapami API ESP32 i uruchamia zestawy testów:
- `test_core`: watchdog (reconfigure vs init), decyzje RTC, progi i histereza self-diagnostyki, trend wycieku, eskalacja Wi-Fi, OTA, diagnostyka;
- `test_mqtt`: kolejność połączenia (LWT, retained, subskrypcje, hooki), kolejka i odrzucanie poleceń, utrata łączności i reconnect,
  błędy synchronizacji i discovery, builder discovery (poprawny JSON, wartości logiczne), pojedyncze encje diagnostyczne;
- `test_v12`, `test_v13`, `test_v14`: nowości kolejnych wydań (polecenia liczbowe, tematy zewnętrzne, backoff i `WEAK_WIFI`);
- `test_v18`: limit wysyłania na prawdziwym gnieździe, start sesji w osobnym obiegu, osobne gaśnięcie flag;
- `test_golden` (B-13, test regresji): deterministyczny scenariusz sesji MQTT i self-diagnostyki; cały ślad jest porównywany z wzorcem
  `extras/host_test/golden_trace.txt` pochodzącym z poprzedniego wydania. Różnica w śladzie oznacza zmianę zachowania: błąd albo świadoma
  zmiana. W drugim przypadku odśwież wzorzec (`UPDATE_GOLDEN=1 sh extras/host_test/run.sh`), obejrzyj `git diff` wzorca i opisz zmianę w CHANGELOG.

Wymaga `g++` i `python3`. Testy nie zastępują próby na prawdziwym ESP32.


## Nowości w 1.6.0: wspólny schemat, konsola, fasada `CcApp`

**Schemat (#63).** Szkic podaje prefiks urządzenia i klucze encji, a biblioteka wylicza resztę:

| Co | Temat / identyfikator |
|---|---|
| stan | `<prefiks>/<klucz>` |
| polecenie | `<prefiks>/<klucz>/set` |
| diagnostyka | `<prefiks>/diagnostics/<klucz>` |
| dostępność | `<prefiks>/status` |
| unique_id | `esp32_<prefiks>_<klucz>` |
| discovery | `homeassistant/<typ>/<prefiks>/<klucz>/config` |
| urządzenie w HA | `esp32_<prefiks>` |

Prefiks i klucze: małe litery ASCII, cyfry, `_`. Nazwy encji mogą mieć polskie znaki (HA przyjmuje UTF-8).

**Szkielet szkicu z `CcApp` (#27):**
```cpp
CcApp app;                              // globalnie, jedna instancja
CcMqttSession& mqtt = app.mqtt;          // opcjonalnie: dotychczasowe nazwy
int cmdPump = -1;

bool publishDiscovery() {               // encje szkicu; diagnostykę biblioteki CcApp dokłada sam
  CcHaEntity e = CcHaDiscovery::entity("switch", "pompa", "Pompa", true);
  e.payloadOn = "ON"; e.payloadOff = "OFF";
  bool ok = app.publishEntity(e);
  ok &= app.publishEntity(CcHaDiscovery::measurement("temp", "Temperatura", "temperature", "°C", 1));
  return ok;
}

void setup() {
  // stan bezpieczny wyjść PIERWSZY, potem Serial
  CcAppConfig cfg;
  cfg.prefix = "basen"; cfg.deviceName = "Sterownik basenu"; cfg.model = "ESP32-WROOM-32U · ..."; cfg.swVersion = FW_VERSION;
  cfg.bootNamespace = "pool";             // kontynuacja licznika startów
  cfg.wifi.ssid = WIFI_SSID; cfg.wifi.password = WIFI_PASSWORD;
  cfg.ota.hostname = OTA_HOSTNAME; cfg.ota.password = OTA_PASSWORD;
  cfg.mqtt.server = MQTT_SERVER; cfg.mqtt.clientId = MQTT_CLIENT_ID; cfg.mqtt.user = MQTT_USER; cfg.mqtt.password = MQTT_PASSWORD;
  app.beginBoot(cfg);                     // licznik startów, watchdog
  // ... rzeczy szkicu przed siecią (np. przywrócenie pomp z RTC)
  app.begin(cfg);                         // Wi-Fi, OTA, self-diag, diagnostyka, discovery, MQTT, konsola
  cmdPump = app.addCommand("pompa");      // basen/pompa/set
  mqtt.onParse(...); mqtt.onExecute(...); mqtt.onSync(...);
  app.onDiscovery(publishDiscovery);
}

void loop() {
  uint32_t now = app.loopBegin();
  // ... sterowanie (zawsze, także bez Wi-Fi/MQTT); publikacja: app.publishFloat("temp", t, valid, 1)
  app.loopEnd();
  delay(5);
}
```

**Konsola (#63).** Serial Monitor (koniec linii „Nowa linia”) albo MQTT: polecenie na `<prefiks>/konsola`
(np. HA → Ustawienia → Urządzenia → MQTT → Konfiguruj → Opublikuj pakiet, albo MQTT Explorer), odpowiedź na `<prefiks>/konsola/odp`.
- `encje`: lista encji sterownika (typ, klucz, temat stanu, unique_id),
- `usun <typ> <klucz>`: usuwa encję z HA (pusty retained config i stan), np. `usun sensor stary_czujnik`.
  Encja, którą sterownik nadal publikuje, wróci przy kolejnym discovery.
- `discovery`: ponowna publikacja discovery (np. po usunięciu starego urządzenia w HA),
- `zeruj_licznik tak` (1.7.0): zeruje licznik startów (np. po fazie testów); następny start = 1,
- `pomoc`; własne polecenia: `app.console.onCommand([](const char* cmd, const char* args, const CcConsole::ReplyFn& reply) { ... })`.

## Nowości w 1.8.0: zanik Wi-Fi nie blokuje pętli (#105)

- **`CcNetClient`** (używa go `CcApp`): wysłanie jednej wiadomości trwa najwyżej `CcMqttConfig::writeTimeoutMs` (2 s); po
  przekroczeniu limitu lub błędzie połączenie jest zrywane i sesja łączy się ponownie. Bez `CcApp` użyj
  `CcNetClient net; PubSubClient client(net);` i ustaw `net.setWriteTimeout()` oraz `net.setConnectionTimeout()` sam.
- **Łączenie z brokerem:** TCP najwyżej 1,5 s (`connectTimeoutMs`) + odpowiedź brokera 2 s (`socketTimeoutSec`), razem poniżej progu `SLOW_LOOP`.
- **Start sesji w następnym obiegu po połączeniu.** `connected()` bez `ready()` przez jeden obieg to stan normalny.
- **Flagi self-diagnostyki gasną osobno** (`clearHoldMs`, 15 min od ostatniego naruszenia danej flagi).

## Nowości w 1.4.0

- **Backoff połączenia z brokerem (B-21):** po kolejnych nieudanych próbach odstęp rośnie 5 s → 15 s → 30 s (`reconnectMaxMs`, `0` = bez
  wydłużania); po udanym połączeniu wraca do 5 s. `connectFailures()` i `currentReconnectIntervalMs()` do podglądu.
- **Wspólne progi self-diagnostyki (B-22):** domyślnie wolny heap 100 kB, największy blok 70 kB, pętla 4 s, wyciek: 6 h i 2 kB (wartości z pracy
  basenu i nawadniania). Szkic ustawia tylko to, co ma inaczej (np. nawadnianie: heap 120 kB).
- **`WEAK_WIFI` (B-19):** `selfDiag.reportRssi(millis(), wifi.rssi(), wifi.connected())` w `loop()`; `weakRssiDbm` (np. -80, domyślnie `0` = wyłączone)
  i `weakRssiHoldMs` (domyślnie 5 min). Flaga trafia do „Opisu problemu sterownika” i do push w HA.

## Wskazówki z uruchomień (B-35)

- Hasła: bezwarunkowe `#include <CcSecrets.h>`; `__has_include` nie widzi biblioteki w Arduino IDE i po cichu daje puste dane Wi-Fi.
- Reset przyciskiem EN daje powód POWERON, reset z IDE przez USB daje USB.
- **Początek logu ginie tylko po resecie z IDE** (port USB jest otwierany ponownie); po resecie przyciskiem EN log jest pełny. Opóźnienie po
  `Serial.begin` tego nie naprawia.
- **Po zmianie samego nagłówka biblioteki IDE nie przebudowuje szkicu:** zmień cokolwiek w `.ino` (np. spację) i zapisz.

## Nowości w 1.3.0: odczyty z innego sterownika

```cpp
CcRemoteValue airTemp(120000);                       // dane starsze niz 2 min = brak danych
int tTemp = mqtt.addExternalTopic("kolektor/aht/temp");
int tStat = mqtt.addExternalTopic("kolektor/status");   // dostepnosc zrodla (online/offline)
mqtt.onExternal([&](uint8_t i, const uint8_t* p, unsigned n) {
  if (i == tTemp) airTemp.onPayload(p, n, millis());
  else if (i == tStat) airTemp.setSourceOnline(CcMqttSession::payloadEquals(p, n, "online"));
});
// przy rysowaniu: if (airTemp.valid(millis())) pokaz(airTemp.value()); else pokaz("--");
```

Uprawnienia: użytkownik MQTT sterownika musi mieć prawo odczytu tych tematów.

## Nowości w 1.2.0 (skrót; szczegóły w CHANGELOG)

**Polecenia liczbowe.** `mqtt.addCommandTopic("co/setpoint/set", CcCmdKind::Number)` + `mqtt.onExecuteNumber([](uint8_t i, float v){...})`.
Walidację zakresu robi projekt, najwygodniej przez `CcSettings::set()` (zwraca `false` poza zakresem).

**Encja `number` w HA:** `e.component = "number"; e.hasRange = true; e.minValue = 20; e.maxValue = 40; e.step = 0.1f; e.mode = "box";`.

**Ustawienia w NVS:** `settings.begin("co"); int k = settings.add("on_temp", 300, 200, 400); settings.load();` (wartości całkowite,
np. dziesiąte części stopnia). `settings.loop(now)` w `loop()`; zapis następuje po 10 s od ostatniej zmiany i tylko gdy wartość inna niż zapisana.

**Flagi aplikacyjne w self-diagnostyce:** `int kFail = selfDiag.addAppFlag("SENSOR_FAIL"); selfDiag.setAppFlag(kFail, true);`.
Flaga zapala „Problem sterownika” i dopisuje nazwę do opisu; push z automatyzacji B-14 działa bez zmian.

**DS18B20:** `CcOneWireGpio bus; bus.begin(2); CcDs18b20 ds; ds.begin(bus); ds.scan(); int s = ds.addSensor(rom); ds.loop(now);`.
Odczyt jest nieblokujący (start konwersji co 5 s, odczyt po 800 ms; pojedyncza transakcja ok. 10–15 ms). Role czujników przypisuj po adresach ROM.

**Powód resetu:** reset przyciskiem EN jest na ESP32 widoczny jako POWERON (sprzętowo nie do odróżnienia od włączenia zasilania); reset z Arduino IDE przez USB to „USB”. Na ESP32-C6 pierwsze sekundy logu po resecie mogą nie dotrzeć do monitora Arduino IDE (otwiera port ponownie); nie jest to błąd działania.

**Serial na płytkach z natywnym USB (ESP32-C6, S3):** zamiast `Serial.begin()` używaj `ccSerialBegin(115200)`.
W Arduino IDE ustaw **USB CDC On Boot: Enabled**, inaczej `Serial` nie wypisuje przez port USB. Otwarcie i zamknięcie monitora portu resetuje płytkę
(w diagnostyce powód resetu `USB`).

**Schemat partycji:** dla firmware z OTA wybierz schemat z dwiema partycjami aplikacji i wystarczającym rozmiarem
(np. „Minimal SPIFFS (1.9MB APP with OTA)”; domyślny „Default 4MB with spiffs” jest za ciasny dla firmware z wyświetlaczem); firmware z LovyanGFX zajmuje znacznie więcej niż sterowniki bez wyświetlacza.

## Instalacja i aktualizacja biblioteki (B-03)

Arduino IDE 2.x przy instalacji z ZIP **nie nadpisuje** istniejącej wersji biblioteki o tej samej nazwie.
Przed instalacją 1.2.0 **usuń folder `Dokumenty/Arduino/libraries/ControllerCore`** (zamknij IDE), potem zainstaluj ZIP
(Szkic → Dołącz bibliotekę → Dodaj bibliotekę .ZIP) i uruchom IDE ponownie. Wersję w logu sprawdzisz po `CC_VERSION`.

## OTA bez mDNS (B-20)

Jeśli nazwa `esp32-xxx.local` nie jest widoczna (częste w Windows), wgrywaj po adresie IP:
- Arduino IDE: port sieciowy bywa niewidoczny; użyj narzędzia `espota.py` z pakietu esp32: `python espota.py -i 192.168.1.50 -p 3232 -a HASLO_OTA -f plik.bin`.
- PlatformIO: `upload_protocol = espota`, `upload_port = 192.168.1.50`, `upload_flags = --auth=HASLO_OTA`.
- Zarezerwuj w routerze stały adres IP (rezerwacja DHCP) dla każdego sterownika, wtedy adres się nie zmienia.

## CcSecrets (B-11)

Wspólny plik z danymi Wi-Fi, MQTT i hasłem OTA dla wszystkich kontrolerów: `templates/CcSecrets/` w repozytorium (skopiuj folder `CcSecrets` do `Dokumenty/Arduino/libraries/`,
uzupełnij `src/CcSecrets.h`). Szkice używają `CC_WIFI_SSID`, `CC_MQTT_SERVER` itd. Instrukcja w `templates/CcSecrets/README.md`.

Od 1.7.0 szkic przenosi dane do konfiguracji jedną funkcją (`CcSecretsConfig.h`, dołączany po `CcSecrets.h`):

```cpp
#include <ControllerCore.h>
#include <CcSecrets.h>
#include <CcSecretsConfig.h>
...
CcAppConfig cfg;
ccConfigFromSecrets(cfg);   // Wi-Fi, MQTT (serwer, port, użytkownik, hasło), hasło OTA
cfg.ota.hostname = "esp32-basen";
cfg.mqtt.clientId = "esp32_basen";
```
