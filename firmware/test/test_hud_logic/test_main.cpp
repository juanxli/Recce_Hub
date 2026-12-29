#include <unity.h>
#include <math.h>
#include <string.h>

#include "hud_granular_cfg.h"
#include "hud_logic_pure.h"
#include "hud_i18n.h"
#include "codriver_soundbank.h"

void setUp(void) {}
void tearDown(void) {}

void test_isotp_reassembly_single_and_multiframe(void) {
    uint8_t out[96];
    const size_t nSingle = hud_pure::reassembleIsoTpPayload("41 0C 1A F8\r\n", out, sizeof(out));
    TEST_ASSERT_EQUAL_UINT32(4, (uint32_t)nSingle);
    TEST_ASSERT_EQUAL_HEX8(0x41, out[0]);
    TEST_ASSERT_EQUAL_HEX8(0x0C, out[1]);
    TEST_ASSERT_EQUAL_HEX8(0x1A, out[2]);
    TEST_ASSERT_EQUAL_HEX8(0xF8, out[3]);

    const char* multi =
        "026\r\n"
        "0: 62 01 01 FF F7 27\r\n"
        "1: 0A 80 00 00 10 00 84\r\n"
        "2: 0E 20 00 00 00 00 00\r\n";
    const size_t nMulti = hud_pure::reassembleIsoTpPayload(multi, out, sizeof(out));
    TEST_ASSERT_EQUAL_UINT32(20, (uint32_t)nMulti);
    TEST_ASSERT_EQUAL_HEX8(0x62, out[0]);
    TEST_ASSERT_EQUAL_HEX8(0x01, out[1]);
    TEST_ASSERT_EQUAL_HEX8(0x01, out[2]);
    TEST_ASSERT_EQUAL_HEX8(0x20, out[14]);
}

void test_pid_supported_bitmask(void) {
    // 0x80000001 -> PID 0x01 (bit 31) and PID 0x20 (bit 0)
    // 0x40000000 -> PID 0x22 (bit 30 in range 0x21..0x40)
    // 0x00000002 -> PID 0x5F (bit 1 in range 0x41..0x60)
    const uint32_t m01 = 0x80000001UL;
    const uint32_t m21 = 0x40000000UL;
    const uint32_t m41 = 0x00000002UL;
    TEST_ASSERT_TRUE(hud_pure::isPidSupportedInMap(0x01, m01, m21, m41));
    TEST_ASSERT_TRUE(hud_pure::isPidSupportedInMap(0x20, m01, m21, m41));
    TEST_ASSERT_FALSE(hud_pure::isPidSupportedInMap(0x0C, m01, m21, m41));
    TEST_ASSERT_TRUE(hud_pure::isPidSupportedInMap(0x22, m01, m21, m41));
    TEST_ASSERT_TRUE(hud_pure::isPidSupportedInMap(0x5F, m01, m21, m41));
    TEST_ASSERT_FALSE(hud_pure::isPidSupportedInMap(0x61, m01, m21, m41));
}

void test_dtc_decode_can_and_legacy_dedup_and_zero_skip(void) {
    char codes[8][8] = {};
    size_t count = 0;
    bool sawResp = false;

    // ISO 15765 CAN Mode 03: length 0x06, service 0x43, count 0x02, P0300 (03 00), P0524 (05 24)
    const uint8_t canResp[] = { 0x06, 0x43, 0x02, 0x03, 0x00, 0x05, 0x24 };
    hud_pure::decodeDtcCodesFromBytes(canResp, sizeof(canResp), 0x43, codes, 8, count, sawResp, true);
    TEST_ASSERT_TRUE(sawResp);
    TEST_ASSERT_EQUAL_UINT32(2, (uint32_t)count);
    TEST_ASSERT_EQUAL_STRING("P0300", codes[0]);
    TEST_ASSERT_EQUAL_STRING("P0524", codes[1]);

    // Second ECU block repeats P0524, includes 0x0000 padding, adds U0100 (C1 00)
    const uint8_t ecu2Resp[] = { 0x43, 0x05, 0x24, 0x00, 0x00, 0xC1, 0x00 };
    hud_pure::decodeDtcCodesFromBytes(ecu2Resp, sizeof(ecu2Resp), 0x43, codes, 8, count, sawResp, false);
    TEST_ASSERT_EQUAL_UINT32(3, (uint32_t)count);
    TEST_ASSERT_EQUAL_STRING("U0100", codes[2]);
}

void test_hyundai_220101_valid_and_invalid(void) {
    uint8_t frame[36] = {};
    frame[0] = 0x62;
    frame[1] = 0x01;
    frame[2] = 0x01;
    uint8_t* d = frame + 3;
    d[4] = 156;            // 78.0% SoC
    d[10] = 0xFE; d[11] = 0x0C; // -500 deciA = -50.0 A
    d[12] = 0x1E; d[13] = 0x78; // 7800 deciV = 780.0 V
    d[14] = 28;            // 28 C
    d[23] = 190;           // maxCell = 3800 mV
    d[25] = 188;           // minCell = 3760 mV => delta = 40 mV
    d[29] = 142;           // 14.2 V aux

    hud_pure::HyundaiEvMetrics m = {};
    TEST_ASSERT_TRUE(hud_pure::decodeHyundai220101(frame, sizeof(frame), m));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 78.0f, m.socPct);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 780.0f, m.hvV);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, -50.0f, m.currA);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, -39.0f, m.packKw);
    TEST_ASSERT_EQUAL_INT(28, m.maxCellC);
    TEST_ASSERT_EQUAL_UINT16(40, m.deltaMv);
    TEST_ASSERT_TRUE(m.aux12Valid);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 14.2f, m.aux12v);

    // Out-of-range HV voltage (< 180 V) must be rejected
    d[12] = 0x00; d[13] = 0x64;
    TEST_ASSERT_FALSE(hud_pure::decodeHyundai220101(frame, sizeof(frame), m));
}

void test_vw_meb_22028c_valid_and_invalid(void) {
    const uint8_t okFrame[5] = { 0x62, 0x02, 0x8C, 205, 0x00 }; // 82.0%
    float soc = 0.0f;
    TEST_ASSERT_TRUE(hud_pure::decodeVwMeb22028C(okFrame, sizeof(okFrame), soc));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 82.0f, soc);

    const uint8_t badSoc[5] = { 0x62, 0x02, 0x8C, 255, 0x00 }; // 102% > 100
    TEST_ASSERT_FALSE(hud_pure::decodeVwMeb22028C(badSoc, sizeof(badSoc), soc));
}

void test_menger_curvature_cases(void) {
    float k = 0.0f;
    // Straight collinear line -> curvature ~ 0
    TEST_ASSERT_TRUE(hud_pure::computeMengerCurvature(0.0f, 0.0f, 10.0f, 0.0f, 20.0f, 0.0f, k));
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, 0.0f, k);

    // Circle of radius R = 50m centered at (0, 50): (0,0), (50*sin(t), 50-50*cos(t)) -> k = +1/50 = 0.02
    const float R = 50.0f;
    const float a2 = 0.25f;
    const float a3 = 0.50f;
    TEST_ASSERT_TRUE(hud_pure::computeMengerCurvature(
        0.0f, 0.0f,
        R * sinf(a2), R * (1.0f - cosf(a2)),
        R * sinf(a3), R * (1.0f - cosf(a3)),
        k));
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 1.0f / R, k);

    // Too-short chord (< 2m leg) rejected
    TEST_ASSERT_FALSE(hud_pure::computeMengerCurvature(0.0f, 0.0f, 1.0f, 0.0f, 5.0f, 0.0f, k));
}

void test_drag_interp_linear_clamped(void) {
    // Crossing 100.584m between (95m, 4.0s) and (105m, 5.0s) -> 4.5584s
    const float tMid = hud_pure::interpLinearClamped(4.0f, 5.0f, 95.0f, 105.0f, 100.584f, 0.001f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 4.5584f, tMid);

    // Out-of-bounds target clamps cleanly to [prevVal, currVal]
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 4.0f, hud_pure::interpLinearClamped(4.0f, 5.0f, 95.0f, 105.0f, 80.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 5.0f, hud_pure::interpLinearClamped(4.0f, 5.0f, 95.0f, 105.0f, 120.0f));
}

void test_ble_exponential_backoff(void) {
    TEST_ASSERT_EQUAL_UINT32(4000UL, hud_pure::bleBackoffMs(0));
    TEST_ASSERT_EQUAL_UINT32(4000UL, hud_pure::bleBackoffMs(1));
    TEST_ASSERT_EQUAL_UINT32(8000UL, hud_pure::bleBackoffMs(2));
    TEST_ASSERT_EQUAL_UINT32(15000UL, hud_pure::bleBackoffMs(3));
    TEST_ASSERT_EQUAL_UINT32(30000UL, hud_pure::bleBackoffMs(4));
    TEST_ASSERT_EQUAL_UINT32(30000UL, hud_pure::bleBackoffMs(10));
}

void test_soundbank_parse_modifiers_to_cues(void) {
    RallyCueId cues[16];
    size_t count = 0;
    bool hasDanger = false, hasCaution = false, hasSquare = false;

    parsePacenoteModifierText("SQUARE · DON'T CUT · FLAT OVER CREST · CAUTION · 200 TO FINISH",
                              cues, 16, count, hasDanger, hasCaution, hasSquare, true);
    TEST_ASSERT_TRUE(hasSquare);
    TEST_ASSERT_TRUE(hasCaution);
    TEST_ASSERT_FALSE(hasDanger);
    TEST_ASSERT_EQUAL_UINT32(6, (uint32_t)count);
    TEST_ASSERT_EQUAL(CUE_DONT_CUT, cues[0]);
    TEST_ASSERT_EQUAL(CUE_FLAT, cues[1]);
    TEST_ASSERT_EQUAL(CUE_OVER_CREST, cues[2]);
    TEST_ASSERT_EQUAL(CUE_CAUTION, cues[3]);
    TEST_ASSERT_EQUAL(CUE_D_200, cues[4]);
    TEST_ASSERT_EQUAL(CUE_FLYING_FINISH, cues[5]);

    count = 0;
    hasDanger = hasCaution = hasSquare = false;
    parsePacenoteModifierText("DANGER JUMP", cues, 16, count, hasDanger, hasCaution, hasSquare, false);
    TEST_ASSERT_TRUE(hasDanger);
    TEST_ASSERT_EQUAL_UINT32(2, (uint32_t)count);
    TEST_ASSERT_EQUAL(CUE_DANGER, cues[0]);
    TEST_ASSERT_EQUAL(CUE_JUMP, cues[1]);
}

void test_utf8_spanish_glyph_decoder(void) {
    const char* s = "A\xC2\xB0\xC2\xB7\xC2\xA1\xC2\xBF"
                    "\xC3\x81\xC3\x89\xC3\x8D\xC3\x91\xC3\x93\xC3\x9A\xC3\x9C"
                    "\xC3\xA1\xC3\xA9\xC3\xAD\xC3\xB1\xC3\xB3\xC3\xBA\xC3\xBC"
                    "Z";
    const char* p = s;
    const uint8_t expected[] = {
        'A', 127, 128, 129, 130,
        131, 132, 133, 134, 135, 136, 137,
        138, 139, 140, 141, 142, 143, 144,
        'Z', 0
    };
    for (size_t i = 0; i < sizeof(expected); i++) {
        uint8_t got = hud_pure::decodeUtf8FontCode(p);
        TEST_ASSERT_EQUAL_UINT8(expected[i], got);
    }

    // Lone high byte must not hang and advances safely
    const char bad[2] = { (char)0xFF, '\0' };
    const char* bp = bad;
    (void)hud_pure::decodeUtf8FontCode(bp);
    TEST_ASSERT_EQUAL_UINT8(0, hud_pure::decodeUtf8FontCode(bp));
}

void test_gate_line_2d_and_crossing_interpolation(void) {
    // Heading 0 deg (North) at lat=40.617, lon=-3.585, halfWidth=15m
    const hud_pure::GateLine2D gate = hud_pure::makePerpGateFromPoint(40.617, -3.585, 0.0f, 15.0f);
    TEST_ASSERT_TRUE(gate.valid);
    TEST_ASSERT_TRUE(gate.hasHeading);
    TEST_ASSERT_TRUE(fabs(gate.lonA - gate.lonB) > 0.0001);
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, (float)gate.latA, (float)gate.latB);

    // Move due North across gate midpoint from t=10.00s to t=10.10s (10 Hz fix, ~4.42m = 159 km/h)
    float crossT = 0.0f;
    float frac = 0.0f;
    const bool hit = hud_pure::checkGateCrossing2D(
        40.61698, -3.585, 10.00f,
        40.61702, -3.585, 10.10f,
        gate, crossT, frac);
    TEST_ASSERT_TRUE(hit);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 0.50f, frac);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, 10.05f, crossT);

    // Opposite heading crossing (due South through Northbound gate) must be rejected
    const bool revHit = hud_pure::checkGateCrossing2D(
        40.61702, -3.585, 11.00f,
        40.61698, -3.585, 11.10f,
        gate, crossT, frac);
    TEST_ASSERT_FALSE(revHit);

    // Missed gate far to the East must be rejected
    const bool missHit = hud_pure::checkGateCrossing2D(
        40.61698, -3.5840, 12.00f,
        40.61702, -3.5840, 12.10f,
        gate, crossT, frac);
    TEST_ASSERT_FALSE(missHit);
}

void test_gate_crossing_teleport_and_extra_width_cap(void) {
    const double lat0 = 40.617;
    const double lon0 = -3.585;
    const double lonScale = 111320.0 * cos(lat0 * 0.01745329251994329577);
    const hud_pure::GateLine2D gate = hud_pure::makePerpGateFromPoint(lat0, lon0, 0.0f, 15.0f);
    float crossT = 0.0f;
    float frac = 0.0f;

    // Step just under 18.0 m (~17.69 m) accepted
    TEST_ASSERT_TRUE(hud_pure::checkGateCrossing2D(
        40.61692, lon0, 10.00f,
        40.61708, lon0, 10.10f,
        gate, crossT, frac));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 0.50f, frac);

    // Teleport steps > 18.0 m (~18.79 m and ~22.11 m) strictly rejected
    TEST_ASSERT_FALSE(hud_pure::checkGateCrossing2D(
        40.616915, lon0, 10.00f,
        40.617085, lon0, 10.10f,
        gate, crossT, frac));
    TEST_ASSERT_FALSE(hud_pure::checkGateCrossing2D(
        40.61690, lon0, 10.00f,
        40.61710, lon0, 10.10f,
        gate, crossT, frac));

    // extraHalfWidthM cap at 0.25 * slen:
    // Gate halfWidth=5.0 m => slen=10.0 m => max extraFrac=0.25 (2.5 m) + base 0.02 (0.2 m)
    // => max capture distance from center = 5.0 + 2.7 = 7.7 m even when extraHalfWidthM=10.0 m.
    const hud_pure::GateLine2D narrowGate = hud_pure::makePerpGateFromPoint(lat0, lon0, 0.0f, 5.0f);
    const double lonEast74m = lon0 + 7.4 / lonScale;
    const double lonEast82m = lon0 + 8.2 / lonScale;
    const double lonWest82m = lon0 - 8.2 / lonScale;

    TEST_ASSERT_TRUE(hud_pure::checkGateCrossing2D(
        40.61698, lonEast74m, 20.00f,
        40.61702, lonEast74m, 20.10f,
        narrowGate, crossT, frac, 10.0f));
    TEST_ASSERT_FALSE(hud_pure::checkGateCrossing2D(
        40.61698, lonEast82m, 20.00f,
        40.61702, lonEast82m, 20.10f,
        narrowGate, crossT, frac, 10.0f));
    TEST_ASSERT_FALSE(hud_pure::checkGateCrossing2D(
        40.61698, lonWest82m, 20.00f,
        40.61702, lonWest82m, 20.10f,
        narrowGate, crossT, frac, 10.0f));
}

void test_classify_track_surface_pit_hairpin_hysteresis(void) {
    // Overlapping pit-exit / hairpin geometry (pitWidth=8m => pitHalfWidth=5m):
    // Point is slightly over main kerb (mainExcess=0.6m) and inside pit corridor (pitDist=3.5m).
    // On a flying lap (wasInPit=false), hysteresis keeps car onMainTrack=true, inPitCorridor=false.
    const hud_pure::TrackSurfaceClass overlapFlying =
        hud_pure::classifyTrackSurface(true, 4.5f, 0.6f, true, 3.5f, 8.0f, true, false);
    TEST_ASSERT_TRUE(overlapFlying.onMainTrack);
    TEST_ASSERT_FALSE(overlapFlying.inPitCorridor);

    // On the exact same coordinates while exiting pits (wasInPit=true), hysteresis keeps inPitCorridor=true.
    const hud_pure::TrackSurfaceClass overlapInPit =
        hud_pure::classifyTrackSurface(true, 4.5f, 0.6f, true, 3.5f, 8.0f, true, true);
    TEST_ASSERT_TRUE(overlapInPit.inPitCorridor);
    TEST_ASSERT_FALSE(overlapInPit.onMainTrack);

    // Even when closer to pit centerline (pitDist=2m vs mainCenter=6m), mainExcess=1.0m <= 1.2m
    // protects flying lap (wasInPit=false), while wasInPit=true retains pit corridor (1.0m > 0.2m).
    const hud_pure::TrackSurfaceClass edgeFlying =
        hud_pure::classifyTrackSurface(true, 6.0f, 1.0f, true, 2.0f, 8.0f, true, false);
    TEST_ASSERT_TRUE(edgeFlying.onMainTrack);
    TEST_ASSERT_FALSE(edgeFlying.inPitCorridor);

    const hud_pure::TrackSurfaceClass edgeInPit =
        hud_pure::classifyTrackSurface(true, 6.0f, 1.0f, true, 2.0f, 8.0f, true, true);
    TEST_ASSERT_TRUE(edgeInPit.inPitCorridor);
    TEST_ASSERT_FALSE(edgeInPit.onMainTrack);

    // Once merged cleanly onto main track (mainExcess=-2.0m <= 0.2m), wasInPit=true exits pit corridor.
    const hud_pure::TrackSurfaceClass mergedMain =
        hud_pure::classifyTrackSurface(true, 2.5f, -2.0f, true, 2.0f, 8.0f, true, true);
    TEST_ASSERT_TRUE(mergedMain.onMainTrack);
    TEST_ASSERT_FALSE(mergedMain.inPitCorridor);

    // Clearly entering pit lane (mainExcess=2.5m > 1.2m and pitDist+1.5m < mainCenter) enters pit corridor.
    const hud_pure::TrackSurfaceClass enterPit =
        hud_pure::classifyTrackSurface(true, 8.0f, 2.5f, true, 2.0f, 8.0f, true, false);
    TEST_ASSERT_TRUE(enterPit.inPitCorridor);
    TEST_ASSERT_FALSE(enterPit.onMainTrack);
}

void test_pose_fusion_2d_low_speed_hairpin_200ms_lag(void) {
    // Tight 45 km/h (12.5 m/s) R=15m hairpin (47.7 deg/s) with 200 ms delayed 10 Hz GNSS
    // verifies manual ekfGnssLagMs=200ms stays well inside HIST_CAP=64 (320ms @ 200Hz)
    // without cornering lag or outside-edge overshoot.
    hud_pure::TrackPoseFusion2D pf;
    const double lat0 = 40.6160;
    const double lon0 = -3.5840;
    const double kD2R = 0.01745329251994329577;
    const double lonScale = 111320.0 * cos(lat0 * kD2R);
    const double latScale = 111132.0;

    double tLat[900], tLon[900];
    float tHead[900];
    double curLat = lat0, curLon = lon0;
    float curHead = 0.0f;
    const float spdMps = 12.5f; // 45 km/h
    const float dt = 0.005f;
    const int lagTicks = 40; // 200 ms @ 200 Hz

    pf.setLockedYawSign(-1.0f);
    pf.updateGnss(curLat, curLon, curHead, spdMps, 1.2f, 0.200f, 1.2f);

    float maxFusedErrM = 0.0f;
    float maxRawLagErrM = 0.0f;
    for (int i = 0; i < 800; ++i) {
        // 1.0s straight North, then 3.0s tight 47.7 deg/s right-hand hairpin (~143 deg)
        const float turnDps = (i >= 200) ? 47.746f : 0.0f;
        const float kinLatG = (spdMps * (turnDps * (float)kD2R)) / 9.80665f;
        const float dH = turnDps * dt;
        const float midRad = (float)((curHead + 0.5f * dH) * kD2R);
        curLat += ((double)(spdMps * dt * cosf(midRad))) / latScale;
        curLon += ((double)(spdMps * dt * sinf(midRad))) / lonScale;
        curHead = hud_pure::TrackPoseFusion2D::wrap360(curHead + dH);
        tLat[i] = curLat;
        tLon[i] = curLon;
        tHead[i] = curHead;

        pf.predict(spdMps, -turnDps, dt, true, kinLatG);

        if (i >= lagTicks && (i % 20) == 0) {
            const int lagIdx = i - lagTicks;
            TEST_ASSERT_TRUE(pf.updateGnss(
                tLat[lagIdx], tLon[lagIdx], tHead[lagIdx], spdMps, 1.2f, 0.200f, 1.2f));
        }

        if (i >= 260) {
            const float fErr = hypotf(
                (float)((pf.fusedLon - curLon) * lonScale),
                (float)((pf.fusedLat - curLat) * latScale));
            if (fErr > maxFusedErrM) maxFusedErrM = fErr;

            const int lastGnssIdx = (i >= lagTicks) ? ((i / 20) * 20 - lagTicks) : 0;
            const float rErr = hypotf(
                (float)((tLon[lastGnssIdx] - curLon) * lonScale),
                (float)((tLat[lastGnssIdx] - curLat) * latScale));
            if (rErr > maxRawLagErrM) maxRawLagErrM = rErr;
        }
    }
    TEST_ASSERT_GREATER_THAN_FLOAT(2.2f, maxRawLagErrM);
    TEST_ASSERT_LESS_THAN_FLOAT(0.50f, maxFusedErrM);
}

void test_pose_fusion_2d_hairpin_exit_and_chicane_lag_alignment(void) {
    // Regression proof for time-aligning turn rate (predTurnDps) to t_now - effLag:
    // At 45 km/h (12.5 m/s) in a tight R=15 m hairpin (+47.75 deg/s) with 200 ms GNSS lag,
    // once the driver unwinds steering to 0 deg/s at hairpin exit (or reverses to -47.75 deg/s
    // in a chicane), the next 2 GNSS epochs (t_exit+50ms, t_exit+150ms) STILL represent the car
    // inside the right hairpin (t_obs = t_now - 200ms) and can carry outward tangent overshoot
    // (-2.2m left of predH) and lagging heading (-10 deg).
    const double lat0 = 40.6160;
    const double lon0 = -3.5840;
    const double kD2R = 0.01745329251994329577;
    const double lonScale = 111320.0 * cos(lat0 * kD2R);
    const double latScale = 111132.0;
    const float spdMps = 12.5f; // 45 km/h
    const float dt = 0.005f;
    const int lagTicks = 40; // 200 ms @ 200 Hz

    auto runTransition = [&](float postTurnDps, float& outMaxCrossErrM,
                             float& outMaxHeadErrDeg, float& outAbsGyroBiasDps) {
        hud_pure::TrackPoseFusion2D pf;
        double tLat[400], tLon[400];
        float tHead[400];
        double curLat = lat0, curLon = lon0;
        float curHead = 0.0f;

        pf.setLockedYawSign(-1.0f);
        pf.updateGnss(curLat, curLon, curHead, spdMps, 1.2f, 0.200f, 1.2f);

        outMaxCrossErrM = 0.0f;
        outMaxHeadErrDeg = 0.0f;
        // 0..239 (1.2s): tight +47.75 deg/s right hairpin
        // 240..319 (0.4s): exit straight (0 deg/s) or chicane reversal (-47.75 deg/s)
        for (int i = 0; i < 320; ++i) {
            const float turnDps = (i < 240) ? 47.746f : postTurnDps;
            const float kinLatG = (spdMps * (turnDps * (float)kD2R)) / 9.80665f;
            const float dH = turnDps * dt;
            const float midRad = (float)((curHead + 0.5f * dH) * kD2R);
            curLat += ((double)(spdMps * dt * cosf(midRad))) / latScale;
            curLon += ((double)(spdMps * dt * sinf(midRad))) / lonScale;
            curHead = hud_pure::TrackPoseFusion2D::wrap360(curHead + dH);
            tLat[i] = curLat;
            tLon[i] = curLon;
            tHead[i] = curHead;

            pf.predict(spdMps, -turnDps, dt, true, kinLatG);

            if (i >= lagTicks && (i % 20) == 0) {
                const int lagIdx = i - lagTicks;
                double obsLat = tLat[lagIdx];
                double obsLon = tLon[lagIdx];
                float obsHead = tHead[lagIdx];
                // Inject realistic outward tangent overshoot (-2.2m left of predH) and
                // lagging heading (-10 deg) on the two hairpin-exit epochs whose obs timestamp
                // (lagIdx < 240) is still inside the right hairpin after steering unwound/flipped.
                if (i >= 240 && lagIdx < 240) {
                    const float obsRad = (float)(tHead[lagIdx] * kD2R);
                    const float nE = cosf(obsRad);
                    const float nN = -sinf(obsRad);
                    obsLon += (double)(-2.2f * nE) / lonScale;
                    obsLat += (double)(-2.2f * nN) / latScale;
                    obsHead = hud_pure::TrackPoseFusion2D::wrap360(tHead[lagIdx] - 10.0f);
                }
                pf.updateGnss(obsLat, obsLon, obsHead, spdMps, 1.2f, 0.200f, 1.2f);
            }

            if (i >= 240 && i < 280) {
                const float eE = (float)((pf.fusedLon - curLon) * lonScale);
                const float eN = (float)((pf.fusedLat - curLat) * latScale);
                const float curRad = (float)(curHead * kD2R);
                const float crossErr = fabsf(eE * cosf(curRad) - eN * sinf(curRad));
                const float headErr = fabsf(hud_pure::TrackPoseFusion2D::wrap180(pf.headingDeg - curHead));
                if (crossErr > outMaxCrossErrM) outMaxCrossErrM = crossErr;
                if (headErr > outMaxHeadErrDeg) outMaxHeadErrDeg = headErr;
            }
            if (i == 279) {
                outAbsGyroBiasDps = fabsf(pf.gyroBiasDps);
            }
        }
    };

    // Case 1: Hairpin exit to straight (0 deg/s)
    float exitCrossErrM = 0.0f, exitHeadErrDeg = 0.0f, exitGyroBiasDps = 0.0f;
    runTransition(0.0f, exitCrossErrM, exitHeadErrDeg, exitGyroBiasDps);
    TEST_ASSERT_LESS_THAN_FLOAT(0.20f, exitCrossErrM);
    TEST_ASSERT_LESS_THAN_FLOAT(1.00f, exitHeadErrDeg);
    TEST_ASSERT_LESS_THAN_FLOAT(0.01f, exitGyroBiasDps);

    // Case 2: Tight chicane reversal (+47.75 -> -47.75 deg/s)
    float chicaneCrossErrM = 0.0f, chicaneHeadErrDeg = 0.0f, chicaneGyroBiasDps = 0.0f;
    runTransition(-47.746f, chicaneCrossErrM, chicaneHeadErrDeg, chicaneGyroBiasDps);
    TEST_ASSERT_LESS_THAN_FLOAT(0.20f, chicaneCrossErrM);
    TEST_ASSERT_LESS_THAN_FLOAT(1.00f, chicaneHeadErrDeg);
    TEST_ASSERT_LESS_THAN_FLOAT(0.01f, chicaneGyroBiasDps);
}

void test_pure_json_helpers_and_escape(void) {
    const char* sample =
        "{\"name\":\"Circuit \\\"Jarama\\\"\",\"length_km\":3.85,\"auto_sync\":false,"
        "\"sf\":{\"lat\":40.617,\"lon\":-3.585,\"heading\":16}}";

    char nameBuf[48] = "";
    TEST_ASSERT_TRUE(hud_pure::jsonGetString(sample, "name", nameBuf, sizeof(nameBuf)));
    TEST_ASSERT_EQUAL_STRING("Circuit \"Jarama\"", nameBuf);

    double lenKm = 0.0;
    TEST_ASSERT_TRUE(hud_pure::jsonGetDouble(sample, "length_km", lenKm));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 3.85f, (float)lenKm);

    bool autoSync = true;
    TEST_ASSERT_TRUE(hud_pure::jsonGetBool(sample, "auto_sync", autoSync));
    TEST_ASSERT_FALSE(autoSync);

    const char* sfObj = nullptr;
    size_t sfLen = 0;
    TEST_ASSERT_TRUE(hud_pure::jsonExtractObjectForKey(sample, "sf", sfObj, sfLen));
    double lon = 0.0;
    TEST_ASSERT_TRUE(hud_pure::jsonGetDoubleSpan(sfObj, sfLen, "lon", lon));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, -3.585f, (float)lon);

    char esc[32] = "";
    hud_pure::jsonEscapeCopy("A\"B\\C\nD", esc, sizeof(esc));
    TEST_ASSERT_EQUAL_STRING("A\\\"B\\\\C D", esc);
}

void test_format_lap_time_and_dual_best_and_slug(void) {
    char fmt[20] = "";
    hud_pure::formatLapTimeMs(102.456f, fmt, sizeof(fmt));
    TEST_ASSERT_EQUAL_STRING("1:42.456", fmt);

    hud_pure::formatLapTimeMs(48.12f, fmt, sizeof(fmt));
    TEST_ASSERT_EQUAL_STRING("48.120", fmt);

    hud_pure::formatLapTimeMs(0.0f, fmt, sizeof(fmt));
    TEST_ASSERT_EQUAL_STRING("--:--.---", fmt);

    float drvBest = 0.0f;
    float overallBest = 0.0f;
    bool newDrv = false;
    bool newOverall = false;

    // Invalid lap never updates bests
    hud_pure::evaluateDriverAndOverallBest(99.5f, false, drvBest, overallBest, newDrv, newOverall);
    TEST_ASSERT_FALSE(newDrv);
    TEST_ASSERT_FALSE(newOverall);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, drvBest);

    // First valid lap sets both driver and overall best
    hud_pure::evaluateDriverAndOverallBest(105.2f, true, drvBest, overallBest, newDrv, newOverall);
    TEST_ASSERT_TRUE(newDrv);
    TEST_ASSERT_TRUE(newOverall);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 105.2f, drvBest);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 105.2f, overallBest);

    // Second driver starts with drvBest = 0 while overallBest = 105.2 -> 106.0 beats personal best only
    float drv2Best = 0.0f;
    hud_pure::evaluateDriverAndOverallBest(106.0f, true, drv2Best, overallBest, newDrv, newOverall);
    TEST_ASSERT_TRUE(newDrv);
    TEST_ASSERT_FALSE(newOverall);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 106.0f, drv2Best);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 105.2f, overallBest);

    char slug[20] = "";
    hud_pure::sanitizeFileSlug("Circuito Jarama (S/F)", slug, sizeof(slug), 16);
    TEST_ASSERT_EQUAL_STRING("CIRCUITO_JARAMA", slug);
}

void test_i18n_catalog_integrity(void) {
    TEST_ASSERT_TRUE(STR_COUNT >= 315);
    for (uint16_t i = 0; i < STR_COUNT; i++) {
        TEST_ASSERT_NOT_NULL(kHudStrKeys[i]);
        TEST_ASSERT_TRUE(strlen(kHudStrKeys[i]) > 0);
        TEST_ASSERT_NOT_NULL(kHudStrEn[i]);
        TEST_ASSERT_TRUE(strlen(kHudStrEn[i]) > 0);
        TEST_ASSERT_NOT_NULL(kHudStrEs[i]);
        TEST_ASSERT_TRUE(strlen(kHudStrEs[i]) > 0);
        for (uint16_t j = i + 1; j < STR_COUNT; j++) {
            TEST_ASSERT_TRUE(strcmp(kHudStrKeys[i], kHudStrKeys[j]) != 0);
        }
    }
    HudI18n::instance().clearOverrides();
    TEST_ASSERT_EQUAL_STRING(kHudStrEn[STR_PIT_TITLE], hudTr(STR_PIT_TITLE, LANG_EN));
    TEST_ASSERT_EQUAL_STRING(kHudStrEs[STR_PIT_TITLE], hudTr(STR_PIT_TITLE, LANG_ES));
    TEST_ASSERT_EQUAL_STRING(kHudStrEn[STR_LANG_VAL], hudTr(STR_LANG_VAL, LANG_EN));
    TEST_ASSERT_EQUAL_STRING(kHudStrEs[STR_LANG_VAL], hudTr(STR_LANG_VAL, LANG_ES));
    TEST_ASSERT_EQUAL_STRING("3. USB/DATOS", hudTr(STR_PIT_TAB_SYNC, LANG_ES));
    TEST_ASSERT_EQUAL_STRING("EDIT PROFILE", hudTr(STR_EDIT_TAG, LANG_EN));
    TEST_ASSERT_EQUAL_STRING("EDITAR PERFIL", hudTr(STR_EDIT_TAG, LANG_ES));
    TEST_ASSERT_EQUAL_STRING("V. BOX: ON", hudTr(STR_INLAP_ON, LANG_ES));

    // Single-pass O(N) double-buffered override load & clear
    const char* ovJson = "{\"pit_title\":\"CUSTOM PIT\",\"unknown_key\":\"SKIP\",\"inlap_on\":\"BOX ON\"}";
    TEST_ASSERT_TRUE(HudI18n::instance().loadFromJsonBuffer(ovJson, strlen(ovJson), LANG_ES));
    TEST_ASSERT_EQUAL_STRING("CUSTOM PIT", hudTr(STR_PIT_TITLE, LANG_ES));
    TEST_ASSERT_EQUAL_STRING("BOX ON", hudTr(STR_INLAP_ON, LANG_ES));
    // Non-overridden ES key falls back to compiled table; EN unaffected
    TEST_ASSERT_EQUAL_STRING("3. USB/DATOS", hudTr(STR_PIT_TAB_SYNC, LANG_ES));
    TEST_ASSERT_EQUAL_STRING("TRACK-DAY & PIT HUB", hudTr(STR_PIT_TITLE, LANG_EN));
    HudI18n::instance().clearOverrides();
    TEST_ASSERT_EQUAL_STRING("BOXES Y PISTA", hudTr(STR_PIT_TITLE, LANG_ES));

    // Malformed JSON containing stray closing brackets must terminate cleanly (no infinite loop)
    const char* badI18n = "{] \"pit_title\":\"SHOULD_NOT_HANG\"}";
    (void)HudI18n::instance().loadFromJsonBuffer(badI18n, strlen(badI18n), LANG_EN);
    HudI18n::instance().clearOverrides();
}

void test_null_island_and_mode_filtered_views(void) {
    TEST_ASSERT_TRUE(hud_pure::isNullIslandCoord(0.0, 0.0));
    TEST_ASSERT_TRUE(hud_pure::isNullIslandCoord(0.00005, -0.00005));
    TEST_ASSERT_TRUE(hud_pure::isNullIslandCoord(NAN, -3.585));
    TEST_ASSERT_TRUE(hud_pure::isNullIslandCoord(40.617, INFINITY));
    TEST_ASSERT_FALSE(hud_pure::isNullIslandCoord(40.617, -3.585));
    TEST_ASSERT_FALSE(hud_pure::isNullIslandCoord(0.0, -3.585));

    // DASH (stageType=3): [0, 3, 4]
    TEST_ASSERT_EQUAL_UINT8(3, hud_pure::nextDrivingView(0, 3, +1));
    TEST_ASSERT_EQUAL_UINT8(4, hud_pure::nextDrivingView(3, 3, +1));
    TEST_ASSERT_EQUAL_UINT8(0, hud_pure::nextDrivingView(4, 3, +1));
    TEST_ASSERT_EQUAL_UINT8(4, hud_pure::nextDrivingView(0, 3, -1));
    TEST_ASSERT_EQUAL_UINT8(0, hud_pure::nextDrivingView(2, 3, +1)); // invalid view resets to 0

    // TRACK (stageType=1): [0, 1, 3, 4] (skips View 2)
    TEST_ASSERT_EQUAL_UINT8(1, hud_pure::nextDrivingView(0, 1, +1));
    TEST_ASSERT_EQUAL_UINT8(3, hud_pure::nextDrivingView(1, 1, +1));
    TEST_ASSERT_EQUAL_UINT8(4, hud_pure::nextDrivingView(3, 1, +1));
    TEST_ASSERT_EQUAL_UINT8(0, hud_pure::nextDrivingView(4, 1, +1));
    TEST_ASSERT_EQUAL_UINT8(1, hud_pure::nextDrivingView(3, 1, -1));

    // RALLY (0) & DRAG (2): [0, 1, 2, 3, 4]
    TEST_ASSERT_EQUAL_UINT8(2, hud_pure::nextDrivingView(1, 0, +1));
    TEST_ASSERT_EQUAL_UINT8(2, hud_pure::nextDrivingView(1, 2, +1));
    TEST_ASSERT_EQUAL_UINT8(4, hud_pure::nextDrivingView(0, 0, -1));
}

void test_microsector_scoring_and_sanitizers(void) {
    bool hasBest = false;
    float bestSec = 0.0f;
    // Lap 1 baseline -> Cyan (4)
    TEST_ASSERT_EQUAL_UINT8(4, hud_pure::scoreMicroSector(8.00f, false, hasBest, bestSec, 0.08f));
    TEST_ASSERT_TRUE(hasBest);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 8.00f, bestSec);
    // Lap 2 significantly faster -> Purple (2) & updates best
    TEST_ASSERT_EQUAL_UINT8(2, hud_pure::scoreMicroSector(7.80f, true, hasBest, bestSec, 0.08f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 7.80f, bestSec);
    // Lap 3 slightly faster / within 0.02s -> Green (1)
    TEST_ASSERT_EQUAL_UINT8(1, hud_pure::scoreMicroSector(7.79f, true, hasBest, bestSec, 0.08f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 7.79f, bestSec);
    // Lap 4 slower -> Amber (3)
    TEST_ASSERT_EQUAL_UINT8(3, hud_pure::scoreMicroSector(8.10f, true, hasBest, bestSec, 0.08f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 7.79f, bestSec);

    // Driver name & tag sanitization against quotes, backslashes & control chars
    char nameOut[16] = "";
    char tagOut[4] = "";
    hud_pure::sanitizeDriverName("  \"Juan\\ \n  S.\" ", nameOut, sizeof(nameOut), 0);
    TEST_ASSERT_EQUAL_STRING("JUAN S.", nameOut);
    hud_pure::sanitizeDriverName("\"\x01\\   ", nameOut, sizeof(nameOut), 2);
    TEST_ASSERT_EQUAL_STRING("DRIVER 3", nameOut);
    hud_pure::sanitizeDriverTag("\"a\\b", "FALLBACK", tagOut, sizeof(tagOut));
    TEST_ASSERT_EQUAL_STRING("ABX", tagOut);
    hud_pure::sanitizeDriverTag("\"\\", "Juan", tagOut, sizeof(tagOut));
    TEST_ASSERT_EQUAL_STRING("JUA", tagOut);
}

void test_portal_security_and_track_upload_validation(void) {
    // Allowlist check
    TEST_ASSERT_TRUE(hud_pure::isAllowedPortalDownloadPath("/logs/2026-01-01_JUA.csv"));
    TEST_ASSERT_TRUE(hud_pure::isAllowedPortalDownloadPath("/recce/T4S3_STAGE_P1_PN.csv"));
    TEST_ASSERT_TRUE(hud_pure::isAllowedPortalDownloadPath("/tracks/jarama.json"));
    TEST_ASSERT_TRUE(hud_pure::isAllowedPortalDownloadPath("/queue/pending_laps.jsonl"));

    // Must block secrets, traversal & directories
    TEST_ASSERT_FALSE(hud_pure::isAllowedPortalDownloadPath("/config.json"));
    TEST_ASSERT_FALSE(hud_pure::isAllowedPortalDownloadPath("/drivers.json"));
    TEST_ASSERT_FALSE(hud_pure::isAllowedPortalDownloadPath("/logs/../config.json"));
    TEST_ASSERT_FALSE(hud_pure::isAllowedPortalDownloadPath("/tracks/"));
    TEST_ASSERT_FALSE(hud_pure::isAllowedPortalDownloadPath("tracks/jarama.json"));
    TEST_ASSERT_FALSE(hud_pure::isAllowedPortalDownloadPath("/logs/a\\b.csv"));

    // Upload slug strips .json case-insensitively before truncating to 24 chars
    char slug[28] = "";
    TEST_ASSERT_TRUE(hud_pure::sanitizeTrackUploadSlug("/dir/Circuit_De_Barcelona_Catalunya.JSON", slug, sizeof(slug)));
    TEST_ASSERT_EQUAL_STRING("circuit_de_barcelona_cat", slug);
    TEST_ASSERT_FALSE(hud_pure::sanitizeTrackUploadSlug(".json", slug, sizeof(slug)));
    TEST_ASSERT_FALSE(hud_pure::sanitizeTrackUploadSlug("///", slug, sizeof(slug)));

    // Track JSON validator
    const char* goodTrk = " {\"id\":\"JRM\",\"name\":\"JARAMA\",\"length_km\":3.85} ";
    const char* noNameTrk = "{\"id\":\"JRM\",\"length_km\":3.85}";
    const char* badWrap = "[\"name\":\"JARAMA\"]";
    const char* malformedBracket = "{\"a\":], \"id\":\"BAD\"}";
    TEST_ASSERT_TRUE(hud_pure::isValidTrackUploadJson(goodTrk, strlen(goodTrk)));
    TEST_ASSERT_FALSE(hud_pure::isValidTrackUploadJson(noNameTrk, strlen(noNameTrk)));
    TEST_ASSERT_FALSE(hud_pure::isValidTrackUploadJson(badWrap, strlen(badWrap)));
    TEST_ASSERT_FALSE(hud_pure::isValidTrackUploadJson(malformedBracket, strlen(malformedBracket)));
}

void test_imu_gravity_removal_static_tilted_and_dynamic(void) {
    hud_pure::ImuGravityFilter f;
    // 1. Flat upright & flat inverted resting states produce zero horizontal G
    f.resetFromRestingSample(0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, true);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, f.longG);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, f.latG);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 0.0f, f.tiltDeg);

    f.resetFromRestingSample(0.0f, 0.0f, -1.0f, 0.0f, 0.0f, 0.0f, true);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, f.longG);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, f.latG);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 0.0f, f.tiltDeg);

    // 2. Pitched 45 deg & 80 deg (steep windshield mount) at rest -> zero G leak + accurate tilt
    const float kDeg2Rad = 3.1415926535f / 180.0f;
    float s45 = sinf(45.0f * kDeg2Rad), c45 = cosf(45.0f * kDeg2Rad);
    f.resetFromRestingSample(-s45, 0.0f, c45, 0.0f, 0.0f, 0.0f, true);
    for (int i = 0; i < 40; i++) {
        f.step(-s45, 0.0f, c45, 0.0f, 0.0f, 0.0f, 0.005f, 0.0f);
    }
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, f.longG);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, f.latG);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 45.0f, f.tiltDeg);

    // 3. Pure +1.0g horizontal longitudinal acceleration while pitched 45 deg
    // At gHat = (-s45, 0, c45), eLong = eLat x gHat = (0,1,0) x (-s45,0,c45) = (c45, 0, s45)
    f.step(-s45 + c45, 0.0f, c45 + s45, 0.0f, 0.0f, 0.0f, 0.005f, 40.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.03f, 1.0f, f.longG);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.0f, f.latG);

    // 80 deg steep mount at rest -> zero leak
    float s80 = sinf(80.0f * kDeg2Rad), c80 = cosf(80.0f * kDeg2Rad);
    f.resetFromRestingSample(-s80, 0.0f, c80, 0.0f, 0.0f, 0.0f, true);
    f.step(-s80, 0.0f, c80, 0.0f, 0.0f, 0.0f, 0.005f, 0.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, f.longG);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, f.latG);
    TEST_ASSERT_FLOAT_WITHIN(0.5f, 80.0f, f.tiltDeg);

    // 4. Dynamic 30 deg rotation in hand over 0.5s (pure rotation, zero linear accel)
    f.resetFromRestingSample(0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, true);
    const float targetAngle = 30.0f * kDeg2Rad;
    const float rateX = targetAngle / 0.5f; // +X rotation tilts g into +Y
    for (int k = 1; k <= 100; k++) {
        float ang = targetAngle * ((float)k / 100.0f);
        f.step(0.0f, sinf(ang), cosf(ang), rateX, 0.0f, 0.0f, 0.005f, 0.0f);
        TEST_ASSERT_TRUE(fabsf(f.longG) < 0.05f);
        TEST_ASSERT_TRUE(fabsf(f.latG) < 0.05f);
    }

    // 5. Sustained 1.0g cornering while driving (80 kph, yaw = 0.4 rad/s) for 3.0s
    f.resetFromRestingSample(0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, true);
    f.settleSec = 0.0f; // Fast boot settle completed before turn
    for (int k = 0; k < 600; k++) {
        f.step(0.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.4f, 0.005f, 80.0f);
    }
    TEST_ASSERT_TRUE(f.latG > 0.90f);
    TEST_ASSERT_FLOAT_WITHIN(0.05f, 0.0f, f.longG);

    // 5b. Symmetric gentle sustained sweeper (+/-0.35G at 100 kph, +/-0.08 rad/s yaw over 4.0s)
    f.resetFromRestingSample(0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, true);
    f.settleSec = 0.0f;
    for (int k = 0; k < 800; k++) {
        f.step(0.0f, 0.35f, 1.0f, 0.0f, 0.0f, 0.08f, 0.005f, 100.0f);
    }
    const float fRight = f.latG;
    TEST_ASSERT_TRUE(fRight > 0.30f);

    f.resetFromRestingSample(0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, true);
    f.settleSec = 0.0f;
    for (int k = 0; k < 800; k++) {
        f.step(0.0f, -0.35f, 1.0f, 0.0f, 0.0f, -0.08f, 0.005f, 100.0f);
    }
    const float fLeft = f.latG;
    TEST_ASSERT_TRUE(fLeft < -0.30f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, fRight + fLeft);

    // 6. 3-Pose IMU orientation solver (identity, inverted/rotated, wrong-hand, too-close)
    float rId[9] = {}, orthoErr = 99.0f;
    const float idUp[3] = {0.0f, 0.0f, 1.0f};
    const float idScr[3] = {1.0f, 0.0f, 0.0f};
    const float idRight[3] = {0.0f, 1.0f, 0.0f};
    TEST_ASSERT_EQUAL_UINT8(hud_pure::IMU_CAL_OK,
                            hud_pure::solveImuOrientation3Pose(idUp, idScr, idRight, rId, &orthoErr));
    TEST_ASSERT_TRUE(hud_pure::isValidImuRotMat(rId));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, orthoErr);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, rId[0]);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, rId[4]);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, rId[8]);

    float rInv[9] = {};
    const float invUp[3] = {0.0f, 0.0f, -1.0f};
    const float invScr[3] = {1.0f, 0.0f, 0.0f};
    const float invRight[3] = {0.0f, -1.0f, 0.0f};
    TEST_ASSERT_EQUAL_UINT8(hud_pure::IMU_CAL_OK,
                            hud_pure::solveImuOrientation3Pose(invUp, invScr, invRight, rInv, &orthoErr));
    TEST_ASSERT_TRUE(hud_pure::isValidImuRotMat(rInv));
    float ox = 0.0f, oy = 0.0f, oz = 0.0f;
    hud_pure::applyImuRotMat(rInv, invUp[0], invUp[1], invUp[2], ox, oy, oz);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, ox);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, oy);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, oz);
    hud_pure::applyImuRotMat(rInv, invScr[0], invScr[1], invScr[2], ox, oy, oz);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, ox);
    hud_pure::applyImuRotMat(rInv, invRight[0], invRight[1], invRight[2], ox, oy, oz);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.0f, oy);

    TEST_ASSERT_EQUAL_UINT8(hud_pure::IMU_CAL_WRONG_HAND,
                            hud_pure::solveImuOrientation3Pose(idUp, idScr, invRight, rInv, &orthoErr));
    const float nearUp[3] = {0.1f, 0.0f, 0.995f};
    TEST_ASSERT_EQUAL_UINT8(hud_pure::IMU_CAL_TOO_CLOSE,
                            hud_pure::solveImuOrientation3Pose(idUp, nearUp, idRight, rInv, &orthoErr));
}

void test_gnss_jitter_tracker_and_hdop_stats(void) {
    hud_pure::GnssJitterTracker jt;
    const double baseLat = 36.8190;
    const double baseLon = -5.0600;
    const double metersPerDegLat = 111320.0;
    const double metersPerDegLon = 111320.0 * cos(baseLat * hud_pure::GnssJitterTracker::kDegToRad);

    // Push 20 points with alternating +-0.50 m East and +-0.50 m North around center
    for (int i = 0; i < 20; i++) {
        double de = ((i % 4) < 2) ? 0.50 : -0.50;
        double dn = ((i % 2) == 0) ? 0.50 : -0.50;
        jt.pushPositionFix(baseLat + dn / metersPerDegLat, baseLon + de / metersPerDegLon);
    }
    TEST_ASSERT_EQUAL_UINT8(20, jt.ptCount);
    // Anchor latches on i=0 (+0.50 m E, +0.50 m N), so true centroid is (-0.50 m, -0.50 m) relative to anchor
    TEST_ASSERT_FLOAT_WITHIN(0.02f, -0.50f, jt.meanEastM);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, -0.50f, jt.meanNorthM);
    // All points are at radius sqrt(0.5^2 + 0.5^2) ~= 0.7071 m
    TEST_ASSERT_FLOAT_WITHIN(0.03f, 0.707f, jt.cep50M);
    TEST_ASSERT_FLOAT_WITHIN(0.03f, 0.707f, jt.r95M);
    TEST_ASSERT_FLOAT_WITHIN(0.03f, 0.707f, jt.rmsM);
    TEST_ASSERT_FLOAT_WITHIN(0.03f, 0.707f, jt.maxRadM);

    // Jump > 25m -> auto-reanchor resets scatter count to 1
    jt.pushPositionFix(baseLat + 30.0 / metersPerDegLat, baseLon);
    TEST_ASSERT_EQUAL_UINT8(1, jt.ptCount);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.0f, jt.curNorthM);

    // 1Hz HDOP history + quality tier thresholds
    jt.pushHdopSample1Hz(0.82f, 0.95f);
    jt.pushHdopSample1Hz(1.45f, 1.80f);
    jt.pushHdopSample1Hz(2.40f, 3.10f);
    TEST_ASSERT_EQUAL_UINT8(3, jt.histCount);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.82f, jt.hdopMin);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 2.40f, jt.hdopMax);
    TEST_ASSERT_FLOAT_WITHIN(0.03f, 1.557f, jt.hdopAvg);

    TEST_ASSERT_EQUAL_UINT8(0, hud_pure::GnssJitterTracker::hdopQualityTier(0.85f));
    TEST_ASSERT_EQUAL_UINT8(1, hud_pure::GnssJitterTracker::hdopQualityTier(1.35f));
    TEST_ASSERT_EQUAL_UINT8(2, hud_pure::GnssJitterTracker::hdopQualityTier(1.95f));
    TEST_ASSERT_EQUAL_UINT8(3, hud_pure::GnssJitterTracker::hdopQualityTier(3.20f));
    TEST_ASSERT_EQUAL_UINT8(4, hud_pure::GnssJitterTracker::hdopQualityTier(4.20f));
    TEST_ASSERT_EQUAL_UINT8(4, hud_pure::GnssJitterTracker::hdopQualityTier(0.0f));
}

void test_dragy_validation_rollout_launch_and_insta360_be81(void) {
    float slopePct = 0.0f, elevDeltaM = 0.0f;
    // Slight uphill -> VALID
    TEST_ASSERT_TRUE(hud_pure::evalDragSlopeValidity(100.0f, 102.0f, 402.336f, true, false, 1.8f, slopePct, elevDeltaM));
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 2.0f, elevDeltaM);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.497f, slopePct);
    // Steep downhill < -1.0% -> INVALID
    TEST_ASSERT_FALSE(hud_pure::evalDragSlopeValidity(100.0f, 94.0f, 402.336f, true, false, 1.8f, slopePct, elevDeltaM));
    TEST_ASSERT_TRUE(slopePct < -1.0f);
    // Poor vertical accuracy (> 5m) -> INVALID
    TEST_ASSERT_FALSE(hud_pure::evalDragSlopeValidity(100.0f, 100.5f, 402.336f, true, false, 6.2f, slopePct, elevDeltaM));
    // Red-light foul or simulated run -> INVALID
    TEST_ASSERT_FALSE(hud_pure::evalDragSlopeValidity(100.0f, 100.5f, 402.336f, true, true, 1.5f, slopePct, elevDeltaM));
    TEST_ASSERT_FALSE(hud_pure::evalDragSlopeValidity(100.0f, 100.5f, 402.336f, false, false, 1.5f, slopePct, elevDeltaM));

    // 1-Foot Rollout adjustment
    TEST_ASSERT_FLOAT_WITHIN(0.005f, 10.98f, hud_pure::applyOneFootRollout(11.20f, 0.22f, true));
    TEST_ASSERT_FLOAT_WITHIN(0.005f, 11.20f, hud_pure::applyOneFootRollout(11.20f, 0.22f, false));
    TEST_ASSERT_FLOAT_WITHIN(0.005f, 0.15f, hud_pure::applyOneFootRollout(0.15f, 0.22f, true));

    // IMU 200Hz launch lead time
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.035f, hud_pure::estimateImuLaunchLeadSec(1000000LL, 1035000LL));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.080f, hud_pure::estimateImuLaunchLeadSec(1000000LL, 1200000LL));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, hud_pure::estimateImuLaunchLeadSec(0LL, 1200000LL));

    // UTC to Unix epoch ms (2026-11-26 12:00:00.500 -> 1795694400500)
    TEST_ASSERT_TRUE(hud_pure::utcToEpochMs(2026, 11, 26, 12, 0, 0, 500000000) == 1795694400500LL);
    TEST_ASSERT_TRUE(hud_pure::utcToEpochMs(2019, 12, 31, 23, 59, 59, 0) == 0LL);

    // Insta360 BE81 Direct-Link UPLOAD_GPS (0x0035) 71-byte packet
    uint8_t gpsPkt[80] = {};
    size_t gpsLen = hud_pure::buildInstaGpsPacket(gpsPkt, sizeof(gpsPkt), 7, 1795694400500LL,
                                                  true, 40.416775, -3.703790, 27.5, 182.5, 650.0);
    TEST_ASSERT_EQUAL_UINT32(71, (uint32_t)gpsLen);
    TEST_ASSERT_EQUAL_UINT8(71, gpsPkt[0]);
    TEST_ASSERT_EQUAL_UINT8(0x04, gpsPkt[4]);
    TEST_ASSERT_EQUAL_UINT8(0x35, gpsPkt[7]);
    TEST_ASSERT_EQUAL_UINT8(0x00, gpsPkt[8]);
    TEST_ASSERT_EQUAL_UINT8(7, gpsPkt[10]);
    TEST_ASSERT_EQUAL_UINT8(0x0A, gpsPkt[16]);
    TEST_ASSERT_EQUAL_UINT8(0x35, gpsPkt[17]);
    TEST_ASSERT_EQUAL_UINT8('A', gpsPkt[28]);
    TEST_ASSERT_EQUAL_UINT8('N', gpsPkt[37]);
    TEST_ASSERT_EQUAL_UINT8('W', gpsPkt[46]);

    // Insta360 BE81 Direct-Link SET_KEY_TIME_POINT (0x0056) highlight packet
    uint8_t hiPkt[80] = {};
    size_t hiLen = hud_pure::buildInstaHighlightPacket(hiPkt, sizeof(hiPkt), 9, 12345LL);
    TEST_ASSERT_TRUE(hiLen >= 48);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)hiLen, hiPkt[0]);
    TEST_ASSERT_EQUAL_UINT8(0x56, hiPkt[7]);
    TEST_ASSERT_EQUAL_UINT8(0x00, hiPkt[8]);
    TEST_ASSERT_EQUAL_UINT8(9, hiPkt[10]);
    TEST_ASSERT_NOT_NULL(strstr((const char*)&hiPkt[hiLen - 30], "com.insta360.keyTime.highlight"));
}

void test_sensor_fusion_velocity_yaw_and_dr(void) {
    // 1. 200Hz Velocity Kalman Filter (negative longG == forward accel)
    hud_pure::VelocityFusionFilter vf;
    vf.reset(10.0f);
    const float aFwdMps2 = 0.5f * 9.80665f;
    float trueVel = 10.0f;
    for (int i = 1; i <= 400; i++) { // 2.0s @ 200Hz
        vf.predict(-0.5f, 0.005f, false);
        trueVel += aFwdMps2 * 0.005f;
        if (i % 20 == 0) {
            TEST_ASSERT_TRUE(vf.updateGnss(trueVel, 0.25f));
        }
    }
    TEST_ASSERT_FLOAT_WITHIN(0.35f, trueVel, vf.vMps);
    // Reject single huge multipath speed spike
    TEST_ASSERT_FALSE(vf.updateGnss(trueVel + 22.0f, 0.3f));
    TEST_ASSERT_FLOAT_WITHIN(0.45f, trueVel, vf.vMps);
    // Zero-velocity stationary clamp & ZUPT against sustained tilt drift
    vf.reset(0.20f);
    for (int i = 0; i < 200; i++) vf.predict(0.0f, 0.005f, true);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, vf.vMps);

    vf.reset(1.5f);
    for (int i = 0; i < 200; i++) { // 1.0s stationary with 0.05G tilt error
        vf.predict(-0.05f, 0.005f, false);
        if (i % 20 == 0) {
            TEST_ASSERT_TRUE(vf.updateGnss(0.0f, 4.0f));
        }
        vf.updateStationaryZupt(0.0f, 0.05f, 0.5f, 0.005f);
    }
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, vf.vMps);
    // Releases ZUPT immediately when moving
    vf.updateStationaryZupt(15.0f, 0.25f, 0.0f, 0.02f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, vf.stationarySec);
    TEST_ASSERT_TRUE(vf.updateGnss(5.0f, 0.3f));
    TEST_ASSERT_GREATER_THAN_FLOAT(0.5f, vf.vMps);

    // 2. Auto Mounting-Yaw Estimator (+30 deg angled mount toward driver)
    hud_pure::ImuMountYawEstimator ye;
    const float kDeg2Rad = 3.1415926535f / 180.0f;
    const float trueYawRad = 30.0f * kDeg2Rad;
    const float trueLong = -0.45f; // 0.45G forward acceleration
    // Raw sensor rotated by -30 deg relative to car forward axis
    const float rawLong = trueLong * cosf(-trueYawRad);
    const float rawLat  = -trueLong * sinf(-trueYawRad);
    for (int i = 0; i < 20; i++) { // 2.0s @ 10Hz
        ye.observeStraightAccel(rawLong, rawLat, 0.45f, 55.0f, 0.5f, 0.10f);
    }
    TEST_ASSERT_TRUE(ye.locked);
    TEST_ASSERT_FLOAT_WITHIN(2.0f, 30.0f, ye.yawDeg());
    float corrL = 0.0f, corrLat = 0.0f;
    ye.applyYaw(rawLong, rawLat, corrL, corrLat);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, -0.45f, corrL);
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.0f, corrLat);

    // 3. Short-Outage Dead-Reckoner (propagates heading/pos, hard stops at 4.5s)
    hud_pure::ShortDeadReckoner dr;
    double lat = 36.8000, lon = -5.0000;
    float hdg = 90.0f; // due East
    dr.syncFromGnss(lat, lon, hdg);
    for (int i = 0; i < 40; i++) { // 2.0s @ 20Hz at 20 m/s = 40m East
        TEST_ASSERT_TRUE(dr.stepOutage(20.0f, 0.0f, 0.05f, lat, lon, hdg));
    }
    TEST_ASSERT_TRUE(dr.active);
    const double dEastM = (lon - (-5.0000)) * 111320.0 * cos(36.8000 * hud_pure::ShortDeadReckoner::kDegToRad);
    TEST_ASSERT_FLOAT_WITHIN(1.0f, 40.0f, (float)dEastM);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 36.8000f, (float)lat);
    // Advance past 4.5s limit -> auto-expires
    bool stillActive = true;
    for (int i = 0; i < 60; i++) {
        stillActive = dr.stepOutage(20.0f, 0.0f, 0.05f, lat, lon, hdg);
    }
    TEST_ASSERT_FALSE(stillActive);
    TEST_ASSERT_FALSE(dr.active);
}

void test_cockpit_ux_and_gnss_assist(void) {
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.0f, hud_pure::stabilizeDisplaySpeed(100.2f, 100.0f, 0.30f));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 100.4f, hud_pure::stabilizeDisplaySpeed(100.4f, 100.0f, 0.30f));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.2f, hud_pure::stabilizeDisplaySpeed(0.2f, 2.0f, 0.30f));

    TEST_ASSERT_EQUAL_UINT16(5320, hud_pure::gearAdaptiveShiftStartRpm(5740, 7000, 1));
    TEST_ASSERT_EQUAL_UINT16(5530, hud_pure::gearAdaptiveShiftStartRpm(5740, 7000, 2));
    TEST_ASSERT_EQUAL_UINT16(5740, hud_pure::gearAdaptiveShiftStartRpm(5740, 7000, 3));

    const float bSec[3] = {25.10f, 31.20f, 22.00f};
    const float cSec[3] = {25.40f, 31.30f, 22.05f};
    const auto opt = hud_pure::computeOptimalLapSummary(bSec, cSec, 78.90f);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 78.30f, opt.optimalLapSec);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.60f, opt.potentialGainSec);
    TEST_ASSERT_EQUAL_INT8(0, opt.topOppSecIdx);

    uint8_t mga[20] = {};
    TEST_ASSERT_EQUAL_UINT32(20, (uint32_t)hud_pure::buildUbxMgaIniPosLlh(40.416775, -3.703790, 650.0f, 500000UL, mga));
    TEST_ASSERT_EQUAL_UINT8(0x01, mga[0]);

    uint8_t mgaUtc[24] = {};
    TEST_ASSERT_EQUAL_UINT32(0, (uint32_t)hud_pure::buildUbxMgaIniTimeUtc(2019, 12, 2, 15, 30, 45, 5, mgaUtc));
    TEST_ASSERT_EQUAL_UINT32(24, (uint32_t)hud_pure::buildUbxMgaIniTimeUtc(2026, 12, 2, 15, 30, 45, 5, mgaUtc));
    TEST_ASSERT_EQUAL_UINT8(0x10, mgaUtc[0]);
    TEST_ASSERT_EQUAL_UINT8(0x80, mgaUtc[3]);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)(2026U & 0xFFU), mgaUtc[4]);
    TEST_ASSERT_EQUAL_UINT8((uint8_t)(2026U >> 8), mgaUtc[5]);
    TEST_ASSERT_EQUAL_UINT8(12, mgaUtc[6]);
    TEST_ASSERT_EQUAL_UINT8(2, mgaUtc[7]);
    TEST_ASSERT_EQUAL_UINT8(15, mgaUtc[8]);
    TEST_ASSERT_EQUAL_UINT8(30, mgaUtc[9]);
    TEST_ASSERT_EQUAL_UINT8(45, mgaUtc[10]);
    TEST_ASSERT_EQUAL_UINT8(5, mgaUtc[16]);

    // Fix hysteresis rejects 2D fix, locks <= 3.8/12m, holds <= 5.0/20m, drops above
    TEST_ASSERT_FALSE(hud_pure::evaluateGnssFixHysteresis(false, true, 2, 6, 1.5f, 5.0f));
    TEST_ASSERT_FALSE(hud_pure::evaluateGnssFixHysteresis(false, true, 3, 6, 4.1f, 8.0f));
    TEST_ASSERT_TRUE(hud_pure::evaluateGnssFixHysteresis(false, true, 3, 5, 3.5f, 9.0f));
    TEST_ASSERT_TRUE(hud_pure::evaluateGnssFixHysteresis(true, true, 3, 5, 4.6f, 16.0f));
    TEST_ASSERT_FALSE(hud_pure::evaluateGnssFixHysteresis(true, true, 3, 5, 5.4f, 10.0f));
    TEST_ASSERT_FALSE(hud_pure::evaluateGnssFixHysteresis(true, true, 3, 5, 2.5f, 22.0f));
}

void test_rally_stage_enhancements(void) {
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 105.0f, hud_pure::codriverLeadMeters(30.0f, 0));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 84.0f,  hud_pure::codriverLeadMeters(30.0f, 1));
    TEST_ASSERT_FLOAT_WITHIN(0.1f, 63.0f,  hud_pure::codriverLeadMeters(30.0f, 2));

    const float nDist[2] = {120.0f, 340.0f};
    const double nLat[2] = {36.8010, 36.8030};
    const double nLon[2] = {-5.0000, -5.0000};
    float synced = 0.0f;
    TEST_ASSERT_TRUE(hud_pure::syncStageDistToGpsNote(105.0f, 36.8010, -5.0000, nDist, nLat, nLon, 2, 0, synced));
    TEST_ASSERT_FLOAT_WITHIN(0.2f, 114.75f, synced);

    const float refGhost[4] = {0.0f, 2.0f, 4.0f, 6.0f};
    float delta = 0.0f;
    TEST_ASSERT_TRUE(hud_pure::evalStageGhostDelta(37.5f, 2.75f, refGhost, 4, 25.0f, delta));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -0.25f, delta);

    char d[10] = {}, m[64] = {};
    hud_pure::flipRecceDir("L", d, sizeof(d));
    TEST_ASSERT_EQUAL_STRING("R", d);
    hud_pure::flipRecceDir("HP_R", d, sizeof(d));
    TEST_ASSERT_EQUAL_STRING("HP_L", d);
    hud_pure::flipRecceMods("TIGHTENS|CUT|KEEP OUT|DANGER", m, sizeof(m));
    TEST_ASSERT_EQUAL_STRING("OPENS|CUT|KEEP IN|DANGER", m);
}

void test_friends_mode_v2_helpers(void) {
    float moveSec = 0.0f, stopSec = 0.0f;
    // Paddock walk at 12 km/h for 10s must NOT auto-start
    for (int i = 0; i < 100; i++) {
        TEST_ASSERT_EQUAL_INT8(0, hud_pure::stepFriendsAutoRun(true, false, true, 12.0f, 0.1f, moveSec, stopSec, false));
    }
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, moveSec);

    // Leaving pit lane at 25 km/h starts after 2.5s
    int8_t act = 0;
    for (int i = 0; i < 24; i++) {
        act = hud_pure::stepFriendsAutoRun(true, false, true, 25.0f, 0.1f, moveSec, stopSec, false);
        TEST_ASSERT_EQUAL_INT8(0, act);
    }
    act = hud_pure::stepFriendsAutoRun(true, false, true, 25.0f, 0.15f, moveSec, stopSec, false);
    TEST_ASSERT_EQUAL_INT8(+1, act);

    // Drop below 14 km/h resets auto-start debounce
    moveSec = 0.0f;
    TEST_ASSERT_EQUAL_INT8(0, hud_pure::stepFriendsAutoRun(true, false, true, 25.0f, 1.5f, moveSec, stopSec, false));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.5f, moveSec);
    TEST_ASSERT_EQUAL_INT8(0, hud_pure::stepFriendsAutoRun(true, false, true, 10.0f, 0.1f, moveSec, stopSec, false));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, moveSec);

    // Auto-stop / Driver Swap trigger: 30s stopped (whether or not a lap completed)
    stopSec = 0.0f;
    for (int i = 0; i < 29; i++) {
        TEST_ASSERT_EQUAL_INT8(0, hud_pure::stepFriendsAutoRun(true, true, true, 0.0f, 1.0f, moveSec, stopSec, false));
    }
    TEST_ASSERT_EQUAL_INT8(-1, hud_pure::stepFriendsAutoRun(true, true, true, 0.0f, 1.2f, moveSec, stopSec, false));

    // Auto-stop: also 30s when hasCompletedLap == true
    stopSec = 0.0f;
    for (int i = 0; i < 29; i++) {
        TEST_ASSERT_EQUAL_INT8(0, hud_pure::stepFriendsAutoRun(true, true, true, 0.0f, 1.0f, moveSec, stopSec, true));
    }
    TEST_ASSERT_EQUAL_INT8(-1, hud_pure::stepFriendsAutoRun(true, true, true, 0.0f, 1.2f, moveSec, stopSec, true));

    // Junk run discard logic
    TEST_ASSERT_TRUE(hud_pure::shouldDiscardFriendsRun(0, 120.0f, 30.0f));
    TEST_ASSERT_FALSE(hud_pure::shouldDiscardFriendsRun(1, 120.0f, 30.0f));
    TEST_ASSERT_FALSE(hud_pure::shouldDiscardFriendsRun(0, 400.0f, 30.0f));

    // Ranked track day leaderboard sorting (skips 0.0f, respects maxOut)
    const float bests[6] = { 0.0f, 94.50f, 89.10f, 0.0f, 91.20f, 88.45f };
    uint8_t ranked[3] = { 99, 99, 99 };
    const uint8_t nRanked = hud_pure::buildFriendsLeaderboard(bests, 6, ranked, 3);
    TEST_ASSERT_EQUAL_UINT8(3, nRanked);
    TEST_ASSERT_EQUAL_UINT8(5, ranked[0]);
    TEST_ASSERT_EQUAL_UINT8(2, ranked[1]);
    TEST_ASSERT_EQUAL_UINT8(4, ranked[2]);
}

void test_audit_regression_guards(void) {
    // 1. Null-island and NaN coordinate rejection
    TEST_ASSERT_TRUE(hud_pure::isNullIslandCoord(0.0, 0.0));
    TEST_ASSERT_TRUE(hud_pure::isNullIslandCoord(NAN, -3.7));
    TEST_ASSERT_TRUE(hud_pure::isNullIslandCoord(43.4, NAN));
    TEST_ASSERT_FALSE(hud_pure::isNullIslandCoord(43.479688, -3.794671));

    // 2. Micro-sector scoring: baseline (4), slower (3), green (1), purple (2)
    bool hasBest = false;
    float bestSec = 0.0f;
    TEST_ASSERT_EQUAL_UINT8(4, hud_pure::scoreMicroSector(8.50f, false, hasBest, bestSec, 0.15f));
    TEST_ASSERT_TRUE(hasBest);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 8.50f, bestSec);
    TEST_ASSERT_EQUAL_UINT8(3, hud_pure::scoreMicroSector(8.90f, true, hasBest, bestSec, 0.15f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 8.50f, bestSec);
    TEST_ASSERT_EQUAL_UINT8(1, hud_pure::scoreMicroSector(8.42f, true, hasBest, bestSec, 0.15f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 8.42f, bestSec);
    TEST_ASSERT_EQUAL_UINT8(2, hud_pure::scoreMicroSector(8.10f, true, hasBest, bestSec, 0.15f));
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 8.10f, bestSec);

    // 3. IMU launch lead clamping [0..0.080s]
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, hud_pure::estimateImuLaunchLeadSec(0, 100000));
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, hud_pure::estimateImuLaunchLeadSec(200000, 150000));
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 0.045f, hud_pure::estimateImuLaunchLeadSec(100000, 145000));
    TEST_ASSERT_FLOAT_WITHIN(0.0005f, 0.080f, hud_pure::estimateImuLaunchLeadSec(100000, 350000));

    // 4. Uploaded track JSON validation guards
    const char *goodTrk = "{\"id\":\"T1\",\"name\":\"JARAMA\",\"length_km\":3.85}";
    TEST_ASSERT_TRUE(hud_pure::isValidTrackUploadJson(goodTrk, strlen(goodTrk)));
    const char *noName = "{\"id\":\"T1\",\"length_km\":3.85}";
    TEST_ASSERT_FALSE(hud_pure::isValidTrackUploadJson(noName, strlen(noName)));
    const char *trunc = "{\"id\":\"T1\",\"name\":\"JARAMA\"";
    TEST_ASSERT_FALSE(hud_pure::isValidTrackUploadJson(trunc, strlen(trunc)));
}

void test_friends_created_driver_cycling(void) {
    // Slot 0 is always considered created when non-empty
    TEST_ASSERT_TRUE(hud_pure::isDriverSlotCreated(0, "JUAN", "JUA", 0, 0.0f));
    TEST_ASSERT_TRUE(hud_pure::isDriverSlotCreated(0, "DRIVER 1", "DR1", 0, 0.0f));

    // Unedited default slots (> 0) with zero laps are NOT created
    TEST_ASSERT_FALSE(hud_pure::isDriverSlotCreated(1, "DRIVER 2", "DR2", 0, 0.0f));
    TEST_ASSERT_FALSE(hud_pure::isDriverSlotCreated(9, "DRIVER 10", "D10", 0, 0.0f));
    TEST_ASSERT_FALSE(hud_pure::isDriverSlotCreated(4, "driver 5", "dr5", 0, 0.0f));

    // Custom name, custom tag, or recorded laps/best makes a slot created
    TEST_ASSERT_TRUE(hud_pure::isDriverSlotCreated(1, "CARLOS", "CAR", 0, 0.0f));
    TEST_ASSERT_TRUE(hud_pure::isDriverSlotCreated(2, "DRIVER 3", "BOB", 0, 0.0f));
    TEST_ASSERT_TRUE(hud_pure::isDriverSlotCreated(3, "DRIVER 4", "DR4", 2, 0.0f));
    TEST_ASSERT_TRUE(hud_pure::isDriverSlotCreated(4, "DRIVER 5", "DR5", 0, 88.4f));

    // Build filtered list and step forward/backward strictly over created indices
    const bool flags[8] = { true, false, true, false, false, true, false, false };
    uint8_t list[8] = {};
    const uint8_t cnt = hud_pure::buildCreatedDriverList(flags, 8, list, 8);
    TEST_ASSERT_EQUAL_UINT8(3, cnt);
    TEST_ASSERT_EQUAL_UINT8(0, list[0]);
    TEST_ASSERT_EQUAL_UINT8(2, list[1]);
    TEST_ASSERT_EQUAL_UINT8(5, list[2]);

    TEST_ASSERT_EQUAL_UINT8(2, hud_pure::stepCreatedDriver(list, cnt, 0, +1));
    TEST_ASSERT_EQUAL_UINT8(5, hud_pure::stepCreatedDriver(list, cnt, 2, +1));
    TEST_ASSERT_EQUAL_UINT8(0, hud_pure::stepCreatedDriver(list, cnt, 5, +1));
    TEST_ASSERT_EQUAL_UINT8(5, hud_pure::stepCreatedDriver(list, cnt, 0, -1));
    // Uncreated active slot snaps cleanly to first created driver
    TEST_ASSERT_EQUAL_UINT8(0, hud_pure::stepCreatedDriver(list, cnt, 4, +1));

    // All-false fallback returns {0}
    const bool none[4] = { false, false, false, false };
    uint8_t fb[4] = { 9, 9, 9, 9 };
    TEST_ASSERT_EQUAL_UINT8(1, hud_pure::buildCreatedDriverList(none, 4, fb, 4));
    TEST_ASSERT_EQUAL_UINT8(0, fb[0]);
    TEST_ASSERT_EQUAL_UINT8(0, hud_pure::stepCreatedDriver(fb, 1, 0, +1));
}

void test_pose_fusion_2d_cornering_and_yaw_sign(void) {
    // Simulate a 90 deg right-hand corner at 25 m/s (90 km/h, +30 deg/s CW)
    // with 100ms delayed 10Hz GNSS vs 200Hz BMI088 gyro (-30 dps right-handed +Z up).
    hud_pure::TrackPoseFusion2D pf;
    const double lat0 = 40.6160;
    const double lon0 = -3.5840;
    const double kDeg2Rad = 0.01745329251994329577;
    const double lonScale = 111320.0 * cos(lat0 * kDeg2Rad);
    const double latScale = 111132.0;

    // Ground truth trajectory ring (200Hz, 20 ticks = 100ms delay)
    double tLat[800], tLon[800];
    float tHead[800];
    double curLat = lat0, curLon = lon0;
    float curHead = 0.0f; // due North
    const float spdMps = 25.0f;
    const float dt = 0.005f;

    pf.updateGnss(curLat, curLon, curHead, spdMps, 1.0f, 0.10f);

    float maxFusedErrM = 0.0f;
    float maxRawLagErrM = 0.0f;
    for (int i = 0; i < 600; i++) {
        // First 1.0s straight North, then 2.0s right-hand turn at +30 deg/s CW
        const float trueTurnDps = (i >= 200) ? 30.0f : 0.0f;
        const float rawGyroDps = -trueTurnDps; // right-handed +Z up: -wz = CW right
        const float dH = trueTurnDps * dt;
        const float midRad = (float)((curHead + 0.5f * dH) * kDeg2Rad);
        curLat += ((double)(spdMps * dt * cosf(midRad))) / latScale;
        curLon += ((double)(spdMps * dt * sinf(midRad))) / lonScale;
        curHead = hud_pure::TrackPoseFusion2D::wrap360(curHead + dH);
        tLat[i] = curLat;
        tLon[i] = curLon;
        tHead[i] = curHead;

        pf.predict(spdMps, rawGyroDps, dt, true);

        // 10 Hz GNSS epoch arriving with 100ms (20 ticks) pipeline delay
        if (i >= 20 && (i % 20) == 0) {
            const int lagIdx = i - 20;
            pf.updateGnss(tLat[lagIdx], tLon[lagIdx], tHead[lagIdx], spdMps, 1.2f, 0.10f);
        }

        if (i >= 240) {
            const float fErrE = (float)((pf.fusedLon - curLon) * lonScale);
            const float fErrN = (float)((pf.fusedLat - curLat) * latScale);
            const float fErr = hypotf(fErrE, fErrN);
            if (fErr > maxFusedErrM) maxFusedErrM = fErr;

            const int lastGnssIdx = (i >= 20) ? ((i / 20) * 20 - 20) : 0;
            const float rErrE = (float)((tLon[lastGnssIdx] - curLon) * lonScale);
            const float rErrN = (float)((tLat[lastGnssIdx] - curLat) * latScale);
            const float rErr = hypotf(rErrE, rErrN);
            if (rErr > maxRawLagErrM) maxRawLagErrM = rErr;
        }
    }
    // Raw 10Hz lagged GNSS lags by ~2.5-5.0m in the corner; 200Hz fused pose
    // stays tightly locked on the true corner arc (< 0.6m error!)
    TEST_ASSERT_GREATER_THAN_FLOAT(2.4f, maxRawLagErrM);
    TEST_ASSERT_LESS_THAN_FLOAT(0.6f, maxFusedErrM);
    TEST_ASSERT_TRUE(pf.yawSignLocked);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, -1.0f, pf.yawSign);

    // Online yaw-sign auto-flip test: mount IMU with inverted Z polarity (+30 dps on right turn)
    hud_pure::TrackPoseFusion2D pfFlip;
    pfFlip.resetYawSignCal(-1.0f);
    double flLat = lat0, flLon = lon0;
    float flHead = 0.0f;
    pfFlip.updateGnss(flLat, flLon, flHead, spdMps, 1.0f, 0.0f);
    for (int i = 1; i <= 300; i++) {
        const float dH = 30.0f * dt; // turning right (+30 CW)
        const float midRad = (float)((flHead + 0.5f * dH) * kDeg2Rad);
        flLat += ((double)(spdMps * dt * cosf(midRad))) / latScale;
        flLon += ((double)(spdMps * dt * sinf(midRad))) / lonScale;
        flHead = hud_pure::TrackPoseFusion2D::wrap360(flHead + dH);
        pfFlip.predict(spdMps, +30.0f, dt, true); // inverted Z gyro polarity
        if ((i % 20) == 0) {
            pfFlip.updateGnss(flLat, flLon, flHead, spdMps, 1.0f, 0.0f);
        }
    }
    TEST_ASSERT_TRUE(pfFlip.yawSignLocked);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, +1.0f, pfFlip.yawSign);
}

void test_racetrack_pit_lane_offtrack_and_sf_rules(void) {
    // 1. Strict 2D directional gate cone: +/-60 deg forward only
    const hud_pure::GateLine2D sfNorth =
        hud_pure::makePerpGateFromPoint(40.617, -3.585, 0.0f, 15.0f);
    float crossT = 0.0f, frac = 0.0f;
    // Perpendicular sideways paddock crossing (Eastbound across Northbound S/F) -> REJECT
    TEST_ASSERT_FALSE(hud_pure::checkGateCrossing2D(
        40.61699, -3.58515, 1.0f, 40.61701, -3.58485, 1.1f, sfNorth, crossT, frac));
    // Backwards-diagonal 100 deg crossing (was wrongly accepted by dot >= -0.25) -> REJECT
    TEST_ASSERT_FALSE(hud_pure::checkGateCrossing2D(
        40.61702, -3.58510, 1.0f, 40.61698, -3.58490, 1.1f, sfNorth, crossT, frac));

    // 2. Track surface classification: main straight vs parallel pit lane vs off-track paddock
    const hud_pure::TrackSurfaceClass onMain =
        hud_pure::classifyTrackSurface(true, 2.0f, -4.5f, true, 16.0f, 8.0f, true);
    TEST_ASSERT_TRUE(onMain.onMainTrack);
    TEST_ASSERT_FALSE(onMain.inPitCorridor);
    TEST_ASSERT_FALSE(onMain.farOffTrack);

    const hud_pure::TrackSurfaceClass inPit =
        hud_pure::classifyTrackSurface(true, 14.0f, 7.5f, true, 1.5f, 8.0f, true);
    TEST_ASSERT_TRUE(inPit.inPitCorridor);
    TEST_ASSERT_FALSE(inPit.onMainTrack);

    const hud_pure::TrackSurfaceClass inPaddock =
        hud_pure::classifyTrackSurface(true, 35.0f, 28.5f, true, 22.0f, 8.0f, true);
    TEST_ASSERT_TRUE(inPaddock.farOffTrack);
    TEST_ASSERT_FALSE(inPaddock.onMainTrack);
    TEST_ASSERT_FALSE(inPaddock.inPitCorridor);

    // 3. Coming from completely off-track directly onto S/F (no on-track approach) -> REJECT
    TEST_ASSERT_EQUAL_UINT8(
        hud_pure::SF_REJECT,
        hud_pure::evaluateStartFinishCrossing(
            false, onMain, 45.0f, true, 5.0f, 0.0f,
            true, false, false, 5.0f, 0.3f, 0.0f, 0.0f, 3850.0f, true, -1));

    // 4. Passing S/F backwards (heading 180 deg vs gate 0 deg) -> REJECT
    TEST_ASSERT_EQUAL_UINT8(
        hud_pure::SF_REJECT,
        hud_pure::evaluateStartFinishCrossing(
            false, onMain, 60.0f, true, 180.0f, 0.0f,
            true, false, false, 120.0f, 5.0f, 0.0f, 0.0f, 3850.0f, true, -1));

    // 5. Driving down pit lane past S/F from IDLE or OUTLAP -> NEVER starts a timed lap
    TEST_ASSERT_EQUAL_UINT8(
        hud_pure::SF_REJECT,
        hud_pure::evaluateStartFinishCrossing(
            true, inPit, 58.0f, true, 0.0f, 0.0f,
            true, false, false, 0.0f, 0.0f, 0.0f, 0.0f, 3850.0f, true, -1));
    TEST_ASSERT_EQUAL_UINT8(
        hud_pure::SF_REJECT,
        hud_pure::evaluateStartFinishCrossing(
            false, inPit, 58.0f, true, 0.0f, 0.0f,
            false, true, false, 0.0f, 0.0f, 200.0f, 15.0f, 3850.0f, true, -1));

    // 6. Pitting after a driven lap and passing pit-lane S/F -> logs INLAP cleanly
    TEST_ASSERT_EQUAL_UINT8(
        hud_pure::SF_PIT_INLAP_FINISH,
        hud_pure::evaluateStartFinishCrossing(
            true, inPit, 55.0f, true, 0.0f, 0.0f,
            false, false, true, 0.0f, 0.0f, 3600.0f, 108.0f, 3850.0f, true, 1));

    // 7. Clean outlap finishing on main track heading forward -> starts Timed Lap 1
    TEST_ASSERT_EQUAL_UINT8(
        hud_pure::SF_START_OR_FINISH,
        hud_pure::evaluateStartFinishCrossing(
            false, onMain, 145.0f, true, 3.0f, 0.0f,
            false, true, false, 3400.0f, 95.0f, 3500.0f, 98.0f, 3850.0f, true, 1));

    // 8. Paddock shortcut (only 450m of 3850m circuit) -> SF_SHORTCUT_INVALID (never PB!)
    TEST_ASSERT_EQUAL_UINT8(
        hud_pure::SF_SHORTCUT_INVALID,
        hud_pure::evaluateStartFinishCrossing(
            false, onMain, 110.0f, true, 2.0f, 0.0f,
            false, false, false, 120.0f, 4.0f, 450.0f, 24.0f, 3850.0f, true, -1));

    // 9. Clean full flying lap -> SF_START_OR_FINISH
    TEST_ASSERT_EQUAL_UINT8(
        hud_pure::SF_START_OR_FINISH,
        hud_pure::evaluateStartFinishCrossing(
            false, onMain, 165.0f, true, 358.0f, 0.0f,
            false, false, false, 3800.0f, 101.0f, 3840.0f, 102.3f, 3850.0f, true, 1));

    // 10. GNSS hAcc uncertainty allowance for off-track limits (HDOP 1.2-1.8 tuned)
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, hud_pure::trackLimitHAccMarginM(0.6f));
    TEST_ASSERT_FLOAT_WITHIN(0.02f, 0.715f, hud_pure::trackLimitHAccMarginM(2.0f));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1.75f, hud_pure::trackLimitHAccMarginM(5.0f));
}

void test_pose_fusion_2d_hdop_multipath_rejection(void) {
    // Drive straight North at 12 m/s (~43 km/h) under realistic HDOP 1.6 / hAcc 2.2m
    const double lat0 = 40.617000;
    const double lon0 = -3.585000;
    const double latScale = 111132.0;
    const double lonScale = 111320.0 * cos(lat0 * 0.01745329251994329577);
    const float spdMps = 12.0f;
    const float dt = 0.005f;

    hud_pure::TrackPoseFusion2D pf;
    pf.resetYawSignCal(-1.0f);
    double trueLat = lat0, trueLon = lon0;
    TEST_ASSERT_TRUE(pf.updateGnss(trueLat, trueLon, 0.0f, spdMps, 2.2f, 0.092f, 1.6f));

    // Propagate 0.5s (100 ticks) straight North with clean HDOP 1.6 updates
    for (int i = 1; i <= 100; i++) {
        trueLat += (double)(spdMps * dt) / latScale;
        pf.predict(spdMps, 0.0f, dt, true);
        if ((i % 20) == 0) {
            TEST_ASSERT_TRUE(pf.updateGnss(trueLat, trueLon, 0.0f, spdMps, 2.2f, 0.0f, 1.6f));
        }
    }
    const float preSpikeE = pf.posE;

    // Inject a 9m sideways multipath bounce with HDOP 5.70 (like TLOG0003 max spike)
    const double spikeLon = trueLon + 9.0 / lonScale;
    TEST_ASSERT_FALSE(pf.updateGnss(trueLat, spikeLon, 0.0f, spdMps, 2.8f, 0.0f, 5.70f));
    // Fused car dot must stay untouched on track!
    TEST_ASSERT_FLOAT_WITHIN(0.05f, preSpikeE, pf.posE);
    TEST_ASSERT_EQUAL_UINT8(1, pf.consecutiveRejects);

    // Wild 35m teleport with HDOP 5.70 must also be rejected on first spike
    const double wildLon = trueLon + 35.0 / lonScale;
    TEST_ASSERT_FALSE(pf.updateGnss(trueLat, wildLon, 0.0f, spdMps, 4.0f, 0.0f, 5.70f));
    TEST_ASSERT_FLOAT_WITHIN(0.05f, preSpikeE, pf.posE);

    // Normal HDOP 1.6 fix resumes -> accepted and resets reject counter
    trueLat += (double)(spdMps * 0.1f) / latScale;
    for (int i = 0; i < 20; i++) pf.predict(spdMps, 0.0f, dt, true);
    TEST_ASSERT_TRUE(pf.updateGnss(trueLat, trueLon, 0.0f, spdMps, 2.2f, 0.0f, 1.6f));
    TEST_ASSERT_EQUAL_UINT8(0, pf.consecutiveRejects);

    // Sustained 8m real offset over 4 consecutive epochs -> rejected 3x, accepted on 4th
    const double shiftLon = trueLon + 8.0 / lonScale;
    TEST_ASSERT_FALSE(pf.updateGnss(trueLat, shiftLon, 0.0f, spdMps, 2.2f, 0.0f, 1.7f));
    TEST_ASSERT_FALSE(pf.updateGnss(trueLat, shiftLon, 0.0f, spdMps, 2.2f, 0.0f, 1.7f));
    TEST_ASSERT_FALSE(pf.updateGnss(trueLat, shiftLon, 0.0f, spdMps, 2.2f, 0.0f, 1.7f));
    TEST_ASSERT_TRUE(pf.updateGnss(trueLat, shiftLon, 0.0f, spdMps, 2.2f, 0.0f, 1.7f));
    TEST_ASSERT_EQUAL_UINT8(0, pf.consecutiveRejects);
    TEST_ASSERT_TRUE(pf.posE > preSpikeE + 0.8f);
}

void test_inertial_lat_g_polarity_and_nan_safety(void) {
    // Kinematic +Y (right turn, +0.92g) maps to inertial -0.92g (left tower / left G-ball)
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, -0.92f, hud_pure::inertialLatG(0.92f));
    // Kinematic -Y (left turn, -0.92g) maps to inertial +0.92g (right tower / right G-ball)
    TEST_ASSERT_FLOAT_WITHIN(1e-5f, +0.92f, hud_pure::inertialLatG(-0.92f));
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, hud_pure::inertialLatG(0.0f));
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, hud_pure::inertialLatG(NAN));
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, 0.0f, hud_pure::inertialLatG(INFINITY));
}

void test_pose_fusion_2d_hairpin_tangent_overshoot_and_sustained_hdop6(void) {
    const double lat0 = 43.479500;
    const double lon0 = -3.795500;
    const double kD2R = 0.01745329251994329577;
    const double lonScale = 111320.0 * cos(lat0 * kD2R);
    const double latScale = 111132.0;
    const float spdMps = 16.0f; // 57.6 km/h
    const float dt = 0.005f;

    hud_pure::TrackPoseFusion2D pf;
    pf.resetYawSignCal(-1.0f);
    double trueLat = lat0, trueLon = lon0;
    float trueHead = 0.0f;
    TEST_ASSERT_TRUE(pf.updateGnss(trueLat, trueLon, trueHead, spdMps, 1.0f, 0.0f, 1.0f));

    // Phase 1 (2.0s straight North) with +1.2 deg/s constant gyro Z-bias:
    // verify tight straight-line GPS tracking AND online gyro bias estimation.
    pf.setLockedYawSign(-1.0f);
    const float injectedBiasDps = 1.2f;
    for (int i = 1; i <= 400; ++i) {
        trueLat += (double)(spdMps * dt) / latScale;
        pf.predict(spdMps, injectedBiasDps, dt, true, 0.0f);
        if ((i % 20) == 0) {
            TEST_ASSERT_TRUE(pf.updateGnss(trueLat, trueLon, 0.0f, spdMps, 1.0f, 0.0f, 1.0f));
        }
    }
    TEST_ASSERT_TRUE(pf.gyroBiasDps > 0.25f);
    TEST_ASSERT_FLOAT_WITHIN(0.25f, 0.0f, (float)((pf.fusedLon - trueLon) * lonScale));

    // Phase 2 (2.5s = 25 GNSS epochs @ 10Hz): sharp 112.5 deg right-hand hairpin
    // (+45 deg/s CW) while GNSS simultaneously suffers an HDOP=6.2 burst AND
    // projects straight North off the outside tangent ("thinks still going straight").
    const double cornerEntryLat = trueLat;
    const double cornerEntryLon = trueLon;
    float maxCornerErrM = 0.0f;
    uint16_t rejectedBurstCnt = 0;
    for (int i = 1; i <= 500; ++i) {
        const float turnDps = 45.0f;
        const float kinLatG = (spdMps * (turnDps * (float)kD2R)) / 9.80665f;
        const float dH = turnDps * dt;
        const float midRad = (float)((trueHead + 0.5f * dH) * kD2R);
        trueLat += (double)(spdMps * dt * cosf(midRad)) / latScale;
        trueLon += (double)(spdMps * dt * sinf(midRad)) / lonScale;
        trueHead = hud_pure::TrackPoseFusion2D::wrap360(trueHead + dH);

        pf.predict(spdMps, -turnDps + pf.gyroBiasDps, dt, true, kinLatG);

        if ((i % 20) == 0) {
            const double tangentOvershootLat =
                cornerEntryLat + (double)(spdMps * ((float)i * dt)) / latScale;
            const bool accepted = pf.updateGnss(
                tangentOvershootLat, cornerEntryLon, 0.0f, spdMps, 4.5f, 0.0f, 6.2f);
            if (!accepted) {
                rejectedBurstCnt++;
            }
        }
        const float eE = (float)((pf.fusedLon - trueLon) * lonScale);
        const float eN = (float)((pf.fusedLat - trueLat) * latScale);
        const float errM = hypotf(eE, eN);
        if (errM > maxCornerErrM) maxCornerErrM = errM;
    }
    // Raw tangent-overshot GPS is >25m off-track by apex/exit; 200Hz fused pose
    // rejects the sustained HDOP=6.2 burst (>20 epochs, NOT collapsing at 3!)
    // and stays within <1.2m of the true hairpin arc with track-limit cooldown armed.
    TEST_ASSERT_TRUE(rejectedBurstCnt >= 20U);
    TEST_ASSERT_LESS_THAN_FLOAT(1.20f, maxCornerErrM);
    TEST_ASSERT_FALSE(pf.isTrackLimitSettled());

    // Multi-epoch moderate corner (15 deg/s = only 1.5 deg per 10Hz epoch) +
    // centripetal latG yaw-sign auto-calibration test
    hud_pure::TrackPoseFusion2D pfGentle;
    pfGentle.resetYawSignCal(-1.0f);
    double gLat = lat0, gLon = lon0;
    float gHead = 0.0f;
    pfGentle.updateGnss(gLat, gLon, gHead, 20.0f, 1.1f, 0.0f, 1.1f);
    for (int i = 1; i <= 320; ++i) {
        const float turnDps = 15.0f; // 1.5 deg per 10Hz epoch (< old 3.0 deg threshold!)
        const float kinLatG = (20.0f * (turnDps * (float)kD2R)) / 9.80665f;
        const float dH = turnDps * dt;
        const float midRad = (float)((gHead + 0.5f * dH) * kD2R);
        gLat += (double)(20.0f * dt * cosf(midRad)) / latScale;
        gLon += (double)(20.0f * dt * sinf(midRad)) / lonScale;
        gHead = hud_pure::TrackPoseFusion2D::wrap360(gHead + dH);
        // Simulate inverted gyro (+15 dps on right turn)
        pfGentle.predict(20.0f, +turnDps, dt, true, kinLatG);
        if ((i % 20) == 0) {
            pfGentle.updateGnss(gLat, gLon, gHead, 20.0f, 1.1f, 0.0f, 1.1f);
        }
    }
    TEST_ASSERT_TRUE(pfGentle.yawSignLocked);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, +1.0f, pfGentle.yawSign);
}

void test_pit_exit_upstream_of_sf_and_adaptive_gate_margin(void) {
    const hud_pure::TrackSurfaceClass onMain =
        hud_pure::classifyTrackSurface(true, 1.8f, -3.5f, true, 10.0f, 7.0f, true);
    const hud_pure::TrackSurfaceClass onMergeApron =
        hud_pure::classifyTrackSurface(true, 7.0f, 5.8f, true, 9.5f, 7.0f, true);
    const hud_pure::TrackSurfaceClass inPit =
        hud_pure::classifyTrackSurface(true, 14.0f, 7.5f, true, 1.5f, 8.0f, true);

    // 1. Pit exit 10m (0.35s) upstream of S/F: WITHOUT recentPitExit, approach guard
    //    blocks paddock cuts; WITH recentPitExit, both OUTLAP and IDLE Hot-Start
    //    immediately trigger Timed Lap 1!
    TEST_ASSERT_EQUAL_UINT8(
        hud_pure::SF_REJECT,
        hud_pure::evaluateStartFinishCrossing(
            false, onMain, 52.0f, true, 3.0f, 0.0f,
            false, true, false, 10.0f, 0.35f, 10.0f, 0.35f, 2400.0f, true, -1, false));
    TEST_ASSERT_EQUAL_UINT8(
        hud_pure::SF_START_OR_FINISH,
        hud_pure::evaluateStartFinishCrossing(
            false, onMain, 52.0f, true, 3.0f, 0.0f,
            false, true, false, 10.0f, 0.35f, 10.0f, 0.35f, 2400.0f, true, -1, true));
    TEST_ASSERT_EQUAL_UINT8(
        hud_pure::SF_START_OR_FINISH,
        hud_pure::evaluateStartFinishCrossing(
            false, onMergeApron, 48.0f, true, 4.0f, 0.0f,
            true, false, false, 6.0f, 0.25f, 0.0f, 0.0f, 2400.0f, true, -1, true, 1.5f));

    // 2. Driving inside pit lane past S/F MUST still be rejected even if recentPitExit=true
    TEST_ASSERT_EQUAL_UINT8(
        hud_pure::SF_REJECT,
        hud_pure::evaluateStartFinishCrossing(
            true, inPit, 55.0f, true, 0.0f, 0.0f,
            false, true, false, 10.0f, 0.35f, 10.0f, 0.35f, 2400.0f, true, -1, true));

    // 3. Adaptive S/F lateral gate capture margin catches valid crossings slightly past
    //    narrow user-drawn gate posts while rejecting adjacent roads & reverse crossings
    const double lat0 = 43.4795;
    const double lon0 = -3.7955;
    const double lonScale = 111320.0 * cos(lat0 * 0.01745329251994329577);
    const hud_pure::GateLine2D narrowSf =
        hud_pure::makePerpGateFromPoint(lat0, lon0, 0.0f, 5.0f); // 10m total width
    float crossT = 0.0f, frac = 0.0f;
    const double lonEast7m = lon0 + 7.0 / lonScale; // 2m outside 5m half-width post
    TEST_ASSERT_FALSE(hud_pure::checkGateCrossing2D(
        43.47945, lonEast7m, 5.00f, 43.47955, lonEast7m, 5.05f, narrowSf, crossT, frac, 0.0f));
    TEST_ASSERT_TRUE(hud_pure::checkGateCrossing2D(
        43.47945, lonEast7m, 5.00f, 43.47955, lonEast7m, 5.05f, narrowSf, crossT, frac, 3.5f));
    // Reverse crossing with extra width still strictly rejected
    TEST_ASSERT_FALSE(hud_pure::checkGateCrossing2D(
        43.47955, lonEast7m, 5.00f, 43.47945, lonEast7m, 5.05f, narrowSf, crossT, frac, 3.5f));
    // Adjacent service road 16m away still rejected
    const double lonEast16m = lon0 + 16.0 / lonScale;
    TEST_ASSERT_FALSE(hud_pure::checkGateCrossing2D(
        43.47945, lonEast16m, 5.00f, 43.47955, lonEast16m, 5.05f, narrowSf, crossT, frac, 3.5f));
}

void test_persisted_track_ref_trf1_codec_downsample_and_crc(void) {
    static RefTracePt denseTrace[900];
    const float totalLenM = 3600.0f;
    const float totalSec = 96.420f;
    for (size_t i = 0; i < 900; ++i) {
        const float u = (float)i / 899.0f;
        denseTrace[i].distM = u * totalLenM;
        denseTrace[i].timeSec = u * totalSec;
        denseTrace[i].speedKph = 110.0f + 35.0f * sinf(u * 6.28318f);
        denseTrace[i].lat = 43.479500 + 0.0020 * sin((double)u * 6.28318);
        denseTrace[i].lon = -3.795500 + 0.0025 * cos((double)u * 6.28318);
    }

    static uint8_t blob[hud_pure::MAX_PERSISTED_REF_BYTES];
    const size_t encBytes = hud_pure::encodePersistedTrackRef(
        denseTrace, 900, totalLenM, totalSec, false, blob, sizeof(blob));
    TEST_ASSERT_TRUE(encBytes > sizeof(hud_pure::PersistedTrackRefHdr));
    TEST_ASSERT_TRUE(encBytes <= hud_pure::MAX_PERSISTED_REF_BYTES);

    static RefTracePt decoded[400];
    size_t decCount = 0;
    float decLenM = 0.0f, decTimeSec = 0.0f;
    TEST_ASSERT_TRUE(hud_pure::decodePersistedTrackRef(
        blob, encBytes, false, decoded, 400, decCount, decLenM, decTimeSec));
    TEST_ASSERT_EQUAL_UINT32(hud_pure::MAX_PERSISTED_REF_PTS, (uint32_t)decCount);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, totalLenM, decLenM);
    TEST_ASSERT_FLOAT_WITHIN(0.002f, totalSec, decTimeSec);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, decoded[0].distM);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, totalLenM, decoded[decCount - 1].distM);
    TEST_ASSERT_FLOAT_WITHIN(0.002f, totalSec, decoded[decCount - 1].timeSec);
    TEST_ASSERT_FLOAT_WITHIN(1e-6f, (float)denseTrace[0].lat, (float)decoded[0].lat);
    for (size_t i = 1; i < decCount; ++i) {
        TEST_ASSERT_TRUE(decoded[i].distM > decoded[i - 1].distM);
    }

    // Wrong track direction flag must reject cleanly
    TEST_ASSERT_FALSE(hud_pure::decodePersistedTrackRef(
        blob, encBytes, true, decoded, 400, decCount, decLenM, decTimeSec));

    // 1-bit payload corruption must fail CRC32 check
    blob[encBytes / 2] ^= 0x04U;
    TEST_ASSERT_FALSE(hud_pure::decodePersistedTrackRef(
        blob, encBytes, false, decoded, 400, decCount, decLenM, decTimeSec));
}

void test_gnss_adequacy_progress_and_hysteresis(void) {
    // Offline receiver -> 0%
    const auto off = hud_pure::evalGnssAdequacyProgress(false, false, 10, 8, 1.0f, 1.5f, false, 9);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.0f, off.progress);
    TEST_ASSERT_FALSE(off.adequate);
    TEST_ASSERT_EQUAL_UINT8(0, off.litLeds);

    // Searching without fix -> 0.08..0.45
    const auto search = hud_pure::evalGnssAdequacyProgress(true, false, 5, 0, 9.9f, 50.0f, false, 9);
    TEST_ASSERT_FALSE(search.adequate);
    TEST_ASSERT_TRUE(search.progress >= 0.08f && search.progress <= 0.45f);
    TEST_ASSERT_TRUE(search.litLeds >= 1 && search.litLeds <= 4);

    // Weak 3D fix (5 sats, hdop 3.2, hAcc 7.0) -> ~0.55..0.72
    const auto weak = hud_pure::evalGnssAdequacyProgress(true, true, 10, 5, 3.2f, 7.0f, false, 9);
    TEST_ASSERT_FALSE(weak.adequate);
    TEST_ASSERT_TRUE(weak.progress >= 0.55f && weak.progress <= 0.72f);

    // Almost adequate (7 sats, hdop 2.3, hAcc 3.5) -> ~0.85..0.92
    const auto nearOk = hud_pure::evalGnssAdequacyProgress(true, true, 12, 7, 2.3f, 3.5f, false, 9);
    TEST_ASSERT_FALSE(nearOk.adequate);
    TEST_ASSERT_TRUE(nearOk.progress >= 0.85f && nearOk.progress <= 0.92f);

    // Adequate (8 sats, hdop 1.4, hAcc 1.8) -> 1.0, adequate == true
    const auto ok = hud_pure::evalGnssAdequacyProgress(true, true, 14, 8, 1.4f, 1.8f, false, 9);
    TEST_ASSERT_TRUE(ok.adequate);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, ok.progress);
    TEST_ASSERT_EQUAL_UINT8(9, ok.litLeds);

    // Hysteresis holds (5 sats, hdop 2.5, hAcc 4.5) when previously adequate
    const auto hold = hud_pure::evalGnssAdequacyProgress(true, true, 9, 5, 2.5f, 4.5f, true, 9);
    TEST_ASSERT_TRUE(hold.adequate);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, hold.progress);

    // Hysteresis drops when HDOP degrades to 3.0
    const auto drop = hud_pure::evalGnssAdequacyProgress(true, true, 9, 5, 3.0f, 4.5f, true, 9);
    TEST_ASSERT_FALSE(drop.adequate);
    TEST_ASSERT_TRUE(drop.progress < 1.0f);
}

void test_granular_cfg_clamping_and_helpers(void) {
    // Default sanity check
    GranularCfg def{};
    TEST_ASSERT_FALSE(def.deltaLedLinear);
    TEST_ASSERT_TRUE(def.ledDeltaOn);
    TEST_ASSERT_TRUE(def.ledSideGOn);
    TEST_ASSERT_TRUE(def.ledChassisAidOn);
    TEST_ASSERT_TRUE(def.ledHazardOn);
    TEST_ASSERT_TRUE(def.ledDeltaSpillOn);
    hud_granular::clampCfg(def);
    TEST_ASSERT_EQUAL_UINT8(0, def.pitSpeedOverrideKph);
    TEST_ASSERT_EQUAL_UINT8(4, def.lapHoldDurSec);
    TEST_ASSERT_EQUAL_UINT8(0, def.purpleDeltaTenths);
    TEST_ASSERT_EQUAL_UINT8(29, def.codriverLookaheadTenths);
    TEST_ASSERT_EQUAL_UINT8(1, def.recceCornerSens);
    TEST_ASSERT_EQUAL_UINT8(20, def.dragLaunchGHund);
    TEST_ASSERT_TRUE(def.dragAutoArmOn);
    TEST_ASSERT_EQUAL_UINT8(0, def.chassisAidPreset);
    TEST_ASSERT_EQUAL_UINT8(120, def.oilWarnC);
    TEST_ASSERT_EQUAL_UINT8(100, def.ectWarnC);
    TEST_ASSERT_EQUAL_UINT8(17, def.boostWarnTenthsBar);
    TEST_ASSERT_EQUAL_UINT8(18, def.tpmsMinTenthsBar);
    TEST_ASSERT_TRUE(def.coldAlertsOn);
    TEST_ASSERT_TRUE(def.nonCritPopupsOn);
    TEST_ASSERT_EQUAL_UINT8(15, def.ignSleepDelaySec);
    TEST_ASSERT_EQUAL_UINT16(120, def.screenTimeoutSec);
    TEST_ASSERT_EQUAL_INT8(-4, def.micClapDbfs);
    TEST_ASSERT_TRUE(def.shiftBeepOn);
    TEST_ASSERT_TRUE(def.autoPopupsOn);
    TEST_ASSERT_EQUAL_UINT8(0, def.bootViewIdx);
    TEST_ASSERT_EQUAL_UINT8(65, def.ledHwCapPct);
    TEST_ASSERT_FALSE(def.pmicVreg410);
    TEST_ASSERT_EQUAL_UINT8(80, def.pmicBatCompMohm);
    TEST_ASSERT_EQUAL_UINT16(1024, def.pmicMaxChgMa);
    TEST_ASSERT_EQUAL_UINT8(10, def.gnssMinElevDeg);
    TEST_ASSERT_EQUAL_UINT8(18, def.gnssMinCnoDb);
    TEST_ASSERT_TRUE(def.gnssSbasOn);
    TEST_ASSERT_EQUAL_UINT8(0, def.ekfGnssLagMs);
    TEST_ASSERT_FALSE(def.deltaLedLinear);
    TEST_ASSERT_TRUE(def.ledDeltaOn);
    TEST_ASSERT_TRUE(def.ledSideGOn);
    TEST_ASSERT_TRUE(def.ledChassisAidOn);
    TEST_ASSERT_TRUE(def.ledHazardOn);
    TEST_ASSERT_TRUE(def.ledDeltaSpillOn);

    // Out-of-range low clamping & discrete snapping
    GranularCfg lo{};
    lo.pitSpeedOverrideKph = 12;
    lo.lapHoldDurSec = 0;
    lo.purpleDeltaTenths = 2;
    lo.codriverLookaheadTenths = 5;
    lo.recceCornerSens = 0;
    lo.dragLaunchGHund = 3;
    lo.chassisAidPreset = 0;
    lo.oilWarnC = 80;
    lo.ectWarnC = 70;
    lo.boostWarnTenthsBar = 4;
    lo.tpmsMinTenthsBar = 8;
    lo.ignSleepDelaySec = 6;
    lo.screenTimeoutSec = 5;
    lo.micClapDbfs = -45;
    lo.bootViewIdx = 0;
    lo.ledHwCapPct = 10;
    lo.pmicBatCompMohm = 5;
    lo.pmicMaxChgMa = 100;
    lo.gnssMinElevDeg = 1;
    lo.gnssMinCnoDb = 2;
    lo.ekfGnssLagMs = 10;
    hud_granular::clampCfg(lo);
    TEST_ASSERT_EQUAL_UINT8(40, lo.pitSpeedOverrideKph);
    TEST_ASSERT_EQUAL_UINT8(2, lo.lapHoldDurSec);
    TEST_ASSERT_EQUAL_UINT8(5, lo.purpleDeltaTenths);
    TEST_ASSERT_EQUAL_UINT8(15, lo.codriverLookaheadTenths);
    TEST_ASSERT_EQUAL_UINT8(10, lo.dragLaunchGHund);
    TEST_ASSERT_EQUAL_UINT8(110, lo.oilWarnC);
    TEST_ASSERT_EQUAL_UINT8(95, lo.ectWarnC);
    TEST_ASSERT_EQUAL_UINT8(12, lo.boostWarnTenthsBar);
    TEST_ASSERT_EQUAL_UINT8(14, lo.tpmsMinTenthsBar);
    TEST_ASSERT_EQUAL_UINT8(0, lo.ignSleepDelaySec);
    TEST_ASSERT_EQUAL_UINT16(30, lo.screenTimeoutSec);
    TEST_ASSERT_EQUAL_INT8(-12, lo.micClapDbfs);
    TEST_ASSERT_EQUAL_UINT8(30, lo.ledHwCapPct);
    TEST_ASSERT_EQUAL_UINT8(0, lo.pmicBatCompMohm);
    TEST_ASSERT_EQUAL_UINT16(512, lo.pmicMaxChgMa);
    TEST_ASSERT_EQUAL_UINT8(5, lo.gnssMinElevDeg);
    TEST_ASSERT_EQUAL_UINT8(10, lo.gnssMinCnoDb);
    TEST_ASSERT_EQUAL_UINT8(0, lo.ekfGnssLagMs);

    // Out-of-range high clamping & step snapping
    GranularCfg hi{};
    hi.pitSpeedOverrideKph = 200;
    hi.lapHoldDurSec = 99;
    hi.purpleDeltaTenths = 99;
    hi.codriverLookaheadTenths = 99;
    hi.recceCornerSens = 9;
    hi.dragLaunchGHund = 99;
    hi.chassisAidPreset = 99;
    hi.oilWarnC = 200;
    hi.ectWarnC = 150;
    hi.boostWarnTenthsBar = 50;
    hi.tpmsMinTenthsBar = 40;
    hi.ignSleepDelaySec = 120;
    hi.screenTimeoutSec = 999;
    hi.micClapDbfs = 25;
    hi.bootViewIdx = 99;
    hi.ledHwCapPct = 250;
    hi.pmicBatCompMohm = 200;
    hi.pmicMaxChgMa = 5000;
    hi.gnssMinElevDeg = 45;
    hi.gnssMinCnoDb = 50;
    hi.ekfGnssLagMs = 240;
    hud_granular::clampCfg(hi);
    TEST_ASSERT_EQUAL_UINT8(80, hi.pitSpeedOverrideKph);
    TEST_ASSERT_EQUAL_UINT8(8, hi.lapHoldDurSec);
    TEST_ASSERT_EQUAL_UINT8(50, hi.purpleDeltaTenths);
    TEST_ASSERT_EQUAL_UINT8(45, hi.codriverLookaheadTenths);
    TEST_ASSERT_EQUAL_UINT8(2, hi.recceCornerSens);
    TEST_ASSERT_EQUAL_UINT8(35, hi.dragLaunchGHund);
    TEST_ASSERT_EQUAL_UINT8(3, hi.chassisAidPreset);
    TEST_ASSERT_EQUAL_UINT8(135, hi.oilWarnC);
    TEST_ASSERT_EQUAL_UINT8(110, hi.ectWarnC);
    TEST_ASSERT_EQUAL_UINT8(24, hi.boostWarnTenthsBar);
    TEST_ASSERT_EQUAL_UINT8(21, hi.tpmsMinTenthsBar);
    TEST_ASSERT_EQUAL_UINT8(60, hi.ignSleepDelaySec);
    TEST_ASSERT_EQUAL_UINT16(300, hi.screenTimeoutSec);
    TEST_ASSERT_EQUAL_INT8(0, hi.micClapDbfs);
    TEST_ASSERT_EQUAL_UINT8(4, hi.bootViewIdx);
    TEST_ASSERT_EQUAL_UINT8(100, hi.ledHwCapPct);
    TEST_ASSERT_EQUAL_UINT8(80, hi.pmicBatCompMohm);
    TEST_ASSERT_EQUAL_UINT16(2048, hi.pmicMaxChgMa);
    TEST_ASSERT_EQUAL_UINT8(15, hi.gnssMinElevDeg);
    TEST_ASSERT_EQUAL_UINT8(22, hi.gnssMinCnoDb);
    TEST_ASSERT_EQUAL_UINT8(200, hi.ekfGnssLagMs);

    // Legacy NVS value 160 ms stays untouched and cycleEkfLagMs steps 0->50..200->0
    GranularCfg leg{};
    leg.ekfGnssLagMs = 160;
    hud_granular::clampCfg(leg);
    TEST_ASSERT_EQUAL_UINT8(160, leg.ekfGnssLagMs);
    TEST_ASSERT_EQUAL_UINT8(50, hud_granular::cycleEkfLagMs(0));
    TEST_ASSERT_EQUAL_UINT8(170, hud_granular::cycleEkfLagMs(160));
    TEST_ASSERT_EQUAL_UINT8(200, hud_granular::cycleEkfLagMs(190));
    TEST_ASSERT_EQUAL_UINT8(0, hud_granular::cycleEkfLagMs(200));

    // Non-default LED curve & layer toggle states survive clampCfg
    GranularCfg ledToggled{};
    ledToggled.deltaLedLinear = true;
    ledToggled.ledDeltaOn = false;
    ledToggled.ledSideGOn = false;
    ledToggled.ledChassisAidOn = false;
    ledToggled.ledHazardOn = false;
    ledToggled.ledDeltaSpillOn = false;
    hud_granular::clampCfg(ledToggled);
    TEST_ASSERT_TRUE(ledToggled.deltaLedLinear);
    TEST_ASSERT_FALSE(ledToggled.ledDeltaOn);
    TEST_ASSERT_FALSE(ledToggled.ledSideGOn);
    TEST_ASSERT_FALSE(ledToggled.ledChassisAidOn);
    TEST_ASSERT_FALSE(ledToggled.ledHazardOn);
    TEST_ASSERT_FALSE(ledToggled.ledDeltaSpillOn);

    // EV Mass 25kg step snapping & 800..3000kg clamping
    TEST_ASSERT_EQUAL_UINT16(800, hud_granular::clampEvMassKg(400));
    TEST_ASSERT_EQUAL_UINT16(1825, hud_granular::clampEvMassKg(1814));
    TEST_ASSERT_EQUAL_UINT16(1850, hud_granular::clampEvMassKg(1840));
    TEST_ASSERT_EQUAL_UINT16(3000, hud_granular::clampEvMassKg(4200));

    // Fine Co-Driver lead meters & SY6970 register helpers
    TEST_ASSERT_TRUE(hud_pure::codriverLeadMetersSec(30.0f, 4.5f) >
                     hud_pure::codriverLeadMetersSec(30.0f, 1.5f));
    TEST_ASSERT_EQUAL_HEX8(0x95U, hud_granular::sy6970Reg08ForBatComp(80));
    TEST_ASSERT_EQUAL_HEX8(0x4DU, hud_granular::sy6970Reg08ForBatComp(40));
    TEST_ASSERT_EQUAL_HEX8(0x01U, hud_granular::sy6970Reg08ForBatComp(0));
    TEST_ASSERT_TRUE(hud_granular::sy6970VregBits(false) >
                     hud_granular::sy6970VregBits(true));

    // Recce sensitivity scale & Chassis aid presets
    TEST_ASSERT_TRUE(hud_granular::recceCornerCurvatureScale(0) > 1.0f);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 1.0f, hud_granular::recceCornerCurvatureScale(1));
    TEST_ASSERT_TRUE(hud_granular::recceCornerCurvatureScale(2) < 1.0f);
    TEST_ASSERT_FALSE(hud_granular::getChassisAidThresholds(AID_PRESET_OFF).enabled);
    TEST_ASSERT_TRUE(hud_granular::getChassisAidThresholds(AID_PRESET_SLICK).latG >
                     hud_granular::getChassisAidThresholds(AID_PRESET_STREET).latG);
}

void test_ubx_itow_nano_week_rollover_and_gnss_lap_timing(void) {
    // 10 Hz mid-second delta must NOT double-count milliseconds
    TEST_ASSERT_EQUAL_INT64(
        100003000LL,
        hud_pure::ubxITowNanoDeltaNs(10100U, 100012000L, 10200U, 200015000L));
    TEST_ASSERT_TRUE(fabs(
        hud_pure::ubxITowNanoDeltaSec(10100U, 100012000L, 10200U, 200015000L) -
        0.100003) < 1e-9);

    // Integer-second wrap with negative nano offset (-200 us)
    TEST_ASSERT_EQUAL_INT64(
        99790000LL,
        hud_pure::ubxITowNanoDeltaNs(10900U, 900010000L, 11000U, -200000L));

    // GPS week rollover (604800000 ms) forward and reverse
    TEST_ASSERT_EQUAL_INT64(
        100100000LL,
        hud_pure::ubxITowNanoDeltaNs(604799950U, 950120000L, 50U, 50220000L));
    TEST_ASSERT_EQUAL_INT64(
        -100100000LL,
        hud_pure::ubxITowNanoDeltaNs(50U, 50220000L, 604799950U, 950120000L));

    // Monotonic GNSS clock + interpolated gate crossing across GPS week rollover
    hud_pure::UbxMonotonicClock clk;
    double t0 = 0.0, t1 = 0.0, t2 = 0.0, t3 = 0.0;
    double t4 = 0.0, t5 = 0.0, t6 = 0.0, t7 = 0.0;
    TEST_ASSERT_TRUE(fabs(clk.stepEpoch(604790000U, 0L, t0)) < 1e-9);
    TEST_ASSERT_TRUE(fabs(clk.stepEpoch(604790100U, 100000000L, t1) - 0.1) < 1e-9);
    clk.stepEpoch(604799950U, 950000000L, t2);
    TEST_ASSERT_TRUE(fabs(clk.stepEpoch(50U, 50000000L, t3) - 0.1) < 1e-9);
    clk.stepEpoch(10000U, 0L, t4);
    TEST_ASSERT_TRUE(fabs(clk.stepEpoch(10100U, 100000000L, t5) - 0.1) < 1e-9);
    clk.stepEpoch(20000U, 0L, t6);
    TEST_ASSERT_TRUE(fabs(clk.stepEpoch(20100U, 100000000L, t7) - 0.1) < 1e-9);

    const hud_pure::GateLine2D gSf =
        hud_pure::makePerpGateFromPoint(43.4795, -3.7955, 0.0f, 10.0f);
    float gT = 0.0f, gF = 0.0f;
    TEST_ASSERT_TRUE(hud_pure::checkGateCrossing2D(
        43.47946, -3.7955, 0.0f, 43.47956, -3.7955, 0.1f, gSf, gT, gF, 0.0f));

    const double lapStart = hud_pure::interpEpochTimeDouble(t0, t1, gF);
    const double s1Cross = hud_pure::interpEpochTimeDouble(t2, t3, 0.5f);
    const double s2Cross = hud_pure::interpEpochTimeDouble(t4, t5, 0.25f);
    const double sfCross = hud_pure::interpEpochTimeDouble(t6, t7, 0.6f);
    const double lapDur = sfCross - lapStart;
    const double s1Dur = s1Cross - lapStart;
    const double s2Dur = s2Cross - s1Cross;
    const double s3Dur = sfCross - s2Cross;
    TEST_ASSERT_TRUE(fabs(lapDur - 30.02) < 1e-4);
    TEST_ASSERT_TRUE(fabs((s1Dur + s2Dur + s3Dur) - lapDur) < 1e-6);

    // Non-decreasing guard on backwards glitch
    double tBack = 0.0;
    const double dBack = clk.stepEpoch(20050U, 50000000L, tBack);
    TEST_ASSERT_TRUE(fabs(dBack) < 1e-9);
    TEST_ASSERT_TRUE(fabs(tBack - t7) < 1e-9);
}

void test_theoretical_best_lap_and_lap_sync_code(void) {
    // 1. 3-sector valid laps with positive potential gain
    const float bestSec3[3] = {31.20f, 34.50f, 28.10f}; // sum = 93.80s
    const hud_pure::TheoreticalBestResult rValid =
        hud_pure::computeTheoreticalBestLap(bestSec3, 3, 94.55f);
    TEST_ASSERT_TRUE(rValid.valid);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 93.80f, rValid.theoreticalBestSec);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 0.75f, rValid.potentialGainSec);

    char csBuf[16] = "";
    hud_pure::formatLapTimeCs(rValid.theoreticalBestSec, csBuf, sizeof(csBuf));
    TEST_ASSERT_EQUAL_STRING("1:33.80", csBuf);

    // 2. Missing / invalid sector data or invalid best lap -> unavailable
    const float missingSec[3] = {31.20f, 0.0f, 28.10f};
    const hud_pure::TheoreticalBestResult rMissing =
        hud_pure::computeTheoreticalBestLap(missingSec, 3, 94.55f);
    TEST_ASSERT_FALSE(rMissing.valid);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, rMissing.theoreticalBestSec);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, rMissing.potentialGainSec);

    const float nanSec[3] = {31.20f, NAN, 28.10f};
    TEST_ASSERT_FALSE(hud_pure::computeTheoreticalBestLap(nanSec, 3, 94.55f).valid);
    TEST_ASSERT_FALSE(hud_pure::computeTheoreticalBestLap(bestSec3, 3, 0.0f).valid);
    TEST_ASSERT_FALSE(hud_pure::computeTheoreticalBestLap(bestSec3, 0, 94.55f).valid);
    TEST_ASSERT_FALSE(hud_pure::computeTheoreticalBestLap(nullptr, 3, 94.55f).valid);

    hud_pure::formatLapTimeCs(0.0f, csBuf, sizeof(csBuf));
    TEST_ASSERT_EQUAL_STRING("--:--.--", csBuf);

    // 3. Single-lap zero-gain case (and float-rounding clamp at 0.0f)
    const float singleSec[3] = {32.00f, 35.00f, 29.00f}; // sum = 96.00s
    const hud_pure::TheoreticalBestResult rSingle =
        hud_pure::computeTheoreticalBestLap(singleSec, 3, 96.00f);
    TEST_ASSERT_TRUE(rSingle.valid);
    TEST_ASSERT_FLOAT_WITHIN(0.001f, 96.00f, rSingle.theoreticalBestSec);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, rSingle.potentialGainSec);

    const hud_pure::TheoreticalBestResult rRounded =
        hud_pure::computeTheoreticalBestLap(singleSec, 3, 95.999f);
    TEST_ASSERT_TRUE(rRounded.valid);
    TEST_ASSERT_FLOAT_WITHIN(0.0001f, 0.0f, rRounded.potentialGainSec);

    // 4. Deterministic video-sync lap code format "L<lap> #<2-hex>"
    char syncA[16] = "";
    char syncB[16] = "";
    hud_pure::formatLapSyncCode(4, 123456UL, syncA, sizeof(syncA));
    hud_pure::formatLapSyncCode(4, 123456UL, syncB, sizeof(syncB));
    TEST_ASSERT_EQUAL_STRING(syncA, syncB);
    TEST_ASSERT_EQUAL_UINT32(7U, (uint32_t)strlen(syncA));
    TEST_ASSERT_EQUAL_CHAR('L', syncA[0]);
    TEST_ASSERT_EQUAL_CHAR('0', syncA[1]);
    TEST_ASSERT_EQUAL_CHAR('4', syncA[2]);
    TEST_ASSERT_EQUAL_CHAR(' ', syncA[3]);
    TEST_ASSERT_EQUAL_CHAR('#', syncA[4]);

    // 5. Stint + Lap optical sync code format "S<stint> L<lap> #<2-hex>"
    char stintSync[20] = "";
    hud_pure::formatStintLapSyncCode(3, 4, 123456UL, stintSync, sizeof(stintSync));
    TEST_ASSERT_EQUAL_UINT32(11U, (uint32_t)strlen(stintSync));
    TEST_ASSERT_EQUAL_CHAR('S', stintSync[0]);
    TEST_ASSERT_EQUAL_CHAR('0', stintSync[1]);
    TEST_ASSERT_EQUAL_CHAR('3', stintSync[2]);
    TEST_ASSERT_EQUAL_CHAR(' ', stintSync[3]);
    TEST_ASSERT_EQUAL_STRING(syncA, stintSync + 4);
}

void test_casual_friends_projected_rank_auto_rival_and_overtake(void) {
    // 4 drivers: D0=98.0 (P3), D1=95.0 (P1), D2=96.5 (P2), D3=100.2 (P4)
    float laps[6] = {98.0f, 95.0f, 96.5f, 100.2f, 0.0f, 0.0f};

    // D3 (currently P4) predicting 96.1s -> projects P2 (+2 climb), ahead is D0 (P3)
    const auto pr = hud_pure::computeProjectedRank(laps, 6, 3, 96.1f);
    TEST_ASSERT_TRUE(pr.valid);
    TEST_ASSERT_EQUAL_UINT8(4, pr.currentPos);
    TEST_ASSERT_EQUAL_UINT8(2, pr.projPos);
    TEST_ASSERT_EQUAL_INT8(2, pr.posDelta);
    TEST_ASSERT_EQUAL_UINT8(4, pr.totalRanked);
    TEST_ASSERT_EQUAL_UINT8(0, pr.aheadDriverIdx);

    // D3 predicting 94.5s -> projects P1 (+3 climb)
    const auto prP1 = hud_pure::computeProjectedRank(laps, 6, 3, 94.5f);
    TEST_ASSERT_EQUAL_UINT8(1, prP1.projPos);
    TEST_ASSERT_EQUAL_INT8(3, prP1.posDelta);

    // Unranked D4 predicting 97.2s -> projects P3 out of 5, ahead is slowest ranked D3
    const auto prNew = hud_pure::computeProjectedRank(laps, 6, 4, 97.2f);
    TEST_ASSERT_TRUE(prNew.valid);
    TEST_ASSERT_EQUAL_UINT8(0, prNew.currentPos);
    TEST_ASSERT_EQUAL_UINT8(3, prNew.projPos);
    TEST_ASSERT_EQUAL_UINT8(5, prNew.totalRanked);
    TEST_ASSERT_EQUAL_UINT8(3, prNew.aheadDriverIdx);

    // Auto-rival selection with full trace mask
    const uint32_t allTraces = 0x0FU;
    TEST_ASSERT_EQUAL_UINT8(3, hud_pure::selectAutoRivalDriver(
        hud_pure::DELTA_TGT_OWN, laps, 6, 3, allTraces));
    TEST_ASSERT_EQUAL_UINT8(1, hud_pure::selectAutoRivalDriver(
        hud_pure::DELTA_TGT_LEADER, laps, 6, 3, allTraces));
    // P4 (D3) chases P3 (D0); P3 (D0) chases P2 (D2); P2 (D2) chases P1 (D1); P1 chases self
    TEST_ASSERT_EQUAL_UINT8(0, hud_pure::selectAutoRivalDriver(
        hud_pure::DELTA_TGT_AUTO_RIVAL, laps, 6, 3, allTraces));
    TEST_ASSERT_EQUAL_UINT8(2, hud_pure::selectAutoRivalDriver(
        hud_pure::DELTA_TGT_AUTO_RIVAL, laps, 6, 0, allTraces));
    TEST_ASSERT_EQUAL_UINT8(1, hud_pure::selectAutoRivalDriver(
        hud_pure::DELTA_TGT_AUTO_RIVAL, laps, 6, 2, allTraces));
    TEST_ASSERT_EQUAL_UINT8(1, hud_pure::selectAutoRivalDriver(
        hud_pure::DELTA_TGT_AUTO_RIVAL, laps, 6, 1, allTraces));
    // Unranked D4 chases slowest ranked D3 first; if D3 has no trace, walks up to D0
    TEST_ASSERT_EQUAL_UINT8(3, hud_pure::selectAutoRivalDriver(
        hud_pure::DELTA_TGT_AUTO_RIVAL, laps, 6, 4, allTraces));
    TEST_ASSERT_EQUAL_UINT8(0, hud_pure::selectAutoRivalDriver(
        hud_pure::DELTA_TGT_AUTO_RIVAL, laps, 6, 4, (1UL << 0) | (1UL << 1)));

    // Overtake detection: D3 improves from 100.2s -> 96.2s (P4 -> P2, beating D2 96.5s by 0.3s)
    float newLaps[6] = {98.0f, 95.0f, 96.5f, 96.2f, 0.0f, 0.0f};
    const auto ov = hud_pure::detectOvertakeOnLap(laps, newLaps, 6, 3);
    TEST_ASSERT_TRUE(ov.climbed);
    TEST_ASSERT_FALSE(ov.tookP1);
    TEST_ASSERT_EQUAL_UINT8(4, ov.oldPos);
    TEST_ASSERT_EQUAL_UINT8(2, ov.newPos);
    TEST_ASSERT_EQUAL_UINT8(2, ov.posGain);
    TEST_ASSERT_EQUAL_UINT8(2, ov.beatenDriverIdx);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.30f, ov.marginSec);

    // Overtake P1: D3 improves from 96.2s -> 94.8s (P2 -> P1, beating D1 95.0s by 0.2s)
    float p1Laps[6] = {98.0f, 95.0f, 96.5f, 94.8f, 0.0f, 0.0f};
    const auto ovP1 = hud_pure::detectOvertakeOnLap(newLaps, p1Laps, 6, 3);
    TEST_ASSERT_TRUE(ovP1.climbed);
    TEST_ASSERT_TRUE(ovP1.tookP1);
    TEST_ASSERT_EQUAL_UINT8(1, ovP1.newPos);
    TEST_ASSERT_EQUAL_UINT8(1, ovP1.beatenDriverIdx);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.20f, ovP1.marginSec);

    // Driver signature colors: distinct across first 8 slots, valid contrast text
    for (uint8_t i = 0; i < 8; ++i) {
        TEST_ASSERT_NOT_EQUAL(0x0000U, hud_pure::driverSignatureColor565(i));
        for (uint8_t j = i + 1; j < 8; ++j) {
            TEST_ASSERT_NOT_EQUAL(hud_pure::driverSignatureColor565(i),
                                  hud_pure::driverSignatureColor565(j));
        }
    }
    TEST_ASSERT_EQUAL_HEX16(0x0000U, hud_pure::driverSignatureText565(0));
    TEST_ASSERT_EQUAL_HEX16(0xFFFFU, hud_pure::driverSignatureText565(3));
}

void test_sy6970_vbus_and_charge_popup_screen_off_logic(void) {
    // Live REG0B PG_STAT / BUS_STAT / CHRG_STAT and REG11[7] BUS_GD detection (excluding OTG=7)
    TEST_ASSERT_TRUE(hud_pure::sy6970VbusPresentFromRegs(true, 0x04U, true, 0x00U));  // PG_STAT
    TEST_ASSERT_TRUE(hud_pure::sy6970VbusPresentFromRegs(true, 0x60U, false, 0x00U)); // DCP
    TEST_ASSERT_TRUE(hud_pure::sy6970VbusPresentFromRegs(true, 0x10U, false, 0x00U)); // Fast chg
    TEST_ASSERT_FALSE(hud_pure::sy6970VbusPresentFromRegs(true, 0xE0U, true, 0x80U)); // OTG only
    TEST_ASSERT_TRUE(hud_pure::sy6970VbusPresentFromRegs(true, 0x00U, true, 0x80U));  // BUS_GD comparator (AUTO_DPDM off)
    TEST_ASSERT_FALSE(hud_pure::sy6970VbusPresentFromRegs(true, 0x00U, true, 0x00U)); // Unplugged
    TEST_ASSERT_TRUE(hud_pure::sy6970VbusPresentFromRegs(false, 0x00U, true, 0x80U)); // Fallback if REG0B failed

    // Plug-in while screen is OFF -> LED-only charging animation, screen stays OFF
    hud_pure::ChargePopupState st = {};
    bool timedOut = true;
    float idleSec = 120.0f;
    hud_pure::onChargeVbusEdge(st, true, false, true, 10000UL, 3000UL, timedOut);
    TEST_ASSERT_TRUE(hud_pure::isChargePopupActive(st, 10050UL));
    TEST_ASSERT_TRUE(st.ledOnly);
    TEST_ASSERT_TRUE(timedOut);
    TEST_ASSERT_FALSE(hud_pure::stepChargePopupExpiry(st, 10500UL, timedOut, idleSec));
    TEST_ASSERT_TRUE(timedOut);

    // After 3s expiry -> LED animation stops, screen stays OFF
    TEST_ASSERT_FALSE(hud_pure::stepChargePopupExpiry(st, 13000UL, timedOut, idleSec));
    TEST_ASSERT_FALSE(st.ledOnly);
    TEST_ASSERT_FALSE(hud_pure::isChargePopupActive(st, 13000UL));
    TEST_ASSERT_TRUE(timedOut);

    // Unplugging mid-animation clears LED popup immediately while screen stays OFF
    hud_pure::onChargeVbusEdge(st, true, false, true, 20000UL, 3000UL, timedOut);
    TEST_ASSERT_TRUE(st.ledOnly);
    hud_pure::onChargeVbusEdge(st, false, true, true, 20800UL, 3000UL, timedOut);
    TEST_ASSERT_FALSE(st.ledOnly);
    TEST_ASSERT_FALSE(hud_pure::isChargePopupActive(st, 20800UL));
    TEST_ASSERT_TRUE(timedOut);

    // Tapping while screen is OFF wakes HUD, clears LED-only popup, and swallows wake tap
    hud_pure::onChargeVbusEdge(st, true, false, true, 30000UL, 3000UL, timedOut);
    TEST_ASSERT_TRUE(hud_pure::onChargeUserActivity(st, timedOut, idleSec));
    TEST_ASSERT_FALSE(st.ledOnly);
    TEST_ASSERT_FALSE(hud_pure::isChargePopupActive(st, 30500UL));
    TEST_ASSERT_FALSE(timedOut);
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 0.0f, idleSec);

    // Plug-in while screen is ON -> compact banner (ledOnly == false) and stays awake
    hud_pure::onChargeVbusEdge(st, true, false, true, 40000UL, 3000UL, timedOut);
    TEST_ASSERT_TRUE(hud_pure::isChargePopupActive(st, 40500UL));
    TEST_ASSERT_FALSE(st.ledOnly);
    TEST_ASSERT_TRUE(hud_pure::stepChargePopupExpiry(st, 41000UL, timedOut, idleSec));
    TEST_ASSERT_FALSE(hud_pure::stepChargePopupExpiry(st, 43000UL, timedOut, idleSec));
    TEST_ASSERT_FALSE(timedOut);

    // Charge-disabled suppresses popup completely
    timedOut = true;
    hud_pure::onChargeVbusEdge(st, true, false, false, 50000UL, 3000UL, timedOut);
    TEST_ASSERT_FALSE(hud_pure::isChargePopupActive(st, 50100UL));
    TEST_ASSERT_TRUE(timedOut);
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_isotp_reassembly_single_and_multiframe);
    RUN_TEST(test_pid_supported_bitmask);
    RUN_TEST(test_dtc_decode_can_and_legacy_dedup_and_zero_skip);
    RUN_TEST(test_hyundai_220101_valid_and_invalid);
    RUN_TEST(test_vw_meb_22028c_valid_and_invalid);
    RUN_TEST(test_menger_curvature_cases);
    RUN_TEST(test_drag_interp_linear_clamped);
    RUN_TEST(test_ble_exponential_backoff);
    RUN_TEST(test_soundbank_parse_modifiers_to_cues);
    RUN_TEST(test_utf8_spanish_glyph_decoder);
    RUN_TEST(test_gate_line_2d_and_crossing_interpolation);
    RUN_TEST(test_gate_crossing_teleport_and_extra_width_cap);
    RUN_TEST(test_classify_track_surface_pit_hairpin_hysteresis);
    RUN_TEST(test_pose_fusion_2d_low_speed_hairpin_200ms_lag);
    RUN_TEST(test_pose_fusion_2d_hairpin_exit_and_chicane_lag_alignment);
    RUN_TEST(test_pure_json_helpers_and_escape);
    RUN_TEST(test_format_lap_time_and_dual_best_and_slug);
    RUN_TEST(test_i18n_catalog_integrity);
    RUN_TEST(test_null_island_and_mode_filtered_views);
    RUN_TEST(test_microsector_scoring_and_sanitizers);
    RUN_TEST(test_portal_security_and_track_upload_validation);
    RUN_TEST(test_imu_gravity_removal_static_tilted_and_dynamic);
    RUN_TEST(test_gnss_jitter_tracker_and_hdop_stats);
    RUN_TEST(test_dragy_validation_rollout_launch_and_insta360_be81);
    RUN_TEST(test_sensor_fusion_velocity_yaw_and_dr);
    RUN_TEST(test_cockpit_ux_and_gnss_assist);
    RUN_TEST(test_rally_stage_enhancements);
    RUN_TEST(test_friends_mode_v2_helpers);
    RUN_TEST(test_audit_regression_guards);
    RUN_TEST(test_friends_created_driver_cycling);
    RUN_TEST(test_pose_fusion_2d_cornering_and_yaw_sign);
    RUN_TEST(test_racetrack_pit_lane_offtrack_and_sf_rules);
    RUN_TEST(test_pose_fusion_2d_hdop_multipath_rejection);
    RUN_TEST(test_inertial_lat_g_polarity_and_nan_safety);
    RUN_TEST(test_pose_fusion_2d_hairpin_tangent_overshoot_and_sustained_hdop6);
    RUN_TEST(test_pit_exit_upstream_of_sf_and_adaptive_gate_margin);
    RUN_TEST(test_persisted_track_ref_trf1_codec_downsample_and_crc);
    RUN_TEST(test_gnss_adequacy_progress_and_hysteresis);
    RUN_TEST(test_granular_cfg_clamping_and_helpers);
    RUN_TEST(test_ubx_itow_nano_week_rollover_and_gnss_lap_timing);
    RUN_TEST(test_theoretical_best_lap_and_lap_sync_code);
    RUN_TEST(test_casual_friends_projected_rank_auto_rival_and_overtake);
    RUN_TEST(test_sy6970_vbus_and_charge_popup_screen_off_logic);
    return UNITY_END();
}
