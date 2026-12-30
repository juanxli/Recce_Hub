#pragma once

#include <atomic>
#include <stdint.h>

class Preferences;

extern std::atomic<bool> s_saveSettingsReq;

// ============================================================================
// VEHICLE MOUNT POSITION (GNSS OFF-TRACK / S-F / IMU LEVER-ARM COMPENSATION)
// ============================================================================
struct CarMountPreset {
  const char *nameEn;
  const char *nameEs;
  const char *shortEn;
  const char *shortEs;
  float rightM; // - = Left (LHD driver), + = Right (passenger / RHD driver)
  float fwdM;   // + = Forward (windshield/dash), - = Rear (rollcage/trunk)
  int16_t carX; // Dot X inside car diagram (x=12..266, center=139)
  int16_t carY; // Dot Y inside car diagram (y=56..376, center=216)
};

static constexpr uint8_t CAR_MOUNT_PRESET_COUNT = 8;
extern const CarMountPreset kCarMountPresets[CAR_MOUNT_PRESET_COUNT];

extern bool s_mountPickerOpen;
extern uint8_t s_carMountPreset;
extern float s_carMountRightM;
extern float s_carMountFwdM;

// Remount Tilt Detection (fires 1-tap TARE IMU prompt when mount shifts >4 deg)
extern bool s_imuRemountTiltWarn;
extern float s_imuRemountTiltDeg;
extern float s_imuRemountStillSec;

void getCarMountOffsetsAtomic(float &rightM, float &fwdM);
void setCarMountOffsetsAtomic(float rightM, float fwdM, uint8_t preset);
bool isCarMountCustom(uint8_t preset, float rightM, float fwdM);
void applyCarMountPresetLocked(uint8_t presetIdx);

void applyCarMountGnssOffset(double rawLat, double rawLon, float headingDeg,
                             float rightM, float fwdM, double &outLat,
                             double &outLon);
void applyCarMountImuLeverArm(float rawAx, float rawAy, float rawGz,
                              float &outLongG, float &outLatG);

void resetImuRemountTiltState();
void updateImuRemountTiltCheck(uint8_t imuCalStep, float speedKph, float rawWx,
                               float rawWy, float rawWz, float gyroBiasX,
                               float gyroBiasY, float gyroBiasZ, float rawAbsAx,
                               float rawAbsAy, float rawAbsAz, float biasX,
                               float biasY, float biasZ, float gMagSafe,
                               bool autoPopupsOn, float dt);

void saveCarMountNvs(Preferences &p);
void loadCarMountNvs(Preferences &p);
bool restoreCarMountBackupJson(
    const char *buf,
    bool (*parseFloatArr)(const char *, const char *, float *, int));
