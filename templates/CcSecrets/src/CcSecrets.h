#pragma once
// CcSecrets: wspolne dane dostepowe dla wszystkich kontrolerow (Wi-Fi, MQTT, haslo OTA).
// Edytujesz TEN JEDEN plik w folderze bibliotek Arduino (Dokumenty/Arduino/libraries/CcSecrets/src/CcSecrets.h);
// szkice zawieraja tylko  #include <CcSecrets.h>  i nie przechowuja hasel. Plik NIE trafia do kopii szkicow ani do repozytorium.
//
// Uzycie w szkicu:
//   #include <CcSecrets.h>
//   #include <CcSecretsConfig.h>      // ControllerCore >= 1.7.0
//   ccConfigFromSecrets(cfg);         // Wi-Fi, MQTT, haslo OTA do CcAppConfig
// (bez CcApp: wifiConfig.ssid = CC_WIFI_SSID; mqttConfig.server = CC_MQTT_SERVER; otaConfig.password = CC_OTA_PASSWORD; itd.)

#define CC_WIFI_SSID      ""                  // UZUPELNIJ: nazwa sieci Wi-Fi (2,4 GHz)
#define CC_WIFI_PASSWORD  ""                  // UZUPELNIJ

#define CC_MQTT_SERVER    ""                  // UZUPELNIJ: najlepiej adres IP brokera, nie nazwa DNS
#define CC_MQTT_PORT      1883
#define CC_MQTT_USER      ""                  // UZUPELNIJ
#define CC_MQTT_PASSWORD  ""                  // UZUPELNIJ

#define CC_OTA_PASSWORD   "ZMIEN_HASLO_OTA"   // UZUPELNIJ: min. 8 znakow; bez tego OTA jest WYLACZONE
