// Testy logiki pomiaru poziomu szamba (firmware/esp32_szambo_controller/SzamboLevel.h) na komputerze.
// g++ -std=c++17 -Wall -Wextra -I firmware/esp32_szambo_controller tests/szambo_level/test_SzamboLevel.cpp -o /tmp/t && /tmp/t
#include "SzamboLevel.h"
#include <cstdio>
#include <cmath>
#include <cstring>

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); fails++; } } while (0)
static bool near(float a, float b, float eps = 0.05f) { return std::fabs(a - b) <= eps; }

int main() {
  SzFilterParams p;   // 20..300 cm, pas 3 cm, min 8 probek

  // czas echa -> cm: 5831 us ~ 100 cm przy 343 m/s
  CHECK(near(szEchoToCm(5831), 100.0f, 0.1f));
  CHECK(szEchoToCm(0) < 0);

  // 15 dobrych probek z szumem +-1 cm -> srednia
  {
    float s[15];
    for (int i = 0; i < 15; i++) s[i] = 100.0f + ((i % 3) - 1);
    SzBlockResult r = szFilterBlock(s, 15, p);
    CHECK(r.ok());
    CHECK(near(r.distanceCm, 100.0f));
    CHECK(r.echoes == 15 && r.inRange == 15 && r.good == 15);
  }
  // pojedyncze odbicia od scian (krotkie) i braki echa sa odrzucane
  {
    float s[15] = {100, 101, 99, 35, -1, 100, 100, 250, 101, -1, 99, 100, 36, 100, 100};
    SzBlockResult r = szFilterBlock(s, 15, p);
    CHECK(r.ok());
    CHECK(near(r.distanceCm, 100.0f, 0.2f));
    CHECK(r.echoes == 13);
    CHECK(r.good == 10);
  }
  // za malo ech -> BRAK_ECHA
  {
    float s[15];
    for (int i = 0; i < 15; i++) s[i] = (i < 5) ? 100.0f : -1.0f;
    SzBlockResult r = szFilterBlock(s, 15, p);
    CHECK(r.status == SzStatus::NoEcho);
    CHECK(strcmp(szStatusText(r.status), "BRAK_ECHA") == 0);
  }
  // echo jest, ale w martwej strefie -> POZA_ZAKRESEM
  {
    float s[15];
    for (int i = 0; i < 15; i++) s[i] = 15.0f;
    SzBlockResult r = szFilterBlock(s, 15, p);
    CHECK(r.status == SzStatus::OutOfRange);
  }
  // duzy rozrzut -> ROZRZUT
  {
    float s[15];
    for (int i = 0; i < 15; i++) s[i] = 40.0f + 10.0f * i;
    SzBlockResult r = szFilterBlock(s, 15, p);
    CHECK(r.status == SzStatus::Spread);
  }
  // parzysta liczba probek: mediana ze srodkowej pary
  {
    float s[8] = {50, 51, 52, 53, 50, 51, 52, 53};
    SzBlockResult r = szFilterBlock(s, 8, p);
    CHECK(r.ok());
    CHECK(near(r.distanceCm, 51.5f));
  }

  // przeliczenie (domyslne ustawienia): glowica 145 cm nad dnem, 100 % = 120 cm, 10000 L (glowica 25 cm nad maksimum)
  SzTank t;
  {
    SzLevel l = szLevelFromDistance(145.0f, t);   // dno
    CHECK(near(l.levelCm, 0) && near(l.percent, 0) && near(l.volumeM3, 0));
    l = szLevelFromDistance(25.0f, t);            // pelny
    CHECK(near(l.levelCm, 120) && near(l.percent, 100) && near(l.volumeM3, 10));
    l = szLevelFromDistance(85.0f, t);            // polowa
    CHECK(near(l.percent, 50) && near(l.volumeM3, 5));
    l = szLevelFromDistance(160.0f, t);           // ponizej dna -> 0
    CHECK(near(l.levelCm, 0) && near(l.percent, 0));
    l = szLevelFromDistance(13.0f, t);            // ponad maksimum: bez obcinania od gory
    CHECK(near(l.percent, 110) && near(l.volumeM3, 11));
  }

  // inna geometria z HA (#90): dno 180 cm, 100 % = 150 cm, 6000 L
  {
    SzTank g; g.bottomCm = 180; g.fullCm = 150; g.capacityL = 6000;
    SzLevel l = szLevelFromDistance(105.0f, g);   // 75 cm cieczy = polowa
    CHECK(near(l.levelCm, 75) && near(l.percent, 50) && near(l.volumeM3, 3));
    l = szLevelFromDistance(30.0f, g);            // pelny
    CHECK(near(l.percent, 100) && near(l.volumeM3, 6));
  }

  // uklad pol geometrii (#90): glowica co najmniej 20 cm (martwa strefa) nad poziomem 100 %
  {
    CHECK(szGeometryValid(145, 120, 20));
    CHECK(szGeometryValid(140, 120, 20));    // dokladnie 20 cm: filtr przyjmuje odczyt rowny granicy
    CHECK(!szGeometryValid(139, 120, 20));
    CHECK(!szGeometryValid(100, 120, 20));   // 100 % wyzej niz glowica
    CHECK(!szGeometryValid(145, 0, 20));
  }

  // harmonogram po zmianie interwalu (#90)
  {
    const uint32_t H = 3600000UL, M = 60000UL;
    CHECK(szNextBlockAt(1000, H, 1000 + 10 * M) == 1000 + H);           // dluzszy/rowny: od konca ostatniego bloku
    CHECK(szNextBlockAt(1000, 15 * M, 1000 + 10 * M) == 1000 + 15 * M); // krotszy, jeszcze nie minal
    CHECK(szNextBlockAt(1000, 15 * M, 1000 + 40 * M) == 1000 + 40 * M); // krotszy i juz minal: od razu
    uint32_t last = 4294967295UL - 5 * M;                                // przez przepelnienie millis()
    CHECK(szNextBlockAt(last, 15 * M, last + 10 * M) == last + 15 * M);
    CHECK(szNextBlockAt(last, 15 * M, last + 20 * M) == last + 20 * M);
  }

  // licznik bledow: flaga po 6 kolejnych blednych blokach, gasnie po pierwszym dobrym
  {
    SzFailCounter c;
    for (int i = 0; i < 5; i++) CHECK(!c.update(false));
    CHECK(!c.failed());
    CHECK(c.update(false));
    CHECK(c.failed());
    CHECK(!c.update(false));
    CHECK(c.update(true));
    CHECK(!c.failed() && c.consecutive == 0);
    // dobry blok w srodku serii zeruje licznik
    for (int i = 0; i < 5; i++) c.update(false);
    c.update(true);
    for (int i = 0; i < 5; i++) c.update(false);
    CHECK(!c.failed());
  }

  if (fails) { printf("%d bledow\n", fails); return 1; }
  printf("SzamboLevel OK\n");
  return 0;
}
