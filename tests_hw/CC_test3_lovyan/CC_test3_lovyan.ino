// TEST 3 dla ESP32-C6: wyswietlacz ILI9488 480x320 (SPI) przez LovyanGFX.
// Piny: SCK=21, MOSI=19, MISO=20 (nieuzywany przez wyswietlacz), CS=18, DC=22, RST=23,
// LED (podswietlenie)=1 (HIGH), T_CS=10 (HIGH, dotyk nieaktywny), T_IRQ=11 (wejscie).
// To NIE jest firmware sterownika, tylko szkic diagnostyczny.
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

static const int PIN_SCK = 21, PIN_MOSI = 19, PIN_MISO = 20;
static const int PIN_CS = 18, PIN_DC = 22, PIN_RST = 23;
static const int PIN_LED = 1, PIN_T_CS = 10, PIN_T_IRQ = 11;

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9488 _panel;
  lgfx::Bus_SPI _bus;
public:
  LGFX() {
    {
      auto cfg = _bus.config();
      cfg.spi_host = SPI2_HOST;
      cfg.spi_mode = 0;
      cfg.freq_write = 27000000;   // zacznij ostroznie; potem mozna 40 MHz
      cfg.freq_read = 16000000;
      cfg.spi_3wire = false;
      cfg.use_lock = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk = PIN_SCK;
      cfg.pin_mosi = PIN_MOSI;
      cfg.pin_miso = -1;           // wyswietlacz nic nie czyta; MISO zostaje dla dotyku
      cfg.pin_dc = PIN_DC;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs = PIN_CS;
      cfg.pin_rst = PIN_RST;
      cfg.pin_busy = -1;
      cfg.panel_width = 320;
      cfg.panel_height = 480;
      cfg.offset_x = 0;
      cfg.offset_y = 0;
      cfg.offset_rotation = 0;
      cfg.readable = false;
      cfg.invert = false;
      cfg.rgb_order = false;
      cfg.dlen_16bit = false;
      cfg.bus_shared = true;       // magistrala wspolna z dotykiem
      _panel.config(cfg);
    }
    setPanel(&_panel);
  }
};

LGFX tft;

void setup() {
  // dotyk nieaktywny, podswietlenie wlaczone
  pinMode(PIN_T_CS, OUTPUT);
  digitalWrite(PIN_T_CS, HIGH);
  pinMode(PIN_T_IRQ, INPUT_PULLUP);
  pinMode(PIN_LED, OUTPUT);
  digitalWrite(PIN_LED, HIGH);

  Serial.begin(115200);
  delay(1500);
  Serial.println();
  Serial.println("=== TEST 3: ILI9488 + LovyanGFX ===");
  Serial.printf("Heap przed init: %u B\n", (unsigned)ESP.getFreeHeap());

  uint32_t t0 = millis();
  bool ok = tft.init();
  Serial.printf("tft.init() = %s, %lu ms\n", ok ? "OK" : "BLAD", (unsigned long)(millis() - t0));
  tft.setRotation(1);  // poziomo 480x320
  Serial.printf("Rozmiar: %d x %d\n", (int)tft.width(), (int)tft.height());

  // test kolorow: powinno byc czerwony, zielony, niebieski, bialy
  t0 = millis();
  tft.fillRect(0, 0, 120, 320, TFT_RED);
  tft.fillRect(120, 0, 120, 320, TFT_GREEN);
  tft.fillRect(240, 0, 120, 320, TFT_BLUE);
  tft.fillRect(360, 0, 120, 320, TFT_WHITE);
  Serial.printf("4 prostokaty: %lu ms\n", (unsigned long)(millis() - t0));
  delay(3000);

  t0 = millis();
  tft.fillScreen(TFT_BLACK);
  Serial.printf("fillScreen: %lu ms\n", (unsigned long)(millis() - t0));

  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextSize(2);
  tft.setCursor(20, 20);
  tft.print("TEST WYSWIETLACZA");
  tft.setTextSize(3);
  tft.setCursor(20, 100);
  tft.print("Zasilanie: 42.5 C");
  tft.setCursor(20, 160);
  tft.print("Nastawa:   30.0 C");
  tft.setTextSize(2);
  tft.setCursor(20, 260);
  tft.print("GPIO: SCK21 MOSI19 CS18 DC22 RST23");

  Serial.printf("Heap po rysowaniu: %u B\n", (unsigned)ESP.getFreeHeap());
}

void loop() {
  // licznik w rogu: sprawdza, ze odswiezanie czesciowe dziala i nie blokuje petli
  static uint32_t last = 0, n = 0, maxMs = 0;
  if (millis() - last >= 1000) {
    last = millis();
    uint32_t t0 = millis();
    tft.setTextSize(2);
    tft.setTextColor(TFT_YELLOW, TFT_BLACK);
    tft.setCursor(20, 210);
    tft.printf("licznik: %lu   ", (unsigned long)(++n));
    uint32_t dt = millis() - t0;
    if (dt > maxMs) maxMs = dt;
    if (n % 10 == 0) Serial.printf("[%lu] odswiezenie licznika max %lu ms, heap %u, T_IRQ=%d\n",
                                   (unsigned long)n, (unsigned long)maxMs, (unsigned)ESP.getFreeHeap(),
                                   digitalRead(PIN_T_IRQ));
  }
  delay(5);
}
