// Testy CoTrend.h (ticket #52): trend temperatury zasilania i histereza koloru.
#include <cstdio>
#include <cmath>
#include <cstdlib>
#include "CoTrend.h"

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("  FAIL line %d: %s\n", __LINE__, #cond); } } while (0)
static bool near(float a, float b, float tol) { return fabsf(a - b) <= tol; }

// Dodaje liniowy przebieg: temperatura startowa t0, nachylenie slope (C/min), co 5 s przez dur_s sekund; zwraca czas koncowy.
static uint32_t feed(TrendCalc& tc, uint32_t start, float t0, float slopePerMin, int dur_s, float noise = 0.0f) {
  uint32_t t = start;
  for (int s = 0; s <= dur_s; s += 5) {
    float n = noise ? noise * ((rand() % 2001) / 1000.0f - 1.0f) : 0.0f;
    tc.addSample(t, t0 + slopePerMin * (s / 60.0f) + n);
    t += 5000;
  }
  return t - 5000;
}

static void testTrend() {
  printf("[test] TrendCalc\n");
  { TrendCalc tc; CHECK(!tc.valid() && tc.perMin() == 0.0f);
    feed(tc, 1000, 50.0f, 1.0f, 120);                // 2 min: za krotko
    CHECK(!tc.valid());
    feed(tc, 200000, 50.0f, 1.0f, 200);              // luka > 45 s czysci bufor; nowe 200 s
    CHECK(tc.valid());                               // >= 180 s i >= 36 probek
  }
  { TrendCalc tc; feed(tc, 5000, 50.0f, 1.0f, 300);
    CHECK(tc.valid() && near(tc.perMin(), 1.0f, 0.005f)); }       // wzrost 1 C/min
  { TrendCalc tc; feed(tc, 5000, 70.0f, -0.5f, 300);
    CHECK(tc.valid() && near(tc.perMin(), -0.5f, 0.005f)); }      // spadek
  { TrendCalc tc; feed(tc, 5000, 60.0f, 0.0f, 300);
    CHECK(tc.valid() && near(tc.perMin(), 0.0f, 0.001f)); }       // plasko
  { TrendCalc tc; srand(1); feed(tc, 5000, 60.0f, 0.0f, 300, 0.06f);   // szum +-0,06 C (ok. 1 LSB DS18B20)
    CHECK(tc.valid() && fabsf(tc.perMin()) < 0.05f); }            // szum nie przekracza progu 0,07
  { TrendCalc tc; srand(2); feed(tc, 5000, 55.0f, 0.3f, 300, 0.06f);
    CHECK(tc.valid() && near(tc.perMin(), 0.3f, 0.05f)); }
  // zmiana nachylenia: okno 5 min "zapomina" stare probki
  { TrendCalc tc; uint32_t t = feed(tc, 5000, 40.0f, 1.0f, 300);          // 40 -> 45
    uint32_t t2 = feed(tc, t + 5000, 45.0f, -1.0f, 330);                  // potem spadek
    (void)t2; CHECK(tc.valid() && near(tc.perMin(), -1.0f, 0.02f)); }
  // luka miedzy probkami > 45 s zeruje bufor
  { TrendCalc tc; uint32_t t = feed(tc, 5000, 50.0f, 1.0f, 300);
    CHECK(tc.valid());
    tc.addSample(t + 60000, 55.0f); CHECK(!tc.valid() && tc.samples() == 1); }
  // reset (np. awaria czujnika)
  { TrendCalc tc; feed(tc, 5000, 50.0f, 1.0f, 300); tc.reset(); CHECK(!tc.valid() && tc.samples() == 0); }
  // przepelnienie millis()
  { TrendCalc tc; feed(tc, 0xFFFFFFFFUL - 100000UL, 50.0f, 1.0f, 300);
    CHECK(tc.valid() && near(tc.perMin(), 1.0f, 0.005f)); }
  // bufor ograniczony do kMaxSamples (probkowanie co 4 s = 75 probek w oknie; span 252 s >= 180 s)
  { TrendCalc tc; uint32_t t = 0; for (int i = 0; i < 200; i++) { tc.addSample(t, 50.0f + 0.5f * (t / 60000.0f)); t += 4000; }   // 75 probek/5 min > bufor 64
    CHECK(tc.valid() && tc.samples() <= TrendCalc::kMaxSamples && near(tc.perMin(), 0.5f, 0.01f)); }
}

static void testHysteresis() {
  printf("[test] TrendHysteresis\n");
  TrendHysteresis h;
  CHECK(h.update(false, 5.0f) == TrendDir::Flat);                   // brak trendu = bialy
  CHECK(h.update(true, 0.10f) == TrendDir::Flat);                   // dokladnie 0,10: nie wlacza (> 0,10)
  CHECK(h.update(true, 0.11f) == TrendDir::Rising);
  CHECK(h.update(true, 0.09f) == TrendDir::Rising);                 // histereza: nadal czerwony
  CHECK(h.update(true, 0.071f) == TrendDir::Rising);
  CHECK(h.update(true, 0.069f) == TrendDir::Flat);                  // ponizej 0,07: bialy
  CHECK(h.update(true, -0.11f) == TrendDir::Falling);
  CHECK(h.update(true, -0.08f) == TrendDir::Falling);
  CHECK(h.update(true, -0.06f) == TrendDir::Flat);
  CHECK(h.update(true, 0.2f) == TrendDir::Rising);
  CHECK(h.update(true, -0.2f) == TrendDir::Falling);                // szybka zmiana kierunku bez przystanku na bialym
  CHECK(h.update(false, -0.2f) == TrendDir::Flat);                  // utrata waznosci
  // oscylacja wokol progu nie migocze
  h = TrendHysteresis(); int changes = 0; TrendDir prev = TrendDir::Flat;
  for (int i = 0; i < 100; i++) { float t = 0.09f + 0.02f * ((i % 2) ? 1 : -1) * 0.5f; TrendDir d = h.update(true, t); if (d != prev) changes++; prev = d; }
  CHECK(changes == 0);                                              // 0,08..0,10 nigdy nie przekracza progu wlaczenia
}

int main() {
  testTrend(); testHysteresis();
  printf("PASS %d FAIL %d\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
