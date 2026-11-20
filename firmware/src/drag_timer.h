#pragma once

// clang-format off
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <esp_timer.h>
#include <math.h>
#include "hud_types.h"
#include "hud_fonts.h"
#include "audio_engine.h"
// clang-format on

struct RefTracePt {
  float distM;
  float timeSec;
  float speedKph;
};

class DragTimer {
public:
  static DragTimer &instance() {
    static DragTimer dt;
    return dt;
  }

  void reset() {
    DragTreeType savedTree = S.drag.treeType;
    S.drag = DragMetrics();
    S.drag.treeType = savedTree;
    S.timeslipOpen = false;
    prevDistM_ = 0.0f;
    prevElapsed_ = 0.0f;
    prevSpeedKph_ = 0.0f;
    greenUs_ = 0;
    launchCaptured_ = false;
    portENTER_CRITICAL(&hudFastMux());
    S.pendingSyncTag[0] = '\0';
    portEXIT_CRITICAL(&hudFastMux());
  }

  void armTree() {
    reset();
    float treeSpan = (S.drag.treeType == TREE_PRO) ? 0.400f : 1.500f;
    S.wrcCountdownSec = treeSpan + 0.800f;
    S.drag.stage = DRAG_STAGED;
    S.drag.treeHoldWaiting = true;
    S.drag.preStageLit = true;
    S.drag.stageLit = true;
    S.drag.startAltM = S.gpsAltM;
    S.runState = STATE_STAGING_COUNTDOWN;
    S.distMeters = 0.0f;
    S.elapsedSec = 0.0f;
    if (S.demoSimOn) {
      S.speedKph = 0.0f;
      S.gear = 1;
      S.rpm = 4500;
      S.boostBar = 1.25f;
    }
    AudioEngine::instance().enqueueTone(950, 50, 0.30f, 1, 0, false);
    showHudToast("STAGED · TAP OR BTN 2 TO START", COLOR_CYAN, 1300);
    hudNotifyCamEvent(CAM_EVT_TREE_ARM);
  }

  void beginLightSequence() {
    if (S.runState != STATE_STAGING_COUNTDOWN || !S.drag.treeHoldWaiting)
      return;
    uint32_t randDelayMs = 450 + (esp_random() % 750);
    float treeSpan = (S.drag.treeType == TREE_PRO) ? 0.400f : 1.500f;
    S.wrcCountdownSec = treeSpan + ((float)randDelayMs / 1000.0f);
    S.drag.treeHoldWaiting = false;
    S.drag.greenLit = false;
    S.drag.redLit = false;
    S.drag.greenHoldUntilMs = 0;
    AudioEngine::instance().enqueueTone(980, 45, 0.36f, 1, 0, false);
    showHudToast(S.drag.treeType == TREE_PRO ? "PRO TREE (0.4s) DROPPING!"
                                             : "SPORTSMAN (0.5s) DROPPING!",
                 COLOR_AMBER, 950);
  }

  void triggerManualOrEarlyLaunch() {
    if (S.runState != STATE_STAGING_COUNTDOWN)
      return;
    if (S.drag.treeHoldWaiting) {
      beginLightSequence();
      return;
    }
    bool early = (!S.drag.greenLit && S.wrcCountdownSec > 0.04f);
    float earlySec = S.wrcCountdownSec;
    S.wrcCountdownSec = 0.0f;
    S.drag.greenHoldUntilMs = 0;
    S.runState = STATE_RUNNING;
    S.drag.stage = DRAG_RUNNING;
    S.elapsedSec = 0.0f;
    S.distMeters = 0.0f;
    prevDistM_ = 0.0f;
    prevElapsed_ = 0.0f;
    prevSpeedKph_ = 0.0f;
    S.drag.startAltM = S.gpsAltM;

    if (early) {
      S.drag.falseStart = true;
      S.drag.redLit = true;
      S.drag.greenLit = false;
      S.drag.hasReaction = true;
      S.drag.reactionTime = -earlySec;
      launchCaptured_ = true;
      AudioEngine::instance().triggerUrgentFalseStart();
      showHudToast("FOUL! RED LIGHT START!", COLOR_RED, 2000);
      hudNotifyCamEvent(CAM_EVT_FOUL_LAUNCH);
    } else {
      S.drag.greenLit = true;
      S.drag.hasReaction = true;
      S.drag.reactionTime =
          (greenUs_ > 0)
              ? max(0.001f,
                    (float)(esp_timer_get_time() - greenUs_) / 1000000.0f)
              : max(0.001f, 0.040f - earlySec);
      launchCaptured_ = true;
      S.greenGoFlash = true;
      S.greenGoExpireMs = millis() + 900;
      AudioEngine::instance().enqueueCue(CUE_GO, false);
      showHudToast("GREEN! LAUNCH!", COLOR_EMERALD, 1100);
      hudNotifyCamEvent(CAM_EVT_LAUNCH);
    }

    if (S.demoSimOn) {
      S.longG = -1.18f;
      S.gear = 1;
    }
    hudSetSyncTag("DRAG_LAUNCH");
    hudStartTelemetryLog();
  }

  void stepStaging(float dt, uint32_t nowMs) {
    if (S.demoSimOn) {
      S.rpm = (uint16_t)(4500 + (int)(110.0f * sinf(nowMs * 0.08f)));
      S.boostBar = 1.25f + 0.05f * sinf(nowMs * 0.06f);
    }
    S.drag.preStageLit = true;
    S.drag.stageLit = true;

    // Wait on Pre-Stage / Stage cyan beams until screen tap or BTN 2 tap starts
    // the light sequence
    if (S.drag.treeHoldWaiting) {
      if (S.demoSimOn) {
        S.speedKph = 0.0f;
      }
      return;
    }

    // Real vehicle creep / red-light foul detection before green
    if (!S.drag.greenLit && !S.demoSimOn && S.speedKph > 2.5f &&
        (S.speedKph > 3.5f || S.longG < -0.25f) && S.wrcCountdownSec > 0.04f) {
      triggerManualOrEarlyLaunch();
      return;
    }

    if (!S.drag.greenLit) {
      S.wrcCountdownSec = max(0.0f, S.wrcCountdownSec - dt);
      float t = S.wrcCountdownSec;

      if (S.drag.treeType == TREE_PRO) {
        if (t <= 0.400f && t > 0.0f && !S.drag.amberLit[0]) {
          S.drag.amberLit[0] = S.drag.amberLit[1] = S.drag.amberLit[2] = true;
          AudioEngine::instance().enqueueTone(880, 90, 0.36f, 1, 0, false);
        }
      } else {
        if (t <= 1.500f && !S.drag.amberLit[0]) {
          S.drag.amberLit[0] = true;
          AudioEngine::instance().enqueueTone(784, 90, 0.35f, 1, 0, false);
        }
        if (t <= 1.000f && !S.drag.amberLit[1]) {
          S.drag.amberLit[1] = true;
          AudioEngine::instance().enqueueTone(880, 90, 0.35f, 1, 0, false);
        }
        if (t <= 0.500f && !S.drag.amberLit[2]) {
          S.drag.amberLit[2] = true;
          AudioEngine::instance().enqueueTone(988, 90, 0.35f, 1, 0, false);
        }
      }

      if (t <= 0.0f) {
        S.drag.amberLit[0] = S.drag.amberLit[1] = S.drag.amberLit[2] = false;
        S.drag.greenLit = true;
        greenUs_ = esp_timer_get_time();
        S.drag.greenHoldUntilMs = nowMs + 220;
        AudioEngine::instance().enqueueTone(1760, 180, 0.48f, 1, 0, false);
        AudioEngine::instance().enqueueCue(CUE_GO, false);
        hudNotifyCamEvent(CAM_EVT_LAUNCH);
        S.greenGoFlash = true;
        S.greenGoExpireMs = nowMs + 950;
      }
      return;
    }

    // Green bulb is lit: briefly flash green (or wait for real launch), then
    // enter running state
    bool realMove = (!S.demoSimOn && (S.speedKph >= 2.5f || S.longG <= -0.20f));
    bool greenHoldElapsed = (S.drag.greenHoldUntilMs != 0 &&
                             (int32_t)(nowMs - S.drag.greenHoldUntilMs) >= 0);
    if ((S.demoSimOn && greenHoldElapsed) || realMove ||
        (!S.demoSimOn && (int32_t)(nowMs - S.drag.greenHoldUntilMs) >= 950)) {
      S.drag.greenHoldUntilMs = 0;
      S.runState = STATE_RUNNING;
      S.drag.stage = DRAG_RUNNING;
      S.elapsedSec = 0.0f;
      S.distMeters = 0.0f;
      prevDistM_ = 0.0f;
      prevElapsed_ = 0.0f;
      prevSpeedKph_ = 0.0f;
      S.drag.startAltM = S.gpsAltM;
      hudSetSyncTag("DRAG_LAUNCH");
      hudStartTelemetryLog();

      if (S.demoSimOn) {
        S.drag.hasReaction = true;
        S.drag.reactionTime = 0.072f + (float)(esp_random() % 65) / 1000.0f;
        launchCaptured_ = true;
      } else if (realMove) {
        S.drag.hasReaction = true;
        S.drag.reactionTime =
            max(0.001f, (float)(esp_timer_get_time() - greenUs_) / 1000000.0f);
        launchCaptured_ = true;
      } else {
        S.drag.hasReaction = false;
        S.drag.reactionTime = 0.0f;
        launchCaptured_ = false;
#if !HUD_TESTING_DISABLE_ERRORS
        if (!S.gpsFixOk && !S.obdOk) {
          showHudToast("NO GPS/OBD TELEM", hudCol(COLOR_AMBER), 1400);
        }
#endif
      }
    }
  }

  void stepRunning(float dt) {
    const StageDef st = hudResolveStage(S);
    float targetDistM = st.lengthKm * 1000.0f;

    if (!launchCaptured_ && (S.speedKph >= 2.5f || S.longG <= -0.20f)) {
      launchCaptured_ = true;
      S.drag.hasReaction = true;
      S.drag.reactionTime =
          max(0.001f, (float)(esp_timer_get_time() - greenUs_) / 1000000.0f);
    }
    if (!launchCaptured_) {
      S.elapsedSec = 0.0f;
      S.distMeters = 0.0f;
      prevDistM_ = 0.0f;
      prevElapsed_ = 0.0f;
      prevSpeedKph_ = 0.0f;
      return;
    }

    auto interpTimeAtDist = [&](float d) -> float {
      float spanD = max(0.001f, S.distMeters - prevDistM_);
      float frac = constrain((d - prevDistM_) / spanD, 0.0f, 1.0f);
      return prevElapsed_ + frac * (S.elapsedSec - prevElapsed_);
    };

    auto interpSpeedAtDist = [&](float d) -> float {
      float spanD = max(0.001f, S.distMeters - prevDistM_);
      float frac = constrain((d - prevDistM_) / spanD, 0.0f, 1.0f);
      return prevSpeedKph_ + frac * (S.speedKph - prevSpeedKph_);
    };

    auto interpTimeAtSpeed = [&](float targetKph) -> float {
      float dv = max(0.01f, S.speedKph - prevSpeedKph_);
      float frac = constrain((targetKph - prevSpeedKph_) / dv, 0.0f, 1.0f);
      return prevElapsed_ + frac * (S.elapsedSec - prevElapsed_);
    };

    if (S.drag.t0_60kph <= 0.0f && S.speedKph >= 60.0f) {
      S.drag.t0_60kph = interpTimeAtSpeed(60.0f);
    }
    if (S.drag.t0_60mph <= 0.0f && S.speedKph >= 96.56064f) {
      S.drag.t0_60mph = interpTimeAtSpeed(96.56064f);
    }
    if (S.drag.t0_100kph <= 0.0f && S.speedKph >= 100.0f) {
      S.drag.t0_100kph = interpTimeAtSpeed(100.0f);
      S.drag.t100StartSec = S.drag.t0_100kph;
    }
    if (S.drag.t100_200kph <= 0.0f && S.drag.t100StartSec > 0.0f &&
        S.speedKph >= 200.0f) {
      float t200 = interpTimeAtSpeed(200.0f);
      S.drag.t100_200kph = max(0.1f, t200 - S.drag.t100StartSec);
    }

    if (S.drag.t60ft <= 0.0f && S.distMeters >= 18.288f) {
      S.drag.t60ft = interpTimeAtDist(18.288f);
    }
    if (S.drag.t330ft <= 0.0f && S.distMeters >= 100.584f) {
      S.drag.t330ft = interpTimeAtDist(100.584f);
    }
    if (S.drag.t1_8th <= 0.0f && S.distMeters >= 201.168f) {
      S.drag.t1_8th = interpTimeAtDist(201.168f);
      S.drag.v1_8thKph = interpSpeedAtDist(201.168f);
    }
    if (S.drag.t1000ft <= 0.0f && S.distMeters >= 304.800f) {
      S.drag.t1000ft = interpTimeAtDist(304.800f);
    }

    // Align S.splitTimes[0..splitCount-1] 1:1 with st.splitsKm[]
    // (1/4mi: 60ft, 330ft, 1/8mi, 1000ft, 1/4mi; 1/2mi: 1/8mi, 1/4mi, 1/2mi)
    const uint8_t maxSplits = min((uint8_t)5, st.splitCount);
    for (uint8_t i = 0; i + 1 < maxSplits; i++) {
      float splitM = st.splitsKm[i] * 1000.0f;
      if (splitM > 0.0f && S.splitTimes[i] <= 0.0f && S.distMeters >= splitM) {
        S.splitTimes[i] = interpTimeAtDist(splitM);
      }
    }

    if (S.longG < 0.0f && fabsf(S.longG) > S.drag.peakLaunchG) {
      S.drag.peakLaunchG = fabsf(S.longG);
    }

    float fracDist =
        constrain(S.distMeters / max(1.0f, targetDistM), 0.0005f, 1.0f);
    S.deltaSec = (S.distMeters < 5.0f)
                     ? 0.0f
                     : (S.elapsedSec - st.targetSec * sqrtf(fracDist));

    const bool gpsFinishArmed =
        (S.stageIdx == 0 && S.freeGateSeparated && S.customFinValid[0] &&
         !S.demoSimOn && S.gpsFixOk && S.elapsedSec >= 1.5f);
    const bool gpsFinishHit =
        gpsFinishArmed &&
        hudGpsDistMeters(S.gpsLat, S.gpsLon, S.customFinLat[0],
                         S.customFinLon[0]) <= 12.0f;

    if (gpsFinishHit || (!gpsFinishArmed && S.distMeters >= targetDistM)) {
      const float finDistM =
          gpsFinishHit ? max(1.0f, S.distMeters) : targetDistM;
      S.drag.tQuarter = gpsFinishHit ? S.elapsedSec : interpTimeAtDist(finDistM);
      S.drag.trapKph = gpsFinishHit ? S.speedKph : interpSpeedAtDist(finDistM);
      if (maxSplits > 0) {
        S.splitTimes[maxSplits - 1] = S.drag.tQuarter;
      }
      S.elapsedSec = S.drag.tQuarter;
      S.distMeters = finDistM;
      S.drag.slopePct =
          (S.gpsFixOk && !S.demoSimOn)
              ? constrain(((S.gpsAltM - S.drag.startAltM) / finDistM) *
                              100.0f,
                          -15.0f, 15.0f)
              : -0.15f;
      S.drag.stage = DRAG_FINISHED;
      S.runState = STATE_FINISHED;
      S.lastFinishSec = S.drag.tQuarter;
      S.lastFinishDelta = S.drag.tQuarter - st.targetSec;
      if (!S.drag.falseStart && (S.bestTimeSec[S.stageIdx] <= 0.0f ||
                                 S.drag.tQuarter < S.bestTimeSec[S.stageIdx])) {
        S.bestTimeSec[S.stageIdx] = S.drag.tQuarter;
      }
      S.timeslipOpen = true;
      AudioEngine::instance().enqueueCue(CUE_FINISH, false);
      hudNotifyCamEvent(CAM_EVT_FINISH);
      hudStopTelemetryLog();
    }

    prevDistM_ = S.distMeters;
    prevElapsed_ = S.elapsedSec;
    prevSpeedKph_ = S.speedKph;
  }

  static void renderTreeOverlay(LGFX_Sprite &c, const HUDState &st = S) {
    c.fillScreen(COLOR_BG);
    c.fillRect(0, 0, SCREEN_WIDTH, 44, COLOR_AMBER);
    hudDrawAaText(c, FONT_UI_MD,
                  st.drag.treeType == TREE_PRO ? "NHRA PRO TREE (0.400s)"
                                               : "NHRA SPORTSMAN TREE (0.500s)",
                  14, 13, COLOR_BG, COLOR_AMBER, 0);
    hudDrawAaText(c, FONT_UI_MD, hudResolveStage(st).name, SCREEN_WIDTH - 14, 13, COLOR_BG, COLOR_AMBER, 2);

    // Left telemetry & button legend (x=14..186)
    char buf[24];
    hudDrawAaText(c, FONT_UI_MD, "2-STEP RPM", 16, 62, COLOR_AMBER, COLOR_BG, 0);
    snprintf(buf, sizeof(buf), "%u", st.rpm);
    hudDrawAaText(c, FONT_NUM_SM, buf, 16, 88, COLOR_WHITE, COLOR_BG, 0);

    hudDrawAaText(c, FONT_UI_MD, "BOOST BAR", 16, 152, COLOR_CYAN, COLOR_BG, 0);
    snprintf(buf, sizeof(buf), "+%.2f", st.boostBar);
    hudDrawAaText(c, FONT_NUM_SM, buf, 16, 178, COLOR_WHITE, COLOR_BG, 0);

    hudDrawAaText(c, FONT_UI_MD,
                  st.drag.treeHoldWaiting ? "BTN2: START"
                                          : (st.drag.greenLit ? "BTN2: GO!" : "BTN2: FOUL"),
                  16, 250, st.drag.treeHoldWaiting ? COLOR_EMERALD : COLOR_CYAN, COLOR_BG, 0);
    hudDrawAaText(c, FONT_UI_MD, "BTN3: ABORT", 16, 282, COLOR_GRAY, COLOR_BG, 0);

    // Center vertical Christmas Tree gantry (cx=266, x=194..338)
    const int cx = 266;
    c.fillRoundRect(194, 54, 144, 340, 12, COLOR_PANEL);
    c.drawRoundRect(194, 54, 144, 340, 12, COLOR_BORDER);

    // Pre-Stage & Stage cyan bulbs
    c.fillSmoothCircle(cx - 32, 82, 15,
                       st.drag.preStageLit ? COLOR_CYAN : COLOR_DARK_GRAY);
    c.fillSmoothCircle(cx + 32, 82, 15,
                       st.drag.stageLit ? COLOR_CYAN : COLOR_DARK_GRAY);
    hudDrawAaText(c, FONT_UI_SM, "PRE", cx - 32, 104, COLOR_GRAY, COLOR_PANEL, 1);
    hudDrawAaText(c, FONT_UI_SM, "STAGE", cx + 32, 104, COLOR_GRAY, COLOR_PANEL, 1);

    // 3 Amber bulbs
    for (int i = 0; i < 3; i++) {
      int by = 148 + i * 52;
      uint16_t bCol = st.drag.amberLit[i] ? COLOR_YELLOW : COLOR_DARK_GRAY;
      c.fillSmoothCircle(cx, by, 20, bCol);
      c.drawCircle(cx, by, 21, COLOR_BORDER);
    }

    // Bottom Green vs Foul Red bulbs
    c.fillSmoothCircle(cx - 32, 326, 21,
                       st.drag.greenLit ? COLOR_EMERALD : COLOR_DARK_GRAY);
    c.drawCircle(cx - 32, 326, 22,
                 st.drag.greenLit ? COLOR_WHITE : COLOR_BORDER);
    c.fillSmoothCircle(cx + 32, 326, 21,
                       st.drag.redLit ? COLOR_RED : COLOR_DARK_GRAY);
    c.drawCircle(cx + 32, 326, 22, st.drag.redLit ? COLOR_WHITE : COLOR_BORDER);
    hudDrawAaText(c, FONT_UI_SM, "GREEN", cx - 32, 356, COLOR_GRAY, COLOR_PANEL, 1);
    hudDrawAaText(c, FONT_UI_SM, "FOUL", cx + 32, 356, COLOR_GRAY, COLOR_PANEL, 1);

    // Right touchscreen controls column (x=348..586, w=238)
    // 1. Tree Light Mode Segmented Selector (Sportsman 0.5s vs Pro 0.4s)
    c.fillRoundRect(348, 54, 238, 98, 8, COLOR_PANEL);
    c.drawRoundRect(348, 54, 238, 98, 8,
                    st.drag.treeHoldWaiting ? COLOR_CYAN : COLOR_BORDER);
    hudDrawAaText(c, FONT_UI_MD, "TREE LIGHT MODE", 358, 60, COLOR_GRAY, COLOR_PANEL, 0);

    const bool isPro = (st.drag.treeType == TREE_PRO);
    c.fillRoundRect(356, 86, 108, 42, 6, !isPro ? COLOR_CYAN : COLOR_BG);
    c.drawRoundRect(356, 86, 108, 42, 6, !isPro ? COLOR_WHITE : COLOR_BORDER);
    hudDrawAaText(c, FONT_UI_MD, "SPT 0.5s", 410, 98, !isPro ? COLOR_BG : COLOR_GRAY, !isPro ? COLOR_CYAN : COLOR_BG, 1);

    c.fillRoundRect(470, 86, 108, 42, 6, isPro ? COLOR_YELLOW : COLOR_BG);
    c.drawRoundRect(470, 86, 108, 42, 6, isPro ? COLOR_WHITE : COLOR_BORDER);
    hudDrawAaText(c, FONT_UI_MD, "PRO 0.4s", 524, 98, isPro ? COLOR_BG : COLOR_GRAY, isPro ? COLOR_YELLOW : COLOR_BG, 1);

    hudDrawAaText(c, FONT_UI_SM,
                  st.drag.treeHoldWaiting ? "TAP SPT OR PRO TO SWITCH"
                                          : "MODE LOCKED DURING SEQ",
                  467, 134, st.drag.treeHoldWaiting ? COLOR_CYAN : COLOR_GRAY, COLOR_PANEL, 1);

    // 2. Primary Action Touch Button (Start Lights -> Hold/Launch)
    if (st.drag.treeHoldWaiting) {
      c.fillRoundRect(348, 164, 238, 132, 10, COLOR_EMERALD);
      c.drawRoundRect(348, 164, 238, 132, 10, COLOR_WHITE);
      hudDrawAaText(c, FONT_UI_XL, "START LIGHTS", 467, 198, COLOR_BG, COLOR_EMERALD, 1);
      hudDrawAaText(c, FONT_UI_MD, "TAP SCREEN / BTN 2", 467, 244, COLOR_BG, COLOR_EMERALD, 1);
    } else if (st.drag.greenLit) {
      c.fillRoundRect(348, 164, 238, 132, 10, COLOR_EMERALD);
      c.drawRoundRect(348, 164, 238, 132, 10, COLOR_WHITE);
      hudDrawAaText(c, FONT_UI_XL, "GREEN · GO!", 467, 198, COLOR_BG, COLOR_EMERALD, 1);
      hudDrawAaText(c, FONT_UI_MD, "LAUNCH NOW!", 467, 244, COLOR_BG, COLOR_EMERALD, 1);
    } else {
      c.fillRoundRect(348, 164, 238, 132, 10, COLOR_AMBER_BG);
      c.drawRoundRect(348, 164, 238, 132, 10, COLOR_AMBER);
      hudDrawAaText(c, FONT_UI_XL, "WATCH TREE", 467, 198, COLOR_AMBER, COLOR_AMBER_BG, 1);
      hudDrawAaText(c, FONT_UI_MD, "TAP = EARLY FOUL", 467, 244, COLOR_WHITE, COLOR_AMBER_BG, 1);
    }

    // 3. Abort Touch Button
    c.fillRoundRect(348, 308, 238, 84, 8, COLOR_PANEL);
    c.drawRoundRect(348, 308, 238, 84, 8, COLOR_RED);
    hudDrawAaText(c, FONT_UI_MD, "ABORT TREE", 467, 328, COLOR_RED, COLOR_PANEL, 1);
    hudDrawAaText(c, FONT_UI_SM, "TAP OR BTN 3", 467, 360, COLOR_GRAY, COLOR_PANEL, 1);

    c.fillRect(0, 404, SCREEN_WIDTH, 46, COLOR_PANEL);
    c.drawFastHLine(0, 404, SCREEN_WIDTH, COLOR_BORDER);
    hudDrawAaText(c, FONT_UI_MD,
                  st.drag.redLit
                      ? "FOUL! RED LIGHT START"
                      : (st.drag.greenLit
                             ? "GREEN LIGHT · GO!"
                             : (st.drag.treeHoldWaiting
                                    ? "STAGED · TAP START LIGHTS OR BTN 2"
                                    : "SEQUENCE RUNNING · WATCH AMBERS!")),
                  SCREEN_WIDTH / 2, 418,
                  st.drag.redLit
                      ? COLOR_RED
                      : (st.drag.greenLit
                             ? COLOR_EMERALD
                             : (st.drag.treeHoldWaiting ? COLOR_CYAN : COLOR_AMBER)),
                  COLOR_PANEL, 1);
  }

  static void renderTimeslipOverlay(LGFX_Sprite &c, const HUDState &st = S) {
    c.fillScreen(COLOR_BG);

    // Top yellow banner (38px)
    c.fillRect(0, 0, SCREEN_WIDTH, 38, COLOR_YELLOW);
    hudDrawAaText(c, FONT_UI_MD, "OFFICIAL DRAG TIMESLIP", 12, 10, COLOR_BG, COLOR_YELLOW, 0);
    const StageDef stDef = hudResolveStage(st);
    hudDrawAaText(c, FONT_UI_MD, stDef.name, SCREEN_WIDTH - 12, 10, COLOR_BG, COLOR_YELLOW, 2);

    // Hero ET & Trap Speed boxes (y=44..120)
    c.fillRoundRect(10, 44, 286, 76, 6, COLOR_PANEL);
    c.drawRoundRect(10, 44, 286, 76, 6, COLOR_BORDER);
    c.fillRoundRect(304, 44, 286, 76, 6, COLOR_PANEL);
    c.drawRoundRect(304, 44, 286, 76, 6, COLOR_BORDER);

    char distHdr[24];
    if (st.stageIdx == 0) {
      snprintf(distHdr, sizeof(distHdr), "FREE DRAG (%.0fm)", stDef.lengthKm * 1000.0f);
    } else {
      snprintf(distHdr, sizeof(distHdr), "%s", stDef.lengthKm > 0.6f ? "1/2 MILE ET" : "1/4 MILE ET");
    }
    hudDrawAaText(c, FONT_UI_SM, distHdr, 153, 52, COLOR_GRAY, COLOR_PANEL, 1);
    hudDrawAaText(c, FONT_UI_SM, "TRAP SPEED", 447, 52, COLOR_GRAY, COLOR_PANEL, 1);

    char etBuf[16], spdBuf[16];
    snprintf(etBuf, sizeof(etBuf), "%.3fs",
             st.drag.tQuarter > 0 ? st.drag.tQuarter : st.elapsedSec);
    float trap =
        st.unitsImperial ? st.drag.trapKph * 0.621371f : st.drag.trapKph;
    snprintf(spdBuf, sizeof(spdBuf), "%.1f %s", trap,
             st.unitsImperial ? "MPH" : "KM/H");

    hudDrawAaText(c, FONT_NUM_SM, etBuf, 153, 74, st.drag.falseStart ? COLOR_RED : COLOR_YELLOW, COLOR_PANEL, 1);
    hudDrawAaText(c, FONT_NUM_SM, spdBuf, 447, 74, COLOR_WHITE, COLOR_PANEL, 1);

    // 2-Column Split Grid (y=128..394)
    c.drawFastVLine(300, 128, 266, COLOR_BORDER);
    c.drawFastHLine(10, 396, SCREEN_WIDTH - 20, COLOR_BORDER);

    char v[24];
    auto rowL = [&](int r, const char *lbl, const char *val, uint16_t col) {
      int y = 136 + r * 42;
      hudDrawAaText(c, FONT_UI_MD, lbl, 16, y, COLOR_GRAY, COLOR_BG, 0);
      hudDrawAaText(c, FONT_UI_MD, val, 290, y, col, COLOR_BG, 2);
    };
    auto rowR = [&](int r, const char *lbl, const char *val, uint16_t col) {
      int y = 136 + r * 42;
      hudDrawAaText(c, FONT_UI_MD, lbl, 312, y, COLOR_GRAY, COLOR_BG, 0);
      hudDrawAaText(c, FONT_UI_MD, val, 586, y, col, COLOR_BG, 2);
    };

    snprintf(v, sizeof(v), "%+.3fs%s", st.drag.reactionTime,
             st.drag.falseStart ? " FOUL" : "");
    rowL(0, "R/T:", v, st.drag.falseStart ? COLOR_RED : COLOR_AMBER);
    snprintf(v, sizeof(v), st.drag.t60ft > 0 ? "%.3fs" : "--.---",
             st.drag.t60ft);
    rowL(1, "60 FT:", v, COLOR_WHITE);
    snprintf(v, sizeof(v), st.drag.t330ft > 0 ? "%.3fs" : "--.---",
             st.drag.t330ft);
    rowL(2, "330 FT:", v, COLOR_WHITE);
    snprintf(v, sizeof(v), st.drag.t1_8th > 0 ? "%.3fs" : "--.---",
             st.drag.t1_8th);
    rowL(3, "1/8 MI:", v, COLOR_EMERALD);
    float v18 =
        st.unitsImperial ? st.drag.v1_8thKph * 0.621371f : st.drag.v1_8thKph;
    snprintf(v, sizeof(v), st.drag.v1_8thKph > 0 ? "%.1f" : "---", v18);
    rowL(4, "1/8 SPD:", v, COLOR_EMERALD);
    snprintf(v, sizeof(v), st.drag.t1000ft > 0 ? "%.3fs" : "--.---",
             st.drag.t1000ft);
    rowL(5, "1000 FT:", v, COLOR_WHITE);

    float t060 = st.unitsImperial ? st.drag.t0_60mph : st.drag.t0_60kph;
    snprintf(v, sizeof(v), t060 > 0 ? "%.2fs" : "--.--", t060);
    rowR(0, st.unitsImperial ? "0-60 MPH:" : "0-60 KPH:", v, COLOR_WHITE);
    snprintf(v, sizeof(v), st.drag.t0_100kph > 0 ? "%.2fs" : "--.--",
             st.drag.t0_100kph);
    rowR(1, "0-100:", v, COLOR_CYAN);
    snprintf(v, sizeof(v), st.drag.t100_200kph > 0 ? "%.2fs" : "--.--",
             st.drag.t100_200kph);
    rowR(2, "100-200:", v, COLOR_CYAN);
    snprintf(v, sizeof(v), "+%.2f G", st.drag.peakLaunchG);
    rowR(3, "PEAK G:", v, COLOR_PURPLE);
    snprintf(v, sizeof(v), "%+.2f%%", st.drag.slopePct);
    rowR(4, "SLOPE:", v, COLOR_EMERALD);
    rowR(5, "STATUS:", st.drag.falseStart ? "RED FOUL" : "25Hz OK",
         st.drag.falseStart ? COLOR_RED : COLOR_EMERALD);

    // Footer Buttons (y=402..446)
    c.fillRoundRect(12, 404, 210, 40, 6, COLOR_YELLOW);
    hudDrawAaText(c, FONT_UI_MD, "STAGE (BTN 2)", 117, 415, COLOR_BG, COLOR_YELLOW, 1);

    c.fillRoundRect(232, 404, 174, 40, 6, COLOR_RED);
    hudDrawAaText(c, FONT_UI_MD, "EXIT (BTN 3)", 319, 415, COLOR_WHITE, COLOR_RED, 1);

    c.fillRoundRect(416, 404, 172, 40, 6, COLOR_DARK_GRAY);
    hudDrawAaText(c, FONT_UI_MD, "MENU (BTN 1)", 502, 415, COLOR_WHITE, COLOR_DARK_GRAY, 1);
  }

private:
  DragTimer() = default;
  float prevDistM_ = 0.0f;
  float prevElapsed_ = 0.0f;
  float prevSpeedKph_ = 0.0f;
  int64_t greenUs_ = 0;
  bool launchCaptured_ = false;
};

// ============================================================================
// TRACK MODE PRO ENGINE (Sectors, PSRAM Reference Delta, Braking Markers)
// ============================================================================
class TrackProEngine {
public:
  static TrackProEngine &instance() {
    static TrackProEngine tp;
    return tp;
  }

  void begin() {
    if (refTrace_ && curTrace_)
      return;
    bool refPsram = false;
    bool curPsram = false;
    if (!refTrace_) {
      refTrace_ = (RefTracePt *)ps_malloc(MAX_TRACE_PTS * sizeof(RefTracePt));
      if (refTrace_)
        refPsram = true;
      else
        refTrace_ = (RefTracePt *)malloc(512 * sizeof(RefTracePt));
    }
    if (!curTrace_) {
      curTrace_ = (RefTracePt *)ps_malloc(MAX_TRACE_PTS * sizeof(RefTracePt));
      if (curTrace_)
        curPsram = true;
      else
        curTrace_ = (RefTracePt *)malloc(512 * sizeof(RefTracePt));
    }
    uint16_t refCap = refTrace_ ? (refPsram ? MAX_TRACE_PTS : 512) : 0;
    uint16_t curCap = curTrace_ ? (curPsram ? MAX_TRACE_PTS : 512) : 0;
    traceCap_ = min(refCap, curCap);
    resetSessionForStage(S.stageIdx);
  }

  void resetSessionForStage(uint8_t stageIdx) {
    const StageDef st = hudResolveStage(S, stageIdx);
    const bool isRealFreeTrack =
        (stageIdx == 0 && st.type == TYPE_TRACK && !S.demoSimOn);
    S.track.stint = STINT_HOT;
    S.track.pitLimiterOn = false;
    S.track.lapHoldSec = 0.0f;
    S.track.lapHoldKind = 0;
    S.track.brakeBoardActive = false;
    S.track.vminKph = 0.0f;
    S.track.vmaxKph = 0.0f;
    S.track.vminDelta = 0.0f;
    S.track.cornerVminTemp = 999.0f;
    S.track.inCorner = false;
    cornerVminDist_ = 0.0f;
    hasRealRef_ = false;
    refCount_ = 0;
    refLapLenM_ = 0.0f;

    if (isRealFreeTrack) {
      S.track.bestLapSec = 0.0f;
      S.track.predLapSec = 0.0f;
      for (int i = 0; i < 3; i++) {
        S.track.curSec[i] = 0.0f;
        S.track.curSecState[i] = 0;
        S.track.bestSec[i] = 0.0f;
      }
      resetLapRun();
    } else {
      S.track.bestLapSec = (S.bestTimeSec[stageIdx] > 0.0f)
                               ? S.bestTimeSec[stageIdx]
                               : st.targetSec;
      S.track.predLapSec = S.track.bestLapSec;
      refLapLenM_ = st.lengthKm * 1000.0f;
      for (int i = 0; i < 3; i++) {
        S.track.curSec[i] = 0.0f;
        S.track.curSecState[i] = 0;
        S.track.bestSec[i] = S.track.bestLapSec / 3.0f;
      }
      resetLapRun();
      seedSyntheticReference(st);
    }
  }

  void resetLapRun() {
    S.track.lastCrossedIdx = -1;
    S.track.brakeBoardActive = false;
    S.track.inCorner = false;
    S.track.cornerVminTemp = 999.0f;
    S.track.predLapSec =
        (S.track.bestLapSec > 0.0f) ? S.track.bestLapSec : 0.0f;
    cornerVminDist_ = 0.0f;
    for (int i = 0; i < 3; i++) {
      S.track.curSec[i] = 0.0f;
      S.track.curSecState[i] = 0;
    }
    for (int i = 0; i < 12; i++)
      S.f1MicroSectors[i] = 0;
    curCount_ = 0;
    lastSampleDist_ = -10.0f;
    lastMarkerIdx_ = -1;
  }

  void toggleStint() {
    S.track.stint = (S.track.stint == STINT_HOT) ? STINT_COOL : STINT_HOT;
    showHudToast(S.track.stint == STINT_COOL ? "COOL-DOWN LAP · BRAKE COOL"
                                             : "HOT LAP ARMED · FULL PUSH",
                 S.track.stint == STINT_COOL ? COLOR_CYAN : COLOR_EMERALD,
                 1300);
  }

  void armBrakeZoneDemo() {
    const StageDef st = hudResolveStage(S);
    if (st.type != TYPE_TRACK)
      return;
    S.demoSimOn = true;
    if (S.track.bestLapSec <= 0.0f || refCount_ < 2) {
      resetSessionForStage(S.stageIdx);
    }
    S.runState = STATE_RUNNING;
    // Place car 155m before Turn 3 Hairpin braking point (matches
    // F1_TURN_STEP_M * 2 + 160 = 520m)
    float brakePointM = 2.0f * 180.0f + 160.0f;
    if (brakePointM > st.lengthKm * 1000.0f - 80.0f)
      brakePointM = 160.0f;
    S.distMeters = max(0.0f, brakePointM - 155.0f);
    S.speedKph = 186.0f;
    S.gear = 6;
    S.track.vmaxKph = 186.0f;
    S.track.brakeBoardActive = true;
    S.track.brakeTargetMeters = brakePointM;
    S.track.brakeApexGear = 1;
    strncpy(S.track.brakeTurnLabel, "T3 HAIRPIN",
            sizeof(S.track.brakeTurnLabel) - 1);
    S.track.brakeTurnLabel[sizeof(S.track.brakeTurnLabel) - 1] = '\0';
    S.activeView = 1;
    showHudToast("150m BRAKE ZONE ARMED", COLOR_RED, 1100);
  }

  void finishPointToPointRun() {
    const float runTime = max(0.5f, S.elapsedSec);
    const float runDistM = max(1.0f, S.distMeters);
    const bool isFirstBaseline = (S.track.bestLapSec <= 0.0f);
    const bool isBestRun = isFirstBaseline || (runTime < S.track.bestLapSec);

    S.lastFinishSec = runTime;
    S.lastFinishDelta = isFirstBaseline ? 0.0f : (runTime - S.track.bestLapSec);

    if (!isFirstBaseline && S.track.lastCrossedIdx < 2) {
      float prevCum = S.splitTimes[1];
      if (prevCum <= 0.0f)
        prevCum = S.track.bestLapSec * (2.0f / 3.0f);
      S.splitTimes[2] = runTime;
      float secDur = max(0.5f, runTime - prevCum);
      S.track.curSec[2] = secDur;
      if (S.track.bestSec[2] <= 0.0f || secDur < S.track.bestSec[2] - 0.02f) {
        S.track.bestSec[2] = secDur;
        S.track.curSecState[2] = 2;
      } else if (secDur <= S.track.bestSec[2] + 0.25f) {
        S.track.curSecState[2] = 1;
      } else {
        S.track.curSecState[2] = 3;
      }
    }

    if (isBestRun) {
      S.track.bestLapSec = runTime;
      S.bestTimeSec[S.stageIdx] = runTime;
      appendTraceEndpoint(runDistM, runTime, S.speedKph);
      commitCurTraceAsReference(runDistM);
      if (isFirstBaseline) {
        seedBestSectorsFromRef(runTime);
      }
    }
  }

  void step(float dt, bool customGateHit = false) {
    const StageDef st = hudResolveStage(S);
    if (st.type != TYPE_TRACK)
      return;

    if (S.track.lapHoldSec > 0.0f) {
      S.track.lapHoldSec = max(0.0f, S.track.lapHoldSec - dt);
    }

    if (S.runState != STATE_RUNNING)
      return;

    // 1. Record current lap trace sample every ~5m into PSRAM
    if (curTrace_ && curCount_ < traceCap_ &&
        (S.distMeters - lastSampleDist_) >= 5.0f) {
      lastSampleDist_ = S.distMeters;
      curTrace_[curCount_++] = {S.distMeters, S.elapsedSec, S.speedKph};
    }

    // Dynamic circuit length: once Lap 1 baseline is committed, use its real
    // driven distance instead of the placeholder Free Stage length.
    const bool hasBaseline = (S.track.bestLapSec > 0.0f && refCount_ >= 2);
    float stageLenM =
        (refLapLenM_ > 1.0f) ? refLapLenM_ : (st.lengthKm * 1000.0f);

    // 2. Predictive lap delta against best reference trace in PSRAM
    if (hasBaseline && (S.gpsFixOk || S.demoSimOn)) {
      float refTime = interpolateRefTime(S.distMeters);
      S.deltaSec = S.elapsedSec - refTime;
      S.track.predLapSec = max(1.0f, S.track.bestLapSec + S.deltaSec);
    } else {
      S.deltaSec = 0.0f;
      S.track.predLapSec =
          (S.track.bestLapSec > 0.0f) ? S.track.bestLapSec : 0.0f;
    }

    // 3. Track Apex Vmin / Straight Vmax (zero-seeded; delta vs real ref trace)
    if (fabsf(S.latG) < 0.25f && S.longG <= 0.08f) {
      if (S.speedKph > S.track.vmaxKph)
        S.track.vmaxKph = S.speedKph;
    }
    if (fabsf(S.latG) >= 0.45f && S.speedKph > 1.0f) {
      S.track.inCorner = true;
      if (S.speedKph < S.track.cornerVminTemp) {
        S.track.cornerVminTemp = S.speedKph;
        cornerVminDist_ = S.distMeters;
      }
    } else if (S.track.inCorner && fabsf(S.latG) < 0.30f) {
      S.track.inCorner = false;
      if (S.track.cornerVminTemp < 260.0f && S.track.cornerVminTemp > 0.0f) {
        S.track.vminKph = roundf(S.track.cornerVminTemp);
        if (hasRealRef_ && refCount_ >= 2) {
          S.track.vminDelta =
              S.track.vminKph - interpolateRefSpeed(cornerVminDist_);
        } else {
          S.track.vminDelta = 0.0f;
        }
      }
      S.track.cornerVminTemp = 999.0f;
      cornerVminDist_ = 0.0f;
    }

    // 4. 12 Micro-Sectors & S1/S2/S3 Sector Timing (Purple = Best, Green =
    // Good, Amber = Slower) — gated on valid baseline so real Lap 1 never
    // scores against a placeholder 2km / 60s target.
    if (hasBaseline) {
      int micro = constrain(
          (int)((S.distMeters / max(1.0f, stageLenM)) * 12.0f), 0, 11);
      for (int m = 0; m <= micro; m++) {
        if (S.f1MicroSectors[m] == 0) {
          S.f1MicroSectors[m] =
              (S.deltaSec <= -1.0f) ? 2 : ((S.deltaSec <= 0.05f) ? 1 : 3);
        }
      }

      for (int i = 0; i < 2; i++) {
        float splitM = stageLenM * ((float)(i + 1) / 3.0f);
        if (S.distMeters >= splitM && S.track.lastCrossedIdx < i) {
          S.track.lastCrossedIdx = i;
          float prevCum = (i == 0) ? 0.0f : S.splitTimes[i - 1];
          if (prevCum <= 0.0f && i > 0)
            prevCum = S.track.bestLapSec * ((float)i / 3.0f);
          S.splitTimes[i] = S.elapsedSec;
          float secDur = max(0.5f, S.elapsedSec - prevCum);
          S.track.curSec[i] = secDur;

          if (S.track.bestSec[i] <= 0.0f ||
              secDur < S.track.bestSec[i] - 0.02f) {
            S.track.bestSec[i] = secDur;
            S.track.curSecState[i] = 2; // Purple
            showHudToast("PURPLE SECTOR!", COLOR_PURPLE, 1100);
          } else if (secDur <= S.track.bestSec[i] + 0.25f) {
            S.track.curSecState[i] = 1; // Green
          } else {
            S.track.curSecState[i] = 3; // Amber
          }
        }
      }
    }

    // 5. Auto-detect upcoming synthetic Braking Marker Zones (Demo Sim only:
    // every 180m F1 turn grid, heavy RED zones T1 & T3)
    if (S.demoSimOn) {
      static constexpr float F1_TURN_STEP_M = 180.0f;
      if (!S.track.brakeBoardActive) {
        for (int t = 0; t < 32; t++) {
          int modTurn = t % 6;
          if (modTurn != 0 && modTurn != 2)
            continue; // Only heavy RED braking zones (T1, T3)
          float brakeM = (float)t * F1_TURN_STEP_M + 160.0f;
          if (brakeM >= stageLenM - 80.0f)
            break;
          float dTo = brakeM - S.distMeters;
          if (dTo > 15.0f && dTo <= 155.0f && S.speedKph > 95.0f &&
              lastMarkerIdx_ != t) {
            S.track.brakeBoardActive = true;
            S.track.brakeTargetMeters = brakeM;
            S.track.brakeApexGear = (modTurn == 0) ? 2 : 1;
            strncpy(S.track.brakeTurnLabel,
                    (modTurn == 0) ? "T1 CHICANE" : "T3 HAIRPIN",
                    sizeof(S.track.brakeTurnLabel) - 1);
            S.track.brakeTurnLabel[sizeof(S.track.brakeTurnLabel) - 1] = '\0';
            lastMarkerIdx_ = t;
            break;
          }
        }
      } else {
        if (S.distMeters >= S.track.brakeTargetMeters) {
          S.track.brakeBoardActive = false;
        }
      }
    } else {
      S.track.brakeBoardActive = false;
    }

    // 6. Continuous Start/Finish Line Crossing (Lap clock NEVER halts!)
    const bool deferFreeGpsLap =
        (S.stageIdx == 0 && !S.demoSimOn && S.gpsFixOk &&
         ((!S.freeGateSeparated && S.customGateValid[0]) ||
          (S.freeGateSeparated && S.customFinValid[0])));
    if (customGateHit || (!deferFreeGpsLap && S.distMeters >= stageLenM)) {
      float vms = max(2.0f, S.speedKph / 3.6f);
      float overM = customGateHit ? 0.0f : max(0.0f, S.distMeters - stageLenM);
      float overS = min(dt, overM / vms);
      float lapTime = max(1.5f, S.elapsedSec - overS);
      float lapDistM =
          customGateHit ? max(1.0f, S.distMeters) : max(1.0f, stageLenM);

      const bool isFirstBaseline = (S.track.bestLapSec <= 0.0f);
      S.lastFinishSec = lapTime;
      S.lastFinishDelta =
          isFirstBaseline ? 0.0f : (lapTime - S.track.bestLapSec);
      S.track.lapHoldNo = S.lapNum;
      S.track.lapHoldSec = 4.2f;

      if (!isFirstBaseline && S.track.lastCrossedIdx < 2) {
        float prevCum = S.splitTimes[1];
        if (prevCum <= 0.0f)
          prevCum = S.track.bestLapSec * (2.0f / 3.0f);
        S.splitTimes[2] = lapTime;
        float secDur = max(0.5f, lapTime - prevCum);
        S.track.curSec[2] = secDur;
        if (S.track.bestSec[2] <= 0.0f ||
            secDur < S.track.bestSec[2] - 0.02f) {
          S.track.bestSec[2] = secDur;
          S.track.curSecState[2] = 2; // Purple
        } else if (secDur <= S.track.bestSec[2] + 0.25f) {
          S.track.curSecState[2] = 1; // Green
        } else {
          S.track.curSecState[2] = 3; // Amber
        }
      }

      bool isBestLap = isFirstBaseline || (lapTime < S.track.bestLapSec);
      if (isBestLap) {
        S.track.bestLapSec = lapTime;
        S.bestTimeSec[S.stageIdx] = lapTime;
        S.track.lapHoldKind = 2; // Purple new best lap!
        appendTraceEndpoint(lapDistM, lapTime, S.speedKph);
        commitCurTraceAsReference(lapDistM);
        if (isFirstBaseline) {
          seedBestSectorsFromRef(lapTime);
        }
        AudioEngine::instance().enqueueTone(1950, 120, 0.45f, 2, 60, false);
      } else if (S.lastFinishDelta <= 0.35f) {
        S.track.lapHoldKind = 1; // Green
        AudioEngine::instance().enqueueTone(1500, 90, 0.35f, 1, 0, false);
      } else {
        S.track.lapHoldKind = 3; // Red/Slower
      }
      hudNotifyCamEvent(isBestLap ? CAM_EVT_BEST_LAP : CAM_EVT_LAP_SPLIT);

      // Seamlessly roll into next lap carrying exact overflow distance & time!
      S.lapNum++;
      S.distMeters = overM;
      S.elapsedSec = overS;
      S.deltaSec = 0.0f;
      for (int i = 0; i < 5; i++)
        S.splitTimes[i] = 0.0f;
      resetLapRun();
    }
  }

  static void renderBrakeMarkerPopup(LGFX_Sprite &c, const HUDState &st = S) {
    if (!st.demoSimOn || !st.track.brakeBoardActive || st.activeView != 1)
      return;
    float distLeft = st.track.brakeTargetMeters - st.distMeters;
    if (distLeft <= 0.0f || distLeft > 160.0f)
      return;

    const char *boardTag =
        (distLeft > 105.0f)
            ? "150m BOARD"
            : ((distLeft > 55.0f) ? "100m BOARD" : "50m BRAKE!");
    uint16_t accent = (distLeft <= 60.0f) ? COLOR_RED : COLOR_AMBER;

    c.fillRoundRect(40, 86, 520, 270, 12, COLOR_BG);
    c.drawRoundRect(40, 86, 520, 270, 12, accent);
    c.fillRect(42, 88, 516, 46, accent);
    hudDrawAaText(c, FONT_UI_XL, st.track.brakeTurnLabel, 56, 95, COLOR_BG, accent, 0);
    hudDrawAaText(c, FONT_UI_XL, boardTag, 542, 95, COLOR_BG, accent, 2);

    char mBuf[16], gBuf[20];
    snprintf(mBuf, sizeof(mBuf), "%dm", (int)roundf(distLeft));
    snprintf(gBuf, sizeof(gBuf), "APEX G%u", st.track.brakeApexGear);

    hudDrawAaText(c, FONT_NUM_LG, mBuf, 68, 162, accent, COLOR_BG, 0);
    hudDrawAaText(c, FONT_UI_XL, gBuf, 536, 186, COLOR_WHITE, COLOR_BG, 2);

    int barW = constrain((int)((distLeft / 155.0f) * 488.0f), 8, 488);
    c.fillRect(56, 298, 488, 22, COLOR_DARK_GRAY);
    c.fillRect(56, 298, barW, 22, accent);
  }

private:
  TrackProEngine() = default;
  static constexpr size_t MAX_TRACE_PTS = 2048;

  RefTracePt *refTrace_ = nullptr;
  RefTracePt *curTrace_ = nullptr;
  size_t traceCap_ = 0;
  size_t refCount_ = 0;
  size_t curCount_ = 0;
  float lastSampleDist_ = -10.0f;
  int8_t lastMarkerIdx_ = -1;
  float refLapLenM_ = 0.0f;
  bool hasRealRef_ = false;
  float cornerVminDist_ = 0.0f;

  void seedSyntheticReference(const StageDef &st) {
    if (!refTrace_ || traceCap_ < 2)
      return;
    refCount_ = min((size_t)200, traceCap_);
    float lenM = st.lengthKm * 1000.0f;
    float tBest = (S.track.bestLapSec > 0.0f) ? S.track.bestLapSec : st.targetSec;
    for (size_t i = 0; i < refCount_; i++) {
      float f = (float)i / (float)(refCount_ - 1);
      refTrace_[i] = {f * lenM, f * tBest, 110.0f};
    }
  }

  void appendTraceEndpoint(float distM, float timeSec, float speedKph) {
    if (!curTrace_ || traceCap_ == 0)
      return;
    if (curCount_ > traceCap_) {
      curCount_ = traceCap_;
    }
    if (curCount_ == 0) {
      curTrace_[curCount_++] = {0.0f, 0.0f, speedKph};
    }
    if (distM > curTrace_[curCount_ - 1].distM + 0.1f) {
      if (curCount_ < traceCap_) {
        curTrace_[curCount_++] = {distM, timeSec, speedKph};
      } else {
        curTrace_[traceCap_ - 1] = {distM, timeSec, speedKph};
      }
    } else {
      curTrace_[curCount_ - 1] = {distM, timeSec, speedKph};
    }
  }

  void commitCurTraceAsReference(float lapDistM) {
    if (lapDistM > 1.0f) {
      refLapLenM_ = lapDistM;
    }
    if (!refTrace_ || !curTrace_ || traceCap_ == 0 || curCount_ < 2)
      return;
    size_t copyCount = min(curCount_, traceCap_);
    memcpy(refTrace_, curTrace_, copyCount * sizeof(RefTracePt));
    refCount_ = copyCount;
    hasRealRef_ = true;
  }

  void seedBestSectorsFromRef(float lapTime) {
    if (refCount_ >= 2 && refLapLenM_ > 1.0f) {
      float t1 = interpolateRefTime(refLapLenM_ * (1.0f / 3.0f));
      float t2 = interpolateRefTime(refLapLenM_ * (2.0f / 3.0f));
      S.track.bestSec[0] = max(0.5f, t1);
      S.track.bestSec[1] = max(0.5f, t2 - t1);
      S.track.bestSec[2] = max(0.5f, lapTime - t2);
    } else {
      for (int i = 0; i < 3; i++) {
        S.track.bestSec[i] = max(0.5f, lapTime / 3.0f);
      }
    }
  }

  float interpolateRefTime(float distM) const {
    if (!refTrace_ || refCount_ < 2)
      return 0.0f;
    if (distM <= refTrace_[0].distM)
      return refTrace_[0].timeSec;
    if (distM >= refTrace_[refCount_ - 1].distM)
      return refTrace_[refCount_ - 1].timeSec;
    size_t lo = 0, hi = refCount_ - 1;
    while (lo + 1 < hi) {
      size_t mid = (lo + hi) >> 1;
      if (refTrace_[mid].distM <= distM)
        lo = mid;
      else
        hi = mid;
    }
    float dSpan = max(0.01f, refTrace_[hi].distM - refTrace_[lo].distM);
    float frac = (distM - refTrace_[lo].distM) / dSpan;
    return refTrace_[lo].timeSec +
           frac * (refTrace_[hi].timeSec - refTrace_[lo].timeSec);
  }

  float interpolateRefSpeed(float distM) const {
    if (!refTrace_ || refCount_ < 2)
      return 0.0f;
    if (distM <= refTrace_[0].distM)
      return refTrace_[0].speedKph;
    if (distM >= refTrace_[refCount_ - 1].distM)
      return refTrace_[refCount_ - 1].speedKph;
    size_t lo = 0, hi = refCount_ - 1;
    while (lo + 1 < hi) {
      size_t mid = (lo + hi) >> 1;
      if (refTrace_[mid].distM <= distM)
        lo = mid;
      else
        hi = mid;
    }
    float dSpan = max(0.01f, refTrace_[hi].distM - refTrace_[lo].distM);
    float frac = (distM - refTrace_[lo].distM) / dSpan;
    return refTrace_[lo].speedKph +
           frac * (refTrace_[hi].speedKph - refTrace_[lo].speedKph);
  }
};
