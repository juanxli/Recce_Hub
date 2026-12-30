#include "../core/hud_runtime.h"


void sensorTelemetryTask(void * /*pvParameters*/) {
  esp_task_wdt_add(nullptr);
  TickType_t xLastWakeTime = xTaskGetTickCount();
  const TickType_t xFreq = pdMS_TO_TICKS(5); // Exact 200Hz loop
  uint8_t div25Hz = 0;
  uint8_t div10Hz = 19;
  uint8_t dataDiv1Hz = 9;
  float latestTrueHdop = 9.99f;
  float latestPdop = 9.99f, latestVdop = 9.99f, latestGdop = 9.99f,
        latestTdop = 9.99f;
  uint8_t latestTrackedSats = 0;
  uint32_t lastNavSatMs = 0;
  uint32_t lastAnyPvtMs = 0;
  uint32_t ubloxOnlineSinceMs = 0;
  uint32_t localPvtCount = 0;
  uint32_t localDopCount = 0;
  uint32_t localNavSatCount = 0;
  uint32_t pvtHzWinStartMs = millis();
  uint32_t pvtHzWinCount = 0;
  float latestPvtHz = 0.0f;
  GnssRawDebugState localRaw = {};
  localRaw.uartBaud = S.gnssRaw.uartBaud;
  float cachedSpdKph = S.speedKph;
  StageType cachedStageType = hudResolveStage(S).type;
  float filtImuDynG = 0.0f;
  bool curGnssDriveMode = S.gnssDriveMode;
  bool curGnssAcq1Mode = (S.gnssRateMode == GNSS_RATE_AUTO);
  bool curGnssDrag25Mode = false;
  bool curGnss18HzMode = (S.gnssRateMode == GNSS_RATE_18HZ);
  bool curGnssHighRateNavSat = false;
  uint32_t gnssStillSinceMs = 0;
  uint32_t firstFixMs = 0;
  uint32_t lastDbdSaveMs = 0;
  uint32_t lastDbdTryMs = 0;
  uint8_t lastDbdSaveSats = 0;
  uint32_t lastGnssModeSwitchMs = 0;
  uint32_t lastMonRfPollMs = 0;
  uint8_t monRfBootAttempts = 0;
  uint32_t lastPvtCbSnap = s_ubxPvtCbCount.load(std::memory_order_relaxed);
  uint32_t lastRtcSyncMs = 0;
  bool savedBootPosNvs = false;
  const uint32_t taskStartMs = millis();
  uint32_t lastGnssInitRetryMs = taskStartMs;
  bool gnssBootInitPending = !S.ubloxOnline;
  bool announcedFirstFix = false;
  uint8_t prevAnnouncedHwMask = 0;
  float prevStepDeltaSec = S.deltaSec;
  bool hasPrevDelta = false;
  uint8_t div1Hz = 9;
  uint8_t trailDiv = 0;
  uint32_t lastStepMs = millis();
  uint32_t lastGnssRxMs = 0;
  uint32_t lastBattSaveMs = millis();
  float lastSavedMah = S.battRemMah;

  const bool tmpPresent = S.tmp117Present;
  const uint8_t tmpAddr = S.tmp117Addr;
  uint8_t tmpFailStreak = 0;
  bool prevVbus = S.vbusPresent;
  bool prevChgConnVbus = S.vbusPresent;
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
  uint8_t zeroAccN = 0;
  float zeroSumAx = 0.0f, zeroSumAy = 0.0f, zeroSumAz = 0.0f;
  float zeroSumWx = 0.0f, zeroSumWy = 0.0f, zeroSumWz = 0.0f;
  float pendingZeroAx = 0.0f, pendingZeroAy = 0.0f, pendingZeroAz = 1.0f;
  float pendingZeroWx = 0.0f, pendingZeroWy = 0.0f, pendingZeroWz = 0.0f;
  uint8_t calAccN = 0;
  float calSumAx = 0.0f, calSumAy = 0.0f, calSumAz = 0.0f;
  float calSumWx = 0.0f, calSumWy = 0.0f, calSumWz = 0.0f;
  float calMinAx = 99.0f, calMaxAx = -99.0f;
  float calMinAy = 99.0f, calMaxAy = -99.0f;
  float calMinAz = 99.0f, calMaxAz = -99.0f;
  float calPeakW = 0.0f;
  bool pendingGnss = false;
  bool pendingGnssFixOk = false;
  uint32_t pendingGnssMs = 0;
  double pendingLat = 0.0, pendingLon = 0.0;
  float pendingAlt = 0.0f, pendingSpdKph = 0.0f, pendingHdop = 9.99f,
        pendingHead = 0.0f;
  uint8_t pendingSats = 0;
  bool pendingUtcValid = false;
  uint16_t pendingUtcYear = 0;
  uint8_t pendingUtcMonth = 0, pendingUtcDay = 0;
  uint8_t pendingUtcHour = 0, pendingUtcMin = 0, pendingUtcSec = 0;
  int32_t pendingUtcNano = 0;
  double prevGnssLat = 0.0, prevGnssLon = 0.0;
  bool hasPrevGnss = false;
  double drEpochPrevLat = 0.0, drEpochPrevLon = 0.0;
  bool hasDrEpochPrev = false;
  float drAccumDt = 0.0f;
  double fusedEpochPrevLat = 0.0, fusedEpochPrevLon = 0.0;
  bool hasFusedEpochPrev = false;
  float fusedStepAccumDt = 0.0f;
  float mountLastHeadDeg = 0.0f;
  bool mountHasHead = false;
  hud_pure::UbxMonotonicClock gnssMonoClk;
  bool resetDtNextPvt = false;
  double pendingGnssMonoSec = 0.0;
  bool pendingGnssMonoValid = false;
  double prevRawGnssEpochSec = 0.0;
  bool hasPrevRawGnssEpoch = false;
  double lastLiveGnssAnchorSec = 0.0;
  int64_t lastLiveGnssAnchorEspUs = 0;
  bool hasLiveGnssAnchor = false;
  double fusedEpochPrevSec = 0.0;
  bool hasFusedEpochPrevSec = false;
  double prevTickLiveGnssSec = 0.0;
  bool hasPrevTickLiveGnss = false;
  float pendingGnssDtSec = 0.0f;
  bool pending25HzStep = false;
  float prevGnssSpdKph = 0.0f;
  bool hasPrevGnssSpd = false;
  uint8_t imuBadStreak = 0;
  uint8_t imuStuckStreak = 0;
  bool imuHasPrevRaw = false;
  float imuPrevRawA[3] = {};
  float imuPrevRawW[3] = {};
  uint32_t lastImuRetryMs = millis();

  for (;;) {
    if (s_sleepPhaseFlag.load(std::memory_order_acquire) ||
        S.powerPhase == PHASE_SLEEP) {
      s_sensorParked.store(true, std::memory_order_release);
      for (;;) {
        vTaskDelay(pdMS_TO_TICKS(100));
      }
    }
    esp_task_wdt_reset();
    s_sensorTick = (uint32_t)xTaskGetTickCount();
    s_sensorStage = 1;
    TickType_t nowTick = xTaskGetTickCount();
    if ((nowTick - xLastWakeTime) >= xFreq) {
      // Prevent vTaskDelayUntil zero-delay catch-up spinning from starving
      // Core 0 IDLE0 WDT after any >5ms FS/I2C op
      xLastWakeTime = nowTick;
      vTaskDelay(1);
    } else {
      vTaskDelayUntil(&xLastWakeTime, xFreq);
    }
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

    // 1. Read BMI088 6-DoF IMU @ 200Hz (I2C Wire mutex guarded, NEVER nested
    // under xDataMutex)
    s_sensorStage = 2;
    float rawAx = 0.0f, rawAy = 0.0f, rawGz = 0.0f;
    float rawUnrotAx = 0.0f, rawUnrotAy = 0.0f;
    float rawAbsAx = 0.0f, rawAbsAy = 0.0f, rawAbsAz = 0.0f;
    float rawWx = 0.0f, rawWy = 0.0f, rawWz = 0.0f;
    bool imuReadOk = false;
    bool imuFaultTriggered = false;
    const char *imuFaultReason = nullptr;
    bool imuRecoveredThisTick = false;
    float imuRecAx = 0.0f, imuRecAy = 0.0f, imuRecAz = 1.0f;
    float imuRecWx = 0.0f, imuRecWy = 0.0f, imuRecWz = 0.0f;
    bool wantZeroImu = s_zeroImuReq;
    if (S.imuOnline && bmi &&
        (!S.demoSimOn || wantZeroImu || s_imuCalStep > 0) && xWireMutex &&
        xSemaphoreTake(xWireMutex, pdMS_TO_TICKS(3)) == pdTRUE) {
      Wire.beginTransmission(s_bmiAccelAddr);
      const bool accAck = (Wire.endTransmission() == 0);
      Wire.beginTransmission(s_bmiGyroAddr);
      const bool gyroAck = (Wire.endTransmission() == 0);
      if (!accAck || !gyroAck) {
        if (imuBadStreak < 255U)
          imuBadStreak++;
        if (imuBadStreak >= 5U) {
          imuFaultTriggered = true;
          imuFaultReason = "I2C";
        }
      } else {
        bmi->readSensor();
        const float sAx = bmi->getAccelX_mss() / 9.80665f;
        const float sAy = bmi->getAccelY_mss() / 9.80665f;
        const float sAz = bmi->getAccelZ_mss() / 9.80665f;
        const float sWx = bmi->getGyroX_rads();
        const float sWy = bmi->getGyroY_rads();
        const float sWz = bmi->getGyroZ_rads();
        const bool rawFiniteOk = isfinite(sAx) && isfinite(sAy) &&
                                 isfinite(sAz) && isfinite(sWx) &&
                                 isfinite(sWy) && isfinite(sWz);
        const bool rawRangeOk = rawFiniteOk && fabsf(sAx) <= 13.0f &&
                                fabsf(sAy) <= 13.0f && fabsf(sAz) <= 13.0f &&
                                fabsf(sWx) <= 18.5f && fabsf(sWy) <= 18.5f &&
                                fabsf(sWz) <= 18.5f;
        const bool rawAllZeroAccel =
            (sAx == 0.0f && sAy == 0.0f && sAz == 0.0f);
        if (!rawRangeOk || rawAllZeroAccel) {
          if (imuBadStreak < 255U)
            imuBadStreak++;
          if (imuBadStreak >= 5U) {
            imuFaultTriggered = true;
            imuFaultReason = "RANGE";
          }
        } else {
          imuBadStreak = 0;
          const bool sameRaw = imuHasPrevRaw && sAx == imuPrevRawA[0] &&
                               sAy == imuPrevRawA[1] && sAz == imuPrevRawA[2] &&
                               sWx == imuPrevRawW[0] && sWy == imuPrevRawW[1] &&
                               sWz == imuPrevRawW[2];
          if (sameRaw) {
            if (imuStuckStreak < 255U)
              imuStuckStreak++;
          } else {
            imuStuckStreak = 0;
            imuPrevRawA[0] = sAx;
            imuPrevRawA[1] = sAy;
            imuPrevRawA[2] = sAz;
            imuPrevRawW[0] = sWx;
            imuPrevRawW[1] = sWy;
            imuPrevRawW[2] = sWz;
            imuHasPrevRaw = true;
          }
          if (imuStuckStreak >= 20U) {
            imuFaultTriggered = true;
            imuFaultReason = "STUCK";
          } else {
            float rot[9];
            portENTER_CRITICAL(&hudFastMux());
            s_imuCalLiveRawA[0] = sAx;
            s_imuCalLiveRawA[1] = sAy;
            s_imuCalLiveRawA[2] = sAz;
            s_imuCalLiveRawW[0] = sWx;
            s_imuCalLiveRawW[1] = sWy;
            s_imuCalLiveRawW[2] = sWz;
            memcpy(rot, s_imuRotMatFast, sizeof(rot));
            portEXIT_CRITICAL(&hudFastMux());

            if (s_imuCalCaptureReq) {
              if (calAccN == 0) {
                calMinAx = calMaxAx = sAx;
                calMinAy = calMaxAy = sAy;
                calMinAz = calMaxAz = sAz;
                calPeakW = 0.0f;
              } else {
                if (sAx < calMinAx)
                  calMinAx = sAx;
                if (sAx > calMaxAx)
                  calMaxAx = sAx;
                if (sAy < calMinAy)
                  calMinAy = sAy;
                if (sAy > calMaxAy)
                  calMaxAy = sAy;
                if (sAz < calMinAz)
                  calMinAz = sAz;
                if (sAz > calMaxAz)
                  calMaxAz = sAz;
              }
              const float wMag =
                  hud_pure::ImuGravityFilter::hypot3(sWx, sWy, sWz);
              if (wMag > calPeakW)
                calPeakW = wMag;
              calSumAx += sAx;
              calSumAy += sAy;
              calSumAz += sAz;
              calSumWx += sWx;
              calSumWy += sWy;
              calSumWz += sWz;
              if (++calAccN >= 64) {
                const float invC = 1.0f / (float)calAccN;
                const float spread = hud_pure::ImuGravityFilter::hypot3(
                    calMaxAx - calMinAx, calMaxAy - calMinAy,
                    calMaxAz - calMinAz);
                portENTER_CRITICAL(&hudFastMux());
                s_imuCalCapA[0] = calSumAx * invC;
                s_imuCalCapA[1] = calSumAy * invC;
                s_imuCalCapA[2] = calSumAz * invC;
                s_imuCalCapW[0] = calSumWx * invC;
                s_imuCalCapW[1] = calSumWy * invC;
                s_imuCalCapW[2] = calSumWz * invC;
                s_imuCalCapSpreadG = spread;
                s_imuCalCapMaxW = calPeakW;
                portEXIT_CRITICAL(&hudFastMux());
                calAccN = 0;
                calSumAx = calSumAy = calSumAz = 0.0f;
                calSumWx = calSumWy = calSumWz = 0.0f;
                s_imuCalCaptureReq = false;
                s_imuCalSampleReady = true;
              }
            } else if (calAccN > 0) {
              calAccN = 0;
              calSumAx = calSumAy = calSumAz = 0.0f;
              calSumWx = calSumWy = calSumWz = 0.0f;
            }

            hud_pure::applyImuRotMat(rot, sAx, sAy, sAz, rawAbsAx, rawAbsAy,
                                     rawAbsAz);
            hud_pure::applyImuRotMat(rot, sWx, sWy, sWz, rawWx, rawWy, rawWz);
            if (wantZeroImu) {
              zeroSumAx += rawAbsAx;
              zeroSumAy += rawAbsAy;
              zeroSumAz += rawAbsAz;
              zeroSumWx += rawWx;
              zeroSumWy += rawWy;
              zeroSumWz += rawWz;
              if (++zeroAccN >= 32) {
                const float invN = 1.0f / (float)zeroAccN;
                pendingZeroAx = zeroSumAx * invN;
                pendingZeroAy = zeroSumAy * invN;
                pendingZeroAz = zeroSumAz * invN;
                pendingZeroWx = zeroSumWx * invN;
                pendingZeroWy = zeroSumWy * invN;
                pendingZeroWz = zeroSumWz * invN;
                zeroAccN = 0;
                zeroSumAx = zeroSumAy = zeroSumAz = 0.0f;
                zeroSumWx = zeroSumWy = zeroSumWz = 0.0f;
                pendingZeroImu = true;
              }
            } else {
              zeroAccN = 0;
              zeroSumAx = zeroSumAy = zeroSumAz = 0.0f;
              zeroSumWx = zeroSumWy = zeroSumWz = 0.0f;
              s_imuGravFilter.step(rawAbsAx, rawAbsAy, rawAbsAz, rawWx, rawWy,
                                   rawWz, dt, cachedSpdKph);
              rawUnrotAx = s_imuGravFilter.longG;
              rawUnrotAy = s_imuGravFilter.latG;
              portENTER_CRITICAL(&hudFastMux());
              s_imuYawEst.applyYaw(rawUnrotAx, rawUnrotAy, rawAx, rawAy);
              portEXIT_CRITICAL(&hudFastMux());
              rawGz = s_imuGravFilter.yawRateDps;
              imuReadOk = true;
              if (!S.demoSimOn) {
                const int64_t imuNowUs = esp_timer_get_time();
                const bool awaitingDragLaunch =
                    (S.runState != STATE_RUNNING || S.runStartUs == 0);
                portENTER_CRITICAL(&hudFastMux());
                if (S.imuLaunchUs != 0 &&
                    ((rawAx > -0.10f && S.speedKph < 2.0f) ||
                     (awaitingDragLaunch &&
                      (imuNowUs - S.imuLaunchUs) > 250000LL))) {
                  S.imuLaunchUs = 0;
                }
                const float fastImuG =
                    max(0.08f, (float)constrain(
                                   (int)g_granularCfg.dragLaunchGHund, 10, 35) *
                                       0.01f -
                                   0.02f);
                if (rawAx <= -fastImuG && S.imuLaunchUs == 0 &&
                    ((S.runState == STATE_STAGING_COUNTDOWN &&
                      S.drag.greenLit) ||
                     (S.runState == STATE_IDLE && S.drag.autoArmed) ||
                     (S.runState == STATE_RUNNING && S.runStartUs == 0 &&
                      !S.drag.hasReaction))) {
                  S.imuLaunchUs = imuNowUs;
                }
                portEXIT_CRITICAL(&hudFastMux());
              }
            }
          }
        }
      }
      xSemaphoreGive(xWireMutex);
    } else if (!S.imuOnline && !S.demoSimOn && S.runState == STATE_IDLE &&
               !S.recce.active && S.powerPhase == PHASE_RUN &&
               (nowMs - lastImuRetryMs) >= 5000UL && xWireMutex &&
               xSemaphoreTake(xWireMutex, pdMS_TO_TICKS(3)) == pdTRUE) {
      lastImuRetryMs = nowMs;
      uint8_t tryAcc = 0, tryGyro = 0;
      static const uint8_t kBmiPairs[2][2] = {{0x18, 0x68}, {0x19, 0x69}};
      for (int p = 0; p < 2; p++) {
        Wire.beginTransmission(kBmiPairs[p][0]);
        const bool aOk = (Wire.endTransmission() == 0);
        Wire.beginTransmission(kBmiPairs[p][1]);
        const bool gOk = (Wire.endTransmission() == 0);
        if (aOk && gOk) {
          tryAcc = kBmiPairs[p][0];
          tryGyro = kBmiPairs[p][1];
          break;
        }
      }
      if (tryAcc != 0 && tryGyro != 0) {
        if (bmi) {
          delete bmi;
          bmi = nullptr;
        }
        bmi = new Bmi088(Wire, tryAcc, tryGyro);
        esp_task_wdt_reset();
        if (bmi && bmi->begin() >= 0) {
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
            esp_task_wdt_reset();
            delay(3);
          }
          s_bmiAccelAddr = tryAcc;
          s_bmiGyroAddr = tryGyro;
          imuRecAx = bx / 12.0f;
          imuRecAy = by / 12.0f;
          imuRecAz = bz / 12.0f;
          imuRecWx = gxSum / 12.0f;
          imuRecWy = gySum / 12.0f;
          imuRecWz = gzSum / 12.0f;
          imuBadStreak = 0;
          imuStuckStreak = 0;
          imuHasPrevRaw = false;
          imuRecoveredThisTick = true;
        } else {
          delete bmi;
          bmi = nullptr;
        }
      }
      xSemaphoreGive(xWireMutex);
    } else if (wantZeroImu && (!S.imuOnline || !bmi)) {
      zeroAccN = 0;
      zeroSumAx = zeroSumAy = zeroSumAz = 0.0f;
      zeroSumWx = zeroSumWy = zeroSumWz = 0.0f;
      pendingZeroAx = 0.0f;
      pendingZeroAy = 0.0f;
      pendingZeroAz = 1.0f;
      pendingZeroWx = 0.0f;
      pendingZeroWy = 0.0f;
      pendingZeroWz = 0.0f;
      pendingZeroImu = true;
    } else if (s_imuCalCaptureReq && (!S.imuOnline || !bmi)) {
      calAccN = 0;
      portENTER_CRITICAL(&hudFastMux());
      s_imuCalCapA[0] = 0.0f;
      s_imuCalCapA[1] = 0.0f;
      s_imuCalCapA[2] = 0.0f;
      s_imuCalCapSpreadG = 9.9f;
      s_imuCalCapMaxW = 9.9f;
      portEXIT_CRITICAL(&hudFastMux());
      s_imuCalCaptureReq = false;
      s_imuCalSampleReady = true;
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
        pmicVbus = hudIsSy6970VbusPresentLocked();
        // Volatile 2.5A (2496mA) Max Charge Override: automatically disables
        // on any VBUS connection or disconnection
        if (!pmicVbus || (pmicVbus != prevChgConnVbus)) {
          if (s_maxChgOverrideVol) {
            s_maxChgOverrideVol = false;
            lastAppliedChgMa = 0;
          }
          if (pmicVbus && !prevChgConnVbus) {
            s_reprobeBattReq = true;
          }
        }
        prevChgConnVbus = pmicVbus;
        const bool chgOffSaved = S.chargeDisabled;
        if (chgOffSaved && s_maxChgOverrideVol) {
          s_maxChgOverrideVol = false;
        }
        const bool maxChgForce =
            (!chgOffSaved && s_maxChgOverrideVol && pmicVbus);

        if (!pmicVbus) {
          pmicBattPresCache = true; // Running on battery / 3.8V PSU on P3
        } else if (chgOffSaved) {
          // Pause SY6970 charging during persistent Charge-Disable mode
          if (lastAppliedChgMa != 0 || chgOffSaved) {
            amoled.SY.disableCharge();
            setSy6970FastChargeMa(0);
            lastAppliedChgMa = 0;
          }
          localThPaused = false;
          thFoldbackCache = false;
          pmicActualChgMa = 0;
          if (chgOffSaved) {
            s_reprobeBattReq = false;
          }
        } else if (maxChgForce) {
          s_reprobeBattReq = false;
          pmicBattPresCache = true; // Ignore missing battery / sensor probe
                                    // under 2.5A override
          localThPaused = false;
          thFoldbackCache = false;
          // Continuously enforce 3250mA input limit, 4.3V VINDPM,
          // 80mOhm/+160mV IR comp + 80C TREG (0x95), and 2496mA (2.5A) max
          // fast charge
          enforceSy6970InputLimit3250Locked();
          amoled.SY.writeRegister(0x0D, 0x91); // Absolute VINDPM = 4.30V
          amoled.SY.writeRegister(0x08,
                                  0x95); // BAT_COMP=80mOhm [100],
                                         // VCLAMP=+160mV [101], 80C TREG [01]
          if (lastAppliedChgMa != BMS_MAX_CHARGE_MA) {
            setSy6970FastChargeMa(BMS_MAX_CHARGE_MA);
            amoled.SY.enableCharge();
            lastAppliedChgMa = BMS_MAX_CHARGE_MA;
          }
        } else if (s_reprobeBattReq) {
          s_reprobeBattReq = false;
          enforceSy6970InputLimit3250Locked();
          amoled.SY.writeRegister(0x0D, 0x91);
          amoled.SY.writeRegister(0x08,
                                  0x95); // BAT_COMP=80mOhm [100],
                                         // VCLAMP=+160mV [101], 80C TREG [01]
          pmicBattPresCache = hudProbeSy6970BatteryLocked();
          if (!pmicBattPresCache) {
            amoled.SY.disableCharge();
            setSy6970FastChargeMa(0);
            localThPaused = false;
            lastAppliedChgMa = 0;
          } else {
            lastAppliedChgMa =
                0;      // Force thermal loop below to re-apply charge target
            div1Hz = 9; // Trigger 1Hz thermal/charge apply on this same tick
          }
        }
        pmicChgStatus = (uint8_t)amoled.SY.chargeStatus();
        if (pmicBattPresCache && pmicVbus &&
            (pmicChgStatus == 1 || pmicChgStatus == 2)) {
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
          bool tmpEffectivePresent = tmpPresent;
          if (tmpPresent) {
            float tTmp = battTempCache;
            if (readTmp117C(tmpAddr, &tTmp) && isfinite(tTmp) &&
                tTmp > -40.0f && tTmp < 125.0f) {
              battTempCache = tTmp;
              tmpFailStreak = 0;
            } else {
              if (tmpFailStreak < 10)
                tmpFailStreak++;
              if (tmpFailStreak >= 3) {
                tmpEffectivePresent = false;
                battTempCache = pcbTempCache;
              }
            }
          } else {
            battTempCache = pcbTempCache;
          }

          if (maxChgForce) {
            // Forced 2.5A (2496mA) Max Charge Override: ignore missing TMP117
            // sensor & ignore thermal foldback/pause
            pmicBattPresCache = true;
            thFoldbackCache = false;
            localThPaused = false;
            amoled.SY.disableWatchdog();
            amoled.SY.enableMeasure();
            enforceSy6970InputLimit3250Locked();
            amoled.SY.writeRegister(0x0D, 0x91);
            amoled.SY.writeRegister(
                0x08, 0x95); // BAT_COMP=80mOhm, VCLAMP=+160mV, TREG=80C
            setSy6970FastChargeMa(BMS_MAX_CHARGE_MA);
            amoled.SY.enableCharge();
            lastAppliedChgMa = BMS_MAX_CHARGE_MA;
          } else {
            // Ensure SY6970 I2C watchdog stays disabled and continuous ADC
            // stays active even after a battery-switch POR
            int r07 = amoled.SY.readRegister(0x07);
            if (r07 >= 0 && (r07 & 0x30) != 0) {
              amoled.SY.disableWatchdog();
              amoled.SY.enableMeasure();
            }
            const uint8_t wantVregBits =
                hud_granular::sy6970VregBits(g_granularCfg.pmicVreg410);
            const uint8_t wantReg08 = hud_granular::sy6970Reg08ForBatComp(
                g_granularCfg.pmicBatCompMohm);
            if (s_pmicCfgDirty.exchange(false, std::memory_order_acq_rel)) {
              setSy6970RegMasked(SY6970_REG_VREG, 0xFC, wantVregBits);
              amoled.SY.writeRegister(0x08, wantReg08);
            }
            if (pmicVbus) {
              int r00 = amoled.SY.readRegister(0x00);
              if (r00 >= 0 && (r00 & 0x7F) != 0x3F) {
                enforceSy6970InputLimit3250Locked();
              }
              int r06 = amoled.SY.readRegister(SY6970_REG_VREG);
              if (r06 >= 0 && ((uint8_t)r06 & 0xFCU) != wantVregBits) {
                setSy6970RegMasked(SY6970_REG_VREG, 0xFC, wantVregBits);
              }
              int r08 = amoled.SY.readRegister(0x08);
              if (r08 >= 0 && (uint8_t)r08 != wantReg08) {
                amoled.SY.writeRegister(0x08, wantReg08);
              }
            }
            ThermalChargePlan plan = calcThermalChargeTargetMa(
                tmpEffectivePresent, battTempCache, pcbTempCache, coreTempCache,
                localThPaused);
            thFoldbackCache = pmicBattPresCache ? plan.foldback : false;
            if (chgOffSaved) {
              if (lastAppliedChgMa != 0 || pmicChgStatus != 0) {
                amoled.SY.disableCharge();
                setSy6970FastChargeMa(0);
                lastAppliedChgMa = 0;
              }
              localThPaused = false;
              thFoldbackCache = false;
            } else if (!pmicBattPresCache) {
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
          }
          thermalSampleOk = true;
        }
        xSemaphoreGive(xWireMutex);
      }
    }

    bool ubloxJustRecovered = false;
    bool ubloxJustLost = false;
    bool gnssProbeFinishedThisStep = false;
    uint32_t ubloxRecoveredBaud = 0;

    // 2. Continuous 200Hz UART1 UBX draining & direct binary NAV-DOP /
    // NAV-SAT / NAV-PVT ingestion (implicitUpdate = false; zero NMEA
    // overhead)
    s_sensorStage = 3;
    if (S.ubloxOnline && !S.demoSimOn) {
      for (int u = 0; u < 4 && GPSSerial.available() > 0; u++) {
        ublox.checkUblox();
      }
      const bool timingActiveMonRf = (S.runState == STATE_RUNNING ||
                                      S.runState == STATE_STAGING_COUNTDOWN);
      const bool wantAutoMonRf =
          (S.runState == STATE_IDLE && !S.gpsFixOk && S.speedKph < 2.0f &&
           !localRaw.monRfValid && monRfBootAttempts < 2 &&
           ubloxOnlineSinceMs > 0 && (nowMs - ubloxOnlineSinceMs) >= 1500UL &&
           (nowMs - lastMonRfPollMs) >= 5000UL);
      if (!timingActiveMonRf && (s_pollMonRfReq || wantAutoMonRf)) {
        const bool logRf = s_pollMonRfReq;
        s_pollMonRfReq = false;
        if (!logRf && monRfBootAttempts < 2)
          monRfBootAttempts++;
        lastMonRfPollMs = nowMs;
        UBX_MON_RF_data_t rfData = {};
        const uint16_t rfWaitMs = logRf ? 1200U : 350U;
        if (ublox.getRFinformation(&rfData, rfWaitMs) &&
            rfData.header.nBlocks > 0) {
          const UBX_MON_RF_block_t &rf0 = rfData.blocks[0];
          localRaw.monRfValid = true;
          localRaw.rfJamState = rf0.flags.bits.jammingState;
          localRaw.rfJamInd = rf0.jamInd;
          localRaw.rfAntStatus = rf0.antStatus;
          localRaw.rfAntPower = rf0.antPower;
          localRaw.rfNoisePerMS = rf0.noisePerMS;
          localRaw.rfAgcCnt = rf0.agcCnt;
          if (logRf) {
            Serial.printf(
                "[GNSS_RF] jamSt=%u jamInd=%u noise=%u agc=%u antSt=%u "
                "antPwr=%u\n",
                (unsigned)localRaw.rfJamState, (unsigned)localRaw.rfJamInd,
                (unsigned)localRaw.rfNoisePerMS, (unsigned)localRaw.rfAgcCnt,
                (unsigned)localRaw.rfAntStatus, (unsigned)localRaw.rfAntPower);
          }
        } else if (logRf) {
          Serial.printf("[GNSS_RF] poll timeout/NACK (nBlk=%u)\n",
                        (unsigned)rfData.header.nBlocks);
        }
        nowMs = millis();
        if (lastAnyPvtMs > 0 && nowMs >= 1000UL &&
            (nowMs - lastAnyPvtMs) > 1000UL) {
          lastAnyPvtMs = nowMs - 1000UL;
        }
      }

      if (ublox.packetUBXNAVDOP != nullptr &&
          ublox.packetUBXNAVDOP->automaticFlags.flags.bits.automatic &&
          ublox.packetUBXNAVDOP->moduleQueried.moduleQueried.bits.all) {
        const UBX_NAV_DOP_data_t &dop = ublox.packetUBXNAVDOP->data;
        if (dop.hDOP > 0 && dop.hDOP < 9999) {
          latestTrueHdop = (float)dop.hDOP / 100.0f;
        }
        if (dop.pDOP > 0 && dop.pDOP < 9999) {
          latestPdop = (float)dop.pDOP / 100.0f;
        }
        if (dop.vDOP > 0 && dop.vDOP < 9999) {
          latestVdop = (float)dop.vDOP / 100.0f;
        }
        if (dop.gDOP > 0 && dop.gDOP < 9999) {
          latestGdop = (float)dop.gDOP / 100.0f;
        }
        if (dop.tDOP > 0 && dop.tDOP < 9999) {
          latestTdop = (float)dop.tDOP / 100.0f;
        }
        localDopCount++;
        ublox.flushDOP();
      }
      if (ublox.packetUBXNAVSAT != nullptr &&
          ublox.packetUBXNAVSAT->automaticFlags.flags.bits.automatic &&
          ublox.packetUBXNAVSAT->moduleQueried) {
        localNavSatCount++;
        uint8_t nSv = ublox.packetUBXNAVSAT->data.header.numSvs;
        size_t cnt = min<size_t>(nSv, UBX_NAV_SAT_MAX_BLOCKS);
        uint8_t trk = 0;
        uint8_t cMax = 0;
        uint32_t cSum = 0;
        uint8_t gpsU = 0, gpsT = 0, galU = 0, galT = 0;
        uint8_t bdsU = 0, bdsT = 0, gloU = 0, gloT = 0;
        GnssSatBar tmpBars[48];
        uint8_t tmpCount = 0;
        for (size_t i = 0; i < cnt; i++) {
          const auto &blk = ublox.packetUBXNAVSAT->data.blocks[i];
          if (blk.cno > 0) {
            trk++;
            cSum += blk.cno;
            if (blk.cno > cMax) {
              cMax = blk.cno;
            }
            const bool used = (blk.flags.bits.svUsed != 0);
            switch (blk.gnssId) {
            case 0:
              gpsT++;
              if (used)
                gpsU++;
              break;
            case 2:
              galT++;
              if (used)
                galU++;
              break;
            case 3:
              bdsT++;
              if (used)
                bdsU++;
              break;
            case 6:
              gloT++;
              if (used)
                gloU++;
              break;
            default:
              break;
            }
            if (tmpCount < 48) {
              GnssSatBar &tb = tmpBars[tmpCount++];
              tb.gnssId = blk.gnssId;
              tb.svId = blk.svId;
              tb.cno = blk.cno;
              tb.elev = blk.elev;
              tb.used = used;
            }
          }
        }
        for (uint8_t i = 0;
             i < min<uint8_t>(tmpCount, GnssRawDebugState::MAX_BARS); i++) {
          uint8_t best = i;
          for (uint8_t j = i + 1; j < tmpCount; j++) {
            if (tmpBars[j].cno > tmpBars[best].cno ||
                (tmpBars[j].cno == tmpBars[best].cno && tmpBars[j].used &&
                 !tmpBars[best].used)) {
              best = j;
            }
          }
          if (best != i) {
            GnssSatBar swapTmp = tmpBars[i];
            tmpBars[i] = tmpBars[best];
            tmpBars[best] = swapTmp;
          }
          localRaw.bars[i] = tmpBars[i];
        }
        localRaw.barCount = min<uint8_t>(tmpCount, GnssRawDebugState::MAX_BARS);
        localRaw.gpsUsed = gpsU;
        localRaw.gpsTrk = gpsT;
        localRaw.galUsed = galU;
        localRaw.galTrk = galT;
        localRaw.bdsUsed = bdsU;
        localRaw.bdsTrk = bdsT;
        localRaw.gloUsed = gloU;
        localRaw.gloTrk = gloT;
        localRaw.cnoMax = cMax;
        localRaw.cnoAvg = (trk > 0) ? (uint8_t)(cSum / trk) : 0;
        latestTrackedSats = trk;
        lastNavSatMs = nowMs;
        ublox.flushNAVSAT();
      } else if (lastNavSatMs > 0 && (nowMs - lastNavSatMs) > 6000UL) {
        latestTrackedSats = 0;
        localRaw.barCount = 0;
        localRaw.gpsUsed = localRaw.gpsTrk = 0;
        localRaw.galUsed = localRaw.galTrk = 0;
        localRaw.bdsUsed = localRaw.bdsTrk = 0;
        localRaw.gloUsed = localRaw.gloTrk = 0;
        localRaw.cnoMax = localRaw.cnoAvg = 0;
      }

      if (ublox.packetUBXNAVPVT != nullptr &&
          ublox.packetUBXNAVPVT->automaticFlags.flags.bits.automatic &&
          ublox.packetUBXNAVPVT->moduleQueried.moduleQueried1.bits.all) {
        const UBX_NAV_PVT_data_t &pvt = ublox.packetUBXNAVPVT->data;
        lastAnyPvtMs = nowMs;
        localPvtCount++;
        pvtHzWinCount++;
        localRaw.fixType = pvt.fixType;
        pendingGnssFixOk = (pvt.flags.bits.gnssFixOK != 0) &&
                           (pvt.flags3.bits.invalidLlh == 0);
        localRaw.rawFixOk = pendingGnssFixOk;
        pendingSats = pvt.numSV;
        float fallbackPdop = (float)pvt.pDOP / 100.0f;
        if (latestPdop >= 9.98f && fallbackPdop > 0.0f &&
            fallbackPdop < 99.9f) {
          latestPdop = fallbackPdop;
        }
        pendingHdop = (latestTrueHdop < 9.98f) ? latestTrueHdop : fallbackPdop;
        localRaw.hAccM = max(0.0f, (float)pvt.hAcc / 1000.0f);
        localRaw.vAccM = max(0.0f, (float)pvt.vAcc / 1000.0f);
        localRaw.sAccKph = max(0.0f, (float)pvt.sAcc * 0.0036f);
        localRaw.velN = (float)pvt.velN / 1000.0f;
        localRaw.velE = (float)pvt.velE / 1000.0f;
        localRaw.velD = (float)pvt.velD / 1000.0f;
        if (pendingGnssFixOk) {
          pendingLat = (double)pvt.lat * 1e-7;
          pendingLon = (double)pvt.lon * 1e-7;
          pendingAlt = (float)pvt.hMSL / 1000.0f;
          float rawSpdKph = max(0.0f, (float)pvt.gSpeed * 0.0036f);
          if ((pvt.gSpeed < pvt.sAcc && rawSpdKph < 12.0f) ||
              rawSpdKph < 0.8f) {
            pendingSpdKph = 0.0f;
          } else {
            pendingSpdKph = rawSpdKph;
          }
          pendingHead = (float)pvt.headMot * 1e-5f;

          const uint32_t curITowMs = pvt.iTOW;
          const int32_t curNano = pvt.nano;
          double pvtMonoSec = 0.0;
          const double dtExact =
              gnssMonoClk.stepEpoch(curITowMs, curNano, pvtMonoSec);
          if (!resetDtNextPvt && dtExact >= 0.01 && dtExact <= 0.50) {
            pendingGnssDtSec = (float)dtExact;
          } else {
            pendingGnssDtSec = 0.0f;
          }
          resetDtNextPvt = false;
          pendingGnssMonoSec = pvtMonoSec;
          pendingGnssMonoValid = gnssMonoClk.initialized;
          localRaw.iTOW = curITowMs;
          localRaw.epochDtSec = pendingGnssDtSec;
        } else {
          resetDtNextPvt = true;
          pendingGnssMonoValid = false;
          pendingGnssDtSec = 0.0f;
          localRaw.epochDtSec = 0.0f;
        }
        if (pvt.valid.bits.validDate && pvt.valid.bits.validTime &&
            pvt.year >= 2020) {
          pendingUtcValid = true;
          pendingUtcYear = (uint16_t)pvt.year;
          pendingUtcMonth = (uint8_t)pvt.month;
          pendingUtcDay = (uint8_t)pvt.day;
          pendingUtcHour = (uint8_t)pvt.hour;
          pendingUtcMin = (uint8_t)pvt.min;
          pendingUtcSec = (uint8_t)pvt.sec;
          pendingUtcNano = pvt.nano;
        }
        pendingGnssMs = nowMs;
        pendingGnss = true;
        ublox.flushPVT();
      }
    }

    // 2b. 25Hz UBX-NAV-PVT rate stats, IMU dynamic motion & Dual-Mode
    // Auto-Switch (plus 5s pure-UBX hot-retry if MAX-M10S was offline at boot)
    s_sensorStage = 4;
    if (++div25Hz >= 8) {
      div25Hz = 0;
      pending25HzStep = true;
      if (S.ubloxOnline && !S.demoSimOn) {
        if ((lastAnyPvtMs > 0 && (nowMs - lastAnyPvtMs) >= 6000UL) ||
            (lastAnyPvtMs == 0 && ubloxOnlineSinceMs > 0 &&
             (nowMs - ubloxOnlineSinceMs) >= 12000UL)) {
          Serial.printf(
              "[GNSS] PVT timeout -> offline (lastPvt=%lu since=%lu now=%lu)\n",
              (unsigned long)lastAnyPvtMs, (unsigned long)ubloxOnlineSinceMs,
              (unsigned long)nowMs);
          ubloxJustLost = true;
          latestPvtHz = 0.0f;
          latestTrackedSats = 0;
          lastNavSatMs = 0;
          lastAnyPvtMs = 0;
          firstFixMs = 0;
          pvtHzWinCount = 0;
          latestTrueHdop = latestPdop = latestVdop = latestGdop = latestTdop =
              9.99f;
          uint32_t prevBaud = localRaw.uartBaud;
          localRaw = {};
          localRaw.uartBaud = prevBaud;
          lastGnssInitRetryMs = nowMs;
        } else {
          if ((nowMs - pvtHzWinStartMs) >= 1000UL) {
            const uint32_t cbNow =
                s_ubxPvtCbCount.load(std::memory_order_relaxed);
            const uint32_t cbDelta = cbNow - lastPvtCbSnap;
            lastPvtCbSnap = cbNow;
            const uint32_t effCnt = max(cbDelta, pvtHzWinCount);
            latestPvtHz =
                (float)effCnt * 1000.0f /
                (float)max(1UL, (unsigned long)(nowMs - pvtHzWinStartMs));
            pvtHzWinStartMs = nowMs;
            pvtHzWinCount = 0;
          }

          // Gravity-removed horizontal IMU dynamic motion envelope (immune to
          // tilt)
          if (S.imuOnline) {
            const float instDynG =
                hypotf(s_imuGravFilter.longG, s_imuGravFilter.latG);
            const float alphaDyn = (instDynG > filtImuDynG) ? 0.35f : 0.08f;
            filtImuDynG += (instDynG - filtImuDynG) * alphaDyn;
          } else {
            filtImuDynG = 0.0f;
          }
          const float imuDynG = filtImuDynG;
          localRaw.imuDynG = imuDynG;

          // GNSS rate & dynamics switcher:
          // - AUTO: 1Hz ACQ (until first fix) -> 10Hz full multi-GNSS + SBAS
          //   (Automotive dynamics when moving/running, Portable when still)
          // - MAN 10Hz: 10Hz full multi-GNSS + SBAS
          // - MAN 18Hz: ~18.18Hz 2-GNSS (GPS + Galileo) Automotive
          // - DRAG: 25Hz 2-GNSS (GPS + Galileo) Automotive during Staging/Run
          const GnssRateMode reqRateMode = S.gnssRateMode;
          const bool wantDrag25 =
              (reqRateMode != GNSS_RATE_10HZ && cachedStageType == TYPE_DRAG &&
               (S.runState == STATE_STAGING_COUNTDOWN ||
                S.runState == STATE_RUNNING || S.drag.autoArmed));
          const bool realGnssMove =
              (S.gpsFixOk && localRaw.hAccM <= 5.0f &&
               localRaw.sAccKph <= 3.6f && S.speedKph > 4.5f);
          const bool wantMovingDyn =
              (reqRateMode == GNSS_RATE_18HZ) ||
              (S.runState == STATE_RUNNING ||
               S.runState == STATE_STAGING_COUNTDOWN || S.recce.active ||
               realGnssMove || (S.imuOnline && imuDynG > 0.22f));
          const bool want18Hz = (reqRateMode == GNSS_RATE_18HZ);
          const bool wantHighRateNavSat = S.gpsDebugOpen;
          if (!S.gpsFixOk) {
            firstFixMs = 0;
          } else if (firstFixMs == 0) {
            firstFixMs = nowMs;
          }
          const bool satAcquiredOk =
              (S.gpsFixOk &&
               ((S.satsUsed >= 12 && latestTrueHdop <= 1.15f) ||
                (firstFixMs > 0 && (nowMs - firstFixMs) >= 45000UL)));
          const bool wantAcq1 =
              (reqRateMode == GNSS_RATE_AUTO && !satAcquiredOk &&
               S.runState == STATE_IDLE && !S.recce.active && !wantDrag25 &&
               !wantMovingDyn);

          if (S.runState == STATE_IDLE && S.speedKph < 2.0f &&
              s_gnssCfgDirty.exchange(false, std::memory_order_acq_rel)) {
            if (!curGnssAcq1Mode) {
              (void)configureUbloxM10Constellations(
                  80, curGnss18HzMode || curGnssDrag25Mode, VAL_LAYER_RAM);
            }
            (void)configureUbloxM10Sensitivity(
                curGnssDriveMode || curGnss18HzMode || curGnssDrag25Mode, 80,
                VAL_LAYER_RAM);
          }

          if (wantDrag25) {
            gnssStillSinceMs = 0;
            if ((!curGnssDrag25Mode ||
                 curGnssHighRateNavSat != wantHighRateNavSat) &&
                (nowMs - lastGnssModeSwitchMs) >= 250UL) {
              if (applyUbloxDrag25Mode(true, true, want18Hz, 80,
                                       wantHighRateNavSat)) {
                curGnssDrag25Mode = true;
                curGnssDriveMode = true;
                curGnss18HzMode = false;
                curGnssAcq1Mode = false;
                curGnssHighRateNavSat = wantHighRateNavSat;
                lastGnssModeSwitchMs = nowMs;
              }
            }
          } else if (curGnssDrag25Mode) {
            if ((nowMs - lastGnssModeSwitchMs) >= 250UL) {
              if (applyUbloxDrag25Mode(false, wantMovingDyn, want18Hz, 80,
                                       wantHighRateNavSat)) {
                curGnssDrag25Mode = false;
                curGnssDriveMode = wantMovingDyn;
                curGnss18HzMode = want18Hz;
                curGnssAcq1Mode = false;
                curGnssHighRateNavSat = want18Hz ? wantHighRateNavSat : true;
                lastGnssModeSwitchMs = nowMs;
              }
            }
          } else if (want18Hz) {
            gnssStillSinceMs = 0;
            if ((!curGnss18HzMode || !curGnssDriveMode || curGnssAcq1Mode ||
                 curGnssHighRateNavSat != wantHighRateNavSat) &&
                (nowMs - lastGnssModeSwitchMs) >= 250UL) {
              if (applyUbloxDualMode(true, true, 80, VAL_LAYER_RAM,
                                     wantHighRateNavSat)) {
                curGnssDriveMode = true;
                curGnss18HzMode = true;
                curGnssAcq1Mode = false;
                curGnssHighRateNavSat = wantHighRateNavSat;
                lastGnssModeSwitchMs = nowMs;
              }
            }
          } else if (reqRateMode == GNSS_RATE_10HZ) {
            if (wantMovingDyn) {
              gnssStillSinceMs = 0;
            } else if (gnssStillSinceMs == 0) {
              gnssStillSinceMs = nowMs;
            }
            const bool needRateExit = curGnssAcq1Mode || curGnss18HzMode;
            const bool needDynEnter = wantMovingDyn && !curGnssDriveMode;
            const bool needDynExit = !wantMovingDyn && curGnssDriveMode &&
                                     (S.speedKph <= 2.0f && imuDynG <= 0.10f) &&
                                     (nowMs - gnssStillSinceMs) >= 10000UL;
            if ((needRateExit || needDynEnter || needDynExit) &&
                (nowMs - lastGnssModeSwitchMs) >=
                    (needRateExit ? 250UL : 1000UL)) {
              const bool nextDyn =
                  needDynExit ? false : (needDynEnter || curGnssDriveMode);
              if (applyUbloxDualMode(nextDyn, false, 80)) {
                curGnssDriveMode = nextDyn;
                curGnss18HzMode = false;
                curGnssAcq1Mode = false;
                lastGnssModeSwitchMs = nowMs;
              }
            }
          } else if (wantAcq1) {
            gnssStillSinceMs = 0;
            if ((!curGnssAcq1Mode || curGnss18HzMode) &&
                (nowMs - lastGnssModeSwitchMs) >=
                    (curGnss18HzMode ? 250UL : 1000UL)) {
              if (curGnss18HzMode && !ubloxConstellationsMatchRam(false, 60)) {
                (void)configureUbloxM10Constellations(80, false, VAL_LAYER_RAM);
              }
              if (applyUbloxAcq1Mode(60, VAL_LAYER_RAM)) {
                curGnssAcq1Mode = true;
                curGnssDriveMode = false;
                curGnss18HzMode = false;
                curGnssDrag25Mode = false;
                lastGnssModeSwitchMs = nowMs;
              }
            }
          } else {
            // AUTO fixed/active -> always rock-solid 10 Hz 3-GNSS 1575.42 MHz
            if (wantMovingDyn) {
              gnssStillSinceMs = 0;
              if ((!curGnssDriveMode || curGnssAcq1Mode || curGnss18HzMode) &&
                  (nowMs - lastGnssModeSwitchMs) >=
                      ((curGnssAcq1Mode || curGnss18HzMode) ? 250UL : 1000UL)) {
                if (applyUbloxDualMode(true, false, 80)) {
                  curGnssDriveMode = true;
                  curGnss18HzMode = false;
                  curGnssAcq1Mode = false;
                  lastGnssModeSwitchMs = nowMs;
                }
              }
            } else if (curGnssAcq1Mode || curGnss18HzMode) {
              if ((nowMs - lastGnssModeSwitchMs) >= 250UL) {
                if (applyUbloxDualMode(false, false, 80)) {
                  curGnssAcq1Mode = false;
                  curGnss18HzMode = false;
                  curGnssDriveMode = false;
                  lastGnssModeSwitchMs = nowMs;
                }
              }
            } else if (S.speedKph <= 2.0f && imuDynG <= 0.10f) {
              if (gnssStillSinceMs == 0)
                gnssStillSinceMs = nowMs;
              if (curGnssDriveMode && (nowMs - gnssStillSinceMs) >= 10000UL &&
                  (nowMs - lastGnssModeSwitchMs) >= 2000UL) {
                if (applyUbloxDualMode(false, false, 60)) {
                  curGnssDriveMode = false;
                  lastGnssModeSwitchMs = nowMs;
                }
              }
            } else {
              gnssStillSinceMs = 0;
            }
          }
          localRaw.acq1HzMode = curGnssAcq1Mode;
          localRaw.drag25Mode = curGnssDrag25Mode;
          const bool timingActiveDbd = (S.runState == STATE_RUNNING ||
                                        S.runState == STATE_STAGING_COUNTDOWN);
          const bool manualDbdReq = !timingActiveDbd && s_gnssDbdDumpReq;
          const bool autoDbdDue =
              (!timingActiveDbd && S.littleFsOk && S.gpsFixOk &&
               S.satsUsed >= 8 && S.runState == STATE_IDLE && !S.recce.active &&
               S.speedKph < 2.0f &&
               (lastDbdSaveMs == 0 ||
                (S.satsUsed >= (uint8_t)(lastDbdSaveSats + 4U) &&
                 (nowMs - lastDbdSaveMs) >= 60000UL) ||
                (nowMs - lastDbdSaveMs) >= 900000UL));
          if (manualDbdReq ||
              (autoDbdDue &&
               (lastDbdTryMs == 0 || (nowMs - lastDbdTryMs) >= 60000UL))) {
            s_gnssDbdDumpReq = false;
            lastDbdTryMs = nowMs;
            if (ubloxReadNavigationDatabaseToLittleFs(2200)) {
              nowMs = millis();
              lastDbdSaveMs = nowMs;
              lastDbdSaveSats = S.satsUsed;
            } else {
              nowMs = millis();
            }
            if (lastAnyPvtMs > 0 && nowMs >= 1000UL &&
                (nowMs - lastAnyPvtMs) > 1000UL) {
              lastAnyPvtMs = nowMs - 1000UL;
            }
          }
        }
      } else if ((gnssBootInitPending && (nowMs - taskStartMs) >= 300UL) ||
                 (!S.demoSimOn && !gnssBootInitPending &&
                  (nowMs - lastGnssInitRetryMs) >=
                      (((nowMs - taskStartMs) < 12000UL)
                           ? 350UL
                           : (((nowMs - taskStartMs) < 25000UL) ? 1000UL
                                                                : 3000UL)))) {
        gnssBootInitPending = false;
        const uint32_t initStartMs = millis();
        const bool retryDrive = (S.gnssRateMode == GNSS_RATE_18HZ);
        uint32_t retryBaud = 115200UL;
        const bool initOk = initUbloxM10(retryDrive, retryBaud);
        nowMs = millis();
        lastGnssInitRetryMs = nowMs;
        // Wait up to 10.5s on cold boot before declaring GNSS ERR
        if (initOk || (nowMs - taskStartMs) >= 10500UL) {
          gnssProbeFinishedThisStep = true;
        }
        if (initOk) {
          Serial.printf("[GNSS] init OK baud=%lu dur=%lums\n",
                        (unsigned long)retryBaud,
                        (unsigned long)(nowMs - initStartMs));
          ubloxJustRecovered = true;
          ubloxRecoveredBaud = retryBaud;
          localRaw.uartBaud = retryBaud;
          curGnssDrag25Mode = false;
          curGnssDriveMode = retryDrive;
          curGnss18HzMode = retryDrive;
          curGnssHighRateNavSat = S.gpsDebugOpen;
          curGnssAcq1Mode = (S.gnssRateMode == GNSS_RATE_AUTO);
          localRaw.acq1HzMode = curGnssAcq1Mode;
          localRaw.drag25Mode = false;
          monRfBootAttempts = 0;
          lastGnssModeSwitchMs = nowMs;
          ubloxOnlineSinceMs = nowMs;
          lastAnyPvtMs = 0;
          firstFixMs = 0;
          lastDbdSaveMs = 0;
          lastDbdTryMs = 0;
          lastDbdSaveSats = 0;
          pvtHzWinStartMs = nowMs;
          pvtHzWinCount = 0;
          lastPvtCbSnap = s_ubxPvtCbCount.load(std::memory_order_relaxed);
        }
      }
    }

    if (S.demoSimOn) {
      refreshDemoTrackPolylineOffLock();
    }

    // 3. Fuse telemetry cleanly under xDataMutex
    s_sensorStage = 5;
    if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(4)) == pdTRUE) {
      if (gnssProbeFinishedThisStep) {
        S.gnssBootProbeDone = true;
      }
      if (ubloxJustRecovered) {
        S.ubloxOnline = true;
        S.gnssRaw.uartBaud = ubloxRecoveredBaud;
        S.gnssAcqTimeoutSec = 25.0f;
        S.hwWarnDismissedMask &= (uint8_t)(~0x02U);
      } else if (ubloxJustLost) {
        S.ubloxOnline = false;
        S.gpsFixOk = false;
        S.sats = 0;
        S.satsUsed = 0;
        S.satsTracked = 0;
        S.hdop = 9.99f;
        S.gnssRaw = localRaw;
        hasPrevGnss = false;
        resetDtNextPvt = true;
        hasPrevRawGnssEpoch = false;
        hasLiveGnssAnchor = false;
        hasFusedEpochPrevSec = false;
        hasPrevTickLiveGnss = false;
        hasPrevGnssSpd = false;
        if (S.powerPhase == PHASE_RUN) {
          AudioEngine::instance().enqueueTone(420, 110, 0.45f, 3, 45, true);
          showHudSevereAlert(S.uiLang == LANG_ES ? "FALLO DE GPS"
                                                 : "GPS FAILURE",
                             S.uiLang == LANG_ES ? "MÓDULO GNSS OFFLINE"
                                                 : "GNSS MODULE OFFLINE",
                             COLOR_RED, 2000UL, SEVERE_ICON_GNSS);
        }
      }
      S.gnssDriveMode = curGnssDriveMode;
      if (S.ubloxOnline && !S.demoSimOn) {
        localRaw.pvtHz = latestPvtHz;
        localRaw.navSatCount = localNavSatCount;
        localRaw.dopCount = localDopCount;
        localRaw.pdop = latestPdop;
        localRaw.vdop = latestVdop;
        localRaw.gdop = latestGdop;
        localRaw.tdop = latestTdop;
        uint32_t savedBaud =
            ubloxJustRecovered
                ? ubloxRecoveredBaud
                : (S.gnssRaw.uartBaud ? S.gnssRaw.uartBaud : 115200UL);
        const float savedTtff = S.gnssRaw.ttffSec;
        S.gnssRaw = localRaw;
        S.gnssRaw.uartBaud = savedBaud;
        S.gnssRaw.ttffSec = savedTtff;
      }
      float bestBefore = S.bestTimeSec[S.stageIdx];

      if (imuFaultTriggered) {
        S.imuOnline = false;
        S.hwWarnDismissedMask &= (uint8_t)(~0x01U);
        s_imuGravFilter = hud_pure::ImuGravityFilter();
        s_shortDr.reset();
        s_evImuFilter.reset();
        setEvDisplayLongGAtomic(0.0f);
        S.longG = 0.0f;
        S.latG = 0.0f;
        S.yawRateDps = 0.0f;
        S.drActive = false;
        S.drAgeSec = 0.0f;
        drAccumDt = 0.0f;
        hasDrEpochPrev = false;
        imuBadStreak = 0;
        imuStuckStreak = 0;
        imuHasPrevRaw = false;
        lastImuRetryMs = nowMs;
        Serial.printf("[IMU] runtime fault (%s) -> offline\n",
                      imuFaultReason ? imuFaultReason : "ERR");
      } else if (imuRecoveredThisTick) {
        if (s_imuCalSaved) {
          s_imuGravFilter.gyroBiasX = S.imuGyroBiasX;
          s_imuGravFilter.gyroBiasY = S.imuGyroBiasY;
          s_imuGravFilter.gyroBiasZ = S.imuGyroBiasZ;
          s_imuGravFilter.gMag = S.imuGravityMag;
          s_imuGravFilter.zSign = (S.imuZSign < 0.0f) ? -1.0f : 1.0f;
        }
        float recRot[9];
        portENTER_CRITICAL(&hudFastMux());
        memcpy(recRot, s_imuRotMatFast, sizeof(recRot));
        portEXIT_CRITICAL(&hudFastMux());
        float rAx = 0.0f, rAy = 0.0f, rAz = 1.0f;
        float rWx = 0.0f, rWy = 0.0f, rWz = 0.0f;
        hud_pure::applyImuRotMat(recRot, imuRecAx, imuRecAy, imuRecAz, rAx, rAy,
                                 rAz);
        hud_pure::applyImuRotMat(recRot, imuRecWx, imuRecWy, imuRecWz, rWx, rWy,
                                 rWz);
        s_imuGravFilter.resetFromRestingSample(rAx, rAy, rAz, rWx, rWy, rWz,
                                               !s_imuCalSaved);
        S.imuGravX = s_imuGravFilter.gx;
        S.imuGravY = s_imuGravFilter.gy;
        S.imuGravZ = s_imuGravFilter.gz;
        S.imuTiltDeg = s_imuGravFilter.tiltDeg;
        S.imuOnline = true;
        S.hwWarnDismissedMask &= (uint8_t)(~0x01U);
        Serial.printf("[IMU] runtime recovery OK (acc=0x%02X gyro=0x%02X)\n",
                      (unsigned)s_bmiAccelAddr, (unsigned)s_bmiGyroAddr);
      }

      if (pendingZeroImu) {
        if (S.imuOnline && bmi) {
          s_imuGravFilter.resetFromRestingSample(
              pendingZeroAx, pendingZeroAy, pendingZeroAz, pendingZeroWx,
              pendingZeroWy, pendingZeroWz, true);
          S.imuBiasX = s_imuGravFilter.gx;
          S.imuBiasY = s_imuGravFilter.gy;
          S.imuBiasZ = s_imuGravFilter.gz;
          S.imuGyroBiasX = s_imuGravFilter.gyroBiasX;
          S.imuGyroBiasY = s_imuGravFilter.gyroBiasY;
          S.imuGyroBiasZ = s_imuGravFilter.gyroBiasZ;
          S.imuGravityMag = s_imuGravFilter.gMag;
          S.imuZSign = s_imuGravFilter.zSign;
          S.imuGravX = s_imuGravFilter.gx;
          S.imuGravY = s_imuGravFilter.gy;
          S.imuGravZ = s_imuGravFilter.gz;
          S.imuTiltDeg = s_imuGravFilter.tiltDeg;
          s_imuCalSaved = true;
          s_saveSettingsReq = true;
        }
        S.longG = S.latG = S.peakG = S.peakLongG = S.peakLatG = S.peakAccelG =
            S.peakBrakeG = S.peakLatMaxG = 0.0f;
        s_evImuFilter.reset();
        setEvDisplayLongGAtomic(0.0f);
        portENTER_CRITICAL(&hudFastMux());
        s_imuYawEst.reset();
        portEXIT_CRITICAL(&hudFastMux());
        s_velFusion.reset(0.0f);
        s_shortDr.reset();
        s_poseFusion.resetYawSignCal(-1.0f);
        s_lastSavedYawDeg = 0.0f;
        s_lastSavedPoseYawSign = 0;
        hasPrevGnssSpd = false;
        S.imuMountYawDeg = 0.0f;
        S.imuYawLocked = false;
        S.drActive = false;
        S.drAgeSec = 0.0f;
        drAccumDt = 0.0f;
        hasDrEpochPrev = false;
        fusedStepAccumDt = 0.0f;
        hasFusedEpochPrev = false;
        S.fusedSpeedKph = 0.0f;
        resetImuRemountTiltState();
        s_zeroImuReq = false;
        pendingZeroImu = false;
      } else if (imuReadOk && !S.demoSimOn) {
        // Centripetal IMU lever-arm compensation to vehicle CG + 200Hz LPF
        float tgtLong = 0.0f, tgtLat = 0.0f;
        applyCarMountImuLeverArm(rawAx, rawAy, rawGz, tgtLong, tgtLat);
        // Dedicated bump-rejecting EV IMU power filter (vertical shock +
        // pitch/roll)
        const float gMagSafe = max(0.5f, s_imuGravFilter.gMag);
        const float vertDynG = fabsf(s_imuGravFilter.vertG);
        const float pitchRollRads = hypotf(rawWx - s_imuGravFilter.gyroBiasX,
                                           rawWy - s_imuGravFilter.gyroBiasY);
        s_evImuFilter.stepImu200Hz(tgtLong, vertDynG, pitchRollRads, S.speedKph,
                                   dt);
        setEvDisplayLongGAtomic(s_evImuFilter.outLongG,
                                s_evImuFilter.outLedLongG);
        if (S.speedKph < 2.0f) {
          if (fabsf(tgtLong) < 0.012f)
            tgtLong = 0.0f;
          if (fabsf(tgtLat) < 0.012f)
            tgtLat = 0.0f;
        }
        S.longG += (tgtLong - S.longG) * 0.25f;
        S.latG += (tgtLat - S.latG) * 0.25f;
        if (S.speedKph < 2.0f) {
          if (fabsf(S.longG) < 0.008f)
            S.longG = 0.0f;
          if (fabsf(S.latG) < 0.008f)
            S.latG = 0.0f;
        }
        S.yawRateDps = rawGz;
        S.imuGravX = s_imuGravFilter.gx;
        S.imuGravY = s_imuGravFilter.gy;
        S.imuGravZ = s_imuGravFilter.gz;
        S.imuTiltDeg = s_imuGravFilter.tiltDeg;
        S.imuGravityMag = s_imuGravFilter.gMag;
        S.imuZSign = s_imuGravFilter.zSign;
        S.imuGyroBiasX = s_imuGravFilter.gyroBiasX;
        S.imuGyroBiasY = s_imuGravFilter.gyroBiasY;
        S.imuGyroBiasZ = s_imuGravFilter.gyroBiasZ;
        // Remount tilt detection: compare live resting accel vector against
        // saved/boot baseline gravity whenever stationary & not rotating.
        updateImuRemountTiltCheck(
            s_imuCalStep, S.speedKph, rawWx, rawWy, rawWz,
            s_imuGravFilter.gyroBiasX, s_imuGravFilter.gyroBiasY,
            s_imuGravFilter.gyroBiasZ, rawAbsAx, rawAbsAy, rawAbsAz, S.imuBiasX,
            S.imuBiasY, S.imuBiasZ, gMagSafe, g_granularCfg.autoPopupsOn, dt);
        updatePeakGTelemetry();
        if (s_velFusion.initialized) {
          s_velFusion.predict(S.longG, dt, !S.drActive);
          if (!S.drActive) {
            const float instImuDynG = hypotf(S.longG, S.latG);
            s_velFusion.updateStationaryZupt(S.gpsFixOk ? prevGnssSpdKph : 0.0f,
                                             instImuDynG, S.yawRateDps, dt,
                                             S.longG);
          }
          S.fusedSpeedKph = s_velFusion.speedKph();
        }
        if (s_poseFusion.isCoastValid()) {
          const float predSpdMps =
              (S.obdOk && S.dataSource == SRC_OBD_GPS)
                  ? (S.speedKph / 3.6f)
                  : (s_velFusion.initialized ? s_velFusion.vMps
                                             : (S.speedKph / 3.6f));
          s_poseFusion.predict(predSpdMps, S.yawRateDps, dt, true, S.latG);
          S.fusedLat = s_poseFusion.fusedLat;
          S.fusedLon = s_poseFusion.fusedLon;
          S.fusedHeadingDeg = s_poseFusion.headingDeg;
          S.poseFusedOk = s_poseFusion.isCoastValid();
          if (s_poseFusion.yawSignLocked) {
            const int8_t curSgn =
                (s_poseFusion.yawSign >= 0.0f) ? (int8_t)1 : (int8_t)-1;
            if (curSgn != s_lastSavedPoseYawSign) {
              s_lastSavedPoseYawSign = curSgn;
              s_saveSettingsReq = true;
            }
          }
        }
      } else if (!S.demoSimOn && s_poseFusion.isCoastValid()) {
        const float predSpdMps =
            s_velFusion.initialized ? s_velFusion.vMps : (S.speedKph / 3.6f);
        s_poseFusion.predict(predSpdMps, 0.0f, dt, false, 0.0f);
        S.fusedLat = s_poseFusion.fusedLat;
        S.fusedLon = s_poseFusion.fusedLon;
        S.fusedHeadingDeg = s_poseFusion.headingDeg;
        S.poseFusedOk = s_poseFusion.isCoastValid();
      }

      const int64_t stepEspNowUs = esp_timer_get_time();
      double trackStepPrevLat = S.gpsLat;
      double trackStepPrevLon = S.gpsLon;
      bool trackStepHasPrev = hasPrevGnss;
      bool trackStepNewEpoch = false;
      float trackStepGnssDt = dt;
      double trackStepPrevEpochSec = 0.0;
      double trackStepCurEpochSec = 0.0;
      bool trackStepGnssTimeValid = false;
      bool pvtEpochJustUpdated = false;

      if (pendingGnss && !S.demoSimOn) {
        S.gnssPvtCount = localPvtCount;
        S.satsUsed = pendingSats;
        S.satsTracked = max(latestTrackedSats, pendingSats);
        S.sats = max(S.satsUsed, S.satsTracked);
        S.hdop = pendingHdop;
        S.gpsFixOk = hud_pure::evaluateGnssFixHysteresis(
            S.gpsFixOk, pendingGnssFixOk, localRaw.fixType, pendingSats,
            pendingHdop, localRaw.hAccM);
        if (pendingUtcValid) {
          S.utcValid = true;
          S.utcYear = pendingUtcYear;
          S.utcMonth = pendingUtcMonth;
          S.utcDay = pendingUtcDay;
          S.utcHour = pendingUtcHour;
          S.utcMin = pendingUtcMin;
          S.utcSec = pendingUtcSec;
          S.gpsUtcEpochMs = hud_pure::utcToEpochMs(
              pendingUtcYear, pendingUtcMonth, pendingUtcDay, pendingUtcHour,
              pendingUtcMin, pendingUtcSec, pendingUtcNano);
          if (S.gpsUtcEpochMs > 1704067200000LL &&
              (lastRtcSyncMs == 0 || (nowMs - lastRtcSyncMs) >= 60000UL)) {
            struct timeval tv = {};
            tv.tv_sec = (time_t)(S.gpsUtcEpochMs / 1000LL);
            tv.tv_usec = (suseconds_t)((S.gpsUtcEpochMs % 1000LL) * 1000LL);
            settimeofday(&tv, nullptr);
            lastRtcSyncMs = nowMs;
          }
          pendingUtcValid = false;
        }
        if (pendingGnssFixOk) {
          const double rawGnssLat = pendingLat;
          const double rawGnssLon = pendingLon;
          if (pendingSpdKph >= 4.0f && isfinite(pendingHead)) {
            mountLastHeadDeg =
                (s_poseFusion.isCoastValid() && pendingHdop > 2.2f)
                    ? s_poseFusion.headingDeg
                    : pendingHead;
            mountHasHead = true;
          }
          double carCenterLat = rawGnssLat;
          double carCenterLon = rawGnssLon;
          if (mountHasHead) {
            float mntRightM = 0.0f, mntFwdM = 0.0f;
            getCarMountOffsetsAtomic(mntRightM, mntFwdM);
            const float leverHeadDeg = s_poseFusion.isCoastValid()
                                           ? s_poseFusion.headingDeg
                                           : mountLastHeadDeg;
            applyCarMountGnssOffset(rawGnssLat, rawGnssLon, leverHeadDeg,
                                    mntRightM, mntFwdM, carCenterLat,
                                    carCenterLon);
          }
          if (hasPrevGnss) {
            trackStepPrevLat = prevGnssLat;
            trackStepPrevLon = prevGnssLon;
            trackStepHasPrev = true;
            trackStepNewEpoch = true;
            if (pendingGnssDtSec >= 0.01f && pendingGnssDtSec <= 0.50f) {
              trackStepGnssDt = pendingGnssDtSec;
            }
            if (hasPrevRawGnssEpoch && pendingGnssMonoValid &&
                pendingGnssMonoSec >= prevRawGnssEpochSec) {
              trackStepPrevEpochSec = prevRawGnssEpochSec;
              trackStepCurEpochSec = pendingGnssMonoSec;
              trackStepGnssTimeValid = S.gpsFixOk && !S.drActive;
            }
          } else if (hasDrEpochPrev) {
            trackStepPrevLat = drEpochPrevLat;
            trackStepPrevLon = drEpochPrevLon;
            trackStepHasPrev = true;
            trackStepNewEpoch = true;
            trackStepGnssDt = constrain(drAccumDt + dt, 0.01f, 0.50f);
          } else if (S.gpsLat != 0.0 || S.gpsLon != 0.0) {
            trackStepPrevLat = S.gpsLat;
            trackStepPrevLon = S.gpsLon;
            trackStepHasPrev = true;
            trackStepNewEpoch = true;
          }
          prevGnssLat = carCenterLat;
          prevGnssLon = carCenterLon;
          hasPrevGnss = true;
          prevRawGnssEpochSec = pendingGnssMonoSec;
          hasPrevRawGnssEpoch = pendingGnssMonoValid;
          lastGnssRxMs = pendingGnssMs;
          g_lastGnssRxMs = pendingGnssMs;
          S.gpsLat = carCenterLat;
          S.gpsLon = carCenterLon;
          S.gpsAltM = pendingAlt;
          S.gpsHeadingDeg = pendingHead;
          updateHillClimbTelemetry(S.gpsAltM, localRaw.velD, pendingSpdKph,
                                   S.distMeters, S.runState == STATE_RUNNING,
                                   S.gpsFixOk, false);
          // Feed raw antenna coordinates into static jitter diagnostics
          s_gnssJitter.pushPositionFix(rawGnssLat, rawGnssLon);
          S.gnssRaw.cep50M = s_gnssJitter.cep50M;
          S.gnssRaw.r95M = s_gnssJitter.r95M;
          if (S.gpsFixOk) {
            if (!S.demoSimOn && S.gnssRaw.ttffSec <= 0.0f) {
              S.gnssRaw.ttffSec = millis() * 0.001f;
            }
            if (!savedBootPosNvs) {
              savedBootPosNvs = true;
              if (hud_pure::isNullIslandCoord(s_lastGnssLat, s_lastGnssLon) ||
                  gpsDistApproxM(S.gpsLat, S.gpsLon, s_lastGnssLat,
                                 s_lastGnssLon) > 2000.0f) {
                s_lastGnssLat = S.gpsLat;
                s_lastGnssLon = S.gpsLon;
                s_lastGnssAlt = S.gpsAltM;
                s_saveSettingsReq = true;
              }
            }
            const float sAccMps = max(0.15f, localRaw.sAccKph / 3.6f);
            if (pendingHdop <= 4.5f && sAccMps <= 3.5f) {
              s_velFusion.updateGnss(pendingSpdKph / 3.6f, sAccMps);
            }
            S.fusedSpeedKph = s_velFusion.speedKph();
            if (hasPrevGnssSpd && imuReadOk && pendingHdop <= 2.4f &&
                pendingGnssDtSec >= 0.02f && pendingGnssDtSec <= 0.50f) {
              const float gnssAccelG =
                  ((pendingSpdKph - prevGnssSpdKph) / 3.6f) /
                  (9.80665f * pendingGnssDtSec);
              s_evImuFilter.updateGnssAccel(gnssAccelG, pendingSpdKph,
                                            pendingGnssDtSec);
              bool yawObsOk = false;
              float yawDegSnap = 0.0f;
              bool yawLockSnap = false;
              portENTER_CRITICAL(&hudFastMux());
              yawObsOk = s_imuYawEst.observeStraightAccel(
                  rawUnrotAx, rawUnrotAy, gnssAccelG, pendingSpdKph,
                  S.yawRateDps, pendingGnssDtSec);
              if (yawObsOk) {
                yawDegSnap = s_imuYawEst.yawDeg();
                yawLockSnap = s_imuYawEst.locked;
              }
              portEXIT_CRITICAL(&hudFastMux());
              if (yawObsOk) {
                S.imuMountYawDeg = yawDegSnap;
                S.imuYawLocked = yawLockSnap;
                if (fabsf(S.imuMountYawDeg - s_lastSavedYawDeg) >= 2.0f) {
                  s_lastSavedYawDeg = S.imuMountYawDeg;
                  s_saveSettingsReq = true;
                }
              }
            }
            prevGnssSpdKph = pendingSpdKph;
            hasPrevGnssSpd = true;
            const float gnssLagSec =
                (g_granularCfg.ekfGnssLagMs >= 50)
                    ? ((float)constrain((int)g_granularCfg.ekfGnssLagMs, 50,
                                        200) *
                       0.001f)
                    : (curGnssDrag25Mode ? 0.055f
                                         : (curGnss18HzMode ? 0.068f : 0.092f));
            s_poseFusion.updateGnss(carCenterLat, carCenterLon, pendingHead,
                                    S.fusedSpeedKph / 3.6f, localRaw.hAccM,
                                    gnssLagSec, pendingHdop);
            S.fusedLat = s_poseFusion.fusedLat;
            S.fusedLon = s_poseFusion.fusedLon;
            S.fusedHeadingDeg = s_poseFusion.headingDeg;
            S.poseFusedOk = s_poseFusion.isCoastValid();
            if (pendingGnssMonoValid) {
              const double effPoseLag =
                  (S.poseFusedOk && (S.fusedSpeedKph / 3.6f) >= 2.5f)
                      ? (double)constrain(gnssLagSec, 0.0f, 0.25f)
                      : 0.0;
              lastLiveGnssAnchorSec = pendingGnssMonoSec + effPoseLag;
              lastLiveGnssAnchorEspUs = stepEspNowUs;
              hasLiveGnssAnchor = true;
              pvtEpochJustUpdated = true;
            }
            s_shortDr.syncFromGnss(
                s_poseFusion.initialized ? s_poseFusion.fusedLat : carCenterLat,
                s_poseFusion.initialized ? s_poseFusion.fusedLon : carCenterLon,
                s_poseFusion.initialized ? s_poseFusion.headingDeg
                                         : pendingHead);
            S.drActive = false;
            S.drAgeSec = 0.0f;
            drAccumDt = 0.0f;
            hasDrEpochPrev = false;
            if (!S.obdOk || S.dataSource == SRC_GPS_ONLY) {
              S.speedKph = S.fusedSpeedKph;
              if (S.speedKph > S.topSpeedKph)
                S.topSpeedKph = S.speedKph;
            }
            if (!announcedFirstFix) {
              announcedFirstFix = true;
              AudioEngine::instance().enqueueTone(1760, 50, 0.28f, 2, 40,
                                                  false);
              showHudToast(S.uiLang == LANG_ES ? "FIX 3D GNSS OK"
                                               : "3D GNSS LOCKED",
                           hudCol(COLOR_EMERALD), 1300);
              if (S.runState == STATE_IDLE && S.stageIdx == 0) {
                float nearDistKm = 0.0f;
                char nearName[24] = "";
                int16_t nearIdx =
                    TrackSessionManager::instance().findNearestTrackIndex(
                        S.gpsLat, S.gpsLon, 2.0f, nearDistKm, nearName,
                        sizeof(nearName));
                if (nearIdx >= 0) {
                  TrackSessionManager::instance().requestSelectTrackByIndex(
                      (uint8_t)nearIdx);
                  char trkMsg[44];
                  snprintf(trkMsg, sizeof(trkMsg),
                           S.uiLang == LANG_ES ? "PISTA: %s" : "TRACK: %s",
                           nearName);
                  showHudToast(trkMsg, hudCol(PAL_GREEN), 3000);
                }
              }
            }
          } else {
            // Transient high-HDOP spike (>5.0): arm post-spike track-limit
            // cooldown while keeping s_poseFusion & s_velFusion coasting
            // uninterrupted at 200 Hz!
            s_poseFusion.noteDegradedGnss(pendingHdop, localRaw.hAccM);
            hasPrevGnssSpd = false;
          }
        } else {
          hasPrevGnssSpd = false;
        }
        pendingGnss = false;
      } else if (!S.demoSimOn && S.gpsFixOk && (nowMs - lastGnssRxMs) > 1500) {
        // Stale GNSS guard: drop live fix, allow unified 200 Hz pose fusion /
        // ShortDeadReckoner to bridge <= 5.0s
        S.gpsFixOk = false;
        S.satsUsed = 0;
        S.sats = S.satsTracked;
        hasPrevGnss = false;
        resetDtNextPvt = true;
        hasPrevRawGnssEpoch = false;
        hasLiveGnssAnchor = false;
        hasFusedEpochPrevSec = false;
        hasPrevTickLiveGnss = false;
        hasPrevGnssSpd = false;
        S.hdop = 9.99f;
        if (S.powerPhase == PHASE_RUN &&
            (S.runState == STATE_RUNNING || S.recce.active) &&
            !(hudResolveStage(S).type != TYPE_DRAG &&
              s_poseFusion.isCoastValid() &&
              (S.obdOk || (S.imuOnline && s_velFusion.initialized)))) {
          AudioEngine::instance().enqueueTone(460, 100, 0.42f, 2, 45, true);
          showHudSevereAlert(S.uiLang == LANG_ES ? "SEÑAL GPS PERDIDA"
                                                 : "GPS SIGNAL LOST",
                             S.uiLang == LANG_ES ? "SIN FIX DURANTE TRAMO"
                                                 : "NO 3D FIX DURING RUN",
                             COLOR_RED, 2000UL, SEVERE_ICON_GNSS);
        }
      } else if (!S.demoSimOn && S.ubloxOnline) {
        S.gnssPvtCount = localPvtCount;
        S.satsTracked = max(latestTrackedSats, S.satsUsed);
        S.sats = max(S.satsUsed, S.satsTracked);
      }

      if (!S.demoSimOn && S.gpsFixOk) {
        drAccumDt = 0.0f;
        hasDrEpochPrev = false;
        if (s_velFusion.initialized &&
            (!S.obdOk || S.dataSource == SRC_GPS_ONLY)) {
          S.speedKph = S.fusedSpeedKph;
          if (S.speedKph > S.topSpeedKph)
            S.topSpeedKph = S.speedKph;
        }
      } else if (!S.demoSimOn && !S.gpsFixOk) {
        const StageDef drSt = hudResolveStage(S);
        const bool canCoastPose =
            (drSt.type != TYPE_DRAG) && s_poseFusion.isCoastValid() &&
            (S.obdOk || (S.imuOnline && s_velFusion.initialized));
        if (canCoastPose) {
          // Unified 200 Hz s_poseFusion already propagated S.fusedLat/Lon on
          // this tick in BOTH STATE_RUNNING and STATE_IDLE (never wiping pose
          // or speed on transient HDOP>5 spikes right before S/F!).
          const float coastSpdMps = (S.obdOk && S.dataSource == SRC_OBD_GPS)
                                        ? (S.speedKph / 3.6f)
                                        : s_velFusion.vMps;
          S.gpsLat = s_poseFusion.fusedLat;
          S.gpsLon = s_poseFusion.fusedLon;
          S.gpsHeadingDeg = s_poseFusion.headingDeg;
          S.poseFusedOk = true;
          const bool runDrMode =
              (S.runState == STATE_RUNNING || S.recce.active);
          S.drActive = runDrMode;
          S.drAgeSec = runDrMode ? s_poseFusion.coastingSec : 0.0f;
          s_shortDr.drLat = S.fusedLat;
          s_shortDr.drLon = S.fusedLon;
          s_shortDr.drHeadingDeg = S.fusedHeadingDeg;
          s_shortDr.outageSec = s_poseFusion.coastingSec;
          s_shortDr.active = runDrMode;
          if (!S.obdOk || S.dataSource == SRC_GPS_ONLY) {
            S.speedKph = coastSpdMps * 3.6f;
          }
        } else {
          if (S.drActive && S.powerPhase == PHASE_RUN) {
            AudioEngine::instance().enqueueTone(460, 100, 0.42f, 2, 45, true);
            showHudSevereAlert(S.uiLang == LANG_ES ? "SEÑAL GPS PERDIDA"
                                                   : "GPS SIGNAL LOST",
                               S.uiLang == LANG_ES ? "DEAD RECKONING AGOTADO"
                                                   : "DEAD RECKONING EXPIRED",
                               COLOR_RED, 2000UL, SEVERE_ICON_GNSS);
          }
          S.drActive = false;
          S.drAgeSec = 0.0f;
          drAccumDt = 0.0f;
          hasDrEpochPrev = false;
          fusedStepAccumDt = 0.0f;
          hasFusedEpochPrev = false;
          s_shortDr.reset();
          s_poseFusion.reset();
          S.poseFusedOk = false;
          s_velFusion.reset(0.0f);
          S.fusedSpeedKph = 0.0f;
          hasPrevGnssSpd = false;
          if (!S.obdOk || S.dataSource == SRC_GPS_ONLY) {
            S.speedKph = 0.0f;
          }
        }
      }

      // Emit continuous 20 Hz (50 ms) 200 Hz-fused trajectory chords to
      // TrackProEngine whenever pose fusion is valid so S/F, Pit-Out, Sector
      // gates, and spatial delta track the curved IMU+GNSS arc smoothly even
      // across HDOP=6 multipath bursts.
      const bool liveGnssTimingNow =
          !S.demoSimOn && S.gpsFixOk && !S.drActive && hasLiveGnssAnchor &&
          (stepEspNowUs >= lastLiveGnssAnchorEspUs) &&
          ((stepEspNowUs - lastLiveGnssAnchorEspUs) <= 500000LL);
      double curLiveGnssSec = 0.0;
      if (liveGnssTimingNow) {
        curLiveGnssSec =
            pvtEpochJustUpdated
                ? lastLiveGnssAnchorSec
                : (lastLiveGnssAnchorSec +
                   (double)(stepEspNowUs - lastLiveGnssAnchorEspUs) * 1e-6);
        if (hasPrevTickLiveGnss && curLiveGnssSec < prevTickLiveGnssSec) {
          curLiveGnssSec = prevTickLiveGnssSec;
        }
      }
      double trackStepCurLat = S.gpsLat;
      double trackStepCurLon = S.gpsLon;
      if (!S.demoSimOn && S.poseFusedOk &&
          !hud_pure::isNullIslandCoord(S.fusedLat, S.fusedLon)) {
        trackStepCurLat = S.fusedLat;
        trackStepCurLon = S.fusedLon;
        if (!hasFusedEpochPrev) {
          fusedEpochPrevLat = S.fusedLat;
          fusedEpochPrevLon = S.fusedLon;
          fusedEpochPrevSec = curLiveGnssSec;
          hasFusedEpochPrevSec = liveGnssTimingNow;
          hasFusedEpochPrev = true;
          fusedStepAccumDt = 0.0f;
          trackStepPrevLat = S.fusedLat;
          trackStepPrevLon = S.fusedLon;
          trackStepHasPrev = false;
          trackStepNewEpoch = false;
          trackStepGnssTimeValid = false;
        } else {
          fusedStepAccumDt += dt;
          if (fusedStepAccumDt >= 0.050f || trackStepNewEpoch) {
            trackStepPrevLat = fusedEpochPrevLat;
            trackStepPrevLon = fusedEpochPrevLon;
            trackStepHasPrev = true;
            trackStepNewEpoch = true;
            if (liveGnssTimingNow && hasFusedEpochPrevSec) {
              const double safeCurSec = (curLiveGnssSec >= fusedEpochPrevSec)
                                            ? curLiveGnssSec
                                            : fusedEpochPrevSec;
              trackStepPrevEpochSec = fusedEpochPrevSec;
              trackStepCurEpochSec = safeCurSec;
              trackStepGnssTimeValid = true;
              const double chordDt = safeCurSec - fusedEpochPrevSec;
              trackStepGnssDt = (chordDt >= 0.01 && chordDt <= 0.50)
                                    ? (float)chordDt
                                    : constrain(fusedStepAccumDt, 0.01f, 0.50f);
              fusedEpochPrevSec = safeCurSec;
              hasFusedEpochPrevSec = true;
            } else {
              trackStepGnssTimeValid = false;
              trackStepGnssDt = constrain(fusedStepAccumDt, 0.01f, 0.50f);
              fusedEpochPrevSec = curLiveGnssSec;
              hasFusedEpochPrevSec = liveGnssTimingNow;
            }
            fusedEpochPrevLat = S.fusedLat;
            fusedEpochPrevLon = S.fusedLon;
            fusedStepAccumDt = 0.0f;
          } else {
            trackStepPrevLat = fusedEpochPrevLat;
            trackStepPrevLon = fusedEpochPrevLon;
            trackStepHasPrev = true;
            trackStepNewEpoch = false;
            if (liveGnssTimingNow && hasPrevTickLiveGnss) {
              trackStepPrevEpochSec = prevTickLiveGnssSec;
              trackStepCurEpochSec = curLiveGnssSec;
              trackStepGnssTimeValid = true;
            } else {
              trackStepGnssTimeValid = false;
            }
          }
        }
      } else {
        hasFusedEpochPrev = false;
        hasFusedEpochPrevSec = false;
        fusedStepAccumDt = 0.0f;
        if (!trackStepNewEpoch && liveGnssTimingNow && hasPrevTickLiveGnss) {
          trackStepPrevEpochSec = prevTickLiveGnssSec;
          trackStepCurEpochSec = curLiveGnssSec;
          trackStepGnssTimeValid = true;
        }
      }
      if (liveGnssTimingNow) {
        prevTickLiveGnssSec = curLiveGnssSec;
        hasPrevTickLiveGnss = true;
      } else {
        hasPrevTickLiveGnss = false;
      }

      // 1 Hz Far-From-Track proximity & HDOP/hAcc trend tracking
      if (++dataDiv1Hz >= 200) {
        dataDiv1Hz = 0;
        if (!S.demoSimOn && S.ubloxOnline) {
          s_gnssJitter.pushHdopSample1Hz(S.hdop, localRaw.hAccM);
        }
        bool curFar = false;
        float curDistKm = 0.0f;
        char curKey[24] = "";
        const StageDef curSt = hudResolveStage(S);
        if (S.demoSimOn) {
          // Demo sim stays virtual/on-site; never raise FAR FROM TRACK banner
        } else if (curSt.type == TYPE_TRACK) {
          TrackGateSpec trk = TrackSessionManager::instance().getActiveTrack();
          snprintf(curKey, sizeof(curKey), "T:%s", trk.id);
          if ((S.gpsFixOk || S.demoSimOn) && trk.sf.valid &&
              !hud_pure::isNullIslandCoord(S.gpsLat, S.gpsLon)) {
            double midLat = 0.5 * (trk.sf.latA + trk.sf.latB);
            double midLon = 0.5 * (trk.sf.lonA + trk.sf.lonB);
            if (!hud_pure::isNullIslandCoord(midLat, midLon)) {
              float dM = hudGpsDistMeters(S.gpsLat, S.gpsLon, midLat, midLon);
              float threshM = max(5000.0f, trk.lengthKm * 1500.0f);
              curDistKm = dM / 1000.0f;
              curFar = (dM > threshM);
            }
          }
        } else if (curSt.type == TYPE_RALLY) {
          const uint8_t sIdx = min((int)S.stageIdx, (int)STAGE_COUNT - 1);
          snprintf(curKey, sizeof(curKey), "R:%u:%s", (unsigned)sIdx,
                   curSt.name ? curSt.name : "");
          if ((S.gpsFixOk || S.demoSimOn) &&
              !hud_pure::isNullIslandCoord(S.gpsLat, S.gpsLon)) {
            double refLat = 0.0, refLon = 0.0;
            bool hasRef = false;
            if (S.customGateValid[sIdx] &&
                !hud_pure::isNullIslandCoord(S.customLat[sIdx],
                                             S.customLon[sIdx])) {
              refLat = S.customLat[sIdx];
              refLon = S.customLon[sIdx];
              hasRef = true;
            } else if (!hud_pure::isNullIslandCoord((double)curSt.lat0,
                                                    (double)curSt.lon0)) {
              refLat = (double)curSt.lat0;
              refLon = (double)curSt.lon0;
              hasRef = true;
            }
            if (hasRef) {
              float dM = hudGpsDistMeters(S.gpsLat, S.gpsLon, refLat, refLon);
              float threshM = max(5000.0f, curSt.lengthKm * 1500.0f);
              curDistKm = dM / 1000.0f;
              curFar = (dM > threshM);
            }
          }
        }
        if (strncmp(S.farFromTrackTrackKey, curKey,
                    sizeof(S.farFromTrackTrackKey)) != 0) {
          strlcpy(S.farFromTrackTrackKey, curKey,
                  sizeof(S.farFromTrackTrackKey));
          S.farFromTrackDismissed = false;
          S.farFromTrackWarn = false;
        }
        const bool risingFar = (curFar && !S.farFromTrackWarn);
        S.farFromTrackWarn = curFar;
        S.distToTrackKm = curDistKm;
        if (!curFar) {
          S.farFromTrackDismissed = false;
        } else if (risingFar && !S.farFromTrackDismissed &&
                   S.powerPhase == PHASE_RUN) {
          char tMsg[48];
          if (curDistKm >= 100.0f) {
            snprintf(tMsg, sizeof(tMsg),
                     S.uiLang == LANG_ES ? "LEJOS DEL TRAZADO (%.0f KM)"
                                         : "FAR FROM TRACK (%.0f KM)",
                     (double)curDistKm);
          } else {
            snprintf(tMsg, sizeof(tMsg),
                     S.uiLang == LANG_ES ? "LEJOS DEL TRAZADO (%.1f KM)"
                                         : "FAR FROM TRACK (%.1f KM)",
                     (double)curDistKm);
          }
          showHudToast(tMsg, COLOR_AMBER, 2400);
        }

        // Auto-Detect Nearby Circuit on Arrival (when stationary with GNSS lock
        // and either on FREE TRACK or far from the currently selected track)
        if (curSt.type == TYPE_TRACK && S.gpsFixOk && !S.demoSimOn &&
            S.speedKph < 8.0f &&
            !hud_pure::isNullIslandCoord(S.gpsLat, S.gpsLon)) {
          const TrackGateSpec actTrkNow =
              TrackSessionManager::instance().getActiveTrack();
          const bool needNearScan =
              (!actTrkNow.sf.valid || strcmp(actTrkNow.id, "FREE") == 0 ||
               curFar);
          if (needNearScan) {
            float nearKm = 999.0f;
            char nearName[24] = "";
            char nearId[20] = "";
            const int16_t nearIdx =
                TrackSessionManager::instance().findNearestTrackIndex(
                    S.gpsLat, S.gpsLon, 3.0f, nearKm, nearName,
                    sizeof(nearName), nearId, sizeof(nearId), true);
            if (nearIdx >= 0 && nearId[0] &&
                strcmp(nearId, S.autoDetectDismissedId) != 0) {
              S.autoDetectTrackReady = true;
              strlcpy(S.autoDetectTrackId, nearId, sizeof(S.autoDetectTrackId));
              strlcpy(S.autoDetectTrackName, nearName,
                      sizeof(S.autoDetectTrackName));
              S.autoDetectTrackDistKm = nearKm;
            } else {
              S.autoDetectTrackReady = false;
            }
          } else {
            S.autoDetectTrackReady = false;
          }
        } else if (S.speedKph >= 12.0f || curSt.type != TYPE_TRACK) {
          S.autoDetectTrackReady = false;
        }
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

      // ~2Hz Circuit Track Map GPS Breadcrumb Trail (View 2 in TYPE_TRACK)
      static uint8_t s_mapTrailDiv = 0;
      if (++s_mapTrailDiv >= 100) {
        s_mapTrailDiv = 0;
        if (hudResolveStage(S).type == TYPE_TRACK &&
            (S.gpsFixOk || S.demoSimOn) && S.speedKph > 3.0f &&
            !hud_pure::isNullIslandCoord(S.gpsLat, S.gpsLon)) {
          TrackGateSpec trk = TrackSessionManager::instance().getActiveTrack();
          double rLat =
              trk.sf.valid ? 0.5 * (trk.sf.latA + trk.sf.latB)
                           : (S.customGateValid[0] ? S.customLat[0] : S.gpsLat);
          double rLon =
              trk.sf.valid ? 0.5 * (trk.sf.lonA + trk.sf.lonB)
                           : (S.customGateValid[0] ? S.customLon[0] : S.gpsLon);
          const double trailLat =
              (!S.demoSimOn && S.poseFusedOk) ? S.fusedLat : S.gpsLat;
          const double trailLon =
              (!S.demoSimOn && S.poseFusedOk) ? S.fusedLon : S.gpsLon;
          if (hud_pure::isNullIslandCoord(rLat, rLon) ||
              hudGpsDistMeters(trailLat, trailLon, rLat, rLon) <= 15000.0f) {
            appendTrackTrailSample(trk.id, trailLat, trailLon, S.speedKph, rLat,
                                   rLon);
          }
        }
      }

      // Test & Hazard timers + EV power/chassis aid updates
      if (S.ledTestTimerSec > 0.0f)
        S.ledTestTimerSec = max(0.0f, S.ledTestTimerSec - dt);
      if (S.thermalStressSec > 0.0f)
        S.thermalStressSec = max(0.0f, S.thermalStressSec - dt);
      if (S.ledPreviewTimerSec > 0.0f)
        S.ledPreviewTimerSec = max(0.0f, S.ledPreviewTimerSec - dt);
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
      DragTimer::instance().tickRedFoulFlash(nowMs);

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
        bool canKwFresh =
            (S.evTelemetrySource == EV_SRC_OBD_HV_CAN) && isObdActiveState(S) &&
            ((S.sensorValidMask & VALID_EV_BMS) != 0) &&
            (S.evCanPowerRxMs != 0) && ((nowMs - S.evCanPowerRxMs) < 1200UL);
        computeEvPowerAndBraking(S.longG, S.speedKph, canKwFresh, dt);
      }
      updateChassisAidStates(nowMs);

      // PMIC SoC, ETE/TTC, Low-Battery & Car-Ignition Auto-Sleep @ ~10Hz
      if (pmicSampleOk) {
        const float dt10 = 0.1f;
        S.battPresent = pmicBattPresCache;
        S.vbusPresent = pmicVbus;
        S.maxChgOverride = (s_maxChgOverrideVol && pmicVbus);
        if (!pmicBattPresCache && pmicVbus) {
          S.battV = 0.0f;
          S.battRawPinV = 0.0f;
          S.chgStatus = 0;
          S.isCharging = false;
          S.actualChgMa = 0;
          S.chargeLimitMa = 0;
        } else {
          if (pmicBattV > 2.50f) {
            if (S.battRawPinV < 2.50f) {
              S.battRawPinV = pmicBattV;
            } else {
              S.battRawPinV = S.battRawPinV * 0.75f + pmicBattV * 0.25f;
            }
            float estCellV = pmicBattV;
            if (pmicVbus && (pmicChgStatus == 1 || pmicChgStatus == 2)) {
              float irDropV =
                  min(0.224f, ((float)pmicActualChgMa / 1000.0f) * VTC6_IR_OHM);
              estCellV = constrain(pmicBattV - irDropV, 2.50f, 4.22f);
            } else if (pmicVbus && pmicChgStatus == 3) {
              estCellV = min(4.20f, pmicBattV);
            } else if (!pmicVbus) {
              estCellV = constrain(pmicBattV + (estLoadMaFlt / 1000.0f) *
                                                   VTC6_EXT_PATH_OHM,
                                   2.50f, 4.20f);
            }
            if (S.battV < 2.50f) {
              S.battV = estCellV;
            } else {
              S.battV = S.battV * 0.75f + estCellV * 0.25f;
            }
          }
          S.chgStatus = S.chargeDisabled ? 0 : pmicChgStatus;
          S.isCharging = (!S.chargeDisabled && pmicVbus &&
                          (pmicChgStatus == 1 || pmicChgStatus == 2));
          S.actualChgMa = S.chargeDisabled ? 0 : pmicActualChgMa;
          S.chargeLimitMa = S.chargeDisabled ? 0 : lastAppliedChgMa;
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
          S.pmicLiveFault = (critMask != 0);
          if (critMask != 0 && critMask != lastPmicFaultEdge) {
            S.pmicFaultCount++;
            S.lastPmicFaultMask = pmicFaultReg;
            s_saveFaultsReq = true;
          }
          lastPmicFaultEdge = critMask;
        }

        // Hybrid VTC6 Coulomb + Relaxed OCV/IR estimator (zero IR-rise jump on
        // USB plug-in or SY6970 mode changes)
        static bool s_lastSocVbus = false;
        static uint8_t s_lastSocChgStatus = 0;
        static bool s_socVbusInit = false;
        static float s_vbusRelaxSec = 0.0f;
        if (!s_socVbusInit) {
          s_lastSocVbus = pmicVbus;
          s_lastSocChgStatus = pmicChgStatus;
          s_socVbusInit = true;
        } else {
          if (pmicVbus != s_lastSocVbus) {
            s_lastSocVbus = pmicVbus;
            s_vbusRelaxSec = 60.0f; // Hold off OCV drift nudging while cell
                                    // voltage relaxes after VBUS plug/unplug
          }
          if (pmicChgStatus != s_lastSocChgStatus) {
            s_lastSocChgStatus = pmicChgStatus;
            s_vbusRelaxSec = max(s_vbusRelaxSec, 30.0f);
          }
        }
        if (s_vbusRelaxSec > 0.0f) {
          s_vbusRelaxSec = max(0.0f, s_vbusRelaxSec - dt10);
        }

        float rem = S.battRemMah;
        if (!pmicVbus) {
          float dispMa =
              105.0f + 155.0f * ((float)constrain(S.scrBrightPct, (uint8_t)5,
                                                  (uint8_t)100) /
                                 100.0f);
          float ledScale = (float)min((uint8_t)100, S.ledBrightPct) / 100.0f;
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
          if (pmicBattV > 2.50f && s_vbusRelaxSec <= 0.0f) {
            float ocvEst = pmicBattV + (estLoadMaFlt / 1000.0f) * VTC6_IR_OHM;
            float ocvMah = (ocvToVtc6Soc(ocvEst) / 100.0f) * VTC6_CAP_MAH;
            // Monotonic while discharging for small load jitter, but allow
            // recovery if coulomb estimate drifted >6% below true cell voltage.
            if (ocvMah < rem) {
              float gain = (pmicBattV < 3.45f) ? 0.025f : 0.004f;
              rem += (ocvMah - rem) * gain;
            } else if (ocvMah > rem + 0.06f * VTC6_CAP_MAH) {
              rem += (ocvMah - rem) * 0.020f;
            }
          }
          S.battRemMah = constrain(rem, 0.0f, VTC6_CAP_MAH);
          float usableMah = max(0.0f, S.battRemMah - (0.03f * VTC6_CAP_MAH));
          S.battEteMin = (uint16_t)constrain(
              (int)roundf((usableMah / max(150.0f, estLoadMaFlt)) * 60.0f), 0,
              999);
          S.battTtcMin = 0;
        } else if (pmicChgStatus == 1 || pmicChgStatus == 2) {
          // Hardware coulomb integration during active charging + guarded OCV
          // upward recovery (rate-limited so IR step never spikes SoC)
          // convergence (rate-limited so IR step never spikes SoC, while also
          // recovering downward if SoC was previously stuck high during CC)
          float chgMa = (float)pmicActualChgMa;
          S.battCurrMa = chgMa;
          rem += (chgMa * 0.92f) * (dt10 / 3600.0f);
          bool allowDownwardRecovery = false;
          if (pmicBattV > 2.50f && s_vbusRelaxSec <= 0.0f && chgMa >= 80.0f) {
            float ocvChg =
                max(2.80f, pmicBattV - (chgMa / 1000.0f) * VTC6_IR_OHM);
            float ocvMah = (ocvToVtc6Soc(ocvChg) / 100.0f) * VTC6_CAP_MAH;
            if (ocvMah > rem + 0.12f * VTC6_CAP_MAH) {
              float nudge = min(0.5f, (ocvMah - rem) * 0.0015f);
              rem += nudge;
            } else if (chgMa >= 300.0f && ocvMah < rem - 0.12f * VTC6_CAP_MAH) {
              allowDownwardRecovery = true;
              float nudge = min(0.25f, (rem - ocvMah) * 0.0015f);
              rem -= nudge;
            }
          }
          // Monotonic during normal charging + cap at 99% during CC/CV taper
          // until SY6970 reports Charge Done (chgStatus == 3)
          if (!allowDownwardRecovery) {
            rem = max(rem, S.battRemMah);
          }
          S.battRemMah = constrain(rem, 0.0f, VTC6_CAP_MAH * 0.99f);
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
          if (s_vbusRelaxSec <= 0.0f) {
            if (pmicBattV >= 4.18f) {
              float nudge = min(0.5f, (VTC6_CAP_MAH - rem) * 0.002f);
              rem += nudge;
            } else if (pmicBattV > 2.50f) {
              float ocvMah = (ocvToVtc6Soc(pmicBattV) / 100.0f) * VTC6_CAP_MAH;
              float nudge = constrain((ocvMah - rem) * 0.002f, -0.5f, 0.5f);
              rem += nudge;
            }
          }
          S.battRemMah = constrain(rem, 0.0f, VTC6_CAP_MAH);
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

        // USB-C plug/unplug edge: always persist battery NVS & drive 3-second
        // charging indicator (compact banner when screen ON, LED gauge when OFF)
        bool vbusDropped = (prevVbus && !pmicVbus);
        bool vbusReconnected = (!prevVbus && pmicVbus);
        prevVbus = pmicVbus;
        if (vbusDropped || vbusReconnected) {
          s_saveBattNvsReq = true;
          lastBattSaveMs = nowMs;
          lastSavedMah = S.battRemMah;
          hud_pure::ChargePopupState chgSt = hudGetChargePopupSnap();
          hud_pure::onChargeVbusEdge(chgSt, vbusReconnected, vbusDropped,
                                     !S.chargeDisabled, nowMs,
                                     CHARGE_INDICATOR_MS, S.screenTimedOut);
          hudSetChargePopupSnap(chgSt);
        }

#if HUD_TESTING_DISABLE_ERRORS
        (void)lowBattCritSec;
        S.lowBattStage = 0;
        S.ignSleepActive = false;
#else
        // Multi-stage low-battery warning, auto-dim, and cutoff sleep
        if (pmicVbus) {
          lowBattCritSec = 0.0f;
          if (S.battPct > 22)
            S.lowBattStage = 0;
          if (S.lowBattAutoDimmed && S.battPct >= 15) {
            S.scrBrightPct = S.savedScrBrightPct;
            S.lowBattAutoDimmed = false;
            showHudToast(S.uiLang == LANG_ES ? "CARGADO >=15% · BRILLO OK"
                                             : "CHARGED >=15% · BRT RESTORED",
                         COLOR_EMERALD, 1200);
          }
        } else if (S.battV > 2.50f) {
          if (S.battV <= 3.12f || (pmicBattV > 2.50f && pmicBattV <= 3.00f) ||
              S.battPct <= 3) {
            lowBattCritSec += dt10;
            if (lowBattCritSec >= 5.0f && S.lowBattStage < 3) {
              S.lowBattStage = 3;
              showHudToast(S.uiLang == LANG_ES ? "BAT AGOTADA · REPOSO"
                                               : "BATT EMPTY · SLEEP",
                           COLOR_RED, 1500);
              s_sleepRequested = true;
            }
          } else {
            lowBattCritSec = 0.0f;
            if (S.battPct <= 10) {
              if (!S.lowBattAutoDimmed) {
                S.savedScrBrightPct = S.scrBrightPct;
                S.scrBrightPct = min<uint8_t>(S.scrBrightPct, 35U);
                S.lowBattAutoDimmed = true;
                S.lowBattStage = 2;
                AudioEngine::instance().enqueueTone(620, 110, 0.40f, 2, 70,
                                                    false);
                showHudSevereAlert(S.uiLang == LANG_ES ? "BATERÍA CRÍTICA"
                                                       : "CRITICAL BATTERY",
                                   S.uiLang == LANG_ES
                                       ? "<=10% · BRILLO ATENUADO"
                                       : "<=10% · SCREEN DIMMED",
                                   COLOR_RED, 2000UL, SEVERE_ICON_BATT);
              }
            } else if (S.battPct >= 15 && S.lowBattAutoDimmed) {
              S.scrBrightPct = S.savedScrBrightPct;
              S.lowBattAutoDimmed = false;
              if (S.battPct >= 25)
                S.lowBattStage = 0;
              showHudToast(S.uiLang == LANG_ES ? "BAT >=15% · BRILLO OK"
                                               : "BATT >=15% · BRT RESTORED",
                           COLOR_EMERALD, 1400);
            } else if (S.battPct <= 20 && S.lowBattStage == 0) {
              S.lowBattStage = 1;
              AudioEngine::instance().enqueueTone(660, 90, 0.35f, 1, 0, false);
              showHudToast(S.uiLang == LANG_ES ? "BATERÍA BAJA <=20%"
                                               : "LOW BATT <=20%",
                           COLOR_AMBER, 1400);
            }
          }
        }

        // Car-Ignition USB Auto-Sleep (15s cancelable countdown on VBUS drop)
        bool sleepInhibited = (S.runState == STATE_STAGING_COUNTDOWN ||
                               S.runState == STATE_RUNNING ||
                               S.speedKph > 3.0f || S.recce.active);
        if (vbusDropped && !sleepInhibited &&
            g_granularCfg.ignSleepDelaySec > 0) {
          S.ignSleepActive = true;
          S.ignSleepDismissed = false;
          S.ignSleepRemSec = (float)g_granularCfg.ignSleepDelaySec;
        }
        if (S.ignSleepActive) {
          if (pmicVbus || S.ignSleepDismissed || sleepInhibited ||
              g_granularCfg.ignSleepDelaySec == 0) {
            S.ignSleepActive = false;
            S.ignSleepRemSec = 0.0f;
          } else {
            S.ignSleepRemSec = max(0.0f, S.ignSleepRemSec - dt10);
            if (S.ignSleepRemSec <= 0.0f) {
              S.ignSleepActive = false;
              showHudToast(S.uiLang == LANG_ES ? "CONTACTO OFF · REPOSO"
                                               : "IGNITION OFF · SLEEP",
                           COLOR_AMBER, 1000);
              s_sleepRequested = true;
            }
          }
        }
#endif
      }

      // Clear dismissed flags for peripherals that recovered & alert once on
      // new fault
      const uint8_t curHwMask = hudCalcHwWarnMask(S);
      S.hwWarnDismissedMask &= curHwMask;
      if ((curHwMask & (uint8_t)(~prevAnnouncedHwMask)) != 0 && S.audioOk) {
        AudioEngine::instance().enqueueTone(620, 90, 0.38f, 2, 55, false);
      }
      prevAnnouncedHwMask = curHwMask;

      // Redline urgent beat trigger (ICE only, fires once per threshold
      // crossing)
      uint16_t redThresh = (uint16_t)(S.redlineRpm * 0.965f);
      if (!S.evMode && S.runState == STATE_RUNNING && S.shiftLightsOn &&
          g_granularCfg.shiftBeepOn && S.rpm >= redThresh) {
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
      const bool unifiedSf =
          isFree ? !S.freeGateSeparated : (st.type == TYPE_TRACK);
      const bool liveGnss = (!S.demoSimOn && S.gpsFixOk);
      S.displaySpeedKph =
          hud_pure::stabilizeDisplaySpeed(S.speedKph, S.displaySpeedKph, 0.30f);
      if (S.runState == STATE_RUNNING && dt > 0.001f) {
        if (hasPrevDelta) {
          float instRate =
              constrain((S.deltaSec - prevStepDeltaSec) / dt, -0.50f, 0.50f);
          S.deltaRateSps += (instRate - S.deltaRateSps) * 0.15f;
        }
        prevStepDeltaSec = S.deltaSec;
        hasPrevDelta = true;
      } else {
        hasPrevDelta = false;
        S.deltaRateSps = 0.0f;
      }
      if (g_granularCfg.dragAutoArmOn && st.type == TYPE_DRAG &&
          S.runState == STATE_IDLE && !S.timeslipOpen && !S.menuOpen &&
          hudHasTimingGpsLock(S)) {
        const float armLaunchG =
            (float)constrain((int)g_granularCfg.dragLaunchGHund, 10, 35) *
                0.01f +
            0.02f;
        if (S.speedKph < 1.2f && fabsf(S.longG) < 0.15f) {
          if (!S.drag.autoArmed) {
            S.drag.stillSec += dt;
            if (S.drag.stillSec >= 1.5f) {
              S.drag.autoArmed = true;
              AudioEngine::instance().enqueueTone(1320, 35, 0.25f, 1, 0, false);
            }
          }
        } else if (S.drag.autoArmed &&
                   (S.longG < -armLaunchG || S.speedKph >= 3.5f)) {
          DragTimer::instance().launchFromAutoArm();
        } else if (!S.drag.autoArmed && S.speedKph >= 2.0f) {
          S.drag.stillSec = 0.0f;
        }
      } else if (S.drag.autoArmed || S.drag.stillSec > 0.0f) {
        const bool wasAutoArmed = S.drag.autoArmed;
        S.drag.autoArmed = false;
        S.drag.stillSec = 0.0f;
        if (wasAutoArmed) {
          portENTER_CRITICAL(&hudFastMux());
          S.imuLaunchUs = 0;
          portEXIT_CRITICAL(&hudFastMux());
        }
      }
      if (S.runState == STATE_STAGING_COUNTDOWN) {
        if (st.type == TYPE_DRAG) {
          DragTimer::instance().stepStaging(dt, nowMs);
        } else if (st.type == TYPE_TRACK) {
          S.wrcCountdownSec = max(0.0f, S.wrcCountdownSec - dt);
          float elapsed =
              max(0.0f, S.track.f1StartDurationSec - S.wrcCountdownSec);
          int lit = constrain((int)floorf(elapsed), 0, 5);
          if (lit > S.track.f1LastLitPod) {
            S.track.f1LastLitPod = (int8_t)lit;
            AudioEngine::instance().enqueueTone(780 + lit * 60, 75, 0.35f, 1, 0,
                                                false);
          }
          if (S.wrcCountdownSec <= 0.0f)
            releaseStageLaunchNow();
        } else {
          if (!S.demoSimOn && S.speedKph > 2.2f && S.wrcCountdownSec > 0.15f &&
              !S.rallyJumpStart) {
            S.rallyJumpStart = true;
            AudioEngine::instance().enqueueTone(420, 90, 0.45f, 2, 45, true);
            showHudSevereAlert(S.uiLang == LANG_ES ? "¡SALIDA ANTICIPADA!"
                                                   : "JUMP START!",
                               S.uiLang == LANG_ES ? "MOVIMIENTO ANTES DE VERDE"
                                                   : "MOVED BEFORE GREEN",
                               COLOR_RED, 2000UL, SEVERE_ICON_WARN);
          }
          int prevSec = (int)ceilf(S.wrcCountdownSec);
          S.wrcCountdownSec = max(0.0f, S.wrcCountdownSec - dt);
          int curSec = (int)ceilf(S.wrcCountdownSec);
          if (curSec < prevSec && curSec >= 1 && curSec <= 4) {
            if (isHillClimbActive(S, st)) {
              AudioEngine::instance().enqueueTone(920 + (4 - curSec) * 110, 75,
                                                  0.35f, 1, 0, false);
            } else {
              AudioEngine::instance().enqueueCue(
                  (RallyCueId)(CUE_C_1 - (curSec - 1)), false);
              AudioEngine::instance().enqueueTone(880, 75, 0.35f, 1, 0, false);
            }
          }
          if (S.wrcCountdownSec <= 0.0f)
            releaseStageLaunchNow();
        }
      } else {
        static bool s_rallyFlyArmed = false;
        const bool rallyFlyStateOk =
            (S.runState == STATE_IDLE ||
             (S.runState == STATE_FINISHED && S.resultsTimerSec <= 0.0f));
        if (st.type == TYPE_RALLY && rallyFlyStateOk && !S.recce.active &&
            S.rallyFlyingStart && S.customGateValid[S.stageIdx] && liveGnss &&
            S.gnssRaw.hAccM <= 8.0f) {
          float dFlyGate =
              gpsDistApproxM(S.gpsLat, S.gpsLon, S.customLat[S.stageIdx],
                             S.customLon[S.stageIdx]);
          if (dFlyGate > 32.0f) {
            s_rallyFlyArmed = true;
          } else if (s_rallyFlyArmed && dFlyGate <= 18.0f &&
                     S.speedKph >= 12.0f) {
            s_rallyFlyArmed = false;
            S.resultsTimerSec = 0.0f;
            S.rallyJumpStart = false;
            resetStageRunState(true);
            releaseStageLaunchNow();
            showHudToast(S.uiLang == LANG_ES ? "¡SALIDA LANZADA!"
                                             : "FLYING START!",
                         hudCol(COLOR_EMERALD), 1200);
          }
        } else if (!rallyFlyStateOk || !S.rallyFlyingStart ||
                   st.type != TYPE_RALLY) {
          s_rallyFlyArmed = false;
        }
      }
      if (S.friendsModeLocked && S.friendsAutoTarePending &&
          S.powerPhase == PHASE_RUN) {
        if (S.speedKph < 2.0f && fabsf(S.latG) < 0.35f &&
            fabsf(S.longG) < 0.35f) {
          S.friendsStillTareSec += dt;
          if (S.friendsStillTareSec >= 1.5f) {
            s_zeroImuReq = true;
            S.friendsAutoTarePending = false;
            S.friendsStillTareSec = 0.0f;
          }
        } else {
          S.friendsStillTareSec = 0.0f;
        }
      }
      const bool canFriendsAuto =
          (S.powerPhase == PHASE_RUN && !S.recce.active &&
           st.type != TYPE_DASH && st.type != TYPE_DRAG &&
           hudHasTimingGpsLock(S));
      const int8_t fAutoAct = hud_pure::stepFriendsAutoRun(
          S.friendsModeLocked, S.runState == STATE_RUNNING, canFriendsAuto,
          S.speedKph, dt, S.friendsAutoMoveSec, S.friendsAutoStopSec,
          S.friendsStintLaps > 0);
      if (fAutoAct > 0) {
        S.friendsStintLaps = 0;
        S.friendsStintBestSec = 0.0f;
        S.friendsStintTopSpeedKph = 0.0f;
        S.friendsStintMaxG = 0.0f;
        S.friendsStintDistM = 0.0f;
        S.friendsSummaryReady = false;
        S.pitOverlayOpen = false;
        resetStageRunState(true);
        releaseStageLaunchNow();
        if (st.type == TYPE_TRACK) {
          const TrackGateSpec trk =
              TrackSessionManager::instance().getActiveTrack();
          // Lax Free Track + Friends Mode: if no track JSON and no custom S/F
          // gate exist yet, auto-drop a shared S/F loop gate here so friends
          // running different variants all get timed laps around this zone.
          if (S.stageIdx == 0 && !S.demoSimOn && !trk.sf.valid &&
              !S.customGateValid[0] && S.gpsFixOk &&
              !hud_pure::isNullIslandCoord(S.gpsLat, S.gpsLon)) {
            S.freeGateSeparated = false;
            S.customLat[0] = S.gpsLat;
            S.customLon[0] = S.gpsLon;
            S.customGateValid[0] = true;
            S.gpsGatePassed = false;
            showHudToast(S.uiLang == LANG_ES ? "META S/F AUTO FIJADA"
                                             : "AUTO S/F GATE SET",
                         hudCol(COLOR_CYAN), 1400);
          }
          const bool hasSfGate =
              (!S.demoSimOn &&
               (trk.sf.valid ||
                (!S.freeGateSeparated && S.customGateValid[S.stageIdx])));
          // Pit-exit partial lap is OUTLAP so crossing S/F rolls cleanly into
          // VALID flying laps
          S.track.curLapFlag = hasSfGate ? LAP_OUTLAP : LAP_VALID;
        }
        s_handoverStillSec = 0.0f;
        s_handoverDismissed = false;
        showHudToast(S.uiLang == LANG_ES ? "AUTO INICIO · GRABANDO"
                                         : "AUTO START · RECORDING",
                     hudCol(COLOR_EMERALD), 1200);
      } else if (fAutoAct < 0) {
        const bool discardJunk = hud_pure::shouldDiscardFriendsRun(
            S.friendsStintLaps, S.friendsStintDistM, S.elapsedSec);
        if (discardJunk) {
          stopActiveStageRunLocked(S.uiLang == LANG_ES ? "CAMBIO DE PILOTO"
                                                       : "DRIVER SWAP",
                                   true);
        } else {
          S.friendsLastSummaryDriverIdx = S.activeDriverIdx;
          S.friendsSummaryReady = true;
          stopActiveStageRunLocked(S.uiLang == LANG_ES ? "TANDA FINALIZADA"
                                                       : "STINT COMPLETE",
                                   false);
        }
        // 30s stopped in Friends Mode -> open Driver Swap menu directly
        S.pitOverlayOpen = true;
        S.pitTab = PIT_TAB_DRIVERS;
        S.friendsOverlayTab = 0;
        S.pitFocusIdx = (int8_t)S.activeDriverIdx;
        s_handoverStillSec = 0.0f;
        s_handoverDismissed = true;
        AudioEngine::instance().enqueueTone(1480, 35, 0.25f, 2, 40, false);
      }
      if (S.runState == STATE_RUNNING || S.recce.active) {
        const float preStepDistM = S.distMeters;
        const bool dragWaitingLaunch =
            (st.type == TYPE_DRAG && S.runState == STATE_RUNNING &&
             !DragTimer::instance().isLaunchCaptured());
        if (S.demoSimOn) {
          stepDemoPhysics(dt, nowMs);
          updateHillClimbTelemetry(S.gpsAltM, 0.0f, S.speedKph, S.distMeters,
                                   S.runState == STATE_RUNNING, true, true);
        } else if ((!S.recce.active || S.recce.recState == 1) &&
                   !dragWaitingLaunch) {
          const float distSpdKph = (S.gpsFixOk && s_velFusion.initialized)
                                       ? S.fusedSpeedKph
                                       : S.speedKph;
          S.distMeters += (distSpdKph / 3.6f) * dt;
        }
        if (S.runState == STATE_RUNNING && !S.recce.active &&
            S.distMeters > preStepDistM) {
          S.friendsStintDistM += (S.distMeters - preStepDistM);
        }

        if (S.runState == STATE_RUNNING && !dragWaitingLaunch) {
          const int64_t nowUs = esp_timer_get_time();
          if (S.runStartUs <= 0) {
            const float seedSec =
                (isfinite(S.elapsedSec) && S.elapsedSec > 0.0f) ? S.elapsedSec
                                                                : 0.0f;
            S.runStartUs =
                nowUs - (int64_t)llround((double)seedSec * 1000000.0);
          }
          const int64_t deltaUs = nowUs - S.runStartUs;
          S.elapsedSec = (deltaUs > 0) ? ((float)deltaUs * 1e-6f) : 0.0f;
          if (S.elapsedSec > 0.25f)
            S.avgSpeedKph = (S.distMeters / S.elapsedSec) * 3.6f;
        } else if (dragWaitingLaunch) {
          S.elapsedSec = 0.0f;
          S.runStartUs = 0;
        }

        // Real GNSS Custom S/F Loop or Separated Start/Finish Crossing
        bool customTrackGateHit = false;
        bool gpsRallyFinishHit = false;
        bool gpsTrackSepFinishHit = false;
        if (S.runState == STATE_RUNNING && !S.recce.active && liveGnss &&
            S.gnssRaw.hAccM <= 8.0f && st.type != TYPE_DRAG) {
          const bool trackHas2DSf =
              (st.type == TYPE_TRACK &&
               TrackSessionManager::instance().getActiveTrack().sf.valid);
          if (unifiedSf && S.customGateValid[S.stageIdx] && !trackHas2DSf) {
            const bool laxFriendsSf =
                (S.friendsModeLocked && S.stageIdx == 0 && st.type == TYPE_TRACK);
            const float armDistM = laxFriendsSf ? 40.0f : 45.0f;
            const float hitRadM = laxFriendsSf ? 28.0f : 20.0f;
            const float minSec = laxFriendsSf ? 8.0f : 10.0f;
            float dGate =
                gpsDistApproxM(S.gpsLat, S.gpsLon, S.customLat[S.stageIdx],
                               S.customLon[S.stageIdx]);
            if (dGate > armDistM && S.distMeters > 80.0f) {
              S.gpsGatePassed = true;
            } else if (S.gpsGatePassed && dGate <= hitRadM &&
                       S.elapsedSec >= minSec) {
              S.gpsGatePassed = false;
              if (st.type == TYPE_TRACK) {
                customTrackGateHit = true;
              } else {
                gpsRallyFinishHit = true;
                showHudToast(S.uiLang == LANG_ES ? "¡META S/M GPS!"
                                                 : "GPS S/F FINISH!",
                             hudCol(COLOR_EMERALD), 1200);
              }
            }
          } else if (!unifiedSf && S.customFinValid[S.stageIdx] &&
                     S.elapsedSec >= 6.0f && S.distMeters >= 60.0f) {
            float dFin =
                gpsDistApproxM(S.gpsLat, S.gpsLon, S.customFinLat[S.stageIdx],
                               S.customFinLon[S.stageIdx]);
            if (dFin <= 22.0f) {
              if (st.type == TYPE_TRACK) {
                gpsTrackSepFinishHit = true;
                showHudToast(S.uiLang == LANG_ES ? "¡META GPS PISTA!"
                                                 : "TRACK GPS FINISH!",
                             hudCol(COLOR_EMERALD), 1200);
              } else {
                gpsRallyFinishHit = true;
                showHudToast(S.uiLang == LANG_ES ? "¡BANDERA META GPS!"
                                                 : "GPS FINISH FLAG!",
                             hudCol(COLOR_EMERALD), 1200);
              }
            }
          }
        }

        if (st.type == TYPE_DRAG && S.runState == STATE_RUNNING) {
          DragTimer::instance().stepRunning(dt, s_velFusion.initialized);
          if (S.runState == STATE_FINISHED) {
            HudUsbDrive::instance().requestRefresh(false);
          }
        } else if (st.type == TYPE_TRACK) {
          if (gpsTrackSepFinishHit && S.runState == STATE_RUNNING) {
            S.runState = STATE_FINISHED;
            S.resultsTimerSec = 3.5f;
            TrackProEngine::instance().finishPointToPointRun();
            AudioEngine::instance().enqueueCue(CUE_FINISH, false);
            hudNotifyCamEvent(CAM_EVT_FINISH);
            hudStopTelemetryLog();
          } else {
            const bool poseValidNow =
                (S.gpsFixOk || S.drActive || S.poseFusedOk) && trackStepHasPrev;
            const float effStepHAccM =
                S.poseFusedOk ? min(S.gpsFixOk ? S.gnssRaw.hAccM : 4.5f,
                                    max(0.8f, s_poseFusion.posStdM() * 1.35f))
                              : (S.drActive ? 4.0f : S.gnssRaw.hAccM);
            TrackProEngine::instance().stepWithGnss(
                dt, trackStepPrevLat, trackStepPrevLon, trackStepCurLat,
                trackStepCurLon, poseValidNow, S.drActive ? 2.5f : S.hdop,
                customTrackGateHit, trackStepNewEpoch, trackStepGnssDt,
                effStepHAccM, s_poseFusion.isTrackLimitSettled(),
                S.poseFusedOk ? s_poseFusion.posStdM() : 0.0f,
                trackStepPrevEpochSec, trackStepCurEpochSec,
                trackStepGnssTimeValid);
          }
        } else if (st.type == TYPE_RALLY && S.runState == STATE_RUNNING &&
                   !S.recce.active) {
          // Rally splits & stage finish + Co-driver queued WAV chaining + Stage
          // Ghost
          float stageLenM = st.lengthKm * 1000.0f;
          RecceEngine::instance().ghostRecordSample(S.distMeters, S.elapsedSec);
          float ghostDeltaSec = 0.0f;
          if (RecceEngine::instance().ghostEvalDelta(S.distMeters, S.elapsedSec,
                                                     ghostDeltaSec)) {
            S.deltaSec = ghostDeltaSec;
          }
          for (int i = 0; i < st.splitCount - 1; i++) {
            const float splitDistM = st.splitsKm[i] * 1000.0f;
            if (S.splitTimes[i] <= 0.0f && S.distMeters >= splitDistM) {
              S.splitTimes[i] = S.elapsedSec;
              float refSplitT = 0.0f;
              if (!RecceEngine::instance().ghostGetTimeAtDist(splitDistM,
                                                              refSplitT) &&
                  st.lengthKm > 0.05f && st.targetSec > 1.0f) {
                refSplitT = st.targetSec * (st.splitsKm[i] / st.lengthKm);
              }
              if (refSplitT > 0.5f) {
                float spDelta = S.elapsedSec - refSplitT;
                char spMsg[36];
                snprintf(spMsg, sizeof(spMsg), "%s %d  %+.2fs",
                         S.uiLang == LANG_ES ? "PARCIAL" : "SPLIT", i + 1,
                         spDelta);
                showHudToast(
                    spMsg, hudCol(spDelta <= 0.0f ? COLOR_EMERALD : COLOR_RED),
                    2200);
                AudioEngine::instance().enqueueTone(
                    spDelta <= 0.0f ? 1760 : 620, 45, 0.30f, 2, 30, false);
              }
            }
          }

          const bool hcRun = isHillClimbActive(S, st);
          static RecceNote *s_recceRunSnap = nullptr;
          const uint16_t liveRecceCnt =
              hcRun ? 0 : RecceEngine::instance().getNoteCount();
          if (!hcRun && !s_recceRunSnap && liveRecceCnt > 0) {
            s_recceRunSnap = (RecceNote *)ps_calloc(256, sizeof(RecceNote));
            if (!s_recceRunSnap)
              s_recceRunSnap = (RecceNote *)calloc(256, sizeof(RecceNote));
          }
          if (!hcRun && s_recceRunSnap && liveRecceCnt > 0) {
            if (s_recceRunSnapRev != S.recce.notesRevision ||
                s_recceRunSnapCnt != liveRecceCnt) {
              s_recceRunSnapCnt = RecceEngine::instance().copyNotesSnapshot(
                  s_recceRunSnap, 256);
              s_recceRunSnapRev = S.recce.notesRevision;
            }
          } else {
            s_recceRunSnapCnt = 0;
          }
          uint16_t recceCnt =
              (!hcRun && s_recceRunSnap) ? s_recceRunSnapCnt : 0;
          float speedMps = max(8.0f, S.speedKph / 3.6f);
          float leadM = hud_pure::codriverLeadMetersSec(
              speedMps,
              (float)constrain((int)g_granularCfg.codriverLookaheadTenths, 15,
                               45) *
                  0.1f);
          if (!hcRun && recceCnt > 0 && s_recceRunSnap) {
            const RecceNote *rnotes = s_recceRunSnap;
            if (liveGnss && S.gnssRaw.hAccM <= 8.0f && trackStepNewEpoch) {
              float nD[4] = {0};
              double nLat[4] = {0};
              double nLon[4] = {0};
              uint16_t sIdx =
                  min((uint16_t)S.activePacenoteIdx, (uint16_t)(recceCnt - 1U));
              uint16_t nWin = min((uint16_t)4, (uint16_t)(recceCnt - sIdx));
              for (uint16_t k = 0; k < nWin; k++) {
                nD[k] = (float)rnotes[sIdx + k].distM;
                nLat[k] = rnotes[sIdx + k].lat;
                nLon[k] = rnotes[sIdx + k].lon;
              }
              float syncedDistM = S.distMeters;
              if (hud_pure::syncStageDistToGpsNote(S.distMeters, S.gpsLat,
                                                   S.gpsLon, nD, nLat, nLon,
                                                   nWin, 0, syncedDistM)) {
                S.distMeters = syncedDistM;
              }
            }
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
                s_recceRunSnap[i].spoken = true;
                S.lastSpokenNoteIdx = (uint8_t)min((uint16_t)254, i);
                S.activePacenoteIdx = S.lastSpokenNoteIdx;
                if (strcmp(rn.sev, "RED") == 0 || strcmp(rn.dir, "HP_L") == 0 ||
                    strcmp(rn.dir, "HP_R") == 0 ||
                    hudRecceHasModToken(rn.mods, "CAUTION") ||
                    hudRecceHasModToken(rn.mods, "DANGER") ||
                    hudRecceHasModToken(rn.mods, "SQUARE") ||
                    hudRecceHasModToken(rn.mods, "BRAKE")) {
                  S.hazardLedTimerSec = 0.75f;
                  S.hazardLedRed = true;
                }
                const bool prevLinked =
                    (i > 0) &&
                    (hudRecceLinkToken(rnotes[i - 1].mods) != nullptr);
                int prevGap =
                    prevLinked
                        ? 0
                        : ((i > 0) ? max(0, (int)rn.distM -
                                                (int)rnotes[i - 1].distM - 35)
                                   : (int)rn.distM);
                if (prevGap < (int)RALLY_LAYOUT_INTO_GAP_M)
                  prevGap = 0;
                int gapNext =
                    (i + 1 < recceCnt)
                        ? max(0, (int)rnotes[i + 1].distM - (int)rn.distM - 35)
                        : 100;
                const char *curLink = hudRecceLinkToken(rn.mods);
                const bool expInto =
                    (curLink != nullptr && strcmp(curLink, "INTO") == 0);
                const bool passInto =
                    expInto ||
                    (!curLink && gapNext <= (int)RALLY_LAYOUT_INTO_GAP_M);
                char audioMods[64] = "";
                hudFormatModsForAudio(rn.mods, audioMods, sizeof(audioMods),
                                      true);
                bool nearFin = ((float)rn.distM >= stageLenM - 350.0f) ||
                               (i + 1 == recceCnt);
                AudioEngine::instance().enqueuePacenote(
                    prevGap, rn.dir, rn.grade, audioMods, passInto,
                    strcmp(rn.sev, "RED") == 0, nearFin);
                break;
              }
            }
          } else if (!hcRun && (!isFree || S.demoSimOn)) {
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
                if (strcmp(curN.sev, "RED") == 0 ||
                    strcmp(curN.dir, "HP_L") == 0 ||
                    strcmp(curN.dir, "HP_R") == 0) {
                  S.hazardLedTimerSec = 0.75f;
                  S.hazardLedRed = true;
                }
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
              (isFree && !S.demoSimOn &&
               ((unifiedSf && S.customGateValid[0]) ||
                (!unifiedSf && S.customFinValid[0])));

          const bool hasSepFinGate =
              (!S.demoSimOn && !unifiedSf && S.customFinValid[S.stageIdx]);
          const bool hasLoopFinGate =
              (!S.demoSimOn && unifiedSf && S.customGateValid[S.stageIdx]);
          bool finishApproachDue = false;
          if (hasSepFinGate) {
            if (liveGnss && S.gnssRaw.hAccM <= 8.0f && S.distMeters >= 60.0f) {
              const float dFinM =
                  gpsDistApproxM(S.gpsLat, S.gpsLon, S.customFinLat[S.stageIdx],
                                 S.customFinLon[S.stageIdx]);
              finishApproachDue = (dFinM <= 200.0f && dFinM > 22.0f);
            }
          } else if (hasLoopFinGate) {
            if (liveGnss && S.gnssRaw.hAccM <= 8.0f && S.gpsGatePassed) {
              const float dFinM =
                  gpsDistApproxM(S.gpsLat, S.gpsLon, S.customLat[S.stageIdx],
                                 S.customLon[S.stageIdx]);
              finishApproachDue = (dFinM <= 200.0f && dFinM > 20.0f);
            }
          } else if (!deferFreeGpsFinish &&
                     S.distMeters >= stageLenM - 200.0f) {
            finishApproachDue = true;
          }

          if (!S.finishApproachSpoken && finishApproachDue) {
            S.finishApproachSpoken = true;
            if (hcRun) {
              AudioEngine::instance().enqueueTone(1560, 55, 0.34f, 2, 45,
                                                  false);
              showHudToast(S.uiLang == LANG_ES ? "200m A META"
                                               : "200m TO SUMMIT",
                           hudCol(COLOR_EMERALD_BRIGHT), 1400);
            } else {
              AudioEngine::instance().enqueueCue(CUE_D_200, false);
              AudioEngine::instance().enqueueCue(CUE_FLYING_FINISH, false);
            }
          }

          if (gpsRallyFinishHit ||
              (!deferFreeGpsFinish && S.distMeters >= stageLenM)) {
            if (!gpsRallyFinishHit)
              S.distMeters = stageLenM;
            S.runState = STATE_FINISHED;
            S.resultsTimerSec = 3.5f;
            S.lastFinishSec = S.elapsedSec;
            const float refFinishT =
                RecceEngine::instance().hasGhostRef()
                    ? RecceEngine::instance().ghostRefTotalSec()
                    : st.targetSec;
            S.lastFinishDelta = S.elapsedSec - refFinishT;
            if (S.bestTimeSec[S.stageIdx] <= 0.0f ||
                S.elapsedSec < S.bestTimeSec[S.stageIdx]) {
              S.bestTimeSec[S.stageIdx] = S.elapsedSec;
            }
            const char *stgFinishLbl =
                (S.stageIdx == 0 && S.activeTrackName[0] &&
                 strcmp(S.activeTrackName, "FREE TRACK") != 0)
                    ? S.activeTrackName
                    : st.name;
            RecceEngine::instance().ghostFinishRun(stgFinishLbl, S.elapsedSec,
                                                   S.distMeters);
            if (hcRun) {
              AudioEngine::instance().enqueueTone(1960, 120, 0.42f, 2, 55,
                                                  false);
            } else {
              AudioEngine::instance().enqueueCue(CUE_FINISH, false);
            }
            hudNotifyCamEvent(CAM_EVT_FINISH);
            hudStopTelemetryLog();
            {
              CompletedStageSummary stg = {};
              uint8_t dIdx = S.activeDriverIdx % MAX_DRIVER_PROFILES;
              const char *stgLabel =
                  (S.stageIdx == 0 && S.activeTrackName[0] &&
                   strcmp(S.activeTrackName, "FREE TRACK") != 0)
                      ? S.activeTrackName
                      : st.name;
              snprintf(stg.stageName, sizeof(stg.stageName), "%s",
                       stgLabel ? stgLabel : "FREE STAGE");
              snprintf(stg.mode, sizeof(stg.mode), "%s",
                       st.type == TYPE_DRAG ? "DRAG"
                                            : (hcRun ? "HILLCLB" : "RALLY"));
              snprintf(stg.driverName, sizeof(stg.driverName), "%s",
                       S.drivers[dIdx].name);
              snprintf(stg.driverTag, sizeof(stg.driverTag), "%s",
                       S.drivers[dIdx].tag);
              if (S.utcValid && S.utcYear >= 2020) {
                snprintf(stg.dateStr, sizeof(stg.dateStr), "%04u-%02u-%02u",
                         (unsigned)(S.utcYear % 10000U),
                         (unsigned)(S.utcMonth % 100U),
                         (unsigned)(S.utcDay % 100U));
                snprintf(
                    stg.timestamp, sizeof(stg.timestamp),
                    "%04u-%02u-%02uT%02u:%02u:%02uZ",
                    (unsigned)(S.utcYear % 10000U),
                    (unsigned)(S.utcMonth % 100U), (unsigned)(S.utcDay % 100U),
                    (unsigned)(S.utcHour % 100U), (unsigned)(S.utcMin % 100U),
                    (unsigned)(S.utcSec % 100U));
              } else {
                snprintf(stg.dateStr, sizeof(stg.dateStr), "1970-01-01");
                snprintf(stg.timestamp, sizeof(stg.timestamp), "BOOT+%lus",
                         (unsigned long)(millis() / 1000UL));
              }
              stg.lengthKm = max(0.01f, S.distMeters / 1000.0f);
              stg.runSec = S.elapsedSec;
              stg.targetSec = st.targetSec;
              stg.deltaSec = S.lastFinishDelta;
              for (int k = 0; k < 4; k++)
                stg.splits[k] = S.splitTimes[k];
              stg.avgSpeedKph = (S.elapsedSec > 0.1f)
                                    ? ((S.distMeters / S.elapsedSec) * 3.6f)
                                    : S.avgSpeedKph;
              stg.topSpeedKph = S.topSpeedKph;
              stg.maxLatG = S.peakLatMaxG;
              stg.maxLonG = max(S.peakAccelG, S.peakBrakeG);
              stg.hdop = S.hdop;
              TrackSessionManager::instance().enqueueCompletedStage(stg);
            }
            HudUsbDrive::instance().requestRefresh(false);
          }
        }
      } else {
        if (S.track.lapHoldSec > 0.0f) {
          S.track.lapHoldSec = max(0.0f, S.track.lapHoldSec - dt);
        }
        if (S.track.overallBadgeTimerSec > 0.0f) {
          S.track.overallBadgeTimerSec =
              max(0.0f, S.track.overallBadgeTimerSec - dt);
        }
        // Keep live pit-lane & on-track approach state accurate while IDLE too,
        // and auto-start Hot Lap on a clean forward on-track S/F crossing.
        const bool idlePoseOk =
            (S.gpsFixOk || S.drActive ||
             (S.poseFusedOk && s_poseFusion.coastingSec <= 3.5f));
        const float idleEffHAccM =
            S.poseFusedOk ? min(S.gpsFixOk ? S.gnssRaw.hAccM : 4.5f,
                                max(0.8f, s_poseFusion.posStdM() * 1.35f))
                          : (S.drActive ? 4.0f : S.gnssRaw.hAccM);
        if (S.runState == STATE_IDLE && !S.demoSimOn && st.type == TYPE_TRACK &&
            idlePoseOk) {
          const float idleSpdKph =
              ((S.gpsFixOk || S.poseFusedOk) && s_velFusion.initialized)
                  ? S.fusedSpeedKph
                  : S.speedKph;
          TrackProEngine::instance().updateIdleTrackContext(
              dt, trackStepPrevLat, trackStepPrevLon, trackStepCurLat,
              trackStepCurLon,
              idlePoseOk && max(S.satsUsed, S.satsTracked) >= 6 &&
                  trackStepHasPrev,
              trackStepNewEpoch, trackStepGnssDt, idleEffHAccM, idleSpdKph);
        }
        // Hot Lap Mode: start Lap 1 automatically on flying S/F line crossing
        if (S.runState == STATE_IDLE && !S.timeslipOpen &&
            !S.friendsModeLocked && !S.demoSimOn && st.type == TYPE_TRACK &&
            S.track.stint == STINT_HOT && hudHasTimingGpsLock(S)) {
          float hotOverS = 0.0f, hotOverM = 0.0f;
          double hotCrossEpochSec = 0.0;
          bool hotHasCrossEpoch = false;
          const float hotSpdKph =
              ((S.gpsFixOk || S.poseFusedOk) && s_velFusion.initialized)
                  ? S.fusedSpeedKph
                  : S.speedKph;
          if (TrackProEngine::instance().checkHotLapAutoStart(
                  dt, trackStepPrevLat, trackStepPrevLon, trackStepCurLat,
                  trackStepCurLon,
                  idlePoseOk && max(S.satsUsed, S.satsTracked) >= 6 &&
                      trackStepHasPrev,
                  trackStepNewEpoch, trackStepGnssDt, idleEffHAccM, hotSpdKph,
                  hotOverS, hotOverM, trackStepPrevEpochSec,
                  trackStepCurEpochSec, trackStepGnssTimeValid,
                  &hotCrossEpochSec, &hotHasCrossEpoch)) {
            resetStageRunState(true);
            releaseStageLaunchNow();
            S.elapsedSec = hotOverS;
            S.runStartUs =
                esp_timer_get_time() -
                (int64_t)llround((double)max(0.0f, hotOverS) * 1000000.0);
            S.distMeters = hotOverM;
            S.track.curLapFlag = LAP_VALID;
            TrackProEngine::instance().armPostCrossingStart(
                hotOverM, hotOverS, trackStepCurLat, trackStepCurLon, hotSpdKph,
                hotCrossEpochSec, hotHasCrossEpoch, trackStepCurEpochSec);
            hudTriggerLapSyncMarker(max<uint8_t>(1U, S.lapNum), nowMs);
            showHudToast(S.uiLang == LANG_ES ? "VUELTA RÁPIDA · ¡YA!"
                                             : "HOT LAP · GO!",
                         hudCol(COLOR_EMERALD), 1200);
          }
        }
      }

      const uint8_t bestStIdx = (S.stageIdx < STAGE_COUNT) ? S.stageIdx : 0;
      if (isfinite(S.bestTimeSec[bestStIdx]) &&
          S.bestTimeSec[bestStIdx] != bestBefore) {
        s_saveSettingsReq = true;
      }

      // 25Hz MicroSD CSV Logger & Recce Menger Curvature step (every 8 * 5ms =
      // 40ms)
      TelemetryLogSample logSample = {};
      bool wantLogRow = false;
      if (pending25HzStep) {
        pending25HzStep = false;
        static bool s_prevLogOpen = false;
        static uint32_t s_logRunStartMs = 0;
        const bool logOpenNow = TelemetryLogger::instance().isOpen();
        S.isLogging = logOpenNow;
        if (logOpenNow && !s_prevLogOpen) {
          s_logRunStartMs = nowMs;
        } else if (!logOpenNow && s_prevLogOpen) {
          s_fsCacheRefreshReq.store(true, std::memory_order_release);
        }
        s_prevLogOpen = logOpenNow;
        if (S.isLogging) {
          S.sdLogRows = TelemetryLogger::instance().loggedRows();
        }
        const bool logUseFused =
            !S.demoSimOn && S.poseFusedOk &&
            !hud_pure::isNullIslandCoord(S.fusedLat, S.fusedLon);
        const double outLat25 = logUseFused ? S.fusedLat : S.gpsLat;
        const double outLon25 = logUseFused ? S.fusedLon : S.gpsLon;
        if (S.recce.active) {
          RecceEngine::instance().step25Hz(outLat25, outLon25, S.distMeters,
                                           S.speedKph, S.latG, S.longG, S.gear);
        }
        if (S.littleFsOk && S.isLogging &&
            (S.runState == STATE_RUNNING ||
             (S.recce.active && S.recce.recState == 1))) {
          logSample.ms = nowMs;
          logSample.elapsedSec = (float)(nowMs - s_logRunStartMs) * 0.001f;
          logSample.gpsLat = outLat25;
          logSample.gpsLon = outLon25;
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
          logSample.obdActive = isObdActiveState(S) ||
                                (S.demoSimOn && S.dataSource == SRC_OBD_GPS);
          wantLogRow = true;
        }
      }

      cachedSpdKph = S.speedKph;
      cachedStageType = st.type;
      xSemaphoreGive(xDataMutex);

      // Execute LittleFS open/close/writes, deferred i18n reload & lap JSONL
      // queueing OUTSIDE xDataMutex
      esp_task_wdt_reset();
      HudI18n::instance().processPendingReload(xSdMutex);
      s_sensorStage = 6;
      TelemetryLogger::instance().processPending();
      if (wantLogRow) {
        TelemetryLogger::instance().logRow25Hz(logSample);
      }
      esp_task_wdt_reset();
      s_sensorStage = 7;
      TrackSessionManager::instance().processPendingFsOps();
      esp_task_wdt_reset();
      if (s_wipeRecordedDataReq) {
        s_wipeRecordedDataReq = false;
        TelemetryLogger::instance().closeFile();
        saveBattNvs();
        RecceEngine::instance().clearSession(true);
        if (S.littleFsOk && xSdMutex &&
            xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
          auto wipeDirFiles = [](const char *dirPath) {
            if (!LittleFS.exists(dirPath) || S.powerPhase == PHASE_SLEEP ||
                s_sleepPhaseFlag.load(std::memory_order_acquire))
              return;
            char (*paths)[64] = (char (*)[64])ps_calloc(64, 64);
            if (!paths)
              paths = (char (*)[64])calloc(64, 64);
            if (!paths)
              return;
            for (int pass = 0;
                 pass < 64 && S.powerPhase != PHASE_SLEEP &&
                 !s_sleepPhaseFlag.load(std::memory_order_acquire);
                 pass++) {
              File d = LittleFS.open(dirPath);
              if (!d || !d.isDirectory()) {
                if (d)
                  d.close();
                break;
              }
              size_t cnt = 0;
              File f = d.openNextFile();
              while (f && cnt < 64 && S.powerPhase != PHASE_SLEEP &&
                     !s_sleepPhaseFlag.load(std::memory_order_acquire)) {
                esp_task_wdt_reset();
                if (!f.isDirectory()) {
                  const char *fn = f.name();
                  if (fn && fn[0]) {
                    if (fn[0] == '/')
                      snprintf(paths[cnt], sizeof(paths[cnt]), "%s", fn);
                    else
                      snprintf(paths[cnt], sizeof(paths[cnt]), "%s/%s", dirPath,
                               fn);
                    cnt++;
                  }
                }
                f.close();
                if ((cnt & 7U) == 0U)
                  vTaskDelay(1);
                f = d.openNextFile();
              }
              if (f)
                f.close();
              d.close();
              if (cnt == 0)
                break;
              size_t removedCnt = 0;
              for (size_t i = 0;
                   i < cnt && S.powerPhase != PHASE_SLEEP &&
                   !s_sleepPhaseFlag.load(std::memory_order_acquire);
                   i++) {
                esp_task_wdt_reset();
                if (LittleFS.remove(paths[i])) {
                  removedCnt++;
                }
                vTaskDelay(1);
              }
              if (removedCnt == 0)
                break;
              vTaskDelay(1);
            }
            free(paths);
          };
          wipeDirFiles("/logs");
          wipeDirFiles("/recce");
          wipeDirFiles("/queue");
          wipeDirFiles("/refs");
          TrackSessionManager::instance().clearPersistedTrackRefInRam();
          LittleFS.remove("/queue/pending_laps.jsonl");
          LittleFS.remove("/queue/pending_laps.tmp");
          LittleFS.remove("/queue/stage_runs.jsonl");
          LittleFS.remove("/recce_notes.json");
          xSemaphoreGive(xSdMutex);
        }
        UiLang wLang = LANG_EN;
        if (xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
          S.pendingSyncLaps = 0;
          S.syncedLapsTotal = 0;
          S.sdLogRows = 0;
          S.storageFullWarn = false;
          wLang = S.uiLang;
          xSemaphoreGive(xDataMutex);
        }
        TrackSessionManager::instance().resetFsWriteBackoff();
        RecceEngine::instance().requestRefreshSavedList();
        TrackSessionManager::instance().saveNvs();
        TrackSessionManager::instance().refreshFsStatsNow();
        HudUsbDrive::instance().requestRefresh(true);
        AudioEngine::instance().enqueueTone(1680, 35, 0.28f, 2, 22, false);
        showHudToast(wLang == LANG_ES ? "DATOS GRABADOS BORRADOS"
                                      : "RECORDED DATA EMPTIED",
                     COLOR_EMERALD, 1800);
      }
      s_sensorStage = 8;
      HudUsbDrive::instance().processPending();
      s_sensorStage = 9;
      if (TrackSessionManager::instance().consumeTrackRefReloadedNotify()) {
        if (xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(30)) == pdTRUE) {
          const TrackGateSpec rTrk =
              TrackSessionManager::instance().getActiveTrack();
          TrackProEngine::instance().tryLoadPersistedReference(
              rTrk.id, S.trackReverseDir);
          xSemaphoreGive(xDataMutex);
        }
      }
      bool skipRecceReload = false;
      if (TrackSessionManager::instance().consumeTrackSelectedNotify(
              &skipRecceReload)) {
        const TrackGateSpec actTrk =
            TrackSessionManager::instance().getActiveTrack();
        uint16_t autoNotes = 0;
        if (actTrk.isStage && !skipRecceReload && !s_hillClimbMode) {
          autoNotes = RecceEngine::instance().loadSavedNotesForStage(actTrk);
          if (autoNotes == 0 &&
              TrackSessionManager::instance().activeShapeCount() >= 4) {
            TrackShapePt *stgPts = (TrackShapePt *)ps_malloc(
                TrackSessionManager::MAX_TRACK_SHAPE_PTS *
                sizeof(TrackShapePt));
            if (!stgPts)
              stgPts = (TrackShapePt *)malloc(
                  TrackSessionManager::MAX_TRACK_SHAPE_PTS *
                  sizeof(TrackShapePt));
            if (stgPts) {
              uint16_t sn =
                  TrackSessionManager::instance().copyActiveTrackShape(
                      stgPts, TrackSessionManager::MAX_TRACK_SHAPE_PTS);
              if (sn >= 4) {
                autoNotes = RecceEngine::instance().autoPopulateFromStagePath(
                    actTrk, stgPts, sn, false);
              }
              free(stgPts);
            }
          }
        }
        if (xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
          if (S.runState == STATE_RUNNING ||
              S.runState == STATE_STAGING_COUNTDOWN) {
            stopActiveStageRunLocked(nullptr);
          }
          if (S.recce.active && !actTrk.isStage) {
            RecceEngine::instance().exitRecce();
          }
          if (!skipRecceReload) {
            RecceEngine::instance().ghostClearRef(false);
            if (actTrk.isStage && actTrk.name[0]) {
              RecceEngine::instance().requestLoadGhostForStage(actTrk.name);
            }
          }
          TrackProEngine::instance().resetSessionForStage(0);
          clearTrackTrail(S.activeTrackId);
          if (actTrk.isStage) {
            S.pitOverlayOpen = false;
            S.menuOpen = false;
            if (S.runState == STATE_IDLE || S.runState == STATE_FINISHED) {
              S.activeView = 2; // Co-driver pacenotes view
            }
          } else if (S.freeStageType == TYPE_TRACK ||
                     (S.stageIdx == 0 &&
                      TrackSessionManager::instance().activeShapeCount() >=
                          2)) {
            S.pitOverlayOpen = false;
            S.menuOpen = false;
          }
          UiLang tLang = S.uiLang;
          xSemaphoreGive(xDataMutex);
          if (actTrk.isStage && !skipRecceReload && hCore1FsBgTask) {
            xTaskNotifyGive(hCore1FsBgTask);
          }
          if (autoNotes > 0) {
            char rMsg[44];
            snprintf(rMsg, sizeof(rMsg),
                     tLang == LANG_ES ? "RECCE AUTO: %u NOTAS"
                                      : "RECCE AUTO: %u NOTES",
                     (unsigned)autoNotes);
            showHudToast(rMsg, COLOR_EMERALD, 1500);
          } else {
            showHudToast(hudTr(STR_TOAST_TRACK_LOADED, tLang), COLOR_EMERALD,
                         1100);
          }
        }
      }
      s_sensorStage = 10;
    }
  }
}
