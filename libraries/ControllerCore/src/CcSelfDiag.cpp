#include "CcSelfDiag.h"

void CcSelfDiag::begin(const CcSelfDiagConfig& cfg) {
  _cfg = cfg;
  uint32_t now = millis();
  _lastHeapCheck = now;
  _lastHourly = now;
  _lastRssiCheck = now;
  _weakSeen = false;
  _loopStart = now;
  _changed = false;
  _mask = 0;
  _heldMask = 0;
  _appMask = 0;
  _appCount = 0;
  _leakSuspected = false;
  _streak = 0;
  _lastHourMinHeap = 0;
  _loopWindowMax = 0;
}

void CcSelfDiag::beginLoop() { _loopStart = millis(); }

void CcSelfDiag::endLoop(uint32_t excludedMs) {
  uint32_t now = millis();
  uint32_t work = now - _loopStart;
  work = (work > excludedMs) ? (work - excludedMs) : 0;
  update(now, work);
}

void CcSelfDiag::registerProblem(uint8_t flag, uint32_t now, const char* why) {
  for (uint8_t i = 0; i < TIMED_FLAGS; i++) if (flag & (1u << i)) _lastViolation[i] = now;
  if (_mask & flag) return;
  _mask |= flag;
  _changed = true;
  CC_LOG("[SELFDIAG] Problem: %s\n", why);
  notify();
}

void CcSelfDiag::update(uint32_t now, uint32_t loopWorkMs) {
  if (loopWorkMs > _loopWindowMax) _loopWindowMax = loopWorkMs;
  if (loopWorkMs > _cfg.loopMaxMs) registerProblem(SlowLoop, now, "loop() iteration too long");

  if (now - _lastHeapCheck >= _cfg.heapCheckMs) {
    _lastHeapCheck = now;
    if (ESP.getFreeHeap() < _cfg.heapLowBytes) registerProblem(LowHeap, now, "low free heap");
    if (ESP.getMaxAllocHeap() < _cfg.maxBlockLowBytes) registerProblem(Fragmented, now, "heap fragmentation");
    if (_leakSuspected) registerProblem(HeapLeak, now, "suspected memory leak");
  }

  // Trend: minimum wolnego heap bije nowe rekordy godzina po godzinie = wyciek.
  if (now - _lastHourly >= _cfg.hourMs) {
    _lastHourly = now;
    uint32_t minHeap = ESP.getMinFreeHeap();
    if (_lastHourMinHeap != 0 && minHeap < _lastHourMinHeap) {
      if (_streak == 0) _streakStartMinHeap = _lastHourMinHeap;
      if (_streak < 255) _streak++;
    } else {
      _streak = 0;
    }
    _lastHourMinHeap = minHeap;
    _leakSuspected = (_streak >= _cfg.leakStreakHours) &&
                     (_streakStartMinHeap - minHeap >= _cfg.leakMinDropBytes);
  }

  // 1.8.0 (#105): kazda flaga gasnie osobno, wiec trwajace WEAK_WIFI nie podtrzymuje SLOW_LOOP po jednym zdarzeniu.
  uint8_t expired = 0;
  for (uint8_t i = 0; i < TIMED_FLAGS; i++) {
    uint8_t bit = (uint8_t)(1u << i);
    if ((_mask & bit) && now - _lastViolation[i] >= _cfg.clearHoldMs) expired |= bit;
  }
  if (expired) {
    _mask = (uint8_t)(_mask & ~expired);
    _changed = true;
    char left[64];
    reasonText(left, sizeof(left));
    CC_LOG("[SELFDIAG] Problem cleared; now: %s\n", left);
    notify();
  }
}

void CcSelfDiag::reportRssi(uint32_t now, int rssiDbm, bool connected) {
  if (_cfg.weakRssiDbm == 0) return;
  if (now - _lastRssiCheck < _cfg.heapCheckMs) return;
  _lastRssiCheck = now;
  if (!connected || rssiDbm >= _cfg.weakRssiDbm) { _weakSeen = false; return; }
  if (!_weakSeen) { _weakSeen = true; _weakSince = now; }
  if (now - _weakSince >= _cfg.weakRssiHoldMs) registerProblem(WeakWifi, now, "weak Wi-Fi signal");
}

void CcSelfDiag::setHeldFlag(uint8_t flag, bool on) {
  uint8_t next = on ? (uint8_t)(_heldMask | flag) : (uint8_t)(_heldMask & ~flag);
  if (next == _heldMask) return;
  _heldMask = next;
  CC_LOG("[SELFDIAG] %s: %s\n", on ? "Problem" : "Cleared", flag == NoWdt ? "NO_WDT (watchdog inactive)" : "library flag");
  _changed = true;
  notify();
}

int CcSelfDiag::addAppFlag(const char* name) {
  if (!name || _appCount >= 8) return -1;
  _appNames[_appCount] = name;
  return _appCount++;
}

void CcSelfDiag::setAppFlag(uint8_t index, bool on) {
  if (index >= _appCount) return;
  bool was = (_appMask & (1u << index)) != 0;
  if (was == on) return;
  if (on) {
    _appMask = (uint8_t)(_appMask | (1u << index));
    CC_LOG("[SELFDIAG] Problem: %s\n", _appNames[index]);
  } else {
    _appMask = (uint8_t)(_appMask & ~(1u << index));
    CC_LOG("[SELFDIAG] Cleared: %s\n", _appNames[index]);
  }
  _changed = true;
  notify();
}

void CcSelfDiag::reasonText(char* out, size_t size) const {
  if (size == 0) return;
  out[0] = 0;
  uint8_t lib = (uint8_t)(_mask | _heldMask);
  if (lib == 0 && _appMask == 0) { snprintf(out, size, "OK"); return; }
  const struct { uint8_t bit; const char* text; } items[6] = {
    { LowHeap, "LOW_HEAP" }, { Fragmented, "FRAGMENTED" },
    { HeapLeak, "HEAP_LEAK" }, { SlowLoop, "SLOW_LOOP" }, { WeakWifi, "WEAK_WIFI" }, { NoWdt, "NO_WDT" }
  };
  size_t len = 0;
  auto add = [&](const char* text) {
    if (len >= size - 1) return;
    int n = snprintf(out + len, size - len, "%s%s", len ? "," : "", text);
    if (n < 0) return;
    len += ((size_t)n >= size - len) ? (size - len - 1) : (size_t)n;
  };
  for (uint8_t i = 0; i < 6; i++) if (lib & items[i].bit) add(items[i].text);
  for (uint8_t i = 0; i < _appCount; i++) if (_appMask & (1u << i)) add(_appNames[i]);
}
