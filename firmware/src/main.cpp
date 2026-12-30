/**
 * ============================================================================
 * LILYGO T4-S3 (ESP32-S3R8) 2.41" AMOLED MOTORSPORT RALLY & TRACK HUD
 * Production PlatformIO + FreeRTOS Firmware (Smart Recce + Stage Split)
 * ============================================================================
 */

#include <Arduino.h>
#include <FS.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <SPI.h>
#include <Wire.h>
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

#include "core/panic_rtc.h"

static std::atomic<bool> s_fwUpdateRebootReq{false};

#if !ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
#include <esp32-hal-tinyusb.h>
static void onUsbCdcLineCoding(void * /*arg*/, esp_event_base_t event_base,
                               int32_t event_id, void *event_data) {
  if (event_base == ARDUINO_USB_CDC_EVENTS &&
      event_id == ARDUINO_USB_CDC_LINE_CODING_EVENT && event_data) {
    const auto *data =
        static_cast<const arduino_usb_cdc_event_data_t *>(event_data);
    if (data->line_coding.bit_rate == 1200UL) {
      s_fwUpdateRebootReq.store(true, std::memory_order_release);
    }
  }
}
#endif

SET_LOOP_TASK_STACK_SIZE(12288);


#define DISPLAY_FAST_IMPLEMENTATION
#define USB_MSC_DRIVE_IMPLEMENTATION
#include "core/hud_runtime.h"


bool s_quickLegendOpen = false;
bool s_handoverPromptActive = false;
bool s_handoverDismissed = false;
bool s_handoverBootPrimed = false;
float s_handoverStillSec = 0.0f;
bool s_preflightVisible = true;
uint32_t s_text10HzBucket = 0;
float s_latchedDeltaSec = 0.0f;
float s_latchedElapsedSec = 0.0f;
bool s_text10HzValid = false;

GranularCfg g_granularCfg;
std::atomic<bool> s_saveGranularReq{false};
std::atomic<bool> s_gnssCfgDirty{false};
std::atomic<bool> s_pmicCfgDirty{false};

std::atomic<bool> s_saveSettingsReq{false};
std::atomic<bool> s_backupCfgFsReq{false};
bool s_nvsMissingCalBackup = false;
bool s_lapDebugOpen = false;
uint8_t s_lapDebugPage = 0;

void hudOnLapCompleted(const CompletedLapSummary &lap) {
  const float maxHoldSec =
      (float)constrain((int)g_granularCfg.lapHoldDurSec, 2, 8);
  if (S.track.lapHoldSec > maxHoldSec) {
    S.track.lapHoldSec = maxHoldSec;
  }
  updatePitRecapOnCompletedLap(lap);
  TrackSessionManager::instance().enqueueCompletedLap(lap);
  HudUsbDrive::instance().requestRefresh(false);
  char tBuf[20] = "";
  hud_pure::formatLapTimeMs(lap.lapSec, tBuf, sizeof(tBuf));
  const UiLang lang = S.uiLang;
  const char *badge = "";
  uint16_t col = COLOR_RED;
  if (S.track.lapHoldKind == 2) {
    badge = S.friendsModeLocked ? (lang == LANG_ES ? "¡NUEVO P1!" : "NEW P1!")
                                : hudTr(STR_BEATING_OVERALL, lang);
    col = COLOR_PURPLE;
  } else if (S.track.lapHoldKind == 1) {
    col = COLOR_EMERALD;
    if (lap.flag == LAP_VALID && S.track.bestLapSec > 0.0f &&
        fabsf(lap.lapSec - S.track.bestLapSec) < 0.002f) {
      badge = hudTr(STR_DRV_BEST, lang);
    }
  } else if (lap.flag != LAP_VALID) {
    badge = hudTr(TrackSessionManager::lapFlagStrId(lap.flag), lang);
  }
  char msg[48];
  if (S.track.overtakeBannerSec > 0.5f && S.track.overtakeNewPos > 0) {
    if (S.track.overtakeNewPos == 1 && S.track.overtakeBeatenTag[0]) {
      snprintf(msg, sizeof(msg),
               lang == LANG_ES ? "[%s] ¡P1! -%.2fs A %s"
                               : "[%s] NEW P1! -%.2fs VS %s",
               lap.driverTag, (double)S.track.overtakeMarginSec,
               S.track.overtakeBeatenTag);
    } else if (S.track.overtakeBeatenTag[0]) {
      snprintf(msg, sizeof(msg),
               lang == LANG_ES ? "[%s] SUBE P%u · -%.2fs A %s"
                               : "[%s] UP TO P%u! -%.2fs VS %s",
               lap.driverTag, (unsigned)S.track.overtakeNewPos,
               (double)S.track.overtakeMarginSec, S.track.overtakeBeatenTag);
    } else {
      snprintf(msg, sizeof(msg), "[%s] P%u · %s", lap.driverTag,
               (unsigned)S.track.overtakeNewPos, tBuf);
    }
    col = (S.track.overtakeNewPos == 1) ? COLOR_PURPLE : COLOR_EMERALD;
  } else if (S.friendsModeLocked && S.track.lapHoldKind == 2) {
    snprintf(msg, sizeof(msg), "[%s] %s %s", lap.driverTag, badge, tBuf);
  } else if (badge[0] != '\0') {
    snprintf(msg, sizeof(msg), "[%s] L%u · %s · %s", lap.driverTag,
             (unsigned)lap.lapNum, tBuf, badge);
  } else {
    snprintf(msg, sizeof(msg), "[%s] L%u · %s", lap.driverTag,
             (unsigned)lap.lapNum, tBuf);
  }
  showHudToast(msg, hudCol(col), 2400);
}

// ============================================================================
// GLOBAL HARDWARE OBJECTS & SYNCHRONIZATION
// ============================================================================
HUDState S;
SemaphoreHandle_t xDataMutex = nullptr;
SemaphoreHandle_t xWireMutex = nullptr;
SemaphoreHandle_t xSdMutex = nullptr;

LilyGo_AMOLED amoled;
LGFX_Sprite canvas;
HudRgb leds[TOTAL_LEDS];
HudLedBus ledBus;
uint8_t GAMMA22[256];

HardwareSerial GPSSerial(1);
SFE_UBLOX_GNSS_SERIAL ublox;
Bmi088 *bmi = nullptr;
uint8_t s_bmiAccelAddr = 0x18;
uint8_t s_bmiGyroAddr = 0x68;
bool s_imuCalSaved = false;
hud_pure::ImuGravityFilter s_imuGravFilter;
hud_pure::VelocityFusionFilter s_velFusion;
hud_pure::ImuMountYawEstimator s_imuYawEst;
hud_pure::ShortDeadReckoner s_shortDr;
hud_pure::TrackPoseFusion2D s_poseFusion;
float s_lastSavedYawDeg = 0.0f;
int8_t s_lastSavedPoseYawSign = 0;
hud_pure::GnssJitterTracker s_gnssJitter;
bool s_canvasReady = false;
volatile bool s_sleepRequested = false;
std::atomic<bool> s_sleepPhaseFlag{false};
static char s_lapSyncCode[20] = "";
static uint32_t s_lapSyncStartMs = 0;
static uint32_t s_lapSyncExpireMs = 0;
static uint32_t s_lapSyncSeq = 0;
uint8_t s_lapSyncShownFrames = 0;

static uint8_t s_fsUsedPct = 0;
static uint32_t s_fsFreeKb = 0;
static uint32_t s_fsTotalKb = 0;
static bool s_fsStatsValid = false;
std::atomic<bool> s_fsCacheRefreshReq{false};

void hudTriggerLapSyncMarker(uint16_t lapNum, uint32_t crossMs, char *outCode,
                             size_t outCap) {
  char lapCode[12] = "";
  char pillCode[20] = "";
  const uint16_t stintNum = (S.activeStintNum > 0U) ? S.activeStintNum : 1U;
  hud_pure::formatLapSyncCode(lapNum, crossMs, lapCode, sizeof(lapCode));
  hud_pure::formatStintLapSyncCode(stintNum, lapNum, crossMs, pillCode,
                                   sizeof(pillCode));
  const uint32_t nowMs = millis();
  portENTER_CRITICAL(&hudFastMux());
  strlcpy(s_lapSyncCode, pillCode, sizeof(s_lapSyncCode));
  s_lapSyncStartMs = nowMs;
  s_lapSyncExpireMs = nowMs + LAP_SYNC_PILL_MS;
  s_lapSyncShownFrames = 0;
  s_lapSyncSeq++;
  portEXIT_CRITICAL(&hudFastMux());
  if (outCode && outCap > 0U) {
    strlcpy(outCode, lapCode, outCap);
  }
  Serial.printf("[LAP_SYNC] %s t=%lu\n", pillCode, (unsigned long)crossMs);
}

bool hudGetLapSyncMarkerSnapshot(uint32_t nowMs, char *outCode,
                                        size_t outCap,
                                        uint32_t *outSeq,
                                        uint8_t *outFrames) {
  char code[20] = "";
  uint32_t startMs = 0;
  uint32_t expMs = 0;
  uint32_t seq = 0;
  uint8_t shown = 0;
  portENTER_CRITICAL(&hudFastMux());
  strlcpy(code, s_lapSyncCode, sizeof(code));
  startMs = s_lapSyncStartMs;
  expMs = s_lapSyncExpireMs;
  seq = s_lapSyncSeq;
  shown = s_lapSyncShownFrames;
  portEXIT_CRITICAL(&hudFastMux());
  const bool withinTime = ((int32_t)(expMs - nowMs) > 0);
  const bool withinHardCap = ((uint32_t)(nowMs - startMs) < LAP_SYNC_HARD_CAP_MS);
  const bool needMinFrames = (shown < LAP_SYNC_MIN_FRAMES) && withinHardCap;
  const bool active = (code[0] != '\0' && (withinTime || needMinFrames));
  if (outSeq)
    *outSeq = seq;
  if (outFrames)
    *outFrames = shown;
  if (active && outCode && outCap > 0U) {
    strlcpy(outCode, code, outCap);
  }
  return active;
}

void hudUpdateFsUsageCacheFromBytes(size_t totalBytes, size_t usedBytes) {
  const uint32_t totKb = (uint32_t)(totalBytes / 1024U);
  const size_t freeBytes =
      (totalBytes > usedBytes) ? (totalBytes - usedBytes) : 0U;
  const uint32_t freeKb = (uint32_t)(freeBytes / 1024U);
  const uint8_t usedPct =
      (totalBytes > 0U)
          ? (uint8_t)constrain((int)(((uint64_t)usedBytes * 100ULL +
                                      (uint64_t)(totalBytes / 2U)) /
                                     (uint64_t)totalBytes),
                               0, 100)
          : 0U;
  portENTER_CRITICAL(&hudFastMux());
  s_fsTotalKb = totKb;
  s_fsFreeKb = freeKb;
  s_fsUsedPct = usedPct;
  s_fsStatsValid = (totalBytes > 0U);
  portEXIT_CRITICAL(&hudFastMux());
}

void hudRefreshLittleFsUsageCache() {
  if (!S.littleFsOk)
    return;
  if (xSdMutex) {
    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(150)) == pdTRUE) {
      const size_t tot = LittleFS.totalBytes();
      const size_t used = LittleFS.usedBytes();
      xSemaphoreGive(xSdMutex);
      hudUpdateFsUsageCacheFromBytes(tot, used);
    }
  } else {
    hudUpdateFsUsageCacheFromBytes(LittleFS.totalBytes(), LittleFS.usedBytes());
  }
}

void hudGetCachedFsUsage(uint8_t &outUsedPct, uint32_t &outFreeKb,
                                uint32_t &outTotalKb, bool &outValid) {
  portENTER_CRITICAL(&hudFastMux());
  outUsedPct = s_fsUsedPct;
  outFreeKb = s_fsFreeKb;
  outTotalKb = s_fsTotalKb;
  outValid = s_fsStatsValid;
  portEXIT_CRITICAL(&hudFastMux());
}

void hudMaybeShowLowStorageToastLocked(bool isEs) {
  if (!S.littleFsOk)
    return;
  uint8_t usedPct = 0;
  uint32_t freeKb = 0, totKb = 0;
  bool valid = false;
  hudGetCachedFsUsage(usedPct, freeKb, totKb, valid);
  if (!valid)
    return;
  const uint8_t freePct = (usedPct <= 100U) ? (uint8_t)(100U - usedPct) : 0U;
  if (freePct < 5U || freeKb < 128UL) {
    char msg[48];
    snprintf(msg, sizeof(msg),
             isEs ? "FLASH CRIT: %luKB LIBRE (%u%%)"
                  : "FLASH CRIT: %luKB FREE (%u%%)",
             (unsigned long)freeKb, (unsigned)freePct);
    showHudToast(msg, hudCol(COLOR_RED), 2400);
  } else if (freePct < 20U || freeKb < 512UL) {
    char msg[48];
    snprintf(msg, sizeof(msg),
             isEs ? "FLASH BAJA: %luKB LIBRE (%u%%)"
                  : "LOW FLASH: %luKB FREE (%u%%)",
             (unsigned long)freeKb, (unsigned)freePct);
    showHudToast(msg, hudCol(COLOR_AMBER), 2200);
  }
}
std::atomic<bool> s_sensorParked{false};
TaskHandle_t hCore1FsBgTask = nullptr;
std::atomic<bool> s_fsBgParked{false};
bool s_sleepConfirmArmed = false;
uint32_t s_emptyDataConfirmUntilMs = 0;
uint32_t s_delRecceConfirmUntilMs = 0;
int16_t s_delRecceConfirmIdx = -1;
uint32_t s_trackActionConfirmUntilMs = 0;
uint32_t s_pitLapsClearConfirmUntilMs = 0;
char s_pitOpenTrackGroup[24] = "";
volatile bool s_wipeRecordedDataReq = false;
static DeferredBleCmd s_defBleQ[16] = {};
static uint8_t s_defBleHead = 0;
static uint8_t s_defBleTail = 0;
static uint8_t s_defBleCount = 0;
static portMUX_TYPE s_defBleMux = portMUX_INITIALIZER_UNLOCKED;

void queueDeferredBleOp(DeferredBleOp op, int16_t arg) {
  portENTER_CRITICAL(&s_defBleMux);
  if (s_defBleCount < 16U) {
    s_defBleQ[s_defBleTail] = {op, arg};
    s_defBleTail = (uint8_t)((s_defBleTail + 1U) % 16U);
    s_defBleCount++;
  }
  portEXIT_CRITICAL(&s_defBleMux);
}

void drainDeferredBleOps() {
  for (;;) {
    DeferredBleCmd cmd = {DEF_BLE_NONE, 0};
    portENTER_CRITICAL(&s_defBleMux);
    if (s_defBleCount > 0U) {
      cmd = s_defBleQ[s_defBleHead];
      s_defBleHead = (uint8_t)((s_defBleHead + 1U) % 16U);
      s_defBleCount--;
    }
    portEXIT_CRITICAL(&s_defBleMux);
    if (cmd.op == DEF_BLE_NONE)
      break;
    switch (cmd.op) {
    case DEF_OBD_SCAN:
      BleObdEngine::instance().startScan((uint32_t)max<int16_t>(1, cmd.arg));
      break;
    case DEF_OBD_CONNECT_CAND:
      BleObdEngine::instance().connectCandidate((int)cmd.arg);
      break;
    case DEF_OBD_DISCONNECT:
      BleObdEngine::instance().disconnectClient();
      break;
    case DEF_OBD_FORGET:
      BleObdEngine::instance().forgetBond();
      break;
    case DEF_PHN_SCAN:
      PhoneBridgeEngine::instance().startScan(
          (uint32_t)max<int16_t>(1, cmd.arg));
      break;
    case DEF_PHN_CONNECT_CAND:
      PhoneBridgeEngine::instance().connectCandidate((int)cmd.arg);
      break;
    case DEF_PHN_ARM_ADV:
      PhoneBridgeEngine::instance().armAdvertisingWait(cmd.arg != 0);
      break;
    case DEF_PHN_FORGET:
      PhoneBridgeEngine::instance().forgetBond();
      break;
    case DEF_PHN_TOGGLE_ROUTE:
      PhoneBridgeEngine::instance().toggleRouteProfile();
      break;
    case DEF_PHN_TOGGLE_OUT:
      PhoneBridgeEngine::instance().toggleCopilotOut();
      break;
    case DEF_PHN_SET_OUT:
      PhoneBridgeEngine::instance().setDesiredAudioOut(cmd.arg != 0);
      break;
    case DEF_PHN_SAVE_PREFS:
      PhoneBridgeEngine::instance().savePrefs();
      break;
    case DEF_CAM_SCAN:
      CamBleEngine::instance().startScan((uint32_t)max<int16_t>(1, cmd.arg));
      break;
    case DEF_CAM_CONNECT_CAND:
      CamBleEngine::instance().connectCandidate((int)cmd.arg);
      break;
    case DEF_CAM_ARM_INSTA_ADV:
      CamBleEngine::instance().armInsta360RemoteAdv();
      break;
    case DEF_CAM_FORGET:
      CamBleEngine::instance().forgetBond();
      break;
    case DEF_CAM_TOGGLE_AUTOREC:
      CamBleEngine::instance().toggleAutoRec();
      break;
    case DEF_CAM_TOGGLE_HILIGHT:
      CamBleEngine::instance().toggleHilightSync();
      break;
    case DEF_CAM_TOGGLE_GPSPUSH:
      CamBleEngine::instance().toggleGpsPush();
      break;
    default:
      break;
    }
  }
}
volatile bool s_saveFaultsReq = false;
volatile bool s_saveBattNvsReq = false;
volatile bool s_zeroImuReq = false;
volatile bool s_clearFaultsReq = false;
volatile uint32_t g_lastGnssRxMs = 0;
volatile uint32_t s_hazardPulseSeq = 0;
volatile bool s_hazardPulseDanger = false;
volatile uint8_t s_touchSwipeHintMode =
    0; // Legacy hint mode (kept 0; live compositor handles drags)
volatile float s_touchSwipePct = 0.0f;
uint8_t s_pendingAmoledBrt = 255;
static HudSevereAlertState s_severeAlert;
static portMUX_TYPE s_severeAlertMux = portMUX_INITIALIZER_UNLOCKED;
bool s_alarmDemoLoopOn = false;
uint8_t s_alarmDemoStep = 0;
static uint32_t s_alarmDemoNextMs = 0;

void showHudSevereAlert(const char *title, const char *subtitle,
                        uint16_t accentCol, uint32_t durMs, uint8_t iconKind) {
  const uint32_t nowMs = millis();
  const uint32_t clampedMs = constrain((durMs * 55UL) / 100UL, 700UL, 1400UL);
  portENTER_CRITICAL(&s_severeAlertMux);
  s_severeAlert.active = true;
  s_severeAlert.seq++;
  s_severeAlert.startMs = nowMs;
  s_severeAlert.expireMs = nowMs + clampedMs;
  s_severeAlert.accentCol = accentCol ? accentCol : COLOR_RED;
  s_severeAlert.iconKind = iconKind;
  strlcpy(s_severeAlert.title, (title && title[0]) ? title : "WARNING",
          sizeof(s_severeAlert.title));
  strlcpy(s_severeAlert.subtitle, subtitle ? subtitle : "",
          sizeof(s_severeAlert.subtitle));
  portEXIT_CRITICAL(&s_severeAlertMux);
}

void dismissHudSevereAlert() {
  portENTER_CRITICAL(&s_severeAlertMux);
  s_severeAlert.active = false;
  s_severeAlert.expireMs = 0;
  portEXIT_CRITICAL(&s_severeAlertMux);
}

bool getHudSevereAlertSnapshot(uint32_t nowMs,
                                      HudSevereAlertState &out) {
  bool live = false;
  portENTER_CRITICAL(&s_severeAlertMux);
  if (s_severeAlert.active && (int32_t)(s_severeAlert.expireMs - nowMs) > 0) {
    out = s_severeAlert;
    live = true;
  } else if (s_severeAlert.active) {
    s_severeAlert.active = false;
  }
  portEXIT_CRITICAL(&s_severeAlertMux);
  return live;
}

bool isHudSevereAlertActive(uint32_t nowMs) {
  HudSevereAlertState tmp;
  return getHudSevereAlertSnapshot(nowMs, tmp);
}

static void fireAlarmDemoStepLocked(uint8_t step, uint32_t nowMs) {
  const bool isEs = (S.uiLang == LANG_ES);
  switch (step % ALARM_DEMO_STEP_COUNT) {
  case 0:
    AudioEngine::instance().enqueueTone(480, 95, 0.42f, 2, 45, true);
    showHudSevereAlert(isEs ? "FUERA DE PISTA" : "OFF TRACK",
                       isEs ? "VUELTA INVALIDADA" : "LAP INVALIDATED",
                       COLOR_RED, 2000UL, SEVERE_ICON_TRACK);
    break;
  case 1:
    AudioEngine::instance().enqueueTone(420, 110, 0.45f, 3, 45, true);
    showHudSevereAlert(isEs ? "FALLO DE GPS" : "GPS FAILURE",
                       isEs ? "MÓDULO GNSS OFFLINE" : "GNSS MODULE OFFLINE",
                       COLOR_RED, 2000UL, SEVERE_ICON_GNSS);
    break;
  case 2:
    AudioEngine::instance().enqueueTone(460, 100, 0.42f, 2, 45, true);
    showHudSevereAlert(isEs ? "SEÑAL GPS PERDIDA" : "GPS SIGNAL LOST",
                       isEs ? "DEAD RECKONING AGOTADO"
                            : "DEAD RECKONING EXPIRED",
                       COLOR_RED, 2000UL, SEVERE_ICON_GNSS);
    break;
  case 3:
    AudioEngine::instance().triggerUrgentFalseStart();
    showHudSevereAlert(isEs ? "SALIDA NULA" : "RED LIGHT FOUL",
                       isEs ? "SALIDA ANTICIPADA (ROJA)"
                            : "FALSE START DETECTED",
                       COLOR_RED, 2000UL, SEVERE_ICON_WARN);
    break;
  case 4:
    AudioEngine::instance().enqueueTone(420, 90, 0.45f, 2, 45, true);
    showHudSevereAlert(isEs ? "¡SALIDA ANTICIPADA!" : "JUMP START!",
                       isEs ? "MOVIMIENTO ANTES DE VERDE"
                            : "MOVED BEFORE GREEN",
                       COLOR_RED, 2000UL, SEVERE_ICON_WARN);
    break;
  case 5:
    AudioEngine::instance().enqueueTone(620, 110, 0.40f, 2, 70, false);
    showHudSevereAlert(isEs ? "BATERÍA CRÍTICA" : "CRITICAL BATTERY",
                       isEs ? "<=10% · BRILLO ATENUADO"
                            : "<=10% · SCREEN DIMMED",
                       COLOR_RED, 2000UL, SEVERE_ICON_BATT);
    break;
  default:
    AudioEngine::instance().enqueueTone(620, 90, 0.40f, 3, 45, true);
    showHudSevereAlert(isEs ? "MEMORIA LLENA" : "FLASH FULL",
                       isEs ? "NO GRABA · DESCARGA USB"
                            : "NOT RECORDING · DOWNLOAD USB",
                       COLOR_RED, 2000UL, SEVERE_ICON_FLASH);
    break;
  }
  s_alarmDemoNextMs = nowMs + 1800UL; // ~1.1s alert + 0.7s HUD gap
}

void startAlarmDemoLoopLocked(uint32_t nowMs) {
  s_alarmDemoLoopOn = true;
  s_alarmDemoStep = 0;
  S.powerPhase = PHASE_RUN;
  S.menuOpen = false;
  S.pitOverlayOpen = false;
  S.bleOverlayOpen = false;
  S.gpsDebugOpen = false;
  S.timeslipOpen = false;
  S.alarmForceOpen = false;
  S.alarmPopupVisible = false;
  fireAlarmDemoStepLocked(s_alarmDemoStep, nowMs);
}

void stopAlarmDemoLoopLocked(bool toastOn) {
  const bool wasOn = s_alarmDemoLoopOn;
  s_alarmDemoLoopOn = false;
  s_alarmDemoStep = 0;
  s_alarmDemoNextMs = 0;
  dismissHudSevereAlert();
  if (toastOn && wasOn) {
    showHudToast(S.uiLang == LANG_ES ? "DEMO ALARMAS: OFF" : "ALARM DEMO: OFF",
                 COLOR_CYAN, 950);
  }
}

void stepAlarmDemoLoopLocked(uint32_t nowMs, bool calActive) {
  if (!s_alarmDemoLoopOn)
    return;
  if (S.powerPhase == PHASE_SLEEP || S.runState == STATE_RUNNING ||
      S.runState == STATE_STAGING_COUNTDOWN || S.recce.active || S.menuOpen ||
      calActive) {
    s_alarmDemoLoopOn = false;
    dismissHudSevereAlert();
    return;
  }
  if (!isHudSevereAlertActive(nowMs) &&
      (int32_t)(nowMs - s_alarmDemoNextMs) >= 0) {
    s_alarmDemoStep = (uint8_t)((s_alarmDemoStep + 1U) % ALARM_DEMO_STEP_COUNT);
    fireAlarmDemoStepLocked(s_alarmDemoStep, nowMs);
  }
}

void pushCanvasToAmoled() {
  if (s_canvasReady && canvas.getBuffer() != nullptr) {
    DisplayFastEngine::instance().submitFrame(
        (const uint16_t *)canvas.getBuffer(), s_pendingAmoledBrt);
  }
}

static portMUX_TYPE s_xferUiMux = portMUX_INITIALIZER_UNLOCKED;
static HudXferUiSnap s_xferUiState;

void hudSetTransferUiProgress(uint8_t kind, const char *fileName,
                              uint32_t bytesDone, uint32_t bytesTotal,
                              bool saving, const char *detail) {
  portENTER_CRITICAL(&s_xferUiMux);
  s_xferUiState.kind = kind;
  s_xferUiState.active = (kind != XFER_UI_NONE);
  s_xferUiState.saving = saving;
  s_xferUiState.doneOk = false;
  s_xferUiState.doneErr = false;
  s_xferUiState.bytesDone = bytesDone;
  s_xferUiState.bytesTotal = bytesTotal;
  s_xferUiState.holdUntilMs = 0;
  if (fileName && fileName[0]) {
    strlcpy(s_xferUiState.fileName, fileName, sizeof(s_xferUiState.fileName));
  }
  if (detail && detail[0]) {
    strlcpy(s_xferUiState.detail, detail, sizeof(s_xferUiState.detail));
  }
  portEXIT_CRITICAL(&s_xferUiMux);
}

void hudFinishTransferUi(bool ok, const char *detail, uint32_t holdMs) {
  const uint32_t now = millis();
  portENTER_CRITICAL(&s_xferUiMux);
  s_xferUiState.active = false;
  s_xferUiState.saving = false;
  s_xferUiState.doneOk = ok;
  s_xferUiState.doneErr = !ok;
  if (ok && s_xferUiState.bytesTotal > 0) {
    s_xferUiState.bytesDone = s_xferUiState.bytesTotal;
  }
  s_xferUiState.holdUntilMs = now + holdMs;
  if (detail && detail[0]) {
    strlcpy(s_xferUiState.detail, detail, sizeof(s_xferUiState.detail));
  }
  portEXIT_CRITICAL(&s_xferUiMux);
}

bool hudGetTransferUiSnap(uint32_t nowMs, HudXferUiSnap &out) {
  portENTER_CRITICAL(&s_xferUiMux);
  out = s_xferUiState;
  const bool visible =
      out.active || (out.kind != XFER_UI_NONE && out.holdUntilMs != 0 &&
                     (int32_t)(out.holdUntilMs - nowMs) > 0);
  if (!visible && out.kind != XFER_UI_NONE && !out.active) {
    s_xferUiState.kind = XFER_UI_NONE;
    s_xferUiState.holdUntilMs = 0;
  }
  portEXIT_CRITICAL(&s_xferUiMux);
  return visible;
}

bool hudIsTransferUiActive(uint32_t nowMs) {
  HudXferUiSnap tmp;
  return hudGetTransferUiSnap(nowMs, tmp);
}

// ============================================================================
// 3-SECOND CHARGING INDICATOR STATE (OFF / SCREEN-OFF LED GAUGE & ON BANNER)
// ============================================================================
RTC_DATA_ATTR bool s_rtcWasVbusOnSleep = false;
RTC_DATA_ATTR uint8_t s_rtcSleepBattPct = 0;
static hud_pure::ChargePopupState s_chargePopup = {};

hud_pure::ChargePopupState hudGetChargePopupSnap() {
  hud_pure::ChargePopupState snap;
  portENTER_CRITICAL(&hudFastMux());
  snap = s_chargePopup;
  portEXIT_CRITICAL(&hudFastMux());
  return snap;
}

void hudSetChargePopupSnap(const hud_pure::ChargePopupState &st) {
  portENTER_CRITICAL(&hudFastMux());
  s_chargePopup = st;
  portEXIT_CRITICAL(&hudFastMux());
}

TaskHandle_t hSensorTask = nullptr;

// Demo / Course Physics Helpers
extern const float GEAR_MAX_KPH[7] = {0.0f,   52.0f,  88.0f, 126.0f,
                                      162.0f, 196.0f, 232.0f};

// ============================================================================
// NVS PERSISTENCE & STAGE HELPERS
// ============================================================================
void initGamma22Lut() {
  for (int i = 0; i < 256; i++) {
    float norm = (float)i / 255.0f;
    uint8_t v = (uint8_t)(powf(norm, 2.2f) * 255.0f + 0.5f);
    if (i > 0 && v == 0)
      v = 1;
    GAMMA22[i] = v;
  }
}

// Core 1 idle-gated background task for LittleFS exports/backups.
// Modest 6144 B stack avoids starving internal DRAM shared with NimBLE/DMA/USB.
static void core1FsBgTask(void * /*arg*/) {
  for (;;) {
    if (s_sleepPhaseFlag.load(std::memory_order_acquire) ||
        S.powerPhase == PHASE_SLEEP) {
      s_fsBgParked.store(true, std::memory_order_release);
      vTaskDelay(pdMS_TO_TICKS(50));
      continue;
    }
    s_fsBgParked.store(false, std::memory_order_release);
    ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(100));

    if (s_sleepPhaseFlag.load(std::memory_order_acquire) ||
        S.powerPhase == PHASE_SLEEP) {
      s_fsBgParked.store(true, std::memory_order_release);
      continue;
    }
    if (!S.littleFsOk)
      continue;

    RunState rs = STATE_IDLE;
    float spd = 0.0f;
    if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
      rs = S.runState;
      spd = S.speedKph;
      xSemaphoreGive(xDataMutex);
    } else {
      continue;
    }
    if (rs == STATE_RUNNING || rs == STATE_STAGING_COUNTDOWN || spd > 10.0f) {
      continue;
    }

    if (RecceEngine::instance().consumePendingExport()) {
      RecceEngine::instance().exportAllFormatsToSd(&s_sleepPhaseFlag);
    }
    if (!s_sleepPhaseFlag.load(std::memory_order_acquire)) {
      RecceEngine::instance().processPendingFsOps(&s_sleepPhaseFlag);
    }
    if (!s_sleepPhaseFlag.load(std::memory_order_acquire) &&
        s_backupCfgFsReq.exchange(false, std::memory_order_acq_rel)) {
      (void)saveCalibrationBackupToLittleFs(true);
    }
    vTaskDelay(1);
  }
}

// ============================================================================
// SYSTEM SETUP
// ============================================================================
void setup() {
  verifyTouchLongPressWakeOrResleep();
#if !ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
  // Expand TinyUSB CDC RX queue from default 256B to 4KB BEFORE Serial.begin()
  // so USBCDC actually allocates a 4KB rx_queue (calling after begin() keeps 256B).
  Serial.setRxBufferSize(4096);
  Serial.setTxTimeoutMs(25);
  // Disable Arduino USBCDC's DTR/RTS line-state bootloader trap
  // (Windows usbser.sys / SerialPort open+close trips it into COM4
  // DOWNLOAD mode). Preserve intentional 1200-baud touch via callback.
  Serial.enableReboot(false);
  Serial.onEvent(ARDUINO_USB_CDC_LINE_CODING_EVENT, onUsbCdcLineCoding);
#endif
  Serial.begin(115200);
  initGamma22Lut();

  xDataMutex = xSemaphoreCreateMutex();
  xWireMutex = xSemaphoreCreateMutex();
  xSdMutex = xSemaphoreCreateMutex();

  s_renderSnapPtr = (HUDState *)ps_calloc(1, sizeof(HUDState));
  if (!s_renderSnapPtr)
    s_renderSnapPtr = (HUDState *)calloc(1, sizeof(HUDState));
  if (s_renderSnapPtr)
    *s_renderSnapPtr = S;
  s_dragSnapStatePtr = (HUDState *)ps_calloc(1, sizeof(HUDState));
  if (!s_dragSnapStatePtr)
    s_dragSnapStatePtr = (HUDState *)calloc(1, sizeof(HUDState));
  if (s_dragSnapStatePtr)
    *s_dragSnapStatePtr = S;

  // 1. Switched 5.0V Boost Rail & Diode-Matrix Pushbuttons
  pinMode(PIN_5V_EN, OUTPUT);
  digitalWrite(PIN_5V_EN, HIGH);

  pinMode(PIN_BTN_1, INPUT_PULLUP);
  pinMode(PIN_BTN_2, INPUT_PULLUP);
  pinMode(PIN_BTN_3, INPUT_PULLUP);
  pinMode(PIN_BTN_BOOT, INPUT_PULLUP);

  // 2. Shared I2C Bus (CST226SE, SY6970, BMI088, optional TMP117) & QSPI
  // AMOLED
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
  amoled.beginAMOLED_241(true, true);
  pinMode(PIN_TP_INT, INPUT_PULLUP);
  attachInterrupt(digitalPinToInterrupt(PIN_TP_INT), onTouchIrqFalling,
                  FALLING);
  Wire.setClock(400000);
  amoled.setBrightness(0);

  canvas.setPsram(true);
  canvas.setColorDepth(16);
  s_canvasReady =
      (canvas.createSprite(SCREEN_WIDTH, SCREEN_HEIGHT) != nullptr &&
       canvas.getBuffer() != nullptr);
  if (!s_canvasReady) {
    Serial.println("[DISPLAY] LGFX canvas PSRAM sprite allocation FAILED.");
  }
  DisplayFastEngine::instance().begin(&amoled, 11, 18);

  // 3. Load NVS settings, Fault Log & TMP117 / SY6970 Power Init
  loadSettingsNvs();
  loadAndRecordBootFaultNvs();
  pushSimpleBootIconSplash();

  uint8_t detectedTmpAddr = 0;
  S.tmp117Present = probeTmp117(&detectedTmpAddr);
  S.tmp117Addr = detectedTmpAddr;
  initSy6970Safe(S.tmp117Present);
  if (S.chargeDisabled) {
    amoled.SY.disableCharge();
    setSy6970FastChargeMa(0);
    S.chargeLimitMa = 0U;
    S.isCharging = false;
  } else {
    S.chargeLimitMa =
        S.battPresent ? (S.tmp117Present ? BMS_MAX_CHARGE_MA : 1024U) : 0U;
  }
  S.amoledTempC = amoled.readCoreTemp();

  int bootReg0c = amoled.SY.readRegister(SY6970_REG_FAULT);
  if (bootReg0c >= 0) {
    uint8_t faultByte = (uint8_t)bootReg0c;
    S.pmicNtcStat = (uint8_t)(faultByte & 0x07U);
    S.pmicNtcFault = (S.pmicNtcStat != 0);
    S.pmicLiveFault = ((faultByte & 0xF8U) != 0);
    if ((faultByte & 0xF8U) != 0) {
      S.pmicFaultCount++;
      S.lastPmicFaultMask = faultByte;
      saveFaultsNvs();
    }
  } else {
    S.pmicLiveFault = true;
  }

  // Pre-allocate stint lap history pool in PSRAM before spawning Core 0 task
  initStintLapHistoryPool();

  S.vbusPresent = hudIsSy6970VbusPresentLocked();
  if (S.battPresent) {
    S.chgStatus = S.chargeDisabled ? 0 : (uint8_t)amoled.SY.chargeStatus();
    S.isCharging = (!S.chargeDisabled && S.vbusPresent &&
                    (S.chgStatus == 1 || S.chgStatus == 2));
    float bootMv = (float)amoled.getBattVoltage();
    if (bootMv > 2500.0f) {
      float rawPinV = bootMv / 1000.0f;
      S.battRawPinV = rawPinV;
      if (S.isCharging) {
        float bootChgMa = (float)amoled.SY.getChargeCurrent();
        if (bootChgMa < 50.0f)
          bootChgMa = (float)S.chargeLimitMa;
        float irDropV = min(0.224f, (bootChgMa / 1000.0f) * VTC6_IR_OHM);
        S.battV = constrain(rawPinV - irDropV, 2.80f, 4.22f);
      } else if (!S.vbusPresent && rawPinV > 2.50f) {
        S.battV = constrain(rawPinV + 0.42f * VTC6_EXT_PATH_OHM, 2.50f, 4.20f);
      } else {
        S.battV = min(4.20f, rawPinV);
      }
    }
    loadBattNvs(S.battV);
  } else {
    S.battV = 0.0f;
    S.battRawPinV = 0.0f;
    S.battPct = 0;
    S.chgStatus = 0;
    S.isCharging = false;
  }
#if !HUD_TESTING_DISABLE_ERRORS
  if (!S.faultBannerDismissed) {
    showHudToast(S.uiLang == LANG_ES ? "REINICIO ANÓMALO REG."
                                     : "ABNORMAL RESET LOGGED",
                 hudCol(COLOR_RED), 2200);
  }
#endif

  // 4. Mount Internal LittleFS Flash Partition ONLY (AudioEngine &
  // TrackDB use LittleFS)
  S.littleFsOk = LittleFS.begin(false, "/littlefs", 10, "spiffs");
  if (!S.littleFsOk) {
    Serial.println("[FS] LittleFS mount failed (format-on-fail disabled).");
  } else {
    hudRefreshLittleFsUsageCache();
    hudMaybeShowLowStorageToastLocked(S.uiLang == LANG_ES);
    if (s_nvsMissingCalBackup && restoreCalibrationBackupFromLittleFs()) {
      s_nvsMissingCalBackup = false;
      saveSettingsNvs();
      Serial.println("[CFG_BK] Restored calibration & car profiles from "
                     "/config_backup.json");
      showHudToast(S.uiLang == LANG_ES ? "CAL RESTAURADA DE FLASH"
                                       : "CAL RESTORED FROM FLASH",
                   COLOR_EMERALD, 2000);
    } else {
      if (xSdMutex && xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(200)) == pdTRUE) {
        hudLittleFsRecoverTmpIfDestMissingLocked(kConfigBackupPath);
        const bool bkExists = LittleFS.exists(kConfigBackupPath);
        xSemaphoreGive(xSdMutex);
        if (!bkExists) {
          s_backupCfgFsReq.store(true, std::memory_order_release);
        }
      } else if (!LittleFS.exists(kConfigBackupPath)) {
        s_backupCfgFsReq.store(true, std::memory_order_release);
      }
    }
  }
  S.sdOk = false;
  HudI18n::instance().begin(S.uiLang);
  TrackSessionManager::instance().begin();

  // 5. PSRAM Trace, Recce Engine & USB Mass Storage Drive (RECCE_HUD)
  TrackProEngine::instance().begin();
  RecceEngine::instance().begin();
  if (S.littleFsOk) {
    RecceEngine::instance().requestRefreshSavedList();
  }
  HudUsbDrive::instance().begin();

  // 6. Initialize LED Bus (WS2812B RMT or HD107S SPI2 DMA)
#if HUD_LED_DRIVER_HD107S
  const bool ledOk = ledBus.begin(PIN_LED_DATA, leds, TOTAL_LEDS, PIN_LED_CLK);
  ledBus.setBrightness(255);
  if (!s_wakeHoldCompleted) {
    ledBus.clear(true);
    delay(2);
    ledBus.clear(true);
  }
  Serial.printf("[LED] HD107S SPI2 init=%d err=%d data=%d clk=%d tx=%lu\n",
                ledOk ? 1 : 0, ledBus.lastInitErr(), PIN_LED_DATA, PIN_LED_CLK,
                (unsigned long)ledBus.txCount());
#else
  ledBus.begin(PIN_LED_DATA, leds, TOTAL_LEDS);
  ledBus.setBrightness(255);
  if (!s_wakeHoldCompleted) {
    ledBus.clear(true);
  }
  gpio_set_drive_capability((gpio_num_t)PIN_LED_DATA, GPIO_DRIVE_CAP_0);
#endif

  // 7. Full-Duplex 16kHz Shared I2S + WAV Co-Driver Engine & INMP441 Mic
  const bool audioTaskStarted = AudioEngine::instance().begin();
  S.audioProbeDone = !audioTaskStarted;
  S.audioOk = audioTaskStarted;
  if (audioTaskStarted) {
    AudioEngine::instance().enqueueTone(1760, 65, 0.35f, 1, 0, false);
  }

  // 8. GNSS MAX-M10S on UART1 (baud probe & UBX config run asynchronously
  // in Core 0 sensorTelemetryTask)
  GPSSerial.setRxBufferSize(2048);
  GPSSerial.begin(230400, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
  // Lowest ESP32-S3 pad drive strength (~5mA) on UART1 TX -> GPS_RX to slow
  // edge slew rate, suppress 1.575 GHz L1 harmonics, and curb ringing/overshoot
  // alongside the inline 82-100 ohm damping resistor + 20 pF shunt cap.
  gpio_set_drive_capability((gpio_num_t)PIN_GPS_TX, GPIO_DRIVE_CAP_0);
  // Park unused exposed header / unused MicroSD-slot GPIOs as INPUT_PULLDOWN
  // so spare 10-15 mm harness stubs cannot float as RF antennas.
  // Strictly avoids Flash/PSRAM (26-37), USB (19-20), and all active
  // peripherals.
  static const uint8_t kUnusedHarnessPins[] = {2, 3, 4, 45, 46};
  for (uint8_t p : kUnusedHarnessPins) {
    if (p == PIN_LED_DATA)
      continue;
#if HUD_LED_DRIVER_HD107S
    if (p == PIN_LED_CLK)
      continue;
#endif
    pinMode(p, INPUT_PULLDOWN);
  }
  S.ubloxOnline = false;
  S.gnssDriveMode = (S.gnssRateMode == GNSS_RATE_18HZ);

  // 9. Bosch BMI088 IMU @ 200Hz polling (400Hz internal ODR, +-12G /
  // 1000dps)
  s_bmiAccelAddr = 0x18;
  s_bmiGyroAddr = 0x68;
  bmi = new Bmi088(Wire, 0x18, 0x68);
  int bmiStatus = bmi ? bmi->begin() : -1;
  if (bmiStatus < 0) {
    delete bmi;
    s_bmiAccelAddr = 0x19;
    s_bmiGyroAddr = 0x69;
    bmi = new Bmi088(Wire, 0x19, 0x69);
    bmiStatus = bmi ? bmi->begin() : -1;
  }
  if (bmi && bmiStatus >= 0) {
    bmi->setOdr(Bmi088::ODR_400HZ);
    bmi->setRange(Bmi088::ACCEL_RANGE_12G, Bmi088::GYRO_RANGE_1000DPS);
    float bx = 0.0f, by = 0.0f, bz = 0.0f;
    float gxSum = 0.0f, gySum = 0.0f, gzSum = 0.0f;
    for (int i = 0; i < 12; i++) {
      bmi->readSensor();
      bx += bmi->getAccelX_mss() / 9.80665f;
      by += bmi->getAccelY_mss() / 9.80665f;
      bz += bmi->getAccelZ_mss() / 9.80665f;
      gxSum += bmi->getGyroX_rads();
      gySum += bmi->getGyroY_rads();
      gzSum += bmi->getGyroZ_rads();
      delay(3);
    }
    if (s_imuCalSaved) {
      s_imuGravFilter.gyroBiasX = S.imuGyroBiasX;
      s_imuGravFilter.gyroBiasY = S.imuGyroBiasY;
      s_imuGravFilter.gyroBiasZ = S.imuGyroBiasZ;
      s_imuGravFilter.gMag = S.imuGravityMag;
      s_imuGravFilter.zSign = (S.imuZSign < 0.0f) ? -1.0f : 1.0f;
    }
    float bootRot[9];
    portENTER_CRITICAL(&hudFastMux());
    memcpy(bootRot, s_imuRotMatFast, sizeof(bootRot));
    portEXIT_CRITICAL(&hudFastMux());
    float bAx = 0.0f, bAy = 0.0f, bAz = 1.0f;
    float bWx = 0.0f, bWy = 0.0f, bWz = 0.0f;
    hud_pure::applyImuRotMat(bootRot, bx / 12.0f, by / 12.0f, bz / 12.0f, bAx,
                             bAy, bAz);
    hud_pure::applyImuRotMat(bootRot, gxSum / 12.0f, gySum / 12.0f,
                             gzSum / 12.0f, bWx, bWy, bWz);
    s_imuGravFilter.resetFromRestingSample(bAx, bAy, bAz, bWx, bWy, bWz,
                                           !s_imuCalSaved);
    if (!s_imuCalSaved) {
      S.imuBiasX = s_imuGravFilter.gx;
      S.imuBiasY = s_imuGravFilter.gy;
      S.imuBiasZ = s_imuGravFilter.gz;
      S.imuGyroBiasX = s_imuGravFilter.gyroBiasX;
      S.imuGyroBiasY = s_imuGravFilter.gyroBiasY;
      S.imuGyroBiasZ = s_imuGravFilter.gyroBiasZ;
      S.imuGravityMag = s_imuGravFilter.gMag;
      S.imuZSign = s_imuGravFilter.zSign;
    }
    S.imuGravX = s_imuGravFilter.gx;
    S.imuGravY = s_imuGravFilter.gy;
    S.imuGravZ = s_imuGravFilter.gz;
    S.imuTiltDeg = s_imuGravFilter.tiltDeg;
    S.imuOnline = true;
  } else {
    delete bmi;
    bmi = nullptr;
    S.imuOnline = false;
  }

  // 10. Unified NimBLE Multi-Role Stack (OBD Central + 0xFF10 Phone
  // Bridge + Action Cam)
  registerAllBleCallbacks();
  BleObdEngine::instance().begin();
  PhoneBridgeEngine::instance().begin();
  CamBleEngine::instance().begin();
  S.powerPhase = PHASE_BOOT;
  S.bootPhaseSec = 0.0f;
  S.bootPostStage = 4;
  S.gnssAcqSec = 0.0f;
  S.lockFlashSec = 0.0f;

  // 11. Hardware Task Watchdog (10s timeout) & 200Hz Sensor Task (Core 0)
  esp_task_wdt_init(10, true);
  esp_task_wdt_add(nullptr);
  xTaskCreatePinnedToCore(sensorTelemetryTask, "Sensor200Hz", 12288, nullptr, 2,
                          &hSensorTask, 0);
  xTaskCreatePinnedToCore(core1FsBgTask, "FsBgCore1", 6144, nullptr,
                          tskIDLE_PRIORITY, &hCore1FsBgTask, 1);
  esp_task_wdt_reset();
  esp_ota_mark_app_valid_cancel_rollback();

  Serial.printf(
      "[SYSTEM] T4-S3 HUD Ready | bootMs=%lu rr=%d rtcR0=%d W%u B%u P%u "
      "| "
      "vbus=%d "
      "battPres=%d battV=%.2fV rawPin=%.2fV | intFree=%lu maxBlk=%lu\n",
      (unsigned long)millis(), (int)esp_reset_reason(),
      (int)rtc_get_reset_reason(0), (unsigned)S.wdtResetCount,
      (unsigned)S.brownoutCount, (unsigned)S.panicResetCount,
      (int)S.vbusPresent, (int)S.battPresent, S.battV, S.battRawPinV,
      (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
      (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));

  Serial.printf(
      "[LED] DATA=GPIO%d CLK=GPIO%d ready=%d initErr=%d txErr=%d tx=%lu\n",
      PIN_LED_DATA, PIN_LED_CLK, ledBus.isReady(), ledBus.lastInitErr(),
      ledBus.lastTxErr(), (unsigned long)ledBus.txCount());
  Serial.println("[LED] Diag cmds: 'X STAT', 'X LED_PIN_TEST', 'X "
                 "LED_BITBANG', 'X LED_WALK', 'X LED_WALK 0', 'X LED_OFF'");
}

