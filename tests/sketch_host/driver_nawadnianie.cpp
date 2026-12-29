// Scenariusze awarii sterownika nawadniania na komputerze (#72): blokada zaworow, limit 30 min, zamkniecie po 5 min bez
// lacznosci, polecenia bledne i przed gotowa sesja. Sprawdza stan pinow przekaznikow (aktywne LOW) i stany w MQTT.
#include "sh_common.h"

static const int PINS[10] = { 22, 23, 25, 26, 27, 18, 19, 21, 4, 13 };
static bool open(int i) { return g_pinLevel[PINS[i]] == LOW; }
static int openCount() { int n = 0; for (int i = 0; i < 10; i++) n += open(i); return n; }
static void cmd(int valve, const char* payload) {
  char t[48]; snprintf(t, sizeof(t), "nawadnianie/zawor_%02d/set", valve + 1);
  shDeliver(t, payload);
}

int main() {
  shTimeInit();
  SH_CHECK(shStart(), "sesja MQTT niegotowa");
  SH_CHECK(openCount() == 0, "po starcie jakis zawor otwarty");

  // otwarcie i blokada: drugi zawor zamyka pierwszy
  cmd(0, "OPEN"); shRunMs(1000);
  SH_CHECK(open(0) && openCount() == 1, "zawor 1 nie otwarty");
  SH_CHECK(shLast("nawadnianie/zawor_01") == "open", "stan zaworu 1 nie open");
  cmd(4, "open"); shRunMs(1000);
  SH_CHECK(!open(0) && open(4) && openCount() == 1, "blokada: zawor 1 nie zamkniety przy otwarciu 5");
  SH_CHECK(shLast("nawadnianie/zawor_01") == "closed" && shLast("nawadnianie/zawor_05") == "open", "stany po blokadzie");

  // polecenia bledne: odrzucone, bez zmiany stanu
  uint32_t dropped = app.mqtt.droppedCount();
  cmd(4, "CLOSE_ALL"); cmd(4, ""); cmd(4, "OPENX"); shRunMs(500);
  SH_CHECK(open(4) && app.mqtt.droppedCount() == dropped + 3, "bledne polecenia nie odrzucone");

  // limit 30 min: ponowne OPEN nie przedluza czasu
  shRunMs(20UL * 60UL * 1000UL);
  cmd(4, "OPEN"); shRunMs(1000);
  shRunMs(9UL * 60UL * 1000UL + 30000UL);   // razem ok. 29,6 min
  SH_CHECK(open(4), "zawor zamkniety przed limitem 30 min");
  shRunMs(60000UL);
  SH_CHECK(openCount() == 0, "limit 30 min nie zamknal zaworu (ponowne OPEN przedluzylo czas?)");
  SH_CHECK(shLast("nawadnianie/zawor_05") == "closed", "stan po limicie 30 min");

  // brak brokera: zawor otwarty, po 5 min awaryjne zamkniecie
  cmd(2, "OPEN"); shRunMs(1000);
  SH_CHECK(open(2), "zawor 3 nie otwarty");
  shBrokerDown();
  shRunMs(4UL * 60UL * 1000UL + 50000UL);
  SH_CHECK(open(2), "zawor zamkniety przed uplywem 5 min bez lacznosci");
  shRunMs(20000UL);
  SH_CHECK(openCount() == 0, "brak awaryjnego zamkniecia po 5 min bez brokera");

  // polecenie przed gotowa sesja (broker nadal niedostepny): odrzucone, zawory zamkniete
  dropped = app.mqtt.droppedCount();
  cmd(1, "OPEN"); shRunMs(1000);
  SH_CHECK(openCount() == 0 && app.mqtt.droppedCount() == dropped + 1, "polecenie przed gotowa sesja wykonane");

  // powrot brokera: sesja gotowa, zawory zostaja zamkniete, stany zsynchronizowane
  shBrokerUp();
  shRunMs(60000UL);
  SH_CHECK(app.ready(), "sesja niegotowa po powrocie brokera");
  SH_CHECK(openCount() == 0 && shLast("nawadnianie/zawor_03") == "closed", "stan zaworow po powrocie brokera");

  // brak Wi-Fi: tez awaryjne zamkniecie po 5 min
  cmd(6, "OPEN"); shRunMs(1000);
  SH_CHECK(open(6), "zawor 7 nie otwarty");
  g_wifiStatus = WL_DISCONNECTED;
  shRunMs(5UL * 60UL * 1000UL + 10000UL);
  SH_CHECK(openCount() == 0, "brak awaryjnego zamkniecia po 5 min bez Wi-Fi");
  g_wifiStatus = WL_CONNECTED;
  shRunMs(60000UL);
  SH_CHECK(app.ready(), "sesja niegotowa po powrocie Wi-Fi");

  // polaczenie jest, ale wysylanie sie blokuje (#105): zawor tez zamkniety po 5 min, mimo ciaglych prob startu sesji
  cmd(7, "OPEN"); shRunMs(1000);
  SH_CHECK(open(7), "zawor 8 nie otwarty");
  shBrokerDown(); shRunMs(100); shBrokerUp();
  g_connectMs = 3500; g_stallPublishContains = "homeassistant/";
  shRunMs(4UL * 60UL * 1000UL + 45000UL);
  SH_CHECK(open(7), "zawor zamkniety przed uplywem 5 min przy zablokowanym wysylaniu");
  shRunMs(25000UL);
  SH_CHECK(openCount() == 0, "brak awaryjnego zamkniecia po 5 min przy zablokowanym wysylaniu");
  g_connectMs = 0; g_stallPublishContains.clear();

  if (g_shFails) return 1;
  printf("scenariusze awarii nawadniania OK\n");
  return 0;
}
