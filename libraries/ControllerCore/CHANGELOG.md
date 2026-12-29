# Zmiany

## 1.8.0

Szkice na `CcApp` nie wymagają zmian w kodzie: wystarczy przebudowa z nową biblioteką. Wszystko z #105 (zanik i powrót Wi-Fi
zatrzymywał `loop()`: 47 s w nawadnianiu, 9,2 s w szambie).

- **Limit wysyłania:** nowa klasa `CcNetClient` (pole `CcApp::net`, wcześniej `WiFiClient`). `NetworkClient::write()` z Arduino-ESP32
  czekał do ok. 10 s na jedną wiadomość i zostawiał połączenie, więc blokady się sumowały. Teraz jedna wiadomość ma
  `CcMqttConfig::writeTimeoutMs` (2 s), a po błędzie lub przekroczeniu limitu połączenie jest zrywane: kolejne publikacje kończą się
  od razu. Log: `[NET] Write failed (…)`.
- **Krótsze łączenie z brokerem:** `CcMqttConfig::connectTimeoutMs` = 1500 (było 3 s z Arduino-ESP32), razem z CONNACK (2 s) 3,5 s,
  poniżej progu `SLOW_LOOP` (4 s).
- **Start sesji w osobnym obiegu:** po udanym `connect()` czyszczenie retained, subskrypcje, stany, `online`, discovery i
  `onSessionReady` idą w następnym obiegu `loop()`. Kolejność bez zmian. `onDiscovery` nadal wysyła wszystkie encje naraz.
- **Zerwanie w trakcie startu sesji** (także w discovery): sesja niegotowa, bez `onSessionReady`, liczone w `connectFailures()`,
  więc następna próba po 15 s i 30 s, a nie co 5 s. Licznik wraca do 0 dopiero po udanym starcie sesji.
- **Osobne gaśnięcie flag:** `CcSelfDiag` liczy `clearHoldMs` (15 min) dla każdej flagi osobno. Wcześniej trwające `WEAK_WIFI`
  podtrzymywało `SLOW_LOOP` po jednym zdarzeniu. Log `[SELFDIAG] Problem cleared; now: …` podaje, co zostało.
- Wzorzec `golden_trace.txt` odświeżony świadomie: start sesji o jeden obieg później (6000 i 21000 ms zamiast 5000 i 20000) i
  flagi gasnące pojedynczo.
- Testy: `test_v18`, `tests/sketch_host/driver_siec.cpp` (każdy szkic z zablokowanym wysyłaniem: obieg poniżej 4 s, powrót sesji).
- Znane ograniczenie: wiadomości wychodzące wolno, ale bez błędu, nadal sumują się w obiegu startu sesji.

## 1.7.0

Zgodna wstecz z 1.6.0 (API tylko rozszerzone). Szkice na `CcApp` (basen 5.6R, CO 1.4R, nawadnianie 3.6R) nie wymagają zmian:
wystarczy przebudowa z nową biblioteką.

- #67: polecenie konsoli `zeruj_licznik tak` (wbudowane w `CcApp`, Serial i MQTT): zeruje licznik startów w NVS (przestrzeń i klucz z
  `CcAppConfig::bootNamespace/bootKey`), od razu publikuje encję „Licznik startów” (0), następny start = 1. Samo `zeruj_licznik`
  tylko podpowiada składnię. Encja ma `total_increasing`, więc HA traktuje spadek do 0 jak nowy cykl licznika.
- `CcReset::resetBootCount(przestrzeń, klucz)`.
- `CcConsole::setSystemCommands(fn, pomoc)`: polecenia systemowe po hooku szkicu, przed wbudowanymi (hook szkicu ma pierwszeństwo).
- #71: `CcSettings::loop()` i `CcCounter::loop()` liczą upływ czasu ze znakiem. Gdy szkic podaje `now` z początku obiegu, a `set()` dostał
  późniejszy `millis()` (polecenie MQTT wykonane w `loopBegin()`), zapis do NVS czeka teraz pełne opóźnienie (wcześniej szedł od razu,
  bo różnica bez znaku się przekręcała). API bez zmian.
- #82 (B-1, z przeglądu wydania): poprawka do #71. Różnica ze znakiem jest jednoznaczna tylko do ok. 24,8 dnia, więc licznik bez zmian
  dłużej (np. postój pompy CO przy stałej wartości) odsuwał zapis po zmianie o kolejne ~24,8 dnia zamiast `commitIntervalMs`; to samo
  `CcSettings` po nieudanym zapisie. `loop()` dociąga teraz znaczniki starsze niż ok. 12,4 dnia (2^30 ms), więc po długim postoju zapis
  idzie jak przed 1.7.0 (od razu po zmianie, najpóźniej po okresie). Wymaganie: `loop()` co najmniej raz na ok. 12 dni, opóźnienia krótsze
  niż 12 dni. API bez zmian.
- #74: `CcSelfDiag::setHeldFlag(flaga, on)` i flaga `NoWdt` („NO_WDT”): trzymana poza `update()`, wchodzi do `active()`, `mask()`
  i `reasonText()`. `CcApp::begin()` ustawia ją, gdy watchdog nie wystartował, więc encja „Problem” w HA pokazuje brak watchdoga
  (np. po OTA z błędną konfiguracją). `CcWatchdog::begin()` zeruje `enabled()` przed próbą.
- #77: log „Discovery publish failed” (`CcHaDiscovery`, `CcDiagnostics`) podaje rozmiar wiadomości (temat + JSON + 7 B nagłówka),
  do porównania z `CcMqttConfig::bufferSize`. Atrapa `PubSubClient` odrzuca publikację większą niż bufor z `setBufferSize()`
  (domyślnie 256 B, jak w bibliotece), a `tests/sketch_host/check.py` sprawdza rozmiar każdego discovery (błąd ponad bufor,
  ostrzeżenie ponad 90 %). Sterowanie bez zmian.
- #75 (W-9): domyślny `CcOtaConfig::placeholderPassword` = `"ZMIEN_HASLO_OTA"` (jak w `templates/CcSecrets`; wcześniej `"CHANGE_ME_OTA"`).
  Szkice nie muszą go już ustawiać. Zmiana zachowania: hasło `ZMIEN_HASLO_OTA` bez nadpisania wzorca wyłącza OTA.
- #75 (A-1): `CcSecretsConfig.h` z `ccConfigFromSecrets(cfg)`: Wi-Fi, MQTT (serwer, port, użytkownik, hasło) i hasło OTA z biblioteki
  CcSecrets. Dołączany przez szkic po `<CcSecrets.h>` (nie przez `ControllerCore.h`). Domyślne `CcSelfDiagConfig::weakRssiDbm` = -80
  (wcześniej 0 = wyłączone): WEAK_WIFI działa bez ustawiania w szkicu; 0 nadal wyłącza.
- #75 (A-2): `CcApp::logDiagnostics()`: wspólna część logu Serial co `diagnosticsIntervalMs` (wersja, uptime, powód resetu, licznik
  startów, heap, Wi-Fi z RSSI i ostatnim rozłączeniem, MQTT z kolejką, self-diag z najdłuższą pętlą). Hook `onDiagnosticsLog` dopisuje
  tylko linie szkicu. Zmiana formatu logu Serial (tematy MQTT bez zmian).
- #71 (log, test na sprzęcie): `CcSettings::commit()` loguje każdy zapis do NVS: `[SETTINGS] Saved <klucz>=<wartość> (writes: N)`, a
  przy błędzie `[SETTINGS] NVS open failed; save postponed.` albo `[SETTINGS] NVS write failed: <klucz>` (raz na serię błędów, bez
  powtarzania przy każdym ponowieniu). Moment zapisu (po upływie opóźnienia od ostatniej zmiany, w CO 10 s) widać w logu Serial.
  Dotyczy CO (`on_temp`) i szamba (konfiguracja zbiornika). Tylko log: API, moment zapisu i sterowanie bez zmian.
- #82 (R-2, z przeglądu wydania): `CcDs18b20::stale(i)`: ostatni odczyt błędny, ale wartość jeszcze ważna (przed `failLimit`). Jedno
  źródło reguły #78 (N-9) „przy błędzie odczytu nie publikujemy”, wcześniej kopia w szkicach basenu i CO. API rozszerzone.
- #82 (R-1, z przeglądu wydania): `CcTime.h` (dołączany przez `ControllerCore.h`): `ccAgeMs`, `ccElapsed`, `ccHoldAge` i
  `CC_TIME_HOLD_MS` z jedną regułą upływu czasu (bez znaku w szkicach, ze znakiem tylko dla znaczników „z przyszłości” w tym samym
  obiegu, dociąganie znaczników mogących stać dłużej niż 24,8 dnia). Używają go `CcSettings`, `CcCounter` i `CcRemoteValue`
  (wcześniej dwie osobne kopie). Refaktor bez zmiany zachowania.
- #82 (znalezione przy R-1, ta sama pułapka co B-1): `CcRemoteValue` po ok. 24,8 dnia bez nowej danej (źródło nie zgłosiło `offline`)
  liczyło wiek od nowa i stara wartość znów była „ważna” (w CO: odczyty basenu na ekranie). Znacznik jest teraz dociągany: `ageMs()`
  rośnie najwyżej do `CC_TIME_HOLD_MS` (ok. 12,4 dnia), `staleMs` musi być krótsze. Bez wpływu na sterowanie.
- Testy: `test_v17` (w tym regresja #71, #74, #77 i #82 B-1: 30 dni bez zmian, także przez przepełnienie `millis()`). Atrapa `millis()` z opcjonalnym przyrostem na wywołanie (`g_millisTick`, #72);
  `EXTRA_FLAGS` w `extras/host_test/run.sh` (np. sanitizery w CI).

## 1.6.0

Zgodna wstecz z 1.5.0 (API tylko rozszerzone): szkice 1.5 kompilują się i zachowują tak samo, `golden_trace.txt` bez zmian.
Jedyna zmiana sygnatury: `CcHaDiscovery::publish()` nie jest już `const` (zapisuje rejestr encji).

**Wspólny schemat tematów i encji (#63)**
- `CcDevice`: z prefiksu (`basen`, `co`, `nawadnianie`) wylicza stan `<prefiks>/<klucz>`, polecenie `<prefiks>/<klucz>/set`,
  diagnostykę `<prefiks>/diagnostics/<klucz>`, dostępność `<prefiks>/status`, `unique_id` = `esp32_<prefiks>_<klucz>`,
  identyfikator urządzenia `esp32_<prefiks>` i discovery `homeassistant/<typ>/<prefiks>/<klucz>/config`. Prefiks i klucze: `[a-z0-9_]`.
- `CcDeviceInfo::nodeId`: gdy ustawione (robi to `CcDevice`), discovery encji diagnostycznych idzie na `homeassistant/<typ>/<prefiks>/<klucz>/config`.
  Bez pola jak w 1.5 (`<objectPrefix>_<klucz>`).
- `CcHaEntity::key` (+ `command`): builder uzupełnia puste `object_id`, `node_id`, `unique_id`, `state_topic`, `command_topic` z klucza.
  Skróty `CcHaDiscovery::entity(typ, klucz, nazwa, polecenie)` i `measurement(klucz, nazwa, klasa, jednostka, precyzja)`.
  Pola podane wprost mają pierwszeństwo. Builder zwraca `false` także przy zbyt długim temacie discovery.
- Rejestr encji w `CcHaDiscovery` (`recordCount()`, `record(i)`, limit `CC_HA_MAX_ENTITIES` = 24): każda udana publikacja discovery, bez powtórzeń.
  `CcDiagnostics`: `entry(i)`, `find(klucz)`, `info()`.
- `CcMqttSession`: `publishNone`, `publishFloat(temat, wartość, ważna, miejsca)`, `publishInt`, `publishOnOff`. Brak wartości = `None`, retained,
  log błędu w jednym miejscu.

**Konsola (#63)**
- `CcConsole`: polecenia z Serial (linia do `\n`, `\r` pomijane, jedna linia na obieg `loop()`) i z MQTT (`<prefiks>/konsola`, nowy rodzaj
  tematu `CcCmdKind::Line`, bufor `CC_MQTT_LINE_MAX` = 64, czyszczony z retained jak inne polecenia, odrzucany przed gotową sesją).
  Wykonanie w `loop()`, nie w callbacku klienta MQTT. Odpowiedź w logu, a dla poleceń z MQTT także linia po linii na `<prefiks>/konsola/odp` (bez retained).
- Polecenia: `pomoc`, `encje` (typ, klucz, temat stanu, `unique_id`; encje szkicu i diagnostyki), `usun <typ> <klucz>` (też `usuń`):
  pusty retained config i stan. Własne polecenia szkicu: `console.onCommand(fn)`.
- `discovery`: ponowna publikacja discovery wszystkich encji (np. po usunięciu starego urządzenia w HA); `console.setDiscovery(fn)`, w `CcApp` ustawione.

**Fasada `CcApp` (#27)**
- `beginBoot(cfg)`: licznik startów (przestrzeń i klucz NVS z konfiguracji) z logiem powodu resetu, watchdog.
- `begin(cfg)`: `CcDevice`, Wi-Fi, OTA, self-diagnostyka, diagnostyka (standardowe encje, karmienie watchdoga, okno pętli), discovery, sesja MQTT
  (dostępność `<prefiks>/status`), konsola.
- `addCommand(klucz, rodzaj)`: temat `<prefiks>/<klucz>/set`; temat konsoli dopisywany w pierwszym `loopBegin()`, więc indeksy poleceń szkicu zaczynają się od 0.
- `loopBegin()` / `loopEnd()`: ta sama kolejność co w szkicach 1.5 (self-diag, Wi-Fi, OTA, MQTT, konsola | logika szkicu | diagnostyka co 5 min,
  RSSI, koniec pomiaru pętli bez OTA, „Problem sterownika”, watchdog).
- Hooki: `onDiscovery` (diagnostyka biblioteki publikowana po encjach szkicu), `onSessionReady` (po publikacji diagnostyki), `onDiagnosticsLog`.
- Publikacja po kluczu: `publishText/Float/Int/OnOff/None(klucz, ...)`, `publishEntity(e)`.
- Nazwy standardowych encji diagnostycznych z polskimi znakami (`ccStdNamesPl()`, `CcAppConfig::stdNames`); `CcStdNames()` bez zmian.
- Testy: `tests/sketch_host` (nowe): kompilacja i przebieg trzech szkiców na komputerze z atrapami, sprawdzenie tematów,
  `unique_id`, discovery, stanów, poleceń i konsoli wg schematu (także w CI). Nie zastępuje kompilacji pod ESP32.
- Testy: `test_v16` (schemat, rejestr, helpery, konsola Serial i MQTT, kolejność startu i sesji w `CcApp`).

## 1.5.0

Zgodna wstecz z 1.4.0 (API tylko rozszerzone). Zmiana zachowania: kolejność publikacji „Problem sterownika” (#47, niżej);
szkice nie wymagają zmian, wystarczy je przebudować z nową biblioteką.

- #60: encje `select`: `CcHaEntity::options` + `optionCount` (JSON `"options": [...]`, tylko gdy podane). Polecenia z selecta
  obsługuje istniejący `CcCmdKind::Text`. Bez opcji JSON discovery jest identyczny jak w 1.4.0.
- #47: `ccServiceProblemFlag` publikuje `problem_reason` przed `problem` (nowy helper `ccPublishProblemState`).
  `ccAddSelfDiagEntries` rejestruje w sesji hook `CcMqttSession::setBeforeOnline`: przy każdej synchronizacji, po `onSync`
  projektu, a przed `online`, sterownik publikuje świeży `problem_reason` i `problem`. HA po resecie nie widzi już starego `on`
  z retained. Błąd tej publikacji = synchronizacja nieudana (ponowienie jak dla stanów projektu).
  Obiekty `CcDiagnostics` i `CcSelfDiag` przekazane do `ccAddSelfDiagEntries` muszą żyć do końca programu (w szkicach są globalne).
  `golden_trace.txt` bez zmian (test regresji nie używa `ccAddSelfDiagEntries`).
- Testy: `test_v15` (discovery select, kolejność publikacji i stan przed online).

## 1.4.0

Zgodna wstecz z 1.3.0 (API tylko rozszerzone). Zmiana zachowania: po nieudanym połączeniu z brokerem odstęp prób rośnie (patrz niżej);
zmieniły się też domyślne progi self-diagnostyki (szkice, które ustawiają je jawnie, nie są dotknięte).

- B-21: backoff połączenia z brokerem: 5 s, 15 s, 30 s (`CcMqttConfig::reconnectMaxMs`, `0` = jak dotąd); licznik zerowany po udanym
  połączeniu, subskrypcjach i czyszczeniu retained. `connectFailures()`, `currentReconnectIntervalMs()`; log `Connection failed: -2 (attempt N, next in X ms)`.
  Nie zmieniono timeoutu TCP (wymagałoby zmiany klienta; do obserwacji na sprzęcie przy wyłączonym brokerze).
- B-22: nowe domyślne progi `CcSelfDiagConfig`: heap 100 000 B (było 50 000), blok 70 000 B (było 30 000), pętla 4000 ms (było 6000).
- B-19: flaga `WEAK_WIFI` (bit 16 maski): `CcSelfDiag::reportRssi(now, rssi, connected)`, `weakRssiDbm` (domyślnie 0 = wyłączone), `weakRssiHoldMs` (5 min).
- B-13: test regresji `test_golden` ze wzorcem `golden_trace.txt` (ślad z 1.3.0; w 1.4.0 odświeżony tylko o skutki backoffu).
- B-35: README: sekcja wskazówek z uruchomień.
- Testy: `test_v14` (backoff, domyślne progi, WEAK_WIFI), `test_golden`.

## 1.3.0

Zgodna wstecz z 1.2.0 (nowe API jest dodatkowe; pelny zestaw testow 1.2.0 przechodzi bez zmian poza numerem wersji).

- `CcMqttSession::addExternalTopic(topic)` + hook `onExternal(index, payload, length)`: subskrypcja tematow cudzych sterownikow
  tylko do odczytu (maks. `CC_MQTT_MAX_EXTERNAL_TOPICS` = 8). Subskrypcja po polaczeniu, retained NIE jest czyszczone,
  wiadomosci obslugiwane takze przed gotowa sesja (retained przychodzi zaraz po subskrypcji). Blad subskrypcji = sesja niegotowa.
- `CcRemoteValue`: liczba z cudzego tematu z kontrola swiezosci (`valid(now)`, `value()`, `ageMs(now)`, `setStaleMs`),
  „brak danych” dla „unknown”/pustego/nie-liczby, po przekroczeniu czasu i gdy zrodlo jest offline (`setSourceOnline`).
  Odczyt, ktory przyszedl kilka ms po chwili `now` z poczatku obiegu `loop()`, ma wiek 0 (nie jest uznany za stary).
- `ccSerialBegin(baud)`: usuniete czekanie na polaczenie z komputerem (nie pomagalo); zostaje `setTxTimeoutMs(0)` na natywnym USB.
- Logi Wi-Fi: co 15 s przy braku polaczenia `Not connected. Status, attempts, SSID length, password length`.
- README: sekcja o odczytach z innego sterownika; uwaga o powodach resetu (EN = POWERON, USB z IDE = USB).
- Zweryfikowane na sprzecie: sterownik CO (ESP32-C6) 1.0R i 1.1R z odczytami basenu.

## 1.2.0

Zgodna wstecz z 1.1.0: szkice basenu 5.1R i nawadniania 3.2R kompiluja sie bez zmian i zachowuja sie tak samo
(pelny zestaw testow 1.1.0 przechodzi bez modyfikacji, poza dostosowaniem atrapy NVS).

**Nowe moduly i funkcje**
- `CcMqttSession`: polecenia liczbowe i tekstowe. `addCommandTopic(topic, CcCmdKind::Number | Text)`, hooki `onExecuteNumber`,
  `onExecuteText`. Liczba jest parsowana scisle (tylko cyfry, `.`, `+`, `-`, `e`, `E`; bez przecinka, spacji, `nan`, `inf`);
  niepoprawne polecenie jest odrzucane i liczone w `droppedCount()`. `parseNumber()` dostepne publicznie.
- `CcHaDiscovery` / `CcHaEntity`: encja `number` (`hasRange`, `minValue`, `maxValue`, `step`, `mode`), `stateOn`/`stateOff`
  dla `switch` (bez naduzywania `optimistic`), `precision` (`suggested_display_precision`). Bufor JSON 896 B.
- `CcJsonWriter`: `kvInt`, `kvNum` (liczby w JSON).
- `CcSettings`: trwale ustawienia calkowite w NVS (domyslna, zakres, walidacja, zapis tylko przy zmianie i z opoznieniem
  od ostatniej zmiany, ponawianie po bledzie).
- `CcCounter`: trwaly licznik z okresowym zapisem (domyslnie co godzine, tylko gdy sie zmienil).
- `CcSelfDiag`: flagi aplikacyjne `addAppFlag(nazwa)` / `setAppFlag(i, on)`; nazwy trafiaja do „Opisu problemu sterownika”.
  `mask()` ma teraz 16 bitow (bity 8-15 = flagi aplikacyjne); `onChange` przyjmuje `uint16_t`.
- `CcOneWire` / `CcDs18b20`: wlasny 1-Wire (OneWire 2.3.8 nie kompiluje sie na ESP32-C6) i nieblokujacy odczyt wielu DS18B20
  po adresach ROM z CRC; nieprawidlowe: brak impulsu obecnosci, CRC, -127 C, 85 C, poza -55..125 C; licznik kolejnych bledow,
  wiek odczytu.
- `ccSerialBegin(baud)`: `Serial.begin` + `setTxTimeoutMs(0)` na plytkach z natywnym USB (bez tego petla stoi ok. 2 s,
  gdy nikt nie czyta portu).

**Logi**
- MQTT: `Connecting to broker <host>:<port>...` (B-01).
- Wi-Fi: SSID przy starcie, `Connected` z adresem IP i RSSI, `Connection lost`, `Disconnected. Reason: <kod> <nazwa>` (B-02;
  z ograniczeniem czestosci, logowane z `loop()`).
- Wi-Fi: co 15 s, gdy brak polaczenia: `Not connected. Status, attempts, SSID length, password length` (diagnostyka pustych
  danych dostepowych; hasla nie sa logowane, tylko ich dlugosc).

**ESP32-C6**
- `CcReset::reasonText`: USB, JTAG, EFUSE, PWR_GLITCH, CPU_LOCKUP (porownanie liczbowe, dziala tez na starszym IDF);
  PWR_GLITCH i CPU_LOCKUP traktowane jako nieoczekiwane.

**Narzedzia**
- `extras/CcSecrets`: wspolny plik z danymi dostepowymi (B-11).

## 1.1.0

Zgodna wstecz z 1.0.0: szkice 5.0R (basen) i 3.1R (nawadnianie) kompiluja sie bez zmian i daja identyczne zachowanie.

**Nowe moduly**
- `CcMqttSession` - sesja MQTT wspolna dla kontrolerow: polaczenie z LWT (qos 1, retained), czyszczenie retained polecen
  przed subskrypcja, kolejnosc synchronizacji (stany -> "online" -> gotowosc -> discovery), ponawianie synchronizacji
  i discovery, licznik reconnectow, kolejka polecen FIFO (rozmiar 12, 1 polecenie na obieg).
- `CcHaDiscovery` - generyczny builder konfiguracji discovery (sensor, switch, binary_sensor, valve, ...) z blokiem `device`.
  Projekty nie potrzebuja juz ArduinoJson.
- `ccAdd...Entry` - pojedyncze encje diagnostyczne (zestawy `ccAdd...Entries` dzialaja jak w 1.0.0),
  `ccAddMqttEntries` (mqtt_reconnects, dropped_commands), `ccServiceProblemFlag` (publikacja flagi problemu).
- `CcJsonWriter::kvBool` (prawdziwe wartosci logiczne w JSON).

**Zmiana zachowania wzgledem kodu z 2.2R / 5.0R po przejsciu na CcMqttSession**
- Polecenie, ktore przyjdzie przed gotowa sesja, jest odrzucane i liczone w `dropped_commands`
  (wczesniej w nawadnianiu trafialo do kolejki i wykonywalo sie po resynchronizacji).
- Warunek wykonania polecenia to wylacznie "sesja gotowa".
- Rozmiar kolejki polecen: 12 (basen mial 8).
- Czas sesji pochodzi wylacznie z `loop(now, ...)`; pierwsza proba polaczenia nastepuje reconnectIntervalMs po `begin()`.

**Wymagania**: biblioteka PubSubClient (zaleznosc `depends=PubSubClient`).

## 1.0.0

Watchdog, Wi-Fi, OTA, RTC i reset, diagnostyka, self-diagnostyka.
