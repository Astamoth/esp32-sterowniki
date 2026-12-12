// Testy PoolSolarLogic.h (ticket #57): start od naslonecznienia, przeplukanie, kontynuacja od dT, blokada, tryby.
#include <cstdio>
#include "PoolSolarLogic.h"

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("  FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

static const uint32_t S = 1000UL, MIN = 60000UL;

static SolarInput in(bool havePv, int wm2, bool haveDt = true, int dt = 20) {
  SolarInput i; i.havePv = havePv; i.wm2 = wm2; i.haveDt = haveDt; i.dtTenths = dt; return i;
}

// Podaje to samo wejscie co 15 s przez dur ms; zwraca czas koncowy.
static uint32_t run(PoolSolarLogic& l, uint32_t t, uint32_t dur, const SolarInput& i) {
  uint32_t end = t + dur;
  while (t < end) { t += 15 * S; l.update(t, i); }
  return t;
}

static void testSunStart() {
  printf("[test] start od slonca\n");
  SolarParams p; PoolSolarLogic l; uint32_t t = 1000;
  l.begin(p, false, t);
  CHECK(l.state() == SolarState::Wait && !l.pumpOn());
  t = run(l, t, 90 * S, in(true, 350));                 // za krotko (< 2 min)
  CHECK(!l.pumpOn() && !l.sun());
  t = run(l, t, 15 * S, in(true, 250));                 // spadek ponizej progu przerywa potwierdzenie
  t = run(l, t, 105 * S, in(true, 350));
  CHECK(!l.pumpOn());
  t = run(l, t, 30 * S, in(true, 350));                 // razem >= 2 min ciagle
  CHECK(l.sun() && l.pumpOn() && l.state() == SolarState::Flush);
}

static void testSunHysteresis() {
  printf("[test] histereza slonca\n");
  SolarParams p; PoolSolarLogic l; uint32_t t = 0;
  l.begin(p, false, t);
  l.setMode(SolarMode::ManualOff, false, t);            // sama flaga, bez pompy
  t = run(l, t, 3 * MIN, in(true, 320));
  CHECK(l.sun());
  t = run(l, t, MIN, in(true, 220));                    // miedzy 200 a 300: zostaje
  CHECK(l.sun());
  t = run(l, t, 15 * S, in(true, 190));
  CHECK(!l.sun());
  t = run(l, t, 15 * S, in(false, 0));
  CHECK(!l.sun());
}

static void testFlushAndRun() {
  printf("[test] przeplukanie i praca\n");
  SolarParams p; PoolSolarLogic l; uint32_t t = 0;
  l.begin(p, false, t);
  t = run(l, t, 2 * MIN + 15 * S, in(true, 400, true, 0)); // start; dT = 0 w czasie przeplukania ignorowane
  CHECK(l.state() == SolarState::Flush);
  t = run(l, t, 2 * MIN + 30 * S, in(true, 400, true, 0));
  CHECK(l.state() == SolarState::Flush && l.pumpOn());   // wciaz < 3 min od startu
  t = run(l, t, 30 * S, in(true, 400, true, 20));
  CHECK(l.state() == SolarState::Run && l.pumpOn());
  t = run(l, t, 2 * MIN, in(true, 400, true, 3));       // maly zysk < 3 min: dalej praca
  CHECK(l.state() == SolarState::Run);
  t = run(l, t, 15 * S, in(true, 400, true, 10));       // zysk wrocil: licznik od nowa
  t = run(l, t, 2 * MIN + 30 * S, in(true, 400, true, 3));
  CHECK(l.state() == SolarState::Run);
  t = run(l, t, MIN, in(true, 400, true, 3));
  CHECK(l.state() == SolarState::Lockout && !l.pumpOn());
}

static void testLockoutEscalation() {
  printf("[test] blokada 10/20/40 min i kasowanie po udanej pracy\n");
  SolarParams p; PoolSolarLogic l; uint32_t t = 0;
  l.begin(p, true, t);                                  // pompa przywrocona ON: przeplukanie
  CHECK(l.state() == SolarState::Flush && l.pumpOn());
  uint32_t expect[4] = { 10 * MIN, 20 * MIN, 40 * MIN, 40 * MIN };
  for (int k = 0; k < 4; k++) {
    // do zatrzymania: reszta przeplukania + 3 min malego dT
    while (l.state() != SolarState::Lockout) t = run(l, t, 15 * S, in(true, 800, true, 0));
    uint32_t rem = l.lockoutRemainingMs(t);
    CHECK(rem <= expect[k] && rem + 15 * S >= expect[k]);
    t = run(l, t, rem - 15 * S, in(true, 800, true, 0));
    CHECK(l.state() == SolarState::Lockout && !l.pumpOn());   // tuz przed koncem blokady
    t = run(l, t, 30 * S, in(true, 800, true, 0));             // slonce potwierdzone wczesniej: start od razu
    CHECK(l.state() == SolarState::Flush && l.pumpOn());
  }
  // udana praca >= 20 min po przeplukaniu zeruje licznik
  t = run(l, t, 3 * MIN, in(true, 800, true, 20));
  t = run(l, t, 21 * MIN, in(true, 800, true, 20));
  CHECK(l.lockoutLevel() == 0 && l.state() == SolarState::Run);
  while (l.state() != SolarState::Lockout) t = run(l, t, 15 * S, in(true, 800, true, 0));
  CHECK(l.lockoutRemainingMs(t) <= 10 * MIN && l.lockoutRemainingMs(t) > 9 * MIN);
}

static void testNoStartWithoutSunAfterLockout() {
  printf("[test] po blokadzie bez slonca czeka\n");
  SolarParams p; PoolSolarLogic l; uint32_t t = 0;
  l.begin(p, true, t);
  while (l.state() != SolarState::Lockout) t = run(l, t, 15 * S, in(true, 100, true, 0));
  t = run(l, t, 11 * MIN, in(true, 100, true, 0));
  CHECK(l.state() == SolarState::Wait && !l.pumpOn());
}

static void testRestoreOnIgnoresSun() {
  printf("[test] przywrocona ON: bez slonca dziala, dopoki dT dobre\n");
  SolarParams p; PoolSolarLogic l; uint32_t t = 0;
  l.begin(p, true, t);
  t = run(l, t, 30 * MIN, in(true, 50, true, 15));
  CHECK(l.state() == SolarState::Run && l.pumpOn());
}

static void testSensorFailures() {
  printf("[test] awarie czujnikow\n");
  SolarParams p;
  { PoolSolarLogic l; uint32_t t = 0;                   // brak PV: brak startu
    l.begin(p, false, t);
    t = run(l, t, 10 * MIN, in(false, 0));
    CHECK(l.state() == SolarState::NoPv && !l.pumpOn()); }
  { PoolSolarLogic l; uint32_t t = 0;                   // brak PV przy pracy: decyduje dT
    l.begin(p, true, t);
    t = run(l, t, 20 * MIN, in(false, 0, true, 20));
    CHECK(l.state() == SolarState::Run && l.pumpOn());
    t = run(l, t, 4 * MIN, in(false, 0, true, 0));
    CHECK(l.state() == SolarState::Lockout); }
  { PoolSolarLogic l; uint32_t t = 0;                   // brak dT: praca od slonca, stop bez blokady
    l.begin(p, false, t);
    t = run(l, t, 3 * MIN, in(true, 500, false));
    CHECK(l.pumpOn());
    t = run(l, t, 30 * MIN, in(true, 500, false));
    CHECK(l.state() == SolarState::Run && l.pumpOn());
    t = run(l, t, 15 * S, in(true, 150, false));
    CHECK(l.state() == SolarState::Wait && !l.pumpOn() && l.lockoutLevel() == 0); }
}

static void testModes() {
  printf("[test] tryby\n");
  SolarParams p; PoolSolarLogic l; uint32_t t = 0;
  l.begin(p, false, t);
  l.setMode(SolarMode::ManualOn, false, t);
  t = run(l, t, 30 * MIN, in(true, 0, true, -50));      // automatyka nie wylacza recznego ON
  CHECK(l.pumpOn() && l.state() == SolarState::ManualOn);
  l.setMode(SolarMode::Auto, true, t);                  // auto przy pracujacej pompie: przeplukanie
  CHECK(l.state() == SolarState::Flush && l.pumpOn());
  t = run(l, t, 7 * MIN, in(true, 0, true, 0));
  CHECK(l.state() == SolarState::Lockout && l.lockoutLevel() == 1);
  l.setMode(SolarMode::ManualOff, false, t);
  t = run(l, t, 10 * MIN, in(true, 900, true, 50));     // automatyka nie wlacza recznego OFF
  CHECK(!l.pumpOn() && l.state() == SolarState::ManualOff && l.lockoutLevel() == 0);
  l.setMode(SolarMode::Auto, false, t);                 // auto przy stojacej pompie: czeka (blokada skasowana)
  CHECK(l.state() == SolarState::Wait && !l.pumpOn());
  t = run(l, t, 15 * S, in(true, 900, true, 50));       // slonce juz potwierdzone w trybie recznym
  CHECK(l.state() == SolarState::Flush && l.pumpOn());
}

static void testWrap() {
  printf("[test] przepelnienie millis\n");
  SolarParams p; PoolSolarLogic l; uint32_t t = 0xFFFFFFFFUL - 5 * MIN;
  l.begin(p, true, t);
  t = run(l, t, 2 * MIN, in(true, 800, true, 0));
  CHECK(l.state() == SolarState::Flush);
  t = run(l, t, 2 * MIN, in(true, 800, true, 0));       // przez 0
  CHECK(l.state() == SolarState::Run);
}

// #92: zmiana parametrow w trakcie pracy, bez zmiany stanu.
static void testSetParams() {
  printf("[test] setParams w trakcie pracy (#92)\n");
  SolarParams p; PoolSolarLogic l; uint32_t t = 0;
  l.begin(p, false, t);
  SolarParams q = p; q.sunStartWm2 = 500;
  l.setParams(q);
  CHECK(l.params().sunStartWm2 == 500 && l.state() == SolarState::Wait);
  t = run(l, t, 3 * MIN, in(true, 400));                // ponizej nowego progu: bez startu
  CHECK(!l.sun() && !l.pumpOn());
  q.sunStartWm2 = 350; l.setParams(q);                  // obnizenie: potwierdzenie liczy sie od przekroczenia
  t = run(l, t, MIN + 45 * S, in(true, 400));
  CHECK(!l.pumpOn());
  t = run(l, t, 30 * S, in(true, 400));
  CHECK(l.sun() && l.state() == SolarState::Flush);
  uint32_t flushStart = t;
  q.flushMs = 5 * MIN; l.setParams(q);                  // wydluzenie przeplukania
  t = run(l, t, 4 * MIN, in(true, 400, true, 0));
  CHECK(l.state() == SolarState::Flush);
  q.flushMs = 1 * MIN; l.setParams(q);                  // skrocenie ponizej uplywu: ocena dT od razu
  t = run(l, t, 15 * S, in(true, 400, true, 20));
  CHECK(l.state() == SolarState::Run && t - flushStart > MIN);
  q.dtMinTenths = 25; l.setParams(q);                   // nowy prog dT: 2,0 K to za malo
  t = run(l, t, 3 * MIN + 15 * S, in(true, 400, true, 20));
  CHECK(l.state() == SolarState::Lockout && !l.pumpOn());
  uint32_t rem = l.lockoutRemainingMs(t);
  q.lockoutMs[0] = 1 * MIN; l.setParams(q);             // trwajaca blokada: czas bez zmian
  CHECK(l.lockoutRemainingMs(t) == rem && l.lockoutLevel() == 1);
  q.dtMinTenths = 5; l.setParams(q);
  CHECK(l.state() == SolarState::Lockout && l.mode() == SolarMode::Auto);
}

int main() {
  testSunStart(); testSunHysteresis(); testFlushAndRun(); testLockoutEscalation();
  testNoStartWithoutSunAfterLockout(); testRestoreOnIgnoresSun(); testSensorFailures(); testModes(); testWrap();
  testSetParams();
  printf("%d OK, %d FAIL\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
