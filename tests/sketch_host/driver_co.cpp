// Scenariusze sterownika CO na komputerze (#72): brak czujnika zasilania = pompa ON (SENSOR_FAIL) takze bez Wi-Fi i MQTT,
// nastawa spoza zakresu odrzucona, zapis nastawy do NVS dopiero po opoznieniu (#71), reczne wlaczenie.
// Atrapa 1-Wire nie ma czujnikow (brak impulsu obecnosci), wiec sterownik widzi awarie czujnika zasilania.
#include "sh_common.h"
#include <Preferences.h>

static const int RELAY = 0;   // RELAY_PIN w szkicu CO, HIGH = pompa ON

int main() {
  shTimeInit();
  SH_CHECK(shStart(), "sesja MQTT niegotowa");
  shRunMs(20000);
  SH_CHECK(g_pinLevel[RELAY] == HIGH, "brak czujnika zasilania: pompa nie pracuje");
  SH_CHECK(shLast("co/pompa_powod") == "SENSOR_FAIL", "powod pracy pompy nie SENSOR_FAIL");
  SH_CHECK(shLast("co/diagnostics/problem_reason").find("SENSOR_FAIL") != std::string::npos, "brak SENSOR_FAIL w opisie problemu");
  SH_CHECK(shLast("co/temp_zasilanie") == "None", "temperatura zasilania nie None");

  // nastawa: poprawna przyjeta, zapis do NVS dopiero po 10 s od ostatniej zmiany (#71)
  int writes = Preferences::writes;
  shDeliver("co/nastawa/set", "25.5");
  shRunMs(1000);
  SH_CHECK(shLast("co/nastawa") == "25.5", "nastawa 25.5 nie przyjeta");
  shDeliver("co/nastawa/set", "26");
  shRunMs(5000);
  SH_CHECK(Preferences::writes == writes, "nastawa zapisana do NVS przed uplywem 10 s (#71)");
  shRunMs(11000);
  SH_CHECK(Preferences::writes == writes + 1, "nastawa nie zapisana do NVS po 10 s (jeden zapis dla dwoch zmian)");
  SH_CHECK(shLast("co/nastawa") == "26.0", "nastawa 26 nie przyjeta");

  // nastawa spoza zakresu i bledna liczba: odrzucone, HA dostaje z powrotem obecna wartosc
  uint32_t dropped = app.mqtt.droppedCount();
  shDeliver("co/nastawa/set", "99"); shRunMs(500);
  SH_CHECK(shLast("co/nastawa") == "26.0", "nastawa 99 przyjeta");
  shDeliver("co/nastawa/set", "2,5"); shDeliver("co/nastawa/set", "nan"); shRunMs(500);
  SH_CHECK(app.mqtt.droppedCount() == dropped + 2, "bledne liczby nie odrzucone");

  // reczne wlaczenie: stan potwierdzony; awaria czujnika ma pierwszenstwo jako powod
  shDeliver("co/pompa_reczne/set", "ON"); shRunMs(500);
  SH_CHECK(shLast("co/pompa_reczne") == "ON", "reczne wlaczenie bez potwierdzenia");
  shDeliver("co/pompa_reczne/set", "OFF"); shRunMs(500);
  SH_CHECK(shLast("co/pompa_reczne") == "OFF", "reczne wylaczenie bez potwierdzenia");

  // bez Wi-Fi i MQTT: sterowanie dziala dalej (pompa ON przy awarii czujnika)
  g_wifiStatus = WL_DISCONNECTED;
  shRunMs(10UL * 60UL * 1000UL);
  SH_CHECK(!app.ready(), "sesja gotowa bez Wi-Fi");
  SH_CHECK(g_pinLevel[RELAY] == HIGH, "bez Wi-Fi pompa przestala pracowac");
  g_wifiStatus = WL_CONNECTED;
  shRunMs(60000);
  SH_CHECK(app.ready(), "sesja niegotowa po powrocie Wi-Fi");

  if (g_shFails) return 1;
  printf("scenariusze CO OK\n");
  return 0;
}
