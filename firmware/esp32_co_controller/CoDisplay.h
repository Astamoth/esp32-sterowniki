#pragma once
// Wyswietlacz ILI9488 480x320 (SPI) przez LovyanGFX (1.1R): wiersz 1 = temperatura i wilgotnosc z basenu (duze cyfry),
// wiersz 2 = etykieta (1/3) + cisnienie z basenu (2/3, Font7, do lewej), wiersz 3 = etykieta "piec CO" (1/3) + "{zasilanie} C ({nastawa} C)" (2/3, Font7 jak wiersz 2).
// Konfiguracja zweryfikowana na plytce (test 3). Dotyk: okablowany, nieobslugiwany (T_CS = HIGH).
// Wyswietlacz NIE moze wplywac na sterowanie pompa: rysujemy tylko przy zmianie wartosci, najwyzej co 300 ms,
// a blad inicjalizacji tylko wylacza rysowanie.
#define LGFX_USE_V1
#include <LovyanGFX.hpp>

class CoLgfx : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9488 _panel;
  lgfx::Bus_SPI _bus;
 public:
  CoLgfx(int sck, int mosi, int dc, int cs, int rst) {
    {
      auto cfg = _bus.config();
      cfg.spi_host = SPI2_HOST;
      cfg.spi_mode = 0;
      cfg.freq_write = 27000000;
      cfg.freq_read = 16000000;
      cfg.spi_3wire = false;
      cfg.use_lock = true;
      cfg.dma_channel = SPI_DMA_CH_AUTO;
      cfg.pin_sclk = sck;
      cfg.pin_mosi = mosi;
      cfg.pin_miso = -1;           // wyswietlacz nic nie czyta; MISO zostaje dla dotyku
      cfg.pin_dc = dc;
      _bus.config(cfg);
      _panel.setBus(&_bus);
    }
    {
      auto cfg = _panel.config();
      cfg.pin_cs = cs;
      cfg.pin_rst = rst;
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

// Dane do pokazania. Basen: temperatura w C, wilgotnosc w %, cisnienie w hPa (wszystko calkowite). Piec CO: dziesiate czesci stopnia.
// *Valid=false -> "--".
struct CoScreen {
  bool poolTempValid = false;  int32_t poolTempC = 0;
  bool poolHumValid = false;   int32_t poolHumPct = 0;
  bool pressValid = false;     int32_t pressHpa = 0;
  bool supplyValid = false;    int32_t supplyTenths = 0;
  int32_t setpointTenths = 0;
  bool pumpOn = false;         // kolor cyfr pieca: zielony = pompa pracuje, bialy = stoi, czerwony = brak odczytu
};

class CoDisplay {
 public:
  CoDisplay(int sck, int mosi, int dc, int cs, int rst)
      : _tft(sck, mosi, dc, cs, rst), _big(&_tft), _press(&_tft), _co(&_tft) {}

  void begin() {
    _tft.init();
    _tft.setRotation(1);   // poziomo 480x320
    _tft.fillScreen(TFT_BLACK);
    _tft.setTextSize(1);
    _tft.setFont(kLabelFont);
    // Etykiety (mala czcionka). Polskie znaki: czcionka ich nie ma, wiec akcent rysujemy sami ('~' = s z kreska, '^' = c z kreska).
    drawLabel(kLeftX + kBigW / 2, kLabelY, "temperatura", true);
    drawLabel(kRightX + kBigW / 2, kLabelY, "wilgotno~^", true);
    drawLabel(20, kPressY + kPressH / 2 - _tft.fontHeight() / 2, "ci~nienie", false);
    drawLabel(20, kCoY + kCoH / 2 - _tft.fontHeight() / 2, "piec CO", false);
    _tft.drawFastHLine(20, kLine1Y, 440, TFT_DARKGREY);
    _tft.drawFastHLine(20, kLine2Y, 440, TFT_DARKGREY);
    // Bufory poza ekranem (8 bit): wartosc rysujemy w buforze i wysylamy jednym blokiem (bez mignieca).
    _big.setColorDepth(8);
    _press.setColorDepth(8);
    _co.setColorDepth(8);
    _bigOk = _big.createSprite(kBigW, kBigH) != nullptr;
    _pressOk = _press.createSprite(kValW, kRowH) != nullptr;
    _coOk = _co.createSprite(kValW, kRowH) != nullptr;
    _ok = true;
    _lastDraw = 0;
    _drawn = false;
  }

  // Kazdy wiersz jest odswiezany tylko, gdy zmienily sie jego dane; najwyzej co 300 ms.
  void update(uint32_t now, const CoScreen& s) {
    if (!_ok) return;
    if (_drawn && now - _lastDraw < 300) return;
    bool tChanged = !_drawn || s.poolTempValid != _l.poolTempValid || (s.poolTempValid && s.poolTempC != _l.poolTempC);
    bool hChanged = !_drawn || s.poolHumValid != _l.poolHumValid || (s.poolHumValid && s.poolHumPct != _l.poolHumPct);
    bool pChanged = !_drawn || s.pressValid != _l.pressValid || (s.pressValid && s.pressHpa != _l.pressHpa);
    bool cChanged = !_drawn || s.supplyValid != _l.supplyValid || (s.supplyValid && s.supplyTenths != _l.supplyTenths) ||
                    s.setpointTenths != _l.setpointTenths || s.pumpOn != _l.pumpOn;
    if (!tChanged && !hChanged && !pChanged && !cChanged) return;
    _lastDraw = now;
    _drawn = true;
    _l = s;
    char buf[40];
    if (tChanged) {
      if (s.poolTempValid) snprintf(buf, sizeof(buf), "%ld", (long)s.poolTempC); else snprintf(buf, sizeof(buf), "--");
      drawValue(_big, _bigOk, kLeftX, kBigY, buf, 2.0f, Unit::DegC, true, TFT_WHITE);
    }
    if (hChanged) {
      if (s.poolHumValid) snprintf(buf, sizeof(buf), "%ld", (long)s.poolHumPct); else snprintf(buf, sizeof(buf), "--");
      drawValue(_big, _bigOk, kRightX, kBigY, buf, 2.0f, Unit::Percent, true, TFT_WHITE);
    }
    if (pChanged) {
      if (s.pressValid) snprintf(buf, sizeof(buf), "%ld", (long)s.pressHpa); else snprintf(buf, sizeof(buf), "--");
      drawValue(_press, _pressOk, kLabelW, kPressY, buf, 1.5f, Unit::Hpa, false, TFT_WHITE);
    }
    if (cChanged) {
      char a[12], b[12];
      tenthsText(a, sizeof(a), s.supplyValid, s.supplyTenths);
      tenthsText(b, sizeof(b), true, s.setpointTenths);
      uint16_t col = !s.supplyValid ? TFT_RED : (s.pumpOn ? TFT_GREEN : TFT_WHITE);
      drawCo(a, b, col);
    }
  }

 private:
  enum class Unit : uint8_t { DegC, Percent, Hpa };
  struct Ext { int minX, maxX, minY, maxY; };   // obszar zapalonych pikseli (widoczne granice napisu)

  static constexpr int kLeftX = 0, kRightX = 240;                 // dwie polowki ekranu po 240 px (wiersz 1)
  static constexpr int kLabelY = 8;
  static constexpr int kBigY = 30, kBigW = 240, kBigH = 96;
  static constexpr int kLine1Y = 134;
  static constexpr int kLabelW = 160;                             // 1/3 szerokosci: etykieta
  static constexpr int kValW = 320;                               // 2/3 szerokosci: wartosc
  static constexpr int kRowH = 72;
  static constexpr int kPressY = 146, kPressH = kRowH;
  static constexpr int kLine2Y = 226;
  static constexpr int kCoY = 236, kCoH = kRowH;
  static constexpr int kLeftMargin = 6;                           // wciecie wartosci od lewej krawedzi komorki
  static constexpr int kUnitGap = 10;                             // odstep cyfry - jednostka
  // wskazniki do czcionek (typ GFXfont daje dostep do tabeli glifow)
  const lgfx::GFXfont* kLabelFont = &fonts::FreeSansBold9pt7b;
  const lgfx::GFXfont* kUnitFont = &fonts::FreeSansBold18pt7b;
  const lgfx::GFXfont* kUnitFontSmall = &fonts::FreeSansBold12pt7b;

  static void tenthsText(char* out, size_t size, bool valid, int32_t tenths) {
    if (!valid) { snprintf(out, size, "--.-"); return; }
    int32_t a = tenths < 0 ? -tenths : tenths;
    snprintf(out, size, "%s%ld.%ld", tenths < 0 ? "-" : "", (long)(a / 10), (long)(a % 10));
  }

  // --- metryki czcionek GFX (odleglosc gornej krawedzi napisu od gornej krawedzi znaku) ---
  static int fontAscent(const lgfx::GFXfont* f) {      // najwyzszy glif nad linia bazowa = polozenie linii bazowej od gory napisu
    int ab = 0;
    for (int c = 0; c <= (int)(f->last - f->first); c++) {
      int a = -(int)f->glyph[c].yOffset;
      if (a > ab) ab = a;
    }
    return ab;
  }
  static int glyphTop(const lgfx::GFXfont* f, char ch) {   // od gory napisu do gory glifu
    return fontAscent(f) + (int)f->glyph[ch - f->first].yOffset;
  }
  static int textTop(const lgfx::GFXfont* f, const char* s) {   // najwyzszy znak napisu
    int t = 1000;
    for (; *s; s++) { int g = glyphTop(f, *s); if (g < t) t = g; }
    return t;
  }

  // Etykieta z polskimi znakami: '~' = s z kreska, '^' = c z kreska. Rysowana bezposrednio na ekranie (top_left).
  void drawLabel(int x, int top, const char* text, bool centered) {
    char base[24];
    size_t n = strlen(text);
    if (n >= sizeof(base)) n = sizeof(base) - 1;
    for (size_t i = 0; i < n; i++) base[i] = text[i] == '~' ? 's' : (text[i] == '^' ? 'c' : text[i]);
    base[n] = 0;
    _tft.setFont(kLabelFont);
    _tft.setTextSize(1);
    _tft.setTextDatum(lgfx::top_left);
    _tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    int w = _tft.textWidth(base);
    int sx = centered ? x - w / 2 : x;
    _tft.drawString(base, sx, top);
    for (size_t i = 0; i < n; i++) {
      if (text[i] != '~' && text[i] != '^') continue;
      char pre[24];
      memcpy(pre, base, i); pre[i] = 0;
      const lgfx::GFXglyph& gl = kLabelFont->glyph[base[i] - kLabelFont->first];
      int cx = sx + _tft.textWidth(pre) + gl.xOffset + gl.width / 2;
      int sTop = top + fontAscent(kLabelFont) + gl.yOffset;
      _tft.drawLine(cx - 2, sTop - 2, cx + 1, sTop - 6, TFT_LIGHTGREY);      // akcent (kreska w gore w prawo), pogrubiony
      _tft.drawLine(cx - 1, sTop - 2, cx + 2, sTop - 6, TFT_LIGHTGREY);
    }
  }

  // Widoczne granice napisu Font7: rysujemy w buforze od (0,0) i szukamy zapalonych pikseli.
  Ext measure(lgfx::LGFX_Sprite& spr, const char* text, float size) {
    spr.fillSprite(TFT_BLACK);
    spr.setFont(&fonts::Font7);
    spr.setTextSize(size);
    spr.setTextColor(TFT_WHITE, TFT_BLACK);
    spr.drawString(text, 0, 0);
    Ext e{spr.width(), -1, spr.height(), -1};
    for (int y = 0; y < spr.height(); y++)
      for (int x = 0; x < spr.width(); x++)
        if (spr.readPixelValue(x, y)) {
          if (x < e.minX) e.minX = x;
          if (x > e.maxX) e.maxX = x;
          if (y < e.minY) e.minY = y;
          if (y > e.maxY) e.maxY = y;
        }
    if (e.maxX < 0) e = Ext{0, 0, 0, 0};
    return e;
  }

  // Jednostka z gora wyrownana do gory cyfr (topY = gorna krawedz cyfr w buforze). Zwraca szerokosc jednostki.
  int unitWidth(Unit u) {
    if (u == Unit::Hpa) { _tft.setFont(kUnitFontSmall); return _tft.textWidth("hPa"); }
    _tft.setFont(kUnitFont);
    return u == Unit::Percent ? _tft.textWidth("%") : 14 + _tft.textWidth("C");
  }
  void drawUnit(lgfx::LGFX_Sprite& spr, Unit u, int x, int topY) {
    spr.setTextSize(1);
    spr.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    if (u == Unit::Hpa) {
      spr.setFont(kUnitFontSmall);
      spr.drawString("hPa", x, topY - textTop(kUnitFontSmall, "hPa"));
    } else if (u == Unit::Percent) {
      spr.setFont(kUnitFont);
      spr.drawString("%", x, topY - textTop(kUnitFont, "%"));
    } else {
      spr.setFont(kUnitFont);
      spr.drawCircle(x + 5, topY + 5, 5, TFT_LIGHTGREY);                       // znak stopnia
      spr.drawString("C", x + 14, topY - textTop(kUnitFont, "C"));
    }
  }

  // Wartosc + jednostka w buforze, jeden blok na ekran. centered: grupa (cyfry+jednostka) wysrodkowana wg WIDOCZNYCH
  // granic cyfr (Font7 ma puste miejsce np. przy "1"); inaczej wyrownana do lewej.
  void drawValue(lgfx::LGFX_Sprite& spr, bool sprOk, int x, int y, const char* text, float size, Unit unit, bool centered, uint16_t color) {
    if (!sprOk) return;
    Ext e = measure(spr, text, size);
    int digitsW = e.maxX - e.minX + 1;
    int total = digitsW + kUnitGap + unitWidth(unit);
    int vis0 = centered ? (spr.width() - total) / 2 : kLeftMargin;
    if (vis0 < 0) vis0 = 0;
    spr.fillSprite(TFT_BLACK);
    spr.setFont(&fonts::Font7);
    spr.setTextSize(size);
    spr.setTextColor(color, TFT_BLACK);
    spr.drawString(text, vis0 - e.minX, 0);
    drawUnit(spr, unit, vis0 + digitsW + kUnitGap, e.minY);
    spr.pushSprite(x, y);
  }

  // Wiersz pieca CO: zasilanie (Font7 1.5, kolor wg stanu) + jednostka, potem nastawa (Font7 0.6, biala) + jednostka;
  // wszystko do lewej, nastawa przy dolnej krawedzi cyfr zasilania.
  void drawCo(const char* supply, const char* setpoint, uint16_t color) {
    if (!_coOk) return;
    Ext es = measure(_co, supply, 1.5f);
    Ext ep = measure(_co, setpoint, 0.6f);
    int sW = es.maxX - es.minX + 1, pW = ep.maxX - ep.minX + 1;
    int dy = es.maxY - ep.maxY;                                   // nastawa: dolne krawedzie cyfr rowno
    _co.fillSprite(TFT_BLACK);
    int x = kLeftMargin;
    _co.setFont(&fonts::Font7);
    _co.setTextSize(1.5f);
    _co.setTextColor(color, TFT_BLACK);
    _co.drawString(supply, x - es.minX, 0);
    x += sW + kUnitGap;
    drawUnit(_co, Unit::DegC, x, es.minY);
    x += unitWidth(Unit::DegC) + 24;
    _co.setFont(&fonts::Font7);
    _co.setTextSize(0.6f);
    _co.setTextColor(TFT_WHITE, TFT_BLACK);
    _co.drawString(setpoint, x - ep.minX, dy);
    x += pW + 6;
    int topP = ep.minY + dy;
    _co.setTextSize(1);
    _co.drawCircle(x + 3, topP + 3, 3, TFT_LIGHTGREY);            // znak stopnia (maly)
    _co.setFont(kUnitFontSmall);
    _co.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    _co.drawString("C", x + 9, topP - textTop(kUnitFontSmall, "C"));
    _co.pushSprite(kLabelW, kCoY);
  }

  CoLgfx _tft;
  lgfx::LGFX_Sprite _big, _press, _co;
  bool _ok = false, _bigOk = false, _pressOk = false, _coOk = false, _drawn = false;
  uint32_t _lastDraw = 0;
  CoScreen _l;
};
