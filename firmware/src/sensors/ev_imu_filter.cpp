#include "ev_imu_filter.h"

#include <Arduino.h>
#include <math.h>

#include "../hud_types.h"

void EvImuPowerFilter::reset() {
  for (int i = 0; i < 5; i++)
    medBuf[i] = 0.0f;
  medIdx = 0;
  lpf1 = lpf2 = fastLedLpf = outLongG = outLedLongG = 0.0f;
  bumpEnv = bumpHoldSec = 0.0f;
  gnssLongFilt = 0.0f;
  gnssAgeSec = 99.0f;
  smoothPowerKw = smoothRegenKw = smoothRegenG = smoothFricG = 0.0f;
  brkLatch = false;
  initialized = false;
}

float EvImuPowerFilter::median5(const float b[5]) {
  float v[5] = {b[0], b[1], b[2], b[3], b[4]};
  for (int i = 1; i < 5; i++) {
    float key = v[i];
    int j = i - 1;
    while (j >= 0 && v[j] > key) {
      v[j + 1] = v[j];
      j--;
    }
    v[j + 1] = key;
  }
  return v[2];
}

void EvImuPowerFilter::updateGnssAccel(float gnssAccelG, float speedKph,
                                       float dtGnss) {
  if (!isfinite(gnssAccelG) || dtGnss < 0.02f || dtGnss > 0.50f)
    return;
  // HUD longG sign: negative = accel, positive = brake
  const float measLongG = constrain(-gnssAccelG, -1.8f, 1.8f);
  if (gnssAgeSec > 1.0f || speedKph < 4.0f) {
    gnssLongFilt = measLongG;
  } else {
    const float a = dtGnss / (0.22f + dtGnss);
    gnssLongFilt += (measLongG - gnssLongFilt) * a;
  }
  gnssAgeSec = 0.0f;
}

void EvImuPowerFilter::stepImu200Hz(float rawLongG, float vertDynG,
                                    float pitchRollRads, float speedKph,
                                    float dt) {
  if (!isfinite(rawLongG))
    return;
  dt = constrain(dt, 0.001f, 0.05f);
  if (gnssAgeSec < 99.0f)
    gnssAgeSec = min(99.0f, gnssAgeSec + dt);

  const float clampedIn = constrain(rawLongG, -2.5f, 2.5f);
  if (!initialized) {
    for (int i = 0; i < 5; i++)
      medBuf[i] = clampedIn;
    lpf1 = lpf2 = fastLedLpf = outLongG = outLedLongG = clampedIn;
    initialized = true;
  } else {
    medBuf[medIdx] = clampedIn;
    medIdx = (uint8_t)((medIdx + 1U) % 5U);
  }
  const float medLong = median5(medBuf);

  // Mount-angle-independent road bump detector (vertical G + severe
  // pitch/roll shock; threshold set high enough that normal braking dive &
  // cornering body roll never trigger pothole hold).
  const float vertShock = constrain((vertDynG - 0.14f) / 0.28f, 0.0f, 1.0f);
  const float pitchShock =
      (speedKph >= 8.0f)
          ? constrain((pitchRollRads - 0.72f) / 0.90f, 0.0f, 1.0f)
          : 0.0f;
  const float instBump = max(vertShock, pitchShock);
  if (instBump > 0.30f) {
    bumpHoldSec = max(bumpHoldSec, 0.10f);
  } else if (bumpHoldSec > 0.0f) {
    bumpHoldSec = max(0.0f, bumpHoldSec - dt);
  }
  if (instBump > bumpEnv) {
    bumpEnv += (instBump - bumpEnv) * 0.45f;
  } else if (bumpHoldSec <= 0.0f) {
    bumpEnv += (instBump - bumpEnv) * (dt / (0.14f + dt));
  }
  const float bumpFactor =
      constrain(max(bumpEnv, bumpHoldSec > 0.0f ? 0.65f : 0.0f), 0.0f, 1.0f);

  // Dedicated crisp LED longitudinal channel: 5-sample median spike filter +
  // fast ~18ms single-pole LPF (stretches gently to ~50ms only on severe
  // vertical pothole impacts) for immediate, flicker-free side LED response.
  const float tauLed = 0.018f + vertShock * 0.034f;
  fastLedLpf += (medLong - fastLedLpf) * (dt / (tauLed + dt));
  float cleanLedG = fastLedLpf;
  if (speedKph < 2.0f && fabsf(cleanLedG) < 0.015f) {
    cleanLedG = 0.0f;
  }
  outLedLongG = cleanLedG;

  // 2nd-order critically damped LPF for numeric screen kW readout: crisp
  // ~0.065s on smooth tarmac, stretches moderately during potholes.
  const float tauBase = (speedKph >= 6.0f) ? 0.065f : 0.050f;
  const float tauEff = tauBase + bumpFactor * 0.28f;
  const float maxStepG = 0.85f - bumpFactor * 0.55f;
  const float a = dt / (tauEff + dt);
  const float err = constrain(medLong - lpf1, -maxStepG, maxStepG);
  lpf1 += err * a;
  lpf2 += (lpf1 - lpf2) * a;

  // On sustained rough/washboard pavement, gently anchor toward GNSS dv/dt
  // (preserves true uphill/downhill grade power on smooth roads).
  if (gnssAgeSec < 0.60f && speedKph >= 10.0f && bumpFactor >= 0.20f) {
    const float pull = (dt / (0.35f + dt)) * bumpFactor;
    lpf1 += (gnssLongFilt - lpf1) * pull;
    lpf2 += (gnssLongFilt - lpf2) * (pull * 0.75f);
  }

  float cleanG = lpf2;
  if (speedKph < 2.0f && fabsf(cleanG) < 0.015f) {
    cleanG = 0.0f;
  }
  outLongG = cleanG;
}

EvImuPowerFilter s_evImuFilter;
static float s_evDisplayLongG = 0.0f;
static float s_evLedLongG = 0.0f;

float getEvDisplayLongGAtomic() {
  portENTER_CRITICAL(&hudFastMux());
  const float v = s_evDisplayLongG;
  portEXIT_CRITICAL(&hudFastMux());
  return v;
}

float getEvLedLongGAtomic() {
  portENTER_CRITICAL(&hudFastMux());
  const float v = s_evLedLongG;
  portEXIT_CRITICAL(&hudFastMux());
  return v;
}

void setEvDisplayLongGAtomic(float v, float vLed) {
  portENTER_CRITICAL(&hudFastMux());
  s_evDisplayLongG = isfinite(v) ? v : 0.0f;
  s_evLedLongG = isfinite(vLed) ? vLed : s_evDisplayLongG;
  portEXIT_CRITICAL(&hudFastMux());
}
