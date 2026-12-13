# esp32-sterowniki

Rodzina całodobowych sterowników ESP32 do domu i ogrodu, zintegrowanych z **Home Assistant** przez **MQTT**
i zbudowanych na wspólnej bibliotece niezawodności **ControllerCore**. Projekt prowadzę jednoosobowo: wymagania, decyzje,
przegląd zmian, testy na sprzęcie i wydania są moje, a kod powstaje we współpracy z AI (Claude).

> **EN:** A family of ESP32 controllers (garden irrigation, pool with solar collector, central-heating pump, septic tank
> level) integrated with Home Assistant over MQTT and built on a shared reliability library. I own the requirements,
> design decisions, code review, hardware testing and releases; the code is written together with AI (Claude).
> Documentation is in Polish.

## Sterownik basenu i kolektora słonecznego

Najbardziej rozbudowany sterownik w rodzinie (ESP32-WROOM-32U), rozwijany przez kolejne wydania (historia
w tagach `pool-*`). Steruje pompą basenu i pompą obiegową kolektora słonecznego.

- **Automatyka pompy obiegowej w sterowniku:** start od nasłonecznienia mierzonego panelem PV (INA219), po przepłukaniu
  dalsza praca zależna od różnicy temperatur za i przed kolektorem, tryby auto / ręcznie ON / ręcznie OFF. Działa bez
  Wi-Fi, MQTT i Home Assistant. Logika jest wydzielona i testowana na komputerze.
- **Progi automatyki ustawiane w Home Assistant:** próg startu nasłonecznienia, kalibracja panelu PV, minimalny zysk
  temperatury i czas przepłukania (encje konfiguracji, zapis w pamięci NVS), bez wgrywania firmware przy kalibracji.
- **Blokady ochronne:** po nieudanym starcie (brak zysku temperatury) blokada ponownego startu 10, 20 i 40 min; bez
  odczytu PV pompa nie startuje, a przy awarii czujnika temperatury pracująca pompa zależy tylko od nasłonecznienia.
- **Zachowanie po resecie:** po włączeniu zasilania pompy wyłączone; po awaryjnym restarcie (watchdog, brownout, OTA)
  powrót do ostatniego stanu, a po 3 awaryjnych restartach bez 10 min stabilnej pracy pompy wyłączone.
- **Czujniki z wykrywaniem awarii:** DS18B20, AHT20, BMP280 i INA219; awaria czujnika to flaga „Problem sterownika”.
  Przy błędzie odczytu stara wartość nie jest publikowana jako świeża, a od 3. błędu Home Assistant pokazuje brak wartości.

## ControllerCore

Wspólna biblioteka wszystkich sterowników ([CHANGELOG](libraries/ControllerCore/CHANGELOG.md)): watchdog, nieblokujące
łączenie z Wi-Fi i brokerem, OTA z hasłem, sesja MQTT ze wspólnym schematem tematów, automatyczne wykrywanie encji
w Home Assistant, autodiagnostyka, ustawienia w pamięci NVS i konsola poleceń przez port szeregowy i MQTT. Szkic ustawia
tylko to, czym różni się od reszty.

## Pozostałe sterowniki

| Sterownik | Zadanie | Najważniejsze cechy |
|---|---|---|
| **Nawadnianie** (ESP32-WROOM-32U) | 10 zaworów 24 V AC | blokada break-before-make, limit pracy zaworu 30 min, awaryjne zamknięcie po 5 min bez łączności, po resecie zawory zamknięte |
| **Pompa CO** (nanoESP32-C6, ekran) | pompa obiegowa kuchni kaflowej z płaszczem wodnym | autonomiczna logika z priorytetami (awaria czujnika = pompa pracuje), ochrona przed zakleszczeniem, ekran z odczytami ze sterownika basenu |
| **Poziom szamba** (ESP-WROOM-32) | pomiar poziomu czujnikiem ultradźwiękowym | filtrowanie odczytów, alarm awarii pomiaru, wymiary zbiornika i interwał ustawiane w Home Assistant ([montaż](docs/szambo.md)) |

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
| `firmware/esp32_pool_controller/` | sterownik basenu i kolektora | 5.8R |
| `firmware/esp32_irrigation_controller/` | sterownik nawadniania (10 zaworów) | 3.7R |
| `firmware/esp32_szambo_controller/` | pomiar poziomu szamba (ESP-WROOM-32, czujnik ultradźwiękowy RCWL-1655) | 1.0R |
| `templates/CcSecrets/` | **szablon** pliku z hasłami (puste pola) | 1.0.0 |
| `tests/`, `tests_hw/` | testy logiki na komputerze i szkice testowe na sprzęt | |
| `docs/` | BACKLOG, specyfikacja CO, montaż szamba, schematy, automatyzacja HA, migracja na schemat Core 1.6 | |
| `tools/` | skrypt budujący paczki ZIP | |

Numer wersji sterownika jest w pliku `.ino` (`FW_VERSION`), a nie w nazwie pliku: jeden aktualny szkic na sterownik,
historia w Git (tagi i commity), nie w kopiach plików.

## Sterownik szamba: montaż i konfiguracja

Montaż czujnika, konfiguracja zbiornika i interwału pomiaru z Home Assistant: [`docs/szambo.md`](docs/szambo.md).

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
- Każdy pull request uruchamia testy biblioteki, logiki sterowania i szkiców (GitHub Actions, `.github/workflows/tests.yml`).
- **Backlog to GitHub Issues.** Każda zmiana w firmware lub w bibliotece ControllerCore ma swój ticket. Ustalenia (zakres, decyzje, kryterium zamknięcia) zapisujemy w tickecie **przed** rozpoczęciem kodowania.
- **Przepływ zmiany (przy naszej skali bez gałęzi na ticket):** ticket z ustaleniami → commity bezpośrednio na **gałęzi wydania** (`wydanie/co-1.3`, `wydanie/core-1.5`, …), każdy z numerem ticketu w opisie (np. `CO 1.3R: trend zasilania (#52)`) → testy na komputerze z sanitizerami → przegląd całego diffu (niżej) → test na sprzęcie → jeden PR gałęzi wydania do `main` z `Closes #…` dla wszystkich ticketów paczki.
- **Gałąź wydania** to paczka do testów: powstaje z `main`, ma podniesiony numer wersji (`FW_VERSION` / `CC_VERSION`) i zbiera zmiany z kamienia milowego o tej nazwie. Wgrywasz ją na sprzęt, przełączając gałąź w GitHub Desktop. `main` zostaje wersją sprawdzoną na sprzęcie. Testy CI uruchamiają się przy każdym pushu na `wydanie/*`. Razem z gałęzią powstaje ticket wydania (niżej, „Przegląd zmian i architektura”). **Przy otwieraniu nowego wydania z backlogu przeglądamy tylko tickety z etykietą `codereview`** (uwagi odłożone z wcześniejszych przeglądów, zob. „Odłożone uwagi”) i proponujemy, które dołączyć. Pozostałe tickety backlogu są poza zakresem, chyba że właściciel zdecyduje inaczej.
- Scalenie gałęzi wydania do `main` zamyka tickety, a tag powstaje automatycznie z wersji w kodzie (`.github/workflows/tagi.yml`).
- Zmiany samej dokumentacji (README, indeks backlogu, `docs/`, w tym automatyzacje HA w YAML) nie wymagają ticketu ani gałęzi wydania; jeśli trwa wydanie, mogą iść na jego gałąź.
- **Każdy szkic przechodzi `bash tests/sketch_host/run.sh` przed pushem** (kompilacja i przebieg z atrapami: tematy, encje, polecenia, konsola). To jedyne sprawdzenie pełnego szkicu bez ESP32; nie zastępuje kompilacji w Arduino IDE.
- **Zmiana tematów MQTT lub `unique_id`** = w tej samej paczce wpis w instrukcji migracji (`docs/migracja_*.md`: mapowanie i sprzątanie HA) i aktualizacja automatyzacji HA. Stare urządzenie usuwamy w HA **przed** wgraniem (czyste ID encji bez `_2`).
- **Repozytorium jest publiczne:** poza hasłami (sekcja wyżej) nie trafiają tu dane osobiste ani adresy: nazwy telefonów w usługach `notify`, e-maile, publiczne adresy IP i domeny. W `docs/` i YAML-ach HA tylko placeholdery (np. `notify.mobile_app_TWOJ_TELEFON`).
- **Każda zmiana szkicu na gałęzi wydania podnosi jego `FW_VERSION`** (raz na wydanie) i dodaje linijkę w nagłówku szkicu (`// 5.7R (#75): …`). Bez nowej wersji tag się nie utworzy (istniejących tagów workflow nie nadpisuje).
- **CI z minimalnymi uprawnieniami:** workflow dostaje tylko potrzebne prawa (`permissions: contents: read`; zapis tylko tam, gdzie jest celem workflow: tagi w `tagi.yml`, ticket wydania w `ticket_wydania.yml`).
- **Czynności serwisowe przez konsolę**, nie przez kod jednorazowy przy starcie (np. usuwanie encji, zerowanie liczników). Polecenia nieodwracalne wymagają słowa `tak`.

## Przegląd zmian i architektura

- **Przegląd przed PR do `main`:** zanim gałąź wydania pójdzie pull requestem do `main`, jej diff przechodzi osobny przegląd, robiony nie przez autora kodu (osobna sesja lub osoba). Poprawki wchodzą na gałąź wydania, a opis PR zawiera listę uwag i co z każdą zrobiono. Ostatnim recenzentem jest właściciel repozytorium: scala po teście na sprzęcie.
  - *Zakres:* cały diff gałęzi wydania względem `main` (`main...wydanie/X`), także dokumentacja i gałęzie scalone do gałęzi wydania. Dokumentację (README, `docs/`, YAML HA) sprawdzamy tylko pod kątem zgodności z kodem i braku danych osobistych.
  - *Testy:* recenzent obowiązkowo uruchamia komendy z sekcji „Testy”, bez sanitizerów i z sanitizerami (flagi jak w CI), i podaje wynik w komentarzu.
  - *Rodzaje uwag:* **blokująca** to uwaga, której skutkiem może być złe sterowanie (pompy, zawory, stan po resecie), utrata danych (np. nastaw, liczników), luka bezpieczeństwa albo ujawnienie danych (hasła, dane osobiste). Pozostałe, także błąd o małym skutku, styl i duplikacja, są **do poprawy**. Recenzent przy każdej uwadze opisuje skutek; właściciel może podnieść uwagę do blokującej.
  - *Kolejność:* przegląd odbywa się **przed testem na sprzęcie**, po przejściu testów na komputerze z sanitizerami. Poprawki z przeglądu wchodzą na gałąź wydania, recenzent sprawdza zamknięcie uwag blokujących i dopiero wtedy właściciel wgrywa paczkę i testuje. Jeśli test na sprzęcie wymusi dalsze zmiany, recenzent przegląda tylko nowy fragment diffu.
  - *Rundy:* **runda 1** to przegląd całego diffu i poprawki przyjętych uwag. W **rundzie 2** recenzent sprawdza tylko nowy fragment diffu i zamknięcie uwag blokujących; nowe uwagi może zgłosić tylko do zmian z rundy 1 (regresje, błędy w poprawkach). Po rundzie 2 nowe uwagi „do poprawy” są odkładane do backlogu na kolejne wydanie. Nowa uwaga blokująca po rundzie 2 zatrzymuje proces: przedstawiamy ją właścicielowi z rekomendacją, a trzecia runda jest tylko za jego zgodą. Zmiany po teście na sprzęcie to nowa runda, obejmująca tylko nowy fragment diffu.
  - *Ticket wydania:* ticket „Wydanie X” powstaje automatycznie przy utworzeniu gałęzi `wydanie/X` (`.github/workflows/ticket_wydania.yml`, treść z szablonu `.github/ISSUE_TEMPLATE/wydanie.md`). Zbiera ustalenia dotyczące całego wydania (wersje, kolejność wgrania, co testujemy na sprzęcie) i uwagi z przeglądu. Jeśli nie powstał (np. gałąź utworzona, zanim workflow trafił do `main`), zakładamy go ręcznie z szablonu „Wydanie”.
  - *Gdzie uwagi:* jeden komentarz recenzenta w tickecie wydania na każdy przegląd (pierwszy obejmuje cały diff, kolejne tylko nowe fragmenty). Każda uwaga ma rodzaj (blokująca / do poprawy), skutek, plik i linię oraz pole „status”. Uwaga, która jest osobnym większym problemem, dostaje własny ticket z odnośnikiem w komentarzu.
  - *Statusy uwag:* aktualizuje autor poprawki, edytując komentarz recenzenta: w polu „status” wpisuje „poprawiona w `<commit>`”, „odrzucona” z uzasadnieniem (tylko uwaga do poprawy, zob. spór niżej) albo „odłożona” z numerem ticketu. Szerszy opis poprawek może dać w osobnym komentarzu. Recenzent przy kolejnym przeglądzie potwierdza zamknięcie uwag blokujących (w swoim komentarzu z tego przeglądu i dopiskiem przy statusie).
  - *Odłożone uwagi:* ticket w backlogu zakłada autor poprawek w chwili odłożenia uwagi (z ustaleniami i odnośnikiem do uwagi w komentarzu recenzenta, bez kodowania) i nadaje mu etykietę `codereview`, a status uwagi zawiera numer tego ticketu. Warunek gotowości PR do `main`: żadna uwaga „odłożona” nie jest bez ticketu; recenzent sprawdza to w ostatniej rundzie, a lista odłożonych uwag z numerami ticketów jest w tickecie wydania.
  - *Spór autora z recenzentem:* uwagę **do poprawy** autor może odrzucić z uzasadnieniem w komentarzu; recenzent ma jedną odpowiedź, a przy dalszej niezgodzie uwaga zostaje odrzucona, a spór jest opisany w opisie PR. Uwagi **blokującej** autor nie odrzuca sam: jeśli recenzent ją podtrzymuje, rozstrzyga właściciel repozytorium, któremu przedstawiamy obie racje z rekomendacją. Do decyzji kod nie idzie na sprzęt. Decyzję zapisujemy w komentarzu w tickecie wydania z datą.
  - *Refaktor z przeglądu:* o tym, czy wchodzi do bieżącego wydania, decyduje to, czy **zwiększa zakres testów na sprzęcie**. Jeśli nie zwiększa (zachowanie potwierdzają testy na komputerze), można go zrobić od razu na gałęzi wydania. Jeśli zwiększa, decyzję podejmuje właściciel: realizujemy od razu albo zapisujemy jako ticket w backlogu na kolejne wydanie (z etykietą `codereview`, jak odłożone uwagi). W obu przypadkach obowiązują zasady refaktoru i dużych zmian niżej.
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
- **Duże zmiany zatwierdza właściciel w tickecie przed kodowaniem:** struktura biblioteki, logika sterowania, publiczne API, wszystko, co dotyka pompy lub zaworów. Zatwierdzenie to zwykły komentarz właściciela w tickecie, bez zaznaczania pól. Właściciel może też zatwierdzić zakres w sesji, która przygotowała ticket: wtedy ta sesja odnotowuje to w tickecie z datą i cytatem. Bez śladu zatwierdzenia w tickecie duża zmiana nie startuje. Mały, bezpieczny porządek (nazwa, stała, duplikat) w zakresie ticketu można zrobić od razu, jeśli potwierdzają go testy na komputerze.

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
bash tests/run_logic.sh
bash tests/sketch_host/run.sh
```

`tests/run_logic.sh` kompiluje i uruchamia testy czystej logiki (CO: pompa, trend, obecność; basen; szambo); CI używa tego samego
skryptu, więc lista testów jest w jednym miejscu.

`tests/sketch_host` uruchamia każdy szkic w trzech trybach czasu atrapy: czas stały w obiegu, czas płynący (każde `millis()` +1 ms,
wykrywa błędy „`now` z początku obiegu kontra `millis()`”) i przełom (start 40 s przed przepełnieniem `millis()`), oraz scenariusze
awarii (`driver_<sterownik>.cpp`: utrata brokera i Wi-Fi, reset awaryjny, błędne polecenia). Czas w szkicach trzymamy w `uint32_t`:
`unsigned long` ma na komputerze 64 bity i przełom nie byłby sprawdzony.

Z sanitizerami (te same flagi i komendy co w kroku „Sanitizery” w `.github/workflows/tests.yml`; zmieniamy je w obu miejscach naraz):

```
export EXTRA_FLAGS="-fsanitize=address,undefined -fno-omit-frame-pointer -g"
export UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1 ASAN_OPTIONS=detect_leaks=0 OUT=/tmp/sketch_host_asan
bash libraries/ControllerCore/extras/host_test/run.sh
bash tests/run_logic.sh
bash tests/sketch_host/run.sh
```

Obowiązkowo: wszystkie trzy tryby czasu przechodzą, a przed PR do `main` i w każdym przeglądzie także wszystkie trzy skrypty z sanitizerami.
Nowy szkic dostaje własny `driver_<sterownik>.cpp` ze scenariuszami (awaria każdego czujnika, brak brokera i Wi-Fi, niepoprawne
polecenia), nie tylko przebieg podstawowy.
