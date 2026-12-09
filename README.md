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
| **Poziom szamba** | pomiar poziomu | filtrowanie odczytów i alarm awarii pomiaru; w testach na gałęzi `wydanie/szambo-1.0` |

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
| `libraries/ControllerCore/` | wspólna biblioteka (watchdog, Wi-Fi, OTA, sesja MQTT, discovery HA, diagnostyka, DS18B20, ustawienia NVS, odczyty z innych sterowników, fasada CcApp, konsola poleceń, wspólny schemat tematów) | 1.6.0 |
| `firmware/esp32_co_controller/` | sterownik pompy obiegowej CO (ESP32-C6, ekran, dioda RGB) | 1.4R |
| `firmware/esp32_pool_controller/` | sterownik basenu i kolektora | 5.6R |
| `firmware/esp32_irrigation_controller/` | sterownik nawadniania (10 zaworów) | 3.6R |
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

- `main` = wersja sprawdzona na sprzęcie. Zmiany robimy na gałęziach (`co-ekran`, `basen-progi`, …) i zgłaszamy jako pull request.
- Zmiany robione w Arduino IDE zapisuj commitem (GitHub Desktop albo VS Code) i wypychaj na gałąź, zanim poprosisz o dalszą pracę nad tym samym plikiem.
- Przed pracą nad plikiem pobierz najnowszą wersję (`git pull`).
- Każdy pull request uruchamia testy biblioteki i logiki pompy (GitHub Actions, `.github/workflows/tests.yml`).
- **Backlog to GitHub Issues.** Każda zmiana w firmware lub w bibliotece ControllerCore ma swój ticket. Ustalenia (zakres, decyzje, kryterium zamknięcia) zapisujemy w tickecie **przed** rozpoczęciem kodowania.
- **Przepływ zmiany (przy naszej skali bez gałęzi na ticket):** ticket z ustaleniami → commity bezpośrednio na **gałęzi wydania** (`wydanie/co-1.3`, `wydanie/core-1.5`, …), każdy z numerem ticketu w opisie (np. `CO 1.3R: trend zasilania (#52)`) → test na sprzęcie → jeden PR gałęzi wydania do `main` z `Closes #…` dla wszystkich ticketów paczki.
- **Gałąź wydania** to paczka do testów: powstaje z `main`, ma podniesiony numer wersji (`FW_VERSION` / `CC_VERSION`) i zbiera zmiany z kamienia milowego o tej nazwie. Wgrywasz ją na sprzęt, przełączając gałąź w GitHub Desktop. `main` zostaje wersją sprawdzoną na sprzęcie. Testy CI uruchamiają się przy każdym pushu na `wydanie/*`.
- Scalenie gałęzi wydania do `main` zamyka tickety, a tag powstaje automatycznie z wersji w kodzie (`.github/workflows/tagi.yml`).
- Zmiany samej dokumentacji (README, indeks backlogu) nie wymagają ticketu ani gałęzi wydania.

## Testy

```
bash libraries/ControllerCore/extras/host_test/run.sh
g++ -std=c++17 -I firmware/esp32_co_controller tests/co_pump_logic/test_CoPumpLogic.cpp -o /tmp/t && /tmp/t
g++ -std=c++17 -I firmware/esp32_pool_controller tests/pool_solar_logic/test_PoolSolarLogic.cpp -o /tmp/t && /tmp/t
```
