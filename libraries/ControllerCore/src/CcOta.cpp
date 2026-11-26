#include "CcOta.h"
#include "CcWatchdog.h"
#include <WiFi.h>

bool CcOta::passwordValid() const {
  if (!_cfg.password) return false;
  if (strlen(_cfg.password) < _cfg.minPasswordLength) return false;
  if (_cfg.placeholderPassword && strcmp(_cfg.password, _cfg.placeholderPassword) == 0) return false;
  return true;
}

void CcOta::begin(const CcOtaConfig& cfg) {
  _cfg = cfg;
  _valid = passwordValid();
  _warned = false;
  _running = false;
  _inProgress = false;
}

void CcOta::start() {
  ArduinoOTA.setHostname(_cfg.hostname);
  ArduinoOTA.setPassword(_cfg.password);

  ArduinoOTA.onStart([this]() {
    _inProgress = true;
    _lastStep = 255;
    ccWatchdog.feed();
    CC_LOG("[OTA] Update started.\n");
    if (_onStart) _onStart();
  });
  ArduinoOTA.onProgress([this](unsigned int progress, unsigned int total) {
    ccWatchdog.feed(); // blokujacy transfer nie moze wywolac resetu watchdoga
    uint8_t pct = total ? (uint8_t)((uint64_t)progress * 100ULL / total) : 0;
    if (pct / 10 != _lastStep) {
      _lastStep = pct / 10;
      CC_LOG("[OTA] Progress: %u%%\n", (unsigned)pct);
    }
  });
  ArduinoOTA.onEnd([this]() {
    ccWatchdog.feed();
    CC_LOG("[OTA] Done, restarting.\n");
    if (_onEnd) _onEnd();
  });
  ArduinoOTA.onError([this](ota_error_t error) {
    _inProgress = false;
    CC_LOG("[OTA] Error: %u\n", (unsigned)error);
    if (_onError) _onError((uint8_t)error);
  });
  ArduinoOTA.begin();
}

void CcOta::loop() {
  _spentMs = 0;
  if (!_valid) {
    if (!_warned) {
      _warned = true;
      CC_LOG("[OTA] DISABLED: set a password (min. %u chars, not the placeholder).\n", (unsigned)_cfg.minPasswordLength);
    }
    return;
  }
  if (WiFi.status() != WL_CONNECTED) {
    if (_running) {
      ArduinoOTA.end();
      _running = false;
      CC_LOG("[OTA] Paused (no Wi-Fi).\n");
    }
    return;
  }
  if (!_running) {
    start();
    _running = true;
    CC_LOG("[OTA] Active, hostname: %s\n", _cfg.hostname);
  }
  uint32_t t = millis();
  ArduinoOTA.handle();
  _spentMs = millis() - t;
}
