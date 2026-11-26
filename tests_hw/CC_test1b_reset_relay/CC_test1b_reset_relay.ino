// TEST 1 dla ESP32-C6 (nanoESP32-C6 v1.0): powód resetu, RTC_NOINIT_ATTR,
// przekaźnik na GPIO0 (HIGH = ON), nieblokujące logi USB.
// To NIE jest firmware sterownika, tylko szkic diagnostyczny.
//
// Polecenia w Serial Monitor (115200): 1 = przekaźnik ON, 0 = OFF, r = restart programowy
#include <Arduino.h>
#include <esp_system.h>
#include <esp_chip_info.h>

static const int PIN_RELAY = 0;
#define TX_TIMEOUT_ZERO 1   // 1 = Serial.setTxTimeoutMs(0), 0 = domyslne zachowanie

RTC_NOINIT_ATTR static uint32_t rtcMagic;
RTC_NOINIT_ATTR static uint32_t rtcBootCounter;
static const uint32_t MAGIC = 0xC0FFEE06;

static const char* resetName(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:   return "POWERON";
    case ESP_RST_EXT:       return "EXT(EN)";
    case ESP_RST_SW:        return "SOFTWARE";
    case ESP_RST_PANIC:     return "PANIC";
    case ESP_RST_INT_WDT:   return "INT_WDT";
    case ESP_RST_TASK_WDT:  return "TASK_WDT";
    case ESP_RST_WDT:       return "WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:  return "BROWNOUT";
    case ESP_RST_SDIO:      return "SDIO";
    case ESP_RST_USB:       return "USB";
    case ESP_RST_JTAG:      return "JTAG";
    case ESP_RST_EFUSE:     return "EFUSE";
    case ESP_RST_PWR_GLITCH:return "PWR_GLITCH";
    case ESP_RST_CPU_LOCKUP:return "CPU_LOCKUP";
    default:                return "UNKNOWN";
  }
}

static bool relayOn = false;

static esp_reset_reason_t bootReason;
static bool bootMagicOk;

static void printInfo() {
  esp_chip_info_t ci;
  esp_chip_info(&ci);
  Serial.println();
  Serial.println("=== TEST 1b: reset / RTC_NOINIT / przekaznik GPIO0 ===");
  Serial.printf("Chip: %s rev %d, rdzeni: %d\n", ESP.getChipModel(), ESP.getChipRevision(), ci.cores);
  Serial.printf("IDF: %s | Arduino core: %d.%d.%d\n", esp_get_idf_version(),
                ESP_ARDUINO_VERSION_MAJOR, ESP_ARDUINO_VERSION_MINOR, ESP_ARDUINO_VERSION_PATCH);
  Serial.printf("Flash: %u B | Heap wolny: %u B | CPU: %u MHz\n",
                (unsigned)ESP.getFlashChipSize(), (unsigned)ESP.getFreeHeap(), (unsigned)getCpuFrequencyMhz());
  Serial.printf("Powod resetu: %d (%s)\n", (int)bootReason, resetName(bootReason));
  Serial.printf("RTC_NOINIT: magic %s, licznik startow w RTC = %u\n",
                bootMagicOk ? "ZACHOWANY" : "NOWY", (unsigned)rtcBootCounter);
  Serial.printf("TX timeout USB: %s\n", TX_TIMEOUT_ZERO ? "0 ms (nieblokujacy)" : "domyslny");
  Serial.println("Polecenia: 1 / 0 / r / i (info)");
}

void setup() {
  // Przekaźnik jak najwcześniej: OFF
  pinMode(PIN_RELAY, OUTPUT);
  digitalWrite(PIN_RELAY, LOW);

  Serial.begin(115200);
#if TX_TIMEOUT_ZERO
  Serial.setTxTimeoutMs(0);  // brak odbiorcy logow nie moze blokowac petli
#endif

  bootReason = esp_reset_reason();
  bootMagicOk = (rtcMagic == MAGIC);
  if (!bootMagicOk) { rtcMagic = MAGIC; rtcBootCounter = 0; }
  rtcBootCounter++;

  delay(1500);  // czas na otwarcie portu USB (nie blokujemy w nieskonczonosc)
  printInfo();
}

void loop() {
  static uint32_t lastTick = 0, lastReport = 0, maxGap = 0, maxGapAll = 0, lastLoop = 0, loops = 0;
  uint32_t now = millis();
  if (lastLoop) { uint32_t gap = now - lastLoop; if (gap > maxGap) maxGap = gap; if (gap > maxGapAll) maxGapAll = gap; }
  lastLoop = now;
  loops++;

  while (Serial.available()) {
    int c = Serial.read();
    if (c == '1') { relayOn = true;  digitalWrite(PIN_RELAY, HIGH); Serial.println("Przekaznik ON"); }
    if (c == '0') { relayOn = false; digitalWrite(PIN_RELAY, LOW);  Serial.println("Przekaznik OFF"); }
    if (c == 'i') { printInfo(); }
    if (c == 'r') { Serial.println("Restart programowy..."); delay(100); ESP.restart(); }
  }

  if (now - lastReport >= 5000) {
    lastReport = now;
    Serial.printf("[%lu s] przekaznik=%s, petli/5s=%lu, przerwa petli: okno=%lu ms, od startu=%lu ms, heap=%u\n",
                  (unsigned long)(now / 1000), relayOn ? "ON" : "OFF",
                  (unsigned long)loops, (unsigned long)maxGap, (unsigned long)maxGapAll, (unsigned)ESP.getFreeHeap());
    loops = 0; maxGap = 0;
  }
  (void)lastTick;
  delay(1);
}
