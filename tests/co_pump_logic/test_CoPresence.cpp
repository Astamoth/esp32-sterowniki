// Testy CoPresence.h (tickety #54, #89): podswietlenie sterowane obecnoscia, od startu, z przelacznikiem "Podswietlenie ekranu CO".
// Domyslne opoznienie gaszenia 5 s (#89).
#include <cstdio>
#include "CoPresence.h"
static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("  FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

int main() {
  { PresenceBacklight p; CHECK(p.offDelayMs == 5000UL); }                     // #89: domyslnie 5 s
  { PresenceBacklight p; p.begin(0);                                          // #89: start bez obecnosci (np. po zaniku zasilania)
    CHECK(p.update(0, false, false) && p.update(4999, false, false));         // start = chwila obecnosci: swieci offDelayMs
    CHECK(!p.update(5000, false, false));                                     // potem gasnie bez zadnego impulsu
    bool off = true;
    for (uint32_t t = 5000; t < 600000; t += 1000) off &= !p.update(t, false, false);
    CHECK(off && !p.presenceOn()); }
  { PresenceBacklight p; p.begin(0);
    CHECK(p.update(1000, true, false) && p.presenceOn());
    CHECK(p.update(3000, false, false) && p.update(5999, false, false));      // < 5 s: swieci
    CHECK(!p.update(6000, false, false));                                     // 5 s od ostatniej obecnosci: gasnie
    CHECK(!p.update(60000, false, false));
    CHECK(p.update(61000, true, false));                                      // obecnosc: zapala od razu
    CHECK(p.update(65000, false, false) && !p.update(66000, false, false)); }
  { PresenceBacklight p; p.begin(0); p.offDelayMs = 3000;                     // zmiana czasu
    p.update(0, true, false); CHECK(p.update(2999, false, false) && !p.update(3000, false, false)); }
  { PresenceBacklight p; p.begin(0);                                          // krotkie zaniki OUT nie gasza
    p.update(0, true, false); bool ok = true;
    for (uint32_t t = 1000; t < 100000; t += 1000) ok &= p.update(t, (t % 4000) == 0, false);
    CHECK(ok); }
  { PresenceBacklight p; p.begin(0);                                          // #89: override ON = swieci zawsze
    bool on = true;
    for (uint32_t t = 0; t < 600000; t += 1000) on &= p.update(t, false, true);
    CHECK(on && !p.presenceOn());                                             // licznik obecnosci liczy dalej
    CHECK(!p.update(600000, false, false));                                   // OFF bez obecnosci: gasnie od razu
    CHECK(p.update(601000, true, false));                                     // OFF: obecnosc dalej zapala
    CHECK(p.update(603000, false, true) && p.update(606000, false, true));    // ON w trakcie: swieci po 5 s
    CHECK(!p.update(607000, false, false)); }
  { PresenceBacklight p; p.begin(0);                                          // OFF tuz po obecnosci: swieci do konca 5 s
    p.update(0, true, true); CHECK(p.update(3000, false, false) && !p.update(5000, false, false)); }
  { PresenceBacklight p; p.begin(0xFFFFFF00UL);                               // przepelnienie millis()
    CHECK(p.update((uint32_t)(0xFFFFFF00UL + 4000), false, false)); CHECK(!p.update((uint32_t)(0xFFFFFF00UL + 5000), false, false));
    p.update(0xFFFFFFF0UL, true, false); CHECK(p.update((uint32_t)(0xFFFFFFF0UL + 4000), false, false));
    CHECK(!p.update((uint32_t)(0xFFFFFFF0UL + 5000), false, false)); }
  printf("PASS %d FAIL %d\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
