#include "CcConsole.h"
#include "CcWatchdog.h"

void CcConsole::begin(CcHaDiscovery& ha, CcDiagnostics& diag, const CcPublishFn& publish) {
  _ha = &ha;
  _diag = &diag;
  _publish = publish;
  _pendingSet = false;
  _serialLen = 0;
  _serialOverflow = false;
}

void CcConsole::setReplyTopic(const char* topic) {
  snprintf(_replyTopic, sizeof(_replyTopic), "%s", topic ? topic : "");
}

bool CcConsole::submit(const char* line, bool fromMqtt) {
  if (!line) return false;
  if (strlen(line) >= sizeof(_pending)) {
    CC_LOG("[KONSOLA] Polecenie za dlugie (maks. %u znakow).\n", (unsigned)(sizeof(_pending) - 1));
    return false;
  }
  if (_pendingSet) {
    CC_LOG("[KONSOLA] Poprzednie polecenie jeszcze czeka; odrzucono: %s\n", line);
    return false;
  }
  snprintf(_pending, sizeof(_pending), "%s", line);
  _pendingSet = true;
  _pendingMqtt = fromMqtt;
  return true;
}

bool CcConsole::feedChar(char c) {
  if (c == '\r') return false;
  if (c == '\n') {
    bool accepted = false;
    if (_serialOverflow) {
      CC_LOG("[KONSOLA] Polecenie za dlugie (maks. %u znakow).\n", (unsigned)(sizeof(_serialBuf) - 1));
    } else if (_serialLen > 0) {
      _serialBuf[_serialLen] = 0;
      accepted = submit(_serialBuf, false);
    }
    _serialLen = 0;
    _serialOverflow = false;
    return accepted;
  }
  if (_serialLen + 1 >= sizeof(_serialBuf)) {
    _serialOverflow = true;
    return false;
  }
  _serialBuf[_serialLen++] = c;
  return false;
}

void CcConsole::pollSerial() {
  if (_pendingSet) return;   // najpierw wykonanie oczekujacego polecenia; reszta czeka w buforze Serial
  // Ograniczenie liczby znakow na obieg: petla sterowania nie czeka na dlugi wklejony tekst.
  for (int n = 0; n < 128 && Serial.available() > 0; n++) {
    int c = Serial.read();
    if (c < 0) break;
    if (feedChar((char)c)) break;   // jedna linia na obieg
  }
}

void CcConsole::loop() {
  if (!_pendingSet) return;
  char line[CC_CONSOLE_LINE_MAX];
  snprintf(line, sizeof(line), "%s", _pending);
  bool mqtt = _pendingMqtt;
  _pendingSet = false;
  execute(line, mqtt);
}

void CcConsole::reply(const char* text) {
  CC_LOG("[KONSOLA] %s\n", text);
  if (_replyMqtt && _replyTopic[0] && _publish) _publish(_replyTopic, text, false);
}

static const char* ccSkipSpaces(const char* s) {
  while (*s == ' ' || *s == '\t') s++;
  return s;
}

void CcConsole::execute(const char* line, bool fromMqtt) {
  _replyMqtt = fromMqtt;
  const char* p = ccSkipSpaces(line);
  char cmd[24];
  size_t n = 0;
  while (p[n] && p[n] != ' ' && p[n] != '\t' && n + 1 < sizeof(cmd)) { cmd[n] = p[n]; n++; }
  cmd[n] = 0;
  while (p[n] && p[n] != ' ' && p[n] != '\t') n++;   // reszta zbyt dlugiego slowa
  char args[CC_CONSOLE_LINE_MAX];
  snprintf(args, sizeof(args), "%s", ccSkipSpaces(p + n));
  size_t al = strlen(args);
  while (al > 0 && (args[al - 1] == ' ' || args[al - 1] == '\t')) args[--al] = 0;
  if (!cmd[0]) { _replyMqtt = false; return; }

  CC_LOG("[KONSOLA] > %s%s\n", p, fromMqtt ? " (MQTT)" : "");
  ReplyFn r = [this](const char* t) { reply(t); };
  if (_hook && _hook(cmd, args, r)) { _replyMqtt = false; return; }
  if (_system && _system(cmd, args, r)) { _replyMqtt = false; return; }

  if (strcmp(cmd, "pomoc") == 0 || strcmp(cmd, "help") == 0) {
    char t[160];
    snprintf(t, sizeof(t), "polecenia: encje | usun <typ> <klucz>%s%s | pomoc", _discovery ? " | discovery" : "",
             _helpExtra ? _helpExtra : "");
    reply(t);
  } else if (strcmp(cmd, "encje") == 0) {
    listEntities();
  } else if (strcmp(cmd, "usun") == 0 || strcmp(cmd, "usu\xC5\x84") == 0) {
    removeEntity(args);
  } else if (strcmp(cmd, "discovery") == 0 && _discovery) {
    reply(_discovery() ? "discovery opublikowane" : "discovery niepelne (brak polaczenia albo blad publikacji)");
  } else {
    char t[CC_CONSOLE_LINE_MAX + 40];
    snprintf(t, sizeof(t), "nieznane polecenie: %s (pomoc = lista)", cmd);
    reply(t);
  }
  _replyMqtt = false;
}

void CcConsole::listEntities() {
  if (!_ha || !_diag) return;
  char t[200];
  size_t nh = _ha->recordCount(), nd = _diag->count();
  snprintf(t, sizeof(t), "encje: %u (sterownik %u, diagnostyka %u)", (unsigned)(nh + nd), (unsigned)nh, (unsigned)nd);
  reply(t);
  for (size_t i = 0; i < nh; i++) {
    const CcHaRecord* r = _ha->record(i);
    snprintf(t, sizeof(t), "%s %s | %s | %s", r->component, r->objectId, r->stateTopic, r->uniqueId);
    reply(t);
    ccWatchdog.feed();
  }
  const CcDeviceInfo& info = _diag->info();
  for (size_t i = 0; i < nd; i++) {
    const CcEntry* e = _diag->entry(i);
    char st[96];
    _diag->stateTopic(*e, st, sizeof(st));
    snprintf(t, sizeof(t), "%s %s | %s | %s_%s", e->binary ? "binary_sensor" : "sensor", e->key, st, info.uniquePrefix, e->key);
    reply(t);
    ccWatchdog.feed();
  }
}

static bool ccTypeValid(const char* s) {
  if (!s || !*s || strlen(s) >= 24) return false;
  for (; *s; s++) if (!((*s >= 'a' && *s <= 'z') || *s == '_')) return false;
  return true;
}

void CcConsole::removeEntity(const char* args) {
  char type[24] = "", key[CC_KEY_MAX] = "", extra[4] = "";
  // sscanf z ograniczeniem dlugosci; nadmiarowe slowo = blad skladni
  int got = sscanf(args, "%23s %31s %3s", type, key, extra);
  if (got != 2 || !ccTypeValid(type) || !CcDevice::validKey(key)) {
    reply("skladnia: usun <typ> <klucz>, np. usun sensor temp_przed (male litery, cyfry, _)");
    return;
  }
  if (!_diag || !_publish) return;
  const CcDeviceInfo& info = _diag->info();
  const char* node = (info.nodeId && *info.nodeId) ? info.nodeId : info.topicPrefix;
  char cfg[128], st[96];
  snprintf(cfg, sizeof(cfg), "%s/%s/%s/%s/config", info.discoveryPrefix, type, node, key);
  const CcEntry* d = _diag->find(key);
  if (d) {
    _diag->stateTopic(*d, st, sizeof(st));
  } else {
    snprintf(st, sizeof(st), "%s/%s", info.topicPrefix, key);
    if (_ha) {
      for (size_t i = 0; i < _ha->recordCount(); i++) {
        const CcHaRecord* r = _ha->record(i);
        if (strcmp(r->component, type) == 0 && strcmp(r->objectId, key) == 0 && strcmp(r->stateTopic, "-") != 0) {
          snprintf(st, sizeof(st), "%s", r->stateTopic);
          break;
        }
      }
    }
  }
  bool ok = _publish(cfg, "", true);
  ok = _publish(st, "", true) && ok;
  char t[240];
  snprintf(t, sizeof(t), "%s: %s, %s", ok ? "usunieto" : "BLAD publikacji", cfg, st);
  reply(t);
}
