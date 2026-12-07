# esp32-sterowniki

Sterowniki ESP32 (Wi-Fi, MQTT, Home Assistant) i wspólna biblioteka **ControllerCore**.

| Folder | Zawartość | Wersja |
|---|---|---|
| `libraries/ControllerCore/` | wspólna biblioteka (watchdog, Wi-Fi, OTA, sesja MQTT, discovery HA, diagnostyka, DS18B20, ustawienia NVS, odczyty z innych sterowników, fasada CcApp, konsola poleceń, wspólny schemat tematów) | 1.6.0 |
| `firmware/esp32_co_controller/` | sterownik pompy obiegowej CO (ESP32-C6, ekran, dioda RGB) | 1.4R |
| `firmware/esp32_pool_controller/` | sterownik basenu i kolektora | 5.6R |
| `firmware/esp32_irrigation_controller/` | sterownik nawadniania (10 zaworów) | 3.6R |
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
g++ -std=c++17 -I firmware/esp32_szambo_controller tests/szambo_level/test_SzamboLevel.cpp -o /tmp/t && /tmp/t
bash tests/sketch_host/run.sh
```
