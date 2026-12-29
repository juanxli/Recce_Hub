#pragma once

#include "hud_granular_cfg.h"
#include "hud_i18n.h"
#include <Arduino.h>
#include <FS.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <math.h>

// ============================================================================
// HARDWARE PIN ASSIGNMENTS (LILYGO T4-S3 ESP32-S3R8 — STRICT HARDWARE SPEC)
// ============================================================================
#define PIN_5V_EN                                                              \
  47 // High = Enable switched 5.0V boost converter (LOW in Deep Sleep)

// Direct 3-Pin IP67 Pushbuttons (active LOW to GND via internal INPUT_PULLUP):
// - BTN 1 pulls GPIO 38 LOW
// - BTN 2 pulls RTC_GPIO 21 LOW (supports ext0 Deep Sleep wake)
// - BTN 3 pulls GPIO 1 LOW (no diodes required)
// - GPIO 0 is onboard BOOT button (fallback alias for BTN 3 on bare dev PCB)
#define PIN_BTN_1 38
#define PIN_BTN_2 21
#define PIN_BTN_3 1
#define PIN_BTN_BOOT 0

#define PIN_LED_DATA 2 // 23x LEDs (HD107S DI via SN74LV1T34; microSD unused)
#ifndef PIN_LED_CLK
#define PIN_LED_CLK 48 // HD107S SPI2 SCLK -> CI via SN74LV1T34
#endif
#ifndef HUD_LED_DRIVER_HD107S
#define HUD_LED_DRIVER_HD107S 1 // 0 = WS2812B RMT (1-wire), 1 = HD107S SPI2 DMA
#endif

// Full-Duplex Shared I2S Bus (16kHz shared Word Select)
#define PIN_I2S_BCLK 40 // Shared Bit Clock (MAX98357A + INMP441)
#define PIN_I2S_WS 41   // Shared 16kHz Word Select / LRCLK
#define PIN_I2S_DOUT 42 // Data Out to MAX98357A Class-D Amplifier
#define PIN_I2S_DIN 39  // Data In from INMP441 MEMS Microphone

// GNSS UART1 Bus (u-blox MAX-M10S @ 25Hz UBX-NAV-PVT)
#define PIN_GPS_TX 43 // ESP32 TX (with 1k resistor) -> MAX-M10S RX
#define PIN_GPS_RX 44 // ESP32 RX <- MAX-M10S TX

// I2C Bus (Shared: CST226SE Touch, SY6970 PMU, BMI088 IMU @ 200Hz)
#define PIN_I2C_SDA 6
#define PIN_I2C_SCL 7

// MicroSD SPI (Unused on this hardware — GPIO 2/4 are free for HD107S CLK;
// note GPIO 1 is wired to BTN 3)
#define PIN_SD_CS 1
#define PIN_SD_MOSI 2
#define PIN_SD_SCK 3
#define PIN_SD_MISO 4

// LED Topology
#define NUM_TOP_LEDS 9  // Index 0..8
#define NUM_SIDE_LEDS 7 // Index 9..15 Left, 16..22 Right
#define TOTAL_LEDS 23

// Display Dimensions (RM690B0 2.41" QSPI AMOLED Landscape)
#define SCREEN_WIDTH 600
#define SCREEN_HEIGHT 450

// Audio / Sensor Thresholds
#define INMP441_CLAP_THRESH_DBFS (-4.0f)
#define I2S_SHARED_SAMPLE_RATE 16000

// IP67 Button Hold Preview & Action Thresholds
static constexpr uint32_t BTN_HOLD_PREVIEW_DELAY_MS = 150;
static constexpr uint32_t BTN_HOLD_ACTION_MS = 750;
static constexpr uint32_t BTN_SLEEP_HOLD_MS = 2500;

// Bench / Hardware Testing Flag: set to 0 for final in-car production build
#ifndef HUD_TESTING_DISABLE_ERRORS
#define HUD_TESTING_DISABLE_ERRORS 0
#endif

// ============================================================================
// COLOR PALETTE DEFINITIONS (16-bit RGB565 — calibrated to recce-module.html)
// ============================================================================
#define COLOR_BG 0x0000             // #000000 Pure AMOLED Black
#define COLOR_PANEL 0x0841          // #09090b Card surface
#define COLOR_PANEL_ALT 0x1082      // #111116 Elevated card surface
#define COLOR_BORDER 0x2145         // #26262a Neutral-800 border
#define COLOR_EMERALD 0x3693        // #34d399 Emerald-400
#define COLOR_EMERALD_BRIGHT 0x062B // #00c65a Bright emerald border
#define COLOR_EMERALD_FILL 0x0466   // #00873c Deep saturated emerald delta fill
#define COLOR_EMERALD_BG 0x01E2     // #043d10 Dark emerald badge bg
#define COLOR_PURPLE 0xDA3D         // #d946ef Fuchsia-500
#define COLOR_PURPLE_FILL 0xA0F5    // #a21caf Saturated purple delta fill
#define COLOR_PURPLE_BG 0x3828      // #380440 Dark purple badge bg
#define COLOR_RED 0xF9CB            // #ff3b5c Vivid red
#define COLOR_RED_FILL 0xC885       // #c8102e Deep crimson delta fill
#define COLOR_RED_BG 0x4042         // #400810 Dark red badge bg
#define COLOR_AMBER 0xFDE4          // #fbbf24 Amber-400
#define COLOR_AMBER_BG 0x3100       // #332000 Dark amber badge bg
#define COLOR_CYAN 0x269D           // #22d3ee Cyan-400
#define COLOR_CYAN_BG 0x0146        // #062833 Dark cyan badge bg
#define COLOR_YELLOW 0xFFE0         // #ffff00
#define COLOR_WHITE 0xFFFF          // #ffffff
#define COLOR_GRAY 0x9CF3           // #9ca3af Neutral-400
#define COLOR_MUTED 0x6B6D          // #6b7280 Neutral-500
#define COLOR_DARK_GRAY 0x18E3      // #181c18 Neutral-900
#define COLOR_SKY 0x3DFF            // #38bdf8 Sky-400
#define COLOR_ORANGE 0xFC87         // #fb923c Orange-400
#define COLOR_MINT 0x07B4
#define COLOR_BLUE 0x059F

// ============================================================================
// CONTINUOUS MULTI-STOP G-METER TONAL RAMPS & NIGHT STAGE COLOR TRANSFORMS
// ============================================================================
struct GColorStop {
  float g;
  uint8_t r;
  uint8_t grn;
  uint8_t b;
};

static const GColorStop RAMP_ACCEL_G[5] = {
    {0.00f, 13, 148, 136}, // Cool teal-emerald (light throttle)
    {0.28f, 16, 212, 128}, // Rich mint-emerald
    {0.58f, 0, 238, 108},  // Vivid motorsport green
    {0.85f, 106, 250, 62}, // Bright spring lime-green
    {1.15f, 194, 255, 42}  // Electric chartreuse-gold (peak launch)
};

static const GColorStop RAMP_LAT_G[5] = {
    {0.00f, 103, 232, 249}, // Soft ice-aqua (initial turn-in)
    {0.38f, 0, 229, 255},   // Vivid motorsport cyan
    {0.78f, 28, 172, 255},  // Electric azure-blue
    {1.08f, 99, 118, 255},  // Cobalt-indigo
    {1.35f, 192, 68, 255}   // Adhesion-limit violet-magenta
};

static const GColorStop RAMP_BRAKE_G[4] = {
    {0.00f, 251, 146, 60}, // Subtle trail-brake amber-coral
    {0.35f, 251, 78, 92},  // Crisp rose-coral
    {0.78f, 255, 23, 68},  // Deep crimson
    {1.20f, 255, 28, 148}  // Threshold scarlet-magenta
};

static const GColorStop RAMP_LAT_G_EV[4] = {
    {0.00f, 56, 130, 255}, // Electric cobalt blue (turn-in)
    {0.45f, 79, 108, 255}, // Saturated indigo-blue
    {0.85f, 139, 92, 246}, // Electric indigo-violet
    {1.30f, 192, 68, 255}  // Adhesion-limit violet-magenta
};

static const GColorStop RAMP_REGEN_EV[3] = {
    {0.00f, 16, 185, 129}, // Soft emerald regen
    {0.35f, 0, 240, 160},  // Electric mint regen
    {0.85f, 16, 255, 200}  // Peak neon mint-emerald
};

static const GColorStop RAMP_DRIVE_EV[4] = {
    {0.00f, 14, 165, 233}, // Deep electric sky-blue
    {0.42f, 34, 211, 238}, // Vivid electric cyan
    {0.80f, 245, 158, 11}, // Motorsport amber
    {1.00f, 250, 204, 21}  // Saturated gold peak
};

inline void sampleColorRamp(const GColorStop *stops, size_t n, float val,
                            uint8_t &outR, uint8_t &outG, uint8_t &outB) {
  if (!stops || n == 0) {
    outR = outG = outB = 255;
    return;
  }
  if (val <= stops[0].g) {
    outR = stops[0].r;
    outG = stops[0].grn;
    outB = stops[0].b;
    return;
  }
  if (val >= stops[n - 1].g) {
    outR = stops[n - 1].r;
    outG = stops[n - 1].grn;
    outB = stops[n - 1].b;
    return;
  }
  for (size_t i = 0; i + 1 < n; i++) {
    if (val >= stops[i].g && val <= stops[i + 1].g) {
      float span = stops[i + 1].g - stops[i].g;
      float u = (val - stops[i].g) / (span > 0.0001f ? span : 0.0001f);
      outR = (uint8_t)constrain(
          (int)roundf(stops[i].r + (stops[i + 1].r - stops[i].r) * u), 0, 255);
      outG = (uint8_t)constrain(
          (int)roundf(stops[i].grn + (stops[i + 1].grn - stops[i].grn) * u), 0,
          255);
      outB = (uint8_t)constrain(
          (int)roundf(stops[i].b + (stops[i + 1].b - stops[i].b) * u), 0, 255);
      return;
    }
  }
  outR = stops[0].r;
  outG = stops[0].grn;
  outB = stops[0].b;
}

inline void getAccelToneRgb(float gMag, uint8_t &r, uint8_t &g, uint8_t &b) {
  sampleColorRamp(RAMP_ACCEL_G, 5, max(0.0f, gMag), r, g, b);
}
inline void getLatToneRgb(float gMag, uint8_t &r, uint8_t &g, uint8_t &b) {
  sampleColorRamp(RAMP_LAT_G, 5, max(0.0f, gMag), r, g, b);
}
inline void getBrakeToneRgb(float gMag, uint8_t &r, uint8_t &g, uint8_t &b) {
  sampleColorRamp(RAMP_BRAKE_G, 4, max(0.0f, gMag), r, g, b);
}
inline void getEvLatToneRgb(float gMag, uint8_t &r, uint8_t &g, uint8_t &b) {
  sampleColorRamp(RAMP_LAT_G_EV, 4, max(0.0f, gMag), r, g, b);
}
inline void getEvRegenToneRgb(float norm, uint8_t &r, uint8_t &g, uint8_t &b) {
  sampleColorRamp(RAMP_REGEN_EV, 3, constrain(norm, 0.0f, 1.0f), r, g, b);
}
inline void getEvDriveToneRgb(float norm, uint8_t &r, uint8_t &g, uint8_t &b) {
  sampleColorRamp(RAMP_DRIVE_EV, 4, constrain(norm, 0.0f, 1.0f), r, g, b);
}

inline void getCombinedGToneRgbEx(float longG, float latG, bool evMode,
                                  float evRegenKw, float evMaxRegenKw,
                                  float evFricG, uint8_t &outR, uint8_t &outG,
                                  uint8_t &outB) {
  float mag = hypotf(longG, latG);
  if (mag <= 0.04f) {
    outR = 100;
    outG = 116;
    outB = 139;
    return;
  }
  float absLong = fabsf(longG), absLat = fabsf(latG);
  uint8_t lr, lg, lb, ar, ag, ab;
  if (evMode) {
    if (longG > 0.03f) {
      if (evFricG > 0.035f)
        getBrakeToneRgb(max(0.45f, absLong), lr, lg, lb);
      else
        getEvRegenToneRgb(
            constrain(evRegenKw / max(25.0f, evMaxRegenKw), 0.0f, 1.0f), lr, lg,
            lb);
    } else {
      getEvDriveToneRgb(constrain(absLong / 0.85f, 0.0f, 1.0f), lr, lg, lb);
    }
    getEvLatToneRgb(absLat, ar, ag, ab);
  } else {
    if (longG < 0.0f)
      getAccelToneRgb(absLong, lr, lg, lb);
    else
      getBrakeToneRgb(absLong, lr, lg, lb);
    getLatToneRgb(absLat, ar, ag, ab);
  }

  float wLong = absLong * absLong;
  float wLat = absLat * absLat;
  float wSum = max(0.0001f, wLong + wLat);
  float r = ((float)lr * wLong + (float)ar * wLat) / wSum;
  float g = ((float)lg * wLong + (float)ag * wLat) / wSum;
  float b = ((float)lb * wLong + (float)ab * wLat) / wSum;
  if (mag < 0.09f) {
    float fade = (mag - 0.04f) / 0.05f;
    r = 100.0f + (r - 100.0f) * fade;
    g = 116.0f + (g - 116.0f) * fade;
    b = 139.0f + (b - 139.0f) * fade;
  } else if (mag > 1.12f) {
    float limT = min(0.42f, (mag - 1.12f) * 1.25f);
    r = r + (224.0f - r) * limT;
    g = g + (64.0f - g) * limT;
    b = b + (251.0f - b) * limT;
  }
  outR = (uint8_t)constrain((int)roundf(r), 0, 255);
  outG = (uint8_t)constrain((int)roundf(g), 0, 255);
  outB = (uint8_t)constrain((int)roundf(b), 0, 255);
}

inline void getCombinedGToneRgb(float longG, float latG, uint8_t &outR,
                                uint8_t &outG, uint8_t &outB) {
  getCombinedGToneRgbEx(longG, latG, false, 0.0f, 70.0f, 0.0f, outR, outG,
                        outB);
}

inline uint16_t rgb888To565(uint8_t r, uint8_t g, uint8_t b) {
  return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

// ============================================================================
// ENUMS & STRUCTURES
// ============================================================================
enum StageType { TYPE_RALLY, TYPE_TRACK, TYPE_DRAG, TYPE_DASH };
enum PowerPhase {
  PHASE_SLEEP,
  PHASE_BOOT,
  PHASE_GNSS_ACQ,
  PHASE_LOCK_FLASH,
  PHASE_RUN
};
enum RunState {
  STATE_IDLE,
  STATE_STAGING_COUNTDOWN,
  STATE_RUNNING,
  STATE_FINISHED
};
enum DataSource { SRC_OBD_GPS = 0, SRC_GPS_ONLY = 1 };
enum AudioMode {
  AUDIO_ALL_ON = 0,
  AUDIO_MUTED = 1,
  AUDIO_BEEP_ONLY = 2,
  AUDIO_VOICE_ONLY = 3
};
enum MenuTab : uint8_t {
  TAB_STAGES = 0,
  TAB_VEHICLE = 1,
  TAB_HUD = 2,
  TAB_SYSTEM = 3
};
static constexpr uint8_t MENU_TAB_COUNT = 4;

// TAB_STAGES ("DRIVE"): 0..STAGE_COUNT-1 = stages, STAGE_COUNT = Track Map,
// DRV_IDX_FIRST..DRV_ITEM_COUNT-1 = scrollable Track/Pit & Rally/Drag rules
static constexpr uint8_t DRV_IDX_FIRST = 4; // STAGE_COUNT (3) + 1
static constexpr uint8_t DRV_IDX_STINT = 4;
static constexpr uint8_t DRV_IDX_TRACK_LIMITS = 5;
static constexpr uint8_t DRV_IDX_PIT_LANE = 6;
static constexpr uint8_t DRV_IDX_PIT_SPEED = 7;
static constexpr uint8_t DRV_IDX_FRIENDS = 8;
static constexpr uint8_t DRV_IDX_AUTO_POPUPS = 9;
static constexpr uint8_t DRV_IDX_CODRIVER_LEAD = 10; // slider: 1.5..4.5 s
static constexpr uint8_t DRV_IDX_RECCE_SENS = 11;
static constexpr uint8_t DRV_IDX_FLYING_START = 12;
static constexpr uint8_t DRV_IDX_DRAG_TREE = 13;
static constexpr uint8_t DRV_IDX_DRAG_ROLLOUT = 14;
static constexpr uint8_t DRV_IDX_DRAG_LAUNCH_G = 15;
static constexpr uint8_t DRV_IDX_DRAG_AUTO_ARM = 16;
static constexpr uint8_t DRV_ITEM_COUNT = 17;

// TAB_VEHICLE ("CAR"): Vertically scrollable Powertrain | Chassis | Alerts
static constexpr uint8_t VEH_ITEM_COUNT = 20;
static constexpr uint8_t VEH_IDX_DATA_SRC = 0;
static constexpr uint8_t VEH_IDX_MODE = 1;
static constexpr uint8_t VEH_IDX_DRV_KW_RPM =
    2; // slider: EV Max Drive kW or ICE Redline RPM
static constexpr uint8_t VEH_IDX_REG_KW_SHF =
    3; // slider: EV Max Regen kW or ICE Shift Start %
static constexpr uint8_t VEH_IDX_SHIFT_LIGHTS = 4; // ICE shift lights toggle
static constexpr uint8_t VEH_IDX_SHIFT_BEEP = 5;   // ICE redline beep toggle
static constexpr uint8_t VEH_IDX_EV_PRESET = 6;    // EV Preset (or CUSTOM)
static constexpr uint8_t VEH_IDX_OBD_EV_PROF = 7;  // EV OBD CAN profile
static constexpr uint8_t VEH_IDX_MOUNT_POS = 8;
static constexpr uint8_t VEH_IDX_IMU_CAL = 9;      // IMU 3-Pose Cal shortcut
static constexpr uint8_t VEH_IDX_G_RANGE = 10;     // G-Meter Range (1.0..3.0 G)
static constexpr uint8_t VEH_IDX_CHASSIS_AID = 11; // Chassis Aid G preset
static constexpr uint8_t VEH_IDX_EV_MASS = 12;     // slider: 800..3000 kg
static constexpr uint8_t VEH_IDX_EV_REGEN_G = 13;  // EV Max Regen G (0.15..0.50G)
static constexpr uint8_t VEH_IDX_OIL_WARN = 14;
static constexpr uint8_t VEH_IDX_ECT_WARN = 15;
static constexpr uint8_t VEH_IDX_BOOST_WARN = 16;
static constexpr uint8_t VEH_IDX_TPMS_WARN = 17;
static constexpr uint8_t VEH_IDX_COLD_ALERTS = 18;
static constexpr uint8_t VEH_IDX_NONCRIT_POP = 19;

// TAB_HUD ("HUD"): Vertically scrollable Display | LEDs | Audio | Delta
static constexpr uint8_t HUD_ITEM_COUNT = 26;
static constexpr uint8_t HUD_IDX_OLED_BRT = 0; // slider
static constexpr uint8_t HUD_IDX_NIGHT_STAGE = 1;
static constexpr uint8_t HUD_IDX_BOOT_VIEW = 2;
static constexpr uint8_t HUD_IDX_SCR_SLEEP = 3;
static constexpr uint8_t HUD_IDX_SCR_TIMEOUT = 4;
static constexpr uint8_t HUD_IDX_UNITS = 5;
static constexpr uint8_t HUD_IDX_LANG = 6;
static constexpr uint8_t HUD_IDX_LED_BRT = 7; // slider
static constexpr uint8_t HUD_IDX_SIDE_LED = 8;
static constexpr uint8_t HUD_IDX_DELTA_LED = 9;
static constexpr uint8_t HUD_IDX_LED_DELTA = 10;
static constexpr uint8_t HUD_IDX_LED_SIDE_G = 11;
static constexpr uint8_t HUD_IDX_LED_CHASSIS = 12;
static constexpr uint8_t HUD_IDX_LED_HAZARD = 13;
static constexpr uint8_t HUD_IDX_VOLUME = 14; // slider
static constexpr uint8_t HUD_IDX_AUDIO_MODE = 15;
static constexpr uint8_t HUD_IDX_SHIFT_BEEP = 16;
static constexpr uint8_t HUD_IDX_MIC_CLAP = 17;
static constexpr uint8_t HUD_IDX_AUDIO_TEST = 18; // with live Mic VU bar
static constexpr uint8_t HUD_IDX_DELTA_SCALE = 19;
static constexpr uint8_t HUD_IDX_PURPLE_DELTA = 20;
static constexpr uint8_t HUD_IDX_COLOR_FILL = 21;
static constexpr uint8_t HUD_IDX_LAP_HOLD = 22;
static constexpr uint8_t HUD_IDX_DELTA_CURVE = 23;
static constexpr uint8_t HUD_IDX_LED_SPILL = 24;
static constexpr uint8_t HUD_IDX_QUICK_LEGEND = 25;

// TAB_SYSTEM ("SYSTEM"): Vertically scrollable Connect | GNSS | Power | Diag
static constexpr uint8_t SYS_ITEM_COUNT = 27;
static constexpr uint8_t SYS_IDX_BLE = 0;
static constexpr uint8_t SYS_IDX_GNSS_DBG = 1;
static constexpr uint8_t SYS_IDX_IMU_CAL = 2;
static constexpr uint8_t SYS_IDX_CLEAR_FAULTS = 3;
static constexpr uint8_t SYS_IDX_TOUCH_CAL = 4;
static constexpr uint8_t SYS_IDX_TOUCH_RST = 5;
static constexpr uint8_t SYS_IDX_SLEEP = 6; // full-width red tile
static constexpr uint8_t SYS_IDX_GNSS_RATE = 7;
static constexpr uint8_t SYS_IDX_GNSS_SBAS = 8;
static constexpr uint8_t SYS_IDX_GNSS_ELEV = 9;
static constexpr uint8_t SYS_IDX_GNSS_CNO = 10;
static constexpr uint8_t SYS_IDX_EKF_LAG = 11;
static constexpr uint8_t SYS_IDX_LED_HW_CAP = 12; // slider: 30..100%
static constexpr uint8_t SYS_IDX_BATT_CHG = 13;
static constexpr uint8_t SYS_IDX_IGN_SLEEP = 14;
static constexpr uint8_t SYS_IDX_PMIC_MAX_CHG = 15;
static constexpr uint8_t SYS_IDX_PMIC_VREG = 16;
static constexpr uint8_t SYS_IDX_PMIC_COMP = 17;
static constexpr uint8_t SYS_IDX_DEMO_SIM = 18;
static constexpr uint8_t SYS_IDX_VEH_SIM = 19;
static constexpr uint8_t SYS_IDX_AIDS_SIM = 20;
static constexpr uint8_t SYS_IDX_SWEEP_TEST = 21;
static constexpr uint8_t SYS_IDX_LED_TEST = 22;
static constexpr uint8_t SYS_IDX_AUDIO_TEST = 23; // with live Mic VU bar
static constexpr uint8_t SYS_IDX_DEBUG_BAR = 24;
static constexpr uint8_t SYS_IDX_LAP_DEBUG = 25;
static constexpr uint8_t SYS_IDX_SHOW_MODE = 26; // full-width Track Show Tour
enum ScreenSleepMode : uint8_t {
  SCR_SLEEP_ON = 0,
  SCR_SLEEP_DRIVE_5K = 1,
  SCR_SLEEP_OFF = 2
};
enum TrackLimitStrictness : uint8_t {
  TRK_LIM_STRICT = 0,
  TRK_LIM_STD = 1,
  TRK_LIM_RELAXED = 2,
  TRK_LIM_OFF = 3
};
enum LapFlag : uint8_t {
  LAP_VALID = 0,
  LAP_OUTLAP = 1,
  LAP_INLAP = 2,
  LAP_INVALID = 3
};
enum PitOverlayTab : uint8_t {
  PIT_TAB_DRIVERS = 0,
  PIT_TAB_TRACKS = 1,
  PIT_TAB_SYNC = 2
};
enum GnssRateMode : uint8_t {
  GNSS_RATE_AUTO = 0,
  GNSS_RATE_10HZ = 1,
  GNSS_RATE_18HZ = 2
};
static constexpr uint8_t MAX_DRIVER_PROFILES = 16;

struct DriverProfile {
  char name[16] = "DRIVER";
  char tag[4] = "DRV";
  float bestLapSec = 0.0f;
  float bestSec[3] = {0.0f, 0.0f, 0.0f};
  uint16_t stintCount = 1;
  uint16_t validLaps = 0;
  uint16_t stintLapNum = 1;
};

struct CompletedLapSummary {
  char timestamp[24] = "";
  char dateStr[12] = "";
  char trackName[24] = "FREE TRACK";
  char sessionId[24] = "S0001";
  char driverName[16] = "JUAN";
  char driverTag[4] = "JUA";
  uint16_t stintNum = 1;
  uint16_t lapNum = 1;
  float lapSec = 0.0f;
  float sec[3] = {0.0f, 0.0f, 0.0f};
  float topSpeedKph = 0.0f;
  float minApexKph = 0.0f;
  uint16_t maxRpm = 0;
  float maxLatG = 0.0f;
  float maxLonG = 0.0f;
  float avgHdop = 0.0f;
  LapFlag flag = LAP_VALID;
  char syncCode[12] = "";
};

struct CompletedStageSummary {
  char timestamp[24] = "";
  char dateStr[12] = "";
  char stageName[24] = "FREE STAGE";
  char mode[8] = "RALLY";
  char driverName[16] = "JUAN";
  char driverTag[4] = "JUA";
  float lengthKm = 0.0f;
  float runSec = 0.0f;
  float targetSec = 0.0f;
  float deltaSec = 0.0f;
  float splits[4] = {0.0f, 0.0f, 0.0f, 0.0f};
  float avgSpeedKph = 0.0f;
  float topSpeedKph = 0.0f;
  float maxLatG = 0.0f;
  float maxLonG = 0.0f;
  float hdop = 0.0f;
};
enum EvTelemetrySource : uint8_t {
  EV_SRC_IMU_FUSION = 0,
  EV_SRC_OBD_HV_CAN = 1
};
enum EvSideLedStyle : uint8_t { EV_TOWERS_STACKED = 0, EV_TOWERS_OPPOSE = 1 };
enum SideLedMode : uint8_t { SIDE_G_METERS = 0, SIDE_RPM_LADDER = 1 };
enum DeltaLedMode : uint8_t { DELTA_SIDES = 0, DELTA_LEFT = 1 };
enum SensorAlertLevel : uint8_t {
  ALERT_OK = 0,
  ALERT_COLD = 1,
  ALERT_WARN = 2,
  ALERT_CRIT = 3
};
enum VehHealthSimPreset : uint8_t {
  VEH_SIM_NORM = 0,
  VEH_SIM_COLD = 1,
  VEH_SIM_WARN = 2,
  VEH_SIM_CRIT = 3,
  VEH_SIM_TIRE = 4
};
enum ObdEvProfileId : uint8_t {
  EV_PROF_AUTO_UDS = 0,
  EV_PROF_HYUNDAI_EGMP = 1,
  EV_PROF_VW_MEB = 2
};

enum SensorValidBit : uint16_t {
  VALID_ECT = 1U << 0,
  VALID_BOOST = 1U << 1,
  VALID_OIL_TEMP = 1U << 2,
  VALID_OIL_PRESS = 1U << 3,
  VALID_IAT = 1U << 4,
  VALID_CAR_12V = 1U << 5,
  VALID_EV_BMS = 1U << 6,
  VALID_TPMS = 1U << 7,
  VALID_BRK_TEMP = 1U << 8,
  VALID_CHASSIS_AID = 1U << 9,
  VALID_EV_SOC = 1U << 10
};

struct EvVehiclePreset {
  const char *id;
  const char *name;
  uint16_t massKg;
  uint16_t maxDriveKw;
  uint16_t maxRegenKw;
  float maxRegenG;
};

static const EvVehiclePreset EV_VEHICLE_PRESETS[] = {
    {"LIGHT", "LIGHT EV", 1300, 100, 45, 0.30f},
    {"COMPACT", "COMPACT EV", 1650, 160, 70, 0.32f},
    {"SPORT_AWD", "SPORT AWD", 1950, 280, 120, 0.36f},
    {"PERF", "PERF EV", 2150, 450, 180, 0.42f},
    {"TRACK", "TRACK EV", 1850, 600, 240, 0.50f}};
static constexpr uint8_t EV_PRESET_COUNT =
    sizeof(EV_VEHICLE_PRESETS) / sizeof(EV_VEHICLE_PRESETS[0]);

static constexpr uint8_t MAX_ACTIVE_DTCS = 8;
struct VehicleDtc {
  char code[8] = "";
  SensorAlertLevel level = ALERT_CRIT;
  char title[32] = "";
  char action[36] = "";
};

static constexpr uint8_t MAX_SENSOR_ALERTS = 12;
struct VehicleSensorAlert {
  char key[12];
  SensorAlertLevel level;
  char shortTxt[18];
  char title[28];
  char valStr[20];
  char rangeStr[26];
  char actionStr[36];
};

enum BleObdState {
  BLE_UNPAIRED = 0,
  BLE_SCANNING,
  BLE_LIST,
  BLE_CONNECTING,
  BLE_AT_INIT,
  BLE_LINKED,
  BLE_LOST,
  BLE_FAILED
};

enum BleOverlayTab : uint8_t {
  BLE_TAB_OBD = 0,
  BLE_TAB_PHONE = 1,
  BLE_TAB_CAM = 2
};

enum CopilotAudioOut : uint8_t { OUT_HUD_SPK = 0, OUT_PHONE_BRIDGE = 1 };

enum PhoneRouteMode : uint8_t { PHONE_NAV_DUCK = 0, PHONE_HFP_CALL = 1 };

enum PhoneBleState : uint8_t {
  PHN_UNPAIRED = 0,
  PHN_SCANNING,
  PHN_LIST,
  PHN_ADV_WAIT,
  PHN_CONNECTING,
  PHN_LINKED,
  PHN_LOST,
  PHN_FAILED
};

enum CamProtoKind : uint8_t {
  CAM_NONE = 0,
  CAM_INSTA360 = 1,
  CAM_DJI_OSMO = 2,
  CAM_OPEN_GOPRO = 3,
  CAM_OTHER = 4
};

enum CamBleState : uint8_t {
  CAM_UNPAIRED = 0,
  CAM_SCANNING,
  CAM_LIST,
  CAM_ADV_INSTA,
  CAM_CONNECTING,
  CAM_LINKED,
  CAM_LOST,
  CAM_FAILED
};

enum HudCamEvent : uint8_t {
  CAM_EVT_TREE_ARM = 0,
  CAM_EVT_LAUNCH,
  CAM_EVT_FOUL_LAUNCH,
  CAM_EVT_ABORT,
  CAM_EVT_BEST_LAP,
  CAM_EVT_LAP_SPLIT,
  CAM_EVT_CLAP,
  CAM_EVT_FINISH
};

enum PhoneRemoteOpcode : uint8_t {
  PHN_CMD_NONE = 0,
  PHN_CMD_CYCLE_VIEW = 1,
  PHN_CMD_START_OR_MARK = 2,
  PHN_CMD_TOGGLE_MENU = 3,
  PHN_CMD_CYCLE_AUDIO_MODE = 4,
  PHN_CMD_SET_ROUTE_MODE = 5,
  PHN_CMD_CAM_REC_TOGGLE = 6,
  PHN_CMD_CAM_HILIGHT = 7,
  PHN_CMD_SET_AUDIO_OUT = 8,
  PHN_CMD_LOCK_START_FLAG = 9,
  PHN_CMD_LOCK_FINISH_FLAG = 10,
  PHN_CMD_CYCLE_STAGE = 11,
  PHN_CMD_ABORT_COUNTDOWN = 12,
  PHN_CMD_CYCLE_FREE_TYPE = 13,
  PHN_CMD_TOGGLE_GATE_MODE = 14,
  PHN_CMD_OPEN_TRACK_MAP = 15,
  PHN_CMD_SELECT_DRIVER = 16,
  PHN_CMD_TOGGLE_REVERSE = 17,
  PHN_CMD_CYCLE_GNSS_RATE = 18,
  PHN_CMD_RESET_GNSS_JITTER = 19,
  PHN_CMD_SET_FRIENDS_MODE = 20,
  PHN_CMD_SET_FRIENDS_CHASE = 21,
  PHN_CMD_HAND_TO_FRIEND = 22
};

enum DragTreeType { TREE_SPORTSMAN = 0, TREE_PRO = 1 };
enum DragStage {
  DRAG_IDLE = 0,
  DRAG_STAGED = 1,
  DRAG_RUNNING = 2,
  DRAG_FINISHED = 3
};
enum StintMode { STINT_HOT = 0, STINT_COOL = 1 };

struct StageDef {
  uint8_t id;
  const char *name;
  StageType type;
  float lengthKm;
  float targetSec;
  const char *coords;
  float lat0;
  float lon0;
  float splitsKm[5];
  uint8_t splitCount;
};

static const StageDef STAGES[] = {
    {0,
     "FREE STAGE",
     TYPE_RALLY,
     2.000000f,
     60.00f,
     "SET GPS FLAGS",
     0.0f,
     0.0f,
     {0.50f, 1.00f, 1.50f, 2.00f, 0.0f},
     4},
    {1,
     "1/4 MILE DRAG",
     TYPE_DRAG,
     0.402336f,
     11.08f,
     "ODOMETER LOCK",
     0.0f,
     0.0f,
     {0.018288f, 0.100584f, 0.201168f, 0.304800f, 0.402336f},
     5},
    {2,
     "1/2 MILE DRAG",
     TYPE_DRAG,
     0.804672f,
     17.50f,
     "ODOMETER LOCK",
     0.0f,
     0.0f,
     {0.201168f, 0.402336f, 0.804672f, 0.0f, 0.0f},
     3}};
static const uint8_t STAGE_COUNT = sizeof(STAGES) / sizeof(STAGES[0]);

struct Pacenote {
  const char *grade;
  const char
      *dir; // "R", "L", "SQR_R", "SQR_L", "HP_R", "HP_L", "CREST", "CHICANE"
  const char *sev; // "GREEN", "AMBER", "RED"
  const char *mod;
  float distToNext;
  float audioTime;
};

static const Pacenote PACENOTES[] = {
    {"6R", "R", "GREEN", "FLAT 30 INTO", 0.0f, 4.8f},
    {"5L", "L", "GREEN", "OPENS - CREST", 40.0f, 8.0f},
    {"4R", "R", "AMBER", "TIGHTENS - DON'T CUT", 50.0f, 10.5f},
    {"3L", "L", "AMBER", "CAUTION - BAD CAMB", 60.0f, 14.2f},
    {"SQR R", "SQR_R", "AMBER", "KEEP IN", 15.0f, 18.0f},
    {"SQR L", "SQR_L", "AMBER", "KEEP OUT", 70.0f, 19.8f},
    {"HP R", "HP_R", "RED", "OVER CREST - IMMEDIATE", 15.0f, 22.0f},
    {"HP L", "HP_L", "RED", "OPENS", 80.0f, 24.2f},
    {"JMP", "CREST", "AMBER", "FLAT OVER JUMP - KEEP L", 90.0f, 26.5f},
    {"5R", "R", "GREEN", "CUT - GOOD CAMB - BUMP", 100.0f, 29.2f},
    {"CHICANE", "CHICANE", "RED", "DANGER - JUMP - NARROWS", 120.0f, 33.0f},
    {"2L", "L", "RED", "WATER - SLIPPERY", 25.0f, 37.2f},
    {"1R", "R", "RED", "TIGHTENS - KEEP RIGHT", 150.0f, 39.5f},
    {"1L", "L", "RED", "OPENS", 20.0f, 42.0f},
    {"2R", "R", "AMBER", "AND 4L", 20.0f, 44.0f},
    {"4L", "L", "GREEN", "INTO 3R", 20.0f, 45.2f},
    {"3R", "R", "AMBER", "200 TO FINISH", 200.0f, 46.2f},
    {"6L", "L", "GREEN", "FLYING FINISH", 0.0f, 47.8f}};
static const uint8_t PACENOTE_COUNT = sizeof(PACENOTES) / sizeof(PACENOTES[0]);

// Shared corner-length & cumulative Rally fallback layout helpers (matches
// recce-module.html getRallyLayout)
static constexpr float RALLY_LAYOUT_FIRST_M = 120.0f;
static constexpr float RALLY_LAYOUT_INTO_GAP_M = 30.0f;

static inline float pacenoteCornerLenM(const Pacenote &pn) {
  static const float GRADE_LEN_M[7] = {0.0f,  26.0f, 30.0f, 36.0f,
                                       46.0f, 62.0f, 80.0f};
  if (strcmp(pn.dir, "HP_L") == 0 || strcmp(pn.dir, "HP_R") == 0)
    return 24.0f;
  if (strcmp(pn.dir, "CHICANE") == 0)
    return 40.0f;
  if (strcmp(pn.dir, "CREST") == 0 || strcmp(pn.dir, "FEAT") == 0 ||
      strcmp(pn.dir, "STRAIGHT") == 0) {
    for (const char *p = pn.grade; *p; p++) {
      if (*p >= '1' && *p <= '6')
        return GRADE_LEN_M[*p - '0'];
    }
    return 20.0f;
  }
  uint8_t g = 4;
  for (const char *p = pn.grade; *p; p++) {
    if (*p >= '1' && *p <= '6') {
      g = (uint8_t)(*p - '0');
      break;
    }
  }
  return GRADE_LEN_M[g];
}

struct RallyFallbackEntry {
  uint16_t seqIdx;
  uint8_t noteIdx;
  float entryAtM;
  float exitAtM;
  float distBeforeM;
  float gapNextM;
};

// Evaluates repeating PACENOTES[] layout up to (stageLenM - 60m) and returns
// active/upcoming entry (or false if past end)
static inline bool evalRallyFallbackAtDist(float stageLenM, float distM,
                                           float lookaheadM,
                                           RallyFallbackEntry &outDisplay,
                                           bool &outHasTrigger,
                                           RallyFallbackEntry &outTrigger) {
  float at = RALLY_LAYOUT_FIRST_M;
  float prevExit = 0.0f;
  bool haveDisp = false;
  outHasTrigger = false;
  for (uint16_t seq = 0; seq < 600 && at < stageLenM - 60.0f; seq++) {
    uint8_t ni = (uint8_t)(seq % PACENOTE_COUNT);
    const Pacenote &pn = PACENOTES[ni];
    float lenM = pacenoteCornerLenM(pn);
    float ex = at + lenM;
    float distBefore = (seq == 0) ? at : max(0.0f, at - prevExit);
    float gapNext = max(0.0f, pn.distToNext);
    if (!haveDisp && ex >= distM) {
      outDisplay = {seq, ni, at, ex, distBefore, gapNext};
      haveDisp = true;
    }
    if (!outHasTrigger && (at - distM) >= -12.0f &&
        (at - distM) <= lookaheadM) {
      outTrigger = {seq, ni, at, ex, distBefore, gapNext};
      outHasTrigger = true;
    }
    if (haveDisp && (outHasTrigger || (at - distM) > lookaheadM))
      break;
    prevExit = ex;
    at = ex + gapNext;
  }
  if (!haveDisp && stageLenM > RALLY_LAYOUT_FIRST_M) {
    uint8_t lastNi = PACENOTE_COUNT - 1;
    outDisplay = {(uint16_t)lastNi, lastNi, at, at + 20.0f, 0.0f, 0.0f};
    haveDisp = true;
  }
  return haveDisp;
}

static const uint16_t REDLINE_PRESETS[] = {5000,  5500,  6000,  6500,  7000,
                                           7500,  8000,  8500,  9000,  9500,
                                           10000, 10500, 11000, 11500, 12000};
static const uint8_t REDLINE_PRESET_COUNT =
    sizeof(REDLINE_PRESETS) / sizeof(REDLINE_PRESETS[0]);

struct DragMetrics {
  DragTreeType treeType = TREE_SPORTSMAN;
  bool rollout1FtOn = false;
  DragStage stage = DRAG_IDLE;
  bool treeHoldWaiting = false;
  bool preStageLit = false;
  bool stageLit = false;
  bool amberLit[3] = {false, false, false};
  bool greenLit = false;
  bool redLit = false;
  bool falseStart = false;
  bool hasReaction = false;
  bool rolloutCaptured = false;
  bool slopeValid = false;
  bool runUsedLiveGnss = false;
  bool autoArmed = false;
  float stillSec = 0.0f;
  uint32_t greenHoldUntilMs = 0;
  float reactionTime = 0.0f;
  float rolloutSec = 0.0f;
  float launchImuOffsetSec = 0.0f;
  float t0_60kph = 0.0f;
  float t0_60mph = 0.0f;
  float t0_100kph = 0.0f;
  float t100StartSec = -1.0f;
  float t100_200kph = 0.0f;
  float t60ft = 0.0f;
  float t330ft = 0.0f;
  float t1_8th = 0.0f;
  float v1_8thKph = 0.0f;
  float t1000ft = 0.0f;
  float tQuarter = 0.0f;
  float trapKph = 0.0f;
  float peakLaunchG = 0.0f;
  float slopePct = 0.0f;
  float elevDeltaM = 0.0f;
  float startAltM = 0.0f;
};

struct TrackProState {
  StintMode stint = STINT_HOT;
  float curSec[3] = {0.0f, 0.0f, 0.0f};
  uint8_t curSecState[3] = {0, 0,
                            0}; // 0: pending, 1: green, 2: purple, 3: amber
  float bestSec[3] = {0.0f, 0.0f, 0.0f};
  float bestLapSec = 0.0f;
  float prevLastLapSec = 0.0f;
  float overallBestLapSec = 0.0f;
  float overallBestSec[3] = {0.0f, 0.0f, 0.0f};
  char overallBestTag[4] = "---";
  bool beatingOverallBest = false;
  float overallBadgeTimerSec = 0.0f;
  LapFlag curLapFlag = LAP_OUTLAP;
  LapFlag lastLapFlag = LAP_VALID;
  float lapTopSpeedKph = 0.0f;
  float lapMinApexKph = 999.0f;
  uint16_t lapMaxRpm = 0;
  float lapMaxLatG = 0.0f;
  float lapMaxLonG = 0.0f;
  float lapHdopSum = 0.0f;
  uint32_t lapHdopCnt = 0;
  float predLapSec = 0.0f;
  int8_t lastCrossedIdx = -1;
  bool pitLimiterOn = false;
  bool inPitLane = false;
  bool onMainTrack = false;
  uint8_t pitSpeedLimitKph = 60;
  bool brakeBoardActive = false;
  float brakeTargetMeters = 0.0f;
  uint8_t brakeApexGear = 2;
  char brakeTurnLabel[16] = "T3";
  float vminKph = 0.0f;
  float vminDelta = 0.0f;
  float vmaxKph = 0.0f;
  float cornerVminTemp = 999.0f;
  bool inCorner = false;
  float lapHoldSec = 0.0f;
  uint8_t lapHoldKind =
      0; // 0: none, 1: better(green), 2: best(purple), 3: worse(red)
  uint8_t lapHoldNo = 0;
  float f1StartDurationSec = 6.5f;
  int8_t f1LastLitPod = 0;
  bool edgeProxValid = false;
  int8_t edgeNearSide = 0; // -1 = Left edge closer, +1 = Right edge closer
  float edgeNearDistM =
      0.0f; // >=0 meters inside nearest edge; <0 off-track by |val|
  float edgeHalfSpanM = 6.5f; // half-width of closer side for bar scaling
  // Casual Friends Track-Battle live state (Projected Rank, Auto-Rival, Overtake)
  uint8_t activeRivalIdx = 255;
  char activeRivalTag[4] = "---";
  uint8_t projRankPos = 0;
  uint8_t curRankPos = 0;
  uint8_t totalRankedDrivers = 0;
  int8_t projRankDelta = 0;
  float overtakeBannerSec = 0.0f;
  uint8_t overtakeNewPos = 0;
  uint8_t overtakeGain = 0;
  char overtakeBeatenTag[4] = "";
  float overtakeMarginSec = 0.0f;
};

enum RecceTab : uint8_t {
  RECCE_TAB_LIVE = 0,
  RECCE_TAB_NOTES = 1,
  RECCE_TAB_STAGES = 2,
  RECCE_TAB_TOOLS = 3
};

struct RecceUiState {
  bool active = false;
  bool verifyMode =
      false; // false = RECCE capture, true = VERIFY co-driver playback
  RecceTab activeTab = RECCE_TAB_LIVE;
  uint8_t recState = 0; // 0 = IDLE, 1 = REC, 2 = DONE
  uint8_t autoMode = 1; // 0 = OFF, 1 = ASSIST, 2 = AUTO
  uint8_t modPage = 0;  // 0: LINE, 1: SURF, 2: HAZARD, 3: LINKS
  uint8_t selectedModsMask = 0;
  uint8_t draftGrade = 4;
  char draftDir[8] = "L";
  char draftMods[64] = "";
  uint16_t noteCount = 0;
  uint32_t trackPtCount = 0;
  uint8_t passNum = 1;
  uint8_t selectedNoteIdx = 0;
  uint8_t toolFocusIdx = 0;
  int16_t editingNoteIdx = -1;
  uint32_t notesRevision = 0;
  bool appendLastMode = false;
  uint8_t selectedStageIdx = 0;
};

struct BleDeviceCandidate {
  char name[36];
  char mac[20];
  uint8_t addrType;
  int8_t rssi;
  bool isLikelyObd;
};

struct PhoneBleDevice {
  char name[36];
  char mac[20];
  uint8_t addrType;
  int8_t rssi;
  uint8_t devKind; // 0=BLE, 1=Android/Phone, 2=Apple/iOS, 3=0xFF10 Bridge
  bool hasRealName;
  bool isCompat;
};

struct CamBleDevice {
  char name[36];
  char mac[20];
  uint8_t addrType;
  int8_t rssi;
  CamProtoKind proto;
  bool isCompat;
};

struct PhoneBleStateStruct {
  PhoneBleState state = PHN_UNPAIRED;
  PhoneRouteMode routeMode = PHONE_NAV_DUCK;
  char bondedName[36] = "";
  char bondedMac[20] = "";
  uint8_t bondedAddrType = 0;
  bool clientLink = false;
  int8_t batteryPct = -1;
  char failMsg[64] = "";
  int8_t focusIdx = 0;
  uint8_t candidateCount = 0;
  PhoneBleDevice candidates[10];
  char logLines[6][64] = {{0}};
  uint8_t logCount = 0;
  uint32_t txCuePkts = 0;
  uint32_t txTelemPkts = 0;
  uint8_t lastRxOpcode = 0;
};

struct CamBleStateStruct {
  CamBleState state = CAM_UNPAIRED;
  CamProtoKind bondedProto = CAM_NONE;
  char bondedName[36] = "";
  char bondedMac[20] = "";
  uint8_t bondedAddrType = 0;
  char failMsg[64] = "";
  int8_t focusIdx = 0;
  uint8_t candidateCount = 0;
  CamBleDevice candidates[8];
  char logLines[6][64] = {{0}};
  uint8_t logCount = 0;
  bool recording = false;
  float recElapsedSec = 0.0f;
  bool autoRecOnLaunch = true;
  bool autoStopOnFinish = true;
  bool hilightOnSync = true;
  bool gpsPushOn = true;
  uint16_t hilightCount = 0;
  uint32_t gpsPushPkts = 0;
  uint8_t camBattPct = 0;
  char lastCmdHex[36] = "--";
  char lastCmdLabel[16] = "IDLE";
};

struct GnssSatBar {
  uint8_t gnssId = 0; // 0=GPS, 2=GAL, 3=BDS, 6=GLO
  uint8_t svId = 0;
  uint8_t cno = 0; // dB-Hz
  int8_t elev = 0; // deg
  bool used = false;
};

struct GnssRawDebugState {
  static constexpr uint8_t MAX_BARS = 20;
  uint8_t fixType = 0; // 0=NO, 2=2D, 3=3D, 4=GNSS+DR
  bool rawFixOk = false;
  bool acq1HzMode = false;
  bool drag25Mode = false;
  float pvtHz = 0.0f; // Live measured UBX-NAV-PVT rate (Hz)
  uint32_t navSatCount = 0;
  uint32_t dopCount = 0;
  uint32_t uartBaud = 115200;
  float hAccM = 0.0f;
  float vAccM = 0.0f;
  float sAccKph = 0.0f;
  uint32_t iTOW = 0;
  float epochDtSec = 0.0f;
  float pdop = 9.99f;
  float vdop = 9.99f;
  float gdop = 9.99f;
  float tdop = 9.99f;
  float velN = 0.0f;
  float velE = 0.0f;
  float velD = 0.0f;
  float imuDynG = 0.0f; // High-pass dynamic IMU motion used by AUTO switcher
  uint8_t gpsUsed = 0, gpsTrk = 0;
  uint8_t galUsed = 0, galTrk = 0;
  uint8_t bdsUsed = 0, bdsTrk = 0;
  uint8_t gloUsed = 0, gloTrk = 0;
  uint8_t cnoMax = 0;
  uint8_t cnoAvg = 0;
  float cep50M = 0.0f;
  float r95M = 0.0f;
  float ttffSec = 0.0f;
  bool monRfValid = false;
  uint8_t rfJamState = 0;
  uint8_t rfJamInd = 0;
  uint8_t rfAntStatus = 0;
  uint8_t rfAntPower = 0;
  uint16_t rfNoisePerMS = 0;
  uint16_t rfAgcCnt = 0;
  uint8_t barCount = 0;
  GnssSatBar bars[MAX_BARS] = {};
};

struct HUDState {
  PowerPhase powerPhase = PHASE_RUN;
  uint8_t bootPostStage = 0;
  float bootPhaseSec = 0.0f;
  float gnssAcqSec = 0.0f;
  float gnssAcqTimeoutSec = 25.0f;
  float lockFlashSec = 0.0f;
  float screenIdleSec = 0.0f;
  bool screenTimedOut = false;
  ScreenSleepMode screenSleepMode = SCR_SLEEP_DRIVE_5K;
  TrackLimitStrictness trackLimitStrictness = TRK_LIM_STD;
  bool pitLaneDetectOn = true;
  bool friendsModeLocked = false;
  uint32_t friendsUnlockHoldMs = 0;
  float friendsAutoMoveSec = 0.0f;
  float friendsAutoStopSec = 0.0f;
  bool friendsChaseLeader = false;
  uint8_t deltaTargetMode = 0; // 0=OWN PB, 1=AUTO RIVAL, 2=VS P1
  uint8_t friendsOverlayTab = 0;
  uint16_t friendsStintLaps = 0;
  float friendsStintBestSec = 0.0f;
  float friendsStintTopSpeedKph = 0.0f;
  float friendsStintMaxG = 0.0f;
  float friendsStintDistM = 0.0f;
  uint8_t friendsLastSummaryDriverIdx = 0;
  bool friendsSummaryReady = false;
  bool friendsAutoTarePending = false;
  float friendsStillTareSec = 0.0f;
  RunState runState = STATE_IDLE;
  uint8_t activeView =
      0; // 0: Delta, 1: Chrono, 2: Co-Driver/Drag, 3: G-Meter, 4: Vitals
  uint8_t stageIdx = 0;
  StageType freeStageType = TYPE_RALLY;
  bool freeGateSeparated =
      true; // FREE STAGE: true = SEP ST+FIN, false = UNIFIED S/F LOOP

  // Data Source & Connectivity
  DataSource dataSource = SRC_OBD_GPS;
  bool obdOk = false;
  uint32_t obdLastRxMs = 0;
  float obdSpeedKph = 0.0f;
  BleObdState bleState = BLE_UNPAIRED;
  BleOverlayTab bleTab = BLE_TAB_OBD;
  bool bleOverlayOpen = false;
  char bleBondedName[36] = "";
  char bleBondedMac[20] = "";
  char bleFailMsg[64] = "";
  int8_t bleFocusIdx = 0;
  uint8_t bleCandidateCount = 0;
  BleDeviceCandidate bleCandidates[10];
  char bleLogLines[6][64];
  uint8_t bleLogCount = 0;
  CopilotAudioOut copilotAudioOut = OUT_HUD_SPK;
  PhoneBleStateStruct phone;
  CamBleStateStruct cam;

  // Engine & ICE Sensor Telemetry
  uint16_t rpm = 0;
  uint16_t redlineRpm = 7000;
  uint16_t shiftStartRpm = 5740;
  uint8_t shiftStartPct = 82;
  uint8_t gear = 0;
  float speedKph = 0.0f;
  float displaySpeedKph = 0.0f;
  float topSpeedKph = 0.0f;
  int16_t ectC = 88;
  int16_t oilTempC = 92;
  float oilPressBar = 4.1f;
  int16_t iatTempC = 30;
  float car12vV = 14.1f;
  float boostBar = 0.0f;
  float peakBoostBar = 0.0f;
  float battV = 4.08f; // Estimated 18650 cell terminal voltage (IR-compensated)
  float battRawPinV = 4.08f; // Raw/real voltage measured at SY6970 BAT pin
                             // (includes REG08 IR boost)
  uint8_t battPct = 85;
  bool isCharging = false;

  // Electric Vehicle (EV) Telemetry & Chassis Sensors (ICE & EV)
  float evPowerKw = 0.0f;
  float evRegenKw = 0.0f;
  float evPeakDriveKw = 0.0f;
  float evPeakRegenKw = 0.0f;
  float evRegenG = 0.0f;
  float evFricG = 0.0f;
  float evDragG = 0.0f;
  float evRegenCapG = 0.32f;
  float evRegenFrac = 1.0f;
  float evSocPct = 78.0f;
  int16_t evHvPackV = 385;
  int16_t evCellTempC = 34;
  int16_t evInvTempC = 58;
  int16_t evMotTempC = 66;
  uint16_t evCellDeltaMv = 18;
  float evAux12vV = 13.8f;
  uint32_t evCanPowerRxMs = 0;

  float tpmsMinBar = 2.3f;
  int16_t brkTempC = 290;

  // Active Stability / Traction / ABS & Hazard LEDs
  bool absActive = false;
  bool escActive = false;
  bool tcActive = false;
  bool manualAbs = false;
  bool manualEsc = false;
  bool manualTc = false;
  bool chassisAidDemoOn = false;
  float hazardLedTimerSec = 0.0f;
  bool hazardLedRed = false;

  // Sensor Validity Bitmask (VALID_*) & OBD Profile / DTCs / Alarm Popup
  uint16_t sensorValidMask = 0;
  bool obdPidMapLoaded = false;
  uint32_t obdSupported01_20 = 0;
  uint32_t obdSupported21_40 = 0;
  uint32_t obdSupported41_60 = 0;
  ObdEvProfileId detectedEvProfile = EV_PROF_AUTO_UDS;
  VehicleDtc dtcs[MAX_ACTIVE_DTCS] = {};
  uint8_t dtcCount = 0;
  bool dtcClearRequested = false;

  uint32_t alarmPopupHash = 0;
  uint32_t alarmAckHash = 0;
  float alarmPopupTimerSec = 0.0f;
  bool alarmForceOpen = false;
  bool alarmPopupVisible = false;
  bool shiftBeepFired = false;

  // Power, TMP117 Thermal & Runtime Estimators (US18650VTC6 3120mAh Plan A +
  // SY6970)
  bool tmp117Present = false;
  uint8_t tmp117Addr = 0;
  float battTempC = 25.0f;
  float pcbTempC = 25.0f;
  float amoledTempC = 25.0f;
  bool vbusPresent = false;
  bool battPresent = false;
  uint16_t chargeLimitMa = 1024;
  uint16_t actualChgMa = 0;
  bool thermalFoldback = false;
  bool thermalPaused = false;
  bool maxChgOverride = false; // Volatile 2.5A (2496mA BMS max) charge override
                               // (auto-resets on VBUS change)
  bool chargeDisabled = false; // Non-volatile charge disable (persisted in NVS)
  uint8_t chgStatus = 0;       // 0=NO_CHARGE, 1=PRE, 2=FAST, 3=DONE
  uint8_t pmicNtcStat = 0;
  bool pmicNtcFault = false;
  float battCurrMa = 0.0f;    // + charging / - discharging mA
  float battRemMah = 2652.0f; // 85% * 3120 mAh
  uint16_t battEteMin = 0;
  uint16_t battTtcMin = 0;
  uint8_t lowBattStage = 0; // 0=OK, 1=<=20%, 2=<=10% dim, 3=cutoff pending
  bool lowBattAutoDimmed = false;
  uint8_t savedScrBrightPct = 100;

  // Car-Ignition USB Auto-Sleep (15s cancelable countdown on VBUS drop)
  bool ignSleepActive = false;
  bool ignSleepDismissed = false;
  float ignSleepRemSec = 0.0f;

  // Hardware Watchdog & Fault Telemetry (NVS Persisted)
  uint8_t lastResetReason = 0;
  uint8_t lastAbnormalRr = 0;
  uint8_t lastAbnormalRtc0 = 0;
  uint8_t lastAbnormalRtc1 = 0;
  uint16_t wdtResetCount = 0;
  uint16_t brownoutCount = 0;
  uint16_t panicResetCount = 0;
  uint16_t pmicFaultCount = 0;
  uint8_t lastPmicFaultMask = 0;
  bool faultBannerDismissed = false;
  bool gnssBootProbeDone = false;
  bool audioProbeDone = false;
  bool audioOk = true;
  bool pmicLiveFault = false;
  uint8_t hwWarnDismissedMask = 0;

  // GPS & Dynamics (u-blox MAX-M10S Dual-Mode 10Hz ACQ / 18Hz DRV UBX-NAV-PVT +
  // NAV-DOP + NAV-SAT)
  bool ubloxOnline = false;
  bool gnssDriveMode = false;
  GnssRateMode gnssRateMode = GNSS_RATE_AUTO;
  bool gpsDebugOpen = false;
  uint8_t gpsDebugTab = 0; // 0: SATS C/N0, 1: HDOP & JITTER
  bool gpsFixOk = false;
  bool gpsGatePassed = false;
  uint8_t sats = 0;
  uint8_t satsUsed = 0;
  uint8_t satsTracked = 0;
  uint32_t gnssPvtCount = 0;
  GnssRawDebugState gnssRaw;
  bool farFromTrackWarn = false;
  bool farFromTrackDismissed = false;
  float distToTrackKm = 0.0f;
  char farFromTrackTrackKey[24] = "";
  bool autoDetectTrackReady = false;
  char autoDetectTrackId[20] = "";
  char autoDetectTrackName[24] = "";
  float autoDetectTrackDistKm = 0.0f;
  char autoDetectDismissedId[20] = "";
  float hdop = 9.99f;
  double gpsLat = 0.0;
  double gpsLon = 0.0;
  float gpsAltM = 0.0f;
  float gpsHeadingDeg = 0.0f;
  double fusedLat = 0.0;
  double fusedLon = 0.0;
  float fusedHeadingDeg = 0.0f;
  bool poseFusedOk = false;
  float distMeters = 0.0f;
  float elapsedSec = 0.0f;
  int64_t runStartUs = 0;
  float avgSpeedKph = 0.0f;
  float deltaSec = 0.0f;
  float deltaRateSps = 0.0f;
  float splitTimes[5] = {0};
  uint8_t lapNum = 1;
  float lastFinishSec = 0.0f;
  float lastFinishDelta = 0.0f;
  uint8_t f1MicroSectors[12] = {
      0}; // 0: none, 1: green, 2: purple, 3: amber, 4: cyan
  DragMetrics drag;
  TrackProState track;
  RecceUiState recce;

  // Per-Stage Custom S/F Gate or Separated Start & Finish Flags (Persisted in
  // NVS)
  bool customGateValid[STAGE_COUNT] = {false};
  double customLat[STAGE_COUNT] = {0};
  double customLon[STAGE_COUNT] = {0};
  bool customFinValid[STAGE_COUNT] = {false};
  double customFinLat[STAGE_COUNT] = {0};
  double customFinLon[STAGE_COUNT] = {0};
  float bestTimeSec[STAGE_COUNT] = {0};

  // 6-DoF Accelerations (BMI088 @ 200Hz)
  bool imuOnline = false;
  float imuBiasX = 0.0f;
  float imuBiasY = 0.0f;
  float imuBiasZ = 0.0f;
  float imuGyroBiasX = 0.0f;
  float imuGyroBiasY = 0.0f;
  float imuGyroBiasZ = 0.0f;
  float imuGravityMag = 1.0f;
  float imuZSign = 1.0f;
  bool imuOrientCalOk = false;
  float imuRotMat[9] = {1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
  float imuTiltDeg = 0.0f;
  float imuGravX = 0.0f;
  float imuGravY = 0.0f;
  float imuGravZ = 1.0f;
  float longG = 0.0f;
  float latG = 0.0f;
  float peakG = 0.0f;
  float peakLongG = 0.0f;
  float peakLatG = 0.0f;
  float peakAccelG = 0.0f;
  float peakBrakeG = 0.0f;
  float peakLatMaxG = 0.0f;
  float yawRateDps = 0.0f;
  float imuMountYawDeg = 0.0f;
  bool imuYawLocked = false;
  bool drActive = false;
  float drAgeSec = 0.0f;
  float fusedSpeedKph = 0.0f;
  float trailLat[7] = {0};
  float trailLong[7] = {0};

  // Options (Persisted in NVS)
  UiLang uiLang = LANG_EN;
  bool colorFillOn = true;
  AudioMode audioMode = AUDIO_ALL_ON;
  uint8_t audioVolumePct =
      100; // 0..100% master speaker volume (persisted in NVS)
  uint8_t lastNonZeroVolPct =
      100; // Last non-zero volume restored on quick unmute
  bool shiftLightsOn = true;
  SideLedMode sideLedMode = SIDE_G_METERS;
  DeltaLedMode deltaLedMode = DELTA_SIDES;
  uint8_t scrBrightPct =
      100; // 5..100% AMOLED screen brightness (persisted in NVS)
  uint8_t ledBrightPct =
      100; // 0..100% WS2812B LED brightness (persisted in NVS)
  bool deltaLedCenterOut = true; // true: Center-Out PWM across Top 9 LEDs
  bool unitsImperial = false;
  bool nightStageOn = false;
  bool debugHud = false;
  bool demoSimOn = false;

  // GNSS UTC Timestamp (from MAX-M10S UBX-NAV-PVT)
  bool utcValid = false;
  uint16_t utcYear = 0;
  uint8_t utcMonth = 0;
  uint8_t utcDay = 0;
  uint8_t utcHour = 0;
  uint8_t utcMin = 0;
  uint8_t utcSec = 0;
  int64_t gpsUtcEpochMs = 0;
  int64_t imuLaunchUs = 0;

  // Multi-Driver Track-Day Mode, Pit Overlay & Internal Flash Sync Queue
  uint8_t activeDriverIdx = 0;
  uint16_t activeStintNum = 1;
  DriverProfile drivers[MAX_DRIVER_PROFILES] = {};
  char activeTrackId[20] = "FREE";
  char activeTrackName[24] = "FREE TRACK";
  float activeTrackLenKm = 0.0f;
  float activeTrackTargetSec = 0.0f;
  char sessionId[24] = "S0001";
  bool pitOverlayOpen = false;
  PitOverlayTab pitTab = PIT_TAB_DRIVERS;
  int8_t pitFocusIdx = 0;
  uint8_t pitTrackFilter = 0;   // 0=ALL, 1=SPAIN, 2=FIA, 3=IMSA, 4=WEC
  bool trackReverseDir = false; // true = run track in reverse (SF+sectors
                                // flipped 180 deg, sectors swapped)
  bool driverTagEditOpen = false;
  bool trackNameEditOpen = false;
  bool editTrackIsStage = false;
  uint8_t tagEditPos = 0;
  uint8_t driverEditField = 0; // 0 = NAME, 1 = TAG
  uint8_t kbFocusIdx = 10;     // 0..40 flat key focus index
  char editNameBuf[16] = "";
  char editTagBuf[4] = "";
  char editTrackNameBuf[20] = "";
  uint16_t pendingSyncLaps = 0;
  uint16_t syncedLapsTotal = 0;
  uint32_t fsUsedKb = 0;
  uint32_t fsDataKb = 0; // Lap/telemetry/recce user data (blue segment; OS =
                         // fsUsedKb - fsDataKb grey)
  uint32_t fsTotalKb = 0;
  uint8_t logRateMode = 0;      // 0=10Hz BIN (default), 1=25Hz BIN, 2=5Hz BIN,
                                // 3=LAPS ONLY (timing/delta ALWAYS 25Hz!)
  bool storageFullWarn = false; // True when LittleFS is full -> logging halted,
                                // user warned to download via USB

  // EV Mode & Health Simulation Config (Persisted in NVS)
  bool evMode = false;
  uint8_t evPresetIdx =
      1; // Default: COMPACT EV (1650kg, 160kW drv, 70kW reg, 0.32G)
  EvTelemetrySource evTelemetrySource = EV_SRC_IMU_FUSION;
  EvSideLedStyle evSideLedStyle = EV_TOWERS_STACKED;
  ObdEvProfileId obdEvProfile = EV_PROF_AUTO_UDS;
  uint16_t evMassKg = 1650;
  uint16_t evMaxDriveKw = 160;
  uint16_t evMaxRegenKw = 70;
  float evMaxRegenG = 0.32f;
  float gMeterRangeG = 1.5f;
  float deltaScaleSec = 0.0f;
  VehHealthSimPreset vehSimPreset = VEH_SIM_NORM;

  // Paddock Menu & Overlays
  bool menuOpen = false;
  MenuTab menuTab = TAB_STAGES;
  int8_t menuFocusIdx = 0;
  float resultsTimerSec = 0.0f;
  bool timeslipOpen = false;
  char toastText[48] = "";
  uint16_t toastColor = COLOR_EMERALD;
  uint32_t toastExpireMs = 0;

  // Audio / Storage / Mic Diagnostics
  bool littleFsOk = false;
  bool sdOk = false;
  bool isLogging = false;
  uint32_t sdLogRows = 0;
  float micDbFs = -60.0f;
  uint16_t syncCount = 0;
  uint32_t lastClapMs = 0;
  bool clapFlashActive = false;
  char pendingSyncTag[24] = "";
  float hudFps = 60.0f;
  uint16_t audioQueueDepth = 0;

  // WRC Countdown & Co-Driver State
  float wrcCountdownSec = 5.0f;
  int8_t lastCountdownBeep = -1;
  uint8_t activePacenoteIdx = 0;
  uint8_t lastSpokenNoteIdx = 255;
  bool finishApproachSpoken = false;
  bool greenGoFlash = false;
  uint32_t greenGoExpireMs = 0;
  bool urgentRedlineAudioFired = false;
  uint8_t codriverTiming = 1; // 0=EARLY (3.5s), 1=NORMAL (2.8s), 2=LATE (2.1s)
  bool rallyFlyingStart = false;
  bool rallyJumpStart = false;
  bool rallyGhostLoaded = false;
  float rallyGhostTotalSec = 0.0f;
  char activeRecceFile[48] = "";
  char activeRecceName[28] = "";
  bool activeRecceReversed = false;

  // Test Timers
  float ledTestTimerSec = 0.0f;
  float thermalStressSec =
      0.0f; // >0: thermal stress test (LEDs/OLED uncapped + CPU burn)
  float ledPreviewTimerSec = 0.0f;
  float shiftTestTimerSec = 0.0f;
  uint16_t shiftPreTestRpm = 0;

  // Diode-Matrix Button Debounce & Hold Preview (logical indices 0=BTN1,
  // 1=BTN2, 2=BTN3)
  uint32_t btnDownTime[3] = {0};
  bool btnHoldFired[3] = {false};
  bool btnLongSleepFired[3] = {false};
  int8_t activeHoldBtn = -1;
  uint32_t activeHoldElapsedMs = 0;
  uint16_t activeHoldTargetMs = BTN_HOLD_ACTION_MS;
};

extern HUDState S;
extern SemaphoreHandle_t xDataMutex;
extern SemaphoreHandle_t xWireMutex;
extern SemaphoreHandle_t xSdMutex;

inline portMUX_TYPE &hudFastMux() {
  static portMUX_TYPE mux = portMUX_INITIALIZER_UNLOCKED;
  return mux;
}

inline void hudSetSyncTag(const char *tag) {
  if (!tag)
    return;
  portENTER_CRITICAL(&hudFastMux());
  strncpy(S.pendingSyncTag, tag, sizeof(S.pendingSyncTag) - 1);
  S.pendingSyncTag[sizeof(S.pendingSyncTag) - 1] = '\0';
  portEXIT_CRITICAL(&hudFastMux());
}

inline void hudTakeSyncTag(char *out, size_t outSz) {
  if (!out || outSz == 0)
    return;
  portENTER_CRITICAL(&hudFastMux());
  strncpy(out, S.pendingSyncTag, outSz - 1);
  out[outSz - 1] = '\0';
  S.pendingSyncTag[0] = '\0';
  portEXIT_CRITICAL(&hudFastMux());
}

inline void hudRecordClapSync(uint32_t nowMs) {
  portENTER_CRITICAL(&hudFastMux());
  S.syncCount++;
  S.lastClapMs = nowMs;
  S.clapFlashActive = true;
  strncpy(S.pendingSyncTag, "CLAP_SYNC", sizeof(S.pendingSyncTag) - 1);
  S.pendingSyncTag[sizeof(S.pendingSyncTag) - 1] = '\0';
  portEXIT_CRITICAL(&hudFastMux());
}

inline void showHudToast(const char *txt, uint16_t col = COLOR_EMERALD,
                         uint32_t durMs = 1400) {
  if (!txt)
    return;
  portENTER_CRITICAL(&hudFastMux());
  strncpy(S.toastText, txt, sizeof(S.toastText) - 1);
  S.toastText[sizeof(S.toastText) - 1] = '\0';
  S.toastColor = col;
  S.toastExpireMs = millis() + durMs;
  portEXIT_CRITICAL(&hudFastMux());
}

inline uint32_t &hudLogSeqRef() {
  static uint32_t logSeq = 0;
  return logSeq;
}

inline uint32_t hudGetLogSeq() {
  portENTER_CRITICAL(&hudFastMux());
  uint32_t v = hudLogSeqRef();
  portEXIT_CRITICAL(&hudFastMux());
  return v;
}

inline void appendLogRing(char lines[6][64], uint8_t &count, const char *line) {
  if (!line)
    return;
  portENTER_CRITICAL(&hudFastMux());
  if (count < 6) {
    strncpy(lines[count], line, 63);
    lines[count][63] = '\0';
    count++;
  } else {
    for (int i = 0; i < 5; i++) {
      memcpy(lines[i], lines[i + 1], 64);
    }
    strncpy(lines[5], line, 63);
    lines[5][63] = '\0';
  }
  hudLogSeqRef()++;
  portEXIT_CRITICAL(&hudFastMux());
}

inline uint16_t hudCol(uint16_t c, bool nightOn = S.nightStageOn) {
  if (!nightOn || c == COLOR_BG)
    return c;
  // Map RGB565 luminance into monochrome cockpit red/amber night vision
  // phosphor
  uint8_t r = (uint8_t)(((c >> 11) & 0x1F) * 255 / 31);
  uint8_t g = (uint8_t)(((c >> 5) & 0x3F) * 255 / 63);
  uint8_t b = (uint8_t)((c & 0x1F) * 255 / 31);
  float lum = (0.299f * r + 0.587f * g + 0.114f * b);
  uint8_t nr = (uint8_t)constrain((int)roundf(lum * 1.00f), 0, 255);
  uint8_t ng = (uint8_t)constrain((int)roundf(lum * 0.36f), 0, 255);
  uint8_t nb = (uint8_t)constrain((int)roundf(lum * 0.04f), 0, 255);
  return rgb888To565(nr, ng, nb);
}

// ============================================================================
// EV, UNIT CONVERSION & VEHICLE ALERT SHARED HELPERS
// ============================================================================
inline int fmtTempVal(float c, bool imperial) {
  return (int)roundf(imperial ? (c * 1.8f + 32.0f) : c);
}

inline const char *tempUnitStr(bool imperial) { return imperial ? "F" : "C"; }

inline float fmtPressVal(float bar, bool imperial) {
  return imperial ? (bar * 14.5038f) : bar;
}

inline const char *pressUnitStr(bool imperial) {
  return imperial ? "PSI" : "BAR";
}

inline const char *pressShortUnitStr(bool imperial) {
  return imperial ? "P" : "B";
}

inline void formatPressStr(char *buf, size_t n, float bar, bool imperial,
                           bool compact = false) {
  float v = fmtPressVal(bar, imperial);
  if (imperial)
    snprintf(buf, n, "%.0f%s", v, compact ? "P" : " PSI");
  else
    snprintf(buf, n, "%.1f%s", v, compact ? "B" : " BAR");
}

inline float getPurpleDeltaThresholdSec(StageType stType) {
#ifdef ARDUINO
  if (g_granularCfg.purpleDeltaTenths > 0)
    return (float)g_granularCfg.purpleDeltaTenths * 0.1f;
#endif
  if (stType == TYPE_TRACK)
    return 1.0f;
  if (stType == TYPE_DRAG)
    return 0.2f;
  return 5.0f;
}

inline bool isObdActiveState(const HUDState &st) {
  return (st.dataSource == SRC_OBD_GPS) && st.obdOk;
}

inline bool isEvPowerActive(const HUDState &st) {
  if (!st.evMode)
    return false;
  if (st.evTelemetrySource == EV_SRC_OBD_HV_CAN) {
    return isObdActiveState(st) || st.demoSimOn;
  }
  return st.gpsFixOk || isObdActiveState(st) || st.demoSimOn;
}

inline void formatEvKwCompact(const HUDState &st, char *buf, size_t n) {
  if (!isEvPowerActive(st)) {
    snprintf(buf, n, "--");
    return;
  }
  int kw = (int)roundf(st.evPowerKw);
  if (abs(kw) < 2) {
    snprintf(buf, n, "%s", (st.speedKph < 2.0f) ? "D" : "0");
  } else if (kw > 0) {
    snprintf(buf, n, "+%d", kw);
  } else {
    snprintf(buf, n, "%d", kw);
  }
}

inline float hudGpsDistMeters(double lat1, double lon1, double lat2,
                              double lon2) {
  double avgLatRad = ((lat1 + lat2) * 0.5) * 0.017453292519943295;
  double dx = (lon2 - lon1) * 111320.0 * cos(avgLatRad);
  double dy = (lat2 - lat1) * 110540.0;
  return (float)sqrt(dx * dx + dy * dy);
}

inline StageDef hudResolveStage(const HUDState &hs, uint8_t idx = 255) {
  uint8_t sIdx = (idx < STAGE_COUNT)
                     ? idx
                     : ((hs.stageIdx < STAGE_COUNT) ? hs.stageIdx : 0);
  StageDef def = STAGES[sIdx];
  if (sIdx == 0) {
    def.type = hs.freeStageType;
    const bool isNamedTrack =
        (def.type == TYPE_TRACK && strcmp(hs.activeTrackId, "FREE") != 0);
    if (def.type == TYPE_TRACK &&
        (!hs.freeGateSeparated ||
         !(hs.customGateValid[0] && hs.customFinValid[0]) || isNamedTrack)) {
      if (hs.activeTrackLenKm > 0.0f) {
        def.lengthKm = hs.activeTrackLenKm;
        def.splitsKm[0] = def.lengthKm * (1.0f / 3.0f);
        def.splitsKm[1] = def.lengthKm * (2.0f / 3.0f);
        def.splitsKm[2] = def.lengthKm;
        def.splitCount = 3;
      }
      if (hs.activeTrackTargetSec > 0.0f) {
        def.targetSec = hs.activeTrackTargetSec;
      }
    } else if (def.type == TYPE_RALLY && hs.activeTrackLenKm > 0.05f) {
      def.lengthKm = hs.activeTrackLenKm;
      def.splitsKm[0] = def.lengthKm * 0.25f;
      def.splitsKm[1] = def.lengthKm * 0.50f;
      def.splitsKm[2] = def.lengthKm * 0.75f;
      def.splitsKm[3] = def.lengthKm;
      def.splitCount = 4;
    } else if (hs.customGateValid[0] && hs.customFinValid[0] &&
               hs.freeGateSeparated) {
      float dKm = hudGpsDistMeters(hs.customLat[0], hs.customLon[0],
                                   hs.customFinLat[0], hs.customFinLon[0]) /
                  1000.0f;
      if (dKm > 0.03f) {
        def.lengthKm = dKm;
        def.splitsKm[0] = dKm * 0.25f;
        def.splitsKm[1] = dKm * 0.50f;
        def.splitsKm[2] = dKm * 0.75f;
        def.splitsKm[3] = dKm;
        def.splitCount = 4;
      }
    } else if (def.type == TYPE_DRAG) {
      def.lengthKm = 0.402336f;
      def.targetSec = 11.08f;
      def.splitsKm[0] = 0.018288f;
      def.splitsKm[1] = 0.100584f;
      def.splitsKm[2] = 0.201168f;
      def.splitsKm[3] = 0.304800f;
      def.splitsKm[4] = 0.402336f;
      def.splitCount = 5;
    }
  }
  return def;
}

// BLE, Camera, Audio Alert & Telemetry Log Hook Dispatchers
void hudNotifyPhoneCue(uint8_t cmdType, uint8_t cueId, uint8_t flags,
                       uint8_t extra);
void hudNotifyCamEvent(HudCamEvent evt);
void hudDispatchPhoneRemoteCmd(uint8_t opcode, uint8_t arg);
void hudStartTelemetryLog();
void hudStopTelemetryLog();
void hudDiscardTelemetryLog();
void hudTriggerHazardFlash(bool isDanger);
void hudPlaySensorAlarmTone(SensorAlertLevel lvl);
void hudApplyEvPresetLocked(uint8_t idx);
void hudSetVehHealthPresetLocked(VehHealthSimPreset preset);
void hudRequestObdDtcClear();
void hudToggleStageFlagFromRecce(bool isFinish);
void hudCycleCodriverTimingLocked();
void hudOnLapCompleted(const CompletedLapSummary &lap);
void hudTriggerLapSyncMarker(uint16_t lapNum, uint32_t crossMs,
                             char *outCode = nullptr, size_t outCap = 0);
void hudUpdateFsUsageCacheFromBytes(size_t totalBytes, size_t usedBytes);
void hudRefreshLittleFsUsageCache();

enum HudXferKind : uint8_t {
  XFER_UI_NONE = 0,
  XFER_UI_USB_RX = 1,
  XFER_UI_USB_TX = 2,
  XFER_UI_BLE_RX = 3,
  XFER_UI_BLE_TX = 4,
};
void hudSetTransferUiProgress(uint8_t kind, const char *fileName,
                              uint32_t bytesDone, uint32_t bytesTotal,
                              bool saving = false,
                              const char *detail = nullptr);
void hudFinishTransferUi(bool ok, const char *detail = nullptr,
                         uint32_t holdMs = 750UL);

#ifndef BUILD_TAG
#define BUILD_TAG __DATE__
#endif
