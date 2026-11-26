#pragma once
#include "CcConfig.h"
#include <WiFi.h>

struct CcWifiConfig {
  const char* ssid = "";
  const char* password = "";
  uint32_t reconnectIntervalMs = 30000;  // odstep miedzy probami po utracie Wi-Fi
  uint8_t fullRestartEvery = 5;          // co N-ta proba: pelny restart radia (0 = nigdy)
  bool disableModemSleep = true;         // stabilniejszy MQTT
};

// Nieblokujacy menedzer Wi-Fi: reconnect -> pelny restart radia (bez restartu ESP).
// Tylko JEDNA instancja w programie (zdarzenia Wi-Fi sa globalne).
class CcWifi {
 public:
  void begin(const CcWifiConfig& cfg);
  void loop(uint32_t now);               // wywoluj w kazdym obiegu loop()

  bool connected() const;
  int rssi() const;
  uint32_t reconnectCount() const { return _reconnects; }
  uint8_t lastDisconnectReason() const { return _lastReason; }   // 0 = brak rozlaczen
  void formatDisconnectReason(char* out, size_t size) const;     // "none" / "201 NO_AP_FOUND"
  static const char* reasonName(uint8_t reason);

 private:
  void startRadio();
  static void onEvent(arduino_event_id_t event, arduino_event_info_t info);
  static CcWifi* s_instance;

  CcWifiConfig _cfg;
  bool _connectedOnce = false;
  bool _wasConnected = false;
  bool _restartPending = false;
  uint32_t _restartAt = 0;
  uint32_t _lastAttempt = 0;
  uint32_t _retryCount = 0;
  uint32_t _reconnects = 0;
  volatile uint8_t _lastReason = 0;
  volatile bool _reasonPending = false;   // ustawiane w zdarzeniu Wi-Fi, logowane w loop() (nie z innego watku)
  uint8_t _lastLoggedReason = 0;
  uint32_t _lastStatusLogAt = 0;
  uint32_t _lastReasonLogAt = 0;
};
