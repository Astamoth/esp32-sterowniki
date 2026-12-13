// Scenariusze sterownika basenu na komputerze (#72): pompy bez lacznosci, polecenia bledne, przywracanie pomp po resecie
// awaryjnym z pamieci RTC, ochrona przed petla restartow, zimny start. Reset symulowany ponownym setup() z innym powodem
// resetu (pamiec RTC atrapy przezywa, jak RTC_NOINIT na ESP32). Przekazniki pomp aktywne HIGH.
#include "sh_common.h"
#include "Wire.h"
#include "Adafruit_AHTX0.h"
#include "Adafruit_BMP280.h"
#include "Preferences.h"
#include "ArduinoOTA.h"
#include "../../firmware/esp32_pool_controller/PoolSolarLogic.h"

extern bool ahtAvailable, bmpAvailable, pvAvailable;   // stan czujnikow I2C ze szkicu
extern uint8_t ahtFailCount;
extern char sensorFailText[48];                         // #83: lista czujnikow w awarii z updateSensorFlag()
extern PoolSolarLogic solar;                            // #92: parametry automatyki po zmianie z HA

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
  SH_CHECK(shLast("homeassistant/sensor/basen/pompy_po_resecie/config").find("\"entity_category\":\"diagnostic\"") != std::string::npos,
           "pompy_po_resecie nie jest encja diagnostyczna (#85)");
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

  // #82 (R-3, D-1): czujniki I2C (AHT20, BMP280, INA219) w atrapie: odczyty, po I2C_FAIL_LIMIT (3) kolejnych bledach czujnik
  // niedostepny i None w HA, powrot po ponownej inicjalizacji (co SENSOR_INIT_RETRY_INTERVAL_MS = 60 s).
  g_ahtPresent = g_bmpPresent = g_inaPresent = true;
  g_inaRegs[1] = 1000;   // rejestr bocznika: 100,0 mA
  reset(ESP_RST_POWERON);
  shRunMs(20000);
  SH_CHECK(ahtAvailable && bmpAvailable && pvAvailable, "czujniki I2C nie wykryte");
  SH_CHECK(shLast("basen/temp_powietrza") == "21.50" && shLast("basen/wilgotnosc") == "55.0", "AHT20: brak odczytu w MQTT");
  SH_CHECK(shLast("basen/cisnienie") == "1013.2", "BMP280: brak odczytu w MQTT");
  SH_CHECK(shLast("basen/pv_prad") == "100.0" && shLast("basen/naslonecznienie") == "870", "INA219: brak odczytu w MQTT");
  g_ahtBad = g_bmpBad = g_inaBad = true;
  // #82 (D-1): pojedynczy blad odczytu: bez publikacji (HA zostaje z ostatnim dobrym odczytem), czujnik nadal dostepny
  size_t mark = g_mqttLog.size();
  for (int i = 0; i < 40 && ahtFailCount == 0; i++) shRunMs(500);
  shRunMs(2000);
  SH_CHECK(ahtFailCount == 1 && ahtAvailable && bmpAvailable && pvAvailable, "I2C: czujnik niedostepny po 1. bledzie");
  SH_CHECK(shCountPub("basen/temp_powietrza", "", mark) == 0 && shCountPub("basen/wilgotnosc", "", mark) == 0 &&
           shCountPub("basen/cisnienie", "", mark) == 0 && shCountPub("basen/pv_prad", "", mark) == 0 &&
           shCountPub("basen/naslonecznienie", "", mark) == 0, "I2C: publikacja przy pojedynczym bledzie odczytu");
  shRunMs(3UL * 15000UL + 2000UL);
  SH_CHECK(!ahtAvailable && !bmpAvailable && !pvAvailable, "I2C: czujnik dostepny po 3 bledach");
  // #83: awaria kazdego czujnika I2C na liscie SENSOR_FAIL (DS18B20 brak w atrapie, wiec sama flaga nie odroznia awarii I2C)
  SH_CHECK(strstr(sensorFailText, "AHT20") && strstr(sensorFailText, "BMP280") && strstr(sensorFailText, "INA219"),
           "I2C: awaria czujnika I2C nie na liscie SENSOR_FAIL");
  SH_CHECK(shLast("basen/diagnostics/problem_reason").find("SENSOR_FAIL") != std::string::npos, "I2C: brak SENSOR_FAIL");
  SH_CHECK(shLast("basen/temp_powietrza") == "None" && shLast("basen/wilgotnosc") == "None" && shLast("basen/cisnienie") == "None",
           "I2C: brak None po awarii AHT20/BMP280");
  SH_CHECK(shLast("basen/pv_prad") == "None" && shLast("basen/naslonecznienie") == "None", "I2C: brak None po awarii INA219");
  g_ahtBad = g_bmpBad = g_inaBad = false;
  shRunMs(60000UL + 15000UL + 2000UL);
  SH_CHECK(ahtAvailable && bmpAvailable && pvAvailable, "I2C: czujniki nie wrocily po ponownej inicjalizacji");
  SH_CHECK(!strstr(sensorFailText, "AHT20") && !strstr(sensorFailText, "BMP280") && !strstr(sensorFailText, "INA219"),
           "I2C: czujnik zostal na liscie SENSOR_FAIL po powrocie (#83)");
  SH_CHECK(shLast("basen/temp_powietrza") == "21.50" && shLast("basen/cisnienie") == "1013.2" && shLast("basen/pv_prad") == "100.0",
           "I2C: brak odczytow po powrocie czujnikow");

  // #92: ustawienia automatyki z HA (number config): domyslne, odrzucenie spoza zakresu, przyjecie, kalibracja PV,
  // zapis do NVS po 10 s, wartosci po restarcie.
  const char* cfgKeys[] = { "prog_slonca", "kalibracja_pv", "min_zysk_dt", "czas_przeplukania" };
  for (const char* k : cfgKeys) {
    std::string d = shLast(std::string("homeassistant/number/basen/") + k + "/config");
    SH_CHECK(d.find("\"entity_category\":\"config\"") != std::string::npos && d.find("\"mode\":\"box\"") != std::string::npos,
             "ustawienie automatyki nie jest encja config (#92)");
  }
  SH_CHECK(shLast("homeassistant/number/basen/min_zysk_dt/config").find("\"step\":0.1") != std::string::npos, "krok dT nie 0,1");
  SH_CHECK(shLast("basen/prog_slonca") == "300" && shLast("basen/kalibracja_pv") == "115" &&
           shLast("basen/min_zysk_dt") == "0.5" && shLast("basen/czas_przeplukania") == "3", "domyslne ustawienia automatyki");
  size_t cfgMark = g_mqttLog.size();
  size_t nvsWrites = (size_t)Preferences::writes;
  shDeliver("basen/prog_slonca/set", "100"); shRunMs(500);
  shDeliver("basen/czas_przeplukania/set", "11"); shRunMs(500);
  SH_CHECK(shCountPub("basen/prog_slonca", "300", cfgMark) == 1 && shCountPub("basen/czas_przeplukania", "3", cfgMark) == 1,
           "wartosc spoza zakresu przyjeta albo pole nie cofniete");
  SH_CHECK(solar.params().sunStartWm2 == 300 && solar.params().flushMs == 3UL * 60000UL, "odrzucona wartosc zmienila automatyke");
  shDeliver("basen/prog_slonca/set", "450"); shRunMs(500);
  shDeliver("basen/min_zysk_dt/set", "1.24"); shRunMs(500);
  shDeliver("basen/czas_przeplukania/set", "5"); shRunMs(500);
  SH_CHECK(shLast("basen/prog_slonca") == "450" && shLast("basen/min_zysk_dt") == "1.2" && shLast("basen/czas_przeplukania") == "5",
           "ustawienia automatyki nie przyjete");
  SH_CHECK(solar.params().sunStartWm2 == 450 && solar.params().dtMinTenths == 12 && solar.params().flushMs == 5UL * 60000UL,
           "automatyka bez nowych parametrow");
  SH_CHECK((size_t)Preferences::writes == nvsWrites, "zapis do NVS przed uplywem 10 s");
  shDeliver("basen/kalibracja_pv/set", "100"); shRunMs(500);
  SH_CHECK(Preferences::db.count("pool/pv_ma") == 0, "kalibracja zapisana do NVS przed uplywem 10 s");
  shRunMs(15500);   // nastepny odczyt PV: 100 mA przy kalibracji 100 mA = 1000 W/m2
  SH_CHECK(shLast("basen/kalibracja_pv") == "100" && shLast("basen/naslonecznienie") == "1000", "kalibracja PV nie dziala");
  shRunMs(11000);
  SH_CHECK(Preferences::db["pool/sun_wm2"] == 450 && Preferences::db["pool/pv_ma"] == 100 && Preferences::db["pool/dt_min"] == 12 &&
           Preferences::db["pool/flush_min"] == 5, "ustawienia nie zapisane do NVS po 10 s");
  reset(ESP_RST_POWERON);
  SH_CHECK(shLast("basen/prog_slonca") == "450" && shLast("basen/kalibracja_pv") == "100" &&
           shLast("basen/min_zysk_dt") == "1.2" && shLast("basen/czas_przeplukania") == "5", "ustawienia nie przetrwaly restartu");
  SH_CHECK(solar.params().sunStartWm2 == 450 && solar.params().flushMs == 5UL * 60000UL, "automatyka po restarcie bez ustawien z NVS");
  // U-1 z przegladu #92: koniec OTA zapisuje zmiane do NVS od razu (restart po OTA nastepuje przed uplywem 10 s)
  shDeliver("basen/prog_slonca/set", "500"); shRunMs(500);
  SH_CHECK(Preferences::db["pool/sun_wm2"] == 450, "prog zapisany do NVS przed uplywem 10 s");
  SH_CHECK((bool)ArduinoOTA.endCb, "brak obslugi konca OTA");
  if (ArduinoOTA.endCb) ArduinoOTA.endCb();
  SH_CHECK(Preferences::db["pool/sun_wm2"] == 500, "koniec OTA nie zapisal ustawien do NVS");

  if (g_shFails) return 1;
  printf("scenariusze basenu OK\n");
  return 0;
}
