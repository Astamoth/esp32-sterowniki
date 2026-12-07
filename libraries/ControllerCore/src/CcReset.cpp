#include "CcReset.h"
#include <Preferences.h>

namespace {
uint32_t s_bootCount = 0;
}

namespace CcReset {

const char* reasonText(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:   return "POWERON";
    case ESP_RST_EXT:       return "EXTERNAL";
    case ESP_RST_SW:        return "SOFTWARE";
    case ESP_RST_PANIC:     return "PANIC";
    case ESP_RST_INT_WDT:   return "INT_WDT";
    case ESP_RST_TASK_WDT:  return "TASK_WDT";
    case ESP_RST_WDT:       return "WDT";
    case ESP_RST_DEEPSLEEP: return "DEEPSLEEP";
    case ESP_RST_BROWNOUT:  return "BROWNOUT";
    case ESP_RST_SDIO:      return "SDIO";
    default: break;
  }
  // Powody dodane w nowszych wersjach ESP-IDF (m.in. ESP32-C6). Porownujemy liczby, a nie nazwy enumow,
  // dzieki czemu kod kompiluje sie tez na starszych wersjach IDF, w ktorych tych nazw nie ma.
  switch ((int)r) {
    case 11: return "USB";          // reset przez USB (np. otwarcie/zamkniecie monitora portu)
    case 12: return "JTAG";
    case 13: return "EFUSE";
    case 14: return "PWR_GLITCH";   // zaklocenie zasilania
    case 15: return "CPU_LOCKUP";
    default: return "UNKNOWN";
  }
}

const char* reasonText() { return reasonText(esp_reset_reason()); }

bool isUnexpected(esp_reset_reason_t r) {
  return r == ESP_RST_PANIC || r == ESP_RST_INT_WDT || r == ESP_RST_TASK_WDT ||
         r == ESP_RST_WDT || r == ESP_RST_BROWNOUT ||
         (int)r == 14 /* PWR_GLITCH */ || (int)r == 15 /* CPU_LOCKUP */;
}

bool isRestorable(esp_reset_reason_t r) { return isUnexpected(r) || r == ESP_RST_SW; }

uint32_t incrementBootCount(const char* nvsNamespace, const char* key) {
  Preferences prefs;
  if (prefs.begin(nvsNamespace, false)) {
    s_bootCount = prefs.getUInt(key, 0) + 1;
    prefs.putUInt(key, s_bootCount);
    prefs.end();
  } else {
    CC_LOG("[RESET] NVS open failed, boot counter unavailable.\n");
  }
  return s_bootCount;
}

uint32_t bootCount() { return s_bootCount; }

bool resetBootCount(const char* nvsNamespace, const char* key) {
  Preferences prefs;
  if (!prefs.begin(nvsNamespace, false)) {
    CC_LOG("[RESET] NVS open failed, boot counter not reset.\n");
    return false;
  }
  bool ok = prefs.putUInt(key, 0) > 0;
  prefs.end();
  if (ok) s_bootCount = 0;
  return ok;
}

} // namespace CcReset
