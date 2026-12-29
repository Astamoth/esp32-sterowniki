// Zablokowane wysylanie (#105), wspolne dla wszystkich szkicow: broker przyjmuje polaczenie, ale publikacja nie wychodzi,
// wiec CcNetClient po 2 s zrywa polaczenie. Laczenie trwa najdluzej, jak pozwalaja limity (TCP 1,5 s + CONNACK 2 s).
// Zaden obieg loop() nie moze przekroczyc progu SLOW_LOOP, a po ustapieniu blokady sesja ma wrocic sama.
#include "sh_common.h"

static uint32_t g_longest = 0;
static void run(uint32_t ms) {
  uint32_t end = g_millis + ms;
  while ((int32_t)(g_millis - end) < 0) {
    uint32_t t = g_millis;
    loop();
    if (g_millis - t > g_longest) g_longest = g_millis - t;
  }
}
static size_t countStalls() { size_t n = 0; for (auto& l : g_mqttLog) if (l.rfind("STALL\t", 0) == 0) n++; return n; }

int main(int argc, char** argv) {
  std::string prefix = argc > 1 ? argv[1] : "";
  shTimeInit();
  SH_CHECK(shStart(), "sesja MQTT niegotowa");
  const uint32_t limit = CcSelfDiagConfig().loopMaxMs;
  // blokada na stanach szkicu, discovery i diagnostyce
  const std::string where[] = { prefix + "/", "homeassistant/", prefix + "/diagnostics/" };
  for (const std::string& w : where) {
    shBrokerDown(); run(100); shBrokerUp();
    g_connectMs = 3500; g_stallMs = 2000; g_stallPublishContains = w; g_longest = 0;
    size_t before = countStalls();
    run(3UL * 60UL * 1000UL);
    size_t stalls = countStalls() - before;
    printf("[SIEC] blokada na %s: %u zerwan w 3 min, najdluzszy obieg %lu ms\n", w.c_str(), (unsigned)stalls, (unsigned long)g_longest);
    SH_CHECK(stalls >= 3 && stalls <= 12, "proby startu sesji: brak ponowien albo bez wydluzania odstepu");
    SH_CHECK(!app.ready(), "sesja gotowa mimo zablokowanego wysylania");
    SH_CHECK(g_longest < limit, "obieg loop() dluzszy niz prog SLOW_LOOP");
    g_connectMs = 0; g_stallPublishContains.clear();
    run(60000UL);
    SH_CHECK(app.ready(), "sesja nie wrocila po ustapieniu blokady");
  }
  // blokada w trakcie gotowej sesji (cykliczna publikacja), potem powrot
  g_stallPublishContains = prefix + "/diagnostics/"; g_longest = 0;
  size_t before = countStalls();
  run(5UL * 60UL * 1000UL + 1000UL);
  SH_CHECK(countStalls() > before, "brak publikacji diagnostyki w 5 min");
  SH_CHECK(g_longest < limit, "obieg loop() dluzszy niz prog SLOW_LOOP w trakcie sesji");
  g_stallPublishContains.clear();
  run(60000UL);
  SH_CHECK(app.ready(), "sesja nie wrocila po blokadzie w trakcie pracy");
  SH_CHECK(!(app.selfDiag.mask() & CcSelfDiag::SlowLoop), "flaga SLOW_LOOP");
  if (g_shFails) return 1;
  printf("scenariusz zablokowanego wysylania OK\n");
  return 0;
}
