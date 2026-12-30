#include "stint_history.h"

#include <Arduino.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../hud_logic_pure.h"

extern void hudPersistReassignedLapsLocked(uint8_t fromIdx, uint8_t toIdx,
                                           float newToBestSec,
                                           const char *fromTag,
                                           uint16_t matchLapNum,
                                           float matchLapSec,
                                           const char *toName,
                                           const char *toTag);
extern void hudPlayUiToneEx(uint16_t freqHz, uint16_t durMs, float vol,
                            uint8_t repeats, uint16_t gapMs);

StintLapRecord *s_stintLapHist = nullptr;
uint8_t s_stintLapCount = 0;
uint8_t s_stintLapScroll = 0;
portMUX_TYPE s_stintLapMux = portMUX_INITIALIZER_UNLOCKED;
bool s_pitLapsViewOpen = false;

bool s_pitRecapOpen = false;
bool s_pitRecapDismissed = false;
float s_pitRecapStillSec = 0.0f;
uint16_t s_pitRecapLaps = 0;
float s_pitRecapBestSec = 0.0f;
float s_pitRecapOverallSec = 0.0f;
char s_pitRecapDrvTag[4] = "DRV";
uint8_t s_pitRecapDrvIdx = 0;
uint8_t s_pitRecapStartRank = 0;
float s_pitRecapTopSpeedKph = 0.0f;
float s_pitRecapPeakG = 0.0f;
bool s_pitRecapNewPb = false;
bool s_pitRecapTookP1 = false;

bool s_reassignPickerOpen = false;
int16_t s_reassignLapHistIdx = -1; // -1 = entire stint, >=0 = single lap
uint8_t s_reassignFromDrvIdx = 0;

void initStintLapHistoryPool() {
  if (!s_stintLapHist) {
    s_stintLapHist = (StintLapRecord *)ps_calloc(STINT_LAP_HISTORY_CAP,
                                                 sizeof(StintLapRecord));
    if (!s_stintLapHist) {
      s_stintLapHist = (StintLapRecord *)calloc(STINT_LAP_HISTORY_CAP,
                                                sizeof(StintLapRecord));
    }
  }
}

void clearStintLapHistory() {
  portENTER_CRITICAL(&s_stintLapMux);
  s_stintLapCount = 0;
  s_stintLapScroll = 0;
  portEXIT_CRITICAL(&s_stintLapMux);
}

void recordStintLapHistory(const CompletedLapSummary &lap,
                           const float curSec[3]) {
  if (!s_stintLapHist)
    return;
  StintLapRecord rec = {};
  rec.lapNum = lap.lapNum;
  rec.lapSec = lap.lapSec;
  for (int i = 0; i < 3; i++) {
    rec.sec[i] =
        (curSec && isfinite(curSec[i]) && curSec[i] > 0.05f) ? curSec[i] : 0.0f;
  }
  rec.topSpeedKph = isfinite(lap.topSpeedKph) ? lap.topSpeedKph : 0.0f;
  rec.flag = lap.flag;
  rec.driverIdx = S.activeDriverIdx % MAX_DRIVER_PROFILES;
  strlcpy(rec.driverTag, lap.driverTag[0] ? lap.driverTag : "DRV",
          sizeof(rec.driverTag));
  portENTER_CRITICAL(&s_stintLapMux);
  if (s_stintLapCount >= STINT_LAP_HISTORY_CAP) {
    memmove(&s_stintLapHist[0], &s_stintLapHist[1],
            (STINT_LAP_HISTORY_CAP - 1U) * sizeof(StintLapRecord));
    s_stintLapCount = STINT_LAP_HISTORY_CAP - 1U;
  }
  s_stintLapHist[s_stintLapCount++] = rec;
  s_stintLapScroll = 0; // Jump to top so newest completed lap is visible
  portEXIT_CRITICAL(&s_stintLapMux);
}

void snapshotStintLapTable(StintLapTableSnapshot &out) {
  out = StintLapTableSnapshot{};
  portENTER_CRITICAL(&s_stintLapMux);
  out.snapCount = min<uint8_t>(s_stintLapCount, STINT_LAP_HISTORY_CAP);
  out.snapMaxScroll = (out.snapCount > STINT_LAP_VISIBLE_ROWS)
                          ? (out.snapCount - STINT_LAP_VISIBLE_ROWS)
                          : 0U;
  out.snapScroll = min<uint8_t>(s_stintLapScroll, out.snapMaxScroll);
  if (s_stintLapHist && out.snapCount > 0) {
    for (uint8_t i = 0; i < out.snapCount; i++) {
      const StintLapRecord &r = s_stintLapHist[i];
      if (r.topSpeedKph > out.maxSpd)
        out.maxSpd = r.topSpeedKph;
      if (r.flag == LAP_VALID && r.lapSec > 1.0f) {
        out.validCnt++;
        if (out.bestSec <= 0.0f || r.lapSec < out.bestSec) {
          out.bestSec = r.lapSec;
          strlcpy(out.bestTag, r.driverTag, sizeof(out.bestTag));
        }
      }
    }
    for (uint8_t row = 0; row < STINT_LAP_VISIBLE_ROWS; row++) {
      const uint8_t dispIdx = out.snapScroll + row;
      if (dispIdx >= out.snapCount)
        break;
      const uint8_t arrIdx = (uint8_t)(out.snapCount - 1U - dispIdx);
      out.visRows[out.visRowCnt++] = s_stintLapHist[arrIdx];
    }
  }
  portEXIT_CRITICAL(&s_stintLapMux);
}

void updatePitRecapOnCompletedLap(const CompletedLapSummary &lap) {
  if (lap.flag == LAP_VALID) {
    const uint8_t curDIdx = S.activeDriverIdx % MAX_DRIVER_PROFILES;
    if (s_pitRecapLaps == 0 || s_pitRecapDrvIdx != curDIdx) {
      s_pitRecapDrvIdx = curDIdx;
      s_pitRecapTopSpeedKph = 0.0f;
      s_pitRecapPeakG = 0.0f;
      s_pitRecapNewPb = false;
      s_pitRecapTookP1 = false;
      s_pitRecapStartRank = S.track.curRankPos;
    }
    S.friendsStintLaps++;
    if (S.friendsStintBestSec <= 0.0f || lap.lapSec < S.friendsStintBestSec) {
      S.friendsStintBestSec = lap.lapSec;
    }
    if (lap.topSpeedKph > S.friendsStintTopSpeedKph) {
      S.friendsStintTopSpeedKph = lap.topSpeedKph;
    }
    const float peakG = max(lap.maxLatG, lap.maxLonG);
    if (peakG > S.friendsStintMaxG) {
      S.friendsStintMaxG = peakG;
    }
    if (lap.topSpeedKph > s_pitRecapTopSpeedKph) {
      s_pitRecapTopSpeedKph = lap.topSpeedKph;
    }
    if (peakG > s_pitRecapPeakG) {
      s_pitRecapPeakG = peakG;
    }
    if (S.track.lapHoldKind == 2) {
      s_pitRecapTookP1 = true;
      s_pitRecapNewPb = true;
    } else if (S.track.lapHoldKind == 1 && S.track.bestLapSec > 0.0f &&
               fabsf(lap.lapSec - S.track.bestLapSec) < 0.005f) {
      s_pitRecapNewPb = true;
    }
    s_pitRecapLaps++;
    if (s_pitRecapBestSec <= 0.0f || lap.lapSec < s_pitRecapBestSec) {
      s_pitRecapBestSec = lap.lapSec;
    }
    if (S.track.overallBestLapSec > 0.0f) {
      s_pitRecapOverallSec = S.track.overallBestLapSec;
    }
    strlcpy(s_pitRecapDrvTag, lap.driverTag[0] ? lap.driverTag : "DRV",
            sizeof(s_pitRecapDrvTag));
    s_pitRecapDismissed = false;
    s_pitRecapStillSec = 0.0f;
  }
  recordStintLapHistory(lap, S.track.curSec);
}

void resetPitRecapForDriverLocked(uint8_t idx) {
  idx %= MAX_DRIVER_PROFILES;
  s_pitRecapDrvIdx = idx;
  s_pitRecapLaps = 0;
  s_pitRecapBestSec = 0.0f;
  s_pitRecapTopSpeedKph = 0.0f;
  s_pitRecapPeakG = 0.0f;
  s_pitRecapNewPb = false;
  s_pitRecapTookP1 = false;
  strlcpy(s_pitRecapDrvTag, S.drivers[idx].tag[0] ? S.drivers[idx].tag : "DRV",
          sizeof(s_pitRecapDrvTag));
  float allBests[MAX_DRIVER_PROFILES];
  for (uint8_t i = 0; i < MAX_DRIVER_PROFILES; i++) {
    allBests[i] = S.drivers[i].bestLapSec;
  }
  const hud_pure::ProjectedRankResult pr =
      hud_pure::computeProjectedRank(allBests, MAX_DRIVER_PROFILES, idx, 0.0f);
  s_pitRecapStartRank = pr.currentPos;
}

// Reassign either a single lap (singleHistIdx >= 0) or all laps from
// fromIdx in the current session history (singleHistIdx < 0) to toIdx.
void reassignLapsToDriverLocked(uint8_t fromIdx, uint8_t toIdx,
                                int16_t singleHistIdx) {
  fromIdx %= MAX_DRIVER_PROFILES;
  toIdx %= MAX_DRIVER_PROFILES;
  if (fromIdx == toIdx)
    return;

  const char *fromTag =
      S.drivers[fromIdx].tag[0] ? S.drivers[fromIdx].tag : "DRV";
  const char *toTag = S.drivers[toIdx].tag[0] ? S.drivers[toIdx].tag : "DRV";
  const char *toName =
      S.drivers[toIdx].name[0] ? S.drivers[toIdx].name : "DRIVER";

  uint16_t matchLapNum = 0;
  float matchLapSec = 0.0f;
  uint8_t movedCount = 0;
  uint8_t movedValid = 0;
  float movedBestSec = 0.0f;

  // 1. Update in-RAM stint lap history records
  portENTER_CRITICAL(&s_stintLapMux);
  if (s_stintLapHist && s_stintLapCount > 0) {
    if (singleHistIdx >= 0 && singleHistIdx < (int16_t)s_stintLapCount) {
      StintLapRecord &r = s_stintLapHist[singleHistIdx];
      matchLapNum = r.lapNum;
      matchLapSec = r.lapSec;
      r.driverIdx = toIdx;
      strlcpy(r.driverTag, toTag, sizeof(r.driverTag));
      movedCount = 1;
      if (r.flag == LAP_VALID && r.lapSec > 0.1f) {
        movedValid = 1;
        movedBestSec = r.lapSec;
      }
    } else {
      // Move the contiguous trailing stint of fromIdx (most recent laps by
      // fromIdx) so earlier unrelated stints by fromIdx stay intact.
      for (int i = (int)s_stintLapCount - 1; i >= 0; i--) {
        StintLapRecord &r = s_stintLapHist[i];
        const bool isFrom = (r.driverIdx == fromIdx) ||
                            (strcmp(r.driverTag, fromTag) == 0);
        if (!isFrom) {
          if (movedCount > 0)
            break;
          continue;
        }
        r.driverIdx = toIdx;
        strlcpy(r.driverTag, toTag, sizeof(r.driverTag));
        movedCount++;
        if (r.flag == LAP_VALID && r.lapSec > 0.1f) {
          movedValid++;
          if (movedBestSec <= 0.0f || r.lapSec < movedBestSec) {
            movedBestSec = r.lapSec;
          }
        }
      }
    }
  }
  portEXIT_CRITICAL(&s_stintLapMux);

  // 2. Recompute both drivers' PBs/sectors from history + remaining records
  DriverProfile &dFrom = S.drivers[fromIdx];
  DriverProfile &dTo = S.drivers[toIdx];
  if (movedValid > 0) {
    dFrom.validLaps =
        (dFrom.validLaps > movedValid) ? (dFrom.validLaps - movedValid) : 0;
    dTo.validLaps += movedValid;
  }

  auto rebuildDriverFromHist = [&](uint8_t dIdx, DriverProfile &dp,
                                   bool allowClearBest) {
    float bestL = 0.0f;
    float bestS[3] = {0.0f, 0.0f, 0.0f};
    portENTER_CRITICAL(&s_stintLapMux);
    if (s_stintLapHist) {
      for (uint8_t i = 0; i < s_stintLapCount; i++) {
        const StintLapRecord &r = s_stintLapHist[i];
        if (r.driverIdx != dIdx || r.flag != LAP_VALID || r.lapSec <= 0.1f)
          continue;
        if (bestL <= 0.0f || r.lapSec < bestL)
          bestL = r.lapSec;
        for (int s = 0; s < 3; s++) {
          if (r.sec[s] > 0.05f && (bestS[s] <= 0.0f || r.sec[s] < bestS[s])) {
            bestS[s] = r.sec[s];
          }
        }
      }
    }
    portEXIT_CRITICAL(&s_stintLapMux);
    if (allowClearBest) {
      dp.bestLapSec = bestL;
      for (int s = 0; s < 3; s++)
        dp.bestSec[s] = bestS[s];
    } else {
      if (bestL > 0.1f && (dp.bestLapSec <= 0.0f || bestL < dp.bestLapSec)) {
        dp.bestLapSec = bestL;
      }
      for (int s = 0; s < 3; s++) {
        if (bestS[s] > 0.05f &&
            (dp.bestSec[s] <= 0.0f || bestS[s] < dp.bestSec[s])) {
          dp.bestSec[s] = bestS[s];
        }
      }
    }
  };

  rebuildDriverFromHist(fromIdx, dFrom, true);
  rebuildDriverFromHist(toIdx, dTo, false);

  // 3. Recompute overall car/group best lap & sectors across all drivers
  S.track.overallBestLapSec = 0.0f;
  strlcpy(S.track.overallBestTag, "---", sizeof(S.track.overallBestTag));
  for (int s = 0; s < 3; s++)
    S.track.overallBestSec[s] = 0.0f;
  for (uint8_t i = 0; i < MAX_DRIVER_PROFILES; i++) {
    const DriverProfile &dp = S.drivers[i];
    if (dp.bestLapSec > 0.1f &&
        (S.track.overallBestLapSec <= 0.0f ||
         dp.bestLapSec < S.track.overallBestLapSec)) {
      S.track.overallBestLapSec = dp.bestLapSec;
      strlcpy(S.track.overallBestTag, dp.tag[0] ? dp.tag : "DRV",
              sizeof(S.track.overallBestTag));
    }
    for (int s = 0; s < 3; s++) {
      if (dp.bestSec[s] > 0.05f &&
          (S.track.overallBestSec[s] <= 0.0f ||
           dp.bestSec[s] < S.track.overallBestSec[s])) {
        S.track.overallBestSec[s] = dp.bestSec[s];
      }
    }
  }

  // Sync active driver track stats
  const DriverProfile &actDrv =
      S.drivers[S.activeDriverIdx % MAX_DRIVER_PROFILES];
  S.track.bestLapSec = actDrv.bestLapSec;
  for (int s = 0; s < 3; s++)
    S.track.bestSec[s] = actDrv.bestSec[s];

  // Update Pit Recap card if it was showing the moved stint
  if (s_pitRecapDrvIdx == fromIdx && singleHistIdx < 0) {
    s_pitRecapDrvIdx = toIdx;
    strlcpy(s_pitRecapDrvTag, toTag, sizeof(s_pitRecapDrvTag));
    s_pitRecapOverallSec = S.track.overallBestLapSec;
  }

  // Persist to rival trace cache + queue JSONL + NVS + drivers.json + USB MSC
  hudPersistReassignedLapsLocked(fromIdx, toIdx, dTo.bestLapSec, fromTag,
                                 matchLapNum, matchLapSec, toName, toTag);

  char msg[48];
  if (singleHistIdx >= 0 && matchLapNum > 0) {
    snprintf(msg, sizeof(msg),
             S.uiLang == LANG_ES ? "VTA L%02u -> [%s] %s"
                                 : "MOVED L%02u -> [%s] %s",
             (unsigned)matchLapNum, toTag, toName);
  } else {
    snprintf(msg, sizeof(msg),
             S.uiLang == LANG_ES ? "TANDA (%uV) -> [%s]"
                                 : "STINT (%uL) -> [%s]",
             (unsigned)max<uint8_t>(1, movedCount), toTag);
  }
  hudPlayUiToneEx(1680, 26, 0.24f, 2, 24);
  showHudToast(msg, hud_pure::driverSignatureColor565(toIdx), 2000);
}

void stepPitRecapAutoPopupLocked(float dtSec, StageType uxStageType,
                                 bool autoPopupsOn, bool anyModalOpen) {
  if (autoPopupsOn && S.powerPhase == PHASE_RUN &&
      uxStageType == TYPE_TRACK && !S.friendsModeLocked &&
      s_pitRecapLaps > 0) {
    if (S.speedKph >= 8.0f) {
      s_pitRecapOpen = false;
      s_pitRecapDismissed = false;
      s_pitRecapStillSec = 0.0f;
    } else if (S.speedKph < 2.0f && !s_pitRecapOpen && !s_pitRecapDismissed &&
               !anyModalOpen) {
      s_pitRecapStillSec += dtSec;
      if (s_pitRecapStillSec >= 10.0f) {
        s_pitRecapOpen = true;
        hudPlayUiToneEx(1520, 32, 0.25f, 2, 35);
      }
    }
  } else if (s_pitRecapOpen &&
             (!autoPopupsOn || S.speedKph >= 8.0f ||
              uxStageType != TYPE_TRACK || S.friendsModeLocked)) {
    s_pitRecapOpen = false;
  }
}
