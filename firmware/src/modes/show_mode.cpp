#include "show_mode.h"

#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../hud_logic_pure.h"

extern void hudInvalidateViewportCache();
extern void hudPlayUiTone(uint16_t freqHz, uint16_t durMs, float vol);
extern void hudPlayUiToneEx(uint16_t freqHz, uint16_t durMs, float vol,
                            uint8_t repeats, uint16_t gapMs);

bool s_showModeActive = false;
bool s_showModePaused = false;
uint8_t s_showModeScene = 0;
float s_showModeElapsedSec = 0.0f;
ShowModeBackup *s_showModeBackup = nullptr;

const char *getTrackShowSceneTitle(uint8_t sceneIdx, bool isEs) {
  static const char *const kSceneEn[SHOW_MODE_SCENE_COUNT] = {
      "AUTO-DETECT CIRCUIT",   "AUTO-RIVAL + PROJ ^P2",
      "CHRONO + PROJ P1!",     "OVERTAKE + LED WAVE",
      "NEW P1 + PURPLE WAVE",  "PASS THE HUD CARD",
      "REASSIGN WRONG DRIVER", "FRIENDS STANDINGS",
      "COLOR LAPS & SWAP"};
  static const char *const kSceneEs[SHOW_MODE_SCENE_COUNT] = {
      "AUTO-DETECTAR CIRCUITO", "AUTO-RIVAL + PROY ^P2",
      "CRONO + PROY P1!",       "ADELANTAMIENTO + LED",
      "NUEVO P1 + OLA MORADA",  "TARJETA PASA EL HUD",
      "CAMBIAR PILOTO VTA",     "CLASIF. AMIGOS",
      "VUELTAS Y CAMBIO"};
  const uint8_t sc = sceneIdx % SHOW_MODE_SCENE_COUNT;
  return isEs ? kSceneEs[sc] : kSceneEn[sc];
}

void applyTrackShowSceneLocked(uint8_t sceneIdx, float tInScene) {
  sceneIdx %= SHOW_MODE_SCENE_COUNT;
  s_showModeScene = sceneIdx;

  // Reset modal flags cleanly before applying the scene
  S.menuOpen = false;
  S.bleOverlayOpen = false;
  S.gpsDebugOpen = false;
  S.timeslipOpen = false;
  S.recce.active = false;
  S.alarmPopupVisible = false;
  S.pitOverlayOpen = false;
  S.friendsModeLocked = false;
  S.friendsOverlayTab = 0;
  s_pitLapsViewOpen = false;
  s_pitRecapOpen = false;
  s_reassignPickerOpen = false;
  s_handoverPromptActive = false;
  S.autoDetectTrackReady = false;
  S.farFromTrackWarn = false;
  S.track.overtakeBannerSec = 0.0f;
  S.track.lapHoldSec = 0.0f;
  S.track.lapHoldKind = 0;
  S.toastText[0] = '\0';
  S.toastExpireMs = 0;

  S.stageIdx = 0;
  S.freeStageType = TYPE_TRACK;
  S.demoSimOn = true;
  S.gpsFixOk = true;
  S.ubloxOnline = true;
  S.satsUsed = 18;
  S.satsTracked = 24;
  S.hdop = 0.8f;
  strlcpy(S.activeTrackName, "CIRCUITO KOTARR", sizeof(S.activeTrackName));
  S.activeStintNum = 2;
  S.lapNum = 4;

  // Seed 4 realistic color-coded friends
  auto seedDrv = [](DriverProfile &d, const char *name, const char *tag,
                    float best, float s1, float s2, float s3, uint16_t laps) {
    strlcpy(d.name, name, sizeof(d.name));
    strlcpy(d.tag, tag, sizeof(d.tag));
    d.bestLapSec = best;
    d.bestSec[0] = s1;
    d.bestSec[1] = s2;
    d.bestSec[2] = s3;
    d.validLaps = laps;
    d.stintCount = 2;
    d.stintLapNum = laps + 1;
  };
  for (uint8_t i = 0; i < MAX_DRIVER_PROFILES; i++) {
    S.drivers[i] = DriverProfile();
    snprintf(S.drivers[i].name, sizeof(S.drivers[i].name), "DRIVER %u",
             (unsigned)(i + 1));
    snprintf(S.drivers[i].tag, sizeof(S.drivers[i].tag), "D%02u",
             (unsigned)(i + 1));
  }
  seedDrv(S.drivers[0], "JUAN", "JUA", 65.12f, 21.10f, 23.20f, 20.82f, 4);
  seedDrv(S.drivers[1], "ALEX", "ALE", 64.52f, 20.92f, 22.95f, 20.65f, 6);
  seedDrv(S.drivers[2], "MARCOS", "MAR", 64.78f, 21.05f, 23.02f, 20.71f, 5);
  seedDrv(S.drivers[3], "CARLOS", "CAR", 65.94f, 21.45f, 23.51f, 20.98f, 3);
  seedDrv(S.drivers[4], "SOFIA", "SOF", 66.20f, 21.60f, 23.60f, 21.00f, 2);
  seedDrv(S.drivers[5], "DIEGO", "DIE", 0.0f, 0.0f, 0.0f, 0.0f, 0);

  S.activeDriverIdx = 0; // JUAN (Emerald)
  S.track.bestLapSec = S.drivers[0].bestLapSec;
  S.track.overallBestLapSec = S.drivers[1].bestLapSec;
  strlcpy(S.track.overallBestTag, "ALE", sizeof(S.track.overallBestTag));
  for (int i = 0; i < 3; i++) {
    S.track.bestSec[i] = S.drivers[0].bestSec[i];
    S.track.overallBestSec[i] = S.drivers[1].bestSec[i];
  }
  S.track.curLapFlag = LAP_VALID;
  S.track.totalRankedDrivers = 5;

  // Populate demo stint lap history
  portENTER_CRITICAL(&s_stintLapMux);
  if (s_stintLapHist) {
    s_stintLapCount = 0;
    s_stintLapScroll = 0;
    auto pushL = [&](uint16_t ln, uint8_t dIdx, const char *tg, float sec,
                     float s1, float s2, float s3, float top, LapFlag fl) {
      if (s_stintLapCount >= STINT_LAP_HISTORY_CAP)
        return;
      StintLapRecord r = {};
      r.lapNum = ln;
      r.driverIdx = dIdx;
      strlcpy(r.driverTag, tg, sizeof(r.driverTag));
      r.lapSec = sec;
      r.sec[0] = s1;
      r.sec[1] = s2;
      r.sec[2] = s3;
      r.topSpeedKph = top;
      r.flag = fl;
      s_stintLapHist[s_stintLapCount++] = r;
    };
    pushL(1, 1, "ALE", 64.52f, 20.92f, 22.95f, 20.65f, 144.0f, LAP_VALID);
    pushL(2, 2, "MAR", 64.78f, 21.05f, 23.02f, 20.71f, 142.0f, LAP_VALID);
    pushL(3, 3, "CAR", 65.94f, 21.45f, 23.51f, 20.98f, 139.0f, LAP_VALID);
    pushL(4, 0, "JUA", 65.12f, 21.10f, 23.20f, 20.82f, 145.0f, LAP_VALID);
    pushL(5, 0, "JUA", 64.21f, 20.85f, 22.80f, 20.56f, 148.0f, LAP_VALID);
  }
  portEXIT_CRITICAL(&s_stintLapMux);

  const float u = constrain(tInScene / SHOW_MODE_SCENE_DUR_SEC, 0.0f, 1.0f);

  switch (sceneIdx) {
  case 0: // Auto-Detect Circuit on Arrival (stationary pre-flight + 1-tap green banner)
    S.activeView = 0;
    S.runState = STATE_IDLE;
    S.speedKph = 0.0f;
    S.displaySpeedKph = 0.0f;
    S.rpm = 900;
    S.gear = 0;
    S.deltaSec = 0.0f;
    strlcpy(S.activeTrackName, "FREE TRACK", sizeof(S.activeTrackName));
    S.autoDetectTrackReady = true;
    strlcpy(S.autoDetectTrackId, "ES_KOTARR", sizeof(S.autoDetectTrackId));
    strlcpy(S.autoDetectTrackName, "CIRCUITO KOTARR",
            sizeof(S.autoDetectTrackName));
    S.autoDetectTrackDistKm = 0.4f;
    s_handoverPromptActive = true;
    break;

  case 1: // Live Auto-Rival (VS MAR) + Projected Climb ^P2 on Delta View
    S.activeView = 0;
    S.runState = STATE_RUNNING;
    S.deltaTargetMode = (uint8_t)hud_pure::DELTA_TGT_AUTO_RIVAL;
    S.friendsChaseLeader = true;
    S.track.activeRivalIdx = 2;
    strlcpy(S.track.activeRivalTag, "MAR", sizeof(S.track.activeRivalTag));
    S.speedKph = 118.0f + 22.0f * sinf(u * 3.14159f);
    S.displaySpeedKph = S.speedKph;
    S.rpm = 5600 + (uint16_t)(900.0f * sinf(u * 3.14159f));
    S.gear = 4;
    S.elapsedSec = 31.4f + tInScene;
    S.deltaSec = -0.12f - 0.34f * u; // Pulling ahead of MAR!
    S.track.predLapSec = 64.78f + S.deltaSec;
    S.track.curRankPos = 3;
    S.track.projRankPos = 2;
    S.track.projRankDelta = 1;
    S.track.curSec[0] = 20.98f;
    S.track.curSecState[0] = 1;
    break;

  case 2: // Pushing for P1! (Purple pill) on Chrono View
    S.activeView = 1;
    S.runState = STATE_RUNNING;
    S.deltaTargetMode = (uint8_t)hud_pure::DELTA_TGT_AUTO_RIVAL;
    S.friendsChaseLeader = true;
    S.track.activeRivalIdx = 1;
    strlcpy(S.track.activeRivalTag, "ALE", sizeof(S.track.activeRivalTag));
    S.speedKph = 136.0f + 14.0f * u;
    S.displaySpeedKph = S.speedKph;
    S.rpm = 6200 + (uint16_t)(550.0f * u);
    S.gear = 5;
    S.elapsedSec = 48.2f + tInScene;
    S.deltaSec = -0.31f - 0.14f * u;
    S.track.predLapSec = 64.52f + S.deltaSec;
    S.track.curRankPos = 3;
    S.track.projRankPos = 1;
    S.track.projRankDelta = 2;
    S.track.curSec[0] = 20.85f;
    S.track.curSecState[0] = 2;
    S.track.curSec[1] = 22.80f;
    S.track.curSecState[1] = 2;
    S.track.lastCrossedIdx = 1;
    break;

  case 3: // Overtake Celebration (Beat Marcos -> P2 + Emerald LED Wave!)
    S.activeView = 0;
    S.runState = STATE_RUNNING;
    S.deltaTargetMode = (uint8_t)hud_pure::DELTA_TGT_AUTO_RIVAL;
    S.track.activeRivalIdx = 1;
    strlcpy(S.track.activeRivalTag, "ALE", sizeof(S.track.activeRivalTag));
    S.speedKph = 142.0f;
    S.displaySpeedKph = 142.0f;
    S.rpm = 6450;
    S.gear = 5;
    S.elapsedSec = 1.8f + tInScene;
    S.lastFinishSec = 64.54f;
    S.deltaSec = -0.24f;
    S.track.predLapSec = 64.54f;
    S.track.curRankPos = 2;
    S.track.projRankPos = 2;
    S.track.projRankDelta = 0;
    S.track.overtakeBannerSec = max(0.5f, 3.5f - tInScene * 0.5f);
    S.track.overtakeNewPos = 2;
    S.track.overtakeGain = 1;
    strlcpy(S.track.overtakeBeatenTag, "MAR", sizeof(S.track.overtakeBeatenTag));
    S.track.overtakeMarginSec = 0.24f;
    break;

  case 4: // NEW P1 Celebration (Beat Alex -> P1 + Purple LED Wave!)
    S.activeView = 0;
    S.runState = STATE_RUNNING;
    S.deltaTargetMode = (uint8_t)hud_pure::DELTA_TGT_LEADER;
    S.track.activeRivalIdx = 0;
    strlcpy(S.track.activeRivalTag, "JUA", sizeof(S.track.activeRivalTag));
    S.drivers[0].bestLapSec = 64.21f;
    S.track.bestLapSec = 64.21f;
    S.track.overallBestLapSec = 64.21f;
    strlcpy(S.track.overallBestTag, "JUA", sizeof(S.track.overallBestTag));
    S.speedKph = 148.0f;
    S.displaySpeedKph = 148.0f;
    S.rpm = 6700;
    S.gear = 5;
    S.elapsedSec = 2.1f + tInScene;
    S.lastFinishSec = 64.21f;
    S.deltaSec = -0.31f;
    S.track.predLapSec = 64.21f;
    S.track.curRankPos = 1;
    S.track.projRankPos = 1;
    S.track.projRankDelta = 0;
    S.track.lapHoldSec = 3.5f;
    S.track.lapHoldKind = 2;
    S.track.lapHoldNo = 5;
    S.track.overtakeBannerSec = max(0.5f, 3.5f - tInScene * 0.5f);
    S.track.overtakeNewPos = 1;
    S.track.overtakeGain = 2;
    strlcpy(S.track.overtakeBeatenTag, "ALE", sizeof(S.track.overtakeBeatenTag));
    S.track.overtakeMarginSec = 0.31f;
    break;

  case 5: // "Pass the HUD" Stint Card (Rank Move P3 -> P1!, 3 Action Buttons)
    S.activeView = 0;
    S.runState = STATE_IDLE;
    S.speedKph = 0.0f;
    S.displaySpeedKph = 0.0f;
    S.drivers[0].bestLapSec = 64.21f;
    S.drivers[0].bestSec[0] = 20.85f;
    S.drivers[0].bestSec[1] = 22.80f;
    S.drivers[0].bestSec[2] = 20.20f; // Theo 63.85 (-0.36s)
    S.track.bestLapSec = 64.21f;
    S.track.overallBestLapSec = 64.21f;
    s_pitRecapDrvIdx = 0;
    strlcpy(s_pitRecapDrvTag, "JUA", sizeof(s_pitRecapDrvTag));
    s_pitRecapStartRank = 3;
    s_pitRecapLaps = 5;
    s_pitRecapBestSec = 64.21f;
    s_pitRecapOverallSec = 64.21f;
    s_pitRecapTopSpeedKph = 148.0f;
    s_pitRecapPeakG = 1.24f;
    s_pitRecapNewPb = true;
    s_pitRecapTookP1 = true;
    s_pitRecapOpen = true;
    break;

  case 6: // Wrong Driver? Reassign Stint Picker Modal
    S.runState = STATE_IDLE;
    S.speedKph = 0.0f;
    s_reassignFromDrvIdx = 0;
    s_reassignLapHistIdx = -1;
    s_reassignPickerOpen = true;
    break;

  case 7: // Friends Standings Leaderboard + 3-Way Auto-Rival Toggle
    S.runState = STATE_IDLE;
    S.speedKph = 0.0f;
    S.drivers[0].bestLapSec = 64.21f;
    S.track.overallBestLapSec = 64.21f;
    strlcpy(S.track.overallBestTag, "JUA", sizeof(S.track.overallBestTag));
    S.friendsModeLocked = true;
    S.pitOverlayOpen = true;
    S.pitTab = PIT_TAB_DRIVERS;
    S.friendsOverlayTab = 1;
    S.friendsSummaryReady = true;
    S.friendsLastSummaryDriverIdx = 0;
    S.friendsStintLaps = 5;
    S.friendsStintBestSec = 64.21f;
    S.friendsStintTopSpeedKph = 148.0f;
    S.friendsStintMaxG = 1.24f;
    S.deltaTargetMode = (uint8_t)hud_pure::DELTA_TGT_AUTO_RIVAL;
    strlcpy(S.track.activeRivalTag, "ALE", sizeof(S.track.activeRivalTag));
    break;

  case 8: // Color-Coded Stint Laps Table (Tap Row = Reassign)
    S.runState = STATE_IDLE;
    S.speedKph = 0.0f;
    S.pitOverlayOpen = true;
    s_pitLapsViewOpen = true;
    break;
  }
}

void startTrackShowModeLocked() {
  if (s_showModeActive)
    return;
  if (!s_showModeBackup) {
    s_showModeBackup =
        (ShowModeBackup *)ps_malloc(sizeof(ShowModeBackup));
    if (!s_showModeBackup) {
      s_showModeBackup =
          (ShowModeBackup *)malloc(sizeof(ShowModeBackup));
    }
  }
  if (!s_showModeBackup) {
    showHudToast("SHOW MODE: LOW RAM", COLOR_RED, 1400);
    return;
  }
  s_showModeBackup->hud = S;
  portENTER_CRITICAL(&s_stintLapMux);
  s_showModeBackup->lapCount = s_stintLapCount;
  s_showModeBackup->lapScroll = s_stintLapScroll;
  if (s_stintLapHist && s_stintLapCount > 0) {
    memcpy(s_showModeBackup->laps, s_stintLapHist,
           min<uint8_t>(s_stintLapCount, STINT_LAP_HISTORY_CAP) *
               sizeof(StintLapRecord));
  }
  portEXIT_CRITICAL(&s_stintLapMux);
  s_showModeBackup->pitRecapOpen = s_pitRecapOpen;
  s_showModeBackup->pitRecapDismissed = s_pitRecapDismissed;
  s_showModeBackup->pitRecapLaps = s_pitRecapLaps;
  s_showModeBackup->pitRecapBestSec = s_pitRecapBestSec;
  s_showModeBackup->pitRecapOverallSec = s_pitRecapOverallSec;
  strlcpy(s_showModeBackup->pitRecapDrvTag, s_pitRecapDrvTag,
          sizeof(s_showModeBackup->pitRecapDrvTag));
  s_showModeBackup->pitRecapDrvIdx = s_pitRecapDrvIdx;
  s_showModeBackup->pitRecapStartRank = s_pitRecapStartRank;
  s_showModeBackup->pitRecapTopSpeedKph = s_pitRecapTopSpeedKph;
  s_showModeBackup->pitRecapPeakG = s_pitRecapPeakG;
  s_showModeBackup->pitRecapNewPb = s_pitRecapNewPb;
  s_showModeBackup->pitRecapTookP1 = s_pitRecapTookP1;
  s_showModeBackup->pitLapsViewOpen = s_pitLapsViewOpen;
  s_showModeBackup->handoverPromptActive = s_handoverPromptActive;

  s_showModeActive = true;
  s_showModePaused = false;
  s_showModeScene = 0;
  s_showModeElapsedSec = 0.0f;
  applyTrackShowSceneLocked(0, 0.0f);
  hudPlayUiToneEx(1500, 45, 0.25f, 1, 20);
  hudPlayUiTone(1950, 70, 0.28f);
}

void stopTrackShowModeLocked(bool showToast) {
  if (!s_showModeActive)
    return;
  s_showModeActive = false;
  s_showModePaused = false;
  s_showModeScene = 0;
  s_showModeElapsedSec = 0.0f;
  if (s_showModeBackup) {
    S = s_showModeBackup->hud;
    portENTER_CRITICAL(&s_stintLapMux);
    s_stintLapCount = s_showModeBackup->lapCount;
    s_stintLapScroll = s_showModeBackup->lapScroll;
    if (s_stintLapHist && s_stintLapCount > 0) {
      memcpy(s_stintLapHist, s_showModeBackup->laps,
             min<uint8_t>(s_stintLapCount, STINT_LAP_HISTORY_CAP) *
                 sizeof(StintLapRecord));
    }
    portEXIT_CRITICAL(&s_stintLapMux);
    s_pitRecapOpen = s_showModeBackup->pitRecapOpen;
    s_pitRecapDismissed = s_showModeBackup->pitRecapDismissed;
    s_pitRecapLaps = s_showModeBackup->pitRecapLaps;
    s_pitRecapBestSec = s_showModeBackup->pitRecapBestSec;
    s_pitRecapOverallSec = s_showModeBackup->pitRecapOverallSec;
    strlcpy(s_pitRecapDrvTag, s_showModeBackup->pitRecapDrvTag,
            sizeof(s_pitRecapDrvTag));
    s_pitRecapDrvIdx = s_showModeBackup->pitRecapDrvIdx;
    s_pitRecapStartRank = s_showModeBackup->pitRecapStartRank;
    s_pitRecapTopSpeedKph = s_showModeBackup->pitRecapTopSpeedKph;
    s_pitRecapPeakG = s_showModeBackup->pitRecapPeakG;
    s_pitRecapNewPb = s_showModeBackup->pitRecapNewPb;
    s_pitRecapTookP1 = s_showModeBackup->pitRecapTookP1;
    s_pitLapsViewOpen = s_showModeBackup->pitLapsViewOpen;
    s_handoverPromptActive = s_showModeBackup->handoverPromptActive;
  }
  s_reassignPickerOpen = false;
  hudInvalidateViewportCache();
  if (showToast) {
    hudPlayUiTone(1350, 24, 0.20f);
    showHudToast(S.uiLang == LANG_ES ? "MODO SHOW FINALIZADO"
                                     : "SHOW MODE EXITED",
                 COLOR_CYAN, 1100);
  }
}

void stepTrackShowModeLocked(float dtSec) {
  if (!s_showModeActive)
    return;
  if (!s_showModePaused) {
    s_showModeElapsedSec += dtSec;
    if (s_showModeElapsedSec >= SHOW_MODE_SCENE_DUR_SEC) {
      s_showModeElapsedSec = 0.0f;
      s_showModeScene = (uint8_t)((s_showModeScene + 1U) % SHOW_MODE_SCENE_COUNT);
      if (s_showModeScene == 3 || s_showModeScene == 4) {
        hudPlayUiToneEx(1320, 50, 0.25f, 1, 20);
        hudPlayUiTone(1760, 80, 0.30f);
      } else {
        hudPlayUiTone(1550, 16, 0.16f);
      }
    }
  }
  applyTrackShowSceneLocked(s_showModeScene, s_showModeElapsedSec);
}

void handleTrackShowModeTouchLocked(int16_t tx, int16_t ty) {
  if (ty <= 46 && tx >= 450) {
    stopTrackShowModeLocked(true);
  } else if (tx < 180) {
    s_showModeElapsedSec = 0.0f;
    s_showModeScene = (uint8_t)((s_showModeScene + SHOW_MODE_SCENE_COUNT - 1U) %
                                SHOW_MODE_SCENE_COUNT);
    applyTrackShowSceneLocked(s_showModeScene, 0.0f);
    hudPlayUiTone(1450, 16, 0.18f);
  } else if (tx >= 420) {
    s_showModeElapsedSec = 0.0f;
    s_showModeScene = (uint8_t)((s_showModeScene + 1U) % SHOW_MODE_SCENE_COUNT);
    applyTrackShowSceneLocked(s_showModeScene, 0.0f);
    hudPlayUiTone(1680, 16, 0.18f);
  } else {
    // Tap center: toggle pause, or tap again to exit if on top ribbon
    if (ty <= 46) {
      stopTrackShowModeLocked(true);
    } else {
      s_showModePaused = !s_showModePaused;
      hudPlayUiTone(s_showModePaused ? 1200 : 1750, 20, 0.20f);
    }
  }
}
