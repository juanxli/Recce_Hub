#include "car_profiles.h"

#include <Arduino.h>
#include <Preferences.h>
#include <math.h>
#include <stdio.h>

#include "../sensors/ev_imu_filter.h"
#include "car_mount.h"

extern void computeEvPowerAndBraking(float longG, float speedKph,
                                     bool keepCanKw, float dtSec);
extern void hudPlayUiTone(uint16_t freqHz, uint16_t durMs, float vol);

uint8_t s_activeCarProfile = 0;
CarProfileSlot s_carProfiles[CAR_PROFILE_COUNT];

void captureActiveCarProfileLocked(uint8_t slotIdx) {
  const uint8_t idx = slotIdx % CAR_PROFILE_COUNT;
  CarProfileSlot &c = s_carProfiles[idx];
  c.valid = true;
  c.evMode = S.evMode;
  c.evPresetIdx = min((uint8_t)(EV_PRESET_COUNT - 1), S.evPresetIdx);
  c.evTelemetrySource = (uint8_t)S.evTelemetrySource;
  c.evSideLedStyle = (uint8_t)S.evSideLedStyle;
  c.obdEvProfile = (uint8_t)S.obdEvProfile;
  c.evMassKg = S.evMassKg;
  c.evMaxDriveKw = S.evMaxDriveKw;
  c.evMaxRegenKw = S.evMaxRegenKw;
  c.evMaxRegenG = S.evMaxRegenG;
  c.redlineRpm = S.redlineRpm;
  c.shiftStartPct = S.shiftStartPct;
  c.shiftLightsOn = S.shiftLightsOn;
  c.sideLedMode = (uint8_t)S.sideLedMode;
  c.dataSource = (uint8_t)S.dataSource;
  c.gMeterRangeG = S.gMeterRangeG;
  float rM = 0.0f, fM = 0.0f;
  getCarMountOffsetsAtomic(rM, fM);
  c.carMountPreset = s_carMountPreset;
  c.carMountRightM = rM;
  c.carMountFwdM = fM;
}

void initMissingCarProfilesLocked() {
  if (!s_carProfiles[s_activeCarProfile % CAR_PROFILE_COUNT].valid) {
    captureActiveCarProfileLocked(s_activeCarProfile);
  }
  if (!s_carProfiles[0].valid) {
    captureActiveCarProfileLocked(0);
  }
  if (!s_carProfiles[1].valid) {
    CarProfileSlot &ev = s_carProfiles[1];
    ev = s_carProfiles[0];
    ev.valid = true;
    ev.evMode = true;
    ev.evPresetIdx = min((uint8_t)(EV_PRESET_COUNT - 1), (uint8_t)1);
    const EvVehiclePreset &ep = EV_VEHICLE_PRESETS[ev.evPresetIdx];
    ev.evMassKg = ep.massKg;
    ev.evMaxDriveKw = ep.maxDriveKw;
    ev.evMaxRegenKw = ep.maxRegenKw;
    ev.evMaxRegenG = ep.maxRegenG;
    ev.evTelemetrySource = (uint8_t)EV_SRC_IMU_FUSION;
  }
  if (!s_carProfiles[2].valid) {
    CarProfileSlot &trk = s_carProfiles[2];
    trk = s_carProfiles[0];
    trk.valid = true;
    trk.evMode = false;
    trk.redlineRpm = 7500;
    trk.shiftStartPct = 82;
    trk.shiftLightsOn = true;
    trk.gMeterRangeG = 2.0f;
  }
}

void switchCarProfileLocked(uint8_t newSlot) {
  initMissingCarProfilesLocked();
  const uint8_t target = newSlot % CAR_PROFILE_COUNT;
  if (target == s_activeCarProfile) {
    captureActiveCarProfileLocked(target);
    hudPlayUiTone(1450, 16, 0.18f);
    return;
  }
  captureActiveCarProfileLocked(s_activeCarProfile);
  s_activeCarProfile = target;
  const CarProfileSlot &c = s_carProfiles[target];
  if (c.valid) {
    S.evMode = c.evMode;
    S.evPresetIdx = min((uint8_t)(EV_PRESET_COUNT - 1), c.evPresetIdx);
    S.evTelemetrySource =
        (EvTelemetrySource)min((uint8_t)EV_SRC_OBD_HV_CAN, c.evTelemetrySource);
    S.evSideLedStyle =
        (EvSideLedStyle)min((uint8_t)EV_TOWERS_OPPOSE, c.evSideLedStyle);
    S.obdEvProfile =
        (ObdEvProfileId)min((uint8_t)EV_PROF_VW_MEB, c.obdEvProfile);
    S.evMassKg = constrain(c.evMassKg, (uint16_t)400, (uint16_t)4500);
    S.evMaxDriveKw = constrain(c.evMaxDriveKw, (uint16_t)20, (uint16_t)2000);
    S.evMaxRegenKw = constrain(c.evMaxRegenKw, (uint16_t)5, (uint16_t)1000);
    S.evMaxRegenG = constrain(c.evMaxRegenG, 0.12f, 0.65f);
    S.redlineRpm = constrain(c.redlineRpm, (uint16_t)3000, (uint16_t)16000);
    S.shiftStartPct = constrain(c.shiftStartPct, (uint8_t)70, (uint8_t)94);
    S.shiftStartRpm = (uint16_t)lroundf((float)S.redlineRpm *
                                        ((float)S.shiftStartPct / 100.0f));
    S.shiftLightsOn = c.shiftLightsOn;
    S.sideLedMode = (SideLedMode)min((uint8_t)SIDE_RPM_LADDER, c.sideLedMode);
    S.dataSource =
        (c.dataSource == (uint8_t)SRC_GPS_ONLY) ? SRC_GPS_ONLY : SRC_OBD_GPS;
    S.gMeterRangeG = constrain(c.gMeterRangeG, 1.0f, 3.0f);
    setCarMountOffsetsAtomic(
        c.carMountRightM, c.carMountFwdM,
        c.carMountPreset < CAR_MOUNT_PRESET_COUNT ? c.carMountPreset : 5);
  }
  S.evPeakDriveKw = 0.0f;
  S.evPeakRegenKw = 0.0f;
  s_evImuFilter.reset();
  setEvDisplayLongGAtomic(0.0f);
  computeEvPowerAndBraking(S.longG, S.speedKph, false, 0.0f);
  s_saveSettingsReq = true;
  hudPlayUiTone(1680, 26, 0.24f);
  const bool isEs = (S.uiLang == LANG_ES);
  char msg[44];
  if (S.evMode) {
    snprintf(msg, sizeof(msg), "%s %u: EV · %ukW", isEs ? "COCHE" : "CAR",
             (unsigned)(target + 1U), (unsigned)S.evMaxDriveKw);
  } else {
    snprintf(msg, sizeof(msg), "%s %u: ICE · %u RPM", isEs ? "COCHE" : "CAR",
             (unsigned)(target + 1U), (unsigned)S.redlineRpm);
  }
  showHudToast(msg, hudCol(S.evMode ? COLOR_EMERALD_BRIGHT : COLOR_CYAN), 1300);
}

void saveCarProfilesNvs(Preferences &p, uint8_t actCarProf,
                        const CarProfileSlot (&carProfsSnap)[CAR_PROFILE_COUNT]) {
  p.putUChar("carAct", actCarProf);
  p.putUChar("carProfV", CAR_PROFILES_NVS_VER);
  p.putBytes("carProfs", carProfsSnap, sizeof(carProfsSnap));
}

void loadCarProfilesNvs(Preferences &p) {
  s_activeCarProfile =
      min((uint8_t)(CAR_PROFILE_COUNT - 1), p.getUChar("carAct", 0));
  if (p.isKey("carProfs") &&
      p.getBytesLength("carProfs") == sizeof(s_carProfiles) &&
      (!p.isKey("carProfV") ||
       p.getUChar("carProfV", 0) == CAR_PROFILES_NVS_VER)) {
    p.getBytes("carProfs", s_carProfiles, sizeof(s_carProfiles));
    for (uint8_t ci = 0; ci < CAR_PROFILE_COUNT; ci++) {
      CarProfileSlot &cp = s_carProfiles[ci];
      if (!isfinite(cp.evMaxRegenG))
        cp.evMaxRegenG = 0.28f;
      cp.evMaxRegenG = constrain(cp.evMaxRegenG, 0.05f, 0.80f);
      if (!isfinite(cp.gMeterRangeG))
        cp.gMeterRangeG = 1.5f;
      cp.gMeterRangeG = constrain(cp.gMeterRangeG, 0.8f, 3.0f);
      if (!isfinite(cp.carMountRightM))
        cp.carMountRightM = 0.0f;
      cp.carMountRightM = constrain(cp.carMountRightM, -1.00f, 1.00f);
      if (!isfinite(cp.carMountFwdM))
        cp.carMountFwdM = 0.0f;
      cp.carMountFwdM = constrain(cp.carMountFwdM, -2.00f, 2.00f);
    }
  }
}

int appendCarProfilesBackupJson(
    char *buf, int bufCap, int n,
    const CarProfileSlot (&cars)[CAR_PROFILE_COUNT]) {
  for (uint8_t i = 0; i < CAR_PROFILE_COUNT && n > 0 && n < 1450; i++) {
    const CarProfileSlot &c = cars[i];
    const int rem = bufCap - n;
    int wi = snprintf(buf + n, (size_t)rem,
                      ",\"car%u\":[%d,%d,%u,%u,%u,%u,%u,%u,%u,%.3f,%u,%u,%d,%u,"
                      "%u,%.2f,%u,%.3f,%.3f]",
                      (unsigned)i, c.valid ? 1 : 0, c.evMode ? 1 : 0,
                      (unsigned)c.evPresetIdx, (unsigned)c.evTelemetrySource,
                      (unsigned)c.evSideLedStyle, (unsigned)c.obdEvProfile,
                      (unsigned)c.evMassKg, (unsigned)c.evMaxDriveKw,
                      (unsigned)c.evMaxRegenKw, (double)c.evMaxRegenG,
                      (unsigned)c.redlineRpm, (unsigned)c.shiftStartPct,
                      c.shiftLightsOn ? 1 : 0, (unsigned)c.sideLedMode,
                      (unsigned)c.dataSource, (double)c.gMeterRangeG,
                      (unsigned)c.carMountPreset, (double)c.carMountRightM,
                      (double)c.carMountFwdM);
    if (wi <= 0)
      break;
    n += min(wi, rem - 1);
  }
  return n;
}

bool restoreCarProfilesBackupJson(
    const char *buf,
    bool (*parseFloatArr)(const char *, const char *, float *, int),
    bool (*parseIntField)(const char *, const char *, int &)) {
  if (!buf || !parseFloatArr || !parseIntField)
    return false;
  bool restoredAny = false;
  int actCar = 0;
  if (parseIntField(buf, "carAct", actCar)) {
    s_activeCarProfile =
        (uint8_t)constrain(actCar, 0, (int)CAR_PROFILE_COUNT - 1);
  }
  float tmp[20] = {};
  for (uint8_t i = 0; i < CAR_PROFILE_COUNT; i++) {
    char kCar[8];
    snprintf(kCar, sizeof(kCar), "car%u", (unsigned)i);
    if (parseFloatArr(buf, kCar, tmp, 19) && tmp[0] > 0.5f) {
      CarProfileSlot &c = s_carProfiles[i];
      c.valid = true;
      c.evMode = (tmp[1] > 0.5f);
      c.evPresetIdx =
          (uint8_t)constrain((int)lroundf(tmp[2]), 0, (int)EV_PRESET_COUNT - 1);
      c.evTelemetrySource =
          (uint8_t)constrain((int)lroundf(tmp[3]), 0, (int)EV_SRC_OBD_HV_CAN);
      c.evSideLedStyle =
          (uint8_t)constrain((int)lroundf(tmp[4]), 0, (int)EV_TOWERS_OPPOSE);
      c.obdEvProfile =
          (uint8_t)constrain((int)lroundf(tmp[5]), 0, (int)EV_PROF_VW_MEB);
      c.evMassKg = (uint16_t)constrain((int)lroundf(tmp[6]), 400, 4500);
      c.evMaxDriveKw = (uint16_t)constrain((int)lroundf(tmp[7]), 20, 2000);
      c.evMaxRegenKw = (uint16_t)constrain((int)lroundf(tmp[8]), 5, 1000);
      c.evMaxRegenG = constrain(tmp[9], 0.12f, 0.65f);
      c.redlineRpm = (uint16_t)constrain((int)lroundf(tmp[10]), 3000, 16000);
      c.shiftStartPct = (uint8_t)constrain((int)lroundf(tmp[11]), 70, 94);
      c.shiftLightsOn = (tmp[12] > 0.5f);
      c.sideLedMode =
          (uint8_t)constrain((int)lroundf(tmp[13]), 0, (int)SIDE_RPM_LADDER);
      c.dataSource = (uint8_t)constrain((int)lroundf(tmp[14]), 0, 1);
      c.gMeterRangeG = constrain(tmp[15], 1.0f, 3.0f);
      c.carMountPreset = (uint8_t)constrain((int)lroundf(tmp[16]), 0,
                                            (int)CAR_MOUNT_PRESET_COUNT - 1);
      c.carMountRightM = constrain(tmp[17], -1.0f, 1.0f);
      c.carMountFwdM = constrain(tmp[18], -2.0f, 2.0f);
      restoredAny = true;
    }
  }

  // Apply restored active car profile into live state
  const CarProfileSlot &ac =
      s_carProfiles[s_activeCarProfile % CAR_PROFILE_COUNT];
  if (ac.valid) {
    S.evMode = ac.evMode;
    S.evPresetIdx = ac.evPresetIdx;
    S.evTelemetrySource = (EvTelemetrySource)ac.evTelemetrySource;
    S.evSideLedStyle = (EvSideLedStyle)ac.evSideLedStyle;
    S.obdEvProfile = (ObdEvProfileId)ac.obdEvProfile;
    S.evMassKg = ac.evMassKg;
    S.evMaxDriveKw = ac.evMaxDriveKw;
    S.evMaxRegenKw = ac.evMaxRegenKw;
    S.evMaxRegenG = ac.evMaxRegenG;
    S.redlineRpm = ac.redlineRpm;
    S.shiftStartPct = ac.shiftStartPct;
    S.shiftStartRpm = (uint16_t)lroundf((float)S.redlineRpm *
                                        ((float)S.shiftStartPct / 100.0f));
    S.shiftLightsOn = ac.shiftLightsOn;
    S.sideLedMode = (SideLedMode)ac.sideLedMode;
    S.dataSource =
        (ac.dataSource == (uint8_t)SRC_GPS_ONLY) ? SRC_GPS_ONLY : SRC_OBD_GPS;
    S.gMeterRangeG = ac.gMeterRangeG;
    setCarMountOffsetsAtomic(ac.carMountRightM, ac.carMountFwdM,
                             ac.carMountPreset);
  }
  initMissingCarProfilesLocked();
  return restoredAny;
}
