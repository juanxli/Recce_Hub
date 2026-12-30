#include "hill_climb.h"

#include <Arduino.h>
#include <math.h>
#include <string.h>

#include "../core/car_mount.h"
#include "../hud_granular_cfg.h"

extern GranularCfg g_granularCfg;
extern void hudSetFreeStageTypeLocked(StageType targetType);
extern void stopActiveStageRunLocked(const char *toastMsg, bool discardLog);
extern void hudExitRecceIfActiveLocked();
extern void hudPlayUiTone(uint16_t freqHz, uint16_t durMs, float vol);

bool s_hillClimbMode = false;
float s_hcStartAltM = 0.0f;
bool s_hcStartAltValid = false;
float s_hcClimbGainM = 0.0f;
float s_hcPeakAltM = 0.0f;
float s_hcGradePct = 0.0f;
float s_hcElevPts[HC_ELEV_CAP] = {};
uint8_t s_hcElevCount = 0;
float s_hcElevStepM = 25.0f;
float s_hcLastElevSampleDistM = -100.0f;

float hudAutoDeltaScaleSec(const HUDState &hs, StageType t) {
  if (hs.deltaScaleSec > 0.05f)
    return constrain(hs.deltaScaleSec, 0.5f, 5.0f);
  if (t == TYPE_TRACK)
    return 1.5f;
  if (t == TYPE_RALLY && isHillClimbActive(hs))
    return 2.5f;
  return 4.5f;
}

float hudPurpleDeltaThresholdSec(const HUDState &hs, StageType t) {
  if (g_granularCfg.purpleDeltaTenths > 0)
    return (float)g_granularCfg.purpleDeltaTenths * 0.1f;
  if (t == TYPE_RALLY && isHillClimbActive(hs))
    return 1.5f;
  return getPurpleDeltaThresholdSec(t);
}

void resetHillClimbRunTelemetry(float curAltM, bool altValid) {
  const bool ok = altValid && isfinite(curAltM);
  portENTER_CRITICAL(&hudFastMux());
  s_hcStartAltValid = ok;
  s_hcStartAltM = ok ? curAltM : 0.0f;
  s_hcPeakAltM = s_hcStartAltM;
  s_hcClimbGainM = 0.0f;
  s_hcGradePct = 0.0f;
  s_hcElevCount = 0;
  s_hcElevStepM = 25.0f;
  s_hcLastElevSampleDistM = -100.0f;
  if (ok) {
    s_hcElevPts[0] = curAltM;
    s_hcElevCount = 1;
    s_hcLastElevSampleDistM = 0.0f;
  }
  portEXIT_CRITICAL(&hudFastMux());
}

void updateHillClimbTelemetry(float curAltM, float velD, float speedKph,
                              float distM, bool running, bool fixOk,
                              bool demoOn) {
  if (demoOn) {
    curAltM = 320.0f + distM * 0.068f + 12.0f * sinf(distM * 0.008f);
    velD = -(speedKph / 3.6f) * (0.068f + 0.096f * cosf(distM * 0.008f));
    fixOk = true;
  }
  if (!fixOk || !isfinite(curAltM)) {
    portENTER_CRITICAL(&hudFastMux());
    s_hcGradePct *= 0.90f;
    if (fabsf(s_hcGradePct) < 0.15f)
      s_hcGradePct = 0.0f;
    portEXIT_CRITICAL(&hudFastMux());
    return;
  }
  // Low-latency road slope % from MAX-M10S 3D Doppler velocity (velD > 0 = down)
  const float hMps = speedKph / 3.6f;
  portENTER_CRITICAL(&hudFastMux());
  if (hMps >= 2.2f && isfinite(velD)) {
    const float rawGrade = constrain((-velD / hMps) * 100.0f, -30.0f, 30.0f);
    s_hcGradePct += (rawGrade - s_hcGradePct) * 0.22f;
  } else {
    s_hcGradePct *= 0.85f;
    if (fabsf(s_hcGradePct) < 0.2f)
      s_hcGradePct = 0.0f;
  }
  if (!running) {
    portEXIT_CRITICAL(&hudFastMux());
    return;
  }

  if (!s_hcStartAltValid) {
    s_hcStartAltM = curAltM;
    s_hcPeakAltM = curAltM;
    s_hcStartAltValid = true;
    s_hcElevPts[0] = curAltM;
    s_hcElevCount = 1;
    s_hcElevStepM = 25.0f;
    s_hcLastElevSampleDistM = distM;
  }
  s_hcClimbGainM = curAltM - s_hcStartAltM;
  if (curAltM > s_hcPeakAltM) {
    s_hcPeakAltM = curAltM;
  }
  if ((distM - s_hcLastElevSampleDistM) >= s_hcElevStepM ||
      s_hcElevCount == 0) {
    s_hcLastElevSampleDistM = distM;
    if (s_hcElevCount < HC_ELEV_CAP) {
      s_hcElevPts[s_hcElevCount++] = curAltM;
    } else {
      for (uint8_t i = 0; i < HC_ELEV_CAP / 2U; i++) {
        s_hcElevPts[i] = s_hcElevPts[i * 2U];
      }
      s_hcElevCount = HC_ELEV_CAP / 2U;
      s_hcElevStepM = min(400.0f, s_hcElevStepM * 2.0f);
      s_hcElevPts[s_hcElevCount++] = curAltM;
    }
  }
  portEXIT_CRITICAL(&hudFastMux());
}

uint8_t copyHillClimbElevSnapshot(float outPts[HC_ELEV_CAP]) {
  uint8_t cnt = 0;
  portENTER_CRITICAL(&hudFastMux());
  cnt = min<uint8_t>(s_hcElevCount, HC_ELEV_CAP);
  if (cnt > 0) {
    memcpy(outPts, s_hcElevPts, cnt * sizeof(float));
  }
  portEXIT_CRITICAL(&hudFastMux());
  return cnt;
}

void hudSetOpenLoopModeLocked(bool hillClimb) {
  const bool alreadyOpenLoop =
      (S.stageIdx == 0 && S.freeStageType == TYPE_RALLY);
  s_hillClimbMode = hillClimb;
  if (!alreadyOpenLoop) {
    if (hillClimb && !S.customGateValid[0]) {
      S.freeGateSeparated = true;
    }
    hudSetFreeStageTypeLocked(TYPE_RALLY);
    return;
  }
  if (S.runState == STATE_RUNNING || S.runState == STATE_STAGING_COUNTDOWN) {
    stopActiveStageRunLocked(nullptr, false);
  }
  if (hillClimb) {
    hudExitRecceIfActiveLocked();
    if (!S.customGateValid[0]) {
      S.freeGateSeparated = true;
    }
  }
  resetHillClimbRunTelemetry(S.gpsAltM, S.gpsFixOk || S.demoSimOn);
  s_saveSettingsReq = true;
  hudPlayUiTone(hillClimb ? 1720 : 1480, 24, 0.24f);
  showHudToast(hillClimb ? (S.uiLang == LANG_ES ? "MODO SUBIDA · SIN NOTAS"
                                                : "HILL CLIMB · NO NOTES")
                         : (S.uiLang == LANG_ES ? "MODO RALLY · CON NOTAS"
                                                : "RALLY MODE · NOTES ON"),
               hudCol(hillClimb ? COLOR_EMERALD_BRIGHT : COLOR_AMBER), 1200);
}
