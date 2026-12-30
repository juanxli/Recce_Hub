#pragma once

#include <stdint.h>

#include "../hud_types.h"
#include "stint_history.h"

// ============================================================================
// ON-DEVICE INTERACTIVE TRACK SHOW MODE (CYCLES THROUGH TRACK-BATTLE SCREENS,
// BANNERS, DRIVER COLORS, LEDS & MODALS WITHOUT ALTERING SAVED DATA)
// ============================================================================
static constexpr uint8_t SHOW_MODE_SCENE_COUNT = 9;
static constexpr float SHOW_MODE_SCENE_DUR_SEC = 4.6f;

struct ShowModeBackup {
  HUDState hud;
  StintLapRecord laps[STINT_LAP_HISTORY_CAP];
  uint8_t lapCount = 0;
  uint8_t lapScroll = 0;
  bool pitRecapOpen = false;
  bool pitRecapDismissed = false;
  uint16_t pitRecapLaps = 0;
  float pitRecapBestSec = 0.0f;
  float pitRecapOverallSec = 0.0f;
  char pitRecapDrvTag[4] = "DRV";
  uint8_t pitRecapDrvIdx = 0;
  uint8_t pitRecapStartRank = 0;
  float pitRecapTopSpeedKph = 0.0f;
  float pitRecapPeakG = 0.0f;
  bool pitRecapNewPb = false;
  bool pitRecapTookP1 = false;
  bool pitLapsViewOpen = false;
  bool handoverPromptActive = false;
};

extern bool s_showModeActive;
extern bool s_showModePaused;
extern uint8_t s_showModeScene;
extern float s_showModeElapsedSec;
extern ShowModeBackup *s_showModeBackup;
extern bool s_handoverPromptActive;

const char *getTrackShowSceneTitle(uint8_t sceneIdx, bool isEs);
void applyTrackShowSceneLocked(uint8_t sceneIdx, float tInScene);
void startTrackShowModeLocked();
void stopTrackShowModeLocked(bool showToast = true);
void stepTrackShowModeLocked(float dtSec);
void handleTrackShowModeTouchLocked(int16_t tx, int16_t ty);
