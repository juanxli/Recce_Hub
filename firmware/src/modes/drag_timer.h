#pragma once

// clang-format off
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <esp_timer.h>
#include <math.h>
#include <atomic>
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

#ifndef HUD_REF_TRACE_PT_DEFINED
#define HUD_REF_TRACE_PT_DEFINED
struct RefTracePt {
  float distM;
  float timeSec;
  float speedKph;
  double lat;
  double lon;
};
#endif

class DragTimer {
public:
  static DragTimer &instance();

  void reset();

  bool isLaunchCaptured() const;

  void triggerRedFoulFlash(uint32_t nowMs, uint32_t durMs = 1200UL);

  void clearRedFoulFlash();

  bool isRedFoulFlashActive(uint32_t nowMs) const;

  void tickRedFoulFlash(uint32_t nowMs);

  void armTree();

  void beginLightSequence();

  void triggerManualOrEarlyLaunch();

  void launchFromAutoArm();

  void stepStaging(float dt, uint32_t nowMs);

  void stepRunning(float dt, bool velFusionInit = false);

  static void renderTreeOverlay(LGFX_Sprite &c, const HUDState &st = S);

  static void renderTimeslipOverlay(LGFX_Sprite &c, const HUDState &st = S);

private:
  DragTimer() = default;
  float prevDistM_ = 0.0f;
  float prevElapsed_ = 0.0f;
  float prevSpeedKph_ = 0.0f;
  int64_t greenUs_ = 0;
  bool launchCaptured_ = false;
  bool gnssDropout_ = false;
  float gnssLostSec_ = 0.0f;
  std::atomic<bool> redFoulFlash_{false};
  std::atomic<uint32_t> redFoulExpireMs_{0};
};

// ============================================================================
// TRACK MODE PRO ENGINE (Sectors, PSRAM Reference Delta, Braking Markers)
// ============================================================================
class TrackProEngine {
public:
  static TrackProEngine &instance();

  void begin();

  void resetSessionForStage(uint8_t stageIdx);

  bool tryLoadPersistedReference(const char *trackId, bool reverseDir);

  void resetLapRun(bool forceOutlap = false);

  void clearDriverReference();

  void clearAllReferences();

  void clearRivalTraceCache();

  void storeDriverRefInRivalCache(uint8_t drvIdx, const RefTracePt *src,
                                  size_t cnt, float lapLenM,
                                  float lapTimeSec);

  bool loadDriverRefFromRivalCache(uint8_t drvIdx);

  void reassignDriverRefTrace(uint8_t fromIdx, uint8_t toIdx, float newToBestSec);

  void toggleStint();

  void armBrakeZoneDemo();

  void finishPointToPointRun();
  // Continuously tracks pit-lane corridor, pit-in/pit-out gates, and main-track
  // approach while STATE_IDLE so booting in pits/paddock or coming from
  // off-track is handled identically to a live racetrack timing system.
  void updateIdleTrackContext(float dt, double prevLat, double prevLon,
                              double curLat, double curLon, bool gpsValid,
                              bool newGnssEpoch, float gnssDtSec, float hAccM,
                              float speedKph);

  // Hot Lap Mode: called in STATE_IDLE (Track + STINT_HOT) to auto-start a
  // flying lap the instant the car crosses the S/F line at speed ON TRACK and
  // heading FORWARD (never from pit lane, backwards, or straight off-track).
  bool checkHotLapAutoStart(float dt, double prevLat, double prevLon,
                            double curLat, double curLon, bool gpsValid,
                            bool newGnssEpoch, float gnssDtSec, float hAccM,
                            float speedKph, float &outOverS, float &outOverM,
                            double prevEpochSec = 0.0, double curEpochSec = 0.0,
                            bool gnssTimeValid = false,
                            double *outCrossEpochSec = nullptr,
                            bool *outHasCrossEpoch = nullptr);

  void armPostCrossingStart(float overM, float overS, double lat, double lon,
                            float speedKph, double crossEpochSec = 0.0,
                            bool hasCrossEpoch = false,
                            double curEpochSec = 0.0);
  void step(float dt, bool customGateHit = false);

  void stepWithGnss(float dt, double prevLat, double prevLon, double curLat,
                    double curLon, bool gpsValid, float hdop,
                    bool customGateHit = false, bool newGnssEpoch = true,
                    float gnssDtSec = -1.0f, float hAccM = 0.0f,
                    bool trackLimSettled = true, float poseStdM = 0.0f,
                    double prevEpochSec = 0.0, double curEpochSec = 0.0,
                    bool gnssTimeValid = false);

  static void renderBrakeMarkerPopup(LGFX_Sprite &c, const HUDState &st = S);

private:
  size_t refMatchIdx_ = 0;
  float refProgressDistM_ = 0.0f;
  bool hasSpatialMatch_ = false;
  uint8_t lastResolvedRivalIdx_ = 255;
  static constexpr uint8_t MAX_RIVAL_SLOTS = 6;
  static constexpr size_t MAX_RIVAL_TRACE_PTS = 512;
  struct DriverRefSlot {
    bool valid = false;
    uint8_t driverIdx = 255;
    size_t count = 0;
    float lapLenM = 0.0f;
    float lapTimeSec = 0.0f;
    RefTracePt *pts = nullptr;
  };
  DriverRefSlot rivalSlots_[MAX_RIVAL_SLOTS] = {};
  char rivalCacheTrackKey_[28] = "";
  double lapStartGnssSec_ = 0.0;
  bool hasLapStartGnss_ = false;
  double secCrossGnssSec_[2] = {0.0, 0.0};
  bool hasSecCrossGnss_[2] = {false, false};
  double prevStepGnssSec_ = 0.0;
  bool hasPrevStepGnss_ = false;

  static hud_pure::GateLine2D flipGate180(const hud_pure::GateLine2D &g);
  TrackProEngine() = default;
  static constexpr size_t MAX_TRACE_PTS = 2048;
  struct LocalShapePt {
    float xM;
    float yM;
    uint8_t halfLeftDm;
    uint8_t halfRightDm;
  };
  struct LocalPitPt {
    float xM;
    float yM;
  };
  TrackShapePt *shapeCache_ = nullptr;
  LocalShapePt *shapeLocalCache_ = nullptr;
  PitShapePt *pitCache_ = nullptr;
  LocalPitPt *pitLocalCache_ = nullptr;
  uint16_t shapeCacheCount_ = 0;
  uint16_t pitCacheCount_ = 0;
  uint32_t shapeCacheRev_ = 0xFFFFFFFFUL;
  double shapeRefLat_ = 0.0;
  double shapeRefLon_ = 0.0;
  float shapeKLonM_ = 111320.0f;
  int32_t lastEdgeSegIdx_ = -1;
  float edgeEvalAccumSec_ = 0.04f;
  hud_pure::RoadEdgeEval lastEdgeEv_ = {};
  float offTrackSec_ = 0.0f;
  float onTrackSec_ = 0.0f;
  float onTrackDistM_ = 0.0f;
  float pitCorridorSec_ = 0.0f;
  float pitCorridorRecentSec_ = 0.0f;
  float pitExitClearSec_ = 0.0f;
  bool pitExitArmedForSf_ = false;
  float pitExitArmedDistM_ = 0.0f;
  hud_pure::TrackSurfaceClass lastSurf_ = {};

  void updateSurfaceAndPitState(const TrackGateSpec &trk, double prevLat,
                                double prevLon, double curLat, double curLon,
                                float segDt, float speedKph,
                                bool isRunningState, float hAccM = 0.0f,
                                float hdop = 0.0f,
                                bool trackLimSettled = true);

  float minDistToPitLocalMeters(double curLat, double curLon) const;

  hud_pure::RoadEdgeEval evalRoadEdgeFast(double curLat, double curLon,
                                          float defaultHalfW, bool closedLoop);

  void syncShapeCacheIfChanged();
  RefTracePt *refTrace_ = nullptr;
  RefTracePt *curTrace_ = nullptr;
  RefTracePt *overallRefTrace_ = nullptr;
  size_t refCap_ = 0;
  size_t curCap_ = 0;
  size_t ovCap_ = 0;
  size_t traceCap_ = 0;
  size_t refCount_ = 0;
  size_t curCount_ = 0;
  size_t overallRefCount_ = 0;
  float lastSampleDist_ = -10.0f;
  int8_t lastMarkerIdx_ = -1;
  float refLapLenM_ = 0.0f;
  float refLapTimeSec_ = 0.0f;
  float overallRefLapLenM_ = 0.0f;
  float overallRefLapTimeSec_ = 0.0f;
  bool hasRealRef_ = false;
  float cornerVminDist_ = 0.0f;
  float sfCooldownSec_ = 0.0f;
  float pitGateCooldownSec_ = 0.0f;
  float prevLapSec_ = 0.0f;
  float prevStepDistM_ = 0.0f;
  float prevStepElapsedSec_ = 0.0f;
  float microSplitSec_[12] = {};
  float bestMicroSec_[12] = {};
  bool hasBestMicro_[12] = {};

  void seedSyntheticReference(const StageDef &st, float targetSec = 0.0f);

  void appendTraceEndpoint(float distM, float timeSec, float speedKph,
                           double lat = 0.0, double lon = 0.0);

  void commitCurTraceAsReference(float lapDistM, float lapTimeSec);

  void commitCurTraceAsOverallReference(float lapDistM, float lapTimeSec);

  void seedBestSectorsFromRef(float lapTime);

  static float interpolateTraceTime(const RefTracePt *tr, size_t n,
                                    float distM);

  static float interpolateTraceSpeed(const RefTracePt *tr, size_t n,
                                     float distM);

  float interpolateRefTime(float distM) const;

  float interpolateRefSpeed(float distM) const;
};