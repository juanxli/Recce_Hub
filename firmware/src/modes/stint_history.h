#pragma once

#include <stdint.h>

#include "../hud_types.h"

// ============================================================================
// SCROLLABLE SESSION / STINT LAP HISTORY & PIT RECAP STATE
// ============================================================================
struct StintLapRecord {
  uint16_t lapNum = 0;
  float lapSec = 0.0f;
  float sec[3] = {0.0f, 0.0f, 0.0f};
  float topSpeedKph = 0.0f;
  LapFlag flag = LAP_VALID;
  uint8_t driverIdx = 0;
  char driverTag[4] = "DRV";
};

static constexpr uint8_t STINT_LAP_HISTORY_CAP = 48;
static constexpr uint8_t STINT_LAP_VISIBLE_ROWS = 6;

struct StintLapTableSnapshot {
  float bestSec = 0.0f;
  float maxSpd = 0.0f;
  uint8_t validCnt = 0;
  char bestTag[4] = "---";
  uint8_t snapCount = 0;
  uint8_t snapScroll = 0;
  uint8_t snapMaxScroll = 0;
  uint8_t visRowCnt = 0;
  StintLapRecord visRows[STINT_LAP_VISIBLE_ROWS];
};

extern StintLapRecord *s_stintLapHist;
extern uint8_t s_stintLapCount;
extern uint8_t s_stintLapScroll;
extern portMUX_TYPE s_stintLapMux;
extern bool s_pitLapsViewOpen;

extern bool s_pitRecapOpen;
extern bool s_pitRecapDismissed;
extern float s_pitRecapStillSec;
extern uint16_t s_pitRecapLaps;
extern float s_pitRecapBestSec;
extern float s_pitRecapOverallSec;
extern char s_pitRecapDrvTag[4];
extern uint8_t s_pitRecapDrvIdx;
extern uint8_t s_pitRecapStartRank;
extern float s_pitRecapTopSpeedKph;
extern float s_pitRecapPeakG;
extern bool s_pitRecapNewPb;
extern bool s_pitRecapTookP1;

extern bool s_reassignPickerOpen;
extern int16_t s_reassignLapHistIdx; // -1 = entire stint, >=0 = single lap
extern uint8_t s_reassignFromDrvIdx;

void initStintLapHistoryPool();
void clearStintLapHistory();
void recordStintLapHistory(const CompletedLapSummary &lap,
                           const float curSec[3]);
void snapshotStintLapTable(StintLapTableSnapshot &out);

void updatePitRecapOnCompletedLap(const CompletedLapSummary &lap);
void resetPitRecapForDriverLocked(uint8_t idx);
void reassignLapsToDriverLocked(uint8_t fromIdx, uint8_t toIdx,
                                int16_t singleHistIdx);
void stepPitRecapAutoPopupLocked(float dtSec, StageType uxStageType,
                                 bool autoPopupsOn, bool anyModalOpen);
