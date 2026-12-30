#include "car_mount.h"

#include <Arduino.h>
#include <Preferences.h>
#include <math.h>

#include "../hud_types.h"

const CarMountPreset kCarMountPresets[CAR_MOUNT_PRESET_COUNT] = {
    {"DASH CENTER", "SALP. CENTRO", "DASH CTR", "SALP CTR", 0.00f, +0.60f, 139,
     152},
    {"DASH LEFT (LHD)", "SALP. IZQ (COND)", "DASH L", "SALP IZQ", -0.42f,
     +0.55f, 107, 156},
    {"DASH RIGHT", "SALP. DERECHA", "DASH R", "SALP DER", +0.42f, +0.55f, 171,
     156},
    {"A-PILLAR LEFT", "PILAR A IZQ.", "PILLAR L", "PILAR IZQ", -0.65f, +0.50f,
     82, 162},
    {"A-PILLAR RIGHT", "PILAR A DER.", "PILLAR R", "PILAR DER", +0.65f, +0.50f,
     196, 162},
    {"CENTER / CG", "CENTRO / CG", "CENTER", "CENTRO", 0.00f, 0.00f, 139, 218},
    {"ROOF / CAGE", "TECHO / ARCO", "ROOF CTR", "TECHO CTR", 0.00f, -0.10f, 139,
     238},
    {"REAR DECK", "BANDEJA TRAS.", "REAR", "TRASERA", 0.00f, -1.10f, 139, 314},
};

bool s_mountPickerOpen = false;
uint8_t s_carMountPreset = 5; // Default CENTER / CG (0.00m, 0.00m)
float s_carMountRightM = 0.0f;
float s_carMountFwdM = 0.0f;

bool s_imuRemountTiltWarn = false;
float s_imuRemountTiltDeg = 0.0f;
float s_imuRemountStillSec = 0.0f;

void getCarMountOffsetsAtomic(float &rightM, float &fwdM) {
  portENTER_CRITICAL(&hudFastMux());
  rightM = s_carMountRightM;
  fwdM = s_carMountFwdM;
  portEXIT_CRITICAL(&hudFastMux());
}

void setCarMountOffsetsAtomic(float rightM, float fwdM, uint8_t preset) {
  const float r = constrain(isfinite(rightM) ? rightM : 0.0f, -1.00f, 1.00f);
  const float f = constrain(isfinite(fwdM) ? fwdM : 0.0f, -2.00f, 2.00f);
  portENTER_CRITICAL(&hudFastMux());
  s_carMountRightM = r;
  s_carMountFwdM = f;
  s_carMountPreset = preset;
  portEXIT_CRITICAL(&hudFastMux());
}

bool isCarMountCustom(uint8_t preset, float rightM, float fwdM) {
  if (preset >= CAR_MOUNT_PRESET_COUNT)
    return true;
  return fabsf(rightM - kCarMountPresets[preset].rightM) > 0.015f ||
         fabsf(fwdM - kCarMountPresets[preset].fwdM) > 0.015f;
}

void applyCarMountPresetLocked(uint8_t presetIdx) {
  const uint8_t idx = presetIdx % CAR_MOUNT_PRESET_COUNT;
  setCarMountOffsetsAtomic(kCarMountPresets[idx].rightM,
                           kCarMountPresets[idx].fwdM, idx);
  s_saveSettingsReq = true;
}

// Shift GNSS antenna coordinates back to vehicle geometric center using heading
// (0 deg = North, 90 deg = East). Eliminates asymmetric off-track triggers and
// longitudinal S/F line bias when mounted on A-pillar / driver dash / rear.
void applyCarMountGnssOffset(double rawLat, double rawLon, float headingDeg,
                             float rightM, float fwdM, double &outLat,
                             double &outLon) {
  outLat = rawLat;
  outLon = rawLon;
  if (fabsf(rightM) < 0.005f && fabsf(fwdM) < 0.005f)
    return;
  if (!isfinite(headingDeg) || !isfinite(rawLat) || !isfinite(rawLon))
    return;
  const double hRad = (double)headingDeg * (3.14159265358979323846 / 180.0);
  const double cosH = cos(hRad);
  const double sinH = sin(hRad);
  const double dNorthM = -(double)fwdM * cosH + (double)rightM * sinH;
  const double dEastM = -(double)fwdM * sinH - (double)rightM * cosH;
  const double cosLat =
      max(0.15, cos(rawLat * (3.14159265358979323846 / 180.0)));
  outLat = rawLat + (dNorthM / 111320.0);
  outLon = rawLon + (dEastM / (111320.0 * cosLat));
}

// Centripetal IMU lever-arm compensation to vehicle CG (dominant in tight turns)
void applyCarMountImuLeverArm(float rawAx, float rawAy, float rawGz,
                              float &outLongG, float &outLatG) {
  float mntRightM = 0.0f, mntFwdM = 0.0f;
  getCarMountOffsetsAtomic(mntRightM, mntFwdM);
  const float omegaRad = rawGz * 0.0174532925f;
  const float omega2OverG = (omegaRad * omegaRad) / 9.80665f;
  const float centLongG = constrain(omega2OverG * mntFwdM, -0.35f, 0.35f);
  const float centLatG = constrain(omega2OverG * mntRightM, -0.35f, 0.35f);
  outLongG = rawAx - centLongG;
  outLatG = rawAy + centLatG;
}

void resetImuRemountTiltState() {
  s_imuRemountTiltWarn = false;
  s_imuRemountTiltDeg = 0.0f;
  s_imuRemountStillSec = 0.0f;
}

static inline float vec3Len(float x, float y, float z) {
  return sqrtf(x * x + y * y + z * z);
}

void updateImuRemountTiltCheck(uint8_t imuCalStep, float speedKph, float rawWx,
                               float rawWy, float rawWz, float gyroBiasX,
                               float gyroBiasY, float gyroBiasZ, float rawAbsAx,
                               float rawAbsAy, float rawAbsAz, float biasX,
                               float biasY, float biasZ, float gMagSafe,
                               bool autoPopupsOn, float dt) {
  if (imuCalStep == 0 && speedKph < 2.0f) {
    const float wTotalRads =
        vec3Len(rawWx - gyroBiasX, rawWy - gyroBiasY, rawWz - gyroBiasZ);
    const float aLen = vec3Len(rawAbsAx, rawAbsAy, rawAbsAz);
    const float bLen = vec3Len(biasX, biasY, biasZ);
    if (wTotalRads < 0.16f && fabsf(aLen - gMagSafe) < 0.14f && bLen > 0.5f &&
        aLen > 0.5f) {
      const float dot = constrain(
          (biasX * rawAbsAx + biasY * rawAbsAy + biasZ * rawAbsAz) /
              (bLen * aLen),
          -1.0f, 1.0f);
      const float tiltShiftDeg = acosf(dot) * 57.2957795f;
      if (!autoPopupsOn) {
        s_imuRemountStillSec = 0.0f;
        s_imuRemountTiltWarn = false;
        s_imuRemountTiltDeg = 0.0f;
      } else if (tiltShiftDeg >= 4.0f) {
        s_imuRemountStillSec = min(5.0f, s_imuRemountStillSec + dt);
        if (s_imuRemountStillSec >= 1.0f) {
          s_imuRemountTiltWarn = true;
          s_imuRemountTiltDeg = tiltShiftDeg;
        }
      } else if (tiltShiftDeg <= 2.2f) {
        s_imuRemountStillSec = 0.0f;
        s_imuRemountTiltWarn = false;
        s_imuRemountTiltDeg = 0.0f;
      }
    } else if (wTotalRads >= 0.35f) {
      s_imuRemountStillSec = 0.0f;
    }
  } else if (speedKph >= 5.0f) {
    s_imuRemountStillSec = 0.0f;
  }
}

void saveCarMountNvs(Preferences &p) {
  float mntRight = 0.0f, mntFwd = 0.0f;
  getCarMountOffsetsAtomic(mntRight, mntFwd);
  p.putUChar("mntId", s_carMountPreset);
  p.putFloat("mntX", mntRight);
  p.putFloat("mntY", mntFwd);
}

void loadCarMountNvs(Preferences &p) {
  const uint8_t ldMntId = p.getUChar("mntId", 5);
  const float ldMntX = p.getFloat("mntX", 0.0f);
  const float ldMntY = p.getFloat("mntY", 0.0f);
  setCarMountOffsetsAtomic(ldMntX, ldMntY,
                           ldMntId < CAR_MOUNT_PRESET_COUNT ? ldMntId : 5);
}

bool restoreCarMountBackupJson(
    const char *buf,
    bool (*parseFloatArr)(const char *, const char *, float *, int)) {
  if (!buf || !parseFloatArr)
    return false;
  float tmp[3] = {};
  if (parseFloatArr(buf, "mnt", tmp, 3)) {
    const uint8_t mId = (uint8_t)constrain((int)lroundf(tmp[0]), 0,
                                           (int)CAR_MOUNT_PRESET_COUNT - 1);
    setCarMountOffsetsAtomic(tmp[1], tmp[2], mId);
    return true;
  }
  return false;
}
