#include "CcWifi.h"

CcWifi* CcWifi::s_instance = nullptr;

void CcWifi::onEvent(arduino_event_id_t event, arduino_event_info_t info) {
  if (s_instance && event == ARDUINO_EVENT_WIFI_STA_DISCONNECTED) {
    s_instance->_lastReason = info.wifi_sta_disconnected.reason; // zapis jednego bajtu
    s_instance->_reasonPending = true;
  }
}

void CcWifi::startRadio() {
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setSleep(!_cfg.disableModemSleep);
  WiFi.setAutoReconnect(true);
  WiFi.begin(_cfg.ssid, _cfg.password);
}

void CcWifi::begin(const CcWifiConfig& cfg) {
  _cfg = cfg;
  s_instance = this;
  WiFi.onEvent(onEvent, ARDUINO_EVENT_WIFI_STA_DISCONNECTED);
  _lastAttempt = millis();
  startRadio();
  CC_LOG("[WIFI] Connecting started. SSID: %s\n", _cfg.ssid ? _cfg.ssid : "?");
  if (!_cfg.ssid || !*_cfg.ssid) CC_LOG("[WIFI] ERROR: SSID is empty (credentials not set). Wi-Fi will not connect.\n");
}

bool CcWifi::connected() const { return WiFi.status() == WL_CONNECTED; }
int CcWifi::rssi() const { return (int)WiFi.RSSI(); }

void CcWifi::loop(uint32_t now) {
  bool up = connected();
  if (up && !_wasConnected && _connectedOnce) _reconnects++;
  if (up && !_wasConnected) {
    CC_LOG("[WIFI] Connected. SSID: %s, IP: %s, RSSI: %d dBm\n", _cfg.ssid ? _cfg.ssid : "?",
           WiFi.localIP().toString().c_str(), (int)WiFi.RSSI());
  }
  if (!up && _wasConnected) CC_LOG("[WIFI] Connection lost.\n");
  if (up) _connectedOnce = true;
  _wasConnected = up;

  // Powod rozlaczenia (kod i nazwa). Ograniczamy czestosc, zeby nieudane proby nie zalewaly logu.
  if (_reasonPending) {
    _reasonPending = false;
    uint8_t r = _lastReason;
    if (r != _lastLoggedReason || now - _lastReasonLogAt >= 30000UL) {
      _lastLoggedReason = r;
      _lastReasonLogAt = now;
      CC_LOG("[WIFI] Disconnected. Reason: %u %s\n", (unsigned)r, reasonName(r));
    }
  }

  if (!up && now - _lastStatusLogAt >= 15000UL) {   // co 15 s: status stosu Wi-Fi (1 = brak SSID, 4 = blad laczenia, 6 = rozlaczony)
    _lastStatusLogAt = now;
    CC_LOG("[WIFI] Not connected. Status: %d, attempts: %lu, SSID length: %u, password length: %u\n", (int)WiFi.status(), (unsigned long)_retryCount,
           (unsigned)(_cfg.ssid ? strlen(_cfg.ssid) : 0), (unsigned)(_cfg.password ? strlen(_cfg.password) : 0));
  }

  if (up) {
    _retryCount = 0;
    _restartPending = false;
    return;
  }

  // Druga faza pelnego restartu radia (bez delay(): odczekujemy 100 ms w kolejnych obiegach).
  if (_restartPending) {
    if (now - _restartAt >= 100) {
      _restartPending = false;
      startRadio();
    }
    return;
  }

  if (now - _lastAttempt < _cfg.reconnectIntervalMs) return;
  _lastAttempt = now;
  _retryCount++;
  if (_cfg.fullRestartEvery > 0 && (_retryCount % _cfg.fullRestartEvery) == 0) {
    CC_LOG("[WIFI] Full radio restart.\n");
    WiFi.disconnect(true, false);
    _restartPending = true;
    _restartAt = now;
  } else {
    WiFi.reconnect();
  }
}

const char* CcWifi::reasonName(uint8_t reason) {
  switch (reason) {
    case 1:   return "UNSPECIFIED";
    case 2:   return "AUTH_EXPIRE";
    case 3:   return "AUTH_LEAVE";
    case 4:   return "ASSOC_EXPIRE";
    case 5:   return "ASSOC_TOOMANY";
    case 6:   return "NOT_AUTHED";
    case 7:   return "NOT_ASSOCED";
    case 8:   return "ASSOC_LEAVE";
    case 15:  return "4WAY_HANDSHAKE_TIMEOUT";
    case 200: return "BEACON_TIMEOUT";
    case 201: return "NO_AP_FOUND";
    case 202: return "AUTH_FAIL";
    case 203: return "ASSOC_FAIL";
    case 204: return "HANDSHAKE_TIMEOUT";
    case 205: return "CONNECTION_FAIL";
    default:  return "OTHER";
  }
}

void CcWifi::formatDisconnectReason(char* out, size_t size) const {
  uint8_t r = _lastReason;
  if (r == 0) snprintf(out, size, "none");
  else snprintf(out, size, "%u %s", (unsigned)r, reasonName(r));
}
