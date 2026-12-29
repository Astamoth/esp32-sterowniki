// Przyklad uzycia ControllerCore 1.1.0: jeden przekaznik sterowany z Home Assistant (MQTT, ON/OFF),
// Wi-Fi, OTA, watchdog, przywracanie stanu po awarii (RTC), sesja MQTT z kolejka polecen,
// discovery HA (CcHaDiscovery), diagnostyka i self-diagnostyka z flaga "Problem sterownika".
#include <ControllerCore.h>
#include <PubSubClient.h>

// ===== DANE DO WKLEJENIA =====
const char* WIFI_SSID     = "";   // UZUPELNIJ
const char* WIFI_PASSWORD = "";   // UZUPELNIJ
const char* MQTT_SERVER   = "";   // UZUPELNIJ (najlepiej adres IP)
constexpr uint16_t MQTT_PORT = 1883;
const char* MQTT_USER     = "";   // UZUPELNIJ
const char* MQTT_PASSWORD = "";   // UZUPELNIJ
const char* OTA_PASSWORD  = "ZMIEN_HASLO_OTA";   // UZUPELNIJ (min. 8 znakow), inaczej OTA jest wylaczone

// ===== IDENTYFIKATORY URZADZENIA =====
const char* OTA_HOSTNAME       = "przyklad-kontroler";
const char* MQTT_CLIENT_ID     = "ESP32_PRZYKLAD";
const char* AVAILABILITY_TOPIC = "przyklad/status";
const char* DEVICE_IDENTIFIER  = "esp32_przyklad";
const char* CMD_TOPIC          = "przyklad/cmd/przekaznik";
const char* STATE_TOPIC        = "przyklad/state/przekaznik";

constexpr uint8_t RELAY_PIN = 25;   // HIGH = ON

CcWifi wifi;
CcOta ota;
CcRtcState rtc;                     // w value() zapamietujemy stan przekaznika
CcSelfDiag selfDiag;
CcDiagnostics diag;
CcHaDiscovery ha;
CcNetClient net;                    // klient z limitem czasu wysylania (1.8.0, #105)
PubSubClient client(net);
CcMqttSession mqtt(client);

bool relayOn = false;
unsigned long lastDiagPublish = 0;

void setRelay(bool on) {
  digitalWrite(RELAY_PIN, on ? HIGH : LOW);
  relayOn = on;
  rtc.setValue(on ? 1 : 0);                 // zapamietaj stan na wypadek awaryjnego restartu
  mqtt.publish(STATE_TOPIC, on ? "ON" : "OFF");
}

// --- hooki sesji MQTT ---
bool parseCommand(uint8_t, const uint8_t* payload, unsigned int length, bool& on) {
  if (CcMqttSession::payloadEquals(payload, length, "ON")) { on = true; return true; }
  if (CcMqttSession::payloadEquals(payload, length, "OFF")) { on = false; return true; }
  return false;                              // inny payload = odrzucone (liczone)
}
void executeCommand(uint8_t, bool on) { setRelay(on); }
bool syncStates() { return mqtt.publish(STATE_TOPIC, relayOn ? "ON" : "OFF"); }
bool publishDiscovery() {
  CcHaEntity sw;
  sw.component = "switch"; sw.nodeId = "przyklad"; sw.objectId = "przekaznik"; sw.uniqueId = "przyklad_przekaznik";
  sw.name = "Przekaznik"; sw.stateTopic = STATE_TOPIC; sw.commandTopic = CMD_TOPIC;
  sw.payloadOn = "ON"; sw.payloadOff = "OFF"; sw.optimistic = 0;
  bool ok = ha.publish(sw, mqtt.publisher());
  return diag.publishDiscovery(mqtt.publisher()) && ok;   // false = ponowienie co 30 s
}
void onSessionReady() {
  diag.publishStates(mqtt.publisher());
  lastDiagPublish = millis();
}

void setup() {
  // 1) stan bezpieczny wyjsc jako PIERWSZA rzecz
  pinMode(RELAY_PIN, OUTPUT);
  digitalWrite(RELAY_PIN, LOW);
  Serial.begin(115200);
  delay(300);

  // 2) powod resetu, licznik startow, decyzja o przywroceniu stanu
  CcReset::incrementBootCount();
  rtc.begin();
  if (rtc.decision() == CcRestoreDecision::Restore && rtc.value() == 1) {
    digitalWrite(RELAY_PIN, HIGH);
    relayOn = true;
  }

  // 3) watchdog, Wi-Fi, OTA, self-diagnostyka
  ccWatchdog.begin(15000);
  CcWifiConfig wc; wc.ssid = WIFI_SSID; wc.password = WIFI_PASSWORD;
  wifi.begin(wc);
  CcOtaConfig oc; oc.hostname = OTA_HOSTNAME; oc.password = OTA_PASSWORD;
  ota.onStart([]() { digitalWrite(RELAY_PIN, LOW); relayOn = false; });   // przed aktualizacja: stan bezpieczny
  ota.begin(oc);
  selfDiag.begin();

  // 4) encje diagnostyczne HA (zestawy lub pojedyncze ccAdd...Entry) + discovery encji projektu
  CcDeviceInfo info;
  info.topicPrefix = "przyklad"; info.objectPrefix = "przyklad"; info.uniquePrefix = "esp32_przyklad";
  info.availabilityTopic = AVAILABILITY_TOPIC; info.deviceIdentifier = DEVICE_IDENTIFIER;
  info.deviceName = "Przykladowy kontroler"; info.model = "ESP32 Example"; info.swVersion = "1.0.0";
  diag.begin(info);
  ha.begin(info);
  ccAddSystemEntries(diag);
  ccAddWifiEntries(diag, wifi);
  ccAddResetEntries(diag, &rtc);
  ccAddSelfDiagEntries(diag, selfDiag);
  ccAddMqttEntries(diag, mqtt);
  diag.setYield([]() { ccWatchdog.feed(); });
  diag.setAfterStates([]() { selfDiag.resetLoopWindow(); });

  // 5) sesja MQTT: polaczenie z LWT, czyszczenie retained, subskrypcje, kolejka polecen (12)
  CcMqttConfig mc;
  mc.server = MQTT_SERVER; mc.port = MQTT_PORT; mc.clientId = MQTT_CLIENT_ID;
  mc.user = MQTT_USER; mc.password = MQTT_PASSWORD; mc.availabilityTopic = AVAILABILITY_TOPIC;
  net.setConnectionTimeout(mc.connectTimeoutMs);   // limity sieci: zablokowane lacze nie zatrzymuje petli
  net.setWriteTimeout(mc.writeTimeoutMs);
  mqtt.begin(mc);
  mqtt.addCommandTopic(CMD_TOPIC);           // indeks 0
  mqtt.onParse(parseCommand);
  mqtt.onExecute(executeCommand);
  mqtt.onSync(syncStates);
  mqtt.onDiscovery(publishDiscovery);
  mqtt.onSessionReady(onSessionReady);
}

void loop() {
  selfDiag.beginLoop();
  unsigned long now = millis();

  wifi.loop(now);
  ota.loop();
  rtc.loop();
  mqtt.loop(now, wifi.connected());          // polaczenie, synchronizacja, discovery, kolejka polecen

  if (mqtt.ready() && now - lastDiagPublish >= 5UL * 60UL * 1000UL) {   // diagnostyka co 5 min
    lastDiagPublish = now;
    diag.publishStates(mqtt.publisher());
  }

  selfDiag.endLoop(ota.spentMs());           // czas OTA nie jest "wolna petla"
  ccServiceProblemFlag(diag, selfDiag, mqtt.publisher(), mqtt.ready());   // flaga problemu od razu po zmianie
  ccWatchdog.feed();
  delay(5);
}
