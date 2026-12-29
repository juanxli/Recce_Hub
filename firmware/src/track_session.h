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

#include "hud_i18n.h"
#include "hud_logic_pure.h"
#include "hud_types.h"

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

  static TrackSessionManager &instance() {
    static TrackSessionManager inst;
    return inst;
  }

  static const char *lapFlagName(LapFlag f) {
    switch (f) {
    case LAP_VALID:
      return "VALID";
    case LAP_OUTLAP:
      return "OUTLAP";
    case LAP_INLAP:
      return "INLAP";
    case LAP_INVALID:
      return "INVALID";
    default:
      return "VALID";
    }
  }

  static StrId lapFlagStrId(LapFlag f) {
    switch (f) {
    case LAP_VALID:
      return STR_LAP_VALID;
    case LAP_OUTLAP:
      return STR_LAP_OUTLAP;
    case LAP_INLAP:
      return STR_LAP_INLAP;
    case LAP_INVALID:
      return STR_LAP_INVALID;
    default:
      return STR_LAP_VALID;
    }
  }

  void begin() {
    ensureCachedTrackPool();
    ensureDefaultDriversLocked(S);
    loadNvs();

    if (S.littleFsOk && xSdMutex &&
        xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(300)) == pdTRUE) {
      ensureDirsLocked();
      // Power-cut recovery for lap sync queue compaction (.tmp -> .jsonl)
      if (LittleFS.exists("/queue/pending_laps.tmp")) {
        if (!LittleFS.exists("/queue/pending_laps.jsonl")) {
          LittleFS.rename("/queue/pending_laps.tmp",
                          "/queue/pending_laps.jsonl");
        } else {
          LittleFS.remove("/queue/pending_laps.tmp");
        }
      }
      loadDriversFromLittleFsIfMissingOrTaggedLocked();
      scanTracksLocked();
      if (strcmp(S.activeTrackId, "FREE") == 0) {
        if (!loadTrackByIdLocked("FREE")) {
          applyTrackSpecToStateLocked(getActiveTrack(), S);
        }
      } else if (S.activeTrackId[0] == '\0' ||
                 strcmp(S.activeTrackId, "CUSTOM_SF") == 0) {
        if (!loadTrackByIdLocked("CUSTOM_SF") && !loadTrackByIdLocked("FREE")) {
          applyTrackSpecToStateLocked(getActiveTrack(), S);
        }
      } else {
        if (!loadTrackByIdLocked(S.activeTrackId) &&
            !loadTrackByIdLocked("FREE")) {
          applyTrackSpecToStateLocked(getActiveTrack(), S);
        }
      }
      refreshFsStatsAndQueueCountLocked(false);
      refreshFsStatsReq_.store(true, std::memory_order_release);
      xSemaphoreGive(xSdMutex);
    } else {
      applyTrackSpecToStateLocked(getActiveTrack(), S);
    }

    // Advance per-boot track-day session sequence and mirror current driver
    // bests into S.track
    sessionSeq_++;
    if (sessionSeq_ == 0)
      sessionSeq_ = 1;
    snprintf(S.sessionId, sizeof(S.sessionId), "S%04u", (unsigned)sessionSeq_);
    syncDriverBestsToTrackStateLocked(S);
    saveNvsDirty_.store(true, std::memory_order_release);
  }

  TrackGateSpec getActiveTrack() const {
    TrackGateSpec copy = {};
    if (lockTracks()) {
      copy = curTrack_;
      unlockTracks();
    }
    return copy;
  }

  void setActiveTrack(const TrackGateSpec &spec) {
    if (lockTracks(100)) {
      curTrack_ = spec;
      unlockTracks();
    }
  }

  uint16_t activeShapeCount() const {
    return activeShapeCountAtomic_.load(std::memory_order_acquire);
  }

  uint16_t activePitCount() const {
    return activePitCountAtomic_.load(std::memory_order_acquire);
  }

  uint32_t activeShapeRevision() const {
    return activeShapeRev_.load(std::memory_order_acquire);
  }

  uint16_t copyActiveTrackShape(TrackShapePt *outBuf, uint16_t maxPts,
                                char *outTrackId = nullptr, size_t idCap = 0,
                                bool *outLockOk = nullptr) const {
    if (outLockOk)
      *outLockOk = false;
    if (shapeMutex_) {
      if (xSemaphoreTake(shapeMutex_, pdMS_TO_TICKS(15)) != pdTRUE) {
        return 0;
      }
    }
    if (outLockOk)
      *outLockOk = true;
    if (outTrackId && idCap > 0) {
      size_t k = 0;
      while (activeShapeTrackId_[k] && k + 1 < idCap) {
        outTrackId[k] = activeShapeTrackId_[k];
        k++;
      }
      outTrackId[k] = '\0';
    }
    uint16_t n = (activeShapePts_ && outBuf)
                     ? min<uint16_t>(activeShapeCount_, maxPts)
                     : 0;
    if (n > 0) {
      memcpy(outBuf, activeShapePts_, n * sizeof(TrackShapePt));
    }
    if (shapeMutex_) {
      xSemaphoreGive(shapeMutex_);
    }
    return n;
  }

  uint16_t copyActivePitPath(PitShapePt *outBuf, uint16_t maxPts,
                             bool *outLockOk = nullptr,
                             char *outTrackId = nullptr,
                             size_t idCap = 0) const {
    if (outLockOk)
      *outLockOk = false;
    if (shapeMutex_) {
      if (xSemaphoreTake(shapeMutex_, pdMS_TO_TICKS(15)) != pdTRUE) {
        return 0;
      }
    }
    if (outLockOk)
      *outLockOk = true;
    if (outTrackId && idCap > 0) {
      size_t k = 0;
      while (activeShapeTrackId_[k] && k + 1 < idCap) {
        outTrackId[k] = activeShapeTrackId_[k];
        k++;
      }
      outTrackId[k] = '\0';
    }
    uint16_t n =
        (activePitPts_ && outBuf) ? min<uint16_t>(activePitCount_, maxPts) : 0;
    if (n > 0) {
      memcpy(outBuf, activePitPts_, n * sizeof(PitShapePt));
    }
    if (shapeMutex_) {
      xSemaphoreGive(shapeMutex_);
    }
    return n;
  }

  bool copyActiveTrackShapeAndPit(TrackShapePt *shapeOut, uint16_t maxShape,
                                  uint16_t &shapeCnt, PitShapePt *pitOut,
                                  uint16_t maxPit, uint16_t &pitCnt,
                                  uint32_t *outRev = nullptr,
                                  uint32_t waitMs = 2) const {
    shapeCnt = 0;
    pitCnt = 0;
    if (shapeMutex_) {
      if (xSemaphoreTake(shapeMutex_, pdMS_TO_TICKS(waitMs)) != pdTRUE) {
        return false;
      }
    }
    uint16_t sn = (activeShapePts_ && shapeOut && maxShape > 0)
                      ? min<uint16_t>(activeShapeCount_, maxShape)
                      : 0;
    if (sn > 0) {
      memcpy(shapeOut, activeShapePts_, sn * sizeof(TrackShapePt));
    }
    uint16_t pn = (activePitPts_ && pitOut && maxPit > 0)
                      ? min<uint16_t>(activePitCount_, maxPit)
                      : 0;
    if (pn > 0) {
      memcpy(pitOut, activePitPts_, pn * sizeof(PitShapePt));
    }
    if (outRev) {
      *outRev = activeShapeRev_.load(std::memory_order_acquire);
    }
    if (shapeMutex_) {
      xSemaphoreGive(shapeMutex_);
    }
    shapeCnt = sn;
    pitCnt = pn;
    return true;
  }

  void setActiveTrackShape(const char *trackId, const TrackShapePt *pts,
                           uint16_t count, const PitShapePt *pitPts = nullptr,
                           uint16_t pitCount = 0) {
    ensureCachedTrackPool();
    uint16_t clamped = min<uint16_t>(count, MAX_TRACK_SHAPE_PTS);
    uint16_t pitClamped = min<uint16_t>(pitCount, MAX_PIT_SHAPE_PTS);
    uint16_t applied = 0;
    uint16_t pitApplied = 0;
    if (shapeMutex_) {
      if (xSemaphoreTake(shapeMutex_, pdMS_TO_TICKS(25)) != pdTRUE) {
        return;
      }
    }
    if (trackId && trackId[0]) {
      size_t k = 0;
      while (trackId[k] && k + 1 < sizeof(activeShapeTrackId_)) {
        activeShapeTrackId_[k] = trackId[k];
        k++;
      }
      activeShapeTrackId_[k] = '\0';
    } else {
      activeShapeTrackId_[0] = '\0';
    }
    if (activeShapePts_ && pts && clamped > 0) {
      memcpy(activeShapePts_, pts, clamped * sizeof(TrackShapePt));
      activeShapeCount_ = clamped;
      applied = clamped;
    } else {
      activeShapeCount_ = 0;
    }
    if (activePitPts_ && pitPts && pitClamped > 0) {
      memcpy(activePitPts_, pitPts, pitClamped * sizeof(PitShapePt));
      activePitCount_ = pitClamped;
      pitApplied = pitClamped;
    } else {
      activePitCount_ = 0;
    }
    activeShapeCountAtomic_.store(applied, std::memory_order_release);
    activePitCountAtomic_.store(pitApplied, std::memory_order_release);
    activeShapeRev_.fetch_add(1, std::memory_order_acq_rel);
    if (shapeMutex_) {
      xSemaphoreGive(shapeMutex_);
    }
  }

  void clearActiveTrackShape(const char *trackId = "") {
    setActiveTrackShape(trackId, nullptr, 0, nullptr, 0);
  }

  static bool buildTrackRefFilePath(const char *trackId, bool reverseDir,
                                    char *outPath, size_t outCap) {
    if (!outPath || outCap < 20U) {
      if (outPath && outCap > 0U)
        outPath[0] = '\0';
      return false;
    }
    outPath[0] = '\0';
    if (!trackId || !trackId[0])
      return false;
    char slug[20] = "";
    hud_pure::sanitizeFileSlug(trackId, slug, sizeof(slug), 16U);
    if (!slug[0])
      return false;
    snprintf(outPath, outCap, "/refs/%s_%c.trf", slug, reverseDir ? 'R' : 'F');
    return true;
  }

  // Non-blocking (<15 us, zero Flash I/O): downsamples & stages a new best-lap
  // reference trace into PSRAM for deferred atomic write in processPendingFsOps.
  void stagePersistedTrackRef(const char *trackId, bool reverseDir,
                              const RefTracePt *pts, size_t count,
                              float lapLenM, float lapTimeSec) {
    if (!trackId || !trackId[0] || !pts || count < 2U)
      return;
    ensureCachedTrackPool();
    if (!persistedRefBlob_ || !shapeMutex_)
      return;
    if (xSemaphoreTake(shapeMutex_, pdMS_TO_TICKS(20)) != pdTRUE)
      return;
    // Only overwrite staged ref for same track+dir if empty or at least as fast
    if (persistedRefLen_ > sizeof(hud_pure::PersistedTrackRefHdr) &&
        strcmp(persistedRefTrackId_, trackId) == 0 &&
        persistedRefRevDir_ == reverseDir && persistedRefBestSec_ > 0.0f &&
        lapTimeSec > persistedRefBestSec_ + 0.005f) {
      xSemaphoreGive(shapeMutex_);
      return;
    }
    const size_t encBytes = hud_pure::encodePersistedTrackRef(
        pts, count, lapLenM, lapTimeSec, reverseDir, persistedRefBlob_,
        hud_pure::MAX_PERSISTED_REF_BYTES);
    if (encBytes > 0U) {
      snprintf(persistedRefTrackId_, sizeof(persistedRefTrackId_), "%s",
               trackId);
      persistedRefRevDir_ = reverseDir;
      persistedRefLen_ = encBytes;
      persistedRefBestSec_ = lapTimeSec;
      saveTrackRefDirty_.store(true, std::memory_order_release);
    }
    xSemaphoreGive(shapeMutex_);
  }

  bool copyPersistedTrackRef(const char *trackId, bool reverseDir,
                             RefTracePt *outPts, size_t maxPts,
                             size_t &outCount, float &outLapLenM,
                             float &outLapTimeSec) const {
    outCount = 0U;
    outLapLenM = 0.0f;
    outLapTimeSec = 0.0f;
    if (!trackId || !trackId[0] || !outPts || maxPts < 2U ||
        !persistedRefBlob_ || !shapeMutex_) {
      return false;
    }
    if (xSemaphoreTake(shapeMutex_, pdMS_TO_TICKS(20)) != pdTRUE)
      return false;
    bool ok = false;
    if (persistedRefLen_ > 0U &&
        strcmp(persistedRefTrackId_, trackId) == 0 &&
        persistedRefRevDir_ == reverseDir) {
      ok = hud_pure::decodePersistedTrackRef(
          persistedRefBlob_, persistedRefLen_, reverseDir, outPts, maxPts,
          outCount, outLapLenM, outLapTimeSec);
    }
    xSemaphoreGive(shapeMutex_);
    return ok;
  }

  void clearPersistedTrackRefInRam() {
    if (!shapeMutex_)
      return;
    if (xSemaphoreTake(shapeMutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
      persistedRefLen_ = 0U;
      persistedRefBestSec_ = 0.0f;
      persistedRefTrackId_[0] = '\0';
      saveTrackRefDirty_.store(false, std::memory_order_release);
      xSemaphoreGive(shapeMutex_);
    }
  }

  void requestLoadTrackRefAsync(const char *trackId, bool reverseDir) {
    if (!trackId || !trackId[0])
      return;
    if (lockTracks(25)) {
      snprintf(pendingRefLoadTrackId_, sizeof(pendingRefLoadTrackId_), "%s",
               trackId);
      pendingRefLoadRevDir_ = reverseDir;
      loadTrackRefDirty_.store(true, std::memory_order_release);
      unlockTracks();
    }
  }

  uint8_t trackCount() const {
    uint8_t n = 0;
    if (lockTracks()) {
      n = trackCount_;
      unlockTracks();
    }
    return n;
  }

  TrackListEntry trackEntry(uint8_t i) const {
    TrackListEntry out = {};
    if (lockTracks()) {
      if (tracks_ && i < trackCount_)
        out = tracks_[i];
      unlockTracks();
    }
    return out;
  }

  static bool trackMatchesFilter(const TrackListEntry &e, uint8_t filterIdx) {
    if (filterIdx == 6)
      return e.isStage;
    // Filters 0..5 are closed-loop circuits only; open-loop stages live in
    // filter 6 (STAGES)
    if (e.isStage)
      return false;
    if (filterIdx == 0)
      return true;
    if (filterIdx == 1)
      return (e.seriesMask & TRACK_CAT_SPAIN) != 0;
    if (filterIdx == 2)
      return (e.seriesMask & TRACK_CAT_FIA) != 0;
    if (filterIdx == 3)
      return (e.seriesMask & TRACK_CAT_IMSA) != 0;
    if (filterIdx == 4)
      return (e.seriesMask & TRACK_CAT_WEC) != 0;
    if (filterIdx == 5)
      return (e.seriesMask & TRACK_CAT_CUSTOM) != 0 || e.isCustom;
    return true;
  }

  uint8_t filteredTrackCount(uint8_t filterIdx) const {
    uint8_t n = 0;
    if (lockTracks()) {
      if (tracks_) {
        for (uint8_t i = 0; i < trackCount_; i++) {
          if (trackMatchesFilter(tracks_[i], filterIdx))
            n++;
        }
      }
      unlockTracks();
    }
    return n;
  }

  int16_t filteredTrackIndex(uint8_t filterIdx, uint8_t posInFilter) const {
    int16_t res = -1;
    if (lockTracks()) {
      if (tracks_) {
        uint8_t n = 0;
        for (uint8_t i = 0; i < trackCount_; i++) {
          if (trackMatchesFilter(tracks_[i], filterIdx)) {
            if (n == posInFilter) {
              res = (int16_t)i;
              break;
            }
            n++;
          }
        }
      }
      unlockTracks();
    }
    return res;
  }

  uint8_t filteredStageCount() const { return filteredTrackCount(6); }

  int16_t filteredStageIndex(uint8_t posInFilter) const {
    return filteredTrackIndex(6, posInFilter);
  }

  uint8_t groupedBrowserCount(uint8_t filterIdx) const {
    uint8_t cnt = 0;
    if (lockTracks()) {
      if (tracks_) {
        for (uint8_t i = 0; i < trackCount_; i++) {
          const TrackListEntry &e = tracks_[i];
          if (!trackMatchesFilter(e, filterIdx))
            continue;
          if (e.group[0] != '\0') {
            bool seenEarlier = false;
            uint8_t grpTotal = 0;
            for (uint8_t j = 0; j < trackCount_; j++) {
              if (!trackMatchesFilter(tracks_[j], filterIdx))
                continue;
              if (strcasecmp(tracks_[j].group, e.group) == 0) {
                if (j < i)
                  seenEarlier = true;
                grpTotal++;
              }
            }
            if (grpTotal >= 2 && seenEarlier)
              continue;
          }
          cnt++;
        }
      }
      unlockTracks();
    }
    return cnt;
  }

  bool groupedBrowserItem(uint8_t filterIdx, uint8_t posInBrowser,
                          const char *activeTrackId,
                          TrackBrowserItem &out) const {
    out = {};
    bool found = false;
    if (lockTracks()) {
      if (tracks_) {
        uint8_t curPos = 0;
        for (uint8_t i = 0; i < trackCount_; i++) {
          const TrackListEntry &e = tracks_[i];
          if (!trackMatchesFilter(e, filterIdx))
            continue;
          uint8_t grpTotal = 0;
          bool seenEarlier = false;
          if (e.group[0] != '\0') {
            for (uint8_t j = 0; j < trackCount_; j++) {
              if (!trackMatchesFilter(tracks_[j], filterIdx))
                continue;
              if (strcasecmp(tracks_[j].group, e.group) == 0) {
                if (j < i)
                  seenEarlier = true;
                grpTotal++;
              }
            }
            if (grpTotal >= 2 && seenEarlier)
              continue;
          }
          if (curPos == posInBrowser) {
            if (grpTotal >= 2) {
              out.isGroup = true;
              out.trackIdx = (int16_t)i;
              strlcpy(out.groupName, e.group, sizeof(out.groupName));
              out.layoutCount = grpTotal;
              out.minLenKm = e.lengthKm;
              out.maxLenKm = e.lengthKm;
              out.seriesMask = e.seriesMask;
              out.hasActiveTrack = false;
              for (uint8_t j = 0; j < trackCount_; j++) {
                if (!trackMatchesFilter(tracks_[j], filterIdx))
                  continue;
                if (strcasecmp(tracks_[j].group, e.group) == 0) {
                  if (tracks_[j].lengthKm < out.minLenKm)
                    out.minLenKm = tracks_[j].lengthKm;
                  if (tracks_[j].lengthKm > out.maxLenKm)
                    out.maxLenKm = tracks_[j].lengthKm;
                  out.seriesMask |= tracks_[j].seriesMask;
                  if (activeTrackId && activeTrackId[0] &&
                      strcmp(tracks_[j].id, activeTrackId) == 0) {
                    out.hasActiveTrack = true;
                  }
                }
              }
            } else {
              out.isGroup = false;
              out.trackIdx = (int16_t)i;
              out.layoutCount = 1;
              out.seriesMask = e.seriesMask;
              out.minLenKm = e.lengthKm;
              out.maxLenKm = e.lengthKm;
              out.hasActiveTrack = (activeTrackId && activeTrackId[0] &&
                                    strcmp(e.id, activeTrackId) == 0);
            }
            found = true;
            break;
          }
          curPos++;
        }
      }
      unlockTracks();
    }
    return found;
  }

  uint8_t groupLayoutCount(uint8_t filterIdx, const char *groupName) const {
    if (!groupName || !groupName[0])
      return 0;
    uint8_t cnt = 0;
    if (lockTracks()) {
      if (tracks_) {
        for (uint8_t i = 0; i < trackCount_; i++) {
          if (trackMatchesFilter(tracks_[i], filterIdx) &&
              tracks_[i].group[0] != '\0' &&
              strcasecmp(tracks_[i].group, groupName) == 0) {
            cnt++;
          }
        }
      }
      unlockTracks();
    }
    return cnt;
  }

  int16_t groupLayoutTrackIndex(uint8_t filterIdx, const char *groupName,
                                uint8_t posInGroup) const {
    if (!groupName || !groupName[0])
      return -1;
    int16_t res = -1;
    if (lockTracks()) {
      if (tracks_) {
        uint8_t cur = 0;
        for (uint8_t i = 0; i < trackCount_; i++) {
          if (trackMatchesFilter(tracks_[i], filterIdx) &&
              tracks_[i].group[0] != '\0' &&
              strcasecmp(tracks_[i].group, groupName) == 0) {
            if (cur == posInGroup) {
              res = (int16_t)i;
              break;
            }
            cur++;
          }
        }
      }
      unlockTracks();
    }
    return res;
  }

  bool hasStageById(const char *stageId) const {
    if (!stageId || !stageId[0])
      return false;
    bool found = false;
    if (lockTracks()) {
      if (tracks_) {
        for (uint8_t i = 0; i < trackCount_; i++) {
          if (tracks_[i].isStage && strcasecmp(tracks_[i].id, stageId) == 0) {
            found = true;
            break;
          }
        }
      }
      unlockTracks();
    }
    return found;
  }

  bool hasStageByName(const char *stageName) const {
    if (!stageName || !stageName[0])
      return false;
    char wantSlug[16] = "";
    hud_pure::sanitizeFileSlug(stageName, wantSlug, sizeof(wantSlug), 12);
    if (!wantSlug[0])
      return false;
    bool found = false;
    if (lockTracks()) {
      if (tracks_) {
        for (uint8_t i = 0; i < trackCount_; i++) {
          if (!tracks_[i].isStage)
            continue;
          char eSlug[16] = "";
          hud_pure::sanitizeFileSlug(tracks_[i].name, eSlug, sizeof(eSlug), 12);
          if (eSlug[0] && strcasecmp(eSlug, wantSlug) == 0) {
            found = true;
            break;
          }
        }
      }
      unlockTracks();
    }
    return found;
  }

  // Non-blocking Core-1 request APIs (processed off-lock on Core 0 in
  // processPendingFsOps)
  void requestRefreshTracks() {
    refreshTracksReq_.store(true, std::memory_order_release);
  }

  void requestRefreshFsStats() {
    refreshFsStatsReq_.store(true, std::memory_order_release);
  }

  void requestSelectTrackByIndex(uint8_t idx, bool skipRecceReload = false) {
    const int32_t packed = (int32_t)idx | (skipRecceReload ? 0x10000 : 0);
    pendingTrackSelectPacked_.store(packed, std::memory_order_release);
  }

  bool requestSelectTrackById(const char *trackId,
                              bool skipRecceReload = false) {
    if (!trackId || !trackId[0])
      return false;
    int16_t foundIdx = -1;
    if (lockTracks()) {
      if (tracks_) {
        for (uint8_t i = 0; i < trackCount_; i++) {
          if (strcasecmp(tracks_[i].id, trackId) == 0) {
            foundIdx = (int16_t)i;
            break;
          }
        }
      }
      unlockTracks();
    }
    if (foundIdx < 0)
      return false;
    requestSelectTrackByIndex((uint8_t)foundIdx, skipRecceReload);
    return true;
  }

  int16_t findNearestTrackIndex(double lat, double lon, float maxDistKm,
                                float &outDistKm, char *outName,
                                size_t outNameSz, char *outId = nullptr,
                                size_t outIdSz = 0,
                                bool onlyCircuits = false) const {
    outDistKm = 999999.0f;
    if (outName && outNameSz > 0)
      outName[0] = '\0';
    if (outId && outIdSz > 0)
      outId[0] = '\0';
    if (hud_pure::isNullIslandCoord(lat, lon))
      return -1;
    int16_t bestIdx = -1;
    const float maxM = maxDistKm * 1000.0f;
    float bestM2 = maxM * maxM;
    const float cosLat =
        fmaxf(0.15f, cosf((float)(lat * 0.01745329251994329577)));
    const double kLonM = 111320.0 * (double)cosLat;
    if (lockTracks()) {
      if (cachedTracks_ && tracks_) {
        const uint8_t n = min<uint8_t>(trackCount_, cachedTrackCount_);
        for (uint8_t i = 0; i < n; i++) {
          const TrackGateSpec &spec = cachedTracks_[i];
          if (!spec.name[0] || !spec.sf.valid)
            continue;
          if (onlyCircuits && spec.isStage)
            continue;
          if (strcmp(spec.id, "FREE") == 0 ||
              strcmp(spec.id, curTrack_.id) == 0) {
            continue;
          }
          const double tLat = 0.5 * (spec.sf.latA + spec.sf.latB);
          const double tLon = 0.5 * (spec.sf.lonA + spec.sf.lonB);
          if (hud_pure::isNullIslandCoord(tLat, tLon))
            continue;
          const float dx = (float)((lon - tLon) * kLonM);
          const float dy = (float)((lat - tLat) * 110540.0);
          const float d2 = dx * dx + dy * dy;
          if (d2 <= bestM2) {
            bestM2 = d2;
            bestIdx = (int16_t)i;
            if (outName && outNameSz > 0) {
              strlcpy(outName, spec.name, outNameSz);
            }
            if (outId && outIdSz > 0) {
              strlcpy(outId, spec.id, outIdSz);
            }
          }
        }
      }
      unlockTracks();
    }
    if (bestIdx >= 0)
      outDistKm = sqrtf(bestM2) * 0.001f;
    return bestIdx;
  }

  void requestSaveNvs() {
    saveNvsDirty_.store(true, std::memory_order_release);
  }

  void requestSaveDriversAndNvs() {
    saveDriversJsonDirty_.store(true, std::memory_order_release);
    saveNvsDirty_.store(true, std::memory_order_release);
    forceNvsNowReq_.store(true, std::memory_order_release);
  }

  bool consumeTrackSelectedNotify(bool *outSkipRecceReload = nullptr) {
    if (!trackSelectedNotify_.exchange(false, std::memory_order_acq_rel))
      return false;
    bool skip = selectedSkipRecce_.exchange(false, std::memory_order_acq_rel);
    if (outSkipRecceReload)
      *outSkipRecceReload = skip;
    return true;
  }

  void refreshTrackList() {
    if (!S.littleFsOk || !xSdMutex)
      return;
    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
      scanTracksLocked();
      refreshFsStatsAndQueueCountLocked();
      xSemaphoreGive(xSdMutex);
    }
  }

  bool selectDriverLocked(HUDState &hs, uint8_t idx) {
    if (idx >= MAX_DRIVER_PROFILES)
      idx = 0;
    uint8_t prevIdx = hs.activeDriverIdx % MAX_DRIVER_PROFILES;
    if (prevIdx != idx) {
      hs.drivers[prevIdx].stintLapNum =
          (hs.lapNum > 0) ? (uint16_t)hs.lapNum : 1U;
      hs.track.curLapFlag = LAP_OUTLAP;
    }
    if (hs.drivers[idx].stintCount == 0)
      hs.drivers[idx].stintCount = 1;
    if (hs.drivers[idx].stintLapNum == 0)
      hs.drivers[idx].stintLapNum = 1;
    hs.activeDriverIdx = idx;
    hs.activeStintNum = hs.drivers[idx].stintCount;
    hs.lapNum = (uint8_t)constrain((int)hs.drivers[idx].stintLapNum, 1, 255);
    syncDriverBestsToTrackStateLocked(hs);
    saveNvsDirty_.store(true, std::memory_order_release);
    saveDriversJsonDirty_.store(true, std::memory_order_release);
    return true;
  }

  bool cycleDriverLocked(HUDState &hs, int8_t step = 1) {
    int next = ((int)hs.activeDriverIdx + (int)step) % (int)MAX_DRIVER_PROFILES;
    if (next < 0)
      next += MAX_DRIVER_PROFILES;
    return selectDriverLocked(hs, (uint8_t)next);
  }

  bool startNewStintLocked(HUDState &hs) {
    DriverProfile &drv = hs.drivers[hs.activeDriverIdx % MAX_DRIVER_PROFILES];
    drv.stintCount++;
    if (drv.stintCount == 0)
      drv.stintCount = 1;
    drv.stintLapNum = 1;
    hs.activeStintNum = drv.stintCount;
    hs.lapNum = 1;
    hs.track.curLapFlag = LAP_OUTLAP;
    saveNvsDirty_.store(true, std::memory_order_release);
    saveDriversJsonDirty_.store(true, std::memory_order_release);
    return true;
  }

  void beginDriverKeyboardLocked(HUDState &hs) {
    const DriverProfile &drv =
        hs.drivers[hs.activeDriverIdx % MAX_DRIVER_PROFILES];
    size_t nl = strnlen(drv.name, sizeof(hs.editNameBuf) - 1);
    memcpy(hs.editNameBuf, drv.name, nl);
    hs.editNameBuf[nl] = '\0';
    size_t tl = strnlen(drv.tag, sizeof(hs.editTagBuf) - 1);
    memcpy(hs.editTagBuf, drv.tag, tl);
    hs.editTagBuf[tl] = '\0';
    hs.driverEditField = 0;
    hs.kbFocusIdx = 10; // 'Q'
    hs.driverTagEditOpen = true;
  }

  void requestDeleteCustomTrack(const char *trackId) {
    if (!trackId || !trackId[0] || strcmp(trackId, "FREE") == 0)
      return;
    bool allowed = (strncmp(trackId, "CUST", 4) == 0);
    if (lockTracks(50)) {
      if (!allowed && tracks_) {
        for (uint8_t i = 0; i < trackCount_; i++) {
          if (strcmp(tracks_[i].id, trackId) == 0) {
            allowed = tracks_[i].isCustom ||
                      ((tracks_[i].seriesMask & TRACK_CAT_CUSTOM) != 0);
            break;
          }
        }
      }
      if (allowed) {
        snprintf(deleteTrackId_, sizeof(deleteTrackId_), "%s", trackId);
        deleteTrackDirty_ = true;
      }
      unlockTracks();
    }
  }

  bool importDriversJson(const char *json, size_t len) {
    if (!json || len < 4 || len > 8192)
      return false;
    double actD = -1.0;
    bool hasAct =
        hud_pure::jsonGetDoubleSpan(json, len, "activeDriverIdx", actD) ||
        hud_pure::jsonGetDoubleSpan(json, len, "active_driver", actD) ||
        hud_pure::jsonGetDoubleSpan(json, len, "active", actD);

    size_t rem = 0;
    const char *arr =
        hud_pure::json_detail::findKeyValInSpan(json, len, "drivers", rem);
    if (!arr || rem < 2 || arr[0] != '[')
      return false;

    if (!xDataMutex ||
        xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(60)) != pdTRUE) {
      return false;
    }
    size_t pos = 1;
    uint8_t idx = 0;
    while (pos < rem && idx < MAX_DRIVER_PROFILES) {
      hud_pure::json_detail::skipWs(arr, rem, pos);
      if (pos >= rem || arr[pos] == ']')
        break;
      if (arr[pos] == ',') {
        pos++;
        continue;
      }
      if (arr[pos] == '{') {
        size_t endPos = hud_pure::json_detail::skipValue(arr, rem, pos);
        if (endPos > pos) {
          const char *elem = arr + pos;
          size_t eLen = endPos - pos;
          char n[20] = "", t[8] = "";
          if (hud_pure::jsonGetStringSpan(elem, eLen, "name", n, sizeof(n)) &&
              n[0]) {
            hud_pure::sanitizeDriverName(n, S.drivers[idx].name,
                                         sizeof(S.drivers[idx].name), idx);
          }
          if (hud_pure::jsonGetStringSpan(elem, eLen, "tag", t, sizeof(t)) &&
              t[0]) {
            hud_pure::sanitizeDriverTag(t, S.drivers[idx].name,
                                        S.drivers[idx].tag,
                                        sizeof(S.drivers[idx].tag));
          }
          double dVal = 0.0;
          if (hud_pure::jsonGetDoubleSpan(elem, eLen, "stintCount", dVal) ||
              hud_pure::jsonGetDoubleSpan(elem, eLen, "stint", dVal)) {
            if (isfinite(dVal) && dVal >= 1.0 && dVal <= 9999.0)
              S.drivers[idx].stintCount = (uint16_t)lround(dVal);
          }
          if (hud_pure::jsonGetDoubleSpan(elem, eLen, "stintLapNum", dVal) ||
              hud_pure::jsonGetDoubleSpan(elem, eLen, "stint_lap", dVal)) {
            if (isfinite(dVal) && dVal >= 1.0 && dVal <= 65535.0)
              S.drivers[idx].stintLapNum = (uint16_t)lround(dVal);
          }
          if ((hud_pure::jsonGetDoubleSpan(elem, eLen, "validLaps", dVal) ||
               hud_pure::jsonGetDoubleSpan(elem, eLen, "valid_laps", dVal)) &&
              isfinite(dVal) && dVal >= 0.0 && dVal <= 65535.0) {
            S.drivers[idx].validLaps = (uint16_t)lround(dVal);
          }
          if ((hud_pure::jsonGetDoubleSpan(elem, eLen, "bestLapSec", dVal) ||
               hud_pure::jsonGetDoubleSpan(elem, eLen, "best_lap", dVal)) &&
              isfinite(dVal) && dVal >= 0.0 && dVal <= 86400.0) {
            S.drivers[idx].bestLapSec = (float)dVal;
          }
          idx++;
        }
        pos = (endPos > pos) ? endPos : (pos + 1);
      } else {
        size_t nextPos = hud_pure::json_detail::skipValue(arr, rem, pos);
        pos = (nextPos > pos) ? nextPos : (pos + 1);
      }
    }
    if (hasAct && isfinite(actD) && actD >= 0.0 &&
        actD < (double)MAX_DRIVER_PROFILES) {
      uint8_t actIdx = (uint8_t)lround(actD) % MAX_DRIVER_PROFILES;
      S.activeDriverIdx = actIdx;
    }
    S.activeStintNum = max<uint16_t>(
        1, S.drivers[S.activeDriverIdx % MAX_DRIVER_PROFILES].stintCount);
    S.lapNum = (uint8_t)constrain(
        (int)S.drivers[S.activeDriverIdx % MAX_DRIVER_PROFILES].stintLapNum, 1,
        255);
    syncDriverBestsToTrackStateLocked(S);
    saveDriversJsonDirty_.store(true, std::memory_order_release);
    saveNvsDirty_.store(true, std::memory_order_release);
    forceNvsNowReq_.store(true, std::memory_order_release);
    xSemaphoreGive(xDataMutex);
    return idx > 0;
  }

  bool importCustomTrackJson(const char *fileName, const char *json,
                             size_t len) {
    if (!json || len < 10 || len > 49152 || !S.littleFsOk)
      return false;
    char trkId[20] = "";
    hud_pure::jsonGetStringSpan(json, len, "id", trkId, sizeof(trkId));
    if (!trkId[0]) {
      char trkName[24] = "";
      if (hud_pure::jsonGetStringSpan(json, len, "name", trkName,
                                      sizeof(trkName)) &&
          trkName[0]) {
        hud_pure::sanitizeFileSlug(trkName, trkId, sizeof(trkId), 16);
      } else {
        strlcpy(trkId, "CUST_MAP", sizeof(trkId));
      }
    }
    char lowSlug[32] = "";
    const char *src = (fileName && fileName[0]) ? fileName : trkId;
    size_t j = 0;
    for (size_t i = 0; src[i] && j < 28 && j + 1 < sizeof(lowSlug); i++) {
      char c = (char)tolower((unsigned char)src[i]);
      if (c == '.')
        break;
      if (isalnum((unsigned char)c) || c == '_' || c == '-')
        lowSlug[j++] = c;
    }
    lowSlug[j] = '\0';
    if (!lowSlug[0])
      strlcpy(lowSlug, "cust_map", sizeof(lowSlug));
    char path[64];
    snprintf(path, sizeof(path), "/tracks/%s.json", lowSlug);

    if (!xSdMutex)
      return false;
    bool gotSdLock = false;
    for (int a = 0; a < 25; a++) {
      feedWdtIfSubscribed();
      if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        gotSdLock = true;
        break;
      }
    }
    if (!gotSdLock)
      return false;
    ensureDirsLocked();
    if (!hudLittleFsWriteAtomicBytesLocked(path, json, len)) {
      xSemaphoreGive(xSdMutex);
      return false;
    }
    TrackGateSpec importedSpec = {};
    bool parsedSpec = parseTrackFileLocked(path, importedSpec);
    if (!parsedSpec) {
      LittleFS.remove(path);
      xSemaphoreGive(xSdMutex);
      return false;
    }
    // Remove any older file in /tracks/ that carries the same track ID under a different filename
    if (importedSpec.id[0] && lockTracks(100)) {
      char stalePath[48] = "";
      for (uint8_t i = 0; i < trackCount_; i++) {
        if (strcasecmp(tracks_[i].id, importedSpec.id) == 0 &&
            strcasecmp(tracks_[i].path, path) != 0) {
          strlcpy(stalePath, tracks_[i].path, sizeof(stalePath));
          break;
        }
      }
      unlockTracks();
      if (stalePath[0] && LittleFS.exists(stalePath)) {
        LittleFS.remove(stalePath);
      }
    }
    scanTracksLocked();
    ensureCachedTrackPool();
    if (fsShapeBuf_) {
      uint16_t shapeN = parseTrackPathFromJsonSpan(json, len, fsShapeBuf_,
                                                   MAX_TRACK_SHAPE_PTS);
      uint16_t pitN = fsPitBuf_ ? parseTrackPitPathFromJsonSpan(
                                      json, len, fsPitBuf_, MAX_PIT_SHAPE_PTS)
                                : 0;
      setActiveTrackShape(importedSpec.id, fsShapeBuf_, shapeN, fsPitBuf_,
                          pitN);
    }
    loadPersistedTrackRefFromDiskLocked(importedSpec.id, S.trackReverseDir);
    xSemaphoreGive(xSdMutex);

    setActiveTrack(importedSpec);
    bool appliedToState = false;
    if (xDataMutex &&
        xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(80)) == pdTRUE) {
      if (strcmp(S.activeTrackId, importedSpec.id) != 0) {
        resetSessionOverallBestsLocked(S);
      }
      applyTrackSpecToStateLocked(importedSpec, S);
      saveNvsDirty_.store(true, std::memory_order_release);
      forceNvsNowReq_.store(true, std::memory_order_release);
      xSemaphoreGive(xDataMutex);
      appliedToState = true;
    }
    if (!appliedToState) {
      requestSelectTrackById(importedSpec.id, false);
    } else {
      selectedSkipRecce_.store(false, std::memory_order_release);
      trackSelectedNotify_.store(true, std::memory_order_release);
    }
    return true;
  }

  bool enqueueCompletedStage(const CompletedStageSummary &stg) {
    bool pushed = false;
    portENTER_CRITICAL(&ringMux_);
    if (stageRingCount_ < STAGE_RING_CAP) {
      stageRing_[stageRingTail_] = stg;
      stageRingTail_ = (stageRingTail_ + 1) % STAGE_RING_CAP;
      stageRingCount_++;
      pushed = true;
    }
    portEXIT_CRITICAL(&ringMux_);
    return pushed;
  }

  void beginTrackNameKeyboardLocked(HUDState &hs, bool isStage) {
    hs.editTrackIsStage = isStage;
    const char *cur = (hs.stageIdx == 0 && hs.activeTrackName[0] &&
                       strcmp(hs.activeTrackName, "FREE TRACK") != 0 &&
                       strcmp(hs.activeTrackName, "CUSTOM S/F") != 0)
                          ? hs.activeTrackName
                          : (isStage ? "MY STAGE 1" : "MY TRACK 1");
    snprintf(hs.editTrackNameBuf, sizeof(hs.editTrackNameBuf), "%.*s",
             (int)(sizeof(hs.editTrackNameBuf) - 1), cur);
    hs.kbFocusIdx = 10;
    hs.driverTagEditOpen = false;
    hs.trackNameEditOpen = true;
  }

  bool commitTrackNameKeyboardLocked(HUDState &hs) {
    char cleaned[24] = "";
    size_t j = 0;
    for (size_t i = 0; hs.editTrackNameBuf[i] && j + 1 < sizeof(cleaned); i++) {
      char c = (char)toupper((unsigned char)hs.editTrackNameBuf[i]);
      if (isalnum((unsigned char)c) || c == ' ' || c == '-' || c == '_') {
        if (c == ' ' && (j == 0 || cleaned[j - 1] == ' '))
          continue;
        cleaned[j++] = c;
      }
    }
    while (j > 0 && cleaned[j - 1] == ' ')
      j--;
    cleaned[j] = '\0';
    if (cleaned[0] == '\0') {
      snprintf(cleaned, sizeof(cleaned), "%s",
               hs.editTrackIsStage ? "CUSTOM STAGE" : "CUSTOM TRACK");
    }

    double stLat = hs.customGateValid[0] ? hs.customLat[0] : hs.gpsLat;
    double stLon = hs.customGateValid[0] ? hs.customLon[0] : hs.gpsLon;
    if (hud_pure::isNullIslandCoord(stLat, stLon)) {
      stLat = hs.gpsLat;
      stLon = hs.gpsLon;
    }
    if (hud_pure::isNullIslandCoord(stLat, stLon)) {
      return false;
    }

    const bool isStage = hs.editTrackIsStage;
    const bool hasFin =
        isStage && hs.customFinValid[0] &&
        !hud_pure::isNullIslandCoord(hs.customFinLat[0], hs.customFinLon[0]);
    const double fnLat = hasFin ? hs.customFinLat[0] : 0.0;
    const double fnLon = hasFin ? hs.customFinLon[0] : 0.0;

    char slug[16] = "";
    hud_pure::sanitizeFileSlug(cleaned, slug, sizeof(slug), 12);
    if (!slug[0])
      snprintf(slug, sizeof(slug), "%s", isStage ? "STAGE" : "TRACK");

    TrackGateSpec spec = {};
    snprintf(spec.id, sizeof(spec.id), "CUST_%.14s", slug);
    snprintf(spec.name, sizeof(spec.name), "%s", cleaned);
    if (isStage && hasFin) {
      constexpr double kDegToRad = 0.017453292519943295;
      double dLat = (fnLat - stLat) * 110540.0;
      double dLon = (fnLon - stLon) * 111320.0 * cos(stLat * kDegToRad);
      float dKm = (float)(sqrt(dLat * dLat + dLon * dLon) / 1000.0);
      spec.lengthKm = (dKm >= 0.10f) ? dKm : 2.50f;
    } else {
      spec.lengthKm = 2.50f;
    }
    spec.sf =
        hud_pure::makePerpGateFromPoint(stLat, stLon, hs.gpsHeadingDeg, 14.0f);
    if (hasFin) {
      spec.fin = hud_pure::makePerpGateFromPoint(fnLat, fnLon, hs.gpsHeadingDeg,
                                                 14.0f);
    }
    spec.sectorCount = 0;
    spec.validGpsSectorCount = 0;
    spec.seriesMask = TRACK_CAT_CUSTOM;
    spec.customCaptured = true;
    spec.isCustom = true;
    spec.isStage = isStage;

    setActiveTrack(spec);
    clearActiveTrackShape(spec.id);
    if (lockTracks(50)) {
      pendingCustomTrack_ = spec;
      customTrackSaveDirty_ = true;
      unlockTracks();
    }

    if (strcmp(hs.activeTrackId, spec.id) != 0) {
      resetSessionOverallBestsLocked(hs);
    }
    applyTrackSpecToStateLocked(spec, hs);
    hs.trackNameEditOpen = false;
    saveNvsDirty_.store(true, std::memory_order_release);
    return true;
  }

  bool kbAppendCharLocked(HUDState &hs, char ch) {
    if (hs.trackNameEditOpen) {
      size_t len =
          strnlen(hs.editTrackNameBuf, sizeof(hs.editTrackNameBuf) - 1);
      if (len >= 18)
        return false;
      if (ch == ' ') {
        if (len == 0 || hs.editTrackNameBuf[len - 1] == ' ')
          return false;
        hs.editTrackNameBuf[len] = ' ';
        hs.editTrackNameBuf[len + 1] = '\0';
        return true;
      }
      if (!isalnum((unsigned char)ch))
        return false;
      hs.editTrackNameBuf[len] = (char)toupper((unsigned char)ch);
      hs.editTrackNameBuf[len + 1] = '\0';
      return true;
    }
    if (hs.driverEditField == 0) {
      size_t len = strnlen(hs.editNameBuf, sizeof(hs.editNameBuf) - 1);
      if (len >= 15)
        return false;
      if (ch == ' ') {
        if (len == 0 || hs.editNameBuf[len - 1] == ' ')
          return false;
        hs.editNameBuf[len] = ' ';
        hs.editNameBuf[len + 1] = '\0';
        return true;
      }
      if (!isalnum((unsigned char)ch))
        return false;
      hs.editNameBuf[len] = (char)toupper((unsigned char)ch);
      hs.editNameBuf[len + 1] = '\0';
      return true;
    }
    size_t tlen = strnlen(hs.editTagBuf, sizeof(hs.editTagBuf) - 1);
    if (tlen >= 3 || !isalnum((unsigned char)ch))
      return false;
    hs.editTagBuf[tlen] = (char)toupper((unsigned char)ch);
    hs.editTagBuf[tlen + 1] = '\0';
    return true;
  }

  bool kbBackspaceLocked(HUDState &hs) {
    if (hs.trackNameEditOpen) {
      size_t len =
          strnlen(hs.editTrackNameBuf, sizeof(hs.editTrackNameBuf) - 1);
      if (len == 0)
        return false;
      hs.editTrackNameBuf[len - 1] = '\0';
      return true;
    }
    if (hs.driverEditField == 0) {
      size_t len = strnlen(hs.editNameBuf, sizeof(hs.editNameBuf) - 1);
      if (len == 0)
        return false;
      hs.editNameBuf[len - 1] = '\0';
      return true;
    }
    size_t tlen = strnlen(hs.editTagBuf, sizeof(hs.editTagBuf) - 1);
    if (tlen == 0)
      return false;
    hs.editTagBuf[tlen - 1] = '\0';
    return true;
  }

  void kbClearFieldLocked(HUDState &hs) {
    if (hs.trackNameEditOpen) {
      hs.editTrackNameBuf[0] = '\0';
      return;
    }
    if (hs.driverEditField == 0)
      hs.editNameBuf[0] = '\0';
    else
      hs.editTagBuf[0] = '\0';
  }

  void commitDriverKeyboardLocked(HUDState &hs) {
    uint8_t dIdx = hs.activeDriverIdx % MAX_DRIVER_PROFILES;
    DriverProfile &drv = hs.drivers[dIdx];

    auto hasAlnum = [](const char *s) {
      if (!s)
        return false;
      for (size_t i = 0; s[i] != '\0'; i++) {
        if (isalnum((unsigned char)s[i]))
          return true;
      }
      return false;
    };

    if (dIdx > 0 && !hasAlnum(hs.editNameBuf) && !hasAlnum(hs.editTagBuf)) {
      snprintf(drv.name, sizeof(drv.name), "DRIVER %u", (unsigned)(dIdx + 1U));
      if (dIdx < 9) {
        snprintf(drv.tag, sizeof(drv.tag), "DR%u",
                 (unsigned)((dIdx + 1U) % 10U));
      } else {
        snprintf(drv.tag, sizeof(drv.tag), "D%02u",
                 (unsigned)((dIdx + 1U) % 100U));
      }
    } else {
      hud_pure::sanitizeDriverName(hs.editNameBuf, drv.name, sizeof(drv.name),
                                   dIdx);
      hud_pure::sanitizeDriverTag(hs.editTagBuf, drv.name, drv.tag,
                                  sizeof(drv.tag));
    }

    hs.driverTagEditOpen = false;
    saveNvsDirty_.store(true, std::memory_order_release);
    saveDriversJsonDirty_.store(true, std::memory_order_release);
  }

  bool updateDriverFromPortal(uint8_t idx, const char *name, const char *tag,
                              bool resetBests = false) {
    if (idx >= MAX_DRIVER_PROFILES)
      return false;
    if (xDataMutex &&
        xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      DriverProfile &drv = S.drivers[idx];
      if (name && name[0] != '\0') {
        hud_pure::sanitizeDriverName(name, drv.name, sizeof(drv.name), idx);
      }
      if (tag && tag[0] != '\0') {
        hud_pure::sanitizeDriverTag(tag, drv.name, drv.tag, sizeof(drv.tag));
      }
      if (resetBests) {
        drv.bestLapSec = 0.0f;
        for (int s = 0; s < 3; s++)
          drv.bestSec[s] = 0.0f;
        drv.validLaps = 0;
        drv.stintLapNum = 1;
        if (idx == S.activeDriverIdx) {
          S.lapNum = 1;
        }
      }
      if (idx == S.activeDriverIdx) {
        syncDriverBestsToTrackStateLocked(S);
      }
      saveNvsDirty_.store(true, std::memory_order_release);
      saveDriversJsonDirty_.store(true, std::memory_order_release);
      xSemaphoreGive(xDataMutex);
      return true;
    }
    return false;
  }

  bool resetSessionOverallBestsLocked(HUDState &hs) {
    hs.track.overallBestLapSec = 0.0f;
    for (int s = 0; s < 3; s++)
      hs.track.overallBestSec[s] = 0.0f;
    snprintf(hs.track.overallBestTag, sizeof(hs.track.overallBestTag), "---");
    hs.track.beatingOverallBest = false;
    hs.track.overallBadgeTimerSec = 0.0f;
    hs.track.bestLapSec = 0.0f;
    for (int s = 0; s < 3; s++)
      hs.track.bestSec[s] = 0.0f;
    for (uint8_t i = 0; i < MAX_DRIVER_PROFILES; i++) {
      hs.drivers[i].bestLapSec = 0.0f;
      for (int s = 0; s < 3; s++)
        hs.drivers[i].bestSec[s] = 0.0f;
      hs.drivers[i].validLaps = 0;
      hs.drivers[i].stintLapNum = 1;
    }
    hs.lapNum = 1;
    saveNvsDirty_.store(true, std::memory_order_release);
    saveDriversJsonDirty_.store(true, std::memory_order_release);
    return true;
  }

  bool selectTrackByIndex(uint8_t idx) {
    TrackGateSpec spec = {};
    char trackPath[48] = "";
    if (!lockTracks(50))
      return false;
    if (!tracks_ || idx >= trackCount_) {
      unlockTracks();
      return false;
    }
    snprintf(trackPath, sizeof(trackPath), "%s", tracks_[idx].path);
    if (cachedTracks_ && cachedTrackCount_ > idx &&
        cachedTracks_[idx].name[0]) {
      spec = cachedTracks_[idx];
    }
    unlockTracks();
    bool haveSd = (trackPath[0] && S.littleFsOk && xSdMutex &&
                   xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(250)) == pdTRUE);
    if (!spec.name[0] && haveSd) {
      parseTrackFileLocked(trackPath, spec);
    }
    if (spec.name[0]) {
      if (haveSd) {
        loadActiveTrackShapeFromFileLocked(trackPath, spec.id);
      } else {
        clearActiveTrackShape(spec.id);
      }
    }
    if (haveSd) {
      xSemaphoreGive(xSdMutex);
    }
    if (!spec.name[0])
      return false;
    setActiveTrack(spec);
    withDataLockSafe([&]() {
      if (strcmp(S.activeTrackId, spec.id) != 0) {
        resetSessionOverallBestsLocked(S);
      }
      applyTrackSpecToStateLocked(spec, S);
      saveNvsDirty_.store(true, std::memory_order_release);
    });
    return true;
  }

  bool captureCustomStartFinishHere(double lat, double lon, float headingDeg,
                                    bool gpsValid) {
    if (!gpsValid || hud_pure::isNullIslandCoord(lat, lon)) {
      return false;
    }
    TrackGateSpec spec = {};
    snprintf(spec.id, sizeof(spec.id), "CUSTOM_SF");
    snprintf(spec.name, sizeof(spec.name), "CUSTOM S/F");
    spec.lengthKm = 2.50f;
    spec.sf = hud_pure::makePerpGateFromPoint(lat, lon, headingDeg, 14.0f);
    spec.sectorCount = 0;
    spec.validGpsSectorCount = 0;
    spec.customCaptured = true;
    setActiveTrack(spec);
    clearActiveTrackShape(spec.id);

    if (lockTracks(50)) {
      pendingCustomTrack_ = spec;
      customTrackSaveDirty_ = true;
      unlockTracks();
    }

    withDataLockSafe([&]() {
      if (strcmp(S.activeTrackId, spec.id) != 0) {
        resetSessionOverallBestsLocked(S);
      }
      applyTrackSpecToStateLocked(spec, S);
      S.customGateValid[0] = true;
      S.customLat[0] = lat;
      S.customLon[0] = lon;
      S.freeGateSeparated = false;
      saveNvsDirty_.store(true, std::memory_order_release);
    });
    return true;
  }

  bool captureCustomStartFinishFromBle(double lat, double lon, float headingDeg,
                                       float halfWidthM, bool hasHeading,
                                       bool separated, double finLat,
                                       double finLon, bool hasFin) {
    if (!isfinite(lat) || !isfinite(lon) || lat < -90.0 || lat > 90.0 ||
        lon < -180.0 || lon > 180.0 || hud_pure::isNullIslandCoord(lat, lon)) {
      return false;
    }
    const float hw = constrain(isfinite(halfWidthM) ? halfWidthM : 14.0f, 4.0f,
                               30.0f);
    const float hdg = isfinite(headingDeg) ? headingDeg : 0.0f;
    const bool useSepFin =
        separated && hasFin && isfinite(finLat) && isfinite(finLon) &&
        finLat >= -90.0 && finLat <= 90.0 && finLon >= -180.0 &&
        finLon <= 180.0 && !hud_pure::isNullIslandCoord(finLat, finLon);

    TrackGateSpec spec = {};
    snprintf(spec.id, sizeof(spec.id), "CUSTOM_SF");
    snprintf(spec.name, sizeof(spec.name),
             useSepFin ? "CUSTOM STAGE" : "CUSTOM S/F");
    spec.lengthKm = 2.50f;
    spec.isStage = useSepFin;
    spec.sf = hud_pure::makePerpGateFromPoint(lat, lon, hdg, hw);
    spec.sf.hasHeading = hasHeading;
    if (useSepFin) {
      spec.fin = hud_pure::makePerpGateFromPoint(finLat, finLon, hdg, hw);
      spec.fin.hasHeading = false;
    }
    spec.sectorCount = 0;
    spec.validGpsSectorCount = 0;
    spec.customCaptured = true;
    setActiveTrack(spec);
    clearActiveTrackShape(spec.id);

    if (lockTracks(50)) {
      pendingCustomTrack_ = spec;
      customTrackSaveDirty_ = true;
      unlockTracks();
    }

    withDataLockSafe([&]() {
      if (strcmp(S.activeTrackId, spec.id) != 0) {
        resetSessionOverallBestsLocked(S);
      }
      applyTrackSpecToStateLocked(spec, S);
      S.stageIdx = 0;
      S.freeStageType = useSepFin ? TYPE_RALLY : TYPE_TRACK;
      S.customGateValid[0] = true;
      S.customLat[0] = lat;
      S.customLon[0] = lon;
      S.freeGateSeparated = useSepFin;
      if (useSepFin) {
        S.customFinValid[0] = true;
        S.customFinLat[0] = finLat;
        S.customFinLon[0] = finLon;
      } else {
        S.customFinValid[0] = false;
      }
      S.gpsGatePassed = false;
      saveNvsDirty_.store(true, std::memory_order_release);
    });
    return true;
  }

  bool resetCustomSfToFreeLocked(HUDState &hs) {
    const TrackGateSpec cur = getActiveTrack();
    if (strcmp(cur.id, "CUSTOM_SF") != 0 &&
        strcmp(hs.activeTrackId, "CUSTOM_SF") != 0) {
      return false;
    }
    TrackGateSpec freeSpec = {};
    snprintf(freeSpec.id, sizeof(freeSpec.id), "FREE");
    snprintf(freeSpec.name, sizeof(freeSpec.name), "FREE TRACK");
    freeSpec.lengthKm = 2.50f;
    freeSpec.sf.valid = false;
    if (lockTracks(25)) {
      if (strcmp(pendingCustomTrack_.id, "CUSTOM_SF") == 0) {
        customTrackSaveDirty_ = false;
      }
      unlockTracks();
    }
    setActiveTrack(freeSpec);
    clearActiveTrackShape("FREE");
    applyTrackSpecToStateLocked(freeSpec, hs);
    saveNvsDirty_.store(true, std::memory_order_release);
    return true;
  }

  // Called by TrackProEngine while xDataMutex IS held; updates Driver & Overall
  // bests without doing any blocking Flash I/O.
  void applyCompletedLapToStateLocked(HUDState &hs, CompletedLapSummary &lap) {
    uint8_t dIdx = hs.activeDriverIdx % MAX_DRIVER_PROFILES;
    DriverProfile &drv = hs.drivers[dIdx];
    snprintf(lap.driverName, sizeof(lap.driverName), "%s", drv.name);
    snprintf(lap.driverTag, sizeof(lap.driverTag), "%s", drv.tag);
    snprintf(lap.trackName, sizeof(lap.trackName), "%s", hs.activeTrackName);
    snprintf(lap.sessionId, sizeof(lap.sessionId), "%s", hs.sessionId);
    lap.stintNum = hs.activeStintNum > 0 ? hs.activeStintNum : 1;

    if (hs.utcValid && hs.utcYear >= 2020) {
      const unsigned yr = (unsigned)(hs.utcYear % 10000U);
      const unsigned mo = (unsigned)(hs.utcMonth % 100U);
      const unsigned dy = (unsigned)(hs.utcDay % 100U);
      const unsigned hr = (unsigned)(hs.utcHour % 100U);
      const unsigned mn = (unsigned)(hs.utcMin % 100U);
      const unsigned sc = (unsigned)(hs.utcSec % 100U);
      snprintf(lap.dateStr, sizeof(lap.dateStr), "%04u-%02u-%02u", yr, mo, dy);
      snprintf(lap.timestamp, sizeof(lap.timestamp),
               "%04u-%02u-%02uT%02u:%02u:%02uZ", yr, mo, dy, hr, mn, sc);
    } else {
      snprintf(lap.dateStr, sizeof(lap.dateStr), "1970-01-01");
      snprintf(lap.timestamp, sizeof(lap.timestamp), "BOOT+%lus",
               (unsigned long)(millis() / 1000UL));
    }

    bool newOvBest = false;
    if (lap.flag == LAP_VALID) {
      drv.validLaps++;
      bool newDrvBest = false;
      hud_pure::evaluateDriverAndOverallBest(lap.lapSec, true, drv.bestLapSec,
                                             hs.track.overallBestLapSec,
                                             newDrvBest, newOvBest);
      hs.track.bestLapSec = drv.bestLapSec;
      if (newOvBest) {
        snprintf(hs.track.overallBestTag, sizeof(hs.track.overallBestTag), "%s",
                 drv.tag);
        hs.track.overallBadgeTimerSec = 5.0f;
      }
      for (int s = 0; s < 3; s++) {
        if (lap.sec[s] > 0.05f) {
          if (drv.bestSec[s] <= 0.0f || lap.sec[s] < drv.bestSec[s]) {
            drv.bestSec[s] = lap.sec[s];
          }
          hs.track.bestSec[s] = drv.bestSec[s];
          if (hs.track.overallBestSec[s] <= 0.0f ||
              lap.sec[s] < hs.track.overallBestSec[s]) {
            hs.track.overallBestSec[s] = lap.sec[s];
          }
        }
      }
    }
    hs.track.beatingOverallBest = newOvBest;
    drv.stintLapNum = (uint16_t)min<uint32_t>(255U, (uint32_t)lap.lapNum + 1U);
    hs.pendingSyncLaps++;
    saveNvsDirty_.store(true, std::memory_order_release);
    saveDriversJsonDirty_.store(true, std::memory_order_release);
  }

  bool enqueueCompletedLap(const CompletedLapSummary &lap) {
    bool pushed = false;
    portENTER_CRITICAL(&ringMux_);
    if (ringCount_ < LAP_RING_CAP) {
      ring_[ringTail_] = lap;
      ringTail_ = (ringTail_ + 1) % LAP_RING_CAP;
      ringCount_++;
      pushed = true;
    }
    portEXIT_CRITICAL(&ringMux_);
    return pushed;
  }

  // Reassign queued laps (in RAM ring and /queue/pending_laps.jsonl) from
  // one friend to another (single lap if matchLapNum > 0, else all matching
  // fromTag + matchStintNum if > 0). Safe to call from UI thread!
  void requestReassignPendingLaps(const char *fromTag, uint16_t matchLapNum,
                                  float matchLapSec, const char *toName,
                                  const char *toTag) {
    if (!fromTag || !fromTag[0] || !toName || !toTag || !toTag[0])
      return;
    // Update any not-yet-flushed laps in the RAM ring immediately
    portENTER_CRITICAL(&ringMux_);
    for (uint8_t k = 0; k < ringCount_ && k < LAP_RING_CAP; k++) {
      CompletedLapSummary &r = ring_[(ringHead_ + k) % LAP_RING_CAP];
      if (strcmp(r.driverTag, fromTag) != 0)
        continue;
      if (matchLapNum > 0 && r.lapNum != matchLapNum)
        continue;
      if (matchLapSec > 0.1f && fabsf(r.lapSec - matchLapSec) > 0.05f)
        continue;
      strlcpy(r.driverName, toName, sizeof(r.driverName));
      strlcpy(r.driverTag, toTag, sizeof(r.driverTag));
    }
    portEXIT_CRITICAL(&ringMux_);

    if (lockTracks(30)) {
      strlcpy(reassignFromTag_, fromTag, sizeof(reassignFromTag_));
      strlcpy(reassignToName_, toName, sizeof(reassignToName_));
      strlcpy(reassignToTag_, toTag, sizeof(reassignToTag_));
      reassignMatchLapNum_ = matchLapNum;
      reassignMatchLapSec_ = matchLapSec;
      reassignLapsDirty_.store(true, std::memory_order_release);
      unlockTracks();
    }
  }

  // Called from sensorTelemetryTask OUTSIDE xDataMutex, OR from
  // flushSyncBeforeSleep().
  void resetFsWriteBackoff() {
    fsWriteBackoffUntilMs_ = 0;
    fsWriteFailStreak_ = 0;
    fsWriteHalted_ = false;
  }

  void processPendingFsOps(bool forceNow = false) {
    uint32_t nowMs = millis();
    bool hasLaps = false, hasStages = false;
    portENTER_CRITICAL(&ringMux_);
    hasLaps = (ringCount_ > 0);
    hasStages = (stageRingCount_ > 0);
    portEXIT_CRITICAL(&ringMux_);

    bool needCustomTrack = false, needDeleteTrack = false;
    if (lockTracks(15)) {
      needCustomTrack = customTrackSaveDirty_;
      needDeleteTrack = deleteTrackDirty_;
      unlockTracks();
    }

    bool forceNvs =
        forceNow || forceNvsNowReq_.exchange(false, std::memory_order_acq_rel);
    if (saveNvsDirty_.load(std::memory_order_acquire) &&
        (forceNvs || hasLaps || hasStages || (nowMs - lastNvsSaveMs_ > 1500))) {
      if (saveNvsDirty_.exchange(false, std::memory_order_acq_rel)) {
        feedWdtIfSubscribed();
        if (saveNvs()) {
          lastNvsSaveMs_ = nowMs;
        } else {
          saveNvsDirty_.store(true, std::memory_order_release);
        }
        feedWdtIfSubscribed();
      }
    }

    if (!S.littleFsOk || !xSdMutex)
      return;

    const bool busyDriving = (S.runState == STATE_RUNNING ||
                              S.runState == STATE_STAGING_COUNTDOWN ||
                              S.speedKph > 10.0f);
    const bool allowFsWrites =
        forceNow ||
        (!fsWriteHalted_ &&
         (fsWriteBackoffUntilMs_ == 0 ||
          (int32_t)(nowMs - fsWriteBackoffUntilMs_) >= 0));
    bool wantDriversJson =
        saveDriversJsonDirty_.load(std::memory_order_acquire);
    bool wantRefreshTracks =
        refreshTracksReq_.load(std::memory_order_acquire) &&
        (!busyDriving || forceNow);
    bool wantRefreshStats =
        refreshFsStatsReq_.load(std::memory_order_acquire) &&
        (!busyDriving || forceNow);
    bool wantSelectTrack =
        (pendingTrackSelectPacked_.load(std::memory_order_acquire) >= 0);
    bool wantLoadTrackRef =
        loadTrackRefDirty_.load(std::memory_order_acquire);
    bool wantSaveTrackRef =
        saveTrackRefDirty_.load(std::memory_order_acquire) &&
        (!busyDriving || forceNow);
    bool wantReassignLaps =
        reassignLapsDirty_.load(std::memory_order_acquire) &&
        (!busyDriving || forceNow);

    const bool wantAnyWrite =
        allowFsWrites && (hasLaps || hasStages || wantDriversJson ||
                          needCustomTrack || wantSaveTrackRef ||
                          wantReassignLaps);
    if (!wantAnyWrite && !needDeleteTrack && !wantRefreshTracks &&
        !wantRefreshStats && !wantSelectTrack && !wantLoadTrackRef &&
        !forceNow) {
      return;
    }

    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(forceNow ? 400 : 15)) !=
        pdTRUE) {
      return;
    }

    auto onWriteResult = [&](bool ok) {
      if (ok) {
        fsWriteFailStreak_ = 0;
        fsWriteBackoffUntilMs_ = 0;
        fsWriteHalted_ = false;
      } else {
        hudLittleFsRaiseStorageFullWarn();
        if (fsWriteFailStreak_ < 255)
          fsWriteFailStreak_++;
        fsWriteBackoffUntilMs_ = nowMs + FS_WRITE_BACKOFF_MS;
        if (fsWriteFailStreak_ >= FS_WRITE_MAX_RETRIES) {
          fsWriteHalted_ = true;
          Serial.println(
              "[TRACK] LittleFS write retry cap reached; halting queue writes");
        }
      }
    };

    feedWdtIfSubscribed();
    ensureDirsLocked();

    // 1. Drain completed lap summaries to /queue/pending_laps.jsonl (peek
    // first, advance head ONLY after durable write succeeds)
    uint8_t batchN = 0;
    if (allowFsWrites) {
      portENTER_CRITICAL(&ringMux_);
      for (uint8_t k = 0; k < ringCount_ && k < LAP_RING_CAP; k++) {
        fsBatch_[batchN++] = ring_[(ringHead_ + k) % LAP_RING_CAP];
      }
      portEXIT_CRITICAL(&ringMux_);

      if (batchN > 0) {
        if (appendLapsToQueueLocked(fsBatch_, batchN)) {
          portENTER_CRITICAL(&ringMux_);
          uint8_t popN = min<uint8_t>(batchN, ringCount_);
          ringHead_ = (ringHead_ + popN) % LAP_RING_CAP;
          ringCount_ -= popN;
          portEXIT_CRITICAL(&ringMux_);
          onWriteResult(true);
        } else {
          batchN = 0;
          onWriteResult(false);
        }
        feedWdtIfSubscribed();
      }
    }

    // 1b. Drain completed rally stage summaries to /queue/stage_runs.jsonl
    uint8_t stgBatchN = 0;
    if (allowFsWrites && !fsWriteHalted_) {
      portENTER_CRITICAL(&ringMux_);
      for (uint8_t k = 0; k < stageRingCount_ && k < STAGE_RING_CAP; k++) {
        fsStageBatch_[stgBatchN++] =
            stageRing_[(stageRingHead_ + k) % STAGE_RING_CAP];
      }
      portEXIT_CRITICAL(&ringMux_);

      if (stgBatchN > 0) {
        if (appendStagesToQueueLocked(fsStageBatch_, stgBatchN)) {
          portENTER_CRITICAL(&ringMux_);
          uint8_t popN = min<uint8_t>(stgBatchN, stageRingCount_);
          stageRingHead_ = (stageRingHead_ + popN) % STAGE_RING_CAP;
          stageRingCount_ -= popN;
          portEXIT_CRITICAL(&ringMux_);
          onWriteResult(true);
        } else {
          stgBatchN = 0;
          onWriteResult(false);
        }
        feedWdtIfSubscribed();
      }
    }

    // 2. Save named/custom track or stage JSON if captured
    bool scannedTracks = false;
    if (allowFsWrites && !fsWriteHalted_ && needCustomTrack && lockTracks(50)) {
      fsCustomSpec_ = pendingCustomTrack_;
      customTrackSaveDirty_ = false;
      unlockTracks();
      const bool savedTrk = saveCustomTrackJsonLocked(fsCustomSpec_);
      onWriteResult(savedTrk);
      if (!savedTrk && !fsWriteHalted_ && lockTracks(20)) {
        customTrackSaveDirty_ = true;
        unlockTracks();
      }
      feedWdtIfSubscribed();
      if (savedTrk) {
        if (!busyDriving || forceNow) {
          scanTracksLocked();
          scannedTracks = true;
        } else {
          refreshTracksReq_.store(true, std::memory_order_release);
        }
      }
    }

    // 2a. Delete custom track/stage JSON if requested
    bool deletedWasActive = false;
    if (needDeleteTrack && lockTracks(50)) {
      char delId[20] = "";
      char delPath[48] = "";
      snprintf(delId, sizeof(delId), "%s", deleteTrackId_);
      bool delIsCustom = (strncmp(delId, "CUST", 4) == 0);
      deleteTrackDirty_ = false;
      deleteTrackId_[0] = '\0';
      if (tracks_) {
        for (uint8_t i = 0; i < trackCount_; i++) {
          if (strcmp(tracks_[i].id, delId) == 0) {
            snprintf(delPath, sizeof(delPath), "%s", tracks_[i].path);
            if (tracks_[i].isCustom ||
                (tracks_[i].seriesMask & TRACK_CAT_CUSTOM) != 0)
              delIsCustom = true;
            break;
          }
        }
      }
      if (strcmp(curTrack_.id, delId) == 0)
        deletedWasActive = true;
      unlockTracks();

      if (delIsCustom && strcmp(delId, "FREE") != 0 && delPath[0] &&
          LittleFS.exists(delPath)) {
        LittleFS.remove(delPath);
      }
      if (delIsCustom && strcmp(delId, "FREE") != 0) {
        char refDelF[48] = "", refDelR[48] = "";
        if (buildTrackRefFilePath(delId, false, refDelF, sizeof(refDelF)) &&
            LittleFS.exists(refDelF)) {
          LittleFS.remove(refDelF);
        }
        if (buildTrackRefFilePath(delId, true, refDelR, sizeof(refDelR)) &&
            LittleFS.exists(refDelR)) {
          LittleFS.remove(refDelR);
        }
      }
      feedWdtIfSubscribed();
      scanTracksLocked();
      scannedTracks = true;
    }

    // 2b. Deferred track list refresh request from Core 1 (skip while driving)
    if ((!busyDriving || forceNow) &&
        refreshTracksReq_.exchange(false, std::memory_order_acq_rel) &&
        !scannedTracks) {
      scanTracksLocked();
      scannedTracks = true;
    }

    // 2c. Deferred track selection request from Core 1 (parse under xSdMutex,
    // apply outside xSdMutex)
    bool hasSelectedSpec = false;
    bool selSkipRecce = false;
    fsSelectedSpec_ = {};
    int32_t selPacked =
        pendingTrackSelectPacked_.exchange(-1, std::memory_order_acq_rel);
    if (selPacked >= 0) {
      const int16_t selIdx = (int16_t)(selPacked & 0xFFFF);
      selSkipRecce = ((selPacked & 0x10000) != 0);
      char selPath[48] = "";
      if (lockTracks(50)) {
        if (tracks_ && (uint16_t)selIdx < trackCount_) {
          snprintf(selPath, sizeof(selPath), "%s", tracks_[selIdx].path);
          if (cachedTracks_ && cachedTrackCount_ > (uint8_t)selIdx &&
              cachedTracks_[selIdx].name[0]) {
            fsSelectedSpec_ = cachedTracks_[selIdx];
          }
        }
        unlockTracks();
      }
      if (!fsSelectedSpec_.name[0] && selPath[0]) {
        parseTrackFileLocked(selPath, fsSelectedSpec_);
      }
      hasSelectedSpec = (fsSelectedSpec_.name[0] != '\0');
      if (hasSelectedSpec) {
        loadActiveTrackShapeFromFileLocked(selPath, fsSelectedSpec_.id);
      }
    }

    // 3. Persist /drivers.json if dirty (clear atomic BEFORE snapshotting so
    // concurrent edits aren't lost)
    bool savedDrivers = false;
    if (allowFsWrites && !fsWriteHalted_ &&
        saveDriversJsonDirty_.exchange(false, std::memory_order_acq_rel)) {
      uint8_t actIdx = 0;
      uint16_t actStint = 1;
      ensureCachedTrackPool();
      if (fsDrvCopy_ && xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(40)) == pdTRUE) {
        memcpy(fsDrvCopy_, S.drivers,
               MAX_DRIVER_PROFILES * sizeof(DriverProfile));
        actIdx = S.activeDriverIdx;
        actStint = S.activeStintNum;
        xSemaphoreGive(xDataMutex);
        const bool okDrv = saveDriversJsonLocked(fsDrvCopy_, actIdx, actStint);
        onWriteResult(okDrv);
        if (okDrv) {
          savedDrivers = true;
        } else if (!fsWriteHalted_) {
          saveDriversJsonDirty_.store(true, std::memory_order_release);
        }
        feedWdtIfSubscribed();
      } else {
        saveDriversJsonDirty_.store(true, std::memory_order_release);
      }
    }

    // 3b. Deferred pending_laps.jsonl driver reassignment (atomic rewrite)
    if (allowFsWrites && !fsWriteHalted_ && (!busyDriving || forceNow) &&
        reassignLapsDirty_.exchange(false, std::memory_order_acq_rel)) {
      char rFrom[4] = "", rToName[16] = "", rToTag[4] = "";
      uint16_t rLapNum = 0;
      float rLapSec = 0.0f;
      if (lockTracks(30)) {
        strlcpy(rFrom, reassignFromTag_, sizeof(rFrom));
        strlcpy(rToName, reassignToName_, sizeof(rToName));
        strlcpy(rToTag, reassignToTag_, sizeof(rToTag));
        rLapNum = reassignMatchLapNum_;
        rLapSec = reassignMatchLapSec_;
        unlockTracks();
      }
      if (rFrom[0] && rToTag[0]) {
        reassignPendingLapsJsonlLocked(rFrom, rLapNum, rLapSec, rToName,
                                       rToTag);
      }
      feedWdtIfSubscribed();
    }

    // 3c. Deferred persisted reference lap load/save (never writes while
    // actively driving unless forceNow before sleep)
    bool reloadedTrackRef = false;
    if (loadTrackRefDirty_.exchange(false, std::memory_order_acq_rel)) {
      char reqId[20] = "";
      bool reqRev = false;
      if (lockTracks(30)) {
        snprintf(reqId, sizeof(reqId), "%s", pendingRefLoadTrackId_);
        reqRev = pendingRefLoadRevDir_;
        unlockTracks();
      }
      if (reqId[0]) {
        loadPersistedTrackRefFromDiskLocked(reqId, reqRev);
        reloadedTrackRef = true;
      }
      feedWdtIfSubscribed();
    }
    if (allowFsWrites && !fsWriteHalted_ && (!busyDriving || forceNow) &&
        saveTrackRefDirty_.exchange(false, std::memory_order_acq_rel)) {
      ensureCachedTrackPool();
      size_t snapLen = 0U;
      char snapId[20] = "";
      bool snapRev = false;
      if (fsRefIoBuf_ && persistedRefBlob_ && shapeMutex_ &&
          xSemaphoreTake(shapeMutex_, pdMS_TO_TICKS(30)) == pdTRUE) {
        if (persistedRefLen_ > 0U &&
            persistedRefLen_ <= hud_pure::MAX_PERSISTED_REF_BYTES &&
            persistedRefTrackId_[0]) {
          memcpy(fsRefIoBuf_, persistedRefBlob_, persistedRefLen_);
          snapLen = persistedRefLen_;
          snprintf(snapId, sizeof(snapId), "%s", persistedRefTrackId_);
          snapRev = persistedRefRevDir_;
        }
        xSemaphoreGive(shapeMutex_);
      }
      char refPath[48] = "";
      if (snapLen > 0U &&
          buildTrackRefFilePath(snapId, snapRev, refPath, sizeof(refPath))) {
        const size_t totB = LittleFS.totalBytes();
        const size_t usedB = LittleFS.usedBytes();
        const bool hasHeadroom =
            (totB > usedB) && ((totB - usedB) >= (384UL * 1024UL));
        if (hasHeadroom) {
          const bool okRef =
              hudLittleFsWriteAtomicBytesLocked(refPath, fsRefIoBuf_, snapLen);
          onWriteResult(okRef);
          if (!okRef && !fsWriteHalted_) {
            saveTrackRefDirty_.store(true, std::memory_order_release);
          }
        } else {
          hudLittleFsRaiseStorageFullWarn();
        }
        feedWdtIfSubscribed();
      }
    }

    // 4. Refresh flash stats & exact pending queue count (defer heavy LittleFS
    // directory/block walks while driving, staging, or actively timing a lap)
    bool didExplicitStats =
        (!busyDriving || forceNow) &&
        refreshFsStatsReq_.exchange(false, std::memory_order_acq_rel);
    if (busyDriving && !forceNow) {
      if (batchN > 0 || stgBatchN > 0 || scannedTracks || savedDrivers) {
        refreshFsStatsReq_.store(true, std::memory_order_release);
      }
    } else {
      bool allowFullScan =
          (nowMs > 15000UL) &&
          ((lastStatRefreshMs_ == 0) ||
           (didExplicitStats && (nowMs - lastStatRefreshMs_ > 5000UL)));
      if (forceNow || batchN > 0 || stgBatchN > 0 || scannedTracks ||
          savedDrivers || allowFullScan) {
        refreshFsStatsAndQueueCountLocked(allowFullScan);
        if (allowFullScan)
          lastStatRefreshMs_ = nowMs;
      }
    }

    TrackGateSpec selectedCopy = {};
    if (hasSelectedSpec) {
      selectedCopy = fsSelectedSpec_;
    }
    xSemaphoreGive(xSdMutex);
    feedWdtIfSubscribed();

    // Apply selected track (or fallback to FREE if active custom track was
    // deleted) outside xSdMutex
    if (!hasSelectedSpec && deletedWasActive) {
      clearActiveTrackShape("FREE");
      selectedCopy = {};
      snprintf(selectedCopy.id, sizeof(selectedCopy.id), "FREE");
      snprintf(selectedCopy.name, sizeof(selectedCopy.name), "FREE TRACK");
      selectedCopy.lengthKm = 2.50f;
      hasSelectedSpec = true;
      selSkipRecce = false;
      withDataLockSafe([&]() {
        S.customGateValid[0] = false;
        S.customFinValid[0] = false;
      });
    }
    if (hasSelectedSpec) {
      setActiveTrack(selectedCopy);
      withDataLockSafe([&]() {
        if (S.runState == STATE_RUNNING ||
            S.runState == STATE_STAGING_COUNTDOWN) {
          stopActiveStageRunLocked(nullptr, false);
        }
        if (strcmp(S.activeTrackId, selectedCopy.id) != 0) {
          resetSessionOverallBestsLocked(S);
        }
        applyTrackSpecToStateLocked(selectedCopy, S);
        saveNvsDirty_.store(true, std::memory_order_release);
      });
      selectedSkipRecce_.store(selSkipRecce, std::memory_order_release);
      trackSelectedNotify_.store(true, std::memory_order_release);
      if (forceNow &&
          saveNvsDirty_.exchange(false, std::memory_order_acq_rel)) {
        if (saveNvs()) {
          lastNvsSaveMs_ = nowMs;
        } else {
          saveNvsDirty_.store(true, std::memory_order_release);
        }
      }
    } else if (reloadedTrackRef) {
      trackRefReloadedNotify_.store(true, std::memory_order_release);
    }
  }

  bool consumeTrackRefReloadedNotify() {
    return trackRefReloadedNotify_.exchange(false, std::memory_order_acq_rel);
  }

  void flushSyncBeforeSleep() {
    saveNvsDirty_.store(true, std::memory_order_release);
    processPendingFsOps(true);
  }

  bool saveNvs() {
    NvsDriverBlob *blob = (NvsDriverBlob *)ps_calloc(1, sizeof(NvsDriverBlob));
    if (!blob)
      blob = (NvsDriverBlob *)calloc(1, sizeof(NvsDriverBlob));
    if (!blob)
      return false;
    blob->magic = 0x54344431UL;
    blob->version = 3;
    bool ok = withDataLockSafe([&]() {
      uint8_t actIdx = S.activeDriverIdx % MAX_DRIVER_PROFILES;
      S.drivers[actIdx].stintLapNum = (S.lapNum > 0) ? (uint16_t)S.lapNum : 1U;
      blob->activeDriverIdx = S.activeDriverIdx;
      blob->activeStintNum = S.activeStintNum;
      blob->syncedLapsTotal = S.syncedLapsTotal;
      blob->sessionSeq = sessionSeq_;
      blob->reservedAutoSync = 0;
      blob->overallBestLapSec = S.track.overallBestLapSec;
      for (int s = 0; s < 3; s++)
        blob->overallBestSec[s] = S.track.overallBestSec[s];
      memcpy(blob->overallBestTag, S.track.overallBestTag, 4);
      snprintf(blob->activeTrackId, sizeof(blob->activeTrackId), "%s",
               S.activeTrackId);
      memcpy(blob->drivers, S.drivers, sizeof(blob->drivers));
    });
    bool saved = false;
    if (ok) {
      Preferences prefs;
      if (prefs.begin("t4s3_drv", false)) {
        saved = (prefs.putBytes("blob", blob, sizeof(NvsDriverBlob)) ==
                 sizeof(NvsDriverBlob));
        prefs.end();
      }
    }
    free(blob);
    return saved;
  }

  void saveDriversJsonNow() {
    if (!S.littleFsOk || !xSdMutex) {
      saveDriversJsonDirty_.store(true, std::memory_order_release);
      return;
    }
    saveDriversJsonDirty_.exchange(false, std::memory_order_acq_rel);
    DriverProfile *drvCopy =
        (DriverProfile *)ps_calloc(MAX_DRIVER_PROFILES, sizeof(DriverProfile));
    if (!drvCopy)
      drvCopy =
          (DriverProfile *)calloc(MAX_DRIVER_PROFILES, sizeof(DriverProfile));
    if (!drvCopy) {
      saveDriversJsonDirty_.store(true, std::memory_order_release);
      return;
    }
    uint8_t actIdx = 0;
    uint16_t actStint = 1;
    if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
      memcpy(drvCopy, S.drivers, MAX_DRIVER_PROFILES * sizeof(DriverProfile));
      actIdx = S.activeDriverIdx;
      actStint = S.activeStintNum;
      xSemaphoreGive(xDataMutex);
    } else {
      free(drvCopy);
      saveDriversJsonDirty_.store(true, std::memory_order_release);
      return;
    }
    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(250)) == pdTRUE) {
      ensureDirsLocked();
      saveDriversJsonLocked(drvCopy, actIdx, actStint);
      xSemaphoreGive(xSdMutex);
    } else {
      saveDriversJsonDirty_.store(true, std::memory_order_release);
    }
    free(drvCopy);
  }

  void refreshFsStatsNow(bool forceBlockWalk = true) {
    if (!S.littleFsOk || !xSdMutex)
      return;
    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(250)) == pdTRUE) {
      refreshFsStatsAndQueueCountLocked(forceBlockWalk);
      xSemaphoreGive(xSdMutex);
    }
  }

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

  bool lockTracks(uint32_t waitMs = 30) const {
    if (!trackMutex_) {
      trackMutex_ = xSemaphoreCreateMutex();
    }
    if (!trackMutex_)
      return false;
    return xSemaphoreTake(trackMutex_, pdMS_TO_TICKS(waitMs)) == pdTRUE;
  }

  void unlockTracks() const {
    if (trackMutex_)
      xSemaphoreGive(trackMutex_);
  }

  // Member work buffers (only accessed while holding xSdMutex — keeps
  // Sensor200Hz stack lean!)
  CompletedLapSummary fsBatch_[LAP_RING_CAP] = {};
  CompletedStageSummary fsStageBatch_[STAGE_RING_CAP] = {};
  TrackGateSpec fsCustomSpec_ = {};
  TrackGateSpec fsSelectedSpec_ = {};
  TrackGateSpec fsParseSpec_ = {};
  DriverProfile *fsDrvCopy_ = nullptr;
  char fsLineBuf_[640] = "";

  static inline void feedWdtIfSubscribed() {
    if (esp_task_wdt_status(nullptr) == ESP_OK) {
      esp_task_wdt_reset();
    }
  }

  void ensureCachedTrackPool() {
    if (!shapeMutex_) {
      shapeMutex_ = xSemaphoreCreateMutex();
    }
    if (!trackMutex_) {
      trackMutex_ = xSemaphoreCreateMutex();
    }
    if (!fsDrvCopy_) {
      fsDrvCopy_ = (DriverProfile *)ps_calloc(MAX_DRIVER_PROFILES,
                                              sizeof(DriverProfile));
      if (!fsDrvCopy_)
        fsDrvCopy_ =
            (DriverProfile *)calloc(MAX_DRIVER_PROFILES, sizeof(DriverProfile));
    }
    if (!tracks_) {
      tracks_ =
          (TrackListEntry *)ps_calloc(MAX_TRACK_LIST, sizeof(TrackListEntry));
      if (!tracks_)
        tracks_ =
            (TrackListEntry *)calloc(MAX_TRACK_LIST, sizeof(TrackListEntry));
    }
    if (!cachedTracks_) {
      cachedTracks_ =
          (TrackGateSpec *)ps_calloc(MAX_TRACK_LIST, sizeof(TrackGateSpec));
      if (!cachedTracks_) {
        cachedTracks_ =
            (TrackGateSpec *)calloc(MAX_TRACK_LIST, sizeof(TrackGateSpec));
      }
    }
    if (!activeShapePts_) {
      activeShapePts_ =
          (TrackShapePt *)ps_calloc(MAX_TRACK_SHAPE_PTS, sizeof(TrackShapePt));
      if (!activeShapePts_) {
        activeShapePts_ =
            (TrackShapePt *)calloc(MAX_TRACK_SHAPE_PTS, sizeof(TrackShapePt));
      }
    }
    if (!fsShapeBuf_) {
      fsShapeBuf_ =
          (TrackShapePt *)ps_calloc(MAX_TRACK_SHAPE_PTS, sizeof(TrackShapePt));
      if (!fsShapeBuf_) {
        fsShapeBuf_ =
            (TrackShapePt *)calloc(MAX_TRACK_SHAPE_PTS, sizeof(TrackShapePt));
      }
    }
    if (!activePitPts_) {
      activePitPts_ =
          (PitShapePt *)ps_calloc(MAX_PIT_SHAPE_PTS, sizeof(PitShapePt));
      if (!activePitPts_) {
        activePitPts_ =
            (PitShapePt *)calloc(MAX_PIT_SHAPE_PTS, sizeof(PitShapePt));
      }
    }
    if (!fsPitBuf_) {
      fsPitBuf_ =
          (PitShapePt *)ps_calloc(MAX_PIT_SHAPE_PTS, sizeof(PitShapePt));
      if (!fsPitBuf_) {
        fsPitBuf_ = (PitShapePt *)calloc(MAX_PIT_SHAPE_PTS, sizeof(PitShapePt));
      }
    }
    if (!persistedRefBlob_) {
      persistedRefBlob_ =
          (uint8_t *)ps_calloc(1, hud_pure::MAX_PERSISTED_REF_BYTES);
      if (!persistedRefBlob_) {
        persistedRefBlob_ =
            (uint8_t *)calloc(1, hud_pure::MAX_PERSISTED_REF_BYTES);
      }
    }
    if (!fsRefIoBuf_) {
      fsRefIoBuf_ =
          (uint8_t *)ps_calloc(1, hud_pure::MAX_PERSISTED_REF_BYTES);
      if (!fsRefIoBuf_) {
        fsRefIoBuf_ =
            (uint8_t *)calloc(1, hud_pure::MAX_PERSISTED_REF_BYTES);
      }
    }
  }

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

  static void ensureDefaultDriversLocked(HUDState &hs) {
    for (uint8_t i = 0; i < MAX_DRIVER_PROFILES; i++) {
      if (i == 0) {
        snprintf(hs.drivers[i].name, sizeof(hs.drivers[i].name), "JUAN");
        snprintf(hs.drivers[i].tag, sizeof(hs.drivers[i].tag), "JUA");
      } else {
        snprintf(hs.drivers[i].name, sizeof(hs.drivers[i].name), "DRIVER %u",
                 (unsigned)(i + 1));
        if (i < 9) {
          snprintf(hs.drivers[i].tag, sizeof(hs.drivers[i].tag), "DR%u",
                   (unsigned)((i + 1U) % 10U));
        } else {
          snprintf(hs.drivers[i].tag, sizeof(hs.drivers[i].tag), "D%02u",
                   (unsigned)((i + 1U) % 100U));
        }
      }
      hs.drivers[i].bestLapSec = 0.0f;
      for (int s = 0; s < 3; s++)
        hs.drivers[i].bestSec[s] = 0.0f;
      hs.drivers[i].stintCount = 1;
      hs.drivers[i].validLaps = 0;
      hs.drivers[i].stintLapNum = 1;
    }
  }

  static void syncDriverBestsToTrackStateLocked(HUDState &hs) {
    uint8_t idx = hs.activeDriverIdx % MAX_DRIVER_PROFILES;
    const DriverProfile &d = hs.drivers[idx];
    hs.track.bestLapSec = d.bestLapSec;
    for (int s = 0; s < 3; s++)
      hs.track.bestSec[s] = d.bestSec[s];
  }

  static void applyTrackSpecToStateLocked(const TrackGateSpec &spec,
                                          HUDState &hs) {
    snprintf(hs.activeTrackId, sizeof(hs.activeTrackId), "%s", spec.id);
    snprintf(hs.activeTrackName, sizeof(hs.activeTrackName), "%s", spec.name);
    hs.activeTrackLenKm = (spec.lengthKm > 0.05f) ? spec.lengthKm : 0.0f;
    hs.activeTrackTargetSec =
        (spec.targetLapSec > 1.0f) ? spec.targetLapSec : 0.0f;
    if (spec.isStage) {
      hs.stageIdx = 0;
      hs.freeStageType = TYPE_RALLY;
      if (spec.sf.valid) {
        hs.customGateValid[0] = true;
        hs.customLat[0] = 0.5 * (spec.sf.latA + spec.sf.latB);
        hs.customLon[0] = 0.5 * (spec.sf.lonA + spec.sf.lonB);
      }
      if (spec.fin.valid) {
        hs.customFinValid[0] = true;
        hs.customFinLat[0] = 0.5 * (spec.fin.latA + spec.fin.latB);
        hs.customFinLon[0] = 0.5 * (spec.fin.lonA + spec.fin.lonB);
        hs.freeGateSeparated = true;
      } else {
        hs.customFinValid[0] = false;
        hs.freeGateSeparated = false;
      }
    } else if (spec.isCustom) {
      hs.stageIdx = 0;
      hs.freeStageType = TYPE_TRACK;
      hs.freeGateSeparated = false;
      hs.customFinValid[0] = false;
      if (spec.sf.valid) {
        hs.customGateValid[0] = true;
        hs.customLat[0] = 0.5 * (spec.sf.latA + spec.sf.latB);
        hs.customLon[0] = 0.5 * (spec.sf.lonA + spec.sf.lonB);
      }
    } else if (spec.sf.valid) {
      hs.stageIdx = 0;
      hs.freeStageType = TYPE_TRACK;
      hs.freeGateSeparated = false;
    }
  }

  void loadNvs() {
    Preferences prefs;
    if (!prefs.begin("t4s3_drv", true))
      return;
    size_t len = prefs.getBytesLength("blob");
    bool loaded = false;
    if (len == sizeof(NvsDriverBlob)) {
      NvsDriverBlob *blob =
          (NvsDriverBlob *)ps_calloc(1, sizeof(NvsDriverBlob));
      if (!blob)
        blob = (NvsDriverBlob *)calloc(1, sizeof(NvsDriverBlob));
      if (blob) {
        prefs.getBytes("blob", blob, sizeof(NvsDriverBlob));
        if (blob->magic == 0x54344431UL && blob->version == 3) {
          S.activeDriverIdx = (blob->activeDriverIdx < MAX_DRIVER_PROFILES)
                                  ? blob->activeDriverIdx
                                  : 0;
          S.activeStintNum =
              (blob->activeStintNum > 0) ? blob->activeStintNum : 1;
          S.syncedLapsTotal = blob->syncedLapsTotal;
          sessionSeq_ = blob->sessionSeq;
          S.track.overallBestLapSec = (isfinite(blob->overallBestLapSec) &&
                                       blob->overallBestLapSec > 0.0f)
                                          ? blob->overallBestLapSec
                                          : 0.0f;
          for (int s = 0; s < 3; s++) {
            S.track.overallBestSec[s] = (isfinite(blob->overallBestSec[s]) &&
                                         blob->overallBestSec[s] > 0.0f)
                                            ? blob->overallBestSec[s]
                                            : 0.0f;
          }
          memcpy(S.track.overallBestTag, blob->overallBestTag, 4);
          S.track.overallBestTag[3] = '\0';
          blob->activeTrackId[sizeof(blob->activeTrackId) - 1] = '\0';
          snprintf(S.activeTrackId, sizeof(S.activeTrackId), "%s",
                   blob->activeTrackId);
          memcpy(S.drivers, blob->drivers, sizeof(S.drivers));
          loaded = true;
        }
        free(blob);
      }
    } else if (len == sizeof(NvsDriverBlobV2)) {
      NvsDriverBlobV2 *v2 =
          (NvsDriverBlobV2 *)ps_calloc(1, sizeof(NvsDriverBlobV2));
      if (!v2)
        v2 = (NvsDriverBlobV2 *)calloc(1, sizeof(NvsDriverBlobV2));
      if (v2) {
        prefs.getBytes("blob", v2, sizeof(NvsDriverBlobV2));
        if (v2->magic == 0x54344431UL && v2->version == 2) {
          ensureDefaultDriversLocked(S);
          S.activeDriverIdx = (v2->activeDriverIdx < LEGACY_DRIVER_PROFILES_V12)
                                  ? v2->activeDriverIdx
                                  : 0;
          S.activeStintNum = (v2->activeStintNum > 0) ? v2->activeStintNum : 1;
          S.syncedLapsTotal = v2->syncedLapsTotal;
          sessionSeq_ = v2->sessionSeq;
          S.track.overallBestLapSec =
              (isfinite(v2->overallBestLapSec) && v2->overallBestLapSec > 0.0f)
                  ? v2->overallBestLapSec
                  : 0.0f;
          for (int s = 0; s < 3; s++) {
            S.track.overallBestSec[s] = (isfinite(v2->overallBestSec[s]) &&
                                         v2->overallBestSec[s] > 0.0f)
                                            ? v2->overallBestSec[s]
                                            : 0.0f;
          }
          memcpy(S.track.overallBestTag, v2->overallBestTag, 4);
          S.track.overallBestTag[3] = '\0';
          v2->activeTrackId[sizeof(v2->activeTrackId) - 1] = '\0';
          snprintf(S.activeTrackId, sizeof(S.activeTrackId), "%s",
                   v2->activeTrackId);
          memcpy(S.drivers, v2->drivers,
                 LEGACY_DRIVER_PROFILES_V12 * sizeof(DriverProfile));
          saveNvsDirty_.store(true, std::memory_order_release);
          loaded = true;
        }
        free(v2);
      }
    } else if (len == sizeof(NvsDriverBlobV1)) {
      NvsDriverBlobV1 *v1 =
          (NvsDriverBlobV1 *)ps_calloc(1, sizeof(NvsDriverBlobV1));
      if (!v1)
        v1 = (NvsDriverBlobV1 *)calloc(1, sizeof(NvsDriverBlobV1));
      if (v1) {
        prefs.getBytes("blob", v1, sizeof(NvsDriverBlobV1));
        if (v1->magic == 0x54344431UL && v1->version == 1) {
          ensureDefaultDriversLocked(S);
          S.activeDriverIdx = (v1->activeDriverIdx < LEGACY_DRIVER_PROFILES_V12)
                                  ? v1->activeDriverIdx
                                  : 0;
          S.activeStintNum = (v1->activeStintNum > 0) ? v1->activeStintNum : 1;
          S.syncedLapsTotal = v1->syncedLapsTotal;
          sessionSeq_ = v1->sessionSeq;
          S.track.overallBestLapSec =
              (isfinite(v1->overallBestLapSec) && v1->overallBestLapSec > 0.0f)
                  ? v1->overallBestLapSec
                  : 0.0f;
          for (int s = 0; s < 3; s++) {
            S.track.overallBestSec[s] = (isfinite(v1->overallBestSec[s]) &&
                                         v1->overallBestSec[s] > 0.0f)
                                            ? v1->overallBestSec[s]
                                            : 0.0f;
          }
          memcpy(S.track.overallBestTag, v1->overallBestTag, 4);
          S.track.overallBestTag[3] = '\0';
          v1->activeTrackId[sizeof(v1->activeTrackId) - 1] = '\0';
          snprintf(S.activeTrackId, sizeof(S.activeTrackId), "%s",
                   v1->activeTrackId);
          for (uint8_t i = 0; i < LEGACY_DRIVER_PROFILES_V12; i++) {
            memcpy(S.drivers[i].name, v1->drivers[i].name,
                   sizeof(S.drivers[i].name));
            memcpy(S.drivers[i].tag, v1->drivers[i].tag,
                   sizeof(S.drivers[i].tag));
            S.drivers[i].bestLapSec = v1->drivers[i].bestLapSec;
            for (int s = 0; s < 3; s++)
              S.drivers[i].bestSec[s] = v1->drivers[i].bestSec[s];
            S.drivers[i].stintCount = v1->drivers[i].stintCount;
            S.drivers[i].validLaps = v1->drivers[i].validLaps;
            S.drivers[i].stintLapNum = 1;
          }
          saveNvsDirty_.store(true, std::memory_order_release);
          loaded = true;
        }
        free(v1);
      }
    }
    if (loaded) {
      for (uint8_t i = 0; i < MAX_DRIVER_PROFILES; i++) {
        S.drivers[i].name[15] = '\0';
        S.drivers[i].tag[3] = '\0';
        char rawN[16], rawT[4];
        memcpy(rawN, S.drivers[i].name, sizeof(rawN));
        memcpy(rawT, S.drivers[i].tag, sizeof(rawT));
        hud_pure::sanitizeDriverName(rawN, S.drivers[i].name,
                                     sizeof(S.drivers[i].name), i);
        hud_pure::sanitizeDriverTag(rawT, S.drivers[i].name, S.drivers[i].tag,
                                    sizeof(S.drivers[i].tag));
        if (!isfinite(S.drivers[i].bestLapSec) ||
            S.drivers[i].bestLapSec < 0.0f ||
            S.drivers[i].bestLapSec > 86400.0f) {
          S.drivers[i].bestLapSec = 0.0f;
        }
        for (int s = 0; s < 3; s++) {
          if (!isfinite(S.drivers[i].bestSec[s]) ||
              S.drivers[i].bestSec[s] < 0.0f ||
              S.drivers[i].bestSec[s] > 86400.0f) {
            S.drivers[i].bestSec[s] = 0.0f;
          }
        }
        if (S.drivers[i].stintCount == 0)
          S.drivers[i].stintCount = 1;
        S.drivers[i].stintLapNum =
            (uint16_t)constrain((int)S.drivers[i].stintLapNum, 1, 255);
      }
      S.lapNum = (uint8_t)constrain(
          (int)S.drivers[S.activeDriverIdx].stintLapNum, 1, 255);
    }
    prefs.end();
  }

  static void ensureDirsLocked() {
    if (!LittleFS.exists("/logs"))
      LittleFS.mkdir("/logs");
    if (!LittleFS.exists("/queue"))
      LittleFS.mkdir("/queue");
    if (!LittleFS.exists("/tracks"))
      LittleFS.mkdir("/tracks");
    if (!LittleFS.exists("/lang"))
      LittleFS.mkdir("/lang");
    if (!LittleFS.exists("/recce"))
      LittleFS.mkdir("/recce");
    if (!LittleFS.exists("/refs"))
      LittleFS.mkdir("/refs");
  }

  void loadDriversFromLittleFsIfMissingOrTaggedLocked() {
    hudLittleFsRecoverTmpIfDestMissingLocked("/drivers.json");
    if (!LittleFS.exists("/drivers.json")) {
      saveDriversJsonLocked(S.drivers, S.activeDriverIdx, S.activeStintNum);
      return;
    }
    // Only apply /drivers.json if NVS still has zero valid laps across all
    // drivers (fresh seed or portal edit)
    Preferences prefs;
    bool hasNvsBlob = false;
    if (prefs.begin("t4s3_drv", true)) {
      size_t nvsLen = prefs.getBytesLength("blob");
      hasNvsBlob = (nvsLen == sizeof(NvsDriverBlob) ||
                    nvsLen == sizeof(NvsDriverBlobV2) ||
                    nvsLen == sizeof(NvsDriverBlobV1));
      prefs.end();
    }
    if (hasNvsBlob)
      return;

    File f = hudLittleFsOpenReadWithTmpFallbackLocked("/drivers.json");
    if (!f || f.size() <= 2 || f.size() > 8192) {
      if (f)
        f.close();
      return;
    }
    size_t sz = (size_t)f.size();
    char *buf = (char *)ps_malloc(sz + 1);
    if (!buf)
      buf = (char *)malloc(sz + 1);
    if (!buf) {
      f.close();
      return;
    }
    size_t rd = f.readBytes(buf, sz);
    f.close();
    buf[rd] = '\0';

    // Parse {"drivers":[ {"name":"...","tag":"..."}, ... ]}
    size_t rem = 0;
    const char *arr =
        hud_pure::json_detail::findKeyValInSpan(buf, rd, "drivers", rem);
    if (arr && rem > 2 && arr[0] == '[') {
      size_t pos = 1;
      uint8_t idx = 0;
      while (pos < rem && idx < MAX_DRIVER_PROFILES) {
        hud_pure::json_detail::skipWs(arr, rem, pos);
        if (pos >= rem || arr[pos] == ']')
          break;
        if (arr[pos] == ',') {
          pos++;
          continue;
        }
        if (arr[pos] == '{') {
          size_t endPos = hud_pure::json_detail::skipValue(arr, rem, pos);
          if (endPos > pos) {
            char n[16], t[8];
            if (hud_pure::jsonGetStringSpan(arr + pos, endPos - pos, "name", n,
                                            sizeof(n)) &&
                n[0]) {
              hud_pure::sanitizeDriverName(n, S.drivers[idx].name,
                                           sizeof(S.drivers[idx].name), idx);
            }
            if (hud_pure::jsonGetStringSpan(arr + pos, endPos - pos, "tag", t,
                                            sizeof(t)) &&
                t[0]) {
              hud_pure::sanitizeDriverTag(t, S.drivers[idx].name,
                                          S.drivers[idx].tag,
                                          sizeof(S.drivers[idx].tag));
            }
            idx++;
          }
          pos = (endPos > pos) ? endPos : (pos + 1);
        } else {
          size_t nextPos = hud_pure::json_detail::skipValue(arr, rem, pos);
          pos = (nextPos > pos) ? nextPos : (pos + 1);
        }
      }
    }
    free(buf);
  }

  static bool parseGateObjectSpan(const char *obj, size_t len,
                                  hud_pure::GateLine2D &outGate,
                                  float *outTargetSec = nullptr) {
    outGate = {};
    double lat1 = 0, lon1 = 0, lat2 = 0, lon2 = 0;
    double lat = 0, lon = 0, hdg = 0, hw = 14.0, tgt = 0.0;
    bool hasTarget = false;
    if (outTargetSec &&
        hud_pure::jsonGetDoubleSpan(obj, len, "target_sec", tgt) && tgt > 0.0) {
      *outTargetSec = (float)tgt;
      hasTarget = true;
    }
    bool hasSeg = hud_pure::jsonGetDoubleSpan(obj, len, "lat1", lat1) &&
                  hud_pure::jsonGetDoubleSpan(obj, len, "lon1", lon1) &&
                  hud_pure::jsonGetDoubleSpan(obj, len, "lat2", lat2) &&
                  hud_pure::jsonGetDoubleSpan(obj, len, "lon2", lon2);
    bool hasHeading = hud_pure::jsonGetDoubleSpan(obj, len, "heading", hdg);
    if (hasSeg) {
      if (hud_pure::isNullIslandCoord(lat1, lon1) ||
          hud_pure::isNullIslandCoord(lat2, lon2)) {
        outGate.valid = false;
        return hasTarget;
      }
      outGate.latA = lat1;
      outGate.lonA = lon1;
      outGate.latB = lat2;
      outGate.lonB = lon2;
      outGate.headingDeg = (float)hdg;
      outGate.hasHeading = hasHeading;
      outGate.valid = true;
      return true;
    }
    if (hud_pure::jsonGetDoubleSpan(obj, len, "lat", lat) &&
        hud_pure::jsonGetDoubleSpan(obj, len, "lon", lon)) {
      if (hud_pure::isNullIslandCoord(lat, lon)) {
        outGate.valid = false;
        return hasTarget;
      }
      hud_pure::jsonGetDoubleSpan(obj, len, "half_width_m", hw);
      outGate =
          hud_pure::makePerpGateFromPoint(lat, lon, (float)hdg, (float)hw);
      outGate.hasHeading = hasHeading;
      return true;
    }
    return hasTarget;
  }

  static bool parseTrackOpenFileLocked(File &f, TrackGateSpec &outSpec) {
    if (!f)
      return false;
    size_t sz = (size_t)f.size();
    if (sz <= 2 || sz > 65536) {
      return false;
    }
    char *buf = (char *)ps_malloc(sz + 1);
    if (!buf)
      buf = (char *)malloc(sz + 1);
    if (!buf)
      return false;
    size_t rd = f.readBytes(buf, sz);
    buf[rd] = '\0';

    outSpec = {};
    TrackGateSpec &spec = outSpec;

    auto decodeStr = [](const char *val, size_t vLen, char *out,
                        size_t outSz) -> bool {
      if (!val || vLen < 2 || val[0] != '"' || !out || outSz == 0)
        return false;
      out[0] = '\0';
      size_t p = 1, oi = 0;
      while (p < vLen) {
        char c = val[p++];
        if (c == '\\' && p < vLen) {
          char esc = val[p++];
          char decoded = esc;
          if (esc == 'n')
            decoded = '\n';
          else if (esc == 'r')
            decoded = '\r';
          else if (esc == 't')
            decoded = '\t';
          if (oi + 1 < outSz)
            out[oi++] = decoded;
          continue;
        }
        if (c == '"') {
          out[oi] = '\0';
          return true;
        }
        if (oi + 1 < outSz)
          out[oi++] = c;
      }
      out[oi] = '\0';
      return oi > 0;
    };
    auto decodeNum = [](const char *val, size_t vLen, double &outV) -> bool {
      if (!val || vLen == 0 || val[0] == '"')
        return false;
      char nb[40];
      size_t n = min<size_t>(vLen, sizeof(nb) - 1);
      memcpy(nb, val, n);
      nb[n] = '\0';
      char *ep = nullptr;
      double v = strtod(nb, &ep);
      if (!ep || ep == nb || !isfinite(v))
        return false;
      outV = v;
      return true;
    };

    bool gotOff = false;
    bool gotWidth = false;
    double offM = 0.0;
    double widthM = 0.0;
    bool isCustBool = false;

    size_t pos = 0;
    hud_pure::json_detail::skipWs(buf, rd, pos);
    if (pos < rd && buf[pos] == '{') {
      pos++;
      while (pos < rd) {
        hud_pure::json_detail::skipWs(buf, rd, pos);
        if (pos >= rd || buf[pos] == '}')
          break;
        if (buf[pos] == ',') {
          pos++;
          continue;
        }
        if (buf[pos] != '"') {
          size_t np = hud_pure::json_detail::skipValue(buf, rd, pos);
          pos = (np > pos) ? np : (pos + 1);
          continue;
        }
        const size_t kStart = pos + 1;
        const size_t kEnd = hud_pure::json_detail::skipValue(buf, rd, pos);
        if (kEnd <= kStart + 1 || kEnd > rd)
          break;
        const char *keyPtr = buf + kStart;
        const size_t keyLen = (kEnd - 1) - kStart;
        pos = kEnd;
        hud_pure::json_detail::skipWs(buf, rd, pos);
        if (pos >= rd || buf[pos] != ':')
          break;
        pos++;
        hud_pure::json_detail::skipWs(buf, rd, pos);
        const size_t valStart = pos;
        const size_t valEnd = hud_pure::json_detail::skipValue(buf, rd, pos);
        if (valEnd <= valStart || valEnd > rd)
          break;
        const char *val = buf + valStart;
        const size_t vLen = valEnd - valStart;
        pos = valEnd;

        auto keyEq = [&](const char *lit, size_t litLen) -> bool {
          return keyLen == litLen && memcmp(keyPtr, lit, litLen) == 0;
        };

        if (keyEq("id", 2)) {
          decodeStr(val, vLen, spec.id, sizeof(spec.id));
        } else if (keyEq("name", 4)) {
          decodeStr(val, vLen, spec.name, sizeof(spec.name));
        } else if (keyEq("group", 5)) {
          decodeStr(val, vLen, spec.group, sizeof(spec.group));
        } else if (keyEq("layout", 6)) {
          decodeStr(val, vLen, spec.layout, sizeof(spec.layout));
        } else if (keyEq("length_km", 9)) {
          double lenKm = 0.0;
          if (decodeNum(val, vLen, lenKm) && lenKm > 0.05)
            spec.lengthKm = (float)lenKm;
        } else if (keyEq("off_track_m", 11)) {
          double v = 0.0;
          if (decodeNum(val, vLen, v) && v >= 6.0 && v <= 60.0) {
            offM = v;
            gotOff = true;
          }
        } else if (keyEq("width_m", 7)) {
          double v = 0.0;
          if (decodeNum(val, vLen, v) && v >= 4.0 && v <= 45.0) {
            widthM = v;
            gotWidth = true;
          }
        } else if (keyEq("target_lap_sec", 14)) {
          double tgtLap = 0.0;
          if (decodeNum(val, vLen, tgtLap) && tgtLap > 0.0)
            spec.targetLapSec = (float)tgtLap;
        } else if (keyEq("series", 6)) {
          char serBuf[40] = "";
          if (decodeStr(val, vLen, serBuf, sizeof(serBuf))) {
            for (size_t i = 0; serBuf[i]; i++)
              serBuf[i] = (char)toupper((unsigned char)serBuf[i]);
            if (strstr(serBuf, "SPAIN") || strstr(serBuf, "ESP"))
              spec.seriesMask |= TRACK_CAT_SPAIN;
            if (strstr(serBuf, "FIA") || strstr(serBuf, "F1"))
              spec.seriesMask |= TRACK_CAT_FIA;
            if (strstr(serBuf, "IMSA"))
              spec.seriesMask |= TRACK_CAT_IMSA;
            if (strstr(serBuf, "WEC"))
              spec.seriesMask |= TRACK_CAT_WEC;
            if (strstr(serBuf, "CUSTOM") || strstr(serBuf, "PERS"))
              spec.seriesMask |= TRACK_CAT_CUSTOM;
          }
        } else if (keyEq("type", 4)) {
          char typeBuf[16] = "";
          if (decodeStr(val, vLen, typeBuf, sizeof(typeBuf)) &&
              strcasecmp(typeBuf, "stage") == 0) {
            spec.isStage = true;
          }
        } else if (keyEq("custom", 6)) {
          if (vLen >= 4 && memcmp(val, "true", 4) == 0)
            isCustBool = true;
        } else if (keyEq("sf", 2) && val[0] == '{') {
          parseGateObjectSpan(val, vLen, spec.sf);
        } else if (keyEq("fin", 3) && val[0] == '{') {
          parseGateObjectSpan(val, vLen, spec.fin);
        } else if (keyEq("pit_speed_kph", 13)) {
          double pitSpd = 0.0;
          if (decodeNum(val, vLen, pitSpd) && pitSpd >= 20.0 && pitSpd <= 120.0)
            spec.pitSpeedKph = (uint8_t)lround(pitSpd);
        } else if (keyEq("pit_width_m", 11)) {
          double pitW = 0.0;
          if (decodeNum(val, vLen, pitW) && pitW >= 3.0 && pitW <= 24.0)
            spec.pitWidthM = (float)pitW;
        } else if (keyEq("pit_in", 6) && val[0] == '{') {
          parseGateObjectSpan(val, vLen, spec.pitIn);
        } else if (keyEq("pit_out", 7) && val[0] == '{') {
          parseGateObjectSpan(val, vLen, spec.pitOut);
        } else if (keyEq("sectors", 7) && vLen > 2 && val[0] == '[') {
          size_t sp = 1;
          while (sp < vLen && spec.sectorCount < 3) {
            hud_pure::json_detail::skipWs(val, vLen, sp);
            if (sp >= vLen || val[sp] == ']')
              break;
            if (val[sp] == ',') {
              sp++;
              continue;
            }
            if (val[sp] == '{') {
              size_t endPos = hud_pure::json_detail::skipValue(val, vLen, sp);
              if (endPos > sp) {
                hud_pure::GateLine2D sg = {};
                float st = 0.0f;
                if (parseGateObjectSpan(val + sp, endPos - sp, sg, &st)) {
                  spec.sectors[spec.sectorCount] = sg;
                  spec.sectorTargetSec[spec.sectorCount] = st;
                  if (sg.valid)
                    spec.validGpsSectorCount++;
                  spec.sectorCount++;
                }
              }
              sp = (endPos > sp) ? endPos : (sp + 1);
            } else {
              size_t nextPos = hud_pure::json_detail::skipValue(val, vLen, sp);
              sp = (nextPos > sp) ? nextPos : (sp + 1);
            }
          }
        }
      }
    }

    if (!spec.name[0]) {
      snprintf(spec.name, sizeof(spec.name), "%s",
               spec.id[0] ? spec.id : "TRACK");
    }
    if (spec.id[0] == '\0') {
      hud_pure::sanitizeFileSlug(spec.name, spec.id, sizeof(spec.id), 16);
    }
    if (gotOff) {
      spec.offTrackM = (float)offM;
    }
    if (gotWidth) {
      spec.defaultHalfWidthM = constrain((float)widthM * 0.5f, 3.0f, 22.0f);
      if (!gotOff) {
        spec.offTrackM = fmaxf(10.0f, spec.defaultHalfWidthM + 3.0f);
      }
    } else if (gotOff) {
      spec.defaultHalfWidthM = constrain(spec.offTrackM - 2.0f, 4.0f, 18.0f);
    }
    if (isCustBool || (spec.seriesMask & TRACK_CAT_CUSTOM) != 0 ||
        strncmp(spec.id, "CUST", 4) == 0 ||
        (spec.seriesMask == 0 && strcmp(spec.id, "FREE") != 0)) {
      spec.isCustom = true;
      spec.seriesMask |= TRACK_CAT_CUSTOM;
    }
    free(buf);
    if (spec.name[0] == '\0') {
      outSpec = {};
      return false;
    }
    return true;
  }

  static bool parseTrackFileLocked(const char *path, TrackGateSpec &outSpec) {
    if (!path)
      return false;
    File f = hudLittleFsOpenReadWithTmpFallbackLocked(path);
    if (!f)
      return false;
    bool ok = parseTrackOpenFileLocked(f, outSpec);
    f.close();
    return ok;
  }

  static uint16_t parseTrackPathFromJsonSpan(const char *buf, size_t len,
                                             TrackShapePt *outPts,
                                             uint16_t maxPts) {
    if (!buf || len < 8 || !outPts || maxPts == 0)
      return 0;
    size_t rem = 0;
    const char *arr =
        hud_pure::json_detail::findKeyValInSpan(buf, len, "path", rem);
    if (!arr || rem < 4 || arr[0] != '[')
      return 0;

    // Pass 1: count coordinate tuples so >maxPts paths are evenly decimated
    // across 0..100% (preserving endpoints) instead of overwriting the last slot
    uint32_t totalTuples = 0;
    {
      size_t p1 = 1;
      while (p1 < rem) {
        hud_pure::json_detail::skipWs(arr, rem, p1);
        if (p1 >= rem || arr[p1] == ']')
          break;
        if (arr[p1] == ',') {
          p1++;
          continue;
        }
        if (arr[p1] == '[')
          totalTuples++;
        size_t ep = hud_pure::json_detail::skipValue(arr, rem, p1);
        p1 = (ep > p1) ? ep : (p1 + 1);
      }
    }
    if (totalTuples == 0)
      return 0;

    size_t pos = 1;
    uint16_t count = 0;
    uint32_t seenIdx = 0;
    uint32_t nextWantIdx = 0;
    const bool decimate = (totalTuples > (uint32_t)maxPts && maxPts >= 2);

    while (pos < rem) {
      hud_pure::json_detail::skipWs(arr, rem, pos);
      if (pos >= rem || arr[pos] == ']')
        break;
      if (arr[pos] == ',') {
        pos++;
        continue;
      }
      if (arr[pos] == '[') {
        size_t endPos = hud_pure::json_detail::skipValue(arr, rem, pos);
        const uint32_t curIdx = seenIdx++;
        if (decimate && curIdx < nextWantIdx && curIdx + 1U < totalTuples) {
          pos = (endPos > pos) ? endPos : (pos + 1);
          continue;
        }
        size_t p = pos + 1;
        size_t pLim = (endPos > pos && endPos <= rem) ? endPos : rem;
        hud_pure::json_detail::skipWs(arr, pLim, p);
        auto parseBoundedDouble = [](const char *base, size_t &posIo,
                                     size_t lim, double &outV) -> bool {
          if (posIo >= lim)
            return false;
          char numBuf[40];
          size_t n = min<size_t>(sizeof(numBuf) - 1, lim - posIo);
          memcpy(numBuf, base + posIo, n);
          numBuf[n] = '\0';
          char *ep = nullptr;
          double v = strtod(numBuf, &ep);
          if (!ep || ep == numBuf || !isfinite(v))
            return false;
          posIo += (size_t)(ep - numBuf);
          outV = v;
          return true;
        };
        if (p < pLim) {
          double lat = 0.0;
          if (parseBoundedDouble(arr, p, pLim, lat)) {
            hud_pure::json_detail::skipWs(arr, pLim, p);
            if (p < pLim && arr[p] == ',') {
              p++;
              hud_pure::json_detail::skipWs(arr, pLim, p);
              double lon = 0.0;
              if (parseBoundedDouble(arr, p, pLim, lon) &&
                  !hud_pure::isNullIslandCoord(lat, lon) && lat >= -90.0 &&
                  lat <= 90.0 && lon >= -180.0 && lon <= 180.0) {
                uint8_t wlDm = 0;
                uint8_t wrDm = 0;
                hud_pure::json_detail::skipWs(arr, pLim, p);
                if (p < pLim && arr[p] == ',') {
                  p++;
                  hud_pure::json_detail::skipWs(arr, pLim, p);
                  double wl = 0.0;
                  if (parseBoundedDouble(arr, p, pLim, wl)) {
                    if (wl >= 0.5 && wl <= 25.5) {
                      wlDm = (uint8_t)lround(wl * 10.0);
                    }
                    hud_pure::json_detail::skipWs(arr, pLim, p);
                    if (p < pLim && arr[p] == ',') {
                      p++;
                      hud_pure::json_detail::skipWs(arr, pLim, p);
                      double wr = 0.0;
                      if (parseBoundedDouble(arr, p, pLim, wr) && wr >= 0.5 &&
                          wr <= 25.5) {
                        wrDm = (uint8_t)lround(wr * 10.0);
                      }
                    }
                  }
                }
                const uint16_t dstIdx =
                    (count < maxPts) ? count++ : (uint16_t)(maxPts - 1);
                outPts[dstIdx].lat = (float)lat;
                outPts[dstIdx].lon = (float)lon;
                outPts[dstIdx].halfLeftDm = wlDm;
                outPts[dstIdx].halfRightDm = wrDm;
                outPts[dstIdx].flags = 0;
                if (decimate) {
                  nextWantIdx =
                      (uint32_t)(((uint64_t)count * (uint64_t)(totalTuples - 1U)) /
                                 (uint64_t)(maxPts - 1U));
                }
              }
            }
          }
        }
        pos = (endPos > pos) ? endPos : (pos + 1);
      } else {
        size_t nextPos = hud_pure::json_detail::skipValue(arr, rem, pos);
        pos = (nextPos > pos) ? nextPos : (pos + 1);
      }
    }
    return count;
  }

  static uint16_t parseTrackPitPathFromJsonSpan(const char *buf, size_t len,
                                                PitShapePt *outPts,
                                                uint16_t maxPts) {
    if (!buf || len < 8 || !outPts || maxPts == 0)
      return 0;
    size_t rem = 0;
    const char *arr =
        hud_pure::json_detail::findKeyValInSpan(buf, len, "pit_path", rem);
    if (!arr || rem < 4 || arr[0] != '[')
      return 0;

    size_t pos = 1;
    uint16_t count = 0;
    while (pos < rem && count < maxPts) {
      hud_pure::json_detail::skipWs(arr, rem, pos);
      if (pos >= rem || arr[pos] == ']')
        break;
      if (arr[pos] == ',') {
        pos++;
        continue;
      }
      if (arr[pos] == '[') {
        size_t endPos = hud_pure::json_detail::skipValue(arr, rem, pos);
        size_t p = pos + 1;
        size_t pLim = (endPos > pos && endPos <= rem) ? endPos : rem;
        hud_pure::json_detail::skipWs(arr, pLim, p);
        auto parseBoundedDoublePit = [](const char *base, size_t &posIo,
                                        size_t lim, double &outV) -> bool {
          if (posIo >= lim)
            return false;
          char numBuf[40];
          size_t n = min<size_t>(sizeof(numBuf) - 1, lim - posIo);
          memcpy(numBuf, base + posIo, n);
          numBuf[n] = '\0';
          char *ep = nullptr;
          double v = strtod(numBuf, &ep);
          if (!ep || ep == numBuf || !isfinite(v))
            return false;
          posIo += (size_t)(ep - numBuf);
          outV = v;
          return true;
        };
        if (p < pLim) {
          double lat = 0.0;
          if (parseBoundedDoublePit(arr, p, pLim, lat)) {
            hud_pure::json_detail::skipWs(arr, pLim, p);
            if (p < pLim && arr[p] == ',') {
              p++;
              hud_pure::json_detail::skipWs(arr, pLim, p);
              double lon = 0.0;
              if (parseBoundedDoublePit(arr, p, pLim, lon) &&
                  !hud_pure::isNullIslandCoord(lat, lon) && lat >= -90.0 &&
                  lat <= 90.0 && lon >= -180.0 && lon <= 180.0) {
                outPts[count].lat = (float)lat;
                outPts[count].lon = (float)lon;
                count++;
              }
            }
          }
        }
        pos = (endPos > pos) ? endPos : (pos + 1);
      } else {
        size_t nextPos = hud_pure::json_detail::skipValue(arr, rem, pos);
        pos = (nextPos > pos) ? nextPos : (pos + 1);
      }
    }
    return count;
  }

  void loadPersistedTrackRefFromDiskLocked(const char *trackId,
                                           bool reverseDir) {
    ensureCachedTrackPool();
    if (!persistedRefBlob_ || !fsRefIoBuf_ || !shapeMutex_)
      return;
    // Do not wipe an unsaved freshly-staged reference for the exact same track
    if (saveTrackRefDirty_.load(std::memory_order_acquire) &&
        xSemaphoreTake(shapeMutex_, pdMS_TO_TICKS(25)) == pdTRUE) {
      const bool keepUnsaved =
          (persistedRefLen_ > 0U && trackId &&
           strcmp(persistedRefTrackId_, trackId) == 0 &&
           persistedRefRevDir_ == reverseDir);
      xSemaphoreGive(shapeMutex_);
      if (keepUnsaved)
        return;
    }

    size_t gotLen = 0U;
    float gotBestSec = 0.0f;
    char refPath[48] = "";
    if (trackId && trackId[0] &&
        buildTrackRefFilePath(trackId, reverseDir, refPath, sizeof(refPath))) {
      hudLittleFsRecoverTmpIfDestMissingLocked(refPath);
      if (LittleFS.exists(refPath)) {
        File rf = LittleFS.open(refPath, FILE_READ);
        if (rf && !rf.isDirectory()) {
          const size_t sz = (size_t)rf.size();
          if (sz >= sizeof(hud_pure::PersistedTrackRefHdr) +
                        2U * sizeof(hud_pure::PersistedTrackRefRec) &&
              sz <= hud_pure::MAX_PERSISTED_REF_BYTES) {
            const size_t rd = rf.readBytes((char *)fsRefIoBuf_, sz);
            if (rd == sz) {
              hud_pure::PersistedTrackRefHdr hdr = {};
              memcpy(&hdr, fsRefIoBuf_, sizeof(hdr));
              if (hdr.magic[0] == 'T' && hdr.magic[1] == 'R' &&
                  hdr.magic[2] == 'F' && hdr.magic[3] == '1' &&
                  hdr.version == 1U &&
                  ((hdr.reverseDir != 0U) == reverseDir) &&
                  std::isfinite(hdr.lapTimeSec) && hdr.lapTimeSec >= 2.0f) {
                uint32_t crc = 0xFFFFFFFFUL;
                crc = hud_pure::crc32UpdateBytes(crc, fsRefIoBuf_, 16U);
                crc = hud_pure::crc32UpdateBytes(
                    crc, fsRefIoBuf_ + sizeof(hud_pure::PersistedTrackRefHdr),
                    sz - sizeof(hud_pure::PersistedTrackRefHdr));
                if ((crc ^ 0xFFFFFFFFUL) == hdr.crc32) {
                  gotLen = sz;
                  gotBestSec = hdr.lapTimeSec;
                }
              }
            }
          }
        }
        if (rf)
          rf.close();
      }
    }

    if (xSemaphoreTake(shapeMutex_, pdMS_TO_TICKS(30)) == pdTRUE) {
      if (gotLen > 0U && trackId) {
        memcpy(persistedRefBlob_, fsRefIoBuf_, gotLen);
        persistedRefLen_ = gotLen;
        persistedRefBestSec_ = gotBestSec;
        snprintf(persistedRefTrackId_, sizeof(persistedRefTrackId_), "%s",
                 trackId);
        persistedRefRevDir_ = reverseDir;
      } else {
        persistedRefLen_ = 0U;
        persistedRefBestSec_ = 0.0f;
        if (trackId) {
          snprintf(persistedRefTrackId_, sizeof(persistedRefTrackId_), "%s",
                   trackId);
        } else {
          persistedRefTrackId_[0] = '\0';
        }
        persistedRefRevDir_ = reverseDir;
      }
      xSemaphoreGive(shapeMutex_);
    }
  }

  void loadActiveTrackShapeFromFileLocked(const char *path,
                                          const char *trackId) {
    ensureCachedTrackPool();
    loadPersistedTrackRefFromDiskLocked(trackId, S.trackReverseDir);
    if (!path || !path[0] || !fsShapeBuf_) {
      clearActiveTrackShape(trackId);
      return;
    }
    File f = hudLittleFsOpenReadWithTmpFallbackLocked(path);
    if (!f) {
      clearActiveTrackShape(trackId);
      return;
    }
    size_t sz = (size_t)f.size();
    if (sz <= 2 || sz > 65536) {
      f.close();
      clearActiveTrackShape(trackId);
      return;
    }
    char *buf = (char *)ps_malloc(sz + 1);
    if (!buf)
      buf = (char *)malloc(sz + 1);
    if (!buf) {
      f.close();
      clearActiveTrackShape(trackId);
      return;
    }
    size_t rd = f.readBytes(buf, sz);
    f.close();
    buf[rd] = '\0';
    uint16_t n =
        parseTrackPathFromJsonSpan(buf, rd, fsShapeBuf_, MAX_TRACK_SHAPE_PTS);
    uint16_t pitN = fsPitBuf_ ? parseTrackPitPathFromJsonSpan(
                                    buf, rd, fsPitBuf_, MAX_PIT_SHAPE_PTS)
                              : 0;
    free(buf);
    setActiveTrackShape(trackId, fsShapeBuf_, n, fsPitBuf_, pitN);
  }

  void scanTracksLocked() {
    ensureCachedTrackPool();
    TrackListEntry *tmpList =
        (TrackListEntry *)ps_calloc(MAX_TRACK_LIST, sizeof(TrackListEntry));
    if (!tmpList)
      tmpList =
          (TrackListEntry *)calloc(MAX_TRACK_LIST, sizeof(TrackListEntry));
    if (!tmpList)
      return;
    TrackGateSpec *tmpSpecs =
        (TrackGateSpec *)ps_calloc(MAX_TRACK_LIST, sizeof(TrackGateSpec));
    if (!tmpSpecs)
      tmpSpecs = (TrackGateSpec *)calloc(MAX_TRACK_LIST, sizeof(TrackGateSpec));

    uint8_t tmpCount = 0;
    hudLittleFsRecoverDirTmpSuffixLocked("/tracks", ".json");
    File dir = LittleFS.open("/tracks");
    if (dir && dir.isDirectory()) {
      File f = dir.openNextFile();
      while (f && tmpCount < MAX_TRACK_LIST) {
        feedWdtIfSubscribed();
        vTaskDelay(1);
        if (!f.isDirectory()) {
          const char *nm = f.name();
          const size_t nmLen = nm ? strlen(nm) : 0U;
          if (nmLen > 5U && strcasecmp(nm + nmLen - 5U, ".json") == 0) {
            char fullPath[48];
            if (nm[0] == '/')
              snprintf(fullPath, sizeof(fullPath), "%s", nm);
            else
              snprintf(fullPath, sizeof(fullPath), "/tracks/%s", nm);
            fsParseSpec_ = {};
            if (parseTrackOpenFileLocked(f, fsParseSpec_)) {
              uint8_t idx = tmpCount++;
              TrackListEntry &e = tmpList[idx];
              snprintf(e.path, sizeof(e.path), "%s", fullPath);
              snprintf(e.id, sizeof(e.id), "%s", fsParseSpec_.id);
              snprintf(e.name, sizeof(e.name), "%s", fsParseSpec_.name);
              snprintf(e.group, sizeof(e.group), "%s", fsParseSpec_.group);
              snprintf(e.layout, sizeof(e.layout), "%s", fsParseSpec_.layout);
              e.lengthKm = fsParseSpec_.lengthKm;
              e.sectorCount = fsParseSpec_.sectorCount;
              e.seriesMask = fsParseSpec_.seriesMask;
              e.isCustom = fsParseSpec_.isCustom;
              e.isStage = fsParseSpec_.isStage;
              if (tmpSpecs) {
                tmpSpecs[idx] = fsParseSpec_;
              }
            }
          }
        }
        f.close();
        f = dir.openNextFile();
      }
      if (f)
        f.close();
      dir.close();
    } else if (dir) {
      dir.close();
    }
    feedWdtIfSubscribed();

    // Sort deterministically inside staging arrays: FREE first, CUSTOM second,
    // then alphabetical by name
    auto trackRank = [](const TrackListEntry &e) -> int {
      if (strcmp(e.id, "FREE") == 0)
        return 0;
      if (e.isCustom || strncmp(e.id, "CUST", 4) == 0)
        return 1;
      return 2;
    };
    for (uint8_t i = 1; i < tmpCount; i++) {
      TrackListEntry keyE = tmpList[i];
      if (tmpSpecs)
        fsParseSpec_ = tmpSpecs[i];
      int keyR = trackRank(keyE);
      int j = (int)i - 1;
      while (j >= 0) {
        int rj = trackRank(tmpList[j]);
        bool swapNeed = (rj > keyR) ||
                        (rj == keyR && strcmp(tmpList[j].name, keyE.name) > 0);
        if (!swapNeed)
          break;
        tmpList[j + 1] = tmpList[j];
        if (tmpSpecs)
          tmpSpecs[j + 1] = tmpSpecs[j];
        j--;
      }
      tmpList[j + 1] = keyE;
      if (tmpSpecs)
        tmpSpecs[j + 1] = fsParseSpec_;
    }

    // O(1) pointer swap under trackMutex_ (never disables Core 0 interrupts!)
    TrackListEntry *oldList = nullptr;
    TrackGateSpec *oldSpecs = nullptr;
    if (lockTracks(200)) {
      oldList = tracks_;
      tracks_ = tmpList;
      trackCount_ = tmpCount;
      if (tmpSpecs) {
        oldSpecs = cachedTracks_;
        cachedTracks_ = tmpSpecs;
        cachedTrackCount_ = tmpCount;
      } else {
        cachedTrackCount_ = 0;
      }
      unlockTracks();
    } else {
      oldList = tmpList;
      oldSpecs = tmpSpecs;
    }

    if (oldList)
      free(oldList);
    if (oldSpecs)
      free(oldSpecs);
    feedWdtIfSubscribed();
  }

  bool loadTrackByIdLocked(const char *trackId) {
    if (!trackId || !trackId[0] || !tracks_)
      return false;
    for (uint8_t i = 0; i < trackCount_; i++) {
      if (strcmp(tracks_[i].id, trackId) == 0) {
        if (cachedTracks_ && i < cachedTrackCount_ &&
            cachedTracks_[i].name[0]) {
          fsParseSpec_ = cachedTracks_[i];
          loadActiveTrackShapeFromFileLocked(tracks_[i].path, fsParseSpec_.id);
          setActiveTrack(fsParseSpec_);
          applyTrackSpecToStateLocked(fsParseSpec_, S);
          return true;
        }
        fsParseSpec_ = {};
        if (parseTrackFileLocked(tracks_[i].path, fsParseSpec_)) {
          loadActiveTrackShapeFromFileLocked(tracks_[i].path, fsParseSpec_.id);
          setActiveTrack(fsParseSpec_);
          applyTrackSpecToStateLocked(fsParseSpec_, S);
          return true;
        }
      }
    }
    return false;
  }

  static bool saveCustomTrackJsonLocked(const TrackGateSpec &spec) {
    char path[48] = "/tracks/custom_sf.json";
    if (strcmp(spec.id, "CUSTOM_SF") != 0 && spec.id[0]) {
      char lowSlug[24] = "";
      size_t j = 0;
      for (size_t i = 0; spec.id[i] && j < 20 && j + 1 < sizeof(lowSlug); i++) {
        char c = (char)tolower((unsigned char)spec.id[i]);
        if (isalnum((unsigned char)c) || c == '_' || c == '-') {
          lowSlug[j++] = c;
        }
      }
      lowSlug[j] = '\0';
      if (lowSlug[0]) {
        snprintf(path, sizeof(path), "/tracks/%s.json", lowSlug);
      }
    }
    return hudLittleFsWriteAtomicLocked(
        path,
        [&](File &f) -> bool {
          char idEsc[32], nameEsc[40];
          hud_pure::jsonEscapeCopy(spec.id, idEsc, sizeof(idEsc));
          hud_pure::jsonEscapeCopy(spec.name, nameEsc, sizeof(nameEsc));
          int w1 = f.printf(
              "{\"id\":\"%s\",\"name\":\"%s\",\"type\":\"%s\",\"custom\":true,"
              "\"length_km\":%.3f,"
              "\"sf\":{\"lat1\":%.7f,\"lon1\":%.7f,\"lat2\":%.7f,\"lon2\":%.7f,"
              "\"heading\":%.1f}",
              idEsc, nameEsc, spec.isStage ? "stage" : "track",
              (double)spec.lengthKm, spec.sf.latA, spec.sf.lonA, spec.sf.latB,
              spec.sf.lonB, (double)spec.sf.headingDeg);
          if (w1 <= 0 || f.getWriteError())
            return false;
          if (spec.fin.valid) {
            int w2 = f.printf(
                ",\"fin\":{\"lat1\":%.7f,\"lon1\":%.7f,\"lat2\":%.7f,\"lon2\":%."
                "7f,\"heading\":%.1f}",
                spec.fin.latA, spec.fin.lonA, spec.fin.latB, spec.fin.lonB,
                (double)spec.fin.headingDeg);
            if (w2 <= 0 || f.getWriteError())
              return false;
          }
          size_t w3 = f.print("}\n");
          return (w3 > 0U) && !f.getWriteError();
        },
        20U);
  }

  static bool appendStagesToQueueLocked(const CompletedStageSummary *stages,
                                        uint8_t count) {
    hudLittleFsFeedWdtSafe();
    const size_t freeB = hudLittleFsFreeBytesLocked();
    const size_t minNeed = max<size_t>(16384U, (size_t)count * 512U + 8192U);
    if (freeB < minNeed) {
      hudLittleFsRaiseStorageFullWarn();
      return false;
    }
    File f = LittleFS.open("/queue/stage_runs.jsonl", "a");
    if (!f) {
      hudLittleFsRaiseStorageFullWarn();
      return false;
    }
    bool allOk = true;
    for (uint8_t i = 0; i < count; i++) {
      const CompletedStageSummary &st = stages[i];
      char tsEsc[36], dtEsc[16], stgEsc[40], mdEsc[16], drvEsc[32], tagEsc[12];
      hud_pure::jsonEscapeCopy(st.timestamp, tsEsc, sizeof(tsEsc));
      hud_pure::jsonEscapeCopy(st.dateStr, dtEsc, sizeof(dtEsc));
      hud_pure::jsonEscapeCopy(st.stageName, stgEsc, sizeof(stgEsc));
      hud_pure::jsonEscapeCopy(st.mode, mdEsc, sizeof(mdEsc));
      hud_pure::jsonEscapeCopy(st.driverName, drvEsc, sizeof(drvEsc));
      hud_pure::jsonEscapeCopy(st.driverTag, tagEsc, sizeof(tagEsc));
      int n = f.printf(
          "{\"timestamp\":\"%s\",\"date\":\"%s\",\"stage\":\"%s\","
          "\"mode\":\"%s\","
          "\"driver\":\"%s\",\"driver_tag\":\"%s\",\"length_km\":%.3f,"
          "\"run_sec\":%.3f,\"target_sec\":%.3f,\"delta_sec\":%.3f,"
          "\"s1\":%.3f,\"s2\":%.3f,\"s3\":%.3f,\"s4\":%.3f,"
          "\"avg_speed\":%.1f,\"top_speed\":%.1f,\"max_lat_g\":%.2f,\"max_"
          "lon_g\":%.2f,\"hdop\":%.2f}\n",
          tsEsc, dtEsc, stgEsc, mdEsc, drvEsc, tagEsc, (double)st.lengthKm,
          (double)st.runSec, (double)st.targetSec, (double)st.deltaSec,
          (double)st.splits[0], (double)st.splits[1], (double)st.splits[2],
          (double)st.splits[3], (double)st.avgSpeedKph, (double)st.topSpeedKph,
          (double)st.maxLatG, (double)st.maxLonG, (double)st.hdop);
      if (n <= 0 || f.getWriteError()) {
        allOk = false;
        break;
      }
    }
    f.flush();
    if (f.getWriteError())
      allOk = false;
    f.close();
    if (!allOk) {
      hudLittleFsRaiseStorageFullWarn();
    }
    return allOk;
  }

  static bool saveDriversJsonLocked(const DriverProfile *drvs, uint8_t actIdx,
                                    uint16_t actStint) {
    return hudLittleFsWriteAtomicLocked(
        "/drivers.json",
        [&](File &f) -> bool {
          int w0 =
              f.printf("{\"active_driver\":%u,\"active_stint\":%u,\"drivers\":[",
                       (unsigned)actIdx, (unsigned)actStint);
          if (w0 <= 0 || f.getWriteError())
            return false;
          for (uint8_t i = 0; i < MAX_DRIVER_PROFILES; i++) {
            char nameEsc[32], tagEsc[12];
            hud_pure::jsonEscapeCopy(drvs[i].name, nameEsc, sizeof(nameEsc));
            hud_pure::jsonEscapeCopy(drvs[i].tag, tagEsc, sizeof(tagEsc));
            int wi = f.printf(
                "%s{\"name\":\"%s\",\"tag\":\"%s\",\"stint\":%u,\"stint_lap\":%"
                "u,\"valid_laps\":%u,\"best_lap\":%.3f}",
                (i > 0) ? "," : "", nameEsc, tagEsc,
                (unsigned)drvs[i].stintCount,
                (unsigned)(drvs[i].stintLapNum > 0 ? drvs[i].stintLapNum : 1),
                (unsigned)drvs[i].validLaps, (double)drvs[i].bestLapSec);
            if (wi <= 0 || f.getWriteError())
              return false;
          }
          size_t wEnd = f.print("]}\n");
          return (wEnd > 0U) && !f.getWriteError();
        },
        20U);
  }

  static bool reassignPendingLapsJsonlLocked(const char *fromTag,
                                             uint16_t matchLapNum,
                                             float matchLapSec,
                                             const char *toName,
                                             const char *toTag) {
    if (!LittleFS.exists("/queue/pending_laps.jsonl"))
      return true;
    File in = LittleFS.open("/queue/pending_laps.jsonl", "r");
    if (!in)
      return false;
    char toNameEsc[32], toTagEsc[12];
    hud_pure::jsonEscapeCopy(toName, toNameEsc, sizeof(toNameEsc));
    hud_pure::jsonEscapeCopy(toTag, toTagEsc, sizeof(toTagEsc));
    char tagNeedle[28];
    snprintf(tagNeedle, sizeof(tagNeedle), "\"driver_tag\":\"%s\"", fromTag);

    bool ok = hudLittleFsWriteAtomicLocked(
        "/queue/pending_laps.jsonl",
        [&](File &out) -> bool {
          char line[512];
          while (in.available()) {
            hudLittleFsFeedWdtSafe();
            size_t len = in.readBytesUntil('\n', line, sizeof(line) - 1U);
            line[len] = '\0';
            while (len > 0 && (line[len - 1] == '\r' || line[len - 1] == ' ')) {
              line[--len] = '\0';
            }
            if (len == 0)
              continue;
            bool match = (strstr(line, tagNeedle) != nullptr);
            if (match && matchLapNum > 0) {
              char lapNeedle[24];
              snprintf(lapNeedle, sizeof(lapNeedle), "\"lap\":%u,",
                       (unsigned)matchLapNum);
              if (!strstr(line, lapNeedle))
                match = false;
            }
            if (match && matchLapSec > 0.1f) {
              const char *lsPos = strstr(line, "\"lap_sec\":");
              if (lsPos) {
                float v = strtof(lsPos + 10, nullptr);
                if (fabsf(v - matchLapSec) > 0.05f)
                  match = false;
              }
            }
            if (match) {
              const char *drvKey = strstr(line, "\"driver\":\"");
              const char *stintKey =
                  drvKey ? strstr(drvKey, ",\"stint\":") : nullptr;
              if (drvKey && stintKey) {
                out.write((const uint8_t *)line, (size_t)(drvKey - line));
                out.printf("\"driver\":\"%s\",\"driver_tag\":\"%s\"%s\n",
                           toNameEsc, toTagEsc, stintKey);
                if (out.getWriteError())
                  return false;
                continue;
              }
            }
            out.print(line);
            out.print('\n');
            if (out.getWriteError())
              return false;
          }
          return true;
        },
        1U);
    in.close();
    return ok;
  }

  static bool appendLapsToQueueLocked(const CompletedLapSummary *laps,
                                      uint8_t count) {
    hudLittleFsFeedWdtSafe();
    const size_t freeB = hudLittleFsFreeBytesLocked();
    const size_t minNeed = max<size_t>(16384U, (size_t)count * 512U + 8192U);
    if (freeB < minNeed) {
      hudLittleFsRaiseStorageFullWarn();
      return false;
    }
    File f = LittleFS.open("/queue/pending_laps.jsonl", "a");
    if (!f) {
      hudLittleFsRaiseStorageFullWarn();
      return false;
    }
    bool allOk = true;
    for (uint8_t i = 0; i < count; i++) {
      const CompletedLapSummary &l = laps[i];
      char tsEsc[36], dtEsc[16], trkEsc[40], sesEsc[36], drvEsc[32], tagEsc[12],
          syncEsc[20], lapFmt[20];
      hud_pure::jsonEscapeCopy(l.timestamp, tsEsc, sizeof(tsEsc));
      hud_pure::jsonEscapeCopy(l.dateStr, dtEsc, sizeof(dtEsc));
      hud_pure::jsonEscapeCopy(l.trackName, trkEsc, sizeof(trkEsc));
      hud_pure::jsonEscapeCopy(l.sessionId, sesEsc, sizeof(sesEsc));
      hud_pure::jsonEscapeCopy(l.driverName, drvEsc, sizeof(drvEsc));
      hud_pure::jsonEscapeCopy(l.driverTag, tagEsc, sizeof(tagEsc));
      hud_pure::jsonEscapeCopy(l.syncCode, syncEsc, sizeof(syncEsc));
      hud_pure::formatLapTimeMs(l.lapSec, lapFmt, sizeof(lapFmt));

      float apexClean =
          (l.minApexKph < 900.0f && l.minApexKph > 0.0f) ? l.minApexKph : 0.0f;
      int n = f.printf(
          "{\"timestamp\":\"%s\",\"date\":\"%s\",\"track\":\"%s\",\"session_"
          "id\":\"%s\","
          "\"driver\":\"%s\",\"driver_tag\":\"%s\",\"stint\":%u,\"lap\":%u,"
          "\"lap_sec\":%.3f,\"lap_formatted\":\"%s\","
          "\"s1\":%.3f,\"s2\":%.3f,\"s3\":%.3f,"
          "\"top_speed\":%.1f,\"min_apex\":%.1f,\"max_rpm\":%u,"
          "\"max_lat_g\":%.2f,\"max_lon_g\":%.2f,\"valid\":\"%s\",\"hdop\":%."
          "2f,\"sync_code\":\"%s\"}\n",
          tsEsc, dtEsc, trkEsc, sesEsc, drvEsc, tagEsc, (unsigned)l.stintNum,
          (unsigned)l.lapNum, (double)l.lapSec, lapFmt, (double)l.sec[0],
          (double)l.sec[1], (double)l.sec[2], (double)l.topSpeedKph,
          (double)apexClean, (unsigned)l.maxRpm, (double)l.maxLatG,
          (double)l.maxLonG, lapFlagName(l.flag), (double)l.avgHdop, syncEsc);
      if (n <= 0 || f.getWriteError()) {
        allOk = false;
        break;
      }
    }
    f.flush();
    if (f.getWriteError())
      allOk = false;
    f.close();
    if (!allOk) {
      hudLittleFsRaiseStorageFullWarn();
    } else {
      hudUpdateFsUsageCacheFromBytes(LittleFS.totalBytes(),
                                     LittleFS.usedBytes());
    }
    return allOk;
  }

  static uint64_t sumDirBytesLocked(const char *dirPath) {
    if (!LittleFS.exists(dirPath))
      return 0ULL;
    File dir = LittleFS.open(dirPath);
    if (!dir || !dir.isDirectory()) {
      if (dir)
        dir.close();
      return 0ULL;
    }
    uint64_t total = 0ULL;
    File f = dir.openNextFile();
    while (f) {
      feedWdtIfSubscribed();
      vTaskDelay(1);
      if (!f.isDirectory()) {
        total += (uint64_t)f.size();
      }
      f.close();
      f = dir.openNextFile();
    }
    dir.close();
    return total;
  }

  void refreshFsStatsAndQueueCountLocked(bool forceBlockWalk = false) {
    feedWdtIfSubscribed();
    static size_t s_cachedTot = 0;
    static size_t s_cachedUsed =
        5400UL * 1024UL; // Fallback until first Core-0 block walk
    if (s_cachedTot == 0) {
      s_cachedTot = LittleFS.totalBytes();
    }
    if (forceBlockWalk) {
      feedWdtIfSubscribed();
      vTaskDelay(1);
      s_cachedUsed = LittleFS.usedBytes();
      feedWdtIfSubscribed();
      vTaskDelay(1);
    }
    size_t tot = s_cachedTot;
    size_t used = s_cachedUsed;
    if (tot > used && (tot - used) >= 65536U) {
      bool fullWarn = false;
      withDataLockSafe([&]() { fullWarn = S.storageFullWarn; });
      if (!fullWarn) {
        resetFsWriteBackoff();
      }
    }

    // Exact lap/telemetry/recce user data footprint (matches EMPTY DATA scope)
    uint64_t dataBytes = 0ULL;
    dataBytes += sumDirBytesLocked("/logs");
    dataBytes += sumDirBytesLocked("/recce");
    dataBytes += sumDirBytesLocked("/queue");
    if (LittleFS.exists("/recce_notes.json")) {
      File rf = LittleFS.open("/recce_notes.json", "r");
      if (rf) {
        dataBytes += (uint64_t)rf.size();
        rf.close();
      }
    }
    uint32_t dataKb =
        (dataBytes > 0ULL) ? (uint32_t)((dataBytes + 1023ULL) / 1024ULL) : 0U;
    uint32_t usedKb = (uint32_t)(used / 1024UL);
    if (usedKb < dataKb)
      usedKb = dataKb;

    uint16_t pendingLines = 0;
    if (LittleFS.exists("/queue/pending_laps.jsonl")) {
      File qf = LittleFS.open("/queue/pending_laps.jsonl", "r");
      if (qf) {
        uint32_t scannedLines = 0;
        while (qf.available() && scannedLines < 20000U) {
          if ((++scannedLines & 31U) == 0U) {
            feedWdtIfSubscribed();
            vTaskDelay(1);
          }
          size_t n =
              qf.readBytesUntil('\n', fsLineBuf_, sizeof(fsLineBuf_) - 1);
          if (n == sizeof(fsLineBuf_) - 1) {
            int ch;
            uint32_t drained = 0;
            while ((ch = qf.read()) >= 0 && ch != '\n' && drained < 4096U) {
              if ((++drained & 511U) == 0U) {
                feedWdtIfSubscribed();
                vTaskDelay(1);
              }
            }
          }
          fsLineBuf_[n] = '\0';
          while (n > 0 &&
                 (fsLineBuf_[n - 1] == '\r' || fsLineBuf_[n - 1] == ' ')) {
            fsLineBuf_[--n] = '\0';
          }
          if (n > 10 && fsLineBuf_[0] == '{' && fsLineBuf_[n - 1] == '}')
            pendingLines++;
        }
        qf.close();
      }
    }
    feedWdtIfSubscribed();
    withDataLockSafe([&]() {
      S.fsTotalKb = (uint32_t)(tot / 1024UL);
      S.fsUsedKb = usedKb;
      S.fsDataKb = dataKb;
      S.pendingSyncLaps = pendingLines;
    });
  }
};