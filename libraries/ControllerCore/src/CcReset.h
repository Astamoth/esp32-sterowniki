#pragma once
#include "CcConfig.h"
#include <esp_system.h>

// Narzedzia zwiazane z powodem resetu i licznikiem startow.
namespace CcReset {
  const char* reasonText(esp_reset_reason_t r);          // "POWERON", "BROWNOUT", "TASK_WDT", ...
  const char* reasonText();                              // dla aktualnego resetu
  bool isUnexpected(esp_reset_reason_t r);               // PANIC / WDT / BROWNOUT
  bool isRestorable(esp_reset_reason_t r);               // unexpected lub restart programowy

  // Zwieksza licznik startow w NVS (wywolaj raz w setup()). Zwraca nowa wartosc.
  // Aby kontynuowac licznik z innego projektu uzyj tej samej przestrzeni nazw i klucza.
  uint32_t incrementBootCount(const char* nvsNamespace = "cc", const char* key = "boots");
  uint32_t bootCount();                                  // wartosc z ostatniego incrementBootCount()
  // 1.7.0 (#67): zeruje licznik w NVS (ta sama przestrzen i klucz co incrementBootCount). Nastepny start = 1.
  bool resetBootCount(const char* nvsNamespace = "cc", const char* key = "boots");
}
