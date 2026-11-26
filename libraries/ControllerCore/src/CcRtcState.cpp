#include "CcRtcState.h"
#include <esp_attr.h>
#include <esp_timer.h>

namespace {
struct CcRtcData {
  uint32_t magic;
  uint32_t value;
  uint8_t unexpected;
  uint8_t pad[3];
  uint32_t checksum;
};
constexpr uint32_t CC_RTC_MAGIC = 0x43435254UL; // "CCRT"
}

static RTC_NOINIT_ATTR CcRtcData s_rtc;

static uint32_t rtcCalc() {
  return s_rtc.magic ^ (s_rtc.value * 0x9E3779B1UL) ^ ((uint32_t)s_rtc.unexpected << 24) ^ 0xA5A5C3C3UL;
}
static bool rtcValid() { return s_rtc.magic == CC_RTC_MAGIC && s_rtc.checksum == rtcCalc(); }
static void rtcCommit() {
  s_rtc.magic = CC_RTC_MAGIC;
  s_rtc.checksum = rtcCalc();
}
static void rtcClear() {
  memset(&s_rtc, 0, sizeof(s_rtc));
  rtcCommit();
}

void CcRtcState::begin(uint8_t maxUnexpectedResets, uint32_t stableRunMs) {
  _max = maxUnexpectedResets;
  _stableMs = stableRunMs;
  _stableMarked = false;
  esp_reset_reason_t reason = esp_reset_reason();

  if (!CcReset::isRestorable(reason)) {
    rtcClear();
    _decision = CcRestoreDecision::ColdStart;
    CC_LOG("[RTC] Power-on/manual reset (%s): safe start.\n", CcReset::reasonText(reason));
    return;
  }
  if (!rtcValid()) {
    rtcClear();
    _decision = CcRestoreDecision::InvalidRtc;
    CC_LOG("[RTC] Invalid RTC data: safe start.\n");
    return;
  }
  if (CcReset::isUnexpected(reason) && s_rtc.unexpected < 255) s_rtc.unexpected++;
  if (_max > 0 && s_rtc.unexpected >= _max) {
    s_rtc.value = 0;
    _decision = CcRestoreDecision::CrashLoop;
    CC_LOG("[RTC] %u unexpected resets in a row: safe start.\n", (unsigned)s_rtc.unexpected);
  } else {
    _decision = CcRestoreDecision::Restore;
    CC_LOG("[RTC] Restoring state after %s (value=%lu).\n", CcReset::reasonText(reason), (unsigned long)s_rtc.value);
  }
  rtcCommit();
}

void CcRtcState::loop() {
  if (_stableMarked) return;
  if (esp_timer_get_time() < (int64_t)_stableMs * 1000LL) return;
  _stableMarked = true;
  if (s_rtc.unexpected != 0) {
    s_rtc.unexpected = 0;
    rtcCommit();
    CC_LOG("[RTC] Stable run: unexpected-reset counter cleared.\n");
  }
}

const char* CcRtcState::decisionText() const {
  switch (_decision) {
    case CcRestoreDecision::Restore:    return "RESTORED";
    case CcRestoreDecision::CrashLoop:  return "CRASH_LOOP_OFF";
    case CcRestoreDecision::InvalidRtc: return "RTC_INVALID_OFF";
    default:                            return "POWER_OFF";
  }
}

uint32_t CcRtcState::value() const { return s_rtc.value; }

void CcRtcState::setValue(uint32_t v) {
  s_rtc.value = v;
  rtcCommit();
}

uint8_t CcRtcState::unexpectedResets() const { return s_rtc.unexpected; }

#ifdef CC_HOST_TEST
// Tylko do testow na komputerze: symulacja uszkodzonej pamieci RTC.
void ccTestCorruptRtc() { s_rtc.checksum ^= 0xFFFFu; }
#endif
