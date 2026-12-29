#!/bin/sh
# Testy ControllerCore na komputerze (bez ESP32). Wymaga g++ i python3.
set -e
cd "$(dirname "$0")"
SRC="../../src/*.cpp"
FLAGS="-std=c++17 -Wall -Wextra -DCC_HOST_TEST -Istubs -I../../src -include vector -include string ${EXTRA_FLAGS:-}"
echo "== test_core (watchdog, RTC, self-diag, Wi-Fi, OTA, diagnostyka) =="
g++ $FLAGS test_core.cpp stubs/stubs.cpp $SRC -o /tmp/cc_test_core
/tmp/cc_test_core
echo "== test_mqtt (sesja MQTT, kolejka, discovery, encje) =="
g++ $FLAGS test_mqtt.cpp stubs/stubs.cpp $SRC -o /tmp/cc_test_mqtt
/tmp/cc_test_mqtt
echo "== test_v12 (nowosci 1.2.0: polecenia liczbowe, number, NVS, flagi, DS18B20) =="
g++ $FLAGS test_v12.cpp stubs/stubs.cpp $SRC -o /tmp/cc_test_v12
/tmp/cc_test_v12
echo "== test_v13 (nowosci 1.3.0: tematy zewnetrzne, CcRemoteValue) =="
g++ $FLAGS test_v13.cpp stubs/stubs.cpp $SRC -o /tmp/cc_test_v13
/tmp/cc_test_v13
echo "== test_v14 (nowosci 1.4.0: backoff polaczenia, WEAK_WIFI, domyslne progi) =="
g++ $FLAGS test_v14.cpp stubs/stubs.cpp $SRC -o /tmp/cc_test_v14
/tmp/cc_test_v14
echo "== test_v15 (nowosci 1.5.0: encje select, Problem sterownika przed online) =="
g++ $FLAGS test_v15.cpp stubs/stubs.cpp $SRC -o /tmp/cc_test_v15
/tmp/cc_test_v15
echo "== test_v16 (nowosci 1.6.0: wspolny schemat, helpery publikacji, konsola, CcApp) =="
g++ $FLAGS test_v16.cpp stubs/stubs.cpp $SRC -o /tmp/cc_test_v16
/tmp/cc_test_v16
echo "== test_v17 (nowosci 1.7.0: zerowanie licznika startow z konsoli, uplyw czasu w CcSettings/CcCounter/CcRemoteValue) =="
g++ $FLAGS test_v17.cpp stubs/stubs.cpp $SRC -o /tmp/cc_test_v17
/tmp/cc_test_v17
echo "== test_v18 (nowosci 1.8.0: limit wysylania, start sesji w osobnym obiegu, osobne gasniecie flag) =="
g++ $FLAGS test_v18.cpp stubs/stubs.cpp $SRC -o /tmp/cc_test_v18
/tmp/cc_test_v18
echo "== test_golden (regresja: slad sesji i self-diag kontra golden_trace.txt) =="
g++ $FLAGS test_golden.cpp stubs/stubs.cpp $SRC -o /tmp/cc_test_golden
/tmp/cc_test_golden > /tmp/cc_golden_now.txt
if [ -n "$UPDATE_GOLDEN" ]; then cp /tmp/cc_golden_now.txt golden_trace.txt; echo "wzorzec zaktualizowany"; fi
if diff -u golden_trace.txt /tmp/cc_golden_now.txt; then echo "golden OK"; else echo "FAIL: slad rozni sie od wzorca"; exit 1; fi
python3 - <<'PY'
import json
for line in open('/tmp/cc_ha12.jsonl', encoding='utf-8'):
    topic, payload = line.rstrip('\n').split('\t', 1)
    d = json.loads(payload)   # poprawny JSON
    if '/number/' in topic:
        assert d['min'] == 20 and d['max'] == 40 and d['step'] == 0.1 and d['mode'] == 'box'
    if '/switch/' in topic:
        assert d['state_on'] == 'ON' and 'optimistic' not in d
print("JSON discovery 1.2.0 OK")
PY
python3 - <<'PY'
import json
rows = [l.rstrip('\n').split('\t', 1) for l in open('/tmp/cc_ha15.jsonl', encoding='utf-8')]
d = json.loads(rows[0][1])
assert d['options'] == ['auto', 'reczne ON', 'reczne OFF'] and d['command_topic'] == 'kolektor/cmd/tryb'
assert 'options' not in json.loads(rows[1][1])
print("JSON discovery select 1.5.0 OK")
PY
python3 - <<'PY'
import json
rows = dict(l.rstrip('\n').split('\t', 1) for l in open('/tmp/cc_ha16.jsonl', encoding='utf-8'))
s = json.loads(rows['homeassistant/switch/basen/pompa_piaskowa/config'])
assert s['unique_id'] == 'esp32_basen_pompa_piaskowa' and s['state_topic'] == 'basen/pompa_piaskowa'
assert s['command_topic'] == 'basen/pompa_piaskowa/set' and s['availability_topic'] == 'basen/status'
assert s['device']['identifiers'] == ['esp32_basen'] and s['device']['name'] == 'Sterownik basenu'
m = json.loads(rows['homeassistant/sensor/basen/cisnienie/config'])
assert m['name'] == 'Ciśnienie atmosferyczne' and m['state_class'] == 'measurement'
print("JSON discovery schemat 1.6.0 OK")
PY
python3 - <<'PY'
import json
# discovery diagnostyki (test_core)
n = 0
for line in open('/tmp/cc_discovery.jsonl', encoding='utf-8'):
    topic, payload = line.rstrip('\n').split('\t', 1)
    d = json.loads(payload)
    assert d['unique_id'].startswith('esp32_kolektor_'), d
    assert d['device']['identifiers'] == ['esp32_kolektor_controller']
    n += 1
print("JSON discovery diagnostyki OK:", n, "payloadow")
# builder discovery (test_mqtt): poprawny JSON, prawdziwe wartosci logiczne
m = {}
for line in open('/tmp/cc_ha.jsonl', encoding='utf-8'):
    topic, payload = line.rstrip('\n').split('\t', 1)
    m[topic] = json.loads(payload)
assert m['homeassistant/switch/kolektor/pompa_piaskowa/config']['optimistic'] is False
v = m['homeassistant/valve/irrigation_controller_v2_valve_01/config']
assert v['reports_position'] is False and v['optimistic'] is False and v['device_class'] == 'water'
assert v['device']['identifiers'] == ['esp32_kolektor_01']
assert m['homeassistant/sensor/kolektor/temp_przed/config']['unit_of_measurement'] == '°C'
assert m['homeassistant/sensor/q/config']['name'] == 'Nazwa "w cudzyslowie" i \\ ukosnik'
print("JSON builder discovery OK:", len(m), "payloadow")
PY
