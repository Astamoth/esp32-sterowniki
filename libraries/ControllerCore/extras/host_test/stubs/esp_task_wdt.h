#pragma once
#include "esp_err.h"
#include <cstdint>
#define portNUM_PROCESSORS 2
typedef struct { uint32_t timeout_ms; uint32_t idle_core_mask; bool trigger_panic; } esp_task_wdt_config_t;
extern int g_wdtInitialized; // 1 = TWDT juz istnieje (jak w rdzeniu Arduino)
extern int g_wdtSubscribed, g_wdtResets;
extern uint32_t g_wdtTimeout;
extern int g_wdtFail;          // 1.7.0 (#74): 1 = konfiguracja TWDT konczy sie bledem
inline esp_err_t esp_task_wdt_reconfigure(const esp_task_wdt_config_t* c) {
  if (g_wdtFail) return ESP_FAIL;
  if (!g_wdtInitialized) return ESP_ERR_INVALID_STATE;
  g_wdtTimeout = c->timeout_ms; return ESP_OK;
}
inline esp_err_t esp_task_wdt_init(const esp_task_wdt_config_t* c) { g_wdtInitialized = 1; g_wdtTimeout = c->timeout_ms; return ESP_OK; }
inline esp_err_t esp_task_wdt_status(void*) { return g_wdtSubscribed ? ESP_OK : ESP_ERR_NOT_FOUND; }
inline esp_err_t esp_task_wdt_add(void*) { g_wdtSubscribed = 1; return ESP_OK; }
inline esp_err_t esp_task_wdt_reset() { g_wdtResets++; return ESP_OK; }
