#pragma once

#include <stdint.h>

#include "../hud_types.h"

// ============================================================================
// HILL CLIMB MODE FOR OPEN-LOOP STAGES (TYPE_RALLY DB & GATES, ZERO PACENOTES,
// TIGHTER DELTA SCALING, LIVE DOPPLER GRADE % & ELEVATION PROFILE)
// ============================================================================
static constexpr uint8_t HC_ELEV_CAP = 48;

extern bool s_hillClimbMode;
extern float s_hcStartAltM;
extern bool s_hcStartAltValid;
extern float s_hcClimbGainM;
extern float s_hcPeakAltM;
extern float s_hcGradePct;
extern float s_hcElevPts[HC_ELEV_CAP];
extern uint8_t s_hcElevCount;
extern float s_hcElevStepM;
extern float s_hcLastElevSampleDistM;

inline bool isHillClimbActive(const HUDState &hs, const StageDef &st) {
  return s_hillClimbMode && (hs.stageIdx == 0) && (st.type == TYPE_RALLY);
}

inline bool isHillClimbActive(const HUDState &hs) {
  return s_hillClimbMode && (hs.stageIdx == 0) &&
         (hs.freeStageType == TYPE_RALLY);
}

float hudAutoDeltaScaleSec(const HUDState &hs, StageType t);
float hudPurpleDeltaThresholdSec(const HUDState &hs, StageType t);

void resetHillClimbRunTelemetry(float curAltM, bool altValid);
void updateHillClimbTelemetry(float curAltM, float velD, float speedKph,
                              float distM, bool running, bool fixOk,
                              bool demoOn);
uint8_t copyHillClimbElevSnapshot(float outPts[HC_ELEV_CAP]);

void hudSetOpenLoopModeLocked(bool hillClimb);
