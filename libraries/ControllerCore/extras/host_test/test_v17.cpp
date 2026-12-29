// Testy ControllerCore 1.7.0: zerowanie licznika startow z konsoli (#67), uplyw czasu w CcSettings/CcCounter (#71, #82).
#include <vector>
#include <string>
#include <cstdio>
#include <cstring>
#include "ControllerCore.h"
#include "Preferences.h"
#include "esp_task_wdt.h"

static int g_fail = 0, g_pass = 0;
#define CHECK(cond) do { if (cond) g_pass++; else { g_fail++; printf("  FAIL line %d: %s\n", __LINE__, #cond); } } while (0)

static int idx(const std::vector<std::string>& v, const std::string& prefix) {
  for (size_t i = 0; i < v.size(); i++) if (v[i].rfind(prefix, 0) == 0) return (int)i;
  return -1;
}
static void deliver(const char* t, const char* p);

static CcApp app;
static void deliver(const char* t, const char* p) { app.client.cb((char*)t, (byte*)p, (unsigned)strlen(p)); }
static void step(uint32_t t) { g_millis = t; app.loopBegin(); app.loopEnd(); }

int main() {
  printf("[test] CcReset::resetBootCount\n");
  Preferences::reset();
  Preferences::db["co/boots"] = 7;
  CHECK(CcReset::incrementBootCount("co", "boots") == 8);
  CHECK(CcReset::resetBootCount("co", "boots") && Preferences::db["co/boots"] == 0 && CcReset::bootCount() == 0);
  CHECK(CcReset::incrementBootCount("co", "boots") == 1);
  Preferences::failBegin = true;
  CHECK(!CcReset::resetBootCount("co", "boots"));
  Preferences::failBegin = false;
  Preferences::failWrite = true;
  CHECK(!CcReset::resetBootCount("co", "boots") && CcReset::bootCount() == 1);
  Preferences::failWrite = false;

  printf("[test] CcApp: zeruj_licznik z konsoli (MQTT i Serial)\n");
  Preferences::reset();
  Preferences::db["pool/boots"] = 120;
  g_millis = 0; g_wifiStatus = WL_CONNECTED; g_brokerUp = true; app.client._c = false;
  CcAppConfig cfg;
  cfg.prefix = "basen"; cfg.swVersion = "5.6R"; cfg.bootNamespace = "pool"; cfg.bootKey = "boots";
  cfg.mqtt.server = "10.0.0.1";
  CHECK(app.beginBoot(cfg) == 121);
  app.begin(cfg);
  step(6000); step(6010);   // polaczenie, potem start sesji (1.8.0, #105)
  CHECK(app.ready());

  // bez "tak": tylko podpowiedz, licznik bez zmian
  g_mqttLog.clear();
  deliver("basen/konsola", "zeruj_licznik");
  step(6100);
  CHECK(Preferences::db["pool/boots"] == 121);
  CHECK(idx(g_mqttLog, "PUB\tbasen/konsola/odp\tzerowanie licznika startow: wyslij \"zeruj_licznik tak\"\t0") >= 0);
  deliver("basen/konsola", "zeruj_licznik nie");
  step(6200);
  CHECK(Preferences::db["pool/boots"] == 121);

  // z "tak": NVS = 0, encja publikowana od razu, odpowiedz
  g_mqttLog.clear();
  deliver("basen/konsola", "zeruj_licznik tak");
  step(6300);
  CHECK(Preferences::db["pool/boots"] == 0 && CcReset::bootCount() == 0);
  int st = idx(g_mqttLog, "PUB\tbasen/diagnostics/boot_count\t0\t1");
  int rp = idx(g_mqttLog, "PUB\tbasen/konsola/odp\tlicznik startow wyzerowany (nastepny start = 1)\t0");
  CHECK(st >= 0 && rp > st);
  // inna przestrzen nietknieta
  CHECK(Preferences::db.count("cc/boots") == 0);

  // pomoc zawiera nowe polecenie
  g_mqttLog.clear();
  deliver("basen/konsola", "pomoc");
  step(6400);
  CHECK(idx(g_mqttLog, "PUB\tbasen/konsola/odp\tpolecenia: encje | usun <typ> <klucz> | discovery | zeruj_licznik tak | pomoc\t0") >= 0);

  // hook szkicu ma pierwszenstwo
  app.console.onCommand([](const char* c, const char*, const CcConsole::ReplyFn& r) {
    if (strcmp(c, "zeruj_licznik") != 0) return false; r("szkic"); return true; });
  Preferences::db["pool/boots"] = 5;
  g_mqttLog.clear();
  deliver("basen/konsola", "zeruj_licznik tak");
  step(6500);
  CHECK(Preferences::db["pool/boots"] == 5 && idx(g_mqttLog, "PUB\tbasen/konsola/odp\tszkic\t0") >= 0);
  app.console.onCommand(nullptr);

  // Serial: zerowanie dziala tez bez sesji MQTT (bez publikacji encji)
  app.client._c = false; g_brokerUp = false;
  step(6600);
  CHECK(!app.ready());
  g_mqttLog.clear();
  Serial.input = "zeruj_licznik tak\n"; Serial.inputPos = 0;
  step(6700);
  Serial.input = nullptr;
  CHECK(Preferences::db["pool/boots"] == 0 && idx(g_mqttLog, "PUB\t") < 0);

  printf("[test] CcSettings/CcCounter: czas polecenia pozniejszy niz now obiegu (#71)\n");
  {
    Preferences::reset();
    CcSettings st; st.begin("co", 10000);
    int k = st.add("on_temp", 300, 200, 400);
    CHECK(st.load());
    uint32_t now = 100000;                 // poczatek obiegu (loopBegin)
    CHECK(st.set((uint8_t)k, 305, now + 3));  // polecenie w loopBegin(): millis() o 3 ms pozniej
    st.loop(now);                          // ten sam obieg: settings.loop(now)
    CHECK(st.writeCount() == 0 && st.dirty());
    st.loop(now + 9000);
    CHECK(st.writeCount() == 0);
    CHECK(st.set((uint8_t)k, 310, now + 9500));   // kolejna zmiana przesuwa termin zapisu
    st.loop(now + 13000);
    CHECK(st.writeCount() == 0);
    st.loop(now + 19500);
    CHECK(st.writeCount() == 1 && !st.dirty() && Preferences::db["co/on_temp"] == 310);
    // przez przepelnienie millis()
    CcSettings sw; sw.begin("co", 10000);
    int kw = sw.add("on_temp", 300, 200, 400);
    sw.load();
    uint32_t t0 = 0xFFFFFFFFUL - 2000;
    sw.set((uint8_t)kw, 320, t0 + 5);
    sw.loop(t0);
    CHECK(sw.writeCount() == 0);
    sw.loop(t0 + 10010);                   // po przepelnieniu
    CHECK(sw.writeCount() == 1);

    CcCounter c; c.begin("co", "idle_s", 60000);
    c.load();
    c.add(5);
    g_millis = 200000;
    CHECK(c.flush());                      // flush() z millis() pozniejszym niz now nastepnego loop()
    c.add(5);
    c.loop(199990);
    CHECK(c.writeCount() == 1);
    c.loop(260000);
    CHECK(c.writeCount() == 2);
  }

  printf("[test] CcTime: ccAgeMs, ccElapsed, ccHoldAge (#82 R-1)\n");
  {
    CHECK(ccAgeMs(1000, 400) == 600 && ccAgeMs(1000, 1003) == 0);              // znacznik z przyszlosci = 0
    CHECK(ccAgeMs(100, 0xFFFFFFFFUL - 99) == 200);                              // przez przepelnienie
    CHECK(ccElapsed(1000, 0, 1000) && !ccElapsed(999, 0, 1000) && !ccElapsed(1000, 1003, 0));
    CHECK(ccElapsed(50, 0xFFFFFFFFUL - 949, 1000) && !ccElapsed(49, 0xFFFFFFFFUL - 949, 1000));
    uint32_t since = 5000; ccHoldAge(6000, since); CHECK(since == 5000);
    since = 5000; ccHoldAge(5000 + CC_TIME_HOLD_MS + 7, since); CHECK(since == 5007 && ccAgeMs(5000 + CC_TIME_HOLD_MS + 7, since) == CC_TIME_HOLD_MS);
    since = 9000; ccHoldAge(8000, since); CHECK(since == 9000);                 // z przyszlosci: bez zmian
  }

  printf("[test] CcRemoteValue: brak danych dluzej niz 24,8 dnia nie przywraca starej wartosci (#82)\n");
  {
    CcRemoteValue rv(120000UL);
    uint32_t t = 0xFFFFFFFFUL - 3600000UL;                          // takze przez przepelnienie millis()
    CHECK(rv.onPayload((const uint8_t*)"21.5", 4, t) && rv.valid(t));
    bool everValid = false;
    for (uint32_t i = 0; i < 30UL * 24UL * 60UL; i++) { t += 60000UL; if (i >= 2 && rv.valid(t)) everValid = true; }   // 30 dni bez danych
    CHECK(!everValid && !rv.valid(t) && rv.ageMs(t) == CC_TIME_HOLD_MS);
    CHECK(rv.onPayload((const uint8_t*)"22", 2, t + 5) && rv.valid(t) && rv.ageMs(t) == 0);   // nowa dana w tym obiegu
  }

  printf("[test] CcSettings/CcCounter: zapis po dlugim postoju bez zmian (>24,8 dnia, #82 B-1)\n");
  {
    const uint32_t MIN = 60000UL, H = 3600000UL, DAY = 24UL * H;
    // CcCounter (jak idleCounter w CO): stala wartosc przez 30 dni, potem zmiana -> zapis najpozniej po okresie
    for (uint32_t start : {1000UL, 0xFFFFFFFFUL - 5UL * DAY}) {   // takze przez przepelnienie millis()
      Preferences::reset();
      g_millis = start;
      CcCounter c; c.begin("co", "idle_s", H);
      c.load();
      c.set(100);
      uint32_t t = start;
      for (uint32_t i = 0; i < 61; i++) { t += MIN; c.loop(t); }
      CHECK(c.writeCount() == 1 && Preferences::db["co/idle_s"] == 100);
      for (uint32_t i = 0; i < 30UL * 24UL * 60UL; i++) { t += MIN; c.loop(t); }   // 30 dni bez zmian
      CHECK(c.writeCount() == 1);
      c.set(200);
      uint32_t setAt = t;
      while (c.writeCount() == 1 && t - setAt <= 2 * H) { t += MIN; c.loop(t); }
      CHECK(c.writeCount() == 2 && Preferences::db["co/idle_s"] == 200 && t - setAt <= H);
    }

    // CcSettings: nieudany zapis, wartosc wraca do zapisanej (_failed zostaje), 30 dni, nowa zmiana -> zapis po opoznieniu
    Preferences::reset();
    CcSettings st; st.begin("co", 10000);
    int k = st.add("on_temp", 300, 200, 400);
    st.load();
    uint32_t t = 5000;
    Preferences::failBegin = true;
    st.set((uint8_t)k, 305, t);
    t += 11000; st.loop(t);
    CHECK(st.errorCount() == 1 && st.dirty());
    st.set((uint8_t)k, 300, t);                     // z powrotem do zapisanej: bez zapisu
    Preferences::failBegin = false;
    CHECK(!st.dirty());
    for (uint32_t i = 0; i < 30UL * 24UL * 60UL; i++) { t += MIN; st.loop(t); }
    st.set((uint8_t)k, 310, t);
    uint32_t setAt = t;
    while (st.writeCount() == 0 && t - setAt <= 60000UL) { t += 1000; st.loop(t); }
    CHECK(st.writeCount() == 1 && Preferences::db["co/on_temp"] == 310 && t - setAt <= 11000);

    // CcSettings: NVS niedostepny przez 30 dni (zmiana czeka), po naprawie zapis w ciagu opoznienia
    Preferences::reset();
    CcSettings sf; sf.begin("co", 10000);
    int kf = sf.add("on_temp", 300, 200, 400);
    sf.load();
    t = 7000;
    Preferences::failBegin = true;
    sf.set((uint8_t)kf, 320, t);
    for (uint32_t i = 0; i < 30UL * 24UL * 60UL; i++) { t += MIN; sf.loop(t); }
    CHECK(sf.writeCount() == 0 && sf.dirty() && sf.errorCount() > 1000);
    Preferences::failBegin = false;
    uint32_t okAt = t;
    while (sf.writeCount() == 0 && t - okAt <= 60000UL) { t += 1000; sf.loop(t); }
    CHECK(sf.writeCount() == 1 && Preferences::db["co/on_temp"] == 320 && t - okAt <= 11000);
  }

  printf("[test] CcSettings: log zapisu do NVS po opoznieniu, jedna linia na zapis (#71)\n");
  {
    auto count = [](const std::string& s, const char* what) {
      int n = 0; for (size_t p = s.find(what); p != std::string::npos; p = s.find(what, p + 1)) n++; return n;
    };
    Preferences::reset();
    CcSettings sl; sl.begin("co", 10000);
    int kl = sl.add("on_temp", 300, 200, 400);
    sl.load();
    Serial.captured.clear(); Serial.capture = true;
    uint32_t t = 1000;
    for (int v = 201; v <= 205; v++) { sl.set((uint8_t)kl, v, t + 3); t += 1300; sl.loop(t); }   // kroki suwaka co 1,3 s
    CHECK(count(Serial.captured, "[SETTINGS] Saved") == 0);
    uint32_t lastSet = t - 1300 + 3;
    while (sl.writeCount() == 0 && t - lastSet <= 60000UL) { t += 100; sl.loop(t); }
    CHECK(sl.writeCount() == 1 && t - lastSet >= 10000 && t - lastSet <= 10100);
    CHECK(count(Serial.captured, "[SETTINGS] Saved on_temp=205 (writes: 1)\n") == 1);
    for (int i = 0; i < 100; i++) { t += 1000; sl.loop(t); }   // bez zmian: bez kolejnych zapisow i linii
    CHECK(count(Serial.captured, "[SETTINGS] Saved") == 1);
    // blad zapisu: linia bledu, bez "Saved"; po naprawie zapis i linia "Saved"
    Serial.captured.clear();
    Preferences::failWrite = true;
    sl.set((uint8_t)kl, 210, t);
    for (int i = 0; i < 35; i++) { t += 1000; sl.loop(t); }   // kilka ponowien: linia bledu raz na serie
    CHECK(sl.errorCount() >= 3);
    CHECK(count(Serial.captured, "[SETTINGS] NVS write failed: on_temp") == 1 && count(Serial.captured, "[SETTINGS] Saved") == 0);
    Preferences::failWrite = false;
    for (int i = 0; i < 12; i++) { t += 1000; sl.loop(t); }
    CHECK(count(Serial.captured, "[SETTINGS] Saved on_temp=210 (writes: 2)") == 1);
    // blad otwarcia NVS: linia bledu raz na serie (kilka ponowien), po naprawie zapis i linia "Saved"
    Serial.captured.clear();
    Preferences::failBegin = true;
    uint32_t errBefore = sl.errorCount();
    sl.set((uint8_t)kl, 220, t);
    for (int i = 0; i < 35; i++) { t += 1000; sl.loop(t); }
    CHECK(sl.errorCount() - errBefore >= 3);
    CHECK(count(Serial.captured, "[SETTINGS] NVS open failed; save postponed.") == 1 && count(Serial.captured, "[SETTINGS] Saved") == 0);
    Preferences::failBegin = false;
    for (int i = 0; i < 12; i++) { t += 1000; sl.loop(t); }
    CHECK(count(Serial.captured, "[SETTINGS] Saved on_temp=220 (writes: 3)") == 1);
    Serial.capture = false; Serial.captured.clear();
  }

  printf("[test] CcApp: watchdog nieaktywny = Problem sterownika z NO_WDT (#74)\n");
  {
    CcSelfDiag sd; sd.begin();
    sd.setHeldFlag(CcSelfDiag::NoWdt, true);
    char r[64]; sd.reasonText(r, sizeof(r));
    CHECK(sd.active() && strcmp(r, "NO_WDT") == 0 && sd.changed() && (sd.mask() & CcSelfDiag::NoWdt));
    g_millis += 3600000UL; sd.update(g_millis, 10);   // brak histerezy: flaga trzyma sie mimo braku naruszen
    CHECK(sd.active());
    sd.setHeldFlag(CcSelfDiag::NoWdt, false);
    sd.reasonText(r, sizeof(r));
    CHECK(!sd.active() && strcmp(r, "OK") == 0);

    // CcApp: blad konfiguracji TWDT
    g_wdtFail = 1;
    CHECK(!ccWatchdog.begin(15000) && !ccWatchdog.enabled());
    CcApp& a = app;
    CcAppConfig c2; c2.prefix = "basen"; c2.mqtt.server = "10.0.0.1";
    a.beginBoot(c2);
    a.begin(c2);
    CHECK(a.selfDiag.active());
    char r2[64]; a.selfDiag.reasonText(r2, sizeof(r2));
    CHECK(strstr(r2, "NO_WDT") != nullptr);
    g_wdtFail = 0;
    a.beginBoot(c2);
    a.begin(c2);
    CHECK(ccWatchdog.enabled() && !a.selfDiag.active());
  }

  // #75 (A-2): wspolny log diagnostyczny wywoluje hook szkicu
  {
    int calls = 0;
    app.onDiagnosticsLog([&]() { calls++; });
    app.logDiagnostics();
    CHECK(calls == 1);
    app.onDiagnosticsLog(nullptr);
    app.logDiagnostics();
    CHECK(calls == 1);
  }

  // #77: atrapa PubSubClient odrzuca publikacje wieksza niz bufor (jak na ESP32), discovery zwraca false
  {
    WiFiClient wc; PubSubClient pc(wc);
    g_brokerUp = true; g_dropConn = false; g_failPublishContains.clear();
    pc.connect("t", "", "", "t/status", 1, true, "offline");
    CHECK(pc.publish("abc", "x"));                                  // domyslny bufor 256 B
    std::string big(300, 'a');
    CHECK(!pc.publish("abc", big.c_str()));
    CHECK(g_mqttLog.back() == "DROP\tabc\t310\t256");
    pc.setBufferSize(1024);
    CHECK(pc.publish("abc", big.c_str()));
    pc.setBufferSize(200);
    CcDeviceInfo di; di.topicPrefix = "basen"; di.availabilityTopic = "basen/status"; di.deviceIdentifier = "esp32_basen";
    CcHaDiscovery hd; hd.begin(di);
    CcHaEntity e = CcHaDiscovery::entity("sensor", "temp_wody", "Temperatura wody");
    CcPublishFn fn = [&](const char* t, const char* pl, bool r) { return pc.publish(t, pl, r); };
    CHECK(!hd.publish(e, fn) && hd.recordCount() == 0);
    pc.setBufferSize(1024);
    CHECK(hd.publish(e, fn) && hd.recordCount() == 1);
  }

  printf("%d OK, %d FAIL\n", g_pass, g_fail);
  return g_fail ? 1 : 0;
}
