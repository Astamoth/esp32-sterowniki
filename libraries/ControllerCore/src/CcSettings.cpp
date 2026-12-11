#include "CcSettings.h"
#include <Preferences.h>

static void copyName(char* dst, size_t size, const char* src) {
  size_t n = src ? strlen(src) : 0;
  if (n >= size) n = size - 1;   // klucze NVS maja maks. 15 znakow
  memcpy(dst, src ? src : "", n);
  dst[n] = 0;
}

// ---------------- CcSettings ----------------
void CcSettings::begin(const char* nvsNamespace, uint32_t commitDelayMs) {
  copyName(_ns, sizeof(_ns), nvsNamespace);
  _delay = commitDelayMs;
  _count = 0;
  _writes = _rejected = _errors = 0;
  _failed = false;
}

int CcSettings::add(const char* key, int32_t defaultValue, int32_t minValue, int32_t maxValue) {
  if (!key || _count >= MaxItems || minValue > maxValue || defaultValue < minValue || defaultValue > maxValue) return -1;
  Item& it = _items[_count];
  copyName(it.key, sizeof(it.key), key);
  it.value = it.stored = it.defaultV = defaultValue;
  it.minV = minValue;
  it.maxV = maxValue;
  it.dirty = false;
  it.changedAt = 0;
  return _count++;
}

bool CcSettings::load() {
  Preferences prefs;
  if (!prefs.begin(_ns, false)) {
    CC_LOG("[SETTINGS] NVS open failed; using defaults.\n");
    return false;
  }
  for (uint8_t i = 0; i < _count; i++) {
    Item& it = _items[i];
    int32_t v = prefs.getInt(it.key, it.defaultV);
    if (v < it.minV || v > it.maxV) {   // uszkodzona lub nieaktualna wartosc: wracamy do domyslnej
      CC_LOG("[SETTINGS] %s out of range (%ld); default used.\n", it.key, (long)v);
      v = it.defaultV;
    }
    it.value = it.stored = v;
    it.dirty = false;
  }
  prefs.end();
  return true;
}

bool CcSettings::set(uint8_t i, int32_t value, uint32_t now) {
  if (i >= _count || !inRange(i, value)) { _rejected++; return false; }
  Item& it = _items[i];
  if (value == it.value) return true;
  it.value = value;
  it.dirty = (value != it.stored);
  it.changedAt = now;
  return true;
}

bool CcSettings::dirty() const {
  for (uint8_t i = 0; i < _count; i++) if (_items[i].dirty) return true;
  return false;
}

bool CcSettings::commit(uint32_t now) {
  Preferences prefs;
  if (!prefs.begin(_ns, false)) { _errors++; _failed = true; _lastFail = now; return false; }
  bool ok = true;
  for (uint8_t i = 0; i < _count; i++) {
    Item& it = _items[i];
    if (!it.dirty) continue;
    if (it.value == it.stored) { it.dirty = false; continue; }   // wrocilo do zapisanej: bez zapisu
    if (prefs.putInt(it.key, it.value) == 0) { ok = false; _errors++; continue; }
    it.stored = it.value;
    it.dirty = false;
    _writes++;
  }
  prefs.end();
  _failed = !ok;
  _lastFail = now;
  return ok;
}

// 1.7.0 (#71): uplyw czasu ze znakiem. Szkic moze podac "now" z poczatku obiegu, a set() dostac pozniejszy millis()
// (polecenie MQTT wykonane w loopBegin()); roznica bez znaku przekrecilaby sie i zapis poszedlby od razu.
static bool ccElapsed(uint32_t now, uint32_t since, uint32_t ms) {
  int32_t d = (int32_t)(now - since);
  return d >= 0 && (uint32_t)d >= ms;
}

// #82 (B-1): roznica ze znakiem jest jednoznaczna tylko do ok. 24,8 dnia; starszy znacznik wygladalby na "z przyszlosci"
// i zapis czekalby kolejne ~24,8 dnia. Dlatego znacznik starszy niz CC_TIME_HOLD_MS dociagamy do tej wartosci
// (wystarczy, ze loop() dziala czesciej niz co ok. 12 dni). Opoznienia zapisu musza byc krotsze niz CC_TIME_HOLD_MS.
static const uint32_t CC_TIME_HOLD_MS = 0x40000000UL;   // ok. 12,4 dnia
static void ccHoldAge(uint32_t now, uint32_t& since) {
  if ((int32_t)(now - since) > (int32_t)CC_TIME_HOLD_MS) since = now - CC_TIME_HOLD_MS;
}

void CcSettings::loop(uint32_t now) {
  bool due = false;
  for (uint8_t i = 0; i < _count; i++) {
    ccHoldAge(now, _items[i].changedAt);
    if (_items[i].dirty && ccElapsed(now, _items[i].changedAt, _delay)) due = true;
  }
  ccHoldAge(now, _lastFail);
  if (!due) return;
  if (_failed && !ccElapsed(now, _lastFail, _delay)) return;   // po bledzie ponawiamy dopiero po kolejnym opoznieniu
  commit(now);
}

bool CcSettings::flush() {
  if (dirty()) commit(millis());
  return !dirty();
}

// ---------------- CcCounter ----------------
void CcCounter::begin(const char* nvsNamespace, const char* key, uint32_t commitIntervalMs) {
  copyName(_ns, sizeof(_ns), nvsNamespace);
  copyName(_key, sizeof(_key), key);
  _interval = commitIntervalMs;
  _value = _stored = 0;
  _dirty = false;
  _writes = _errors = 0;
  _lastCommit = millis();
}

bool CcCounter::load() {
  Preferences prefs;
  if (!prefs.begin(_ns, false)) {
    CC_LOG("[COUNTER] NVS open failed; counter starts at 0.\n");
    return false;
  }
  _value = _stored = prefs.getUInt(_key, 0);
  prefs.end();
  _dirty = false;
  _lastCommit = millis();
  return true;
}

bool CcCounter::commit(uint32_t now) {
  _lastCommit = now;   // takze po bledzie: ponowna proba dopiero po kolejnym okresie
  if (_value == _stored) { _dirty = false; return true; }
  Preferences prefs;
  if (!prefs.begin(_ns, false)) { _errors++; return false; }
  size_t n = prefs.putUInt(_key, _value);
  prefs.end();
  if (n == 0) { _errors++; return false; }
  _stored = _value;
  _dirty = false;
  _writes++;
  return true;
}

void CcCounter::loop(uint32_t now) {
  ccHoldAge(now, _lastCommit);   // #82 (B-1): licznik bez zmian przez >24,8 dnia nie moze odsunac zapisu o kolejne ~24,8 dnia
  if (_dirty && ccElapsed(now, _lastCommit, _interval)) commit(now);   // #71: jak CcSettings (flush() ustawia millis())
}

bool CcCounter::flush() {
  if (_dirty) commit(millis());
  return !_dirty;
}
