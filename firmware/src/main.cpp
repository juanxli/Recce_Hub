/**
 * ============================================================================
 * LILYGO T4-S3 (ESP32-S3R8) 2.41" AMOLED MOTORSPORT RALLY & TRACK HUD
 * Production PlatformIO + FreeRTOS Firmware
 * ============================================================================
 */

#include <Arduino.h>
#include <FS.h>
#include <LittleFS.h>
#include <Preferences.h>
#include <SD.h>
#include <SPI.h>
#include <Wire.h>
#include <atomic>
#include <driver/rtc_io.h>
#include <esp_sleep.h>
#include <esp_system.h>
#include <esp_task_wdt.h>
#include <math.h>

// clang-format off
// Display, LEDs, GNSS, IMU
#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <LilyGo_AMOLED.h>
#include <SparkFun_u-blox_GNSS_v3.h>
#include <TinyGPSPlus.h>

#ifdef OPEN_DRAIN
#undef OPEN_DRAIN
#endif
#include <BMI088.h>
using BMI088 = Bmi088;

// Modular Subsystems
#include "hud_types.h"
#include "ws2812_rmt.h"
#include "hud_fonts.h"
#include "codriver_soundbank.h"
#include "audio_engine.h"
#include "ble_radio.h"
#include "ble_obd.h"
#include "ble_phone_cam.h"
#include "drag_timer.h"
#include "recce_engine.h"
#include "display_fast.h"
// clang-format on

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
Ws2812RmtDriver ledBus;
uint8_t GAMMA22[256];

HardwareSerial GPSSerial(1);
SFE_UBLOX_GNSS_SERIAL ublox;
TinyGPSPlus gpsNmea;
static Bmi088 *bmi = nullptr;
static bool s_imuCalSaved = false;
static bool s_canvasReady = false;
static volatile bool s_sleepRequested = false;
static std::atomic<bool> s_sleepPhaseFlag{false};
static std::atomic<bool> s_sensorParked{false};
static bool s_sleepConfirmArmed = false;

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
static DeferredBleCmd s_defBleQ[16] = {};
static uint8_t s_defBleHead = 0;
static uint8_t s_defBleTail = 0;
static uint8_t s_defBleCount = 0;
static portMUX_TYPE s_defBleMux = portMUX_INITIALIZER_UNLOCKED;

static void queueDeferredBleOp(DeferredBleOp op, int16_t arg = 0) {
  portENTER_CRITICAL(&s_defBleMux);
  if (s_defBleCount < 16U) {
    s_defBleQ[s_defBleTail] = {op, arg};
    s_defBleTail = (uint8_t)((s_defBleTail + 1U) % 16U);
    s_defBleCount++;
  }
  portEXIT_CRITICAL(&s_defBleMux);
}

static void drainDeferredBleOps() {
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
static volatile bool s_saveSettingsReq = false;
static volatile bool s_saveFaultsReq = false;
static volatile bool s_saveBattNvsReq = false;
static volatile bool s_zeroImuReq = false;
static volatile bool s_clearFaultsReq = false;
static volatile uint32_t g_lastGnssRxMs = 0;
static volatile uint32_t s_hazardPulseSeq = 0;
static volatile bool s_hazardPulseDanger = false;
static volatile uint8_t s_touchSwipeHintMode = 0; // Legacy hint mode (kept 0; live compositor handles drags)
static volatile float s_touchSwipePct = 0.0f;
static uint8_t s_pendingAmoledBrt = 255;

static constexpr float VTC6_CAP_MAH = 3120.0f;
static constexpr float VTC6_IR_OHM = 0.065f;
static constexpr uint8_t SY6970_REG_SYS = 0x03;
static constexpr uint8_t SY6970_REG_ICHG = 0x04;
static constexpr uint8_t SY6970_REG_VREG = 0x06;
static constexpr uint8_t SY6970_REG_FAULT = 0x0C;

static inline void pushCanvasToAmoled() {
  if (s_canvasReady && canvas.getBuffer() != nullptr) {
    DisplayFastEngine::instance().submitFrame((const uint16_t *)canvas.getBuffer(),
                                              s_pendingAmoledBrt);
  }
}

TaskHandle_t hSensorTask = nullptr;

// Demo / Course Physics Helpers
static const float GEAR_MAX_KPH[7] = {0.0f,   52.0f,  88.0f, 126.0f,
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

inline uint8_t gammaScale(uint8_t ch, float intensity) {
  float raw =
      constrain((float)ch * constrain(intensity, 0.0f, 1.0f), 0.0f, 255.0f);
  return GAMMA22[(uint8_t)(raw + 0.5f)];
}

// ============================================================================
// TMP117 / SY6970 / VTC6 BATTERY & THERMAL HELPERS (I2C CALLERS HOLD
// xWireMutex)
// ============================================================================
static bool probeTmp117(uint8_t *outAddr) {
  for (uint8_t addr = 0x48; addr <= 0x4B; addr++) {
    Wire.beginTransmission(addr);
    if (Wire.endTransmission() != 0)
      continue;
    Wire.beginTransmission(addr);
    Wire.write((uint8_t)0x0F); // Device ID register
    if (Wire.endTransmission(false) != 0)
      continue;
    if (Wire.requestFrom(addr, (uint8_t)2) != 2)
      continue;
    int b0 = Wire.read();
    int b1 = Wire.read();
    if (b0 < 0 || b1 < 0)
      continue;
    uint16_t devId = ((uint16_t)(uint8_t)b0 << 8) | (uint8_t)b1;
    if ((devId & 0x0FFFU) == 0x0117U) {
      if (outAddr)
        *outAddr = addr;
      return true;
    }
  }
  return false;
}

static bool readTmp117C(uint8_t addr, float *outC) {
  if (addr < 0x48 || addr > 0x4B || !outC)
    return false;
  Wire.beginTransmission(addr);
  Wire.write((uint8_t)0x00); // Temp result register
  if (Wire.endTransmission(false) != 0)
    return false;
  if (Wire.requestFrom(addr, (uint8_t)2) != 2)
    return false;
  int b0 = Wire.read();
  int b1 = Wire.read();
  if (b0 < 0 || b1 < 0)
    return false;
  int16_t raw = (int16_t)(((uint16_t)(uint8_t)b0 << 8) | (uint8_t)b1);
  if (raw == (int16_t)0x8000)
    return false; // Conversion not ready / invalid sentinel
  float c = (float)raw * 0.0078125f;
  if (c < -45.0f || c > 125.0f)
    return false;
  *outC = c;
  return true;
}

static bool setSy6970RegMasked(uint8_t reg, uint8_t clearMask,
                               uint8_t setBits) {
  int cur = amoled.SY.readRegister(reg);
  if (cur < 0)
    return false;
  uint8_t nextVal =
      (uint8_t)(((uint8_t)cur & (uint8_t)(~clearMask)) | (setBits & clearMask));
  return amoled.SY.writeRegister(reg, nextVal) == 0;
}

static bool setSy6970FastChargeMa(uint16_t ma) {
  uint16_t clamped = min<uint16_t>(3008U, ma);
  uint8_t code = (uint8_t)((clamped / 64U) & 0x7FU);
  return setSy6970RegMasked(SY6970_REG_ICHG, 0x7F, code);
}

static volatile bool s_reprobeBattReq = false;

static bool hudProbeSy6970BatteryLocked() {
  if (!amoled.isVbusIn())
    return true; // Running off VBAT / bench PSU on P3
  amoled.SY.disableCharge();
  amoled.SY.enableBatLoad();
  delay(35);
  uint16_t mv = amoled.getBattVoltage();
  amoled.SY.disableBatLoad();
  return (mv >= 2700U);
}

static void initSy6970Safe(bool tmpPresent) {
  amoled.SY.disableWatchdog();
  amoled.SY.disableCurrentLimitPin();
  amoled.SY.disableStatLed();
  amoled.SY.enableBatterPowerPath();
  amoled.SY.exitHizMode();
  // Bypass XPowersLib SY6970 setVinDpmThreshold() bug (POWERS_SY6970_VINDPM_VOL_BASE=4550 underflows <4.55V to FORCE_VINDPM 14.8V):
  // Restore default auto VINDPM tracking (REG_0DH = 0x12: FORCE_VINDPM=0, 4.4V relative).
  setSy6970RegMasked(0x0D, 0xFF, 0x12);
  amoled.SY.setInputCurrentLimit(3250);
  amoled.SY.enableAutoDetectionDPDM();
  amoled.SY.enableHVDCP();
  // Safe masked writes for XPowersLib REG_03H (SYS_MIN=3.0V) and REG_06H
  // (VREG=4208mV) bugs
  setSy6970RegMasked(SY6970_REG_SYS, 0x0E, 0x00);
  setSy6970RegMasked(SY6970_REG_VREG, 0xFC,
                     (uint8_t)(((4208U - 3840U) / 16U) << 2));
  amoled.SY.setPrechargeCurr(256);
  amoled.SY.enableChargingTermination();
  amoled.SY.enableChargingSafetyTimer();
  amoled.SY.setFastChargeTimer(PowersSY6970::FAST_CHARGE_TIMER_5H);
  amoled.SY.enableMeasure();
  if (!amoled.isVbusIn()) {
    // Allow SY6970 ADC conversion to settle when cold-booting on VBAT / 3.8V PSU
    delay(35);
  }
  S.battPresent = hudProbeSy6970BatteryLocked();
  if (S.battPresent) {
    uint16_t initMa = tmpPresent ? 3008U : 1536U;
    setSy6970FastChargeMa(initMa);
    amoled.SY.enableCharge();
  } else {
    amoled.SY.disableCharge();
    setSy6970FastChargeMa(0);
  }
}

static float ocvToVtc6Soc(float ocvV) {
  static const float V_LUT[11] = {4.20f, 4.12f, 4.05f, 3.95f, 3.85f, 3.76f,
                                  3.68f, 3.58f, 3.46f, 3.28f, 3.00f};
  static const float SOC_LUT[11] = {100.f, 95.0f, 88.0f, 76.0f, 62.0f, 48.0f,
                                    34.0f, 20.0f, 10.0f, 3.0f,  0.0f};
  if (ocvV >= V_LUT[0])
    return 100.0f;
  if (ocvV <= V_LUT[10])
    return 0.0f;
  for (int i = 0; i < 10; i++) {
    if (ocvV >= V_LUT[i + 1]) {
      float t = (ocvV - V_LUT[i + 1]) / (V_LUT[i] - V_LUT[i + 1]);
      return SOC_LUT[i + 1] + t * (SOC_LUT[i] - SOC_LUT[i + 1]);
    }
  }
  return 0.0f;
}

struct ThermalChargePlan {
  uint16_t targetMa;
  bool foldback;
  bool paused;
};

static ThermalChargePlan calcThermalChargeTargetMa(bool tmpPresent, float battC,
                                                   float pcbC, float coreC,
                                                   bool wasPaused) {
  ThermalChargePlan out = {(uint16_t)(tmpPresent ? 3008U : 1536U), false,
                           wasPaused};
  if (tmpPresent) {
    if (wasPaused) {
      if (battC <= 46.0f && battC >= 1.0f) {
        out.paused = false;
      }
    }
    if (out.paused || battC >= 52.0f || battC <= -2.0f) {
      return {0U, true, true};
    }
    if (battC <= 3.0f)
      return {512U, true, false};
    if (battC >= 47.0f)
      return {1024U, true, false};
    if (battC >= 42.0f)
      return {1984U, true, false};
    return {3008U, false, false};
  }
  if (wasPaused) {
    if (pcbC <= 45.0f && pcbC >= 1.0f && coreC <= 52.0f) {
      out.paused = false;
    }
  }
  if (out.paused || pcbC >= 50.0f || pcbC <= -2.0f || coreC >= 58.0f) {
    return {0U, true, true};
  }
  if (pcbC < 3.0f)
    return {512U, true, false};
  if (pcbC < 42.0f && coreC < 52.0f)
    return {1536U, false, false};
  return {1024U, true, false};
}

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

static TouchCalData s_touchCal;
static int16_t s_lastRawTouchX = -1, s_lastRawTouchY = -1;
static int16_t s_lastCalTouchX = -1, s_lastCalTouchY = -1;
static uint8_t s_touchCalStep = 0; // 0=off, 1=TL, 2=BR, 3=Verify
static bool s_touchCalWaitRelease = false;
static uint32_t s_touchCalHoldStartMs = 0;
static int32_t s_touchCalAccX = 0, s_touchCalAccY = 0;
static uint16_t s_touchCalAccN = 0;
static int16_t s_touchCalPt0X = TOUCH_CAL_PT0_X, s_touchCalPt0Y = TOUCH_CAL_PT0_Y;
static int16_t s_touchCalPt1X = TOUCH_CAL_PT1_X, s_touchCalPt1Y = TOUCH_CAL_PT1_Y;
static int16_t s_touchCalLastErrPx = -1;
static bool s_touchCalTouchDown = false;
static bool s_canvasHasLiveFrame = false;

static inline bool isTouchCalSane(const TouchCalData &c) {
  const int32_t sx = (int32_t)c.xMax - (int32_t)c.xMin;
  const int32_t sy = (int32_t)c.yMax - (int32_t)c.yMin;
  return (abs(sx) >= 340 && abs(sx) <= 740 && abs(sy) >= 220 &&
          abs(sy) <= 560 && c.xMin >= -140 && c.xMax <= SCREEN_WIDTH + 140 &&
          c.yMin >= -140 && c.yMax <= SCREEN_HEIGHT + 140);
}

static inline void applyTouchCalibration(int16_t rawX, int16_t rawY,
                                         int16_t &outX, int16_t &outY) {
  if (!s_touchCal.valid || s_touchCal.xMax == s_touchCal.xMin ||
      s_touchCal.yMax == s_touchCal.yMin) {
    outX = (int16_t)constrain((int)rawX, 0, SCREEN_WIDTH - 1);
    outY = (int16_t)constrain((int)rawY, 0, SCREEN_HEIGHT - 1);
    return;
  }
  const float nx = (float)(rawX - s_touchCal.xMin) /
                   (float)(s_touchCal.xMax - s_touchCal.xMin);
  const float ny = (float)(rawY - s_touchCal.yMin) /
                   (float)(s_touchCal.yMax - s_touchCal.yMin);
  outX = (int16_t)constrain((int)lroundf(nx * (float)(SCREEN_WIDTH - 1)), 0,
                            SCREEN_WIDTH - 1);
  outY = (int16_t)constrain((int)lroundf(ny * (float)(SCREEN_HEIGHT - 1)), 0,
                            SCREEN_HEIGHT - 1);
}

static void startTouchCalibrationLocked() {
  s_touchCalStep = 1;
  s_touchCalWaitRelease = true;
  s_touchCalHoldStartMs = 0;
  s_touchCalAccX = 0;
  s_touchCalAccY = 0;
  s_touchCalAccN = 0;
  s_touchCalLastErrPx = -1;
  s_touchCalTouchDown = false;
  AudioEngine::instance().enqueueTone(1500, 22, 0.25f, 1, 0, false);
}

static void resetTouchCalibrationLocked() {
  s_touchCal = TouchCalData{};
  s_saveSettingsReq = true;
  AudioEngine::instance().enqueueTone(1150, 22, 0.25f, 1, 0, false);
  showHudToast("TOUCH CAL: FACTORY 600x450", hudCol(COLOR_CYAN), 1100);
}

void saveSettingsNvs() {
  TouchCalData tc = s_touchCal;
  uint8_t stageIdx = 0, scrBrightIdx = 0, ledBrightIdx = 0;
  uint8_t freeType = 0;
  bool freeSep = true, debugHud = false;
  uint16_t redlineRpm = 7000;
  bool colorFillOn = true, shiftLightsOn = true;
  bool unitsImperial = false, nightStageOn = false;
  uint8_t audioMode = 0, audioVolumePct = 100;
  uint8_t treeType = 0;
  bool dataSrcGps = false;
  bool evMode = false;
  uint8_t evPresetIdx = 1, evSrc = 0, evSideSty = 0, evProf = 0;
  uint8_t sideLedMd = 0, deltaLedMd = 0;
  uint16_t evMassKg = 1800, evMaxDriveKw = 350, evMaxRegenKw = 150;
  float evMaxRegenG = 0.25f;
  bool imuOk = false;
  float bx = 0.0f, by = 0.0f, bz = 0.0f;
  bool cGateOk[STAGE_COUNT] = {};
  double cLat[STAGE_COUNT] = {}, cLon[STAGE_COUNT] = {};
  bool fGateOk[STAGE_COUNT] = {};
  double fLat[STAGE_COUNT] = {}, fLon[STAGE_COUNT] = {};
  float bTime[STAGE_COUNT] = {};

  if (xDataMutex) {
    if (xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) != pdTRUE) {
      s_saveSettingsReq = true;
      return;
    }
  }
  stageIdx = S.stageIdx;
  freeType = (uint8_t)S.freeStageType;
  freeSep = S.freeGateSeparated;
  debugHud = S.debugHud;
  redlineRpm = S.redlineRpm;
  colorFillOn = S.colorFillOn;
  audioMode = (uint8_t)S.audioMode;
  audioVolumePct = S.audioVolumePct;
  shiftLightsOn = S.shiftLightsOn;
  scrBrightIdx = S.lowBattAutoDimmed ? S.savedScrBrightIdx : S.scrBrightIdx;
  ledBrightIdx = S.ledBrightIdx;
  unitsImperial = S.unitsImperial;
  nightStageOn = S.nightStageOn;
  treeType = (uint8_t)S.drag.treeType;
  dataSrcGps = (S.dataSource == SRC_GPS_ONLY);
  evMode = S.evMode;
  evPresetIdx = S.evPresetIdx;
  evSrc = (uint8_t)S.evTelemetrySource;
  evSideSty = (uint8_t)S.evSideLedStyle;
  evProf = (uint8_t)S.obdEvProfile;
  sideLedMd = (uint8_t)S.sideLedMode;
  deltaLedMd = (uint8_t)S.deltaLedMode;
  evMassKg = S.evMassKg;
  evMaxDriveKw = S.evMaxDriveKw;
  evMaxRegenKw = S.evMaxRegenKw;
  evMaxRegenG = S.evMaxRegenG;
  imuOk = s_imuCalSaved;
  bx = S.imuBiasX;
  by = S.imuBiasY;
  bz = S.imuBiasZ;
  memcpy(cGateOk, S.customGateValid, sizeof(cGateOk));
  memcpy(cLat, S.customLat, sizeof(cLat));
  memcpy(cLon, S.customLon, sizeof(cLon));
  memcpy(fGateOk, S.customFinValid, sizeof(fGateOk));
  memcpy(fLat, S.customFinLat, sizeof(fLat));
  memcpy(fLon, S.customFinLon, sizeof(fLon));
  memcpy(bTime, S.bestTimeSec, sizeof(bTime));
  if (xDataMutex)
    xSemaphoreGive(xDataMutex);

  Preferences p;
  if (!p.begin("t4s3_hud", false))
    return;
  p.putUChar("cfgVer", 2);
  p.putUChar("stageIdx", stageIdx);
  p.putUChar("freeType", freeType);
  p.putBool("freeSep", freeSep);
  p.putBool("debugHud", debugHud);
  p.putUShort("redline", redlineRpm);
  p.putBool("colorFill", colorFillOn);
  p.putUChar("audioMode", audioMode);
  p.putUChar("audioVol", audioVolumePct);
  p.putBool("shiftLeds", shiftLightsOn);
  p.putUChar("scrBrt", scrBrightIdx);
  p.putUChar("ledBrt", ledBrightIdx);
  p.putBool("unitsImp", unitsImperial);
  p.putBool("nightStg", nightStageOn);
  p.putUChar("dragTree", treeType);
  p.putBool("dataSrc", dataSrcGps);
  p.putBool("evMode", evMode);
  p.putUChar("evPreset", evPresetIdx);
  p.putUChar("evSrc", evSrc);
  p.putUChar("evSideSty", evSideSty);
  p.putUChar("evProf", evProf);
  p.putUChar("sideLedMd", sideLedMd);
  p.putUChar("deltaLedMd", deltaLedMd);
  p.putUShort("evMass", evMassKg);
  p.putUShort("evDrvKw", evMaxDriveKw);
  p.putUShort("evRegKw", evMaxRegenKw);
  p.putFloat("evRegG", evMaxRegenG);
  p.putBool("imuCalOk", imuOk);
  if (imuOk) {
    p.putFloat("imuBx", bx);
    p.putFloat("imuBy", by);
    p.putFloat("imuBz", bz);
  }
  p.putBytes("cGateOk", cGateOk, sizeof(cGateOk));
  p.putBytes("fGateOk", fGateOk, sizeof(fGateOk));
  for (int i = 0; i < STAGE_COUNT; i++) {
    char kLat[12], kLon[12], kfLat[12], kfLon[12];
    snprintf(kLat, sizeof(kLat), "cLat%d", i);
    snprintf(kLon, sizeof(kLon), "cLon%d", i);
    snprintf(kfLat, sizeof(kfLat), "fLat%d", i);
    snprintf(kfLon, sizeof(kfLon), "fLon%d", i);
    p.putDouble(kLat, cLat[i]);
    p.putDouble(kLon, cLon[i]);
    p.putDouble(kfLat, fLat[i]);
    p.putDouble(kfLon, fLon[i]);
  }
  p.putBytes("bestT", bTime, sizeof(bTime));
  p.putBool("tcOk", tc.valid);
  p.putShort("tcX0", tc.xMin);
  p.putShort("tcX1", tc.xMax);
  p.putShort("tcY0", tc.yMin);
  p.putShort("tcY1", tc.yMax);
  p.end();
}

void loadSettingsNvs() {
  Preferences p;
  if (!p.begin("t4s3_hud", true))
    return;
  uint8_t cfgVer = p.getUChar("cfgVer", 1);
  uint8_t rawStage = p.getUChar("stageIdx", 0);
  if (cfgVer < 2) {
    // Migrate from 8-stage table: 6->1 (1/4 Mile Drag), 7->2 (1/2 Mile Drag), else Free Stage
    if (rawStage == 6)
      S.stageIdx = 1;
    else if (rawStage == 7)
      S.stageIdx = 2;
    else
      S.stageIdx = 0;
  } else {
    S.stageIdx = min((uint8_t)(STAGE_COUNT - 1), rawStage);
  }
  S.freeStageType = (StageType)min((uint8_t)TYPE_DASH, p.getUChar("freeType", (uint8_t)TYPE_RALLY));
  S.freeGateSeparated = p.getBool("freeSep", true);
  S.debugHud = p.getBool("debugHud", false);
  S.redlineRpm = p.getUShort("redline", 7000);
  S.shiftStartRpm = (uint16_t)(S.redlineRpm * 0.82f);
  S.colorFillOn = p.getBool("colorFill", true);
  S.audioMode = (AudioMode)min((uint8_t)AUDIO_VOICE_ONLY,
                               p.getUChar("audioMode", AUDIO_ALL_ON));
  S.audioVolumePct = min((uint8_t)100, p.getUChar("audioVol", 100));
  S.lastNonZeroVolPct = (S.audioVolumePct > 0) ? S.audioVolumePct : 100;
  S.shiftLightsOn = p.getBool("shiftLeds", true);
  S.scrBrightIdx = min((uint8_t)2, p.getUChar("scrBrt", 0));
  S.ledBrightIdx = min((uint8_t)2, p.getUChar("ledBrt", 0));
  S.unitsImperial = p.getBool("unitsImp", false);
  S.nightStageOn = p.getBool("nightStg", false);
  S.drag.treeType =
      (DragTreeType)min((uint8_t)1, p.getUChar("dragTree", TREE_SPORTSMAN));
  S.dataSource = p.getBool("dataSrc", false) ? SRC_GPS_ONLY : SRC_OBD_GPS;
  S.evMode = p.getBool("evMode", false);
  S.evPresetIdx =
      min((uint8_t)(EV_PRESET_COUNT - 1), p.getUChar("evPreset", 1));
  S.evTelemetrySource = (EvTelemetrySource)min(
      (uint8_t)EV_SRC_OBD_HV_CAN, p.getUChar("evSrc", EV_SRC_IMU_FUSION));
  S.evSideLedStyle = (EvSideLedStyle)min(
      (uint8_t)EV_TOWERS_OPPOSE, p.getUChar("evSideSty", EV_TOWERS_STACKED));
  S.obdEvProfile = (ObdEvProfileId)min((uint8_t)EV_PROF_VW_MEB,
                                       p.getUChar("evProf", EV_PROF_AUTO_UDS));
  S.sideLedMode = (SideLedMode)min((uint8_t)SIDE_RPM_LADDER,
                                   p.getUChar("sideLedMd", SIDE_G_METERS));
  S.deltaLedMode = (DeltaLedMode)min((uint8_t)DELTA_LEFT,
                                     p.getUChar("deltaLedMd", DELTA_SIDES));
  const EvVehiclePreset &ep = EV_VEHICLE_PRESETS[S.evPresetIdx];
  S.evMassKg = p.getUShort("evMass", ep.massKg);
  S.evMaxDriveKw = p.getUShort("evDrvKw", ep.maxDriveKw);
  S.evMaxRegenKw = p.getUShort("evRegKw", ep.maxRegenKw);
  float rg = p.getFloat("evRegG", ep.maxRegenG);
  S.evMaxRegenG = constrain(isfinite(rg) ? rg : ep.maxRegenG, 0.12f, 0.65f);
  S.deltaLedCenterOut = (S.deltaLedMode == DELTA_SIDES);
  s_imuCalSaved = p.getBool("imuCalOk", false);
  if (s_imuCalSaved) {
    S.imuBiasX = p.getFloat("imuBx", 0.0f);
    S.imuBiasY = p.getFloat("imuBy", 0.0f);
    S.imuBiasZ = p.getFloat("imuBz", 0.0f);
  }
  if (cfgVer >= 2) {
    if (p.isKey("cGateOk") && p.getBytesLength("cGateOk") == sizeof(S.customGateValid)) {
      p.getBytes("cGateOk", S.customGateValid, sizeof(S.customGateValid));
    }
    if (p.isKey("fGateOk") && p.getBytesLength("fGateOk") == sizeof(S.customFinValid)) {
      p.getBytes("fGateOk", S.customFinValid, sizeof(S.customFinValid));
    }
    for (int i = 0; i < STAGE_COUNT; i++) {
      char kLat[12], kLon[12], kfLat[12], kfLon[12];
      snprintf(kLat, sizeof(kLat), "cLat%d", i);
      snprintf(kLon, sizeof(kLon), "cLon%d", i);
      snprintf(kfLat, sizeof(kfLat), "fLat%d", i);
      snprintf(kfLon, sizeof(kfLon), "fLon%d", i);
      if (p.isKey(kLat) && p.isKey(kLon)) {
        S.customLat[i] = p.getDouble(kLat, 0.0);
        S.customLon[i] = p.getDouble(kLon, 0.0);
      }
      if (p.isKey(kfLat) && p.isKey(kfLon)) {
        S.customFinLat[i] = p.getDouble(kfLat, 0.0);
        S.customFinLon[i] = p.getDouble(kfLon, 0.0);
      }
    }
    if (p.getBytesLength("bestT") == sizeof(S.bestTimeSec)) {
      p.getBytes("bestT", S.bestTimeSec, sizeof(S.bestTimeSec));
    }
    TouchCalData loadedTc;
    loadedTc.valid = p.getBool("tcOk", false);
    loadedTc.xMin = p.getShort("tcX0", 0);
    loadedTc.xMax = p.getShort("tcX1", SCREEN_WIDTH - 1);
    loadedTc.yMin = p.getShort("tcY0", 0);
    loadedTc.yMax = p.getShort("tcY1", SCREEN_HEIGHT - 1);
    if (loadedTc.valid && isTouchCalSane(loadedTc)) {
      s_touchCal = loadedTc;
    } else {
      s_touchCal = TouchCalData{};
    }
  } else if (p.getBytesLength("bestT") == 8 * sizeof(float)) {
    float oldBest[8] = {};
    p.getBytes("bestT", oldBest, sizeof(oldBest));
    S.bestTimeSec[1] = oldBest[6];
    S.bestTimeSec[2] = oldBest[7];
  }
  p.end();
}

void saveBattNvs() {
  float remMah = 0.0f;
  if (xDataMutex) {
    if (xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) != pdTRUE) {
      s_saveBattNvsReq = true;
      return;
    }
  }
  remMah = S.battRemMah;
  if (xDataMutex)
    xSemaphoreGive(xDataMutex);
  remMah = constrain(remMah, 0.0f, VTC6_CAP_MAH);
  Preferences p;
  if (!p.begin("t4s3_bat", false))
    return;
  p.putUChar("v", 1);
  p.putFloat("remMah", remMah);
  p.end();
}

void loadBattNvs(float bootOcvV) {
  float ocvSoc = ocvToVtc6Soc(bootOcvV);
  float ocvMah = (ocvSoc / 100.0f) * VTC6_CAP_MAH;
  float chosenMah = ocvMah;
  Preferences p;
  if (p.begin("t4s3_bat", true)) {
    if (p.getUChar("v", 0) == 1) {
      float savedMah =
          constrain(p.getFloat("remMah", ocvMah), 0.0f, VTC6_CAP_MAH);
      float savedSoc = (savedMah / VTC6_CAP_MAH) * 100.0f;
      if (fabsf(savedSoc - ocvSoc) <= 18.0f) {
        chosenMah = savedMah;
      }
    }
    p.end();
  }
  S.battRemMah = chosenMah;
  S.battPct = (uint8_t)constrain(
      (int)lroundf((chosenMah / VTC6_CAP_MAH) * 100.0f), 0, 100);
}

void saveFaultsNvs() {
  uint16_t wdt = 0, bo = 0, pan = 0, pmic = 0;
  uint8_t lpmask = 0;
  if (xDataMutex) {
    if (xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) != pdTRUE) {
      s_saveFaultsReq = true;
      return;
    }
  }
  wdt = S.wdtResetCount;
  bo = S.brownoutCount;
  pan = S.panicResetCount;
  pmic = S.pmicFaultCount;
  lpmask = S.lastPmicFaultMask;
  if (xDataMutex)
    xSemaphoreGive(xDataMutex);
  Preferences p;
  if (!p.begin("t4s3_flt", false))
    return;
  p.putUShort("wdt", wdt);
  p.putUShort("bo", bo);
  p.putUShort("pan", pan);
  p.putUShort("pmic", pmic);
  p.putUChar("lpmask", lpmask);
  p.end();
}

void loadAndRecordBootFaultNvs() {
  Preferences p;
  if (p.begin("t4s3_flt", true)) {
    S.wdtResetCount = p.getUShort("wdt", 0);
    S.brownoutCount = p.getUShort("bo", 0);
    S.panicResetCount = p.getUShort("pan", 0);
    S.pmicFaultCount = p.getUShort("pmic", 0);
    S.lastPmicFaultMask = p.getUChar("lpmask", 0);
    p.end();
  }
  esp_reset_reason_t rr = esp_reset_reason();
  S.lastResetReason = (uint8_t)rr;
  bool abnormal = false;
  if (rr == ESP_RST_TASK_WDT || rr == ESP_RST_INT_WDT || rr == ESP_RST_WDT) {
    S.wdtResetCount++;
    abnormal = true;
  } else if (rr == ESP_RST_BROWNOUT) {
    S.brownoutCount++;
    abnormal = true;
  } else if (rr == ESP_RST_PANIC) {
    S.panicResetCount++;
    abnormal = true;
  }
#if HUD_TESTING_DISABLE_ERRORS
  (void)abnormal;
  S.faultBannerDismissed = true;
#else
  S.faultBannerDismissed = !abnormal;
  if (abnormal) {
    saveFaultsNvs();
  }
#endif
}

void clearFaultsNvs() {
  if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
    S.wdtResetCount = 0;
    S.brownoutCount = 0;
    S.panicResetCount = 0;
    S.pmicFaultCount = 0;
    S.lastPmicFaultMask = 0;
    S.faultBannerDismissed = true;
    xSemaphoreGive(xDataMutex);
  }
  saveFaultsNvs();
}

inline float fmtSpeed(float kph, bool imp = S.unitsImperial) {
  return imp ? (kph * 0.621371f) : kph;
}
inline const char *speedUnitStr(bool imp = S.unitsImperial) {
  return imp ? "MPH" : "KM/H";
}

static int32_t s_lastFallbackSeq = -1;

void resetStageRunState(bool keepSpeed = false) {
  S.elapsedSec = 0.0f;
  S.distMeters = 0.0f;
  S.deltaSec = 0.0f;
  S.avgSpeedKph = 0.0f;
  S.topSpeedKph = keepSpeed ? S.speedKph : 0.0f;
  if (!keepSpeed) {
    S.speedKph = 0.0f;
    S.peakG = 0.0f;
    S.peakLongG = 0.0f;
    S.peakLatG = 0.0f;
    S.peakAccelG = 0.0f;
    S.peakBrakeG = 0.0f;
    S.peakLatMaxG = 0.0f;
    S.evPeakDriveKw = 0.0f;
    S.evPeakRegenKw = 0.0f;
  }
  for (int i = 0; i < 5; i++)
    S.splitTimes[i] = 0.0f;
  S.activePacenoteIdx = 0;
  S.lastSpokenNoteIdx = 255;
  s_lastFallbackSeq = -1;
  S.finishApproachSpoken = false;
  S.urgentRedlineAudioFired = false;
  S.shiftBeepFired = false;
  RecceEngine::instance().resetSpokenFlags();
  DragTimer::instance().reset();
  TrackProEngine::instance().resetLapRun();
}

void stopActiveStageRunLocked(const char *toastMsg = "RUN STOPPED") {
  const bool wasCountdown = (S.runState == STATE_STAGING_COUNTDOWN);
  const bool wasRunning = (S.runState == STATE_RUNNING);
  AudioEngine::instance().stopAll();
  if (wasCountdown) {
    hudNotifyCamEvent(CAM_EVT_ABORT);
  } else if (wasRunning) {
    hudNotifyCamEvent(CAM_EVT_FINISH);
  }
  S.runState = STATE_IDLE;
  resetStageRunState(false);
  hudStopTelemetryLog();
  if (toastMsg && toastMsg[0]) {
    showHudToast(toastMsg, hudCol(COLOR_AMBER), 1000);
  }
}

void selectStage(uint8_t idx) {
  if (idx >= STAGE_COUNT)
    return;
  if (S.runState == STATE_RUNNING || S.runState == STATE_STAGING_COUNTDOWN) {
    stopActiveStageRunLocked(nullptr);
  }
  S.stageIdx = idx;
  S.runState = STATE_IDLE;
  S.lapNum = 1;
  S.gpsGatePassed = false;
  const StageDef st = hudResolveStage(S, idx);
  if (st.type == TYPE_TRACK && S.activeView == 2)
    S.activeView = 0;
  else if (st.type == TYPE_DRAG)
    S.activeView = 2;
  resetStageRunState(false);
  TrackProEngine::instance().resetSessionForStage(idx);
  RecceEngine::instance().clearSession();
  s_saveSettingsReq = true;
  showHudToast(st.name, COLOR_CYAN, 1300);
}

static void hudCycleFreeStageTypeLocked() {
  if (S.runState == STATE_RUNNING || S.runState == STATE_STAGING_COUNTDOWN) {
    stopActiveStageRunLocked(nullptr);
  }
  S.stageIdx = 0;
  S.runState = STATE_IDLE;
  S.lapNum = 1;
  S.gpsGatePassed = false;
  if (S.freeStageType == TYPE_RALLY)
    S.freeStageType = TYPE_TRACK;
  else if (S.freeStageType == TYPE_TRACK)
    S.freeStageType = TYPE_DASH;
  else
    S.freeStageType = TYPE_RALLY;

  if ((S.freeStageType == TYPE_TRACK || S.freeStageType == TYPE_DASH) && S.activeView == 2)
    S.activeView = 0;
  else if (S.freeStageType == TYPE_DASH)
    S.activeView = 0;

  resetStageRunState(false);
  TrackProEngine::instance().resetSessionForStage(0);
  RecceEngine::instance().clearSession();
  s_saveSettingsReq = true;
  showHudToast(S.freeStageType == TYPE_TRACK
                   ? "FREE TRACK: CIRCUIT"
                   : (S.freeStageType == TYPE_DASH ? "FREE MODE: DASHBOARD"
                                                   : "FREE STAGE: RALLY"),
               COLOR_CYAN, 1100);
}

static void hudToggleFreeGateModeLocked() {
  if (S.runState == STATE_RUNNING || S.runState == STATE_STAGING_COUNTDOWN) {
    stopActiveStageRunLocked(nullptr);
  }
  S.stageIdx = 0;
  S.freeGateSeparated = !S.freeGateSeparated;
  S.gpsGatePassed = false;
  if (S.freeStageType == TYPE_TRACK) {
    TrackProEngine::instance().resetSessionForStage(0);
  }
  s_saveSettingsReq = true;
  showHudToast(S.freeGateSeparated ? "GATES: SEP START + FIN"
                                   : "GATES: UNIFIED S/F LOOP",
               COLOR_EMERALD, 1100);
}

void hudToggleStageFlagLocked(uint8_t idx, bool isFinish) {
  if (idx >= STAGE_COUNT) return;
  const StageDef st = hudResolveStage(S, idx);
  if (idx != 0 && st.type == TYPE_DRAG) {
    showHudToast("DRAG USES ODOMETER TREE", hudCol(COLOR_AMBER), 1000);
    return;
  }
  if (isFinish && idx == 0 && !S.freeGateSeparated) {
    S.freeGateSeparated = true;
  }
  const bool unifiedSf = (idx == 0) ? !S.freeGateSeparated : (st.type == TYPE_TRACK);
  const bool liveGps = (S.gpsFixOk && !S.demoSimOn);
  const double simBaseLat = (st.lat0 != 0.0f) ? (double)st.lat0 : 43.2310;
  const double simBaseLon = (st.lon0 != 0.0f) ? (double)st.lon0 : -3.8920;
  const double refLat = liveGps
      ? S.gpsLat
      : (simBaseLat + ((double)S.distMeters / 111320.0) * cos((double)S.distMeters * 0.002));
  const double refLon = liveGps
      ? S.gpsLon
      : (simBaseLon + ((double)S.distMeters / 85000.0) * sin((double)S.distMeters * 0.002));

  if (!isFinish) {
    if (S.customGateValid[idx]) {
      S.customGateValid[idx] = false;
      S.gpsGatePassed = false;
      showHudToast(unifiedSf ? "S/F GATE CLEARED" : "START FLAG CLEARED",
                   hudCol(COLOR_AMBER), 1000);
    } else {
      S.customLat[idx] = refLat;
      S.customLon[idx] = refLon;
      S.customGateValid[idx] = true;
      S.gpsGatePassed = false;
      showHudToast(liveGps
                       ? (unifiedSf ? "GPS S/F GATE LOCKED" : "GPS START FLAG LOCKED")
                       : (unifiedSf ? "SIM S/F GATE LOCKED" : "SIM START FLAG LOCKED"),
                   hudCol(COLOR_EMERALD), 1100);
    }
  } else {
    if (S.customFinValid[idx]) {
      S.customFinValid[idx] = false;
      showHudToast("FINISH FLAG CLEARED", hudCol(COLOR_AMBER), 1000);
    } else {
      S.customFinLat[idx] = refLat;
      S.customFinLon[idx] = refLon;
      S.customFinValid[idx] = true;
      showHudToast(liveGps ? "GPS FINISH FLAG LOCKED" : "SIM FINISH FLAG LOCKED",
                   hudCol(COLOR_CYAN), 1100);
    }
  }
  if (idx == 0 && S.freeStageType == TYPE_TRACK &&
      S.runState != STATE_RUNNING) {
    TrackProEngine::instance().resetSessionForStage(0);
  }
  s_saveSettingsReq = true;
  AudioEngine::instance().enqueueTone(1550, 26, 0.24f, 1, 0, false);
}

void hudToggleStageFlagFromRecce(bool isFinish) {
  hudToggleStageFlagLocked(S.stageIdx, isFinish);
}

// ============================================================================
// STAGE LAUNCH / COUNTDOWN SEQUENCER (RALLY / TRACK / DRAG)
// ============================================================================
void startStageCountdown() {
  const StageDef st = hudResolveStage(S);
  S.menuOpen = false;
  S.timeslipOpen = false;
  S.resultsTimerSec = 0.0f;

  if (st.type == TYPE_DRAG) {
    DragTimer::instance().armTree();
    return;
  }

  resetStageRunState(false);
  S.runState = STATE_STAGING_COUNTDOWN;
  S.greenGoFlash = false;
  S.lastCountdownBeep = -1;
  if (S.demoSimOn) {
    S.gear = 1;
    S.rpm = (uint16_t)(S.redlineRpm * 0.65f);
  }

  if (st.type == TYPE_TRACK) {
    uint32_t randHoldMs = 600 + (esp_random() % 2400);
    S.track.f1StartDurationSec = 5.0f + (float)randHoldMs / 1000.0f;
    S.wrcCountdownSec = S.track.f1StartDurationSec;
    S.track.f1LastLitPod = 1;
    AudioEngine::instance().enqueueTone(780, 75, 0.35f, 1, 0, false);
    showHudToast("F1 5 LIGHTS ARMED", hudCol(COLOR_RED), 1200);
  } else {
    S.wrcCountdownSec = 5.0f;
    AudioEngine::instance().enqueueCue(CUE_C_5, false);
    AudioEngine::instance().enqueueTone(880, 75, 0.35f, 1, 0, false);
    showHudToast("WRC 5s COUNTDOWN", hudCol(COLOR_AMBER), 1200);
  }
  hudNotifyCamEvent(CAM_EVT_TREE_ARM);
}

void releaseStageLaunchNow() {
  const StageDef st = hudResolveStage(S);
  if (st.type == TYPE_DRAG) {
    DragTimer::instance().triggerManualOrEarlyLaunch();
    return;
  }

  S.wrcCountdownSec = 0.0f;
  S.runState = STATE_RUNNING;
  S.greenGoFlash = true;
  S.greenGoExpireMs = millis() + 950;
  S.elapsedSec = 0.0f;
  S.distMeters = 0.0f;
  S.gpsGatePassed = false;
  if (S.demoSimOn) {
    S.gear = 1;
    S.speedKph = 38.0f;
  }
#if !HUD_TESTING_DISABLE_ERRORS
  else if (!S.gpsFixOk && !S.obdOk) {
    showHudToast("NO GPS/OBD TELEM", hudCol(COLOR_AMBER), 1400);
  }
#endif
  hudSetSyncTag("LAUNCH_SYNC");
  hudNotifyCamEvent(CAM_EVT_LAUNCH);

  AudioEngine::instance().enqueueTone(1760, 160, 0.45f, 1, 0, false);
  if (st.type == TYPE_RALLY) {
    AudioEngine::instance().enqueueCue(CUE_GO, false);
    RecceEngine::instance().resetSpokenFlags();
    uint16_t recceCnt = RecceEngine::instance().getNoteCount();
    float stageLenM = st.lengthKm * 1000.0f;
    if (recceCnt > 0) {
      const RecceNote *rn = RecceEngine::instance().getNotes();
      if (rn && rn[0].distM <= 140) {
        int gapNext = (recceCnt > 1)
                          ? max(0, (int)rn[1].distM - (int)rn[0].distM - 35)
                          : 100;
        bool isRed = (strcmp(rn[0].sev, "RED") == 0);
        bool nearFin = ((float)rn[0].distM >= stageLenM - 350.0f);
        AudioEngine::instance().enqueuePacenote(
            (int)rn[0].distM, rn[0].dir, rn[0].grade, rn[0].mods,
            gapNext <= (int)RALLY_LAYOUT_INTO_GAP_M, isRed, nearFin);
        RecceEngine::instance().markNoteSpoken(0);
        S.activePacenoteIdx = 0;
        S.lastSpokenNoteIdx = 0;
      }
    } else if (S.stageIdx != 0) {
      const Pacenote &p0 = PACENOTES[0];
      uint8_t g0 = parsePacenoteGrade(p0.grade, 6);
      bool isInto0 = (p0.distToNext <= RALLY_LAYOUT_INTO_GAP_M);
      AudioEngine::instance().enqueuePacenote(
          (int)RALLY_LAYOUT_FIRST_M, p0.dir, g0, p0.mod, isInto0,
          strcmp(p0.sev, "RED") == 0, stageLenM <= 470.0f);
      S.lastSpokenNoteIdx = 0;
      s_lastFallbackSeq = 0;
    }
  }

  if (S.sdOk) {
    hudStartTelemetryLog();
  }
  showHudToast("GREEN LIGHT · GO!", hudCol(COLOR_EMERALD), 1100);
}

void enterDeepSleep() {
  static bool s_sleeping = false;
  if (s_sleeping)
    return;
  s_sleeping = true;

  // 1. Stop active camera recording before entering PHASE_SLEEP (~400ms max wait with early exit)
  if (CamBleEngine::instance().stopRecording("SLEEP")) {
    const uint32_t camStopT0 = millis();
    while ((millis() - camStopT0) < 400UL &&
           CamBleEngine::instance().isStopPending()) {
      esp_task_wdt_reset();
      vTaskDelay(pdMS_TO_TICKS(15));
    }
  }

  // 2. Publish PHASE_SLEEP so Core 0 tasks self-park cleanly outside all mutexes
  if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
    S.powerPhase = PHASE_SLEEP;
    if (S.lowBattAutoDimmed) {
      S.scrBrightIdx = S.savedScrBrightIdx;
      S.lowBattAutoDimmed = false;
    }
    xSemaphoreGive(xDataMutex);
  } else {
    S.powerPhase = PHASE_SLEEP;
  }
  s_sleepPhaseFlag.store(true, std::memory_order_release);
  AudioEngine::instance().stopAll();

  // 3. Cooperative self-park wait (<=250ms) for hSensorTask & AudioPcmTask with zero mutexes held
  const uint32_t parkT0 = millis();
  while ((millis() - parkT0) < 250UL) {
    const bool sensorDone =
        (!hSensorTask) || s_sensorParked.load(std::memory_order_acquire);
    const bool audioDone = (!AudioEngine::instance().isInitialized()) ||
                           AudioEngine::instance().isSleepParked();
    if (sensorDone && audioDone)
      break;
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  // 4. Disarm Task Watchdog before sleeping & exporting SD logs (never vTaskSuspend mid-mutex)
  if (hSensorTask) {
    esp_task_wdt_delete(hSensorTask);
  }
  esp_task_wdt_delete(nullptr);
  esp_task_wdt_deinit();

  saveSettingsNvs();
  saveBattNvs();
  saveFaultsNvs();
  showHudToast("DEEP SLEEP...", hudCol(COLOR_RED), 400);
  if (RecceEngine::instance().getNoteCount() > 0 && S.sdOk) {
    RecceEngine::instance().exportAllFormatsToSd();
  }
  TelemetryLogger::instance().closeFile();
  BleRadioCoordinator::instance().stopAllForSleep();
  BleObdEngine::instance().disconnectClient();
  PhoneBridgeEngine::instance().disconnectClient();
  CamBleEngine::instance().disconnectClient();

  // Flush dark WS2812B frame and sleep GNSS/IMU/Display BEFORE cutting 5V boost
  // rail
  ledBus.clear(true);
  delay(10);
  if (S.ubloxOnline) {
    ublox.powerOff(0);
  }

  if (xWireMutex && xSemaphoreTake(xWireMutex, pdMS_TO_TICKS(250)) == pdTRUE) {
    if (bmi && S.imuOnline) {
      bmi->suspend();
    }
    DisplayFastEngine::instance().waitIdle();
    amoled.sleep(true);
    xSemaphoreGive(xWireMutex);
  }

  digitalWrite(PIN_5V_EN,
               LOW); // Power down 5V switched boost rail (LEDs + Amp + GNSS)
  rtc_gpio_pullup_en((gpio_num_t)PIN_BTN_2);
  rtc_gpio_pulldown_dis((gpio_num_t)PIN_BTN_2);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)PIN_BTN_2,
                               0); // RTC_GPIO 21 LOW wake
  esp_deep_sleep_start();
}

// ============================================================================
// WS2812B LED ENGINE (23 LEDs = 9 Top + 7 Left + 7 Right · Gamma 2.2)
// ============================================================================
inline void setGammaLed(uint8_t idx, uint8_t r, uint8_t g, uint8_t b,
                        float inten) {
  if (idx >= TOTAL_LEDS)
    return;
  leds[idx] =
      HudRgb(gammaScale(r, inten), gammaScale(g, inten), gammaScale(b, inten));
}

static void renderSingleSideTower(uint8_t baseOffset, float sideLatG,
                                  const HUDState &st) {
  const bool latActive = (sideLatG > 0.03f);
  const float latUnits = latActive ? ((sideLatG - 0.03f) / 1.18f) * 3.5f : 0.0f;
  const bool isBrk = (st.longG > 0.03f);
  const bool isAcc = (st.longG < -0.03f);

  if (st.evMode) {
    const bool opp = (st.evSideLedStyle == EV_TOWERS_OPPOSE);
    const float regenNorm = constrain(
        st.evRegenKw / max(25.0f, (float)st.evMaxRegenKw), 0.0f, 1.0f);
    uint8_t rr = 0, rg = 0, rb = 0, fr = 0, fg = 0, fb = 0;
    getEvRegenToneRgb(max(0.20f, regenNorm), rr, rg, rb);
    getBrakeToneRgb(max(0.50f, st.evFricG * 1.1f), fr, fg, fb);

    const bool hasFric = (st.evFricG > 0.03f);
    const float totBrkUnits =
        isBrk ? min(7.0f, ((st.longG - 0.03f) / 1.07f) * 7.0f) : 0.0f;
    const float sumG = max(0.001f, st.evRegenG + st.evFricG);
    const float fricShare = hasFric ? min(1.0f, st.evFricG / sumG) : 0.0f;
    const float fricUnits =
        hasFric ? max(min(totBrkUnits, 0.95f), totBrkUnits * fricShare) : 0.0f;
    const float oppFricUnits =
        hasFric ? constrain(((st.evFricG - 0.02f) / 0.85f) * 7.0f, 1.0f, 7.0f)
                : 0.0f;
    const float oppRegenUnits =
        isBrk && opp
            ? min(5.0f, max((st.evRegenG / max(0.25f, st.evMaxRegenG)) * 4.2f,
                            regenNorm * 4.8f))
            : 0.0f;

    const float absAccG = isAcc ? (-st.longG) : 0.0f;
    const float drvUnits =
        isAcc ? min(7.0f, ((absAccG - 0.03f) / 0.92f) * 7.0f) : 0.0f;

    for (int i = 0; i < NUM_SIDE_LEDS; i++) {
      float longInt = 0.0f;
      uint8_t lr = 0, lg = 0, lb = 0;
      if (isBrk) {
        if (opp) {
          float fc = constrain(oppFricUnits - (float)i, 0.0f, 1.0f);
          float rc = constrain(oppRegenUnits - (float)(6 - i), 0.0f, 1.0f);
          if (fc >= rc && fc > 0.025f) {
            longInt = fc;
            lr = fr;
            lg = fg;
            lb = fb;
          } else if (rc > 0.025f) {
            longInt = rc;
            lr = rr;
            lg = rg;
            lb = rb;
          }
        } else {
          float fc = constrain(fricUnits - (float)i, 0.0f, 1.0f);
          float topCum = min(totBrkUnits, (float)(i + 1));
          float rc = max(0.0f, topCum - max(fricUnits, (float)i));
          if (fc > 0.025f || rc > 0.025f) {
            longInt = min(1.0f, fc + rc);
            if (fc >= rc) {
              lr = fr;
              lg = fg;
              lb = fb;
            } else {
              lr = rr;
              lg = rg;
              lb = rb;
            }
          }
        }
      } else if (isAcc) {
        longInt = constrain(drvUnits - (float)(6 - i), 0.0f, 1.0f);
        if (longInt > 0.025f) {
          float posNorm = (float)(6 - i) / 6.0f;
          getEvDriveToneRgb(
              min(1.0f, absAccG * 0.58f + posNorm * min(1.0f, absAccG) * 0.42f),
              lr, lg, lb);
        }
      }

      float latInt = latActive
                         ? constrain(latUnits - (float)abs(i - 3), 0.0f, 1.0f)
                         : 0.0f;
      uint8_t ar = 0, ag = 0, ab = 0;
      if (latInt > 0.025f) {
        float distNorm = (float)abs(i - 3) / 3.0f;
        getEvLatToneRgb(sideLatG * 0.74f +
                            distNorm * min(1.35f, sideLatG) * 0.38f,
                        ar, ag, ab);
      }

      uint8_t idx = baseOffset + (uint8_t)i;
      if (longInt > 0.025f && latInt > 0.025f) {
        float sumW = longInt + latInt;
        uint8_t mr =
            (uint8_t)(((float)lr * longInt + (float)ar * latInt) / sumW);
        uint8_t mg =
            (uint8_t)(((float)lg * longInt + (float)ag * latInt) / sumW);
        uint8_t mb =
            (uint8_t)(((float)lb * longInt + (float)ab * latInt) / sumW);
        setGammaLed(
            idx, mr, mg, mb,
            constrain(max(longInt, latInt) + 0.35f * min(longInt, latInt), 0.0f,
                      1.0f));
      } else if (longInt > 0.025f) {
        setGammaLed(idx, lr, lg, lb, longInt);
      } else if (latInt > 0.025f) {
        setGammaLed(idx, ar, ag, ab, latInt);
      }
    }
    return;
  }

  // ICE Dual-Axis Longitudinal (Red Brake / Green Accel) + Cyan Lateral G
  const float brakeUnits = isBrk ? ((st.longG - 0.03f) / 1.07f) * 7.0f : 0.0f;
  const float accelUnits = isAcc ? ((-st.longG - 0.03f) / 0.92f) * 7.0f : 0.0f;
  const float absLong = fabsf(st.longG);

  for (int i = 0; i < NUM_SIDE_LEDS; i++) {
    float longInt = 0.0f;
    uint8_t lr = 0, lg = 0, lb = 0;
    if (isBrk) {
      longInt = constrain(brakeUnits - (float)i, 0.0f, 1.0f);
      float posNorm = (float)i / 6.0f;
      getBrakeToneRgb(absLong * 0.72f + posNorm * min(1.25f, absLong) * 0.40f,
                      lr, lg, lb);
    } else if (isAcc) {
      longInt = constrain(accelUnits - (float)(6 - i), 0.0f, 1.0f);
      float posNorm = (float)(6 - i) / 6.0f;
      getAccelToneRgb(absLong * 0.70f + posNorm * min(1.15f, absLong) * 0.48f,
                      lr, lg, lb);
    }

    float latInt =
        latActive ? constrain(latUnits - (float)abs(i - 3), 0.0f, 1.0f) : 0.0f;
    uint8_t ar = 0, ag = 0, ab = 0;
    if (latInt > 0.025f) {
      float distNorm = (float)abs(i - 3) / 3.0f;
      getLatToneRgb(sideLatG * 0.74f + distNorm * min(1.35f, sideLatG) * 0.38f,
                    ar, ag, ab);
    }

    uint8_t idx = baseOffset + (uint8_t)i;
    if (longInt > 0.025f && latInt > 0.025f) {
      float sumW = longInt + latInt;
      uint8_t mr = (uint8_t)(((float)lr * longInt + (float)ar * latInt) / sumW);
      uint8_t mg = (uint8_t)(((float)lg * longInt + (float)ag * latInt) / sumW);
      uint8_t mb = (uint8_t)(((float)lb * longInt + (float)ab * latInt) / sumW);
      setGammaLed(idx, mr, mg, mb,
                  constrain(max(longInt, latInt) + 0.35f * min(longInt, latInt),
                            0.0f, 1.0f));
    } else if (longInt > 0.025f) {
      setGammaLed(idx, lr, lg, lb, longInt);
    } else if (latInt > 0.025f) {
      setGammaLed(idx, ar, ag, ab, latInt);
    }
  }
}

void renderSideGTowers(const HUDState &st) {
  if (!st.evMode && st.sideLedMode == SIDE_RPM_LADDER &&
      (st.shiftTestTimerSec > 0.0f ||
       (st.shiftLightsOn && (st.obdOk || st.demoSimOn)))) {
    return; // RPM Ladder owns the side towers
  }
  const float leftLatG = (st.latG < 0.0f) ? (-st.latG) : 0.0f;
  const float rightLatG = (st.latG > 0.0f) ? st.latG : 0.0f;
  renderSingleSideTower(NUM_TOP_LEDS, leftLatG, st);
  renderSingleSideTower(NUM_TOP_LEDS + NUM_SIDE_LEDS, rightLatG, st);
}

static void renderOuterChassisAids(const HUDState &st, uint32_t nowMs) {
  struct AidColor {
    bool lit;
    uint8_t r, g, b;
  };
  AidColor aids[3];
  uint8_t count = 0;

  if (st.absActive) {
    bool even = ((nowMs / 85UL) % 2UL) == 0;
    aids[count++] = {true, 255, even ? (uint8_t)23 : (uint8_t)255,
                     even ? (uint8_t)68 : (uint8_t)255};
  }
  if (st.escActive) {
    bool on = ((nowMs / 115UL) % 2UL) == 0;
    aids[count++] = {on, 255, 234, 0};
  }
  if (st.tcActive) {
    bool on = ((nowMs / 95UL) % 2UL) == 0;
    aids[count++] = {on, 0, 176, 255};
  }

  auto applySlot = [](uint8_t idx, const AidColor &c) {
    if (c.lit)
      setGammaLed(idx, c.r, c.g, c.b, 1.0f);
    else
      leds[idx] = HudRgb(0, 0, 0);
  };

  if (count == 1) {
    const uint8_t slots[4] = {0, 1, 7, 8};
    for (uint8_t s : slots)
      applySlot(s, aids[0]);
  } else if (count == 2) {
    applySlot(0, aids[0]);
    applySlot(1, aids[0]);
    applySlot(7, aids[1]);
    applySlot(8, aids[1]);
  } else if (count >= 3) {
    // Simultaneous 3-aid split on outer 2x2: ABS=[0,8], ESC=[1], TC=[7]
    applySlot(0, aids[0]);
    applySlot(8, aids[0]);
    applySlot(1, aids[1]);
    applySlot(7, aids[2]);
  }
}

void updateHardwareLeds(const HUDState &st) {
  if (st.powerPhase == PHASE_SLEEP) {
    ledBus.clear(true);
    return;
  }

  uint8_t masterBrt =
      (st.ledBrightIdx == 1) ? 153 : ((st.ledBrightIdx == 2) ? 76 : 255);
  ledBus.setBrightness(masterBrt);
  for (int i = 0; i < TOTAL_LEDS; i++)
    leds[i] = HudRgb(0, 0, 0);

  uint32_t nowMs = millis();

  // 1. LED Test Override
  if (st.ledTestTimerSec > 0.0f) {
    int step = constrain((int)(4.0f - st.ledTestTimerSec), 0, 3);
    HudRgb palette[4] = {HudRgb(255, 23, 68), HudRgb(0, 230, 118),
                         HudRgb(41, 121, 255), HudRgb(255, 255, 255)};
    for (int i = 0; i < TOTAL_LEDS; i++)
      leds[i] = palette[step];
    ledBus.show();
    return;
  }

  // 2. Green GO Flash
  if (st.greenGoFlash && nowMs < st.greenGoExpireMs) {
    bool on = ((nowMs / 65) % 2) == 0;
    if (on) {
      for (int i = 0; i < TOTAL_LEDS; i++)
        setGammaLed(i, 0, 230, 118, 1.0f);
    }
    ledBus.show();
    return;
  }

  // 3. Staging / Countdown Sequences
  if (st.runState == STATE_STAGING_COUNTDOWN) {
    if (hudResolveStage(st).type == TYPE_DRAG) {
      if (st.drag.redLit) {
        bool on = ((nowMs / 120) % 2) == 0;
        if (on)
          for (int i = 0; i < NUM_TOP_LEDS; i++)
            setGammaLed(i, 255, 23, 68, 1.0f);
      } else if (st.drag.greenLit) {
        for (int i = 0; i < NUM_TOP_LEDS; i++)
          setGammaLed(i, 0, 230, 118, 1.0f);
      } else {
        setGammaLed(0, 0, 229, 255, 0.9f);
        setGammaLed(1, 0, 229, 255, 0.9f);
        setGammaLed(7, 0, 229, 255, 0.9f);
        setGammaLed(8, 0, 229, 255, 0.9f);
        if (st.drag.amberLit[0]) {
          setGammaLed(2, 255, 234, 0, 1.0f);
          setGammaLed(6, 255, 234, 0, 1.0f);
        }
        if (st.drag.amberLit[1]) {
          setGammaLed(3, 255, 234, 0, 1.0f);
          setGammaLed(5, 255, 234, 0, 1.0f);
        }
        if (st.drag.amberLit[2]) {
          setGammaLed(4, 255, 234, 0, 1.0f);
        }
      }
    } else if (hudResolveStage(st).type == TYPE_TRACK) {
      static const uint8_t pods[5] = {0, 2, 4, 6, 8};
      float elapsed = max(0.0f, st.track.f1StartDurationSec - st.wrcCountdownSec);
      int litPods = constrain((int)floorf(elapsed) + 1, 1, 5);
      for (int p = 0; p < litPods; p++)
        setGammaLed(pods[p], 255, 23, 68, 1.0f);
    } else {
      int redPods = constrain((int)ceilf(st.wrcCountdownSec), 0, 5);
      for (int p = 0; p < redPods; p++)
        setGammaLed(2 + p, 255, 23, 68, 1.0f);
    }
    ledBus.show();
    return;
  }

  // 4. GT3 Redline Blink-Only Flash (ICE only; Green -> Yellow -> 160ms
  // Blinking Red, NO solid Red)
  const uint16_t flashRpm = (uint16_t)(st.redlineRpm * 0.965f);
  const bool shiftGateActive =
      !st.evMode && (st.shiftTestTimerSec > 0.0f ||
                     (st.shiftLightsOn && (st.obdOk || st.demoSimOn)));
  const bool inRedlineStrobe = shiftGateActive && (st.rpm >= flashRpm);

  const StageDef activeStageDef = hudResolveStage(st);
  if (inRedlineStrobe) {
    bool strobeOn = ((nowMs / 160UL) % 2UL) == 0;
    if (strobeOn) {
      for (int i = 0; i < NUM_TOP_LEDS; i++)
        setGammaLed(i, 255, 23, 68, 1.0f);
      if (st.sideLedMode == SIDE_RPM_LADDER) {
        for (int i = NUM_TOP_LEDS; i < TOTAL_LEDS; i++)
          setGammaLed(i, 255, 23, 68, 1.0f);
      }
    }
  } else if (activeStageDef.type == TYPE_DASH) {
    // 5b. Free Mode Dashboard: 9-LED Horizontal RPM Shift Bar
    //     3 center GREEN [3,4,5], 2 on each side YELLOW [1,2] & [6,7], 1 on each edge RED [0] & [8]
    uint16_t minRpmDash = (uint16_t)(st.redlineRpm * 0.32f);
    float spanDash = (float)max(1, (int)flashRpm - (int)minRpmDash);
    float normDash =
        st.evMode
            ? constrain(fabsf(st.evPowerKw) / max(40.0f, (float)st.evMaxDriveKw),
                        0.0f, 1.0f)
            : ((st.obdOk || st.demoSimOn || st.shiftTestTimerSec > 0.0f)
                   ? constrain((float)((int)st.rpm - (int)minRpmDash) / spanDash,
                               0.0f, 1.0f)
                   : 0.0f);
    float prog5 = normDash * 5.0f;
    for (int k = 0; k < NUM_TOP_LEDS; k++) {
      int dist = abs(k - 4);
      float pwm = constrain(prog5 - (float)dist, 0.0f, 1.0f);
      if (pwm > 0.04f) {
        const bool isCenterGreen = (k >= 3 && k <= 5);
        const bool isEdgeRed = (k == 0 || k == 8);
        uint8_t lr = isCenterGreen ? 0 : 255;
        uint8_t lg = isCenterGreen ? 230 : (isEdgeRed ? 23 : 234);
        uint8_t lb = isCenterGreen ? 118 : (isEdgeRed ? 68 : 0);
        setGammaLed((uint8_t)k, lr, lg, lb, pwm);
      }
    }
    if (shiftGateActive) {
      int litSide = min(7, (int)floorf(normDash * 7.0f));
      for (int i = 0; i < NUM_SIDE_LEDS; i++) {
        int barIdx = 6 - i;
        if (barIdx < litSide) {
          uint8_t sr = (barIdx < 4) ? 0 : 255;
          uint8_t sg = (barIdx < 4) ? 230 : 234;
          uint8_t sb = (barIdx < 4) ? 118 : 0;
          setGammaLed((uint8_t)(NUM_TOP_LEDS + i), sr, sg, sb, 1.0f);
          setGammaLed((uint8_t)(NUM_TOP_LEDS + NUM_SIDE_LEDS + i), sr, sg, sb, 1.0f);
        }
      }
    }
  } else if (activeStageDef.type == TYPE_TRACK &&
             st.track.stint == STINT_COOL && st.runState == STATE_RUNNING) {
    // 5. Track Cool-Down Stint Cyan Wave
    float phase = (float)(nowMs % 1600) / 1600.0f * 4.5f;
    for (int k = 0; k < 5; k++) {
      float inten = max(0.15f, 1.0f - fabsf((float)k - phase) * 0.45f);
      setGammaLed(4 - k, 0, 229, 255, inten);
      setGammaLed(4 + k, 0, 229, 255, inten);
    }
  } else {
    // 6. Top 7 Inner Delta LEDs [1..7] (SIDES vs LEFT mode)
    if (st.gpsFixOk || st.demoSimOn || activeStageDef.type == TYPE_DRAG) {
      float purpleThresh = getPurpleDeltaThresholdSec(activeStageDef.type);
      float maxScaleSec =
          (activeStageDef.type == TYPE_TRACK) ? 1.5f : 4.5f;
      float progress =
          constrain((fabsf(st.deltaSec) / maxScaleSec) * 7.0f, 0.0f, 7.0f);
      bool isAhead = (st.deltaSec <= 0.0f);
      bool isPurple = (st.deltaSec <= -purpleThresh);

      uint8_t dr = isAhead ? (isPurple ? 224 : 0) : 255;
      uint8_t dg = isAhead ? (isPurple ? 64 : 230) : 23;
      uint8_t db = isAhead ? (isPurple ? 251 : 118) : 68;

      for (int k = 0; k < 7; k++) {
        float pwm = constrain(progress - (float)k, 0.0f, 1.0f);
        if (pwm > 0.02f) {
          int ledIdx =
              (st.deltaLedMode == DELTA_LEFT || isAhead) ? (1 + k) : (7 - k);
          setGammaLed((uint8_t)ledIdx, dr, dg, db, pwm);
        }
      }
    }

    // 7. Hazard Perimeter Pulse [0,8] from CAUTION / DANGER pacenotes
    if (st.hazardLedTimerSec > 0.0f && ((nowMs / 200UL) % 2UL) == 0) {
      uint8_t hr = 255, hg = st.hazardLedRed ? 23 : 234,
              hb = st.hazardLedRed ? 68 : 0;
      setGammaLed(0, hr, hg, hb, 0.85f);
      setGammaLed(8, hr, hg, hb, 0.85f);
    }

    // 8. ICE Shift Progression [0,8] & Optional SIDE_RPM_LADDER (Green ->
    // Yellow ONLY before blinking Red)
    if (shiftGateActive && st.rpm >= st.shiftStartRpm) {
      float p =
          constrain((float)(st.rpm - st.shiftStartRpm) /
                        (float)max(1, (int)flashRpm - (int)st.shiftStartRpm),
                    0.0f, 1.0f);
      uint8_t sr = (p < 0.50f) ? 0 : 255;
      uint8_t sg = (p < 0.50f) ? 230 : 234;
      uint8_t sb = (p < 0.50f) ? 118 : 0;
      setGammaLed(0, sr, sg, sb, 1.0f);
      setGammaLed(8, sr, sg, sb, 1.0f);

      if (st.sideLedMode == SIDE_RPM_LADDER) {
        int litCount = min(7, (int)floorf(p * 7.0f) + 1);
        for (int i = 0; i < NUM_SIDE_LEDS; i++) {
          int barIdx = 6 - i; // bottom-up
          if (barIdx < litCount) {
            uint8_t lr = (barIdx < 4) ? 0 : 255;
            uint8_t lg = (barIdx < 4) ? 230 : 234;
            uint8_t lb = (barIdx < 4) ? 118 : 0;
            setGammaLed((uint8_t)(NUM_TOP_LEDS + i), lr, lg, lb, 1.0f);
            setGammaLed((uint8_t)(NUM_TOP_LEDS + NUM_SIDE_LEDS + i), lr, lg, lb,
                        1.0f);
          }
        }
      }
    }
  }

  // 9. Outer 2-Per-Side Chassis Safety Aids [0,1] & [7,8] (ABS / ESC / TC —
  // active in BOTH ICE & EV)
  renderOuterChassisAids(st, nowMs);

  // 10. Side 2x7 Towers: EV Dual-Regen/Fric or ICE Dual-Axis G-Bars (skipped if
  // RPM ladder active)
  renderSideGTowers(st);
  ledBus.show();
}

// ============================================================================
// REAL-TIME DEMO / VIRTUAL PHYSICS ENGINE (WHEN DEMO MODE ENABLED ON BENCH)
// ============================================================================
static inline void updatePeakGTelemetry() {
  float totG = hypotf(S.latG, S.longG);
  if (totG > S.peakG) {
    S.peakG = totG;
    S.peakLongG = S.longG;
    S.peakLatG = S.latG;
  }
  if (S.longG < -0.04f && (-S.longG) > S.peakAccelG)
    S.peakAccelG = -S.longG;
  if (S.longG > 0.04f && S.longG > S.peakBrakeG)
    S.peakBrakeG = S.longG;
  if (fabsf(S.latG) > S.peakLatMaxG)
    S.peakLatMaxG = fabsf(S.latG);
}

void hudTriggerHazardFlash(bool isDanger) {
  s_hazardPulseDanger = isDanger;
  __atomic_add_fetch(&s_hazardPulseSeq, 1U, __ATOMIC_RELEASE);
}

void hudPlaySensorAlarmTone(SensorAlertLevel lvl) {
  if (S.audioMode == AUDIO_MUTED || S.audioMode == AUDIO_VOICE_ONLY ||
      S.audioVolumePct == 0)
    return;
  if (lvl == ALERT_CRIT) {
    AudioEngine::instance().enqueueTone(1280, 75, 0.55f, 3, 20, true);
  } else if (lvl == ALERT_WARN) {
    AudioEngine::instance().enqueueTone(920, 75, 0.45f, 2, 20, false);
  } else if (lvl == ALERT_COLD) {
    AudioEngine::instance().enqueueTone(620, 80, 0.35f, 1, 0, false);
  }
}

void hudRequestObdDtcClear() {
  S.dtcCount = 0;
  S.dtcClearRequested = true;
  S.alarmAckHash = 0;
  S.alarmPopupHash = 0;
  S.alarmForceOpen = false;
}

void computeEvPowerAndBraking(float longG, float speedKph,
                              bool keepCanKw = false) {
  const float m = max(800.0f, (float)S.evMassKg);
  const float g = 9.80665f;
  const float v = max(0.0f, speedKph / 3.6f);
  const float dragForceN = m * g * 0.013f + 0.404f * v * v;
  const float coastDragG = dragForceN / (m * g);
  S.evDragG = coastDragG;

  const float spdTaper =
      (speedKph <= 1.5f)
          ? 0.0f
          : ((speedKph < 12.0f) ? max(0.12f, (speedKph - 1.5f) / 10.5f) : 1.0f);
  float socTaper = 1.0f;
  if (S.evTelemetrySource == EV_SRC_OBD_HV_CAN && S.evSocPct > 85.0f) {
    socTaper = max(0.12f, 1.0f - ((S.evSocPct - 85.0f) / 15.0f) * 0.88f);
  }

  const float maxRegKw = max(15.0f, (float)S.evMaxRegenKw);
  const float maxRegenW = maxRegKw * 1000.0f * spdTaper * socTaper;
  const float maxRegenTorqueG = max(0.08f, S.evMaxRegenG) * spdTaper * socTaper;
  const float powerLimG = maxRegenW / (0.88f * m * g * max(v, 3.5f));
  const float motorRegenCapG = min(maxRegenTorqueG, powerLimG);
  const float nonFricCapG = motorRegenCapG + coastDragG;
  S.evRegenCapG = motorRegenCapG;

  const bool evAct = isEvPowerActive(S);
  if (longG > 0.03f) {
    const float totalBrkG = longG;
    float nonFricG = min(totalBrkG, nonFricCapG);
    if (keepCanKw && S.evPowerKw < -0.5f) {
      float canRegenW = min(maxRegKw * 1000.0f, fabsf(S.evPowerKw) * 1000.0f);
      float canMotorG = canRegenW / (0.88f * m * g * max(v, 3.5f));
      nonFricG = min(totalBrkG, canMotorG + coastDragG);
    }
    const float fricG = max(0.0f, totalBrkG - nonFricG);
    const float motorBrkG = max(0.0f, nonFricG - coastDragG);
    float regenKw = keepCanKw ? max(0.0f, -S.evPowerKw)
                              : min(maxRegKw * socTaper,
                                    (motorBrkG * m * g * v * 0.88f) / 1000.0f);
    S.evRegenG = nonFricG;
    S.evFricG = fricG;
    S.evRegenFrac = (totalBrkG > 0.03f) ? (nonFricG / totalBrkG) : 1.0f;
    S.evRegenKw = regenKw;
    if (!keepCanKw)
      S.evPowerKw = -regenKw;
    if (evAct && regenKw > S.evPeakRegenKw)
      S.evPeakRegenKw = regenKw;
  } else {
    const float wheelForceN = max(0.0f, m * (-longG * g) + dragForceN);
    const float accG = max(0.0f, -longG);
    const float maxDrvKw = max(30.0f, (float)S.evMaxDriveKw);
    const float rawKw = (wheelForceN * v) / 910.0f +
                        ((accG > 0.05f && v < 8.0f) ? (accG * 14.0f) : 0.0f);
    const float driveKw = (longG > 0.015f) ? 0.0f : min(maxDrvKw, rawKw);
    S.evRegenG = 0.0f;
    S.evFricG = 0.0f;
    S.evRegenFrac = 1.0f;
    S.evRegenKw = 0.0f;
    if (!keepCanKw)
      S.evPowerKw = driveKw;
    if (evAct && S.evPowerKw > S.evPeakDriveKw)
      S.evPeakDriveKw = S.evPowerKw;
  }

  if (!keepCanKw) {
    const float hvNom = (S.evMaxDriveKw >= 400) ? 740.0f : 385.0f;
    const float sagSlope = (S.evMaxDriveKw >= 400) ? 0.06f : 0.09f;
    S.evHvPackV =
        (int16_t)lroundf(hvNom * (0.88f + (S.evSocPct / 100.0f) * 0.18f) -
                         S.evPowerKw * sagSlope);
  }
}

void updateChassisAidStates(uint32_t nowMs) {
  bool demoCycleAbs = false, demoCycleEsc = false, demoCycleTc = false;
  if (S.chassisAidDemoOn) {
    uint8_t phase = (uint8_t)((nowMs / 1500UL) % 3UL);
    demoCycleAbs = (phase == 0);
    demoCycleEsc = (phase == 1);
    demoCycleTc = (phase == 2);
  }
  const float combG = hypotf(S.longG, S.latG);
  S.absActive =
      S.manualAbs || demoCycleAbs || (S.longG > 0.92f && S.speedKph > 12.0f);
  S.escActive =
      S.manualEsc || demoCycleEsc || (combG > 1.16f || fabsf(S.latG) > 1.12f);
  S.tcActive =
      S.manualTc || demoCycleTc || (S.longG < -0.78f && S.speedKph < 110.0f);
}

void hudApplyEvPresetLocked(uint8_t idx) {
  if (idx >= EV_PRESET_COUNT)
    idx = 0;
  S.evPresetIdx = idx;
  const EvVehiclePreset &p = EV_VEHICLE_PRESETS[idx];
  S.evMassKg = p.massKg;
  S.evMaxDriveKw = p.maxDriveKw;
  S.evMaxRegenKw = p.maxRegenKw;
  S.evMaxRegenG = p.maxRegenG;
  S.evPeakDriveKw = 0.0f;
  S.evPeakRegenKw = 0.0f;
  computeEvPowerAndBraking(S.longG, S.speedKph, false);
  s_saveSettingsReq = true;
}

void hudSetVehHealthPresetLocked(VehHealthSimPreset preset) {
  S.vehSimPreset = preset;
  S.alarmAckHash = 0;
  S.alarmPopupHash = 0;
  S.alarmForceOpen = false;
  S.dtcCount = 0;
  if (preset == VEH_SIM_NORM) {
    S.oilTempC = 96;
    S.oilPressBar = 4.1f;
    S.ectC = 91;
    S.iatTempC = 32;
    S.boostBar = 0.85f;
    S.car12vV = 14.1f;
    S.evCellTempC = 34;
    S.evInvTempC = 58;
    S.evMotTempC = 66;
    S.evSocPct = 78.0f;
    S.evAux12vV = 13.8f;
    S.evCellDeltaMv = 18;
    S.tpmsMinBar = 2.3f;
    S.brkTempC = 290;
    if (!S.demoSimOn && !isObdActiveState(S)) {
      S.sensorValidMask = 0;
    }
  } else {
    S.sensorValidMask |= (VALID_ECT | VALID_BOOST | VALID_OIL_TEMP |
                          VALID_OIL_PRESS | VALID_IAT | VALID_CAR_12V |
                          VALID_EV_BMS | VALID_EV_SOC | VALID_TPMS |
                          VALID_BRK_TEMP);
    if (preset == VEH_SIM_COLD) {
      S.oilTempC = 46;
      S.oilPressBar = 4.6f;
      S.ectC = 52;
      S.iatTempC = 8;
      S.boostBar = 0.25f;
      S.car12vV = 14.3f;
      S.evCellTempC = 7;
      S.evInvTempC = 22;
      S.evMotTempC = 24;
      S.evSocPct = 62.0f;
      S.evAux12vV = 13.9f;
      S.evCellDeltaMv = 24;
      S.tpmsMinBar = 2.0f;
      S.brkTempC = 85;
    } else if (preset == VEH_SIM_WARN) {
      S.oilTempC = 123;
      S.oilPressBar = 1.6f;
      S.ectC = 102;
      S.iatTempC = 58;
      S.boostBar = 1.68f;
      S.car12vV = 13.6f;
      S.evCellTempC = 46;
      S.evInvTempC = 96;
      S.evMotTempC = 104;
      S.evSocPct = 92.0f;
      S.evAux12vV = 13.2f;
      S.evCellDeltaMv = 74;
      S.tpmsMinBar = 1.72f;
      S.brkTempC = 585;
    } else if (preset == VEH_SIM_CRIT) {
      S.oilTempC = 136;
      S.oilPressBar = 0.8f;
      S.ectC = 109;
      S.iatTempC = 71;
      S.boostBar = 1.92f;
      S.car12vV = 11.4f;
      S.evCellTempC = 53;
      S.evInvTempC = 114;
      S.evMotTempC = 122;
      S.evSocPct = 9.0f;
      S.evAux12vV = 11.5f;
      S.evCellDeltaMv = 138;
      S.tpmsMinBar = 1.32f;
      S.brkTempC = 725;
      S.dtcCount = 1;
      if (S.evMode) {
        snprintf(S.dtcs[0].code, sizeof(S.dtcs[0].code), "P0A80");
        S.dtcs[0].level = ALERT_CRIT;
        snprintf(S.dtcs[0].title, sizeof(S.dtcs[0].title),
                 "HV PACK CELL IMBALANCE");
        snprintf(S.dtcs[0].action, sizeof(S.dtcs[0].action),
                 "THERMAL DERATE / BOX NOW");
      } else {
        snprintf(S.dtcs[0].code, sizeof(S.dtcs[0].code), "P0524");
        S.dtcs[0].level = ALERT_CRIT;
        snprintf(S.dtcs[0].title, sizeof(S.dtcs[0].title), "OIL PRESS TOO LOW");
        snprintf(S.dtcs[0].action, sizeof(S.dtcs[0].action),
                 "KILL ENGINE / PULL OFF NOW");
      }
    } else if (preset == VEH_SIM_TIRE) {
      S.oilTempC = 98;
      S.oilPressBar = 4.0f;
      S.ectC = 92;
      S.iatTempC = 34;
      S.boostBar = 0.90f;
      S.car12vV = 14.1f;
      S.evCellTempC = 36;
      S.evInvTempC = 64;
      S.evMotTempC = 72;
      S.evSocPct = 74.0f;
      S.evAux12vV = 13.8f;
      S.evCellDeltaMv = 22;
      S.tpmsMinBar = 1.35f;
      S.brkTempC = 710;
    }
    if (S.evMode && (preset == VEH_SIM_WARN || preset == VEH_SIM_CRIT ||
                     preset == VEH_SIM_COLD)) {
      S.evTelemetrySource = EV_SRC_OBD_HV_CAN;
    }
    S.alarmForceOpen = true;
  }
  computeEvPowerAndBraking(S.longG, S.speedKph, false);
}

void stepDemoPhysics(float dt, uint32_t nowMs) {
  const StageDef st = hudResolveStage(S);
  float desiredLongG = 0.0f, desiredLatG = 0.0f;

  if (st.type == TYPE_DRAG) {
    float vMs = S.speedKph / 3.6f;
    float acc =
        8.4f * constrain(1.0f - (S.speedKph / 235.0f) * 0.52f, 0.25f, 1.0f);
    S.speedKph = constrain(S.speedKph + acc * 3.6f * dt, 0.0f, 232.0f);
    desiredLongG = -acc / 9.81f;
    desiredLatG = 0.02f * sinf(nowMs * 0.008f);
    S.distMeters += ((vMs + (S.speedKph / 3.6f)) * 0.5f) * dt;
  } else if (st.type == TYPE_TRACK) {
    float phase = fmodf(S.distMeters, 340.0f) / 340.0f;
    float targetKph =
        (phase < 0.45f) ? 192.0f : ((phase < 0.72f) ? 78.0f : 138.0f);
    if (S.track.stint == STINT_COOL)
      targetKph = min(targetKph, 95.0f);
    if (S.track.pitLimiterOn)
      targetKph = min(targetKph, 60.0f);
    float acc = (targetKph > S.speedKph) ? 5.2f : -9.8f;
    S.speedKph = constrain(S.speedKph + acc * 3.6f * dt, 35.0f, 215.0f);
    desiredLongG = -acc / 9.81f;
    desiredLatG = (phase > 0.48f && phase < 0.85f)
                      ? (1.05f * sinf((phase - 0.48f) * 8.4f))
                      : 0.05f;
    S.distMeters += (S.speedKph / 3.6f) * dt;
  } else {
    float cycle = fmodf(S.distMeters, 240.0f) / 240.0f;
    float targetKph =
        (cycle < 0.48f) ? 148.0f : ((cycle < 0.76f) ? 68.0f : 112.0f);
    float acc = (targetKph > S.speedKph) ? 4.8f : -8.5f;
    S.speedKph = constrain(S.speedKph + acc * 3.6f * dt, 28.0f, 185.0f);
    desiredLongG = -acc / 9.81f;
    desiredLatG = (cycle > 0.50f && cycle < 0.88f)
                      ? (0.95f * sinf((cycle - 0.50f) * 8.0f))
                      : 0.04f;
    S.distMeters += (S.speedKph / 3.6f) * dt;
  }

  S.longG += (desiredLongG - S.longG) * min(1.0f, dt * 8.5f);
  S.latG += (desiredLatG - S.latG) * min(1.0f, dt * 8.0f);

  updatePeakGTelemetry();
  if (S.speedKph > S.topSpeedKph)
    S.topSpeedKph = S.speedKph;

  uint8_t g = 6;
  for (uint8_t i = 1; i <= 6; i++) {
    if (S.speedKph <= GEAR_MAX_KPH[i] * 0.985f) {
      g = i;
      break;
    }
  }
  S.gear = g;
  float idleRpm = S.redlineRpm * 0.28f;
  S.rpm = (uint16_t)constrain(idleRpm + (S.speedKph / GEAR_MAX_KPH[g]) *
                                            (S.redlineRpm * 1.01f - idleRpm),
                              idleRpm * 0.75f, (float)S.redlineRpm + 200.0f);
  if (S.vehSimPreset == VEH_SIM_NORM && S.dtcCount == 0) {
    S.boostBar +=
        ((S.longG < -0.1f ? 1.18f : (S.longG > 0.2f ? -0.42f : 0.24f)) -
         S.boostBar) *
        min(1.0f, dt * 6.0f);
    if (S.boostBar > S.peakBoostBar)
      S.peakBoostBar = S.boostBar;
    S.ectC = 91;
    S.oilTempC = 96;
    S.oilPressBar = (S.rpm > 1100)
                        ? constrain(2.2f + (S.rpm / (float)max((uint16_t)4000,
                                                               S.redlineRpm)) *
                                               2.8f,
                                    1.8f, 5.4f)
                        : 1.5f;
    S.iatTempC = 32;
    S.car12vV = 14.1f;
    S.evCellTempC = 34;
    S.evInvTempC = 58;
    S.evMotTempC = 66;
    S.evCellDeltaMv = 18;
    S.evAux12vV = 13.8f;
    S.tpmsMinBar = 2.3f;
    S.brkTempC = 290;
  }
  S.sensorValidMask |=
      (VALID_ECT | VALID_BOOST | VALID_OIL_TEMP | VALID_OIL_PRESS | VALID_IAT |
       VALID_CAR_12V | VALID_EV_BMS | VALID_EV_SOC | VALID_TPMS |
       VALID_BRK_TEMP);
  if (S.evMode) {
    computeEvPowerAndBraking(S.longG, S.speedKph, false);
  }

  // Synthesize realistic lat/lon path for Menger Curvature Recce demo
  double baseLat = S.customGateValid[S.stageIdx]
                       ? S.customLat[S.stageIdx]
                       : (st.lat0 != 0.0f ? (double)st.lat0 : 43.2310);
  double baseLon = S.customGateValid[S.stageIdx]
                       ? S.customLon[S.stageIdx]
                       : (st.lon0 != 0.0f ? (double)st.lon0 : -3.8920);
  float ang = S.distMeters / 85.0f;
  S.gpsLat = baseLat + (S.distMeters * 0.0000072) + 0.00055 * sinf(ang);
  S.gpsLon = baseLon + (S.distMeters * 0.0000055) + 0.00055 * cosf(ang);
  S.sats = 18;
  S.hdop = 0.78f;
  S.gpsFixOk = true;

  if (st.type == TYPE_RALLY) {
    float env = constrain(S.distMeters / 110.0f, 0.0f, 1.0f);
    S.deltaSec = env * sinf((S.distMeters / 620.0f) * TWO_PI) * 3.8f;
  }
}

static float gpsDistApproxM(double lat1, double lon1, double lat2,
                            double lon2) {
  return hudGpsDistMeters(lat1, lon1, lat2, lon2);
}

// ============================================================================
// CORE 0 HIGH-RATE SENSOR & TELEMETRY TASK (200Hz IMU · 25Hz GNSS/SD/RECCE)
// ============================================================================
void sensorTelemetryTask(void * /*pvParameters*/) {
  esp_task_wdt_add(nullptr);
  TickType_t xLastWakeTime = xTaskGetTickCount();
  const TickType_t xFreq = pdMS_TO_TICKS(5); // Exact 200Hz loop
  uint8_t div25Hz = 0;
  uint8_t div10Hz = 19;
  uint8_t div1Hz = 9;
  uint8_t trailDiv = 0;
  uint32_t lastStepMs = millis();
  uint32_t lastGnssRxMs = 0;
  uint32_t lastBattSaveMs = millis();
  float lastSavedMah = S.battRemMah;

  const bool tmpPresent = S.tmp117Present;
  const uint8_t tmpAddr = S.tmp117Addr;
  bool prevVbus = S.vbusPresent;
  bool pmicBattPresCache = S.battPresent;
  bool localThPaused = false;
  uint16_t lastAppliedChgMa = pmicBattPresCache ? S.chargeLimitMa : 0;
  bool thFoldbackCache = false;
  float battTempCache = S.battTempC;
  float pcbTempCache = S.pcbTempC;
  float coreTempCache = S.amoledTempC;
  float estLoadMaFlt = 420.0f;
  float lowBattCritSec = 0.0f;
  uint8_t lastPmicFaultEdge = 0;
  bool pendingZeroImu = false;
  float pendingZeroAx = 0.0f, pendingZeroAy = 0.0f, pendingZeroAz = 1.0f;
  bool pendingGnss = false;
  bool pendingGnssFixOk = false;
  uint32_t pendingGnssMs = 0;
  double pendingLat = 0.0, pendingLon = 0.0;
  float pendingAlt = 0.0f, pendingSpdKph = 0.0f, pendingHdop = 9.99f,
        pendingHead = 0.0f;
  uint8_t pendingSats = 0;
  bool pending25HzStep = false;

  for (;;) {
    if (s_sleepPhaseFlag.load(std::memory_order_acquire) ||
        S.powerPhase == PHASE_SLEEP) {
      s_sensorParked.store(true, std::memory_order_release);
      for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
      }
    }
    esp_task_wdt_reset();
    vTaskDelayUntil(&xLastWakeTime, xFreq);
    if (s_sleepPhaseFlag.load(std::memory_order_acquire) ||
        S.powerPhase == PHASE_SLEEP) {
      s_sensorParked.store(true, std::memory_order_release);
      for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
      }
    }
    uint32_t nowMs = millis();
    float dt = constrain((float)(nowMs - lastStepMs) / 1000.0f, 0.001f, 0.05f);
    lastStepMs = nowMs;

    // 1. Read BMI088 IMU @ 200Hz (I2C Wire mutex guarded, NEVER nested under
    // xDataMutex)
    float rawAx = 0.0f, rawAy = 0.0f, rawGz = 0.0f;
    float rawAbsAx = 0.0f, rawAbsAy = 0.0f, rawAbsAz = 0.0f;
    bool imuReadOk = false;
    bool wantZeroImu = s_zeroImuReq;
    if (S.imuOnline && bmi && (!S.demoSimOn || wantZeroImu) && xWireMutex &&
        xSemaphoreTake(xWireMutex, pdMS_TO_TICKS(3)) == pdTRUE) {
      bmi->readSensor();
      rawAbsAx = bmi->getAccelX_mss() / 9.80665f;
      rawAbsAy = bmi->getAccelY_mss() / 9.80665f;
      rawAbsAz = bmi->getAccelZ_mss() / 9.80665f;
      rawGz = bmi->getGyroZ_rads() * 57.29578f;
      if (wantZeroImu) {
        pendingZeroAx = rawAbsAx;
        pendingZeroAy = rawAbsAy;
        pendingZeroAz = rawAbsAz;
        pendingZeroImu = true;
      } else {
        rawAx = rawAbsAx - S.imuBiasX;
        rawAy = rawAbsAy - S.imuBiasY;
        imuReadOk = true;
      }
      xSemaphoreGive(xWireMutex);
    } else if (wantZeroImu && (!S.imuOnline || !bmi)) {
      pendingZeroAx = 0.0f;
      pendingZeroAy = 0.0f;
      pendingZeroAz = 1.0f;
      pendingZeroImu = true;
    }

    // 1b. PMU, TMP117 Thermal Foldback & Fault Telemetry @ ~10Hz (outside
    // xDataMutex)
    bool pmicSampleOk = false;
    float pmicBattV = 0.0f;
    bool pmicVbus = false;
    uint8_t pmicChgStatus = 0;
    uint16_t pmicActualChgMa = 0;
    uint8_t pmicFaultReg = 0;
    bool pmicFaultReadOk = false;
    bool thermalSampleOk = false;

    if (++div10Hz >= 20) {
      div10Hz = 0;
      if (xWireMutex &&
          xSemaphoreTake(xWireMutex, pdMS_TO_TICKS(4)) == pdTRUE) {
        float mv = (float)amoled.getBattVoltage();
        if (mv > 2500.0f) {
          pmicBattV = mv / 1000.0f;
        }
        pmicVbus = amoled.isVbusIn();
        if (!pmicVbus) {
          pmicBattPresCache = true; // Running on battery / 3.8V PSU on P3
        } else if (s_reprobeBattReq) {
          s_reprobeBattReq = false;
          pmicBattPresCache = hudProbeSy6970BatteryLocked();
          if (!pmicBattPresCache) {
            amoled.SY.disableCharge();
            setSy6970FastChargeMa(0);
            localThPaused = false;
            lastAppliedChgMa = 0;
          } else {
            lastAppliedChgMa = 0; // Force thermal loop below to re-apply charge target
          }
        }
        pmicChgStatus = (uint8_t)amoled.SY.chargeStatus();
        if (pmicBattPresCache && pmicVbus && (pmicChgStatus == 1 || pmicChgStatus == 2)) {
          int r12 = amoled.SY.readRegister(0x12);
          pmicActualChgMa =
              (r12 >= 0) ? (uint16_t)((r12 & 0x7F) * 50U) : lastAppliedChgMa;
          if (pmicActualChgMa == 0 && pmicChgStatus == 1)
            pmicActualChgMa = 256U;
        }
        pmicSampleOk = true;

        if (++div1Hz >= 10) {
          div1Hz = 0;
          int r0c = amoled.SY.readRegister(SY6970_REG_FAULT);
          if (r0c >= 0) {
            pmicFaultReg = (uint8_t)r0c;
            pmicFaultReadOk = true;
          }
          if (S.imuOnline && bmi) {
            if (S.demoSimOn) {
              bmi->readSensor();
            }
            pcbTempCache = bmi->getTemperature_C();
          }
          coreTempCache = amoled.readCoreTemp();
          if (tmpPresent) {
            float tTmp = battTempCache;
            if (readTmp117C(tmpAddr, &tTmp)) {
              battTempCache = tTmp;
            }
          } else {
            battTempCache = pcbTempCache;
          }

          ThermalChargePlan plan =
              calcThermalChargeTargetMa(tmpPresent, battTempCache, pcbTempCache,
                                        coreTempCache, localThPaused);
          thFoldbackCache = pmicBattPresCache ? plan.foldback : false;
          if (!pmicBattPresCache) {
            if (lastAppliedChgMa != 0 || pmicChgStatus != 0) {
              amoled.SY.disableCharge();
              setSy6970FastChargeMa(0);
              lastAppliedChgMa = 0;
            }
            localThPaused = false;
          } else if (plan.paused && !localThPaused) {
            amoled.SY.disableCharge();
            setSy6970FastChargeMa(0);
            localThPaused = true;
            lastAppliedChgMa = 0;
          } else if (!plan.paused && localThPaused) {
            setSy6970FastChargeMa(plan.targetMa);
            amoled.SY.enableCharge();
            localThPaused = false;
            lastAppliedChgMa = plan.targetMa;
          } else if (!plan.paused && plan.targetMa != lastAppliedChgMa) {
            setSy6970FastChargeMa(plan.targetMa);
            amoled.SY.enableCharge();
            lastAppliedChgMa = plan.targetMa;
          }
          thermalSampleOk = true;
        }
        xSemaphoreGive(xWireMutex);
      }
    }

    // 2. Poll u-blox MAX-M10S UBX-NAV-PVT / NMEA UART1 @ 25Hz (no I2C lock
    // held)
    if (++div25Hz >= 8) {
      div25Hz = 0;
      pending25HzStep = true;
      if (S.ubloxOnline && !S.demoSimOn) {
        if (ublox.getPVT(0)) {
          pendingGnssFixOk = ublox.getGnssFixOk(0);
          pendingSats = ublox.getSIV(0);
          pendingHdop = (float)ublox.getPDOP(0) / 100.0f;
          if (pendingGnssFixOk) {
            pendingLat = (double)ublox.getLatitude(0) * 1e-7;
            pendingLon = (double)ublox.getLongitude(0) * 1e-7;
            pendingAlt = (float)ublox.getAltitudeMSL(0) / 1000.0f;
            pendingSpdKph = max(0.0f, (float)ublox.getGroundSpeed(0) * 0.0036f);
            pendingHead = (float)ublox.getHeading(0) * 1e-5f;
          }
          pendingGnssMs = nowMs;
          pendingGnss = true;
        }
      } else if (!S.demoSimOn) {
        while (GPSSerial.available()) {
          gpsNmea.encode((char)GPSSerial.read());
        }
        if (gpsNmea.location.isUpdated() && gpsNmea.location.isValid()) {
          pendingGnssFixOk = true;
          pendingSats = (uint8_t)gpsNmea.satellites.value();
          pendingHdop =
              gpsNmea.hdop.isValid() ? (float)gpsNmea.hdop.hdop() : 9.99f;
          pendingLat = gpsNmea.location.lat();
          pendingLon = gpsNmea.location.lng();
          pendingAlt = (float)gpsNmea.altitude.meters();
          pendingSpdKph = max(0.0f, (float)gpsNmea.speed.kmph());
          pendingHead = (float)gpsNmea.course.deg();
          pendingGnssMs = nowMs;
          pendingGnss = true;
        }
      }
    }

    // 3. Fuse telemetry cleanly under xDataMutex
    if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(4)) == pdTRUE) {
      float bestBefore = S.bestTimeSec[S.stageIdx];

      if (pendingZeroImu) {
        if (S.imuOnline && bmi) {
          S.imuBiasX = pendingZeroAx;
          S.imuBiasY = pendingZeroAy;
          S.imuBiasZ = pendingZeroAz - 1.0f;
          s_imuCalSaved = true;
          s_saveSettingsReq = true;
        }
        S.longG = S.latG = S.peakG = S.peakLongG = S.peakLatG = S.peakAccelG =
            S.peakBrakeG = S.peakLatMaxG = 0.0f;
        s_zeroImuReq = false;
        pendingZeroImu = false;
      } else if (imuReadOk && !S.demoSimOn) {
        // Smooth low-pass filter on 200Hz IMU samples
        S.longG += (rawAx - S.longG) * 0.25f;
        S.latG += (rawAy - S.latG) * 0.25f;
        S.yawRateDps = rawGz;
        updatePeakGTelemetry();
      }

      if (pendingGnss && !S.demoSimOn) {
        S.sats = pendingSats;
        S.hdop = pendingHdop;
        S.gpsFixOk =
            pendingGnssFixOk && (pendingSats >= 6 && pendingHdop < 2.5f);
        if (pendingGnssFixOk) {
          lastGnssRxMs = pendingGnssMs;
          g_lastGnssRxMs = pendingGnssMs;
          S.gpsLat = pendingLat;
          S.gpsLon = pendingLon;
          S.gpsAltM = pendingAlt;
          S.gpsHeadingDeg = pendingHead;
          if (S.gpsFixOk && (!S.obdOk || S.dataSource == SRC_GPS_ONLY)) {
            S.speedKph = pendingSpdKph;
            if (S.speedKph > S.topSpeedKph)
              S.topSpeedKph = S.speedKph;
          }
        }
        pendingGnss = false;
      } else if (!S.demoSimOn && S.gpsFixOk && (nowMs - lastGnssRxMs) > 1500) {
        // Stale GNSS guard: never keep integrating distance on frozen
        // tunnel/dropout velocity
        S.gpsFixOk = false;
        S.sats = 0;
        S.hdop = 9.99f;
        if (!S.obdOk || S.dataSource == SRC_GPS_ONLY) {
          S.speedKph = 0.0f;
        }
      }
      if (!S.demoSimOn && !S.obdOk && !S.gpsFixOk) {
        S.speedKph = 0.0f;
      }

      // 7-dot Friction Circle G-trail at ~25Hz
      if (++trailDiv >= 8) {
        trailDiv = 0;
        for (int i = 6; i > 0; i--) {
          S.trailLat[i] = S.trailLat[i - 1];
          S.trailLong[i] = S.trailLong[i - 1];
        }
        S.trailLat[0] = S.latG;
        S.trailLong[0] = S.longG;
      }

      // Test & Hazard timers + EV power/chassis aid updates
      if (S.ledTestTimerSec > 0.0f)
        S.ledTestTimerSec = max(0.0f, S.ledTestTimerSec - dt);
      if (S.shiftTestTimerSec > 0.0f) {
        S.shiftTestTimerSec = max(0.0f, S.shiftTestTimerSec - dt);
        if (S.shiftTestTimerSec <= 0.0f)
          S.rpm = S.shiftPreTestRpm;
      }
      if (S.resultsTimerSec > 0.0f)
        S.resultsTimerSec = max(0.0f, S.resultsTimerSec - dt);
      if (S.clapFlashActive && (nowMs - S.lastClapMs) > 350)
        S.clapFlashActive = false;
      if (S.greenGoFlash && nowMs >= S.greenGoExpireMs)
        S.greenGoFlash = false;

      static uint32_t s_seenHazardSeq = 0;
      uint32_t curHazSeq = __atomic_load_n(&s_hazardPulseSeq, __ATOMIC_ACQUIRE);
      if (curHazSeq != s_seenHazardSeq) {
        s_seenHazardSeq = curHazSeq;
        S.hazardLedTimerSec = 0.55f;
        S.hazardLedRed = s_hazardPulseDanger;
      } else if (S.hazardLedTimerSec > 0.0f) {
        S.hazardLedTimerSec = max(0.0f, S.hazardLedTimerSec - dt);
      }

      if (!S.demoSimOn && S.evMode) {
        bool canKwFresh = (S.evTelemetrySource == EV_SRC_OBD_HV_CAN) &&
                          isObdActiveState(S) &&
                          ((S.sensorValidMask & VALID_EV_BMS) != 0) &&
                          (S.evCanPowerRxMs != 0) &&
                          ((nowMs - S.evCanPowerRxMs) < 1200UL);
        computeEvPowerAndBraking(S.longG, S.speedKph, canKwFresh);
      }
      updateChassisAidStates(nowMs);

      // PMIC SoC, ETE/TTC, Low-Battery & Car-Ignition Auto-Sleep @ ~10Hz
      if (pmicSampleOk) {
        const float dt10 = 0.1f;
        S.battPresent = pmicBattPresCache;
        S.vbusPresent = pmicVbus;
        if (!pmicBattPresCache && pmicVbus) {
          S.battV = 0.0f;
          S.chgStatus = 0;
          S.isCharging = false;
          S.actualChgMa = 0;
          S.chargeLimitMa = 0;
        } else {
          if (pmicBattV > 2.50f)
            S.battV = pmicBattV;
          S.chgStatus = pmicChgStatus;
          S.isCharging = (pmicVbus && (pmicChgStatus == 1 || pmicChgStatus == 2));
          S.actualChgMa = pmicActualChgMa;
          S.chargeLimitMa = lastAppliedChgMa;
        }
        S.thermalFoldback = thFoldbackCache;
        S.thermalPaused = localThPaused;
        if (thermalSampleOk) {
          S.pcbTempC = pcbTempCache;
          S.amoledTempC = coreTempCache;
          S.battTempC = battTempCache;
        }
        if (pmicFaultReadOk) {
          S.pmicNtcStat = (uint8_t)(pmicFaultReg & 0x07U);
          S.pmicNtcFault = (S.pmicNtcStat != 0);
          uint8_t critMask = (uint8_t)(pmicFaultReg & 0xF8U);
          if (critMask != 0 && critMask != lastPmicFaultEdge) {
            S.pmicFaultCount++;
            S.lastPmicFaultMask = pmicFaultReg;
            s_saveFaultsReq = true;
          }
          lastPmicFaultEdge = critMask;
        }

        // Hybrid VTC6 Coulomb + OCV/IR estimator
        float rem = S.battRemMah;
        if (!pmicVbus) {
          float dispMa = (S.scrBrightIdx == 2)
                             ? 155.0f
                             : ((S.scrBrightIdx == 1) ? 205.0f : 260.0f);
          float ledScale = (S.ledBrightIdx == 2)
                               ? 0.30f
                               : ((S.ledBrightIdx == 1) ? 0.60f : 1.0f);
          float ledMa =
              S.shiftLightsOn
                  ? ((S.ledTestTimerSec > 0.0f
                          ? 280.0f
                          : (S.runState == STATE_RUNNING ? 140.0f : 45.0f)) *
                     ledScale)
                  : 15.0f;
          float audioMa =
              (S.audioMode != AUDIO_MUTED && S.audioVolumePct > 0)
                  ? (35.0f * (0.25f + 0.75f * (S.audioVolumePct / 100.0f)))
                  : 0.0f;
          float sysMa = 105.0f + audioMa;
          float instLoadMa = dispMa + ledMa + sysMa;
          estLoadMaFlt = estLoadMaFlt * 0.90f + instLoadMa * 0.10f;
          S.battCurrMa = -estLoadMaFlt;
          rem -= estLoadMaFlt * (dt10 / 3600.0f);
          if (pmicBattV > 2.50f) {
            float ocvEst = pmicBattV + (estLoadMaFlt / 1000.0f) * VTC6_IR_OHM;
            float ocvMah = (ocvToVtc6Soc(ocvEst) / 100.0f) * VTC6_CAP_MAH;
            float gain =
                (pmicBattV < 3.55f || pmicBattV > 4.10f) ? 0.04f : 0.008f;
            rem += (ocvMah - rem) * gain;
          }
          S.battRemMah = constrain(rem, 0.0f, VTC6_CAP_MAH);
          float usableMah = max(0.0f, S.battRemMah - (0.03f * VTC6_CAP_MAH));
          S.battEteMin = (uint16_t)constrain(
              (int)roundf((usableMah / max(150.0f, estLoadMaFlt)) * 60.0f), 0,
              999);
          S.battTtcMin = 0;
        } else if (pmicChgStatus == 1 || pmicChgStatus == 2) {
          float chgMa = (float)pmicActualChgMa;
          S.battCurrMa = chgMa;
          rem += (chgMa * 0.92f) * (dt10 / 3600.0f);
          if (pmicBattV > 2.50f) {
            float ocvEst = pmicBattV - (chgMa / 1000.0f) * VTC6_IR_OHM;
            float ocvMah = (ocvToVtc6Soc(ocvEst) / 100.0f) * VTC6_CAP_MAH;
            rem += (ocvMah - rem) * 0.01f;
          }
          S.battRemMah = constrain(rem, 0.0f, VTC6_CAP_MAH);
          S.battEteMin = 0;
          if (localThPaused || pmicActualChgMa < 100U) {
            S.battTtcMin = 0;
          } else {
            float needMah = max(0.0f, VTC6_CAP_MAH - S.battRemMah);
            S.battTtcMin = (uint16_t)constrain(
                (int)roundf((needMah / chgMa) * 60.0f * 1.18f), 1, 999);
          }
        } else if (pmicChgStatus == 3) {
          S.battCurrMa = 0.0f;
          S.battRemMah = VTC6_CAP_MAH;
          S.battEteMin = 0;
          S.battTtcMin = 0;
        } else {
          S.battCurrMa = 0.0f;
          S.battEteMin = 0;
          S.battTtcMin = 0;
        }

        if (!pmicBattPresCache && pmicVbus) {
          S.battCurrMa = 0.0f;
          S.battEteMin = 0;
          S.battTtcMin = 0;
          S.battPct = 0;
        } else {
          S.battPct =
              (pmicChgStatus == 3 && pmicVbus)
                  ? 100
                  : (uint8_t)constrain(
                        (int)lroundf((S.battRemMah / VTC6_CAP_MAH) * 100.0f), 0,
                        100);

          // Periodic flash wear-leveled battery NVS sync
          if ((nowMs - lastBattSaveMs) >= 60000UL &&
              fabsf(S.battRemMah - lastSavedMah) >= 15.0f) {
            lastBattSaveMs = nowMs;
            lastSavedMah = S.battRemMah;
            s_saveBattNvsReq = true;
          }
        }

#if HUD_TESTING_DISABLE_ERRORS
        (void)lowBattCritSec;
        (void)prevVbus;
        prevVbus = pmicVbus;
        S.lowBattStage = 0;
        S.ignSleepActive = false;
#else
        // Multi-stage low-battery warning, auto-dim, and cutoff sleep
        if (pmicVbus) {
          lowBattCritSec = 0.0f;
          if (S.battPct > 22)
            S.lowBattStage = 0;
          if (S.lowBattAutoDimmed && S.battPct >= 15) {
            S.scrBrightIdx = S.savedScrBrightIdx;
            S.lowBattAutoDimmed = false;
            showHudToast("CHARGED >=15% · BRT RESTORED", COLOR_EMERALD, 1200);
          }
        } else if (S.battV > 2.50f) {
          if (S.battV <= 3.12f || S.battPct <= 3) {
            lowBattCritSec += dt10;
            if (lowBattCritSec >= 5.0f && S.lowBattStage < 3) {
              S.lowBattStage = 3;
              showHudToast("BATT EMPTY · SLEEP", COLOR_RED, 1500);
              s_sleepRequested = true;
            }
          } else {
            lowBattCritSec = 0.0f;
            if (S.battPct <= 10) {
              if (!S.lowBattAutoDimmed) {
                S.savedScrBrightIdx = S.scrBrightIdx;
                S.scrBrightIdx = 2;
                S.lowBattAutoDimmed = true;
                S.lowBattStage = 2;
                AudioEngine::instance().enqueueTone(620, 110, 0.40f, 2, 70,
                                                    false);
                showHudToast("CRIT BATT <=10% · DIM", COLOR_RED, 1600);
              }
            } else if (S.battPct >= 15 && S.lowBattAutoDimmed) {
              S.scrBrightIdx = S.savedScrBrightIdx;
              S.lowBattAutoDimmed = false;
              if (S.battPct >= 25)
                S.lowBattStage = 0;
              showHudToast("BATT >=15% · BRT RESTORED", COLOR_EMERALD, 1400);
            } else if (S.battPct <= 20 && S.lowBattStage == 0) {
              S.lowBattStage = 1;
              AudioEngine::instance().enqueueTone(660, 90, 0.35f, 1, 0, false);
              showHudToast("LOW BATT <=20%", COLOR_AMBER, 1400);
            }
          }
        }

        // Car-Ignition USB Auto-Sleep (15s cancelable countdown on VBUS drop)
        bool vbusDropped = (prevVbus && !pmicVbus);
        bool vbusReconnected = (!prevVbus && pmicVbus);
        prevVbus = pmicVbus;
        if (vbusDropped || vbusReconnected) {
          s_saveBattNvsReq = true;
          lastBattSaveMs = nowMs;
          lastSavedMah = S.battRemMah;
        }
        bool sleepInhibited = (S.runState == STATE_STAGING_COUNTDOWN ||
                               S.runState == STATE_RUNNING ||
                               S.speedKph > 3.0f || S.recce.active);
        if (vbusDropped && !sleepInhibited) {
          S.ignSleepActive = true;
          S.ignSleepDismissed = false;
          S.ignSleepRemSec = 15.0f;
        }
        if (S.ignSleepActive) {
          if (pmicVbus || S.ignSleepDismissed || sleepInhibited) {
            S.ignSleepActive = false;
            S.ignSleepRemSec = 0.0f;
          } else {
            S.ignSleepRemSec = max(0.0f, S.ignSleepRemSec - dt10);
            if (S.ignSleepRemSec <= 0.0f) {
              S.ignSleepActive = false;
              showHudToast("IGNITION OFF · SLEEP", COLOR_AMBER, 1000);
              s_sleepRequested = true;
            }
          }
        }
#endif
      }

      // Redline urgent beat trigger (ICE only, fires once per threshold
      // crossing)
      uint16_t redThresh = (uint16_t)(S.redlineRpm * 0.965f);
      if (!S.evMode && S.runState == STATE_RUNNING && S.shiftLightsOn &&
          S.rpm >= redThresh) {
        if (!S.urgentRedlineAudioFired) {
          S.urgentRedlineAudioFired = true;
          AudioEngine::instance().triggerUrgentRedlineBeats();
        }
      } else if (S.rpm < (uint16_t)(S.redlineRpm * 0.88f)) {
        S.urgentRedlineAudioFired = false;
      }

      // Stage / Drag / Track / Rally Run Sequencer
      const StageDef st = hudResolveStage(S);
      const bool isFree = (S.stageIdx == 0);
      const bool unifiedSf = isFree ? !S.freeGateSeparated : (st.type == TYPE_TRACK);
      const bool liveGnss = (!S.demoSimOn && S.gpsFixOk);
      if (S.runState == STATE_STAGING_COUNTDOWN) {
        if (st.type == TYPE_DRAG) {
          DragTimer::instance().stepStaging(dt, nowMs);
        } else if (st.type == TYPE_TRACK) {
          S.wrcCountdownSec = max(0.0f, S.wrcCountdownSec - dt);
          float elapsed = max(0.0f, S.track.f1StartDurationSec - S.wrcCountdownSec);
          int lit = constrain((int)floorf(elapsed) + 1, 1, 5);
          if (lit > S.track.f1LastLitPod) {
            S.track.f1LastLitPod = (int8_t)lit;
            AudioEngine::instance().enqueueTone(780 + lit * 60, 75, 0.35f, 1, 0,
                                                false);
          }
          if (S.wrcCountdownSec <= 0.0f)
            releaseStageLaunchNow();
        } else {
          int prevSec = (int)ceilf(S.wrcCountdownSec);
          S.wrcCountdownSec = max(0.0f, S.wrcCountdownSec - dt);
          int curSec = (int)ceilf(S.wrcCountdownSec);
          if (curSec < prevSec && curSec >= 1 && curSec <= 4) {
            AudioEngine::instance().enqueueCue(
                (RallyCueId)(CUE_C_1 - (curSec - 1)), false);
            AudioEngine::instance().enqueueTone(880, 75, 0.35f, 1, 0, false);
          }
          if (S.wrcCountdownSec <= 0.0f)
            releaseStageLaunchNow();
        }
      } else if (S.runState == STATE_RUNNING || S.recce.active) {
        if (S.demoSimOn) {
          stepDemoPhysics(dt, nowMs);
        } else if (!S.recce.active || S.recce.recState == 1) {
          S.distMeters += (S.speedKph / 3.6f) * dt;
        }

        if (S.runState == STATE_RUNNING) {
          S.elapsedSec += dt;
          if (S.elapsedSec > 0.25f)
            S.avgSpeedKph = (S.distMeters / S.elapsedSec) * 3.6f;
        }

        // Real GNSS Custom S/F Loop or Separated Start/Finish Crossing
        bool customTrackGateHit = false;
        bool gpsRallyFinishHit = false;
        bool gpsTrackSepFinishHit = false;
        if (S.runState == STATE_RUNNING && !S.recce.active && liveGnss &&
            st.type != TYPE_DRAG) {
          if (unifiedSf && S.customGateValid[S.stageIdx]) {
            float dGate = gpsDistApproxM(S.gpsLat, S.gpsLon,
                                         S.customLat[S.stageIdx],
                                         S.customLon[S.stageIdx]);
            if (dGate > 45.0f && S.distMeters > 80.0f) {
              S.gpsGatePassed = true;
            } else if (S.gpsGatePassed && dGate <= 20.0f &&
                       S.elapsedSec >= 10.0f) {
              S.gpsGatePassed = false;
              if (st.type == TYPE_TRACK) {
                customTrackGateHit = true;
              } else {
                gpsRallyFinishHit = true;
                showHudToast("GPS S/F FINISH!", hudCol(COLOR_EMERALD), 1200);
              }
            }
          } else if (!unifiedSf && S.customFinValid[S.stageIdx] &&
                     S.elapsedSec >= 6.0f && S.distMeters >= 60.0f) {
            float dFin = gpsDistApproxM(S.gpsLat, S.gpsLon,
                                        S.customFinLat[S.stageIdx],
                                        S.customFinLon[S.stageIdx]);
            if (dFin <= 22.0f) {
              if (st.type == TYPE_TRACK) {
                gpsTrackSepFinishHit = true;
                showHudToast("TRACK GPS FINISH!", hudCol(COLOR_EMERALD), 1200);
              } else {
                gpsRallyFinishHit = true;
                showHudToast("GPS FINISH FLAG!", hudCol(COLOR_EMERALD), 1200);
              }
            }
          }
        }

        if (st.type == TYPE_DRAG && S.runState == STATE_RUNNING) {
          DragTimer::instance().stepRunning(dt);
        } else if (st.type == TYPE_TRACK) {
          if (gpsTrackSepFinishHit && S.runState == STATE_RUNNING) {
            S.runState = STATE_FINISHED;
            S.resultsTimerSec = 5.5f;
            TrackProEngine::instance().finishPointToPointRun();
            AudioEngine::instance().enqueueCue(CUE_FINISH, false);
            hudNotifyCamEvent(CAM_EVT_FINISH);
            hudStopTelemetryLog();
          } else {
            TrackProEngine::instance().step(dt, customTrackGateHit);
          }
        } else if (st.type == TYPE_RALLY && S.runState == STATE_RUNNING &&
                   !S.recce.active) {
          // Rally splits & stage finish + Co-driver queued WAV chaining
          float stageLenM = st.lengthKm * 1000.0f;
          for (int i = 0; i < st.splitCount - 1; i++) {
            if (S.splitTimes[i] <= 0.0f &&
                S.distMeters >= st.splitsKm[i] * 1000.0f) {
              S.splitTimes[i] = S.elapsedSec;
            }
          }

          uint16_t recceCnt = RecceEngine::instance().getNoteCount();
          float speedMps = max(8.0f, S.speedKph / 3.6f);
          float leadM = constrain(speedMps * 2.8f, 60.0f, 250.0f);
          if (recceCnt > 0) {
            const RecceNote *rnotes = RecceEngine::instance().getNotes();
            uint16_t dispIdx = 0;
            for (uint16_t i = 0; i < recceCnt; i++) {
              if ((float)rnotes[i].distM + 20.0f >= S.distMeters) {
                dispIdx = i;
                break;
              }
              dispIdx = i;
            }
            S.activePacenoteIdx = (uint8_t)min((uint16_t)254, dispIdx);
            for (uint16_t i = 0; i < recceCnt; i++) {
              const RecceNote &rn = rnotes[i];
              if (!rn.spoken && S.distMeters >= (float)rn.distM - leadM &&
                  (float)rn.distM - S.distMeters >= -12.0f) {
                RecceEngine::instance().markNoteSpoken(i);
                S.lastSpokenNoteIdx = (uint8_t)min((uint16_t)254, i);
                S.activePacenoteIdx = S.lastSpokenNoteIdx;
                int prevGap =
                    (i > 0)
                        ? max(0, (int)rn.distM - (int)rnotes[i - 1].distM - 35)
                        : (int)rn.distM;
                if (prevGap < (int)RALLY_LAYOUT_INTO_GAP_M)
                  prevGap = 0;
                int gapNext =
                    (i + 1 < recceCnt)
                        ? max(0, (int)rnotes[i + 1].distM - (int)rn.distM - 35)
                        : 100;
                bool nearFin = ((float)rn.distM >= stageLenM - 350.0f) ||
                               (i + 1 == recceCnt);
                AudioEngine::instance().enqueuePacenote(
                    prevGap, rn.dir, rn.grade, rn.mods,
                    gapNext <= (int)RALLY_LAYOUT_INTO_GAP_M,
                    strcmp(rn.sev, "RED") == 0, nearFin);
                break;
              }
            }
          } else if (!isFree) {
            RallyFallbackEntry dispE = {}, trigE = {};
            bool hasTrig = false;
            if (evalRallyFallbackAtDist(stageLenM, S.distMeters, leadM, dispE,
                                        hasTrig, trigE)) {
              S.activePacenoteIdx = dispE.noteIdx;
              if (hasTrig && (int32_t)trigE.seqIdx != s_lastFallbackSeq &&
                  S.distMeters < stageLenM - 80.0f) {
                s_lastFallbackSeq = (int32_t)trigE.seqIdx;
                S.lastSpokenNoteIdx = trigE.noteIdx;
                const Pacenote &curN = PACENOTES[trigE.noteIdx];
                int leadDist = (int)roundf(trigE.distBeforeM);
                if (leadDist < (int)RALLY_LAYOUT_INTO_GAP_M)
                  leadDist = 0;
                uint8_t parsedGrade = parsePacenoteGrade(curN.grade, 4);
                bool isInto = (trigE.gapNextM <= RALLY_LAYOUT_INTO_GAP_M);
                bool allowFin = ((stageLenM - trigE.entryAtM) <= 350.0f);
                AudioEngine::instance().enqueuePacenote(
                    leadDist, curN.dir, parsedGrade, curN.mod, isInto,
                    strcmp(curN.sev, "RED") == 0, allowFin);
              }
            }
          }

          const bool deferFreeGpsFinish =
              (isFree && liveGnss &&
               ((unifiedSf && S.customGateValid[0]) ||
                (!unifiedSf && S.customFinValid[0])));

          if (!deferFreeGpsFinish && !S.finishApproachSpoken &&
              S.distMeters >= stageLenM - 200.0f) {
            S.finishApproachSpoken = true;
            AudioEngine::instance().enqueueCue(CUE_D_200, false);
            AudioEngine::instance().enqueueCue(CUE_FLYING_FINISH, false);
          }

          if (gpsRallyFinishHit ||
              (!deferFreeGpsFinish && S.distMeters >= stageLenM)) {
            if (!gpsRallyFinishHit)
              S.distMeters = stageLenM;
            S.runState = STATE_FINISHED;
            S.resultsTimerSec = 5.5f;
            S.lastFinishSec = S.elapsedSec;
            S.lastFinishDelta = S.elapsedSec - st.targetSec;
            if (S.bestTimeSec[S.stageIdx] <= 0.0f ||
                S.elapsedSec < S.bestTimeSec[S.stageIdx]) {
              S.bestTimeSec[S.stageIdx] = S.elapsedSec;
            }
            AudioEngine::instance().enqueueCue(CUE_FINISH, false);
            hudNotifyCamEvent(CAM_EVT_FINISH);
            hudStopTelemetryLog();
          }
        }
      }

      if (S.bestTimeSec[S.stageIdx] != bestBefore) {
        s_saveSettingsReq = true;
      }

      // 25Hz MicroSD CSV Logger & Recce Menger Curvature step (every 8 * 5ms =
      // 40ms)
      TelemetryLogSample logSample = {};
      bool wantLogRow = false;
      if (pending25HzStep) {
        pending25HzStep = false;
        if (S.recce.active) {
          RecceEngine::instance().step25Hz(S.gpsLat, S.gpsLon, S.distMeters,
                                           S.speedKph, S.latG, S.longG, S.gear);
        }
        if (S.sdOk && S.isLogging &&
            (S.runState == STATE_RUNNING ||
             (S.recce.active && S.recce.recState == 1))) {
          logSample.ms = nowMs;
          logSample.elapsedSec = S.elapsedSec;
          logSample.gpsLat = S.gpsLat;
          logSample.gpsLon = S.gpsLon;
          logSample.speedKph = S.speedKph;
          logSample.sats = S.sats;
          logSample.hdop = S.hdop;
          logSample.latG = S.latG;
          logSample.longG = S.longG;
          logSample.rpm = S.rpm;
          logSample.gear = S.gear;
          logSample.ectC = S.ectC;
          logSample.boostBar = S.boostBar;
          logSample.micDbFs = S.micDbFs;
          logSample.evMode = S.evMode;
          logSample.evPowerKw = S.evPowerKw;
          logSample.evRegenG = S.evRegenG;
          logSample.evFricG = S.evFricG;
          logSample.evSocPct = S.evSocPct;
          logSample.evBmsValid =
              (S.evTelemetrySource == EV_SRC_OBD_HV_CAN) &&
              ((S.sensorValidMask & (VALID_EV_BMS | VALID_EV_SOC)) != 0);
          wantLogRow = true;
        }
      }

      xSemaphoreGive(xDataMutex);

      // Execute MicroSD open/close/writes OUTSIDE xDataMutex so UI/BLE never stall on card latency
      TelemetryLogger::instance().processPending();
      if (wantLogRow) {
        TelemetryLogger::instance().logRow25Hz(logSample);
      }
    }
  }
}

// ============================================================================
// DISPLAY RENDERERS (600x450 RM690B0 AMOLED)
// ============================================================================
void drawTurnArrow(int cx, int cy, const char *dir, uint16_t color) {
  if (strcmp(dir, "SQR_R") == 0) {
    // Sharp 90-degree square right elbow
    canvas.fillRect(cx - 28, cy + 4, 24, 52, color);
    canvas.fillRect(cx - 28, cy - 18, 60, 24, color);
    canvas.fillTriangle(cx + 52, cy - 6, cx + 24, cy - 36, cx + 24, cy + 24,
                        color);
  } else if (strcmp(dir, "SQR_L") == 0) {
    // Sharp 90-degree square left elbow
    canvas.fillRect(cx + 4, cy + 4, 24, 52, color);
    canvas.fillRect(cx - 32, cy - 18, 60, 24, color);
    canvas.fillTriangle(cx - 52, cy - 6, cx - 24, cy - 36, cx - 24, cy + 24,
                        color);
  } else if (strcmp(dir, "R") == 0) {
    canvas.fillRoundRect(cx - 40, cy + 30, 80, 24, 6, color);
    canvas.fillRoundRect(cx + 10, cy - 50, 30, 90, 6, color);
    canvas.fillTriangle(cx + 25, cy - 75, cx - 15, cy - 35, cx + 65, cy - 35,
                        color);
  } else if (strcmp(dir, "L") == 0) {
    canvas.fillRoundRect(cx - 40, cy + 30, 80, 24, 6, color);
    canvas.fillRoundRect(cx - 40, cy - 50, 30, 90, 6, color);
    canvas.fillTriangle(cx - 25, cy - 75, cx - 65, cy - 35, cx + 15, cy - 35,
                        color);
  } else if (strcmp(dir, "HP_R") == 0) {
    canvas.drawArc(cx, cy - 10, 50, 28, 180, 360, color);
    canvas.fillTriangle(cx + 40, cy + 35, cx + 15, cy + 5, cx + 65, cy + 5,
                        color);
  } else if (strcmp(dir, "HP_L") == 0) {
    canvas.drawArc(cx, cy - 10, 50, 28, 0, 180, color);
    canvas.fillTriangle(cx - 40, cy + 35, cx - 65, cy + 5, cx - 15, cy + 5,
                        color);
  } else if (strcmp(dir, "CHICANE") == 0) {
    canvas.fillRoundRect(cx - 50, cy + 30, 50, 20, 4, color);
    canvas.fillRoundRect(cx - 15, cy - 15, 30, 55, 4, color);
    canvas.fillRoundRect(cx, cy - 50, 50, 20, 4, color);
  } else {
    canvas.fillRoundRect(cx - 14, cy - 40, 28, 90, 6, color);
    canvas.fillTriangle(cx, cy - 75, cx - 35, cy - 35, cx + 35, cy - 35, color);
  }
}

void drawMiniTurnArrow(int cx, int cy, const char *dir, uint16_t color) {
  if (!dir)
    return;
  if (strcmp(dir, "SQR_R") == 0) {
    canvas.fillRect(cx - 5, cy, 4, 8, color);
    canvas.fillRect(cx - 5, cy - 3, 10, 4, color);
    canvas.fillTriangle(cx + 9, cy - 1, cx + 3, cy - 6, cx + 3, cy + 4, color);
  } else if (strcmp(dir, "SQR_L") == 0) {
    canvas.fillRect(cx + 1, cy, 4, 8, color);
    canvas.fillRect(cx - 5, cy - 3, 10, 4, color);
    canvas.fillTriangle(cx - 9, cy - 1, cx - 3, cy - 6, cx - 3, cy + 4, color);
  } else if (strcmp(dir, "R") == 0) {
    canvas.fillRoundRect(cx - 6, cy + 4, 12, 4, 1, color);
    canvas.fillRoundRect(cx + 1, cy - 7, 5, 13, 1, color);
    canvas.fillTriangle(cx + 3, cy - 11, cx - 3, cy - 5, cx + 9, cy - 5, color);
  } else if (strcmp(dir, "L") == 0) {
    canvas.fillRoundRect(cx - 6, cy + 4, 12, 4, 1, color);
    canvas.fillRoundRect(cx - 6, cy - 7, 5, 13, 1, color);
    canvas.fillTriangle(cx - 4, cy - 11, cx - 10, cy - 5, cx + 2, cy - 5,
                        color);
  } else if (strcmp(dir, "HP_R") == 0) {
    canvas.drawArc(cx, cy, 7, 4, 180, 360, color);
    canvas.fillTriangle(cx + 6, cy + 7, cx + 2, cy + 1, cx + 10, cy + 1, color);
  } else if (strcmp(dir, "HP_L") == 0) {
    canvas.drawArc(cx, cy, 7, 4, 0, 180, color);
    canvas.fillTriangle(cx - 6, cy + 7, cx - 10, cy + 1, cx - 2, cy + 1, color);
  } else if (strcmp(dir, "CHICANE") == 0) {
    canvas.drawLine(cx - 4, cy + 8, cx + 4, cy, color);
    canvas.drawLine(cx + 4, cy, cx - 4, cy - 8, color);
    canvas.fillTriangle(cx - 4, cy - 11, cx - 8, cy - 5, cx, cy - 5, color);
  } else {
    canvas.fillRoundRect(cx - 2, cy - 5, 5, 13, 1, color);
    canvas.fillTriangle(cx, cy - 11, cx - 6, cy - 4, cx + 6, cy - 4, color);
  }
}

void drawStatusPill(int rightX, int y, const char *txt, uint16_t bgCol,
                    uint16_t brdCol, uint16_t txtCol, int minW, bool nightOn) {
  int tw = hudTextWidth(FONT_UI_SUB, txt);
  int w = max(minW, tw + 14);
  int x = rightX - w;
  uint16_t bg = hudCol(bgCol, nightOn);
  canvas.fillRoundRect(x, y, w, 22, 4, bg);
  canvas.drawRoundRect(x, y, w, 22, 4, hudCol(brdCol, nightOn));
  hudDrawAaText(canvas, FONT_UI_SUB, txt, x + w / 2,
                y + (22 - FONT_UI_SUB.capHeight) / 2, hudCol(txtCol, nightOn),
                bg, 1);
}

static inline void cycleDrivingView(int8_t dir) {
  if (hudResolveStage(S).type == TYPE_TRACK) {
    static const uint8_t TRK_VIEWS[5] = {0, 1, 2, 3, 4};
    int pos = 0;
    for (int i = 0; i < 5; i++) {
      if (TRK_VIEWS[i] == S.activeView) {
        pos = i;
        break;
      }
    }
    S.activeView = TRK_VIEWS[(pos + 5 + (dir >= 0 ? 1 : -1)) % 5];
  } else {
    S.activeView = (uint8_t)((S.activeView + 5 + (dir >= 0 ? 1 : -1)) % 5);
  }
}

static inline void getSensorCueRect(uint8_t activeView, int &x, int &y, int &w,
                                    int &h) {
  if (activeView == 1) {
    x = 408;
    y = 44;
    w = 178;
    h = 24;
  } else if (activeView == 2) {
    x = 408;
    y = 64;
    w = 178;
    h = 26;
  } else if (activeView == 3) {
    x = 198;
    y = 7;
    w = 192;
    h = 24;
  } else {
    x = 408;
    y = 90;
    w = 178;
    h = 26;
  }
}

static void
evaluateVehicleSensorAlerts(const HUDState &hs,
                            VehicleSensorAlert out[MAX_SENSOR_ALERTS],
                            uint8_t &outCount) {
#if HUD_TESTING_DISABLE_ERRORS
  (void)hs;
  (void)out;
  outCount = 0;
  return;
#else
  outCount = 0;
  auto pushAlert = [&](const char *key, SensorAlertLevel lvl,
                       const char *shortTxt, const char *title,
                       const char *valStr, const char *rangeStr,
                       const char *actionStr) {
    if (outCount >= MAX_SENSOR_ALERTS)
      return;
    VehicleSensorAlert &a = out[outCount++];
    strncpy(a.key, key, sizeof(a.key) - 1);
    a.key[sizeof(a.key) - 1] = '\0';
    a.level = lvl;
    strncpy(a.shortTxt, shortTxt, sizeof(a.shortTxt) - 1);
    a.shortTxt[sizeof(a.shortTxt) - 1] = '\0';
    strncpy(a.title, title, sizeof(a.title) - 1);
    a.title[sizeof(a.title) - 1] = '\0';
    strncpy(a.valStr, valStr, sizeof(a.valStr) - 1);
    a.valStr[sizeof(a.valStr) - 1] = '\0';
    strncpy(a.rangeStr, rangeStr, sizeof(a.rangeStr) - 1);
    a.rangeStr[sizeof(a.rangeStr) - 1] = '\0';
    strncpy(a.actionStr, actionStr, sizeof(a.actionStr) - 1);
    a.actionStr[sizeof(a.actionStr) - 1] = '\0';
  };

  const bool imp = hs.unitsImperial;
  const char *tu = tempUnitStr(imp);
  const char *pu = pressUnitStr(imp);
  const char *psu = pressShortUnitStr(imp);
  const bool simOrPreset = hs.demoSimOn || (hs.vehSimPreset != VEH_SIM_NORM);
  const bool obdLive = isObdActiveState(hs) || simOrPreset;

  char sBuf[24], vBuf[24], rBuf[32];

  if (!hs.evMode && obdLive) {
    if (hs.sensorValidMask & VALID_OIL_PRESS) {
      float opv = fmtPressVal(hs.oilPressBar, imp);
      float opMinCrit = fmtPressVal(1.2f, imp);
      float opMinWarn = fmtPressVal(1.8f, imp);
      float opMaxWarn = fmtPressVal(6.8f, imp);
      if (hs.rpm > 1100 && hs.oilPressBar < 1.2f) {
        snprintf(sBuf, sizeof(sBuf), imp ? "OIL %.0f%s" : "OIL %.1f%s", opv,
                 psu);
        snprintf(vBuf, sizeof(vBuf), imp ? "%.0f %s" : "%.1f %s", opv, pu);
        snprintf(rBuf, sizeof(rBuf), imp ? "SAFE >=%.0f %s" : "SAFE >=%.1f %s",
                 opMinWarn, pu);
        pushAlert("OILP", ALERT_CRIT, sBuf, "LOW OIL PRESSURE", vBuf, rBuf,
                  "KILL ENGINE / PULL OFF NOW");
      } else if (hs.rpm > 1100 && hs.oilPressBar < 1.8f) {
        snprintf(sBuf, sizeof(sBuf), imp ? "OIL %.0f%s" : "OIL %.1f%s", opv,
                 psu);
        snprintf(vBuf, sizeof(vBuf), imp ? "%.0f %s" : "%.1f %s", opv, pu);
        snprintf(rBuf, sizeof(rBuf), imp ? "SAFE >=%.0f %s" : "SAFE >=%.1f %s",
                 opMinWarn, pu);
        pushAlert("OILP", ALERT_WARN, sBuf, "LOW OIL PRESS", vBuf, rBuf,
                  "EASE THROTTLE / CHECK OIL");
      } else if (hs.oilPressBar > 6.8f) {
        snprintf(sBuf, sizeof(sBuf), imp ? "OIL %.0f%s" : "OIL %.1f%s", opv,
                 psu);
        snprintf(vBuf, sizeof(vBuf), imp ? "%.0f %s" : "%.1f %s", opv, pu);
        snprintf(rBuf, sizeof(rBuf), imp ? "SAFE <=%.0f %s" : "SAFE <=%.1f %s",
                 opMaxWarn, pu);
        pushAlert("OILP", ALERT_WARN, sBuf, "HIGH OIL PRESSURE", vBuf, rBuf,
                  "COLD OIL RELIEF / LIMIT RPM");
      }
      (void)opMinCrit;
    }
    if (hs.sensorValidMask & VALID_OIL_TEMP) {
      int ot = fmtTempVal(hs.oilTempC, imp);
      if (hs.oilTempC >= 132) {
        snprintf(sBuf, sizeof(sBuf), "OIL %d%s", ot, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", ot, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE 80-%d%s", fmtTempVal(118, imp), tu);
        pushAlert("OILT", ALERT_CRIT, sBuf, "OIL OVERHEAT", vBuf, rBuf,
                  "COOL DOWN LAP IMMEDIATELY");
      } else if (hs.oilTempC >= 118) {
        snprintf(sBuf, sizeof(sBuf), "OIL %d%s", ot, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", ot, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE 80-%d%s", fmtTempVal(118, imp), tu);
        pushAlert("OILT", ALERT_WARN, sBuf, "OIL TEMP HIGH", vBuf, rBuf,
                  "SHORT-SHIFT / IMPROVE AIRFLOW");
      } else if (hs.oilTempC < 65) {
        snprintf(sBuf, sizeof(sBuf), "OIL %d%s", ot, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", ot, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE >=%d%s", fmtTempVal(65, imp), tu);
        pushAlert("OILT", ALERT_COLD, sBuf, "ENGINE OIL COLD", vBuf, rBuf,
                  "KEEP <4000 RPM UNTIL WARM");
      }
    }
    if (hs.sensorValidMask & VALID_ECT) {
      int ec = fmtTempVal(hs.ectC, imp);
      if (hs.ectC >= 108) {
        snprintf(sBuf, sizeof(sBuf), "ECT %d%s", ec, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", ec, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE 75-%d%s", fmtTempVal(100, imp), tu);
        pushAlert("ECT", ALERT_CRIT, sBuf, "COOLANT OVERHEAT", vBuf, rBuf,
                  "LIFT / HEATER MAX / CHECK FAN");
      } else if (hs.ectC >= 100) {
        snprintf(sBuf, sizeof(sBuf), "ECT %d%s", ec, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", ec, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE 75-%d%s", fmtTempVal(100, imp), tu);
        pushAlert("ECT", ALERT_WARN, sBuf, "COOLANT HOT", vBuf, rBuf,
                  "BACK OFF PACE TO COOL");
      } else if (hs.ectC < 70) {
        snprintf(sBuf, sizeof(sBuf), "ECT %d%s", ec, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", ec, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE >=%d%s", fmtTempVal(70, imp), tu);
        pushAlert("ECT", ALERT_COLD, sBuf, "COOLANT COLD", vBuf, rBuf,
                  "WAIT BEFORE FULL BOOST");
      }
    }
    if (hs.sensorValidMask & VALID_IAT) {
      int iat = fmtTempVal(hs.iatTempC, imp);
      if (hs.iatTempC >= 68) {
        snprintf(sBuf, sizeof(sBuf), "IAT %d%s", iat, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", iat, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE <%d%s", fmtTempVal(55, imp), tu);
        pushAlert("IAT", ALERT_CRIT, sBuf, "INTAKE HEAT-SOAK", vBuf, rBuf,
                  "KNOCK RISK / REDUCE BOOST");
      } else if (hs.iatTempC >= 55) {
        snprintf(sBuf, sizeof(sBuf), "IAT %d%s", iat, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", iat, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE <%d%s", fmtTempVal(55, imp), tu);
        pushAlert("IAT", ALERT_WARN, sBuf, "HIGH INTAKE TEMP", vBuf, rBuf,
                  "INTERCOOLER HOT / WATCH TIMING");
      }
    }
    if (hs.sensorValidMask & VALID_BOOST) {
      float bv = fmtPressVal(hs.boostBar, imp);
      float bLim = fmtPressVal(1.65f, imp);
      if (hs.boostBar >= 1.85f) {
        snprintf(sBuf, sizeof(sBuf), imp ? "BST %+.0fP" : "BST %+.2fB", bv);
        snprintf(vBuf, sizeof(vBuf), imp ? "%+.1f PSI" : "%+.2f BAR", bv);
        snprintf(rBuf, sizeof(rBuf),
                 imp ? "SAFE <=%+.1f PSI" : "SAFE <=%+.2f BAR", bLim);
        pushAlert("BOOST", ALERT_CRIT, sBuf, "OVERBOOST SPIKE", vBuf, rBuf,
                  "LIFT THROTTLE / WASTEGATE");
      } else if (hs.boostBar >= 1.65f) {
        snprintf(sBuf, sizeof(sBuf), imp ? "BST %+.0fP" : "BST %+.2fB", bv);
        snprintf(vBuf, sizeof(vBuf), imp ? "%+.1f PSI" : "%+.2f BAR", bv);
        snprintf(rBuf, sizeof(rBuf),
                 imp ? "SAFE <=%+.1f PSI" : "SAFE <=%+.2f BAR", bLim);
        pushAlert("BOOST", ALERT_WARN, sBuf, "HIGH BOOST LIMIT", vBuf, rBuf,
                  "MODULATE THROTTLE PEAK");
      }
    }
    if (hs.sensorValidMask & VALID_CAR_12V) {
      if (hs.car12vV < 11.8f || hs.car12vV >= 15.2f) {
        snprintf(sBuf, sizeof(sBuf), "12V %.1fV", hs.car12vV);
        snprintf(vBuf, sizeof(vBuf), "%.1f V", hs.car12vV);
        pushAlert("ALT", ALERT_CRIT, sBuf,
                  hs.car12vV >= 15.2f ? "ALT OVERVOLTAGE" : "ALTERNATOR FAULT",
                  vBuf, "SAFE 12.6-14.8 V", "CHECK BELT / REGULATOR");
      } else if (hs.rpm > 1100 && hs.car12vV < 12.6f) {
        snprintf(sBuf, sizeof(sBuf), "12V %.1fV", hs.car12vV);
        snprintf(vBuf, sizeof(vBuf), "%.1f V", hs.car12vV);
        pushAlert("ALT", ALERT_WARN, sBuf, "WEAK 12V CHARGE", vBuf,
                  "SAFE 13.2-14.8 V", "LOW ALTERNATOR OUTPUT");
      }
    }
  } else if (hs.evMode && hs.evTelemetrySource == EV_SRC_OBD_HV_CAN &&
             obdLive && (hs.sensorValidMask & (VALID_EV_BMS | VALID_EV_SOC))) {
    const bool hasFullBms = (hs.sensorValidMask & VALID_EV_BMS) != 0;
    if (hasFullBms) {
      int invT = fmtTempVal(hs.evInvTempC, imp);
      int motT = fmtTempVal(hs.evMotTempC, imp);
      int maxDrv = max(hs.evInvTempC, hs.evMotTempC);
      if (hs.evInvTempC >= 110 || hs.evMotTempC >= 118) {
        snprintf(sBuf, sizeof(sBuf),
                 hs.evMotTempC > hs.evInvTempC + 6 ? "MOT %d%s" : "INV %d%s",
                 hs.evMotTempC > hs.evInvTempC + 6 ? motT : invT, tu);
        snprintf(vBuf, sizeof(vBuf), "%d/%d%s", invT, motT, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE <%d/%d%s", fmtTempVal(92, imp),
                 fmtTempVal(100, imp), tu);
        pushAlert("INV", ALERT_CRIT, sBuf, "INV / MOTOR OVERHEAT", vBuf, rBuf,
                  "THERMAL CUT / COOL DOWN LAP");
      } else if (maxDrv >= 92 || hs.evMotTempC >= 100) {
        snprintf(sBuf, sizeof(sBuf),
                 hs.evMotTempC > hs.evInvTempC + 6 ? "MOT %d%s" : "INV %d%s",
                 hs.evMotTempC > hs.evInvTempC + 6 ? motT : invT, tu);
        snprintf(vBuf, sizeof(vBuf), "%d/%d%s", invT, motT, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE <%d/%d%s", fmtTempVal(92, imp),
                 fmtTempVal(100, imp), tu);
        pushAlert("INV", ALERT_WARN, sBuf, "EV POWERTRAIN DERATE", vBuf, rBuf,
                  "TORQUE DERATING / BACK OFF");
      }

      int pkT = fmtTempVal(hs.evCellTempC, imp);
      if (hs.evCellTempC >= 52) {
        snprintf(sBuf, sizeof(sBuf), "PACK %d%s", pkT, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", pkT, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE 15-%d%s", fmtTempVal(44, imp), tu);
        pushAlert("PACK", ALERT_CRIT, sBuf, "HV PACK OVERHEAT", vBuf, rBuf,
                  "HIGH CELL TEMP / BOX NOW");
      } else if (hs.evCellTempC >= 44) {
        snprintf(sBuf, sizeof(sBuf), "PACK %d%s", pkT, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", pkT, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE 15-%d%s", fmtTempVal(44, imp), tu);
        pushAlert("PACK", ALERT_WARN, sBuf, "HV PACK WARM", vBuf, rBuf,
                  "REDUCE SUSTAINED kW LOAD");
      } else if (hs.evCellTempC < 12) {
        snprintf(sBuf, sizeof(sBuf), "COLD %d%s", pkT, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", pkT, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE >=%d%s", fmtTempVal(12, imp), tu);
        pushAlert("PACK", ALERT_COLD, sBuf, "COLD HV BATTERY", vBuf, rBuf,
                  "REGEN & PEAK PWR CAPPED");
      }

      if (hs.evCellDeltaMv >= 120) {
        snprintf(sBuf, sizeof(sBuf), "CELL %umV", hs.evCellDeltaMv);
        snprintf(vBuf, sizeof(vBuf), "%u mV", hs.evCellDeltaMv);
        pushAlert("CELLD", ALERT_CRIT, sBuf, "HV CELL IMBALANCE", vBuf,
                  "SAFE <60 mV", "WEAK CELL / LIMP MODE RISK");
      } else if (hs.evCellDeltaMv >= 60) {
        snprintf(sBuf, sizeof(sBuf), "CELL %umV", hs.evCellDeltaMv);
        snprintf(vBuf, sizeof(vBuf), "%u mV", hs.evCellDeltaMv);
        pushAlert("CELLD", ALERT_WARN, sBuf, "CELL DELTA HIGH", vBuf,
                  "SAFE <60 mV", "BALANCE CHARGE PACK SOON");
      }
    }

    int socR = (int)lroundf(hs.evSocPct);
    if (socR <= 10) {
      snprintf(sBuf, sizeof(sBuf), "SoC %d%%", socR);
      snprintf(vBuf, sizeof(vBuf), "%d%%", socR);
      pushAlert("SOC", ALERT_CRIT, sBuf, "CRITICAL LOW SoC", vBuf,
                "SAFE 18-88%", "POWER LIMIT / CHARGE SOON");
    } else if (socR <= 18) {
      snprintf(sBuf, sizeof(sBuf), "SoC %d%%", socR);
      snprintf(vBuf, sizeof(vBuf), "%d%%", socR);
      pushAlert("SOC", ALERT_WARN, sBuf, "HV SoC LOW", vBuf, "SAFE 18-88%",
                "PLAN PIT / CHARGER STOP");
    } else if (socR > 88) {
      snprintf(sBuf, sizeof(sBuf), "SoC %d%%", socR);
      snprintf(vBuf, sizeof(vBuf), "%d%%", socR);
      pushAlert("SOC", ALERT_WARN, sBuf, "REGEN DERATED", vBuf,
                "FULL REG <=88%", "FRICTION BRAKE LOAD HIGHER");
    }

    if (hasFullBms) {
      int hvMinCrit = (hs.evMaxDriveKw >= 400) ? 600 : 300;
      if (hs.evHvPackV < hvMinCrit) {
        snprintf(sBuf, sizeof(sBuf), "HV %dV", hs.evHvPackV);
        snprintf(vBuf, sizeof(vBuf), "%d V", hs.evHvPackV);
        snprintf(rBuf, sizeof(rBuf), "SAFE >=%d V", hvMinCrit);
        pushAlert("HVV", ALERT_CRIT, sBuf, "HV VOLTAGE SAG", vBuf, rBuf,
                  "LIFT THROTTLE / PACK SAG");
      }
    }

    if (hs.sensorValidMask & VALID_CAR_12V) {
      if (hs.evAux12vV < 11.8f || hs.evAux12vV >= 15.2f) {
        snprintf(sBuf, sizeof(sBuf), "12V %.1fV", hs.evAux12vV);
        snprintf(vBuf, sizeof(vBuf), "%.1f V", hs.evAux12vV);
        pushAlert("12V", ALERT_CRIT, sBuf, "AUX 12V DC-DC FAULT", vBuf,
                  "SAFE 12.6-14.8 V", "DC-DC FAULT / SHUTDOWN RISK");
      } else if (hs.evAux12vV < 12.4f) {
        snprintf(sBuf, sizeof(sBuf), "12V %.1fV", hs.evAux12vV);
        snprintf(vBuf, sizeof(vBuf), "%.1f V", hs.evAux12vV);
        pushAlert("12V", ALERT_WARN, sBuf, "AUX 12V LOW", vBuf, "SAFE >=12.6 V",
                  "CHECK DC-DC CONVERTER");
      }
    }
  }

  if (hs.sensorValidMask & VALID_TPMS) {
    float tpv = fmtPressVal(hs.tpmsMinBar, imp);
    float tpMin = fmtPressVal(1.8f, imp);
    float tpMax = fmtPressVal(3.0f, imp);
    if (hs.tpmsMinBar < 1.45f) {
      snprintf(sBuf, sizeof(sBuf), imp ? "TIRE %.0f%s" : "TIRE %.1f%s", tpv,
               psu);
      snprintf(vBuf, sizeof(vBuf), imp ? "%.0f %s" : "%.1f %s", tpv, pu);
      snprintf(rBuf, sizeof(rBuf),
               imp ? "SAFE %.0f-%.0f %s" : "SAFE %.1f-%.1f %s", tpMin, tpMax,
               pu);
      pushAlert("TPMS", ALERT_CRIT, sBuf, "TIRE FLAT / PUNCTURE", vBuf, rBuf,
                "PULL OFF SAFELY / CHECK TIRE");
    } else if (hs.tpmsMinBar < 1.8f) {
      snprintf(sBuf, sizeof(sBuf), imp ? "TIRE %.0f%s" : "TIRE %.1f%s", tpv,
               psu);
      snprintf(vBuf, sizeof(vBuf), imp ? "%.0f %s" : "%.1f %s", tpv, pu);
      snprintf(rBuf, sizeof(rBuf),
               imp ? "SAFE %.0f-%.0f %s" : "SAFE %.1f-%.1f %s", tpMin, tpMax,
               pu);
      pushAlert("TPMS", ALERT_WARN, sBuf, "LOW TIRE PRESSURE", vBuf, rBuf,
                "PIT AFTER RUN / SLOW LEAK");
    } else if (hs.tpmsMinBar > 3.1f) {
      snprintf(sBuf, sizeof(sBuf), imp ? "TIRE %.0f%s" : "TIRE %.1f%s", tpv,
               psu);
      snprintf(vBuf, sizeof(vBuf), imp ? "%.0f %s" : "%.1f %s", tpv, pu);
      snprintf(rBuf, sizeof(rBuf), imp ? "SAFE <=%.0f %s" : "SAFE <=%.1f %s",
               tpMax, pu);
      pushAlert("TPMS", ALERT_WARN, sBuf, "HIGH TIRE PRESSURE", vBuf, rBuf,
                "BLEED HOT TIRE PRESSURES");
    }
  }

  if (hs.sensorValidMask & VALID_BRK_TEMP) {
    int bt = fmtTempVal(hs.brkTempC, imp);
    if (hs.brkTempC >= 700) {
      snprintf(sBuf, sizeof(sBuf), "BRK %d%s", bt, tu);
      snprintf(vBuf, sizeof(vBuf), "%d %s", bt, tu);
      snprintf(rBuf, sizeof(rBuf), "SAFE <%d%s", fmtTempVal(560, imp), tu);
      pushAlert("BRK", ALERT_CRIT, sBuf, "BRAKE FADE / BOIL", vBuf, rBuf,
                "EXTEND BRAKE ZONES / COOL");
    } else if (hs.brkTempC >= 560) {
      snprintf(sBuf, sizeof(sBuf), "BRK %d%s", bt, tu);
      snprintf(vBuf, sizeof(vBuf), "%d %s", bt, tu);
      snprintf(rBuf, sizeof(rBuf), "SAFE <%d%s", fmtTempVal(560, imp), tu);
      pushAlert("BRK", ALERT_WARN, sBuf, "BRAKES HOT", vBuf, rBuf,
                "MANAGE PEDAL / MORE REGEN");
    }
  }

  for (uint8_t i = 0; i < hs.dtcCount && i < MAX_ACTIVE_DTCS; i++) {
    const VehicleDtc &d = hs.dtcs[i];
    char keyBuf[12];
    snprintf(keyBuf, sizeof(keyBuf), "D_%s", d.code);
    snprintf(sBuf, sizeof(sBuf), "DTC %s", d.code);
    char msgBuf[28];
    snprintf(msgBuf, sizeof(msgBuf), "%s %s", d.code, d.title);
    pushAlert(keyBuf, d.level, sBuf, msgBuf, "ACTIVE DTC", "SAFE: 0 DTCs",
              d.action[0] ? d.action : "LIFT / SCAN ECU FAULT");
  }

  // Insertion sort descending by alert severity (CRIT > WARN > COLD)
  for (uint8_t i = 1; i < outCount; i++) {
    VehicleSensorAlert cur = out[i];
    int j = (int)i - 1;
    while (j >= 0 && out[j].level < cur.level) {
      out[j + 1] = out[j];
      j--;
    }
    out[j + 1] = cur;
  }
#endif
}

static uint32_t computeAlertSignatureHash(const VehicleSensorAlert *alerts,
                                          uint8_t count) {
  uint32_t h = 2166136261UL;
  for (uint8_t i = 0; i < count; i++) {
    for (const char *p = alerts[i].key; *p; p++) {
      h ^= (uint8_t)(*p);
      h *= 16777619UL;
    }
    h ^= (uint8_t)alerts[i].level;
    h *= 16777619UL;
  }
  return h ? h : 1UL;
}

static void stepSensorAlarmPopup(float dt) {
  VehicleSensorAlert alerts[MAX_SENSOR_ALERTS];
  uint8_t count = 0;
  evaluateVehicleSensorAlerts(S, alerts, count);

  const bool canShow =
      (S.powerPhase == PHASE_RUN || S.powerPhase == PHASE_LOCK_FLASH) &&
      !S.menuOpen && !S.bleOverlayOpen && !S.recce.active && !S.timeslipOpen &&
      S.resultsTimerSec <= 0.0f && S.runState != STATE_STAGING_COUNTDOWN;

  if (count == 0) {
    S.alarmPopupHash = 0;
    S.alarmAckHash = 0;
    S.alarmPopupTimerSec = 0.0f;
    S.alarmForceOpen = false;
    S.alarmPopupVisible = false;
    return;
  }

  uint32_t sig = computeAlertSignatureHash(alerts, count);
  if (sig != S.alarmPopupHash) {
    S.alarmPopupHash = sig;
    if (sig != S.alarmAckHash) {
      S.alarmForceOpen = false;
      S.alarmPopupTimerSec = (alerts[0].level == ALERT_CRIT) ? 0.0f : 7.0f;
      if (canShow)
        hudPlaySensorAlarmTone(alerts[0].level);
    }
  } else if (S.alarmPopupTimerSec > 0.0f && canShow && !S.alarmForceOpen) {
    S.alarmPopupTimerSec = max(0.0f, S.alarmPopupTimerSec - dt);
    if (S.alarmPopupTimerSec <= 0.0f) {
      S.alarmAckHash = sig;
    }
  }

  S.alarmPopupVisible = canShow && (S.alarmForceOpen || S.alarmAckHash != sig);
}

static void drawSensorCuePill(const HUDState &hs,
                              const VehicleSensorAlert *alerts, uint8_t count) {
  if (count == 0 || hs.activeView > 3 || hs.alarmPopupVisible)
    return;
  int x = 0, y = 0, w = 0, h = 0;
  getSensorCueRect(hs.activeView, x, y, w, h);
  const VehicleSensorAlert &top = alerts[0];
  bool ng = hs.nightStageOn;
  bool blink = (top.level == ALERT_CRIT) && (((millis() / 320UL) % 2UL) == 1);
  uint16_t bgCol = (top.level == ALERT_CRIT)
                       ? (blink ? COLOR_RED_BG : COLOR_RED)
                       : ((top.level == ALERT_WARN) ? COLOR_AMBER : COLOR_CYAN);
  uint16_t fgCol = (top.level == ALERT_CRIT) ? COLOR_WHITE : COLOR_BG;
  canvas.fillRoundRect(x, y, w, h, 4, hudCol(bgCol, ng));
  canvas.drawRoundRect(x, y, w, h, 4, hudCol(COLOR_WHITE, ng));
  char cueTxt[28];
  if (count > 1)
    snprintf(cueTxt, sizeof(cueTxt), "! %s +%u", top.shortTxt,
             (unsigned)(count - 1));
  else
    snprintf(cueTxt, sizeof(cueTxt), "! %s", top.shortTxt);
  canvas.setTextSize(1);
  canvas.setTextColor(hudCol(fgCol, ng));
  canvas.drawCenterString(cueTxt, x + w / 2, y + (h - 8) / 2);
}

static void renderSensorAlarmPopup(const HUDState &hs,
                                   const VehicleSensorAlert *alerts,
                                   uint8_t count) {
  if (!hs.alarmPopupVisible || count == 0)
    return;
  const VehicleSensorAlert &top = alerts[0];
  const bool ng = hs.nightStageOn;
  const uint16_t sevCol =
      (top.level == ALERT_CRIT)
          ? COLOR_RED
          : ((top.level == ALERT_WARN) ? COLOR_AMBER : COLOR_CYAN);
  const uint16_t sevBg =
      (top.level == ALERT_CRIT)
          ? COLOR_RED_BG
          : ((top.level == ALERT_WARN) ? COLOR_AMBER_BG : COLOR_CYAN_BG);
  const char *sevLbl =
      (top.level == ALERT_CRIT)
          ? "CRITICAL"
          : ((top.level == ALERT_WARN) ? "WARNING" : "COLD LIMIT");

  canvas.fillRoundRect(24, 46, 552, 344, 12, hudCol(COLOR_BG, ng));
  canvas.drawRoundRect(24, 46, 552, 344, 12, hudCol(sevCol, ng));
  canvas.drawRoundRect(25, 47, 550, 342, 11, hudCol(sevCol, ng));

  // Top Header
  canvas.fillRoundRect(42, 62, 152, 28, 5, hudCol(sevCol, ng));
  canvas.setTextSize(2);
  canvas.setTextColor(top.level == ALERT_CRIT ? hudCol(COLOR_WHITE, ng)
                                              : COLOR_BG);
  canvas.drawCenterString(sevLbl, 118, 68);

  char cntBuf[24];
  snprintf(cntBuf, sizeof(cntBuf), "%u OUT OF RANGE", (unsigned)count);
  canvas.setTextSize(2);
  canvas.setTextColor(hudCol(COLOR_GRAY, ng));
  canvas.drawRightString(cntBuf, 558, 68);

  // Big Title + Value
  canvas.setTextSize(3);
  canvas.setTextColor(hudCol(COLOR_WHITE, ng));
  canvas.drawString(top.title, 42, 112);

  canvas.setTextSize(4);
  canvas.setTextColor(hudCol(sevCol, ng));
  canvas.drawRightString(top.valStr, 558, 154);

  // Safe range & action
  canvas.setTextSize(2);
  canvas.setTextColor(hudCol(COLOR_GRAY, ng));
  canvas.drawString(top.rangeStr, 42, 162);

  canvas.fillRoundRect(42, 208, 516, 46, 7, hudCol(sevBg, ng));
  canvas.drawRoundRect(42, 208, 516, 46, 7, hudCol(sevCol, ng));
  canvas.setTextColor(hudCol(COLOR_WHITE, ng));
  canvas.drawCenterString(top.actionStr, SCREEN_WIDTH / 2, 223);

  if (count > 1) {
    char sec[72] = "+";
    snprintf(sec, sizeof(sec), "+%u MORE: %s%s%s", (unsigned)(count - 1),
             alerts[1].shortTxt, (count > 2) ? " | " : "",
             (count > 2) ? alerts[2].shortTxt : "");
    canvas.setTextSize(2);
    canvas.setTextColor(hudCol(COLOR_AMBER, ng));
    canvas.drawString(sec, 42, 274);
  }

  // Footer Buttons: Sensors V4 (x=42..282, y=322..370) & Dismiss (x=318..558,
  // y=322..370)
  canvas.fillRoundRect(42, 322, 240, 48, 8, hudCol(COLOR_PANEL, ng));
  canvas.drawRoundRect(42, 322, 240, 48, 8, hudCol(COLOR_CYAN, ng));
  canvas.setTextSize(2);
  canvas.setTextColor(hudCol(COLOR_CYAN, ng));
  canvas.drawCenterString("SENSORS (V4)", 162, 338);

  canvas.fillRoundRect(318, 322, 240, 48, 8, hudCol(sevCol, ng));
  canvas.setTextColor(top.level == ALERT_CRIT ? hudCol(COLOR_WHITE, ng)
                                              : COLOR_BG);
  canvas.drawCenterString("DISMISS (TAP)", 438, 338);
}

int drawHudStatusBadges(int rightX, int y, const HUDState &st) {
  int rx = rightX;
  char batTxt[16];
  uint16_t batBg = COLOR_PANEL, batBrd = COLOR_CYAN, batFg = COLOR_WHITE;
  if (st.vbusPresent && !st.battPresent) {
    snprintf(batTxt, sizeof(batTxt), "USB");
    batBg = COLOR_CYAN_BG;
    batBrd = COLOR_CYAN;
    batFg = COLOR_CYAN;
  } else if (st.thermalPaused) {
    snprintf(batTxt, sizeof(batTxt), "THM %u%%", st.battPct);
    batBg = COLOR_RED_BG;
    batBrd = COLOR_RED;
    batFg = COLOR_RED;
  } else if (st.vbusPresent && st.isCharging) {
    snprintf(batTxt, sizeof(batTxt), "C %u%%", st.battPct);
    batBg = COLOR_EMERALD_BG;
    batBrd = COLOR_EMERALD;
    batFg = COLOR_EMERALD;
  } else if (st.vbusPresent) {
    snprintf(batTxt, sizeof(batTxt), "U %u%%", st.battPct);
    batBg = COLOR_CYAN_BG;
    batBrd = COLOR_CYAN;
    batFg = COLOR_CYAN;
  } else {
    snprintf(batTxt, sizeof(batTxt), "%u%%", st.battPct);
    if (st.battPct <= 10) {
      batBg = COLOR_RED_BG;
      batBrd = COLOR_RED;
      batFg = COLOR_RED;
    } else if (st.battPct <= 20) {
      batBg = COLOR_AMBER_BG;
      batBrd = COLOR_AMBER;
      batFg = COLOR_AMBER;
    }
  }
  int w = max(48, hudTextWidth(FONT_UI_SUB, batTxt) + 14);
  drawStatusPill(rx, y, batTxt, batBg, batBrd, batFg, w, st.nightStageOn);
  rx -= (w + 4);

  if (st.cam.recording) {
    bool blink = ((millis() / 350) % 2) == 0;
    const char *rTxt = blink ? "* REC" : "REC";
    int rw = max(50, hudTextWidth(FONT_UI_SUB, rTxt) + 14);
    drawStatusPill(rx, y, rTxt, COLOR_RED, COLOR_WHITE,
                   COLOR_WHITE, rw, st.nightStageOn);
    rx -= (rw + 4);
  } else if (st.cam.state == CAM_LINKED) {
    int cw = max(44, hudTextWidth(FONT_UI_SUB, "CAM") + 14);
    drawStatusPill(rx, y, "CAM", COLOR_PANEL, COLOR_YELLOW, COLOR_YELLOW, cw,
                   st.nightStageOn);
    rx -= (cw + 4);
  }
  if (st.phone.state == PHN_LINKED) {
    const char *pTxt =
        (st.phone.routeMode == PHONE_HFP_CALL) ? "PHN-H" : "PHN-D";
    int pw = max(50, hudTextWidth(FONT_UI_SUB, pTxt) + 14);
    drawStatusPill(rx, y, pTxt, COLOR_PURPLE_BG, COLOR_PURPLE, COLOR_WHITE, pw,
                   st.nightStageOn);
    rx -= (pw + 4);
  }
  if (st.evMode) {
    bool canSrc = (st.evTelemetrySource == EV_SRC_OBD_HV_CAN);
    const char *evTxt = canSrc ? "EV CAN" : "EV UNV";
    int ew = max(54, hudTextWidth(FONT_UI_SUB, evTxt) + 14);
    drawStatusPill(rx, y, evTxt, canSrc ? COLOR_CYAN_BG : COLOR_EMERALD_BG,
                   canSrc ? COLOR_SKY : COLOR_EMERALD, COLOR_WHITE, ew,
                   st.nightStageOn);
    rx -= (ew + 4);
  }
  uint32_t nowMs = millis();
  if (st.tcActive && (((nowMs / 95UL) % 2UL) == 0)) {
    int tw = max(32, hudTextWidth(FONT_UI_SUB, "TC") + 12);
    drawStatusPill(rx, y, "TC", COLOR_BLUE, COLOR_WHITE, COLOR_BG, tw,
                   st.nightStageOn);
    rx -= (tw + 4);
  }
  if (st.escActive && (((nowMs / 115UL) % 2UL) == 0)) {
    int sw = max(38, hudTextWidth(FONT_UI_SUB, "ESC") + 12);
    drawStatusPill(rx, y, "ESC", COLOR_YELLOW, COLOR_WHITE, COLOR_BG, sw,
                   st.nightStageOn);
    rx -= (sw + 4);
  }
  if (st.absActive) {
    bool even = ((nowMs / 85UL) % 2UL) == 0;
    int aw = max(38, hudTextWidth(FONT_UI_SUB, "ABS") + 12);
    drawStatusPill(rx, y, "ABS", even ? COLOR_RED : COLOR_WHITE, COLOR_WHITE,
                   even ? COLOR_WHITE : COLOR_BG, aw, st.nightStageOn);
    rx -= (aw + 4);
  }
  return rx;
}

void drawFrictionCircle(const HUDState &st) {
  const int cx = 173, cy = 236;
  const bool ng = st.nightStageOn;
  canvas.fillSmoothCircle(cx, cy, 138, hudCol(COLOR_PANEL, ng));
  canvas.drawCircle(cx, cy, 138, hudCol(COLOR_BORDER, ng));
  canvas.drawCircle(cx, cy, 92, hudCol(COLOR_BORDER, ng));
  canvas.drawCircle(cx, cy, 46, hudCol(COLOR_BORDER, ng));
  canvas.drawFastHLine(cx - 142, cy, 284, hudCol(COLOR_BORDER, ng));
  canvas.drawFastVLine(cx, cy - 142, 284, hudCol(COLOR_BORDER, ng));

  hudDrawAaText(canvas, FONT_UI_SUB, "0.5", cx + 4, cy - 42,
                hudCol(COLOR_MUTED, ng), COLOR_PANEL, 0);
  hudDrawAaText(canvas, FONT_UI_SUB, "1.0", cx + 4, cy - 88,
                hudCol(COLOR_MUTED, ng), COLOR_PANEL, 0);
  hudDrawAaText(canvas, FONT_UI_SUB, "1.5G", cx + 4, cy - 134,
                hudCol(COLOR_MUTED, ng), COLOR_PANEL, 0);

  for (int i = 6; i >= 0; i--) {
    int tx = cx + (int)(constrain(st.trailLat[i], -1.5f, 1.5f) * 92.0f);
    int ty = cy - (int)(constrain(st.trailLong[i], -1.5f, 1.5f) * 92.0f);
    uint8_t tr, tg, tb;
    getCombinedGToneRgbEx(st.trailLong[i], st.trailLat[i], st.evMode,
                          st.evRegenKw, (float)st.evMaxRegenKw, st.evFricG, tr,
                          tg, tb);
    canvas.fillSmoothCircle(tx, ty, 3 + (6 - i),
                            hudCol(rgb888To565(tr, tg, tb), ng));
  }

  if (st.peakG > 0.08f) {
    int px = cx + (int)(constrain(st.peakLatG, -1.5f, 1.5f) * 92.0f);
    int py = cy - (int)(constrain(st.peakLongG, -1.5f, 1.5f) * 92.0f);
    canvas.drawCircle(px, py, 7, hudCol(COLOR_AMBER, ng));
    canvas.fillSmoothCircle(px, py, 2, hudCol(COLOR_AMBER, ng));
  }

  uint8_t lr, lg, lb;
  getCombinedGToneRgbEx(st.longG, st.latG, st.evMode, st.evRegenKw,
                        (float)st.evMaxRegenKw, st.evFricG, lr, lg, lb);
  uint16_t liveCol = hudCol(rgb888To565(lr, lg, lb), ng);
  int lx = cx + (int)(constrain(st.latG, -1.5f, 1.5f) * 92.0f);
  int ly = cy - (int)(constrain(st.longG, -1.5f, 1.5f) * 92.0f);
  canvas.fillSmoothCircle(lx, ly, 10, liveCol);
  canvas.drawCircle(lx, ly, 11, hudCol(COLOR_WHITE, ng));
}

static void drawBleLogPanel(const char lines[6][64], uint8_t count, bool ng) {
  canvas.drawRect(304, 70, 286, 296, hudCol(COLOR_BORDER, ng));
  canvas.setClipRect(308, 74, 278, 288);
  for (int i = 0; i < count && i < 6; i++) {
    bool isErr = (strstr(lines[i], "ERR") || strstr(lines[i], "FAIL") ||
                  strstr(lines[i], "DROP"));
    uint16_t lc = hudCol(isErr ? COLOR_RED : COLOR_EMERALD, ng);
    const HudAaFont *lf = (hudTextWidth(FONT_UI_SUB, lines[i]) <= 270)
                              ? &FONT_UI_SUB
                              : &FONT_UI_SM;
    hudDrawAaText(canvas, *lf, lines[i], 312, 84 + i * 46, lc, COLOR_BG, 0);
  }
  canvas.clearClipRect();
}

static void drawBleActionCard(int y, int h, bool selected, uint16_t accent,
                              const char *title, const char *sub, bool ng) {
  uint16_t ac = hudCol(accent, ng);
  uint16_t cardFill = selected ? hudCol(COLOR_PANEL, ng) : hudCol(COLOR_BG, ng);
  canvas.fillRoundRect(16, y, 274, h, 5, cardFill);
  canvas.drawRoundRect(16, y, 274, h, 5,
                       selected ? ac : hudCol(COLOR_BORDER, ng));
  static const HudAaFont *const tFonts[] = {&FONT_UI_LG, &FONT_UI_MD,
                                            &FONT_UI_SUB};
  const HudAaFont &tf = hudPickFitFont(title, 256, tFonts, 3);
  canvas.setClipRect(20, y + 4, 266, h - 8);
  hudDrawAaText(canvas, tf, title, 24, y + 9, ac, cardFill, 0);
  if (sub && sub[0]) {
    const HudAaFont &sf = (hudTextWidth(FONT_UI_SUB, sub) <= 256)
                              ? FONT_UI_SUB
                              : FONT_UI_SM;
    hudDrawAaText(canvas, sf, sub, 24, y + h - sf.capHeight - 7,
                  hudCol(COLOR_GRAY, ng), cardFill, 0);
  }
  canvas.clearClipRect();
}

static void drawBleFooterBtns(const char *b0, uint16_t c0, const char *b1,
                              uint16_t c1, const char *b2, uint16_t c2,
                              bool ng) {
  const char *lbls[3] = {b0, b1, b2};
  const uint16_t cols[3] = {c0, c1, c2};
  const int xs[3] = {10, 205, 400};
  const int ws[3] = {185, 185, 190};
  for (int i = 0; i < 3; i++) {
    uint16_t fc = hudCol(cols[i], ng);
    canvas.fillRoundRect(xs[i], 374, ws[i], 48, 6, fc);
    uint16_t tc = (i == 2) ? hudCol(COLOR_WHITE, ng) : COLOR_BG;
    static const HudAaFont *const bFonts[] = {&FONT_UI_LG, &FONT_UI_MD};
    const HudAaFont &bf = hudPickFitFont(lbls[i], ws[i] - 14, bFonts, 2);
    hudDrawAaText(canvas, bf, lbls[i], xs[i] + ws[i] / 2,
                  374 + (48 - bf.capHeight) / 2, tc, fc, 1);
  }
}

void renderBleOverlay(const HUDState &st) {
  canvas.fillScreen(COLOR_BG);
  bool ng = st.nightStageOn;

  // 3-Tab Header (0..38)
  const char *tabNames[3] = {"1. OBD", "2. PHONE", "3. CAM"};
  const uint16_t tabCols[3] = {COLOR_CYAN, COLOR_PURPLE, COLOR_YELLOW};
  for (int t = 0; t < 3; t++) {
    bool act = ((int)st.bleTab == t);
    int tx = t * 166;
    uint16_t tBg = act ? hudCol(tabCols[t], ng) : hudCol(COLOR_PANEL, ng);
    canvas.fillRect(tx, 0, 164, 38, tBg);
    hudDrawAaText(canvas, FONT_UI_LG, tabNames[t], tx + 82,
                  (38 - FONT_UI_LG.capHeight) / 2,
                  act ? COLOR_BG : hudCol(COLOR_GRAY, ng), tBg, 1);
  }
  uint16_t clBg = hudCol(COLOR_RED, ng);
  canvas.fillRoundRect(504, 4, 90, 30, 5, clBg);
  hudDrawAaText(canvas, FONT_UI_MD, "CLOSE", 549,
                4 + (30 - FONT_UI_MD.capHeight) / 2, hudCol(COLOR_WHITE, ng),
                clBg, 1);
  canvas.drawFastHLine(0, 39, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));

  const char *failBanner = nullptr;

  if (st.bleTab == BLE_TAB_OBD) {
    const char *stNames[] = {"UNPAIRED",      "SCANNING...", "SELECT OBD",
                             "CONNECTING...", "AT INIT",     "LINKED!",
                             "LOST/RETRY",    "FAILED"};
    canvas.setTextSize(2);
    canvas.setTextColor(
        hudCol(st.bleState == BLE_LINKED ? COLOR_EMERALD : COLOR_AMBER, ng));
    canvas.drawString(stNames[min((int)st.bleState, 7)], 12, 46);
    if (st.bleBondedName[0]) {
      canvas.setTextColor(hudCol(COLOR_GRAY, ng));
      canvas.drawRightString(st.bleBondedName, 588, 46);
    }

    canvas.drawRect(10, 70, 286, 296, hudCol(COLOR_BORDER, ng));
    if (st.bleState == BLE_LINKED && st.bleCandidateCount == 0) {
      char vbuf[48];
      snprintf(vbuf, sizeof(vbuf), "%u RPM", st.rpm);
      drawBleActionCard(78, 64, true, COLOR_CYAN, vbuf, "ELM327 25Hz PID 010C",
                        ng);
      snprintf(vbuf, sizeof(vbuf), "GEAR %u · %.0f %s", st.gear,
               fmtSpeed(st.speedKph, st.unitsImperial),
               speedUnitStr(st.unitsImperial));
      drawBleActionCard(148, 64, false, COLOR_EMERALD, vbuf, "PID 010D VSS",
                        ng);
      if (st.unitsImperial) {
        if (st.boostBar < 0.0f) {
          snprintf(vbuf, sizeof(vbuf), "ECT %dF · %.0f INHG",
                   fmtTempVal((float)st.ectC, true), st.boostBar * 29.53f);
        } else {
          snprintf(vbuf, sizeof(vbuf), "ECT %dF · %+.1f PSI",
                   fmtTempVal((float)st.ectC, true),
                   fmtPressVal(st.boostBar, true));
        }
      } else {
        snprintf(vbuf, sizeof(vbuf), "ECT %dC · %+.2f BAR", st.ectC,
                 st.boostBar);
      }
      drawBleActionCard(218, 64, false, COLOR_AMBER, vbuf,
                        "COOLANT & BOOST MAP", ng);
      drawBleActionCard(288, 68, true, COLOR_EMERALD, "25Hz OBD+GPS SYNC",
                        st.bleBondedMac, ng);
    } else {
      for (int i = 0; i < min((int)st.bleCandidateCount, 6); i++) {
        int y = 76 + i * 46;
        bool focus = (i == st.bleFocusIdx);
        canvas.fillRoundRect(16, y, 274, 40, 4,
                             hudCol(focus ? COLOR_CYAN_BG : COLOR_PANEL, ng));
        canvas.drawRoundRect(16, y, 274, 40, 4,
                             hudCol(focus ? COLOR_CYAN : COLOR_BORDER, ng));
        canvas.setTextColor(hudCol(
            st.bleCandidates[i].isLikelyObd ? COLOR_WHITE : COLOR_GRAY, ng));
        canvas.setTextSize(2);
        char row[32];
        snprintf(row, sizeof(row), "%.15s %d", st.bleCandidates[i].name,
                 st.bleCandidates[i].rssi);
        canvas.drawString(row, 22, y + 12);
      }
    }
    drawBleLogPanel(st.bleLogLines, st.bleLogCount, ng);
    drawBleFooterBtns("SCAN OBD", COLOR_CYAN,
                      st.bleState == BLE_LINKED ? "DROP LINK" : "CONNECT",
                      COLOR_EMERALD, "FORGET", COLOR_RED, ng);
    if (st.bleFailMsg[0])
      failBanner = st.bleFailMsg;
  } else if (st.bleTab == BLE_TAB_PHONE) {
    const char *pNames[] = {
        "UNPAIRED",        "SCANNING...",   "SELECT PHONE", "ADV 0xFF10 WAIT",
        "CONNECTING...",   "LINKED!",       "LOST/RETRY",   "FAILED"};
    hudDrawAaText(canvas, FONT_UI_LG, pNames[min((int)st.phone.state, 7)], 12,
                  43,
                  hudCol(st.phone.state == PHN_LINKED ? COLOR_PURPLE : COLOR_CYAN,
                         ng),
                  COLOR_BG, 0);
    hudDrawAaText(canvas, FONT_UI_MD,
                  st.phone.bondedName[0] ? st.phone.bondedName
                                         : "NO PHONE BONDED",
                  588, 46, hudCol(COLOR_GRAY, ng), COLOR_BG, 2);

    canvas.drawRect(10, 70, 286, 296, hudCol(COLOR_BORDER, ng));
    if (st.phone.state == PHN_LINKED) {
      drawBleActionCard(
          78, 66, true,
          st.copilotAudioOut == OUT_PHONE_BRIDGE ? COLOR_PURPLE : COLOR_EMERALD,
          st.copilotAudioOut == OUT_PHONE_BRIDGE ? "OUT: PHONE BRIDGE"
                                                 : "OUT: HUD MAX98357A",
          "TAP TO SWITCH SPEAKER/CAR", ng);
      drawBleActionCard(150, 66, false, COLOR_CYAN,
                        st.phone.routeMode == PHONE_HFP_CALL ? "MODE: HFP CALL"
                                                             : "MODE: NAV DUCK",
                        st.phone.routeMode == PHONE_HFP_CALL
                            ? "CAR STEREO FM CUT-IN"
                            : "ANDROID AUTO / MUSIC DUCK",
                        ng);
      drawBleActionCard(222, 66, false, COLOR_AMBER, "TEST VOICE CUE",
                        "SEND 0xFF11 PACENOTE TEST", ng);
      char sub[40], ttl[40];
      if (st.phone.batteryPct >= 0) {
        snprintf(ttl, sizeof(ttl), "LINKED · BATT %d%%",
                 (int)st.phone.batteryPct);
      } else {
        snprintf(ttl, sizeof(ttl), "%s",
                 st.phone.clientLink ? "CLIENT BLE LINKED"
                                     : "0xFF10 BRIDGE LINKED");
      }
      snprintf(sub, sizeof(sub), "CUE:%lu TEL:%lu RX:0x%02X",
               (unsigned long)st.phone.txCuePkts,
               (unsigned long)st.phone.txTelemPkts, st.phone.lastRxOpcode);
      drawBleActionCard(294, 64, false, COLOR_GRAY, ttl, sub, ng);
    } else if (st.phone.candidateCount > 0) {
      for (int i = 0; i < min((int)st.phone.candidateCount, 6); i++) {
        int y = 76 + i * 46;
        bool focus = (i == st.phone.focusIdx);
        uint16_t rBg = hudCol(focus ? COLOR_PURPLE_BG : COLOR_PANEL, ng);
        canvas.fillRoundRect(16, y, 274, 40, 4, rBg);
        canvas.drawRoundRect(16, y, 274, 40, 4,
                             hudCol(focus ? COLOR_PURPLE : COLOR_BORDER, ng));
        const char *pt = (st.phone.candidates[i].devKind == 3)
                             ? "FF10"
                             : ((st.phone.candidates[i].devKind == 2)
                                    ? "IOS"
                                    : ((st.phone.candidates[i].devKind == 1)
                                           ? "PHN"
                                           : "BLE"));
        char row[40];
        snprintf(row, sizeof(row), "%s %.13s %d", pt,
                 st.phone.candidates[i].name, st.phone.candidates[i].rssi);
        uint16_t fg = hudCol(
            st.phone.candidates[i].isCompat ? COLOR_WHITE : COLOR_GRAY, ng);
        const HudAaFont &rf =
            (hudTextWidth(FONT_UI_MD, row) <= 258) ? FONT_UI_MD : FONT_UI_SUB;
        hudDrawAaText(canvas, rf, row, 24, y + (40 - rf.capHeight) / 2, fg, rBg,
                      0);
      }
    } else if (st.phone.state == PHN_ADV_WAIT) {
      drawBleActionCard(78, 86, true, COLOR_PURPLE, "ADV: T4S3_HUD 0xFF10",
                        "PAIR FROM ANY PHONE BT MENU", ng);
      drawBleActionCard(172, 86, false, COLOR_CYAN, "OR TAP SCAN PHONE",
                        "SELECT & CONNECT ANY PHONE", ng);
      drawBleActionCard(266, 90, false, COLOR_GRAY,
                        st.phone.routeMode == PHONE_HFP_CALL ? "MODE: HFP CALL"
                                                             : "MODE: NAV DUCK",
                        "TAP HERE TO TOGGLE AUDIO ROUTE", ng);
    } else {
      drawBleActionCard(78, 86, false, COLOR_PURPLE,
                        st.phone.state == PHN_SCANNING
                            ? "SCANNING PHONES..."
                            : "ANY ANDROID / IPHONE / BLE",
                        st.phone.state == PHN_SCANNING
                            ? "DISCOVERING NEARBY DEVICES"
                            : "TAP SCAN PHONE FOR DEVICES LIST",
                        ng);
      drawBleActionCard(172, 86, false, COLOR_CYAN, "DIRECT PAIR OR 0xFF10",
                        "AUTO OS PAIRING + VOICE BRIDGE", ng);
      drawBleActionCard(266, 90, false, COLOR_GRAY,
                        st.phone.routeMode == PHONE_HFP_CALL ? "MODE: HFP CALL"
                                                             : "MODE: NAV DUCK",
                        "TAP HERE TO TOGGLE AUDIO ROUTE", ng);
    }
    drawBleLogPanel(st.phone.logLines, st.phone.logCount, ng);
    const char *midPhn =
        (st.phone.state == PHN_LINKED)
            ? "TOGGLE OUT"
            : ((st.phone.state == PHN_CONNECTING)
                   ? "CONNECTING"
                   : ((st.phone.candidateCount > 0) ? "CONNECT" : "ADV 0xFF10"));
    drawBleFooterBtns("SCAN PHONE", COLOR_CYAN, midPhn, COLOR_PURPLE, "FORGET",
                      COLOR_RED, ng);
    if (st.phone.failMsg[0])
      failBanner = st.phone.failMsg;
  } else {
    const char *pTag = (st.cam.bondedProto == CAM_INSTA360)
                           ? "INSTA360 (0xCE80)"
                           : ((st.cam.bondedProto == CAM_DJI_OSMO)
                                  ? "DJI OSMO (0xFFF0)"
                                  : ((st.cam.bondedProto == CAM_OPEN_GOPRO)
                                         ? "GOPRO (0xFEA6)"
                                         : "NO CAM BONDED"));
    const char *cNames[] = {"UNPAIRED",   "SCANNING...",   "SELECT CAM",
                            "ADV REMOTE", "CONNECTING...", "LINKED!",
                            "LOST/RETRY", "FAILED"};
    hudDrawAaText(canvas, FONT_UI_LG, cNames[min((int)st.cam.state, 7)], 12,
                  43,
                  hudCol(st.cam.state == CAM_LINKED ? COLOR_YELLOW : COLOR_AMBER,
                         ng),
                  COLOR_BG, 0);
    hudDrawAaText(canvas, FONT_UI_MD, pTag, 588, 46, hudCol(COLOR_GRAY, ng),
                  COLOR_BG, 2);

    canvas.drawRect(10, 70, 286, 296, hudCol(COLOR_BORDER, ng));
    if (st.cam.state == CAM_LINKED) {
      uint32_t rm = (uint32_t)st.cam.recElapsedSec / 60;
      uint32_t rs = (uint32_t)st.cam.recElapsedSec % 60;
      char rTitle[32], rSub[36], hTitle[32];
      snprintf(rTitle, sizeof(rTitle),
               st.cam.recording ? "STOP REC %02lu:%02lu" : "START REC",
               (unsigned long)rm, (unsigned long)rs);
      snprintf(rSub, sizeof(rSub), "%s",
               st.cam.bondedName[0] ? st.cam.bondedName : pTag);
      drawBleActionCard(78, 64, true,
                        st.cam.recording ? COLOR_RED : COLOR_EMERALD, rTitle,
                        rSub, ng);

      snprintf(hTitle, sizeof(hTitle), "HILIGHT TAG (%u)", st.cam.hilightCount);
      drawBleActionCard(148, 64, false, COLOR_AMBER, hTitle,
                        "STAMP KEYFRAME ON CAMERA", ng);
      drawBleActionCard(218, 64, false, COLOR_CYAN,
                        st.cam.autoRecOnLaunch ? "AUTO LAUNCH: ON"
                                               : "AUTO LAUNCH: OFF",
                        "AUTO REC ON LAUNCH / FINISH", ng);

      canvas.fillRoundRect(16, 288, 134, 70, 5, hudCol(COLOR_PANEL, ng));
      canvas.drawRoundRect(
          16, 288, 134, 70, 5,
          hudCol(st.cam.gpsPushOn ? COLOR_EMERALD : COLOR_BORDER, ng));
      canvas.setTextSize(1);
      canvas.setTextColor(
          hudCol(st.cam.hilightOnSync ? COLOR_CYAN : COLOR_GRAY, ng));
      canvas.drawString(st.cam.hilightOnSync ? "CLAP/LAP: ON" : "CLAP/LAP: OFF",
                        22, 298);
      char gpsS[24];
      snprintf(gpsS, sizeof(gpsS), "10Hz GPS:%lu",
               (unsigned long)st.cam.gpsPushPkts);
      canvas.setTextColor(
          hudCol(st.cam.gpsPushOn ? COLOR_EMERALD : COLOR_GRAY, ng));
      canvas.drawString(gpsS, 22, 326);

      canvas.fillRoundRect(156, 288, 134, 70, 5, hudCol(COLOR_PANEL, ng));
      canvas.drawRoundRect(156, 288, 134, 70, 5, hudCol(COLOR_BORDER, ng));
      canvas.setTextColor(hudCol(COLOR_YELLOW, ng));
      canvas.drawString(st.cam.lastCmdLabel, 164, 298);
      canvas.setTextColor(hudCol(COLOR_GRAY, ng));
      canvas.drawString(st.cam.lastCmdHex, 164, 326);
    } else if (st.cam.state == CAM_ADV_INSTA) {
      drawBleActionCard(90, 82, true, COLOR_YELLOW, "ADV: INSTA360 REMOTE",
                        "BROADCASTING 0xCE80 PERIPHERAL", ng);
      drawBleActionCard(182, 82, false, COLOR_CYAN, "ON CAM: BT REMOTE",
                        "PICK 'Insta360 GPS Remote'", ng);
      drawBleActionCard(274, 82, false, COLOR_GRAY, "OR TAP SCAN CAM",
                        "TO DIRECT-LINK ACE PRO (0xBE80)", ng);
    } else if (st.cam.candidateCount > 0) {
      for (int i = 0; i < min((int)st.cam.candidateCount, 6); i++) {
        int y = 76 + i * 46;
        bool focus = (i == st.cam.focusIdx);
        uint16_t rBg = hudCol(focus ? COLOR_AMBER_BG : COLOR_PANEL, ng);
        canvas.fillRoundRect(16, y, 274, 40, 4, rBg);
        canvas.drawRoundRect(16, y, 274, 40, 4,
                             hudCol(focus ? COLOR_YELLOW : COLOR_BORDER, ng));
        const char *pf =
            (st.cam.candidates[i].proto == CAM_INSTA360)
                ? "I360"
                : ((st.cam.candidates[i].proto == CAM_DJI_OSMO)
                       ? "DJI"
                       : ((st.cam.candidates[i].proto == CAM_OPEN_GOPRO)
                              ? "GPRO"
                              : "BLE"));
        char row[40];
        snprintf(row, sizeof(row), "%s %.13s %d", pf, st.cam.candidates[i].name,
                 st.cam.candidates[i].rssi);
        uint16_t fg = hudCol(
            st.cam.candidates[i].isCompat ? COLOR_WHITE : COLOR_GRAY, ng);
        const HudAaFont &rf =
            (hudTextWidth(FONT_UI_MD, row) <= 258) ? FONT_UI_MD : FONT_UI_SUB;
        hudDrawAaText(canvas, rf, row, 24, y + (40 - rf.capHeight) / 2, fg, rBg,
                      0);
      }
    } else {
      drawBleActionCard(90, 74, false, COLOR_YELLOW, "INSTA360 / DJI / GOPRO",
                        "TAP SCAN CAM OR ARM REMOTE", ng);
      drawBleActionCard(176, 74, false, COLOR_CYAN, "0xCE80 / 0xFFF0 / 0xFEA6",
                        "AUTO REC + CLAP/LAP + 10Hz GPS", ng);
    }
    drawBleLogPanel(st.cam.logLines, st.cam.logCount, ng);
    const char *midCam =
        (st.cam.state == CAM_LINKED)
            ? (st.cam.recording ? "STOP REC" : "START REC")
            : ((st.cam.state == CAM_CONNECTING)
                   ? "CONNECTING"
                   : ((st.cam.state == CAM_ADV_INSTA && st.cam.candidateCount == 0)
                          ? "RE-ARM ADV"
                          : ((st.cam.candidateCount > 0) ? "CONNECT CAM"
                                                         : "ARM INSTA360")));
    drawBleFooterBtns("SCAN CAM", COLOR_CYAN, midCam, COLOR_YELLOW, "FORGET",
                      COLOR_RED, ng);
    if (st.cam.failMsg[0])
      failBanner = st.cam.failMsg;
  }

  if (failBanner && failBanner[0]) {
    static const HudAaFont *const fFonts[] = {&FONT_UI_SUB, &FONT_UI_SM};
    const HudAaFont &ff = hudPickFitFont(failBanner, SCREEN_WIDTH - 24, fFonts, 2);
    canvas.setClipRect(12, 424, SCREEN_WIDTH - 24, 24);
    hudDrawAaText(canvas, ff, failBanner, SCREEN_WIDTH / 2,
                  425 + (23 - (int)ff.capHeight) / 2, hudCol(COLOR_RED, ng),
                  COLOR_BG, 1);
    canvas.clearClipRect();
  }
}

static void drawMenuTile(int bx, int by, int w, int h, bool focused,
                         uint16_t focusBrd, uint16_t fillBg, const char *title,
                         const char *val, uint16_t valCol, bool ng) {
  uint16_t bg = hudCol(fillBg, ng);
  canvas.fillRoundRect(bx, by, w, h, 7, bg);
  canvas.drawRoundRect(bx, by, w, h, 7,
                       hudCol(focused ? focusBrd : COLOR_BORDER, ng));
  int titleDy = (h < 56) ? 6 : 9;
  static const HudAaFont *const tFonts[] = {&FONT_UI_SUB, &FONT_UI_SM};
  const HudAaFont &tf = hudPickFitFont(title, w - 22, tFonts, 2);
  static const HudAaFont *const vFonts[] = {&FONT_UI_LG, &FONT_UI_MD,
                                            &FONT_UI_SUB};
  const HudAaFont &vf = hudPickFitFont(val, w - 22, vFonts, 3);
  int valDy = (h < 56) ? (h - vf.capHeight - 6) : (h - vf.capHeight - 10);
  canvas.setClipRect(bx + 4, by + 2, w - 8, h - 4);
  hudDrawAaText(canvas, tf, title, bx + 12, by + titleDy,
                hudCol(COLOR_GRAY, ng), bg, 0);
  hudDrawAaText(canvas, vf, val, bx + 12, by + valDy, hudCol(valCol, ng), bg,
                0);
  canvas.clearClipRect();
}

void renderPaddockMenu(const HUDState &st) {
  canvas.fillScreen(COLOR_BG);
  bool ng = st.nightStageOn;
  // Tabs Header (0..42)
  const char *tabs[3] = {"STAGES", "SETUP", "DEBUG"};
  for (int t = 0; t < 3; t++) {
    bool act = ((int)st.menuTab == t);
    uint16_t tBg = hudCol(act ? COLOR_AMBER : COLOR_PANEL, ng);
    canvas.fillRect(t * 170, 0, 168, 42, tBg);
    hudDrawAaText(canvas, FONT_UI_LG, tabs[t], t * 170 + 84,
                  (42 - FONT_UI_LG.capHeight) / 2,
                  act ? COLOR_BG : hudCol(COLOR_GRAY, ng), tBg, 1);
  }
  uint16_t exBg = hudCol(COLOR_RED, ng);
  canvas.fillRect(512, 0, 88, 42, exBg);
  hudDrawAaText(canvas, FONT_UI_LG, "EXIT", 556,
                (42 - FONT_UI_LG.capHeight) / 2, hudCol(COLOR_WHITE, ng), exBg,
                1);
  canvas.drawFastHLine(0, 43, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));

  if (st.menuTab == TAB_STAGES) {
    // Card 0: Full-Width Configurable FREE STAGE (RALLY / TRACK / DRAG + S/F vs SEP)
    {
      const StageDef fs = hudResolveStage(st, 0);
      const bool sel0 = (st.stageIdx == 0);
      const bool focus0 = (st.menuFocusIdx == 0);
      const uint16_t cBg = hudCol(sel0 ? COLOR_EMERALD_BG : COLOR_PANEL, ng);
      canvas.fillRoundRect(12, 48, 576, 144, 8, cBg);
      canvas.drawRoundRect(
          12, 48, 576, 144, 8,
          hudCol(focus0 ? COLOR_WHITE : (sel0 ? COLOR_EMERALD : COLOR_BORDER), ng));

      const char *card0Title =
          (st.freeStageType == TYPE_TRACK)
              ? "0. FREE TRACK"
              : ((st.freeStageType == TYPE_DASH) ? "0. FREE MODE (DASH)"
                                                 : "0. FREE STAGE");
      hudDrawAaText(canvas, FONT_UI_LG, card0Title, 24, 56,
                    hudCol(sel0 ? COLOR_EMERALD : COLOR_WHITE, ng), cBg, 0);

      // Flag / Gate status pill on top right of Card 0
      const bool hasSt0 = st.customGateValid[0];
      const bool hasFn0 = st.customFinValid[0];
      const char *fTag0 =
          (st.freeStageType == TYPE_DASH)
              ? "DASHBOARD"
              : ((hasSt0 && hasFn0)
                     ? "S+F READY"
                     : (hasSt0 ? (!st.freeGateSeparated ? "S/F LOCKED" : "START LOCKED")
                               : (hasFn0 ? "FINISH ONLY" : "NO GPS FLAGS")));
      uint16_t fBg0 = hudCol((st.freeStageType == TYPE_DASH || (hasSt0 && (hasFn0 || !st.freeGateSeparated)))
                                 ? COLOR_EMERALD_FILL
                                 : ((hasSt0 || hasFn0) ? COLOR_AMBER_BG : COLOR_DARK_GRAY),
                             ng);
      uint16_t fFg0 = hudCol((st.freeStageType == TYPE_DASH || (hasSt0 && (hasFn0 || !st.freeGateSeparated)))
                                 ? COLOR_WHITE
                                 : ((hasSt0 || hasFn0) ? COLOR_AMBER : COLOR_GRAY),
                             ng);
      canvas.fillRoundRect(436, 54, 140, 26, 5, fBg0);
      canvas.drawRoundRect(436, 54, 140, 26, 5, fFg0);
      hudDrawAaText(canvas, FONT_UI_SM, fTag0, 506, 61, fFg0, fBg0, 1);

      const char *fTypeTxt =
          (st.freeStageType == TYPE_TRACK)
              ? "TRACK"
              : ((st.freeStageType == TYPE_DASH)
                     ? "DASH"
                     : ((st.freeStageType == TYPE_DRAG) ? "DRAG" : "STAGE"));
      char fsMeta[72];
      if (st.freeStageType == TYPE_DASH) {
        snprintf(fsMeta, sizeof(fsMeta),
                 "NORMAL DASHBOARD · GEARS + SHIFT LIGHTS + SPEED");
      } else if (st.bestTimeSec[0] > 0.0f) {
        snprintf(fsMeta, sizeof(fsMeta),
                 "MODE: %s · %s · LEN %.2fKM · BEST %.2fs", fTypeTxt,
                 st.freeGateSeparated ? "SEP ST+FIN" : "S/F LOOP", fs.lengthKm,
                 st.bestTimeSec[0]);
      } else {
        snprintf(fsMeta, sizeof(fsMeta),
                 "MODE: %s · %s · LEN %.2fKM · CUSTOM GPS", fTypeTxt,
                 st.freeGateSeparated ? "SEP ST+FIN" : "S/F LOOP", fs.lengthKm);
      }
      hudDrawAaText(canvas, FONT_UI_SM, fsMeta, 24, 92, hudCol(COLOR_GRAY, ng),
                    cBg, 0);

      // 3 interactive sub-buttons inside Card 0 (y=124..176)
      char mBtn[24], gBtn[28];
      snprintf(mBtn, sizeof(mBtn), "MODE: %s", fTypeTxt);
      snprintf(gBtn, sizeof(gBtn), "%s",
               st.freeGateSeparated ? "GATES: SEP ST+FIN" : "GATES: UNIFIED S/F");

      uint16_t mBg = hudCol(COLOR_CYAN_BG, ng);
      canvas.fillRoundRect(22, 124, 180, 52, 6, mBg);
      canvas.drawRoundRect(22, 124, 180, 52, 6, hudCol(COLOR_CYAN, ng));
      hudDrawAaText(canvas, FONT_UI_MD, mBtn, 112, 142,
                    hudCol(COLOR_CYAN, ng), mBg, 1);

      uint16_t gBg = hudCol(COLOR_AMBER_BG, ng);
      canvas.fillRoundRect(210, 124, 210, 52, 6, gBg);
      canvas.drawRoundRect(210, 124, 210, 52, 6, hudCol(COLOR_AMBER, ng));
      static const HudAaFont *const gbFonts[] = {&FONT_UI_MD, &FONT_UI_SM};
      const HudAaFont &gbf = hudPickFitFont(gBtn, 196, gbFonts, 2);
      hudDrawAaText(canvas, gbf, gBtn, 315, 150 - (int)gbf.capHeight / 2,
                    hudCol(COLOR_YELLOW, ng), gBg, 1);

      uint16_t uBg = hudCol(sel0 ? COLOR_EMERALD_FILL : COLOR_DARK_GRAY, ng);
      canvas.fillRoundRect(428, 124, 148, 52, 6, uBg);
      canvas.drawRoundRect(428, 124, 148, 52, 6,
                           hudCol(sel0 ? COLOR_EMERALD_BRIGHT : COLOR_WHITE, ng));
      hudDrawAaText(canvas, FONT_UI_MD, sel0 ? "OPEN HUD >" : "USE FREE >", 502,
                    142, COLOR_WHITE, uBg, 1);
    }

    // Cards 1 & 2: Fixed Real Drag Distances (1/4 MILE & 1/2 MILE)
    for (int i = 1; i < STAGE_COUNT; i++) {
      int bx = 12 + (i - 1) * 294;
      int by = 200;
      bool sel = (st.stageIdx == i);
      bool focus = (st.menuFocusIdx == i);
      uint16_t cBg = hudCol(sel ? COLOR_EMERALD_BG : COLOR_PANEL, ng);
      canvas.fillRoundRect(bx, by, 282, 82, 7, cBg);
      canvas.drawRoundRect(
          bx, by, 282, 82, 7,
          hudCol(focus ? COLOR_WHITE : (sel ? COLOR_EMERALD : COLOR_BORDER),
                 ng));
      static const HudAaFont *const nFonts[] = {&FONT_UI_LG, &FONT_UI_MD};
      const HudAaFont &nf = hudPickFitFont(STAGES[i].name, 256, nFonts, 2);
      hudDrawAaText(canvas, nf, STAGES[i].name, bx + 12, by + 12,
                    hudCol(sel ? COLOR_EMERALD : COLOR_WHITE, ng), cBg, 0);
      char meta[48];
      if (st.bestTimeSec[i] > 0.0f) {
        snprintf(meta, sizeof(meta), "DRAG · %.2f KM · BEST %.2fs",
                 STAGES[i].lengthKm, st.bestTimeSec[i]);
      } else {
        snprintf(meta, sizeof(meta), "DRAG · %.2f KM · REF %.1fs",
                 STAGES[i].lengthKm, STAGES[i].targetSec);
      }
      hudDrawAaText(canvas, FONT_UI_SM, meta, bx + 12, by + 48,
                    hudCol(COLOR_GRAY, ng), cBg, 0);
    }

    // Live GPS Flag Coords & "Go Back To Start" Guidance Strip (y=290..388)
    const uint8_t curIdx = min((uint8_t)(STAGE_COUNT - 1), st.stageIdx);
    const StageDef cs = hudResolveStage(st, curIdx);
    const bool unifiedSf = (curIdx == 0) ? !st.freeGateSeparated : (cs.type == TYPE_TRACK);
    const bool hasSt = st.customGateValid[curIdx];
    const bool hasFn = st.customFinValid[curIdx];

    canvas.drawFastHLine(12, 290, 576, hudCol(COLOR_BORDER, ng));
    char gateInfo[80];
    if (curIdx != 0 && cs.type == TYPE_DRAG) {
      snprintf(gateInfo, sizeof(gateInfo), "%s · ODOMETER TREE (%s)", cs.name,
               st.drag.treeType == TREE_PRO ? "PRO 0.4s" : "SPT 0.5s");
    } else if (hasSt && hasFn && !unifiedSf) {
      snprintf(gateInfo, sizeof(gateInfo), "ST %.4f,%.4f · FN %.4f,%.4f",
               st.customLat[curIdx], st.customLon[curIdx],
               st.customFinLat[curIdx], st.customFinLon[curIdx]);
    } else if (hasSt) {
      snprintf(gateInfo, sizeof(gateInfo), "%s %.4f,%.4f",
               unifiedSf ? "S/F LOOP GATE:" : "START FLAG:",
               st.customLat[curIdx], st.customLon[curIdx]);
    } else if (hasFn) {
      snprintf(gateInfo, sizeof(gateInfo), "FINISH FLAG: %.4f,%.4f (NEED START)",
               st.customFinLat[curIdx], st.customFinLon[curIdx]);
    } else {
      snprintf(gateInfo, sizeof(gateInfo),
               "FREE STAGE · DRIVE & TAP SET START / FINISH OR LOCK S/F");
    }
    hudDrawAaText(canvas, FONT_UI_SM, gateInfo, 14, 300,
                  hudCol((hasSt || hasFn) ? COLOR_WHITE : COLOR_GRAY, ng),
                  COLOR_BG, 0);

    // Row 2: Live Distance Back To Start / Ready Indicator
    char guideInfo[80];
    uint16_t guideCol = COLOR_GRAY;
    if (curIdx != 0 && cs.type == TYPE_DRAG) {
      snprintf(guideInfo, sizeof(guideInfo),
               "AUTO LAUNCH TIMER ON ODOMETER · STAGE TREE WHEN READY");
    } else if (hasSt && (st.gpsFixOk || st.demoSimOn)) {
      float dStM = hudGpsDistMeters(st.gpsLat, st.gpsLon, st.customLat[curIdx],
                                    st.customLon[curIdx]);
      if (dStM <= 25.0f) {
        snprintf(guideInfo, sizeof(guideInfo),
                 "AT START LINE (%.0fm) · READY TO LAUNCH!", dStM);
        guideCol = COLOR_EMERALD;
      } else {
        snprintf(guideInfo, sizeof(guideInfo),
                 "GO BACK TO START: %.0fm AWAY · CURRENTLY %uSV", dStM,
                 (unsigned)st.sats);
        guideCol = COLOR_AMBER;
      }
    } else if (hasSt) {
      snprintf(guideInfo, sizeof(guideInfo),
               "START SAVED · WAIT FOR GPS FIX (%uSV) TO MEASURE RETURN",
               (unsigned)st.sats);
      guideCol = COLOR_AMBER;
    } else if (st.gpsFixOk) {
      snprintf(guideInfo, sizeof(guideInfo),
               "GNSS 3D READY (%uSV) · STAND AT START OR FINISH & LOCK",
               (unsigned)st.sats);
      guideCol = COLOR_CYAN;
    } else {
      snprintf(guideInfo, sizeof(guideInfo),
               "NO GNSS FIX (%uSV) · WAIT OUTSIDE OR ENABLE SIM IN DEBUG",
               (unsigned)st.sats);
    }
    hudDrawAaText(canvas, FONT_UI_MD, guideInfo, 14, 330, hudCol(guideCol, ng),
                  COLOR_BG, 0);

    if (curIdx == 0) {
      hudDrawAaText(canvas, FONT_UI_SM,
                    "WORKFLOW: PICK MODE + GATES -> SET GPS POINTS -> GO TO START -> RUN",
                    14, 364, hudCol(COLOR_MUTED, ng), COLOR_BG, 0);
    }

    const char *b0 = (cs.type == TYPE_TRACK)
                         ? "F1 5 LIGHTS"
                         : ((cs.type == TYPE_DRAG) ? "STAGE TREE" : "WRC 5s START");
    uint16_t c0 = hudCol((cs.type == TYPE_TRACK)
                             ? COLOR_RED
                             : ((cs.type == TYPE_DRAG) ? COLOR_EMERALD : COLOR_AMBER),
                         ng);
    const char *b1 = (curIdx != 0)
                         ? (st.drag.treeType == TREE_PRO ? "TREE: PRO" : "TREE: SPT")
                         : (unifiedSf ? (hasSt ? "CLR S/F*" : "LOCK S/F")
                                      : (hasSt ? "CLR START*" : "SET START"));
    uint16_t c1 = hudCol(
        (curIdx != 0) ? COLOR_YELLOW : (hasSt ? COLOR_AMBER : COLOR_EMERALD),
        ng);
    const char *b2 = (curIdx != 0)
                         ? "DRAG VIEW >>"
                         : (hasFn ? "CLR FINISH*"
                                  : (unifiedSf ? "SEP FINISH" : "SET FINISH"));
    uint16_t c2 = hudCol(hasFn ? COLOR_AMBER : COLOR_CYAN, ng);

    const char *lbls[3] = {b0, b1, b2};
    const uint16_t bCols[3] = {c0, c1, c2};
    const int xs[3] = {12, 206, 400};
    const int ws[3] = {184, 184, 188};
    for (int b = 0; b < 3; b++) {
      canvas.fillRoundRect(xs[b], 396, ws[b], 46, 6, bCols[b]);
      static const HudAaFont *const bfList[] = {&FONT_UI_MD, &FONT_UI_SUB};
      const HudAaFont &bf = hudPickFitFont(lbls[b], ws[b] - 12, bfList, 2);
      hudDrawAaText(canvas, bf, lbls[b], xs[b] + ws[b] / 2,
                    396 + (46 - (int)bf.capHeight) / 2, COLOR_BG, bCols[b], 1);
    }
  } else if (st.menuTab == TAB_SETUP) {
    const char *audioLbls[] = {"ALL ON", "MUTED", "BEEP ONLY", "VOICE ONLY"};
    const char *scrLbls[] = {"100% MAX", "75% MED", "45% LOW"};
    const char *ledLbls[] = {"100% MAX", "60% MED", "30% LOW"};
    const uint8_t eIdx = min((uint8_t)(EV_PRESET_COUNT - 1), st.evPresetIdx);
    const char *titles[10] = {
        "1. DATA SOURCE",     st.evMode ? "2. EV PROFILE" : "2. REDLINE RPM",
        "3. POWERTRAIN / EV", "4. SIDE TOWERS LED",
        "5. DELTA BAR MODE",  "6. SCREEN BRIGHT",
        "7. LED BRIGHT",      "8. UNITS",
        "9. AUDIO / MUTE",    "0. NIGHT STAGE"};
    char vals[10][28];
    snprintf(vals[0], 28, "%s",
             st.dataSource == SRC_OBD_GPS ? "BLE OBD+GPS" : "GPS ONLY");
    if (st.evMode) {
      snprintf(vals[1], 28, "%s (%uKW)", EV_VEHICLE_PRESETS[eIdx].id,
               (unsigned)st.evMaxDriveKw);
    } else {
      snprintf(vals[1], 28, "%u RPM", st.redlineRpm);
    }
    if (st.evMode) {
      snprintf(vals[2], 28, "%s",
               st.evTelemetrySource == EV_SRC_OBD_HV_CAN ? "EV HV CAN"
                                                         : "EV UNIV IMU");
    } else {
      snprintf(vals[2], 28, "%s",
               st.shiftLightsOn ? "ICE STROBE" : "ICE NO SHF");
    }
    if (st.evMode) {
      snprintf(vals[3], 28, "%s",
               st.evSideLedStyle == EV_TOWERS_OPPOSE ? "EV OPPOSE"
                                                     : "EV STACKED");
    } else {
      snprintf(vals[3], 28, "%s",
               st.sideLedMode == SIDE_RPM_LADDER ? "RPM LADDER" : "G-BARS");
    }
    snprintf(vals[4], 28, "%s",
             st.deltaLedMode == DELTA_LEFT ? "LEFT -> RIGHT" : "SIDES (L/R)");
    snprintf(vals[5], 28, "%s", scrLbls[min((int)st.scrBrightIdx, 2)]);
    snprintf(vals[6], 28, "%s", ledLbls[min((int)st.ledBrightIdx, 2)]);
    snprintf(vals[7], 28, "%s",
             st.unitsImperial ? "IMPERIAL (MPH)" : "METRIC (KM/H)");
    snprintf(vals[8], 28, "%s", audioLbls[min((int)st.audioMode, 3)]);
    snprintf(vals[9], 28, "%s",
             st.nightStageOn ? "AMBER NIGHT ON" : "DAY RGB COLOR");

    for (int i = 0; i < 10; i++) {
      int row = i / 2, col = i % 2;
      bool focus = (st.menuFocusIdx == i);
      uint16_t fillBg = focus ? COLOR_CYAN_BG : COLOR_PANEL;
      uint16_t valCol = ((i == 2 && st.evMode)
                             ? COLOR_MINT
                             : ((i == 9 && st.nightStageOn)
                                    ? COLOR_AMBER
                                    : ((i == 8 && st.audioMode == AUDIO_MUTED)
                                           ? COLOR_AMBER
                                           : COLOR_WHITE)));
      drawMenuTile(10 + col * 294, 48 + row * 56, 286, 51, focus, COLOR_CYAN,
                   fillBg, titles[i], vals[i], valCol, ng);
    }

    // Row 5 (full width): Speaker volume control with [-], filled touch bar,
    // [+]
    const bool volFocus = (st.menuFocusIdx == SETUP_IDX_VOLUME);
    const uint8_t volPct = min((uint8_t)100, st.audioVolumePct);
    const uint16_t volCol =
        (volPct == 0)
            ? COLOR_RED
            : ((st.audioMode == AUDIO_MUTED) ? COLOR_AMBER : COLOR_EMERALD);
    char volTxt[16];
    if (volPct == 0)
      snprintf(volTxt, sizeof(volTxt), "0%% SILENT");
    else if (st.audioMode == AUDIO_MUTED)
      snprintf(volTxt, sizeof(volTxt), "%u%% MUTED", (unsigned)volPct);
    else
      snprintf(volTxt, sizeof(volTxt), "%u%%", (unsigned)volPct);

    uint16_t vBoxBg = hudCol(volFocus ? COLOR_CYAN_BG : COLOR_PANEL, ng);
    canvas.fillRoundRect(10, 328, 580, 51, 7, vBoxBg);
    canvas.drawRoundRect(10, 328, 580, 51, 7,
                         hudCol(volFocus ? COLOR_CYAN : COLOR_BORDER, ng));
    hudDrawAaText(canvas, FONT_UI_SUB, "A. SPEAKER VOLUME", 22, 334,
                  hudCol(COLOR_GRAY, ng), vBoxBg, 0);
    hudDrawAaText(canvas, FONT_UI_LG, volTxt, 22, 351, hudCol(volCol, ng),
                  vBoxBg, 0);

    uint16_t ctlBrd = hudCol(volFocus ? COLOR_CYAN : COLOR_BORDER, ng);
    canvas.fillRoundRect(272, 336, 48, 35, 5, hudCol(COLOR_BG, ng));
    canvas.drawRoundRect(272, 336, 48, 35, 5, ctlBrd);
    hudDrawAaText(canvas, FONT_UI_XL, "-", 296,
                  336 + (35 - FONT_UI_XL.capHeight) / 2 - 2,
                  hudCol(COLOR_WHITE, ng), COLOR_BG, 1);

    canvas.fillRoundRect(330, 345, 192, 17, 5, hudCol(COLOR_BG, ng));
    canvas.drawRoundRect(330, 345, 192, 17, 5, ctlBrd);
    int fillW = (int)lroundf((188.0f * volPct) / 100.0f);
    if (fillW > 0)
      canvas.fillRoundRect(332, 347, fillW, 13, 3, hudCol(volCol, ng));
    int knobX = constrain(332 + fillW - 3, 331, 515);
    canvas.fillRoundRect(knobX, 343, 5, 21, 2, hudCol(COLOR_WHITE, ng));

    canvas.fillRoundRect(532, 336, 48, 35, 5, hudCol(COLOR_BG, ng));
    canvas.drawRoundRect(532, 336, 48, 35, 5, ctlBrd);
    hudDrawAaText(canvas, FONT_UI_XL, "+", 556,
                  336 + (35 - FONT_UI_XL.capHeight) / 2,
                  hudCol(COLOR_WHITE, ng), COLOR_BG, 1);

    // Row 6: BLE Options & Power Off HUD
    drawMenuTile(
        10, 384, 286, 51, st.menuFocusIdx == SETUP_IDX_BLE, COLOR_CYAN,
        (st.menuFocusIdx == SETUP_IDX_BLE ? COLOR_CYAN_BG : COLOR_PANEL),
        "B. BLE OPTIONS >>", "OBD / PHONE / CAM", COLOR_CYAN, ng);
    drawMenuTile(304, 384, 286, 51, st.menuFocusIdx == SETUP_IDX_SLEEP,
                 COLOR_RED, s_sleepConfirmArmed ? COLOR_RED : COLOR_RED_BG,
                 s_sleepConfirmArmed ? "C. CONFIRM SLEEP?" : "C. POWER OFF HUD",
                 s_sleepConfirmArmed ? "TAP AGAIN NOW" : "2x TAP OR BTN3 HOLD",
                 s_sleepConfirmArmed ? COLOR_WHITE : COLOR_RED, ng);
  } else {
    const char *simNames[5] = {"NORM (OK)", "COLD LMT", "WARN LMT", "CRIT+DTC",
                               "TIRE/BRK"};
    const uint8_t sIdx = min((uint8_t)4, (uint8_t)st.vehSimPreset);
    const char *aidStr =
        st.chassisAidDemoOn
            ? "AUTO CYCLE"
            : ((st.manualAbs && st.manualEsc && st.manualTc)
                   ? "ALL 3 FLASH"
                   : (st.manualAbs
                          ? "ABS FLASH"
                          : (st.manualEsc
                                 ? "ESC FLASH"
                                 : (st.manualTc ? "TC FLASH" : "AUTO ONLY"))));
    const StageDef dbgSt = hudResolveStage(st);
    const char *titles[14] = {
        "1. DEMO PHYSICS",     "2. ZERO BMI088 IMU",   "3. DEBUG OVERLAY",
        "4. BLE HUB >>",       "5. DRAG TREE / STINT", "6. FAULT / DTC SIM",
        "7. ABS/ESC/TC TEST",  "8. CLEAR DTCS / FLT",  "9. AUDIO + DANGER",
        "0. 150m BRK / SHIFT", "A. LED HW STROBE",     "B. SY6970 / PMU",
        "C. TOUCH CALIBRATE",  "D. RESET TOUCH CAL"};
    char vals[14][32];
    snprintf(vals[0], 32, "%s",
             st.demoSimOn ? "ON (BENCH SIM)" : "OFF (SENSORS)");
    snprintf(vals[1], 32, "CALIBRATE G = 0");
    snprintf(vals[2], 32, "%s", st.debugHud ? "ON (HUD BAR)" : "OFF (TAP:ON)");
    snprintf(vals[3], 32, "OBD / PHONE / CAM");
    if (dbgSt.type == TYPE_DRAG) {
      snprintf(vals[4], 32, "TREE: %s",
               st.drag.treeType == TREE_PRO ? "PRO (0.4s)" : "SPORTSMAN");
    } else {
      snprintf(vals[4], 32, "STINT: %s",
               st.track.stint == STINT_COOL ? "COOL LAP" : "HOT LAP");
    }
    snprintf(vals[5], 32, "%s", simNames[sIdx]);
    snprintf(vals[6], 32, "%s", aidStr);
    snprintf(vals[7], 32, "DTC:%u F:%u/%u/%u", (unsigned)st.dtcCount,
             st.wdtResetCount, st.brownoutCount, st.pmicFaultCount);
    snprintf(vals[8], 32, "TEST VOICE + TONE");
    snprintf(vals[9], 32,
             dbgSt.type == TYPE_TRACK ? "150m BRAKE ZONE"
                                      : "SHIFT LIGHT SWEEP");
    snprintf(vals[10], 32, "4s 23-LED GAMMA");
    snprintf(vals[11], 32, "%s",
             (st.vbusPresent && !st.battPresent)
                 ? "NO BATT (REPROBE)"
                 : (st.isCharging ? "CHG OK (REPROBE)" : "BATT OK (REPROBE)"));
    if (s_touchCal.valid) {
      snprintf(vals[12], 32, "CAL [%d..%d]", s_touchCal.xMin, s_touchCal.xMax);
    } else {
      snprintf(vals[12], 32, "DEFAULT (TAP TO CAL)");
    }
    if (s_lastRawTouchX >= 0) {
      snprintf(vals[13], 32, "RAW:%d,%d", s_lastRawTouchX, s_lastRawTouchY);
    } else {
      snprintf(vals[13], 32, s_touchCal.valid ? "RESTORE 600x450" : "FACTORY 600x450");
    }

    for (int i = 0; i < 14; i++) {
      int row = i / 2, col = i % 2;
      bool focus = (st.menuFocusIdx == i);
      uint16_t valCol =
          (i == 2 && st.debugHud)
              ? COLOR_CYAN
              : ((i == 5 && st.vehSimPreset != VEH_SIM_NORM)
                     ? (st.vehSimPreset == VEH_SIM_WARN
                            ? COLOR_AMBER
                            : (st.vehSimPreset == VEH_SIM_COLD ? COLOR_CYAN
                                                               : COLOR_RED))
                     : ((i == 6 && (st.manualAbs || st.manualEsc || st.manualTc ||
                                    st.chassisAidDemoOn))
                            ? COLOR_CYAN
                            : ((i == 7 && (st.dtcCount > 0 || st.wdtResetCount ||
                                           st.brownoutCount || st.panicResetCount ||
                                           st.pmicFaultCount))
                                   ? COLOR_RED
                                   : ((i == 11)
                                          ? ((st.vbusPresent && !st.battPresent)
                                                 ? COLOR_AMBER
                                                 : COLOR_EMERALD)
                                          : ((i == 12 && s_touchCal.valid)
                                                 ? COLOR_EMERALD
                                                 : COLOR_WHITE)))));
      drawMenuTile(10 + col * 294, 48 + row * 56, 286, 51, focus, COLOR_AMBER,
                   focus ? COLOR_AMBER_BG : COLOR_PANEL, titles[i], vals[i],
                   valCol, ng);
    }
  }
}

struct HudDisplayNote {
  char grade[12];
  char dir[10];
  char sev[8];
  char mod[64];
  char nextText[36];
  bool hasRecceNotes;
  float distToNext;
};

static HudDisplayNote resolveActiveHudNote(const StageDef &st,
                                           const HUDState &hs) {
  HudDisplayNote out = {};
  uint16_t recceCnt =
      (st.type == TYPE_RALLY) ? RecceEngine::instance().getNoteCount() : 0;
  const RecceNote *rnotes =
      (recceCnt > 0) ? RecceEngine::instance().getNotes() : nullptr;
  if (recceCnt > 0 && rnotes) {
    uint16_t idx =
        (uint16_t)constrain((int)hs.activePacenoteIdx, 0, (int)recceCnt - 1);
    const RecceNote &rn = rnotes[idx];
    auto fmtRecceGrade = [](const RecceNote &note, char *dst, size_t dstSz) {
      if (strcmp(note.dir, "HP_L") == 0)
        strncpy(dst, "HP L", dstSz - 1);
      else if (strcmp(note.dir, "HP_R") == 0)
        strncpy(dst, "HP R", dstSz - 1);
      else if (strcmp(note.dir, "CHICANE") == 0)
        strncpy(dst, "CHIC", dstSz - 1);
      else if (strcmp(note.dir, "FEAT") == 0)
        strncpy(dst, "NOTE", dstSz - 1);
      else
        snprintf(dst, dstSz, "%u%s", note.grade, note.dir);
      dst[dstSz - 1] = '\0';
    };
    fmtRecceGrade(rn, out.grade, sizeof(out.grade));
    strncpy(out.dir, strcmp(rn.dir, "FEAT") == 0 ? "CREST" : rn.dir,
            sizeof(out.dir) - 1);
    strncpy(out.sev, rn.sev[0] ? rn.sev : "AMBER", sizeof(out.sev) - 1);
    strncpy(out.mod, rn.mods[0] ? rn.mods : out.dir, sizeof(out.mod) - 1);
    for (size_t k = 0; out.mod[k]; k++) {
      if (out.mod[k] == '|')
        out.mod[k] = ' ';
    }
    out.hasRecceNotes = true;
    if (idx + 1 < recceCnt) {
      const RecceNote &nxt = rnotes[idx + 1];
      char nxtGrade[12] = "";
      fmtRecceGrade(nxt, nxtGrade, sizeof(nxtGrade));
      if (nxt.mods[0]) {
        snprintf(out.nextText, sizeof(out.nextText), "%.11s %.23s", nxtGrade,
                 nxt.mods);
        for (size_t k = 0; out.nextText[k]; k++) {
          if (out.nextText[k] == '|')
            out.nextText[k] = ' ';
        }
      } else {
        snprintf(out.nextText, sizeof(out.nextText), "%.35s", nxtGrade);
      }
    } else {
      strncpy(out.nextText, "FINISH", sizeof(out.nextText) - 1);
      out.nextText[sizeof(out.nextText) - 1] = '\0';
    }
    uint32_t nextD = (idx + 1 < recceCnt) ? rnotes[idx + 1].distM
                                          : (uint32_t)(st.lengthKm * 1000.0f);
    out.distToNext = (float)max((int32_t)0, (int32_t)nextD - (int32_t)rn.distM);
    return out;
  }
  if (st.id == 0) {
    strncpy(out.grade, "FREE", sizeof(out.grade) - 1);
    strncpy(out.dir, "CREST", sizeof(out.dir) - 1);
    strncpy(out.sev, "GREEN", sizeof(out.sev) - 1);
    const bool hasSt = hs.customGateValid[0];
    const bool hasFn = hs.customFinValid[0];
    if (hasSt && (hs.gpsFixOk || hs.demoSimOn) && hs.runState == STATE_IDLE) {
      float dSt = hudGpsDistMeters(hs.gpsLat, hs.gpsLon, hs.customLat[0],
                                   hs.customLon[0]);
      if (dSt <= 25.0f) {
        snprintf(out.mod, sizeof(out.mod), "AT STARTLINE . READY");
      } else {
        snprintf(out.mod, sizeof(out.mod), "GO TO START (%.0fm)", dSt);
      }
      out.distToNext = dSt;
    } else if (hs.runState == STATE_RUNNING && hs.freeGateSeparated && hasFn &&
               (hs.gpsFixOk || hs.demoSimOn)) {
      float dFn = hudGpsDistMeters(hs.gpsLat, hs.gpsLon, hs.customFinLat[0],
                                   hs.customFinLon[0]);
      snprintf(out.mod, sizeof(out.mod), "TO FINISH FLAG");
      out.distToNext = dFn;
    } else if (hasSt && !hs.freeGateSeparated) {
      snprintf(out.mod, sizeof(out.mod), "FREE S/F LOOP");
      out.distToNext = 0.0f;
    } else {
      snprintf(out.mod, sizeof(out.mod),
               hs.freeGateSeparated ? "FREE RALLY (SET FLAGS)" : "FREE RALLY");
      out.distToNext = 0.0f;
    }
    return out;
  }
  uint8_t safeIdx =
      (uint8_t)constrain((int)hs.activePacenoteIdx, 0, PACENOTE_COUNT - 1);
  const Pacenote &pn = PACENOTES[safeIdx];
  strncpy(out.grade, pn.grade, sizeof(out.grade) - 1);
  strncpy(out.dir, pn.dir, sizeof(out.dir) - 1);
  strncpy(out.sev, pn.sev, sizeof(out.sev) - 1);
  strncpy(out.mod, pn.mod, sizeof(out.mod) - 1);
  out.distToNext = pn.distToNext;
  return out;
}

static void resolveHoldPreview(const HUDState &hs, const char *&outTitle,
                               uint16_t &outAccent) {
  outTitle = nullptr;
  outAccent = COLOR_CYAN;
  if (hs.activeHoldBtn < 0 || hs.activeHoldBtn > 2)
    return;
  if (hs.ignSleepActive) {
    outTitle = "CANCEL AUTO-SLEEP";
    outAccent = COLOR_CYAN;
    return;
  }
  if (!hs.faultBannerDismissed) {
    outTitle = "DISMISS RESET WARN";
    outAccent = COLOR_CYAN;
    return;
  }
  if (hs.menuOpen) {
    if (hs.activeHoldBtn == 0) {
      outTitle = "PREV MENU ITEM";
      outAccent = COLOR_EMERALD;
    } else if (hs.activeHoldBtn == 1) {
      if (hs.menuTab == TAB_STAGES) {
        outTitle = "LOAD SELECTED STAGE";
        outAccent = COLOR_AMBER;
      } else if (hs.menuTab == TAB_SETUP &&
                 hs.menuFocusIdx == SETUP_IDX_SLEEP) {
        outTitle = "POWER OFF HUD (SLEEP)";
        outAccent = COLOR_RED;
      } else if (hs.menuTab == TAB_SETUP &&
                 hs.menuFocusIdx == SETUP_IDX_VOLUME) {
        outTitle = "CYCLE VOLUME PRESET";
        outAccent = COLOR_CYAN;
      } else if (hs.menuTab == TAB_SETUP) {
        outTitle = "APPLY SETTING";
        outAccent = COLOR_AMBER;
      } else {
        outTitle = "RUN DEBUG ACTION";
        outAccent = COLOR_AMBER;
      }
    } else {
      outTitle = "CLOSE MENU TO HUD";
      outAccent = COLOR_CYAN;
    }
    return;
  }
  const StageDef st = hudResolveStage(hs);
  if (hs.activeHoldBtn == 0) {
    if (st.type == TYPE_DRAG) {
      outTitle = "RECCE N/A IN DRAG";
      outAccent = COLOR_AMBER;
    } else {
      outTitle = "OPEN RECCE MODE";
      outAccent = COLOR_EMERALD;
    }
  } else if (hs.activeHoldBtn == 1) {
    if (hs.runState == STATE_RUNNING) {
      outTitle = "STOP / RESET RUN";
      outAccent = COLOR_RED;
    } else if (st.type == TYPE_DRAG)
      outTitle = (hs.drag.treeType == TREE_PRO) ? "ARM PRO DRAG TREE"
                                                : "ARM SPT DRAG TREE";
    else if (st.type == TYPE_TRACK)
      outTitle = "ARM F1 5-LIGHTS START";
    else
      outTitle = "ARM WRC 5s COUNTDOWN";
    if (hs.runState != STATE_RUNNING) outAccent = COLOR_AMBER;
  } else {
    outTitle = "ENTER DEEP SLEEP";
    outAccent = COLOR_RED;
  }
}

static void drawHoldPreviewOverlay(const HUDState &hs) {
  if (hs.activeHoldBtn < 0 || hs.activeHoldBtn > 2)
    return;
  const char *title = nullptr;
  uint16_t accent = COLOR_CYAN;
  resolveHoldPreview(hs, title, accent);
  if (!title || !title[0])
    return;

  const bool ng = hs.nightStageOn;
  const uint16_t brdCol = hudCol(accent, ng);
  const int boxX = 48;
  const int boxW = SCREEN_WIDTH - 96;
  const int boxH = 56;
  const int boxY = SCREEN_HEIGHT - 18 - boxH;

  canvas.fillRoundRect(boxX, boxY, boxW, boxH, 9, hudCol(COLOR_PANEL, ng));
  canvas.drawRoundRect(boxX, boxY, boxW, boxH, 9, brdCol);
  canvas.drawRoundRect(boxX + 1, boxY + 1, boxW - 2, boxH - 2, 8, brdCol);

  const HudAaFont &hFont = (strlen(title) <= 22) ? FONT_UI_MD : FONT_UI_SM;
  hudDrawAaText(canvas, hFont, title, SCREEN_WIDTH / 2, boxY + 13,
                hudCol(COLOR_WHITE, ng), hudCol(COLOR_PANEL, ng), 1);

  const int barX = boxX + 14;
  const int barY = boxY + boxH - 10;
  const int barW = boxW - 28;
  const int barH = 4;
  canvas.fillRoundRect(barX, barY, barW, barH, 2, hudCol(COLOR_DARK_GRAY, ng));
  const float pct = (hs.activeHoldTargetMs > 0)
                        ? constrain((float)hs.activeHoldElapsedMs /
                                        (float)hs.activeHoldTargetMs,
                                    0.0f, 1.0f)
                        : 0.0f;
  const int fillW = (int)roundf((float)barW * pct);
  if (fillW >= 3) {
    canvas.fillRoundRect(barX, barY, fillW, barH, 2, brdCol);
  }
}

static void renderView4CarVitals(const HUDState &hs,
                                 const VehicleSensorAlert *alerts,
                                 uint8_t alertCount) {
  const bool ng = hs.nightStageOn;
  const bool imp = hs.unitsImperial;
  const char *tu = tempUnitStr(imp);
  const bool simOrPreset = hs.demoSimOn || (hs.vehSimPreset != VEH_SIM_NORM);
  const bool obdLive = isObdActiveState(hs) || simOrPreset;

  canvas.fillScreen(COLOR_BG);

  // Header Bar (y=0..44) matching HTML #dView-4
  canvas.fillRect(0, 0, SCREEN_WIDTH, 44, hudCol(COLOR_PANEL, ng));
  canvas.drawFastHLine(0, 44, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));
  hudDrawAaText(canvas, FONT_UI_LG,
                hs.evMode ? "EV POWERTRAIN · BMS" : "CAR SENSORS · OBD-II", 14,
                10, hudCol(hs.evMode ? COLOR_SKY : COLOR_CYAN, ng),
                hudCol(COLOR_PANEL, ng), 0);

  int hdrRx = 588;
  hdrRx = drawHudStatusBadges(hdrRx, 11, hs);

  if (alertCount > 0) {
    const VehicleSensorAlert &top = alerts[0];
    uint16_t hBg = (top.level == ALERT_CRIT)
                       ? COLOR_RED
                       : ((top.level == ALERT_WARN) ? COLOR_AMBER : COLOR_CYAN);
    uint16_t hFg = (top.level == ALERT_CRIT) ? COLOR_WHITE : COLOR_BG;
    char hTxt[32];
    if (alertCount > 1)
      snprintf(hTxt, sizeof(hTxt), "! %s +%u", top.shortTxt,
               (unsigned)(alertCount - 1));
    else
      snprintf(hTxt, sizeof(hTxt), "! %s", top.shortTxt);
    drawStatusPill(hdrRx, 11, hTxt, hBg, COLOR_WHITE, hFg, 118, ng);
  } else if (obdLive) {
    drawStatusPill(hdrRx, 11, "NOMINAL · OK", COLOR_EMERALD_BG, COLOR_EMERALD,
                   COLOR_EMERALD, 112, ng);
  } else {
    drawStatusPill(
        hdrRx, 11, HUD_TESTING_DISABLE_ERRORS ? "BENCH READY" : "NO ECU LINK",
        HUD_TESTING_DISABLE_ERRORS ? COLOR_EMERALD_BG : COLOR_PANEL,
        HUD_TESTING_DISABLE_ERRORS ? COLOR_EMERALD : COLOR_BORDER,
        HUD_TESTING_DISABLE_ERRORS ? COLOR_EMERALD : COLOR_GRAY, 110, ng);
  }

  char buf[64], valBuf[28];

  // Helper lambda to draw sleek HTML-style bordered card
  auto drawV4Card = [&](int x, int y, int w, int h, const char *lbl,
                        uint16_t lblCol, const char *tag, uint16_t tagBg,
                        uint16_t tagBrd, uint16_t tagFg) {
    uint16_t bg = hudCol(COLOR_PANEL, ng);
    canvas.fillRoundRect(x, y, w, h, 8, bg);
    canvas.drawRoundRect(x, y, w, h, 8, hudCol(COLOR_BORDER, ng));
    hudDrawAaText(canvas, FONT_UI_SUB, lbl, x + 12, y + 10,
                  hudCol(lblCol, ng), bg, 0);
    if (tag && tag[0]) {
      drawStatusPill(x + w - 10, y + 7, tag, tagBg, tagBrd, tagFg, 56, ng);
    }
  };

  const uint16_t cardBg = hudCol(COLOR_PANEL, ng);
  const int cardW = 285, cardH = 152;
  const int col1X = 10, col2X = 305;
  const int row1Y = 52, row2Y = 212;

  static const HudAaFont *const v4BigFonts[] = {&FONT_NUM_MD, &FONT_NUM_SM};
  auto drawV4Big = [&](int x, int y, const char *txt, uint16_t col) {
    const HudAaFont &bf = hudPickFitFont(txt, cardW - 24, v4BigFonts, 2);
    hudDrawAaText(canvas, bf, txt, x + 12,
                  y + 32 + (58 - bf.capHeight) / 2, hudCol(col, ng), cardBg,
                  0);
  };

  // ------------------------------------------------------------------------
  // CARD TL: EV POWERTRAIN / ENGINE VITALS
  // ------------------------------------------------------------------------
  drawV4Card(
      col1X, row1Y, cardW, cardH, hs.evMode ? "EV POWERTRAIN" : "ENGINE VITALS",
      hs.evMode ? COLOR_SKY : COLOR_CYAN,
      hs.evMode
          ? (hs.evTelemetrySource == EV_SRC_OBD_HV_CAN ? "HV CAN" : "UNIV")
          : (obdLive ? "LIVE" : "WAIT"),
      COLOR_PANEL_ALT, COLOR_BORDER, COLOR_GRAY);

  auto drawKvRow = [&](int x, int y, const char *k, const char *v,
                       uint16_t vCol) {
    const HudAaFont &kf = (hudTextWidth(FONT_UI_SUB, k) <= 122) ? FONT_UI_SUB
                                                                : FONT_UI_SM;
    hudDrawAaText(canvas, kf, k, x + 12, y, hudCol(COLOR_GRAY, ng), cardBg, 0);
    int kEndX = x + 12 + hudTextWidth(kf, k) + 8;
    int maxVW = (x + cardW - 12) - kEndX;
    static const HudAaFont *const vFonts[] = {&FONT_UI_MD, &FONT_UI_SUB,
                                              &FONT_UI_SM};
    const HudAaFont &vf = hudPickFitFont(v, max(40, maxVW), vFonts, 3);
    canvas.setClipRect(kEndX, y - 4, max(1, (x + cardW - 10) - kEndX), 26);
    hudDrawAaText(canvas, vf, v, x + cardW - 12, y - 2, hudCol(vCol, ng),
                  cardBg, 2);
    canvas.clearClipRect();
  };

  if (hs.evMode) {
    const bool hasFullBms = (hs.evTelemetrySource == EV_SRC_OBD_HV_CAN) &&
                            obdLive && ((hs.sensorValidMask & VALID_EV_BMS) != 0);
    const bool hasSoc =
        (hs.evTelemetrySource == EV_SRC_OBD_HV_CAN) && obdLive &&
        ((hs.sensorValidMask & (VALID_EV_BMS | VALID_EV_SOC)) != 0);
    if (hasSoc) {
      int socR = (int)lroundf(hs.evSocPct);
      uint16_t col = (socR <= 10) ? COLOR_RED
                                  : ((socR <= 18 || socR > 88) ? COLOR_AMBER
                                                               : COLOR_EMERALD);
      snprintf(valBuf, sizeof(valBuf), "%d%%", socR);
      drawV4Big(col1X, row1Y, valBuf, col);
      if (hasFullBms) {
        snprintf(valBuf, sizeof(valBuf), "%d/%d%s",
                 fmtTempVal(hs.evInvTempC, imp), fmtTempVal(hs.evMotTempC, imp),
                 tu);
        drawKvRow(col1X, row1Y + 95, "INV / MOT", valBuf,
                  (hs.evInvTempC >= 110 || hs.evMotTempC >= 118) ? COLOR_RED
                                                                 : COLOR_WHITE);
        snprintf(valBuf, sizeof(valBuf), "%d%s %umV",
                 fmtTempVal(hs.evCellTempC, imp), tu,
                 (unsigned)hs.evCellDeltaMv);
        drawKvRow(col1X, row1Y + 123, "PACK / dV", valBuf,
                  (hs.evCellTempC >= 52 || hs.evCellDeltaMv >= 120)
                      ? COLOR_RED
                      : COLOR_WHITE);
      } else {
        drawKvRow(col1X, row1Y + 95, "INV / MOT", "-- / --", COLOR_GRAY);
        drawKvRow(col1X, row1Y + 123, "PACK / dV", "SOC ONLY", COLOR_CYAN);
      }
    } else {
      drawV4Big(col1X, row1Y, "--%", COLOR_GRAY);
      snprintf(valBuf, sizeof(valBuf), "+%u/-%u kW", (unsigned)hs.evMaxDriveKw,
               (unsigned)hs.evMaxRegenKw);
      drawKvRow(col1X, row1Y + 95, "EV PEAK", valBuf, COLOR_SKY);
      drawKvRow(col1X, row1Y + 123, "TELEMETRY",
                hs.evTelemetrySource == EV_SRC_IMU_FUSION ? "UNIV IMU"
                                                          : "WAIT CAN",
                COLOR_CYAN);
    }
  } else {
    if (obdLive && (hs.sensorValidMask & (VALID_OIL_TEMP | VALID_OIL_PRESS))) {
      char tPart[12] = "--", pPart[14] = "--";
      if (hs.sensorValidMask & VALID_OIL_TEMP)
        snprintf(tPart, sizeof(tPart), "%d%s", fmtTempVal(hs.oilTempC, imp),
                 tu);
      if (hs.sensorValidMask & VALID_OIL_PRESS)
        formatPressStr(pPart, sizeof(pPart), hs.oilPressBar, imp, true);
      bool crit =
          ((hs.sensorValidMask & VALID_OIL_TEMP) && hs.oilTempC >= 132) ||
          ((hs.sensorValidMask & VALID_OIL_PRESS) && hs.rpm > 1100 &&
           hs.oilPressBar < 1.2f);
      bool warn =
          ((hs.sensorValidMask & VALID_OIL_TEMP) && hs.oilTempC >= 118) ||
          ((hs.sensorValidMask & VALID_OIL_PRESS) &&
           ((hs.rpm > 1100 && hs.oilPressBar < 1.8f) || hs.oilPressBar > 6.8f));
      snprintf(valBuf, sizeof(valBuf), "%s %s", pPart, tPart);
      drawV4Big(col1X, row1Y, valBuf,
                crit ? COLOR_RED : (warn ? COLOR_AMBER : COLOR_EMERALD));
    } else {
      drawV4Big(col1X, row1Y, "-- BAR", COLOR_WHITE);
    }
    if (obdLive && (hs.sensorValidMask & VALID_ECT)) {
      snprintf(valBuf, sizeof(valBuf), "%d %s", fmtTempVal(hs.ectC, imp), tu);
      drawKvRow(col1X, row1Y + 95, "COOLANT / ECT", valBuf,
                (hs.ectC >= 108)
                    ? COLOR_RED
                    : ((hs.ectC >= 100) ? COLOR_AMBER : COLOR_WHITE));
    } else {
      drawKvRow(col1X, row1Y + 95, "COOLANT / ECT", "--", COLOR_GRAY);
    }
    if (obdLive && (hs.sensorValidMask & VALID_BOOST)) {
      snprintf(valBuf, sizeof(valBuf), "%+.2f%s %.1fV",
               fmtPressVal(hs.boostBar, imp), pressShortUnitStr(imp),
               hs.car12vV);
      drawKvRow(col1X, row1Y + 123, "BOOST / 12V", valBuf, COLOR_CYAN);
    } else {
      drawKvRow(col1X, row1Y + 123, "BOOST / 12V", "--", COLOR_GRAY);
    }
  }

  // ------------------------------------------------------------------------
  // CARD TR: CHASSIS · TPMS / BRAKES / DTCS
  // ------------------------------------------------------------------------
  const char *dtcTag =
      (hs.dtcCount > 0) ? "DTC WARN" : (obdLive ? "DTC:0" : "READY");
  drawV4Card(col2X, row1Y, cardW, cardH, "CHASSIS · TIRES & BRK", COLOR_AMBER,
             dtcTag, hs.dtcCount > 0 ? COLOR_RED_BG : COLOR_PANEL_ALT,
             hs.dtcCount > 0 ? COLOR_RED : COLOR_BORDER,
             hs.dtcCount > 0 ? COLOR_RED : COLOR_EMERALD);

  if ((obdLive || simOrPreset) && (hs.sensorValidMask & VALID_TPMS)) {
    uint16_t col =
        (hs.tpmsMinBar < 1.45f)
            ? COLOR_RED
            : ((hs.tpmsMinBar < 1.8f || hs.tpmsMinBar > 3.1f) ? COLOR_AMBER
                                                              : COLOR_EMERALD);
    formatPressStr(valBuf, sizeof(valBuf), hs.tpmsMinBar, imp, false);
    drawV4Big(col2X, row1Y, valBuf, col);
  } else {
    drawV4Big(col2X, row1Y, "-- BAR", COLOR_WHITE);
  }
  if ((obdLive || simOrPreset) && (hs.sensorValidMask & VALID_BRK_TEMP)) {
    snprintf(valBuf, sizeof(valBuf), "%d %s", fmtTempVal(hs.brkTempC, imp), tu);
    drawKvRow(col2X, row1Y + 95, "ROTOR / BRK", valBuf,
              (hs.brkTempC >= 700)
                  ? COLOR_RED
                  : ((hs.brkTempC >= 560) ? COLOR_AMBER : COLOR_WHITE));
  } else {
    drawKvRow(col2X, row1Y + 95, "ROTOR / BRK", "--", COLOR_GRAY);
  }
  if (hs.absActive || hs.escActive || hs.tcActive) {
    snprintf(valBuf, sizeof(valBuf), "%s%s%s", hs.absActive ? "ABS " : "",
             hs.escActive ? "ESC " : "", hs.tcActive ? "TC" : "");
    drawKvRow(col2X, row1Y + 123, "CHASSIS AIDS", valBuf,
              hs.absActive ? COLOR_RED : COLOR_YELLOW);
  } else {
    drawKvRow(col2X, row1Y + 123, "CHASSIS AIDS", "ARMED OK", COLOR_EMERALD);
  }

  // ------------------------------------------------------------------------
  // CARD BL: MAX-M10S GNSS + POWERTRAIN SUMMARY
  // ------------------------------------------------------------------------
  drawV4Card(col1X, row2Y, cardW, cardH, "MAX-M10S GNSS", COLOR_EMERALD,
             hs.demoSimOn ? "SIM" : (hs.gpsFixOk ? "FIX 3D" : "WAIT"),
             COLOR_PANEL_ALT, hs.gpsFixOk ? COLOR_EMERALD : COLOR_AMBER,
             hs.gpsFixOk ? COLOR_EMERALD : COLOR_AMBER);
  snprintf(buf, sizeof(buf), "%u SATS", hs.sats);
  drawV4Big(col1X, row2Y, buf, hs.sats >= 6 ? COLOR_EMERALD : COLOR_AMBER);
  snprintf(valBuf, sizeof(valBuf), "HDOP %.1f %.0f %s", hs.hdop,
           fmtSpeed(hs.speedKph, imp), speedUnitStr(imp));
  drawKvRow(col1X, row2Y + 95, "25HZ FIX", valBuf, COLOR_CYAN);
  if (hs.evMode)
    snprintf(valBuf, sizeof(valBuf), "%+.0fkW %.2fG", hs.evPowerKw, hs.evRegenG);
  else
    snprintf(valBuf, sizeof(valBuf), "%u RPM G%u", hs.rpm, hs.gear);
  drawKvRow(col1X, row2Y + 123, hs.evMode ? "EV DRIVE" : "ENGINE / GEAR",
            valBuf, COLOR_WHITE);

  // ------------------------------------------------------------------------
  // CARD BR: BATTERY / SY6970 PMU / THERMAL
  // ------------------------------------------------------------------------
  const char *pmuTag =
      (hs.vbusPresent && !hs.battPresent)
          ? "NO BATT"
          : (hs.thermalPaused
                 ? "PAUSED"
                 : (hs.thermalFoldback
                        ? "FOLDBACK"
                        : (hs.vbusPresent
                               ? (hs.chgStatus == 3 ? "USB FULL" : "CHARGING")
                               : "BATT")));
  uint16_t pmuTagCol =
      (hs.vbusPresent && !hs.battPresent)
          ? COLOR_AMBER
          : (hs.thermalPaused
                 ? COLOR_RED
                 : (hs.thermalFoldback ? COLOR_AMBER
                                       : (hs.isCharging ? COLOR_EMERALD : COLOR_CYAN)));
  drawV4Card(col2X, row2Y, cardW, cardH, "BATTERY / SY6970", COLOR_CYAN,
             pmuTag, COLOR_PANEL_ALT, pmuTagCol, pmuTagCol);
  if (hs.vbusPresent && !hs.battPresent) {
    drawV4Big(col2X, row2Y, "USB PWR", COLOR_CYAN);
  } else {
    snprintf(buf, sizeof(buf), "%.2fV %u%%", hs.battV, hs.battPct);
    drawV4Big(col2X, row2Y, buf,
              hs.isCharging ? COLOR_EMERALD
                            : (hs.battPct <= 10 ? COLOR_RED : COLOR_WHITE));
  }

  char rtBuf[36];
  if (hs.vbusPresent && !hs.battPresent) {
    snprintf(rtBuf, sizeof(rtBuf), "CHG OFF (NO BAT)");
  } else if (hs.vbusPresent) {
    if (hs.chgStatus == 3)
      snprintf(rtBuf, sizeof(rtBuf), "MAX %umA FULL", hs.chargeLimitMa);
    else if (hs.thermalPaused)
      snprintf(rtBuf, sizeof(rtBuf), "0/%umA PAUSED", hs.chargeLimitMa);
    else
      snprintf(rtBuf, sizeof(rtBuf), "+%u/%umA %um", hs.actualChgMa,
               hs.chargeLimitMa, hs.battTtcMin);
  } else {
    uint16_t eteH = hs.battEteMin / 60U, eteM = hs.battEteMin % 60U;
    if (eteH > 0)
      snprintf(rtBuf, sizeof(rtBuf), "%.0fmA %uh%02u", hs.battCurrMa, eteH,
               eteM);
    else
      snprintf(rtBuf, sizeof(rtBuf), "%.0fmA %um", hs.battCurrMa, eteM);
  }
  drawKvRow(col2X, row2Y + 95, "CURRENT", rtBuf, COLOR_CYAN);

  if (hs.tmp117Present)
    snprintf(valBuf, sizeof(valBuf), "%.1fC / %.0fC", hs.battTempC,
             hs.amoledTempC);
  else
    snprintf(valBuf, sizeof(valBuf), "PCB %.0fC COR %.0fC", hs.pcbTempC,
             hs.amoledTempC);
  drawKvRow(col2X, row2Y + 123, "THERMAL", valBuf,
            hs.thermalFoldback ? COLOR_AMBER : COLOR_GRAY);

  // ------------------------------------------------------------------------
  // BOTTOM BAR (y=372..442): GNSS 25HZ | MIC + SD + FAULTS
  // ------------------------------------------------------------------------
  static const HudAaFont *const botFonts[] = {&FONT_UI_MD, &FONT_UI_SUB,
                                              &FONT_UI_SM};
  canvas.fillRoundRect(10, 372, 224, 70, 8, cardBg);
  canvas.drawRoundRect(10, 372, 224, 70, 8, hudCol(COLOR_BORDER, ng));
  hudDrawAaText(canvas, FONT_UI_SUB, "TELEMETRY RATE", 22, 382,
                hudCol(COLOR_GRAY, ng), cardBg, 0);
  const char *rateTxt =
      hs.demoSimOn ? "SIMULATION · 60HZ" : "25HZ GPS · 200HZ IMU";
  const HudAaFont &rf = hudPickFitFont(rateTxt, 200, botFonts, 3);
  hudDrawAaText(canvas, rf, rateTxt, 22, 410, hudCol(COLOR_EMERALD, ng), cardBg,
                0);

  canvas.fillRoundRect(242, 372, 348, 70, 8, cardBg);
  canvas.drawRoundRect(
      242, 372, 348, 70, 8,
      hudCol(hs.clapFlashActive ? COLOR_PURPLE : COLOR_BORDER, ng));
  uint32_t totFaults = (uint32_t)hs.wdtResetCount + hs.brownoutCount +
                       hs.panicResetCount + hs.pmicFaultCount;
  hudDrawAaText(canvas, FONT_UI_SUB, "INMP441 MIC · MICROSD · PMU FAULTS", 254,
                382, hudCol(COLOR_GRAY, ng), cardBg, 0);
  snprintf(buf, sizeof(buf), "%.0fdB · SYN:%u · SD:%lu · FLT:%lu",
           hs.micDbFs, hs.syncCount, (unsigned long)hs.sdLogRows,
           (unsigned long)totFaults);
  const HudAaFont &bf2 = hudPickFitFont(buf, 324, botFonts, 3);
  hudDrawAaText(canvas, bf2, buf, 254, 410,
                hudCol(hs.clapFlashActive ? COLOR_PURPLE : COLOR_WHITE, ng),
                cardBg, 0);
}

static void renderDebugHudOverlay(const HUDState &hs) {
  if (!hs.debugHud || hs.alarmPopupVisible)
    return;
  const bool ng = hs.nightStageOn;
  const StageDef st = hudResolveStage(hs);
  canvas.fillRoundRect(8, 384, 584, 58, 6, COLOR_BG);
  canvas.drawRoundRect(8, 384, 584, 58, 6, hudCol(COLOR_CYAN, ng));

  const uint8_t sIdx = min((int)hs.stageIdx, (int)STAGE_COUNT - 1);
  float dSt = (hs.customGateValid[sIdx] && (hs.gpsFixOk || hs.demoSimOn))
                  ? hudGpsDistMeters(hs.gpsLat, hs.gpsLon,
                                     hs.customLat[sIdx], hs.customLon[sIdx])
                  : -1.0f;
  char l1[96], l2[96], l3[96];
  snprintf(l1, sizeof(l1),
           "GNSS %s %uSV HD%.1f | IMU %.2f/%.2fG | %.0fFPS%s",
           hs.gpsFixOk ? "3D" : (hs.ubloxOnline ? "NOFIX" : "OFF"),
           (unsigned)hs.sats, (double)hs.hdop, (double)hs.longG,
           (double)hs.latG, (double)hs.hudFps, hs.demoSimOn ? " [SIM]" : "");

  char gateTxt[28];
  if (dSt >= 0.0f && hs.runState == STATE_IDLE)
    snprintf(gateTxt, sizeof(gateTxt), "ST:%.0fm", dSt);
  else if (sIdx == 0)
    snprintf(gateTxt, sizeof(gateTxt), "%s",
             hs.freeGateSeparated ? "SEP" : "S/F");
  else
    snprintf(gateTxt, sizeof(gateTxt), "S%u", (unsigned)sIdx);

  if (hs.evMode) {
    snprintf(l2, sizeof(l2), "EV %.0fkW REG%.2fG %u%% | %s %s %s",
             (double)hs.evPowerKw, (double)hs.evRegenG, (unsigned)hs.evSocPct,
             st.name, gateTxt, hs.cam.recording ? "REC" : "CAM");
  } else {
    snprintf(l2, sizeof(l2), "OBD:%s %uRPM G%u %.0f%s | %s (%s)",
             isObdActiveState(hs) ? "OK" : "NO", (unsigned)hs.rpm,
             (unsigned)hs.gear,
             (double)fmtSpeed(hs.speedKph, hs.unitsImperial),
             speedUnitStr(hs.unitsImperial), st.name, gateTxt);
  }

  const char *pmuSt = (hs.vbusPresent && !hs.battPresent)
                          ? "NOBAT"
                          : (hs.isCharging ? "CHG" : (hs.vbusPresent ? "USB" : "BAT"));
  snprintf(l3, sizeof(l3), "PMU:%s %.2fV %umA C%.0fC | MIC %.0fdB SD:%d FLT:%u",
           pmuSt, (double)hs.battV, (unsigned)hs.actualChgMa,
           (double)hs.amoledTempC, (double)hs.micDbFs, hs.sdOk ? 1 : 0,
           (unsigned)(hs.wdtResetCount + hs.brownoutCount + hs.pmicFaultCount));

  canvas.setClipRect(14, 386, 572, 54);
  hudDrawAaText(canvas, FONT_UI_SM, l1, 16, 389, hudCol(COLOR_CYAN, ng),
                COLOR_BG, 0);
  hudDrawAaText(canvas, FONT_UI_SM, l2, 16, 407, hudCol(COLOR_WHITE, ng),
                COLOR_BG, 0);
  hudDrawAaText(canvas, FONT_UI_SM, l3, 16, 425, hudCol(COLOR_EMERALD, ng),
                COLOR_BG, 0);
  canvas.clearClipRect();
}

static void renderDisplayScene(const HUDState &hs,
                               const HudDisplayNote &preNote) {
  // High-priority Modal Overlays
  if (hs.recce.active) {
    RecceEngine::instance().renderOverlay(canvas, hs);
    return;
  }
  if (hs.bleOverlayOpen) {
    renderBleOverlay(hs);
    return;
  }
  if (hs.timeslipOpen) {
    DragTimer::renderTimeslipOverlay(canvas, hs);
    return;
  }
  if (hs.menuOpen) {
    renderPaddockMenu(hs);
    return;
  }

  const StageDef st = hudResolveStage(hs);
  const bool ng = hs.nightStageOn;
  // View 0 & View 2 overwrite full top/all regions; skip redundant 540KB full-screen PSRAM clear there
  const bool isOverlayState =
      (hs.runState == STATE_STAGING_COUNTDOWN) || (hs.activeView >= 3) ||
      (hs.activeView == 1) || (hs.activeView == 4);
  if (isOverlayState) {
    canvas.fillScreen(COLOR_BG);
  } else if (hs.activeView == 0) {
    canvas.fillRect(0, 290, SCREEN_WIDTH, SCREEN_HEIGHT - 290, COLOR_BG);
  } else if (hs.activeView == 2 && st.type != TYPE_DRAG) {
    canvas.fillRect(0, 318, SCREEN_WIDTH, SCREEN_HEIGHT - 318, COLOR_BG);
  } else {
    canvas.fillRect(0, 12, SCREEN_WIDTH, SCREEN_HEIGHT - 12, COLOR_BG);
  }

  // Staging / Countdown Overlays
  if (hs.runState == STATE_STAGING_COUNTDOWN) {
    if (st.type == TYPE_DRAG) {
      DragTimer::renderTreeOverlay(canvas, hs);
      return;
    }
    hudDrawAaText(canvas, FONT_UI_XL,
                  st.type == TYPE_TRACK ? "F1 5 LIGHTS START"
                                        : "WRC STAGE COUNTDOWN",
                  SCREEN_WIDTH / 2, 24,
                  hudCol(st.type == TYPE_TRACK ? COLOR_RED : COLOR_AMBER, ng),
                  COLOR_BG, 1);

    int podW = 76, podH = 98, podGap = 24;
    int startX = (SCREEN_WIDTH - (5 * podW + 4 * podGap)) / 2;
    int countVal = (int)ceilf(hs.wrcCountdownSec);
    float trackElapsed = max(0.0f, hs.track.f1StartDurationSec - hs.wrcCountdownSec);
    int litPods = (st.type == TYPE_TRACK)
                      ? constrain((int)floorf(trackElapsed) + 1, 1, 5)
                      : constrain(countVal, 0, 5);
    uint16_t litCol = hudCol(st.type == TYPE_TRACK ? COLOR_RED : COLOR_AMBER, ng);
    for (int p = 0; p < 5; p++) {
      int px = startX + p * (podW + podGap);
      canvas.fillRoundRect(px, 76, podW, podH, 10,
                           hudCol(COLOR_DARK_GRAY, ng));
      canvas.drawRoundRect(px, 76, podW, podH, 10, hudCol(COLOR_BORDER, ng));
      uint16_t bulbCol = (p < litPods) ? litCol : hudCol(COLOR_PANEL, ng);
      canvas.fillCircle(px + podW / 2, 76 + podH / 2, 29, bulbCol);
      canvas.drawCircle(px + podW / 2, 76 + podH / 2, 30, hudCol(COLOR_WHITE, ng));
    }

    char cs[16], sub[48];
    if (st.type == TYPE_TRACK) {
      snprintf(cs, sizeof(cs), litPods >= 5 ? "HOLD" : "L%d/5", litPods);
      snprintf(sub, sizeof(sub), "%s · %s", st.name,
               litPods >= 5 ? "HOLD FOR LIGHTS OUT!" : "LIGHTS ARMING...");
    } else {
      snprintf(cs, sizeof(cs), "%d", max(0, countVal));
      snprintf(sub, sizeof(sub), "%s · %s", st.name,
               (hs.customGateValid[hs.stageIdx] || hs.customFinValid[hs.stageIdx])
                   ? "GPS FLAGS ARMED"
                   : "WRC 5s START PROCEDURE");
    }
    hudDrawAaText(canvas, FONT_NUM_XL, cs, SCREEN_WIDTH / 2, 198,
                  hudCol(COLOR_WHITE, ng), COLOR_BG, 1);
    hudDrawAaText(canvas, FONT_UI_LG, sub, SCREEN_WIDTH / 2, 326,
                  hudCol(st.type == TYPE_TRACK && litPods >= 5 ? COLOR_RED : COLOR_GRAY, ng),
                  COLOR_BG, 1);

    // Interactive Touch Launch & Abort Buttons (no physical buttons required)
    uint16_t goBg = hudCol(COLOR_EMERALD_FILL, ng);
    canvas.fillRoundRect(14, 386, 278, 54, 8, goBg);
    canvas.drawRoundRect(14, 386, 278, 54, 8, hudCol(COLOR_EMERALD_BRIGHT, ng));
    hudDrawAaText(canvas, FONT_UI_MD, "LAUNCH NOW", 153, 404, COLOR_WHITE, goBg, 1);

    uint16_t abBg = hudCol(COLOR_PANEL, ng);
    canvas.fillRoundRect(308, 386, 278, 54, 8, abBg);
    canvas.drawRoundRect(308, 386, 278, 54, 8, hudCol(COLOR_RED, ng));
    hudDrawAaText(canvas, FONT_UI_MD, "ABORT COUNTDOWN", 447, 404, hudCol(COLOR_RED, ng), abBg, 1);
    return;
  }

  VehicleSensorAlert alerts[MAX_SENSOR_ALERTS];
  uint8_t alertCount = 0;
  evaluateVehicleSensorAlerts(hs, alerts, alertCount);

  // Top RPM / EV Power Bar (Views 0 and 2 — exact 12px gradient matching HTML)
  if (hs.activeView == 0 || hs.activeView == 2) {
    canvas.fillRect(0, 0, SCREEN_WIDTH, 12, hudCol(COLOR_PANEL, ng));
    if (hs.evMode) {
      const int midX = SCREEN_WIDTH / 2;
      if (isEvPowerActive(hs)) {
        if (hs.longG > 0.03f || hs.evRegenKw >= 0.5f) {
          const float maxRegKw = max(20.0f, (float)hs.evMaxRegenKw);
          const float regNorm = constrain(hs.evRegenKw / maxRegKw, 0.0f, 1.0f);
          const float fricShare = constrain(hs.evFricG / 1.05f, 0.0f, 1.0f);
          int fricW = (hs.evFricG > 0.03f)
                          ? max(10, (int)roundf(fricShare * 135.0f))
                          : 0;
          fricW = min(fricW, midX - 2);
          int regMaxW = midX - fricW;
          int regW = (int)roundf(regNorm * (float)regMaxW);
          if (regW > 0) {
            uint8_t rr, rg, rb;
            getEvRegenToneRgb(regNorm, rr, rg, rb);
            canvas.fillGradientRect(midX - regW, 0, regW, 12,
                                    hudCol(rgb888To565(rr, rg, rb), ng),
                                    hudCol(COLOR_EMERALD, ng), lgfx::HLINEAR);
          }
          if (fricW > 0) {
            int fx0 = max(0, midX - regW - fricW);
            uint8_t fr, fg, fb;
            getBrakeToneRgb(max(0.45f, hs.evFricG * 1.15f), fr, fg, fb);
            canvas.fillRect(fx0, 0, fricW, 12,
                            hudCol(rgb888To565(fr, fg, fb), ng));
          }
        } else if (hs.evPowerKw >= 0.5f) {
          const float pwrNorm = constrain(
              hs.evPowerKw / max(40.0f, (float)hs.evMaxDriveKw), 0.0f, 1.0f);
          const int drvW = (int)roundf(pwrNorm * (float)midX);
          uint8_t dr, dg, db;
          getEvDriveToneRgb(pwrNorm, dr, dg, db);
          if (drvW > 0) {
            canvas.fillGradientRect(midX, 0, drvW, 12, hudCol(COLOR_SKY, ng),
                                    hudCol(rgb888To565(dr, dg, db), ng),
                                    lgfx::HLINEAR);
          }
        }
      }
      canvas.fillRect(midX - 1, 0, 3, 12, hudCol(COLOR_WHITE, ng));
      canvas.drawFastVLine(90, 0, 12, hudCol(COLOR_BORDER, ng));
    } else {
      const float flashRpm = (float)hs.redlineRpm * 0.965f;
      float rpmPct =
          constrain((float)hs.rpm / (float)(hs.redlineRpm + 200), 0.0f, 1.0f);
      int barW = (int)(rpmPct * SCREEN_WIDTH);
      bool shiftActive = hs.shiftLightsOn || (hs.shiftTestTimerSec > 0.0f);
      if (shiftActive && (float)hs.rpm >= flashRpm) {
        bool strobeOn = ((millis() / 160UL) % 2UL) == 0;
        canvas.fillRect(0, 0, SCREEN_WIDTH, 12,
                        hudCol(strobeOn ? COLOR_RED : COLOR_DARK_GRAY, ng));
      } else if (barW > 0) {
        uint16_t endCol =
            (rpmPct >= 0.85f)
                ? COLOR_AMBER
                : ((rpmPct >= 0.55f) ? COLOR_YELLOW : COLOR_EMERALD_BRIGHT);
        canvas.fillGradientRect(0, 0, barW, 12,
                                hudCol(COLOR_EMERALD_BRIGHT, ng),
                                hudCol(endCol, ng), lgfx::HLINEAR);
      }
      canvas.drawFastVLine(478, 0, 12, COLOR_BG);
      canvas.drawFastVLine(563, 0, 12, COLOR_BG);
    }
    canvas.drawFastHLine(0, 12, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));
  }

  // Shared 160px / 132px Tri-Strip Helper (Chrono/Note | Gear/EV | Speed)
  auto drawTriStrip = [&](int topY, int splitColX, int gearColX,
                          const char *leftLbl, const char *leftVal,
                          uint16_t leftLblCol, uint16_t leftValCol,
                          bool leftIsText, bool drawStrobeGear) {
    const int h = SCREEN_HEIGHT - topY;
    const int gearW = gearColX - splitColX;
    canvas.drawFastHLine(0, topY, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));
    canvas.drawFastVLine(splitColX, topY, h, hudCol(COLOR_BORDER, ng));
    canvas.drawFastVLine(gearColX, topY, h, hudCol(COLOR_BORDER, ng));

    hudDrawAaText(canvas, FONT_UI_LG, leftLbl, 18, topY + 10,
                  hudCol(leftLblCol, ng), COLOR_BG, 0);
    static const HudAaFont *const lNumFonts[] = {&FONT_NUM_XL, &FONT_NUM_LG,
                                                 &FONT_NUM_MD};
    static const HudAaFont *const lTxtFonts[] = {&FONT_UI_XL, &FONT_UI_LG,
                                                 &FONT_UI_MD};
    const int maxLW = splitColX - 30;
    const HudAaFont &lf =
        leftIsText ? hudPickFitFont(leftVal, maxLW, lTxtFonts, 3)
                   : hudPickFitFont(leftVal, maxLW, lNumFonts, 3);
    int lvY = leftIsText
                  ? (topY + 42 + (h - 46 - lf.capHeight) / 2)
                  : (topY + h - lf.capHeight - (h >= 150 ? 14 : 10));
    canvas.setClipRect(14, topY + 34, splitColX - 20, h - 38);
    hudDrawAaText(canvas, lf, leftVal, 18, lvY, hudCol(leftValCol, ng),
                  COLOR_BG, 0);
    canvas.clearClipRect();

    const int gearCx = splitColX + gearW / 2;
    if (hs.evMode) {
      hudDrawAaText(canvas, FONT_UI_SUB, "PWR kW", gearCx, topY + 10,
                    hudCol(COLOR_GRAY, ng), COLOR_BG, 1);
      char kwBuf[12];
      formatEvKwCompact(hs, kwBuf, sizeof(kwBuf));
      uint16_t kwCol = COLOR_WHITE;
      if (strcmp(kwBuf, "--") == 0)
        kwCol = COLOR_GRAY;
      else if (hs.evPowerKw <= -2.0f) {
        uint8_t rr, rg, rb;
        getEvRegenToneRgb(
            constrain(hs.evRegenKw / max(20.0f, (float)hs.evMaxRegenKw), 0.15f,
                      1.0f),
            rr, rg, rb);
        kwCol = rgb888To565(rr, rg, rb);
      } else if (hs.evPowerKw >= 2.0f) {
        float pNorm = constrain(
            hs.evPowerKw / max(40.0f, (float)hs.evMaxDriveKw), 0.0f, 1.0f);
        kwCol = (pNorm >= 0.85f) ? COLOR_YELLOW : COLOR_SKY;
      }
      static const HudAaFont *const kwFonts[] = {&FONT_NUM_MD, &FONT_NUM_SM};
      const HudAaFont &kf = hudPickFitFont(kwBuf, gearW - 14, kwFonts, 2);
      hudDrawAaText(canvas, kf, kwBuf, gearCx,
                    topY + 28 + (h - 32 - kf.capHeight) / 2,
                    hudCol(kwCol, ng), COLOR_BG, 1);
    } else {
      const uint16_t flashRpm = (uint16_t)(hs.redlineRpm * 0.965f);
      const bool shiftActive =
          (hs.shiftLightsOn || hs.shiftTestTimerSec > 0.0f) &&
          (hs.obdOk || hs.demoSimOn || hs.shiftTestTimerSec > 0.0f);
      const bool inStrobe = drawStrobeGear && shiftActive &&
                            (hs.rpm >= flashRpm) &&
                            (((millis() / 160UL) % 2UL) == 0);
      char gs[4];
      if (hs.gear == 0)
        snprintf(gs, sizeof(gs), "N");
      else
        snprintf(gs, sizeof(gs), "%u", hs.gear);

      const HudAaFont &gearFont = (h >= 150) ? FONT_NUM_HERO : FONT_NUM_XL;
      if (inStrobe) {
        uint16_t sBg = hudCol(COLOR_RED, ng);
        canvas.fillRect(splitColX + 1, topY + 1, gearW - 2, h - 1, sBg);
        hudDrawAaText(canvas, FONT_UI_MD, "SHIFT", gearCx, topY + 8,
                      hudCol(COLOR_WHITE, ng), sBg, 1);
        hudDrawAaText(canvas, FONT_NUM_XL, gs, gearCx,
                      topY + 26 + (h - 28 - FONT_NUM_XL.capHeight) / 2,
                      hudCol(COLOR_WHITE, ng), sBg, 1);
      } else {
        uint16_t gearCol = COLOR_AMBER;
        if (shiftActive && hs.rpm >= hs.shiftStartRpm) {
          float p = constrain(
              (float)(hs.rpm - hs.shiftStartRpm) /
                  (float)max(1, (int)flashRpm - (int)hs.shiftStartRpm),
              0.0f, 1.0f);
          gearCol = (p >= 0.50f) ? COLOR_YELLOW : COLOR_EMERALD;
        }
        hudDrawAaText(canvas, gearFont, gs, gearCx,
                      topY + (h - gearFont.capHeight) / 2,
                      hudCol(gearCol, ng), COLOR_BG, 1);
      }
    }

    hudDrawAaText(canvas, FONT_UI_LG, speedUnitStr(hs.unitsImperial),
                  SCREEN_WIDTH - 18, topY + 10, hudCol(COLOR_GRAY, ng),
                  COLOR_BG, 2);
    char ss[8];
    snprintf(ss, sizeof(ss), "%u",
             (uint32_t)roundf(fmtSpeed(hs.speedKph, hs.unitsImperial)));
    static const HudAaFont *const spdFontsHi[] = {&FONT_NUM_XL, &FONT_NUM_LG,
                                                  &FONT_NUM_MD};
    static const HudAaFont *const spdFontsLo[] = {&FONT_NUM_LG, &FONT_NUM_MD};
    const int maxSW = SCREEN_WIDTH - gearColX - 28;
    const HudAaFont &sf =
        (h >= 150) ? hudPickFitFont(ss, maxSW, spdFontsHi, 3)
                   : hudPickFitFont(ss, maxSW, spdFontsLo, 2);
    hudDrawAaText(canvas, sf, ss, SCREEN_WIDTH - 18,
                  topY + h - sf.capHeight - (h >= 150 ? 12 : 10),
                  hudCol(COLOR_WHITE, ng), COLOR_BG, 2);
  };

  // ========================================================================
  // VIEW 0: HERO PACE DELTA + CHRONO + GEAR + SPEED (exact HTML #dView-0)
  // ========================================================================
  if (hs.activeView == 0 && st.type == TYPE_DASH) {
    canvas.fillRect(0, 12, SCREEN_WIDTH, SCREEN_HEIGHT - 12, COLOR_BG);
    // Top Shift-Light & RPM Cluster (y=12..126)
    canvas.drawFastHLine(0, 126, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));
    uint16_t pillBg = hudCol(COLOR_SKY, ng);
    canvas.fillRoundRect(14, 20, 134, 32, 5, pillBg);
    hudDrawAaText(canvas, FONT_UI_MD, "FREE DASH", 81, 28, COLOR_BG, pillBg, 1);

    char rpmBuf[24];
    if (hs.evMode) {
      char kwB[12];
      formatEvKwCompact(hs, kwB, sizeof(kwB));
      snprintf(rpmBuf, sizeof(rpmBuf), "%s kW · %u%%", kwB, (unsigned)roundf(hs.evSocPct));
    } else if (hs.obdOk || hs.demoSimOn) {
      snprintf(rpmBuf, sizeof(rpmBuf), "%u RPM", (unsigned)hs.rpm);
    } else {
      snprintf(rpmBuf, sizeof(rpmBuf), "-- RPM");
    }
    hudDrawAaText(canvas, FONT_UI_XL, rpmBuf, 162, 22, hudCol(COLOR_WHITE, ng), COLOR_BG, 0);
    drawHudStatusBadges(586, 22, hs);

    const uint16_t flashRpmDash = (uint16_t)(hs.redlineRpm * 0.965f);
    const bool shiftAct = !hs.evMode && (hs.shiftLightsOn || hs.shiftTestTimerSec > 0.0f) &&
                          (hs.obdOk || hs.demoSimOn || hs.shiftTestTimerSec > 0.0f);
    const bool inStrobe = shiftAct && (hs.rpm >= flashRpmDash);
    const bool strobeOn = ((millis() / 160UL) % 2UL) == 0;
    const uint16_t minRpmSeg = (uint16_t)(hs.redlineRpm * 0.32f);
    float segRatio = hs.evMode
                         ? constrain(fabsf(hs.evPowerKw) / max(40.0f, (float)hs.evMaxDriveKw), 0.0f, 1.0f)
                         : ((hs.obdOk || hs.demoSimOn)
                                ? constrain((float)((int)hs.rpm - (int)minRpmSeg) /
                                                (float)max(1, (int)flashRpmDash - (int)minRpmSeg),
                                            0.0f, 1.0f)
                                : 0.0f);
    float prog5Seg = segRatio * 5.0f;
    for (int s = 0; s < 9; s++) {
      int sx = 15 + s * 64;
      int dist = abs(s - 4);
      uint16_t sCol = COLOR_PANEL;
      uint16_t sBrd = COLOR_BORDER;
      if (inStrobe && strobeOn) {
        sCol = COLOR_RED;
        sBrd = COLOR_WHITE;
      } else if (!inStrobe && prog5Seg >= (float)dist + 0.15f) {
        sCol = (s >= 3 && s <= 5) ? COLOR_EMERALD : ((s == 0 || s == 8) ? COLOR_RED : COLOR_YELLOW);
        sBrd = sCol;
      }
      canvas.fillRoundRect(sx, 66, 58, 44, 5, hudCol(sCol, ng));
      canvas.drawRoundRect(sx, 66, 58, 44, 5, hudCol(sBrd, ng));
    }

    // Main Split: Left Giant Gear (x=0..248), Right Giant Speed (x=250..600)
    canvas.drawFastVLine(248, 126, SCREEN_HEIGHT - 126, hudCol(COLOR_BORDER, ng));
    uint16_t gBg = (inStrobe && strobeOn) ? hudCol(COLOR_RED, ng) : COLOR_BG;
    if (inStrobe && strobeOn) {
      canvas.fillRect(0, 127, 248, SCREEN_HEIGHT - 127, gBg);
    }
    hudDrawAaText(canvas, FONT_UI_LG, hs.evMode ? "PWR kW" : "GEAR", 18, 138,
                  hudCol((inStrobe && strobeOn) ? COLOR_WHITE : COLOR_GRAY, ng), gBg, 0);
    if (inStrobe) {
      hudDrawAaText(canvas, FONT_UI_MD, "SHIFT!", 232, 140,
                    hudCol(COLOR_WHITE, ng), gBg, 2);
    }
    char gStr[12];
    if (hs.evMode) {
      formatEvKwCompact(hs, gStr, sizeof(gStr));
    } else if (hs.gear == 0) {
      snprintf(gStr, sizeof(gStr), "N");
    } else {
      snprintf(gStr, sizeof(gStr), "%u", (unsigned)hs.gear);
    }
    const HudAaFont &gf = hs.evMode ? FONT_NUM_XL : FONT_NUM_HERO;
    uint16_t gCol = (inStrobe && strobeOn) ? COLOR_WHITE : COLOR_AMBER;
    hudDrawAaText(canvas, gf, gStr, 124, 174 + (236 - gf.capHeight) / 2,
                  hudCol(gCol, ng), gBg, 1);

    hudDrawAaText(canvas, FONT_UI_LG, "SPEED", 268, 138, hudCol(COLOR_GRAY, ng), COLOR_BG, 0);
    hudDrawAaText(canvas, FONT_UI_LG, speedUnitStr(hs.unitsImperial), 582, 138,
                  hudCol(COLOR_SKY, ng), COLOR_BG, 2);
    char spdStr[12];
    snprintf(spdStr, sizeof(spdStr), "%u",
             (uint32_t)roundf(fmtSpeed(hs.speedKph, hs.unitsImperial)));
    static const HudAaFont *const dSpdFonts[] = {&FONT_NUM_HERO, &FONT_NUM_XL, &FONT_NUM_LG};
    const HudAaFont &sf = hudPickFitFont(spdStr, 314, dSpdFonts, 3);
    hudDrawAaText(canvas, sf, spdStr, 582, 174 + (236 - sf.capHeight) / 2,
                  hudCol(COLOR_WHITE, ng), COLOR_BG, 2);
  } else if (hs.activeView == 0) {
    const float pThresh =
        (st.type == TYPE_TRACK) ? 1.0f : ((st.type == TYPE_DRAG) ? 0.2f : 5.0f);
    const bool isFoul = (st.type == TYPE_DRAG && hs.drag.falseStart);
    const bool isPurple = !isFoul && (hs.deltaSec <= -pThresh);
    const bool isGreen = !isFoul && !isPurple && (hs.deltaSec <= 0.0f);

    const uint16_t textCol = hudCol(
        isPurple ? COLOR_PURPLE : (isGreen ? COLOR_EMERALD : COLOR_RED), ng);
    const uint16_t fillCol =
        hudCol(isPurple ? COLOR_PURPLE_FILL
                        : (isGreen ? COLOR_EMERALD_FILL : COLOR_RED_FILL),
               ng);
    const uint16_t brdCol = hudCol(
        isPurple ? COLOR_PURPLE : (isGreen ? COLOR_EMERALD_BRIGHT : COLOR_RED),
        ng);
    const uint16_t boxBg = hs.colorFillOn ? fillCol : COLOR_BG;
    const uint16_t boxBrd = hs.colorFillOn ? brdCol : hudCol(COLOR_BORDER, ng);

    // Delta Hero Box (y=12..290)
    canvas.fillRect(0, 12, SCREEN_WIDTH, 278, boxBg);
    canvas.drawRect(0, 12, SCREEN_WIDTH, 278, boxBrd);
    if (hs.colorFillOn)
      canvas.drawRect(1, 13, SCREEN_WIDTH - 2, 276, boxBrd);

    // Top 62px Pure Black Sub-Header inside Delta Box (y=14..76)
    canvas.fillRect(2, 14, SCREEN_WIDTH - 4, 62, COLOR_BG);
    canvas.drawFastHLine(2, 76, SCREEN_WIDTH - 4, boxBrd);

    const HudDisplayNote &curNote = preNote;
    uint16_t sevCol = COLOR_AMBER;
    if (isFoul)
      sevCol = COLOR_RED;
    else if (st.type == TYPE_RALLY) {
      sevCol = (strcmp(curNote.sev, "RED") == 0)
                   ? COLOR_RED
                   : ((strcmp(curNote.sev, "GREEN") == 0 ||
                       strcmp(curNote.sev, "EMERALD") == 0)
                          ? COLOR_EMERALD
                          : COLOR_AMBER);
    } else if (st.type == TYPE_TRACK) {
      sevCol = (hs.track.stint == STINT_COOL) ? COLOR_CYAN : COLOR_AMBER;
    }
    const char *badgeTxt =
        (st.type == TYPE_TRACK)
            ? (hs.track.stint == STINT_COOL ? "COOL" : "HOT")
            : ((st.type == TYPE_DRAG)
                   ? (hs.drag.falseStart
                          ? "FOUL"
                          : (hs.stageIdx == 0 ? "FREE"
                                              : (st.lengthKm > 0.6f ? "1/2" : "1/4")))
                   : curNote.grade);

    const int arrowPad = (st.type == TYPE_RALLY) ? 24 : 0;
    const int badgeTw = hudTextWidth(FONT_UI_XL, badgeTxt);
    const int badgeW = constrain(badgeTw + arrowPad + 24, 78, 170);
    const uint16_t badgeFill = hudCol(sevCol, ng);
    canvas.fillRoundRect(12, 21, badgeW, 48, 6, badgeFill);
    if (st.type == TYPE_RALLY) {
      drawMiniTurnArrow(28, 45, curNote.dir, COLOR_BG);
    }
    hudDrawAaText(canvas, FONT_UI_XL, badgeTxt,
                  12 + arrowPad + (badgeW - arrowPad) / 2,
                  45 - FONT_UI_XL.capHeight / 2, COLOR_BG, badgeFill, 1);

    // Right badges row + source label (zero overlap!)
    const char *srcLbl =
        hs.obdOk
            ? "OBD+GPS"
            : (hs.gpsFixOk ? "GNSS 25HZ" : (hs.demoSimOn ? "SIM" : "IDLE"));
    const uint16_t srcCol =
        hs.obdOk ? COLOR_EMERALD : (hs.gpsFixOk ? COLOR_CYAN : COLOR_GRAY);
    hudDrawAaText(canvas, FONT_UI_MD, srcLbl, 586, 17, hudCol(srcCol, ng),
                  COLOR_BG, 2);
    const int badgesLeftX = drawHudStatusBadges(586, 44, hs);

    // Modifier / Stage subtitle cleanly clipped between left badge & right
    // pills
    const int modX = 12 + badgeW + 14;
    const int maxModW = badgesLeftX - 10 - modX;
    if (maxModW >= 36) {
      char modDyn[64];
      const char *mTxt = (st.type == TYPE_RALLY) ? curNote.mod : st.name;
      if (st.type != TYPE_RALLY && hs.stageIdx == 0 && hs.runState == STATE_IDLE &&
          hs.customGateValid[0] && (hs.gpsFixOk || hs.demoSimOn)) {
        float dSt = hudGpsDistMeters(hs.gpsLat, hs.gpsLon, hs.customLat[0],
                                     hs.customLon[0]);
        if (dSt <= 25.0f)
          snprintf(modDyn, sizeof(modDyn), "FREE · AT START!");
        else
          snprintf(modDyn, sizeof(modDyn), "TO START: %.0fm", dSt);
        mTxt = modDyn;
      }
      static const HudAaFont *const mFonts[] = {&FONT_UI_XL, &FONT_UI_LG,
                                                &FONT_UI_MD};
      const HudAaFont &mf = hudPickFitFont(mTxt, maxModW, mFonts, 3);
      canvas.setClipRect(modX, 16, maxModW, 56);
      hudDrawAaText(canvas, mf, mTxt, modX, 45 - mf.capHeight / 2,
                    hudCol(COLOR_WHITE, ng), COLOR_BG, 0);
      canvas.clearClipRect();
    }

    // Giant Centered Delta Value (y=77..288 -> h=212)
    static const HudAaFont *const heroDeltaFonts[] = {
        &FONT_NUM_MEGA, &FONT_NUM_HERO, &FONT_NUM_XL};
    if (st.type == TYPE_DRAG) {
      if (hs.drag.falseStart) {
        hudDrawAaShadowText(canvas, FONT_UI_XL, "RED LIGHT FOUL",
                            SCREEN_WIDTH / 2, 160, COLOR_WHITE, boxBg, 1,
                            0x0000);
      } else {
        char dragMain[20];
        if (hs.drag.tQuarter > 0.0f)
          snprintf(dragMain, sizeof(dragMain), "%.3fs", hs.drag.tQuarter);
        else if (hs.drag.t0_100kph > 0.0f)
          snprintf(dragMain, sizeof(dragMain), "%.2fs", hs.drag.t0_100kph);
        else
          snprintf(dragMain, sizeof(dragMain), "%.2f", hs.elapsedSec);
        const HudAaFont &df = hudPickFitFont(dragMain, 576, heroDeltaFonts, 3);
        const int dy = 77 + (182 - (int)df.capHeight) / 2;
        if (hs.colorFillOn) {
          hudDrawAaText(canvas, df, dragMain, SCREEN_WIDTH / 2, dy,
                        COLOR_WHITE, boxBg, 1);
        } else {
          hudDrawAaText(canvas, df, dragMain, SCREEN_WIDTH / 2, dy,
                        hudCol(COLOR_CYAN, ng), boxBg, 1);
        }
      }
      char dStrip[64];
      snprintf(dStrip, sizeof(dStrip),
               "RT %.3f  ·  60ft %.2f  ·  0-100 %.2f  ·  1/8 %.2f",
               hs.drag.reactionTime, hs.drag.t60ft, hs.drag.t0_100kph,
               hs.drag.t1_8th);
      const HudAaFont &dsf =
          (hudTextWidth(FONT_UI_MD, dStrip) <= 576) ? FONT_UI_MD : FONT_UI_SUB;
      hudDrawAaText(canvas, dsf, dStrip, SCREEN_WIDTH / 2, 256,
                    hs.colorFillOn ? COLOR_WHITE : hudCol(COLOR_GRAY, ng),
                    boxBg, 1);
    } else {
      char deltaStr[16];
      snprintf(deltaStr, sizeof(deltaStr), "%s%.2f",
               (hs.deltaSec > 0.005f) ? "+" : "", hs.deltaSec);
      const HudAaFont &df = hudPickFitFont(deltaStr, 576, heroDeltaFonts, 3);
      const int deltaY = 77 + (212 - (int)df.capHeight) / 2;
      if (hs.colorFillOn) {
        hudDrawAaText(canvas, df, deltaStr, SCREEN_WIDTH / 2, deltaY,
                      COLOR_WHITE, boxBg, 1);
      } else {
        hudDrawAaText(canvas, df, deltaStr, SCREEN_WIDTH / 2, deltaY, textCol,
                      boxBg, 1);
      }
    }

    char chronoStr[16];
    uint32_t mins = (uint32_t)hs.elapsedSec / 60;
    float secs = hs.elapsedSec - (mins * 60);
    snprintf(chronoStr, sizeof(chronoStr), "%u:%04.1f", mins, secs);
    drawTriStrip(290, 300, 400, st.type == TYPE_TRACK ? "LAP TIME" : "CHRONO",
                 chronoStr, COLOR_EMERALD, COLOR_WHITE, false, true);
  }

  // ========================================================================
  // VIEW 1: STAGE/LAP CHRONO + 12 MICRO-SECTORS + 3-COL TRI-STRIP (#dView-1)
  // ========================================================================
  else if (hs.activeView == 1) {
    // y=0..18 Top Progress / 12 Micro-Sectors Bar
    canvas.fillRect(0, 0, SCREEN_WIDTH, 18, COLOR_BG);
    if (st.type == TYPE_TRACK) {
      for (int m = 0; m < 12; m++) {
        uint16_t mc =
            (hs.f1MicroSectors[m] == 2)
                ? COLOR_PURPLE
                : ((hs.f1MicroSectors[m] == 1)
                       ? COLOR_EMERALD
                       : ((hs.f1MicroSectors[m] == 3) ? COLOR_RED
                                                      : COLOR_DARK_GRAY));
        canvas.fillRect(m * 50 + 2, 2, 46, 14, hudCol(mc, ng));
      }
    } else {
      float prog = constrain(hs.distMeters / max(100.0f, st.lengthKm * 1000.0f),
                             0.0f, 1.0f);
      int pW = (int)roundf(prog * SCREEN_WIDTH);
      if (pW > 0)
        canvas.fillGradientRect(0, 0, pW, 18, hudCol(COLOR_EMERALD_BRIGHT, ng),
                                hudCol(COLOR_AMBER, ng), lgfx::HLINEAR);
    }
    canvas.drawFastHLine(0, 18, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));

    // y=18..290 Hero Chrono Card
    char ttl[44];
    if (st.type == TYPE_TRACK)
      snprintf(ttl, sizeof(ttl), "%s · LAP %u", st.name, hs.lapNum);
    else
      snprintf(ttl, sizeof(ttl), "%s", st.name);

    // Right: Delta readout + compact badges
    char dTxt[16];
    snprintf(dTxt, sizeof(dTxt), "%+.2f", hs.deltaSec);
    float pThresh = (st.type == TYPE_TRACK) ? 1.0f : 5.0f;
    uint16_t dCol = (hs.deltaSec <= -pThresh)
                        ? COLOR_PURPLE
                        : ((hs.deltaSec <= 0.0f) ? COLOR_EMERALD : COLOR_RED);
    int badgesL = drawHudStatusBadges(586, 28, hs);
    hudDrawAaText(canvas, FONT_NUM_SM, dTxt, badgesL - 10, 24,
                  hudCol(dCol, ng), COLOR_BG, 2);
    int ttlMaxW = badgesL - 10 - hudTextWidth(FONT_NUM_SM, dTxt) - 28;
    static const HudAaFont *const t1Fonts[] = {&FONT_UI_XL, &FONT_UI_LG,
                                               &FONT_UI_MD};
    const HudAaFont &t1f = hudPickFitFont(ttl, max(80, ttlMaxW), t1Fonts, 3);
    canvas.setClipRect(16, 22, max(80, ttlMaxW), 40);
    hudDrawAaText(canvas, t1f, ttl, 18, 26, hudCol(COLOR_AMBER, ng), COLOR_BG,
                  0);
    canvas.clearClipRect();

    char chronoStr[16];
    uint32_t mins = (uint32_t)hs.elapsedSec / 60;
    float secs = hs.elapsedSec - (mins * 60);
    snprintf(chronoStr, sizeof(chronoStr), "%u:%05.2f", mins, secs);
    static const HudAaFont *const c1Fonts[] = {&FONT_NUM_HERO, &FONT_NUM_XL,
                                               &FONT_NUM_LG};
    const HudAaFont &cf = hudPickFitFont(chronoStr, 576, c1Fonts, 3);
    hudDrawAaText(canvas, cf, chronoStr, SCREEN_WIDTH / 2,
                  72 + (170 - (int)cf.capHeight) / 2, hudCol(COLOR_WHITE, ng),
                  COLOR_BG, 1);

    uint8_t sIdx = min((int)hs.stageIdx, (int)STAGE_COUNT - 1);
    float bestS =
        (st.type == TYPE_TRACK)
            ? hs.track.bestLapSec
            : ((hs.bestTimeSec[sIdx] > 0.0f) ? hs.bestTimeSec[sIdx]
                                             : st.targetSec);
    float predS = (st.type == TYPE_TRACK)
                      ? hs.track.predLapSec
                      : max(0.0f, st.targetSec + hs.deltaSec);
    char bestBuf[12], predBuf[12], metaStr[96];
    if (bestS > 0.0f)
      snprintf(bestBuf, sizeof(bestBuf), "%.2fs", bestS);
    else
      snprintf(bestBuf, sizeof(bestBuf), "--.--");
    if (predS > 0.0f)
      snprintf(predBuf, sizeof(predBuf), "%.1fs", predS);
    else
      snprintf(predBuf, sizeof(predBuf), "--.-");
    snprintf(metaStr, sizeof(metaStr),
             "BEST %s  ·  TOP %.0f %s  ·  PRED %s", bestBuf,
             fmtSpeed(hs.topSpeedKph, hs.unitsImperial),
             speedUnitStr(hs.unitsImperial), predBuf);
    static const HudAaFont *const m1Fonts[] = {&FONT_UI_MD, &FONT_UI_SUB,
                                               &FONT_UI_SM};
    const HudAaFont &mf = hudPickFitFont(metaStr, 580, m1Fonts, 3);
    hudDrawAaText(canvas, mf, metaStr, SCREEN_WIDTH / 2, 254,
                  hudCol(COLOR_GRAY, ng), COLOR_BG, 1);

    // y=290..450 3-Col Tri-Strip (5 cols 0..250 | 3 cols 250..400 | 4 cols
    // 400..600)
    char secLbl[20], secVal[20];
    uint16_t secValCol = COLOR_WHITE;
    if (st.type == TYPE_TRACK) {
      int curS = constrain((int)hs.track.lastCrossedIdx + 1, 0, 2);
      snprintf(secLbl, sizeof(secLbl), "SECTOR %d", curS + 1);
      float stVal = (hs.track.curSec[curS] > 0.0f) ? hs.track.curSec[curS]
                                                   : hs.track.bestSec[curS];
      if (stVal > 0.0f)
        snprintf(secVal, sizeof(secVal), "%.1f", stVal);
      else
        snprintf(secVal, sizeof(secVal), "--.-");
      if (hs.track.curSecState[curS] == 2)
        secValCol = COLOR_PURPLE;
      else if (hs.track.curSecState[curS] == 1)
        secValCol = COLOR_EMERALD;
    } else {
      snprintf(secLbl, sizeof(secLbl), "TO NEXT");
      snprintf(secVal, sizeof(secVal), "%.0fm", max(0.0f, preNote.distToNext));
      secValCol = COLOR_WHITE;
    }
    drawTriStrip(290, 250, 400, secLbl, secVal, COLOR_AMBER, secValCol, false,
                 true);

    TrackProEngine::renderBrakeMarkerPopup(canvas, hs);
  }

  // ========================================================================
  // VIEW 2: FULL-SCREEN TURN SPLASH (RALLY/TRACK) OR DRAG HUB (#dView-2)
  // ========================================================================
  else if (hs.activeView == 2) {
    if (st.type == TYPE_DRAG) {
      uint16_t dCol = hudCol(
          hs.drag.falseStart
              ? COLOR_RED
              : (hs.runState == STATE_RUNNING ? COLOR_CYAN : COLOR_EMERALD),
          ng);
      canvas.fillRect(0, 12, SCREEN_WIDTH, SCREEN_HEIGHT - 12, COLOR_BG);

      // Header bar (y=12..62)
      uint16_t pillYlw = hudCol(COLOR_YELLOW, ng);
      canvas.fillRoundRect(14, 20, 148, 34, 6, pillYlw);
      hudDrawAaText(
          canvas, FONT_UI_MD,
          hs.stageIdx == 0 ? "FREE DRAG"
                           : (st.lengthKm > 0.6f ? "1/2 MI DRAG" : "1/4 MI DRAG"),
          88, 28, COLOR_BG, pillYlw, 1);

      const bool isPro = (hs.drag.treeType == TREE_PRO);
      canvas.fillRoundRect(178, 20, 114, 34, 6,
                           hudCol(!isPro ? COLOR_CYAN : COLOR_PANEL, ng));
      canvas.drawRoundRect(178, 20, 114, 34, 6,
                           hudCol(!isPro ? COLOR_WHITE : COLOR_BORDER, ng));
      hudDrawAaText(canvas, FONT_UI_SM, "SPT 0.5s", 235, 31,
                    hudCol(!isPro ? COLOR_BG : COLOR_GRAY, ng),
                    hudCol(!isPro ? COLOR_CYAN : COLOR_PANEL, ng), 1);

      canvas.fillRoundRect(300, 20, 114, 34, 6,
                           hudCol(isPro ? COLOR_YELLOW : COLOR_PANEL, ng));
      canvas.drawRoundRect(300, 20, 114, 34, 6,
                           hudCol(isPro ? COLOR_WHITE : COLOR_BORDER, ng));
      hudDrawAaText(canvas, FONT_UI_SM, "PRO 0.4s", 357, 31,
                    hudCol(isPro ? COLOR_BG : COLOR_GRAY, ng),
                    hudCol(isPro ? COLOR_YELLOW : COLOR_PANEL, ng), 1);

      canvas.fillRoundRect(466, 20, 120, 34, 6, hudCol(COLOR_PANEL, ng));
      canvas.drawRoundRect(466, 20, 120, 34, 6, hudCol(COLOR_BORDER, ng));
      hudDrawAaText(canvas, FONT_UI_MD, "MENU", 526, 28,
                    hudCol(COLOR_WHITE, ng), hudCol(COLOR_PANEL, ng), 1);

      canvas.drawFastHLine(0, 62, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));

      // Twin ET + Trap Cards (y=72..282)
      uint16_t cardBg = hudCol(COLOR_PANEL, ng);
      canvas.fillRoundRect(14, 72, 280, 198, 10, cardBg);
      canvas.drawRoundRect(14, 72, 280, 198, 10, hudCol(COLOR_BORDER, ng));
      canvas.fillRoundRect(306, 72, 280, 198, 10, cardBg);
      canvas.drawRoundRect(306, 72, 280, 198, 10, dCol);

      char buf[96];
      hudDrawAaText(canvas, FONT_UI_SM,
                    hs.unitsImperial ? "0-60 MPH" : "0-100 KPH", 30, 86,
                    hudCol(COLOR_GRAY, ng), cardBg, 0);
      snprintf(buf, sizeof(buf), "%.2fs",
               hs.unitsImperial ? hs.drag.t0_60mph : hs.drag.t0_100kph);
      hudDrawAaText(canvas, FONT_NUM_MD, buf, 30, 112, hudCol(COLOR_WHITE, ng),
                    cardBg, 0);
      hudDrawAaText(canvas, FONT_UI_SM, "60 FT / 100-200", 30, 188,
                    hudCol(COLOR_GRAY, ng), cardBg, 0);
      snprintf(buf, sizeof(buf), "%.2f / %.2f", hs.drag.t60ft,
               hs.drag.t100_200kph);
      hudDrawAaText(canvas, FONT_UI_XL, buf, 30, 214, hudCol(COLOR_CYAN, ng),
                    cardBg, 0);

      hudDrawAaText(
          canvas, FONT_UI_SM,
          hs.stageIdx == 0
              ? (hs.freeGateSeparated && hs.customFinValid[0] ? "FREE GPS ET"
                                                              : "FREE 1/4 ET")
              : (st.lengthKm > 0.6f ? "1/2 MILE ET" : "1/4 MILE ET"),
          322, 86, hudCol(COLOR_GRAY, ng), cardBg, 0);
      snprintf(buf, sizeof(buf), "%.3fs", hs.drag.tQuarter);
      hudDrawAaText(canvas, FONT_NUM_MD, buf, 322, 112, dCol, cardBg, 0);
      hudDrawAaText(canvas, FONT_UI_SM, "1/8 MILE / TRAP", 322, 188,
                    hudCol(COLOR_GRAY, ng), cardBg, 0);
      snprintf(buf, sizeof(buf), "%.3fs @%.0f %s", hs.drag.t1_8th,
               fmtSpeed(hs.drag.trapKph, hs.unitsImperial),
               speedUnitStr(hs.unitsImperial));
      hudDrawAaText(canvas, FONT_UI_XL, buf, 322, 214, hudCol(COLOR_AMBER, ng),
                    cardBg, 0);

      // Progress bar & checkpoints strip (y=282..374)
      canvas.fillRoundRect(14, 282, 572, 90, 10, cardBg);
      canvas.drawRoundRect(14, 282, 572, 90, 10, hudCol(COLOR_BORDER, ng));
      snprintf(
          buf, sizeof(buf),
          "R/T %+.3fs   ·   SLOPE %+.1f%%   ·   PEAK %.2fG   ·   BEST %.2fs",
          hs.drag.hasReaction ? hs.drag.reactionTime : 0.0f, hs.drag.slopePct,
          hs.peakAccelG, hs.bestTimeSec[hs.stageIdx]);
      hudDrawAaText(canvas, FONT_UI_SM, buf, SCREEN_WIDTH / 2, 298,
                    hudCol(COLOR_GRAY, ng), cardBg, 1);
      float dProg = constrain(
          hs.distMeters / max(100.0f, st.lengthKm * 1000.0f), 0.0f, 1.0f);
      canvas.fillRoundRect(30, 328, 540, 20, 6, COLOR_BG);
      int dPw = (int)roundf(dProg * 540.0f);
      if (dPw > 4)
        canvas.fillGradientRect(30, 328, dPw, 20,
                                hudCol(COLOR_EMERALD_BRIGHT, ng),
                                hudCol(COLOR_CYAN, ng), lgfx::HLINEAR);

      // Interactive Bottom Action Bar
      if (hs.runState != STATE_RUNNING) {
        uint16_t em = hudCol(COLOR_EMERALD, ng);
        canvas.fillRoundRect(14, 386, 414, 54, 8, em);
        canvas.drawRoundRect(14, 386, 414, 54, 8, hudCol(COLOR_WHITE, ng));
        hudDrawAaText(canvas, FONT_UI_MD, "STAGE CHRISTMAS TREE (TAP / BTN 2)",
                      221, 404, COLOR_BG, em, 1);
      } else {
        canvas.fillRoundRect(14, 386, 414, 54, 8, cardBg);
        canvas.drawRoundRect(14, 386, 414, 54, 8, hudCol(COLOR_CYAN, ng));
        hudDrawAaText(canvas, FONT_UI_MD, "PASS RUNNING · BTN 3 ABORT", 221,
                      404, hudCol(COLOR_CYAN, ng), cardBg, 1);
      }
      canvas.fillRoundRect(438, 386, 148, 54, 8, cardBg);
      canvas.drawRoundRect(438, 386, 148, 54, 8, hudCol(COLOR_BORDER, ng));
      hudDrawAaText(canvas, FONT_UI_MD, "VIEW >>", 512, 404,
                    hudCol(COLOR_WHITE, ng), cardBg, 1);
    } else {
      const HudDisplayNote &n = preNote;
      bool isRedSev = (strcmp(n.sev, "RED") == 0);
      bool isAmberSev = (strcmp(n.sev, "AMBER") == 0);
      uint16_t sevCol =
          hudCol(isRedSev ? COLOR_RED
                          : (isAmberSev ? COLOR_AMBER : COLOR_EMERALD_BRIGHT),
                 ng);
      uint16_t sevFill =
          hudCol(isRedSev ? COLOR_RED_FILL
                          : (isAmberSev ? COLOR_AMBER_BG : COLOR_EMERALD_FILL),
                 ng);
      uint16_t leftBg = hs.colorFillOn ? sevFill : COLOR_BG;

      // Left 6-col (0..300) Severity Tile + Arrow + Grade
      canvas.fillRect(0, 12, 300, 306, leftBg);
      canvas.drawRect(0, 12, 300, 306, sevCol);
      drawTurnArrow(150, 114, n.dir, hs.colorFillOn ? COLOR_WHITE : sevCol);
      static const HudAaFont *const grFonts[] = {&FONT_NUM_GRADE, &FONT_NUM_MD,
                                                 &FONT_UI_XL};
      const HudAaFont &gf = hudPickFitFont(n.grade, 272, grFonts, 3);
      int gradeY = 298 - (int)gf.capHeight;
      if (hs.colorFillOn) {
        hudDrawAaShadowText(canvas, gf, n.grade, 150, gradeY, COLOR_WHITE,
                            leftBg, 1, 0x0000);
      } else {
        hudDrawAaText(canvas, gf, n.grade, 150, gradeY, sevCol, leftBg, 1);
      }

      // Right 6-col (300..600) Modifier, Badges, Distance & Approach Bar
      canvas.fillRect(300, 12, 300, 306, COLOR_BG);
      canvas.drawFastHLine(300, 12, 300, hudCol(COLOR_BORDER, ng));
      drawHudStatusBadges(588, 20, hs);

      static const HudAaFont *const v2ModFonts[] = {&FONT_UI_XL, &FONT_UI_LG,
                                                    &FONT_UI_MD};
      const HudAaFont &m2f = hudPickFitFont(n.mod, 268, v2ModFonts, 3);
      canvas.setClipRect(316, 48, 272, 62);
      hudDrawAaText(canvas, m2f, n.mod, 318,
                    78 - (int)m2f.capHeight / 2, hudCol(COLOR_WHITE, ng),
                    COLOR_BG, 0);
      canvas.clearClipRect();

      canvas.drawFastHLine(318, 112, 266, hudCol(COLOR_BORDER, ng));
      hudDrawAaText(canvas, FONT_UI_LG, "TO NEXT CORNER", 318, 122,
                    hudCol(COLOR_GRAY, ng), COLOR_BG, 0);

      char distStr[16];
      snprintf(distStr, sizeof(distStr), "%.0fm", n.distToNext);
      static const HudAaFont *const d2Fonts[] = {
          &FONT_NUM_HERO, &FONT_NUM_XL, &FONT_NUM_LG, &FONT_NUM_MD};
      const HudAaFont &d2f = hudPickFitFont(distStr, 266, d2Fonts, 4);
      hudDrawAaText(canvas, d2f, distStr, 584,
                    152 + (120 - (int)d2f.capHeight) / 2,
                    hudCol(COLOR_CYAN, ng), COLOR_BG, 2);

      // Animated approach bar
      float appr = constrain(1.0f - (n.distToNext / 250.0f), 0.08f, 1.0f);
      int barY = (st.type == TYPE_TRACK) ? 276 : 284;
      canvas.fillRoundRect(318, barY, 266, 14, 4,
                           hudCol(COLOR_DARK_GRAY, ng));
      canvas.fillRoundRect(318, barY, (int)roundf(appr * 266.0f), 14, 4,
                           sevCol);
      if (st.type == TYPE_TRACK) {
        char vminBuf[8], vmaxBuf[8], ts[40];
        if (hs.track.vminKph > 0.0f)
          snprintf(vminBuf, sizeof(vminBuf), "%.0f",
                   fmtSpeed(hs.track.vminKph, hs.unitsImperial));
        else
          snprintf(vminBuf, sizeof(vminBuf), "--");
        if (hs.track.vmaxKph > 0.0f)
          snprintf(vmaxBuf, sizeof(vmaxBuf), "%.0f",
                   fmtSpeed(hs.track.vmaxKph, hs.unitsImperial));
        else
          snprintf(vmaxBuf, sizeof(vmaxBuf), "--");
        snprintf(ts, sizeof(ts), "VMIN %s · VMAX %s", vminBuf, vmaxBuf);
        hudDrawAaText(canvas, FONT_UI_SUB, ts, 318, 296,
                      hudCol(COLOR_AMBER, ng), COLOR_BG, 0);
      }

      // Bottom 3-Col Strip (y=318..450)
      char nxtLbl[16] = "NEXT";
      char nxtVal[36] = "CREST";
      if (st.type == TYPE_RALLY) {
        if (n.hasRecceNotes) {
          snprintf(nxtVal, sizeof(nxtVal), "%s", n.nextText);
          drawTriStrip(318, 250, 400, nxtLbl, nxtVal, COLOR_AMBER, COLOR_WHITE,
                       true, true);
        } else if (hs.stageIdx == 0) {
          snprintf(nxtLbl, sizeof(nxtLbl), "FREE MODE");
          if (hs.freeGateSeparated && hs.customFinValid[0] &&
              (hs.gpsFixOk || hs.demoSimOn)) {
            float dFn = hudGpsDistMeters(hs.gpsLat, hs.gpsLon,
                                         hs.customFinLat[0], hs.customFinLon[0]);
            snprintf(nxtVal, sizeof(nxtVal), "FIN %.0fm", dFn);
          } else {
            snprintf(nxtVal, sizeof(nxtVal),
                     hs.freeGateSeparated ? "SEP ST+FIN" : "S/F LOOP");
          }
          drawTriStrip(318, 250, 400, nxtLbl, nxtVal, COLOR_AMBER, COLOR_WHITE,
                       false, true);
        } else {
          uint8_t nxtIdx = (hs.activePacenoteIdx + 1) % PACENOTE_COUNT;
          snprintf(nxtVal, sizeof(nxtVal), "%s %s", PACENOTES[nxtIdx].grade,
                   PACENOTES[nxtIdx].mod);
          drawTriStrip(318, 250, 400, nxtLbl, nxtVal, COLOR_AMBER, COLOR_WHITE,
                       true, true);
        }
      } else {
        snprintf(nxtLbl, sizeof(nxtLbl), "LAP %u", hs.lapNum);
        snprintf(nxtVal, sizeof(nxtVal), "%.0fm", hs.distMeters);
        drawTriStrip(318, 250, 400, nxtLbl, nxtVal, COLOR_AMBER, COLOR_WHITE,
                     false, true);
      }
    }
  }

  // ========================================================================
  // VIEW 3: MOTORSPORT G-METER & FRICTION CIRCLE (#dView-3)
  // ========================================================================
  else if (hs.activeView == 3) {
    uint8_t cr, cg, cb;
    getCombinedGToneRgbEx(hs.longG, hs.latG, hs.evMode, hs.evRegenKw,
                          (float)hs.evMaxRegenKw, hs.evFricG, cr, cg, cb);
    uint16_t combCol = hudCol(rgb888To565(cr, cg, cb), ng);
    float totG = hypotf(hs.latG, hs.longG);

    // Clean single-line 48px Header Bar
    canvas.fillRect(0, 0, SCREEN_WIDTH, 48, COLOR_BG);
    canvas.drawFastHLine(0, 48, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));

    int stW = max(72, hudTextWidth(FONT_UI_SUB, st.name) + 18);
    canvas.fillRoundRect(10, 10, stW, 28, 6, hudCol(COLOR_PANEL, ng));
    canvas.drawRoundRect(10, 10, stW, 28, 6, hudCol(COLOR_BORDER, ng));
    hudDrawAaText(canvas, FONT_UI_SUB, st.name, 10 + stW / 2,
                  10 + (28 - FONT_UI_SUB.capHeight) / 2,
                  hudCol(COLOR_WHITE, ng), hudCol(COLOR_PANEL, ng), 1);

    int bRx = drawHudStatusBadges(590, 13, hs);
    drawStatusPill(bRx, 13, "RST", COLOR_AMBER_BG, COLOR_AMBER, COLOR_AMBER, 50,
                   ng);
    bRx -= (max(50, hudTextWidth(FONT_UI_SUB, "RST") + 14) + 4);
    char gSpd[24];
    if (hs.gear == 0)
      snprintf(gSpd, sizeof(gSpd), "N · %.0f %s",
               fmtSpeed(hs.speedKph, hs.unitsImperial),
               speedUnitStr(hs.unitsImperial));
    else
      snprintf(gSpd, sizeof(gSpd), "G%u · %.0f %s", hs.gear,
               fmtSpeed(hs.speedKph, hs.unitsImperial),
               speedUnitStr(hs.unitsImperial));
    int spdW = hudTextWidth(FONT_UI_SUB, gSpd) + 16;
    drawStatusPill(bRx, 13, gSpd, COLOR_PANEL, COLOR_BORDER, COLOR_CYAN, spdW,
                   ng);
    int gSpdLeft = bRx - spdW - 6;

    const int lblX = 10 + stW + 10;
    const int maxLblW = gSpdLeft - lblX - 6;
    if (maxLblW >= 60) {
      const char *gfTitle = "G-FORCE · BMI088";
      const HudAaFont &gft = (hudTextWidth(FONT_UI_MD, gfTitle) <= maxLblW)
                                 ? FONT_UI_MD
                                 : FONT_UI_SUB;
      canvas.setClipRect(lblX, 10, maxLblW, 28);
      hudDrawAaText(canvas, gft, gfTitle, lblX, 24 - gft.capHeight / 2,
                    hudCol(COLOR_GRAY, ng), COLOR_BG, 0);
      canvas.clearClipRect();
    }

    // Left 7-Col (0..346) Friction Circle + Yaw Rate Footer
    drawFrictionCircle(hs);
    char yawBuf[32];
    snprintf(yawBuf, sizeof(yawBuf), "YAW RATE  %+.1f deg/s", hs.yawRateDps);
    hudDrawAaText(canvas, FONT_UI_MD, yawBuf, 173, 414, hudCol(COLOR_GRAY, ng),
                  COLOR_BG, 1);
    canvas.drawFastVLine(346, 48, SCREEN_HEIGHT - 48, hudCol(COLOR_BORDER, ng));

    // Right 5-Col (356..592): Card 1 (Long G), Card 2 (Lat G), Card 3 (G
    // TOTAL), Card 4 (2x2 Peaks)
    const int rx0 = 356, rw = 236;
    const uint16_t cardBg = hudCol(COLOR_PANEL, ng);
    char buf[32];

    // 1. Longitudinal G Card (y=52..132)
    bool isAcc = (hs.longG < -0.04f), isBrk = (hs.longG > 0.04f);
    float longMag = fabsf(hs.longG);
    uint8_t lr, lg, lb;
    if (isAcc)
      getAccelToneRgb(longMag, lr, lg, lb);
    else
      getBrakeToneRgb(isBrk ? longMag : 0.0f, lr, lg, lb);
    uint16_t longCol =
        hudCol((isAcc || isBrk) ? rgb888To565(lr, lg, lb) : COLOR_GRAY, ng);

    canvas.fillRoundRect(rx0, 52, rw, 80, 8, cardBg);
    canvas.drawRoundRect(rx0, 52, rw, 80, 8, hudCol(COLOR_BORDER, ng));
    const char *longTitle =
        hs.evMode ? (hs.evPowerKw >= 2.0f
                         ? "DRIVE G"
                         : (hs.evRegenKw >= 0.5f ? "EV BRAKE" : "COAST G"))
                  : (isAcc ? "ACCEL G" : "BRAKE G");
    hudDrawAaText(canvas, FONT_UI_LG, longTitle, rx0 + 10, 62, longCol, cardBg,
                  0);
    snprintf(buf, sizeof(buf), "%.2f", longMag);
    hudDrawAaText(canvas, FONT_NUM_SM, buf, rx0 + rw - 10, 56, longCol, cardBg,
                  2);

    canvas.fillRoundRect(rx0 + 10, 99, rw - 20, 10, 3,
                         hudCol(COLOR_DARK_GRAY, ng));
    int midLongX = rx0 + rw / 2;
    int lFill = (int)roundf(constrain(longMag / 1.5f, 0.0f, 1.0f) *
                            (float)(rw / 2 - 12));
    if (lFill > 0) {
      canvas.fillRect(isAcc ? midLongX : (midLongX - lFill), 99, lFill, 10,
                      longCol);
    }
    canvas.fillRect(midLongX - 1, 97, 2, 14, hudCol(COLOR_WHITE, ng));
    hudDrawAaText(canvas, FONT_UI_SUB, "-1.5G BRK", rx0 + 10, 113,
                  hudCol(COLOR_MUTED, ng), cardBg, 0);
    hudDrawAaText(canvas, FONT_UI_SUB, "+1.5G ACC", rx0 + rw - 10, 113,
                  hudCol(COLOR_MUTED, ng), cardBg, 2);

    // 2. Lateral G Card (y=138..218)
    float latMag = fabsf(hs.latG);
    uint8_t ar, ag, ab;
    if (hs.evMode)
      getEvLatToneRgb(latMag, ar, ag, ab);
    else
      getLatToneRgb(latMag, ar, ag, ab);
    uint16_t latCol =
        hudCol((latMag > 0.03f) ? rgb888To565(ar, ag, ab) : COLOR_GRAY, ng);

    canvas.fillRoundRect(rx0, 138, rw, 80, 8, cardBg);
    canvas.drawRoundRect(rx0, 138, rw, 80, 8, hudCol(COLOR_BORDER, ng));
    const char *latLbl = (hs.latG < -0.04f)
                             ? "< LEFT G"
                             : ((hs.latG > 0.04f) ? "RIGHT G >" : "LAT G");
    hudDrawAaText(canvas, FONT_UI_LG, latLbl, rx0 + 10, 148, latCol, cardBg, 0);
    snprintf(buf, sizeof(buf), "%.2f", latMag);
    hudDrawAaText(canvas, FONT_NUM_SM, buf, rx0 + rw - 10, 142, latCol, cardBg,
                  2);

    canvas.fillRoundRect(rx0 + 10, 185, rw - 20, 10, 3,
                         hudCol(COLOR_DARK_GRAY, ng));
    int lLat = (int)roundf(constrain(latMag / 1.5f, 0.0f, 1.0f) *
                           (float)(rw / 2 - 12));
    if (lLat > 0) {
      canvas.fillRect(hs.latG >= 0.0f ? midLongX : (midLongX - lLat), 185, lLat,
                      10, latCol);
    }
    canvas.fillRect(midLongX - 1, 183, 2, 14, hudCol(COLOR_WHITE, ng));
    hudDrawAaText(canvas, FONT_UI_SUB, "1.5G LEFT", rx0 + 10, 199,
                  hudCol(COLOR_MUTED, ng), cardBg, 0);
    hudDrawAaText(canvas, FONT_UI_SUB, "RIGHT 1.5G", rx0 + rw - 10, 199,
                  hudCol(COLOR_MUTED, ng), cardBg, 2);

    // 3. G TOTAL Cyan Card directly below LAT G (y=224..288)
    canvas.fillRoundRect(rx0, 224, rw, 64, 8, hudCol(COLOR_CYAN_BG, ng));
    canvas.drawRoundRect(rx0, 224, rw, 64, 8, hudCol(COLOR_CYAN, ng));
    hudDrawAaText(canvas, FONT_UI_LG, "G TOTAL", rx0 + 12, 244,
                  hudCol(COLOR_CYAN, ng), hudCol(COLOR_CYAN_BG, ng), 0);
    snprintf(buf, sizeof(buf), "%.2fG", totG);
    hudDrawAaText(canvas, FONT_NUM_SM, buf, rx0 + rw - 12, 236, combCol,
                  hudCol(COLOR_CYAN_BG, ng), 2);

    // 4. 2x2 Peak Telemetry Grid (y=294..428 — clears bottom handle safely!)
    auto drawPeakCell = [&](int x, int y, const char *lbl, float val,
                            uint16_t col) {
      canvas.fillRoundRect(x, y, 114, 64, 6, cardBg);
      canvas.drawRoundRect(x, y, 114, 64, 6, hudCol(COLOR_BORDER, ng));
      hudDrawAaText(canvas, FONT_UI_SUB, lbl, x + 8, y + 8,
                    hudCol(COLOR_MUTED, ng), cardBg, 0);
      char pv[16];
      snprintf(pv, sizeof(pv), "%.2fG", val);
      hudDrawAaText(canvas, FONT_UI_XL, pv, x + 8, y + 27, hudCol(col, ng),
                    cardBg, 0);
    };
    drawPeakCell(rx0, 294, "MAX BRK", hs.peakBrakeG, COLOR_RED);
    drawPeakCell(rx0 + 122, 294, "MAX LAT", hs.peakLatMaxG, COLOR_CYAN);
    drawPeakCell(rx0, 364, "MAX ACC", hs.peakAccelG, COLOR_EMERALD);
    drawPeakCell(rx0 + 122, 364, "PEAK G", hs.peakG, COLOR_AMBER);
  }

  // ========================================================================
  // VIEW 4: CAR SENSORS VITALS + TELEMETRY / GNSS / PMU / SD LOG STATS
  // ========================================================================
  else if (hs.activeView == 4) {
    renderView4CarVitals(hs, alerts, alertCount);
  }

  // STATE_FINISHED Post-Run Summary Card (Views 0..2 when no modal overlay
  // open)
  if (hs.runState == STATE_FINISHED && hs.activeView <= 2) {
    uint16_t cardBg = hudCol(COLOR_PANEL, ng);
    canvas.fillRoundRect(80, 126, 440, 186, 12, cardBg);
    canvas.drawRoundRect(80, 126, 440, 186, 12, hudCol(COLOR_EMERALD, ng));
    hudDrawAaText(canvas, FONT_UI_MD, "RUN FINISHED SUMMARY", SCREEN_WIDTH / 2,
                  140, hudCol(COLOR_EMERALD, ng), cardBg, 1);

    char fBuf[40];
    uint32_t fMin = (uint32_t)hs.lastFinishSec / 60;
    float fSec = hs.lastFinishSec - (fMin * 60);
    if (fMin > 0)
      snprintf(fBuf, sizeof(fBuf), "%u:%05.2f (%+.2fs)", fMin, fSec,
               hs.lastFinishDelta);
    else
      snprintf(fBuf, sizeof(fBuf), "%.2fs (%+.2fs)", hs.lastFinishSec,
               hs.lastFinishDelta);
    hudDrawAaText(canvas, FONT_UI_XL, fBuf, SCREEN_WIDTH / 2, 174,
                  hudCol(COLOR_WHITE, ng), cardBg, 1);

    snprintf(fBuf, sizeof(fBuf), "TOP %.0f %s  ·  BEST %.2fs",
             fmtSpeed(hs.topSpeedKph, hs.unitsImperial),
             speedUnitStr(hs.unitsImperial),
             hs.bestTimeSec[min((int)hs.stageIdx, (int)STAGE_COUNT - 1)]);
    hudDrawAaText(canvas, FONT_UI_MD, fBuf, SCREEN_WIDTH / 2, 224,
                  hudCol(COLOR_CYAN, ng), cardBg, 1);

    uint16_t emBg = hudCol(COLOR_EMERALD_BG, ng);
    canvas.fillRoundRect(140, 260, 320, 36, 8, emBg);
    canvas.drawRoundRect(140, 260, 320, 36, 8, hudCol(COLOR_EMERALD, ng));
    hudDrawAaText(canvas, FONT_UI_MD, "BTN2 / TAP: RESTART", SCREEN_WIDTH / 2,
                  269, hudCol(COLOR_EMERALD, ng), emBg, 1);
  }

#if !HUD_TESTING_DISABLE_ERRORS
  // Boot Abnormal Reset Warning Banner (suppressed during bench testing)
  if (!hs.faultBannerDismissed) {
    const char *rStr =
        (hs.lastResetReason == ESP_RST_BROWNOUT)
            ? "BROWNOUT"
            : ((hs.lastResetReason == ESP_RST_PANIC) ? "PANIC" : "WDT");
    char wBuf[64];
    snprintf(wBuf, sizeof(wBuf), "RESET WARN (%s) W%u B%u P%u - TAP", rStr,
             hs.wdtResetCount, hs.brownoutCount, hs.panicResetCount);
    uint16_t rbBg = hudCol(COLOR_RED_BG, ng);
    canvas.fillRoundRect(20, 44, 560, 44, 8, rbBg);
    canvas.drawRoundRect(20, 44, 560, 44, 8, hudCol(COLOR_RED, ng));
    hudDrawAaText(canvas, FONT_UI_MD, wBuf, SCREEN_WIDTH / 2, 57,
                  hudCol(COLOR_RED, ng), rbBg, 1);
  }

  // Car-Ignition USB Auto-Sleep 15s Cancelable Countdown Banner
  if (hs.ignSleepActive) {
    canvas.fillRoundRect(46, 152, 508, 140, 12, COLOR_BG);
    canvas.drawRoundRect(46, 152, 508, 140, 12, hudCol(COLOR_AMBER, ng));
    hudDrawAaText(canvas, FONT_UI_MD, "USB / IGNITION POWER REMOVED",
                  SCREEN_WIDTH / 2, 168, hudCol(COLOR_AMBER, ng), COLOR_BG, 1);

    char sBuf[28];
    snprintf(sBuf, sizeof(sBuf), "SLEEP IN %dS",
             max(1, (int)ceilf(hs.ignSleepRemSec)));
    hudDrawAaText(canvas, FONT_NUM_SM, sBuf, SCREEN_WIDTH / 2, 200,
                  hudCol(COLOR_RED, ng), COLOR_BG, 1);
    hudDrawAaText(canvas, FONT_UI_MD, "ANY BUTTON OR TAP TO CANCEL",
                  SCREEN_WIDTH / 2, 258, hudCol(COLOR_WHITE, ng), COLOR_BG, 1);
  }
#endif

  // Sensor Alert Cue Pill (Views 0..3) & Out-of-Range Popup Modal
  drawSensorCuePill(hs, alerts, alertCount);
  renderSensorAlarmPopup(hs, alerts, alertCount);

  // Subtle Touch Edge Handles & Left Launch/Stop Rail (non-cluttering cues)
  if (hs.activeView <= 4 && hs.runState != STATE_STAGING_COUNTDOWN && !hs.alarmPopupVisible) {
    // Top pull handle -> Settings Menu
    int topHandleY = (hs.activeView == 1) ? 20 : ((hs.activeView >= 3) ? 2 : 14);
    canvas.fillRoundRect(272, topHandleY, 56, 3, 2, hudCol(COLOR_MUTED, ng));

    // Bottom pull handle -> Recce Mode (except Drag stages)
    if (st.type != TYPE_DRAG) {
      canvas.fillRoundRect(272, 444, 56, 3, 2, hudCol(COLOR_EMERALD_BRIGHT, ng));
    }

    // Clear Start-Procedure pill when IDLE/FINISHED (Views 0..2), Stop rail when RUNNING
    if (hs.activeView <= 2 && !(hs.activeView == 2 && st.type == TYPE_DRAG)) {
      if (hs.runState == STATE_IDLE || hs.runState == STATE_FINISHED) {
        const char *stBtnLbl = (st.type == TYPE_TRACK) ? "> F1 5s" : "> WRC 5s";
        uint16_t railBg = hudCol(st.type == TYPE_TRACK ? COLOR_RED_FILL : COLOR_EMERALD_FILL, ng);
        uint16_t railBrd = hudCol(st.type == TYPE_TRACK ? COLOR_RED : COLOR_EMERALD_BRIGHT, ng);
        if (hs.activeView == 2) {
          canvas.fillRoundRect(316, 15, 118, 28, 6, railBg);
          canvas.drawRoundRect(316, 15, 118, 28, 6, railBrd);
          hudDrawAaText(canvas, FONT_UI_SM, stBtnLbl, 375, 22, COLOR_WHITE, railBg, 1);
        } else {
          canvas.fillRoundRect(6, 154, 102, 44, 7, railBg);
          canvas.drawRoundRect(6, 154, 102, 44, 7, railBrd);
          hudDrawAaText(canvas, FONT_UI_MD, stBtnLbl, 57, 167, COLOR_WHITE, railBg, 1);
        }
      } else if (hs.runState == STATE_RUNNING) {
        uint16_t stopBg = hudCol(COLOR_RED_BG, ng);
        canvas.fillRoundRect(2, 166, 20, 56, 5, stopBg);
        canvas.drawRoundRect(2, 166, 20, 56, 5, hudCol(COLOR_RED, ng));
        canvas.fillRect(7, 185, 4, 18, hudCol(COLOR_RED, ng));
        canvas.fillRect(13, 185, 4, 18, hudCol(COLOR_RED, ng));
      }
    }
  }

  // Debug Overlay Strip (bottom overlay when enabled in 3. DEBUG)
  renderDebugHudOverlay(hs);

  // Active Toast Overlay
  if (hs.toastText[0] && millis() < hs.toastExpireMs) {
    uint16_t tBg = hudCol(hs.toastColor, ng);
    canvas.fillRoundRect(110, 396, 380, 40, 8, tBg);
    hudDrawAaText(canvas, FONT_UI_MD, hs.toastText, SCREEN_WIDTH / 2, 407,
                  COLOR_BG, tBg, 1);
  }
}

static void renderTouchCalOverlay() {
  if (!s_canvasReady)
    return;
  canvas.fillScreen(COLOR_BG);
  // 1px outer frame to verify edge-to-edge bezel touch mapping
  canvas.drawRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, COLOR_BORDER);
  canvas.drawRect(10, 10, SCREEN_WIDTH - 20, SCREEN_HEIGHT - 20, 0x2104);

  auto drawCrosshair = [&](int16_t cx, int16_t cy, uint16_t col,
                           bool holding) {
    canvas.drawCircle(cx, cy, holding ? 22 : 18, col);
    canvas.drawCircle(cx, cy, 8, COLOR_WHITE);
    canvas.drawLine(cx - 28, cy, cx + 28, cy, col);
    canvas.drawLine(cx, cy - 28, cx, cy + 28, col);
    canvas.fillCircle(cx, cy, 3, col);
  };

  if (s_touchCalStep == 1 || s_touchCalStep == 2) {
    const int16_t tx = (s_touchCalStep == 1) ? TOUCH_CAL_PT0_X : TOUCH_CAL_PT1_X;
    const int16_t ty = (s_touchCalStep == 1) ? TOUCH_CAL_PT0_Y : TOUCH_CAL_PT1_Y;
    const bool holding = (!s_touchCalWaitRelease && s_touchCalTouchDown &&
                          s_touchCalAccN > 0);
    drawCrosshair(tx, ty, holding ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, holding);

    hudDrawAaText(canvas, FONT_UI_LG,
                  s_touchCalStep == 1 ? "TOUCH CALIBRATION (1/2)"
                                      : "TOUCH CALIBRATION (2/2)",
                  SCREEN_WIDTH / 2, 138, COLOR_WHITE, COLOR_BG, 1);
    hudDrawAaText(
        canvas, FONT_UI_MD,
        s_touchCalWaitRelease
            ? "LIFT FINGER, THEN HOLD THE (+) TARGET"
            : (holding ? "HOLD STEADY..."
                       : (s_touchCalStep == 1 ? "PRESS & HOLD TOP-LEFT (+)"
                                              : "PRESS & HOLD BOTTOM-RIGHT (+)")),
        SCREEN_WIDTH / 2, 182, holding ? COLOR_EMERALD_BRIGHT : COLOR_CYAN,
        COLOR_BG, 1);

    if (holding) {
      int pct = constrain((int)(s_touchCalAccN * 14U), 8, 100);
      canvas.drawRoundRect(180, 224, 240, 16, 6, COLOR_CYAN);
      canvas.fillRoundRect(182, 226, (236 * pct) / 100, 12, 5,
                           COLOR_EMERALD_BRIGHT);
    }

    char rawBuf[84];
    snprintf(rawBuf, sizeof(rawBuf), "RAW: %d, %d  |  CUR BOUNDS [%d..%d, %d..%d]",
             s_lastRawTouchX, s_lastRawTouchY, s_touchCal.xMin, s_touchCal.xMax,
             s_touchCal.yMin, s_touchCal.yMax);
    hudDrawAaText(canvas, FONT_UI_SM, rawBuf, SCREEN_WIDTH / 2, 268,
                  COLOR_MUTED, COLOR_BG, 1);

    // Place CANCEL away from whichever corner target is active
    const int bx = (s_touchCalStep == 1) ? 200 : 24;
    const int bw = (s_touchCalStep == 1) ? 200 : 156;
    canvas.fillRoundRect(bx, 386, bw, 46, 8, COLOR_PANEL);
    canvas.drawRoundRect(bx, 386, bw, 46, 8, COLOR_RED);
    hudDrawAaText(canvas, FONT_UI_MD, "CANCEL", bx + bw / 2, 398, COLOR_RED,
                  COLOR_PANEL, 1);
  } else {
    // Step 3: Live Verification & Test Crosshair
    drawCrosshair(SCREEN_WIDTH / 2, SCREEN_HEIGHT / 2, COLOR_AMBER, false);
    hudDrawAaText(canvas, FONT_UI_LG, "CALIBRATION VERIFY (DRAG / TAP)",
                  SCREEN_WIDTH / 2, 42, COLOR_EMERALD_BRIGHT, COLOR_BG, 1);

    char errBuf[20];
    if (s_touchCalLastErrPx >= 0) {
      snprintf(errBuf, sizeof(errBuf), "%dpx", s_touchCalLastErrPx);
    } else {
      snprintf(errBuf, sizeof(errBuf), "TAP (+) CENTER");
    }
    char calLine[80];
    snprintf(calLine, sizeof(calLine),
             "X[%d..%d]  Y[%d..%d]  |  CENTER ERR: %s", s_touchCal.xMin,
             s_touchCal.xMax, s_touchCal.yMin, s_touchCal.yMax, errBuf);
    hudDrawAaText(canvas, FONT_UI_SM, calLine, SCREEN_WIDTH / 2, 82,
                  COLOR_WHITE, COLOR_BG, 1);

    char coordLine[64];
    snprintf(coordLine, sizeof(coordLine), "RAW (%d, %d)  ->  SCREEN (%d, %d)",
             s_lastRawTouchX, s_lastRawTouchY, s_lastCalTouchX,
             s_lastCalTouchY);
    hudDrawAaText(canvas, FONT_UI_MD, coordLine, SCREEN_WIDTH / 2, 114,
                  COLOR_CYAN, COLOR_BG, 1);

    if (s_touchCalTouchDown && s_lastCalTouchX >= 0 && s_lastCalTouchY >= 0) {
      canvas.fillCircle(s_lastCalTouchX, s_lastCalTouchY, 9,
                        COLOR_EMERALD_BRIGHT);
      canvas.drawCircle(s_lastCalTouchX, s_lastCalTouchY, 16, COLOR_CYAN);
      canvas.drawLine(s_lastCalTouchX - 24, s_lastCalTouchY,
                      s_lastCalTouchX + 24, s_lastCalTouchY, COLOR_CYAN);
      canvas.drawLine(s_lastCalTouchX, s_lastCalTouchY - 24,
                      s_lastCalTouchX, s_lastCalTouchY + 24, COLOR_CYAN);
    }

    canvas.fillRoundRect(24, 386, 170, 46, 8, COLOR_PANEL);
    canvas.drawRoundRect(24, 386, 170, 46, 8, COLOR_AMBER);
    hudDrawAaText(canvas, FONT_UI_MD, "REDO", 109, 398, COLOR_AMBER,
                  COLOR_PANEL, 1);

    canvas.fillRoundRect(406, 386, 170, 46, 8, COLOR_EMERALD_BG);
    canvas.drawRoundRect(406, 386, 170, 46, 8, COLOR_EMERALD_BRIGHT);
    hudDrawAaText(canvas, FONT_UI_MD, "SAVE & DONE", 491, 398,
                  COLOR_EMERALD_BRIGHT, COLOR_EMERALD_BG, 1);
  }
}

void renderDisplayFrame(const HUDState &hs, const HudDisplayNote &preNote) {
  if (s_touchCalStep > 0) {
    renderTouchCalOverlay();
    s_canvasHasLiveFrame = false;
    pushCanvasToAmoled();
    return;
  }
  renderDisplayScene(hs, preNote);
  drawHoldPreviewOverlay(hs);
  s_canvasHasLiveFrame = true;
  pushCanvasToAmoled();
}

// ============================================================================
// DIODE-MATRIX BUTTON SCANNER & CAPACITIVE TOUCH INPUT
// ============================================================================
static bool cancelSleepOrFaultBannerLocked() {
  if (S.ignSleepActive) {
    S.ignSleepActive = false;
    S.ignSleepDismissed = true;
    S.ignSleepRemSec = 0.0f;
    showHudToast("AUTO-SLEEP CANCELED", COLOR_CYAN, 1100);
    return true;
  }
  if (!S.faultBannerDismissed) {
    S.faultBannerDismissed = true;
    showHudToast("RESET WARN DISMISSED", COLOR_CYAN, 900);
    return true;
  }
  return false;
}

static inline int hudMenuMaxItems(MenuTab tab) {
  if (tab == TAB_STAGES)
    return STAGE_COUNT;
  if (tab == TAB_SETUP)
    return SETUP_ITEM_COUNT;
  return 14;
}

static void hudSetAudioVolumeLocked(int newPct, bool playPreview = true) {
  uint8_t clamped = (uint8_t)constrain(newPct, 0, 100);
  S.audioVolumePct = clamped;
  if (clamped > 0) {
    S.lastNonZeroVolPct = clamped;
    if (S.audioMode == AUDIO_MUTED)
      S.audioMode = AUDIO_ALL_ON;
  } else {
    AudioEngine::instance().stopAll();
  }
  s_saveSettingsReq = true;
  if (clamped == 0) {
    showHudToast("SPK VOLUME 0% (SILENT)", hudCol(COLOR_RED), 900);
  } else {
    char msg[24];
    snprintf(msg, sizeof(msg), "SPEAKER VOL %u%%", (unsigned)clamped);
    showHudToast(msg, hudCol(COLOR_EMERALD), 850);
    if (playPreview && S.audioMode != AUDIO_MUTED)
      AudioEngine::instance().playVolumePreviewBeep();
  }
}

static void hudCycleVolumePresetLocked() {
  static const uint8_t kVolPresets[] = {100, 75, 50, 25, 0};
  uint8_t nextVol = 100;
  for (uint8_t p : kVolPresets) {
    if (p < S.audioVolumePct) {
      nextVol = p;
      break;
    }
  }
  hudSetAudioVolumeLocked(nextVol, true);
}

static void hudCycleAudioModeLocked() {
  S.audioMode = (AudioMode)((S.audioMode + 1) % 4);
  if (S.audioMode == AUDIO_MUTED) {
    AudioEngine::instance().stopAll();
  } else if (S.audioVolumePct == 0) {
    S.audioVolumePct = (S.lastNonZeroVolPct > 0) ? S.lastNonZeroVolPct : 75;
  }
  s_saveSettingsReq = true;
  static const char *kModeToast[4] = {"AUDIO: ALL ON", "AUDIO: MUTED",
                                      "AUDIO: BEEP ONLY", "AUDIO: VOICE ONLY"};
  showHudToast(kModeToast[(uint8_t)S.audioMode],
               hudCol(S.audioMode == AUDIO_MUTED ? COLOR_AMBER : COLOR_CYAN),
               1000);
}

static void maybeAutoScanPhoneTabLocked() {
  if (S.bleTab == BLE_TAB_PHONE && S.phone.state == PHN_UNPAIRED &&
      S.phone.candidateCount == 0 &&
      !BleRadioCoordinator::instance().isScanning()) {
    queueDeferredBleOp(DEF_PHN_SCAN, 4);
  }
}

void executeShortTap(uint8_t btnIdx) {
  if (s_touchCalStep > 0) {
    if (s_touchCalStep == 3)
      s_saveSettingsReq = true;
    s_touchCalStep = 0;
    s_touchCalTouchDown = false;
    showHudToast("TOUCH CAL CLOSED", COLOR_CYAN, 800);
    return;
  }
  if (cancelSleepOrFaultBannerLocked())
    return;
  if (btnIdx == 0) { // BTN 1 (GPIO 38): View Cycle / Menu Nav / Recce Mod Page
    if (S.recce.active) {
      S.recce.modPage = (S.recce.modPage + 1) & 0x03;
      return;
    }
    if (S.bleOverlayOpen) {
      if (S.bleTab == BLE_TAB_OBD) {
        if (S.bleCandidateCount > 0)
          S.bleFocusIdx = (S.bleFocusIdx + 1) % S.bleCandidateCount;
      } else if (S.bleTab == BLE_TAB_PHONE) {
        if (S.phone.state != PHN_LINKED && S.phone.candidateCount > 0)
          S.phone.focusIdx = (S.phone.focusIdx + 1) % S.phone.candidateCount;
        else
          queueDeferredBleOp(DEF_PHN_TOGGLE_ROUTE);
      } else {
        if (S.cam.state == CAM_LINKED && S.cam.recording)
          CamBleEngine::instance().triggerHiLight("BTN1");
        else if (S.cam.candidateCount > 0)
          S.cam.focusIdx = (S.cam.focusIdx + 1) % S.cam.candidateCount;
        else
          queueDeferredBleOp(DEF_CAM_TOGGLE_AUTOREC);
      }
      return;
    }
    if (S.menuOpen) {
      int maxItems = hudMenuMaxItems(S.menuTab);
      S.menuFocusIdx = (S.menuFocusIdx + 1) % maxItems;
      return;
    }
    if (S.timeslipOpen) {
      S.timeslipOpen = false;
      S.menuOpen = true;
      S.menuTab = TAB_STAGES;
      return;
    }
    cycleDrivingView(+1);
    AudioEngine::instance().enqueueTone(1950, 22, 0.25f, 1, 0, false);
  } else if (btnIdx ==
             1) { // BTN 2 (RTC_GPIO 21): Start / Apply / Drag Launch / Mark
    if (S.recce.active) {
      RecceEngine::instance().commitManualNote();
      return;
    }
    if (S.bleOverlayOpen) {
      if (S.bleTab == BLE_TAB_OBD) {
        if (S.bleState == BLE_LIST && S.bleCandidateCount > 0)
          queueDeferredBleOp(DEF_OBD_CONNECT_CAND, S.bleFocusIdx);
        else
          queueDeferredBleOp(DEF_OBD_SCAN, 4);
      } else if (S.bleTab == BLE_TAB_PHONE) {
        if (S.phone.state == PHN_LINKED)
          queueDeferredBleOp(DEF_PHN_TOGGLE_OUT);
        else if (S.phone.candidateCount > 0 && S.phone.state != PHN_CONNECTING)
          queueDeferredBleOp(DEF_PHN_CONNECT_CAND, S.phone.focusIdx);
        else
          queueDeferredBleOp(DEF_PHN_SCAN, 4);
      } else {
        if (S.cam.state == CAM_LINKED) {
          if (S.cam.recording)
            CamBleEngine::instance().stopRecording("BTN2");
          else
            CamBleEngine::instance().startRecording("BTN2");
        } else if (S.cam.candidateCount > 0 && S.cam.state != CAM_CONNECTING &&
                   S.cam.state != CAM_ADV_INSTA) {
          queueDeferredBleOp(DEF_CAM_CONNECT_CAND, S.cam.focusIdx);
        } else {
          queueDeferredBleOp(DEF_CAM_SCAN, 4);
        }
      }
      return;
    }
    if (S.menuOpen) {
      if (S.menuTab == TAB_STAGES) {
        selectStage((uint8_t)S.menuFocusIdx);
        S.menuOpen = false;
      } else if (S.menuTab == TAB_SETUP) {
        switch (S.menuFocusIdx) {
        case 0:
          S.dataSource =
              (S.dataSource == SRC_OBD_GPS) ? SRC_GPS_ONLY : SRC_OBD_GPS;
          break;
        case 1:
          if (S.evMode) {
            uint8_t nextEv = (uint8_t)((S.evPresetIdx + 1) % EV_PRESET_COUNT);
            hudApplyEvPresetLocked(nextEv);
            showHudToast(EV_VEHICLE_PRESETS[nextEv].name, COLOR_SKY, 1000);
          } else {
            uint8_t next = 0;
            for (uint8_t i = 0; i < REDLINE_PRESET_COUNT; i++)
              if (REDLINE_PRESETS[i] == S.redlineRpm) {
                next = (i + 1) % REDLINE_PRESET_COUNT;
                break;
              }
            S.redlineRpm = REDLINE_PRESETS[next];
            S.shiftStartRpm = (uint16_t)(S.redlineRpm * 0.82f);
          }
          break;
        case 2:
          if (!S.evMode && S.shiftLightsOn) {
            S.shiftLightsOn = false;
            showHudToast("ICE SHIFT LIGHTS OFF", COLOR_GRAY, 1000);
          } else if (!S.evMode && !S.shiftLightsOn) {
            S.evMode = true;
            S.evTelemetrySource = EV_SRC_IMU_FUSION;
            hudApplyEvPresetLocked(S.evPresetIdx);
            showHudToast("EV MODE: UNIV IMU", COLOR_SKY, 1100);
          } else if (S.evMode && S.evTelemetrySource == EV_SRC_IMU_FUSION) {
            S.evTelemetrySource = EV_SRC_OBD_HV_CAN;
            showHudToast("EV MODE: HV CAN/UDS", COLOR_CYAN, 1100);
          } else {
            S.evMode = false;
            S.shiftLightsOn = true;
            showHudToast("ICE MODE: SHIFT STROBE", COLOR_AMBER, 1100);
          }
          break;
        case 3:
          if (S.evMode) {
            S.evSideLedStyle = (S.evSideLedStyle == EV_TOWERS_OPPOSE)
                                   ? EV_TOWERS_STACKED
                                   : EV_TOWERS_OPPOSE;
            showHudToast(S.evSideLedStyle == EV_TOWERS_OPPOSE
                             ? "EV LEDS: OPPOSE"
                             : "EV LEDS: STACKED",
                         COLOR_SKY, 950);
          } else {
            S.sideLedMode = (S.sideLedMode == SIDE_RPM_LADDER)
                                ? SIDE_G_METERS
                                : SIDE_RPM_LADDER;
            showHudToast(S.sideLedMode == SIDE_RPM_LADDER
                             ? "SIDE LEDS: RPM LADDER"
                             : "SIDE LEDS: G-BARS",
                         COLOR_AMBER, 950);
          }
          break;
        case 4:
          S.deltaLedMode =
              (S.deltaLedMode == DELTA_LEFT) ? DELTA_SIDES : DELTA_LEFT;
          S.deltaLedCenterOut = (S.deltaLedMode == DELTA_SIDES);
          showHudToast(S.deltaLedMode == DELTA_LEFT ? "DELTA BAR: L -> R"
                                                    : "DELTA BAR: SIDES",
                       COLOR_CYAN, 950);
          break;
        case 5:
          S.lowBattAutoDimmed = false;
          S.scrBrightIdx = (S.scrBrightIdx + 1) % 3;
          break;
        case 6:
          S.ledBrightIdx = (S.ledBrightIdx + 1) % 3;
          break;
        case 7:
          S.unitsImperial = !S.unitsImperial;
          break;
        case 8:
          hudCycleAudioModeLocked();
          break;
        case 9:
          S.nightStageOn = !S.nightStageOn;
          showHudToast(S.nightStageOn ? "NIGHT STAGE AMBER" : "DAY RGB MODE",
                       hudCol(COLOR_AMBER), 1000);
          break;
        case SETUP_IDX_VOLUME:
          hudCycleVolumePresetLocked();
          break;
        case SETUP_IDX_BLE:
          S.menuOpen = false;
          S.bleOverlayOpen = true;
          break;
        case SETUP_IDX_SLEEP:
          if (!s_sleepConfirmArmed) {
            s_sleepConfirmArmed = true;
            showHudToast("TAP AGAIN TO SLEEP", COLOR_RED, 1600);
            return;
          }
          s_sleepConfirmArmed = false;
          s_saveSettingsReq = true;
          s_sleepRequested = true;
          return;
        }
        s_saveSettingsReq = true;
      } else {
        switch (S.menuFocusIdx) {
        case 0:
          S.demoSimOn = !S.demoSimOn;
          S.gpsFixOk = S.demoSimOn ? true
                                   : (S.ubloxOnline && g_lastGnssRxMs != 0 &&
                                      (millis() - g_lastGnssRxMs) < 1500);
          if (!S.demoSimOn && S.vehSimPreset == VEH_SIM_NORM &&
              !isObdActiveState(S)) {
            S.sensorValidMask = 0;
          }
          if (hudResolveStage(S).type == TYPE_TRACK) {
            TrackProEngine::instance().resetSessionForStage(S.stageIdx);
          }
          break;
        case 1:
          s_zeroImuReq = true;
          S.longG = S.latG = S.peakG = S.peakLongG = S.peakLatG = S.peakAccelG =
              S.peakBrakeG = S.peakLatMaxG = 0.0f;
          showHudToast("IMU & G ZEROED", hudCol(COLOR_CYAN), 1100);
          break;
        case 2:
          S.debugHud = !S.debugHud;
          s_saveSettingsReq = true;
          showHudToast(S.debugHud ? "DEBUG OVERLAY ON" : "DEBUG OVERLAY OFF",
                       hudCol(COLOR_CYAN), 950);
          break;
        case 3:
          S.menuOpen = false;
          S.bleOverlayOpen = true;
          break;
        case 4:
          if (hudResolveStage(S).type == TYPE_DRAG) {
            S.drag.treeType =
                (S.drag.treeType == TREE_PRO) ? TREE_SPORTSMAN : TREE_PRO;
            s_saveSettingsReq = true;
            showHudToast(S.drag.treeType == TREE_PRO ? "DRAG TREE: PRO 0.4s"
                                                     : "DRAG TREE: SPORTSMAN",
                         hudCol(COLOR_AMBER), 1000);
          } else {
            TrackProEngine::instance().toggleStint();
          }
          break;
        case 5: {
          VehHealthSimPreset nextPreset =
              (VehHealthSimPreset)(((int)S.vehSimPreset + 1) % 5);
          hudSetVehHealthPresetLocked(nextPreset);
          static const char *const SIM_TOAST[5] = {
              "FAULT SIM: NORMAL", "FAULT SIM: COLD LIMIT", "FAULT SIM: WARN",
              "FAULT SIM: CRIT + DTC", "FAULT SIM: TIRE / BRK"};
          showHudToast(
              SIM_TOAST[nextPreset],
              nextPreset == VEH_SIM_NORM
                  ? COLOR_EMERALD
                  : (nextPreset == VEH_SIM_CRIT ? COLOR_RED : COLOR_AMBER),
              1100);
          break;
        }
        case 6:
          if (!S.manualAbs && !S.manualEsc && !S.manualTc &&
              !S.chassisAidDemoOn) {
            S.manualAbs = true;
            showHudToast("ABS FLASH TEST", COLOR_RED, 900);
          } else if (S.manualAbs && !S.manualEsc && !S.manualTc) {
            S.manualAbs = false;
            S.manualEsc = true;
            showHudToast("ESC FLASH TEST", COLOR_YELLOW, 900);
          } else if (S.manualEsc && !S.manualTc) {
            S.manualEsc = false;
            S.manualTc = true;
            showHudToast("TC FLASH TEST", COLOR_BLUE, 900);
          } else if (S.manualTc && !S.manualAbs) {
            S.manualAbs = S.manualEsc = S.manualTc = true;
            showHudToast("ABS+ESC+TC ALL FLASH", COLOR_CYAN, 900);
          } else if (S.manualAbs && S.manualEsc && S.manualTc) {
            S.manualAbs = S.manualEsc = S.manualTc = false;
            S.chassisAidDemoOn = true;
            showHudToast("CHASSIS AIDS: AUTO CYC", COLOR_EMERALD, 900);
          } else {
            S.manualAbs = S.manualEsc = S.manualTc = S.chassisAidDemoOn = false;
            showHudToast("CHASSIS AIDS: OFF", COLOR_GRAY, 900);
          }
          break;
        case 7:
          hudRequestObdDtcClear();
          S.dtcCount = 0;
          S.vehSimPreset = VEH_SIM_NORM;
          S.alarmForceOpen = false;
          S.alarmPopupVisible = false;
          S.alarmAckHash = 0;
          S.alarmPopupHash = 0;
          s_clearFaultsReq = true;
          showHudToast("DTCS & FAULT LOGS CLEARED", COLOR_CYAN, 1100);
          break;
        case 8:
          AudioEngine::instance().enqueuePacenote(80, "R", 4, "CAUTION|CREST",
                                                  true);
          break;
        case 9:
          if (hudResolveStage(S).type == TYPE_TRACK) {
            S.menuOpen = false;
            TrackProEngine::instance().armBrakeZoneDemo();
          } else {
            S.shiftPreTestRpm = S.rpm;
            S.rpm = S.redlineRpm;
            S.shiftTestTimerSec = 3.0f;
            S.menuOpen = false;
            showHudToast("SHIFT LIGHT SWEEP", hudCol(COLOR_AMBER), 1100);
          }
          break;
        case 10:
          S.ledTestTimerSec = 4.0f;
          break;
        case 11:
          s_reprobeBattReq = true;
          showHudToast("SY6970 PMU BATTERY PROBED", hudCol(COLOR_CYAN), 1100);
          break;
        case 12:
          startTouchCalibrationLocked();
          break;
        case 13:
          resetTouchCalibrationLocked();
          break;
        }
      }
      return;
    }
    if (S.timeslipOpen) {
      S.timeslipOpen = false;
      startStageCountdown();
      return;
    }
    if (S.runState == STATE_STAGING_COUNTDOWN) {
      if (hudResolveStage(S).type == TYPE_DRAG && S.drag.treeHoldWaiting) {
        DragTimer::instance().beginLightSequence();
      } else {
        releaseStageLaunchNow();
      }
    } else if (S.runState == STATE_IDLE || S.runState == STATE_FINISHED) {
      startStageCountdown();
    } else if (hudResolveStage(S).type == TYPE_TRACK) {
      S.track.pitLimiterOn = !S.track.pitLimiterOn;
      showHudToast(S.track.pitLimiterOn ? "PIT LIMITER ON (60)"
                                        : "PIT LIMITER OFF",
                   hudCol(COLOR_CYAN), 1000);
    } else {
      cycleDrivingView(-1);
      AudioEngine::instance().enqueueTone(1750, 22, 0.22f, 1, 0, false);
    }
  } else if (btnIdx ==
             2) { // BTN 3 (Diode Matrix GPIO 38 + 21): Menu / Exit / Abort
    if (S.recce.active) {
      RecceEngine::instance().exitRecce();
      return;
    }
    if (S.bleOverlayOpen) {
      if (S.bleTab == BLE_TAB_OBD) {
        S.bleTab = BLE_TAB_PHONE;
        maybeAutoScanPhoneTabLocked();
      } else if (S.bleTab == BLE_TAB_PHONE)
        S.bleTab = BLE_TAB_CAM;
      else {
        S.bleTab = BLE_TAB_OBD;
        S.bleOverlayOpen = false;
      }
      return;
    }
    if (S.timeslipOpen) {
      S.timeslipOpen = false;
      S.runState = STATE_IDLE;
      return;
    }
    if (S.runState == STATE_STAGING_COUNTDOWN) {
      stopActiveStageRunLocked("COUNTDOWN ABORTED");
      return;
    }
    if (S.menuOpen) {
      if (S.menuTab == TAB_DEBUG) {
        S.menuOpen = false;
      } else {
        S.menuTab = (MenuTab)((int)S.menuTab + 1);
        S.menuFocusIdx = 0;
      }
    } else {
      S.menuOpen = true;
      S.menuFocusIdx = 0;
    }
    AudioEngine::instance().enqueueTone(1400, 30, 0.25f, 1, 0, false);
  }
}

void executeLongHold(uint8_t btnIdx) {
  if (cancelSleepOrFaultBannerLocked())
    return;
  if (S.recce.active) {
    if (btnIdx == 0) {
      S.recce.verifyMode = !S.recce.verifyMode;
      if (S.recce.verifyMode) {
        RecceEngine::instance().resetSpokenFlags();
        S.distMeters = 0.0f;
        S.elapsedSec = 0.0f;
      }
      showHudToast(S.recce.verifyMode ? "RECCE: VERIFY MODE"
                                      : "RECCE: CAPTURE MODE",
                   COLOR_CYAN, 950);
    } else if (btnIdx == 2) {
      RecceEngine::instance().exitRecce();
    }
    return;
  }
  if (S.menuOpen) {
    if (btnIdx == 0) {
      int maxItems = hudMenuMaxItems(S.menuTab);
      S.menuFocusIdx = (S.menuFocusIdx - 1 + maxItems) % maxItems;
    } else if (btnIdx == 1) {
      executeShortTap(1);
    } else if (btnIdx == 2) {
      S.menuOpen = false;
    }
    return;
  }
  if (btnIdx == 0) {
    if (hudResolveStage(S).type == TYPE_DRAG) {
      showHudToast("RECCE N/A IN DRAG", COLOR_AMBER, 1000);
    } else {
      if (S.runState == STATE_RUNNING) {
        stopActiveStageRunLocked(nullptr);
      }
      S.bleOverlayOpen = false;
      S.timeslipOpen = false;
      RecceEngine::instance().enterRecce();
    }
  } else if (btnIdx == 1) {
    if (S.bleOverlayOpen)
      S.bleOverlayOpen = false;
    if (S.timeslipOpen)
      S.timeslipOpen = false;
    if (S.runState == STATE_RUNNING) {
      stopActiveStageRunLocked("RUN STOPPED");
    } else if (S.runState == STATE_STAGING_COUNTDOWN) {
      stopActiveStageRunLocked("COUNTDOWN ABORTED");
    } else {
      startStageCountdown();
    }
  } else if (btnIdx == 2) {
    s_saveSettingsReq = true;
    s_sleepRequested = true;
  }
}

void hudDispatchPhoneRemoteCmd(uint8_t opcode, uint8_t arg) {
  switch ((PhoneRemoteOpcode)opcode) {
  case PHN_CMD_CYCLE_VIEW:
    if (S.recce.active)
      S.recce.modPage = (S.recce.modPage + 1) & 0x03;
    else
      cycleDrivingView(+1);
    break;
  case PHN_CMD_START_OR_MARK:
    if (S.recce.active) {
      RecceEngine::instance().commitManualNote();
      break;
    }
    S.menuOpen = false;
    S.bleOverlayOpen = false;
    if (S.timeslipOpen) {
      S.timeslipOpen = false;
      startStageCountdown();
    } else if (S.runState == STATE_STAGING_COUNTDOWN) {
      if (hudResolveStage(S).type == TYPE_DRAG && S.drag.treeHoldWaiting)
        DragTimer::instance().beginLightSequence();
      else
        releaseStageLaunchNow();
    } else if (S.runState == STATE_IDLE || S.runState == STATE_FINISHED) {
      startStageCountdown();
    } else {
      showHudToast("STAGE ALREADY RUNNING", COLOR_AMBER, 900);
    }
    break;
  case PHN_CMD_TOGGLE_MENU:
    if (S.bleOverlayOpen)
      S.bleOverlayOpen = false;
    else
      S.menuOpen = !S.menuOpen;
    break;
  case PHN_CMD_CYCLE_AUDIO_MODE:
    hudCycleAudioModeLocked();
    break;
  case PHN_CMD_SET_ROUTE_MODE:
    S.phone.routeMode = (arg == 1) ? PHONE_HFP_CALL : PHONE_NAV_DUCK;
    queueDeferredBleOp(DEF_PHN_SAVE_PREFS);
    appendLogRing(S.phone.logLines, S.phone.logCount,
                  S.phone.routeMode == PHONE_HFP_CALL
                      ? "[0xFF13] Route -> HFP Call"
                      : "[0xFF13] Route -> Nav Duck");
    break;
  case PHN_CMD_CAM_REC_TOGGLE:
    if (arg == 1)
      CamBleEngine::instance().startRecording("PHONE");
    else if (arg == 2)
      CamBleEngine::instance().stopRecording("PHONE");
    else if (S.cam.recording)
      CamBleEngine::instance().stopRecording("PHONE");
    else
      CamBleEngine::instance().startRecording("PHONE");
    break;
  case PHN_CMD_CAM_HILIGHT:
    CamBleEngine::instance().triggerHiLight("PHONE");
    break;
  case PHN_CMD_SET_AUDIO_OUT:
    queueDeferredBleOp(DEF_PHN_SET_OUT, arg == 1 ? 1 : 0);
    break;
  case PHN_CMD_LOCK_START_FLAG:
    hudToggleStageFlagLocked(S.stageIdx, false);
    break;
  case PHN_CMD_LOCK_FINISH_FLAG:
    hudToggleStageFlagLocked(S.stageIdx, true);
    break;
  case PHN_CMD_CYCLE_STAGE:
    selectStage((uint8_t)((S.stageIdx + 1) % STAGE_COUNT));
    break;
  case PHN_CMD_ABORT_COUNTDOWN:
    if (S.runState == STATE_STAGING_COUNTDOWN) {
      stopActiveStageRunLocked("COUNTDOWN ABORTED");
    } else if (S.runState == STATE_RUNNING) {
      stopActiveStageRunLocked("RUN STOPPED");
    }
    break;
  case PHN_CMD_CYCLE_FREE_TYPE:
    hudCycleFreeStageTypeLocked();
    break;
  case PHN_CMD_TOGGLE_GATE_MODE:
    hudToggleFreeGateModeLocked();
    break;
  default:
    break;
  }
}

static inline void syncHoldPreviewState(int8_t btnIdx, uint32_t elapsedMs,
                                        uint16_t targetMs) {
  if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
    S.activeHoldBtn = btnIdx;
    S.activeHoldElapsedMs = elapsedMs;
    S.activeHoldTargetMs = targetMs;
    xSemaphoreGive(xDataMutex);
  }
}

void checkHardwareButtons() {
  static int8_t latchedKey = -1;
  static uint32_t settleStartMs = 0;
  static int8_t candKey = -1;
  static uint32_t btnDownTime[3] = {0, 0, 0};
  static bool btnHoldFired[3] = {false, false, false};
  static bool btnPreviewShown[3] = {false, false, false};
  static bool holdOverlayPublished = false;

  bool b1 = (digitalRead(PIN_BTN_1) == LOW);
  bool b2 = (digitalRead(PIN_BTN_2) == LOW);
  bool boot = (digitalRead(PIN_BTN_BOOT) == LOW);

  // BTN 3 pulls BOTH GPIO 38 & GPIO 21 LOW through 1N4148 diodes (or onboard
  // BOOT GPIO 0)
  int8_t rawKey = -1;
  if ((b1 && b2) || boot)
    rawKey = 2;
  else if (b1)
    rawKey = 0;
  else if (b2)
    rawKey = 1;

  uint32_t now = millis();

  if (latchedKey < 0) {
    if (holdOverlayPublished) {
      syncHoldPreviewState(-1, 0, BTN_HOLD_ACTION_MS);
      holdOverlayPublished = false;
    }
    if (rawKey >= 0) {
      if (candKey != rawKey) {
        candKey = rawKey;
        settleStartMs = now;
      } else if ((now - settleStartMs) >= 28) {
        latchedKey = candKey;
        btnDownTime[latchedKey] = now;
        btnHoldFired[latchedKey] = false;
        btnPreviewShown[latchedKey] = false;
      }
    } else {
      candKey = -1;
    }
    return;
  }

  // While BTN 3 is held, keep latched on BTN 3 if one diode releases slightly
  // early
  if (rawKey >= 0 &&
      (latchedKey == rawKey || (latchedKey == 2 && (b1 || b2)))) {
    const uint32_t heldMs = now - btnDownTime[latchedKey];
    static bool s_allowSleepHold = true;
    if (latchedKey == 2 && xDataMutex &&
        xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(3)) == pdTRUE) {
      s_allowSleepHold = (!S.menuOpen && !S.bleOverlayOpen && !S.timeslipOpen);
      xSemaphoreGive(xDataMutex);
    }
    const uint32_t targetHoldMs = (latchedKey == 2 && s_allowSleepHold)
                                      ? BTN_SLEEP_HOLD_MS
                                      : BTN_HOLD_ACTION_MS;
    if (!btnHoldFired[latchedKey] && heldMs >= BTN_HOLD_PREVIEW_DELAY_MS &&
        heldMs < targetHoldMs) {
      btnPreviewShown[latchedKey] = true;
      syncHoldPreviewState(latchedKey, heldMs, (uint16_t)targetHoldMs);
      holdOverlayPublished = true;
    }
    if (heldMs >= targetHoldMs && !btnHoldFired[latchedKey]) {
      btnHoldFired[latchedKey] = true;
      holdOverlayPublished = false;
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
        S.activeHoldBtn = -1;
        S.activeHoldElapsedMs = 0;
        executeLongHold((uint8_t)latchedKey);
        xSemaphoreGive(xDataMutex);
      }
    }
  } else if (rawKey < 0) {
    if (!btnHoldFired[latchedKey] && !btnPreviewShown[latchedKey]) {
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
        S.activeHoldBtn = -1;
        S.activeHoldElapsedMs = 0;
        executeShortTap((uint8_t)latchedKey);
        xSemaphoreGive(xDataMutex);
      }
    } else if (holdOverlayPublished) {
      // Released after hold preview appeared (>= 150ms): cancel silently
      // without firing short tap
      syncHoldPreviewState(-1, 0, BTN_HOLD_ACTION_MS);
    }
    holdOverlayPublished = false;
    latchedKey = -1;
    candKey = -1;
  }
}

static void handleTouchPointLocked(int16_t tx, int16_t ty) {
  if (cancelSleepOrFaultBannerLocked())
    return;
  if (S.recce.active) {
    RecceEngine::instance().handleTouch(tx, ty);
    return;
  }
  if (S.bleOverlayOpen) {
    if (ty <= 42) {
      if (tx >= 500)
        S.bleOverlayOpen = false;
      else {
        S.bleTab = (BleOverlayTab)constrain(tx / 166, 0, 2);
        maybeAutoScanPhoneTabLocked();
      }
      return;
    }
    if (ty >= 70 && ty <= 366 && tx < 300) {
      if (S.bleTab == BLE_TAB_OBD) {
        if (S.bleCandidateCount > 0 &&
            !(S.bleState == BLE_LINKED && S.bleCandidateCount == 0)) {
          S.bleFocusIdx =
              constrain((ty - 76) / 46, 0, (int)S.bleCandidateCount - 1);
        }
      } else if (S.bleTab == BLE_TAB_PHONE) {
        if (S.phone.state == PHN_LINKED) {
          if (ty < 146)
            queueDeferredBleOp(DEF_PHN_TOGGLE_OUT);
          else if (ty < 218)
            queueDeferredBleOp(DEF_PHN_TOGGLE_ROUTE);
          else if (ty < 292)
            PhoneBridgeEngine::instance().testVoiceCue();
        } else if (S.phone.candidateCount > 0) {
          int tapped =
              constrain((ty - 76) / 46, 0, (int)S.phone.candidateCount - 1);
          if (tapped == S.phone.focusIdx && S.phone.state != PHN_CONNECTING) {
            queueDeferredBleOp(DEF_PHN_CONNECT_CAND, (int16_t)tapped);
          } else {
            S.phone.focusIdx = tapped;
          }
        } else if (ty >= 264) {
          queueDeferredBleOp(DEF_PHN_TOGGLE_ROUTE);
        }
      } else {
        if (S.cam.state == CAM_LINKED) {
          if (ty < 146) {
            if (S.cam.recording)
              CamBleEngine::instance().stopRecording("TOUCH");
            else
              CamBleEngine::instance().startRecording("TOUCH");
          } else if (ty < 216) {
            CamBleEngine::instance().triggerHiLight("TOUCH");
          } else if (ty < 286) {
            queueDeferredBleOp(DEF_CAM_TOGGLE_AUTOREC);
          } else if (tx < 152) {
            if (ty < 322)
              queueDeferredBleOp(DEF_CAM_TOGGLE_HILIGHT);
            else
              queueDeferredBleOp(DEF_CAM_TOGGLE_GPSPUSH);
          }
        } else if (S.cam.candidateCount > 0 && S.cam.state != CAM_ADV_INSTA) {
          int tapped = constrain((ty - 76) / 46, 0, (int)S.cam.candidateCount - 1);
          if (tapped == S.cam.focusIdx && S.cam.state != CAM_CONNECTING) {
            queueDeferredBleOp(DEF_CAM_CONNECT_CAND, (int16_t)tapped);
          } else {
            S.cam.focusIdx = tapped;
          }
        }
      }
      return;
    }
    if (ty >= 372 && ty <= 430) {
      if (S.bleTab == BLE_TAB_OBD) {
        if (tx < 198)
          queueDeferredBleOp(DEF_OBD_SCAN, 4);
        else if (tx < 395) {
          if (S.bleState == BLE_LINKED)
            queueDeferredBleOp(DEF_OBD_DISCONNECT);
          else if (S.bleCandidateCount > 0)
            queueDeferredBleOp(DEF_OBD_CONNECT_CAND, S.bleFocusIdx);
          else
            queueDeferredBleOp(DEF_OBD_SCAN, 4);
        } else {
          queueDeferredBleOp(DEF_OBD_FORGET);
        }
      } else if (S.bleTab == BLE_TAB_PHONE) {
        if (tx < 198)
          queueDeferredBleOp(DEF_PHN_SCAN, 4);
        else if (tx < 395) {
          if (S.phone.state == PHN_LINKED)
            queueDeferredBleOp(DEF_PHN_TOGGLE_OUT);
          else if (S.phone.state == PHN_CONNECTING)
            showHudToast("CONNECTING TO PHONE...", COLOR_AMBER, 800);
          else if (S.phone.candidateCount > 0)
            queueDeferredBleOp(DEF_PHN_CONNECT_CAND, S.phone.focusIdx);
          else
            queueDeferredBleOp(DEF_PHN_ARM_ADV, 0);
        } else {
          queueDeferredBleOp(DEF_PHN_FORGET);
        }
      } else {
        if (tx < 198)
          queueDeferredBleOp(DEF_CAM_SCAN, 4);
        else if (tx < 395) {
          if (S.cam.state == CAM_LINKED) {
            if (S.cam.recording)
              CamBleEngine::instance().stopRecording("TOUCH");
            else
              CamBleEngine::instance().startRecording("TOUCH");
          } else if (S.cam.state == CAM_CONNECTING) {
            showHudToast("CONNECTING TO CAMERA...", COLOR_AMBER, 800);
          } else if (S.cam.candidateCount > 0) {
            queueDeferredBleOp(DEF_CAM_CONNECT_CAND, S.cam.focusIdx);
          } else {
            queueDeferredBleOp(DEF_CAM_ARM_INSTA_ADV);
          }
        } else {
          queueDeferredBleOp(DEF_CAM_FORGET);
        }
      }
    }
    return;
  }
  if (S.timeslipOpen) {
    if (ty >= 400) {
      if (tx < 225) {
        S.timeslipOpen = false;
        startStageCountdown();
      } else if (tx < 400) {
        S.timeslipOpen = false;
        S.runState = STATE_IDLE;
      } else {
        S.timeslipOpen = false;
        S.menuOpen = true;
        S.menuTab = TAB_STAGES;
      }
    }
    return;
  }
  if (S.runState == STATE_STAGING_COUNTDOWN) {
    if (hudResolveStage(S).type == TYPE_DRAG) {
      if (tx >= 344 && ty >= 50 && ty <= 152) {
        if (S.drag.treeHoldWaiting) {
          S.drag.treeType = (tx < 467) ? TREE_SPORTSMAN : TREE_PRO;
          s_saveSettingsReq = true;
          AudioEngine::instance().enqueueTone(1650, 24, 0.25f, 1, 0, false);
          showHudToast(S.drag.treeType == TREE_PRO ? "TREE: PRO (0.400s)"
                                                   : "TREE: SPORTSMAN (0.500s)",
                       hudCol(COLOR_AMBER), 1000);
        } else {
          showHudToast("ABORT TREE FIRST TO SWITCH", hudCol(COLOR_RED), 900);
        }
      } else if (tx >= 344 && ty >= 306 && ty <= 398) {
        stopActiveStageRunLocked("TREE ABORTED");
      } else if (S.drag.treeHoldWaiting) {
        DragTimer::instance().beginLightSequence();
      } else {
        releaseStageLaunchNow();
      }
    } else if (ty >= 372) {
      if (tx < 300) {
        releaseStageLaunchNow();
      } else {
        stopActiveStageRunLocked("COUNTDOWN ABORTED");
      }
    }
    return;
  }
  if (S.menuOpen) {
    if (ty <= 44) {
      if (tx > 510)
        S.menuOpen = false;
      else {
        S.menuTab = (MenuTab)constrain(tx / 170, 0, 2);
        S.menuFocusIdx = 0;
      }
      return;
    }
    int col = (tx >= 300) ? 1 : 0;
    if (S.menuTab == TAB_SETUP) {
      int row = constrain((ty - 48) / 56, 0, 6);
      if (row < 5) {
        S.menuFocusIdx = row * 2 + col;
      } else if (row == 5) {
        S.menuFocusIdx = SETUP_IDX_VOLUME;
        if (tx >= 266 && tx <= 324) {
          hudSetAudioVolumeLocked((int)S.audioVolumePct - 5);
        } else if (tx >= 528 && tx <= 586) {
          hudSetAudioVolumeLocked((int)S.audioVolumePct + 5);
        } else if (tx > 324 && tx < 528) {
          int pct = (int)lroundf(((float)(tx - 330) * 100.0f) / 192.0f);
          pct = ((pct + 2) / 5) * 5;
          hudSetAudioVolumeLocked(pct);
        } else {
          executeShortTap(1);
        }
        return;
      } else {
        S.menuFocusIdx = (col == 0) ? SETUP_IDX_BLE : SETUP_IDX_SLEEP;
      }
    } else if (S.menuTab == TAB_DEBUG) {
      int row = constrain((ty - 48) / 56, 0, 6);
      S.menuFocusIdx = row * 2 + col;
    } else {
      const uint8_t curIdx = min((uint8_t)(STAGE_COUNT - 1), S.stageIdx);
      const StageDef cs = hudResolveStage(S, curIdx);
      if (ty >= 394) {
        if (tx < 200) {
          startStageCountdown();
        } else if (tx < 396) {
          if (curIdx != 0) {
            S.drag.treeType = (S.drag.treeType == TREE_PRO) ? TREE_SPORTSMAN : TREE_PRO;
            s_saveSettingsReq = true;
            showHudToast(S.drag.treeType == TREE_PRO ? "TREE: PRO (0.400s)" : "TREE: SPORTSMAN (0.500s)",
                         hudCol(COLOR_YELLOW), 1000);
          } else {
            hudToggleStageFlagLocked(0, false);
          }
        } else {
          if (curIdx != 0) {
            S.activeView = 2;
            S.menuOpen = false;
          } else {
            hudToggleStageFlagLocked(0, true);
          }
        }
        return;
      }
      if (ty < 194) {
        // Card 0: Free Stage & inner sub-buttons (y=120..186)
        S.menuFocusIdx = 0;
        if (ty >= 120) {
          if (tx <= 206) {
            hudCycleFreeStageTypeLocked();
          } else if (tx <= 424) {
            hudToggleFreeGateModeLocked();
          } else {
            if (S.stageIdx != 0)
              selectStage(0);
            S.menuOpen = false;
          }
        } else {
          if (S.stageIdx != 0)
            selectStage(0);
          else
            S.menuOpen = false;
        }
      } else if (ty < 288) {
        // Cards 1 & 2: 1/4 Mile Drag & 1/2 Mile Drag
        int idx = (tx < 300) ? 1 : 2;
        S.menuFocusIdx = idx;
        if (idx != (int)S.stageIdx) {
          selectStage((uint8_t)idx);
        } else {
          S.menuOpen = false;
        }
      }
      (void)cs;
      return;
    }
    executeShortTap(1);
    return;
  }

  if (S.alarmPopupVisible && S.powerPhase == PHASE_RUN) {
    if (ty >= 314 && ty <= 386) {
      S.alarmAckHash = S.alarmPopupHash;
      S.alarmForceOpen = false;
      S.alarmPopupVisible = false;
      if (tx < 300) {
        S.activeView = 4;
      }
    } else {
      S.alarmAckHash = S.alarmPopupHash;
      S.alarmForceOpen = false;
      S.alarmPopupVisible = false;
    }
    return;
  }

  if (S.activeView <= 3 && S.alarmPopupHash != 0) {
    int cx = 0, cy = 0, cw = 0, ch = 0;
    getSensorCueRect(S.activeView, cx, cy, cw, ch);
    if (tx >= cx - 6 && tx <= cx + cw + 6 && ty >= cy - 6 &&
        ty <= cy + ch + 6) {
      S.alarmForceOpen = true;
      return;
    }
  }

  if (S.activeView == 4) {
    if (ty <= 48) {
      if (tx < 260) {
        S.menuOpen = true;
        S.menuTab = TAB_SETUP;
        S.menuFocusIdx = 0;
        return;
      }
      if (tx >= 445) {
        S.bleOverlayOpen = true;
        S.bleTab = BLE_TAB_OBD;
        return;
      }
      if (S.evMode) {
        S.evTelemetrySource = (S.evTelemetrySource == EV_SRC_IMU_FUSION)
                                  ? EV_SRC_OBD_HV_CAN
                                  : EV_SRC_IMU_FUSION;
        showHudToast(S.evTelemetrySource == EV_SRC_OBD_HV_CAN
                         ? "EV BUS: HV CAN/UDS"
                         : "EV BUS: UNIV IMU",
                     COLOR_SKY, 1000);
      } else {
        S.dataSource =
            (S.dataSource == SRC_OBD_GPS) ? SRC_GPS_ONLY : SRC_OBD_GPS;
        showHudToast(S.dataSource == SRC_OBD_GPS ? "BUS: BLE OBD+GPS"
                                                 : "BUS: GPS ONLY",
                     COLOR_CYAN, 1000);
      }
      s_saveSettingsReq = true;
      computeEvPowerAndBraking(S.longG, S.speedKph, false);
      return;
    }
    if (tx < 300 && ty >= 50 && ty <= 205 && !isObdActiveState(S)) {
      S.bleOverlayOpen = true;
      S.bleTab = BLE_TAB_OBD;
      return;
    }
    if (ty >= 370) {
      S.menuOpen = true;
      S.menuTab = TAB_DEBUG;
      S.menuFocusIdx = 0;
      return;
    }
  }

  if (S.activeView == 3) {
    if (ty <= 50) {
      if (tx < 160) {
        S.menuOpen = true;
        S.menuTab = TAB_STAGES;
        S.menuFocusIdx = 0;
        return;
      }
      if (tx >= 530) {
        S.menuOpen = true;
        S.menuTab = TAB_SETUP;
        S.menuFocusIdx = 0;
        return;
      }
      if (tx >= 280) {
        s_zeroImuReq = true;
        S.longG = S.latG = S.peakG = S.peakLongG = S.peakLatG = S.peakAccelG =
            S.peakBrakeG = S.peakLatMaxG = 0.0f;
        showHudToast("IMU & PEAKS ZEROED", hudCol(COLOR_CYAN), 1000);
        return;
      }
    }
    if (tx >= 350 && ty >= 290) {
      s_zeroImuReq = true;
      S.longG = S.latG = S.peakG = S.peakLongG = S.peakLatG = S.peakAccelG =
          S.peakBrakeG = S.peakLatMaxG = 0.0f;
      showHudToast("IMU & PEAKS ZEROED", hudCol(COLOR_CYAN), 1000);
      return;
    }
  }

  if (S.runState == STATE_FINISHED && S.activeView <= 2 && ty >= 245 &&
      ty <= 320 && tx >= 120 && tx <= 480) {
    startStageCountdown();
    return;
  }

  // Drag Hub View (View 2): Tree Mode pills, Stage/Start Tree button,
  // Stages/Menu/View navigation
  if (S.activeView == 2 && hudResolveStage(S).type == TYPE_DRAG) {
    if (ty < 64) {
      if (tx < 170) {
        S.menuOpen = true;
        S.menuTab = TAB_STAGES;
        S.menuFocusIdx = 0;
      } else if (tx < 430) {
        S.drag.treeType = (tx < 296) ? TREE_SPORTSMAN : TREE_PRO;
        s_saveSettingsReq = true;
        AudioEngine::instance().enqueueTone(1650, 24, 0.25f, 1, 0, false);
        showHudToast(S.drag.treeType == TREE_PRO ? "TREE: PRO (0.400s)"
                                                 : "TREE: SPORTSMAN (0.500s)",
                     hudCol(COLOR_AMBER), 1000);
      } else {
        S.menuOpen = true;
        S.menuTab = TAB_SETUP;
        S.menuFocusIdx = 0;
      }
      return;
    }
    if (ty >= 390 && tx >= 436) {
      cycleDrivingView(+1);
      return;
    }
    if (S.runState != STATE_RUNNING) {
      startStageCountdown();
    } else {
      cycleDrivingView(+1);
    }
    return;
  }

  const StageDef curSt = hudResolveStage(S);

  // View 2 Start Procedure top pill when IDLE/FINISHED (must run before top header catch-all)
  if (S.activeView == 2 && curSt.type != TYPE_DRAG &&
      (S.runState == STATE_IDLE || S.runState == STATE_FINISHED) &&
      tx >= 312 && tx <= 440 && ty >= 12 && ty <= 48) {
    startStageCountdown();
    return;
  }

  // Top Header interactive zones (Views 0, 1, 2): Stage pill (L) | Handle (M) | Settings Badges (R)
  if (ty < 74) {
    if (tx < 185) {
      S.menuOpen = true;
      S.menuTab = TAB_STAGES;
      S.menuFocusIdx = 0;
      return;
    }
    if ((tx >= 400) || (ty < 42 && tx >= 185)) {
      S.menuOpen = true;
      S.menuTab = TAB_SETUP;
      S.menuFocusIdx = 0;
      return;
    }
  }

  // Left Launch / Stop Pill on Views 0..2
  if (S.activeView <= 2 &&
      (((S.runState == STATE_IDLE || S.runState == STATE_FINISHED) &&
        S.activeView < 2 && tx <= 114 && ty >= 146 && ty <= 206) ||
       (S.runState == STATE_RUNNING && tx <= 46 && ty >= 142 && ty <= 248))) {
    if (S.runState == STATE_IDLE || S.runState == STATE_FINISHED) {
      startStageCountdown();
    } else if (S.runState == STATE_RUNNING) {
      stopActiveStageRunLocked("RUN STOPPED");
    }
    return;
  }

  // Bottom Edge Recce Pull Handle
  if (ty >= 418 && tx >= 200 && tx <= 400 && curSt.type != TYPE_DRAG) {
    if (S.runState == STATE_RUNNING) {
      stopActiveStageRunLocked(nullptr);
    }
    RecceEngine::instance().enterRecce();
    return;
  }

  // View 0 Track Running Gear Box -> Pit Limiter Toggle
  if (S.activeView == 0 && curSt.type == TYPE_TRACK && S.runState == STATE_RUNNING &&
      ty >= 290 && tx >= 300 && tx <= 400) {
    S.track.pitLimiterOn = !S.track.pitLimiterOn;
    showHudToast(S.track.pitLimiterOn ? "PIT LIMITER ON (60)" : "PIT LIMITER OFF",
                 hudCol(COLOR_CYAN), 1000);
    return;
  }

  cycleDrivingView(+1);
  AudioEngine::instance().enqueueTone(1950, 18, 0.20f, 1, 0, false);
}

static void handleTouchSwipeLocked(int16_t dx, int16_t dy, int16_t startX, int16_t startY) {
  if (cancelSleepOrFaultBannerLocked())
    return;

  const int16_t adx = abs(dx);
  const int16_t ady = abs(dy);

  // 1. Vertical Swipes: Pull Down from Top (Settings / Close Overlays) | Pull Up from Bottom (Recce / Close Menu)
  if (ady >= adx) {
    if (dy > 0 && startY < 135) {
      if (S.recce.active) {
        RecceEngine::instance().exitRecce();
      } else if (S.bleOverlayOpen) {
        S.bleOverlayOpen = false;
      } else if (S.timeslipOpen) {
        S.timeslipOpen = false;
        S.runState = STATE_IDLE;
      } else if (!S.menuOpen && S.runState != STATE_STAGING_COUNTDOWN) {
        S.menuOpen = true;
        S.menuTab = TAB_SETUP;
        S.menuFocusIdx = 0;
        AudioEngine::instance().enqueueTone(1450, 22, 0.22f, 1, 0, false);
      }
      return;
    }
    if (dy < 0 && startY >= 240) {
      if (S.menuOpen) {
        S.menuOpen = false;
        AudioEngine::instance().enqueueTone(1250, 20, 0.20f, 1, 0, false);
      } else if (S.bleOverlayOpen) {
        S.bleOverlayOpen = false;
      } else if (S.timeslipOpen) {
        S.timeslipOpen = false;
        S.runState = STATE_IDLE;
      } else if (!S.recce.active && S.runState != STATE_STAGING_COUNTDOWN && startY >= 310) {
        if (hudResolveStage(S).type == TYPE_DRAG) {
          showHudToast("RECCE N/A IN DRAG", COLOR_AMBER, 1000);
        } else {
          if (S.runState == STATE_RUNNING) {
            stopActiveStageRunLocked(nullptr);
          }
          S.bleOverlayOpen = false;
          S.timeslipOpen = false;
          RecceEngine::instance().enterRecce();
        }
      }
      return;
    }
    return;
  }

  // 2. Left-Edge Slide-to-Start Sequence (startX < 105, sliding right)
  if (!S.menuOpen && !S.recce.active && !S.bleOverlayOpen && startX < 105 && dx > 0) {
    if (S.runState == STATE_STAGING_COUNTDOWN) {
      if (hudResolveStage(S).type == TYPE_DRAG && S.drag.treeHoldWaiting) {
        DragTimer::instance().beginLightSequence();
      } else {
        releaseStageLaunchNow();
      }
    } else if (S.runState == STATE_IDLE || S.runState == STATE_FINISHED) {
      startStageCountdown();
    } else {
      cycleDrivingView(-1);
      AudioEngine::instance().enqueueTone(1850, 18, 0.20f, 1, 0, false);
    }
    return;
  }

  // 3. Horizontal Swipes: Tabs inside Overlays, or Views 0..4 navigation
  if (S.menuOpen) {
    S.menuTab = (MenuTab)(((int)S.menuTab + (dx < 0 ? 1 : 2)) % 3);
    S.menuFocusIdx = 0;
    AudioEngine::instance().enqueueTone(1650, 18, 0.20f, 1, 0, false);
    return;
  }
  if (S.bleOverlayOpen) {
    S.bleTab = (BleOverlayTab)(((int)S.bleTab + (dx < 0 ? 1 : 2)) % 3);
    maybeAutoScanPhoneTabLocked();
    AudioEngine::instance().enqueueTone(1650, 18, 0.20f, 1, 0, false);
    return;
  }
  if (S.recce.active) {
    S.recce.modPage = (uint8_t)((S.recce.modPage + (dx < 0 ? 1 : 3)) & 0x03);
    return;
  }
  if (S.runState == STATE_STAGING_COUNTDOWN) {
    if (dx < 0) {
      stopActiveStageRunLocked("COUNTDOWN ABORTED");
    }
    return;
  }
  if (!S.timeslipOpen) {
    cycleDrivingView(dx < 0 ? +1 : -1);
    AudioEngine::instance().enqueueTone(1850, 18, 0.20f, 1, 0, false);
  }
}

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

static constexpr uint8_t PIN_TP_INT = 8; // CST226SE IRQ (active LOW)
static HUDState s_renderSnap; // Shared Core-1 snapshot (reused by Finger-Drag base + loop render)
static HUDState s_dragSnapState;
static FingerDragKind s_fDragKind = FDRAG_NONE;
static int8_t s_fDragDir = 0;
static uint8_t s_fDragTargetIdx = 0;
static float s_fDragOff = 0.0f;
static float s_fVelX = 0.0f;
static float s_fVelY = 0.0f;
static bool s_fAnimActive = false;
static float s_fAnimTarget = 0.0f;
static bool s_fAnimCommit = false;
static bool s_fDragCloseIsBle = false;

struct FingerDragRenderJob {
  bool active = false;
  bool needTarget = false;
  bool swapAB = false; // false: base->snapA, target->snapB; true: base->snapB, target->snapA
  HudDisplayNote note = {};
};

static void renderHudStateIntoBuf(const HUDState &st, const HudDisplayNote &note,
                                  uint16_t *dstBuf, bool reuseLiveCanvas) {
  if (!s_canvasReady || !dstBuf)
    return;
  if (reuseLiveCanvas && s_canvasHasLiveFrame) {
    memcpy(dstBuf, canvas.getBuffer(), DisplayFastEngine::FRAME_BYTES);
    return;
  }
  renderDisplayScene(st, note);
  s_canvasHasLiveFrame = false;
  memcpy(dstBuf, canvas.getBuffer(), DisplayFastEngine::FRAME_BYTES);
}

static void executeFingerDragRenderOffLock(const FingerDragRenderJob &job) {
  if (!job.active)
    return;
  DisplayFastEngine &disp = DisplayFastEngine::instance();
  if (!disp.isReady() || !disp.snapA() || !disp.snapB())
    return;
  uint16_t *baseBuf = job.swapAB ? disp.snapB() : disp.snapA();
  uint16_t *targetBuf = job.swapAB ? disp.snapA() : disp.snapB();
  // Base runs first so it can fast-copy live canvas before target overwrites it.
  renderHudStateIntoBuf(s_renderSnap, job.note, baseBuf, true);
  if (job.needTarget) {
    renderHudStateIntoBuf(s_dragSnapState, job.note, targetBuf, false);
  }
}

static bool engageFingerDragLocked(int16_t startX, int16_t startY, int16_t dx,
                                   int16_t dy, FingerDragRenderJob &job) {
  job = {};
  DisplayFastEngine &disp = DisplayFastEngine::instance();
  if (!disp.isReady() || !disp.snapA() || !disp.snapB())
    return false;
  if (S.alarmPopupVisible || S.ignSleepActive || !S.faultBannerDismissed)
    return false;

  const int16_t adx = abs(dx), ady = abs(dy);
  bool horiz = false;
  if (adx * 10 >= ady * 11 && adx >= 14) {
    horiz = true;
  } else if (ady * 10 >= adx * 13 && ady >= 14) {
    horiz = false;
  } else if (max(adx, ady) >= 28) {
    horiz = (adx >= ady);
  } else {
    return false;
  }

  const int16_t sdx = dx - ((dx > 0) ? 12 : -12);
  const int16_t sdy = dy - ((dy > 0) ? 12 : -12);
  s_fAnimActive = false;
  s_fDragCloseIsBle = false;

  auto prepareJob = [&](bool needTarget, bool swapAB) {
    s_renderSnap = S;
    if (needTarget) {
      s_dragSnapState = S;
    }
    const StageDef curSt = hudResolveStage(S);
    job.note = resolveActiveHudNote(curSt, S);
    job.active = true;
    job.needTarget = needTarget;
    job.swapAB = swapAB;
  };

  if (S.bleOverlayOpen) {
    if (horiz) {
      s_fDragKind = FDRAG_BLE_TAB_H;
      s_fDragDir = (dx < 0) ? +1 : -1;
      s_fDragTargetIdx =
          (uint8_t)(((int)S.bleTab + (s_fDragDir > 0 ? 1 : 2)) % 3);
      prepareJob(true, false);
      s_dragSnapState.bleTab = (BleOverlayTab)s_fDragTargetIdx;
      s_fDragOff = constrain((float)sdx, -600.0f, 600.0f);
      return true;
    }
    if (dy < 0 && startY >= 160) {
      s_fDragKind = FDRAG_OVERLAY_PUSH_UP;
      s_fDragCloseIsBle = true;
      prepareJob(true, true);
      s_dragSnapState.bleOverlayOpen = false;
      s_fDragOff = constrain((float)sdy, -450.0f, 0.0f);
      return true;
    }
    return false;
  }

  if (S.menuOpen) {
    if (horiz) {
      s_fDragKind = FDRAG_MENU_TAB_H;
      s_fDragDir = (dx < 0) ? +1 : -1;
      s_fDragTargetIdx =
          (uint8_t)(((int)S.menuTab + (s_fDragDir > 0 ? 1 : 2)) % 3);
      prepareJob(true, false);
      s_dragSnapState.menuTab = (MenuTab)s_fDragTargetIdx;
      s_dragSnapState.menuFocusIdx = 0;
      s_fDragOff = constrain((float)sdx, -600.0f, 600.0f);
      return true;
    }
    if (dy < 0 && startY >= 160) {
      s_fDragKind = FDRAG_OVERLAY_PUSH_UP;
      s_fDragCloseIsBle = false;
      prepareJob(true, true);
      s_dragSnapState.menuOpen = false;
      s_fDragOff = constrain((float)sdy, -450.0f, 0.0f);
      return true;
    }
    return false;
  }

  if (S.recce.active) {
    if (!horiz && dy > 0 && startY < 160) {
      s_fDragKind = FDRAG_RECCE_PUSH_DOWN;
      prepareJob(true, true);
      s_dragSnapState.recce.active = false;
      s_fDragOff = constrain((float)sdy, 0.0f, 450.0f);
      return true;
    }
    return false;
  }

  if (S.timeslipOpen || S.runState == STATE_STAGING_COUNTDOWN)
    return false;

  if (horiz) {
    s_fDragKind = FDRAG_VIEW_H;
    s_fDragDir = (dx < 0) ? +1 : -1;
    s_fDragTargetIdx = (uint8_t)((S.activeView + 5 + s_fDragDir) % 5);
    prepareJob(true, false);
    s_dragSnapState.activeView = s_fDragTargetIdx;
    s_fDragOff = constrain((float)sdx, -600.0f, 600.0f);
    return true;
  }

  if (dy > 0 && startY < 160) {
    s_fDragKind = FDRAG_MENU_PULL_DOWN;
    prepareJob(true, false);
    s_dragSnapState.menuOpen = true;
    s_dragSnapState.menuTab = TAB_SETUP;
    s_dragSnapState.menuFocusIdx = 0;
    s_fDragOff = constrain((float)sdy, 0.0f, 450.0f);
    return true;
  }

  if (dy < 0 && startY >= 240) {
    if (hudResolveStage(S).type == TYPE_DRAG) {
      s_fDragKind = FDRAG_BLOCKED_BOUNCE;
      prepareJob(false, false);
      s_fDragOff = constrain((float)sdy * 0.32f, -64.0f, 0.0f);
      return true;
    }
    s_fDragKind = FDRAG_RECCE_PULL_UP;
    prepareJob(true, false);
    s_dragSnapState.recce.active = true;
    s_dragSnapState.recce.recState = 1;
    s_fDragOff = constrain((float)sdy, -450.0f, 0.0f);
    return true;
  }

  return false;
}

static void updateFingerDragLocked(int16_t dx, int16_t dy, bool &needReRenderB,
                                   HudDisplayNote &noteB) {
  needReRenderB = false;
  switch (s_fDragKind) {
  case FDRAG_VIEW_H:
  case FDRAG_MENU_TAB_H:
  case FDRAG_BLE_TAB_H: {
    if (dx != 0) {
      int8_t wantDir = (dx < 0) ? +1 : -1;
      if (wantDir != s_fDragDir) {
        s_fDragDir = wantDir;
        s_dragSnapState = S;
        if (s_fDragKind == FDRAG_VIEW_H) {
          s_fDragTargetIdx = (uint8_t)((S.activeView + 5 + wantDir) % 5);
          s_dragSnapState.activeView = s_fDragTargetIdx;
        } else if (s_fDragKind == FDRAG_MENU_TAB_H) {
          s_fDragTargetIdx =
              (uint8_t)(((int)S.menuTab + (wantDir > 0 ? 1 : 2)) % 3);
          s_dragSnapState.menuTab = (MenuTab)s_fDragTargetIdx;
          s_dragSnapState.menuFocusIdx = 0;
        } else {
          s_fDragTargetIdx =
              (uint8_t)(((int)S.bleTab + (wantDir > 0 ? 1 : 2)) % 3);
          s_dragSnapState.bleTab = (BleOverlayTab)s_fDragTargetIdx;
        }
        const StageDef curSt = hudResolveStage(S);
        noteB = resolveActiveHudNote(curSt, S);
        needReRenderB = true;
      }
    }
    s_fDragOff = constrain((float)dx, -600.0f, 600.0f);
    break;
  }
  case FDRAG_MENU_PULL_DOWN:
  case FDRAG_RECCE_PUSH_DOWN:
    s_fDragOff = constrain((float)dy, 0.0f, 450.0f);
    break;
  case FDRAG_OVERLAY_PUSH_UP:
  case FDRAG_RECCE_PULL_UP:
    s_fDragOff = constrain((float)dy, -450.0f, 0.0f);
    break;
  case FDRAG_BLOCKED_BOUNCE:
    s_fDragOff = constrain((float)dy * 0.32f, -64.0f, 0.0f);
    break;
  default:
    break;
  }
}

static void releaseFingerDragLocked() {
  switch (s_fDragKind) {
  case FDRAG_VIEW_H:
  case FDRAG_MENU_TAB_H:
  case FDRAG_BLE_TAB_H: {
    bool fastFlick = ((s_fDragOff * s_fVelX) > 0.0f) &&
                     fabsf(s_fVelX) >= 0.38f && fabsf(s_fDragOff) >= 28.0f;
    bool commit = (fabsf(s_fDragOff) >= 135.0f) || fastFlick;
    s_fAnimCommit = commit;
    s_fAnimTarget = commit ? ((s_fDragOff < 0.0f) ? -600.0f : 600.0f) : 0.0f;
    s_fAnimActive = true;
    break;
  }
  case FDRAG_MENU_PULL_DOWN:
  case FDRAG_RECCE_PUSH_DOWN: {
    bool commit = (s_fDragOff >= 105.0f) ||
                  (s_fVelY >= 0.35f && s_fDragOff >= 28.0f);
    s_fAnimCommit = commit;
    s_fAnimTarget = commit ? 450.0f : 0.0f;
    s_fAnimActive = true;
    break;
  }
  case FDRAG_OVERLAY_PUSH_UP:
  case FDRAG_RECCE_PULL_UP: {
    bool commit = (s_fDragOff <= -105.0f) ||
                  (s_fVelY <= -0.35f && s_fDragOff <= -28.0f);
    s_fAnimCommit = commit;
    s_fAnimTarget = commit ? -450.0f : 0.0f;
    s_fAnimActive = true;
    break;
  }
  case FDRAG_BLOCKED_BOUNCE:
    s_fAnimCommit = false;
    s_fAnimTarget = 0.0f;
    s_fAnimActive = true;
    showHudToast("RECCE N/A IN DRAG", COLOR_AMBER, 950);
    break;
  default:
    s_fAnimActive = false;
    break;
  }
}

static void stepFingerDragAnimLocked(float dtSec) {
  if (s_fDragKind == FDRAG_NONE || !s_fAnimActive)
    return;
  float alpha = constrain(dtSec * 22.0f, 0.24f, 1.0f);
  s_fDragOff += (s_fAnimTarget - s_fDragOff) * alpha;
  if (fabsf(s_fAnimTarget - s_fDragOff) > 8.0f)
    return;

  s_fDragOff = s_fAnimTarget;
  if (s_fAnimCommit) {
    switch (s_fDragKind) {
    case FDRAG_VIEW_H:
      S.activeView = s_fDragTargetIdx;
      AudioEngine::instance().enqueueTone(1850, 18, 0.20f, 1, 0, false);
      break;
    case FDRAG_MENU_TAB_H:
      S.menuTab = (MenuTab)s_fDragTargetIdx;
      S.menuFocusIdx = 0;
      AudioEngine::instance().enqueueTone(1650, 18, 0.20f, 1, 0, false);
      break;
    case FDRAG_BLE_TAB_H:
      S.bleTab = (BleOverlayTab)s_fDragTargetIdx;
      maybeAutoScanPhoneTabLocked();
      AudioEngine::instance().enqueueTone(1650, 18, 0.20f, 1, 0, false);
      break;
    case FDRAG_MENU_PULL_DOWN:
      S.menuOpen = true;
      S.menuTab = TAB_SETUP;
      S.menuFocusIdx = 0;
      AudioEngine::instance().enqueueTone(1450, 22, 0.22f, 1, 0, false);
      break;
    case FDRAG_OVERLAY_PUSH_UP:
      if (s_fDragCloseIsBle)
        S.bleOverlayOpen = false;
      else
        S.menuOpen = false;
      AudioEngine::instance().enqueueTone(1250, 20, 0.20f, 1, 0, false);
      break;
    case FDRAG_RECCE_PULL_UP:
      if (S.runState == STATE_RUNNING) {
        stopActiveStageRunLocked(nullptr);
      }
      S.bleOverlayOpen = false;
      S.timeslipOpen = false;
      RecceEngine::instance().enterRecce();
      break;
    case FDRAG_RECCE_PUSH_DOWN:
      RecceEngine::instance().exitRecce();
      break;
    default:
      break;
    }
  }
  s_fDragKind = FDRAG_NONE;
  s_fAnimActive = false;
  s_fDragOff = 0.0f;
}

static void renderFingerDragComposite(uint8_t brtVal) {
  DisplayFastEngine &disp = DisplayFastEngine::instance();
  uint16_t *dst = (uint16_t *)canvas.getBuffer();
  if (!dst || !disp.snapA())
    return;
  s_canvasHasLiveFrame = false;

  switch (s_fDragKind) {
  case FDRAG_VIEW_H:
  case FDRAG_MENU_TAB_H:
  case FDRAG_BLE_TAB_H:
    DisplayFastEngine::compositeHoriz(dst, disp.snapA(), disp.snapB(),
                                      (int16_t)lroundf(s_fDragOff),
                                      lgfx::getSwap16(COLOR_BORDER));
    break;
  case FDRAG_MENU_PULL_DOWN:
    DisplayFastEngine::compositeVertDrawer(
        dst, disp.snapA(), disp.snapB(),
        (int16_t)constrain((int)lroundf(s_fDragOff), 0, 450), true,
        lgfx::getSwap16(COLOR_CYAN));
    break;
  case FDRAG_OVERLAY_PUSH_UP:
    DisplayFastEngine::compositeVertDrawer(
        dst, disp.snapA(), disp.snapB(),
        (int16_t)constrain(450 + (int)lroundf(s_fDragOff), 0, 450), true,
        lgfx::getSwap16(COLOR_AMBER));
    break;
  case FDRAG_RECCE_PULL_UP:
    DisplayFastEngine::compositeVertDrawer(
        dst, disp.snapA(), disp.snapB(),
        (int16_t)constrain(-(int)lroundf(s_fDragOff), 0, 450), false,
        lgfx::getSwap16(COLOR_EMERALD_BRIGHT));
    break;
  case FDRAG_RECCE_PUSH_DOWN:
    DisplayFastEngine::compositeVertDrawer(
        dst, disp.snapA(), disp.snapB(),
        (int16_t)constrain(450 - (int)lroundf(s_fDragOff), 0, 450), false,
        lgfx::getSwap16(COLOR_EMERALD_BRIGHT));
    break;
  case FDRAG_BLOCKED_BOUNCE: {
    memcpy(dst, disp.snapA(), DisplayFastEngine::FRAME_BYTES);
    int h = constrain(-(int)lroundf(s_fDragOff), 0, 64);
    if (h > 4) {
      int ry = SCREEN_HEIGHT - h;
      canvas.fillRoundRect(180, ry, 240, 34, 8, COLOR_AMBER_BG);
      canvas.drawRoundRect(180, ry, 240, 34, 8, COLOR_AMBER);
      hudDrawAaText(canvas, FONT_UI_SM, "RECCE N/A IN DRAG", 300, ry + 11,
                    COLOR_AMBER, COLOR_AMBER_BG, 1);
    }
    break;
  }
  default:
    break;
  }
  disp.submitFrame(dst, brtVal);
}

static void processTouchCalInputLocked(bool touched, int16_t rawX, int16_t rawY,
                                       int16_t tx, int16_t ty, uint32_t now) {
  static uint32_t calLastSeenMs = 0;
  if (!touched) {
    if ((now - calLastSeenMs) >= 35UL) {
      s_touchCalTouchDown = false;
      s_touchCalWaitRelease = false;
      if (s_touchCalAccN > 0 && (s_touchCalStep == 1 || s_touchCalStep == 2)) {
        s_touchCalAccN = 0;
        s_touchCalAccX = 0;
        s_touchCalAccY = 0;
        s_touchCalHoldStartMs = 0;
      }
    }
    return;
  }

  calLastSeenMs = now;
  if (s_touchCalWaitRelease)
    return;

  if (s_touchCalStep == 1 || s_touchCalStep == 2) {
    const int bx0 = (s_touchCalStep == 1) ? 196 : 16;
    const int bx1 = (s_touchCalStep == 1) ? 404 : 186;
    if (tx >= bx0 && tx <= bx1 && ty >= 380) {
      s_touchCalStep = 0;
      s_touchCalTouchDown = false;
      s_touchCalAccN = 0;
      s_touchCalAccX = 0;
      s_touchCalAccY = 0;
      s_touchCalWaitRelease = true;
      AudioEngine::instance().enqueueTone(950, 22, 0.22f, 1, 0, false);
      showHudToast("TOUCH CAL CANCELED", COLOR_AMBER, 900);
      return;
    }

    s_touchCalTouchDown = true;
    if (s_touchCalAccN == 0U) {
      s_touchCalHoldStartMs = now;
      s_touchCalAccX = rawX;
      s_touchCalAccY = rawY;
      s_touchCalAccN = 1U;
    } else {
      const int32_t avgX = s_touchCalAccX / (int32_t)s_touchCalAccN;
      const int32_t avgY = s_touchCalAccY / (int32_t)s_touchCalAccN;
      if (abs((int32_t)rawX - avgX) <= 32 && abs((int32_t)rawY - avgY) <= 32) {
        s_touchCalAccX += rawX;
        s_touchCalAccY += rawY;
        s_touchCalAccN++;
      }
    }

    if (s_touchCalAccN >= 5U && (now - s_touchCalHoldStartMs) >= 130UL) {
      const int16_t medX = (int16_t)((s_touchCalAccX + (int32_t)(s_touchCalAccN / 2U)) /
                                     (int32_t)s_touchCalAccN);
      const int16_t medY = (int16_t)((s_touchCalAccY + (int32_t)(s_touchCalAccN / 2U)) /
                                     (int32_t)s_touchCalAccN);
      s_touchCalAccN = 0;
      s_touchCalAccX = 0;
      s_touchCalAccY = 0;
      s_touchCalTouchDown = false;
      s_touchCalWaitRelease = true;

      if (s_touchCalStep == 1) {
        s_touchCalPt0X = medX;
        s_touchCalPt0Y = medY;
        s_touchCalStep = 2;
        AudioEngine::instance().enqueueTone(1700, 22, 0.25f, 1, 0, false);
      } else {
        s_touchCalPt1X = medX;
        s_touchCalPt1Y = medY;
        const int32_t spanX = (int32_t)s_touchCalPt1X - (int32_t)s_touchCalPt0X;
        const int32_t spanY = (int32_t)s_touchCalPt1Y - (int32_t)s_touchCalPt0Y;
        TouchCalData cand;
        if (spanX != 0 && spanY != 0) {
          const float scaleX =
              (float)(TOUCH_CAL_PT1_X - TOUCH_CAL_PT0_X) / (float)spanX;
          const float scaleY =
              (float)(TOUCH_CAL_PT1_Y - TOUCH_CAL_PT0_Y) / (float)spanY;
          cand.valid = true;
          cand.xMin = (int16_t)lroundf((float)s_touchCalPt0X -
                                       (float)TOUCH_CAL_PT0_X / scaleX);
          cand.xMax = (int16_t)lroundf(
              (float)s_touchCalPt0X +
              (float)(SCREEN_WIDTH - 1 - TOUCH_CAL_PT0_X) / scaleX);
          cand.yMin = (int16_t)lroundf((float)s_touchCalPt0Y -
                                       (float)TOUCH_CAL_PT0_Y / scaleY);
          cand.yMax = (int16_t)lroundf(
              (float)s_touchCalPt0Y +
              (float)(SCREEN_HEIGHT - 1 - TOUCH_CAL_PT0_Y) / scaleY);
        }
        if (cand.valid && isTouchCalSane(cand)) {
          s_touchCal = cand;
          s_touchCalLastErrPx = -1;
          s_touchCalStep = 3;
          AudioEngine::instance().enqueueTone(2000, 26, 0.28f, 1, 0, false);
        } else {
          AudioEngine::instance().enqueueTone(650, 40, 0.28f, 1, 0, false);
          showHudToast("RETRY: TAP BOTTOM-RIGHT (+)", COLOR_AMBER, 1100);
        }
      }
    }
    return;
  }

  // Step 3: Live Verify Crosshair + REDO / SAVE & DONE
  s_touchCalTouchDown = true;
  if (tx >= 18 && tx <= 198 && ty >= 380) {
    s_touchCalStep = 1;
    s_touchCalWaitRelease = true;
    s_touchCalTouchDown = false;
    s_touchCalLastErrPx = -1;
    AudioEngine::instance().enqueueTone(1450, 20, 0.24f, 1, 0, false);
    return;
  }
  if (tx >= 400 && tx <= 582 && ty >= 380) {
    s_touchCalStep = 0;
    s_touchCalTouchDown = false;
    s_touchCalWaitRelease = false;
    s_saveSettingsReq = true;
    AudioEngine::instance().enqueueTone(2150, 28, 0.28f, 1, 0, false);
    showHudToast("TOUCH CALIBRATION SAVED", COLOR_EMERALD_BRIGHT, 1100);
    return;
  }
  if (abs(tx - SCREEN_WIDTH / 2) <= 70 && abs(ty - SCREEN_HEIGHT / 2) <= 70) {
    s_touchCalLastErrPx = (int16_t)lroundf(
        hypotf((float)(tx - SCREEN_WIDTH / 2), (float)(ty - SCREEN_HEIGHT / 2)));
  }
}

void pollTouchInput() {
  static bool touchActive = false;
  static int16_t startX = 0, startY = 0;
  static int16_t anchorX = 0, anchorY = 0;
  static int16_t curX = 0, curY = 0;
  static int16_t prevSampleX = 0, prevSampleY = 0;
  static float fltX = 0.0f, fltY = 0.0f;
  static uint32_t prevSampleMs = 0;
  static uint32_t downMs = 0;
  static uint32_t lastSeenMs = 0;
  static uint32_t lastIdlePollMs = 0;
  static uint32_t lastReleaseTapMs = 0;
  static bool dragEngaged = false;
  static bool holdFired = false;
  static bool holdPreviewShown = false;
  static bool volumeSliding = false;
  static uint8_t outlierStreak = 0;

  // 8-sample velocity ring buffer over ~20..75ms window for crisp, glitch-free flick commits
  static constexpr int VEL_HIST_N = 8;
  static int16_t vhX[VEL_HIST_N] = {};
  static int16_t vhY[VEL_HIST_N] = {};
  static uint32_t vhMs[VEL_HIST_N] = {};
  static uint8_t vhHead = 0, vhCount = 0;

  auto pushVelSample = [&](int16_t x, int16_t y, uint32_t tMs) {
    vhX[vhHead] = x;
    vhY[vhHead] = y;
    vhMs[vhHead] = tMs;
    vhHead = (uint8_t)((vhHead + 1U) % VEL_HIST_N);
    if (vhCount < VEL_HIST_N)
      vhCount++;
  };

  auto computeWindowVelocity = [&](uint32_t tMs, float &outVx, float &outVy) {
    if (vhCount < 2U)
      return;
    const uint8_t newestIdx = (uint8_t)((vhHead + VEL_HIST_N - 1U) % VEL_HIST_N);
    const uint32_t tNew = vhMs[newestIdx];
    int bestIdx = -1;
    for (uint8_t age = 1U; age < vhCount; age++) {
      const uint8_t idx =
          (uint8_t)((vhHead + VEL_HIST_N - 1U - age) % VEL_HIST_N);
      const uint32_t span = tNew - vhMs[idx];
      if (span >= 18UL && span <= 85UL) {
        bestIdx = idx;
      } else if (span > 85UL && bestIdx >= 0) {
        break;
      } else if (bestIdx < 0 && span >= 6UL) {
        bestIdx = idx;
      }
    }
    if (bestIdx >= 0 && (tMs - tNew) < 55UL) {
      const uint32_t dt = max<uint32_t>(6U, tNew - vhMs[bestIdx]);
      outVx = (float)(vhX[newestIdx] - vhX[bestIdx]) / (float)dt;
      outVy = (float)(vhY[newestIdx] - vhY[bestIdx]) / (float)dt;
    }
  };

  const uint32_t now = millis();
  int16_t rawX = 0, rawY = 0;
  int16_t tx = 0, ty = 0;
  bool touched = false;
  bool gotI2cSample = false;

  // Skip I2C poll when idle & CST226SE IRQ (GPIO 8) is HIGH (with 80ms safety poll)
  const bool wantPoll = touchActive || (s_touchCalStep > 0) ||
                        (digitalRead(PIN_TP_INT) == LOW) ||
                        ((now - lastIdlePollMs) >= 80UL);

  if (wantPoll && xWireMutex &&
      xSemaphoreTake(xWireMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
    lastIdlePollMs = now;
    gotI2cSample = true;
    if (amoled.hasTouch()) {
      uint8_t pts = amoled.getPoint(&rawX, &rawY, 1);
      if (pts > 0 && rawX >= -60 && rawX <= SCREEN_WIDTH + 60 &&
          rawY >= -60 && rawY <= SCREEN_HEIGHT + 60) {
        touched = true;
        s_lastRawTouchX = rawX;
        s_lastRawTouchY = rawY;
        applyTouchCalibration(rawX, rawY, tx, ty);
        s_lastCalTouchX = tx;
        s_lastCalTouchY = ty;
      }
    }
    xSemaphoreGive(xWireMutex);
  }

  if (s_touchCalStep > 0) {
    if (gotI2cSample) {
      touchActive = false;
      dragEngaged = false;
      processTouchCalInputLocked(touched, rawX, rawY, tx, ty, now);
    }
    return;
  }

  if (touched) {
    if (!touchActive) {
      lastSeenMs = now;
      touchActive = true;
      startX = anchorX = prevSampleX = curX = tx;
      startY = anchorY = prevSampleY = curY = ty;
      fltX = (float)tx;
      fltY = (float)ty;
      downMs = prevSampleMs = now;
      dragEngaged = false;
      holdFired = false;
      holdPreviewShown = false;
      volumeSliding = false;
      outlierStreak = 0;
      s_fVelX = 0.0f;
      s_fVelY = 0.0f;
      vhHead = 0;
      vhCount = 0;
      pushVelSample(tx, ty, now);
      s_touchSwipeHintMode = 0;
      s_touchSwipePct = 0.0f;

      if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
        // Pressing while an animation settles cancels anim immediately to catch the screen
        if (s_fDragKind != FDRAG_NONE && s_fAnimActive) {
          s_fAnimActive = false;
          s_fDragKind = FDRAG_NONE;
        }
        // Only engage live slider tracking inside slider bar [326..526] so '-' and '+' taps stay crisp
        if (S.menuOpen && S.menuTab == TAB_SETUP && ty >= 326 && ty <= 382 &&
            tx >= 326 && tx <= 526) {
          volumeSliding = true;
          S.menuFocusIdx = SETUP_IDX_VOLUME;
        }
        xSemaphoreGive(xDataMutex);
      }
      return;
    }

    // Reject single-frame CST226SE release/glitched spikes (>160px jump in <35ms)
    const int16_t jumpDist = abs(tx - prevSampleX) + abs(ty - prevSampleY);
    if ((now - lastSeenMs) < 35UL && jumpDist > 160 && outlierStreak == 0U) {
      outlierStreak = 1U;
      return;
    }
    outlierStreak = 0U;
    prevSampleX = tx;
    prevSampleY = ty;
    lastSeenMs = now;

    // Speed-adaptive EMA: smooth micro-jitter at low speed, ~1:1 raw tracking on swipes
    const uint32_t sdt = max<uint32_t>(1U, now - prevSampleMs);
    const float stepDist = hypotf((float)tx - fltX, (float)ty - fltY);
    const float instSpd = stepDist / (float)sdt;
    const float alpha = constrain(0.42f + instSpd * 0.35f, 0.42f, 0.92f);
    fltX += ((float)tx - fltX) * alpha;
    fltY += ((float)ty - fltY) * alpha;
    curX = (int16_t)lroundf(fltX);
    curY = (int16_t)lroundf(fltY);
    prevSampleMs = now;

    pushVelSample(curX, curY, now);
    computeWindowVelocity(now, s_fVelX, s_fVelY);

    const int16_t dx = curX - startX;
    const int16_t dy = curY - startY;
    const int16_t adx = abs(dx);
    const int16_t ady = abs(dy);

    // Live finger drag on Setup Volume Slider
    if (volumeSliding) {
      int pct = (int)lroundf(((float)(curX - 330) * 100.0f) / 192.0f);
      pct = ((constrain(pct, 0, 100) + 2) / 5) * 5;
      if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(8)) == pdTRUE) {
        if ((int)S.audioVolumePct != pct) {
          hudSetAudioVolumeLocked(pct, false);
        }
        xSemaphoreGive(xDataMutex);
      }
      return;
    }

    if (dragEngaged) {
      bool needReRenderB = false;
      HudDisplayNote noteB = {};
      if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(8)) == pdTRUE) {
        updateFingerDragLocked(curX - anchorX, curY - anchorY, needReRenderB,
                               noteB);
        xSemaphoreGive(xDataMutex);
      }
      if (needReRenderB) {
        DisplayFastEngine &disp = DisplayFastEngine::instance();
        if (disp.isReady() && disp.snapB()) {
          renderHudStateIntoBuf(s_dragSnapState, noteB, disp.snapB(), false);
        }
      }
      return;
    }

    if (!holdFired && (adx >= 14 || ady >= 14)) {
      if (holdPreviewShown) {
        syncHoldPreviewState(-1, 0, BTN_HOLD_ACTION_MS);
        s_canvasHasLiveFrame = false;
        holdPreviewShown = false;
      }
      FingerDragRenderJob dragJob = {};
      if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(15)) == pdTRUE) {
        if (engageFingerDragLocked(startX, startY, dx, dy, dragJob)) {
          dragEngaged = true;
          if (s_fDragKind == FDRAG_VIEW_H || s_fDragKind == FDRAG_MENU_TAB_H ||
              s_fDragKind == FDRAG_BLE_TAB_H) {
            anchorX = startX + ((dx > 0) ? 12 : -12);
            anchorY = startY;
          } else {
            anchorX = startX;
            anchorY = startY + ((dy > 0) ? 12 : -12);
          }
          xSemaphoreGive(xDataMutex);
          executeFingerDragRenderOffLock(dragJob);
          return;
        }
        // Fallback discrete swipe for Staging Countdown abort etc.
        if (adx >= 60 || ady >= 60) {
          dragEngaged = true;
          handleTouchSwipeLocked(dx, dy, startX, startY);
          xSemaphoreGive(xDataMutex);
          return;
        }
        xSemaphoreGive(xDataMutex);
      }
      return;
    }

    // Stationary Long Press (Driving Views: Start / Stop Sequence)
    const uint32_t heldMs = now - downMs;
    if (!holdFired && adx < 18 && ady < 18 && heldMs >= 220) {
      bool canTouchHold = false;
      if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
        canTouchHold =
            (!S.menuOpen && !S.bleOverlayOpen && !S.recce.active &&
             !S.timeslipOpen && S.runState != STATE_STAGING_COUNTDOWN &&
             !S.alarmPopupVisible);
        if (canTouchHold) {
          S.activeHoldBtn = 1;
          S.activeHoldElapsedMs = heldMs;
          S.activeHoldTargetMs = 650;
          holdPreviewShown = true;
        }
        xSemaphoreGive(xDataMutex);
      }
      if (canTouchHold && heldMs >= 650) {
        holdFired = true;
        holdPreviewShown = false;
        if (xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(15)) == pdTRUE) {
          S.activeHoldBtn = -1;
          S.activeHoldElapsedMs = 0;
          if (S.runState == STATE_RUNNING) {
            stopActiveStageRunLocked("RUN STOPPED");
          } else {
            startStageCountdown();
          }
          xSemaphoreGive(xDataMutex);
        }
      }
    }
    return;
  }

  // Only count release time if we actually got an I2C touch sample (avoid BMI088 contention false releases)
  if (touchActive) {
    if (!gotI2cSample || (now - lastSeenMs) < 28UL) {
      return;
    }
    s_touchSwipeHintMode = 0;
    s_touchSwipePct = 0.0f;

    if (holdPreviewShown) {
      syncHoldPreviewState(-1, 0, BTN_HOLD_ACTION_MS);
      holdPreviewShown = false;
    }

    if (volumeSliding) {
      volumeSliding = false;
      touchActive = false;
      if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
        if (S.audioMode != AUDIO_MUTED && S.audioVolumePct > 0) {
          AudioEngine::instance().playVolumePreviewBeep();
        }
        xSemaphoreGive(xDataMutex);
      }
      return;
    }

    if (dragEngaged) {
      dragEngaged = false;
      touchActive = false;
      computeWindowVelocity(now, s_fVelX, s_fVelY);
      if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(15)) == pdTRUE) {
        if (s_fDragKind != FDRAG_NONE)
          releaseFingerDragLocked();
        xSemaphoreGive(xDataMutex);
      }
      return;
    }

    const int16_t dx = curX - startX;
    const int16_t dy = curY - startY;
    if (!holdFired && abs(dx) < 20 && abs(dy) < 20 &&
        (now - lastReleaseTapMs) >= 120UL) {
      lastReleaseTapMs = now;
      if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(15)) == pdTRUE) {
        handleTouchPointLocked(startX, startY);
        xSemaphoreGive(xDataMutex);
      }
    }
    touchActive = false;
  }
}

// ============================================================================
// SYSTEM SETUP
// ============================================================================
void setup() {
  Serial.begin(115200);
  initGamma22Lut();

  xDataMutex = xSemaphoreCreateMutex();
  xWireMutex = xSemaphoreCreateMutex();
  xSdMutex = xSemaphoreCreateMutex();

  // 1. Switched 5.0V Boost Rail & Diode-Matrix Pushbuttons
  pinMode(PIN_5V_EN, OUTPUT);
  digitalWrite(PIN_5V_EN, HIGH);

  pinMode(PIN_BTN_1, INPUT_PULLUP);
  pinMode(PIN_BTN_2, INPUT_PULLUP);
  pinMode(PIN_BTN_BOOT, INPUT_PULLUP);

  // 2. Shared I2C Bus (CST226SE, SY6970, BMI088, optional TMP117) & QSPI AMOLED
  Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
  amoled.beginAMOLED_241(true, true); // Disable STAT LED strobing & manual SD mount right below
  pinMode(PIN_TP_INT, INPUT);
  Wire.setClock(400000); // Re-enforce 400kHz after XPowersLib re-inits Wire
  amoled.setBrightness(255);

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

  uint8_t detectedTmpAddr = 0;
  S.tmp117Present = probeTmp117(&detectedTmpAddr);
  S.tmp117Addr = detectedTmpAddr;
  initSy6970Safe(S.tmp117Present);
  S.chargeLimitMa = S.battPresent ? (S.tmp117Present ? 3008U : 1536U) : 0U;
  S.amoledTempC = amoled.readCoreTemp();

  int bootReg0c = amoled.SY.readRegister(SY6970_REG_FAULT);
  if (bootReg0c >= 0) {
    uint8_t faultByte = (uint8_t)bootReg0c;
    S.pmicNtcStat = (uint8_t)(faultByte & 0x07U);
    S.pmicNtcFault = (S.pmicNtcStat != 0);
    if ((faultByte & 0xF8U) != 0) {
      S.pmicFaultCount++;
      S.lastPmicFaultMask = faultByte;
      saveFaultsNvs();
    }
  }

  S.vbusPresent = amoled.isVbusIn();
  if (S.battPresent) {
    float bootMv = (float)amoled.getBattVoltage();
    if (bootMv > 2500.0f) {
      S.battV = bootMv / 1000.0f;
    }
    S.chgStatus = (uint8_t)amoled.SY.chargeStatus();
    S.isCharging = (S.vbusPresent && (S.chgStatus == 1 || S.chgStatus == 2));
    loadBattNvs(S.battV);
  } else {
    S.battV = 0.0f;
    S.battPct = 0;
    S.chgStatus = 0;
    S.isCharging = false;
  }
#if !HUD_TESTING_DISABLE_ERRORS
  if (!S.faultBannerDismissed) {
    showHudToast("ABNORMAL RESET LOGGED", hudCol(COLOR_RED), 2200);
  }
#endif

  // 4. Mount LittleFS WAV Audio Partition + MicroSD SPI Card (CS=1, MOSI=2,
  // SCK=3, MISO=4)
  S.littleFsOk = LittleFS.begin(false, "/littlefs", 10, "spiffs");
  if (!S.littleFsOk) {
    Serial.println("[FS] LittleFS mount failed (format-on-fail disabled).");
  }
  S.sdOk = amoled.installSD();

  // 5. PSRAM Trace & Recce Engine Allocation
  TrackProEngine::instance().begin();
  RecceEngine::instance().begin();

  // 6. Initialize Crash-Proof IDF RMT 23x WS2812B Engine
  ledBus.begin(PIN_LED_DATA, leds, TOTAL_LEDS);
  ledBus.setBrightness(255);
  ledBus.clear(true);

  // 7. Full-Duplex 16kHz Shared I2S + WAV Co-Driver Engine & INMP441 Mic
  // Monitor
  AudioEngine::instance().begin();
  AudioEngine::instance().enqueueTone(1760, 65, 0.35f, 1, 0, false);

  // 8. GNSS MAX-M10S on UART1 @ 25Hz UBX-NAV-PVT (+ NMEA fallback)
  GPSSerial.setRxBufferSize(1024);
  GPSSerial.begin(115200, SERIAL_8N1, PIN_GPS_RX, PIN_GPS_TX);
  bool ubloxOk = ublox.begin(GPSSerial, 350);
  if (!ubloxOk) {
    GPSSerial.updateBaudRate(9600);
    if (ublox.begin(GPSSerial, 350)) {
      ublox.setSerialRate(115200);
      delay(50);
      GPSSerial.updateBaudRate(115200);
      ubloxOk = ublox.begin(GPSSerial, 350);
      if (!ubloxOk) {
        GPSSerial.updateBaudRate(9600);
        ubloxOk = ublox.begin(GPSSerial, 350);
      }
    }
  }
  if (ubloxOk) {
    S.ubloxOnline = true;
    ublox.setUART1Output(COM_TYPE_UBX);
    ublox.setNavigationFrequency(25);
    ublox.setAutoPVT(true);
  }

  // 9. Bosch BMI088 IMU @ 200Hz polling (400Hz internal ODR, +-12G / 1000dps)
  bmi = new Bmi088(Wire, 0x18, 0x68);
  int bmiStatus = bmi ? bmi->begin() : -1;
  if (bmiStatus < 0) {
    // Fallback probe on alternate SDO strap (0x19 / 0x69)
    delete bmi;
    bmi = new Bmi088(Wire, 0x19, 0x69);
    bmiStatus = bmi ? bmi->begin() : -1;
  }
  if (bmi && bmiStatus >= 0) {
    bmi->setOdr(Bmi088::ODR_400HZ);
    bmi->setRange(Bmi088::ACCEL_RANGE_12G, Bmi088::GYRO_RANGE_1000DPS);
    if (!s_imuCalSaved) {
      float bx = 0.0f, by = 0.0f, bz = 0.0f;
      for (int i = 0; i < 32; i++) {
        bmi->readSensor();
        bx += bmi->getAccelX_mss() / 9.80665f;
        by += bmi->getAccelY_mss() / 9.80665f;
        bz += bmi->getAccelZ_mss() / 9.80665f;
        delay(4);
      }
      S.imuBiasX = bx / 32.0f;
      S.imuBiasY = by / 32.0f;
      S.imuBiasZ = (bz / 32.0f) - 1.0f;
    }
    S.imuOnline = true;
  } else {
    delete bmi;
    bmi = nullptr;
    S.imuOnline = false;
  }

  // 10. Unified NimBLE Multi-Role Stack (OBD Central + 0xFF10 Phone Bridge +
  // Action Cam)
  registerAllBleCallbacks();
  BleObdEngine::instance().begin();
  PhoneBridgeEngine::instance().begin();
  CamBleEngine::instance().begin();

  // 11. Hardware Task Watchdog (6s timeout) & 200Hz Sensor Task (Core 0)
  esp_task_wdt_init(6, true);
  esp_task_wdt_add(nullptr);
  xTaskCreatePinnedToCore(sensorTelemetryTask, "Sensor200Hz", 8192, nullptr, 2,
                          &hSensorTask, 0);

  Serial.println("[SYSTEM] LILYGO T4-S3 Production HUD Initialized.");
}

// ============================================================================
// CORE 1 MAIN UI, TOUCH & LED LOOP (~60Hz)
// ============================================================================
static uint32_t calcUiVisualKey(const HUDState &s, uint32_t nowMs) {
  uint32_t h = 2166136261UL;
  auto mix = [&](uint32_t v) {
    h ^= v;
    h *= 16777619UL;
  };
  auto mixStr = [&](const char *str, size_t maxLen) {
    if (!str)
      return;
    for (size_t i = 0; i < maxLen && str[i] != '\0'; i++) {
      mix((uint32_t)(uint8_t)str[i]);
    }
    mix(0xFFU);
  };
  mix((uint32_t)s.powerPhase | ((uint32_t)s.runState << 4) |
      ((uint32_t)s.activeView << 8) | ((uint32_t)s.stageIdx << 12) |
      ((uint32_t)s.freeStageType << 16) |
      ((uint32_t)s.freeGateSeparated << 18));
  mix((s.menuOpen ? 1U : 0U) | ((uint32_t)s.menuTab << 1) |
      ((uint32_t)(uint8_t)s.menuFocusIdx << 4) |
      (s.bleOverlayOpen ? (1U << 12) : 0U) | ((uint32_t)s.bleTab << 13) |
      ((uint32_t)(uint8_t)s.bleFocusIdx << 16) |
      ((uint32_t)s.bleState << 24) | ((uint32_t)s.bleCandidateCount << 28));
  mix(((uint32_t)s.phone.state) | ((uint32_t)s.phone.candidateCount << 4) |
      ((uint32_t)(uint8_t)s.phone.focusIdx << 8) |
      ((uint32_t)s.cam.state << 16) | ((uint32_t)s.cam.candidateCount << 20) |
      ((uint32_t)(uint8_t)s.cam.focusIdx << 24));
  mix(((uint32_t)s.copilotAudioOut) | ((uint32_t)s.phone.routeMode << 2) |
      (s.phone.clientLink ? (1U << 4) : 0U) |
      (s.cam.recording ? (1U << 5) : 0U) |
      (s.cam.autoRecOnLaunch ? (1U << 6) : 0U) |
      (s.cam.autoStopOnFinish ? (1U << 7) : 0U) |
      (s.cam.hilightOnSync ? (1U << 8) : 0U) |
      (s.cam.gpsPushOn ? (1U << 9) : 0U) |
      ((uint32_t)s.cam.bondedProto << 10) |
      ((uint32_t)(uint8_t)s.phone.batteryPct << 16) |
      ((uint32_t)s.cam.camBattPct << 24));
  mix(s.phone.txCuePkts ^ (s.phone.txTelemPkts << 1) ^
      ((uint32_t)s.cam.hilightCount << 16) ^ (s.cam.gpsPushPkts << 3));
  if (s.cam.recording) {
    mix((uint32_t)s.cam.recElapsedSec);
  }
  mix((s.recce.active ? 1U : 0U) | ((uint32_t)s.recce.modPage << 1) |
      ((uint32_t)s.recce.recState << 4) |
      (s.recce.verifyMode ? (1U << 6) : 0U) |
      ((uint32_t)s.recce.autoMode << 7) |
      (RecceEngine::instance().isClearArmed() ? (1U << 9) : 0U) |
      ((uint32_t)s.recce.passNum << 10) |
      ((uint32_t)s.recce.selectedModsMask << 18) |
      ((uint32_t)(s.recce.draftGrade & 0x3FU) << 26));
  mix((uint32_t)s.recce.noteCount | ((uint32_t)s.recce.selectedNoteIdx << 16));
  mix(s.recce.trackPtCount);
  mixStr(s.recce.draftDir, sizeof(s.recce.draftDir));
  mixStr(s.recce.draftMods, sizeof(s.recce.draftMods));
  mix((s.timeslipOpen ? 1U : 0U) | (s.alarmPopupVisible ? 2U : 0U) |
      (s.ignSleepActive ? 4U : 0U) | (!s.faultBannerDismissed ? 8U : 0U) |
      (s.demoSimOn ? 16U : 0U) | (s.evMode ? 32U : 0U) |
      (s.colorFillOn ? 64U : 0U) | (s.nightStageOn ? 128U : 0U) |
      (s.unitsImperial ? 256U : 0U) | ((uint32_t)s.audioMode << 10) |
      ((uint32_t)s.audioVolumePct << 12) | ((uint32_t)s.scrBrightIdx << 20) |
      ((uint32_t)s.ledBrightIdx << 22) | (s.debugHud ? (1U << 24) : 0U) |
      (s.shiftLightsOn ? (1U << 25) : 0U) |
      ((uint32_t)s.sideLedMode << 26) | ((uint32_t)s.deltaLedMode << 28) |
      (s.deltaLedCenterOut ? (1U << 30) : 0U));
  mix(((uint32_t)s.dataSource) | ((uint32_t)s.vehSimPreset << 4) |
      (s_sleepConfirmArmed ? (1U << 8) : 0U) |
      (s.manualAbs ? (1U << 9) : 0U) | (s.manualEsc ? (1U << 10) : 0U) |
      (s.manualTc ? (1U << 11) : 0U) |
      (s.chassisAidDemoOn ? (1U << 12) : 0U) |
      (s.absActive ? (1U << 13) : 0U) | (s.escActive ? (1U << 14) : 0U) |
      (s.tcActive ? (1U << 15) : 0U) | (s.alarmForceOpen ? (1U << 16) : 0U) |
      ((s.greenGoFlash && nowMs < s.greenGoExpireMs) ? (1U << 17) : 0U) |
      (s.clapFlashActive ? (1U << 18) : 0U) |
      (s.isLogging ? (1U << 19) : 0U) | (s.sdOk ? (1U << 20) : 0U) |
      (s.littleFsOk ? (1U << 21) : 0U) | (s.imuOnline ? (1U << 22) : 0U) |
      (s.ubloxOnline ? (1U << 23) : 0U));
  mix(s.alarmPopupHash ^ ((uint32_t)s.sensorValidMask << 16));
  mix(((uint32_t)s.evPresetIdx) | ((uint32_t)s.evTelemetrySource << 4) |
      ((uint32_t)s.evSideLedStyle << 8) | ((uint32_t)s.obdEvProfile << 12) |
      ((uint32_t)s.evMassKg << 16));
  mix(((uint32_t)s.evMaxDriveKw) | ((uint32_t)s.evMaxRegenKw << 16));
  mix(((uint32_t)(uint16_t)lroundf(s.evMaxRegenG * 100.0f)) |
      ((uint32_t)(uint16_t)lroundf(s.evSocPct * 2.0f) << 16));
  mix(((uint32_t)s.drag.treeType) | ((uint32_t)s.drag.stage << 2) |
      (s.drag.falseStart ? 16U : 0U) | (s.drag.greenLit ? 32U : 0U) |
      (s.drag.redLit ? 64U : 0U) | (s.drag.treeHoldWaiting ? 128U : 0U) |
      (s.drag.preStageLit ? 256U : 0U) | (s.drag.stageLit ? 512U : 0U) |
      (s.drag.amberLit[0] ? 1024U : 0U) | (s.drag.amberLit[1] ? 2048U : 0U) |
      (s.drag.amberLit[2] ? 4096U : 0U) | ((uint32_t)s.track.stint << 13) |
      (s.track.pitLimiterOn ? (1U << 15) : 0U) |
      (s.track.brakeBoardActive ? (1U << 16) : 0U) |
      ((uint32_t)s.lapNum << 17) |
      ((uint32_t)(uint8_t)(s.activeHoldBtn + 1) << 25));
  if (s.activeHoldBtn >= 0) {
    mix(s.activeHoldElapsedMs / 30U);
  }
  if (s.resultsTimerSec > 0.0f) {
    mix((uint32_t)ceilf(s.resultsTimerSec * 2.0f));
  }
  if (s.ignSleepActive) {
    mix((uint32_t)max(0, (int)ceilf(s.ignSleepRemSec)));
  }
  if (s.track.lapHoldSec > 0.0f) {
    mix(1U | ((uint32_t)s.track.lapHoldKind << 1) |
        ((uint32_t)s.track.lapHoldNo << 4));
  }
  mix((uint32_t)lroundf(s.track.bestLapSec * 100.0f) ^
      ((uint32_t)lroundf(s.track.predLapSec * 10.0f) << 16));
  mix((uint32_t)lroundf(s.track.vminKph) ^
      ((uint32_t)lroundf(s.track.vmaxKph) << 16));
  mix((s.gpsFixOk ? 1U : 0U) | (s.obdOk ? 2U : 0U) |
      (s.vbusPresent ? 4U : 0U) | (s.battPresent ? 8U : 0U) |
      (s.isCharging ? 16U : 0U) | (s.thermalPaused ? 32U : 0U) |
      (s.thermalFoldback ? 64U : 0U) | (s.pmicNtcFault ? 128U : 0U) |
      ((uint32_t)s.lowBattStage << 8) | ((uint32_t)s.sats << 12) |
      ((uint32_t)s.battPct << 20));
  mix(((uint32_t)s.redlineRpm) | ((uint32_t)s.dtcCount << 16));
  mix((uint32_t)lroundf(s.speedKph * 2.0f));
  mix((uint32_t)(s.rpm / 25U) | ((uint32_t)s.gear << 16) |
      ((uint32_t)s.activePacenoteIdx << 20));
  mix((uint32_t)lroundf(s.deltaSec * 100.0f));
  mix((uint32_t)lroundf(s.distMeters * 2.0f));
  mix((uint32_t)lroundf(s.longG * 50.0f) ^ ((uint32_t)lroundf(s.latG * 50.0f) << 16));
  mix((uint32_t)lroundf(s.evPowerKw) ^ ((uint32_t)lroundf(s.evRegenKw) << 16));
  if (s.runState == STATE_RUNNING) {
    mix((uint32_t)lroundf(s.elapsedSec * 100.0f));
  } else if (s.runState == STATE_STAGING_COUNTDOWN) {
    mix((uint32_t)lroundf(s.wrcCountdownSec * 20.0f));
  }
  if (s.toastText[0] && nowMs < s.toastExpireMs) {
    mixStr(s.toastText, sizeof(s.toastText));
    mix(((uint32_t)s.toastColor << 16) ^ (uint32_t)s.toastExpireMs);
  }
  if (s_touchCalStep > 0) {
    mix((uint32_t)s_touchCalStep | ((uint32_t)s_touchCalTouchDown << 4) |
        ((uint32_t)s_touchCalWaitRelease << 5) |
        ((uint32_t)s_touchCalAccN << 8) |
        ((uint32_t)(s_touchCalLastErrPx + 2) << 16));
    mix(((uint32_t)(s_lastCalTouchX + 100) << 16) |
        (uint32_t)(s_lastCalTouchY + 100));
  } else if (s.menuOpen && s.menuTab == TAB_DEBUG) {
    mix((uint32_t)(s_lastRawTouchX + 100) |
        ((uint32_t)(s_lastRawTouchY + 100) << 12) |
        (s_touchCal.valid ? (1U << 30) : 0U));
  }
  if (s.stageIdx < STAGE_COUNT &&
      (s.customGateValid[s.stageIdx] || s.customFinValid[s.stageIdx])) {
    mix((s.customGateValid[s.stageIdx] ? 1U : 0U) |
        (s.customFinValid[s.stageIdx] ? 2U : 0U));
  }
  if (s.menuOpen || s.bleOverlayOpen) {
    mix(hudGetLogSeq());
    mix((uint32_t)s.bleLogCount | ((uint32_t)s.phone.logCount << 8) |
        ((uint32_t)s.cam.logCount << 16) |
        ((uint32_t)s.obdEvProfile << 24));
    mix((uint32_t)lround(s.gpsLat * 10000.0) ^
        ((uint32_t)lround(s.gpsLon * 10000.0) << 16));
    if (s.bleOverlayOpen) {
      mixStr(s.bleFailMsg, sizeof(s.bleFailMsg));
      mixStr(s.bleBondedName, sizeof(s.bleBondedName));
      mixStr(s.phone.failMsg, sizeof(s.phone.failMsg));
      mixStr(s.phone.bondedName, sizeof(s.phone.bondedName));
      mixStr(s.cam.failMsg, sizeof(s.cam.failMsg));
      mixStr(s.cam.bondedName, sizeof(s.cam.bondedName));
      mixStr(s.cam.lastCmdLabel, sizeof(s.cam.lastCmdLabel));
      mixStr(s.cam.lastCmdHex, sizeof(s.cam.lastCmdHex));
    }
  }
  if (s.activeView == 4 || s.debugHud) {
    mix((uint32_t)lroundf(s.battV * 20.0f) | ((uint32_t)s.actualChgMa << 10) |
        ((uint32_t)(uint16_t)lroundf(s.amoledTempC) << 22));
    mix((uint32_t)lroundf(s.hdop * 10.0f) |
        ((uint32_t)(uint16_t)s.ectC << 10) |
        ((uint32_t)lroundf(s.oilPressBar * 10.0f) << 20));
    mix(((uint32_t)(uint16_t)s.oilTempC) |
        ((uint32_t)(uint16_t)s.iatTempC << 16));
    mix(((uint32_t)(uint16_t)lroundf(s.car12vV * 20.0f)) |
        ((uint32_t)(uint16_t)lroundf(s.boostBar * 50.0f) << 16));
    mix(((uint32_t)(uint16_t)lroundf(s.tpmsMinBar * 20.0f)) |
        ((uint32_t)(uint16_t)s.brkTempC << 16));
    mix(((uint32_t)(uint16_t)lroundf(s.battTempC * 2.0f)) |
        ((uint32_t)(uint16_t)lroundf(s.pcbTempC * 2.0f) << 16));
    mix(s.sdLogRows ^ ((uint32_t)s.syncCount << 16));
    if (s.evMode) {
      mix(((uint32_t)(uint16_t)s.evHvPackV) |
          ((uint32_t)(uint16_t)s.evCellTempC << 16));
      mix(((uint32_t)(uint16_t)s.evInvTempC) |
          ((uint32_t)(uint16_t)s.evMotTempC << 16));
      mix(((uint32_t)s.evCellDeltaMv) |
          ((uint32_t)(uint16_t)lroundf(s.evAux12vV * 20.0f) << 16));
    }
  }
  if (s.debugHud ||
      (s.bleOverlayOpen &&
       (s.bleState == BLE_SCANNING || s.phone.state == PHN_SCANNING ||
        s.cam.state == CAM_SCANNING))) {
    mix(nowMs / 250UL); // Refresh debug stats & live BLE scan list 4x/sec
  }
  const bool redlineStrobe =
      (!s.evMode && s.redlineRpm > 0 &&
       (float)s.rpm >= (float)s.redlineRpm * 0.965f);
  if (redlineStrobe || s.absActive || s.escActive || s.tcActive ||
      s.cam.recording || s.alarmPopupVisible || s.alarmPopupHash != 0) {
    mix(nowMs / 80UL);
  }
  if (s.shiftTestTimerSec > 0.0f || s.hazardLedTimerSec > 0.0f ||
      s.ledTestTimerSec > 0.0f || (s.runState == STATE_STAGING_COUNTDOWN)) {
    mix(nowMs / 40UL);
  }
  return h;
}

void loop() {
  const uint32_t frameStartMs = millis();
  static uint32_t lastFrameMs = millis();
  static uint32_t lastVisualKey = 0;
  static bool hasVisualKey = false;
  static int16_t lastDragCompOff = 32767;
  static uint8_t lastDragCompKind = 255;

  esp_task_wdt_reset();
  checkHardwareButtons();
  pollTouchInput();
  if (!s_sleepRequested) {
    drainDeferredBleOps();
  }
  if (s_sleepConfirmArmed && xDataMutex &&
      xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(3)) == pdTRUE) {
    if (!S.menuOpen || S.menuTab != TAB_SETUP ||
        S.menuFocusIdx != SETUP_IDX_SLEEP) {
      s_sleepConfirmArmed = false;
    }
    xSemaphoreGive(xDataMutex);
  }

  if (RecceEngine::instance().consumePendingExport()) {
    RecceEngine::instance().exportAllFormatsToSd();
  }
  if (s_clearFaultsReq) {
    s_clearFaultsReq = false;
    clearFaultsNvs();
    showHudToast("FAULT COUNTERS CLEARED", COLOR_CYAN, 1100);
  }
  if (s_saveSettingsReq) {
    s_saveSettingsReq = false;
    saveSettingsNvs();
  }
  if (s_saveBattNvsReq) {
    s_saveBattNvsReq = false;
    saveBattNvs();
  }
  if (s_saveFaultsReq) {
    s_saveFaultsReq = false;
    saveFaultsNvs();
  }
  if (s_sleepRequested) {
    enterDeepSleep();
    return;
  }

  HudDisplayNote dispNote = {};
  bool haveSnap = false;
  bool goSleep = false;
  bool dragActiveRender = false;

  if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(15)) == pdTRUE) {
    PhoneCmdMsg remoteCmd;
    while (BleRadioCoordinator::instance().popPhoneRemoteCmd(remoteCmd)) {
      hudDispatchPhoneRemoteCmd(remoteCmd.opcode, remoteCmd.arg);
    }

    uint32_t now = millis();
    uint32_t dtMs = max<uint32_t>(1U, now - lastFrameMs);
    lastFrameMs = now;
    S.hudFps = S.hudFps * 0.90f + (1000.0f / (float)dtMs) * 0.10f;
    stepSensorAlarmPopup((float)dtMs * 0.001f);
    stepFingerDragAnimLocked((float)dtMs * 0.001f);
    dragActiveRender = (s_fDragKind != FDRAG_NONE);

    if (!dragActiveRender) {
      const StageDef curDispSt = hudResolveStage(S);
      dispNote = resolveActiveHudNote(curDispSt, S);
    }

    s_renderSnap = S;
    goSleep = s_sleepRequested;
    haveSnap = true;
    xSemaphoreGive(xDataMutex);
  }

  if (goSleep) {
    enterDeepSleep();
    return;
  }
  drainDeferredBleOps();

  if (haveSnap) {
    uint8_t brtVal = (s_renderSnap.scrBrightIdx == 1)
                         ? 190
                         : ((s_renderSnap.scrBrightIdx == 2) ? 115 : 255);
    s_pendingAmoledBrt = brtVal;

#if HUD_TESTING_DISABLE_ERRORS
    static uint32_t s_lastDrawUs = 0;
#endif
    if (dragActiveRender) {
      hasVisualKey = false; // Force clean full sync once drag finishes
      const int16_t curDragPx = (int16_t)lroundf(s_fDragOff);
      if (curDragPx != lastDragCompOff ||
          (uint8_t)s_fDragKind != lastDragCompKind) {
        lastDragCompOff = curDragPx;
        lastDragCompKind = (uint8_t)s_fDragKind;
#if HUD_TESTING_DISABLE_ERRORS
        uint32_t tDraw0 = micros();
#endif
        renderFingerDragComposite(brtVal);
#if HUD_TESTING_DISABLE_ERRORS
        s_lastDrawUs = micros() - tDraw0;
#endif
      }
    } else {
      lastDragCompKind = 255;
      const uint32_t visKey = calcUiVisualKey(s_renderSnap, frameStartMs);
      if (!hasVisualKey || visKey != lastVisualKey) {
        lastVisualKey = visKey;
        hasVisualKey = true;
#if HUD_TESTING_DISABLE_ERRORS
        uint32_t tDraw0 = micros();
#endif
        renderDisplayFrame(s_renderSnap, dispNote);
#if HUD_TESTING_DISABLE_ERRORS
        s_lastDrawUs = micros() - tDraw0;
#endif
      }
    }
    updateHardwareLeds(s_renderSnap);

#if HUD_TESTING_DISABLE_ERRORS
    static uint32_t s_lastBenchLogMs = 0;
    if ((frameStartMs - s_lastBenchLogMs) >= 2000UL) {
      s_lastBenchLogMs = frameStartMs;
      Serial.printf(
          "[BENCH] up=%lus fps=%.1f drawUs=%lu cmpUs=%lu waitUs=%lu teWaitUs=%lu txUs=%lu dirty=%u/25 spi=%uM te=%.1fHz teCnt=%lu cal=%u rst=%d view=%u\n",
          (unsigned long)(frameStartMs / 1000UL), (double)s_renderSnap.hudFps,
          (unsigned long)s_lastDrawUs,
          (unsigned long)DisplayFastEngine::instance().lastCmpUs(),
          (unsigned long)DisplayFastEngine::instance().lastWaitUs(),
          (unsigned long)DisplayFastEngine::instance().lastTeWaitUs(),
          (unsigned long)DisplayFastEngine::instance().lastTxUs(),
          (unsigned)DisplayFastEngine::instance().lastDirtyStrips(),
          (unsigned)DisplayFastEngine::instance().spiClockMhz(),
          (double)DisplayFastEngine::instance().teHz(),
          (unsigned long)DisplayFastEngine::instance().teBlankCount(),
          s_touchCal.valid ? 1U : 0U, (int)esp_reset_reason(),
          (unsigned)s_renderSnap.activeView);
    }
#endif
  }

  const uint32_t frameSpentMs = millis() - frameStartMs;
  const uint32_t frameWaitMs =
      (frameSpentMs < 16UL) ? (16UL - frameSpentMs) : 1UL;
  vTaskDelay(pdMS_TO_TICKS(frameWaitMs));
}
