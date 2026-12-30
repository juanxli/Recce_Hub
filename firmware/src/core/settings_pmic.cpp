#include "hud_runtime.h"


uint8_t gammaScale(uint8_t ch, float intensity) {
  float raw =
      constrain((float)ch * constrain(intensity, 0.0f, 1.0f), 0.0f, 255.0f);
  return GAMMA22[(uint8_t)(raw + 0.5f)];
}

// ============================================================================
// TMP117 / SY6970 / VTC6 BATTERY & THERMAL HELPERS (I2C CALLERS HOLD
// xWireMutex)
// ============================================================================
bool probeTmp117(uint8_t *outAddr) {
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

bool readTmp117C(uint8_t addr, float *outC) {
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

bool setSy6970RegMasked(uint8_t reg, uint8_t clearMask,
                               uint8_t setBits) {
  int cur = amoled.SY.readRegister(reg);
  if (cur < 0)
    return false;
  uint8_t nextVal =
      (uint8_t)(((uint8_t)cur & (uint8_t)(~clearMask)) | (setBits & clearMask));
  return amoled.SY.writeRegister(reg, nextVal) == 0;
}

bool setSy6970FastChargeMa(uint16_t ma) {
  uint16_t clamped = min<uint16_t>(BMS_MAX_CHARGE_MA, ma);
  uint8_t code = (uint8_t)((clamped / 64U) & 0x7FU);
  return setSy6970RegMasked(SY6970_REG_ICHG, 0x7F, code);
}

// Force SY6970 input current limit to 3250mA (REG00=0x3F: EN_HIZ=0, EN_ILIM=0,
// IINLIM=3250mA) and disable AUTO_DPDM & AICL (REG02[4]=0, REG02[1:0]=00) so
// USB Host SDP BC1.2 detection or AICL cannot overwrite IINLIM back down to
// 500mA (~400mA net battery charge).
void enforceSy6970InputLimit3250Locked() {
  amoled.SY.disableAutoDetectionDPDM();
  amoled.SY.disableDetectionDPDM();
  amoled.SY.disableInputCurrentLimit(); // REG02 bit 4: AICL_EN = 0
  amoled.SY.writeRegister(0x00, 0x3F);  // EN_HIZ=0, EN_ILIM=0, IINLIM=3250mA
}

// XPowersLib's amoled.isVbusIn() only checks REG0B[7:5] (BUS_STAT != 0), which
// stays 000 when AUTO_DPDM_EN is disabled or when a power-only / non-DPDM cable
// is attached! Real hardware VBUS detection on SY6970 uses REG11[7] (BUS_GD
// comparator) or REG0B[2] (PG_STAT).
bool hudIsSy6970VbusPresentLocked() {
  int r11 = amoled.SY.readRegister(0x11);
  if (r11 >= 0 && (r11 & 0x80) != 0) {
    return true; // REG11 bit 7: BUS_GD (hardware BUS attached comparator)
  }
  int r0b = amoled.SY.readRegister(0x0B);
  if (r0b >= 0) {
    if ((r0b & 0x04) != 0)
      return true; // REG0B bit 2: PG_STAT (Power Good)
    if (((r0b >> 5) & 0x07) != 0)
      return true; // REG0B[7:5]: BUS_STAT
  }
  return false;
}

volatile bool s_reprobeBattReq = false;
volatile bool s_maxChgOverrideVol = false;

bool hudProbeSy6970BatteryLocked() {
  if (!hudIsSy6970VbusPresentLocked())
    return true; // Running off VBAT / bench PSU on P3
  amoled.SY.disableCharge();
  amoled.SY.enableBatLoad();
  delay(35);
  uint16_t mv = amoled.getBattVoltage();
  amoled.SY.disableBatLoad();
  return (mv >= 2700U);
}

void initSy6970Safe(bool tmpPresent) {
  amoled.SY.disableWatchdog();
  amoled.SY.disableCurrentLimitPin();
  amoled.SY.disableStatLed();
  amoled.SY.enableBatterPowerPath();
  amoled.SY.exitHizMode();
  // Bypass XPowersLib SY6970 setVinDpmThreshold() bug
  // (POWERS_SY6970_VINDPM_VOL_BASE=4550 underflows <4.55V to
  // FORCE_VINDPM 14.8V): Set absolute VINDPM = 4.30V (REG_0DH = 0x91:
  // VINDPM_MODE=1, 2.6V + 17*0.1V = 4.3V) so USB cable IR drop doesn't throttle
  // charge current at 4.5-4.6V
  amoled.SY.writeRegister(0x0D, 0x91);
  // Disable AUTO_DPDM & AICL and lock IINLIM=3250mA (prevents BC1.2 SDP from
  // clamping input to 500mA -> ~400mA charge)
  enforceSy6970InputLimit3250Locked();
  amoled.SY.disableHVDCP();
  // Safe masked writes for XPowersLib REG_03H (SYS_MIN=3.5V [101] so VSYS
  // keeps 3.3V LDO above brownout during Wi-Fi TX peaks) and REG_06H
  // (VREG=4208mV = 4.20V cell target)
  setSy6970RegMasked(SY6970_REG_SYS, 0x0E, 0x0A);
  setSy6970RegMasked(SY6970_REG_VREG, 0xFC,
                     hud_granular::sy6970VregBits(g_granularCfg.pmicVreg410));
  amoled.SY.writeRegister(
      0x08, hud_granular::sy6970Reg08ForBatComp(g_granularCfg.pmicBatCompMohm));
  setSy6970RegMasked(0x07, 0x01, 0x00);
  amoled.SY.setPrechargeCurr(256);
  amoled.SY.enableChargingTermination();
  amoled.SY.enableChargingSafetyTimer();
  amoled.SY.setFastChargeTimer(PowersSY6970::FAST_CHARGE_TIMER_8H);
  amoled.SY.enableMeasure();
  if (!hudIsSy6970VbusPresentLocked()) {
    // Allow SY6970 ADC conversion to settle when cold-booting on VBAT / 3.8V
    // PSU
    delay(35);
  }
  S.battPresent = hudProbeSy6970BatteryLocked();
  if (S.battPresent) {
    const uint16_t userCapMa =
        constrain(g_granularCfg.pmicMaxChgMa, (uint16_t)512U, (uint16_t)2048U);
    uint16_t initMa =
        min<uint16_t>(userCapMa, tmpPresent ? BMS_MAX_CHARGE_MA : 1024U);
    enforceSy6970InputLimit3250Locked();
    setSy6970FastChargeMa(initMa);
    amoled.SY.enableCharge();
  } else {
    amoled.SY.disableCharge();
    setSy6970FastChargeMa(0);
  }
}

float ocvToVtc6Soc(float ocvV) {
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

ThermalChargePlan calcThermalChargeTargetMa(bool tmpPresent, float battC,
                                                   float pcbC, float coreC,
                                                   bool wasPaused) {
  const uint16_t userCapMa =
      constrain(g_granularCfg.pmicMaxChgMa, (uint16_t)512U, (uint16_t)2048U);
  const bool tmpOk =
      tmpPresent && isfinite(battC) && battC > -40.0f && battC < 125.0f;
  const float safePcbC = isfinite(pcbC) ? pcbC : 55.0f;
  const float safeCoreC = isfinite(coreC) ? coreC : 60.0f;
  ThermalChargePlan out = {userCapMa, false, wasPaused};
  if (tmpOk) {
    if (wasPaused) {
      if (battC <= 46.0f && battC >= 1.0f) {
        out.paused = false;
      }
    }
    if (out.paused || battC >= 52.0f || battC <= -2.0f) {
      return {0U, true, true};
    }
    if (battC <= 3.0f)
      return {min<uint16_t>(userCapMa, 512U), true, false};
    if (battC >= 47.0f)
      return {min<uint16_t>(userCapMa, 1024U), true, false};
    if (battC >= 42.0f)
      return {min<uint16_t>(userCapMa, 1984U), true, false};
    return {min<uint16_t>(userCapMa, BMS_MAX_CHARGE_MA), false, false};
  }
  if (wasPaused) {
    if (safePcbC <= 45.0f && safePcbC >= 1.0f && safeCoreC <= 52.0f) {
      out.paused = false;
    }
  }
  if (out.paused || safePcbC >= 50.0f || safePcbC <= -2.0f ||
      safeCoreC >= 58.0f) {
    return {0U, true, true};
  }
  if (safePcbC < 3.0f)
    return {min<uint16_t>(userCapMa, 512U), true, false};
  if (safePcbC < 42.0f && safeCoreC < 52.0f)
    return {min<uint16_t>(userCapMa, 1024U), false, false};
  return {min<uint16_t>(userCapMa, 768U), true, false};
}

TouchCalData s_touchCal;
int16_t s_lastRawTouchX = -1, s_lastRawTouchY = -1;
int16_t s_lastCalTouchX = -1, s_lastCalTouchY = -1;
uint8_t s_touchCalStep = 0; // 0=off, 1=TL, 2=BR, 3=Verify
bool s_touchCalWaitRelease = false;
uint32_t s_touchCalHoldStartMs = 0;
int32_t s_touchCalAccX = 0, s_touchCalAccY = 0;
uint16_t s_touchCalAccN = 0;
int16_t s_touchCalPt0X = TOUCH_CAL_PT0_X,
               s_touchCalPt0Y = TOUCH_CAL_PT0_Y;
int16_t s_touchCalPt1X = TOUCH_CAL_PT1_X,
               s_touchCalPt1Y = TOUCH_CAL_PT1_Y;
int16_t s_touchCalLastErrPx = -1;
bool s_touchCalTouchDown = false;
bool s_canvasHasLiveFrame = false;

// 3-Pose IMU Orientation Calibration Wizard & Persistent Rotation Matrix
uint8_t s_imuCalStep =
    0; // 0=off, 1=Upright, 2=ScreenUp, 3=RightUp, 4=Verify
volatile bool s_imuCalCaptureReq = false;
volatile bool s_imuCalSampleReady = false;
float s_imuCalLiveRawA[3] = {0.0f, 0.0f, 1.0f};
float s_imuCalLiveRawW[3] = {0.0f, 0.0f, 0.0f};
float s_imuCalCapA[3] = {0.0f, 0.0f, 1.0f};
float s_imuCalCapW[3] = {0.0f, 0.0f, 0.0f};
float s_imuCalCapSpreadG = 0.0f;
float s_imuCalCapMaxW = 0.0f;
float s_imuCalPoseA[3][3] = {};
float s_imuCalPoseW0[3] = {0.0f, 0.0f, 0.0f};
float s_imuCalCandR[9] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f,
                                 0.0f, 0.0f, 0.0f, 1.0f};
float s_imuCalCandGyroBias[3] = {0.0f, 0.0f, 0.0f};
float s_imuCalCandOrthoErr = 0.0f;
char s_imuCalErrMsg[44] = "";
uint32_t s_imuCalErrUntilMs = 0;
float s_imuRotMatFast[9] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f,
                                   0.0f, 0.0f, 0.0f, 1.0f};

bool isTouchCalSane(const TouchCalData &c) {
  const int32_t sx = (int32_t)c.xMax - (int32_t)c.xMin;
  const int32_t sy = (int32_t)c.yMax - (int32_t)c.yMin;
  return (abs(sx) >= 340 && abs(sx) <= 740 && abs(sy) >= 220 &&
          abs(sy) <= 560 && c.xMin >= -140 && c.xMax <= SCREEN_WIDTH + 140 &&
          c.yMin >= -140 && c.yMax <= SCREEN_HEIGHT + 140);
}

void applyTouchCalibration(int16_t rawX, int16_t rawY,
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

double s_lastGnssLat = 0.0, s_lastGnssLon = 0.0;
float s_lastGnssAlt = 0.0f;

bool hudBlockUnsafeWhileDrivingLocked() {
  if (S.speedKph > 10.0f && !S.demoSimOn) {
    AudioEngine::instance().enqueueTone(620, 75, 0.32f, 2, 40, false);
    showHudToast(S.uiLang == LANG_ES ? "BLOQUEADO >10 KM/H" : "LOCKED >10 KM/H",
                 hudCol(PAL_AMBER), 1200);
    return true;
  }
  return false;
}

void startTouchCalibrationLocked() {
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

void resetTouchCalibrationLocked() {
  s_touchCal = TouchCalData{};
  s_saveSettingsReq = true;
  AudioEngine::instance().enqueueTone(1150, 22, 0.25f, 1, 0, false);
  showHudToast(S.uiLang == LANG_ES ? "CAL TÁCTIL: FÁBRICA 600x450"
                                   : "TOUCH CAL: FACTORY 600x450",
               hudCol(COLOR_CYAN), 1100);
}

void hudPlayUiTone(uint16_t freqHz, uint16_t durMs, float vol) {
  AudioEngine::instance().enqueueTone(freqHz, durMs, vol, 1, 0, false);
}

void hudPlayUiToneEx(uint16_t freqHz, uint16_t durMs, float vol,
                     uint8_t repeats, uint16_t gapMs) {
  AudioEngine::instance().enqueueTone(freqHz, durMs, vol, repeats, gapMs,
                                      false);
}

void hudExitRecceIfActiveLocked() {
  if (S.recce.active) {
    RecceEngine::instance().exitRecce();
  }
}

void hudPersistReassignedLapsLocked(uint8_t fromIdx, uint8_t toIdx,
                                    float newToBestSec, const char *fromTag,
                                    uint16_t matchLapNum, float matchLapSec,
                                    const char *toName, const char *toTag) {
  TrackProEngine::instance().reassignDriverRefTrace(fromIdx, toIdx,
                                                    newToBestSec);
  TrackSessionManager::instance().requestReassignPendingLaps(
      fromTag, matchLapNum, matchLapSec, toName, toTag);
  TrackSessionManager::instance().requestSaveDriversAndNvs();
  HudUsbDrive::instance().requestRefresh(false);
}

static bool parseJsonFloatArray(const char *json, const char *key, float *out,
                                int count) {
  if (!json || !key || !out || count <= 0)
    return false;
  char pat[24];
  snprintf(pat, sizeof(pat), "\"%s\"", key);
  const char *p = strstr(json, pat);
  if (!p)
    return false;
  p = strchr(p + strlen(pat), '[');
  if (!p)
    return false;
  p++;
  for (int i = 0; i < count; i++) {
    while (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r' || *p == ',')
      p++;
    char *endp = nullptr;
    double v = strtod(p, &endp);
    if (endp == p || !isfinite(v))
      return false;
    out[i] = (float)v;
    p = endp;
  }
  return true;
}

static bool parseJsonIntField(const char *json, const char *key, int &outVal) {
  if (!json || !key)
    return false;
  char pat[24];
  snprintf(pat, sizeof(pat), "\"%s\"", key);
  const char *p = strstr(json, pat);
  if (!p)
    return false;
  p = strchr(p + strlen(pat), ':');
  if (!p)
    return false;
  p++;
  while (*p == ' ' || *p == '\t')
    p++;
  char *endp = nullptr;
  long v = strtol(p, &endp, 10);
  if (endp == p)
    return false;
  outVal = (int)v;
  return true;
}

bool saveCalibrationBackupToLittleFs(bool abortOnSleep) {
  if (!S.littleFsOk || !xSdMutex)
    return false;
  if (abortOnSleep && s_sleepPhaseFlag.load(std::memory_order_acquire))
    return false;

  TouchCalData tc = {};
  bool imuOk = false, imuRotOk = false, imuYawLck = false;
  float bx = 0.0f, by = 0.0f, bz = 0.0f;
  float gbx = 0.0f, gby = 0.0f, gbz = 0.0f, gmag = 1.0f, zSign = 1.0f;
  float rot[9] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
  float yawRad = 0.0f;
  uint8_t mntId = 5;
  float mntR = 0.0f, mntF = 0.0f;
  uint8_t actCar = 0;
  bool hcMode = false;
  CarProfileSlot cars[CAR_PROFILE_COUNT];

  if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
    tc = s_touchCal;
    captureActiveCarProfileLocked(s_activeCarProfile);
    imuOk = s_imuCalSaved;
    bx = S.imuBiasX;
    by = S.imuBiasY;
    bz = S.imuBiasZ;
    gbx = S.imuGyroBiasX;
    gby = S.imuGyroBiasY;
    gbz = S.imuGyroBiasZ;
    gmag = S.imuGravityMag;
    zSign = S.imuZSign;
    imuRotOk = S.imuOrientCalOk && hud_pure::isValidImuRotMat(S.imuRotMat);
    memcpy(rot, S.imuRotMat, sizeof(rot));
    portENTER_CRITICAL(&hudFastMux());
    yawRad = s_imuYawEst.yawRad;
    portEXIT_CRITICAL(&hudFastMux());
    imuYawLck = S.imuYawLocked;
    getCarMountOffsetsAtomic(mntR, mntF);
    mntId = s_carMountPreset;
    actCar = s_activeCarProfile % CAR_PROFILE_COUNT;
    hcMode = s_hillClimbMode;
    memcpy(cars, s_carProfiles, sizeof(cars));
    xSemaphoreGive(xDataMutex);
  } else {
    return false;
  }

  static constexpr int kBufCap = 1536;
  char *buf = (char *)ps_calloc(1, kBufCap);
  if (!buf)
    buf = (char *)calloc(1, kBufCap);
  if (!buf)
    return false;

  int w0 = snprintf(
      buf, kBufCap,
      "{\"ver\":1,"
      "\"tc\":[%d,%d,%d,%d,%d],"
      "\"imuCal\":[%d,%.5f,%.5f,%.5f,%.6f,%.6f,%.6f,%.5f,%.1f],"
      "\"imuRot\":[%d,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f,%.5f],"
      "\"imuYaw\":[%d,%.5f],"
      "\"mnt\":[%u,%.3f,%.3f],"
      "\"hc\":%d,"
      "\"carAct\":%u",
      tc.valid ? 1 : 0, (int)tc.xMin, (int)tc.xMax, (int)tc.yMin, (int)tc.yMax,
      imuOk ? 1 : 0, (double)bx, (double)by, (double)bz, (double)gbx,
      (double)gby, (double)gbz, (double)gmag, (double)zSign, imuRotOk ? 1 : 0,
      (double)rot[0], (double)rot[1], (double)rot[2], (double)rot[3],
      (double)rot[4], (double)rot[5], (double)rot[6], (double)rot[7],
      (double)rot[8], imuYawLck ? 1 : 0, (double)yawRad, (unsigned)mntId,
      (double)mntR, (double)mntF, hcMode ? 1 : 0, (unsigned)actCar);
  int n = (w0 > 0) ? min(w0, kBufCap - 1) : 0;

  n = appendCarProfilesBackupJson(buf, kBufCap, n, cars);
  if (n > 0 && n < kBufCap - 3) {
    buf[n++] = '}';
    buf[n++] = '\n';
    buf[n] = '\0';
  }

  bool ok = false;
  if (n > 20 &&
      !(abortOnSleep && s_sleepPhaseFlag.load(std::memory_order_acquire)) &&
      xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(400)) == pdTRUE) {
    ok = hudLittleFsWriteAtomicBytesLocked(kConfigBackupPath, buf, (size_t)n);
    xSemaphoreGive(xSdMutex);
  }
  free(buf);
  return ok;
}

bool restoreCalibrationBackupFromLittleFs() {
  if (!S.littleFsOk || !xSdMutex)
    return false;
  char *buf = nullptr;
  size_t len = 0;
  if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(400)) == pdTRUE) {
    File f = hudLittleFsOpenReadWithTmpFallbackLocked(kConfigBackupPath);
    if (f) {
      size_t sz = (size_t)f.size();
      if (sz >= 24U && sz <= 4096U) {
        buf = (char *)ps_calloc(1, sz + 1U);
        if (!buf)
          buf = (char *)calloc(1, sz + 1U);
        if (buf) {
          len = f.read((uint8_t *)buf, sz);
          buf[len] = '\0';
        }
      }
      f.close();
    }
    xSemaphoreGive(xSdMutex);
  }
  if (!buf || len < 24U) {
    if (buf)
      free(buf);
    return false;
  }

  bool restoredAny = false;
  float tmp[20] = {};

  if (parseJsonFloatArray(buf, "tc", tmp, 5)) {
    TouchCalData tc;
    tc.valid = (tmp[0] > 0.5f);
    tc.xMin = (int16_t)lroundf(tmp[1]);
    tc.xMax = (int16_t)lroundf(tmp[2]);
    tc.yMin = (int16_t)lroundf(tmp[3]);
    tc.yMax = (int16_t)lroundf(tmp[4]);
    if (tc.valid && isTouchCalSane(tc)) {
      s_touchCal = tc;
      restoredAny = true;
    }
  }

  if (parseJsonFloatArray(buf, "imuCal", tmp, 9) && tmp[0] > 0.5f) {
    S.imuBiasX = constrain(tmp[1], -2.0f, 2.0f);
    S.imuBiasY = constrain(tmp[2], -2.0f, 2.0f);
    S.imuBiasZ = constrain(tmp[3], -2.0f, 2.0f);
    S.imuGyroBiasX = constrain(tmp[4], -0.25f, 0.25f);
    S.imuGyroBiasY = constrain(tmp[5], -0.25f, 0.25f);
    S.imuGyroBiasZ = constrain(tmp[6], -0.25f, 0.25f);
    S.imuGravityMag = constrain(tmp[7], 0.92f, 1.08f);
    S.imuZSign = (tmp[8] < 0.0f) ? -1.0f : 1.0f;
    s_imuCalSaved = true;
    restoredAny = true;
  }

  if (parseJsonFloatArray(buf, "imuRot", tmp, 10) && tmp[0] > 0.5f) {
    float rMat[9];
    for (int i = 0; i < 9; i++)
      rMat[i] = tmp[i + 1];
    if (hud_pure::isValidImuRotMat(rMat)) {
      memcpy(S.imuRotMat, rMat, sizeof(rMat));
      S.imuOrientCalOk = true;
      portENTER_CRITICAL(&hudFastMux());
      memcpy(s_imuRotMatFast, rMat, sizeof(s_imuRotMatFast));
      portEXIT_CRITICAL(&hudFastMux());
      restoredAny = true;
    }
  }

  if (parseJsonFloatArray(buf, "imuYaw", tmp, 2)) {
    s_imuYawEst.setYawRad(tmp[1]);
    S.imuYawLocked = (tmp[0] > 0.5f);
    s_imuYawEst.locked = S.imuYawLocked;
    S.imuMountYawDeg = s_imuYawEst.yawDeg();
    s_lastSavedYawDeg = S.imuMountYawDeg;
  }

  if (restoreCarMountBackupJson(buf, parseJsonFloatArray)) {
    restoredAny = true;
  }

  int hcVal = 0;
  if (parseJsonIntField(buf, "hc", hcVal)) {
    s_hillClimbMode = (hcVal != 0);
  }
  if (restoreCarProfilesBackupJson(buf, parseJsonFloatArray,
                                   parseJsonIntField)) {
    restoredAny = true;
  }

  free(buf);
  return restoredAny;
}

void saveSettingsNvs() {
  TouchCalData tc = s_touchCal;
  uint8_t uiLang = 0;
  uint8_t stageIdx = 0, scrBrightPct = 100, ledBrightPct = 100, logRateMode = 0;
  uint8_t freeType = 0, gnssRateMode = 0;
  bool freeSep = true, debugHud = false;
  uint16_t redlineRpm = 7000;
  uint8_t shiftStartPct = 82;
  float gMeterRangeG = 1.5f, deltaScaleSec = 0.0f;
  bool colorFillOn = true, shiftLightsOn = true;
  bool unitsImperial = false, nightStageOn = false, chargeDisabled = false;
  bool friendsLock = false, friendsChase = false;
  uint8_t deltaTargetMd = 0;
  uint8_t audioMode = 0, audioVolumePct = 100;
  uint8_t scrSleepMode = (uint8_t)SCR_SLEEP_DRIVE_5K;
  uint8_t trkStrict = (uint8_t)TRK_LIM_STD;
  bool pitDetOn = true;
  uint8_t treeType = 0;
  bool rollout1Ft = false;
  bool dataSrcGps = false;
  bool evMode = false;
  uint8_t evPresetIdx = 1, evSrc = 0, evSideSty = 0, evProf = 0;
  uint8_t sideLedMd = 0, deltaLedMd = 0, cdTiming = 1;
  bool rlyFlySt = false;
  uint16_t evMassKg = 1800, evMaxDriveKw = 350, evMaxRegenKw = 150;
  float evMaxRegenG = 0.25f;
  bool imuOk = false;
  bool imuRotOk = false;
  float bx = 0.0f, by = 0.0f, bz = 0.0f;
  float gbx = 0.0f, gby = 0.0f, gbz = 0.0f, gmag = 1.0f, zSign = 1.0f;
  float imuRotMat[9] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
  float imuYawRad = 0.0f;
  bool imuYawLck = false;
  int8_t poseYawSgn = 0;
  double gLat = 0.0, gLon = 0.0;
  float gAlt = 0.0f;
  bool cGateOk[STAGE_COUNT] = {};
  double cLat[STAGE_COUNT] = {}, cLon[STAGE_COUNT] = {};
  bool fGateOk[STAGE_COUNT] = {};
  double fLat[STAGE_COUNT] = {}, fLon[STAGE_COUNT] = {};
  float bTime[STAGE_COUNT] = {};

  uint8_t actCarProf = 0;
  bool hillClb = false;
  CarProfileSlot carProfsSnap[CAR_PROFILE_COUNT];
  if (xDataMutex) {
    if (xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) != pdTRUE) {
      s_saveSettingsReq = true;
      return;
    }
  }
  captureActiveCarProfileLocked(s_activeCarProfile);
  actCarProf = s_activeCarProfile % CAR_PROFILE_COUNT;
  hillClb = s_hillClimbMode;
  memcpy(carProfsSnap, s_carProfiles, sizeof(carProfsSnap));
  uiLang = (uint8_t)S.uiLang;
  stageIdx = S.stageIdx;
  freeType = (uint8_t)S.freeStageType;
  gnssRateMode = (uint8_t)S.gnssRateMode;
  freeSep = S.freeGateSeparated;
  debugHud = S.debugHud;
  redlineRpm = S.redlineRpm;
  shiftStartPct = S.shiftStartPct;
  gMeterRangeG = S.gMeterRangeG;
  deltaScaleSec = S.deltaScaleSec;
  colorFillOn = S.colorFillOn;
  audioMode = (uint8_t)S.audioMode;
  audioVolumePct = S.audioVolumePct;
  shiftLightsOn = S.shiftLightsOn;
  scrBrightPct = S.lowBattAutoDimmed ? S.savedScrBrightPct : S.scrBrightPct;
  ledBrightPct = S.ledBrightPct;
  logRateMode = S.logRateMode;
  scrSleepMode = (uint8_t)S.screenSleepMode;
  trkStrict = (uint8_t)S.trackLimitStrictness;
  pitDetOn = S.pitLaneDetectOn;
  unitsImperial = S.unitsImperial;
  nightStageOn = S.nightStageOn;
  chargeDisabled = S.chargeDisabled;
  friendsLock = S.friendsModeLocked;
  friendsChase = S.friendsChaseLeader;
  deltaTargetMd = min((uint8_t)hud_pure::DELTA_TGT_LEADER, S.deltaTargetMode);
  treeType = (uint8_t)S.drag.treeType;
  rollout1Ft = S.drag.rollout1FtOn;
  dataSrcGps = (S.dataSource == SRC_GPS_ONLY);
  evMode = S.evMode;
  evPresetIdx = S.evPresetIdx;
  evSrc = (uint8_t)S.evTelemetrySource;
  evSideSty = (uint8_t)S.evSideLedStyle;
  evProf = (uint8_t)S.obdEvProfile;
  sideLedMd = (uint8_t)S.sideLedMode;
  deltaLedMd = (uint8_t)S.deltaLedMode;
  cdTiming = min((uint8_t)2, S.codriverTiming);
  rlyFlySt = S.rallyFlyingStart;
  evMassKg = S.evMassKg;
  evMaxDriveKw = S.evMaxDriveKw;
  evMaxRegenKw = S.evMaxRegenKw;
  evMaxRegenG = S.evMaxRegenG;
  imuOk = s_imuCalSaved;
  bx = S.imuBiasX;
  by = S.imuBiasY;
  bz = S.imuBiasZ;
  gbx = S.imuGyroBiasX;
  gby = S.imuGyroBiasY;
  gbz = S.imuGyroBiasZ;
  gmag = S.imuGravityMag;
  zSign = S.imuZSign;
  imuRotOk = S.imuOrientCalOk && hud_pure::isValidImuRotMat(S.imuRotMat);
  memcpy(imuRotMat, S.imuRotMat, sizeof(imuRotMat));
  portENTER_CRITICAL(&hudFastMux());
  imuYawRad = s_imuYawEst.yawRad;
  portEXIT_CRITICAL(&hudFastMux());
  imuYawLck = S.imuYawLocked;
  poseYawSgn = s_poseFusion.yawSignLocked
                   ? ((s_poseFusion.yawSign >= 0.0f) ? (int8_t)1 : (int8_t)-1)
                   : (int8_t)0;
  if (!S.demoSimOn && !hud_pure::isNullIslandCoord(S.gpsLat, S.gpsLon) &&
      (S.gpsFixOk || g_lastGnssRxMs != 0)) {
    s_lastGnssLat = S.gpsLat;
    s_lastGnssLon = S.gpsLon;
    s_lastGnssAlt = isfinite(S.gpsAltM) ? S.gpsAltM : 0.0f;
  }
  gLat = s_lastGnssLat;
  gLon = s_lastGnssLon;
  gAlt = s_lastGnssAlt;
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
  p.putUChar("uiLang", uiLang);
  p.putUChar("stageIdx", stageIdx);
  p.putUChar("freeType", freeType);
  p.putUChar("gnssRate", gnssRateMode);
  p.putBool("freeSep", freeSep);
  p.putBool("debugHud", debugHud);
  p.putUShort("redline", redlineRpm);
  p.putUChar("shfPct", shiftStartPct);
  p.putFloat("gRange", gMeterRangeG);
  p.putFloat("dltScale", deltaScaleSec);
  p.putBool("colorFill", colorFillOn);
  p.putUChar("audioMode", audioMode);
  p.putUChar("audioVol", audioVolumePct);
  p.putBool("shiftLeds", shiftLightsOn);
  p.putUChar("scrBrtPct", scrBrightPct);
  p.putUChar("ledBrtPct", ledBrightPct);
  p.putUChar("logRate", logRateMode);
  p.putUChar("scrSleep", scrSleepMode);
  p.putUChar("trkLim", trkStrict);
  p.putBool("pitDet", pitDetOn);
  p.putBool("unitsImp", unitsImperial);
  p.putBool("nightStg", nightStageOn);
  p.putBool("chgOff", chargeDisabled);
  p.putBool("friendsLock", friendsLock);
  p.putBool("friendsChase", friendsChase);
  p.putUChar("dltTgt", deltaTargetMd);
  p.putUChar("dragTree", treeType);
  p.putBool("drag1Ft", rollout1Ft);
  p.putBool("dataSrc", dataSrcGps);
  p.putBool("evMode", evMode);
  p.putUChar("evPreset", evPresetIdx);
  p.putUChar("evSrc", evSrc);
  p.putUChar("evSideSty", evSideSty);
  p.putUChar("evProf", evProf);
  p.putUChar("sideLedMd", sideLedMd);
  p.putUChar("deltaLedMd", deltaLedMd);
  p.putUChar("cdTiming", cdTiming);
  p.putBool("rlyFlySt", rlyFlySt);
  p.putUShort("evMass", evMassKg);
  p.putUShort("evDrvKw", evMaxDriveKw);
  p.putUShort("evRegKw", evMaxRegenKw);
  p.putFloat("evRegG", evMaxRegenG);
  p.putBool("imuCalOk", imuOk);
  p.putBool("imuRotOk", imuRotOk);
  if (imuRotOk) {
    p.putBytes("imuRot", imuRotMat, sizeof(imuRotMat));
  }
  if (imuOk) {
    p.putFloat("imuBx", bx);
    p.putFloat("imuBy", by);
    p.putFloat("imuBz", bz);
    p.putFloat("imuGbx", gbx);
    p.putFloat("imuGby", gby);
    p.putFloat("imuGbz", gbz);
    p.putFloat("imuGmag", gmag);
    p.putFloat("imuZSign", zSign);
  }
  p.putFloat("imuYawRad", imuYawRad);
  p.putBool("imuYawLck", imuYawLck);
  p.putChar("imuYwSgn", poseYawSgn);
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
  saveCarMountNvs(p);
  p.putBool("hillClb", hillClb);
  saveCarProfilesNvs(p, actCarProf, carProfsSnap);
  if (!hud_pure::isNullIslandCoord(gLat, gLon)) {
    p.putDouble("gnssLat", gLat);
    p.putDouble("gnssLon", gLon);
    p.putFloat("gnssAlt", gAlt);
  }
  p.end();
  s_backupCfgFsReq = true;
}

void loadSettingsNvs() {
  hud_granular::loadCfgNvs(g_granularCfg);
  ledBus.setHardwareCurrentCapPct(g_granularCfg.ledHwCapPct);
  Preferences p;
  if (!p.begin("t4s3_hud", true)) {
    s_nvsMissingCalBackup = true;
    initMissingCarProfilesLocked();
    S.codriverTiming = hud_granular::legacyCodriverTimingBucket(
        g_granularCfg.codriverLookaheadTenths);
    S.activeView = g_granularCfg.bootViewIdx % 5;
    return;
  }
  uint8_t cfgVer = p.getUChar("cfgVer", 1);
  s_nvsMissingCalBackup =
      (!p.isKey("cfgVer") || (!p.isKey("imuCalOk") && !p.isKey("imuRotOk") &&
                              !p.isKey("tcOk") && !p.isKey("carAct")));
  uint8_t rawStage = p.getUChar("stageIdx", 0);
  if (cfgVer < 2) {
    // Migrate from 8-stage table: 6->1 (1/4 Mile Drag), 7->2 (1/2 Mile Drag),
    // else Free Stage
    if (rawStage == 6)
      S.stageIdx = 1;
    else if (rawStage == 7)
      S.stageIdx = 2;
    else
      S.stageIdx = 0;
  } else {
    S.stageIdx = min((uint8_t)(STAGE_COUNT - 1), rawStage);
  }
  S.uiLang = (UiLang)min((uint8_t)(LANG_COUNT - 1),
                         p.getUChar("uiLang", (uint8_t)LANG_EN));
  S.freeStageType = (StageType)min((uint8_t)TYPE_DASH,
                                   p.getUChar("freeType", (uint8_t)TYPE_RALLY));
  S.gnssRateMode = (GnssRateMode)min(
      (uint8_t)GNSS_RATE_18HZ, p.getUChar("gnssRate", (uint8_t)GNSS_RATE_AUTO));
  S.freeGateSeparated = p.getBool("freeSep", true);
  s_hillClimbMode = p.getBool("hillClb", false);
  S.debugHud = p.getBool("debugHud", false);
  S.redlineRpm =
      constrain(p.getUShort("redline", 7000), (uint16_t)3000, (uint16_t)16000);
  S.shiftStartPct =
      constrain(p.getUChar("shfPct", 82), (uint8_t)70, (uint8_t)94);
  S.shiftStartRpm = (uint16_t)lroundf((float)S.redlineRpm *
                                      ((float)S.shiftStartPct / 100.0f));
  S.colorFillOn = p.getBool("colorFill", true);
  S.audioMode = (AudioMode)min((uint8_t)AUDIO_VOICE_ONLY,
                               p.getUChar("audioMode", AUDIO_ALL_ON));
  S.audioVolumePct = min((uint8_t)100, p.getUChar("audioVol", 100));
  S.lastNonZeroVolPct = (S.audioVolumePct > 0) ? S.audioVolumePct : 100;
  S.shiftLightsOn = p.getBool("shiftLeds", true);
  if (p.isKey("scrBrtPct")) {
    S.scrBrightPct =
        constrain(p.getUChar("scrBrtPct", 100), (uint8_t)5, (uint8_t)100);
  } else {
    uint8_t legScr = min((uint8_t)2, p.getUChar("scrBrt", 0));
    S.scrBrightPct = (legScr == 1) ? 75 : ((legScr == 2) ? 45 : 100);
  }
  S.savedScrBrightPct = S.scrBrightPct;
  if (p.isKey("ledBrtPct")) {
    S.ledBrightPct = min((uint8_t)100, p.getUChar("ledBrtPct", 100));
  } else {
    uint8_t legLed = min((uint8_t)2, p.getUChar("ledBrt", 0));
    S.ledBrightPct = (legLed == 1) ? 60 : ((legLed == 2) ? 30 : 100);
  }
  S.unitsImperial = p.getBool("unitsImp", false);
  S.logRateMode = min((uint8_t)3, p.getUChar("logRate", 0));
  S.screenSleepMode =
      (ScreenSleepMode)min((uint8_t)SCR_SLEEP_OFF,
                           p.getUChar("scrSleep", (uint8_t)SCR_SLEEP_DRIVE_5K));
  S.trackLimitStrictness = (TrackLimitStrictness)min(
      (uint8_t)TRK_LIM_OFF, p.getUChar("trkLim", (uint8_t)TRK_LIM_STD));
  S.pitLaneDetectOn = p.getBool("pitDet", true);
  S.nightStageOn = p.getBool("nightStg", false);
  S.chargeDisabled = p.getBool("chgOff", false);
  S.friendsModeLocked = p.getBool("friendsLock", false);
  S.friendsChaseLeader = p.getBool("friendsChase", false);
  if (p.isKey("dltTgt")) {
    S.deltaTargetMode =
        min((uint8_t)hud_pure::DELTA_TGT_LEADER, p.getUChar("dltTgt", 0));
  } else {
    S.deltaTargetMode = S.friendsChaseLeader
                            ? (uint8_t)hud_pure::DELTA_TGT_LEADER
                            : (uint8_t)hud_pure::DELTA_TGT_OWN;
  }
  S.friendsChaseLeader = (S.deltaTargetMode != (uint8_t)hud_pure::DELTA_TGT_OWN);
  if (S.friendsModeLocked && S.activeView != 0 && S.activeView != 1 &&
      S.activeView != 3) {
    S.activeView = 0;
  }
  S.drag.treeType =
      (DragTreeType)min((uint8_t)1, p.getUChar("dragTree", TREE_SPORTSMAN));
  S.drag.rollout1FtOn = p.getBool("drag1Ft", false);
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
  S.codriverTiming = min((uint8_t)2, p.getUChar("cdTiming", 1));
  S.rallyFlyingStart = p.getBool("rlyFlySt", false);
  const EvVehiclePreset &ep = EV_VEHICLE_PRESETS[S.evPresetIdx];
  S.evMassKg = constrain(p.getUShort("evMass", ep.massKg), (uint16_t)400,
                         (uint16_t)4500);
  S.evMaxDriveKw = constrain(p.getUShort("evDrvKw", ep.maxDriveKw),
                             (uint16_t)20, (uint16_t)2000);
  S.evMaxRegenKw = constrain(p.getUShort("evRegKw", ep.maxRegenKw), (uint16_t)5,
                             (uint16_t)1000);
  float rg = p.getFloat("evRegG", ep.maxRegenG);
  S.evMaxRegenG = constrain(isfinite(rg) ? rg : ep.maxRegenG, 0.12f, 0.65f);
  float gr = p.getFloat("gRange", 1.5f);
  S.gMeterRangeG = constrain(isfinite(gr) ? gr : 1.5f, 1.0f, 3.0f);
  float ds = p.getFloat("dltScale", 0.0f);
  S.deltaScaleSec = constrain(isfinite(ds) ? ds : 0.0f, 0.0f, 5.0f);
  S.deltaLedCenterOut = (S.deltaLedMode == DELTA_SIDES);
  s_imuCalSaved = p.getBool("imuCalOk", false);
  if (s_imuCalSaved) {
    float bx = p.getFloat("imuBx", 0.0f);
    float by = p.getFloat("imuBy", 0.0f);
    float bz = p.getFloat("imuBz", 0.0f);
    S.imuBiasX = isfinite(bx) ? constrain(bx, -2.0f, 2.0f) : 0.0f;
    S.imuBiasY = isfinite(by) ? constrain(by, -2.0f, 2.0f) : 0.0f;
    S.imuBiasZ = isfinite(bz) ? constrain(bz, -2.0f, 2.0f) : 0.0f;
    float gbx = p.getFloat("imuGbx", 0.0f);
    float gby = p.getFloat("imuGby", 0.0f);
    float gbz = p.getFloat("imuGbz", 0.0f);
    float gmg = p.getFloat("imuGmag", 1.0f);
    float zsg = p.getFloat("imuZSign", 1.0f);
    S.imuGyroBiasX = isfinite(gbx) ? constrain(gbx, -0.25f, 0.25f) : 0.0f;
    S.imuGyroBiasY = isfinite(gby) ? constrain(gby, -0.25f, 0.25f) : 0.0f;
    S.imuGyroBiasZ = isfinite(gbz) ? constrain(gbz, -0.25f, 0.25f) : 0.0f;
    S.imuGravityMag = isfinite(gmg) ? constrain(gmg, 0.92f, 1.08f) : 1.0f;
    S.imuZSign = (isfinite(zsg) && zsg < 0.0f) ? -1.0f : 1.0f;
  }
  bool loadedRotOk = false;
  float loadedRot[9] = {};
  if (p.getBool("imuRotOk", false) &&
      p.getBytesLength("imuRot") == sizeof(loadedRot)) {
    p.getBytes("imuRot", loadedRot, sizeof(loadedRot));
    loadedRotOk = hud_pure::isValidImuRotMat(loadedRot);
  }
  if (loadedRotOk) {
    S.imuOrientCalOk = true;
    memcpy(S.imuRotMat, loadedRot, sizeof(loadedRot));
  } else {
    S.imuOrientCalOk = false;
    hud_pure::setIdentityImuRotMat(S.imuRotMat);
  }
  portENTER_CRITICAL(&hudFastMux());
  memcpy(s_imuRotMatFast, S.imuRotMat, sizeof(s_imuRotMatFast));
  portEXIT_CRITICAL(&hudFastMux());
  float loadedYawRad = p.getFloat("imuYawRad", 0.0f);
  if (isfinite(loadedYawRad)) {
    s_imuYawEst.setYawRad(loadedYawRad);
  } else {
    s_imuYawEst.reset();
  }
  S.imuYawLocked = p.getBool("imuYawLck", false);
  s_imuYawEst.locked = S.imuYawLocked;
  S.imuMountYawDeg = s_imuYawEst.yawDeg();
  s_lastSavedYawDeg = S.imuMountYawDeg;
  const int8_t loadedPoseYawSgn = p.getChar("imuYwSgn", 0);
  if (loadedPoseYawSgn > 0) {
    s_poseFusion.setLockedYawSign(1.0f);
    s_lastSavedPoseYawSign = 1;
  } else if (loadedPoseYawSgn < 0) {
    s_poseFusion.setLockedYawSign(-1.0f);
    s_lastSavedPoseYawSign = -1;
  } else {
    s_poseFusion.resetYawSignCal(-1.0f);
    s_lastSavedPoseYawSign = 0;
  }
  if (cfgVer >= 2) {
    if (p.isKey("cGateOk") &&
        p.getBytesLength("cGateOk") == sizeof(S.customGateValid)) {
      p.getBytes("cGateOk", S.customGateValid, sizeof(S.customGateValid));
    }
    if (p.isKey("fGateOk") &&
        p.getBytesLength("fGateOk") == sizeof(S.customFinValid)) {
      p.getBytes("fGateOk", S.customFinValid, sizeof(S.customFinValid));
    }
    for (int i = 0; i < STAGE_COUNT; i++) {
      char kLat[12], kLon[12], kfLat[12], kfLon[12];
      snprintf(kLat, sizeof(kLat), "cLat%d", i);
      snprintf(kLon, sizeof(kLon), "cLon%d", i);
      snprintf(kfLat, sizeof(kfLat), "fLat%d", i);
      snprintf(kfLon, sizeof(kfLon), "fLon%d", i);
      if (p.isKey(kLat) && p.isKey(kLon)) {
        double vLat = p.getDouble(kLat, 0.0);
        double vLon = p.getDouble(kLon, 0.0);
        if (isfinite(vLat) && isfinite(vLon) && fabs(vLat) <= 90.0 &&
            fabs(vLon) <= 180.0) {
          S.customLat[i] = vLat;
          S.customLon[i] = vLon;
        } else {
          S.customGateValid[i] = false;
        }
      }
      if (p.isKey(kfLat) && p.isKey(kfLon)) {
        double vLat = p.getDouble(kfLat, 0.0);
        double vLon = p.getDouble(kfLon, 0.0);
        if (isfinite(vLat) && isfinite(vLon) && fabs(vLat) <= 90.0 &&
            fabs(vLon) <= 180.0) {
          S.customFinLat[i] = vLat;
          S.customFinLon[i] = vLon;
        } else {
          S.customFinValid[i] = false;
        }
      }
    }
    if (p.getBytesLength("bestT") == sizeof(S.bestTimeSec)) {
      p.getBytes("bestT", S.bestTimeSec, sizeof(S.bestTimeSec));
    }
    for (int i = 0; i < STAGE_COUNT; i++) {
      if (!isfinite(S.bestTimeSec[i]) || S.bestTimeSec[i] < 0.0f ||
          S.bestTimeSec[i] > 86400.0f) {
        S.bestTimeSec[i] = 0.0f;
      }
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
    loadCarMountNvs(p);
    loadCarProfilesNvs(p);
    double ldLat = p.getDouble("gnssLat", 0.0);
    double ldLon = p.getDouble("gnssLon", 0.0);
    float ldAlt = p.getFloat("gnssAlt", 0.0f);
    if (!hud_pure::isNullIslandCoord(ldLat, ldLon)) {
      s_lastGnssLat = ldLat;
      s_lastGnssLon = ldLon;
      s_lastGnssAlt = isfinite(ldAlt) ? ldAlt : 0.0f;
    }
  } else if (p.getBytesLength("bestT") == 8 * sizeof(float)) {
    float oldBest[8] = {};
    p.getBytes("bestT", oldBest, sizeof(oldBest));
    S.bestTimeSec[1] =
        (isfinite(oldBest[6]) && oldBest[6] > 0.0f && oldBest[6] <= 86400.0f)
            ? oldBest[6]
            : 0.0f;
    S.bestTimeSec[2] =
        (isfinite(oldBest[7]) && oldBest[7] > 0.0f && oldBest[7] <= 86400.0f)
            ? oldBest[7]
            : 0.0f;
  }
  p.end();
  initMissingCarProfilesLocked();
  S.codriverTiming = hud_granular::legacyCodriverTimingBucket(
      g_granularCfg.codriverLookaheadTenths);
  if (g_granularCfg.pitSpeedOverrideKph > 0) {
    S.track.pitSpeedLimitKph = g_granularCfg.pitSpeedOverrideKph;
  }
  S.activeView = g_granularCfg.bootViewIdx % 5;
  const StageType bootStType = hudResolveStage(S).type;
  if (S.friendsModeLocked && S.activeView != 0 && S.activeView != 1 &&
      S.activeView != 3) {
    S.activeView = 0;
  } else if (bootStType == TYPE_DASH &&
             (S.activeView == 1 || S.activeView == 2)) {
    S.activeView = 0;
  } else if (bootStType == TYPE_TRACK && S.activeView == 2 &&
             strcmp(S.activeTrackId, "FREE") == 0) {
    S.activeView = 0;
  }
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
  // bootOcvV is already IR-compensated in setup(); avoid subtracting IR twice.
  const float ocvSoc = ocvToVtc6Soc(bootOcvV);
  const float ocvMah = (ocvSoc / 100.0f) * VTC6_CAP_MAH;
  float chosenMah = ocvMah;
  Preferences p;
  if (p.begin("t4s3_bat", true)) {
    if (p.getUChar("v", 0) == 1) {
      float savedMah =
          constrain(p.getFloat("remMah", ocvMah), 0.0f, VTC6_CAP_MAH);
      float savedSoc = (savedMah / VTC6_CAP_MAH) * 100.0f;
      const float maxDiff = S.isCharging ? 20.0f : 10.0f;
      if (fabsf(savedSoc - ocvSoc) <= maxDiff) {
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
  uint8_t lpmask = 0, lrr = 0, lrtc0 = 0, lrtc1 = 0;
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
  lrr = S.lastAbnormalRr;
  lrtc0 = S.lastAbnormalRtc0;
  lrtc1 = S.lastAbnormalRtc1;
  if (xDataMutex)
    xSemaphoreGive(xDataMutex);
  Preferences p;
  if (!p.begin("t4s3_flt", false))
    return;
  p.putUChar("v", 2);
  p.putUShort("wdt", wdt);
  p.putUShort("bo", bo);
  p.putUShort("pan", pan);
  p.putUShort("pmic", pmic);
  p.putUChar("lpmask", lpmask);
  p.putUChar("lrr", lrr);
  p.putUChar("lrtc0", lrtc0);
  p.putUChar("lrtc1", lrtc1);
  p.end();
}

void loadAndRecordBootFaultNvs() {
  bool migratedClean = false;
  Preferences p;
  if (p.begin("t4s3_flt", true)) {
    uint8_t ver = p.getUChar("v", 0);
    if (ver == 2) {
      S.wdtResetCount = p.getUShort("wdt", 0);
      S.brownoutCount = p.getUShort("bo", 0);
      S.panicResetCount = p.getUShort("pan", 0);
      S.pmicFaultCount = p.getUShort("pmic", 0);
      S.lastPmicFaultMask = p.getUChar("lpmask", 0);
      S.lastAbnormalRr = p.getUChar("lrr", 0);
      S.lastAbnormalRtc0 = p.getUChar("lrtc0", 0);
      S.lastAbnormalRtc1 = p.getUChar("lrtc1", 0);
    } else {
      migratedClean = true;
    }
    p.end();
  }
  if (migratedClean) {
    saveFaultsNvs();
  }
  esp_reset_reason_t rr = esp_reset_reason();
  if (rr == ESP_RST_POWERON) {
    s_rtcPanic.magic = 0U;
  }
  int rtcR0 = (int)rtc_get_reset_reason(0);
  int rtcR1 = (int)rtc_get_reset_reason(1);
  // Filter out USB-Serial/JTAG RTS chip resets (21=USB_UART_CHIP_RESET,
  // 22=USB_JTAG_CHIP_RESET)
  const bool isUsbReset = (rtcR0 == 21 || rtcR0 == 22 || rtcR0 == 1);
  S.lastResetReason = (uint8_t)rr;
  bool abnormal = false;
  if ((rr == ESP_RST_TASK_WDT || rr == ESP_RST_INT_WDT || rr == ESP_RST_WDT) &&
      !isUsbReset && !migratedClean) {
    S.wdtResetCount++;
    abnormal = true;
  } else if (rr == ESP_RST_BROWNOUT && !migratedClean) {
    S.brownoutCount++;
    abnormal = true;
  } else if (rr == ESP_RST_PANIC && !migratedClean) {
    S.panicResetCount++;
    abnormal = true;
  }
  if (abnormal) {
    S.lastAbnormalRr = (uint8_t)rr;
    S.lastAbnormalRtc0 = (uint8_t)rtcR0;
    S.lastAbnormalRtc1 = (uint8_t)rtcR1;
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
  s_rtcPanic.magic = 0U;
  if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
    S.wdtResetCount = 0;
    S.brownoutCount = 0;
    S.panicResetCount = 0;
    S.pmicFaultCount = 0;
    S.lastPmicFaultMask = 0;
    S.lastAbnormalRr = 0;
    S.lastAbnormalRtc0 = 0;
    S.lastAbnormalRtc1 = 0;
    S.faultBannerDismissed = true;
    xSemaphoreGive(xDataMutex);
  }
  saveFaultsNvs();
}

float fmtSpeed(float kph, bool imp) {
  return imp ? (kph * 0.621371f) : kph;
}
const char *speedUnitStr(bool imp) {
  return imp ? "MPH" : "KM/H";
}

int32_t s_lastFallbackSeq = -1;
uint32_t s_recceRunSnapRev = 0xFFFFFFFFUL;
uint16_t s_recceRunSnapCnt = 0;

void resetStageRunState(bool keepSpeed) {
  s_recceRunSnapRev = 0xFFFFFFFFUL;
  S.elapsedSec = 0.0f;
  S.runStartUs = 0;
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
  resetHillClimbRunTelemetry(S.gpsAltM, S.gpsFixOk || S.demoSimOn);
  RecceEngine::instance().resetSpokenFlags();
  DragTimer::instance().reset();
  S.track.lapHoldSec = 0.0f;
  S.track.lapHoldKind = 0;
  S.track.overallBadgeTimerSec = 0.0f;
  TrackProEngine::instance().resetLapRun();
}

void stopActiveStageRunLocked(const char *toastMsg,
                              bool discardLog) {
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
  if (hudResolveStage(S).type == TYPE_TRACK && !S.demoSimOn &&
      !S.track.pitLimiterOn) {
    S.track.curLapFlag = LAP_OUTLAP;
  }
  if (discardLog) {
    hudDiscardTelemetryLog();
  } else {
    hudStopTelemetryLog();
  }
  HudUsbDrive::instance().requestRefresh(false);
  if (toastMsg && toastMsg[0]) {
    const char *shownToast = toastMsg;
    if (strcmp(toastMsg, "RUN STOPPED") == 0)
      shownToast = hudTr(STR_TOAST_RUN_STOPPED, S.uiLang);
    else if (strcmp(toastMsg, "COUNTDOWN ABORTED") == 0)
      shownToast = hudTr(STR_TOAST_CD_ABORT, S.uiLang);
    else if (S.uiLang == LANG_ES && strcmp(toastMsg, "TREE ABORTED") == 0)
      shownToast = "ÁRBOL ABORTADO";
    showHudToast(shownToast, hudCol(COLOR_AMBER), 1000);
  }
}

void hudSelectDriverUnifiedLocked(uint8_t idx, bool discardLog) {
  idx = idx % MAX_DRIVER_PROFILES;
  if (S.runState == STATE_RUNNING || S.runState == STATE_STAGING_COUNTDOWN) {
    stopActiveStageRunLocked(nullptr, discardLog);
  }
  TrackSessionManager::instance().selectDriverLocked(S, idx);
  TrackProEngine::instance().clearDriverReference();
  TrackProEngine::instance().loadDriverRefFromRivalCache(idx);
  TrackProEngine::instance().resetLapRun(true);
  resetPitRecapForDriverLocked(idx);
}

void cycleDeltaTargetModeLocked() {
  S.deltaTargetMode = (uint8_t)((S.deltaTargetMode + 1U) % 3U);
  S.friendsChaseLeader =
      (S.deltaTargetMode != (uint8_t)hud_pure::DELTA_TGT_OWN);
  s_saveSettingsReq = true;
  const bool isEs = (S.uiLang == LANG_ES);
  if (S.deltaTargetMode == (uint8_t)hud_pure::DELTA_TGT_AUTO_RIVAL) {
    AudioEngine::instance().enqueueTone(1750, 20, 0.22f, 1, 0, false);
    showHudToast(isEs ? "DELTA: AUTO-RIVAL (SIGUIENTE)"
                      : "DELTA: AUTO-RIVAL (NEXT UP)",
                 COLOR_CYAN, 1300);
  } else if (S.deltaTargetMode == (uint8_t)hud_pure::DELTA_TGT_LEADER) {
    AudioEngine::instance().enqueueTone(1950, 22, 0.22f, 1, 0, false);
    showHudToast(isEs ? "DELTA: PERSEGUIR P1" : "DELTA: CHASE P1 LEADER",
                 COLOR_PURPLE, 1300);
  } else {
    AudioEngine::instance().enqueueTone(1500, 18, 0.20f, 1, 0, false);
    showHudToast(isEs ? "DELTA: TU PROPIO MEJOR" : "DELTA: OWN PB",
                 COLOR_EMERALD, 1200);
  }
}

void hudToggleTrackReverseDirLocked(bool withTone) {
  if (S.runState == STATE_RUNNING || S.runState == STATE_STAGING_COUNTDOWN) {
    stopActiveStageRunLocked(nullptr);
  }
  S.trackReverseDir = !S.trackReverseDir;
  TrackProEngine::instance().clearAllReferences();
  TrackProEngine::instance().resetLapRun(true);
  const TrackGateSpec revTrk = TrackSessionManager::instance().getActiveTrack();
  if (revTrk.id[0]) {
    TrackSessionManager::instance().requestLoadTrackRefAsync(revTrk.id,
                                                             S.trackReverseDir);
  }
  RecceEngine::instance().ghostClearRef(false);
  if (withTone) {
    AudioEngine::instance().enqueueTone(S.trackReverseDir ? 1350 : 1750, 24,
                                        0.22f, 1, 0, false);
  }
  showHudToast(
      S.trackReverseDir
          ? (S.uiLang == LANG_ES ? "SENTIDO: INVERSO (180°)"
                                 : "TRACK DIR: REVERSE (180°)")
          : (S.uiLang == LANG_ES ? "SENTIDO: NORMAL" : "TRACK DIR: FORWARD"),
      S.trackReverseDir ? COLOR_PURPLE : COLOR_EMERALD, 1200);
}

void selectStage(uint8_t idx) {
  if (idx >= STAGE_COUNT)
    return;
  if (S.runState == STATE_RUNNING || S.runState == STATE_STAGING_COUNTDOWN) {
    stopActiveStageRunLocked(nullptr);
  }
  const uint8_t prevIdx = S.stageIdx;
  S.stageIdx = idx;
  S.runState = STATE_IDLE;
  if (idx != prevIdx) {
    for (uint8_t i = 0; i < MAX_DRIVER_PROFILES; i++) {
      S.drivers[i].stintLapNum = 1;
    }
    S.lapNum = 1;
    clearStintLapHistory();
  } else {
    uint16_t curLap =
        S.drivers[S.activeDriverIdx % MAX_DRIVER_PROFILES].stintLapNum;
    S.lapNum = (uint8_t)constrain((int)(curLap > 0 ? curLap : 1), 1, 255);
  }
  S.gpsGatePassed = false;
  const StageDef st = hudResolveStage(S, idx);
  if (st.type == TYPE_DASH && (S.activeView == 1 || S.activeView == 2))
    S.activeView = 0;
  else if (st.type == TYPE_TRACK && S.activeView == 2)
    S.activeView = 0;
  else if (st.type == TYPE_DRAG)
    S.activeView = 2;
  resetStageRunState(false);
  TrackProEngine::instance().resetSessionForStage(idx);
  if (S.recce.active && st.type != TYPE_RALLY) {
    RecceEngine::instance().exitRecce();
  }
  RecceEngine::instance().clearSession();
  s_saveSettingsReq = true;
  showHudToast(st.name, COLOR_CYAN, 1300);
}

void hudSetFreeStageTypeLocked(StageType targetType) {
  if (S.runState == STATE_RUNNING || S.runState == STATE_STAGING_COUNTDOWN) {
    stopActiveStageRunLocked(nullptr);
  }
  S.stageIdx = 0;
  S.runState = STATE_IDLE;
  S.gpsGatePassed = false;
  S.freeStageType = targetType;

  if (S.freeStageType == TYPE_TRACK) {
    uint16_t curLap =
        S.drivers[S.activeDriverIdx % MAX_DRIVER_PROFILES].stintLapNum;
    S.lapNum = (uint8_t)constrain((int)(curLap > 0 ? curLap : 1), 1, 255);
  } else {
    S.lapNum = 1;
  }

  if (S.freeStageType == TYPE_DASH) {
    if (S.activeView == 1 || S.activeView == 2)
      S.activeView = 0;
  } else if (S.freeStageType == TYPE_TRACK && S.activeView == 2) {
    S.activeView = 0;
  }

  resetStageRunState(false);
  TrackProEngine::instance().resetSessionForStage(0);
  if (S.recce.active && S.freeStageType != TYPE_RALLY) {
    RecceEngine::instance().exitRecce();
  }
  RecceEngine::instance().clearSession();
  s_saveSettingsReq = true;
  showHudToast(
      S.freeStageType == TYPE_TRACK
          ? (S.uiLang == LANG_ES ? "PISTA LIBRE: CIRCUITO"
                                 : "FREE TRACK: CIRCUIT")
          : (S.freeStageType == TYPE_DASH
                 ? (S.uiLang == LANG_ES ? "MODO LIBRE: CUADRO"
                                        : "FREE MODE: DASHBOARD")
                 : (s_hillClimbMode
                        ? (S.uiLang == LANG_ES ? "SUBIDA LIBRE (SIN NOTAS)"
                                               : "HILL CLIMB (NO NOTES)")
                        : (S.uiLang == LANG_ES ? "TRAMO LIBRE: RALLY"
                                               : "FREE STAGE: RALLY"))),
      s_hillClimbMode && S.freeStageType == TYPE_RALLY ? COLOR_EMERALD_BRIGHT
                                                       : COLOR_CYAN,
      1100);
}

void hudCycleFreeStageTypeLocked() {
  StageType nextType = TYPE_RALLY;
  if (S.freeStageType == TYPE_RALLY)
    nextType = TYPE_TRACK;
  else if (S.freeStageType == TYPE_TRACK)
    nextType = TYPE_DASH;
  hudSetFreeStageTypeLocked(nextType);
}

void hudToggleFreeGateModeLocked() {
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
  showHudToast(S.freeGateSeparated
                   ? (S.uiLang == LANG_ES ? "METAS: SALIDA + FIN SEP"
                                          : "GATES: SEP START + FIN")
                   : (S.uiLang == LANG_ES ? "METAS: BUCLE S/M ÚNICO"
                                          : "GATES: UNIFIED S/F LOOP"),
               COLOR_EMERALD, 1100);
}

void hudToggleStageFlagLocked(uint8_t idx, bool isFinish) {
  if (idx >= STAGE_COUNT)
    return;
  const StageDef st = hudResolveStage(S, idx);
  if (idx != 0 && st.type == TYPE_DRAG) {
    showHudToast(S.uiLang == LANG_ES ? "DRAG USA ÁRBOL Y ODÓM."
                                     : "DRAG USES ODOMETER TREE",
                 hudCol(COLOR_AMBER), 1000);
    return;
  }
  if (isFinish && idx == 0 && !S.freeGateSeparated) {
    S.freeGateSeparated = true;
  }
  const bool unifiedSf =
      (idx == 0) ? !S.freeGateSeparated : (st.type == TYPE_TRACK);
  const bool liveGps = (S.gpsFixOk && !S.demoSimOn);
  const double simBaseLat = (st.lat0 != 0.0f) ? (double)st.lat0 : 43.2310;
  const double simBaseLon = (st.lon0 != 0.0f) ? (double)st.lon0 : -3.8920;
  const double refLat =
      liveGps ? S.gpsLat
              : (simBaseLat + ((double)S.distMeters / 111320.0) *
                                  cos((double)S.distMeters * 0.002));
  const double refLon =
      liveGps ? S.gpsLon
              : (simBaseLon + ((double)S.distMeters / 85000.0) *
                                  sin((double)S.distMeters * 0.002));

  if (!isFinish) {
    if (S.customGateValid[idx]) {
      S.customGateValid[idx] = false;
      S.gpsGatePassed = false;
      if (idx == 0) {
        TrackSessionManager::instance().resetCustomSfToFreeLocked(S);
      }
      showHudToast(unifiedSf ? (S.uiLang == LANG_ES ? "PUERTA S/M BORRADA"
                                                    : "S/F GATE CLEARED")
                             : (S.uiLang == LANG_ES ? "SALIDA BORRADA"
                                                    : "START FLAG CLEARED"),
                   hudCol(COLOR_AMBER), 1000);
    } else {
      S.customLat[idx] = refLat;
      S.customLon[idx] = refLon;
      S.customGateValid[idx] = true;
      S.gpsGatePassed = false;
      if (unifiedSf && idx == 0) {
        TrackSessionManager::instance().captureCustomStartFinishHere(
            refLat, refLon, S.gpsHeadingDeg, true);
      }
      showHudToast(
          liveGps
              ? (unifiedSf ? (S.uiLang == LANG_ES ? "PUERTA S/M GPS FIJA"
                                                  : "GPS S/F GATE LOCKED")
                           : (S.uiLang == LANG_ES ? "SALIDA GPS FIJA"
                                                  : "GPS START FLAG LOCKED"))
              : (unifiedSf ? (S.uiLang == LANG_ES ? "PUERTA S/M SIM FIJA"
                                                  : "SIM S/F GATE LOCKED")
                           : (S.uiLang == LANG_ES ? "SALIDA SIM FIJA"
                                                  : "SIM START FLAG LOCKED")),
          hudCol(COLOR_EMERALD), 1100);
    }
  } else {
    if (S.customFinValid[idx]) {
      S.customFinValid[idx] = false;
      showHudToast(S.uiLang == LANG_ES ? "META BORRADA" : "FINISH FLAG CLEARED",
                   hudCol(COLOR_AMBER), 1000);
    } else {
      S.customFinLat[idx] = refLat;
      S.customFinLon[idx] = refLon;
      S.customFinValid[idx] = true;
      showHudToast(liveGps ? (S.uiLang == LANG_ES ? "META GPS FIJADA"
                                                  : "GPS FINISH FLAG LOCKED")
                           : (S.uiLang == LANG_ES ? "META SIM FIJADA"
                                                  : "SIM FINISH FLAG LOCKED"),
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

void hudCycleCodriverTimingLocked() {
  g_granularCfg.codriverLookaheadTenths = hud_granular::stepCodriverTenths(
      g_granularCfg.codriverLookaheadTenths, +2);
  S.codriverTiming = hud_granular::legacyCodriverTimingBucket(
      g_granularCfg.codriverLookaheadTenths);
  s_saveGranularReq = true;
  s_saveSettingsReq = true;
  AudioEngine::instance().enqueueTone(1520, 26, 0.24f, 1, 0, false);
  const bool isEs = (S.uiLang == LANG_ES);
  char msg[32];
  snprintf(msg, sizeof(msg), isEs ? "COPILOTO: %.1fs" : "CO-DRIVER: %.1fs",
           (double)g_granularCfg.codriverLookaheadTenths * 0.1);
  showHudToast(msg, COLOR_SKY, 1100);
}

bool hudRecceHasModToken(const char *mods, const char *tok) {
  if (!mods || !mods[0] || !tok || !tok[0])
    return false;
  const size_t tLen = strlen(tok);
  const char *p = mods;
  while (*p) {
    while (*p == '|' || *p == ' ')
      p++;
    if (!*p)
      break;
    const char *end = p;
    while (*end && *end != '|')
      end++;
    const char *trimEnd = end;
    while (trimEnd > p && *(trimEnd - 1) == ' ')
      trimEnd--;
    if ((size_t)(trimEnd - p) == tLen && strncmp(p, tok, tLen) == 0)
      return true;
    p = (*end == '|') ? (end + 1) : end;
  }
  return false;
}

const char *hudRecceLinkToken(const char *mods) {
  if (hudRecceHasModToken(mods, "INTO"))
    return "INTO";
  if (hudRecceHasModToken(mods, "THEN"))
    return "THEN";
  if (hudRecceHasModToken(mods, "AND"))
    return "AND";
  return nullptr;
}

// Normalize pipe-delimited modifier tokens for AudioEngine::enqueuePacenote
// (maps THEN -> AND so co-driver soundbank always voices the link while
// preserving THEN on the AMOLED display, and avoids duplicate INTO voicing
// when isInto is passed separately).
void hudFormatModsForAudio(const char *mods, char *dst, size_t dstSz,
                                  bool stripIntoForFlag) {
  if (!dst || dstSz == 0)
    return;
  dst[0] = '\0';
  if (!mods || !mods[0])
    return;
  size_t outPos = 0;
  const char *p = mods;
  while (*p) {
    while (*p == '|' || *p == ' ')
      p++;
    if (!*p)
      break;
    const char *end = p;
    while (*end && *end != '|')
      end++;
    const char *trimEnd = end;
    while (trimEnd > p && *(trimEnd - 1) == ' ')
      trimEnd--;
    size_t len = (size_t)(trimEnd - p);
    const char *emit = p;
    size_t emitLen = len;
    if (stripIntoForFlag && len == 4 && strncmp(p, "INTO", 4) == 0) {
      emitLen = 0;
    } else if (len == 4 && strncmp(p, "THEN", 4) == 0) {
      emit = "AND";
      emitLen = 3;
    }
    if (emitLen > 0) {
      const size_t need = (outPos > 0 ? 1U : 0U) + emitLen;
      if (outPos + need + 1U < dstSz) {
        if (outPos > 0)
          dst[outPos++] = '|';
        memcpy(dst + outPos, emit, emitLen);
        outPos += emitLen;
        dst[outPos] = '\0';
      }
    }
    p = (*end == '|') ? (end + 1) : end;
  }
}

void hudRepeatLastPacenoteLocked() {
  const StageDef st = hudResolveStage(S);
  if (st.type != TYPE_RALLY || isHillClimbActive(S, st))
    return;
  const uint16_t recceCnt = RecceEngine::instance().getNoteCount();
  if (recceCnt > 0) {
    const uint16_t reqIdx = (S.lastSpokenNoteIdx < recceCnt)
                                ? S.lastSpokenNoteIdx
                                : S.activePacenoteIdx;
    RecceNote rn = {};
    RecceNote unusedNext = {};
    bool unusedHasNext = false;
    if (RecceEngine::instance().copyNotePair(reqIdx, rn, unusedHasNext,
                                             unusedNext)) {
      char audioMods[64] = "";
      const bool repInto = hudRecceHasModToken(rn.mods, "INTO");
      hudFormatModsForAudio(rn.mods, audioMods, sizeof(audioMods), true);
      AudioEngine::instance().enqueuePacenote(
          0, rn.dir, rn.grade, audioMods, repInto, strcmp(rn.sev, "RED") == 0,
          false);
      showHudToast(S.uiLang == LANG_ES ? "REPETIR NOTA" : "REPEAT NOTE",
                   COLOR_CYAN, 750);
    }
  } else {
    uint8_t idx = (S.lastSpokenNoteIdx < PACENOTE_COUNT)
                      ? S.lastSpokenNoteIdx
                      : (uint8_t)constrain((int)S.activePacenoteIdx, 0,
                                           PACENOTE_COUNT - 1);
    const Pacenote &pn = PACENOTES[idx];
    uint8_t g = parsePacenoteGrade(pn.grade, 4);
    AudioEngine::instance().enqueuePacenote(0, pn.dir, g, pn.mod, false,
                                            strcmp(pn.sev, "RED") == 0, false);
    showHudToast(S.uiLang == LANG_ES ? "REPETIR NOTA" : "REPEAT NOTE",
                 COLOR_CYAN, 750);
  }
}

// ============================================================================
// STAGE LAUNCH / COUNTDOWN SEQUENCER (RALLY / TRACK / DRAG)
// ============================================================================
bool hudHasTimingGpsLock(const HUDState &s) {
  return s.demoSimOn || (s.gpsFixOk && s.satsUsed >= 6) ||
         (s.poseFusedOk && s_poseFusion.coastingSec <= 3.5f &&
          max(s.satsUsed, s.satsTracked) >= 6);
}
