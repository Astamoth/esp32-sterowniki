# Zasady pracy, przeglądu zmian i testów

Szczegółowe zasady dla repozytorium [esp32-sterowniki](../README.md): przepływ zmian, przegląd, zasady techniczne szkiców
i pełne testy. Opis projektu, struktura repozytorium i praca w Arduino IDE są w [README](../README.md).

## Zasady pracy (żeby nie nadpisywać swojej pracy)

Ten plik jest źródłem zasad dla repozytorium. Instrukcje projektu w Claude są ich skrótem i odsyłają tutaj; przy
rozbieżności obowiązuje ten plik, a rozbieżność poprawiamy w obu miejscach.

- `main` = wersja sprawdzona na sprzęcie. Zmiany trafiają do `main` tylko pull requestem z gałęzi wydania (niżej). Scala tylko właściciel repozytorium. `main` jest chroniona regułą w ustawieniach GitHuba (Settings → Rules → Rulesets, ruleset `main`): zmiany tylko przez pull request, wymagany zielony test CI `host-tests`, zakaz usuwania gałęzi i wymuszonego pusha, bez wyjątków (pusta lista obejść).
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
- **Repozytorium jest publiczne:** poza hasłami ([README, „Hasła (CcSecrets)”](../README.md#hasła-ccsecrets--nigdy-w-repozytorium)) nie trafiają tu dane osobiste ani adresy: nazwy telefonów w usługach `notify`, e-maile, publiczne adresy IP i domeny. W `docs/` i YAML-ach HA tylko placeholdery (np. `notify.mobile_app_TWOJ_TELEFON`).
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
  4. *Granice warstw:* ekran, dioda i Home Assistant nie wpływają na sterowanie; stan po resecie bezpieczny. Zmiana parametru (np. nastawy) z HA albo z dotyku ekranu to wejście ustawień, nie wpływ warstwy pokazującej: idzie jedną ścieżką z walidacją zakresu.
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
- **Sterowanie jest niezależne od warstw pokazujących:** ekran i dioda nie wpływają na pompy ani zawory. Dotyk ekranu (CO, #101) zmienia wyłącznie nastawę, tak samo jak HA i tą samą ścieżką w szkicu; nie włącza pompy wprost. Po zimnym starcie pompy są wyłączone, a zawory zamknięte. Wyjątek: basen po resecie awaryjnym (WDT, PANIC, BROWNOUT, restart programowy np. po OTA) przywraca ostatni stan pomp z pamięci RTC, z ochroną przed pętlą restartów.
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
awarii (`driver_siec.cpp`: zablokowane wysyłanie, wspólny dla wszystkich; `driver_<sterownik>.cpp`: utrata brokera i Wi-Fi, reset awaryjny, błędne polecenia). Czas w szkicach trzymamy w `uint32_t`:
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
