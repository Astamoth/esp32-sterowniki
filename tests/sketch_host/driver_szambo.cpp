// Scenariusz awarii czujnika szamba na komputerze (atrapy): dobry pomiar -> odlaczony czujnik (brak echa) ->
// po FAIL_BLOCKS_LIMIT blednych blokach flaga LEVEL_FAIL ("Problem sterownika") i puste stany pomiarow ->
// czujnik wraca, "zmierz" z konsoli -> wynik i koniec problemu. Pojedynczy blad nie publikuje starego wyniku.
#include <ControllerCore.h>
#include <string>
#include <vector>
#include <cstdio>

void setup();
void loop();
extern CcApp app;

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

  // kolejne proby co 10 min: po 6 blednych blokach LEVEL_FAIL i puste stany
  runMs(55UL * 60UL * 1000UL);
  CHECK(last("szambo/diagnostics/problem") == "ON", "brak Problemu sterownika po 6 bledach");
  CHECK(last("szambo/diagnostics/problem_reason").find("LEVEL_FAIL") != std::string::npos, "opis problemu bez LEVEL_FAIL");
  CHECK(last("szambo/diagnostics/bledy_pomiaru") == "6" || last("szambo/diagnostics/bledy_pomiaru") == "7", "licznik bledow");
  CHECK(countPub("szambo/napelnienie", "None", mark) >= 1 && last("szambo/napelnienie") == "None", "brak pustego stanu napelnienia");
  CHECK(last("szambo/odleglosc") == "None" && last("szambo/objetosc") == "None", "brak pustych stanow pomiarow");

  // czujnik wraca: pomiar na zadanie z konsoli
  g_szNoEcho = false;
  std::string t = "szambo/konsola", p = "zmierz";
  app.client.cb((char*)t.c_str(), (byte*)p.c_str(), (unsigned)p.size());
  runMs(5000);
  CHECK(last("szambo/napelnienie").rfind("5", 0) == 0, "brak wyniku po powrocie czujnika");
  CHECK(last("szambo/diagnostics/stan_pomiaru") == "OK", "stan pomiaru po powrocie");
  CHECK(last("szambo/diagnostics/bledy_pomiaru") == "0", "licznik bledow po powrocie");
  CHECK(last("szambo/diagnostics/problem_reason").find("LEVEL_FAIL") == std::string::npos, "LEVEL_FAIL po powrocie");

  // surowe probki ostatniego bloku: naglowek + 3 linie po 5 probek (bez retained)
  mark = g_mqttLog.size();
  p = "surowe";
  app.client.cb((char*)t.c_str(), (byte*)p.c_str(), (unsigned)p.size());
  runMs(100);
  CHECK(countPub("szambo/konsola/odp", "surowe: 15 probek", mark) == 1, "konsola: brak odpowiedzi na surowe");
  CHECK(countTopic("szambo/konsola/odp", mark) == 4, "konsola: surowe = 4 linie");

  if (fails) return 1;
  printf("scenariusz awarii czujnika szamba OK\n");
  return 0;
}
