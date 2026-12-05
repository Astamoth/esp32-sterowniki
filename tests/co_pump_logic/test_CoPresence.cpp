// Testy CoPresence.h (ticket #54): podswietlenie sterowane obecnoscia.
#include <cstdio>
#include "CoPresence.h"
static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("  FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

int main() {
  { PresenceBacklight p; p.begin(0);
    for (uint32_t t = 0; t < 600000; t += 1000) CHECK(p.update(t, false));   // brak czujnika: ekran swieci zawsze
    CHECK(!p.presenceSeen()); }
  { PresenceBacklight p; p.begin(0);
    CHECK(p.update(1000, true) && p.presenceSeen());
    CHECK(p.update(5000, false) && p.update(10999, false));                   // < 10 s: swieci
    CHECK(!p.update(11000, false));                                           // 10 s od ostatniej obecnosci: gasnie
    CHECK(!p.update(60000, false));
    CHECK(p.update(61000, true));                                             // obecnosc: zapala od razu
    CHECK(p.update(70000, false) && !p.update(71000, false)); }
  { PresenceBacklight p; p.begin(0); p.offDelayMs = 3000;                     // zmiana czasu
    p.update(0, true); CHECK(p.update(2999, false) && !p.update(3000, false)); }
  { PresenceBacklight p; p.begin(0);                                          // krotkie zaniki OUT nie gasza
    p.update(0, true); bool ok = true;
    for (uint32_t t = 1000; t < 100000; t += 1000) ok &= p.update(t, (t % 5000) == 0 ? true : false);
    CHECK(ok); }
  { PresenceBacklight p; p.begin(0xFFFFFF00UL);                               // przepelnienie millis()
    p.update(0xFFFFFF00UL, true); CHECK(p.update((uint32_t)(0xFFFFFF00UL + 5000), false)); CHECK(!p.update((uint32_t)(0xFFFFFF00UL + 10000), false)); }
  printf("PASS %d FAIL %d\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
