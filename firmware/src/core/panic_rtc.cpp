#include "panic_rtc.h"

#include <Arduino.h>
#include <esp_debug_helpers.h>
#include <esp_private/panic_internal.h>
#include <esp_spi_flash.h>
#include <xtensa/xtensa_context.h>

volatile uint8_t s_loopStage = 0;
volatile uint32_t s_loopTick = 0;
volatile uint8_t s_sensorStage = 0;
volatile uint32_t s_sensorTick = 0;

RTC_NOINIT_ATTR RtcPanicRecord s_rtcPanic;

extern "C" void __real_esp_panic_handler(panic_info_t *info);
extern "C" void IRAM_ATTR __wrap_esp_panic_handler(panic_info_t *info) {
  s_rtcPanic.magic = RTC_PANIC_MAGIC;
  s_rtcPanic.core = info ? info->core : -1;
  s_rtcPanic.exception = info ? (uint32_t)info->exception : 0U;
  s_rtcPanic.pc = (info && info->addr) ? (uint32_t)(uintptr_t)info->addr : 0U;
  s_rtcPanic.a0 = 0U;
  s_rtcPanic.sp = 0U;
  s_rtcPanic.exccause = 0U;
  s_rtcPanic.excvaddr = 0U;
  s_rtcPanic.btCount = 0U;
  s_rtcPanic.loopStage = s_loopStage;
  s_rtcPanic.sensorStage = s_sensorStage;
  s_rtcPanic.loopTick = s_loopTick;
  s_rtcPanic.sensorTick = s_sensorTick;
  s_rtcPanic.panicTick = (uint32_t)xTaskGetTickCountFromISR();
  for (int i = 0; i < 6; i++) {
    s_rtcPanic.bt[i] = 0U;
  }

  s_rtcPanic.reason[0] = '\0';
  s_rtcPanic.taskName[0] = '\0';

  // Capture register & backtrace state FIRST (IRAM/DRAM only) before touching
  // any Flash-resident strings or FreeRTOS symbols like pcTaskGetName().
  if (info && info->frame) {
    const XtExcFrame *exc = reinterpret_cast<const XtExcFrame *>(info->frame);
    const uint32_t rawPc = (uint32_t)exc->pc;
    const uint32_t rawA0 = (uint32_t)exc->a0;
    const uint32_t rawSp = (uint32_t)exc->a1;
    if (rawPc != 0U) {
      s_rtcPanic.pc = rawPc;
    }
    s_rtcPanic.a0 =
        (rawA0 != 0U) ? ((rawA0 & 0x3FFFFFFFUL) | 0x40000000UL) : 0U;
    s_rtcPanic.sp = rawSp;
    s_rtcPanic.exccause = (uint32_t)exc->exccause;
    s_rtcPanic.excvaddr = (uint32_t)exc->excvaddr;

    esp_backtrace_frame_t stk = {};
    stk.pc = rawPc;
    stk.sp = rawSp;
    stk.next_pc = rawA0;
    stk.exc_frame = info->frame;
    if (stk.pc != 0U) {
      s_rtcPanic.bt[s_rtcPanic.btCount++] =
          (stk.pc & 0x3FFFFFFFUL) | 0x40000000UL;
    }
    for (int i = 0; i < 5 && stk.next_pc != 0U; i++) {
      if (!esp_backtrace_get_next_frame(&stk)) {
        break;
      }
      if (stk.pc != 0U) {
        s_rtcPanic.bt[s_rtcPanic.btCount++] =
            (stk.pc & 0x3FFFFFFFUL) | 0x40000000UL;
      }
    }
  }

  if (spi_flash_cache_enabled()) {
    const char *rSrc =
        (info && info->reason)
            ? info->reason
            : ((info && info->description) ? info->description : "");
    size_t ri = 0;
    while (rSrc && rSrc[ri] && ri + 1 < sizeof(s_rtcPanic.reason)) {
      char c = rSrc[ri];
      s_rtcPanic.reason[ri] = (c >= 32 && c < 127) ? c : '_';
      ri++;
    }
    s_rtcPanic.reason[ri] = '\0';

    const char *tName = pcTaskGetName(nullptr);
    size_t ti = 0;
    while (tName && tName[ti] && ti + 1 < sizeof(s_rtcPanic.taskName)) {
      char c = tName[ti];
      s_rtcPanic.taskName[ti] = (c >= 32 && c < 127) ? c : '_';
      ti++;
    }
    s_rtcPanic.taskName[ti] = '\0';
  }
  __real_esp_panic_handler(info);
}
