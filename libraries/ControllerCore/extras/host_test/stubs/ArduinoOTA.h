#pragma once
#include "Arduino.h"
typedef enum { OTA_AUTH_ERROR, OTA_BEGIN_ERROR, OTA_CONNECT_ERROR, OTA_RECEIVE_ERROR, OTA_END_ERROR } ota_error_t;
struct ArduinoOTAClass {
  void setHostname(const char*) {}
  void setPassword(const char*) {}
  void onStart(std::function<void()> f) { startCb = f; }
  void onEnd(std::function<void()> f) { endCb = f; }
  void onProgress(std::function<void(unsigned int, unsigned int)> f) { progCb = f; }
  void onError(std::function<void(ota_error_t)> f) { errCb = f; }
  void begin() { beginCalls++; }
  void end() { endCalls++; }
  void handle() { handleCalls++; }
  std::function<void()> startCb, endCb;
  std::function<void(unsigned int, unsigned int)> progCb;
  std::function<void(ota_error_t)> errCb;
  int beginCalls = 0, endCalls = 0, handleCalls = 0;
};
extern ArduinoOTAClass ArduinoOTA;
