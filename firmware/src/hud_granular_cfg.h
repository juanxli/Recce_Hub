#pragma once

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#ifdef ARDUINO
#include <Arduino.h>
#include <Preferences.h>
#endif

// ============================================================================
// GRANULAR ON-SCREEN SETTINGS & NVS PERSISTENCE (NAMESPACE: "t4s3_cfg2")
// Keeps existing CarProfileSlot v1 binary layout untouched.
// ============================================================================

enum ChassisAidPresetId : uint8_t {
  AID_PRESET_STREET = 0,
  AID_PRESET_TRACK = 1,
  AID_PRESET_SLICK = 2,
  AID_PRESET_OFF = 3
};

struct ChassisAidThresholds {
  bool enabled;
  float brakeG;
  float latG;
  float combG;
  float accelNegG; // negative longitudinal G threshold (e.g. -0.78f)
};

struct GranularCfg {
  // 1. Track / Rally / Recce / Drag / Chassis / Health Tuning
  uint8_t pitSpeedOverrideKph = 0; // 0=TRACK DB, 40, 50, 60, 80 km/h
  uint8_t lapHoldDurSec = 4;       // 2, 4, 6, 8 s
  uint8_t purpleDeltaTenths = 0;   // 0=AUTO, 5, 10, 15, 25, 50 (0.5..5.0 s)
  uint8_t codriverLookaheadTenths = 29; // 15..45 (1.5..4.5 s in 0.2 s steps)
  uint8_t recceCornerSens = 1;          // 0=LOW, 1=MED, 2=HIGH
  uint8_t dragLaunchGHund = 20;         // 10..35 (0.10..0.35 G in 0.05 G steps)
  bool dragAutoArmOn = true;            // Auto-arm drag launch when stationary
  uint8_t chassisAidPreset = 0;         // 0=STREET, 1=TRACK, 2=SLICK, 3=OFF

  uint8_t oilWarnC = 120;          // 110..135 C (5 C steps)
  uint8_t ectWarnC = 100;          // 95..110 C (2 C steps)
  uint8_t boostWarnTenthsBar = 17; // 12..24 (1.2..2.4 bar in 0.1 steps)
  uint8_t tpmsMinTenthsBar = 18;   // 14..21 (1.4..2.1 bar in 0.1 steps)
  bool coldAlertsOn = true;        // Enable COLD engine/pack alerts
  bool nonCritPopupsOn = true;     // Enable modal popups for WARN/COLD

  // 2. Power, Audio, UX, LED, Charger & GNSS/EKF Hardware Tuning
  uint8_t ignSleepDelaySec = 15;   // 0=OFF, 15, 30, 60 s
  uint16_t screenTimeoutSec = 120; // 30, 60, 120, 300 s
  int8_t micClapDbfs = -4;         // 0=OFF, -12..-1 dBFS (1 dB steps)
  bool shiftBeepOn = true;         // Independent redline shift beep toggle
  bool autoPopupsOn = true;        // Pit Recap / Handover / Remount Tilt
  uint8_t bootViewIdx = 0;      // 0=DELTA, 1=CRONO, 2=MAP/NOTES, 3=G, 4=VITALS
  uint8_t ledHwCapPct = 65;     // 30..100 % (5% steps; default 65% = 166/255)
  bool pmicVreg410 = false;     // false=4.20V (4208mV), true=4.10V (4096mV)
  uint8_t pmicBatCompMohm = 80; // 0, 40, 80 mOhm
  uint16_t pmicMaxChgMa = 1024; // 512, 1024, 1536, 2048 mA
  uint8_t gnssMinElevDeg = 10;  // 5..15 deg (1 deg steps)
  uint8_t gnssMinCnoDb = 18;    // 10..22 dB-Hz (1 dB steps)
  bool gnssSbasOn = true;       // SBAS (EGNOS/WAAS) on 10Hz 3-GNSS profile
  uint8_t ekfGnssLagMs = 0;     // 0=AUTO, 50..200 ms (10 ms steps)

  // 3. LED Curve & Layer Toggles
  bool deltaLedLinear = false;  // false=NON-LINEAR (1s->2.5, 5s->MAX), true=LINEAR
  bool ledDeltaOn = true;       // Delta LEDs
  bool ledSideGOn = true;       // Side G-Force LEDs (renderSideGTowers)
  bool ledChassisAidOn = true;  // Chassis Aid LEDs (renderOuterChassisAids)
  bool ledHazardOn = true;      // Hazard Perimeter LEDs ([0,8] caution/danger)
  bool ledDeltaSpillOn = true;  // Spill delta onto side towers when OBD & Side G off
};

namespace hud_granular {

static inline int clampInt(int v, int lo, int hi) {
  return (v < lo) ? lo : ((v > hi) ? hi : v);
}

static inline uint8_t snapNearestU8(int val, const uint8_t *opts, size_t n) {
  uint8_t best = opts[0];
  int bestDiff = (val >= (int)best) ? (val - (int)best) : ((int)best - val);
  for (size_t i = 1; i < n; i++) {
    int d = (val >= (int)opts[i]) ? (val - (int)opts[i]) : ((int)opts[i] - val);
    if (d < bestDiff) {
      bestDiff = d;
      best = opts[i];
    }
  }
  return best;
}

static inline uint16_t snapNearestU16(int val, const uint16_t *opts, size_t n) {
  uint16_t best = opts[0];
  int bestDiff = (val >= (int)best) ? (val - (int)best) : ((int)best - val);
  for (size_t i = 1; i < n; i++) {
    int d = (val >= (int)opts[i]) ? (val - (int)opts[i]) : ((int)opts[i] - val);
    if (d < bestDiff) {
      bestDiff = d;
      best = opts[i];
    }
  }
  return best;
}

static inline uint16_t clampEvMassKg(int kg) {
  int c = clampInt(kg, 800, 3000);
  int snapped = ((c + 12) / 25) * 25;
  return (uint16_t)clampInt(snapped, 800, 3000);
}

static inline void clampCfg(GranularCfg &c) {
  if (c.pitSpeedOverrideKph != 0) {
    static const uint8_t kPitOpts[] = {40, 50, 60, 80};
    c.pitSpeedOverrideKph = snapNearestU8(c.pitSpeedOverrideKph, kPitOpts, 4);
  }

  {
    static const uint8_t kHoldOpts[] = {2, 4, 6, 8};
    c.lapHoldDurSec = snapNearestU8(c.lapHoldDurSec, kHoldOpts, 4);
  }

  if (c.purpleDeltaTenths != 0) {
    static const uint8_t kPurpOpts[] = {5, 10, 15, 25, 50};
    c.purpleDeltaTenths = snapNearestU8(c.purpleDeltaTenths, kPurpOpts, 5);
  }

  {
    int cd = clampInt(c.codriverLookaheadTenths, 15, 45);
    cd = 15 + ((cd - 15 + 1) / 2) * 2;
    c.codriverLookaheadTenths = (uint8_t)clampInt(cd, 15, 45);
  }

  c.recceCornerSens = (uint8_t)clampInt(c.recceCornerSens, 0, 2);

  {
    int dg = clampInt(c.dragLaunchGHund, 10, 35);
    dg = ((dg + 2) / 5) * 5;
    c.dragLaunchGHund = (uint8_t)clampInt(dg, 10, 35);
  }

  c.chassisAidPreset = (uint8_t)clampInt(c.chassisAidPreset, 0, 3);

  {
    int ow = clampInt(c.oilWarnC, 110, 135);
    ow = 110 + ((ow - 110 + 2) / 5) * 5;
    c.oilWarnC = (uint8_t)clampInt(ow, 110, 135);
  }

  c.ectWarnC = (uint8_t)clampInt(c.ectWarnC, 95, 110);
  c.boostWarnTenthsBar = (uint8_t)clampInt(c.boostWarnTenthsBar, 12, 24);
  c.tpmsMinTenthsBar = (uint8_t)clampInt(c.tpmsMinTenthsBar, 14, 21);

  {
    static const uint8_t kIgnOpts[] = {0, 15, 30, 60};
    c.ignSleepDelaySec = snapNearestU8(c.ignSleepDelaySec, kIgnOpts, 4);
  }

  {
    static const uint16_t kTmoOpts[] = {30, 60, 120, 300};
    c.screenTimeoutSec = snapNearestU16(c.screenTimeoutSec, kTmoOpts, 4);
  }

  if (c.micClapDbfs >= 0) {
    c.micClapDbfs = 0;
  } else {
    c.micClapDbfs = (int8_t)clampInt(c.micClapDbfs, -12, -1);
  }

  c.bootViewIdx = (uint8_t)clampInt(c.bootViewIdx, 0, 4);

  {
    int lc = clampInt(c.ledHwCapPct, 30, 100);
    lc = ((lc + 2) / 5) * 5;
    c.ledHwCapPct = (uint8_t)clampInt(lc, 30, 100);
  }

  {
    static const uint8_t kCompOpts[] = {0, 40, 80};
    c.pmicBatCompMohm = snapNearestU8(c.pmicBatCompMohm, kCompOpts, 3);
  }

  {
    static const uint16_t kChgOpts[] = {512, 1024, 1536, 2048};
    c.pmicMaxChgMa = snapNearestU16(c.pmicMaxChgMa, kChgOpts, 4);
  }

  c.gnssMinElevDeg = (uint8_t)clampInt(c.gnssMinElevDeg, 5, 15);
  c.gnssMinCnoDb = (uint8_t)clampInt(c.gnssMinCnoDb, 10, 22);

  if (c.ekfGnssLagMs < 25) {
    c.ekfGnssLagMs = 0;
  } else {
    int lag = clampInt(c.ekfGnssLagMs, 50, 200);
    lag = ((lag + 5) / 10) * 10;
    c.ekfGnssLagMs = (uint8_t)clampInt(lag, 50, 200);
  }
}

// ---- Cycling Helpers for Single-Tap Menu Tiles ----
static inline uint8_t nextU8InList(uint8_t cur, const uint8_t *opts, size_t n) {
  for (size_t i = 0; i < n; i++) {
    if (opts[i] == cur)
      return opts[(i + 1) % n];
  }
  return opts[0];
}

static inline uint16_t nextU16InList(uint16_t cur, const uint16_t *opts,
                                     size_t n) {
  for (size_t i = 0; i < n; i++) {
    if (opts[i] == cur)
      return opts[(i + 1) % n];
  }
  return opts[0];
}

static inline uint8_t cyclePitSpeedOverride(uint8_t cur) {
  static const uint8_t kOpts[] = {0, 40, 50, 60, 80};
  return nextU8InList(cur, kOpts, 5);
}

static inline uint8_t cycleLapHoldSec(uint8_t cur) {
  static const uint8_t kOpts[] = {2, 4, 6, 8};
  return nextU8InList(cur, kOpts, 4);
}

static inline uint8_t cyclePurpleDeltaTenths(uint8_t cur) {
  static const uint8_t kOpts[] = {0, 5, 10, 15, 25, 50};
  return nextU8InList(cur, kOpts, 6);
}

static inline uint8_t stepCodriverTenths(int cur, int deltaTenths) {
  int next = cur + deltaTenths;
  if (next > 45)
    next = 15;
  else if (next < 15)
    next = 45;
  next = 15 + ((next - 15 + 1) / 2) * 2;
  return (uint8_t)clampInt(next, 15, 45);
}

static inline uint8_t legacyCodriverTimingBucket(uint8_t tenths) {
  if (tenths >= 33)
    return 0; // EARLY
  if (tenths <= 23)
    return 2; // LATE
  return 1;   // NORMAL
}

static inline uint8_t cycleDragLaunchGHund(uint8_t cur) {
  int next = (int)cur + 5;
  if (next > 35)
    next = 10;
  return (uint8_t)clampInt(((next + 2) / 5) * 5, 10, 35);
}

static inline uint8_t cycleOilWarnC(uint8_t cur) {
  int next = (int)cur + 5;
  if (next > 135)
    next = 110;
  return (uint8_t)clampInt(110 + ((next - 110 + 2) / 5) * 5, 110, 135);
}

static inline uint8_t cycleEctWarnC(uint8_t cur) {
  static const uint8_t kOpts[] = {95, 96, 98, 100, 102, 104, 106, 108, 110};
  return nextU8InList(cur, kOpts, sizeof(kOpts) / sizeof(kOpts[0]));
}

static inline uint8_t cycleBoostWarnTenths(uint8_t cur) {
  int next = (int)cur + 1;
  if (next > 24)
    next = 12;
  return (uint8_t)clampInt(next, 12, 24);
}

static inline uint8_t cycleTpmsMinTenths(uint8_t cur) {
  int next = (int)cur + 1;
  if (next > 21)
    next = 14;
  return (uint8_t)clampInt(next, 14, 21);
}

static inline uint8_t cycleIgnSleepSec(uint8_t cur) {
  static const uint8_t kOpts[] = {0, 15, 30, 60};
  return nextU8InList(cur, kOpts, 4);
}

static inline uint16_t cycleScreenTimeoutSec(uint16_t cur) {
  static const uint16_t kOpts[] = {30, 60, 120, 300};
  return nextU16InList(cur, kOpts, 4);
}

static inline int8_t cycleMicClapDbfs(int8_t cur) {
  // Sequence: -4 -> -3 -> -2 -> -1 -> OFF(0) -> -12 -> -11 -> ... -> -4
  if (cur == 0)
    return -12;
  if (cur >= -1)
    return 0;
  return (int8_t)(cur + 1);
}

static inline uint8_t cycleBatCompMohm(uint8_t cur) {
  static const uint8_t kOpts[] = {0, 40, 80};
  return nextU8InList(cur, kOpts, 3);
}

static inline uint16_t cycleMaxChgMa(uint16_t cur) {
  static const uint16_t kOpts[] = {512, 1024, 1536, 2048};
  return nextU16InList(cur, kOpts, 4);
}

static inline uint8_t cycleGnssElevDeg(uint8_t cur) {
  return (cur >= 15) ? 5 : (uint8_t)(cur + 1);
}

static inline uint8_t cycleGnssCnoDb(uint8_t cur) {
  return (cur >= 22) ? 10 : (uint8_t)(cur + 1);
}

static inline uint8_t cycleEkfLagMs(uint8_t cur) {
  if (cur == 0)
    return 50;
  if (cur >= 200)
    return 0;
  return (uint8_t)clampInt(((cur + 10 + 5) / 10) * 10, 50, 200);
}

// ---- Physics / Hardware Mapping Helpers ----
static inline float recceCornerCurvatureScale(uint8_t sens) {
  // LOW (0): requires tighter bends (higher K threshold)
  // MED (1): stock K_ENTER=1/280, K_EXIT=1/420
  // HIGH (2): catches gentler sweeping bends (lower K threshold)
  if (sens == 0)
    return 1.30f;
  if (sens >= 2)
    return 0.75f;
  return 1.00f;
}

static inline ChassisAidThresholds getChassisAidThresholds(uint8_t preset) {
  switch (preset) {
  case AID_PRESET_TRACK:
    return {true, 1.10f, 1.30f, 1.35f, -0.92f};
  case AID_PRESET_SLICK:
    return {true, 1.30f, 1.55f, 1.60f, -1.10f};
  case AID_PRESET_OFF:
    return {false, 99.0f, 99.0f, 99.0f, -99.0f};
  case AID_PRESET_STREET:
  default:
    return {true, 0.92f, 1.12f, 1.16f, -0.78f};
  }
}

// SY6970 REG_06H [7:2]: VREG = 3840mV + code * 16mV
// false -> 4208mV (4.20V, code 23), true -> 4096mV (4.10V, code 16)
static inline uint8_t sy6970VregBits(bool vreg410) {
  const uint16_t mv = vreg410 ? 4096U : 4208U;
  return (uint8_t)(((mv - 3840U) / 16U) << 2);
}

// SY6970 REG_08H: [7:5]=BAT_COMP (20mOhm/LSB), [4:2]=VCLAMP (32mV/LSB),
// [1:0]=TREG (01 = 80C)
static inline uint8_t sy6970Reg08ForBatComp(uint8_t batCompMohm) {
  if (batCompMohm == 0)
    return 0x01U; // 0mOhm, +0mV clamp, TREG=80C
  if (batCompMohm <= 40)
    return 0x4DU; // 40mOhm [010], +96mV [011], TREG=80C [01]
  return 0x95U;   // 80mOhm [100], +160mV [101], TREG=80C [01]
}

#ifdef ARDUINO
static constexpr const char *kGranularNvsNs = "t4s3_cfg2";
static constexpr uint8_t kGranularNvsVer = 1;

static inline void loadCfgNvs(GranularCfg &out) {
  GranularCfg def{};
  out = def;
  Preferences p;
  if (!p.begin(kGranularNvsNs, true))
    return;
  if (p.getUChar("ver", 0) == kGranularNvsVer) {
    out.pitSpeedOverrideKph = p.getUChar("pitSpd", def.pitSpeedOverrideKph);
    out.lapHoldDurSec = p.getUChar("lapHold", def.lapHoldDurSec);
    out.purpleDeltaTenths = p.getUChar("purpDlt", def.purpleDeltaTenths);
    out.codriverLookaheadTenths =
        p.getUChar("cdLead", def.codriverLookaheadTenths);
    out.recceCornerSens = p.getUChar("recSens", def.recceCornerSens);
    out.dragLaunchGHund = p.getUChar("drgLnchG", def.dragLaunchGHund);
    out.dragAutoArmOn = p.getBool("drgArm", def.dragAutoArmOn);
    out.chassisAidPreset = p.getUChar("aidPres", def.chassisAidPreset);
    out.oilWarnC = p.getUChar("oilWrnC", def.oilWarnC);
    out.ectWarnC = p.getUChar("ectWrnC", def.ectWarnC);
    out.boostWarnTenthsBar = p.getUChar("bstWrnB", def.boostWarnTenthsBar);
    out.tpmsMinTenthsBar = p.getUChar("tpmsMin", def.tpmsMinTenthsBar);
    out.coldAlertsOn = p.getBool("coldAlr", def.coldAlertsOn);
    out.nonCritPopupsOn = p.getBool("ncPop", def.nonCritPopupsOn);
    out.ignSleepDelaySec = p.getUChar("ignSlp", def.ignSleepDelaySec);
    out.screenTimeoutSec = p.getUShort("scrTmo", def.screenTimeoutSec);
    out.micClapDbfs = (int8_t)p.getChar("clapDb", (int8_t)def.micClapDbfs);
    out.shiftBeepOn = p.getBool("shfBeep", def.shiftBeepOn);
    out.autoPopupsOn = p.getBool("autoPop", def.autoPopupsOn);
    out.bootViewIdx = p.getUChar("bootVw", def.bootViewIdx);
    out.ledHwCapPct = p.getUChar("ledCap", def.ledHwCapPct);
    out.pmicVreg410 = p.getBool("vreg410", def.pmicVreg410);
    out.pmicBatCompMohm = p.getUChar("batComp", def.pmicBatCompMohm);
    out.pmicMaxChgMa = p.getUShort("maxChg", def.pmicMaxChgMa);
    out.gnssMinElevDeg = p.getUChar("gElev", def.gnssMinElevDeg);
    out.gnssMinCnoDb = p.getUChar("gCno", def.gnssMinCnoDb);
    out.gnssSbasOn = p.getBool("gSbas", def.gnssSbasOn);
    out.ekfGnssLagMs = p.getUChar("ekfLag", def.ekfGnssLagMs);
    out.deltaLedLinear = p.getBool("dltLin", def.deltaLedLinear);
    out.ledDeltaOn = p.getBool("ledDlt", def.ledDeltaOn);
    out.ledSideGOn = p.getBool("ledSideG", def.ledSideGOn);
    out.ledChassisAidOn = p.getBool("ledAid", def.ledChassisAidOn);
    out.ledHazardOn = p.getBool("ledHaz", def.ledHazardOn);
    out.ledDeltaSpillOn = p.getBool("ledSpil", def.ledDeltaSpillOn);
  }
  p.end();
  clampCfg(out);
}

static inline void saveCfgNvs(const GranularCfg &in) {
  GranularCfg c = in;
  clampCfg(c);
  Preferences p;
  if (!p.begin(kGranularNvsNs, false))
    return;
  p.putUChar("ver", kGranularNvsVer);
  p.putUChar("pitSpd", c.pitSpeedOverrideKph);
  p.putUChar("lapHold", c.lapHoldDurSec);
  p.putUChar("purpDlt", c.purpleDeltaTenths);
  p.putUChar("cdLead", c.codriverLookaheadTenths);
  p.putUChar("recSens", c.recceCornerSens);
  p.putUChar("drgLnchG", c.dragLaunchGHund);
  p.putBool("drgArm", c.dragAutoArmOn);
  p.putUChar("aidPres", c.chassisAidPreset);
  p.putUChar("oilWrnC", c.oilWarnC);
  p.putUChar("ectWrnC", c.ectWarnC);
  p.putUChar("bstWrnB", c.boostWarnTenthsBar);
  p.putUChar("tpmsMin", c.tpmsMinTenthsBar);
  p.putBool("coldAlr", c.coldAlertsOn);
  p.putBool("ncPop", c.nonCritPopupsOn);
  p.putUChar("ignSlp", c.ignSleepDelaySec);
  p.putUShort("scrTmo", c.screenTimeoutSec);
  p.putChar("clapDb", (int8_t)c.micClapDbfs);
  p.putBool("shfBeep", c.shiftBeepOn);
  p.putBool("autoPop", c.autoPopupsOn);
  p.putUChar("bootVw", c.bootViewIdx);
  p.putUChar("ledCap", c.ledHwCapPct);
  p.putBool("vreg410", c.pmicVreg410);
  p.putUChar("batComp", c.pmicBatCompMohm);
  p.putUShort("maxChg", c.pmicMaxChgMa);
  p.putUChar("gElev", c.gnssMinElevDeg);
  p.putUChar("gCno", c.gnssMinCnoDb);
  p.putBool("gSbas", c.gnssSbasOn);
  p.putUChar("ekfLag", c.ekfGnssLagMs);
  p.putBool("dltLin", c.deltaLedLinear);
  p.putBool("ledDlt", c.ledDeltaOn);
  p.putBool("ledSideG", c.ledSideGOn);
  p.putBool("ledAid", c.ledChassisAidOn);
  p.putBool("ledHaz", c.ledHazardOn);
  p.putBool("ledSpil", c.ledDeltaSpillOn);
  p.end();
}

static inline void resetCfgNvs(GranularCfg &out) {
  out = GranularCfg{};
  Preferences p;
  if (p.begin(kGranularNvsNs, false)) {
    p.clear();
    p.end();
  }
  saveCfgNvs(out);
}
#endif

} // namespace hud_granular

#ifdef ARDUINO
extern GranularCfg g_granularCfg;
#endif
