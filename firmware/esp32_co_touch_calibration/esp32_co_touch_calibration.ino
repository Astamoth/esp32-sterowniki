// =====================================================
// KALIBRACJA DOTYKU EKRANU CO (ticket #101) - szkic jednorazowy, NIE steruje pompa
// =====================================================
// Plytka i ekran jak w sterowniku CO (nanoESP32-C6, ILI9488 480x320 + XPT2046, LovyanGFX 1.3.0).
// Uzycie:
//   1. Wgraj ten szkic na sterownik CO (pompa w tym czasie nie jest sterowana: przekaznik OFF, GPIO0 = LOW).
//   2. Otworz Monitor portu szeregowego (115200). Przez pierwsze 15 s test dotyku (T_IRQ i surowe x/y w monitorze i na ekranie),
//      potem dotykaj kolejno strzalek w rogach ekranu (najlepiej rysikiem). Monitor wymaga "USB CDC On Boot: Enabled"
//      i kabla w gniezdzie USB natywnym ESP32-C6 (tak jak przy sterowniku CO).
//   3. Skopiuj linie "const uint16_t TOUCH_CALIBRATION[8] = {...};" do szkicu esp32_co_controller.ino (zamiast zer).
//   4. Sprawdz: po kalibracji dotkniecie rysuje kropke i wypisuje x, y (obszar nastawy na ekranie glownym:
//      x 300-479, y 226-319; strzalki ekranu nastawy: x 350-469, y 20-149 i 170-299).
//   5. Wgraj z powrotem sterownik CO.
// Piny i konfiguracja panelu sa kopia z CoDisplay.h / esp32_co_controller.ino (Arduino IDE nie dolacza plikow spoza
// folderu szkicu). Przy zmianie okablowania popraw oba miejsca.
// =====================================================
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

constexpr int RELAY_PIN = 0;   // pompa CO: OFF przez caly czas kalibracji
constexpr int TFT_SCK = 21, TFT_MOSI = 19, TFT_MISO = 20, TFT_CS = 18, TFT_DC = 22, TFT_RST = 23, TFT_LED = 1;
constexpr int TFT_T_CS = 10, TFT_T_IRQ = 11;

class CalLgfx : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9488 _panel;
  lgfx::Bus_SPI _bus;
  lgfx::Touch_XPT2046 _touch;
 public:
  CalLgfx() {
    {
      auto cfg = _bus.config();
      cfg.spi_host = SPI2_HOST;
      cfg.spi_mode = 0;
      cfg.freq_write = 27000000;
      cfg.freq_read = 16000000;
      cfg.spi_3wire = false;
      cfg.use_lock = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk = TFT_SCK;
      cfg.pin_mosi = TFT_MOSI;
      cfg.pin_miso = TFT_MISO;
      cfg.pin_dc = TFT_DC;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs = TFT_CS;
      cfg.pin_rst = TFT_RST;
      cfg.pin_busy = -1;
      cfg.panel_width = 320;
      cfg.panel_height = 480;
      cfg.readable = false;
      cfg.bus_shared = true;
      _panel.config(cfg);
    }
    {
      auto cfg = _touch.config();
      cfg.x_min = 0;
      cfg.x_max = 4095;
      cfg.y_min = 0;
      cfg.y_max = 4095;
      cfg.pin_int = TFT_T_IRQ;
      cfg.bus_shared = true;
      cfg.offset_rotation = 0;
      cfg.spi_host = SPI2_HOST;
      cfg.freq = 1000000;
      cfg.pin_sclk = TFT_SCK;
      cfg.pin_mosi = TFT_MOSI;
      cfg.pin_miso = TFT_MISO;
      cfg.pin_cs = TFT_T_CS;
      _touch.config(cfg);
      _panel.setTouch(&_touch);
    }
    setPanel(&_panel);
  }
};

CalLgfx tft;

void setup() {
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);
  pinMode(TFT_T_CS, OUTPUT);
  digitalWrite(TFT_T_CS, HIGH);
  pinMode(TFT_LED, OUTPUT);
  digitalWrite(TFT_LED, HIGH);
  Serial.begin(115200);
  delay(1500);
  Serial.println();
  Serial.println("[KALIBRACJA] start (szkic kalibracji dotyku CO)");

  tft.init();
  tft.setRotation(1);   // jak w sterowniku CO: poziomo 480x320
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setFont(&fonts::FreeSansBold9pt7b);

  // Diagnostyka przed kalibracja (calibrateTouch czeka bez konca na dotyk): przez DIAG_MS co 0,5 s stan T_IRQ
  // (LOW = nacisk) i surowy odczyt XPT2046. Brak zmian przy dotyku = problem z okablowaniem dotyku (T_CS, T_IRQ, T_DO/MISO).
  constexpr uint32_t DIAG_MS = 15000UL;
  tft.drawCentreString("Test dotyku 15 s: dotykaj ekranu", 240, 120);
  Serial.println("[KALIBRACJA] test dotyku 15 s: dotykaj ekranu (T_IRQ powinno byc 0, raw x/y ok. 200-3900)");
  uint32_t t0 = millis(), last = 0;
  while (millis() - t0 < DIAG_MS) {
    if (millis() - last >= 500) {
      last = millis();
      uint16_t rx = 0, ry = 0;
      int n = tft.getTouchRaw(&rx, &ry);
      char line[64];
      snprintf(line, sizeof(line), "T_IRQ=%d  dotyk=%d  raw x=%u y=%u   ", digitalRead(TFT_T_IRQ), n, rx, ry);
      Serial.println(line);
      tft.drawString(line, 40, 170);
    }
    delay(10);
  }

  tft.fillScreen(TFT_BLACK);
  tft.drawCentreString("Dotknij kolejno strzalek w rogach", 240, 140);
  Serial.println("[KALIBRACJA] dotknij kolejno strzalek w rogach ekranu");

  uint16_t cal[8];
  tft.calibrateTouch(cal, TFT_WHITE, TFT_BLACK, 30);

  Serial.println();
  Serial.println("Wklej do esp32_co_controller.ino:");
  Serial.printf("const uint16_t TOUCH_CALIBRATION[8] = {%u, %u, %u, %u, %u, %u, %u, %u};\n",
                cal[0], cal[1], cal[2], cal[3], cal[4], cal[5], cal[6], cal[7]);

  tft.fillScreen(TFT_BLACK);
  tft.drawRect(300, 226, 180, 94, TFT_DARKGREY);    // obszar nastawy (ekran glowny)
  tft.drawRect(350, 20, 120, 130, TFT_DARKGREY);    // strzalka w gore (ekran nastawy)
  tft.drawRect(350, 170, 120, 130, TFT_DARKGREY);   // strzalka w dol (ekran nastawy)
  tft.drawCentreString("Test: dotyk rysuje kropke", 160, 140);
}

void loop() {
  int16_t x, y;
  if (tft.getTouch(&x, &y)) {
    tft.fillCircle(x, y, 3, TFT_GREEN);
    Serial.printf("x=%d y=%d\n", x, y);
    delay(50);
  }
}
