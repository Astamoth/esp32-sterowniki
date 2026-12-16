#pragma once
// Ekran zmiany nastawy z dotyku (ticket #101). Logika bez sprzetu (testy na komputerze).
// Dotyk jest drugim miejscem zmiany nastawy, na rowni z HA: wynik (Commit) szkic zapisuje ta sama sciezka co polecenie z HA.
// Zasady:
//  - nacisk liczy sie po pressSamples kolejnych probkach z dotykiem, puszczenie po releaseSamples probkach bez dotyku
//    (pojedyncze zaklocenia XPT2046 nie zmieniaja nastawy);
//  - przy wygaszonym podswietleniu caly nacisk tylko budzi ekran (Wake) i niczego nie zmienia;
//  - ekran glowny: nacisk w obszarze nastawy otwiera edycje od biezacej nastawy; reszta nacisku jest ignorowana;
//  - edycja: strzalka zmienia wartosc robocza o stepTenths w zakresie [minTenths, maxTenths], przytrzymanie powtarza
//    (pierwsze po repeatDelayMs, potem co repeatMs); wartosc robocza nie zmienia sterowania;
//  - po timeoutMs bez dotyku powrot do ekranu glownego: Commit, gdy uzytkownik zmienil wartosc i rozni sie od biezacej
//    nastawy, inaczej Closed (bez zapisu; nie nadpisujemy zmiany z HA, gdy uzytkownik niczego nie zmienil);
//  - nacisk dluzszy niz stuckMs (zawieszony dotyk) jest ignorowany do puszczenia i nie liczy sie jak obecnosc
//    (activePress() = false, podswietlenie gasnie wg czujnika); trwajaca edycja konczy sie bez zapisu (Stuck, tylko wtedy).
// Parametry (krok, zakres, czasy) ustawia szkic ze stalych na gorze szkicu: tu brak drugiej kopii wartosci (#102, U-3).
#include <stdint.h>

struct CoRect {
  int16_t x, y, w, h;
  constexpr bool contains(int16_t px, int16_t py) const { return px >= x && px < x + w && py >= y && py < y + h; }
};

// Obszary dotyku na ekranie 480x320 (poziomo). Jedno zrodlo dla logiki i rysowania (CoDisplay.h).
namespace CoTouchLayout {
  constexpr CoRect kMainSetpoint{300, 226, 180, 94};   // ekran glowny: nastawa z ikonami (prawa czesc wiersza "piec CO")
  constexpr CoRect kEditUp{350, 20, 120, 130};          // ekran nastawy: strzalka w gore
  constexpr CoRect kEditDown{350, 170, 120, 130};       // ekran nastawy: strzalka w dol
}

enum class CoTouchZone : uint8_t { None, Setpoint, Up, Down };
enum class CoEditEvent : uint8_t { None, Wake, Opened, Changed, Commit, Closed, Stuck };

class SetpointEdit {
 public:
  // Wszystkie ustawia szkic (SETPOINT_STEP, SETPOINT_MIN/MAX, SETPOINT_EDIT_TIMEOUT_MS, SETPOINT_REPEAT_*, TOUCH_*).
  int32_t stepTenths = 0, minTenths = 0, maxTenths = 0;
  uint32_t timeoutMs = 0, repeatDelayMs = 0, repeatMs = 0, stuckMs = 0;
  uint8_t pressSamples = 1, releaseSamples = 1;

  static CoTouchZone zoneAt(bool editing, int16_t x, int16_t y) {
    if (!editing) return CoTouchLayout::kMainSetpoint.contains(x, y) ? CoTouchZone::Setpoint : CoTouchZone::None;
    if (CoTouchLayout::kEditUp.contains(x, y)) return CoTouchZone::Up;
    if (CoTouchLayout::kEditDown.contains(x, y)) return CoTouchZone::Down;
    return CoTouchZone::None;
  }

  // Jedna probka dotyku na obieg petli. touched/x/y = odczyt panelu, backlightOn = podswietlenie przed ta probka,
  // setpoint = biezaca nastawa (0,1 C). Zwraca zdarzenie tego obiegu (najwyzej jedno).
  CoEditEvent update(uint32_t now, bool touched, int16_t x, int16_t y, bool backlightOn, int32_t setpoint) {
    if (touched) {
      _released = 0;
      _lastX = x; _lastY = y;
      if (!_pressed) {
        if (_touchedRun < 255) _touchedRun++;
        if (_touchedRun >= pressSamples) return pressStart(now, backlightOn, setpoint);
        return CoEditEvent::None;
      }
      return pressHeld(now);
    }
    _touchedRun = 0;
    if (_pressed) {
      if (++_released < releaseSamples) return _editing ? hold(now) : CoEditEvent::None;   // krotki zanik: nacisk trwa
      _pressed = false;
      _released = 0;
    }
    if (_editing && (uint32_t)(now - _lastActivity) >= timeoutMs) {
      _editing = false;
      return (_changed && _value != setpoint) ? CoEditEvent::Commit : CoEditEvent::Closed;
    }
    return CoEditEvent::None;
  }

  bool editing() const { return _editing; }
  bool pressed() const { return _pressed; }                 // stabilny nacisk (takze ignorowany)
  bool activePress() const { return _pressed && !_stuck; }  // nacisk liczony jak obecnosc (bez zawieszonego, #102 U-1)
  int32_t value() const { return _value; }                  // wartosc robocza (po Commit: wartosc do zapisu)
  bool canUp() const { return _value < maxTenths; }
  bool canDown() const { return _value > minTenths; }
  int16_t lastX() const { return _lastX; }
  int16_t lastY() const { return _lastY; }
  CoTouchZone zone() const { return _zone; }

 private:
  CoEditEvent pressStart(uint32_t now, bool backlightOn, int32_t setpoint) {
    _pressed = true;
    _pressStart = now;
    _stuck = false;
    _ignore = true;
    _zone = zoneAt(_editing, _lastX, _lastY);
    if (!backlightOn) return CoEditEvent::Wake;
    if (!_editing) {
      if (_zone != CoTouchZone::Setpoint) return CoEditEvent::None;
      _editing = true;
      _changed = false;
      _value = clamp(setpoint);
      _lastActivity = now;
      return CoEditEvent::Opened;
    }
    _ignore = false;
    _lastActivity = now;
    _repeats = 0;
    _lastStep = now;
    return step() ? CoEditEvent::Changed : CoEditEvent::None;
  }

  CoEditEvent pressHeld(uint32_t now) {
    if (!_stuck && (uint32_t)(now - _pressStart) >= stuckMs) {
      _stuck = true;
      _ignore = true;
      if (!_editing) return CoEditEvent::None;   // ekran glowny: nacisk i tak ignorowany, bez zdarzenia (#102, U-2)
      _editing = false;
      return CoEditEvent::Stuck;
    }
    if (_stuck) return CoEditEvent::None;
    return _editing ? hold(now) : CoEditEvent::None;
  }

  CoEditEvent hold(uint32_t now) {   // edycja: nacisk trwa (takze w krotkim zaniku probek); kazdy nacisk to aktywnosc
    _lastActivity = now;
    if (_ignore) return CoEditEvent::None;
    uint32_t wait = _repeats == 0 ? repeatDelayMs : repeatMs;
    if ((uint32_t)(now - _lastStep) < wait) return CoEditEvent::None;
    _lastStep = now;
    if (_repeats < 255) _repeats++;
    return step() ? CoEditEvent::Changed : CoEditEvent::None;
  }

  bool step() {
    int32_t v = _value;
    if (_zone == CoTouchZone::Up) v = clamp(_value + stepTenths);
    else if (_zone == CoTouchZone::Down) v = clamp(_value - stepTenths);
    if (v == _value) return false;
    _value = v;
    _changed = true;
    return true;
  }

  int32_t clamp(int32_t v) const { return v < minTenths ? minTenths : (v > maxTenths ? maxTenths : v); }

  bool _editing = false, _pressed = false, _ignore = false, _stuck = false, _changed = false;
  uint8_t _touchedRun = 0, _released = 0, _repeats = 0;
  int16_t _lastX = 0, _lastY = 0;
  CoTouchZone _zone = CoTouchZone::None;
  int32_t _value = 0;
  uint32_t _pressStart = 0, _lastActivity = 0, _lastStep = 0;
};
