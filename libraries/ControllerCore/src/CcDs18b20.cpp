#include "CcDs18b20.h"

void CcDs18b20::begin(CcOneWireBus& bus, const Config& cfg) {
  _bus = &bus;
  _cfg = cfg;
  _count = 0;
  _found = 0;
  _converting = false;
  _started = false;
  _cycles = 0;
}

int CcDs18b20::scan() {
  _found = 0;
  if (!_bus) return 0;
  CcOwSearch s;
  while (_found < MaxSensors * 2 && _bus->searchNext(s)) {
    if (s.rom[0] == 0x28) memcpy(_foundRoms[_found++], s.rom, 8);   // tylko DS18B20
  }
  return _found;
}

void CcDs18b20::formatRom(const uint8_t* rom, char* out, size_t size) {
  size_t len = 0;
  if (size) out[0] = 0;
  for (int i = 0; i < 8 && len + 4 < size; i++) len += (size_t)snprintf(out + len, size - len, "%s%02X", i ? ":" : "", rom[i]);
}

int CcDs18b20::addSensor(const uint8_t rom[8]) {
  if (!rom || _count >= MaxSensors) return -1;
  Sensor& s = _s[_count];
  memset(&s, 0, sizeof(s));
  memcpy(s.rom, rom, 8);
  return _count++;
}

uint32_t CcDs18b20::ageMs(uint8_t i, uint32_t now) const {
  if (i >= _count || !_s[i].everOk) return 0xFFFFFFFFUL;
  return now - _s[i].okAt;
}

bool CcDs18b20::takeNewSample(uint8_t i) {
  if (i >= _count || !_s[i].fresh) return false;
  _s[i].fresh = false;
  return true;
}

void CcDs18b20::noteFail(Sensor& s) {
  if (s.failStreak < 255) s.failStreak++;
  if (s.failStreak >= _cfg.failLimit) s.valid = false;   // przy awarii nie pokazujemy starej wartosci jako waznej
}

void CcDs18b20::startConversion(uint32_t now) {
  _lastStart = now;
  _started = true;
  if (!_bus->reset()) {
    for (uint8_t i = 0; i < _count; i++) noteFail(_s[i]);   // brak impulsu obecnosci = zaden czujnik nie odpowiada
    _converting = false;
    _cycles++;
    return;
  }
  _bus->writeByte(0xCC);   // SKIP ROM: wszystkie czujniki naraz
  _bus->writeByte(0x44);   // CONVERT T
  _converting = true;
  _startedAt = now;
}

bool CcDs18b20::readOne(Sensor& s, float& out) {
  if (!_bus->reset()) return false;
  _bus->matchRom(s.rom);
  _bus->writeByte(0xBE);   // READ SCRATCHPAD
  uint8_t sp[9];
  bool allFF = true;
  for (int k = 0; k < 9; k++) { sp[k] = _bus->readByte(); if (sp[k] != 0xFF) allFF = false; }
  if (allFF || CcOneWireBus::crc8(sp, 8) != sp[8]) return false;
  int16_t raw = (int16_t)((sp[1] << 8) | sp[0]);
  if (raw == 0x0550) return false;       // 85 C = wartosc po resecie czujnika (konwersja nie zakonczona)
  float c = raw / 16.0f;
  if (c <= -127.0f || c < -55.0f || c > 125.0f) return false;
  out = c;
  return true;
}

void CcDs18b20::readAll(uint32_t now) {
  for (uint8_t i = 0; i < _count; i++) {
    Sensor& s = _s[i];
    float c;
    if (readOne(s, c)) {
      s.value = c;
      s.valid = true;
      s.failStreak = 0;
      s.fresh = true;
      s.okAt = now;
      s.everOk = true;
    } else {
      noteFail(s);
    }
  }
  _cycles++;
}

void CcDs18b20::loop(uint32_t now) {
  if (!_bus || _count == 0) return;
  if (_converting) {
    if (now - _startedAt >= _cfg.convertMs) {
      _converting = false;
      readAll(now);
    }
    return;
  }
  if (!_started || now - _lastStart >= _cfg.intervalMs) startConversion(now);
}
