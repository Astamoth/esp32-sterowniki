// Scenariusze sterownika CO na komputerze (#72): brak czujnika zasilania = pompa ON (SENSOR_FAIL) takze bez Wi-Fi i MQTT,
// nastawa spoza zakresu odrzucona, zapis nastawy do NVS dopiero po opoznieniu (#71), reczne wlaczenie,
// podswietlenie od startu wg czujnika obecnosci i przelacznik "Podswietlenie ekranu CO" (#89), zmiana nastawy z dotyku
// (#101: budzenie, zapis po 10 s ta sama sciezka co HA, zawieszony nacisk), zapis nastawy na koncu OTA (#96),
// trend zasilania w C/h (#104).
// Atrapa 1-Wire nie ma czujnikow (brak impulsu obecnosci), wiec sterownik widzi awarie czujnika zasilania.
#include "sh_common.h"
#include <Preferences.h>
#include "ArduinoOTA.h"
#include "../../firmware/esp32_co_controller/CoTrend.h"

extern bool g_touchDown;                     // atrapa dotyku (stubs/sketch_extra.cpp)
extern int16_t g_touchX, g_touchY;
extern bool shScreenEditing;                 // stan atrapy ekranu (CoScreen z ostatniego update())
extern int32_t shScreenEditTenths;
extern TrendCalc supplyTrend;                // obiekt i publikacja ze szkicu CO (#104)
bool pubMeasurements();

static const int RELAY = 0;   // RELAY_PIN w szkicu CO, HIGH = pompa ON
static const int TFT_LED = 1;    // podswietlenie, HIGH = wlaczone
static const int PRESENCE = 6;   // LD2410B OUT, HIGH = obecnosc
static const int T_IRQ = 11;     // XPT2046 IRQ, LOW = nacisk

// Nacisk w punkcie (x, y) przez ms, potem puszczenie i 200 ms bez dotyku.
static void shPress(int16_t x, int16_t y, uint32_t ms) {
  g_touchX = x; g_touchY = y; g_touchDown = true; g_pinLevel[T_IRQ] = LOW;
  shRunMs(ms);
  g_touchDown = false; g_pinLevel[T_IRQ] = HIGH;
  shRunMs(200);
}

int main() {
  shTimeInit();
  SH_CHECK(shStart(), "sesja MQTT niegotowa");
  shRunMs(20000);
  SH_CHECK(g_pinLevel[RELAY] == HIGH, "brak czujnika zasilania: pompa nie pracuje");
  SH_CHECK(shLast("co/pompa_powod") == "SENSOR_FAIL", "powod pracy pompy nie SENSOR_FAIL");
  SH_CHECK(shLast("co/diagnostics/problem_reason").find("SENSOR_FAIL") != std::string::npos, "brak SENSOR_FAIL w opisie problemu");
  SH_CHECK(shLast("co/temp_zasilanie") == "None", "temperatura zasilania nie None");
  SH_CHECK(shLast("homeassistant/sensor/co/pompa_powod/config").find("entity_category") == std::string::npos,
           "stan pompy CO jako encja diagnostyczna (#85: ma byc sensorem)");

  // #104: trend zasilania w HA w C/h z 1 miejscem po przecinku. Atrapa 1-Wire nie ma czujnikow, wiec probki (5 min co 5 s)
  // trafiaja wprost do TrendCalc szkicu, a publikuje je funkcja szkicu; w petli brak czujnika zeruje trend.
  SH_CHECK(shLast("co/trend_zasilania") == "None", "trend bez czujnika nie None");
  const std::string trendCfg = shLast("homeassistant/sensor/co/trend_zasilania/config");
  SH_CHECK(trendCfg.find("\"°C/h\"") != std::string::npos && trendCfg.find("°C/min") == std::string::npos, "jednostka trendu nie C/h (#104)");
  SH_CHECK(trendCfg.find("\"suggested_display_precision\":1") != std::string::npos, "trend: dokladnosc w discovery nie 1 (#104)");
  for (uint32_t i = 0; i < 60; i++) supplyTrend.addSample(i * 5000UL, 60.0f - 0.03f * (i * 5.0f / 60.0f));   // -0,03 C/min
  SH_CHECK(pubMeasurements() && shLast("co/trend_zasilania") == "-1.8", "spadek 0,03 C/min nie opublikowany jako -1.8 C/h (#104)");
  shRunMs(6000);
  SH_CHECK(shLast("co/trend_zasilania") == "None", "trend po utracie czujnika nie wrocil do None");

  // #89: po starcie bez obecnosci podswietlenie gasnie (bez czekania na pierwszy impuls), przelacznik po starcie OFF
  SH_CHECK(g_pinLevel[TFT_LED] == LOW, "po starcie bez obecnosci podswietlenie nie zgaslo (#89)");
  SH_CHECK(shLast("co/podswietlenie") == "OFF", "przelacznik Podswietlenie po starcie nie OFF");
  SH_CHECK(shLast("homeassistant/switch/co/podswietlenie/config").find("\"Podświetlenie ekranu CO\"") != std::string::npos,
           "nazwa przelacznika w discovery nie \"Podswietlenie ekranu CO\" (D-7 z #82)");
  g_pinLevel[PRESENCE] = HIGH; shRunMs(500);
  SH_CHECK(g_pinLevel[TFT_LED] == HIGH, "obecnosc nie zapala podswietlenia");
  g_pinLevel[PRESENCE] = LOW; shRunMs(4000);
  SH_CHECK(g_pinLevel[TFT_LED] == HIGH, "podswietlenie zgaslo przed 5 s bez obecnosci");
  shRunMs(2000);
  SH_CHECK(g_pinLevel[TFT_LED] == LOW, "podswietlenie nie zgaslo 5 s po obecnosci");
  shDeliver("co/podswietlenie/set", "ON"); shRunMs(500);
  SH_CHECK(shLast("co/podswietlenie") == "ON", "przelacznik Podswietlenie ON bez potwierdzenia");
  shRunMs(60000);
  SH_CHECK(g_pinLevel[TFT_LED] == HIGH, "Podswietlenie ON: ekran nie swieci bez obecnosci");
  shDeliver("co/podswietlenie/set", "OFF"); shRunMs(500);
  SH_CHECK(shLast("co/podswietlenie") == "OFF", "przelacznik Podswietlenie OFF bez potwierdzenia");
  SH_CHECK(g_pinLevel[TFT_LED] == LOW, "Podswietlenie OFF bez obecnosci: ekran nie zgasl od razu");
  SH_CHECK(g_pinLevel[RELAY] == HIGH, "podswietlenie zmienilo stan pompy");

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

  // #101: dotyk. Ekran wygaszony (bez obecnosci): pierwszy nacisk tylko budzi, niczego nie zmienia.
  g_pinLevel[T_IRQ] = HIGH;
  SH_CHECK(g_pinLevel[TFT_LED] == LOW, "dotyk: ekran nie byl wygaszony przed testem");
  shPress(400, 280, 300);
  SH_CHECK(g_pinLevel[TFT_LED] == HIGH, "dotyk przy wygaszonym ekranie nie zapalil podswietlenia");
  SH_CHECK(!shScreenEditing, "dotyk przy wygaszonym ekranie otworzyl ekran nastawy");
  // nacisk na nastawe: ekran nastawy od biezacej wartosci; strzalki zmieniaja tylko wartosc robocza
  shPress(400, 280, 150);
  SH_CHECK(shScreenEditing && shScreenEditTenths == 260, "dotyk nastawy nie otworzyl ekranu nastawy od 26.0");
  shPress(410, 80, 150); shPress(410, 80, 150);
  SH_CHECK(shScreenEditTenths == 270, "strzalka w gore nie zmienila wartosci o 2 x 0,5 C");
  SH_CHECK(shLast("co/nastawa") == "26.0", "wartosc robocza zmienila nastawe przed zapisem");
  writes = Preferences::writes;
  shRunMs(8000);
  SH_CHECK(shScreenEditing && g_pinLevel[TFT_LED] == HIGH, "ekran nastawy zamkniety albo wygaszony przed 10 s");
  shRunMs(2500);
  SH_CHECK(!shScreenEditing, "ekran nastawy nie zamkniety po 10 s bez dotyku");
  SH_CHECK(shLast("co/nastawa") == "27.0", "nastawa z dotyku nie zapisana i nie opublikowana (27.0)");
  shRunMs(11000);
  SH_CHECK(Preferences::writes == writes + 1 && Preferences::db["co/on_temp"] == 270, "nastawa z dotyku nie zapisana do NVS po 10 s");
  // zawieszony nacisk na strzalce: edycja bez zapisu (ekran znow wygaszony: najpierw budzenie)
  SH_CHECK(g_pinLevel[TFT_LED] == LOW, "podswietlenie nie zgaslo po zamknieciu ekranu nastawy");
  shPress(400, 280, 150); shPress(400, 280, 150); shPress(410, 230, 150);
  SH_CHECK(shScreenEditing && shScreenEditTenths == 265, "strzalka w dol nie zmienila wartosci");
  shPress(410, 230, 27000);
  SH_CHECK(!shScreenEditing, "zawieszony nacisk nie zamknal ekranu nastawy");
  SH_CHECK(g_pinLevel[TFT_LED] == LOW, "zawieszony nacisk trzyma podswietlenie (#102, U-1)");
  shRunMs(11000);
  SH_CHECK(shLast("co/nastawa") == "27.0", "zawieszony nacisk zmienil nastawe");
  SH_CHECK(g_pinLevel[RELAY] == HIGH, "dotyk zmienil stan pompy");

  // #96: koniec OTA zapisuje zmiane nastawy do NVS od razu (restart po OTA przed uplywem 10 s)
  shDeliver("co/nastawa/set", "28.5"); shRunMs(500);
  SH_CHECK(Preferences::db["co/on_temp"] == 270, "nastawa zapisana do NVS przed koncem OTA i przed 10 s");
  SH_CHECK((bool)ArduinoOTA.endCb, "brak obslugi konca OTA (#96)");
  if (ArduinoOTA.endCb) ArduinoOTA.endCb();
  SH_CHECK(Preferences::db["co/on_temp"] == 285, "koniec OTA nie zapisal nastawy do NVS (#96)");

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

  // #73: konsola czujnikow (atrapa 1-Wire bez czujnikow)
  size_t from = g_mqttLog.size();
  auto replied = [&](const std::string& text) {
    for (size_t i = from; i < g_mqttLog.size(); i++)
      if (g_mqttLog[i].rfind("PUB\tco/konsola/odp\t", 0) == 0 && g_mqttLog[i].find(text) != std::string::npos) return true;
    return false;
  };
  shDeliver("co/konsola", "czujniki"); shRunMs(500);
  SH_CHECK(replied("czujniki: 0 na magistrali"), "czujniki: brak listy");
  shDeliver("co/konsola", "czujnik_zasilania 28:FF:01:02:03:04:05:06"); shRunMs(500);
  SH_CHECK(replied("wyslij \"czujnik_zasilania <adres> tak\""), "czujnik_zasilania bez tak: brak podpowiedzi");
  shDeliver("co/konsola", "czujnik_zasilania 28:zz tak"); shRunMs(500);
  SH_CHECK(replied("niepoprawny adres"), "czujnik_zasilania: bledny adres przyjety");
  uint8_t rom[8] = {0x28, 0xFF, 0x01, 0x02, 0x03, 0x04, 0x05, 0};
  rom[7] = CcOneWireBus::crc8(rom, 7);
  char cmd[64], romText[28];
  CcDs18b20::formatRom(rom, romText, sizeof(romText));
  snprintf(cmd, sizeof(cmd), "czujnik_zasilania %s tak", romText);
  shDeliver("co/konsola", cmd); shRunMs(2000);
  SH_CHECK(replied("adresu nie ma na magistrali"), "czujnik_zasilania: adres spoza magistrali przyjety");
  SH_CHECK(g_restarts == 0 && Preferences::bytes.count("co/sup_rom") == 0, "adres spoza magistrali zapisany albo restart");
  Preferences::bytes["co/sup_rom"].assign(rom, rom + 8);   // jak po wczesniejszym przypisaniu
  shDeliver("co/konsola", "czujniki"); shRunMs(500);
  SH_CHECK(replied("brak na magistrali, zasilanie (zapisany)"), "czujniki: brak zapisanego adresu na liscie");
  int w = Preferences::writes;
  shDeliver("co/konsola", "czujnik_zasilania zapomnij tak"); shRunMs(500);
  SH_CHECK(replied("restart sterownika za 1 s") && g_restarts == 0, "zapomnij: brak zapowiedzi restartu albo restart od razu");
  SH_CHECK(Preferences::bytes.count("co/sup_rom") == 0, "zapomnij: adres nie skasowany");
  shRunMs(1500);
  SH_CHECK(g_restarts == 1, "zapomnij: brak restartu po 1 s");
  SH_CHECK(Preferences::writes > w, "zapomnij: brak zapisu do NVS");
  shRunMs(5000);
  SH_CHECK(g_restarts == 1, "restart powtorzony");
  shDeliver("co/konsola", "pomoc"); shRunMs(500);
  SH_CHECK(replied("co: czujniki | czujnik_zasilania") && replied("polecenia: encje"), "pomoc bez polecen CO albo wbudowanych");

  if (g_shFails) return 1;
  printf("scenariusze CO OK\n");
  return 0;
}
