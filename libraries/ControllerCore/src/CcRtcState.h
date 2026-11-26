#pragma once
#include "CcConfig.h"
#include "CcReset.h"

enum class CcRestoreDecision : uint8_t {
  ColdStart,   // zasilanie / reset reczny / nieznany powod: start w stanie bezpiecznym
  Restore,     // awaryjny restart: przywroc value()
  CrashLoop,   // za duzo awaryjnych restartow z rzedu: stan bezpieczny, value() == 0
  InvalidRtc   // dane RTC uszkodzone: stan bezpieczny
};

// Pamiec RTC przezywajaca reset WDT / panic / brownout / restart programowy, kasowana po odcieciu zasilania.
// Przechowuje jedno 32-bitowe slowo projektu (np. maske wlaczonych wyjsc) + licznik awaryjnych restartow.
// Tylko JEDNA instancja w programie.
class CcRtcState {
 public:
  // Wywolaj RAZ, na poczatku setup(), PRZED pierwszym setValue().
  void begin(uint8_t maxUnexpectedResets = 3, uint32_t stableRunMs = 10UL * 60UL * 1000UL);
  void loop();                          // zeruje licznik awarii po stableRunMs stabilnej pracy

  CcRestoreDecision decision() const { return _decision; }
  const char* decisionText() const;     // POWER_OFF / RESTORED / CRASH_LOOP_OFF / RTC_INVALID_OFF
  uint32_t value() const;               // zapamietana wartosc (po decyzji Restore)
  void setValue(uint32_t v);            // zapisuj przy kazdej zmianie stanu wyjsc
  uint8_t unexpectedResets() const;

 private:
  CcRestoreDecision _decision = CcRestoreDecision::ColdStart;
  uint8_t _max = 3;
  uint32_t _stableMs = 600000UL;
  bool _stableMarked = false;
};
