#pragma once
// 1.7.0 (#75, A-1): dane dostepowe z biblioteki CcSecrets do CcAppConfig w jednym miejscu.
// Uzycie w szkicu (kolejnosc wazna, include bezwarunkowy):
//   #include <ControllerCore.h>
//   #include <CcSecrets.h>          // wspolny plik z haslami (templates/CcSecrets w repozytorium)
//   #include <CcSecretsConfig.h>
//   ...
//   ccConfigFromSecrets(cfg);       // Wi-Fi, MQTT (serwer, port, uzytkownik, haslo), haslo OTA
// Reszta (prefiks, nazwy, hostname OTA, client ID, progi) zostaje w szkicu. Ten plik nie jest dolaczany przez ControllerCore.h.
#include "CcApp.h"

#ifndef CC_WIFI_SSID
#error "Najpierw #include <CcSecrets.h>, potem <CcSecretsConfig.h>"
#endif

inline void ccConfigFromSecrets(CcAppConfig& cfg) {
  cfg.wifi.ssid = CC_WIFI_SSID;
  cfg.wifi.password = CC_WIFI_PASSWORD;
  cfg.mqtt.server = CC_MQTT_SERVER;
  cfg.mqtt.port = CC_MQTT_PORT;
  cfg.mqtt.user = CC_MQTT_USER;
  cfg.mqtt.password = CC_MQTT_PASSWORD;
  cfg.ota.password = CC_OTA_PASSWORD;
}
