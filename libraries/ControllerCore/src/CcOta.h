#pragma once
#include "CcConfig.h"
#include <ArduinoOTA.h>

struct CcOtaConfig {
  const char* hostname = "esp32-controller";
  const char* password = "";
  uint8_t minPasswordLength = 8;
  const char* placeholderPassword = "ZMIEN_HASLO_OTA"; // haslo-wzorzec z templates/CcSecrets: traktowane jako brak hasla (1.7.0, #75)
};

// OTA z haslem. Bez poprawnego hasla OTA pozostaje WYLACZONE (nigdy nie startuje bez hasla).
// Karmi watchdoga w trakcie transferu. Uruchamia sie po polaczeniu z Wi-Fi i wstrzymuje przy jego utracie.
class CcOta {
 public:
  void begin(const CcOtaConfig& cfg);
  void loop();                                  // wywolaj w loop(), po obsludze Wi-Fi

  bool enabled() const { return _valid; }       // haslo poprawne
  bool active() const { return _running; }      // usluga OTA nasluchuje
  bool inProgress() const { return _inProgress; }
  uint32_t spentMs() const { return _spentMs; } // czas w handle() w ostatnim loop() - odejmij od dlugosci petli

  void onStart(std::function<void()> cb) { _onStart = cb; }
  void onEnd(std::function<void()> cb) { _onEnd = cb; }
  void onError(std::function<void(uint8_t)> cb) { _onError = cb; }

 private:
  bool passwordValid() const;
  void start();

  CcOtaConfig _cfg;
  bool _valid = false;
  bool _warned = false;
  bool _running = false;
  bool _inProgress = false;
  uint32_t _spentMs = 0;
  uint8_t _lastStep = 255;
  std::function<void()> _onStart, _onEnd;
  std::function<void(uint8_t)> _onError;
};
