#include <unity.h>
#include <math.h>
#include <string.h>

#include "hud_logic_pure.h"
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
    return UNITY_END();
}
