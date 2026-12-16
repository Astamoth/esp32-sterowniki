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

Szczegółowe zasady pracy, przeglądu zmian i testów: [`docs/ZASADY_PRACY.md`](docs/ZASADY_PRACY.md).

---

# Dokumentacja techniczna

## Struktura repozytorium

| Folder | Zawartość | Wersja |
|---|---|---|
| `libraries/ControllerCore/` | wspólna biblioteka (watchdog, Wi-Fi, OTA, sesja MQTT, discovery HA, diagnostyka, DS18B20, ustawienia NVS, odczyty z innych sterowników, fasada CcApp, konsola poleceń, wspólny schemat tematów) | 1.7.0 |
| `firmware/esp32_co_controller/` | sterownik pompy obiegowej CO (ESP32-C6, ekran dotykowy, dioda RGB) | 1.6R |
| `firmware/esp32_co_touch_calibration/` | jednorazowa kalibracja dotyku ekranu CO (wynik wklejany do szkicu CO) | – |
| `firmware/esp32_pool_controller/` | sterownik basenu i kolektora | 5.8R |
| `firmware/esp32_irrigation_controller/` | sterownik nawadniania (10 zaworów) | 3.7R |
| `firmware/esp32_szambo_controller/` | pomiar poziomu szamba (ESP-WROOM-32, czujnik ultradźwiękowy RCWL-1655) | 1.0R |
| `templates/CcSecrets/` | **szablon** pliku z hasłami (puste pola) | 1.0.0 |
| `tests/`, `tests_hw/` | testy logiki na komputerze i szkice testowe na sprzęt | |
| `docs/` | zasady pracy, przeglądu i testów (`ZASADY_PRACY.md`), BACKLOG, specyfikacja CO, montaż szamba, schematy, automatyzacja HA, migracja na schemat Core 1.6 | |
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

## Testy

```
bash libraries/ControllerCore/extras/host_test/run.sh
bash tests/run_logic.sh
bash tests/sketch_host/run.sh
```

Pełne zasady testów (sanitizery, tryby czasu atrapy, scenariusze awarii) i przeglądu zmian są w
[`docs/ZASADY_PRACY.md`](docs/ZASADY_PRACY.md).
