#pragma once
#include <Arduino.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdio.h>
#include <functional>

#define CC_VERSION "1.4.0"

// Logowanie biblioteki. Aby wyciszyc lub przekierowac: zdefiniuj CC_LOG przed #include <ControllerCore.h>,
// np. #define CC_LOG(...)  (puste = brak logow).
#ifndef CC_LOG
#define CC_LOG(...) Serial.printf(__VA_ARGS__)
#endif

// Start portu szeregowego do logow (1.2.0). Na plytkach z natywnym USB (np. ESP32-C6, "USB CDC On Boot: Enabled")
// zapis do Serial bez podlaczonego komputera moze blokowac petle (obserwowane: przystanki ok. 2 s).
// Dlatego wylaczamy limit czasu zapisu: dane sa porzucane, gdy nikt nie czyta. Na UART nic sie nie zmienia.
// Uwaga: pierwsze sekundy logu po resecie moga nie dotrzec do monitora Arduino IDE (port USB jest otwierany ponownie
// po resecie). Czekanie na polaczenie ani opoznienie po Serial.begin tego nie naprawily, wiec ich nie uzywamy.
inline void ccSerialBegin(unsigned long baud = 115200) {
  Serial.begin(baud);
#if defined(CC_HOST_TEST) || (defined(ARDUINO_USB_CDC_ON_BOOT) && ARDUINO_USB_CDC_ON_BOOT)
  Serial.setTxTimeoutMs(0);
#endif
}
