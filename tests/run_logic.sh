#!/bin/sh
# Testy czystej logiki sterowania na komputerze (CO, basen, szambo). Jedna lista testow dla README i CI.
# EXTRA_FLAGS: dodatkowe flagi kompilatora (np. sanitizery w CI), OUT: katalog na pliki wykonywalne.
set -e
cd "$(dirname "$0")/.."
OUT=${OUT:-/tmp/logic_tests}
mkdir -p "$OUT"
run() {  # run <katalog szkicu> <plik testu>
  name=$(basename "$2" .cpp)
  echo "== $name"
  g++ -std=c++17 -Wall -Wextra -I "firmware/$1" "$2" ${EXTRA_FLAGS:-} -o "$OUT/$name"
  "$OUT/$name"
}
run esp32_co_controller tests/co_pump_logic/test_CoPumpLogic.cpp
run esp32_co_controller tests/co_pump_logic/test_CoTrend.cpp
run esp32_co_controller tests/co_pump_logic/test_CoPresence.cpp
run esp32_co_controller tests/co_pump_logic/test_CoSetpointEdit.cpp
run esp32_pool_controller tests/pool_solar_logic/test_PoolSolarLogic.cpp
run esp32_szambo_controller tests/szambo_level/test_SzamboLevel.cpp
echo "Testy logiki: OK"
