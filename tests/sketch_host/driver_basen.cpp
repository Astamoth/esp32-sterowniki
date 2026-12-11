// Scenariusze sterownika basenu na komputerze (#72): pompy bez lacznosci, polecenia bledne, przywracanie pomp po resecie
// awaryjnym z pamieci RTC, ochrona przed petla restartow, zimny start. Reset symulowany ponownym setup() z innym powodem
// resetu (pamiec RTC atrapy przezywa, jak RTC_NOINIT na ESP32). Przekazniki pomp aktywne HIGH.
#include "sh_common.h"

static const int SAND = 25, CIRC = 26;

static void reset(esp_reset_reason_t why) {
  app.client.disconnect();   // reset zrywa polaczenie z brokerem
  g_resetReason = why;
  setup();
  for (int i = 0; i < 20000 && !app.ready(); i++) loop();
}

int main() {
  shTimeInit();
  SH_CHECK(shStart(), "sesja MQTT niegotowa");
  SH_CHECK(g_pinLevel[SAND] == LOW && g_pinLevel[CIRC] == LOW, "po zimnym starcie pompa wlaczona");
  SH_CHECK(shLast("basen/diagnostics/pompy_po_resecie") == "POWER_OFF", "pompy_po_resecie po zimnym starcie");
  // #78: atrapy nie maja czujnikow (DS18B20, AHT20, BMP280, INA219) -> SENSOR_FAIL; sterowanie pomp bez zmian (nizej)
  shRunMs(30000);
  SH_CHECK(shLast("basen/diagnostics/problem_reason").find("SENSOR_FAIL") != std::string::npos, "brak SENSOR_FAIL przy braku czujnikow");
  SH_CHECK(shLast("basen/temp_przed") == "None" && shLast("basen/temp_za") == "None", "temperatury bez czujnikow nie None");

  // polecenia: piaskowa ON, obiegowa recznie ON; bledne odrzucone
  uint32_t dropped = app.mqtt.droppedCount();
  shDeliver("basen/pompa_piaskowa/set", "on"); shDeliver("basen/pompa_piaskowa/set", "1"); shRunMs(500);
  SH_CHECK(g_pinLevel[SAND] == LOW && app.mqtt.droppedCount() == dropped + 2, "bledne polecenie pompy wykonane");
  shDeliver("basen/pompa_piaskowa/set", "ON"); shRunMs(500);
  shDeliver("basen/tryb_obiegowej/set", "reczne ON"); shRunMs(500);
  SH_CHECK(g_pinLevel[SAND] == HIGH && g_pinLevel[CIRC] == HIGH, "pompy nie wlaczone poleceniami");
  SH_CHECK(shLast("basen/pompa_piaskowa") == "ON" && shLast("basen/pompa_obiegowa") == "ON", "stany pomp w MQTT");
  shDeliver("basen/tryb_obiegowej/set", "turbo"); shRunMs(500);
  SH_CHECK(shLast("basen/tryb_obiegowej") == "reczne ON", "nieznany tryb zmienil tryb");

  // bez brokera i bez Wi-Fi pompy pracuja dalej (sterowanie lokalne)
  shBrokerDown(); shRunMs(10UL * 60UL * 1000UL);
  g_wifiStatus = WL_DISCONNECTED; shRunMs(10UL * 60UL * 1000UL);
  SH_CHECK(g_pinLevel[SAND] == HIGH && g_pinLevel[CIRC] == HIGH, "pompy wylaczone przy braku lacznosci");
  g_wifiStatus = WL_CONNECTED; shBrokerUp(); shRunMs(60000);
  SH_CHECK(app.ready(), "sesja niegotowa po powrocie lacznosci");

  // reset awaryjny (watchdog): obie pompy przywrocone z RTC
  reset(ESP_RST_TASK_WDT);
  SH_CHECK(g_pinLevel[SAND] == HIGH && g_pinLevel[CIRC] == HIGH, "pompy nie przywrocone po TASK_WDT");
  SH_CHECK(shLast("basen/diagnostics/pompy_po_resecie") == "RESTORED", "pompy_po_resecie po TASK_WDT");
  SH_CHECK(shLast("basen/tryb_obiegowej") == "auto", "tryb po resecie nie auto");

  // kolejne awarie bez 10 min stabilnej pracy: trzecia = pompy OFF (ochrona przed petla restartow)
  reset(ESP_RST_PANIC);
  SH_CHECK(g_pinLevel[SAND] == HIGH, "pompa piaskowa nie przywrocona po 2. awarii");
  reset(ESP_RST_BROWNOUT);
  SH_CHECK(g_pinLevel[SAND] == LOW && g_pinLevel[CIRC] == LOW, "petla restartow: pompy wlaczone po 3. awarii");
  SH_CHECK(shLast("basen/diagnostics/pompy_po_resecie") == "CRASH_LOOP_OFF", "pompy_po_resecie po 3. awarii");

  // zimny start po wlaczeniu pompy: pompy OFF
  shDeliver("basen/pompa_piaskowa/set", "ON"); shRunMs(500);
  SH_CHECK(g_pinLevel[SAND] == HIGH, "pompa piaskowa nie wlaczona po petli restartow");
  reset(ESP_RST_POWERON);
  SH_CHECK(g_pinLevel[SAND] == LOW && g_pinLevel[CIRC] == LOW, "pompy wlaczone po zimnym starcie");
  SH_CHECK(shLast("basen/diagnostics/pompy_po_resecie") == "POWER_OFF", "pompy_po_resecie po zimnym starcie");

  if (g_shFails) return 1;
  printf("scenariusze basenu OK\n");
  return 0;
}
