#pragma once

#include <stdint.h>

#include "../hud_types.h"

class Preferences;

// ============================================================================
// SWITCHABLE 3-CAR PROFILES (EV/ICE, RPM/kW, MOUNT, G-RANGE, DATA SOURCE)
// ============================================================================
static constexpr uint8_t CAR_PROFILE_COUNT = 3;
static constexpr uint8_t CAR_PROFILES_NVS_VER = 1;

// Binary NVS layout v1 — keep field order and types exact.
struct CarProfileSlot {
  bool valid = false;
  bool evMode = false;
  uint8_t evPresetIdx = 1;
  uint8_t evTelemetrySource = (uint8_t)EV_SRC_IMU_FUSION;
  uint8_t evSideLedStyle = (uint8_t)EV_TOWERS_STACKED;
  uint8_t obdEvProfile = (uint8_t)EV_PROF_AUTO_UDS;
  uint16_t evMassKg = 1800;
  uint16_t evMaxDriveKw = 350;
  uint16_t evMaxRegenKw = 150;
  float evMaxRegenG = 0.25f;
  uint16_t redlineRpm = 7000;
  uint8_t shiftStartPct = 82;
  bool shiftLightsOn = true;
  uint8_t sideLedMode = (uint8_t)SIDE_G_METERS;
  uint8_t dataSource = (uint8_t)SRC_OBD_GPS;
  float gMeterRangeG = 1.5f;
  uint8_t carMountPreset = 5;
  float carMountRightM = 0.0f;
  float carMountFwdM = 0.0f;
};

extern uint8_t s_activeCarProfile;
extern CarProfileSlot s_carProfiles[CAR_PROFILE_COUNT];

void captureActiveCarProfileLocked(uint8_t slotIdx);
void initMissingCarProfilesLocked();
void switchCarProfileLocked(uint8_t newSlot);

void saveCarProfilesNvs(Preferences &p, uint8_t actCarProf,
                        const CarProfileSlot (&carProfsSnap)[CAR_PROFILE_COUNT]);
void loadCarProfilesNvs(Preferences &p);

int appendCarProfilesBackupJson(
    char *buf, int bufCap, int n,
    const CarProfileSlot (&cars)[CAR_PROFILE_COUNT]);
bool restoreCarProfilesBackupJson(
    const char *buf,
    bool (*parseFloatArr)(const char *, const char *, float *, int),
    bool (*parseIntField)(const char *, const char *, int &));
