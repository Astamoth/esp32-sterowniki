#pragma once
// 1.8.0 (#105): klient TCP z limitem czasu wysylania, uzywany przez CcApp dla MQTT.
// NetworkClient::write() z Arduino-ESP32 czeka do 10 x 1 s na jedna wiadomosc, gdy bufor TCP jest pelny (ESP uwaza sie za
// polaczone, a pakiety nie przechodza), i po bledzie zostawia polaczenie, wiec kolejne wiadomosci czekaja tak samo.
// Tutaj: jeden limit na cale write(), a po bledzie lub przekroczeniu limitu stop(): kolejne publikacje koncza sie od razu,
// a CcMqttSession laczy sie ponownie w zwyklym trybie.
#include "CcConfig.h"
#include <WiFi.h>

class CcNetClient : public WiFiClient {
 public:
  using WiFiClient::write;
  size_t write(const uint8_t* buf, size_t size) override;
  size_t write(uint8_t data) override { return write(&data, 1); }

  void setWriteTimeout(uint32_t ms) { _writeTimeoutMs = ms; }
  uint32_t writeTimeout() const { return _writeTimeoutMs; }

 private:
  uint32_t _writeTimeoutMs = 2000;
};
