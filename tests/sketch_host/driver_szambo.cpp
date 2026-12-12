// Scenariusz awarii czujnika szamba na komputerze (atrapy): dobry pomiar -> odlaczony czujnik (brak echa) ->
// po FAIL_BLOCKS_LIMIT blednych blokach flaga SENSOR_FAIL ("Problem sterownika") i puste stany pomiarow ->
// czujnik wraca, "zmierz" z konsoli -> wynik i koniec problemu. Pojedynczy blad nie publikuje starego wyniku.
// Konfiguracja z HA (#90): zla wartosc, zly uklad pol, przeliczenie od razu, zapis do NVS po 10 s, interwal, restart,
// zmiana ustawien w czasie awarii czujnika.
#include "sh_common.h"
#include <Preferences.h>
#include <string>
#include <vector>
#include <cstdio>


static int fails = 0;
#define CHECK(c, msg) do { if (!(c)) { printf("FAIL: %s\n", msg); fails++; } } while (0)

static size_t countPub(const std::string& topic, const std::string& payload, size_t from) {
  size_t n = 0;
  std::string pfx = "PUB\t" + topic + "\t" + payload;
  for (size_t i = from; i < g_mqttLog.size(); i++)
    if (g_mqttLog[i].rfind(pfx, 0) == 0) n++;
  return n;
}
static size_t countTopic(const std::string& topic, size_t from) { return countPub(topic, "", from); }
static std::string last(const std::string& topic) {
  std::string pfx = "PUB\t" + topic + "\t", v = "?";
  for (const std::string& l : g_mqttLog)
    if (l.rfind(pfx, 0) == 0) { v = l.substr(pfx.size()); v = v.substr(0, v.find('\t')); }
  return v;
}
static void runMs(uint32_t ms) { uint32_t end = g_millis + ms; while ((int32_t)(g_millis - end) < 0) loop(); }

int main() {
  shTimeInit();
  g_wifiStatus = WL_CONNECTED;
  g_brokerUp = true;
  setup();
  runMs(20000);
  CHECK(app.ready(), "sesja MQTT niegotowa");
  CHECK(last("szambo/napelnienie").rfind("5", 0) == 0, "brak pierwszego wyniku ok. 50 %");
  CHECK(last("szambo/diagnostics/problem") == "OFF", "problem na starcie");

  // czujnik odlaczony: 1. bledny blok przy nastepnym pomiarze godzinowym
  g_szNoEcho = true;
  size_t mark = g_mqttLog.size();
  runMs(60UL * 60UL * 1000UL);
  CHECK(last("szambo/diagnostics/stan_pomiaru") == "BRAK_ECHA", "stan pomiaru po bledzie");
  CHECK(countTopic("szambo/napelnienie", mark) == 0, "pojedynczy blad opublikowal wynik");
  CHECK(last("szambo/diagnostics/problem") == "OFF", "problem po pojedynczym bledzie");

  // kolejne proby co 10 min: po 6 blednych blokach SENSOR_FAIL i puste stany
  runMs(55UL * 60UL * 1000UL);
  CHECK(last("szambo/diagnostics/problem") == "ON", "brak Problemu sterownika po 6 bledach");
  CHECK(last("szambo/diagnostics/problem_reason").find("SENSOR_FAIL") != std::string::npos, "opis problemu bez SENSOR_FAIL");
  CHECK(countPub("szambo/napelnienie", "None", mark) >= 1 && last("szambo/napelnienie") == "None", "brak pustego stanu napelnienia");
  CHECK(last("szambo/odleglosc") == "None" && last("szambo/objetosc") == "None", "brak pustych stanow pomiarow");

  // czujnik wraca: pomiar na zadanie z konsoli
  g_szNoEcho = false;
  std::string t = "szambo/konsola", p = "zmierz";
  app.client.cb((char*)t.c_str(), (byte*)p.c_str(), (unsigned)p.size());
  runMs(5000);
  CHECK(last("szambo/napelnienie").rfind("5", 0) == 0, "brak wyniku po powrocie czujnika");
  CHECK(last("szambo/diagnostics/stan_pomiaru") == "OK", "stan pomiaru po powrocie");
  // licznik kolejnych bledow tylko w konsoli (#90: bez encji diagnostycznej)
  size_t m0 = g_mqttLog.size();
  p = "pomiar";
  app.client.cb((char*)t.c_str(), (byte*)p.c_str(), (unsigned)p.size());
  runMs(100);
  CHECK(countPub("szambo/konsola/odp", "pomiar: OK", m0) == 1, "konsola: pomiar bez stanu OK");
  bool zero = false;
  for (size_t i = m0; i < g_mqttLog.size(); i++) if (g_mqttLog[i].find("bledy 0/6") != std::string::npos) zero = true;
  CHECK(zero, "konsola: licznik bledow po powrocie nie 0/6");
  CHECK(countTopic("szambo/diagnostics/bledy_pomiaru", 0) == 0 && countTopic("szambo/diagnostics/probki_pomiaru", 0) == 0,
        "encje probek i bledow nadal publikowane (#90)");
  CHECK(last("szambo/diagnostics/problem_reason").find("SENSOR_FAIL") == std::string::npos, "SENSOR_FAIL po powrocie");

  // surowe probki ostatniego bloku: naglowek + 3 linie po 5 probek (bez retained)
  mark = g_mqttLog.size();
  p = "surowe";
  app.client.cb((char*)t.c_str(), (byte*)p.c_str(), (unsigned)p.size());
  runMs(100);
  CHECK(countPub("szambo/konsola/odp", "surowe: 15 probek", mark) == 1, "konsola: brak odpowiedzi na surowe");
  CHECK(countTopic("szambo/konsola/odp", mark) == 4, "konsola: surowe = 4 linie");

  // ---------------- KONFIGURACJA Z HA (#90) ----------------
  // stan poczatkowy: domyslne (dno 145 cm, 100 % = 120 cm, 10000 L, 60 min); atrapa ok. 85 cm -> 60 cm cieczy, 50 %
  CHECK(last("szambo/odleglosc_dna") == "145" && last("szambo/poziom_100") == "120", "domyslna geometria");
  CHECK(last("szambo/pojemnosc") == "10000" && last("szambo/interwal_pomiaru") == "60", "domyslna pojemnosc i interwal");
  auto set = [&](const char* key, const char* val) {
    std::string topic = std::string("szambo/") + key + "/set", payload = val;
    app.client.cb((char*)topic.c_str(), (byte*)payload.c_str(), (unsigned)payload.size());
    runMs(200);
  };

  // wartosc spoza zakresu: odrzucona, stan publikowany ponownie (pole w HA wraca do obecnej)
  mark = g_mqttLog.size();
  set("odleglosc_dna", "500");
  CHECK(countPub("szambo/odleglosc_dna", "145", mark) == 1, "dno 500: pole nie cofniete");
  set("interwal_pomiaru", "10"); set("pojemnosc", "1e30");
  CHECK(countPub("szambo/interwal_pomiaru", "60", mark) == 1 && countPub("szambo/pojemnosc", "10000", mark) == 1,
        "wartosc poza zakresem przyjeta albo pole nie cofniete");
  // wartosc nieliczbowa: odrzucona juz przy parsowaniu (licznik odrzuconych polecen), bez publikacji i bez zmiany
  mark = g_mqttLog.size();
  uint32_t dropped = app.mqtt.droppedCount();
  set("interwal_pomiaru", "nan"); set("pojemnosc", "2,5");
  CHECK(app.mqtt.droppedCount() == dropped + 2, "wartosc nieliczbowa nie odrzucona przy parsowaniu");
  CHECK(countTopic("szambo/interwal_pomiaru", mark) == 0 && countTopic("szambo/pojemnosc", mark) == 0,
        "wartosc nieliczbowa: publikacja stanu");
  CHECK(last("szambo/interwal_pomiaru") == "60" && last("szambo/pojemnosc") == "10000", "wartosc nieliczbowa przyjeta");

  // zly uklad pol: glowica mniej niz 20 cm nad poziomem 100 % -> odrzucone, obie wartosci bez zmian
  mark = g_mqttLog.size();
  set("poziom_100", "130");   // 145 - 130 = 15 cm
  set("odleglosc_dna", "139");   // 139 - 120 = 19 cm
  CHECK(countPub("szambo/poziom_100", "120", mark) == 1 && countPub("szambo/odleglosc_dna", "145", mark) == 1,
        "zly uklad pol przyjety albo pole nie cofniete");
  CHECK(countTopic("szambo/napelnienie", mark) == 0, "odrzucona geometria opublikowala napelnienie");
  set("poziom_100", "125");   // dokladnie 20 cm: przyjete
  CHECK(last("szambo/poziom_100") == "125", "granica martwej strefy (20 cm) odrzucona");

  // poprawna zmiana: przeliczenie od razu z ostatniej dobrej odleglosci, bez ponownej publikacji odleglosci
  mark = g_mqttLog.size();
  size_t nvsWrites = (size_t)Preferences::writes;
  set("poziom_100", "100");   // 60 cm cieczy / 100 cm = 60 %
  CHECK(last("szambo/poziom_100") == "100", "poziom_100 nie przyjety");
  CHECK(last("szambo/napelnienie").rfind("6", 0) == 0 && countTopic("szambo/napelnienie", mark) == 1, "brak przeliczenia na 60 %");
  CHECK(last("szambo/objetosc").rfind("6.", 0) == 0, "objetosc po zmianie 100 %");
  CHECK(countTopic("szambo/odleglosc", mark) == 0, "odleglosc opublikowana ponownie jako swieza");
  set("odleglosc_dna", "165");   // 80 cm cieczy -> 80 %
  CHECK(last("szambo/napelnienie").rfind("8", 0) == 0 && last("szambo/poziom").rfind("8", 0) == 0, "brak przeliczenia po zmianie dna");
  set("pojemnosc", "5000");      // 80 % z 5000 L = 4 m3
  CHECK(last("szambo/objetosc").rfind("4.0", 0) == 0, "objetosc po zmianie pojemnosci");

  // zapis do NVS dopiero 10 s po ostatniej zmianie
  CHECK((size_t)Preferences::writes == nvsWrites, "zapis do NVS przed uplywem 10 s");
  runMs(11000);
  CHECK(Preferences::db["szambo/dno_cm"] == 165 && Preferences::db["szambo/pelny_cm"] == 100 &&
        Preferences::db["szambo/pojemnosc_l"] == 5000, "geometria nie zapisana do NVS po 10 s");

  // interwal 15 min: nastepny blok 15 min po ostatnim (a nie po 60)
  set("interwal_pomiaru", "15");
  CHECK(last("szambo/interwal_pomiaru") == "15", "interwal 15 nie przyjety");
  mark = g_mqttLog.size();
  runMs(15UL * 60UL * 1000UL);
  CHECK(countTopic("szambo/odleglosc", mark) == 1, "brak pomiaru po 15 min");
  runMs(16UL * 60UL * 1000UL);
  CHECK(countTopic("szambo/odleglosc", mark) == 2, "drugi pomiar nie po 15 min");
  CHECK(Preferences::db["szambo/interwal_min"] == 15, "interwal nie zapisany do NVS");

  // restart: ustawienia z NVS, pierwszy pomiar z nowa geometria (85 cm -> 80 cm cieczy z 100 cm = 80 %)
  app.client.disconnect();
  setup();
  mark = g_mqttLog.size();
  runMs(20000);
  CHECK(app.ready(), "sesja po restarcie");
  CHECK(last("szambo/odleglosc_dna") == "165" && last("szambo/poziom_100") == "100" && last("szambo/pojemnosc") == "5000" &&
        last("szambo/interwal_pomiaru") == "15", "ustawienia nie przetrwaly restartu");
  CHECK(countTopic("szambo/napelnienie", mark) >= 1 && last("szambo/napelnienie").rfind("8", 0) == 0, "pomiar po restarcie bez nowej geometrii");

  // uszkodzony zapis (zly uklad pol w NVS): geometria domyslna
  Preferences::db["szambo/dno_cm"] = 110;   // 110 - 100 = 10 cm
  app.client.disconnect();
  setup();
  runMs(20000);
  CHECK(last("szambo/odleglosc_dna") == "145" && last("szambo/poziom_100") == "120", "zly uklad z NVS nie zastapiony domyslnym");

  // zmiana ustawien w czasie awarii czujnika (przeglad #90, S-3): bez publikacji starej wartosci jako swiezej,
  // interwal nie zmienia ponowien po bledzie (10 min), po powrocie czujnika wynik z nowa geometria
  g_szNoEcho = true;
  p = "zmierz";
  app.client.cb((char*)t.c_str(), (byte*)p.c_str(), (unsigned)p.size());
  runMs(65UL * 60UL * 1000UL);
  CHECK(last("szambo/diagnostics/problem_reason").find("SENSOR_FAIL") != std::string::npos, "awaria: brak SENSOR_FAIL");
  CHECK(last("szambo/napelnienie") == "None", "awaria: napelnienie nie None");
  mark = g_mqttLog.size();
  set("poziom_100", "110");
  CHECK(last("szambo/poziom_100") == "110", "awaria: poziom_100 nie przyjety");
  CHECK(countTopic("szambo/napelnienie", mark) == 0 && countTopic("szambo/poziom", mark) == 0 &&
        countTopic("szambo/objetosc", mark) == 0, "awaria: zmiana geometrii opublikowala stary wynik");
  set("interwal_pomiaru", "60");
  mark = g_mqttLog.size();
  runMs(11UL * 60UL * 1000UL);
  CHECK(countPub("szambo/napelnienie", "None", mark) == 1, "awaria: ponowienie nie po 10 min po zmianie interwalu");
  g_szNoEcho = false;
  mark = g_mqttLog.size();
  runMs(11UL * 60UL * 1000UL);
  CHECK(countTopic("szambo/napelnienie", mark) == 1 && last("szambo/napelnienie").rfind("54.", 0) == 0,
        "po powrocie czujnika brak wyniku z nowa geometria (60/110 cm = ok. 54,5 %)");
  CHECK(last("szambo/diagnostics/problem_reason").find("SENSOR_FAIL") == std::string::npos, "SENSOR_FAIL po powrocie");

  if (fails) return 1;
  printf("scenariusz awarii czujnika szamba OK\n");
  return 0;
}
