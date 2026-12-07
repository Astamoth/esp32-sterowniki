# Migracja na wspólny schemat tematów (ControllerCore 1.6.0)

Dotyczy wydania `wydanie/core-1.6`: ControllerCore 1.6.0, basen 5.6R, CO 1.4R, nawadnianie 3.6R (tickety #63, #27).

## Schemat

| Co | Temat / identyfikator |
|---|---|
| stan | `<prefiks>/<klucz>` |
| polecenie | `<prefiks>/<klucz>/set` |
| diagnostyka | `<prefiks>/diagnostics/<klucz>` |
| dostępność | `<prefiks>/status` |
| konsola | `<prefiks>/konsola` (odpowiedź `<prefiks>/konsola/odp`) |
| unique_id | `esp32_<prefiks>_<klucz>` |
| discovery | `homeassistant/<typ>/<prefiks>/<klucz>/config` |
| urządzenie w HA | `esp32_<prefiks>` |

Prefiksy: `basen`, `co`, `nawadnianie`. Brak wartości = `None`.

## Kolejność wgrywania

1. Biblioteka: usuń stary folder `Dokumenty/Arduino/libraries/ControllerCore`, zainstaluj ZIP 1.6.0 (instalacja ZIP nie nadpisuje starej wersji). Po instalacji zmień coś w `.ino` (np. spację), żeby IDE przebudowało szkic.
2. **Basen i CO razem:** ekran CO czyta od 1.4R tematy `basen/...`. Do czasu wgrania obu ekran pokazuje „--” w wierszach basenu (sterowanie pompą CO bez zmian).
3. Nawadnianie w dowolnym momencie.

## Po wgraniu każdego sterownika (HA)

1. Ustawienia → Urządzenia i usługi → MQTT → urządzenia: pojawi się nowe urządzenie („Sterownik basenu”, „Sterownik nawadniania”, „Sterownik pompy CO”).
2. Usuń **stare** urządzenie (z poprzednią wersją oprogramowania: 5.5R, 3.5R, 1.3R). HA przy usuwaniu urządzenia MQTT czyści jego retained discovery.
3. **Tylko CO:** encje diagnostyczne mają te same `unique_id` co wcześniej, więc HA odrzuci nowe konfiguracje, dopóki stare istnieją. Po usunięciu starego urządzenia wyślij w konsoli `discovery` (albo zrestartuj sterownik).
4. W konsoli wyślij `encje` i porównaj listę z HA.
5. Opcjonalnie w MQTT Explorer usuń stare retained stany: `kolektor/#`, `esp32_irrigation_controller_v2/#`, `co/state/#`, `co/cmd/#`, `co/pompa/#`.
6. Automatyzacja push (`docs/ha_automatyzacja_push_sterowniki.yaml`): sprawdź identyfikatory encji „Problem sterownika” (jeśli HA dodał `_2`, stare urządzenie nie zostało usunięte przed wgraniem; zmień ID encji w HA albo w automatyzacji).

Historia w HA: encje basenu i nawadniania są nowe (historia od zera; stara zostaje w bazie pod starymi ID do czasu czyszczenia). Główne encje CO zachowują `unique_id` i historię.

## Konsola

- Arduino IDE → Serial Monitor (koniec linii „Nowa linia”), albo
- MQTT: HA → Ustawienia → Urządzenia i usługi → MQTT → Konfiguruj → „Opublikuj pakiet”: temat `basen/konsola`, treść `encje`; odpowiedź na `basen/konsola/odp` (np. „Nasłuchuj tematu” na tej samej stronie albo MQTT Explorer).

Polecenia: `encje`, `usun <typ> <klucz>` (np. `usun sensor stary_czujnik`), `discovery`, `pomoc`.

## Mapowanie: basen 5.5R → 5.6R

| Encja | Było (stan / polecenie) | Jest | Typ |
|---|---|---|---|
| Temperatura przed kolektorem | `kolektor/temp_przed` | `basen/temp_przed` | sensor |
| Temperatura za kolektorem | `kolektor/temp_za` | `basen/temp_za` | sensor |
| Pompa piaskowa | `kolektor/state/piaskowa`, `kolektor/cmd/piaskowa` | `basen/pompa_piaskowa` (+ `/set`) | switch |
| Pompa obiegowa (pracuje) | `kolektor/state/obiegowa` (bez encji) | `basen/pompa_obiegowa` | binary_sensor (nowa encja) |
| Wykrywanie deszczu | `kolektor/deszcz/stan` | `basen/deszcz` | binary_sensor |
| Intensywność deszczu | `kolektor/deszcz/analog` | `basen/deszcz_procent` | sensor |
| Temperatura powietrza | `kolektor/aht/temp` | `basen/temp_powietrza` | sensor |
| Wilgotność powietrza | `kolektor/aht/humidity` | `basen/wilgotnosc` | sensor |
| Ciśnienie atmosferyczne | `kolektor/bmp/pressure` | `basen/cisnienie` | sensor |
| Nasłonecznienie | `kolektor/pv/naslonecznienie` | `basen/naslonecznienie` | sensor |
| Prąd panelu PV | `kolektor/pv/prad` | `basen/pv_prad` | sensor |
| Zysk kolektora dT | `kolektor/dt` | `basen/zysk_dt` | sensor |
| Stan automatyki pompy obiegowej | `kolektor/automatyka/stan` | `basen/automatyka_stan` | sensor |
| Blokada startu pompy obiegowej | `kolektor/automatyka/blokada` | `basen/automatyka_blokada` | sensor |
| Tryb pompy obiegowej | `kolektor/automatyka/tryb`, `kolektor/cmd/tryb` | `basen/tryb_obiegowej` (+ `/set`) | select |
| Pompy po ostatnim resecie | `kolektor/diagnostics/pump_restore` | `basen/diagnostics/pompy_po_resecie` | sensor |
| Diagnostyka biblioteki | `kolektor/diagnostics/<klucz>` | `basen/diagnostics/<klucz>` | sensor / binary_sensor |
| Dostępność | `kolektor/status` | `basen/status` | |

Precyzja: temperatury 2 miejsca (jak dotąd), wilgotność i ciśnienie 1 miejsce, nasłonecznienie liczba całkowita.

## Mapowanie: CO 1.3R → 1.4R

| Encja | Było | Jest | Typ |
|---|---|---|---|
| Pompa CO ręczne włączenie | `co/state/reczne`, `co/cmd/reczne` | `co/pompa_reczne` (+ `/set`) | switch |
| Temperatura załączania pompy CO | `co/state/nastawa`, `co/cmd/nastawa` | `co/nastawa` (+ `/set`) | number |
| Temperatura zasilania / powrotu, DeltaT, trend | `co/temp_zasilanie`, `co/temp_powrot`, `co/delta_t`, `co/trend_zasilania` | bez zmian | sensor |
| Stan i powód pracy pompy CO | `co/pompa/powod` | `co/pompa_powod` | sensor |
| Czujnik zasilania / powrotu CO | `co/diagnostics/supply_sensor`, `return_sensor` | `co/diagnostics/czujnik_zasilania`, `czujnik_powrotu` | sensor |
| Adres czujnika zasilania | `co/diagnostics/supply_rom` | `co/diagnostics/adres_czujnika_zasilania` | sensor |
| Postój pompy CO | `co/diagnostics/idle_hours` | `co/diagnostics/postoj_pompy` | sensor |
| Odczyty basenu na ekranie | `kolektor/aht/temp`, `aht/humidity`, `bmp/pressure`, `status` | `basen/temp_powietrza`, `wilgotnosc`, `cisnienie`, `status` | (subskrypcja) |

## Mapowanie: nawadnianie 3.5R → 3.6R

| Encja | Było | Jest | Typ |
|---|---|---|---|
| Zawór N | `esp32_irrigation_controller_v2/valve/NN/state`, `.../NN/set` | `nawadnianie/zawor_NN` (+ `/set`) | valve |
| Diagnostyka biblioteki | `esp32_irrigation_controller_v2/diagnostics/<klucz>` | `nawadnianie/diagnostics/<klucz>` | sensor / binary_sensor |
| Dostępność | `esp32_irrigation_controller_v2/status` | `nawadnianie/status` | |

`unique_id` zaworów: `esp32_nawadnianie_zawor_NN` (było `esp32_irrigation_v2_valve_NN`); `default_entity_id` nie jest już ustawiane.
