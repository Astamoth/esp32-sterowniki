#!/usr/bin/env python3
"""Sprawdza dziennik MQTT z przebiegu szkicu (driver.cpp) wzgledem wspolnego schematu (#63).
Uzycie: check.py <dziennik> <prefiks> [plik_podsumowania]"""
import json, sys

log_path, prefix = sys.argv[1], sys.argv[2]
summary_path = sys.argv[3] if len(sys.argv) > 3 else None
rows = [l.rstrip('\n').split('\t') for l in open(log_path, encoding='utf-8')]
errors = []

pubs = [(r[1], r[2], r[3]) for r in rows if r[0] == 'PUB' and len(r) >= 4]
for topic, payload, retain in pubs:
    if not (topic.startswith(prefix + '/') or topic.startswith('homeassistant/')):
        errors.append('temat spoza schematu: ' + topic)
    for old in ('kolektor', 'esp32_irrigation', 'irrigation_controller'):
        if old in topic:
            errors.append('stary temat: ' + topic)

entities = {}
for topic, payload, retain in pubs:
    if not topic.startswith('homeassistant/') or not payload:
        continue
    parts = topic.split('/')
    if len(parts) != 5 or parts[2] != prefix or parts[4] != 'config':
        errors.append('discovery poza schematem: ' + topic)
        continue
    comp, key = parts[1], parts[3]
    d = json.loads(payload)
    uid = 'esp32_%s_%s' % (prefix, key)
    if d.get('unique_id') != uid:
        errors.append('%s: unique_id %s, oczekiwano %s' % (topic, d.get('unique_id'), uid))
    if d.get('availability_topic') != prefix + '/status':
        errors.append(topic + ': availability_topic')
    if d['device']['identifiers'] != ['esp32_' + prefix]:
        errors.append(topic + ': identyfikator urzadzenia')
    st = d.get('state_topic', '')
    diag_entity = d.get('entity_category') == 'diagnostic' or st.startswith(prefix + '/diagnostics/')
    expected_st = '%s/diagnostics/%s' % (prefix, key) if st.startswith(prefix + '/diagnostics/') else '%s/%s' % (prefix, key)
    if st != expected_st:
        errors.append('%s: state_topic %s' % (topic, st))
    if 'command_topic' in d and d['command_topic'] != '%s/%s/set' % (prefix, key):
        errors.append('%s: command_topic %s' % (topic, d['command_topic']))
    if 'default_entity_id' in d:
        errors.append(topic + ': default_entity_id (nie ustawiamy)')
    entities[(comp, key)] = d

# stan kazdej encji opublikowany (retained)
last = {}
for topic, payload, retain in pubs:
    if not topic.startswith('homeassistant/'):
        last[topic] = (payload, retain)
for (comp, key), d in entities.items():
    st = d['state_topic']
    if st not in last:
        errors.append('brak stanu: %s (%s %s)' % (st, comp, key))
    elif last[st][1] != '1':
        errors.append('stan bez retained: ' + st)

# polecenia: po kazdym MARK stan odpowiedniej encji opublikowany ponownie
marks = [i for i, r in enumerate(rows) if r[0] == 'MARK']
for n, i in enumerate(marks):
    r = rows[i]
    if r[1] == 'konsola':
        replies = [x for x in rows[i:] if x[0] == 'PUB' and x[1] == prefix + '/konsola/odp']
        if not replies or not replies[0][2].startswith('encje: '):
            errors.append('konsola: brak odpowiedzi na "encje"')
        else:
            total = int(replies[0][2].split()[1])
            if len(replies) != total + 1:
                errors.append('konsola: %d linii, oczekiwano %d' % (len(replies), total + 1))
            if any(x[3] != '0' for x in replies):
                errors.append('konsola: odpowiedz z retained')
        continue
    st = r[1][:-len('/set')]
    end = marks[n + 1] if n + 1 < len(marks) else len(rows)
    if not any(x[0] == 'PUB' and x[1] == st for x in rows[i:end]):
        errors.append('polecenie %s=%s bez publikacji stanu %s' % (r[1], r[2], st))

if summary_path:
    with open(summary_path, 'w', encoding='utf-8') as f:
        f.write('| Typ | Klucz | Nazwa | Temat stanu | Polecenie | Ostatni stan |\n|---|---|---|---|---|---|\n')
        for (comp, key), d in sorted(entities.items(), key=lambda x: (x[1].get('entity_category') == 'diagnostic' or '/diagnostics/' in x[1]['state_topic'], x[0][1])):
            f.write('| %s | %s | %s | %s | %s | %s |\n' % (comp, key, d['name'], d['state_topic'], d.get('command_topic', ''),
                                                          last.get(d['state_topic'], ('-',))[0]))

if errors:
    print('FAIL (%s):' % prefix)
    for e in errors:
        print('  ' + e)
    sys.exit(1)
print('schemat %s OK: %d encji, %d publikacji' % (prefix, len(entities), len(pubs)))
