# esp32-sterowniki

Rodzina sterowników ESP32 do domu i ogrodu, zintegrowanych z **Home Assistant** przez **MQTT** i zbudowanych na wspólnej
bibliotece niezawodności **ControllerCore**. Projekt prowadzę jednoosobowo: wymagania, decyzje, przegląd zmian, testy na
sprzęcie i wydania są moje, a kod powstaje we współpracy z AI (Claude).

> **EN:** A family of ESP32 controllers (garden irrigation, pool with solar collector, central-heating pump, septic tank
> level) integrated with Home Assistant over MQTT and built on a shared reliability library. I own the requirements,
> design decisions, code review, hardware testing and releases; the code is written together with AI (Claude).
> Documentation is in Polish.

## Co robią sterowniki

| Sterownik | Zadanie | Najważniejsze cechy |
|---|---|---|
| **Nawadnianie** (ESP32-WROOM-32U) | 10 zaworów 24 V AC | blokada break-before-make, limit pracy zaworu 30 min, awaryjne zamknięcie po 5 min bez łączności, po resecie wszystkie zawory zamknięte |
| **Basen i kolektor słoneczny** (ESP32-WROOM-32U) | pompy basenu i kolektora | automatyka pompy obiegowej od nasłonecznienia (panel PV + INA219) i różnicy temperatur na kolektorze, tryby auto / ręczny, po awaryjnym restarcie powrót do ostatniego stanu pomp |
| **Pompa CO** (nanoESP32-C6, ekran) | pompa obiegowa kuchni kaflowej z płaszczem wodnym | autonomiczna logika z priorytetami (awaria czujnika = pompa pracuje), ochrona pompy przed zakleszczeniem, ekran z odczytami pobieranymi przez MQTT ze sterownika basenu |
| **Poziom szamba** | pomiar poziomu | filtrowanie odczytów i alarm awarii pomiaru; w testach na gałęzi `wydanie/core-1.7` |

<p align="center"><img src="docs/img/sterownik-montaz.jpg" width="560" alt="Sterownik nawadniania (10 sekcji) w trakcie montażu: moduł 8 przekaźników, przed dołożeniem dwóch kolejnych kanałów"><br><em>Sterownik nawadniania (10 sekcji) w trakcie montażu: moduł 8 przekaźników, przed dołożeniem dwóch kolejnych kanałów</em></p>

<p align="center"><img src="docs/img/ha-nawadnianie.png" width="760" alt="Sterownik nawadniania w Home Assistant"><br><em>Ten sam sterownik w Home Assistant: 10 zaworów, wersja firmware i diagnostyka wykryte automatycznie przez MQTT</em></p>

<p align="center"><img src="docs/img/ha-diagnostyka.png" width="400" alt="Encje diagnostyczne sterownika w Home Assistant"><br><em>Autodiagnostyka z biblioteki ControllerCore: pamięć, czas pętli, reconnecty, powód resetu, sygnał Wi-Fi i zbiorcza flaga „Problem sterownika”</em></p>

## Zasady projektowe

- **Bezpieczeństwo przed wygodą:** sterowanie działa lokalnie, także bez Wi-Fi, MQTT i Home Assistant; po resecie sterownik
  przechodzi w stan bezpieczny.
- **Niezawodność:** watchdog, nieblokujące łączenie z Wi-Fi i brokerem, autodiagnostyka (pamięć, czas pętli, słaby sygnał)
  z flagą „Problem sterownika” i powiadomieniem push w Home Assistant.
- **Jedna biblioteka dla wszystkich:** wspólny schemat tematów MQTT, automatyczne wykrywanie encji w Home Assistant,
  aktualizacje przez sieć (OTA) z hasłem, konsola poleceń przez port szeregowy i MQTT.
- **Hasła nigdy w repozytorium:** dane dostępowe są w osobnej bibliotece na komputerze, w repozytorium jest pusty szablon.

## Architektura

<p align="center"><img src="docs/img/architektura.png" width="820" alt="Architektura: sterowniki ESP32 na bibliotece ControllerCore, broker MQTT i Home Assistant"></p>

Każdy sterownik działa samodzielnie i steruje urządzeniami także bez łączności. Przez broker MQTT publikuje stany i diagnostykę
oraz odbiera polecenia, a Home Assistant sam wykrywa jego encje. Źródło schematu: [`docs/img/architektura.dot`](docs/img/architektura.dot) (Graphviz).

## Jak pracuję

- **Wymagania przed kodem.** Każda zmiana ma ticket w GitHub Issues z celem, zakresem i kryterium zamknięcia. Większe
  sterowniki mają specyfikację z zapisanymi decyzjami, np. [`docs/SPEC_sterownik_pompy_CO.md`](docs/SPEC_sterownik_pompy_CO.md).
- **Gałęzie wydań i pull requesty.** `main` to zawsze wersja sprawdzona na sprzęcie.
- **CI w GitHub Actions.** Testy biblioteki i logiki sterowania na komputerze, z atrapami sprzętu, oraz przebieg całych
  szkiców ze sprawdzeniem tematów MQTT i encji Home Assistant.
- **Wersjonowanie.** Wersja jest w kodzie, tag powstaje automatycznie po scaleniu, biblioteka ma
  [CHANGELOG](libraries/ControllerCore/CHANGELOG.md).
- **Praca z AI.** Kod pisze Claude. Ja ustalam wymagania, podejmuję decyzje projektowe, przeglądam zmiany, testuję na
  sprzęcie i decyduję o wydaniu.

---

# Dokumentacja techniczna

## Struktura repozytorium

| Folder | Zawartość | Wersja |
|---|---|---|
| `libraries/ControllerCore/` | wspólna biblioteka (watchdog, Wi-Fi, OTA, sesja MQTT, discovery HA, diagnostyka, DS18B20, ustawienia NVS, odczyty z innych sterowników, fasada CcApp, konsola poleceń, wspólny schemat tematów) | 1.7.0 |
| `firmware/esp32_co_controller/` | sterownik pompy obiegowej CO (ESP32-C6, ekran, dioda RGB) | 1.5R |
| `firmware/esp32_pool_controller/` | sterownik basenu i kolektora | 5.7R |
| `firmware/esp32_irrigation_controller/` | sterownik nawadniania (10 zaworów) | 3.7R |
| `firmware/esp32_szambo_controller/` | pomiar poziomu szamba (ESP-WROOM-32, czujnik ultradźwiękowy RCWL-1655) | 1.0R (w testach) |
| `templates/CcSecrets/` | **szablon** pliku z hasłami (puste pola) | 1.0.0 |
| `tests/`, `tests_hw/` | testy logiki na komputerze i szkice testowe na sprzęt | |
| `docs/` | BACKLOG, specyfikacja CO, schematy, automatyzacja HA, migracja na schemat Core 1.6 | |
| `tools/` | skrypt budujący paczki ZIP | |

Numer wersji sterownika jest w pliku `.ino` (`FW_VERSION`), a nie w nazwie pliku: jeden aktualny szkic na sterownik,
historia w Git (tagi i commity), nie w kopiach plików.

## Hasła (CcSecrets) – nigdy w repozytorium

Wspólny plik z danymi Wi-Fi, MQTT i hasłem OTA jest **tylko na komputerze**, w
`Dokumenty/Arduino/libraries/CcSecrets/` (`library.properties` + `src/CcSecrets.h`). Szablon z pustymi polami jest w
`templates/CcSecrets/`: skopiuj go raz do folderu bibliotek i uzupełnij. Folder `libraries/CcSecrets/` jest w `.gitignore`.
Szkice dołączają go bezwarunkowo: `#include <CcSecrets.h>`.

## Praca na komputerze (Arduino IDE)

Najwygodniej: sklonuj repozytorium i podepnij biblioteki zamiast rozpakowywać ZIP-y.

1. Zamknij Arduino IDE.
2. Sklonuj repozytorium, np. do `Dokumenty/Arduino/esp32-sterowniki`.
3. Utwórz dowiązanie (Windows, PowerShell jako administrator, lub użyj kopiowania):
   `New-Item -ItemType Junction -Path "$HOME\Documents\Arduino\libraries\ControllerCore" -Target "$HOME\Documents\Arduino\esp32-sterowniki\libraries\ControllerCore"`
   (wcześniej usuń stary folder `ControllerCore` z `libraries`).
4. Szkice otwieraj z `firmware/<sterownik>/<sterownik>.ino`.
5. Po zmianie nagłówka w bibliotece zmień coś w `.ino` (np. spacja) i zapisz, bo IDE inaczej nie przebuduje szkicu.

Paczki ZIP do instalacji ręcznej: `tools/build_zips.sh` (wynik w `dist/`, poza Git).

## Zasady pracy (żeby nie nadpisywać swojej pracy)

To README jest źródłem zasad dla repozytorium. Instrukcje projektu w Claude są ich skrótem i odsyłają tutaj; przy
rozbieżności obowiązuje README, a rozbieżność poprawiamy w obu miejscach.

- `main` = wersja sprawdzona na sprzęcie. Zmiany trafiają do `main` tylko pull requestem z gałęzi wydania (niżej). Scala tylko właściciel repozytorium. Ochrona `main` w ustawieniach GitHuba (wymagany PR i zielone CI) jest po stronie właściciela; w prywatnym repozytorium na planie Free GitHub jej nie egzekwuje, więc obowiązuje sama zasada.
- Zmiany robione w Arduino IDE zapisuj commitem (GitHub Desktop albo VS Code) i wypychaj na gałąź, zanim poprosisz o dalszą pracę nad tym samym plikiem.
- Przed pracą nad plikiem pobierz najnowszą wersję (`git pull`).
- Każdy pull request uruchamia testy biblioteki i logiki pompy (GitHub Actions, `.github/workflows/tests.yml`).
- **Backlog to GitHub Issues.** Każda zmiana w firmware lub w bibliotece ControllerCore ma swój ticket. Ustalenia (zakres, decyzje, kryterium zamknięcia) zapisujemy w tickecie **przed** rozpoczęciem kodowania.
- **Przepływ zmiany (przy naszej skali bez gałęzi na ticket):** ticket z ustaleniami → commity bezpośrednio na **gałęzi wydania** (`wydanie/co-1.3`, `wydanie/core-1.5`, …), każdy z numerem ticketu w opisie (np. `CO 1.3R: trend zasilania (#52)`) → testy na komputerze z sanitizerami → przegląd całego diffu (niżej) → test na sprzęcie → jeden PR gałęzi wydania do `main` z `Closes #…` dla wszystkich ticketów paczki.
- **Gałąź wydania** to paczka do testów: powstaje z `main`, ma podniesiony numer wersji (`FW_VERSION` / `CC_VERSION`) i zbiera zmiany z kamienia milowego o tej nazwie. Wgrywasz ją na sprzęt, przełączając gałąź w GitHub Desktop. `main` zostaje wersją sprawdzoną na sprzęcie. Testy CI uruchamiają się przy każdym pushu na `wydanie/*`.
- Scalenie gałęzi wydania do `main` zamyka tickety, a tag powstaje automatycznie z wersji w kodzie (`.github/workflows/tagi.yml`).
- Zmiany samej dokumentacji (README, indeks backlogu, `docs/`, w tym automatyzacje HA w YAML) nie wymagają ticketu ani gałęzi wydania; jeśli trwa wydanie, mogą iść na jego gałąź.
- **Każdy szkic przechodzi `bash tests/sketch_host/run.sh` przed pushem** (kompilacja i przebieg z atrapami: tematy, encje, polecenia, konsola). To jedyne sprawdzenie pełnego szkicu bez ESP32; nie zastępuje kompilacji w Arduino IDE.
- **Zmiana tematów MQTT lub `unique_id`** = w tej samej paczce wpis w instrukcji migracji (`docs/migracja_*.md`: mapowanie i sprzątanie HA) i aktualizacja automatyzacji HA. Stare urządzenie usuwamy w HA **przed** wgraniem (czyste ID encji bez `_2`).
- **Repozytorium jest publiczne:** poza hasłami (sekcja wyżej) nie trafiają tu dane osobiste ani adresy: nazwy telefonów w usługach `notify`, e-maile, publiczne adresy IP i domeny. W `docs/` i YAML-ach HA tylko placeholdery (np. `notify.mobile_app_TWOJ_TELEFON`).
- **Każda zmiana szkicu na gałęzi wydania podnosi jego `FW_VERSION`** (raz na wydanie) i dodaje linijkę w nagłówku szkicu (`// 5.7R (#75): …`). Bez nowej wersji tag się nie utworzy (istniejących tagów workflow nie nadpisuje).
- **CI z minimalnymi uprawnieniami:** workflow dostaje tylko potrzebne prawa (`permissions: contents: read`; zapis tylko w workflow tagów).
- **Czynności serwisowe przez konsolę**, nie przez kod jednorazowy przy starcie (np. usuwanie encji, zerowanie liczników). Polecenia nieodwracalne wymagają słowa `tak`.

## Przegląd zmian i architektura

- **Przegląd przed PR do `main`:** zanim gałąź wydania pójdzie pull requestem do `main`, cały jej diff względem `main` przechodzi osobny przegląd, robiony nie przez autora kodu (osobna sesja lub osoba). Uwagi dzielimy na **blokujące** (bezpieczeństwo, błąd) i **do poprawy** (styl, duplikacja). Poprawki wchodzą na gałąź wydania, a opis PR zawiera listę uwag i co z każdą zrobiono. Ostatnim recenzentem jest właściciel repozytorium: scala po teście na sprzęcie.
  - *Kolejność:* przegląd odbywa się **przed testem na sprzęcie**, po przejściu testów na komputerze z sanitizerami. Poprawki z przeglądu wchodzą na gałąź wydania, recenzent sprawdza zamknięcie uwag blokujących i dopiero wtedy właściciel wgrywa paczkę i testuje. Jeśli test na sprzęcie wymusi dalsze zmiany, recenzent przegląda tylko nowy fragment diffu.
  - *Gdzie uwagi:* jeden komentarz recenzenta w tickecie wydania. Każda uwaga ma rodzaj (blokująca / do poprawy), plik i linię, a potem status: poprawiona, odrzucona z uzasadnieniem albo odłożona. Gdy wydanie nie ma zbiorczego ticketu, recenzent zakłada ticket „Recenzja wydania X”. Uwaga, która jest osobnym większym problemem, dostaje własny ticket z odnośnikiem w komentarzu.
  - *Refaktor z przeglądu:* o tym, czy wchodzi do bieżącego wydania, decyduje to, czy **zwiększa zakres testów na sprzęcie**. Jeśli nie zwiększa (zachowanie potwierdzają testy na komputerze), można go zrobić od razu na gałęzi wydania. Jeśli zwiększa, decyzję podejmuje właściciel: realizujemy od razu albo zapisujemy jako ticket w backlogu na kolejne wydanie. W obu przypadkach obowiązują zasady refaktoru i dużych zmian niżej.
- **Checklista przeglądu:**
  1. *Przejrzystość:* jedna odpowiedzialność na funkcję i klasę, nazwy mówiące, logika decyzyjna oddzielona od sprzętu i testowalna na komputerze, brak magicznych liczb poza stałymi na górze szkicu.
  2. *Spójność:* szkielet `CcApp`, encje tylko z klucza przez `CcHaDiscovery` / `CcMqttSession`, te same konwencje nazw, komentarzy i obsługi błędów we wszystkich sterownikach.
  3. *Rozwijalność:* wspólny kod w ControllerCore, w szkicu tylko to, co specyficzne dla urządzenia. Zmiana publicznego API biblioteki ma wpis w `CHANGELOG.md` i sprawdzenie wpływu na pozostałe szkice (`tests/sketch_host`).
  4. *Granice warstw:* ekran, dioda i Home Assistant nie wpływają na sterowanie; stan po resecie bezpieczny.
  5. *Zakres:* diff robi to, co opisano w ticketach paczki, i nic więcej.
  6. *Kod do pracy 24/7:*
     - **bezpieczeństwo działania:** bezpieczny stan po resecie, watchdog, sterowanie działa lokalnie bez Wi-Fi, MQTT i HA;
     - **brak blokowania:** bez `delay()` w pętli, czas z `millis()` i maszyny stanów, odczyty czujników i sieci z limitem czasu;
     - **odporność na błędy:** walidacja zakresu odczytów, brak danych zgłaszany w HA (`None`, diagnostyka), a nie ukrywany starą wartością: przy błędzie odczytu nie publikujemy (HA zostaje z ostatnim dobrym odczytem i jego czasem), od progu awarii `None` i `SENSOR_FAIL`. Sterowanie może przez ustaloną liczbę cykli (stała w szkicu, np. 2) użyć ostatniej dobrej wartości jako tłumienia pojedynczych zakłóceń (#78);
     - **zasoby:** bez dynamicznej alokacji w pętli (`String`, `new`), stałe bufory;
     - **DRY i jedno źródło prawdy:** każda stała, próg i stan w jednym miejscu, bez kopii w kilku plikach;
     - **testowalność:** czysta logika (decyzje sterowania) w osobnych plikach, bez zależności od sprzętu, z testami w `tests/`;
     - **czytelność:** komentarz mówi *dlaczego*, nie *co*; krótkie funkcje;
     - **YAGNI:** ControllerCore rozbudowujemy, gdy tego samego potrzebują co najmniej dwa sterowniki; wcześniej kod zostaje w szkicu.
- **Patrzymy na całość:** przed zmianą lub dodaniem funkcji w firmware sprawdzamy pozostałe sterowniki i ControllerCore: czy to już nie istnieje i czy nie nadaje się do uspójnienia lub przeniesienia do biblioteki. Wynik zapisujemy w tickecie przed kodowaniem. Przeniesienie do biblioteki to osobny, duży ticket do zatwierdzenia; do tego czasu zmiana zostaje w szkicu z adnotacją w tickecie.
- **Refaktor nie jest celem samym w sobie.** Domyślnie go nie robimy. Najpierw opisujemy implikacje (ryzyko, wpływ na inne sterowniki, koszt testu na sprzęcie) i konkretną korzyść (np. nowy sterownik bez kopiowania kodu, prostsze testy, mniej miejsc do zmiany). Refaktor ma komentarz w tickecie (co, dlaczego, co ma się nie zmienić) albo osobny ticket, zapisany przed kodowaniem, i osobny commit z numerem ticketu. Refaktor nie zmienia zachowania: dowodzą tego testy na komputerze, a czego nie da się tak sprawdzić, wymaga testu na sprzęcie.
- **Duże zmiany zatwierdza właściciel w tickecie przed kodowaniem:** struktura biblioteki, logika sterowania, publiczne API, wszystko, co dotyka pompy lub zaworów. Mały, bezpieczny porządek (nazwa, stała, duplikat) w zakresie ticketu można zrobić od razu, jeśli potwierdzają go testy na komputerze.

## Zasady techniczne (szkice na ControllerCore)

- **Wspólny schemat tematów:** encje tylko z klucza (`CcHaDiscovery::entity/measurement`, `app.publishEntity`, `app.publish*`): stan `<prefiks>/<klucz>`, polecenie `<prefiks>/<klucz>/set`, diagnostyka `<prefiks>/diagnostics/<klucz>`, `unique_id` `esp32_<prefiks>_<klucz>`. Klucze ASCII po polsku, nazwy encji z polskimi znakami, bez `default_entity_id`. Brak wartości = `None`.
- **Szkielet sterownika na `CcApp`:** stan bezpieczny wyjść → Serial → `app.beginBoot(cfg)` → rzeczy szkicu przed siecią → `app.begin(cfg)` → `app.addCommand(...)` i hooki → w `loop()`: `app.loopBegin()` … logika … `app.loopEnd()`. Każdy sterownik ma własny prefiks. Indeksy poleceń tylko z `addCommand()`, nigdy wpisane liczby. Szkic ustawia w `CcAppConfig` tylko różnice: dane dostępowe przez `ccConfigFromSecrets(cfg)` (`CcSecretsConfig.h`), reszta to domyślne wartości biblioteki. Logi przez `ccSerialBegin()` i `CC_LOG`, nie `Serial.*`; log diagnostyczny co 5 min ma wspólną część z `CcApp`, szkic dopisuje tylko swoje linie (`onDiagnosticsLog`).
- **Sterowanie jest niezależne od warstw pokazujących:** ekran i dioda nie wpływają na pompy ani zawory. Po zimnym starcie pompy są wyłączone, a zawory zamknięte. Wyjątek: basen po resecie awaryjnym (WDT, PANIC, BROWNOUT, restart programowy np. po OTA) przywraca ostatni stan pomp z pamięci RTC, z ochroną przed pętlą restartów.
- **Stałe na górze szkicu:** nowe progi, czasy i piny jako nazwane stałe, nie liczby w kodzie.
- **Komentarze w kodzie bez polskich znaków (ASCII).** Czcionki GFX nie mają polskich znaków: akcenty na ekranie rysujemy ręcznie.
- **Zmiana zachowania biblioteki** ma wpis w `libraries/ControllerCore/CHANGELOG.md`. Wzorzec `extras/host_test/golden_trace.txt` odświeżamy tylko świadomie (`UPDATE_GOLDEN=1`), z opisem powodu w CHANGELOG.
- **Diagnostyka czujników:** każdy czujnik podłączony do sterownika ma wykrywanie awarii (np. kilka kolejnych błędnych odczytów), a awaria ustawia flagę aplikacyjną `SENSOR_FAIL` w self-diagnostyce (jedna nazwa we wszystkich sterownikach, #78), widoczną jako „Problem sterownika” w HA. Flaga tylko informuje: sterowanie reaguje na brak danych samo (stan bezpieczny), a nie na flagę. Nowy czujnik to komplet: wykrywanie awarii, `SENSOR_FAIL`, `None` w HA i scenariusz awarii w `tests/sketch_host`. Wyjątki, gdzie awarii nie da się wiarygodnie wykryć: czujnik deszczu w basenie i LD2410 w CO (#78).
- **Nowa flaga self-diagnostyki** (biblioteki albo szkicu) ma opis w mapie kodów automatyzacji push (`docs/ha_automatyzacja_push_sterowniki.yaml`), inaczej powiadomienie pokaże surowy kod.
- **Czas w pętli:** `now` z `loopBegin()` jest sprzed wykonania poleceń MQTT. Do porównań z chwilą ustawioną przez polecenie (otwarcie zaworu, start pompy) używaj `millis()`; inaczej różnica bez znaku przekręca się (błąd limitu 30 min w nawadnianiu 3.6R, złapany przez `tests/sketch_host`). Czas z `millis()` (zmienne, stałe, parametry) zawsze w `uint32_t`, nie `unsigned long`: na komputerze `unsigned long` ma 64 bity i test przepełnienia `millis()` niczego by nie sprawdził (#72, #75).

## Testy

```
bash libraries/ControllerCore/extras/host_test/run.sh
g++ -std=c++17 -I firmware/esp32_co_controller tests/co_pump_logic/test_CoPumpLogic.cpp -o /tmp/t && /tmp/t
g++ -std=c++17 -I firmware/esp32_pool_controller tests/pool_solar_logic/test_PoolSolarLogic.cpp -o /tmp/t && /tmp/t
g++ -std=c++17 -I firmware/esp32_szambo_controller tests/szambo_level/test_SzamboLevel.cpp -o /tmp/t && /tmp/t
bash tests/sketch_host/run.sh
```

`tests/sketch_host` uruchamia każdy szkic w trzech trybach czasu atrapy: czas stały w obiegu, czas płynący (każde `millis()` +1 ms,
wykrywa błędy „`now` z początku obiegu kontra `millis()`”) i przełom (start 40 s przed przepełnieniem `millis()`), oraz scenariusze
awarii (`driver_<sterownik>.cpp`: utrata brokera i Wi-Fi, reset awaryjny, błędne polecenia). Czas w szkicach trzymamy w `uint32_t`:
`unsigned long` ma na komputerze 64 bity i przełom nie byłby sprawdzony. CI powtarza testy z sanitizerami (`EXTRA_FLAGS`).

Obowiązkowo: wszystkie trzy tryby czasu przechodzą, a przed PR do `main` także z sanitizerami
(`EXTRA_FLAGS="-fsanitize=address,undefined" UBSAN_OPTIONS=halt_on_error=1 ASAN_OPTIONS=detect_leaks=0`, oba skrypty `run.sh`).
Nowy szkic dostaje własny `driver_<sterownik>.cpp` ze scenariuszami (awaria każdego czujnika, brak brokera i Wi-Fi, niepoprawne
polecenia), nie tylko przebieg podstawowy.
