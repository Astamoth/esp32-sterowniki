#pragma once
// Wyswietlacz ILI9488 480x320 (SPI) przez LovyanGFX (1.1R; od 1.3R ikony statusu w wierszu pieca CO, podzial 1/4 : 3/4): wiersz 1 = temperatura i wilgotnosc z basenu (duze cyfry),
// wiersz 2 = etykieta (1/4) + cisnienie z basenu (3/4, Font7, do lewej), wiersz 3 = etykieta "piec CO" (1/4) + "{zasilanie} C {nastawa} C" (3/4, Font7) oraz cztery ikony statusu nad nastawa (sterownik, Wi-Fi, MQTT, pompa);
// ikony i nastawa wyrownane do prawej do konca linii poziomej.
// Konfiguracja zweryfikowana na plytce (test 3).
// Dotyk XPT2046 (1.6R, #101) na wspolnej magistrali SPI: ekran nastawy (duze cyfry, strzalki w gore i w dol; logika w
// CoSetpointEdit.h, obszary dotyku z CoTouchLayout). Bez kalibracji (same zera) dotyk jest wylaczony.
// Wyswietlacz NIE moze wplywac na sterowanie pompa: rysujemy tylko przy zmianie wartosci (ekran glowny najwyzej co 300 ms),
// a blad inicjalizacji tylko wylacza rysowanie. Nastawe z dotyku zapisuje szkic ta sama sciezka co polecenie z HA.
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include "CoIcons.h"
#include "CoTrend.h"
#include "CoSetpointEdit.h"

class CoLgfx : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9488 _panel;
  lgfx::Bus_SPI _bus;
  lgfx::Touch_XPT2046 _touch;
 public:
  CoLgfx(int sck, int mosi, int miso, int dc, int cs, int rst, int tcs, int tirq) {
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
      cfg.pin_miso = miso;         // wyswietlacz nic nie czyta (readable = false); MISO czyta dotyk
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
    {
      auto cfg = _touch.config();
      cfg.x_min = 0;               // zakresy surowe nadpisuje kalibracja (setTouchCalibrate)
      cfg.x_max = 4095;
      cfg.y_min = 0;
      cfg.y_max = 4095;
      cfg.pin_int = tirq;
      cfg.bus_shared = true;
      cfg.offset_rotation = 0;
      cfg.spi_host = SPI2_HOST;
      cfg.freq = 1000000;          // XPT2046: do ok. 2,5 MHz
      cfg.pin_sclk = sck;
      cfg.pin_mosi = mosi;
      cfg.pin_miso = miso;
      cfg.pin_cs = tcs;
      _touch.config(cfg);
      _panel.setTouch(&_touch);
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
  bool pumpOn = false;         // ikona pompy: zielona = pracuje, biala = stoi
  TrendDir trendDir = TrendDir::Flat;   // kolor cyfr zasilania: czerwony = rosnie, niebieski = spada, bialy = stabilnie/brak trendu
  bool ctrlOk = true;          // ikona sterownika: zielona = OK, czerwona = problem (self-diagnostyka i flagi aplikacyjne)
  bool wifiOk = false;         // ikona Wi-Fi: niebieska = polaczone, czerwona = brak
  bool mqttOk = false;         // ikona MQTT: niebieska = sesja gotowa, czerwona = brak
  bool editing = false;        // #101: ekran nastawy zamiast glownego
  int32_t editTenths = 0;      // wartosc robocza nastawy (0,1 C)
  bool editCanUp = true, editCanDown = true;   // strzalka przygaszona na granicy zakresu
};

class CoDisplay {
 public:
  CoDisplay(int sck, int mosi, int miso, int dc, int cs, int rst, int tcs, int tirq)
      : _tft(sck, mosi, miso, dc, cs, rst, tcs, tirq), _big(&_tft), _press(&_tft), _co(&_tft) {}

  // touchCal: 8 wartosci z calibrateTouch (szkic kalibracji dotyku CO); nullptr albo same zera = dotyk wylaczony.
  void begin(const uint16_t* touchCal = nullptr) {
    _tft.init();
    _tft.setRotation(1);   // poziomo 480x320
    _touchOk = false;
    if (touchCal) {
      for (int i = 0; i < 8; i++) if (touchCal[i]) _touchOk = true;
      if (_touchOk) {
        uint16_t cal[8];
        memcpy(cal, touchCal, sizeof(cal));
        _tft.setTouchCalibrate(cal);
      }
    }
    // Bufory poza ekranem (8 bit): wartosc rysujemy w buforze i wysylamy jednym blokiem (bez mignieca).
    _big.setColorDepth(8);
    _press.setColorDepth(8);
    _co.setColorDepth(8);
    _bigOk = _big.createSprite(kBigW, kBigH) != nullptr;
    _pressOk = _press.createSprite(kValW, kRowH) != nullptr;
    _coOk = _co.createSprite(kValW, kRowH) != nullptr;
    _ok = true;
    _lastDraw = 0;
    _editShown = false;
    drawMainStatic();
  }

  bool touchEnabled() const { return _touchOk; }

  // Jedna probka dotyku (wspolrzedne ekranu po kalibracji). false = brak dotyku albo dotyk wylaczony.
  bool touch(int16_t& x, int16_t& y) {
    if (!_ok || !_touchOk) return false;
    lgfx::touch_point_t tp;
    if (_tft.getTouch(&tp, 1) == 0) return false;
    x = tp.x;
    y = tp.y;
    return true;
  }

  // Kazdy wiersz jest odswiezany tylko, gdy zmienily sie jego dane; najwyzej co 300 ms.
  void update(uint32_t now, const CoScreen& s) {
    if (!_ok) return;
    if (s.editing != _editShown) {   // zmiana ekranu od razu (bez limitu 300 ms)
      _editShown = s.editing;
      if (s.editing) drawEditStatic(); else drawMainStatic();
    }
    if (s.editing) { updateEdit(s); return; }
    if (_drawn && now - _lastDraw < 300) return;
    bool tChanged = !_drawn || s.poolTempValid != _l.poolTempValid || (s.poolTempValid && s.poolTempC != _l.poolTempC);
    bool hChanged = !_drawn || s.poolHumValid != _l.poolHumValid || (s.poolHumValid && s.poolHumPct != _l.poolHumPct);
    bool pChanged = !_drawn || s.pressValid != _l.pressValid || (s.pressValid && s.pressHpa != _l.pressHpa);
    bool cChanged = !_drawn || s.supplyValid != _l.supplyValid || (s.supplyValid && s.supplyTenths != _l.supplyTenths) ||
                    s.setpointTenths != _l.setpointTenths || s.pumpOn != _l.pumpOn ||
                    s.trendDir != _l.trendDir || s.ctrlOk != _l.ctrlOk || s.wifiOk != _l.wifiOk || s.mqttOk != _l.mqttOk;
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
      drawCo(a, b, s);   // temperatura pieca zawsze biala; stan pokazuja ikony
    }
  }

 private:
  enum class Unit : uint8_t { DegC, DegCSmall, Percent, Hpa };   // DegCSmall: czcionka jak "hPa" (wiersz pieca CO)
  struct Ext { int minX, maxX, minY, maxY; };   // obszar zapalonych pikseli (widoczne granice napisu)

  static constexpr int kLeftX = 0, kRightX = 240;                 // dwie polowki ekranu po 240 px (wiersz 1)
  static constexpr int kLabelY = 8;
  static constexpr int kBigY = 30, kBigW = 240, kBigH = 96;
  static constexpr int kLine1Y = 134;
  static constexpr int kLabelW = 120;                             // 1/4 szerokosci: etykieta (do 1.3R 1/3, #49)
  static constexpr int kValW = 480 - kLabelW;                     // 3/4 szerokosci: wartosc
  static constexpr int kRowH = 72;
  static constexpr int kPressY = 146, kPressH = kRowH;
  static constexpr int kLine2Y = 226;
  static constexpr int kCoY = 236, kCoH = kRowH;
  static constexpr int kLeftMargin = 6;                           // wciecie wartosci od lewej krawedzi komorki
  static constexpr int kUnitGap = 10;                             // odstep cyfry - jednostka
  static constexpr int kLineX = 20, kLineW = 440;                 // linie poziome: od x=20 do x=460
  static constexpr int kRightEdge = kLineX + kLineW - kLabelW;    // prawa krawedz tresci w sprite'ie wiersza pieca (= koniec linii)
  // Ikony statusu (#49): rzad 4 ikon w prawym gornym rogu wiersza pieca, prawa krawedz rowno z koncem linii.
  // Rozmiar ikony kIconPx (28 px) pochodzi z CoIcons.h (tools/mdi_icons.py, SIZE).
  static constexpr int kIconGap = 4, kIconTop = 0;
  static constexpr int kIconX = kRightEdge - (4 * kIconPx + 3 * kIconGap);
  static constexpr int kSetpointGap = 6;                          // odstep cyfry nastawy - znak stopnia
  // Ekran nastawy (#101): cyfry w buforze _big (kBigW x kBigH) Font7 x2 ("40.0" ok. 215 px), przed strzalkami (x od 350).
  static constexpr int kEditCenterX = CoTouchLayout::kEditUp.x / 2;   // srodek pola na lewo od strzalek
  static constexpr int kEditY = 112, kEditLabelY = 70, kEditHintY = 236;
  static constexpr float kEditSize = 2.0f;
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
    if (u == Unit::DegCSmall) { _tft.setFont(kUnitFontSmall); return 9 + _tft.textWidth("C"); }
    _tft.setFont(kUnitFont);
    return u == Unit::Percent ? _tft.textWidth("%") : 14 + _tft.textWidth("C");
  }
  template <typename Gfx>   // bufor (LGFX_Sprite) albo ekran (ekran nastawy)
  void drawUnit(Gfx& spr, Unit u, int x, int topY) {
    spr.setTextSize(1);
    spr.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
    if (u == Unit::Hpa) {
      spr.setFont(kUnitFontSmall);
      spr.drawString("hPa", x, topY - textTop(kUnitFontSmall, "hPa"));
    } else if (u == Unit::Percent) {
      spr.setFont(kUnitFont);
      spr.drawString("%", x, topY - textTop(kUnitFont, "%"));
    } else if (u == Unit::DegCSmall) {
      spr.setFont(kUnitFontSmall);
      spr.drawCircle(x + 3, topY + 3, 3, TFT_LIGHTGREY);                       // znak stopnia (maly)
      spr.drawString("C", x + 9, topY - textTop(kUnitFontSmall, "C"));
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

  // Wiersz pieca CO: zasilanie (Font7 1.5, kolor wg trendu) + jednostka do lewej; nastawa (Font7 0.6, biala) + jednostka
  // wyrownana do prawej do konca linii (kRightEdge), dolne krawedzie cyfr rowno z zasilaniem. Wczesniej nastawa szla
  // za zasilaniem i przy dwoch cyfrach zasilania jej "C" wychodzilo poza ekran (#49).
  void drawCo(const char* supply, const char* setpoint, const CoScreen& st) {
    if (!_coOk) return;
    Ext es = measure(_co, supply, 1.5f);
    Ext ep = measure(_co, setpoint, 0.6f);
    int sW = es.maxX - es.minX + 1, pW = ep.maxX - ep.minX + 1;
    Ext er = measure(_co, "8", 1.5f);                             // wzorcowa cyfra: polozenie nastawy nie zalezy od tekstu zasilania
    int dy = er.maxY - ep.maxY;                                   // nastawa: dolna krawedz rowno z dolem cyfr zasilania
    // (przy "--.-" dolna krawedz napisu to kropka; wczesniej nastawa podnosila sie wtedy pod ikony)
    _co.fillSprite(TFT_BLACK);
    int x = kLeftMargin;
    _co.setFont(&fonts::Font7);
    _co.setTextSize(1.5f);
    uint16_t supplyColor = TFT_WHITE;   // trend (#52): czerwony = rosnie, jasny niebieski = spada (czytelny na czarnym tle)
    if (st.trendDir == TrendDir::Rising) supplyColor = rgb565(255, 70, 60);
    else if (st.trendDir == TrendDir::Falling) supplyColor = rgb565(80, 170, 255);
    _co.setTextColor(supplyColor, TFT_BLACK);
    _co.drawString(supply, x - es.minX, 0);
    x += sW + kUnitGap;
    drawUnit(_co, Unit::DegCSmall, x, es.minY);   // jak "hPa" w wierszu wyzej (#49)
    x = kRightEdge - unitWidth(Unit::DegCSmall) - kSetpointGap - pW;
    _co.setFont(&fonts::Font7);
    _co.setTextSize(0.6f);
    _co.setTextColor(TFT_WHITE, TFT_BLACK);
    _co.drawString(setpoint, x - ep.minX, dy);
    x += pW + kSetpointGap;
    drawUnit(_co, Unit::DegCSmall, x, ep.minY + dy);
    drawStatusIcons(st);
    _co.pushSprite(kLabelW, kCoY);
  }

  // Ikony statusu (ticket #49): w prawym gornym rogu pola cyfr wiersza pieca CO, od lewej: sterownik, Wi-Fi, MQTT, pompa.
  // Maska alfa (MDI) mieszana z kolorem stanu na czarnym tle. Rozmiar i polozenie: kIconPx (CoIcons.h), kIconGap, kIconX, kIconTop.
  static uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }

  void drawStatusIcons(const CoScreen& st) {
    const uint16_t kBlue = rgb565(46, 139, 255);
    const uint16_t kRed = TFT_RED, kGreen = TFT_GREEN, kWhite = TFT_WHITE;
    const uint8_t* icons[4] = { kIcon_ctrl, kIcon_wifi, kIcon_mqtt, kIcon_pump };
    const uint16_t colors[4] = {
      st.ctrlOk ? kGreen : kRed,
      st.wifiOk ? kBlue : kRed,
      st.mqttOk ? kBlue : kRed,
      st.pumpOn ? kGreen : kWhite };
    for (int i = 0; i < 4; i++) drawIcon(icons[i], kIconX + i * (kIconPx + kIconGap), kIconTop, colors[i]);
  }

  void drawIcon(const uint8_t* mask, int x, int y, uint16_t color) {
    const uint8_t r = (color >> 11) & 0x1F, g = (color >> 5) & 0x3F, b = color & 0x1F;   // RGB565
    const uint8_t R = (r << 3) | (r >> 2), G = (g << 2) | (g >> 4), B = (b << 3) | (b >> 2);
    for (int py = 0; py < kIconPx; py++) {
      for (int px = 0; px < kIconPx; px++) {
        uint8_t a = pgm_read_byte(&mask[py * kIconPx + px]);
        if (a == 0) continue;
        _co.drawPixel(x + px, y + py, rgb565((uint8_t)((R * a) / 255), (uint8_t)((G * a) / 255), (uint8_t)((B * a) / 255)));
      }
    }
  }

  // Ekran glowny: tlo, etykiety i linie; wartosci dorysuje update() (_drawn = false wymusza wszystkie wiersze).
  void drawMainStatic() {
    _tft.fillScreen(TFT_BLACK);
    _tft.setTextSize(1);
    _tft.setFont(kLabelFont);
    // Etykiety (mala czcionka). Polskie znaki: czcionka ich nie ma, wiec akcent rysujemy sami ('~' = s z kreska, '^' = c z kreska).
    drawLabel(kLeftX + kBigW / 2, kLabelY, "temperatura", true);
    drawLabel(kRightX + kBigW / 2, kLabelY, "wilgotno~^", true);
    drawLabel(20, kPressY + kPressH / 2 - _tft.fontHeight() / 2, "ci~nienie", false);
    drawLabel(20, kCoY + kCoH / 2 - _tft.fontHeight() / 2, "piec CO", false);
    _tft.drawFastHLine(kLineX, kLine1Y, kLineW, TFT_DARKGREY);
    _tft.drawFastHLine(kLineX, kLine2Y, kLineW, TFT_DARKGREY);
    _drawn = false;
  }

  // Ekran nastawy (#101): po lewej nastawa duzymi cyframi (bufor _big, cyfry Font7 maja stala szerokosc, a nastawa
  // zawsze ma postac "dd.d"), po prawej strzalki z CoTouchLayout. Jednostka rysowana raz, cyfry i strzalki przy zmianie.
  // Grupa "cyfry + jednostka" wysrodkowana w polu na lewo od strzalek (kEditCenterX); szerokosc z wzorca "88.8", wiec
  // polozenie nie zalezy od wartosci; cyfry wyrownane do prawej tuz przed jednostka. Napisy do lewej, rowno z widoczna
  // lewa krawedzia cyfr wzorca (wariant B, decyzja wlasciciela 30.12.2026).
  void drawEditStatic() {
    _tft.fillScreen(TFT_BLACK);
    int top = 0, refW = kBigW - 4;
    if (_bigOk) {
      Ext r = measure(_big, "88.8", kEditSize);
      top = r.minY;
      refW = r.maxX - r.minX + 1;
    }
    int digitsRight = kEditCenterX - (refW + kUnitGap + unitWidth(Unit::DegC)) / 2 + refW;   // za ostatnia cyfra
    _editX = digitsRight - (kBigW - 4);
    if (_editX < 0) _editX = 0;
    int digitsLeft = _editX + (kBigW - 4) - refW + 1;   // widoczna lewa krawedz cyfr wzorca
    drawLabel(digitsLeft, kEditLabelY, "nastawa pieca CO", false);
    drawLabel(digitsLeft, kEditHintY, "zapis automatyczny", false);
    drawUnit(_tft, Unit::DegC, _editX + kBigW + kUnitGap, kEditY + top);
    _editDrawn = false;
  }

  void updateEdit(const CoScreen& s) {
    if (_editDrawn && s.editTenths == _e.editTenths && s.editCanUp == _e.editCanUp && s.editCanDown == _e.editCanDown) return;
    bool arrows = !_editDrawn || s.editCanUp != _e.editCanUp || s.editCanDown != _e.editCanDown;   // strzalki tylko przy zmianie (bez migania)
    _editDrawn = true;
    _e = s;
    if (_bigOk) {
      char b[12];
      tenthsText(b, sizeof(b), true, s.editTenths);
      Ext e = measure(_big, b, kEditSize);
      _big.fillSprite(TFT_BLACK);
      _big.setFont(&fonts::Font7);
      _big.setTextSize(kEditSize);
      _big.setTextColor(TFT_WHITE, TFT_BLACK);
      _big.drawString(b, kBigW - 4 - e.maxX, 0);   // do prawej: cyfry tuz przed jednostka
      _big.pushSprite(_editX, kEditY);
    }
    if (!arrows) return;
    drawArrow(CoTouchLayout::kEditUp, true, s.editCanUp);
    drawArrow(CoTouchLayout::kEditDown, false, s.editCanDown);
  }

  void drawArrow(const CoRect& r, bool up, bool enabled) {
    uint16_t c = enabled ? TFT_WHITE : TFT_DARKGREY;
    _tft.fillRect(r.x, r.y, r.w, r.h, TFT_BLACK);
    _tft.drawRoundRect(r.x, r.y, r.w, r.h, 12, c);
    _tft.drawRoundRect(r.x + 1, r.y + 1, r.w - 2, r.h - 2, 11, c);
    int cx = r.x + r.w / 2, cy = r.y + r.h / 2, hw = r.w / 3, hh = r.h / 4;
    if (up) _tft.fillTriangle(cx, cy - hh, cx - hw, cy + hh, cx + hw, cy + hh, c);
    else _tft.fillTriangle(cx, cy + hh, cx - hw, cy - hh, cx + hw, cy - hh, c);
  }

  CoLgfx _tft;
  lgfx::LGFX_Sprite _big, _press, _co;
  bool _ok = false, _bigOk = false, _pressOk = false, _coOk = false, _drawn = false;
  bool _touchOk = false, _editShown = false, _editDrawn = false;
  int _editX = 0;                 // lewa krawedz bufora cyfr na ekranie nastawy (z drawEditStatic)
  uint32_t _lastDraw = 0;
  CoScreen _l, _e;
};
