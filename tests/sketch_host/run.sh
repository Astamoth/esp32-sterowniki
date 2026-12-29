#!/bin/sh
# Przebieg szkicow na komputerze z atrapami (bez ESP32): kompilacja, sesja MQTT, encje i tematy wg schematu #63,
# scenariusze awarii (#72). Nie zastepuje kompilacji w Arduino IDE ani testu na sprzecie. Wymaga g++ i python3.
# Kazdy przebieg idzie w trzech trybach czasu atrapy (#72):
#   staly    - czas stoi w obrebie obiegu (zmienia go tylko delay()),
#   plynacy  - kazde millis() przesuwa czas o 1 ms (wykrywa bledy "now z poczatku obiegu kontra millis()"),
#   przelom  - plynacy, start 40 s przed przepelnieniem millis() (2^32 ms).
# EXTRA_FLAGS: dodatkowe flagi kompilatora (np. -fsanitize=address,undefined w CI).
set -e
cd "$(dirname "$0")"
ROOT=../..
LIB=$ROOT/libraries/ControllerCore
STUBS=$LIB/extras/host_test/stubs
OUT=${OUT:-/tmp/sketch_host}
mkdir -p "$OUT"
FLAGS="-std=c++17 -Wall -Wextra -Wno-unused-parameter -DCC_HOST_TEST -Istubs -I$STUBS -I$LIB/src -include vector -include string ${EXTRA_FLAGS:-}"
LIBSRC="$LIB/src/*.cpp $STUBS/stubs.cpp stubs/sketch_extra.cpp"
MODES="staly:0:0 plynacy:1:0 przelom:1:4294927295"

# nazwa katalog_szkicu plik_ino prefiks driver_scenariuszy [atrapa_sprzetu.h]
build() {
  name=$1; dir=$ROOT/firmware/$2; ino=$3; prefix=$4; scen=$5
  hw=""; [ -n "$6" ] && hw="-include stubs/$6"
  work="$OUT/$name"
  rm -rf "$work"; mkdir -p "$work"
  cp "$dir"/*.h "$dir/$ino" "$work"/ 2>/dev/null || cp "$dir/$ino" "$work"/
  if [ -f "$work/CoDisplay.h" ]; then
    # Ekran (LovyanGFX) zastapiony atrapa; struktura CoScreen kopiowana z oryginalu. Dotyk i stan ekranu nastawy przez
    # zmienne atrapy (stubs/sketch_extra.cpp), ustawiane i sprawdzane w driver_co.cpp (#101).
    { echo '#pragma once'; echo '#include <stdint.h>'; echo '#include "CoTrend.h"'
      echo 'extern bool shScreenEditing; extern int32_t shScreenEditTenths;'
      sed -n '/^struct CoScreen {/,/^};/p' "$dir/CoDisplay.h"
      echo 'bool shTouch(int16_t& x, int16_t& y);   // atrapa dotyku (stubs/sketch_extra.cpp, #101)'
      echo 'class CoDisplay { public: CoDisplay(int, int, int, int, int, int, int, int) {} void begin(const uint16_t* = nullptr) {}'
      echo '  bool touchEnabled() const { return true; } bool touch(int16_t& x, int16_t& y) { return shTouch(x, y); }'
      echo '  void update(uint32_t, const CoScreen& s) { shScreenEditing = s.editing; shScreenEditTenths = s.editTenths; } };'
    } > "$work/CoDisplay.h"
  fi
  echo "== $name: kompilacja =="
  g++ $FLAGS $hw -x c++ "$work/$ino" -x none driver.cpp $LIBSRC -o "$work/run"
  g++ $FLAGS $hw -x c++ "$work/$ino" -x none "$scen" $LIBSRC -o "$work/scen"
  g++ $FLAGS $hw -x c++ "$work/$ino" -x none driver_siec.cpp $LIBSRC -o "$work/siec"
  for m in $MODES; do
    mode=${m%%:*}; rest=${m#*:}; tick=${rest%%:*}; start=${rest#*:}
    echo "== $name: przebieg ($mode) =="
    SH_TICK=$tick SH_START=$start "$work/run" "$work/mqtt_$mode.log" > "$work/serial_$mode.log" || { tail -20 "$work/serial_$mode.log"; exit 1; }
    tail -1 "$work/serial_$mode.log"
    python3 check.py "$work/mqtt_$mode.log" "$prefix" "$work/encje.md"
    SH_TICK=$tick SH_START=$start "$work/scen" > "$work/scen_$mode.log" || { grep -E "^FAIL" "$work/scen_$mode.log" | head -20; echo "FAIL: $name - scenariusze ($mode)"; exit 1; }
    tail -1 "$work/scen_$mode.log"
    # Zablokowane wysylanie przy "dzialajacym" polaczeniu (#105): wspolny scenariusz dla kazdego szkicu.
    SH_TICK=$tick SH_START=$start "$work/siec" "$prefix" > "$work/siec_$mode.log" || { grep -E "^FAIL" "$work/siec_$mode.log" | head -20; echo "FAIL: $name - siec ($mode)"; exit 1; }
    tail -1 "$work/siec_$mode.log"
  done
}

build basen esp32_pool_controller esp32_pool_controller.ino basen driver_basen.cpp
build co esp32_co_controller esp32_co_controller.ino co driver_co.cpp
build nawadnianie esp32_irrigation_controller esp32_irrigation_controller.ino nawadnianie driver_nawadnianie.cpp
build szambo esp32_szambo_controller esp32_szambo_controller.ino szambo driver_szambo.cpp szambo_hw.h
for mode in staly plynacy przelom; do
  # Szambo: pierwszy blok zaraz po starcie, wynik ok. 85 cm mimo brakow echa i odbic (filtr), stany pomiarow opublikowane.
  grep -q "\[POMIAR\] #1 OK: 8[45]\." "$OUT/szambo/serial_$mode.log" || { echo "FAIL: szambo ($mode) - brak dobrego pierwszego pomiaru ok. 85 cm"; grep POMIAR "$OUT/szambo/serial_$mode.log"; exit 1; }
  grep -q "^PUB	szambo/napelnienie	5" "$OUT/szambo/mqtt_$mode.log" || { echo "FAIL: szambo ($mode) - brak publikacji napelnienia ok. 50 %"; exit 1; }
  # Zawor otwarty poleceniem nie moze byc od razu zamkniety przez limit 30 min (blad czasu z poczatku obiegu).
  if grep -q "przekroczyl 30 minut" "$OUT/nawadnianie/serial_$mode.log"; then echo "FAIL: nawadnianie ($mode) - zawor zamkniety przez limit czasu zaraz po otwarciu"; exit 1; fi
done
echo "szkice na komputerze OK"
