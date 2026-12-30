#pragma once

#include <stdint.h>

// ============================================================================
// BUMP-REJECTING EV IMU POWER ESTIMATOR (200Hz MEDIAN + VERTICAL-SHOCK GATE +
// 2-POLE LPF + GNSS ROUGH-ROAD ANCHOR + HYSTERETIC REGEN/DRIVE LATCH)
// ============================================================================
struct EvImuPowerFilter {
  float medBuf[5] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
  uint8_t medIdx = 0;
  float lpf1 = 0.0f;
  float lpf2 = 0.0f;
  float fastLedLpf = 0.0f;
  float outLongG = 0.0f;
  float outLedLongG = 0.0f;
  float bumpEnv = 0.0f;
  float bumpHoldSec = 0.0f;
  float gnssLongFilt = 0.0f;
  float gnssAgeSec = 99.0f;
  float smoothPowerKw = 0.0f;
  float smoothRegenKw = 0.0f;
  float smoothRegenG = 0.0f;
  float smoothFricG = 0.0f;
  bool brkLatch = false;
  bool initialized = false;

  void reset();
  static float median5(const float b[5]);
  void updateGnssAccel(float gnssAccelG, float speedKph, float dtGnss);
  void stepImu200Hz(float rawLongG, float vertDynG, float pitchRollRads,
                    float speedKph, float dt);
};

extern EvImuPowerFilter s_evImuFilter;

float getEvDisplayLongGAtomic();
float getEvLedLongGAtomic();
void setEvDisplayLongGAtomic(float v, float vLed = 0.0f);
