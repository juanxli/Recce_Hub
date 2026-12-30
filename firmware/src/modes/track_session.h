#pragma once

#include <Arduino.h>
#include <FS.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <atomic>
#include <ctype.h>
#include <esp_task_wdt.h>
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../hud_i18n.h"
#include "../hud_logic_pure.h"
#include "../hud_types.h"

extern HUDState S;
extern SemaphoreHandle_t xDataMutex;
extern SemaphoreHandle_t xSdMutex;
void stopActiveStageRunLocked(const char *toastMsg, bool discardLog);

#ifndef HUD_FS_ATOMIC_HELPERS_DEFINED
#define HUD_FS_ATOMIC_HELPERS_DEFINED

static inline void hudLittleFsFeedWdtSafe() {
  if (esp_task_wdt_status(nullptr) == ESP_OK) {
    esp_task_wdt_reset();
  }
}

static inline void hudLittleFsRaiseStorageFullWarn() {
  if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
    S.storageFullWarn = true;
    xSemaphoreGive(xDataMutex);
  } else {
    S.storageFullWarn = true;
  }
}

// LittleFS superblock built by PlatformIO mklittlefs uses name_max=32 per path
// component. When baseLen + ".tmp" exceeds 31 chars, emit a deterministic
// 31-char sibling temp filename in the same directory.
static inline bool hudLittleFsMakeTmpPath(const char *destPath, char *outTmp,
                                          size_t outCap) {
  if (!destPath || !destPath[0] || !outTmp || outCap < 16U)
    return false;
  const char *slash = strrchr(destPath, '/');
  const char *baseName = slash ? (slash + 1) : destPath;
  const size_t baseLen = strlen(baseName);
  if (baseLen == 0U)
    return false;
  if (baseLen + 4U <= 31U) {
    int wn = snprintf(outTmp, outCap, "%s.tmp", destPath);
    return (wn > 0 && (size_t)wn < outCap);
  }
  uint32_t h = 2166136261UL;
  for (size_t i = 0; i < baseLen; i++) {
    h ^= (uint8_t)baseName[i];
    h *= 16777619UL;
  }
  const uint32_t h12 = (h ^ (h >> 12) ^ (h >> 24)) & 0x0FFFU;
  const size_t dirLen = slash ? (size_t)(slash - destPath + 1) : 0U;
  if (dirLen + 31U + 1U > outCap)
    return false;
  if (dirLen > 0U) {
    memcpy(outTmp, destPath, dirLen);
  }
  int wn = snprintf(outTmp + dirLen, outCap - dirLen, "%.23s_%03lx.tmp",
                    baseName, (unsigned long)h12);
  return (wn > 0 && (size_t)wn < (outCap - dirLen));
}

// Caller MUST hold xSdMutex.
static inline size_t hudLittleFsFreeBytesLocked() {
  hudLittleFsFeedWdtSafe();
  const size_t tot = LittleFS.totalBytes();
  const size_t used = LittleFS.usedBytes();
  hudLittleFsFeedWdtSafe();
  return (tot > used) ? (tot - used) : 0U;
}

// Atomic LittleFS write: <tmp> -> flush -> verify !getWriteError() -> close ->
// verify tmp size -> rename(tmp, dest) WITHOUT removing dest first.
// Caller MUST hold xSdMutex.
template <typename WriteFn>
static inline bool hudLittleFsWriteAtomicLocked(const char *destPath,
                                                WriteFn &&writeFn,
                                                size_t expectedMinSize = 1U,
                                                size_t expectedExactSize = 0U) {
  char tmpPath[80];
  if (!hudLittleFsMakeTmpPath(destPath, tmpPath, sizeof(tmpPath)))
    return false;

  File f = LittleFS.open(tmpPath, FILE_WRITE);
  if (!f) {
    if (hudLittleFsFreeBytesLocked() < 32768U) {
      hudLittleFsRaiseStorageFullWarn();
    }
    return false;
  }

  const bool bodyOk = writeFn(f);
  f.flush();
  const bool writeErr = (f.getWriteError() != 0);
  f.close();

  if (!bodyOk || writeErr) {
    LittleFS.remove(tmpPath);
    if (writeErr || hudLittleFsFreeBytesLocked() < 32768U) {
      hudLittleFsRaiseStorageFullWarn();
    }
    return false;
  }

  size_t actualSize = 0U;
  File vf = LittleFS.open(tmpPath, FILE_READ);
  if (vf && !vf.isDirectory()) {
    actualSize = (size_t)vf.size();
  }
  if (vf)
    vf.close();

  const bool sizeOk = (expectedExactSize > 0U)
                          ? (actualSize == expectedExactSize)
                          : (actualSize >= expectedMinSize);
  if (!sizeOk) {
    LittleFS.remove(tmpPath);
    if (hudLittleFsFreeBytesLocked() < 32768U) {
      hudLittleFsRaiseStorageFullWarn();
    }
    return false;
  }

  if (!LittleFS.rename(tmpPath, destPath)) {
    LittleFS.remove(tmpPath);
    if (hudLittleFsFreeBytesLocked() < 32768U) {
      hudLittleFsRaiseStorageFullWarn();
    }
    return false;
  }
  hudUpdateFsUsageCacheFromBytes(LittleFS.totalBytes(), LittleFS.usedBytes());
  return true;
}

static inline bool hudLittleFsWriteAtomicBytesLocked(const char *destPath,
                                                     const void *data,
                                                     size_t len) {
  if (!data || len == 0U)
    return false;
  return hudLittleFsWriteAtomicLocked(
      destPath,
      [&](File &f) -> bool {
        return f.write(static_cast<const uint8_t *>(data), len) == len;
      },
      len, len);
}

// Recover <tmp> -> <dest> if dest is missing and tmp is non-empty.
// Caller MUST hold xSdMutex.
static inline bool hudLittleFsRecoverTmpIfDestMissingLocked(const char *destPath) {
  if (!destPath || !destPath[0])
    return false;
  if (LittleFS.exists(destPath))
    return true;
  char tmpPath[80];
  if (!hudLittleFsMakeTmpPath(destPath, tmpPath, sizeof(tmpPath)))
    return false;
  if (!LittleFS.exists(tmpPath))
    return false;
  size_t sz = 0U;
  File f = LittleFS.open(tmpPath, FILE_READ);
  if (f && !f.isDirectory()) {
    sz = (size_t)f.size();
  }
  if (f)
    f.close();
  if (sz == 0U) {
    LittleFS.remove(tmpPath);
    return false;
  }
  return LittleFS.rename(tmpPath, destPath);
}

// Open destPath for reading; if missing, attempt recovery/fallback from <tmp>.
// Caller MUST hold xSdMutex.
static inline File hudLittleFsOpenReadWithTmpFallbackLocked(const char *destPath) {
  if (!destPath || !destPath[0])
    return File();
  if (LittleFS.exists(destPath)) {
    return LittleFS.open(destPath, FILE_READ);
  }
  hudLittleFsRecoverTmpIfDestMissingLocked(destPath);
  if (LittleFS.exists(destPath)) {
    return LittleFS.open(destPath, FILE_READ);
  }
  char tmpPath[80];
  if (hudLittleFsMakeTmpPath(destPath, tmpPath, sizeof(tmpPath)) &&
      LittleFS.exists(tmpPath)) {
    return LittleFS.open(tmpPath, FILE_READ);
  }
  return File();
}

// Scan dirPath for "<name><targetSuffix>.tmp" orphans and promote them if the
// destination file is missing and tmp is non-empty. Caller MUST hold xSdMutex.
static inline void hudLittleFsRecoverDirTmpSuffixLocked(const char *dirPath,
                                                        const char *targetSuffix) {
  if (!dirPath || !targetSuffix || !targetSuffix[0])
    return;
  if (!LittleFS.exists(dirPath))
    return;
  File dir = LittleFS.open(dirPath);
  if (!dir || !dir.isDirectory()) {
    if (dir)
      dir.close();
    return;
  }
  char fullSuffix[32];
  int sn = snprintf(fullSuffix, sizeof(fullSuffix), "%s.tmp", targetSuffix);
  if (sn <= 0 || (size_t)sn >= sizeof(fullSuffix)) {
    dir.close();
    return;
  }
  const size_t fullSuffixLen = (size_t)sn;
  static constexpr size_t MAX_RECOVER = 32U;
  char (*tmpList)[80] = (char (*)[80])ps_calloc(MAX_RECOVER, 80);
  if (!tmpList)
    tmpList = (char (*)[80])calloc(MAX_RECOVER, 80);
  if (!tmpList) {
    dir.close();
    return;
  }
  size_t count = 0U;
  File f = dir.openNextFile();
  while (f && count < MAX_RECOVER) {
    hudLittleFsFeedWdtSafe();
    if (!f.isDirectory()) {
      const char *nm = f.name();
      if (nm && nm[0]) {
        const char *slash = strrchr(nm, '/');
        const char *fn = slash ? (slash + 1) : nm;
        const size_t fnLen = strlen(fn);
        if (fnLen > fullSuffixLen &&
            strcasecmp(fn + fnLen - fullSuffixLen, fullSuffix) == 0) {
          if (nm[0] == '/') {
            snprintf(tmpList[count], 80, "%s", nm);
          } else {
            snprintf(tmpList[count], 80, "%s/%s", dirPath, fn);
          }
          count++;
        }
      }
    }
    f.close();
    f = dir.openNextFile();
  }
  if (f)
    f.close();
  dir.close();

  for (size_t i = 0U; i < count; i++) {
    hudLittleFsFeedWdtSafe();
    const size_t tLen = strlen(tmpList[i]);
    if (tLen <= 4U)
      continue;
    char destPath[80];
    memcpy(destPath, tmpList[i], tLen - 4U);
    destPath[tLen - 4U] = '\0';
    if (!LittleFS.exists(destPath)) {
      size_t sz = 0U;
      File tf = LittleFS.open(tmpList[i], FILE_READ);
      if (tf && !tf.isDirectory())
        sz = (size_t)tf.size();
      if (tf)
        tf.close();
      if (sz > 0U) {
        LittleFS.rename(tmpList[i], destPath);
      } else {
        LittleFS.remove(tmpList[i]);
      }
    }
  }
  free(tmpList);
}

#endif // HUD_FS_ATOMIC_HELPERS_DEFINED

static constexpr uint8_t TRACK_CAT_SPAIN = (1U << 0);
static constexpr uint8_t TRACK_CAT_FIA = (1U << 1);
static constexpr uint8_t TRACK_CAT_IMSA = (1U << 2);
static constexpr uint8_t TRACK_CAT_WEC = (1U << 3);
static constexpr uint8_t TRACK_CAT_CUSTOM = (1U << 4);

struct TrackGateSpec {
  char id[20] = "FREE";
  char name[24] = "FREE TRACK";
  char group[24] = "";
  char layout[20] = "";
  float lengthKm = 2.50f;
  float offTrackM = 14.0f; // Legacy off-track radius from centerline (m)
  float defaultHalfWidthM =
      6.5f;               // Fallback half-width when vertex edge missing
  float pitWidthM = 8.0f; // Pit lane width in meters
  hud_pure::GateLine2D sf = {};
  hud_pure::GateLine2D fin = {};
  hud_pure::GateLine2D pitIn = {};
  hud_pure::GateLine2D pitOut = {};
  uint8_t pitSpeedKph = 60;
  uint8_t sectorCount = 0;
  uint8_t validGpsSectorCount = 0;
  hud_pure::GateLine2D sectors[3] = {};
  float sectorTargetSec[3] = {0.0f, 0.0f, 0.0f};
  float targetLapSec = 0.0f;
  uint8_t seriesMask = 0;
  bool customCaptured = false;
  bool isCustom = false;
  bool isStage = false;
};

struct TrackListEntry {
  char path[48] = "";
  char id[20] = "";
  char name[24] = "";
  char group[24] = "";
  char layout[20] = "";
  float lengthKm = 0.0f;
  uint8_t sectorCount = 0;
  uint8_t seriesMask = 0;
  bool isCustom = false;
  bool isStage = false;
};

struct TrackBrowserItem {
  bool isGroup = false;
  int16_t trackIdx = -1;
  char groupName[24] = "";
  uint8_t layoutCount = 0;
  uint8_t seriesMask = 0;
  float minLenKm = 0.0f;
  float maxLenKm = 0.0f;
  bool hasActiveTrack = false;
};

struct TrackShapePt {
  float lat;
  float lon;
  uint8_t halfLeftDm;  // 0 = use track default; 1..255 = 0.1..25.5 m
  uint8_t halfRightDm; // 0 = use track default; 1..255 = 0.1..25.5 m
  uint16_t flags;      // reserved
};

struct PitShapePt {
  float lat;
  float lon;
};

class TrackSessionManager {
public:
  static constexpr uint8_t MAX_TRACK_LIST = 120;
  static constexpr uint8_t LAP_RING_CAP = 8;
  static constexpr uint8_t STAGE_RING_CAP = 6;
  static constexpr uint16_t MAX_TRACK_SHAPE_PTS = 512;
  static constexpr uint16_t MAX_PIT_SHAPE_PTS = 96;

  static TrackSessionManager &instance();

  static const char *lapFlagName(LapFlag f);

  static StrId lapFlagStrId(LapFlag f);

  void begin();

  TrackGateSpec getActiveTrack() const;

  void setActiveTrack(const TrackGateSpec &spec);

  uint16_t activeShapeCount() const;

  uint16_t activePitCount() const;

  uint32_t activeShapeRevision() const;

  uint16_t copyActiveTrackShape(TrackShapePt *outBuf, uint16_t maxPts,
                                char *outTrackId = nullptr, size_t idCap = 0,
                                bool *outLockOk = nullptr) const;

  uint16_t copyActivePitPath(PitShapePt *outBuf, uint16_t maxPts,
                             bool *outLockOk = nullptr,
                             char *outTrackId = nullptr,
                             size_t idCap = 0) const;

  bool copyActiveTrackShapeAndPit(TrackShapePt *shapeOut, uint16_t maxShape,
                                  uint16_t &shapeCnt, PitShapePt *pitOut,
                                  uint16_t maxPit, uint16_t &pitCnt,
                                  uint32_t *outRev = nullptr,
                                  uint32_t waitMs = 2) const;

  void setActiveTrackShape(const char *trackId, const TrackShapePt *pts,
                           uint16_t count, const PitShapePt *pitPts = nullptr,
                           uint16_t pitCount = 0);

  void clearActiveTrackShape(const char *trackId = "");

  static bool buildTrackRefFilePath(const char *trackId, bool reverseDir,
                                    char *outPath, size_t outCap);

  // Non-blocking (<15 us, zero Flash I/O): downsamples & stages a new best-lap
  // reference trace into PSRAM for deferred atomic write in processPendingFsOps.
  void stagePersistedTrackRef(const char *trackId, bool reverseDir,
                              const RefTracePt *pts, size_t count,
                              float lapLenM, float lapTimeSec);

  bool copyPersistedTrackRef(const char *trackId, bool reverseDir,
                             RefTracePt *outPts, size_t maxPts,
                             size_t &outCount, float &outLapLenM,
                             float &outLapTimeSec) const;

  void clearPersistedTrackRefInRam();

  void requestLoadTrackRefAsync(const char *trackId, bool reverseDir);

  uint8_t trackCount() const;

  TrackListEntry trackEntry(uint8_t i) const;

  static bool trackMatchesFilter(const TrackListEntry &e, uint8_t filterIdx);

  uint8_t filteredTrackCount(uint8_t filterIdx) const;

  int16_t filteredTrackIndex(uint8_t filterIdx, uint8_t posInFilter) const;

  uint8_t filteredStageCount() const;

  int16_t filteredStageIndex(uint8_t posInFilter) const;

  uint8_t groupedBrowserCount(uint8_t filterIdx) const;

  bool groupedBrowserItem(uint8_t filterIdx, uint8_t posInBrowser,
                          const char *activeTrackId,
                          TrackBrowserItem &out) const;

  uint8_t groupLayoutCount(uint8_t filterIdx, const char *groupName) const;

  int16_t groupLayoutTrackIndex(uint8_t filterIdx, const char *groupName,
                                uint8_t posInGroup) const;

  bool hasStageById(const char *stageId) const;

  bool hasStageByName(const char *stageName) const;

  // Non-blocking Core-1 request APIs (processed off-lock on Core 0 in
  // processPendingFsOps)
  void requestRefreshTracks();

  void requestRefreshFsStats();

  void requestSelectTrackByIndex(uint8_t idx, bool skipRecceReload = false);

  bool requestSelectTrackById(const char *trackId,
                              bool skipRecceReload = false);

  int16_t findNearestTrackIndex(double lat, double lon, float maxDistKm,
                                float &outDistKm, char *outName,
                                size_t outNameSz, char *outId = nullptr,
                                size_t outIdSz = 0,
                                bool onlyCircuits = false) const;

  void requestSaveNvs();

  void requestSaveDriversAndNvs();

  bool consumeTrackSelectedNotify(bool *outSkipRecceReload = nullptr);

  void refreshTrackList();

  bool selectDriverLocked(HUDState &hs, uint8_t idx);

  bool cycleDriverLocked(HUDState &hs, int8_t step = 1);

  bool startNewStintLocked(HUDState &hs);

  void beginDriverKeyboardLocked(HUDState &hs);

  void requestDeleteCustomTrack(const char *trackId);

  bool importDriversJson(const char *json, size_t len);

  bool importCustomTrackJson(const char *fileName, const char *json,
                             size_t len);

  bool enqueueCompletedStage(const CompletedStageSummary &stg);

  void beginTrackNameKeyboardLocked(HUDState &hs, bool isStage);

  bool commitTrackNameKeyboardLocked(HUDState &hs);

  bool kbAppendCharLocked(HUDState &hs, char ch);

  bool kbBackspaceLocked(HUDState &hs);

  void kbClearFieldLocked(HUDState &hs);

  void commitDriverKeyboardLocked(HUDState &hs);

  bool updateDriverFromPortal(uint8_t idx, const char *name, const char *tag,
                              bool resetBests = false);

  bool resetSessionOverallBestsLocked(HUDState &hs);

  bool selectTrackByIndex(uint8_t idx);

  bool captureCustomStartFinishHere(double lat, double lon, float headingDeg,
                                    bool gpsValid);

  bool captureCustomStartFinishFromBle(double lat, double lon, float headingDeg,
                                       float halfWidthM, bool hasHeading,
                                       bool separated, double finLat,
                                       double finLon, bool hasFin);

  bool resetCustomSfToFreeLocked(HUDState &hs);

  // Called by TrackProEngine while xDataMutex IS held; updates Driver & Overall
  // bests without doing any blocking Flash I/O.
  void applyCompletedLapToStateLocked(HUDState &hs, CompletedLapSummary &lap);

  bool enqueueCompletedLap(const CompletedLapSummary &lap);

  // Reassign queued laps (in RAM ring and /queue/pending_laps.jsonl) from
  // one friend to another (single lap if matchLapNum > 0, else all matching
  // fromTag + matchStintNum if > 0). Safe to call from UI thread!
  void requestReassignPendingLaps(const char *fromTag, uint16_t matchLapNum,
                                  float matchLapSec, const char *toName,
                                  const char *toTag);

  // Called from sensorTelemetryTask OUTSIDE xDataMutex, OR from
  // flushSyncBeforeSleep().
  void resetFsWriteBackoff();

  void processPendingFsOps(bool forceNow = false);

  bool consumeTrackRefReloadedNotify();

  void flushSyncBeforeSleep();

  bool saveNvs();

  void saveDriversJsonNow();

  void refreshFsStatsNow(bool forceBlockWalk = true);

private:
  TrackSessionManager() = default;

  static constexpr uint8_t LEGACY_DRIVER_PROFILES_V12 = 8;

  struct DriverProfileV1 {
    char name[16];
    char tag[4];
    float bestLapSec;
    float bestSec[3];
    uint16_t stintCount;
    uint16_t validLaps;
  };

  struct NvsDriverBlobV1 {
    uint32_t magic;
    uint16_t version;
    uint8_t activeDriverIdx;
    uint16_t activeStintNum;
    uint16_t syncedLapsTotal;
    uint16_t sessionSeq;
    uint8_t reservedAutoSync; // Legacy V1/V2/V3 slot preserved for NVS binary
                              // compatibility
    float overallBestLapSec;
    float overallBestSec[3];
    char overallBestTag[4];
    char activeTrackId[20];
    DriverProfileV1 drivers[LEGACY_DRIVER_PROFILES_V12];
  };

  struct NvsDriverBlobV2 {
    uint32_t magic;
    uint16_t version;
    uint8_t activeDriverIdx;
    uint16_t activeStintNum;
    uint16_t syncedLapsTotal;
    uint16_t sessionSeq;
    uint8_t reservedAutoSync; // Legacy V1/V2/V3 slot preserved for NVS binary
                              // compatibility
    float overallBestLapSec;
    float overallBestSec[3];
    char overallBestTag[4];
    char activeTrackId[20];
    DriverProfile drivers[LEGACY_DRIVER_PROFILES_V12];
  };

  struct NvsDriverBlob {
    uint32_t magic;
    uint16_t version;
    uint8_t activeDriverIdx;
    uint16_t activeStintNum;
    uint16_t syncedLapsTotal;
    uint16_t sessionSeq;
    uint8_t reservedAutoSync; // Legacy V1/V2/V3 slot preserved for NVS binary
                              // compatibility
    float overallBestLapSec;
    float overallBestSec[3];
    char overallBestTag[4];
    char activeTrackId[20];
    DriverProfile drivers[MAX_DRIVER_PROFILES];
  };

  TrackGateSpec curTrack_ = {};
  TrackGateSpec pendingCustomTrack_ = {};
  TrackGateSpec *cachedTracks_ = nullptr;
  uint8_t cachedTrackCount_ = 0;
  TrackListEntry *tracks_ = nullptr;
  uint8_t trackCount_ = 0;
  TrackShapePt *activeShapePts_ = nullptr;
  TrackShapePt *fsShapeBuf_ = nullptr;
  PitShapePt *activePitPts_ = nullptr;
  PitShapePt *fsPitBuf_ = nullptr;
  uint16_t activeShapeCount_ = 0;
  uint16_t activePitCount_ = 0;
  char activeShapeTrackId_[20] = "";
  uint8_t *persistedRefBlob_ = nullptr;
  uint8_t *fsRefIoBuf_ = nullptr;
  size_t persistedRefLen_ = 0U;
  float persistedRefBestSec_ = 0.0f;
  char persistedRefTrackId_[20] = "";
  bool persistedRefRevDir_ = false;
  char pendingRefLoadTrackId_[20] = "";
  bool pendingRefLoadRevDir_ = false;
  char reassignFromTag_[4] = "";
  char reassignToName_[16] = "";
  char reassignToTag_[4] = "";
  uint16_t reassignMatchLapNum_ = 0;
  float reassignMatchLapSec_ = 0.0f;
  std::atomic<bool> reassignLapsDirty_{false};
  SemaphoreHandle_t shapeMutex_ = nullptr;
  mutable SemaphoreHandle_t trackMutex_ = nullptr;

  bool lockTracks(uint32_t waitMs = 30) const;

  void unlockTracks() const;

  // Member work buffers (only accessed while holding xSdMutex — keeps
  // Sensor200Hz stack lean!)
  CompletedLapSummary fsBatch_[LAP_RING_CAP] = {};
  CompletedStageSummary fsStageBatch_[STAGE_RING_CAP] = {};
  TrackGateSpec fsCustomSpec_ = {};
  TrackGateSpec fsSelectedSpec_ = {};
  TrackGateSpec fsParseSpec_ = {};
  DriverProfile *fsDrvCopy_ = nullptr;
  char fsLineBuf_[640] = "";

  static inline void feedWdtIfSubscribed();

  void ensureCachedTrackPool();

  template <typename Fn> bool withDataLockSafe(Fn &&fn) {
    if (!xDataMutex ||
        xSemaphoreGetMutexHolder(xDataMutex) == xTaskGetCurrentTaskHandle()) {
      fn();
      return true;
    }
    if (xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      fn();
      xSemaphoreGive(xDataMutex);
      return true;
    }
    return false;
  }

  CompletedLapSummary ring_[LAP_RING_CAP] = {};
  uint8_t ringHead_ = 0;
  uint8_t ringTail_ = 0;
  uint8_t ringCount_ = 0;
  CompletedStageSummary stageRing_[STAGE_RING_CAP] = {};
  uint8_t stageRingHead_ = 0;
  uint8_t stageRingTail_ = 0;
  uint8_t stageRingCount_ = 0;
  portMUX_TYPE ringMux_ = portMUX_INITIALIZER_UNLOCKED;

  uint16_t sessionSeq_ = 0;
  std::atomic<bool> saveNvsDirty_{false};
  std::atomic<bool> saveDriversJsonDirty_{false};
  std::atomic<bool> forceNvsNowReq_{false};
  std::atomic<bool> refreshTracksReq_{false};
  std::atomic<bool> refreshFsStatsReq_{false};
  std::atomic<int32_t> pendingTrackSelectPacked_{-1};
  std::atomic<bool> selectedSkipRecce_{false};
  std::atomic<bool> trackSelectedNotify_{false};
  std::atomic<bool> trackRefReloadedNotify_{false};
  std::atomic<bool> saveTrackRefDirty_{false};
  std::atomic<bool> loadTrackRefDirty_{false};
  std::atomic<uint16_t> activeShapeCountAtomic_{0};
  std::atomic<uint16_t> activePitCountAtomic_{0};
  std::atomic<uint32_t> activeShapeRev_{0};
  bool customTrackSaveDirty_ = false;
  bool deleteTrackDirty_ = false;
  char deleteTrackId_[20] = "";
  uint32_t lastNvsSaveMs_ = 0;
  uint32_t lastStatRefreshMs_ = 0;
  static constexpr uint32_t FS_WRITE_BACKOFF_MS = 8000UL;
  static constexpr uint8_t FS_WRITE_MAX_RETRIES = 4;
  uint32_t fsWriteBackoffUntilMs_ = 0;
  uint8_t fsWriteFailStreak_ = 0;
  bool fsWriteHalted_ = false;

  static void ensureDefaultDriversLocked(HUDState &hs);

  static void syncDriverBestsToTrackStateLocked(HUDState &hs);

  static void applyTrackSpecToStateLocked(const TrackGateSpec &spec,
                                          HUDState &hs);

  void loadNvs();

  static void ensureDirsLocked();

  void loadDriversFromLittleFsIfMissingOrTaggedLocked();

  static bool parseGateObjectSpan(const char *obj, size_t len,
                                  hud_pure::GateLine2D &outGate,
                                  float *outTargetSec = nullptr);

  static bool parseTrackOpenFileLocked(File &f, TrackGateSpec &outSpec);

  static bool parseTrackFileLocked(const char *path, TrackGateSpec &outSpec);

  static uint16_t parseTrackPathFromJsonSpan(const char *buf, size_t len,
                                             TrackShapePt *outPts,
                                             uint16_t maxPts);

  static uint16_t parseTrackPitPathFromJsonSpan(const char *buf, size_t len,
                                                PitShapePt *outPts,
                                                uint16_t maxPts);

  void loadPersistedTrackRefFromDiskLocked(const char *trackId,
                                           bool reverseDir);

  void loadActiveTrackShapeFromFileLocked(const char *path,
                                          const char *trackId);

  void scanTracksLocked();

  bool loadTrackByIdLocked(const char *trackId);

  static bool saveCustomTrackJsonLocked(const TrackGateSpec &spec);

  static bool appendStagesToQueueLocked(const CompletedStageSummary *stages,
                                        uint8_t count);

  static bool saveDriversJsonLocked(const DriverProfile *drvs, uint8_t actIdx,
                                    uint16_t actStint);

  static bool reassignPendingLapsJsonlLocked(const char *fromTag,
                                             uint16_t matchLapNum,
                                             float matchLapSec,
                                             const char *toName,
                                             const char *toTag);

  static bool appendLapsToQueueLocked(const CompletedLapSummary *laps,
                                      uint8_t count);

  static uint64_t sumDirBytesLocked(const char *dirPath);

  void refreshFsStatsAndQueueCountLocked(bool forceBlockWalk = false);
};