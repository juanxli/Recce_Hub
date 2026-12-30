#include "../core/hud_runtime.h"


__attribute__((noinline)) static bool testRoadEdgeLimitsSelfTest() {
  TrackShapePt segPts[2] = {};
  segPts[0].lat = 40.0000f;
  segPts[0].lon = -3.0000f;
  segPts[0].halfLeftDm = 50;  // 5.0 m left
  segPts[0].halfRightDm = 80; // 8.0 m right
  segPts[1].lat = 40.0009f;   // ~100 m due North
  segPts[1].lon = -3.0000f;
  segPts[1].halfLeftDm = 50;
  segPts[1].halfRightDm = 80;
  const double dLon6m = 6.0 / (111320.0 * cos(40.00045 * DEG_TO_RAD));
  const hud_pure::RoadEdgeEval evLeft = hud_pure::evalRoadEdgeOffsetMeters(
      40.00045, -3.0000 - dLon6m, segPts, 2, 6.5f, false);
  const hud_pure::RoadEdgeEval evRight = hud_pure::evalRoadEdgeOffsetMeters(
      40.00045, -3.0000 + dLon6m, segPts, 2, 6.5f, false);
  float mStrict = 0.0f, gStrict = 0.0f, mStd = 0.0f, gStd = 0.0f;
  bool enStrict = false, enStd = false, enOff = true;
  float mOff = 0.0f, gOff = 0.0f;
  hud_pure::trackLimitMarginAndGrace((uint8_t)TRK_LIM_STRICT, mStrict, gStrict,
                                     enStrict);
  hud_pure::trackLimitMarginAndGrace((uint8_t)TRK_LIM_STD, mStd, gStd, enStd);
  hud_pure::trackLimitMarginAndGrace((uint8_t)TRK_LIM_OFF, mOff, gOff, enOff);
  return evLeft.valid && evRight.valid && evLeft.signedLatM < -4.5f &&
         evRight.signedLatM > 4.5f && fabsf(evLeft.excessM - 1.0f) <= 0.35f &&
         evRight.excessM <= -1.5f && enStrict && enStd && !enOff &&
         (evLeft.excessM > mStrict) && !(evLeft.excessM > mStd);
}

__attribute__((noinline)) static bool testTrackFusionAndTimingSelfTest() {
  // 1. Inertial lateral G helper polarity & NaN guard
  if (fabsf(hud_pure::inertialLatG(0.85f) + 0.85f) > 1e-4f ||
      fabsf(hud_pure::inertialLatG(-0.85f) - 0.85f) > 1e-4f ||
      hud_pure::inertialLatG(0.0f) != 0.0f ||
      hud_pure::inertialLatG(NAN) != 0.0f) {
    return false;
  }

  // 2. Heap-allocated 200 Hz TrackPoseFusion2D hairpin + 2.5s HDOP=6 tangent
  //    overshoot test (keeps loopTask stack lean)
  hud_pure::TrackPoseFusion2D *pf = (hud_pure::TrackPoseFusion2D *)ps_calloc(
      1, sizeof(hud_pure::TrackPoseFusion2D));
  if (!pf)
    pf = (hud_pure::TrackPoseFusion2D *)calloc(
        1, sizeof(hud_pure::TrackPoseFusion2D));
  if (!pf)
    return false;

  const double lat0 = 43.479500, lon0 = -3.795500;
  const double kD2R = 0.01745329251994329577;
  const double lonSc = 111320.0 * cos(lat0 * kD2R);
  const double latSc = 111132.0;
  double tLat = lat0, tLon = lon0;
  float tHead = 0.0f;
  const float spd = 16.0f; // 57.6 km/h
  const float dt = 0.005f;
  pf->resetYawSignCal(-1.0f);
  pf->updateGnss(tLat, tLon, tHead, spd, 1.1f, 0.0f, 1.1f);

  float maxHairpinErrM = 0.0f;
  for (int i = 1; i <= 500; ++i) {
    // 0.5s straight North, then 2.0s tight 45 deg/s right-hand hairpin
    const float turnDps = (i > 100) ? 45.0f : 0.0f;
    const float kinLatG =
        (spd * (turnDps * (float)kD2R)) / 9.80665f; // +Y right turn
    const float dH = turnDps * dt;
    const float midR = (float)((tHead + 0.5f * dH) * kD2R);
    tLat += (double)(spd * dt * cosf(midR)) / latSc;
    tLon += (double)(spd * dt * sinf(midR)) / lonSc;
    tHead = hud_pure::TrackPoseFusion2D::wrap360(tHead + dH);

    pf->predict(spd, -turnDps, dt, true, kinLatG);

    if ((i % 20) == 0) {
      if (i <= 100) {
        pf->updateGnss(tLat, tLon, tHead, spd, 1.1f, 0.0f, 1.1f);
      } else {
        // Inject 2.0s sustained HDOP=6.2 cornering tangent overshoot (going
        // straight North off the outside of the right hairpin!)
        const double straightLat =
            lat0 + (double)(spd * ((float)i * dt)) / latSc;
        pf->updateGnss(straightLat, lon0, 0.0f, spd, 4.8f, 0.0f, 6.2f);
      }
    }
    if (i > 100) {
      const float eE = (float)((pf->fusedLon - tLon) * lonSc);
      const float eN = (float)((pf->fusedLat - tLat) * latSc);
      const float errM = hypotf(eE, eN);
      if (errM > maxHairpinErrM)
        maxHairpinErrM = errM;
    }
  }
  const bool poseOk = pf->yawSignLocked && (pf->yawSign < 0.0f) &&
                      (maxHairpinErrM < 0.85f) && !pf->isTrackLimitSettled();
  free(pf);
  if (!poseOk)
    return false;

  // 3. Pit-exit upstream of S/F, overlapping pit-exit/hairpin surface
  //    hysteresis, anti-teleport gate clamp (>18 m), & extraHalfWidthM cap
  const hud_pure::TrackSurfaceClass onMain =
      hud_pure::classifyTrackSurface(true, 1.8f, -3.5f, true, 9.0f, 7.0f, true);
  if (hud_pure::evaluateStartFinishCrossing(
          false, onMain, 48.0f, true, 2.0f, 0.0f, false, true, false, 8.0f,
          0.35f, 12.0f, 0.50f, 2400.0f, true, -1,
          true) != hud_pure::SF_START_OR_FINISH) {
    return false;
  }
  const hud_pure::TrackSurfaceClass ovFly = hud_pure::classifyTrackSurface(
      true, 4.5f, 0.6f, true, 3.5f, 8.0f, true, false);
  const hud_pure::TrackSurfaceClass ovPit = hud_pure::classifyTrackSurface(
      true, 4.5f, 0.6f, true, 3.5f, 8.0f, true, true);
  if (!ovFly.onMainTrack || ovFly.inPitCorridor || !ovPit.inPitCorridor ||
      ovPit.onMainTrack) {
    return false;
  }
  const hud_pure::GateLine2D narrowSf =
      hud_pure::makePerpGateFromPoint(43.4795, -3.7955, 0.0f, 5.0f);
  float cT = 0.0f, cF = 0.0f;
  const double east7m = -3.7955 + 7.0 / lonSc;
  const double east74m = -3.7955 + 7.4 / lonSc;
  const double east82m = -3.7955 + 8.2 / lonSc;
  if (hud_pure::checkGateCrossing2D(43.47945, east7m, 1.0f, 43.47955, east7m,
                                    1.05f, narrowSf, cT, cF, 0.0f) ||
      !hud_pure::checkGateCrossing2D(43.47945, east7m, 1.0f, 43.47955, east7m,
                                     1.05f, narrowSf, cT, cF, 3.5f) ||
      !hud_pure::checkGateCrossing2D(43.47942, -3.7955, 1.0f, 43.47958, -3.7955,
                                     1.10f, narrowSf, cT, cF, 0.0f) ||
      hud_pure::checkGateCrossing2D(43.479415, -3.7955, 1.0f, 43.479585,
                                    -3.7955, 1.10f, narrowSf, cT, cF, 0.0f) ||
      !hud_pure::checkGateCrossing2D(43.47948, east74m, 1.0f, 43.47952, east74m,
                                     1.10f, narrowSf, cT, cF, 10.0f) ||
      hud_pure::checkGateCrossing2D(43.47948, east82m, 1.0f, 43.47952, east82m,
                                    1.10f, narrowSf, cT, cF, 10.0f)) {
    return false;
  }

  // 4. Persisted TRF1 reference lap binary codec + CRC32 verification
  uint8_t *trfBuf = (uint8_t *)ps_calloc(1, 256);
  if (!trfBuf)
    trfBuf = (uint8_t *)calloc(1, 256);
  if (!trfBuf)
    return false;
  const RefTracePt srcPts[4] = {{0.0f, 0.0f, 95.0f, 43.4795, -3.7955},
                                {400.0f, 14.5f, 128.0f, 43.4810, -3.7960},
                                {900.0f, 33.2f, 84.0f, 43.4800, -3.7990},
                                {1450.0f, 54.8f, 112.0f, 43.4795, -3.7955}};
  const size_t encN = hud_pure::encodePersistedTrackRef(
      srcPts, 4, 1450.0f, 54.8f, false, trfBuf, 256);
  RefTracePt decPts[6] = {};
  size_t decCnt = 0U;
  float decLen = 0.0f, decSec = 0.0f;
  bool trfOk = (encN == (24U + 4U * 20U)) &&
               hud_pure::decodePersistedTrackRef(trfBuf, encN, false, decPts, 6,
                                                 decCnt, decLen, decSec) &&
               (decCnt == 4U) && (fabsf(decSec - 54.8f) < 0.01f);
  if (trfOk) {
    trfBuf[encN - 1U] ^= 0x5AU; // Corrupt payload -> must reject
    trfOk = !hud_pure::decodePersistedTrackRef(trfBuf, encN, false, decPts, 6,
                                               decCnt, decLen, decSec);
  }
  free(trfBuf);
  if (!trfOk)
    return false;

  // 5. GNSS adequacy progress & hysteresis check
  const auto aOff = hud_pure::evalGnssAdequacyProgress(false, false, 0, 0, 9.9f,
                                                       99.0f, false);
  const auto aSearch =
      hud_pure::evalGnssAdequacyProgress(true, false, 5, 0, 9.9f, 50.0f, false);
  const auto aOk =
      hud_pure::evalGnssAdequacyProgress(true, true, 12, 8, 1.4f, 1.8f, false);
  const auto aHold =
      hud_pure::evalGnssAdequacyProgress(true, true, 8, 5, 2.5f, 4.5f, true);
  const auto aDrop =
      hud_pure::evalGnssAdequacyProgress(true, true, 8, 5, 3.0f, 4.5f, true);
  if (!(aOff.progress == 0.0f && !aOff.adequate && !aSearch.adequate &&
        aSearch.progress >= 0.08f && aOk.adequate && aOk.progress == 1.0f &&
        aHold.adequate && !aDrop.adequate)) {
    return false;
  }

  // 6. Week-rollover-safe UBX iTOW + nano delta & interpolated GNSS lap timing
  if (hud_pure::ubxITowNanoDeltaNs(10100U, 100012000L, 10200U, 200015000L) !=
      100003000LL) {
    return false;
  }
  if (hud_pure::ubxITowNanoDeltaNs(10900U, 900010000L, 11000U, -200000L) !=
      99790000LL) {
    return false;
  }
  if (hud_pure::ubxITowNanoDeltaNs(604799950U, 950120000L, 50U, 50220000L) !=
      100100000LL) {
    return false;
  }
  if (hud_pure::ubxITowNanoDeltaNs(50U, 50220000L, 604799950U, 950120000L) !=
      -100100000LL) {
    return false;
  }
  hud_pure::UbxMonotonicClock clk;
  double t0 = 0.0, t1 = 0.0, t2 = 0.0, t3 = 0.0, t4 = 0.0, t5 = 0.0, t6 = 0.0,
         t7 = 0.0;
  clk.stepEpoch(604790000U, 0L, t0);
  clk.stepEpoch(604790100U, 100000000L, t1); // lapStart @ frac=0.4 -> 0.04s
  clk.stepEpoch(604799950U, 950000000L, t2);
  clk.stepEpoch(50U, 50000000L, t3);         // S1 @ frac=0.5 (rollover!) -> 10.00s
  clk.stepEpoch(10000U, 0L, t4);
  clk.stepEpoch(10100U, 100000000L, t5);     // S2 @ frac=0.25 -> 20.025s
  clk.stepEpoch(20000U, 0L, t6);
  clk.stepEpoch(20100U, 100000000L, t7);     // S/F @ frac=0.6 -> 30.06s
  const hud_pure::GateLine2D gSf =
      hud_pure::makePerpGateFromPoint(43.4795, -3.7955, 0.0f, 10.0f);
  float gT = 0.0f, gF = 0.0f;
  if (!hud_pure::checkGateCrossing2D(43.47946, -3.7955, 0.0f, 43.47956, -3.7955,
                                     0.1f, gSf, gT, gF, 0.0f)) {
    return false;
  }
  const double lapStart = hud_pure::interpEpochTimeDouble(t0, t1, gF);
  const double s1Cross = hud_pure::interpEpochTimeDouble(t2, t3, 0.5f);
  const double s2Cross = hud_pure::interpEpochTimeDouble(t4, t5, 0.25f);
  const double sfCross = hud_pure::interpEpochTimeDouble(t6, t7, 0.6f);
  const double lapDur = sfCross - lapStart;
  const double s1Dur = s1Cross - lapStart;
  const double s2Dur = s2Cross - s1Cross;
  const double s3Dur = sfCross - s2Cross;
  return (fabs(lapDur - 30.02) < 1e-4) &&
         (fabs((s1Dur + s2Dur + s3Dur) - lapDur) < 1e-6);
}

__attribute__((noinline)) static bool runPureMathSelfTest() {
  hud_pure::ImuGravityFilter f;
  auto failMsg = [](const char *msg) -> bool {
    Serial.printf("[SELFTEST] FAIL: %s\n", msg);
    return false;
  };
  f.resetFromRestingSample(0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, true);
  if (fabsf(f.longG) > 0.01f || fabsf(f.latG) > 0.01f)
    return failMsg("flat upright");
  f.resetFromRestingSample(0.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, true);
  if (fabsf(f.longG) > 0.01f || fabsf(f.latG) > 0.01f)
    return failMsg("flat inverted");

  const float kDeg2Rad = 3.1415926535f / 180.0f;
  const float s45 = sinf(45.0f * kDeg2Rad), c45 = cosf(45.0f * kDeg2Rad);
  f.resetFromRestingSample(-s45, 0.0f, c45, 0.0f, 0.0f, 0.0f, true);
  for (int i = 0; i < 40; i++)
    f.step(-s45, 0.0f, c45, 0.0f, 0.0f, 0.0f, 0.005f, 0.0f);
  if (fabsf(f.longG) > 0.01f || fabsf(f.latG) > 0.01f ||
      fabsf(f.tiltDeg - 45.0f) > 0.5f)
    return failMsg("pitch45 rest");

  f.step(-s45 + c45, 0.0f, c45 + s45, 0.0f, 0.0f, 0.0f, 0.005f, 40.0f);
  if (fabsf(f.longG - 1.0f) > 0.03f || fabsf(f.latG) > 0.02f)
    return failMsg("pitch45 accel1G");

  const float s80 = sinf(80.0f * kDeg2Rad), c80 = cosf(80.0f * kDeg2Rad);
  f.resetFromRestingSample(-s80, 0.0f, c80, 0.0f, 0.0f, 0.0f, true);
  f.step(-s80, 0.0f, c80, 0.0f, 0.0f, 0.0f, 0.005f, 0.0f);
  if (fabsf(f.longG) > 0.01f || fabsf(f.tiltDeg - 80.0f) > 0.5f)
    return failMsg("pitch80 rest");

  f.resetFromRestingSample(0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, true);
  const float targetAngle = 30.0f * kDeg2Rad;
  const float rateX = targetAngle / 0.5f;
  for (int k = 1; k <= 100; k++) {
    float ang = targetAngle * ((float)k / 100.0f);
    f.step(0.0f, sinf(ang), cosf(ang), rateX, 0.0f, 0.0f, 0.005f, 0.0f);
    if (fabsf(f.longG) >= 0.05f || fabsf(f.latG) >= 0.05f)
      return failMsg("dynamic 30deg rot");
  }

  f.resetFromRestingSample(0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, true);
  f.settleSec = 0.0f;
  for (int k = 0; k < 600; k++)
    f.step(0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.4f, 0.005f, 80.0f);
  if (f.latG <= 0.90f || fabsf(f.longG) > 0.05f)
    return failMsg("cornering 1G hold");

  hud_pure::GnssJitterTracker *jtPtr = (hud_pure::GnssJitterTracker *)ps_calloc(
      1, sizeof(hud_pure::GnssJitterTracker));
  if (!jtPtr)
    jtPtr = (hud_pure::GnssJitterTracker *)calloc(
        1, sizeof(hud_pure::GnssJitterTracker));
  if (!jtPtr)
    return failMsg("jitter oom");
  hud_pure::GnssJitterTracker &jt = *jtPtr;
  const double baseLat = 36.8190, baseLon = -5.0600;
  const double mLat = 111320.0;
  const double mLon =
      111320.0 * cos(baseLat * hud_pure::GnssJitterTracker::kDegToRad);
  for (int i = 0; i < 20; i++) {
    double de = ((i % 4) < 2) ? 0.50 : -0.50;
    double dn = ((i % 2) == 0) ? 0.50 : -0.50;
    jt.pushPositionFix(baseLat + dn / mLat, baseLon + de / mLon);
  }
  const bool jtOk1 =
      (jt.ptCount == 20 && fabsf(jt.cep50M - 0.707f) <= 0.03f &&
       fabsf(jt.r95M - 0.707f) <= 0.03f && fabsf(jt.maxRadM - 0.707f) <= 0.03f);
  if (!jtOk1) {
    free(jtPtr);
    return failMsg("jitter scatter");
  }
  jt.pushPositionFix(baseLat + 30.0 / mLat, baseLon);
  if (jt.ptCount != 1) {
    free(jtPtr);
    return failMsg("jitter reanchor");
  }
  jt.pushHdopSample1Hz(0.82f, 0.95f);
  jt.pushHdopSample1Hz(1.45f, 1.80f);
  jt.pushHdopSample1Hz(2.40f, 3.10f);
  const bool jtOk2 =
      (jt.histCount == 3 && fabsf(jt.hdopMin - 0.82f) <= 0.02f &&
       fabsf(jt.hdopMax - 2.40f) <= 0.02f &&
       hud_pure::GnssJitterTracker::hdopQualityTier(0.85f) == 0 &&
       hud_pure::GnssJitterTracker::hdopQualityTier(3.20f) == 3 &&
       hud_pure::GnssJitterTracker::hdopQualityTier(4.20f) == 4);
  free(jtPtr);
  if (!jtOk2)
    return failMsg("hdop spark/tier");

  // Dragy validation, 1ft rollout, IMU launch lead & UTC epoch math
  float slPct = 0.0f, elDelta = 0.0f;
  if (!hud_pure::evalDragSlopeValidity(100.0f, 102.0f, 402.336f, true, false,
                                       1.8f, slPct, elDelta) ||
      fabsf(slPct - 0.497f) > 0.02f)
    return failMsg("drag valid uphill");
  if (hud_pure::evalDragSlopeValidity(100.0f, 94.0f, 402.336f, true, false,
                                      1.8f, slPct, elDelta) ||
      slPct >= -1.0f)
    return failMsg("drag invalid downhill");
  if (fabsf(hud_pure::applyOneFootRollout(11.20f, 0.22f, true) - 10.98f) >
          0.005f ||
      fabsf(hud_pure::applyOneFootRollout(11.20f, 0.22f, false) - 11.20f) >
          0.005f)
    return failMsg("1ft rollout");
  if (fabsf(hud_pure::estimateImuLaunchLeadSec(1000000LL, 1035000LL) - 0.035f) >
          0.001f ||
      fabsf(hud_pure::estimateImuLaunchLeadSec(1000000LL, 1200000LL) - 0.080f) >
          0.001f)
    return failMsg("imu launch lead");
  if (hud_pure::utcToEpochMs(2026, 11, 26, 12, 0, 0, 500000000) !=
      1795694400500LL)
    return failMsg("utcToEpochMs");

  // Insta360 Direct-Link BE81 GPS & Highlight packets
  uint8_t gpsPkt[80] = {};
  size_t gpsLen = hud_pure::buildInstaGpsPacket(
      gpsPkt, sizeof(gpsPkt), 7, 1795694400500LL, true, 40.416775, -3.703790,
      27.5, 182.5, 650.0);
  if (gpsLen != 71 || gpsPkt[0] != 71 || gpsPkt[4] != 0x04 ||
      gpsPkt[7] != 0x35 || gpsPkt[8] != 0x00 || gpsPkt[10] != 7 ||
      gpsPkt[16] != 0x0A || gpsPkt[17] != 0x35 || gpsPkt[28] != 'A' ||
      gpsPkt[37] != 'N' || gpsPkt[46] != 'W')
    return failMsg("insta gps pkt");

  uint8_t hiPkt[80] = {};
  size_t hiLen =
      hud_pure::buildInstaHighlightPacket(hiPkt, sizeof(hiPkt), 9, 12345LL);
  if (hiLen < 48 || hiPkt[0] != (uint8_t)hiLen || hiPkt[7] != 0x56 ||
      hiPkt[8] != 0x00 || hiPkt[10] != 9 ||
      memmem(hiPkt, hiLen, "com.insta360.keyTime.highlight", 30) == nullptr)
    return failMsg("insta hilight pkt");

  // Lightweight Sensor Fusion Pack (Velocity Kalman + Auto Mount Yaw +
  // Short DR)
  hud_pure::VelocityFusionFilter vf;
  vf.reset(10.0f);
  float trueVel = 10.0f;
  for (int i = 1; i <= 400; i++) {
    vf.predict(-0.5f, 0.005f, false);
    trueVel += 0.5f * 9.80665f * 0.005f;
    if (i % 20 == 0 && !vf.updateGnss(trueVel, 0.25f))
      return failMsg("fusion kalman");
  }
  if (fabsf(vf.vMps - trueVel) > 0.35f || vf.updateGnss(trueVel + 22.0f, 0.3f))
    return failMsg("fusion glitch reject");

  hud_pure::ImuMountYawEstimator ye;
  const float y30 = 30.0f * kDeg2Rad;
  const float rawYawL = -0.45f * cosf(-y30);
  const float rawYawLat = 0.45f * sinf(-y30);
  for (int i = 0; i < 20; i++)
    ye.observeStraightAccel(rawYawL, rawYawLat, 0.45f, 55.0f, 0.5f, 0.10f);
  float cL = 0.0f, cLat = 0.0f;
  ye.applyYaw(rawYawL, rawYawLat, cL, cLat);
  if (!ye.locked || fabsf(ye.yawDeg() - 30.0f) > 2.0f ||
      fabsf(cL + 0.45f) > 0.02f || fabsf(cLat) > 0.02f)
    return failMsg("fusion mount yaw");

  hud_pure::ShortDeadReckoner dr;
  double dLat = 36.8000, dLon = -5.0000;
  float dHdg = 90.0f;
  dr.syncFromGnss(dLat, dLon, dHdg);
  for (int i = 0; i < 40; i++) {
    if (!dr.stepOutage(20.0f, 0.0f, 0.05f, dLat, dLon, dHdg))
      return failMsg("fusion dr step");
  }
  double eastM = (dLon - (-5.0000)) * 111320.0 *
                 cos(36.8000 * hud_pure::ShortDeadReckoner::kDegToRad);
  if (!dr.active || fabsf((float)eastM - 40.0f) > 1.0f)
    return failMsg("fusion dr dist");
  bool drStill = true;
  for (int i = 0; i < 60; i++)
    drStill = dr.stepOutage(20.0f, 0.0f, 0.05f, dLat, dLon, dHdg);
  if (drStill || dr.active)
    return failMsg("fusion dr cap");

  // Cockpit UX & GNSS Assist helpers
  if (fabsf(hud_pure::stabilizeDisplaySpeed(100.2f, 100.0f, 0.30f) - 100.0f) >
          0.01f ||
      fabsf(hud_pure::stabilizeDisplaySpeed(100.4f, 100.0f, 0.30f) - 100.4f) >
          0.01f ||
      fabsf(hud_pure::stabilizeDisplaySpeed(0.2f, 2.0f, 0.30f) - 0.2f) > 0.01f)
    return failMsg("speed hyst");
  if (hud_pure::gearAdaptiveShiftStartRpm(5740, 7000, 1) >= 5740 ||
      hud_pure::gearAdaptiveShiftStartRpm(5740, 7000, 3) != 5740)
    return failMsg("gear shift lead");
  const float bSec[3] = {25.10f, 31.20f, 22.00f};
  const float cSec[3] = {25.40f, 31.30f, 22.05f};
  const auto opt = hud_pure::computeOptimalLapSummary(bSec, cSec, 78.90f);
  if (fabsf(opt.optimalLapSec - 78.30f) > 0.02f ||
      fabsf(opt.potentialGainSec - 0.60f) > 0.02f || opt.topOppSecIdx != 0)
    return failMsg("optimal lap");
  uint8_t mga[20] = {};
  if (hud_pure::buildUbxMgaIniPosLlh(40.416775, -3.703790, 650.0f, 500000UL,
                                     mga) != 20 ||
      mga[0] != 0x01)
    return failMsg("mga pos llh");
  uint8_t utcBuf[24] = {};
  if (hud_pure::buildUbxMgaIniTimeUtc(2019, 12, 2, 15, 30, 45, 5, utcBuf) !=
          0 ||
      hud_pure::buildUbxMgaIniTimeUtc(2026, 12, 2, 15, 30, 45, 5, utcBuf) !=
          24 ||
      utcBuf[0] != 0x10 || utcBuf[3] != 0x80 || utcBuf[16] != 5)
    return failMsg("mga time utc");
  if (hud_pure::evaluateGnssFixHysteresis(false, true, 2, 6, 1.5f, 5.0f) ||
      !hud_pure::evaluateGnssFixHysteresis(false, true, 3, 5, 3.5f, 9.0f) ||
      !hud_pure::evaluateGnssFixHysteresis(true, true, 3, 5, 4.6f, 16.0f) ||
      hud_pure::evaluateGnssFixHysteresis(true, true, 3, 5, 5.4f, 10.0f))
    return failMsg("fix hysteresis");
  vf.reset(1.5f);
  for (int i = 0; i < 200; i++) {
    vf.predict(-0.05f, 0.005f, false);
    if (i % 20 == 0)
      vf.updateGnss(0.0f, 4.0f);
    vf.updateStationaryZupt(0.0f, 0.05f, 0.5f, 0.005f);
  }
  if (fabsf(vf.vMps) > 0.01f)
    return failMsg("fusion zupt");

  float rId[9] = {}, oErr = 99.0f;
  const float pUp[3] = {0.0f, 0.0f, 1.0f};
  const float pScr[3] = {1.0f, 0.0f, 0.0f};
  const float pRgt[3] = {0.0f, 1.0f, 0.0f};
  if (hud_pure::solveImuOrientation3Pose(pUp, pScr, pRgt, rId, &oErr) !=
          hud_pure::IMU_CAL_OK ||
      !hud_pure::isValidImuRotMat(rId) || oErr > 0.1f)
    return failMsg("imu3p id");
  float rInv[9] = {};
  const float invU[3] = {0.0f, 0.0f, -1.0f};
  const float invR[3] = {0.0f, -1.0f, 0.0f};
  if (hud_pure::solveImuOrientation3Pose(invU, pScr, invR, rInv, &oErr) !=
      hud_pure::IMU_CAL_OK)
    return failMsg("imu3p inv");
  float ox = 0.0f, oy = 0.0f, oz = 0.0f;
  hud_pure::applyImuRotMat(rInv, invU[0], invU[1], invU[2], ox, oy, oz);
  if (fabsf(ox) > 0.01f || fabsf(oy) > 0.01f || fabsf(oz - 1.0f) > 0.01f)
    return failMsg("imu3p apply");
  const float nearUp[3] = {0.1f, 0.0f, 0.995f};
  if (hud_pure::solveImuOrientation3Pose(pUp, pScr, invR, rInv, &oErr) !=
          hud_pure::IMU_CAL_WRONG_HAND ||
      hud_pure::solveImuOrientation3Pose(pUp, nearUp, pRgt, rInv, &oErr) !=
          hud_pure::IMU_CAL_TOO_CLOSE)
    return failMsg("imu3p err");

  // Rally/Stage UX helpers
  if (hud_pure::codriverLeadMeters(30.0f, 0) <=
          hud_pure::codriverLeadMeters(30.0f, 1) ||
      hud_pure::codriverLeadMeters(30.0f, 1) <=
          hud_pure::codriverLeadMeters(30.0f, 2))
    return failMsg("codriver timing");
  const float nD[2] = {120.0f, 320.0f};
  const double nLa[2] = {36.8010, 36.8030};
  const double nLo[2] = {-5.0000, -5.0000};
  float syncD = 0.0f;
  if (!hud_pure::syncStageDistToGpsNote(105.0f, 36.8010, -5.0000, nD, nLa, nLo,
                                        2, 0, syncD) ||
      syncD <= 105.0f)
    return failMsg("gps note sync");
  const float refGhost[4] = {0.0f, 2.0f, 4.0f, 6.0f};
  float gDelta = 0.0f;
  if (!hud_pure::evalStageGhostDelta(37.5f, 2.75f, refGhost, 4, 25.0f,
                                     gDelta) ||
      fabsf(gDelta - (-0.25f)) > 0.02f)
    return failMsg("stage ghost");
  char fd[8] = {}, fm[48] = {};
  hud_pure::flipRecceDir("HP_L", fd, sizeof(fd));
  hud_pure::flipRecceMods("TIGHTENS|CUT|KEEP IN", fm, sizeof(fm));
  if (strcmp(fd, "HP_R") != 0 || strcmp(fm, "OPENS|CUT|KEEP OUT") != 0)
    return failMsg("reverse stage flip");

  // Road-edge track-limit & strictness math tests
  if (!testRoadEdgeLimitsSelfTest())
    return failMsg("road edge strictness");
  if (!testTrackFusionAndTimingSelfTest())
    return failMsg("pose ekf / pit-sf / trf1");

  size_t gzRaw = 0, gzComp = 0;
  if (!TelemetryLogger::runGzipSelfTest(gzRaw, gzComp))
    return failMsg("tlb gzip");

  Serial.printf("[SELFTEST] PASS (ImuGravityFilter 6/6, GnssJitter 3/3, "
                "Fusion 3/3, Drag/BE81/UX OK, Gzip %u->%uB)\n",
                (unsigned)gzRaw, (unsigned)gzComp);
  return true;
}

__attribute__((noinline)) static void handleSerialTrackUpload() {
  // Protocol: !P <filename> <byteLen>\n followed by <byteLen> raw JSON bytes
  char hdr[72] = "";
  size_t hLen = 0;
  const uint32_t hdrStart = millis();
  while ((millis() - hdrStart) < 1500UL && hLen + 1 < sizeof(hdr)) {
    esp_task_wdt_reset();
    if (Serial.available() > 0) {
      int b = Serial.read();
      if (b < 0)
        continue;
      if (b == '\n')
        break;
      if (b != '\r')
        hdr[hLen++] = (char)b;
    } else {
      delay(1);
    }
  }
  hdr[hLen] = '\0';

  const char *p = hdr;
  while (*p == ' ' || *p == '\t')
    p++;
  char fname[40] = "";
  size_t fi = 0;
  while (*p && *p != ' ' && *p != '\t' && fi + 1 < sizeof(fname)) {
    fname[fi++] = *p++;
  }
  fname[fi] = '\0';
  while (*p == ' ' || *p == '\t')
    p++;
  unsigned long byteLen = strtoul(p, nullptr, 10);
  auto drainAbandonedSerial = [](size_t maxBytes) {
    uint32_t quietStart = millis();
    size_t drained = 0;
    while (drained < maxBytes && (millis() - quietStart) < 120UL) {
      esp_task_wdt_reset();
      if (Serial.available() > 0) {
        Serial.read();
        drained++;
        quietStart = millis();
      } else {
        delay(2);
      }
    }
  };
  if (!fname[0] || byteLen < 16UL || byteLen > 49152UL) {
    drainAbandonedSerial(2048U);
    Serial.printf("[TRK_UPLOAD] ERR bad_header (%s)\n", hdr);
    return;
  }

  char *buf = (char *)ps_malloc((size_t)byteLen + 1U);
  if (!buf)
    buf = (char *)malloc((size_t)byteLen + 1U);
  if (!buf) {
    drainAbandonedSerial(min<size_t>((size_t)byteLen, 49152U));
    Serial.println("[TRK_UPLOAD] ERR oom");
    return;
  }

  size_t got = 0;
  uint32_t lastRxMs = millis();
  uint32_t lastUiDrawMs = 0;
  hudSetTransferUiProgress(XFER_UI_USB_RX, fname, 0U, (uint32_t)byteLen, false,
                           "USB SERIAL");
  hudRenderTransferOverlayImmediate();
  lastUiDrawMs = millis();
  while (got < (size_t)byteLen && (millis() - lastRxMs) < 4000UL) {
    esp_task_wdt_reset();
    int avail = Serial.available();
    if (avail > 0) {
      size_t want = min<size_t>((size_t)avail, (size_t)byteLen - got);
#if !ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
      size_t rd = Serial.read((uint8_t *)(buf + got), want);
#else
      size_t rd = Serial.readBytes((uint8_t *)(buf + got), want);
#endif
      if (rd > 0) {
        got += rd;
        lastRxMs = millis();
        const uint32_t nowUi = millis();
        if ((nowUi - lastUiDrawMs) >= 260UL || got >= (size_t)byteLen) {
          lastUiDrawMs = nowUi;
          hudSetTransferUiProgress(XFER_UI_USB_RX, fname, (uint32_t)got,
                                   (uint32_t)byteLen, false, "USB SERIAL");
          hudRenderTransferOverlayImmediate();
        }
      }
    } else {
      delay(1);
    }
  }
  buf[got] = '\0';

  if (got != (size_t)byteLen) {
    free(buf);
    hudFinishTransferUi(false, "USB SHORT READ", 900UL);
    hudRenderTransferOverlayImmediate();
    Serial.printf("[TRK_UPLOAD] ERR short_read %u/%lu\n", (unsigned)got,
                  byteLen);
    return;
  }
  if (!hud_pure::isValidTrackUploadJson(buf, got)) {
    free(buf);
    hudFinishTransferUi(false, "INVALID JSON", 900UL);
    hudRenderTransferOverlayImmediate();
    Serial.println("[TRK_UPLOAD] ERR invalid_json");
    return;
  }

  hudSetTransferUiProgress(XFER_UI_USB_RX, fname, (uint32_t)got,
                           (uint32_t)byteLen, true, "SAVING TO FLASH...");
  hudRenderTransferOverlayImmediate();

  const bool ok =
      TrackSessionManager::instance().importCustomTrackJson(fname, buf, got);
  if (ok) {
    uint16_t autoNotes = 0;
    const TrackGateSpec upTrk =
        TrackSessionManager::instance().getActiveTrack();
    if (upTrk.isStage) {
      autoNotes = RecceEngine::instance().importNotesFromTrackJson(upTrk, buf,
                                                                   got, true);
    }
    free(buf);
    if (autoNotes == 0 && upTrk.isStage &&
        TrackSessionManager::instance().activeShapeCount() >= 4) {
      TrackShapePt *stgPts = (TrackShapePt *)ps_malloc(
          TrackSessionManager::MAX_TRACK_SHAPE_PTS * sizeof(TrackShapePt));
      if (!stgPts)
        stgPts = (TrackShapePt *)malloc(
            TrackSessionManager::MAX_TRACK_SHAPE_PTS * sizeof(TrackShapePt));
      if (stgPts) {
        uint16_t sn = TrackSessionManager::instance().copyActiveTrackShape(
            stgPts, TrackSessionManager::MAX_TRACK_SHAPE_PTS);
        if (sn >= 4) {
          autoNotes = RecceEngine::instance().autoPopulateFromStagePath(
              upTrk, stgPts, sn, true);
        }
        free(stgPts);
      }
    }
    HudUsbDrive::instance().requestRefresh(false, 2500UL);
    hudFinishTransferUi(true,
                        autoNotes > 0 ? "STAGE + RECCE SAVED" : "TRACK SAVED",
                        700UL);
    hudRenderTransferOverlayImmediate();
    if (autoNotes > 0) {
      char rMsg[44];
      snprintf(rMsg, sizeof(rMsg),
               S.uiLang == LANG_ES ? "TRAMO + %u NOTAS RECCE"
                                   : "STAGE + %u RECCE NOTES",
               (unsigned)autoNotes);
      showHudToast(rMsg, COLOR_EMERALD, 1700);
    } else {
      showHudToast(S.uiLang == LANG_ES ? "PISTA SUBIDA POR USB"
                                       : "USB TRACK UPLOADED",
                   COLOR_EMERALD, 1500);
    }
    Serial.printf("[TRK_UPLOAD] OK file=%s bytes=%u recce=%u\n", fname,
                  (unsigned)got, (unsigned)autoNotes);
  } else {
    free(buf);
    hudFinishTransferUi(false, "FLASH IMPORT FAILED", 900UL);
    hudRenderTransferOverlayImmediate();
    Serial.println("[TRK_UPLOAD] ERR import_failed");
  }
}

static bool takeSdMutexWdtSafe(uint32_t maxWaitMs) {
  if (!xSdMutex)
    return false;
  const uint32_t steps = max<uint32_t>(1UL, (maxWaitMs + 99UL) / 100UL);
  for (uint32_t i = 0; i < steps; i++) {
    esp_task_wdt_reset();
    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(100)) == pdTRUE)
      return true;
  }
  return false;
}

__attribute__((noinline)) static void handleSerialTrackList() {
  Serial.println("[TRK_LIST] BEGIN");
  uint16_t count = 0;
  if (S.littleFsOk && takeSdMutexWdtSafe(4500UL)) {
    File dir = LittleFS.open("/tracks");
    if (dir && dir.isDirectory()) {
      File f = dir.openNextFile();
      while (f) {
        esp_task_wdt_reset();
        if (!f.isDirectory()) {
          const char *nm = f.name();
          const char *slash = strrchr(nm, '/');
          if (slash)
            nm = slash + 1;
          const size_t nlen = strlen(nm);
          const bool isJson =
              (nlen > 5 && strcasecmp(nm + nlen - 5, ".json") == 0) ||
              (nlen > 4 && strcasecmp(nm + nlen - 4, ".jsn") == 0);
          if (isJson && f.size() > 0 && f.size() <= 49152U) {
            Serial.printf("[TRK_LIST] %s %u\n", nm, (unsigned)f.size());
            count++;
          }
        }
        f.close();
        f = dir.openNextFile();
      }
    }
    if (dir)
      dir.close();
    xSemaphoreGive(xSdMutex);
  }
  Serial.printf("[TRK_LIST] END %u\n", (unsigned)count);
}

__attribute__((noinline)) static void handleSerialTrackDownload() {
  // Protocol: !K <filename>\n -> streams [TRK_GET] BEGIN / raw JSON / [TRK_GET]
  // END
  char fname[40] = "";
  size_t fi = 0;
  const uint32_t hdrStart = millis();
  bool started = false;
  while ((millis() - hdrStart) < 1500UL) {
    esp_task_wdt_reset();
    if (Serial.available() > 0) {
      int b = Serial.read();
      if (b < 0)
        continue;
      if (b == '\n')
        break;
      if (b == '\r')
        continue;
      if (!started && (b == ' ' || b == '\t'))
        continue;
      started = true;
      if (fi + 1 < sizeof(fname))
        fname[fi++] = (char)b;
    } else {
      delay(1);
    }
  }
  while (fi > 0 && (fname[fi - 1] == ' ' || fname[fi - 1] == '\t'))
    fi--;
  fname[fi] = '\0';

  const size_t flen = strlen(fname);
  const bool validExt =
      (flen > 5 && strcasecmp(fname + flen - 5, ".json") == 0) ||
      (flen > 4 && strcasecmp(fname + flen - 4, ".jsn") == 0);
  if (!fname[0] || !validExt || strchr(fname, '/') != nullptr ||
      strchr(fname, '\\') != nullptr || strstr(fname, "..") != nullptr) {
    Serial.println("[TRK_GET] ERR bad_name");
    return;
  }

  if (!S.littleFsOk || !takeSdMutexWdtSafe(4500UL)) {
    Serial.println("[TRK_GET] ERR fs_busy");
    return;
  }
  char fullPath[56] = "";
  snprintf(fullPath, sizeof(fullPath), "/tracks/%s", fname);
  File f = LittleFS.open(fullPath, FILE_READ);
  if (!f || f.isDirectory()) {
    if (f)
      f.close();
    xSemaphoreGive(xSdMutex);
    Serial.println("[TRK_GET] ERR not_found");
    return;
  }
  const size_t sz = f.size();
  if (sz == 0 || sz > 49152U) {
    f.close();
    xSemaphoreGive(xSdMutex);
    Serial.println("[TRK_GET] ERR bad_size");
    return;
  }
  f.close();
  xSemaphoreGive(xSdMutex);

  Serial.printf("[TRK_GET] BEGIN %s %u\n", fname, (unsigned)sz);
  hudSetTransferUiProgress(XFER_UI_USB_TX, fname, 0U, (uint32_t)sz, false,
                           "USB SERIAL");
  hudRenderTransferOverlayImmediate();
  uint32_t lastTxUiMs = millis();
  uint8_t buf[256];
  size_t sent = 0;
  while (sent < sz) {
    esp_task_wdt_reset();
    size_t n = 0;
    if (takeSdMutexWdtSafe(1500UL)) {
      File rf = LittleFS.open(fullPath, FILE_READ);
      if (rf && rf.seek(sent)) {
        size_t want = min<size_t>(sizeof(buf), sz - sent);
        n = rf.read(buf, want);
      }
      if (rf)
        rf.close();
      xSemaphoreGive(xSdMutex);
    } else {
      break;
    }
    if (n == 0)
      break;
    Serial.write(buf, n);
    sent += n;
    const uint32_t nowUi = millis();
    if ((nowUi - lastTxUiMs) >= 120UL || sent >= sz) {
      lastTxUiMs = nowUi;
      hudSetTransferUiProgress(XFER_UI_USB_TX, fname, (uint32_t)sent,
                               (uint32_t)sz, false, "USB SERIAL");
      hudRenderTransferOverlayImmediate();
    }
    delay(1);
  }
  hudFinishTransferUi(sent == sz, sent == sz ? "SENT TO PC" : "USB TX STOPPED",
                      650UL);
  hudRenderTransferOverlayImmediate();
  Serial.printf("\n[TRK_GET] END %s %u\n", fname, (unsigned)sent);
}

__attribute__((noinline)) static void handleSerialStressCmd() {
  char cmd[48] = "";
  size_t ci = 0;
  const uint32_t t0 = millis();
  bool started = false;
  while ((millis() - t0) < 400UL) {
    esp_task_wdt_reset();
    if (Serial.available() > 0) {
      int b = Serial.read();
      if (b < 0)
        continue;
      if (b == '\n')
        break;
      if (b == '\r')
        continue;
      if (!started && (b == ' ' || b == '\t'))
        continue;
      started = true;
      if (ci + 1 < sizeof(cmd))
        cmd[ci++] = (char)b;
    } else {
      delay(1);
    }
  }
  while (ci > 0 && (cmd[ci - 1] == ' ' || cmd[ci - 1] == '\t'))
    ci--;
  cmd[ci] = '\0';

  if (strcasecmp(cmd, "STAT") == 0) {
    uint8_t runSt = 0, viewIdx = 0, stgIdx = 0, freeTy = 0, battPct = 0,
            logRate = 0;
    bool hc = s_hillClimbMode, demo = false, logOpen = false, menuO = false,
         pitO = false, gpsDbg = false, vbus = false;
    uint32_t logRows = 0, fsUsedKb = 0, fsTotKb = 0;
    float battV = 0.0f, pcbC = 25.0f, battC = 25.0f, coreC = 25.0f;
    uint16_t wdt = 0, bo = 0, pan = 0, hw = 0;
    if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
      runSt = (uint8_t)S.runState;
      viewIdx = S.activeView;
      stgIdx = S.stageIdx;
      freeTy = (uint8_t)S.freeStageType;
      demo = S.demoSimOn;
      logRate = S.logRateMode;
      logOpen = TelemetryLogger::instance().isOpen();
      logRows = TelemetryLogger::instance().loggedRows();
      battV = S.battV;
      battPct = S.battPct;
      pcbC = isfinite(S.pcbTempC) ? S.pcbTempC : 0.0f;
      battC = isfinite(S.battTempC) ? S.battTempC : 0.0f;
      coreC = isfinite(S.amoledTempC) ? S.amoledTempC : 0.0f;
      vbus = S.vbusPresent;
      fsUsedKb = S.fsUsedKb;
      fsTotKb = S.fsTotalKb;
      menuO = S.menuOpen;
      pitO = S.pitOverlayOpen;
      gpsDbg = S.gpsDebugOpen;
      wdt = S.wdtResetCount;
      bo = S.brownoutCount;
      pan = S.panicResetCount;
      hw = hudCalcHwWarnMask(S);
      xSemaphoreGive(xDataMutex);
    }
    DisplayFastEngine &disp = DisplayFastEngine::instance();
    Serial.printf(
        "[STRESS_STAT] {\"upMs\":%lu,\"intFree\":%lu,\"intMin\":%lu,"
        "\"psFree\":%lu,\"psMin\":%lu,\"maxBlk\":%lu,\"stkL\":%u,\"stkS\":%u,"
        "\"wdt\":%u,\"bo\":%u,\"pan\":%u,\"hw\":%u,\"run\":%u,\"view\":%u,"
        "\"stage\":%u,\"freeType\":%u,\"hc\":%d,\"demo\":%d,\"logOpen\":%d,"
        "\"logRows\":%lu,\"logRate\":%u,\"logErr\":%u,\"sStg\":%u,\"uStg\":%u,"
        "\"txUs\":%lu,\"cmpUs\":%lu,\"teHz\":%.1f,"
        "\"battV\":%.2f,\"battPct\":%u,\"vbus\":%d,"
        "\"pcbC\":%.1f,\"battC\":%.1f,\"coreC\":%.1f,"
        "\"trkCnt\":%u,"
        "\"recceN\":%u,\"fsUsedKb\":%lu,\"fsTotKb\":%lu,\"menuOpen\":%d,"
        "\"pitOpen\":%d,\"gpsDbg\":%d,\"ledDriver\":\"%s\","
        "\"ledOk\":%d,\"ledInitErr\":%d,\"ledTxErr\":%d,\"ledTxCnt\":%lu}\n",
        (unsigned long)millis(),
        (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
        (unsigned long)heap_caps_get_minimum_free_size(MALLOC_CAP_INTERNAL),
        (unsigned long)heap_caps_get_free_size(MALLOC_CAP_SPIRAM),
        (unsigned long)heap_caps_get_minimum_free_size(MALLOC_CAP_SPIRAM),
        (unsigned long)heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL),
        (unsigned)uxTaskGetStackHighWaterMark(nullptr),
        (unsigned)(hSensorTask ? uxTaskGetStackHighWaterMark(hSensorTask) : 0),
        (unsigned)wdt, (unsigned)bo, (unsigned)pan, (unsigned)hw,
        (unsigned)runSt, (unsigned)viewIdx, (unsigned)stgIdx, (unsigned)freeTy,
        hc ? 1 : 0, demo ? 1 : 0, logOpen ? 1 : 0, (unsigned long)logRows,
        (unsigned)logRate, (unsigned)TelemetryLogger::instance().lastOpenErr(),
        (unsigned)s_sensorStage,
        (unsigned)HudUsbDrive::instance().rebuildStage(),
        (unsigned long)disp.lastTxUs(), (unsigned long)disp.lastCmpUs(),
        (double)disp.teHz(), (double)battV, (unsigned)battPct, vbus ? 1 : 0,
        (double)pcbC, (double)battC, (double)coreC,
        (unsigned)TrackSessionManager::instance().trackCount(),
        (unsigned)RecceEngine::instance().getNoteCount(),
        (unsigned long)fsUsedKb, (unsigned long)fsTotKb, menuO ? 1 : 0,
        pitO ? 1 : 0, gpsDbg ? 1 : 0,
        HUD_LED_DRIVER_HD107S ? "HD107S" : "WS2812B", ledBus.isReady() ? 1 : 0,
        ledBus.lastInitErr(), ledBus.lastTxErr(),
        (unsigned long)ledBus.txCount());
  } else if (strcasecmp(cmd, "CFG_DUMP") == 0) {
    GranularCfg gc{};
    uint16_t evMass = 1650;
    uint8_t evProf = 0, pitSpd = 60;
    bool colFill = true;
    if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
      gc = g_granularCfg;
      evMass = S.evMassKg;
      evProf = (uint8_t)S.obdEvProfile;
      colFill = S.colorFillOn;
      pitSpd = S.track.pitSpeedLimitKph;
      xSemaphoreGive(xDataMutex);
    }
    Serial.printf(
        "[CFG_DUMP] {\"evMassKg\":%u,\"obdEvProf\":%u,\"colorFill\":%d,"
        "\"pitSpdOvr\":%u,\"pitSpdEff\":%u,\"lapHoldS\":%u,\"purpDltT\":%u,"
        "\"cdLeadT\":%u,\"recSens\":%u,\"dragGH\":%u,\"dragArm\":%d,"
        "\"aidPres\":%u,\"oilWrnC\":%u,\"ectWrnC\":%u,\"bstWrnT\":%u,"
        "\"tpmsMinT\":%u,\"coldAlr\":%d,\"ncPop\":%d,\"ignSlpS\":%u,"
        "\"scrTmoS\":%u,\"clapDb\":%d,\"shfBeep\":%d,\"autoPop\":%d,"
        "\"bootVw\":%u,\"ledCapPct\":%u,\"vreg410\":%d,\"batCompMohm\":%u,"
        "\"maxChgMa\":%u,\"gElev\":%u,\"gCno\":%u,\"gSbas\":%d,\"ekfLagMs\":%u,"
        "\"dltLin\":%d,\"ledDlt\":%d,\"ledSideG\":%d,\"ledAid\":%d,"
        "\"ledHaz\":%d,\"ledSpil\":%d}"
        "\n",
        (unsigned)evMass, (unsigned)evProf, colFill ? 1 : 0,
        (unsigned)gc.pitSpeedOverrideKph, (unsigned)pitSpd,
        (unsigned)gc.lapHoldDurSec, (unsigned)gc.purpleDeltaTenths,
        (unsigned)gc.codriverLookaheadTenths, (unsigned)gc.recceCornerSens,
        (unsigned)gc.dragLaunchGHund, gc.dragAutoArmOn ? 1 : 0,
        (unsigned)gc.chassisAidPreset, (unsigned)gc.oilWarnC,
        (unsigned)gc.ectWarnC, (unsigned)gc.boostWarnTenthsBar,
        (unsigned)gc.tpmsMinTenthsBar, gc.coldAlertsOn ? 1 : 0,
        gc.nonCritPopupsOn ? 1 : 0, (unsigned)gc.ignSleepDelaySec,
        (unsigned)gc.screenTimeoutSec, (int)gc.micClapDbfs,
        gc.shiftBeepOn ? 1 : 0, gc.autoPopupsOn ? 1 : 0,
        (unsigned)gc.bootViewIdx, (unsigned)gc.ledHwCapPct,
        gc.pmicVreg410 ? 1 : 0, (unsigned)gc.pmicBatCompMohm,
        (unsigned)gc.pmicMaxChgMa, (unsigned)gc.gnssMinElevDeg,
        (unsigned)gc.gnssMinCnoDb, gc.gnssSbasOn ? 1 : 0,
        (unsigned)gc.ekfGnssLagMs, gc.deltaLedLinear ? 1 : 0,
        gc.ledDeltaOn ? 1 : 0, gc.ledSideGOn ? 1 : 0,
        gc.ledChassisAidOn ? 1 : 0, gc.ledHazardOn ? 1 : 0,
        gc.ledDeltaSpillOn ? 1 : 0);
  } else if (strcasecmp(cmd, "CFG_RESET") == 0) {
    GranularCfg def{};
    if (xDataMutex &&
        xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      g_granularCfg = def;
      S.codriverTiming = hud_granular::legacyCodriverTimingBucket(
          g_granularCfg.codriverLookaheadTenths);
      const TrackGateSpec trk =
          TrackSessionManager::instance().getActiveTrack();
      S.track.pitSpeedLimitKph = trk.pitSpeedKph;
      ledBus.setHardwareCurrentCapPct(g_granularCfg.ledHwCapPct);
      xSemaphoreGive(xDataMutex);
    }
    hud_granular::resetCfgNvs(def);
    s_pmicCfgDirty.store(true, std::memory_order_release);
    s_gnssCfgDirty.store(true, std::memory_order_release);
    s_saveSettingsReq = true;
    Serial.println("[CFG_RESET] OK");
  } else if (strcasecmp(cmd, "LED_WALK") == 0 ||
             strcasecmp(cmd, "LED_WALK 1") == 0) {
    s_ledWalkDiag = true;
    Serial.printf("[LED_WALK] ON data=GPIO%d clk=GPIO%d ready=%d tx=%lu\n",
                  PIN_LED_DATA, PIN_LED_CLK, ledBus.isReady() ? 1 : 0,
                  (unsigned long)ledBus.txCount());
  } else if (strcasecmp(cmd, "LED_WALK 0") == 0 ||
             strcasecmp(cmd, "LED_WALK_STOP") == 0) {
    s_ledWalkDiag = false;
    ledBus.clear(true);
    Serial.println("[LED_WALK] OFF");
#if HUD_LED_DRIVER_HD107S
  } else if (strcasecmp(cmd, "LED_PIN_TEST") == 0) {
    // 5-second unmistakable scope signature:
    //   PIN_LED_DATA (GPIO2) = 500 Hz square wave (1ms H / 1ms L)
    //   PIN_LED_CLK (GPIO48) = 250 Hz square wave (2ms H / 2ms L), phase-locked
    Serial.printf(
        "[LED_PIN_TEST] START 5s: DATA=GPIO%d (500Hz) CLK=GPIO%d (250Hz)\n",
        PIN_LED_DATA, PIN_LED_CLK);
    ledBus.releaseBusForDiag();
    const uint32_t t0 = millis();
    uint32_t step = 0;
    while ((uint32_t)(millis() - t0) < 5000UL) {
      digitalWrite(PIN_LED_DATA, (step & 1U) ? HIGH : LOW);
      digitalWrite(PIN_LED_CLK, (step & 2U) ? HIGH : LOW);
      step++;
      delay(1);
      if ((step & 0x7FU) == 0) {
        esp_task_wdt_reset();
      }
    }
    const bool ok = ledBus.reinitAfterDiag();
    ledBus.clear(true);
    Serial.printf("[LED_PIN_TEST] DONE reinit=%d err=%d\n", ok ? 1 : 0,
                  ledBus.lastInitErr());
  } else if (strcasecmp(cmd, "LED_BITBANG") == 0) {
    // Ultra-slow 50 kHz software SPI walk across all 23 LEDs (isolates SPI2 vs
    // PCB)
    Serial.printf(
        "[LED_BITBANG] START 50kHz walk 0..%u on DATA=GPIO%d CLK=GPIO%d\n",
        (unsigned)(TOTAL_LEDS - 1), PIN_LED_DATA, PIN_LED_CLK);
    ledBus.releaseBusForDiag();
    ledBus.bitbangSingleRed(-1);
    delay(150);
    for (int idx = 0; idx < TOTAL_LEDS; idx++) {
      ledBus.bitbangSingleRed(idx, 24, 4);
      Serial.printf("[LED_BITBANG] led=%d/%d\n", idx + 1, TOTAL_LEDS);
      esp_task_wdt_reset();
      delay(220);
    }
    ledBus.bitbangSingleRed(-1);
    const bool ok = ledBus.reinitAfterDiag();
    ledBus.clear(true);
    Serial.printf("[LED_BITBANG] DONE reinit=%d err=%d\n", ok ? 1 : 0,
                  ledBus.lastInitErr());
  } else if (strcasecmp(cmd, "LED_OFF") == 0) {
    s_ledWalkDiag = false;
    ledBus.clear(true);
    Serial.println("[LED_OFF] OK");
#endif
  } else if (strcasecmp(cmd, "THERMAL_STRESS") == 0) {
    if (xDataMutex &&
        xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      thermalStressEnsureBurnTasks();
      S.thermalStressSec = 300.0f; // hard auto-stop after 5 min
      S.menuOpen = false;
      xSemaphoreGive(xDataMutex);
      Serial.println("[THERMAL] STRESS started: 300s max, LEDs+OLED 100%, CPU "
                     "burn. THERMAL_STOP to abort");
    }
  } else if (strcasecmp(cmd, "THERMAL_STOP") == 0) {
    if (xDataMutex &&
        xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      S.thermalStressSec = 0.0f;
      xSemaphoreGive(xDataMutex);
      Serial.println("[THERMAL] STRESS stopped");
    }
  } else if (strcasecmp(cmd, "LED_DEMO") == 0) {
    if (xDataMutex &&
        xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      S.ledTestTimerSec = 20.0f;
      S.menuOpen = false;
      xSemaphoreGive(xDataMutex);
      Serial.println("[LED_DEMO] 20s 12-stage showcase started");
    }
  } else if (strcasecmp(cmd, "DEMO_TRACK") == 0) {
    if (xDataMutex &&
        xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      if (S.runState == STATE_RUNNING ||
          S.runState == STATE_STAGING_COUNTDOWN) {
        stopActiveStageRunLocked(nullptr);
      }
      S.powerPhase = PHASE_RUN;
      S.lockFlashSec = 0.0f;
      S.menuOpen = false;
      S.pitOverlayOpen = false;
      S.bleOverlayOpen = false;
      S.gpsDebugOpen = false;
      S.timeslipOpen = false;
      S.recce.active = false;
      s_lapDebugOpen = false;
      s_quickLegendOpen = false;
      s_pitRecapOpen = false;
      s_mountPickerOpen = false;
      s_hillClimbMode = false;
      S.demoSimOn = true;
      S.gpsFixOk = true;
      S.stageIdx = 0;
      S.freeStageType = TYPE_TRACK;
      S.activeView = 0;
      if (TrackSessionManager::instance().trackCount() > 1U) {
        TrackSessionManager::instance().requestSelectTrackByIndex(1);
      }
      TrackProEngine::instance().resetSessionForStage(0);
      startStageCountdown();
      xSemaphoreGive(xDataMutex);
      Serial.println("[STRESS_ACK] DEMO_TRACK OK");
    } else {
      Serial.println("[STRESS_ERR] DEMO_TRACK busy");
    }
  } else if (strcasecmp(cmd, "DEMO_DRAG") == 0) {
    if (xDataMutex &&
        xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      if (S.runState == STATE_RUNNING ||
          S.runState == STATE_STAGING_COUNTDOWN) {
        stopActiveStageRunLocked(nullptr);
      }
      S.powerPhase = PHASE_RUN;
      S.lockFlashSec = 0.0f;
      S.menuOpen = false;
      S.pitOverlayOpen = false;
      S.bleOverlayOpen = false;
      S.gpsDebugOpen = false;
      S.timeslipOpen = false;
      S.recce.active = false;
      s_lapDebugOpen = false;
      s_quickLegendOpen = false;
      s_pitRecapOpen = false;
      s_mountPickerOpen = false;
      S.demoSimOn = true;
      S.gpsFixOk = true;
      S.stageIdx = 1;
      S.activeView = 0;
      startStageCountdown();
      S.drag.treeHoldWaiting = false;
      xSemaphoreGive(xDataMutex);
      Serial.println("[STRESS_ACK] DEMO_DRAG OK");
    } else {
      Serial.println("[STRESS_ERR] DEMO_DRAG busy");
    }
  } else if (strcasecmp(cmd, "DEMO_RALLY") == 0 ||
             strcasecmp(cmd, "DEMO_HC") == 0) {
    const bool wantHc = (strcasecmp(cmd, "DEMO_HC") == 0);
    if (xDataMutex &&
        xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      if (S.runState == STATE_RUNNING ||
          S.runState == STATE_STAGING_COUNTDOWN) {
        stopActiveStageRunLocked(nullptr);
      }
      S.powerPhase = PHASE_RUN;
      S.lockFlashSec = 0.0f;
      S.menuOpen = false;
      S.pitOverlayOpen = false;
      S.bleOverlayOpen = false;
      S.gpsDebugOpen = false;
      S.timeslipOpen = false;
      S.recce.active = false;
      s_lapDebugOpen = false;
      s_quickLegendOpen = false;
      s_pitRecapOpen = false;
      s_mountPickerOpen = false;
      s_hillClimbMode = wantHc;
      S.demoSimOn = true;
      S.gpsFixOk = true;
      S.stageIdx = 0;
      S.freeStageType = TYPE_RALLY;
      S.activeView = 0;
      startStageCountdown();
      xSemaphoreGive(xDataMutex);
      Serial.printf("[STRESS_ACK] %s OK\n", wantHc ? "DEMO_HC" : "DEMO_RALLY");
    } else {
      Serial.println("[STRESS_ERR] DEMO_RALLY busy");
    }
  } else if (strcasecmp(cmd, "UI_CYCLE") == 0) {
    static uint8_t s_uiStep = 0;
    uint8_t curStep = 0;
    if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
      curStep = s_uiStep;
      S.powerPhase = PHASE_RUN;
      S.menuOpen = false;
      S.pitOverlayOpen = false;
      s_pitLapsViewOpen = false;
      s_lapDebugOpen = false;
      s_quickLegendOpen = false;
      s_pitRecapOpen = false;
      S.gpsDebugOpen = false;
      if (curStep == 0) {
        S.menuOpen = true;
        S.menuTab = TAB_VEHICLE;
      } else if (curStep == 1) {
        S.menuOpen = true;
        S.menuTab = TAB_STAGES;
      } else if (curStep == 2) {
        S.menuOpen = true;
        S.menuTab = TAB_HUD;
      } else if (curStep == 3) {
        S.menuOpen = true;
        S.menuTab = TAB_SYSTEM;
      } else if (curStep == 4) {
        S.pitOverlayOpen = true;
        S.pitTab = PIT_TAB_DRIVERS;
      } else if (curStep == 5) {
        S.pitOverlayOpen = true;
        s_pitLapsViewOpen = true;
      } else if (curStep == 6) {
        s_lapDebugOpen = true;
      } else if (curStep == 7) {
        s_quickLegendOpen = true;
      }
      s_uiStep = (uint8_t)((curStep + 1U) % 9U);
      xSemaphoreGive(xDataMutex);
      Serial.printf("[STRESS_ACK] UI_CYCLE %u\n", (unsigned)curStep);
    } else {
      Serial.println("[STRESS_ERR] UI_CYCLE busy");
    }
  } else if (strcasecmp(cmd, "STOP") == 0) {
    if (xDataMutex &&
        xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
      if (S.runState == STATE_RUNNING ||
          S.runState == STATE_STAGING_COUNTDOWN) {
        stopActiveStageRunLocked(nullptr);
      }
      S.demoSimOn = false;
      S.menuOpen = false;
      S.pitOverlayOpen = false;
      S.bleOverlayOpen = false;
      S.gpsDebugOpen = false;
      S.timeslipOpen = false;
      s_pitLapsViewOpen = false;
      s_lapDebugOpen = false;
      s_quickLegendOpen = false;
      s_pitRecapOpen = false;
      s_mountPickerOpen = false;
      xSemaphoreGive(xDataMutex);
    }
    TelemetryLogger::instance().closeFile();
    Serial.println("[STRESS_ACK] STOP OK");
  } else if (strcasecmp(cmd, "FLUSH") == 0) {
    TelemetryLogger::instance().flushPending();
    TrackSessionManager::instance().processPendingFsOps(true);
    HudUsbDrive::instance().requestRefresh(true);
    const uint32_t waitStart = millis();
    while ((millis() - waitStart) < 5500UL &&
           (HudUsbDrive::instance().hasPendingRefresh() ||
            HudUsbDrive::instance().rebuildStage() != 0)) {
      esp_task_wdt_reset();
      vTaskDelay(pdMS_TO_TICKS(20));
    }
    Serial.println("[STRESS_ACK] FLUSH OK");
  } else if (strncasecmp(cmd, "DEL_TRK ", 8) == 0) {
    const char *id = cmd + 8;
    while (*id == ' ')
      id++;
    if (id[0]) {
      TrackSessionManager::instance().requestDeleteCustomTrack(id);
      TrackSessionManager::instance().processPendingFsOps(true);
      Serial.printf("[STRESS_ACK] DEL_TRK %s\n", id);
    } else {
      Serial.println("[STRESS_ERR] DEL_TRK empty");
    }
  } else {
    Serial.println("[STRESS_ERR] unknown");
  }
}

void loop() {
  const uint32_t frameStartMs = millis();
  static uint32_t lastFrameMs = millis();
  static uint32_t lastVisualKey = 0;
  static bool hasVisualKey = false;
  static int16_t lastDragCompOff = 32767;
  static uint8_t lastDragCompKind = 255;

  esp_task_wdt_reset();
  s_loopTick = (uint32_t)xTaskGetTickCount();
  s_loopStage = 1;
  static bool s_serBang = false;
  uint8_t serBudget = 64;
  while (serBudget-- > 0 && Serial.available()) {
    int ch = Serial.read();
    if (ch == '!') {
      s_serBang = true;
    } else if (s_serBang) {
      s_serBang = false;
      if (ch == 'I' || ch == 'i') {
        const char *rModeStr =
            (S.gnssRateMode == GNSS_RATE_10HZ)
                ? "M10"
                : ((S.gnssRateMode == GNSS_RATE_18HZ) ? "M18" : "AUTO");
        const char *gModeStr =
            S.gnssRaw.drag25Mode
                ? "DRAG25"
                : (S.gnssRaw.acq1HzMode
                       ? "ACQ1"
                       : (S.gnssDriveMode ? "DRV18" : "ACQ10"));
        Serial.printf(
            "[DIAG] rr=%d rtcR0=%d W%u B%u P%u lastAbn=%u/%u/%u | "
            "vbus=%d "
            "battPres=%d "
            "battV=%.2f battPct=%u rawPin=%.2f chgMa=%u chgOff=%d | "
            "ublox=%d "
            "baud=%lu "
            "ver=%u.%u prof=%u rate=%s gMode=%s pvt=%lu pvtHz=%.1f dynG=%.2f "
            "fix=%d "
            "sats=%u "
            "used=%u trk=%u hdop=%.2f pdop=%.2f cno=%u/%u ttff=%.1fs | "
            "imu=(%.2f,%.2f)G yaw=%.1f(%d) imuRot=%d "
            "dr=%d(%.1f) vF=%.1f "
            "g=(%.2f,%.2f,%.2f) tilt=%.1f | jit=%u cep=%.2f r95=%.2f | "
            "cam=(st=%u rec=%d hi=%u gps=%lu be82=%d) | dbd=S%u/R%u | "
            "hw=0x%02X | "
            "intFree=%lu maxBlk=%lu stkL=%u stkS=%u\n",
            (int)esp_reset_reason(), (int)rtc_get_reset_reason(0),
            (unsigned)S.wdtResetCount, (unsigned)S.brownoutCount,
            (unsigned)S.panicResetCount, (unsigned)S.lastAbnormalRr,
            (unsigned)S.lastAbnormalRtc0, (unsigned)S.lastAbnormalRtc1,
            (int)S.vbusPresent, (int)S.battPresent, S.battV,
            (unsigned)S.battPct, S.battRawPinV, (unsigned)S.actualChgMa,
            (int)S.chargeDisabled, (int)S.ubloxOnline,
            (unsigned long)S.gnssRaw.uartBaud, (unsigned)s_ubxProtoVerHi,
            (unsigned)s_ubxProtoVerLo, (unsigned)s_ubxConstellProfile, rModeStr,
            gModeStr, (unsigned long)S.gnssPvtCount, (double)S.gnssRaw.pvtHz,
            (double)S.gnssRaw.imuDynG, (int)S.gpsFixOk, (unsigned)S.sats,
            (unsigned)S.satsUsed, (unsigned)S.satsTracked, (double)S.hdop,
            (double)S.gnssRaw.pdop, (unsigned)S.gnssRaw.cnoMax,
            (unsigned)S.gnssRaw.cnoAvg, (double)S.gnssRaw.ttffSec,
            (double)S.longG, (double)S.latG, (double)S.imuMountYawDeg,
            S.imuYawLocked ? 1 : 0, S.imuOrientCalOk ? 1 : 0,
            S.drActive ? 1 : 0, (double)S.drAgeSec, (double)S.fusedSpeedKph,
            (double)S.imuGravX, (double)S.imuGravY, (double)S.imuGravZ,
            (double)S.imuTiltDeg, (unsigned)s_gnssJitter.ptCount,
            (double)s_gnssJitter.cep50M, (double)s_gnssJitter.r95M,
            (unsigned)S.cam.state, S.cam.recording ? 1 : 0,
            (unsigned)S.cam.hilightCount, (unsigned long)S.cam.gpsPushPkts,
            CamBleEngine::isVerboseBe82Log() ? 1 : 0,
            (unsigned)s_gnssDbdSavedEntries, (unsigned)s_gnssDbdRestoredEntries,
            (unsigned)hudCalcHwWarnMask(S),
            (unsigned long)heap_caps_get_free_size(MALLOC_CAP_INTERNAL),
            (unsigned long)heap_caps_get_largest_free_block(
                MALLOC_CAP_INTERNAL),
            (unsigned)uxTaskGetStackHighWaterMark(nullptr),
            (unsigned)(hSensorTask ? uxTaskGetStackHighWaterMark(hSensorTask)
                                   : 0));
        if (s_rtcPanic.magic == RTC_PANIC_MAGIC) {
          const unsigned long lAge =
              (unsigned long)(s_rtcPanic.panicTick - s_rtcPanic.loopTick);
          const unsigned long sAge =
              (unsigned long)(s_rtcPanic.panicTick - s_rtcPanic.sensorTick);
          Serial.printf(
              "[PANIC] core=%ld exc=%lu cause=%lu vaddr=0x%08lx "
              "pc=0x%08lx "
              "a0=0x%08lx sp=0x%08lx "
              "bt=0x%08lx,0x%08lx,0x%08lx,0x%08lx,0x%08lx,0x%08lx "
              "task=%s reason=%s lStg=%u sStg=%u lAge=%lu sAge=%lu\n",
              (long)s_rtcPanic.core, (unsigned long)s_rtcPanic.exception,
              (unsigned long)s_rtcPanic.exccause,
              (unsigned long)s_rtcPanic.excvaddr, (unsigned long)s_rtcPanic.pc,
              (unsigned long)s_rtcPanic.a0, (unsigned long)s_rtcPanic.sp,
              (unsigned long)s_rtcPanic.bt[0], (unsigned long)s_rtcPanic.bt[1],
              (unsigned long)s_rtcPanic.bt[2], (unsigned long)s_rtcPanic.bt[3],
              (unsigned long)s_rtcPanic.bt[4], (unsigned long)s_rtcPanic.bt[5],
              s_rtcPanic.taskName[0] ? s_rtcPanic.taskName : "?",
              s_rtcPanic.reason[0] ? s_rtcPanic.reason : "-",
              (unsigned)s_rtcPanic.loopStage, (unsigned)s_rtcPanic.sensorStage,
              lAge, sAge);
        }
      } else if (ch == 'G' || ch == 'g') {
        GnssRateMode nextRm = GNSS_RATE_AUTO;
        if (xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
          S.gnssRateMode = (GnssRateMode)(((uint8_t)S.gnssRateMode + 1U) % 3U);
          nextRm = S.gnssRateMode;
          s_saveSettingsReq = true;
          xSemaphoreGive(xDataMutex);
        }
        Serial.printf("[GNSS] rateMode=%u (0=AUTO,1=10Hz,2=18Hz)\n",
                      (unsigned)nextRm);
      } else if (ch == 'N' || ch == 'n') {
        s_gnssDbdDumpReq = true;
        Serial.println("[GNSS_DBD] dump requested");
      } else if (ch == 'C' || ch == 'c') {
        s_clearFaultsReq = true;
      } else if (ch == 'T' || ch == 't') {
        char trkNm[28] = "FREE TRACK";
        if (xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
          if (S.runState == STATE_RUNNING ||
              S.runState == STATE_STAGING_COUNTDOWN) {
            stopActiveStageRunLocked(nullptr);
          }
          S.powerPhase = PHASE_RUN;
          S.lockFlashSec = 0.0f;
          S.menuOpen = false;
          S.pitOverlayOpen = false;
          S.bleOverlayOpen = false;
          S.gpsDebugOpen = false;
          S.timeslipOpen = false;
          S.recce.active = false;
          S.demoSimOn = true;
          S.gpsFixOk = true;
          S.stageIdx = 0;
          S.freeStageType = TYPE_TRACK;
          S.activeView = 2;
          if (TrackSessionManager::instance().trackCount() > 1U) {
            TrackSessionManager::instance().requestSelectTrackByIndex(1);
          }
          TrackProEngine::instance().resetSessionForStage(0);
          startStageCountdown();
          strlcpy(trkNm,
                  S.activeTrackName[0] ? S.activeTrackName : "FREE TRACK",
                  sizeof(trkNm));
          xSemaphoreGive(xDataMutex);
        }
        Serial.printf("[SIM] Track sim armed view=2 trk=%s\n", trkNm);
      } else if (ch == 'V' || ch == 'v') {
        uint8_t curV = 0;
        if (xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
          S.powerPhase = PHASE_RUN;
          S.activeView = (S.activeView + 1) % 5;
          curV = S.activeView;
          xSemaphoreGive(xDataMutex);
        }
        Serial.printf("[SIM] activeView=%u\n", (unsigned)curV);
      } else if (ch == 'S' || ch == 's') {
        bool gOpen = false;
        if (xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
          S.powerPhase = PHASE_RUN;
          S.menuOpen = false;
          S.bleOverlayOpen = false;
          S.pitOverlayOpen = false;
          S.gpsDebugOpen = !S.gpsDebugOpen;
          if (S.gpsDebugOpen)
            S.gpsDebugTab = 1;
          gOpen = S.gpsDebugOpen;
          xSemaphoreGive(xDataMutex);
        }
        Serial.printf("[SIM] gpsDebugOpen=%d tab=1\n", gOpen ? 1 : 0);
      } else if (ch == 'U' || ch == 'u') {
        (void)runPureMathSelfTest();
      } else if (ch == 'B' || ch == 'b') {
        const bool nextBe82 = !CamBleEngine::isVerboseBe82Log();
        CamBleEngine::setVerboseBe82Log(nextBe82);
        Serial.printf("[CAM_BLE] verboseBe82=%d (state=%u rec=%d hi=%u "
                      "gpsPkts=%lu)\n",
                      nextBe82 ? 1 : 0, (unsigned)S.cam.state,
                      S.cam.recording ? 1 : 0, (unsigned)S.cam.hilightCount,
                      (unsigned long)S.cam.gpsPushPkts);
      } else if (ch == 'A' || ch == 'a') {
        bool nowOn = false;
        if (xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
          if (s_alarmDemoLoopOn) {
            stopAlarmDemoLoopLocked(true);
            nowOn = false;
          } else {
            startAlarmDemoLoopLocked(millis());
            nowOn = true;
          }
          xSemaphoreGive(xDataMutex);
        }
        Serial.printf("[DEMO] Severe alarm loop %s\n", nowOn ? "ON" : "OFF");
      } else if (ch == 'H' || ch == 'h') {
        bool sent = CamBleEngine::instance().triggerHiLight("MANUAL");
        Serial.printf("[CAM_BLE] Manual HiLight trigger -> %s (state=%u)\n",
                      sent ? "QUEUED" : "NOT_LINKED", (unsigned)S.cam.state);
      } else if (ch == 'E' || ch == 'e') {
        s_pollMonRfReq = true;
        GnssRawDebugState snapRaw;
        bool snapFix = false;
        uint8_t snapUsed = 0, snapTrk = 0, snapScr = 0, snapLed = 0;
        float snapHdop = 9.99f;
        if (xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
          snapRaw = S.gnssRaw;
          snapFix = S.gpsFixOk;
          snapUsed = S.satsUsed;
          snapTrk = S.satsTracked;
          snapHdop = S.hdop;
          snapScr = S.scrBrightPct;
          snapLed = S.ledBrightPct;
          xSemaphoreGive(xDataMutex);
        }
        const uint8_t nBars =
            min(snapRaw.barCount, GnssRawDebugState::MAX_BARS);
        uint8_t topIdx[4] = {0, 0, 0, 0};
        uint8_t topCnt = 0;
        for (uint8_t k = 0; k < 4 && k < nBars; ++k) {
          int best = -1;
          for (uint8_t i = 0; i < nBars; ++i) {
            bool already = false;
            for (uint8_t j = 0; j < topCnt; ++j) {
              if (topIdx[j] == i) {
                already = true;
                break;
              }
            }
            if (already)
              continue;
            if (best < 0 || snapRaw.bars[i].cno > snapRaw.bars[best].cno) {
              best = (int)i;
            }
          }
          if (best >= 0)
            topIdx[topCnt++] = (uint8_t)best;
        }
        char topBuf[48] = "-";
        if (topCnt > 0) {
          size_t off = 0;
          for (uint8_t k = 0; k < topCnt && off + 10 < sizeof(topBuf); ++k) {
            const GnssSatBar &b = snapRaw.bars[topIdx[k]];
            const char gCh = (b.gnssId == 0)   ? 'G'
                             : (b.gnssId == 2) ? 'E'
                             : (b.gnssId == 3) ? 'B'
                             : (b.gnssId == 6) ? 'R'
                                               : '?';
            off += (size_t)snprintf(topBuf + off, sizeof(topBuf) - off,
                                    "%s%c%u:%u", (k > 0) ? "," : "", gCh,
                                    (unsigned)b.svId, (unsigned)b.cno);
          }
        }
        Serial.printf(
            "[GNSS_EMI] txDrv=CAP0 fix=%d used=%u/%u cno=%u/%u "
            "pdop=%.2f hdop=%.2f hAcc=%.1fm ttff=%.1fs scr=%u%% led=%u%% "
            "cons=G%u/%u,E%u/%u,B%u/%u,R%u/%u top=[%s] "
            "rf=(ok=%d jSt=%u jInd=%u noise=%u agc=%u ant=%u/%u)\n",
            snapFix ? 1 : 0, (unsigned)snapUsed, (unsigned)snapTrk,
            (unsigned)snapRaw.cnoMax, (unsigned)snapRaw.cnoAvg,
            (double)snapRaw.pdop, (double)snapHdop, (double)snapRaw.hAccM,
            (double)snapRaw.ttffSec, (unsigned)snapScr, (unsigned)snapLed,
            (unsigned)snapRaw.gpsUsed, (unsigned)snapRaw.gpsTrk,
            (unsigned)snapRaw.galUsed, (unsigned)snapRaw.galTrk,
            (unsigned)snapRaw.bdsUsed, (unsigned)snapRaw.bdsTrk,
            (unsigned)snapRaw.gloUsed, (unsigned)snapRaw.gloTrk, topBuf,
            snapRaw.monRfValid ? 1 : 0, (unsigned)snapRaw.rfJamState,
            (unsigned)snapRaw.rfJamInd, (unsigned)snapRaw.rfNoisePerMS,
            (unsigned)snapRaw.rfAgcCnt, (unsigned)snapRaw.rfAntStatus,
            (unsigned)snapRaw.rfAntPower);
      } else if (ch == 'D' || ch == 'd') {
        s_fwUpdateRebootReq.store(true, std::memory_order_release);
      } else if (ch == 'P' || ch == 'p') {
        handleSerialTrackUpload();
      } else if (ch == 'L' || ch == 'l') {
        handleSerialTrackList();
      } else if (ch == 'K' || ch == 'k') {
        handleSerialTrackDownload();
      } else if (ch == 'X' || ch == 'x') {
        handleSerialStressCmd();
      } else if (ch == 'M' || ch == 'm') {
        bool opened = false;
        if (xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
          if (s_imuCalStep > 0) {
            s_imuCalStep = 0;
            s_imuCalCaptureReq = false;
          } else {
            startImuCalibrationLocked();
            opened = true;
          }
          xSemaphoreGive(xDataMutex);
        }
        Serial.printf("[IMU_CAL] wizard=%d\n", opened ? 1 : 0);
      }
    }
  }
  s_loopStage = 2;
  checkHardwareButtons();
  pollTouchInput();
  s_loopStage = 3;
  if (!s_sleepRequested) {
    drainDeferredBleOps();
  }
  if (s_sleepConfirmArmed && xDataMutex &&
      xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(3)) == pdTRUE) {
    if (!S.menuOpen || S.menuTab != TAB_SYSTEM ||
        S.menuFocusIdx != SYS_IDX_SLEEP) {
      s_sleepConfirmArmed = false;
    }
    xSemaphoreGive(xDataMutex);
  }

  s_loopStage = 4;
  if (!hCore1FsBgTask) {
    if (RecceEngine::instance().consumePendingExport()) {
      RecceEngine::instance().exportAllFormatsToSd(&s_sleepPhaseFlag);
    }
    RecceEngine::instance().processPendingFsOps(&s_sleepPhaseFlag);
  }
  {
    char linkedStageId[20] = "";
    if (RecceEngine::instance().consumePendingLinkedStageId(
            linkedStageId, sizeof(linkedStageId))) {
      TrackSessionManager::instance().requestSelectTrackById(
          linkedStageId, /*skipRecceReload=*/true);
    }
  }
  if (s_clearFaultsReq) {
    s_clearFaultsReq = false;
    clearFaultsNvs();
    showHudToast(S.uiLang == LANG_ES ? "CONTADORES FALLO BORRADOS"
                                     : "FAULT COUNTERS CLEARED",
                 COLOR_CYAN, 1100);
  }
  if (s_saveBattNvsReq) {
    s_saveBattNvsReq = false;
    saveBattNvs();
  }
  if (s_saveFaultsReq) {
    s_saveFaultsReq = false;
    saveFaultsNvs();
  }
  if (s_fwUpdateRebootReq.load(std::memory_order_acquire)) {
    enterFirmwareUpdateBootloader();
    return;
  }
  if (s_sleepRequested) {
    enterDeepSleep();
    return;
  }

  HudDisplayNote dispNote = {};
  bool haveSnap = false;
  bool goSleep = false;
  bool dragActiveRender = false;
  bool frameSubmitted = false;

  s_loopStage = 5;
  if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(15)) == pdTRUE) {
    PhoneCmdMsg remoteCmd;
    while (BleRadioCoordinator::instance().popPhoneRemoteCmd(remoteCmd)) {
      hudDispatchPhoneRemoteCmd(remoteCmd.opcode, remoteCmd.arg);
    }

    uint32_t now = millis();
    uint32_t dtMs = max<uint32_t>(1U, now - lastFrameMs);
    lastFrameMs = now;
    S.hudFps = S.hudFps * 0.90f + (1000.0f / (float)dtMs) * 0.10f;
    if (AudioEngine::instance().isAudioProbeDone()) {
      S.audioProbeDone = true;
      S.audioOk = AudioEngine::instance().isMicHardwareOnline();
    }
    stepBootPowerPhaseLocked((float)dtMs * 0.001f);
    stepScreenTimeoutLocked((float)dtMs * 0.001f, (s_fDragKind != FDRAG_NONE));
    if (s_imuCalStep >= 1 && s_imuCalStep <= 3 && s_imuCalSampleReady) {
      processImuCalCaptureLocked();
    }
    stepSensorAlarmPopup((float)dtMs * 0.001f);
    stepAlarmDemoLoopLocked(now, (s_touchCalStep > 0 || s_imuCalStep > 0));
    {
      const float dtSec = (float)dtMs * 0.001f;
      // 10Hz text refresh cap for crisp readable hundredths/deltas (bar stays
      // 25Hz)
      const uint32_t bucket10 = now / 100UL;
      if (!s_text10HzValid || bucket10 != s_text10HzBucket ||
          S.runState != STATE_RUNNING) {
        s_text10HzBucket = bucket10;
        s_latchedDeltaSec = S.deltaSec;
        s_latchedElapsedSec = S.elapsedSec;
        s_text10HzValid = true;
      }

      // Global short-popup scaler (snappy 450..1050ms toasts across all
      // modules)
      static uint32_t s_lastScaledToastExp = 0;
      if (S.toastExpireMs != 0 && S.toastExpireMs != s_lastScaledToastExp) {
        const int32_t remMs = (int32_t)(S.toastExpireMs - now);
        if (remMs > 450) {
          const uint32_t shortDur =
              constrain(((uint32_t)remMs * 50UL) / 100UL, 450UL, 1050UL);
          S.toastExpireMs = now + shortDur;
        }
        s_lastScaledToastExp = S.toastExpireMs;
      }

      // Pit-Lane Pre-Flight Bar hysteresis (<10 km/h show, >=15 km/h hide)
      if (S.speedKph >= 15.0f) {
        s_preflightVisible = false;
      } else if (S.speedKph < 10.0f) {
        s_preflightVisible = true;
      }

      // Driver Handover Reminder / Swap Menu:
      //  - Normal Track Mode: on boot (first PHASE_RUN) or >=30s stopped in pits
      //  - Friends Mode: >=30s stopped while idle auto-opens Driver Swap menu
      const StageDef uxSt = hudResolveStage(S);
      if (S.powerPhase == PHASE_RUN && uxSt.type == TYPE_TRACK &&
          S.friendsModeLocked) {
        s_handoverPromptActive = false;
        if (S.speedKph >= 15.0f) {
          s_handoverDismissed = false;
          s_handoverStillSec = 0.0f;
        } else if (S.speedKph < 3.0f && S.runState != STATE_RUNNING &&
                   !S.pitOverlayOpen && !s_handoverDismissed &&
                   !isAnyModalOverlayOpenLocked(now)) {
          s_handoverStillSec += dtSec;
          if (s_handoverStillSec >= 30.0f) {
            S.pitOverlayOpen = true;
            S.pitTab = PIT_TAB_DRIVERS;
            S.friendsOverlayTab = 0;
            S.pitFocusIdx = (int8_t)S.activeDriverIdx;
            s_handoverDismissed = true;
            s_handoverStillSec = 0.0f;
            AudioEngine::instance().enqueueTone(1480, 35, 0.25f, 2, 40, false);
          }
        }
      } else if (g_granularCfg.autoPopupsOn && S.powerPhase == PHASE_RUN &&
                 uxSt.type == TYPE_TRACK && !S.friendsModeLocked) {
        if (!s_handoverBootPrimed) {
          s_handoverBootPrimed = true;
          s_handoverPromptActive = true;
          s_handoverDismissed = false;
          s_handoverStillSec = 0.0f;
        }
        if (S.speedKph >= 15.0f) {
          s_handoverPromptActive = false;
          s_handoverDismissed = false;
          s_handoverStillSec = 0.0f;
        } else if (S.speedKph < 3.0f && S.runState != STATE_RUNNING) {
          s_handoverStillSec += dtSec;
          if (s_handoverStillSec >= 30.0f && !s_handoverDismissed) {
            s_handoverPromptActive = true;
          }
        }
      } else {
        s_handoverPromptActive = false;
      }

      if (s_showModeActive) {
        stepTrackShowModeLocked(dtSec);
      }

      if (s_reassignPickerOpen && S.speedKph >= 8.0f && !s_showModeActive) {
        s_reassignPickerOpen = false;
      }

      // Automatic Pit-In Stint Summary Card (10s at <2 km/h after >=1 timed lap)
      stepPitRecapAutoPopupLocked(dtSec, uxSt.type, g_granularCfg.autoPopupsOn,
                                  isAnyModalOverlayOpenLocked(now));
    }
    if (isHudSevereAlertActive(now)) {
      noteUserActivityResetTimeoutLocked();
    }
    if (s_fDragKind != FDRAG_NONE && !s_touchDownLive && !s_fAnimActive) {
      // Self-heal if finger lifted while xDataMutex was momentarily contested
      releaseFingerDragLocked();
    }
    if (s_menuScroll.dragging && !s_touchDownLive) {
      s_menuScroll.dragging = false;
    }
    stepMenuScrollAnimLocked((float)dtMs * 0.001f);
    stepFingerDragAnimLocked((float)dtMs * 0.001f);
    dragActiveRender = (s_fDragKind != FDRAG_NONE);

    if (!dragActiveRender) {
      const StageDef curDispSt = hudResolveStage(S);
      dispNote = resolveActiveHudNote(curDispSt, S);
    }

    if (s_renderSnapPtr) {
      s_renderSnap = S;
      haveSnap = true;
    }
    goSleep = s_sleepRequested;
    xSemaphoreGive(xDataMutex);
  }

  if (goSleep) {
    enterDeepSleep();
    return;
  }
  drainDeferredBleOps();
#if HUD_LED_DRIVER_HD107S
#if HUD_LED_BENCH_DIAG_ON_BOOT
  static bool s_bootLedBenchDone = false;
  if (!s_bootLedBenchDone && millis() >= 3000UL) {
    s_bootLedBenchDone = true;
    s_ledBenchDiagReq = true;
  }
#endif
  if (s_ledBenchDiagReq) {
    s_ledBenchDiagReq = false;
    runStandaloneLedBenchDiag();
  }
#endif
  if (haveSnap && s_renderSnap.runState != STATE_STAGING_COUNTDOWN &&
      (s_renderSnap.runState != STATE_RUNNING ||
       s_renderSnap.speedKph < 5.0f)) {
    if (s_saveGranularReq.exchange(false, std::memory_order_acq_rel)) {
      GranularCfg snapCfg{};
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        snapCfg = g_granularCfg;
        xSemaphoreGive(xDataMutex);
      } else {
        snapCfg = g_granularCfg;
      }
      hud_granular::saveCfgNvs(snapCfg);
    }
  }
  if (haveSnap && s_renderSnap.runState != STATE_RUNNING &&
      s_renderSnap.runState != STATE_STAGING_COUNTDOWN) {
    if (s_saveSettingsReq.exchange(false, std::memory_order_acq_rel)) {
      saveSettingsNvs();
    }
  }
  if (!hCore1FsBgTask && s_backupCfgFsReq.load(std::memory_order_acquire) &&
      S.littleFsOk && S.powerPhase != PHASE_SLEEP &&
      (!haveSnap || s_renderSnap.runState == STATE_IDLE)) {
    s_backupCfgFsReq.store(false, std::memory_order_release);
    (void)saveCalibrationBackupToLittleFs(true);
  }

  if (haveSnap) {
    static bool s_prevMenuOpenForFs = false;
    static bool s_prevInPitLaneForFs = false;
    const bool menuOpenNow = s_renderSnap.menuOpen;
    const bool inPitNow = s_renderSnap.track.inPitLane;
    const bool pitEntryEdge = (inPitNow && !s_prevInPitLaneForFs);
    const bool menuOpenEdge = (menuOpenNow && !s_prevMenuOpenForFs);
    s_prevMenuOpenForFs = menuOpenNow;
    s_prevInPitLaneForFs = inPitNow;
    if (pitEntryEdge || menuOpenEdge ||
        s_fsCacheRefreshReq.exchange(false, std::memory_order_acq_rel)) {
      hudRefreshLittleFsUsageCache();
      if (pitEntryEdge && xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(15)) == pdTRUE) {
        hudMaybeShowLowStorageToastLocked(S.uiLang == LANG_ES);
        xSemaphoreGive(xDataMutex);
      }
    }

    static bool s_dispAsleep = false;
    uint8_t oledPct =
        constrain(s_renderSnap.scrBrightPct, (uint8_t)5, (uint8_t)100);
    uint8_t brtVal = (uint8_t)constrain(
        (int)lroundf((float)oledPct * 255.0f / 100.0f), 13, 255);
    const float preDimSec = max(
        20.0f,
        (float)constrain((int)g_granularCfg.screenTimeoutSec, 30, 300) - 10.0f);
    if (!s_renderSnap.screenTimedOut &&
        s_renderSnap.screenIdleSec >= preDimSec) {
      brtVal = (uint8_t)max(13, (int)brtVal / 3);
    }
    if (s_renderSnap.thermalStressSec > 0.0f)
      brtVal = 255; // thermal stress: OLED at full brightness
    s_pendingAmoledBrt = brtVal;

#if HUD_TESTING_DISABLE_ERRORS
    static uint32_t s_lastDrawUs = 0;
#endif
    if (s_renderSnap.screenTimedOut) {
      if (!s_dispAsleep) {
        DisplayFastEngine::instance().waitIdle();
        amoled.setBrightness(0);
        amoled.disp_sleep();
        DisplayFastEngine::instance().invalidateBrightness();
        ledBus.clear(true);
        s_dispAsleep = true;
        hasVisualKey = false;
      }
      const hud_pure::ChargePopupState sleepChgSnap = hudGetChargePopupSnap();
      if (hud_pure::isChargePopupActive(sleepChgSnap, frameStartMs)) {
        // Screen-off USB-C plug-in: play 3s perimeter LED battery-charge gauge
        // while keeping the AMOLED panel completely asleep.
        const uint32_t elapsed =
            (uint32_t)(frameStartMs - sleepChgSnap.startMs);
        const bool isFull =
            (s_renderSnap.chgStatus == 3 && s_renderSnap.vbusPresent);
        renderChargeLedRingFrame(s_renderSnap.battPct, isFull, elapsed,
                                 CHARGE_INDICATOR_MS);
        ledBus.setBrightness(140);
        ledBus.show();
      } else {
        // Standby heartbeat while screen is off: blink top-center LED
        // (logical 4) for 250 ms every 5000 ms (soft emerald while actively
        // charging, cyan otherwise; zero SPI traffic between edges).
        const bool sleepPulseOn = ((frameStartMs % 5000UL) < 250UL);
        for (int i = 0; i < TOTAL_LEDS; i++) {
          leds[i] = HudRgb(0, 0, 0);
        }
        if (sleepPulseOn) {
          const bool sleepActChg =
              s_renderSnap.vbusPresent && s_renderSnap.battPresent &&
              !s_renderSnap.chargeDisabled && s_renderSnap.chgStatus != 3;
          leds[4] = sleepActChg ? HudRgb(0, 220, 90) : HudRgb(0, 180, 255);
        }
        ledBus.setBrightness(48);
        ledBus.show();
      }
    } else {
      if (s_dispAsleep) {
        DisplayFastEngine::instance().waitIdle();
        amoled.disp_wakeup();
        vTaskDelay(pdMS_TO_TICKS(120));
        // Keep brightness off until DisplayFastEngine pushes the freshly
        // rendered frame (avoids flashing stale HUD GRAM on wake).
        DisplayFastEngine::instance().invalidateBrightness();
        DisplayFastEngine::instance().requestFullRefresh();
        s_dispAsleep = false;
        hasVisualKey = false;
      }
      if (!s_renderSnap.menuOpen && s_menuSurf.buf != nullptr) {
        releaseMenuSurfBuf();
      }
      const bool menuHasOverlay =
          s_mountPickerOpen || s_quickLegendOpen || s_lapDebugOpen ||
          s_renderSnap.bleOverlayOpen || s_renderSnap.pitOverlayOpen ||
          s_renderSnap.gpsDebugOpen || s_touchCalStep > 0 || s_imuCalStep > 0 ||
          s_renderSnap.alarmPopupVisible || s_renderSnap.ignSleepActive ||
          !s_renderSnap.faultBannerDismissed ||
          isHudSevereAlertActive(frameStartMs) ||
          (s_renderSnap.toastText[0] != '\0' &&
           frameStartMs < s_renderSnap.toastExpireMs) ||
          s_renderSnap.activeHoldBtn >= 0;
      const bool menuScrollMoving =
          (s_menuScroll.dragging || fabsf(s_menuScroll.velY) > 10.0f ||
           s_menuScroll.animTargetActive);
      const bool menuFastScrollActive =
          !dragActiveRender && s_renderSnap.menuOpen &&
          !(s_renderSnap.menuTab == TAB_STAGES &&
            s_renderSnap.menuFocusIdx == STAGE_COUNT) &&
          !menuHasOverlay && menuScrollMoving && s_menuSurf.valid &&
          s_menuSurf.chromeSynced && s_menuSurf.tab == s_renderSnap.menuTab;

      if (dragActiveRender) {
        s_menuSurf.chromeSynced = false;
        hasVisualKey = false; // Force clean full sync once drag finishes
        const int16_t curDragPx = (int16_t)lroundf(s_fDragOff);
        if ((s_touchDownLive && !s_fAnimActive) ||
            curDragPx != lastDragCompOff ||
            (uint8_t)s_fDragKind != lastDragCompKind) {
          lastDragCompKind = (uint8_t)s_fDragKind;
#if HUD_TESTING_DISABLE_ERRORS
          uint32_t tDraw0 = micros();
#endif
          renderFingerDragComposite(brtVal);
          lastDragCompOff = (int16_t)lroundf(s_fDragOff);
          frameSubmitted = true;
#if HUD_TESTING_DISABLE_ERRORS
          s_lastDrawUs = micros() - tDraw0;
#endif
        }
      } else if (menuFastScrollActive) {
        lastDragCompKind = 255;
#if HUD_TESTING_DISABLE_ERRORS
        uint32_t tDraw0 = micros();
#endif
        if (renderMenuFastScrollDirect(s_renderSnap, brtVal)) {
          frameSubmitted = true;
          lastVisualKey = calcUiVisualKey(s_renderSnap, frameStartMs);
          hasVisualKey = true;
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
          if (!s_renderSnap.menuOpen || menuHasOverlay) {
            s_menuSurf.chromeSynced = false;
          }
#if HUD_TESTING_DISABLE_ERRORS
          uint32_t tDraw0 = micros();
#endif
          s_loopStage = 6;
          renderDisplayFrame(s_renderSnap, dispNote);
          if (menuHasOverlay || !s_renderSnap.menuOpen) {
            s_menuSurf.chromeSynced = false;
          }
          frameSubmitted = true;
#if HUD_TESTING_DISABLE_ERRORS
          s_lastDrawUs = micros() - tDraw0;
#endif
        }
      }
      s_loopStage = 7;
      updateHardwareLeds(s_renderSnap);
    }

#if HUD_TESTING_DISABLE_ERRORS
    static uint32_t s_lastBenchLogMs = 0;
    if ((frameStartMs - s_lastBenchLogMs) >= 2000UL) {
      s_lastBenchLogMs = frameStartMs;
      Serial.printf("[BENCH] up=%lus fps=%.1f drawUs=%lu cmpUs=%lu waitUs=%lu "
                    "teWaitUs=%lu txUs=%lu dirty=%u/%u spi=%uM te=%.1fHz "
                    "teCnt=%lu cal=%u rst=%d view=%u\n",
                    (unsigned long)(frameStartMs / 1000UL),
                    (double)s_renderSnap.hudFps, (unsigned long)s_lastDrawUs,
                    (unsigned long)DisplayFastEngine::instance().lastCmpUs(),
                    (unsigned long)DisplayFastEngine::instance().lastWaitUs(),
                    (unsigned long)DisplayFastEngine::instance().lastTeWaitUs(),
                    (unsigned long)DisplayFastEngine::instance().lastTxUs(),
                    (unsigned)DisplayFastEngine::instance().lastDirtyStrips(),
                    (unsigned)DisplayFastEngine::STRIP_COUNT,
                    (unsigned)DisplayFastEngine::instance().spiClockMhz(),
                    (double)DisplayFastEngine::instance().teHz(),
                    (unsigned long)DisplayFastEngine::instance().teBlankCount(),
                    s_touchCal.valid ? 1U : 0U, (int)esp_reset_reason(),
                    (unsigned)s_renderSnap.activeView);
    }
#endif
  }

  const uint32_t frameSpentMs = millis() - frameStartMs;
  const bool menuAnimActive =
      (haveSnap && s_renderSnap.menuOpen &&
       (s_menuScroll.dragging || fabsf(s_menuScroll.velY) > 10.0f ||
        s_menuScroll.animTargetActive));
  if (dragActiveRender || menuAnimActive) {
    // Hardware TE VSync inside DisplayFastEngine paces active drags/scrolls at
    // 60 Hz; yield a full tick when no frame was submitted so IDLE1 is never
    // starved.
    if (frameSubmitted) {
      taskYIELD();
    } else {
      vTaskDelay(1);
    }
    return;
  }
  uint32_t frameWaitMs = 16UL;
  if (s_touchDownLive || s_tpIrqLatched) {
    frameWaitMs = 1UL;
  } else if (frameSubmitted) {
    frameWaitMs = (frameSpentMs < 14UL) ? (14UL - frameSpentMs) : 1UL;
  } else if (haveSnap && s_renderSnapPtr &&
             s_renderSnap.runState == STATE_IDLE &&
             s_renderSnap.speedKph < 2.0f && !s_renderSnap.menuOpen &&
             !s_renderSnap.recce.active && !s_renderSnap.bleOverlayOpen &&
             !s_renderSnap.pitOverlayOpen && !s_renderSnap.gpsDebugOpen) {
    frameWaitMs = (frameSpentMs < 10UL) ? (10UL - frameSpentMs) : 1UL;
  } else {
    frameWaitMs = (frameSpentMs < 16UL) ? (16UL - frameSpentMs) : 1UL;
  }
  s_loopStage = 8;
  vTaskDelay(pdMS_TO_TICKS(frameWaitMs));
}
