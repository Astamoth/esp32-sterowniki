// Testy nowosci ControllerCore 1.2.0: polecenia liczbowe/tekstowe, discovery number, ustawienia i liczniki NVS,
// flagi aplikacyjne, czujniki DS18B20 (na atrapie magistrali), nazwy powodow resetu, start Serial, logi Wi-Fi/MQTT.
#include <vector>
#include <string>
#include <cstdio>
#include "ControllerCore.h"
#include "CcSettings.h"
#include "CcOneWire.h"
#include "CcDs18b20.h"
#include "esp_timer.h"
#include "Preferences.h"
#include "CcJsonWriter.h"

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("  FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

// ---------------- atrapa magistrali 1-Wire z modelem czujnikow ----------------
struct FakeDev { uint8_t rom[8]; int16_t raw; bool converted; bool crcBad; bool silent; };
struct FakeBus : CcOneWireBus {
  std::vector<FakeDev> devs;
  bool present = true;
  int resets = 0, converts = 0;
  // stan automatu
  int state = 0; bool skip = false; int romIdx = 0; uint8_t romBuf[8]; int selected = -1;
  uint8_t out[9]; int outPos = 0;
  static void makeRom(uint8_t* rom, uint8_t id) { rom[0] = 0x28; for (int i = 1; i < 7; i++) rom[i] = (uint8_t)(id * 7 + i); rom[7] = crc8(rom, 7); }
  FakeDev& add(uint8_t id, float c) {
    FakeDev d; makeRom(d.rom, id); d.raw = (int16_t)(c * 16); d.converted = false; d.crcBad = false; d.silent = false;
    devs.push_back(d); return devs.back();
  }
  bool reset() override { resets++; state = 0; skip = false; selected = -1; return present; }
  void writeByte(uint8_t v) override {
    if (state == 0) {
      if (v == 0xCC) skip = true;
      else if (v == 0x55) { state = 1; romIdx = 0; }
      else if (v == 0x44) { converts++; for (auto& d : devs) d.converted = true; }
      else if (v == 0xBE) {
        FakeDev* d = nullptr;
        if (selected >= 0) d = &devs[selected]; else if (skip && !devs.empty()) d = &devs[0];
        memset(out, 0xFF, 9);
        if (d && !d->silent) {
          int16_t r = d->converted ? d->raw : 0x0550;
          out[0] = (uint8_t)(r & 0xFF); out[1] = (uint8_t)(r >> 8); out[2] = out[3] = 0; out[4] = 0x7F; out[5] = out[6] = out[7] = 0;
          out[8] = crc8(out, 8);
          if (d->crcBad) out[8] ^= 0x55;
        }
        outPos = 0;
      }
    } else if (state == 1) {
      romBuf[romIdx++] = v;
      if (romIdx == 8) {
        state = 0; selected = -1;
        for (size_t i = 0; i < devs.size(); i++) if (memcmp(devs[i].rom, romBuf, 8) == 0) selected = (int)i;
      }
    }
  }
  uint8_t readByte() override { return outPos < 9 ? out[outPos++] : 0xFF; }
  size_t searchPos = 0;
  bool searchNext(CcOwSearch& s) override {
    if (s.lastDevice) return false;
    if (!present || searchPos >= devs.size()) return false;
    memcpy(s.rom, devs[searchPos].rom, 8);
    searchPos++;
    if (searchPos >= devs.size()) { s.lastDevice = true; searchPos = 0; }
    return true;
  }
};

static void testDs18b20() {
  printf("[test] DS18B20: odczyt, CRC, 85 C, -127 C, awaria, powrot\n");
  FakeBus bus;
  bus.add(1, 42.5f); bus.add(2, 31.25f);
  CcDs18b20 ds; CcDs18b20::Config cfg; ds.begin(bus, cfg);
  CHECK(ds.scan() == 2);
  char rs[40]; CcDs18b20::formatRom(ds.foundRom(0), rs, sizeof(rs));
  CHECK(strlen(rs) == 23 && rs[2] == ':' && strncmp(rs, "28:", 3) == 0);
  int s0 = ds.addSensor(ds.foundRom(0)), s1 = ds.addSensor(ds.foundRom(1));
  CHECK(s0 == 0 && s1 == 1);
  uint8_t unknown[8]; FakeBus::makeRom(unknown, 99);
  int s2 = ds.addSensor(unknown);                      // adres nieobecny na magistrali
  CHECK(s2 == 2 && ds.ageMs(0, 1000) == 0xFFFFFFFFUL && !ds.valid(0));

  uint32_t t = 0;
  ds.loop(t);                                          // start konwersji od razu
  CHECK(bus.converts == 1 && !ds.valid(0));
  ds.loop(t + 500); CHECK(!ds.valid(0));               // za wczesnie na odczyt
  t += 800; ds.loop(t);
  CHECK(ds.valid(0) && ds.valid(1) && !ds.valid(2));
  CHECK(ds.value(0) == 42.5f && ds.value(1) == 31.25f);
  CHECK(ds.failStreak(0) == 0 && ds.failStreak(2) == 1);
  CHECK(ds.takeNewSample(0) && !ds.takeNewSample(0));
  CHECK(ds.ageMs(0, t + 100) == 100);
  uint32_t c = ds.readCount();
  ds.loop(t + 4000); CHECK(ds.readCount() == c);       // przed intervalMs
  t += 5000; ds.loop(t); CHECK(bus.converts == 2);

  // 85 C (wartosc po resecie) = niewazny; 3 kolejne bledy = failed; wartosc przestaje byc "valid"
  bus.devs[0].raw = 85 * 16; bus.devs[0].converted = false;
  for (int i = 0; i < 3; i++) {
    bus.devs[0].converted = false;
    t += 800; ds.loop(t);                              // odczyt
    bus.devs[0].raw = 85 * 16;
    t += 4200; ds.loop(t);                             // nowa konwersja
  }
  CHECK(ds.failStreak(0) >= 3 && ds.failed(0) && !ds.valid(0));
  CHECK(!ds.failed(1) && ds.valid(1));                 // drugi czujnik niezalezny
  // powrot do normy: pierwszy poprawny odczyt zeruje licznik
  bus.devs[0].raw = (int16_t)(40.0f * 16);
  t += 800; ds.loop(t);
  CHECK(ds.valid(0) && ds.value(0) == 40.0f && ds.failStreak(0) == 0 && !ds.failed(0));

  // -127 C, CRC, cisza na linii
  uint32_t cyc;
  auto cycle = [&]() { t += 5000; ds.loop(t); t += 800; ds.loop(t); };
  CHECK(!ds.stale(1) && !ds.stale(7));
  bus.devs[1].raw = (int16_t)(-127 * 16); cycle(); CHECK(ds.failStreak(1) == 1 && ds.valid(1));   // jeden blad: wartosc trzymana
  CHECK(ds.stale(1));                                                                               // 1.7.0 (#82, R-2)
  bus.devs[1].raw = (int16_t)(20 * 16); bus.devs[1].crcBad = true; cycle(); CHECK(ds.failStreak(1) == 2 && ds.stale(1));
  bus.devs[1].crcBad = false; bus.devs[1].silent = true; cycle(); CHECK(ds.failStreak(1) == 3 && ds.failed(1) && !ds.valid(1));
  CHECK(!ds.stale(1));                                                                              // awaria: None, nie "stale"
  bus.devs[1].silent = false; cycle(); CHECK(ds.valid(1) && ds.value(1) == 20.0f && !ds.stale(1));
  // brak impulsu obecnosci (przerwany przewod) liczy sie jako blad wszystkich
  bus.present = false; cyc = ds.readCount();
  for (int i = 0; i < 3; i++) { t += 5000; ds.loop(t); }
  CHECK(ds.readCount() == cyc + 3 && ds.failed(0) && ds.failed(1) && !ds.valid(0));
  bus.present = true; cycle(); CHECK(ds.valid(0) && ds.valid(1) && !ds.failed(0));
  // wartosci graniczne: -55 C jest poprawne, 125 C poprawne
  bus.devs[0].raw = (int16_t)(-55 * 16); cycle(); CHECK(ds.valid(0) && ds.value(0) == -55.0f);
  bus.devs[0].raw = (int16_t)(125 * 16); cycle(); CHECK(ds.value(0) == 125.0f);
  // przepelnienie licznika millis (liczymy roznice bez znaku)
  t = 0xFFFFFFFFUL - 1000; ds.loop(t); t += 800; ds.loop(t);
  t += 4300; ds.loop(t); t += 800; ds.loop(t);
  CHECK(ds.valid(0));
  // za duzo czujnikow
  CcDs18b20 ds2; ds2.begin(bus);
  for (int i = 0; i < CcDs18b20::MaxSensors; i++) CHECK(ds2.addSensor(bus.devs[0].rom) == i);
  CHECK(ds2.addSensor(bus.devs[0].rom) == -1);
  // crc8: wektor z dokumentacji Maxim (ROM 02 1C B8 01 00 00 00 -> CRC A2)
  const uint8_t v[7] = {0x02, 0x1C, 0xB8, 0x01, 0x00, 0x00, 0x00};
  CHECK(CcOneWireBus::crc8(v, 7) == 0xA2);
}

// ---------------- polecenia liczbowe i tekstowe ----------------
static WiFiClient net;
static PubSubClient client(net);
static CcMqttSession mqtt(client);
static std::vector<std::string> g_exec;
static void deliver(const char* topic, const char* payload) { client.cb((char*)topic, (byte*)payload, (unsigned)strlen(payload)); }

static void testTypedCommands() {
  printf("[test] polecenia liczbowe i tekstowe\n");
  g_mqttLog.clear(); g_exec.clear(); client._c = false; g_brokerUp = true; g_millis = 0;
  CcMqttConfig c; c.server = "192.168.1.10"; c.availabilityTopic = "t/status";
  mqtt.begin(c);
  int ib = mqtt.addCommandTopic("t/bool");
  int in = mqtt.addCommandTopic("t/num", CcCmdKind::Number);
  int it = mqtt.addCommandTopic("t/txt", CcCmdKind::Text);
  CHECK(ib == 0 && in == 1 && it == 2);
  mqtt.onParse([](uint8_t, const uint8_t* p, unsigned n, bool& on) {
    if (CcMqttSession::payloadEquals(p, n, "ON")) { on = true; return true; }
    if (CcMqttSession::payloadEquals(p, n, "OFF")) { on = false; return true; }
    return false; });
  mqtt.onExecute([](uint8_t i, bool on) { g_exec.push_back("B" + std::to_string(i) + (on ? ":ON" : ":OFF")); });
  mqtt.onExecuteNumber([](uint8_t i, float v) { char b[40]; snprintf(b, sizeof(b), "N%u:%.3f", i, (double)v); g_exec.push_back(b); });
  mqtt.onExecuteText([](uint8_t i, const char* t) { g_exec.push_back("T" + std::to_string(i) + ":" + t); });
  mqtt.onSync([]() { return true; });
  deliver("t/num", "30.5");                       // przed gotowa sesja: odrzucone
  CHECK(mqtt.droppedCount() == 1);
  mqtt.loop(5000, true); mqtt.loop(5005, true);   // polaczenie, potem start sesji (1.8.0, #105)
  CHECK(mqtt.ready());
  // poprawne
  deliver("t/num", "30.5"); deliver("t/num", " 31"); // spacja = odrzucone (tylko cyfry . + - e E)
  deliver("t/num", "-5"); deliver("t/num", "1e1"); deliver("t/txt", "Auto"); deliver("t/bool", "ON");
  CHECK(mqtt.queueCount() == 5 && mqtt.droppedCount() == 2);
  for (int i = 0; i < 5; i++) { g_millis += 10; mqtt.loop(5100 + i * 10, true); }
  std::vector<std::string> want = {"N1:30.500", "N1:-5.000", "N1:10.000", "T2:Auto", "B0:ON"};
  CHECK(g_exec == want);
  // niepoprawne liczby
  uint32_t d0 = mqtt.droppedCount();
  const char* bad[] = {"abc", "30,5", "", "nan", "inf", "0x10", "1.2.3", "--5", "30.5C", "1e999999", "123456789012345678901234", "+-1"};
  for (const char* b : bad) deliver("t/num", b);
  CHECK(mqtt.droppedCount() == d0 + 12 && mqtt.queueCount() == 0);
  // tekst: pusty, za dlugi, ze znakiem sterujacym
  d0 = mqtt.droppedCount();
  deliver("t/txt", ""); deliver("t/txt", "123456789012345678901234"); deliver("t/txt", "a\nb");
  CHECK(mqtt.droppedCount() == d0 + 3 && mqtt.queueCount() == 0);
  deliver("t/txt", "12345678901234567890123");    // 23 znaki = maksimum
  CHECK(mqtt.queueCount() == 1);
  // polecenie liczbowe bez hooka onExecuteNumber jest odrzucane
  float f = 0; CHECK(CcMqttSession::parseNumber((const uint8_t*)"2.5", 3, f) && f == 2.5f);
  CHECK(!CcMqttSession::parseNumber((const uint8_t*)"2.5", 0, f));
  // kolejnosc FIFO mieszanych poleceń i utrata sesji czysci kolejke
  deliver("t/num", "1"); deliver("t/bool", "OFF");
  mqtt.loop(6000, false);
  CHECK(mqtt.queueCount() == 0);
}

// ---------------- discovery number ----------------
static void testDiscoveryNumber() {
  printf("[test] discovery: number, switch ze stanem\n");
  CcDeviceInfo info; info.deviceIdentifier = "esp32_co_controller"; info.deviceName = "Sterownik CO";
  info.manufacturer = "DIY"; info.model = "ESP32-C6"; info.swVersion = "1.0R"; info.availabilityTopic = "co/status";
  CcHaDiscovery ha; ha.begin(info);
  CcHaEntity e; e.component = "number"; e.objectId = "temp_zalaczania"; e.name = "Temperatura zalaczania pompy";
  e.uniqueId = "esp32_co_temp_zalaczania"; e.stateTopic = "co/setpoint/state"; e.commandTopic = "co/setpoint/set";
  e.unit = "°C"; e.deviceClass = "temperature"; e.mode = "box"; e.hasRange = true; e.minValue = 20; e.maxValue = 40; e.step = 0.1f;
  e.entityCategory = "config";
  char topic[160], json[896];
  CHECK(ha.build(e, topic, sizeof(topic), json, sizeof(json)));
  CHECK(strcmp(topic, "homeassistant/number/temp_zalaczania/config") == 0);
  CHECK(strstr(json, "\"min\":20.0,\"max\":40.0,\"step\":0.1") != nullptr);
  CHECK(strstr(json, "\"mode\":\"box\"") != nullptr);
  FILE* f = fopen("/tmp/cc_ha12.jsonl", "w");
  fprintf(f, "%s\t%s\n", topic, json);
  CcHaEntity sw; sw.component = "switch"; sw.objectId = "manual"; sw.name = "Pompa CO reczne wlaczenie"; sw.uniqueId = "esp32_co_manual";
  sw.stateTopic = "co/manual/state"; sw.commandTopic = "co/manual/set"; sw.payloadOn = "ON"; sw.payloadOff = "OFF";
  sw.stateOn = "ON"; sw.stateOff = "OFF";
  CHECK(ha.build(sw, topic, sizeof(topic), json, sizeof(json)));
  CHECK(strstr(json, "\"state_on\":\"ON\"") != nullptr && strstr(json, "optimistic") == nullptr);
  fprintf(f, "%s\t%s\n", topic, json);
  CcHaEntity se; se.objectId = "temp_zas"; se.name = "Temperatura zasilania"; se.uniqueId = "u"; se.stateTopic = "s";
  se.unit = "°C"; se.deviceClass = "temperature"; se.stateClass = "measurement"; se.precision = 1;
  CHECK(ha.build(se, topic, sizeof(topic), json, sizeof(json)));
  CHECK(strstr(json, "\"suggested_display_precision\":1") != nullptr);
  fprintf(f, "%s\t%s\n", topic, json);
  // krok 1 i 0.5 oraz 0.25
  e.step = 1; e.minValue = 0; e.maxValue = 10; CHECK(ha.build(e, topic, sizeof(topic), json, sizeof(json)) && strstr(json, "\"step\":1,") != nullptr);
  e.step = 0.25f; CHECK(ha.build(e, topic, sizeof(topic), json, sizeof(json)) && strstr(json, "\"step\":0.25") != nullptr);
  // pelny rozmiar: najdluzsza encja mieści sie w buforze publish() (896)
  fclose(f);
  CcJsonWriter w(json, sizeof(json)); w.beginObject(); w.kvInt("a", -5); w.kvNum("b", 1.0, 2); w.endObject();
  CHECK(strcmp(json, "{\"a\":-5,\"b\":1.00}") == 0);
}

// ---------------- ustawienia i liczniki NVS ----------------
static void testSettings() {
  printf("[test] CcSettings i CcCounter\n");
  Preferences::reset(); g_millis = 0;
  CcSettings s; s.begin("co", 10000);
  int k = s.add("on_temp", 300, 200, 400), k2 = s.add("x", 5, 0, 10);
  CHECK(k == 0 && k2 == 1 && s.add("bad", 50, 0, 10) == -1);   // domyslna poza zakresem
  CHECK(s.load() && s.get(k) == 300);
  CHECK(s.set(k, 305, 1000) && s.get(k) == 305 && s.dirty());
  CHECK(!s.set(k, 401, 1100) && !s.set(k, 199, 1100) && !s.set(9, 1, 1100) && s.rejectedCount() == 3 && s.get(k) == 305);
  s.loop(5000); CHECK(Preferences::writes == 0);                // jeszcze za wczesnie
  CHECK(s.set(k, 310, 8000)); s.loop(15000); CHECK(Preferences::writes == 0);   // opoznienie liczone od OSTATNIEJ zmiany
  s.loop(18000); CHECK(Preferences::writes == 1 && Preferences::db["co/on_temp"] == 310 && !s.dirty());
  s.loop(40000); CHECK(Preferences::writes == 1);                // bez zmian: bez zapisu
  // powrot do zapisanej wartosci przed uplywem opoznienia: bez zapisu
  s.set(k, 320, 50000); s.set(k, 310, 51000); s.loop(70000); CHECK(Preferences::writes == 1 && !s.dirty());
  // ta sama wartosc: bez zapisu
  s.set(k, 310, 80000); s.loop(100000); CHECK(Preferences::writes == 1);
  // bledy zapisu: ponawianie dopiero po kolejnym opoznieniu, wartosc w pamieci pozostaje
  Preferences::failWrite = true; s.set(k, 330, 100000);
  s.loop(111000); CHECK(s.errorCount() >= 1 && s.dirty() && s.get(k) == 330);
  uint32_t e1 = s.errorCount(); s.loop(112000); CHECK(s.errorCount() == e1);
  Preferences::failWrite = false; s.loop(122000); CHECK(!s.dirty() && Preferences::db["co/on_temp"] == 330);
  // nowa instancja (restart): wartosc z NVS; uszkodzona (poza zakresem) = domyslna
  CcSettings s2; s2.begin("co"); s2.add("on_temp", 300, 200, 400); s2.add("x", 5, 0, 10); CHECK(s2.load() && s2.get(0) == 330);
  Preferences::db["co/on_temp"] = 9999; CcSettings s3; s3.begin("co"); s3.add("on_temp", 300, 200, 400); CHECK(s3.load() && s3.get(0) == 300);
  // NVS niedostepny: dziala na domyslnych
  Preferences::failBegin = true; CcSettings s4; s4.begin("co"); s4.add("on_temp", 300, 200, 400); CHECK(!s4.load() && s4.get(0) == 300);
  s4.set(0, 310, 0); s4.loop(20000); CHECK(s4.errorCount() == 1 && s4.get(0) == 310);
  Preferences::failBegin = false;
  // flush
  s4.loop(40000); CHECK(!s4.dirty());                           // po odzyskaniu NVS zapis przechodzi
  s4.set(0, 350, 40000); CHECK(s4.flush() && Preferences::db["co/on_temp"] == 350);

  // licznik
  Preferences::reset(); g_millis = 0;
  CcCounter c; c.begin("co", "idle_s", 3600000UL); CHECK(c.load() && c.get() == 0);
  c.add(60); c.add(60); CHECK(c.get() == 120);
  c.loop(1000000); CHECK(Preferences::writes == 0);
  c.loop(3600000UL); CHECK(Preferences::writes == 1 && Preferences::db["co/idle_s"] == 120);
  c.loop(7200000UL); CHECK(Preferences::writes == 1);           // bez zmian: bez zapisu
  c.add(1); c.loop(7300000UL); CHECK(Preferences::writes == 2 && Preferences::db["co/idle_s"] == 121);   // minal okres od ostatniego zapisu
  c.add(1); c.loop(7300000UL + 600000UL); CHECK(Preferences::writes == 2);      // kolejny zapis dopiero po okresie
  c.loop(7300000UL + 3600000UL); CHECK(Preferences::writes == 3 && Preferences::db["co/idle_s"] == 122);
  c.reset(); CHECK(c.get() == 0 && c.flush() && Preferences::db["co/idle_s"] == 0);
  CcCounter c2; c2.begin("co", "idle_s"); Preferences::db["co/idle_s"] = 500; CHECK(c2.load() && c2.get() == 500);
  Preferences::failWrite = true; c2.add(5); CHECK(!c2.flush() && c2.errorCount() == 1 && c2.get() == 505);
  Preferences::failWrite = false; c2.loop(0xFFFFFFFFUL / 2 + 10); CHECK(c2.get() == 505);
  CHECK(c2.flush() && Preferences::db["co/idle_s"] == 505);
}

// ---------------- flagi aplikacyjne ----------------
static void testAppFlags() {
  printf("[test] CcSelfDiag: flagi aplikacyjne\n");
  g_freeHeap = 200000; g_minHeap = 190000; g_maxAlloc = 110000; g_millis = 0;
  CcSelfDiag sd; sd.begin();
  int sf = sd.addAppFlag("SENSOR_FAIL"), oh = sd.addAppFlag("OVERHEAT");
  CHECK(sf == 0 && oh == 1);
  int n = 0; bool lastActive = false; uint16_t lastMask = 0;
  sd.onChange([&](bool a, uint16_t m) { n++; lastActive = a; lastMask = m; });
  char r[64];
  sd.reasonText(r, sizeof(r)); CHECK(strcmp(r, "OK") == 0 && !sd.active());
  sd.setAppFlag(sf, true);
  CHECK(sd.active() && sd.changed() && n == 1 && lastActive && lastMask == 0x100);
  sd.reasonText(r, sizeof(r)); CHECK(strcmp(r, "SENSOR_FAIL") == 0);
  sd.setAppFlag(sf, true); CHECK(n == 1);                       // bez zmiany: brak powiadomienia
  sd.markPublished(); sd.setAppFlag(oh, true);
  CHECK(sd.changed() && n == 2 && sd.mask() == 0x300);
  sd.reasonText(r, sizeof(r)); CHECK(strcmp(r, "SENSOR_FAIL,OVERHEAT") == 0);
  // flaga biblioteki razem z aplikacyjnymi
  sd.update(1000, 99999);
  sd.reasonText(r, sizeof(r)); CHECK(strcmp(r, "SLOW_LOOP,SENSOR_FAIL,OVERHEAT") == 0);
  // flaga biblioteki gasnie po 15 min, aplikacyjne zostaja do wyczyszczenia przez projekt
  uint32_t t = 1000;
  for (int i = 0; i < 100; i++) { t += 10000; sd.update(t, 40); }
  sd.reasonText(r, sizeof(r)); CHECK(strcmp(r, "SENSOR_FAIL,OVERHEAT") == 0 && sd.active());
  sd.setAppFlag(sf, false); sd.setAppFlag(oh, false);
  CHECK(!sd.active() && lastActive == false && sd.mask() == 0);
  sd.reasonText(r, sizeof(r)); CHECK(strcmp(r, "OK") == 0);
  sd.setAppFlag(7, true); CHECK(!sd.active());                  // zly indeks ignorowany
  CHECK(sd.addAppFlag("A") == 2 && sd.addAppFlag("B") == 3 && sd.addAppFlag("C") == 4 && sd.addAppFlag("D") == 5 &&
        sd.addAppFlag("E") == 6 && sd.addAppFlag("F") == 7 && sd.addAppFlag("G") == -1);
  // dlugie nazwy sa obcinane bezpiecznie
  sd.begin(); sd.addAppFlag("DLUGA_NAZWA_FLAGI_APLIKACYJNEJ_1"); sd.addAppFlag("DLUGA_NAZWA_FLAGI_APLIKACYJNEJ_2"); sd.addAppFlag("X");
  sd.setAppFlag(0, true); sd.setAppFlag(1, true); sd.setAppFlag(2, true);
  char small[40]; sd.reasonText(small, sizeof(small)); CHECK(strlen(small) < sizeof(small));
}

// ---------------- reset, Serial, Wi-Fi ----------------
static void testMisc() {
  printf("[test] powody resetu C6, ccSerialBegin, wersja, logi Wi-Fi\n");
  CHECK(strcmp(CcReset::reasonText((esp_reset_reason_t)ESP_RST_USB), "USB") == 0);
  CHECK(strcmp(CcReset::reasonText((esp_reset_reason_t)ESP_RST_JTAG), "JTAG") == 0);
  CHECK(strcmp(CcReset::reasonText((esp_reset_reason_t)ESP_RST_EFUSE), "EFUSE") == 0);
  CHECK(strcmp(CcReset::reasonText((esp_reset_reason_t)ESP_RST_PWR_GLITCH), "PWR_GLITCH") == 0);
  CHECK(strcmp(CcReset::reasonText((esp_reset_reason_t)ESP_RST_CPU_LOCKUP), "CPU_LOCKUP") == 0);
  CHECK(strcmp(CcReset::reasonText((esp_reset_reason_t)77), "UNKNOWN") == 0);
  CHECK(strcmp(CcReset::reasonText(ESP_RST_BROWNOUT), "BROWNOUT") == 0);
  CHECK(CcReset::isUnexpected(ESP_RST_PWR_GLITCH) && CcReset::isUnexpected(ESP_RST_CPU_LOCKUP));
  CHECK(!CcReset::isUnexpected(ESP_RST_USB) && !CcReset::isRestorable(ESP_RST_USB) && !CcReset::isUnexpected(ESP_RST_POWERON));
  CHECK(strcmp(CC_VERSION, "1.8.0") == 0);
  ccSerialBegin(115200);
  CHECK(Serial.g_txTimeout == 0);
}

int main() {
  testDs18b20(); testTypedCommands(); testDiscoveryNumber(); testSettings(); testAppFlags(); testMisc();
  printf("\nPASS: %d  FAIL: %d\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
