#pragma once

#include <stdint.h>

static constexpr uint32_t RTC_PANIC_MAGIC = 0x50414E43UL; // "PANC"

struct RtcPanicRecord {
  uint32_t magic;
  int32_t core;
  uint32_t exception;
  uint32_t pc;
  uint32_t a0;
  uint32_t sp;
  uint32_t exccause;
  uint32_t excvaddr;
  uint32_t bt[6];
  uint8_t btCount;
  uint8_t loopStage;
  uint8_t sensorStage;
  uint32_t loopTick;
  uint32_t sensorTick;
  uint32_t panicTick;
  char taskName[16];
  char reason[48];
};

extern volatile uint8_t s_loopStage;
extern volatile uint32_t s_loopTick;
extern volatile uint8_t s_sensorStage;
extern volatile uint32_t s_sensorTick;
extern RtcPanicRecord s_rtcPanic;
