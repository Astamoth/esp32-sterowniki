// Testy CoSetpointEdit.h (ticket #101): ekran zmiany nastawy z dotyku (krok, zakres, autopowtarzanie, zapis po 10 s,
// budzenie przy wygaszonym ekranie, odpornosc na zaklocenia i zawieszony nacisk, przepelnienie millis()).
#include <cstdio>
#include <vector>
#include "CoSetpointEdit.h"
static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("  FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

static const int16_t SP_X = 400, SP_Y = 280;     // ekran glowny: nastawa
static const int16_t UP_X = 410, UP_Y = 80;      // ekran nastawy: strzalka w gore
static const int16_t DN_X = 410, DN_Y = 230;     // strzalka w dol
static const int16_t OUT_X = 100, OUT_Y = 100;   // poza obszarami

struct Rig {
  SetpointEdit e;
  uint32_t t;
  int32_t setpoint = 300;
  bool backlight = true;
  std::vector<CoEditEvent> ev;
  explicit Rig(uint32_t start = 1000) : t(start) {   // parametry jak stale szkicu CO 1.6R
    e.stepTenths = 5; e.minTenths = 200; e.maxTenths = 400; e.timeoutMs = 10000UL;
    e.repeatDelayMs = 600UL; e.repeatMs = 250UL; e.stuckMs = 20000UL; e.pressSamples = 3; e.releaseSamples = 3;
  }
  // probki co 10 ms przez ms milisekund
  void run(uint32_t ms, bool touched, int16_t x = 0, int16_t y = 0) {
    for (uint32_t i = 0; i < ms; i += 10) {
      CoEditEvent r = e.update(t, touched, x, y, backlight, setpoint);
      if (r != CoEditEvent::None) ev.push_back(r);
      t += 10;
    }
  }
  void tap(int16_t x, int16_t y) { run(100, true, x, y); run(100, false); }
  int count(CoEditEvent k) const { int n = 0; for (auto x : ev) n += x == k; return n; }
};

int main() {
  {                                                                          // obszary dotyku
    CHECK(SetpointEdit::zoneAt(false, SP_X, SP_Y) == CoTouchZone::Setpoint);
    CHECK(SetpointEdit::zoneAt(false, OUT_X, OUT_Y) == CoTouchZone::None);
    CHECK(SetpointEdit::zoneAt(false, UP_X, UP_Y) == CoTouchZone::None);     // na ekranie glownym strzalek nie ma
    CHECK(SetpointEdit::zoneAt(true, UP_X, UP_Y) == CoTouchZone::Up);
    CHECK(SetpointEdit::zoneAt(true, DN_X, DN_Y) == CoTouchZone::Down);
    CHECK(SetpointEdit::zoneAt(true, SP_X, 310) == CoTouchZone::None);         // pod strzalkami
    CHECK(SetpointEdit::zoneAt(true, 479, 319) == CoTouchZone::None); }
  { Rig r;                                                                   // podstawowy przebieg: otwarcie, +0,5, zapis po 10 s
    r.tap(SP_X, SP_Y);
    CHECK(r.e.editing() && r.e.value() == 300 && r.count(CoEditEvent::Opened) == 1);
    r.tap(UP_X, UP_Y);
    CHECK(r.e.value() == 305 && r.count(CoEditEvent::Changed) == 1);
    r.tap(UP_X, UP_Y);
    CHECK(r.e.value() == 310);
    CHECK(r.setpoint == 300);                                                // wartosc robocza nie zmienia nastawy
    r.run(9500, false);
    CHECK(r.e.editing() && r.count(CoEditEvent::Commit) == 0);               // < 10 s od ostatniego dotyku
    r.run(600, false);
    CHECK(!r.e.editing() && r.count(CoEditEvent::Commit) == 1 && r.e.value() == 310); }
  { Rig r;                                                                   // krok w dol i granica dolna
    r.setpoint = 210;
    r.tap(SP_X, SP_Y);
    r.tap(DN_X, DN_Y); CHECK(r.e.value() == 205 && r.e.canDown());
    r.tap(DN_X, DN_Y); CHECK(r.e.value() == 200 && !r.e.canDown());
    r.tap(DN_X, DN_Y); CHECK(r.e.value() == 200 && r.count(CoEditEvent::Changed) == 2);
    r.run(11000, false); CHECK(r.count(CoEditEvent::Commit) == 1 && r.e.value() == 200); }
  { Rig r;                                                                   // granica gorna, nastawa spoza zakresu przycieta
    r.setpoint = 450;
    r.tap(SP_X, SP_Y); CHECK(r.e.value() == 400 && !r.e.canUp());
    r.tap(UP_X, UP_Y); CHECK(r.e.value() == 400 && r.count(CoEditEvent::Changed) == 0); }
  { Rig r;                                                                   // inny krok (parametr szkicu)
    r.e.stepTenths = 10;
    r.tap(SP_X, SP_Y); r.tap(UP_X, UP_Y); CHECK(r.e.value() == 310); }
  { Rig r;                                                                   // bez zmiany: zamkniecie bez zapisu
    r.tap(SP_X, SP_Y); r.run(11000, false);
    CHECK(!r.e.editing() && r.count(CoEditEvent::Closed) == 1 && r.count(CoEditEvent::Commit) == 0); }
  { Rig r;                                                                   // w gore i z powrotem: bez zapisu
    r.tap(SP_X, SP_Y); r.tap(UP_X, UP_Y); r.tap(DN_X, DN_Y); r.run(11000, false);
    CHECK(r.count(CoEditEvent::Closed) == 1 && r.count(CoEditEvent::Commit) == 0); }
  { Rig r;                                                                   // zmiana z HA w trakcie edycji: zapis z ekranu wygrywa
    r.tap(SP_X, SP_Y); r.tap(UP_X, UP_Y);
    r.setpoint = 250; r.run(11000, false);
    CHECK(r.count(CoEditEvent::Commit) == 1 && r.e.value() == 305); }
  { Rig r;                                                                   // zmiana z HA, uzytkownik nic nie zmienil: bez zapisu
    r.tap(SP_X, SP_Y); r.setpoint = 250; r.run(11000, false);
    CHECK(r.count(CoEditEvent::Commit) == 0 && r.count(CoEditEvent::Closed) == 1); }
  { Rig r;                                                                   // dotyk poza strzalkami przedluza edycje
    r.tap(SP_X, SP_Y); r.tap(UP_X, UP_Y);
    r.run(8000, false); r.tap(OUT_X, OUT_Y); r.run(8000, false);
    CHECK(r.e.editing() && r.e.value() == 305);
    r.run(3000, false); CHECK(!r.e.editing() && r.count(CoEditEvent::Commit) == 1); }
  { Rig r;                                                                   // ekran glowny: dotyk poza nastawa nic nie robi
    r.tap(OUT_X, OUT_Y); r.tap(UP_X, UP_Y);
    CHECK(!r.e.editing() && r.ev.empty()); }
  { Rig r;                                                                   // nacisk otwierajacy nie zmienia wartosci (nawet przytrzymany)
    r.run(3000, true, SP_X, SP_Y); r.run(100, false);
    CHECK(r.e.editing() && r.e.value() == 300 && r.count(CoEditEvent::Changed) == 0); }
  { Rig r;                                                                   // przytrzymanie otwierajacego nacisku przedluza edycje
    r.run(12000, true, SP_X, SP_Y); r.run(100, false);
    CHECK(r.e.editing()); r.run(10000, false); CHECK(!r.e.editing()); }
  { Rig r;                                                                   // autopowtarzanie: pierwsze po 600 ms, potem co 250 ms
    r.tap(SP_X, SP_Y);
    r.run(610, true, UP_X, UP_Y); CHECK(r.e.value() == 305);                 // nacisk od 3. probki (20 ms): tylko krok przy nacisku
    r.run(20, true, UP_X, UP_Y); CHECK(r.e.value() == 310);                  // 600 ms od nacisku
    r.run(240, true, UP_X, UP_Y); CHECK(r.e.value() == 310);
    r.run(20, true, UP_X, UP_Y); CHECK(r.e.value() == 315);                  // +250 ms
    r.run(500, true, UP_X, UP_Y); CHECK(r.e.value() == 325);
    r.run(100, false);
    r.run(10000, true, UP_X, UP_Y); CHECK(r.e.value() == 400);              // do granicy, dalej stoi
    r.run(100, false); r.run(11000, false); CHECK(r.count(CoEditEvent::Commit) == 1 && r.e.value() == 400); }
  { Rig r;                                                                   // zaklocenia: pojedyncze probki nie sa naciskiem
    for (int i = 0; i < 200; i++) { r.run(20, true, SP_X, SP_Y); r.run(30, false); }
    CHECK(!r.e.editing() && r.ev.empty());
    r.tap(SP_X, SP_Y);
    for (int i = 0; i < 200; i++) { r.run(20, true, UP_X, UP_Y); r.run(30, false); }
    CHECK(r.e.value() == 300 && r.count(CoEditEvent::Changed) == 0); }
  { Rig r;                                                                   // krotki zanik probek w trakcie nacisku: jeden krok
    r.tap(SP_X, SP_Y);
    r.run(100, true, UP_X, UP_Y); r.run(20, false); r.run(100, true, UP_X, UP_Y); r.run(100, false);
    CHECK(r.e.value() == 305 && r.count(CoEditEvent::Changed) == 1); }
  { Rig r;                                                                   // wygaszony ekran: dotyk tylko budzi
    r.backlight = false;
    r.run(100, true, SP_X, SP_Y);
    r.backlight = true;                                                      // szkic zapala podswietlenie w trakcie nacisku
    r.run(2000, true, SP_X, SP_Y); r.run(100, false);
    CHECK(!r.e.editing() && r.count(CoEditEvent::Wake) == 1 && r.count(CoEditEvent::Opened) == 0);
    r.tap(SP_X, SP_Y); CHECK(r.e.editing()); }                               // kolejny dotyk juz dziala
  { Rig r;                                                                   // zawieszony nacisk: edycja bez zapisu, ignorowany do puszczenia
    r.tap(SP_X, SP_Y); r.tap(UP_X, UP_Y);
    r.run(25000, true, UP_X, UP_Y);
    CHECK(!r.e.editing() && r.count(CoEditEvent::Stuck) == 1 && r.count(CoEditEvent::Commit) == 0);
    CHECK(r.e.pressed() && !r.e.activePress());                              // #102 U-1: zawieszony nacisk nie jest obecnoscia
    r.run(60000, true, SP_X, SP_Y);
    CHECK(!r.e.editing() && r.count(CoEditEvent::Stuck) == 1 && !r.e.activePress());
    r.run(100, false); r.tap(SP_X, SP_Y); CHECK(r.e.editing() && r.e.value() == 300); }
  { Rig r;                                                                   // #102 U-2: dlugi nacisk na ekranie glownym bez zdarzenia
    r.run(100, true, SP_X, 10);                                              // poza nastawa (np. oparta dlon)
    CHECK(r.e.activePress());
    r.run(30000, true, SP_X, 10);
    CHECK(r.ev.empty() && !r.e.editing() && !r.e.activePress());
    r.run(100, false); r.tap(SP_X, SP_Y); CHECK(r.e.editing()); }
  { Rig r(0xFFFFFF00UL);                                                     // przepelnienie millis()
    r.tap(SP_X, SP_Y); r.tap(UP_X, UP_Y);
    r.run(5000, false); CHECK(r.e.editing());
    r.run(5000, false); CHECK(!r.e.editing() && r.count(CoEditEvent::Commit) == 1); }
  { Rig r(0xFFFFFE00UL);                                                     // autopowtarzanie przez przelom millis()
    r.tap(SP_X, SP_Y);
    r.run(1400, true, UP_X, UP_Y); CHECK(r.e.value() == 325); }   // krok + powtorzenia po 600, 850, 1100, 1350 ms
  printf("PASS %d FAIL %d\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
