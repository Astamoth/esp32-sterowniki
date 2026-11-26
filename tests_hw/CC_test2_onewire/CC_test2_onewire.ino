// TEST 2 dla ESP32-C6: magistrala 1-Wire na GPIO2 (OneWire 2.3.8 + DallasTemperature).
// Wypisuje adresy wszystkich DS18B20 i ich temperatury co 5 s.
// To NIE jest firmware sterownika, tylko szkic diagnostyczny.
#include <Arduino.h>
#include <OneWire.h>
#include <DallasTemperature.h>

static const int PIN_ONEWIRE = 2;

OneWire oneWire(PIN_ONEWIRE);
DallasTemperature sensors(&oneWire);

static void printAddr(const DeviceAddress a) {
  for (int i = 0; i < 8; i++) Serial.printf("%02X%s", a[i], i < 7 ? ":" : "");
}

void setup() {
  Serial.begin(115200);
  delay(1500);
  Serial.println();
  Serial.println("=== TEST 2: 1-Wire GPIO2 ===");
  sensors.begin();
  sensors.setWaitForConversion(true);
  Serial.printf("Liczba urzadzen na magistrali: %d (DS18B20: %d)\n",
                sensors.getDeviceCount(), sensors.getDS18Count());
  Serial.printf("Zasilanie pasozytnicze: %s\n", sensors.isParasitePowerMode() ? "TAK" : "NIE");
  for (int i = 0; i < sensors.getDeviceCount(); i++) {
    DeviceAddress a;
    if (sensors.getAddress(a, i)) {
      Serial.printf("Czujnik %d adres: ", i);
      printAddr(a);
      Serial.printf(" rozdzielczosc: %d bit\n", sensors.getResolution(a));
    }
  }
}

void loop() {
  static uint32_t last = 0;
  if (millis() - last < 5000) { delay(10); return; }
  last = millis();

  uint32_t t0 = millis();
  sensors.requestTemperatures();
  uint32_t dt = millis() - t0;
  int n = sensors.getDeviceCount();
  if (n == 0) {
    Serial.println("BRAK czujnikow na magistrali (sprawdz pull-up 4,7k do 3V3 i okablowanie GPIO2)");
    sensors.begin();  // ponowne wyszukanie
    return;
  }
  Serial.printf("Konwersja: %lu ms |", (unsigned long)dt);
  for (int i = 0; i < n; i++) {
    DeviceAddress a;
    if (!sensors.getAddress(a, i)) continue;
    float c = sensors.getTempC(a);
    Serial.print(" [");
    printAddr(a);
    Serial.printf("] %.2f C%s", c,
                  (c == DEVICE_DISCONNECTED_C || c == 85.0f) ? " (NIEWAZNY ODCZYT)" : "");
  }
  Serial.println();
}
