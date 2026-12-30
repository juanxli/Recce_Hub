#pragma once

// clang-format off
#include <Arduino.h>
#include <FS.h>
#include <LittleFS.h>
#include <LovyanGFX.hpp>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <rom/miniz.h>
#include <algorithm>
#include <atomic>
#include <ctype.h>
#include <math.h>
#include "../generated/recce_spec.h"
#include "../hud_types.h"
#include "../hud_logic_pure.h"
#include "../hud_i18n.h"
#include "../hud_fonts.h"
#include "../audio_engine.h"
#include "track_session.h"
// clang-format on

#ifndef HUD_SEVERE_ALERT_DECLARED
#define HUD_SEVERE_ALERT_DECLARED
enum HudSevereIcon : uint8_t {
  SEVERE_ICON_WARN = 0,
  SEVERE_ICON_TRACK = 1,
  SEVERE_ICON_GNSS = 2,
  SEVERE_ICON_FLASH = 3,
  SEVERE_ICON_BATT = 4
};
void showHudSevereAlert(const char *title, const char *subtitle,
                        uint16_t accentCol, uint32_t durMs = 2000UL,
                        uint8_t iconKind = SEVERE_ICON_WARN);
void dismissHudSevereAlert();
#endif

extern SemaphoreHandle_t xSdMutex;
void stopActiveStageRunLocked(const char *toastMsg, bool discardLog);

static inline void recceFeedWdt() {
  if (esp_task_wdt_status(nullptr) == ESP_OK) {
    esp_task_wdt_reset();
  }
}

struct RecceGpsPt {
  double lat;
  double lon;
  float xM;
  float yM;
  float distM;
  float tSec;
  float speedMps;
  float latG;
  float longG;
  uint8_t gear;
};

struct RecceNote {
  uint32_t distM;
  char dir[8];   // "L", "R", "HP_L", "HP_R", "CHICANE", "FEAT"
  uint8_t grade; // 1..6 (0 for FEAT)
  char sev[8];   // "GREEN", "AMBER", "RED"
  char mods[64]; // Pipe-delimited modifiers
  double lat;
  double lon;
  bool isAuto;
  bool spoken;
};

static const char *const RECCE_PAGE_NAMES[4] = {"LINE", "SURF", "HAZARD",
                                                "LINKS"};
static const char *const RECCE_MOD_GRID[4][8] = {
    {"TIGHTENS", "OPENS", "LONG", "SHORT", "DON'T CUT", "CUT", "SQUARE",
     "HALF LONG"},
    {"GOOD CAMB", "BAD CAMB", "SURF CHG", "GRAVEL", "TARMAC", "DIRTY", "WATER",
     "SLIPPERY"},
    {"CREST", "JUMP", "BUMP", "DIP", "NARROWS", "WIDE", "CAUTION", "DANGER"},
    {"INTO", "AND", "THEN", "ONTO", "KEEP IN", "KEEP OUT", "OVER CREST",
     "FINISH"}};

struct RecceFileEntry {
  char filename[48];
  char basePath[48];
  char displayName[28];
  char stageId[20];
  uint8_t passNum;
  uint16_t noteCount;
  float lengthKm;
  bool hasStGate;
  bool hasFnGate;
  bool sepGates;
  double stLat;
  double stLon;
  double fnLat;
  double fnLon;
};

class RecceEngine {
public:
  static constexpr uint8_t MAX_SAVED_RECCES = 32;

  static RecceEngine &instance();

  void begin();

  void clearSession(bool acquireDataLock = false);

  void enterRecce();

  void exitRecce();

  void saveAndDrive();

  void startNewPass();

  void toggleVerifyMode();

  void cycleAutoMode();

  void requestExport();

  void triggerClearStep();

  void executeToolAction(uint8_t toolIdx);

  static bool hasModToken(const char *mods, const char *tok);

  static bool isNoGradeDir(const char *dir);

  void toggleModChip(uint8_t chipIdx);

  void toggleAppendLastMode();

  void appendModToLastNote(uint8_t chipIdx);

  bool resnapSelectedNoteToGps();

  void selectStageDelta(int16_t delta);

  void triggerSelectedStageDeleteStep();

  void commitManualNote();

  void undoLastNote();

  bool deleteSelectedNote();

  bool triggerSelectedNoteDeleteStep();

  bool nudgeSelectedNote(int32_t deltaM);

  bool beginEditSelectedNote();

  void cancelEditNote();

  bool playSelectedNote();

  void selectNoteDelta(int16_t delta);

  // 25Hz Menger Curvature step (uses real GPS or synthesized course lat/lon)
  void step25Hz(double lat, double lon, float distM, float speedKph, float latG,
                float longG, uint8_t gear);

  // Export all 4 Recce Formats to Internal LittleFS (/recce/*) using PSRAM
  // snapshot
  bool exportAllFormatsToSd(const std::atomic<bool> *abortFlag = nullptr);

  void drawVerifyTurnIcon(LGFX_Sprite &c, int cx, int cy, const char *dir,
                          uint16_t col);

  void drawLiveMiniMap(LGFX_Sprite &c, int mx, int my, int mw, int mh,
                       const HUDState &st, int16_t focusNoteIdx);

  // 4-Tab (LIVE / NOTES / STAGES / TOOLS) Recce Builder Overlay on 600x450
  // AMOLED Note token palette stays strictly locked to the 69-clip audio
  // soundbank.
  void renderOverlay(LGFX_Sprite &c, const HUDState &st = S);

  bool handleTouch(int16_t tx, int16_t ty);

  bool consumePendingExport();

  void requestRefreshSavedList();

  void requestLoadSavedRecce(uint8_t idx);

  void requestDeleteSavedRecce(uint8_t idx);

  void requestLoadGhostForStage(const char *stageName);

  uint8_t savedCount() const;

  RecceFileEntry savedEntry(uint8_t idx) const;

  static bool recceMatchesStage(const RecceFileEntry &e, const char *stageId,
                                const char *stageName);

  bool findLinkedRecceSummary(const char *stageId, const char *stageName,
                              uint16_t &outNotes, uint8_t &outPass,
                              uint8_t &outCount) const;

  bool consumePendingLinkedStageId(char *outId, size_t cap);

  bool reverseStageNotes();

  void ghostClearRef(bool acquireDataLock = false);

  void ghostResetRun();

  void ghostRecordSample(float distM, float elapsedSec);

  bool ghostEvalDelta(float distM, float elapsedSec, float &outDeltaSec) const;

  bool ghostGetTimeAtDist(float distM, float &outSec) const;

  void ghostFinishRun(const char *stageName, float totalSec, float totalDistM);

  bool hasGhostRef() const;

  float ghostRefTotalSec() const;

  void processPendingFsOps(const std::atomic<bool> *abortFlag = nullptr);

  void resetSpokenFlags();

  void markNoteSpoken(uint16_t idx);

  uint16_t copyNotesSnapshot(RecceNote *dst, uint16_t maxCnt) const;

  bool copyNoteAt(uint16_t idx, RecceNote &out) const;

  bool copyNotePair(uint16_t idx, RecceNote &outCur, bool &outHasNext,
                    RecceNote &outNext, uint16_t *outCount = nullptr) const;

  uint16_t getNoteCount() const;
  uint16_t getCrumbCount() const;
  const RecceNote *getNotes() const;
  bool isClearArmed() const;
  bool isStageDelArmed() const;
  bool isNoteDelArmed(uint32_t nowMs = millis()) const;
  void disarmNoteDel();
  bool isUnsavedDirty() const;

  // Auto-populate Recce Auto-Pilot pacenotes directly from an open-loop custom
  // stage polyline using Centripetal Catmull-Rom spline smoothing + Gaussian-
  // filtered heading-rate curvature + hysteresis + integrated turn-angle
  // grading. Optionally saves /recce/T4S3_<SLUG>_P1_PN.csv & _META.ini.
  uint16_t autoPopulateFromStagePath(const TrackGateSpec &spec,
                                     const TrackShapePt *pts, uint16_t count,
                                     bool saveToFlash = false);

  // Import compact "recce_notes": [[distM,"L",3,"LONG",lat,lon], ...] embedded
  // inside an uploaded stage JSON so PC-adjusted corner numbers load 1:1.
  uint16_t importNotesFromTrackJson(const TrackGateSpec &spec, const char *json,
                                    size_t len, bool saveToFlash = true);

  // Load the newest linked saved/adjusted recce pass for an open-loop stage
  // (matching stage_id in _META.ini or stage name slug), without altering
  // active track selection; returns 0 if no linked recce exists on flash.
  uint16_t loadSavedNotesForStage(const TrackGateSpec &spec);

private:
  RecceEngine() = default;
  static constexpr size_t MAX_CRUMBS = 4096;
  static constexpr size_t MAX_NOTES = 256;
  static constexpr size_t MAX_CORNER_K = 128;

  mutable SemaphoreHandle_t notesMutex_ = nullptr;
  bool lockNotes(uint32_t waitMs = 50) const;
  void unlockNotes() const;
  RecceGpsPt *crumbs_ = nullptr;
  RecceNote *notes_ = nullptr;
  RecceFileEntry *savedList_ = nullptr;
  size_t crumbCap_ = 0;
  size_t noteCap_ = 0;
  std::atomic<uint16_t> crumbCount_{0};
  std::atomic<uint16_t> noteCount_{0};
  std::atomic<uint8_t> savedCount_{0};

  bool originSet_ = false;
  double lat0_ = 0.0, lon0_ = 0.0;
  float lastCrumbDist_ = -5.0f;
  std::atomic<bool> pendingExport_{false};
  std::atomic<bool> pendingRefreshList_{false};
  std::atomic<int16_t> pendingLoadIdx_{-1};
  std::atomic<int16_t> pendingDeleteIdx_{-1};
  std::atomic<bool> pendingGhostLoad_{false};
  std::atomic<bool> pendingGhostSave_{false};
  std::atomic<bool> clearArmed_{false};
  std::atomic<bool> stageDelArmed_{false};
  std::atomic<uint32_t> noteDelConfirmUntilMs_{0};
  std::atomic<int16_t> noteDelConfirmIdx_{-1};
  std::atomic<bool> unsavedDirty_{false};
  std::atomic<bool> pendingLinkedStageReady_{false};
  char pendingLinkedStageId_[20] = "";

  SemaphoreHandle_t ghostMux_ = nullptr;
  float *ghostRefBins_ = nullptr;
  float *ghostCurBins_ = nullptr;
  uint16_t ghostRefCount_ = 0;
  uint16_t ghostCurCount_ = 0;
  uint16_t ghostCurLastBin_ = 0;
  float ghostCurLastT_ = 0.0f;
  float ghostRefTotalSec_ = 0.0f;
  float pendingGhostSaveTotalSec_ = 0.0f;
  std::atomic<bool> ghostRefValid_{false};
  char pendingGhostSlug_[16] = "";

  bool inCorner_ = false;
  float cornerStartM_ = 0.0f;
  double cornerStartLat_ = 0.0, cornerStartLon_ = 0.0;
  bool assistReady_ = false;
  int8_t cornerSign_ = 1;
  float cornerPeakK_ = 0.0f;
  float cornerMinKph_ = 200.0f;
  float cornerDistBuf_[MAX_CORNER_K] = {0};
  float cornerKBuf_[MAX_CORNER_K] = {0};
  uint16_t cornerSampleCount_ = 0;

  static void writeCsvField(File &out, const char *s);

  static void nextCsvField(const char *&p, char *out, size_t outSz);

  static void drainLineTail(File &f, size_t maxBytes = 2048);

  static void parseMetaIniLocked(const char *metaPath, RecceFileEntry &e);

  void scanSavedListLocked();

  struct LoadedRecceApply {
    bool ok = false;
    RecceFileEntry entry = {};
    uint16_t loadedCnt = 0;
    uint32_t lastDistM = 0;
    bool ghostLoaded = false;
    float ghostTotalSec = 0.0f;
  };

  void loadGhostForSlugLocked(const char *slug, bool &outLoaded,
                              float &outTotalSec);

  void saveGhostForSlugLocked(const char *slug);

  bool loadSavedRecceLocked(uint8_t idx, LoadedRecceApply &outApply);

  void deleteSavedRecceLocked(uint8_t idx, char *outDeletedFile,
                              size_t outDeletedCap);

  void sortNotesByDistLocked(int16_t *trackIdx = nullptr,
                             int16_t *trackIdx2 = nullptr);

  bool interpolateCoordForDistLocked(float distM, double &outLat,
                                     double &outLon) const;

  void pushCornerK(float d, float absK);

  bool findMengerCurvature(float &outSignedK) const;

  void computeSeverity(RecceNote &n);

  void finalizeCorner(float dEndM);
};

// ============================================================================
// 25Hz INTERNAL FLASH (LittleFS) TELEMETRY LOGGER (16KB PSRAM WRITE BUFFER)
// ============================================================================
struct TelemetryLogSample {
  uint32_t ms;
  float elapsedSec;
  double gpsLat;
  double gpsLon;
  float speedKph;
  uint8_t sats;
  float hdop;
  float latG;
  float longG;
  uint16_t rpm;
  uint8_t gear;
  int16_t ectC;
  float boostBar;
  float micDbFs;
  bool evMode;
  float evPowerKw;
  float evRegenG;
  float evFricG;
  float evSocPct;
  bool evBmsValid;
  bool obdActive;
};

// Packed binary telemetry format (.TLB v1): 16-byte header + 28-byte fixed
// records (~4x smaller than ASCII CSV)
struct __attribute__((packed)) TlbHeader {
  char magic[4];      // "TLB1"
  uint8_t version;    // 1
  uint8_t recordSize; // 28
  uint8_t nominalHz;  // 25, 10, or 5
  uint8_t flags;      // bit0 = evMode
  uint32_t startMs;   // millis() at file open
  uint32_t reserved;  // 0
};
static_assert(sizeof(TlbHeader) == RecceSpec::TLB_HEADER_SIZE, "TlbHeader must match RecceSpec::TLB_HEADER_SIZE");

struct __attribute__((packed)) TlbRecord {
  uint32_t elapsedMs;    // elapsed ms since run start
  int32_t latE7;         // latitude * 1e7
  int32_t lonE7;         // longitude * 1e7
  uint16_t speedCmS;     // speed in 0.01 m/s
  int16_t latGmG;        // lateral G * 1000
  int16_t lonGmG;        // -longG * 1000 (positive = accel, negative = brake)
  uint16_t rpm;          // engine RPM (0 if no OBD)
  int16_t boostOrEvKw10; // ICE: boostBar * 100 | EV: evPowerKw * 10
  int8_t tempOrSoc;      // ICE: ectC (-40..127) | EV: evSocPct (0..100)
  int8_t micDbFs;        // -120..0 dBFS
  uint8_t gearSats; // low nibble = gear (0..15), high nibble = min(15, sats)
  uint8_t hdopX10;  // hdop * 10 (0..255)
  uint8_t syncCode; // 0=none, 1=LAUNCH_SYNC, 2=CLAP_SYNC, 3=LAP_SYNC,
                    // 4=SPLIT_SYNC, 5=STOP_SYNC
  uint8_t flags;    // bit0=obdActive, bit1=evMode, bit2=evBmsValid,
                    // bit3=stationaryHeartbeat
};
static_assert(sizeof(TlbRecord) == RecceSpec::TLB_RECORD_SIZE, "TlbRecord must match RecceSpec::TLB_RECORD_SIZE");

class TelemetryLogger {
public:
  static constexpr size_t MIN_FREE_FLASH_BYTES =
      384UL * 1024UL; // Halt logging & warn user instead of deleting old data

  static TelemetryLogger &instance();

  void requestStartNewFile(uint8_t stageIdx);

  void requestCloseFile();

  void requestDiscardFile();

  void requestFlush();

  bool isOpen() const;

  uint32_t loggedRows() const;

  uint8_t lastOpenErr() const;

  void processPending();

  bool startNewFile(uint8_t stageIdx = 255, bool *outLockBusy = nullptr);

  void flushPending(bool *outLockBusy = nullptr);

  void closeFile(bool *outLockBusy = nullptr);

  void discardFile(bool *outLockBusy = nullptr);

  static uint8_t encodeSyncTag(const char *tag);

  void logRow25Hz(const TelemetryLogSample &smp);

  static bool compressGzipMember(tdefl_compressor *comp, uint8_t *outBuf,
                                 size_t outCap, const uint8_t *src, size_t len,
                                 size_t &outTotalLen);

  static bool runGzipSelfTest(size_t &outRaw, size_t &outGz);

private:
  TelemetryLogger() = default;
  static constexpr size_t CSV_BUF_CAP = 32768;
  static constexpr size_t CSV_FLUSH_THRESHOLD =
      8192; // Flush every ~8KB (~292 records) or every 5s (whichever comes first)
  static constexpr uint32_t FLUSH_INTERVAL_MS = 5000UL;
  static constexpr size_t GZ_OUT_CAP = 36864;
  enum PendingLogCmd : uint8_t {
    LOG_CMD_NONE = 0,
    LOG_CMD_START = 1,
    LOG_CMD_CLOSE = 2,
    LOG_CMD_FLUSH = 3,
    LOG_CMD_DISCARD = 4
  };
  File logFile_;
  char *csvBuf_ = nullptr;
  tdefl_compressor *gzComp_ = nullptr;
  uint8_t *gzOutBuf_ = nullptr;
  bool useGzip_ = false;
  size_t csvUsed_ = 0;
  char curLogPath_[80] = "";
  std::atomic<bool> fileOpen_{false};
  std::atomic<uint8_t> pendingCmd_{LOG_CMD_NONE};
  std::atomic<uint8_t> pendingStageIdx_{0};
  std::atomic<uint32_t> loggedRows_{0};
  std::atomic<uint8_t> lastOpenErr_{0};
  uint8_t flushCounter_ = 0;
  uint8_t errStreak_ = 0;
  uint8_t activeRateMode_ = 0;
  uint32_t lastWriteMs_ = 0;
  uint32_t lastFlushMs_ = 0;
  uint32_t fallbackSeq_ = 0;

  bool writeGzipMemberLocked(const uint8_t *src, size_t len);

  bool flushBufferLocked();

  void updateSharedLogState(bool setLogging, bool loggingVal, bool resetRows,
                            bool incRows, bool setFullWarn = false,
                            bool fullWarnVal = false);

  uint32_t nextLogSeq();
};

void hudStartTelemetryLog();

void hudStopTelemetryLog();

inline void hudDiscardTelemetryLog() {
  TelemetryLogger::instance().requestDiscardFile();
}
