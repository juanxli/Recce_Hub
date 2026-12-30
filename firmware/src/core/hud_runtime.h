#pragma once

#include <Arduino.h>
#include <FS.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <SPI.h>
#include <Wire.h>
#include <SD.h>
#include <atomic>
#include <driver/rtc_io.h>
#include <esp32s3/rom/rtc.h>
#include <esp_ota_ops.h>
#include <esp_sleep.h>
#include <esp_spi_flash.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <math.h>
#include <sys/time.h>
#include <time.h>
#if !ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
#include <esp32-hal-tinyusb.h>
#endif

#ifndef LGFX_USE_V1
#define LGFX_USE_V1
#endif
#include <LovyanGFX.hpp>
#include <LilyGo_AMOLED.h>
#include <SparkFun_u-blox_GNSS_v3.h>
#ifdef OPEN_DRAIN
#undef OPEN_DRAIN
#endif
#include <BMI088.h>
using BMI088 = Bmi088;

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

#include "../hud_types.h"
#include "../hud_granular_cfg.h"
#include "../hud_logic_pure.h"
#include "../hud_i18n.h"
#include "../hud_fonts.h"
#include "../ws2812_rmt.h"
#include "../audio_engine.h"
#include "../ble_radio.h"
#include "../ble_obd.h"
#include "../comms/ble_phone_cam.h"
#include "../modes/track_session.h"
#include "../modes/drag_timer.h"
#include "../modes/recce_engine.h"
#include "../modes/hill_climb.h"
#include "../modes/stint_history.h"
#include "../modes/show_mode.h"
#include "../sensors/ev_imu_filter.h"
#include "panic_rtc.h"
#include "car_mount.h"
#include "car_profiles.h"
#include "../display_fast.h"
#include "../usb_msc_drive.h"
#include "../ui/theme_palette.h"

#ifndef HUD_LED_BENCH_DIAG_ON_BOOT
#define HUD_LED_BENCH_DIAG_ON_BOOT 0
#endif

// Shared runtime types & constexpr constants (in original declaration order)
static constexpr int VEH_MENU_TOTAL_ITEMS = (int)VEH_ITEM_COUNT;
// ============================================================================
// VIDEO-SYNC LAP START CODE OVERLAY (~300ms SHARP-ONSET) & CACHED FS STATS
// ============================================================================
static constexpr uint32_t LAP_SYNC_PILL_MS = 500UL;
static constexpr uint32_t LAP_SYNC_HARD_CAP_MS = 1200UL;
static constexpr uint8_t LAP_SYNC_MIN_FRAMES = 5U;
enum DeferredBleOp : uint8_t {
  DEF_BLE_NONE = 0,
  DEF_OBD_SCAN,
  DEF_OBD_CONNECT_CAND,
  DEF_OBD_DISCONNECT,
  DEF_OBD_FORGET,
  DEF_PHN_SCAN,
  DEF_PHN_CONNECT_CAND,
  DEF_PHN_ARM_ADV,
  DEF_PHN_FORGET,
  DEF_PHN_TOGGLE_ROUTE,
  DEF_PHN_TOGGLE_OUT,
  DEF_PHN_SET_OUT,
  DEF_PHN_SAVE_PREFS,
  DEF_CAM_SCAN,
  DEF_CAM_CONNECT_CAND,
  DEF_CAM_ARM_INSTA_ADV,
  DEF_CAM_FORGET,
  DEF_CAM_TOGGLE_AUTOREC,
  DEF_CAM_TOGGLE_HILIGHT,
  DEF_CAM_TOGGLE_GPSPUSH
};
struct DeferredBleCmd {
  DeferredBleOp op;
  int16_t arg;
};
// ============================================================================
// 2-SECOND FULL-SCREEN SEVERE ALERT ENGINE & DEMO LOOP
// ============================================================================
struct HudSevereAlertState {
  bool active = false;
  uint32_t seq = 0;
  uint32_t startMs = 0;
  uint32_t expireMs = 0;
  uint16_t accentCol = COLOR_RED;
  uint8_t iconKind = SEVERE_ICON_WARN;
  char title[36] = "";
  char subtitle[56] = "";
};
static constexpr uint8_t ALARM_DEMO_STEP_COUNT = 7;
static constexpr float VTC6_CAP_MAH = 3120.0f;
static constexpr float VTC6_IR_OHM =
    0.110f; // Total loop impedance after switch fix: Q1 (AO3400) + P3 connector
// (~80mOhm) + VTC6 cell (~30mOhm)
static constexpr float VTC6_EXT_PATH_OHM =
    0.080f; // External PCB + P3 connector drop between SY6970 BAT pin and 18650
// VTC6 cell terminals
static constexpr uint8_t SY6970_REG_SYS = 0x03;
static constexpr uint8_t SY6970_REG_ICHG = 0x04;
static constexpr uint8_t SY6970_REG_VREG = 0x06;
static constexpr uint8_t SY6970_REG_FAULT = 0x0C;
// ============================================================================
// REAL-TIME TRANSFER OVERLAY STATE (USB SERIAL & BLE DOWNLOAD/UPLOAD)
// ============================================================================
struct HudXferUiSnap {
  uint8_t kind = XFER_UI_NONE;
  bool active = false;
  bool saving = false;
  bool doneOk = false;
  bool doneErr = false;
  uint32_t bytesDone = 0;
  uint32_t bytesTotal = 0;
  uint32_t holdUntilMs = 0;
  char fileName[40] = "";
  char detail[48] = "";
};
static constexpr uint32_t CHARGE_INDICATOR_MS = 3000UL;
static constexpr uint8_t SY6970_I2C_ADDR = 0x6A;
static constexpr uint16_t BMS_MAX_CHARGE_MA =
    2496U; // 39 * 64mA = 2.496A (strict <=2.5A BMS limit)
struct ThermalChargePlan {
  uint16_t targetMa;
  bool foldback;
  bool paused;
};
struct TouchCalData {
  bool valid = false;
  int16_t xMin = 0;
  int16_t xMax = SCREEN_WIDTH - 1;
  int16_t yMin = 0;
  int16_t yMax = SCREEN_HEIGHT - 1;
};
static constexpr int16_t TOUCH_CAL_PT0_X = 44;
static constexpr int16_t TOUCH_CAL_PT0_Y = 44;
static constexpr int16_t TOUCH_CAL_PT1_X = SCREEN_WIDTH - 1 - 44;  // 555
static constexpr int16_t TOUCH_CAL_PT1_Y = SCREEN_HEIGHT - 1 - 44; // 405
static constexpr const char *kConfigBackupPath = "/config_backup.json";
static constexpr uint8_t PIN_PMU_IRQ =
    5; // SY6970 INT (RTC_GPIO5, open-drain active-LOW 256us pulse on VBUS)
static constexpr uint8_t PIN_TP_INT = 8; // CST226SE IRQ (RTC_GPIO8, active LOW)
static constexpr uint8_t PIN_TP_RST =
    17; // CST226SE RST (RTC_GPIO17, active LOW)
static constexpr uint8_t PIN_PMU_EN =
    9; // T4-S3 Display/Touch Rail Enable (RTC_GPIO9)
static constexpr uint8_t CST226SE_I2C_ADDR = 0x5A;
struct HudLedTestInfo {
  int stage;
  const char *title;
  const char *desc;
  uint16_t color;
  float totalPct;
};
static constexpr const char *kGnssDbdPath = "/gnss_dbd.bin";
static constexpr size_t kGnssDbdMaxBytes = 32768U;
static constexpr uint32_t kGnssDbdMagic = 0x44424431UL;
struct GnssDbdFileHeader {
  uint32_t magic;
  uint32_t dataLen;
  uint32_t crc32;
  uint32_t entryCount;
};
// ============================================================================
// TRACK MODE GPS CIRCUIT TRAIL RING BUFFER (VIEW 2 MAP OVERLAY)
// ============================================================================
struct TrackTrailPt {
  float dLatM;
  float dLonM;
  uint8_t spdBand;
};
static constexpr uint16_t TRACK_TRAIL_CAP = 160;
enum HwDeviceIconId : uint8_t {
  HW_ICON_IMU = 0,
  HW_ICON_GNSS = 1,
  HW_ICON_FLASH = 2,
  HW_ICON_AUDIO = 3,
  HW_ICON_PMU = 4,
  HW_ICON_SYS = 5
};
enum MenuIconId : uint8_t {
  MICON_NONE = 0,
  MICON_IMU,
  MICON_GNSS,
  MICON_FLASH,
  MICON_AUDIO,
  MICON_AUDIO_MUTE,
  MICON_PMU,
  MICON_WARN,
  MICON_FLAG,
  MICON_SLIDERS,
  MICON_GEAR,
  MICON_POWER,
  MICON_SUN,
  MICON_MOON,
  MICON_LEDS,
  MICON_RPM,
  MICON_BOLT,
  MICON_DELTA,
  MICON_GAUGE,
  MICON_BLE,
  MICON_PHONE,
  MICON_CAM,
  MICON_GLOBE,
  MICON_DRIVERS,
  MICON_TRACK,
  MICON_CLOUD,
  MICON_USB,
  MICON_TOUCH,
  MICON_TRASH,
  MICON_DRAG,
  MICON_WIFI
};
struct HudTouchRect {
  int16_t x = 0, y = 0, w = 0, h = 0;
  bool valid = false;
};
// ============================================================================
// VERTICALLY SCROLLABLE PADDOCK MENU LAYOUT & MOMENTUM ENGINE
// ============================================================================
static constexpr int16_t MENU_TAB_BAR_H = 42;
static constexpr int16_t MENU_SEC_BAR_Y = 45;
static constexpr int16_t MENU_SEC_BAR_H = 28;
static constexpr int16_t MENU_VIEW_TOP = 76;
static constexpr int16_t MENU_VIEW_BOT_FULL = 428;
static constexpr int16_t MENU_VIEW_BOT_CAR = 373;
static constexpr int16_t MENU_ROW_TILE_H = 72;
static constexpr int16_t MENU_ROW_GAP = 6;
static constexpr int16_t MENU_SEC_HDR_H = 26;
static constexpr int16_t MENU_DRIVE_SESSION_H = 350;
static constexpr int16_t MENU_SCROLLBAR_X = 593;
static constexpr int16_t MENU_CONTENT_X = 10;
static constexpr int16_t MENU_FULL_W = 578;
static constexpr int16_t MENU_HALF_W = 285;
static constexpr int16_t MENU_RIGHT_X = 303;
enum MenuRowKind : uint8_t {
  MROW_SECTION = 0,
  MROW_PAIR = 1,
  MROW_FULL = 2,
  MROW_SLIDER = 3,
  MROW_DRIVE_SESSION = 4
};
struct MenuRowDef {
  MenuRowKind kind;
  int16_t y;
  int16_t h;
  int8_t leftItem;
  int8_t rightItem;
  const char *secEn;
  const char *secEs;
  uint16_t secCol;
};
struct MenuSectionAnchor {
  const char *pillEn;
  const char *pillEs;
  int16_t y;
  uint16_t accentCol;
};
struct MenuLayout {
  static constexpr uint8_t MAX_ROWS = 28;
  static constexpr uint8_t MAX_SECS = 4;
  MenuRowDef rows[MAX_ROWS];
  uint8_t rowCount = 0;
  MenuSectionAnchor secs[MAX_SECS];
  uint8_t secCount = 0;
  int16_t contentHeight = 0;
  int16_t viewTop = MENU_VIEW_TOP;
  int16_t viewBottom = MENU_VIEW_BOT_FULL;
};
struct MenuScrollState {
  float y[MENU_TAB_COUNT] = {0.0f, 0.0f, 0.0f, 0.0f};
  float velY = 0.0f;
  bool dragging = false;
  bool animTargetActive = false;
  float animTargetY = 0.0f;
  float startScrollY = 0.0f;
  int16_t dragStartY = 0;
};
// ============================================================================
// HIGH-FPS PSRAM MENU SCROLL SURFACE CACHE (45-60 FPS ZERO-COPY BLIT)
// ============================================================================
struct MenuScrollSurface {
  uint16_t *buf = nullptr;
  uint16_t capH = 0;
  uint16_t contentH = 0;
  uint32_t contentHash = 0;
  MenuTab tab = TAB_STAGES;
  uint8_t lastSecIdx = 255;
  int16_t lastBlitScrollPx = -32768;
  bool valid = false;
  bool chromeSynced = false;
};
enum DisabledFixKind : uint8_t {
  DFIX_NONE = 0,
  DFIX_BLE_OBD,
  DFIX_GNSS_DBG,
  DFIX_LED_BRT,
  DFIX_UNMUTE,
  DFIX_VEH_MODE,
  DFIX_STAGES
};
struct HudDisplayNote {
  char grade[12];
  char dir[10];
  char sev[8];
  char mod[64];
  char nextText[36];
  bool hasRecceNotes;
  bool isUrgent;
  float distToNext;
};
struct ViewPartialCache {
  bool valid = false;
  bool hadTransientOverlay = false;
  bool hadDebugHud = false;
  uint8_t cachedView = 255;
  uint32_t shellKey = 0;
  uint32_t topBarKey = 0;
  uint32_t subHdrKey = 0;
  uint32_t heroKey = 0;
  uint32_t deltaBarKey = 0;
  uint32_t metaKey = 0;
  uint32_t edgeKey = 0;
  uint32_t triLeftKey = 0;
  uint32_t triMidKey = 0;
  uint32_t triRightKey = 0;
  uint32_t debugHudKey = 0;
  uint32_t v2MapKey = 0;
  uint32_t v2ChronoKey = 0;
  uint32_t v2SecKey = 0;
  uint32_t v2BestKey = 0;
  uint32_t v2FootKey = 0;
};
// ============================================================================
// HIDDEN LIVE LAP DEBUG SCREEN (DELTA, TRACK EDGE, CHRONO, HDOP, SATS, IMU)
// ============================================================================
struct LapTrackEdgeMetrics {
  bool hasTrackShape = false;
  bool validPos = false;
  bool isOffTrack = false;
  bool limitsEnabled = true;
  float centerDistM = 0.0f;
  float signedOffsetM = 0.0f; // - = Left of centerline, + = Right of centerline
  float halfLeftM = 6.5f;
  float halfRightM = 6.5f;
  float distToLeftEdgeM = 0.0f;  // + = inside track, - = past left kerb
  float distToRightEdgeM = 0.0f; // + = inside track, - = past right kerb
  float distToEdgeM = 0.0f;      // min(left, right); negative = past kerb
  float strictMarginM = 1.5f;
  float marginToPenaltyM = 0.0f; // distToEdgeM + strictMarginM (< 0 = penalty)
  char nearSide = 'C';           // 'L', 'R', or 'C'
  bool hasPitDist = false;
  float pitDistM = 0.0f;
  bool hasSfDist = false;
  float sfDistM = 0.0f;
  uint16_t shapeCount = 0;
};
// ============================================================================
// FOLLOW-THE-FINGER GESTURE COMPOSITOR (1:1 HORIZONTAL & VERTICAL SLIDES)
// ============================================================================
enum FingerDragKind : uint8_t {
  FDRAG_NONE = 0,
  FDRAG_VIEW_H,          // Driving Views 0..4 horizontal carousel
  FDRAG_MENU_TAB_H,      // Paddock Menu STAGES/SETUP/DEBUG horizontal carousel
  FDRAG_BLE_TAB_H,       // BLE Overlay OBD/PHONE/CAM horizontal carousel
  FDRAG_MENU_PULL_DOWN,  // Pull Setup Menu down from top over HUD
  FDRAG_OVERLAY_PUSH_UP, // Push active Menu / BLE drawer up offscreen
  FDRAG_RECCE_PULL_UP,   // Pull Recce Builder up from bottom over HUD
  FDRAG_RECCE_PUSH_DOWN, // Push Recce Builder down offscreen
  FDRAG_BLOCKED_BOUNCE   // Elastic bounce if Recce pulled in Drag stage
};
struct FingerDragRenderJob {
  bool active = false;
  bool needTarget = false;
  bool swapAB = false; // false: base->snapA, target->snapB; true:
                       // base->snapB, target->snapA
  HudDisplayNote note = {};
};

// Shared cross-module state variables
extern bool s_quickLegendOpen;
extern bool s_handoverPromptActive;
extern bool s_handoverDismissed;
extern bool s_handoverBootPrimed;
extern float s_handoverStillSec;
extern bool s_preflightVisible;
extern uint32_t s_text10HzBucket;
extern float s_latchedDeltaSec;
extern float s_latchedElapsedSec;
extern bool s_text10HzValid;
extern GranularCfg g_granularCfg;
extern std::atomic<bool> s_saveGranularReq;
extern std::atomic<bool> s_gnssCfgDirty;
extern std::atomic<bool> s_pmicCfgDirty;
extern std::atomic<bool> s_saveSettingsReq;
extern std::atomic<bool> s_backupCfgFsReq;
extern bool s_nvsMissingCalBackup;
extern bool s_lapDebugOpen;
extern uint8_t s_lapDebugPage;
extern HUDState S;
extern SemaphoreHandle_t xDataMutex;
extern SemaphoreHandle_t xWireMutex;
extern SemaphoreHandle_t xSdMutex;
extern LilyGo_AMOLED amoled;
extern LGFX_Sprite canvas;
extern HudRgb leds[TOTAL_LEDS];
extern HudLedBus ledBus;
extern uint8_t GAMMA22[256];
extern HardwareSerial GPSSerial;
extern SFE_UBLOX_GNSS_SERIAL ublox;
extern Bmi088 *bmi;
extern uint8_t s_bmiAccelAddr;
extern uint8_t s_bmiGyroAddr;
extern bool s_imuCalSaved;
extern hud_pure::ImuGravityFilter s_imuGravFilter;
extern hud_pure::VelocityFusionFilter s_velFusion;
extern hud_pure::ImuMountYawEstimator s_imuYawEst;
extern hud_pure::ShortDeadReckoner s_shortDr;
extern hud_pure::TrackPoseFusion2D s_poseFusion;
extern float s_lastSavedYawDeg;
extern int8_t s_lastSavedPoseYawSign;
extern hud_pure::GnssJitterTracker s_gnssJitter;
extern bool s_canvasReady;
extern volatile bool s_sleepRequested;
extern std::atomic<bool> s_sleepPhaseFlag;
extern uint8_t s_lapSyncShownFrames;
extern std::atomic<bool> s_fsCacheRefreshReq;
extern std::atomic<bool> s_sensorParked;
extern TaskHandle_t hCore1FsBgTask;
extern std::atomic<bool> s_fsBgParked;
extern bool s_sleepConfirmArmed;
extern uint32_t s_emptyDataConfirmUntilMs;
extern uint32_t s_delRecceConfirmUntilMs;
extern int16_t s_delRecceConfirmIdx;
extern uint32_t s_trackActionConfirmUntilMs;
extern uint32_t s_pitLapsClearConfirmUntilMs;
extern char s_pitOpenTrackGroup[24];
extern volatile bool s_wipeRecordedDataReq;
extern volatile bool s_saveFaultsReq;
extern volatile bool s_saveBattNvsReq;
extern volatile bool s_zeroImuReq;
extern volatile bool s_clearFaultsReq;
extern volatile uint32_t g_lastGnssRxMs;
extern volatile uint32_t s_hazardPulseSeq;
extern volatile bool s_hazardPulseDanger;
extern volatile uint8_t s_touchSwipeHintMode;
extern volatile float s_touchSwipePct;
extern uint8_t s_pendingAmoledBrt;
extern bool s_alarmDemoLoopOn;
extern uint8_t s_alarmDemoStep;
extern bool s_rtcWasVbusOnSleep;
extern uint8_t s_rtcSleepBattPct;
extern TaskHandle_t hSensorTask;
extern const float GEAR_MAX_KPH[7];
extern volatile bool s_reprobeBattReq;
extern volatile bool s_maxChgOverrideVol;
extern TouchCalData s_touchCal;
extern int16_t s_lastRawTouchX;
extern int16_t s_lastRawTouchY;
extern int16_t s_lastCalTouchX;
extern int16_t s_lastCalTouchY;
extern uint8_t s_touchCalStep;
extern bool s_touchCalWaitRelease;
extern uint32_t s_touchCalHoldStartMs;
extern int32_t s_touchCalAccX;
extern int32_t s_touchCalAccY;
extern uint16_t s_touchCalAccN;
extern int16_t s_touchCalPt0X;
extern int16_t s_touchCalPt0Y;
extern int16_t s_touchCalPt1X;
extern int16_t s_touchCalPt1Y;
extern int16_t s_touchCalLastErrPx;
extern bool s_touchCalTouchDown;
extern bool s_canvasHasLiveFrame;
extern uint8_t s_imuCalStep;
extern volatile bool s_imuCalCaptureReq;
extern volatile bool s_imuCalSampleReady;
extern float s_imuCalLiveRawA[3];
extern float s_imuCalLiveRawW[3];
extern float s_imuCalCapA[3];
extern float s_imuCalCapW[3];
extern float s_imuCalCapSpreadG;
extern float s_imuCalCapMaxW;
extern float s_imuCalPoseA[3][3];
extern float s_imuCalPoseW0[3];
extern float s_imuCalCandR[9];
extern float s_imuCalCandGyroBias[3];
extern float s_imuCalCandOrthoErr;
extern char s_imuCalErrMsg[44];
extern uint32_t s_imuCalErrUntilMs;
extern float s_imuRotMatFast[9];
extern double s_lastGnssLat;
extern double s_lastGnssLon;
extern float s_lastGnssAlt;
extern int32_t s_lastFallbackSeq;
extern uint32_t s_recceRunSnapRev;
extern uint16_t s_recceRunSnapCnt;
extern bool s_wakeHoldCompleted;
extern uint16_t s_gnssDbdSavedEntries;
extern uint16_t s_gnssDbdRestoredEntries;
extern volatile bool s_gnssDbdDumpReq;
extern volatile bool s_ledBenchDiagReq;
extern bool s_ledWalkDiag;
extern std::atomic<uint32_t> s_ubxPvtCbCount;
extern uint8_t s_ubxConstellProfile;
extern uint8_t s_ubxProtoVerHi;
extern uint8_t s_ubxProtoVerLo;
extern TrackTrailPt s_trackTrail[TRACK_TRAIL_CAP];
extern uint16_t s_trackTrailCount;
extern uint16_t s_trackTrailHead;
extern double s_trackTrailRefLat;
extern double s_trackTrailRefLon;
extern char s_trackTrailId[20];
extern portMUX_TYPE s_trackTrailMux;
extern volatile bool s_pollMonRfReq;
extern bool s_recordingLiveHitRects;
extern MenuScrollState s_menuScroll;
extern MenuScrollSurface s_menuSurf;
extern ViewPartialCache s_vpCache;
extern HUDState *s_renderSnapPtr;
extern HUDState *s_dragSnapStatePtr;
extern FingerDragKind s_fDragKind;
extern float s_fDragOff;
extern bool s_fAnimActive;
extern volatile bool s_touchDownLive;
extern volatile bool s_tpIrqLatched;

#define s_renderSnap (*s_renderSnapPtr)
#define s_dragSnapState (*s_dragSnapStatePtr)

// Shared cross-module function prototypes
void hudOnLapCompleted(const CompletedLapSummary &lap);
void hudTriggerLapSyncMarker(uint16_t lapNum, uint32_t crossMs, char *outCode,
                             size_t outCap);
bool hudGetLapSyncMarkerSnapshot(uint32_t nowMs, char *outCode,
                                        size_t outCap,
                                        uint32_t *outSeq = nullptr,
                                        uint8_t *outFrames = nullptr);
void hudUpdateFsUsageCacheFromBytes(size_t totalBytes, size_t usedBytes);
void hudRefreshLittleFsUsageCache();
void hudGetCachedFsUsage(uint8_t &outUsedPct, uint32_t &outFreeKb,
                                uint32_t &outTotalKb, bool &outValid);
void hudMaybeShowLowStorageToastLocked(bool isEs);
void queueDeferredBleOp(DeferredBleOp op, int16_t arg = 0);
void drainDeferredBleOps();
void showHudSevereAlert(const char *title, const char *subtitle,
                        uint16_t accentCol, uint32_t durMs, uint8_t iconKind);
void dismissHudSevereAlert();
bool getHudSevereAlertSnapshot(uint32_t nowMs,
                                      HudSevereAlertState &out);
bool isHudSevereAlertActive(uint32_t nowMs);
void startAlarmDemoLoopLocked(uint32_t nowMs);
void stopAlarmDemoLoopLocked(bool toastOn = false);
void stepAlarmDemoLoopLocked(uint32_t nowMs, bool calActive = false);
void pushCanvasToAmoled();
void hudSetTransferUiProgress(uint8_t kind, const char *fileName,
                              uint32_t bytesDone, uint32_t bytesTotal,
                              bool saving, const char *detail);
void hudFinishTransferUi(bool ok, const char *detail, uint32_t holdMs);
bool hudGetTransferUiSnap(uint32_t nowMs, HudXferUiSnap &out);
bool hudIsTransferUiActive(uint32_t nowMs);
hud_pure::ChargePopupState hudGetChargePopupSnap();
void hudSetChargePopupSnap(const hud_pure::ChargePopupState &st);
void initGamma22Lut();
uint8_t gammaScale(uint8_t ch, float intensity);
bool probeTmp117(uint8_t *outAddr);
bool readTmp117C(uint8_t addr, float *outC);
bool setSy6970RegMasked(uint8_t reg, uint8_t clearMask,
                               uint8_t setBits);
bool setSy6970FastChargeMa(uint16_t ma);
void enforceSy6970InputLimit3250Locked();
bool hudIsSy6970VbusPresentLocked();
bool hudProbeSy6970BatteryLocked();
void initSy6970Safe(bool tmpPresent);
float ocvToVtc6Soc(float ocvV);
ThermalChargePlan calcThermalChargeTargetMa(bool tmpPresent, float battC,
                                                   float pcbC, float coreC,
                                                   bool wasPaused);
bool isTouchCalSane(const TouchCalData &c);
void applyTouchCalibration(int16_t rawX, int16_t rawY,
                                         int16_t &outX, int16_t &outY);
bool hudBlockUnsafeWhileDrivingLocked();
void startTouchCalibrationLocked();
void resetTouchCalibrationLocked();
void hudPlayUiTone(uint16_t freqHz, uint16_t durMs, float vol);
void hudPlayUiToneEx(uint16_t freqHz, uint16_t durMs, float vol,
                     uint8_t repeats, uint16_t gapMs);
void hudExitRecceIfActiveLocked();
void hudPersistReassignedLapsLocked(uint8_t fromIdx, uint8_t toIdx,
                                    float newToBestSec, const char *fromTag,
                                    uint16_t matchLapNum, float matchLapSec,
                                    const char *toName, const char *toTag);
bool saveCalibrationBackupToLittleFs(bool abortOnSleep = true);
bool restoreCalibrationBackupFromLittleFs();
void saveSettingsNvs();
void loadSettingsNvs();
void saveBattNvs();
void loadBattNvs(float bootOcvV);
void saveFaultsNvs();
void loadAndRecordBootFaultNvs();
void clearFaultsNvs();
float fmtSpeed(float kph, bool imp = S.unitsImperial);
const char *speedUnitStr(bool imp = S.unitsImperial);
void resetStageRunState(bool keepSpeed = false);
void stopActiveStageRunLocked(const char *toastMsg = "RUN STOPPED",
                              bool discardLog = false);
void hudSelectDriverUnifiedLocked(uint8_t idx, bool discardLog = false);
void cycleDeltaTargetModeLocked();
void hudToggleTrackReverseDirLocked(bool withTone = true);
void selectStage(uint8_t idx);
void hudSetFreeStageTypeLocked(StageType targetType);
void hudCycleFreeStageTypeLocked();
void hudToggleFreeGateModeLocked();
void hudToggleStageFlagLocked(uint8_t idx, bool isFinish);
void hudToggleStageFlagFromRecce(bool isFinish);
void hudCycleCodriverTimingLocked();
bool hudRecceHasModToken(const char *mods, const char *tok);
const char *hudRecceLinkToken(const char *mods);
void hudFormatModsForAudio(const char *mods, char *dst, size_t dstSz,
                                  bool stripIntoForFlag);
void hudRepeatLastPacenoteLocked();
bool hudHasTimingGpsLock(const HUDState &s);
void startStageCountdown();
void releaseStageLaunchNow();
void releaseDeepSleepPinHoldsGlitchFree();
bool probeSy6970OffVbusQuick();
void sy6970StopAdcRaw();
void readSy6970OffChargeInfo(uint8_t &outPct, bool &outFull,
                                    bool &outChgOff);
void renderChargeLedRingFrame(uint8_t pct, bool isFull,
                                     uint32_t elapsedMs, uint32_t durMs);
void armDeepSleepWakeupsAndSleep(bool waitFingerRelease,
                                        bool keepExistingHold = false);
void enterDeepSleep();
void setGammaLed(uint8_t idx, uint8_t r, uint8_t g, uint8_t b,
                        float inten);
bool cst226WakePollTouched(bool &outExplicitLift);
void verifyTouchLongPressWakeOrResleep();
void thermalStressEnsureBurnTasks();
#if HUD_LED_DRIVER_HD107S
void runStandaloneLedBenchDiag();
#endif
HudLedTestInfo hudGetLedTestInfo(float ledTestTimerSec, bool isEs);
void updateHardwareLeds(const HUDState &st);
void updatePeakGTelemetry();
void hudTriggerHazardFlash(bool isDanger);
void hudPlaySensorAlarmTone(SensorAlertLevel lvl);
void hudRequestObdDtcClear();
void computeEvPowerAndBraking(float longG, float speedKph,
                              bool keepCanKw = false, float dtSec = 0.0f);
void updateChassisAidStates(uint32_t nowMs);
void hudApplyEvPresetLocked(uint8_t idx);
void hudSetVehHealthPresetLocked(VehHealthSimPreset preset);
void refreshDemoTrackPolylineOffLock();
void stepDemoPhysics(float dt, uint32_t nowMs);
float gpsDistApproxM(double lat1, double lon1, double lat2,
                            double lon2);
bool ubloxConstellationsMatchRam(bool twoGnss = false,
                                        uint16_t maxWaitMs = 80);
bool configureUbloxM10Constellations(uint16_t maxWaitMs = 200,
                                            bool twoGnss = false,
                                            uint8_t layer = VAL_LAYER_RAM_BBR);
bool configureUbloxM10Sensitivity(bool highRateDrive,
                                         uint16_t maxWaitMs = 150,
                                         uint8_t layer = VAL_LAYER_RAM);
bool applyUbloxAcq1Mode(uint16_t maxWaitMs = 80,
                               uint8_t layer = VAL_LAYER_RAM);
bool applyUbloxDualMode(bool movingDyn, bool highRate18Hz,
                               uint16_t maxWaitMs = 60,
                               uint8_t layer = VAL_LAYER_RAM,
                               bool enableHighRateNavSat = true);
bool applyUbloxDrag25Mode(bool enableDrag25, bool fallbackMovingDyn,
                                 bool fallback18Hz, uint16_t maxWaitMs = 80,
                                 bool enableHighRateNavSat = true);
bool ubloxReadNavigationDatabaseToLittleFs(uint16_t maxWaitMs = 2200,
                                                  bool abortOnSleep = true);
bool initUbloxM10(bool bootDrive, uint32_t &outBaud);
void clearTrackTrail(const char *trackId = "");
void appendTrackTrailSample(const char *trackId, double lat, double lon,
                                   float speedKph, double refLat,
                                   double refLon);
uint8_t hudCalcHwWarnMask(const HUDState &hs);
void sensorTelemetryTask(void * /*pvParameters*/);
void drawTurnArrow(int cx, int cy, const char *dir, uint16_t color);
void drawMiniTurnArrow(int cx, int cy, const char *dir, uint16_t color);
void drawStatusPill(int rightX, int y, const char *txt, uint16_t bgCol,
                    uint16_t brdCol, uint16_t txtCol, int minW, bool nightOn);
uint8_t nextFriendsDrivingView(uint8_t curView, int8_t dir);
void cycleDrivingView(int8_t dir);
void getSensorCueRect(uint8_t activeView, int &x, int &y, int &w,
                                    int &h);
void
evaluateVehicleSensorAlerts(const HUDState &hs,
                            VehicleSensorAlert out[MAX_SENSOR_ALERTS],
                            uint8_t &outCount);
void stepSensorAlarmPopup(float dt);
void drawSensorCuePill(const HUDState &hs,
                              const VehicleSensorAlert *alerts, uint8_t count);
void renderSensorAlarmPopup(const HUDState &hs,
                                   const VehicleSensorAlert *alerts,
                                   uint8_t count);
void drawMenuIcon(LGFX_Sprite &c, MenuIconId id, int cx, int cy, int r,
                         uint16_t fg, uint16_t bg);
void setSatBadgeHitRect(int16_t x, int16_t y, int16_t w, int16_t h);
void clearSatBadgeHitRect();
bool isTouchOnSatBadge(int16_t tx, int16_t ty);
int drawHudStatusBadges(int rightX, int y, const HUDState &st,
                        int minLeftX = 0);
void drawFrictionCircle(const HUDState &st);
void renderBleOverlay(const HUDState &st);
void stepMenuScrollAnimLocked(float dtSec);
void releaseMenuSurfBuf();
void drawHudStatusStrip(const HUDState &hs, int y, int h,
                               uint16_t bgCol);
void renderPaddockMenu(const HUDState &st);
HudDisplayNote resolveActiveHudNote(const StageDef &st,
                                           const HUDState &hs);
void drawHoldPreviewOverlay(const HUDState &hs);
void drawLedTestOverlay(const HUDState &hs);
void renderView4CarVitals(const HUDState &hs,
                                 const VehicleSensorAlert *alerts,
                                 uint8_t alertCount);
void renderDebugHudOverlay(const HUDState &hs);
void renderGpsDebugOverlay(const HUDState &hs);
void executePitKbKeyActionLocked(uint8_t idx);
uint8_t hudStageBrowserCount();
bool hudStageBrowserResolve(uint8_t pos, bool &outIsStageTrack,
                                   int16_t &outIndex);
void renderPitOverlay(const HUDState &st);
void renderBootPostScreen(const HUDState &hs, bool earlyInit = false);
void pushSimpleBootIconSplash();
void stepBootPowerPhaseLocked(float dt);
bool noteUserActivityResetTimeoutLocked();
void stepScreenTimeoutLocked(float dt, bool fingerDragging = false);
bool hudUseView2TrackMap(const HUDState &hs, const StageDef &st);
void hudInvalidateViewportCache();
void renderView2TrackMap(const HUDState &hs, const StageDef &st, bool ng,
                                bool inStagesMenu = false,
                                bool v2AllowPartial = false,
                                bool *outBottomDirty = nullptr);
const HudAaFont &pickTabularNumFont(const char *str, int maxW, int maxH,
                                           const HudAaFont *const *fonts,
                                           int count);
void drawTabularNumText(LGFX_Sprite &c, const HudAaFont &f,
                               const char *str, int cx, int y, uint16_t fg,
                               uint16_t bg, int clipX = 0, int clipY = 0,
                               int clipW = 0, int clipH = 0);
bool shouldShowPitPreflight(const HUDState &hs, const StageDef &st);
void renderQuickLegendOverlay(const HUDState &hs);
void renderPitStintRecapOverlay(const HUDState &hs);
void renderReassignDriverOverlay(const HUDState &hs);
void handleReassignDriverTapLocked(int16_t tx, int16_t ty);
void renderCarMountPickerOverlay(const HUDState &hs);
void handleCarMountPickerTapLocked(int16_t tx, int16_t ty);
void handleLapDebugTapLocked(int16_t tx, int16_t ty);
void enterFirmwareUpdateBootloader();
void renderDisplayScene(const HUDState &hs,
                               const HudDisplayNote &preNote);
void renderHudToast(const HUDState &hs);
void renderSevereAlertOverlay(const HUDState &hs,
                                     const HudSevereAlertState &al,
                                     uint32_t nowMs);
void renderTouchCalOverlay();
void startImuCalibrationLocked();
void processImuCalCaptureLocked();
void renderImuCalOverlay(const HUDState &hs);
void renderLapSyncMarkerOverlay(const HUDState &hs, uint32_t nowMs);
void drawTransferOverlayCard(const HUDState &hs, const HudXferUiSnap &xf,
                                    uint32_t nowMs);
void hudRenderTransferOverlayImmediate();
void drawOnChargeBannerOverlay(const HUDState &hs, uint32_t nowMs);
void renderDisplayFrame(const HUDState &hs, const HudDisplayNote &preNote);
uint8_t
hudBuildFriendsCreatedDrivers(const HUDState &st,
                              uint8_t outIdx[MAX_DRIVER_PROFILES]);
void hudDispatchPhoneRemoteCmd(uint8_t opcode, uint8_t arg);
bool hudImportDriversJsonFromBle(const char *json, size_t len);
void hudFlushTelemetryLogNow();
bool hudImportCustomTrackJsonFromBle(const char *fileName, const char *json,
                                     size_t len);
bool hudImportStartFinishGateFromBle(const char *json, size_t len);
void checkHardwareButtons();
bool isAnyModalOverlayOpenLocked(uint32_t nowMs);
void releaseFingerDragLocked();
void stepFingerDragAnimLocked(float dtSec);
void renderFingerDragComposite(uint8_t brtVal);
bool renderMenuFastScrollDirect(const HUDState &st, uint8_t brtVal);
void IRAM_ATTR onTouchIrqFalling();
void pollTouchInput();
uint32_t calcUiVisualKey(const HUDState &s, uint32_t nowMs);

// Cross-TU linkage restored after Phase 2D split
extern std::atomic<bool> s_fwUpdateRebootReq;
uint8_t playOffChargingLedAnim(uint8_t pct, bool isFull, uint32_t durMs, bool allowWakeBreak, bool ledBusAlreadyReady, bool pollVbusDrop);
