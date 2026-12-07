#pragma once
#include "CcConfig.h"
#include "CcDiagnostics.h"
#include "CcHaDiscovery.h"

#ifndef CC_CONSOLE_LINE_MAX
#define CC_CONSOLE_LINE_MAX 64   // maks. dlugosc linii polecenia (z zerem konczacym)
#endif

// 1.6.0 (#63): konsola polecen sterownika. Te same polecenia z dwoch zrodel:
//   - Serial (Arduino IDE, Serial Monitor, koniec linii "Nowa linia"): pollSerial() w kazdym obiegu loop(); po pelnej
//     linii czytanie konczy sie do nastepnego obiegu, wiec kilka wklejonych linii wykonuje sie po kolei,
//   - MQTT: linia z tematu <prefiks>/konsola (CcCmdKind::Line w CcMqttSession) przez submit(line, true).
// Odpowiedz: zawsze w logu (CC_LOG); dla polecen z MQTT takze linia po linii na temat odpowiedzi (bez retained).
// Polecenie jest wykonywane w loop() (nie w callbacku klienta MQTT). Jedno oczekujace polecenie; kolejne przed jego
// wykonaniem jest odrzucane z komunikatem.
// Polecenia wbudowane:
//   pomoc                 lista polecen
//   encje                 encje publikowane przez sterownik: typ, klucz, temat stanu, unique_id
//   usun <typ> <klucz>    pusty retained config na <discoveryPrefix>/<typ>/<prefiks>/<klucz>/config (HA usuwa encje)
//                         i pusty retained stan (<prefiks>/<klucz>, dla encji diagnostycznej <prefiks>/diagnostics/<klucz>).
//                         Dla encji, ktore sterownik nadal publikuje, discovery po kolejnym polaczeniu utworzy je ponownie.
//   zeruj_licznik tak     (CcApp, 1.7.0) zerowanie licznika startow w NVS; bez "tak" tylko podpowiedz skladni
//   discovery             ponowna publikacja discovery wszystkich encji (np. po usunieciu starego urzadzenia w HA);
//                         dostepne, gdy ustawiono setDiscovery() (CcApp robi to sam)
// Wlasne polecenia szkicu: onCommand() (wywolywany przed poleceniami wbudowanymi; true = obsluzone).
class CcConsole {
 public:
  using ReplyFn = std::function<void(const char* line)>;
  using CommandFn = std::function<bool(const char* cmd, const char* args, const ReplyFn& reply)>;

  void begin(CcHaDiscovery& ha, CcDiagnostics& diag, const CcPublishFn& publish);
  void setReplyTopic(const char* topic);           // kopiowany; pusty/nullptr = bez odpowiedzi MQTT
  void onCommand(CommandFn fn) { _hook = fn; }
  void setDiscovery(std::function<bool()> fn) { _discovery = fn; }   // polecenie "discovery"
  // 1.7.0: polecenia systemowe (np. CcApp: zeruj_licznik), wolane po hooku szkicu, przed wbudowanymi; helpExtra dopisywany do "pomoc".
  void setSystemCommands(CommandFn fn, const char* helpExtra) { _system = fn; _helpExtra = helpExtra; }

  bool submit(const char* line, bool fromMqtt);    // false = poprzednie polecenie jeszcze czeka albo linia za dluga
  void pollSerial();                               // czyta dostepne znaki z Serial bez blokowania
  bool feedChar(char c);                           // (publiczne dla testow) jeden znak z Serial; true = linia przyjeta
  void loop();                                     // wykonuje oczekujace polecenie
  void execute(const char* line, bool fromMqtt);   // (publiczne dla testow) wykonanie od razu

 private:
  void reply(const char* text);
  void listEntities();
  void removeEntity(const char* args);

  CcHaDiscovery* _ha = nullptr;
  CcDiagnostics* _diag = nullptr;
  CcPublishFn _publish;
  CommandFn _hook;
  std::function<bool()> _discovery;
  CommandFn _system;
  const char* _helpExtra = nullptr;
  char _replyTopic[64] = "";
  char _pending[CC_CONSOLE_LINE_MAX] = "";
  bool _pendingSet = false;
  bool _pendingMqtt = false;
  bool _replyMqtt = false;   // odpowiedz wykonywanego polecenia idzie tez na MQTT
  char _serialBuf[CC_CONSOLE_LINE_MAX] = "";
  size_t _serialLen = 0;
  bool _serialOverflow = false;
};
