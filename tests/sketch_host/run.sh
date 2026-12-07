#!/bin/sh
# Przebieg szkicow na komputerze z atrapami (bez ESP32): kompilacja, sesja MQTT, encje i tematy wg schematu #63.
# Nie zastepuje kompilacji w Arduino IDE ani testu na sprzecie. Wymaga g++ i python3.
set -e
cd "$(dirname "$0")"
ROOT=../..
LIB=$ROOT/libraries/ControllerCore
STUBS=$LIB/extras/host_test/stubs
OUT=${OUT:-/tmp/sketch_host}
mkdir -p "$OUT"
FLAGS="-std=c++17 -Wall -Wextra -Wno-unused-parameter -DCC_HOST_TEST -Istubs -I$STUBS -I$LIB/src -include vector -include string"
LIBSRC="$LIB/src/*.cpp $STUBS/stubs.cpp stubs/sketch_extra.cpp"

build() {   # nazwa katalog_szkicu plik_ino prefiks [atrapa_sprzetu.h]
  name=$1; dir=$ROOT/firmware/$2; ino=$3; prefix=$4
  hw=""; [ -n "$5" ] && hw="-include stubs/$5"
  work="$OUT/$name"
  rm -rf "$work"; mkdir -p "$work"
  cp "$dir"/*.h "$dir/$ino" "$work"/ 2>/dev/null || cp "$dir/$ino" "$work"/
  if [ -f "$work/CoDisplay.h" ]; then
    # Ekran (LovyanGFX) zastapiony atrapa; struktura CoScreen kopiowana z oryginalu.
    { echo '#pragma once'; echo '#include <stdint.h>'; echo '#include "CoTrend.h"'
      sed -n '/^struct CoScreen {/,/^};/p' "$dir/CoDisplay.h"
      echo 'class CoDisplay { public: CoDisplay(int, int, int, int, int) {} void begin() {} void update(uint32_t, const CoScreen&) {} };'
    } > "$work/CoDisplay.h"
  fi
  echo "== $name: kompilacja =="
  g++ $FLAGS $hw -x c++ "$work/$ino" -x none driver.cpp $LIBSRC -o "$work/run"
  echo "== $name: przebieg =="
  "$work/run" "$work/mqtt.log" > "$work/serial.log" || { tail -20 "$work/serial.log"; exit 1; }
  tail -1 "$work/serial.log"
  python3 check.py "$work/mqtt.log" "$prefix" "$work/encje.md"
}

build basen esp32_pool_controller esp32_pool_controller.ino basen
build co esp32_co_controller esp32_co_controller.ino co
build nawadnianie esp32_irrigation_controller esp32_irrigation_controller.ino nawadnianie
build szambo esp32_szambo_controller esp32_szambo_controller.ino szambo szambo_hw.h
# Szambo: pierwszy blok zaraz po starcie, wynik ok. 85 cm mimo brakow echa i odbic (filtr), stany pomiarow opublikowane.
grep -q "\[POMIAR\] #1 OK: 8[45]\." "$OUT/szambo/serial.log" || { echo "FAIL: szambo - brak dobrego pierwszego pomiaru ok. 85 cm"; grep POMIAR "$OUT/szambo/serial.log"; exit 1; }
grep -q "^PUB	szambo/napelnienie	5" "$OUT/szambo/mqtt.log" || { echo "FAIL: szambo - brak publikacji napelnienia ok. 50 %"; exit 1; }
# Szambo: awaria czujnika (brak echa) -> LEVEL_FAIL i puste stany po 6 blokach, powrot po "zmierz".
g++ $FLAGS -include stubs/szambo_hw.h -x c++ "$OUT/szambo/esp32_szambo_controller.ino" -x none driver_szambo.cpp $LIBSRC -o "$OUT/szambo/awaria"
"$OUT/szambo/awaria" > "$OUT/szambo/awaria.log" || { grep -E "FAIL|POMIAR" "$OUT/szambo/awaria.log" | tail -20; exit 1; }
tail -1 "$OUT/szambo/awaria.log"
# Zawor otwarty poleceniem nie moze byc od razu zamkniety przez limit 30 min (blad czasu z poczatku obiegu).
if grep -q "przekroczyl 30 minut" "$OUT/nawadnianie/serial.log"; then echo "FAIL: zawor zamkniety przez limit czasu zaraz po otwarciu"; exit 1; fi
echo "szkice na komputerze OK"
