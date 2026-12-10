#include "CcWatchdog.h"
#include <esp_task_wdt.h>
#include <esp_err.h>

CcWatchdog ccWatchdog;

bool CcWatchdog::begin(uint32_t timeoutMs) {
  _enabled = false;   // 1.7.0 (#74): po nieudanej konfiguracji enabled() = false (CcApp zglasza NO_WDT)
  esp_task_wdt_config_t config = {};
  config.timeout_ms = timeoutMs;
  config.idle_core_mask = (1U << portNUM_PROCESSORS) - 1U;
  config.trigger_panic = true;

  esp_err_t err = esp_task_wdt_reconfigure(&config);
  if (err == ESP_ERR_INVALID_STATE) err = esp_task_wdt_init(&config);
  if (err != ESP_OK) {
    CC_LOG("[WDT] Configuration error: %d\n", (int)err);
    return false;
  }

  esp_err_t status = esp_task_wdt_status(NULL);
  if (status == ESP_ERR_NOT_FOUND) {
    err = esp_task_wdt_add(NULL);
    if (err != ESP_OK) {
      CC_LOG("[WDT] Task registration error: %d\n", (int)err);
      return false;
    }
  } else if (status != ESP_OK) {
    CC_LOG("[WDT] Unexpected status: %d\n", (int)status);
    return false;
  }
  _enabled = true;
  _timeoutMs = timeoutMs;
  CC_LOG("[WDT] Active, timeout %lu ms.\n", (unsigned long)timeoutMs);
  return true;
}

void CcWatchdog::feed() {
  if (!_enabled) return;
  esp_err_t err = esp_task_wdt_reset();
  if (err != ESP_OK) {
    CC_LOG("[WDT] Reset error: %d\n", (int)err);
  }
}
