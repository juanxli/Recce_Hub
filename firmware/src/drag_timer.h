#pragma once

// clang-format off
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <esp_timer.h>
#include <math.h>
#include <atomic>
#include "hud_types.h"
#include "hud_logic_pure.h"
#include "hud_i18n.h"
#include "hud_fonts.h"
#include "audio_engine.h"
#include "track_session.h"
// clang-format on

#ifndef HUD_SEVERE_ALERT_DECLARED
#define HUD_SEVERE_ALERT_DECLARED
enum HudSevereIcon : uint8_t {
  SEVERE_ICON_WARN = 0,
  SEVERE_ICON_TRACK = 1,
  SEVERE_ICON_GNSS = 2,
  SEVERE_ICON_FLASH = 3,
  SEVERE_ICON_BATT = 4
};
void showHudSevereAlert(const char *title, const char *subtitle,
                        uint16_t accentCol, uint32_t durMs = 2000UL,
                        uint8_t iconKind = SEVERE_ICON_WARN);
void dismissHudSevereAlert();
#endif

#ifndef HUD_REF_TRACE_PT_DEFINED
#define HUD_REF_TRACE_PT_DEFINED
struct RefTracePt {
  float distM;
  float timeSec;
  float speedKph;
  double lat;
  double lon;
};
#endif

class DragTimer {
public:
  static DragTimer &instance() {
    static DragTimer dt;
    return dt;
  }

  void reset() {
    DragTreeType savedTree = S.drag.treeType;
    bool savedRollout = S.drag.rollout1FtOn;
    S.drag = DragMetrics();
    S.drag.treeType = savedTree;
    S.drag.rollout1FtOn = savedRollout;
    S.timeslipOpen = false;
    for (int i = 0; i < 5; i++)
      S.splitTimes[i] = 0.0f;
    S.deltaSec = 0.0f;
    S.topSpeedKph = 0.0f;
    prevDistM_ = 0.0f;
    prevElapsed_ = 0.0f;
    prevSpeedKph_ = 0.0f;
    greenUs_ = 0;
    launchCaptured_ = false;
    gnssDropout_ = false;
    gnssLostSec_ = 0.0f;
    clearRedFoulFlash();
    portENTER_CRITICAL(&hudFastMux());
    S.pendingSyncTag[0] = '\0';
    S.imuLaunchUs = 0;
    portEXIT_CRITICAL(&hudFastMux());
    S.runStartUs = 0;
  }

  bool isLaunchCaptured() const { return launchCaptured_; }

  void triggerRedFoulFlash(uint32_t nowMs, uint32_t durMs = 1200UL) {
    redFoulExpireMs_.store(nowMs + durMs, std::memory_order_release);
    redFoulFlash_.store(true, std::memory_order_release);
  }

  void clearRedFoulFlash() {
    redFoulFlash_.store(false, std::memory_order_release);
    redFoulExpireMs_.store(0, std::memory_order_release);
  }

  bool isRedFoulFlashActive(uint32_t nowMs) const {
    if (!redFoulFlash_.load(std::memory_order_acquire))
      return false;
    const uint32_t expMs = redFoulExpireMs_.load(std::memory_order_acquire);
    return (int32_t)(expMs - nowMs) > 0;
  }

  void tickRedFoulFlash(uint32_t nowMs) {
    if (redFoulFlash_.load(std::memory_order_acquire)) {
      const uint32_t expMs = redFoulExpireMs_.load(std::memory_order_acquire);
      if ((int32_t)(nowMs - expMs) >= 0) {
        redFoulFlash_.store(false, std::memory_order_release);
      }
    }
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
    S.runStartUs = 0;
    if (S.demoSimOn) {
      S.speedKph = 0.0f;
      S.gear = 1;
      S.rpm = 4500;
      S.boostBar = 1.25f;
    }
    AudioEngine::instance().enqueueTone(950, 50, 0.30f, 1, 0, false);
    showHudToast(S.uiLang == LANG_ES ? "EN POSICIÓN · TOCA O BTN 2"
                                     : "STAGED · TAP OR BTN 2 TO START",
                 COLOR_CYAN, 1300);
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
    showHudToast(S.drag.treeType == TREE_PRO
                     ? (S.uiLang == LANG_ES ? "ÁRBOL PRO (0.4s) ¡YA!"
                                            : "PRO TREE (0.4s) DROPPING!")
                     : (S.uiLang == LANG_ES ? "ÁRBOL SPT (0.5s) ¡YA!"
                                            : "SPORTSMAN (0.5s) DROPPING!"),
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
    S.runStartUs = esp_timer_get_time();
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
      triggerRedFoulFlash(millis(), 1200UL);
      AudioEngine::instance().triggerUrgentFalseStart();
      showHudToast(S.uiLang == LANG_ES ? "SALIDA NULA (ROJA)"
                                       : "RED LIGHT FOUL",
                   COLOR_RED, 1800);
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
      showHudToast(S.uiLang == LANG_ES ? "¡VERDE! ¡SAL!" : "GREEN! LAUNCH!",
                   COLOR_EMERALD, 1100);
      hudNotifyCamEvent(CAM_EVT_LAUNCH);
    }

    if (S.demoSimOn) {
      S.longG = -1.18f;
      S.gear = 1;
    }
    hudSetSyncTag("DRAG_LAUNCH");
    hudStartTelemetryLog();
  }

  void launchFromAutoArm() {
    int64_t imuLaunchUs = 0;
    portENTER_CRITICAL(&hudFastMux());
    imuLaunchUs = S.imuLaunchUs;
    portEXIT_CRITICAL(&hudFastMux());
    const int64_t nowUs = esp_timer_get_time();
    const float leadSec =
        (!S.demoSimOn) ? hud_pure::estimateImuLaunchLeadSec(imuLaunchUs, nowUs)
                       : 0.0f;

    reset();
    S.runState = STATE_RUNNING;
    S.drag.stage = DRAG_RUNNING;
    S.drag.greenLit = true;
    S.drag.hasReaction = false;
    S.drag.reactionTime = 0.0f;
    S.drag.autoArmed = false;
    S.drag.stillSec = 0.0f;
    S.drag.startAltM = S.gpsAltM;
    S.drag.launchImuOffsetSec = leadSec;
    S.elapsedSec = leadSec;
    S.runStartUs = nowUs - (int64_t)llround((double)leadSec * 1000000.0);
    S.distMeters = 0.0f;
    prevDistM_ = 0.0f;
    prevElapsed_ = leadSec;
    prevSpeedKph_ = 0.0f;
    launchCaptured_ = true;
    S.drag.runUsedLiveGnss = S.gpsFixOk;
    S.greenGoFlash = true;
    S.greenGoExpireMs = millis() + 900;
    AudioEngine::instance().enqueueCue(CUE_GO, false);
    showHudToast(S.uiLang == LANG_ES ? "¡SALIDA AUTO!" : "AUTO LAUNCH!",
                 COLOR_EMERALD, 1100);
    hudNotifyCamEvent(CAM_EVT_LAUNCH);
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
    const float launchG =
        (float)constrain((int)g_granularCfg.dragLaunchGHund, 10, 35) * 0.01f;
    if (!S.drag.greenLit && !S.demoSimOn && S.speedKph > 2.5f &&
        (S.speedKph > 3.5f || S.longG < -(launchG + 0.05f)) &&
        S.wrcCountdownSec > 0.04f) {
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
    bool realMove =
        (!S.demoSimOn && (S.speedKph >= 2.5f || S.longG <= -launchG));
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
        S.runStartUs = esp_timer_get_time();
        launchCaptured_ = true;
      } else if (realMove) {
        int64_t imuLaunchUs = 0;
        portENTER_CRITICAL(&hudFastMux());
        imuLaunchUs = S.imuLaunchUs;
        portEXIT_CRITICAL(&hudFastMux());
        const int64_t nowUs = esp_timer_get_time();
        const int64_t launchUs = (imuLaunchUs > 0 && imuLaunchUs <= nowUs &&
                                  (greenUs_ == 0 || imuLaunchUs >= greenUs_))
                                     ? imuLaunchUs
                                     : nowUs;
        if (greenUs_ > 0) {
          S.drag.hasReaction = true;
          S.drag.reactionTime =
              max(0.001f, (float)(launchUs - greenUs_) / 1000000.0f);
        } else {
          S.drag.hasReaction = false;
          S.drag.reactionTime = 0.0f;
        }
        const float leadSec =
            hud_pure::estimateImuLaunchLeadSec(imuLaunchUs, nowUs);
        S.drag.launchImuOffsetSec = leadSec;
        S.elapsedSec = leadSec;
        S.runStartUs = nowUs - (int64_t)llround((double)leadSec * 1000000.0);
        S.drag.runUsedLiveGnss = S.gpsFixOk;
        launchCaptured_ = true;
      } else {
        S.drag.hasReaction = false;
        S.drag.reactionTime = 0.0f;
        S.runStartUs = 0;
        launchCaptured_ = false;
#if !HUD_TESTING_DISABLE_ERRORS
        if (!S.gpsFixOk && !S.obdOk) {
          showHudToast(S.uiLang == LANG_ES ? "SIN TELEM. GPS/OBD"
                                           : "NO GPS/OBD TELEM",
                       hudCol(COLOR_AMBER), 1400);
        }
#endif
      }
    }
  }

  void stepRunning(float dt, bool velFusionInit = false) {
    const float safeDt = (isfinite(dt) && dt > 0.0f) ? min(dt, 0.25f) : 0.0f;
    const float trapSpdKph = (!S.demoSimOn && S.gpsFixOk && velFusionInit)
                                 ? S.fusedSpeedKph
                                 : S.speedKph;
    const StageDef st = hudResolveStage(S);
    float targetDistM = st.lengthKm * 1000.0f;

    const float launchG =
        (float)constrain((int)g_granularCfg.dragLaunchGHund, 10, 35) * 0.01f;
    if (!launchCaptured_ && (trapSpdKph >= 2.5f || S.longG <= -launchG)) {
      int64_t imuLaunchUs = 0;
      portENTER_CRITICAL(&hudFastMux());
      imuLaunchUs = S.imuLaunchUs;
      portEXIT_CRITICAL(&hudFastMux());
      const int64_t nowUs = esp_timer_get_time();
      const int64_t launchUs = (imuLaunchUs > 0 && imuLaunchUs <= nowUs &&
                                (greenUs_ == 0 || imuLaunchUs >= greenUs_))
                                   ? imuLaunchUs
                                   : nowUs;
      launchCaptured_ = true;
      if (greenUs_ > 0) {
        S.drag.hasReaction = true;
        S.drag.reactionTime =
            max(0.001f, (float)(launchUs - greenUs_) / 1000000.0f);
      } else {
        S.drag.hasReaction = false;
        S.drag.reactionTime = 0.0f;
      }
      const float leadSec =
          (!S.demoSimOn)
              ? hud_pure::estimateImuLaunchLeadSec(imuLaunchUs, nowUs)
              : 0.0f;
      S.drag.startAltM = S.gpsAltM;
      S.drag.launchImuOffsetSec = leadSec;
      S.elapsedSec = leadSec;
      S.runStartUs = nowUs - (int64_t)llround((double)leadSec * 1000000.0);
      S.drag.runUsedLiveGnss = (!S.demoSimOn && S.gpsFixOk);
    }
    if (!launchCaptured_) {
      S.elapsedSec = 0.0f;
      S.runStartUs = 0;
      S.distMeters = 0.0f;
      prevDistM_ = 0.0f;
      prevElapsed_ = 0.0f;
      prevSpeedKph_ = 0.0f;
      return;
    }
    if (!S.demoSimOn) {
      if (S.gpsFixOk) {
        S.drag.runUsedLiveGnss = true;
        gnssLostSec_ = 0.0f;
      } else {
        gnssDropout_ = true;
        if (S.drag.runUsedLiveGnss || !S.obdOk) {
          gnssLostSec_ += safeDt;
        }
      }
    }
    if ((!S.demoSimOn && gnssLostSec_ > 3.0f) || S.elapsedSec > 60.0f) {
      const bool gpsAbort = (!S.demoSimOn && gnssLostSec_ > 3.0f);
      const char *abortMsg =
          gpsAbort ? (S.uiLang == LANG_ES ? "DRAG ABORTADO · SIN GPS"
                                          : "DRAG ABORTED · GPS LOST")
                   : (S.uiLang == LANG_ES ? "DRAG ABORTADO · >60s"
                                          : "DRAG ABORTED · >60s");
      stopActiveStageRunLocked(abortMsg, true);
      return;
    }

    auto interpTimeAtDist = [&](float d) -> float {
      return hud_pure::interpLinearClamped(prevElapsed_, S.elapsedSec,
                                           prevDistM_, S.distMeters, d, 0.001f);
    };

    auto interpSpeedAtDist = [&](float d) -> float {
      return hud_pure::interpLinearClamped(prevSpeedKph_, trapSpdKph,
                                           prevDistM_, S.distMeters, d, 0.001f);
    };

    auto interpTimeAtSpeed = [&](float targetKph) -> float {
      return hud_pure::interpLinearClamped(prevElapsed_, S.elapsedSec,
                                           prevSpeedKph_, trapSpdKph, targetKph,
                                           0.01f);
    };

    if (!S.drag.rolloutCaptured && S.distMeters >= 0.3048f) {
      S.drag.rolloutSec = interpTimeAtDist(0.3048f);
      S.drag.rolloutCaptured = true;
    }
    const bool use1Ft = S.drag.rollout1FtOn;
    const float rollSec = S.drag.rolloutSec;

    if (S.drag.t0_60kph <= 0.0f && trapSpdKph >= 60.0f) {
      S.drag.t0_60kph = hud_pure::applyOneFootRollout(interpTimeAtSpeed(60.0f),
                                                      rollSec, use1Ft);
    }
    if (S.drag.t0_60mph <= 0.0f && trapSpdKph >= 96.56064f) {
      S.drag.t0_60mph = hud_pure::applyOneFootRollout(
          interpTimeAtSpeed(96.56064f), rollSec, use1Ft);
    }
    if (S.drag.t0_100kph <= 0.0f && trapSpdKph >= 100.0f) {
      float raw100 = interpTimeAtSpeed(100.0f);
      S.drag.t100StartSec = raw100;
      S.drag.t0_100kph = hud_pure::applyOneFootRollout(raw100, rollSec, use1Ft);
    }
    if (S.drag.t100_200kph <= 0.0f && S.drag.t100StartSec > 0.0f &&
        trapSpdKph >= 200.0f) {
      float t200 = interpTimeAtSpeed(200.0f);
      S.drag.t100_200kph = max(0.1f, t200 - S.drag.t100StartSec);
    }

    if (S.drag.t60ft <= 0.0f && S.distMeters >= 18.288f) {
      S.drag.t60ft = hud_pure::applyOneFootRollout(interpTimeAtDist(18.288f),
                                                   rollSec, use1Ft);
    }
    if (S.drag.t330ft <= 0.0f && S.distMeters >= 100.584f) {
      S.drag.t330ft = hud_pure::applyOneFootRollout(interpTimeAtDist(100.584f),
                                                    rollSec, use1Ft);
    }
    if (S.drag.t1_8th <= 0.0f && S.distMeters >= 201.168f) {
      S.drag.t1_8th = hud_pure::applyOneFootRollout(interpTimeAtDist(201.168f),
                                                    rollSec, use1Ft);
      S.drag.v1_8thKph = interpSpeedAtDist(201.168f);
    }
    if (S.drag.t1000ft <= 0.0f && S.distMeters >= 304.800f) {
      S.drag.t1000ft = hud_pure::applyOneFootRollout(interpTimeAtDist(304.800f),
                                                     rollSec, use1Ft);
    }

    // Align S.splitTimes[0..splitCount-1] 1:1 with st.splitsKm[]
    // (1/4mi: 60ft, 330ft, 1/8mi, 1000ft, 1/4mi; 1/2mi: 1/8mi, 1/4mi, 1/2mi)
    const uint8_t maxSplits = min((uint8_t)5, st.splitCount);
    for (uint8_t i = 0; i + 1 < maxSplits; i++) {
      float splitM = st.splitsKm[i] * 1000.0f;
      if (splitM > 0.0f && S.splitTimes[i] <= 0.0f && S.distMeters >= splitM) {
        S.splitTimes[i] = hud_pure::applyOneFootRollout(
            interpTimeAtDist(splitM), rollSec, use1Ft);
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
      const float rawFinishSec =
          gpsFinishHit ? S.elapsedSec : interpTimeAtDist(finDistM);
      S.drag.tQuarter =
          hud_pure::applyOneFootRollout(rawFinishSec, rollSec, use1Ft);
      S.drag.trapKph = gpsFinishHit ? trapSpdKph : interpSpeedAtDist(finDistM);
      if (maxSplits > 0) {
        S.splitTimes[maxSplits - 1] = S.drag.tQuarter;
      }
      S.elapsedSec = S.drag.tQuarter;
      S.distMeters = finDistM;
      if (!S.demoSimOn) {
        const bool slopeOk = hud_pure::evalDragSlopeValidity(
            S.drag.startAltM, S.gpsAltM, finDistM,
            (S.drag.runUsedLiveGnss || S.gpsFixOk) && !gnssDropout_,
            S.drag.falseStart, S.gnssRaw.vAccM, S.drag.slopePct,
            S.drag.elevDeltaM);
        S.drag.slopeValid = slopeOk && !gnssDropout_;
      } else {
        S.drag.slopePct = -0.15f;
        S.drag.elevDeltaM = -0.0015f * finDistM;
        S.drag.slopeValid = false;
      }
      S.drag.stage = DRAG_FINISHED;
      S.runState = STATE_FINISHED;
      S.lastFinishSec = S.drag.tQuarter;
      S.lastFinishDelta = S.drag.tQuarter - st.targetSec;
      const uint8_t stIdx = (S.stageIdx < STAGE_COUNT) ? S.stageIdx : 0;
      if (!S.drag.falseStart && (S.bestTimeSec[stIdx] <= 0.0f ||
                                 S.drag.tQuarter < S.bestTimeSec[stIdx])) {
        S.bestTimeSec[stIdx] = S.drag.tQuarter;
      }
      S.timeslipOpen = true;
      AudioEngine::instance().enqueueCue(CUE_FINISH, false);
      hudNotifyCamEvent(CAM_EVT_FINISH);
      hudStopTelemetryLog();
      {
        CompletedStageSummary stg = {};
        uint8_t dIdx = S.activeDriverIdx % MAX_DRIVER_PROFILES;
        const char *stgLabel = (S.stageIdx == 0 && S.activeTrackName[0] &&
                                strcmp(S.activeTrackName, "FREE TRACK") != 0)
                                   ? S.activeTrackName
                                   : st.name;
        snprintf(stg.stageName, sizeof(stg.stageName), "%s",
                 stgLabel ? stgLabel : "DRAG STRIP");
        snprintf(stg.mode, sizeof(stg.mode), "%s", "DRAG");
        snprintf(stg.driverName, sizeof(stg.driverName), "%s",
                 S.drivers[dIdx].name);
        snprintf(stg.driverTag, sizeof(stg.driverTag), "%s",
                 S.drivers[dIdx].tag);
        if (S.utcValid && S.utcYear >= 2020) {
          snprintf(stg.dateStr, sizeof(stg.dateStr), "%04u-%02u-%02u",
                   (unsigned)(S.utcYear % 10000U),
                   (unsigned)(S.utcMonth % 100U), (unsigned)(S.utcDay % 100U));
          snprintf(stg.timestamp, sizeof(stg.timestamp),
                   "%04u-%02u-%02uT%02u:%02u:%02uZ",
                   (unsigned)(S.utcYear % 10000U),
                   (unsigned)(S.utcMonth % 100U), (unsigned)(S.utcDay % 100U),
                   (unsigned)(S.utcHour % 100U), (unsigned)(S.utcMin % 100U),
                   (unsigned)(S.utcSec % 100U));
        } else {
          snprintf(stg.dateStr, sizeof(stg.dateStr), "1970-01-01");
          snprintf(stg.timestamp, sizeof(stg.timestamp), "BOOT+%lus",
                   (unsigned long)(millis() / 1000UL));
        }
        stg.lengthKm = max(0.01f, finDistM / 1000.0f);
        stg.runSec = S.drag.tQuarter;
        stg.targetSec = st.targetSec;
        stg.deltaSec = S.lastFinishDelta;
        for (int k = 0; k < 4; k++)
          stg.splits[k] = S.splitTimes[k];
        stg.avgSpeedKph = (S.drag.tQuarter > 0.1f)
                              ? ((finDistM / S.drag.tQuarter) * 3.6f)
                              : S.avgSpeedKph;
        stg.topSpeedKph = max(S.topSpeedKph, S.drag.trapKph);
        stg.maxLatG = S.peakLatMaxG;
        stg.maxLonG = max(max(S.peakAccelG, S.peakBrakeG), S.drag.peakLaunchG);
        stg.hdop = S.hdop;
        TrackSessionManager::instance().enqueueCompletedStage(stg);
      }
    }

    prevDistM_ = S.distMeters;
    prevElapsed_ = S.elapsedSec;
    prevSpeedKph_ = trapSpdKph;
  }

  static void renderTreeOverlay(LGFX_Sprite &c, const HUDState &st = S) {
    const UiLang lang = st.uiLang;
    const bool isEs = (lang == LANG_ES);
    auto nc = [&](uint16_t col) -> uint16_t {
      return hudCol(col, st.nightStageOn);
    };
    c.fillScreen(COLOR_BG);
    c.fillRect(0, 0, SCREEN_WIDTH, 44, nc(COLOR_AMBER));
    const char *treeHdr =
        (st.drag.treeType == TREE_PRO)
            ? (isEs ? "ÁRBOL PRO NHRA (0.400s)" : "NHRA PRO TREE (0.400s)")
            : (isEs ? "ÁRBOL SPT NHRA (0.500s)"
                    : "NHRA SPORTSMAN TREE (0.500s)");
    hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, treeHdr, 340), treeHdr, 14, 13,
                  COLOR_BG, nc(COLOR_AMBER), 0);
    hudDrawAaText(c, FONT_UI_MD, hudResolveStage(st).name, SCREEN_WIDTH - 14,
                  13, COLOR_BG, nc(COLOR_AMBER), 2);

    // Left telemetry & button legend (x=14..186)
    char buf[24];
    hudDrawAaText(c, FONT_UI_MD, isEs ? "RPM SALIDA" : "2-STEP RPM", 16, 62,
                  nc(COLOR_AMBER), COLOR_BG, 0);
    snprintf(buf, sizeof(buf), "%u", st.rpm);
    hudDrawAaText(c, FONT_NUM_SM, buf, 16, 88, nc(COLOR_WHITE), COLOR_BG, 0);

    hudDrawAaText(c, FONT_UI_MD, isEs ? "PRESIÓN BAR" : "BOOST BAR", 16, 152,
                  nc(COLOR_CYAN), COLOR_BG, 0);
    snprintf(buf, sizeof(buf), "+%.2f", st.boostBar);
    hudDrawAaText(c, FONT_NUM_SM, buf, 16, 178, nc(COLOR_WHITE), COLOR_BG, 0);

    const char *b2Txt =
        st.drag.treeHoldWaiting
            ? (isEs ? "BTN2: INICIAR" : "BTN2: START")
            : (st.drag.greenLit ? (isEs ? "BTN2: ¡YA!" : "BTN2: GO!")
                                : (isEs ? "BTN2: NULA" : "BTN2: FOUL"));
    hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, b2Txt, 170), b2Txt, 16, 250,
                  st.drag.treeHoldWaiting ? nc(COLOR_EMERALD) : nc(COLOR_CYAN),
                  COLOR_BG, 0);
    hudDrawAaText(c, FONT_UI_MD, isEs ? "BTN3: ABORTAR" : "BTN3: ABORT", 16,
                  282, nc(COLOR_GRAY), COLOR_BG, 0);

    // Center vertical Christmas Tree gantry (cx=266, x=194..338)
    const int cx = 266;
    c.fillRoundRect(194, 54, 144, 340, 12, COLOR_PANEL);
    c.drawRoundRect(194, 54, 144, 340, 12, COLOR_BORDER);

    // Pre-Stage & Stage cyan bulbs
    c.fillSmoothCircle(cx - 32, 82, 15,
                       st.drag.preStageLit ? nc(COLOR_CYAN) : COLOR_DARK_GRAY);
    c.fillSmoothCircle(cx + 32, 82, 15,
                       st.drag.stageLit ? nc(COLOR_CYAN) : COLOR_DARK_GRAY);
    hudDrawAaText(c, FONT_UI_SM, isEs ? "PREV" : "PRE", cx - 32, 104,
                  nc(COLOR_GRAY), COLOR_PANEL, 1);
    hudDrawAaText(c, FONT_UI_SM, isEs ? "LISTO" : "STAGE", cx + 32, 104,
                  nc(COLOR_GRAY), COLOR_PANEL, 1);

    // 3 Amber bulbs
    for (int i = 0; i < 3; i++) {
      int by = 148 + i * 52;
      uint16_t bCol = st.drag.amberLit[i] ? nc(COLOR_YELLOW) : COLOR_DARK_GRAY;
      c.fillSmoothCircle(cx, by, 20, bCol);
      c.drawCircle(cx, by, 21, COLOR_BORDER);
    }

    // Bottom Green vs Foul Red bulbs
    c.fillSmoothCircle(cx - 32, 326, 21,
                       st.drag.greenLit ? nc(COLOR_EMERALD) : COLOR_DARK_GRAY);
    c.drawCircle(cx - 32, 326, 22,
                 st.drag.greenLit ? nc(COLOR_WHITE) : COLOR_BORDER);
    c.fillSmoothCircle(cx + 32, 326, 21,
                       st.drag.redLit ? nc(COLOR_RED) : COLOR_DARK_GRAY);
    c.drawCircle(cx + 32, 326, 22,
                 st.drag.redLit ? nc(COLOR_WHITE) : COLOR_BORDER);
    hudDrawAaText(c, FONT_UI_SM, isEs ? "VERDE" : "GREEN", cx - 32, 356,
                  nc(COLOR_GRAY), COLOR_PANEL, 1);
    hudDrawAaText(c, FONT_UI_SM, hudTr(STR_FOUL, lang), cx + 32, 356,
                  nc(COLOR_GRAY), COLOR_PANEL, 1);

    // Right touchscreen controls column (x=348..586, w=238)
    // 1. Tree Light Mode Segmented Selector (Sportsman 0.5s vs Pro 0.4s)
    c.fillRoundRect(348, 54, 238, 98, 8, COLOR_PANEL);
    c.drawRoundRect(348, 54, 238, 98, 8,
                    st.drag.treeHoldWaiting ? nc(COLOR_CYAN) : COLOR_BORDER);
    hudDrawAaText(c, FONT_UI_MD, hudTr(STR_DT_MODE_HDR, lang), 358, 60,
                  nc(COLOR_GRAY), COLOR_PANEL, 0);

    const bool isPro = (st.drag.treeType == TREE_PRO);
    c.fillRoundRect(356, 86, 108, 42, 6, !isPro ? nc(COLOR_CYAN) : COLOR_BG);
    c.drawRoundRect(356, 86, 108, 42, 6,
                    !isPro ? nc(COLOR_WHITE) : COLOR_BORDER);
    hudDrawAaText(c, FONT_UI_MD, "SPT 0.5s", 410, 98,
                  !isPro ? COLOR_BG : nc(COLOR_GRAY),
                  !isPro ? nc(COLOR_CYAN) : COLOR_BG, 1);

    c.fillRoundRect(470, 86, 108, 42, 6, isPro ? nc(COLOR_YELLOW) : COLOR_BG);
    c.drawRoundRect(470, 86, 108, 42, 6,
                    isPro ? nc(COLOR_WHITE) : COLOR_BORDER);
    hudDrawAaText(c, FONT_UI_MD, "PRO 0.4s", 524, 98,
                  isPro ? COLOR_BG : nc(COLOR_GRAY),
                  isPro ? nc(COLOR_YELLOW) : COLOR_BG, 1);

    const char *modeHint =
        st.drag.treeHoldWaiting
            ? (isEs ? "TOCA SPT O PRO PARA CAMBIAR"
                    : "TAP SPT OR PRO TO SWITCH")
            : (isEs ? "BLOQUEADO EN SECUENCIA" : "MODE LOCKED DURING SEQ");
    hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, modeHint, 226), modeHint, 467,
                  134,
                  st.drag.treeHoldWaiting ? nc(COLOR_CYAN) : nc(COLOR_GRAY),
                  COLOR_PANEL, 1);

    // 2. Primary Action Touch Button (Start Lights -> Hold/Launch)
    if (st.drag.treeHoldWaiting) {
      const char *t1 = hudTr(STR_DT_START_LIGHTS, lang);
      const char *t2 = hudTr(STR_DT_TAP_B2, lang);
      c.fillRoundRect(348, 160, 238, 100, 10, nc(COLOR_EMERALD));
      c.drawRoundRect(348, 160, 238, 100, 10, nc(COLOR_WHITE));
      hudDrawAaText(c, hudPickFitFont(FONT_UI_XL, t1, 224), t1, 467, 178,
                    COLOR_BG, nc(COLOR_EMERALD), 1);
      hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, t2, 224), t2, 467, 224,
                    COLOR_BG, nc(COLOR_EMERALD), 1);
    } else if (st.drag.greenLit) {
      const char *t1 = hudTr(STR_DT_GREEN_GO, lang);
      const char *t2 = hudTr(STR_DT_LAUNCH_NOW, lang);
      c.fillRoundRect(348, 160, 238, 100, 10, nc(COLOR_EMERALD));
      c.drawRoundRect(348, 160, 238, 100, 10, nc(COLOR_WHITE));
      hudDrawAaText(c, hudPickFitFont(FONT_UI_XL, t1, 224), t1, 467, 178,
                    COLOR_BG, nc(COLOR_EMERALD), 1);
      hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, t2, 224), t2, 467, 224,
                    COLOR_BG, nc(COLOR_EMERALD), 1);
    } else if (st.drag.redLit) {
      const char *t1 = isEs ? "SALIDA NULA" : "RED FOUL";
      snprintf(buf, sizeof(buf), "%+.3fs", st.drag.reactionTime);
      c.fillRoundRect(348, 160, 238, 100, 10, nc(COLOR_RED));
      c.drawRoundRect(348, 160, 238, 100, 10, nc(COLOR_WHITE));
      hudDrawAaText(c, hudPickFitFont(FONT_UI_XL, t1, 224), t1, 467, 178,
                    nc(COLOR_WHITE), nc(COLOR_RED), 1);
      hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, buf, 224), buf, 467, 224,
                    nc(COLOR_WHITE), nc(COLOR_RED), 1);
    } else {
      const char *t1 = hudTr(STR_DT_WATCH_TREE, lang);
      const char *t2 = hudTr(STR_DT_EARLY_FOUL, lang);
      c.fillRoundRect(348, 160, 238, 100, 10, COLOR_AMBER_BG);
      c.drawRoundRect(348, 160, 238, 100, 10, nc(COLOR_AMBER));
      hudDrawAaText(c, hudPickFitFont(FONT_UI_XL, t1, 224), t1, 467, 178,
                    nc(COLOR_AMBER), COLOR_AMBER_BG, 1);
      hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, t2, 224), t2, 467, 224,
                    nc(COLOR_WHITE), COLOR_AMBER_BG, 1);
    }

    // 2b. 1-Foot Rollout Toggle Button (y=268..304)
    const bool r1Ft = st.drag.rollout1FtOn;
    const uint16_t rBg = r1Ft ? nc(COLOR_CYAN_BG) : COLOR_PANEL;
    const uint16_t rBrd = st.drag.treeHoldWaiting
                              ? (r1Ft ? nc(COLOR_CYAN) : COLOR_BORDER)
                              : COLOR_BORDER;
    const uint16_t rFg = r1Ft ? nc(COLOR_CYAN) : nc(COLOR_GRAY);
    c.fillRoundRect(348, 268, 238, 36, 7, rBg);
    c.drawRoundRect(348, 268, 238, 36, 7, rBrd);
    const char *rollLbl =
        r1Ft ? (isEs ? "ROLLOUT 1FT: ON" : "1FT ROLLOUT: ON")
             : (isEs ? "ROLLOUT 1FT: OFF" : "1FT ROLLOUT: OFF");
    hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, rollLbl, 224), rollLbl, 467,
                  279, rFg, rBg, 1);

    // 3. Abort Touch Button
    const char *abTxt = hudTr(STR_DT_ABORT_TREE, lang);
    const char *abSub = hudTr(STR_DT_TAP_B3, lang);
    c.fillRoundRect(348, 312, 238, 82, 8, COLOR_PANEL);
    c.drawRoundRect(348, 312, 238, 82, 8, nc(COLOR_RED));
    hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, abTxt, 224), abTxt, 467, 330,
                  nc(COLOR_RED), COLOR_PANEL, 1);
    hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, abSub, 224), abSub, 467, 362,
                  nc(COLOR_GRAY), COLOR_PANEL, 1);

    c.fillRect(0, 404, SCREEN_WIDTH, 46, COLOR_PANEL);
    c.drawFastHLine(0, 404, SCREEN_WIDTH, COLOR_BORDER);
    const char *ftr =
        st.drag.redLit
            ? (isEs ? "¡NULA! SALIDA EN ROJO" : "FOUL! RED LIGHT START")
            : (st.drag.greenLit
                   ? (isEs ? "¡LUZ VERDE · YA!" : "GREEN LIGHT · GO!")
                   : (st.drag.treeHoldWaiting
                          ? (isEs ? "LISTO · TOCA INICIAR LUCES O BTN 2"
                                  : "STAGED · TAP START LIGHTS OR BTN 2")
                          : (isEs ? "SECUENCIA ACTIVA · ¡ATENTO!"
                                  : "SEQUENCE RUNNING · WATCH AMBERS!")));
    hudDrawAaText(
        c, hudPickFitFont(FONT_UI_MD, ftr, 580), ftr, SCREEN_WIDTH / 2, 418,
        st.drag.redLit
            ? nc(COLOR_RED)
            : (st.drag.greenLit ? nc(COLOR_EMERALD)
                                : (st.drag.treeHoldWaiting ? nc(COLOR_CYAN)
                                                           : nc(COLOR_AMBER))),
        COLOR_PANEL, 1);
  }

  static void renderTimeslipOverlay(LGFX_Sprite &c, const HUDState &st = S) {
    const UiLang lang = st.uiLang;
    const bool isEs = (lang == LANG_ES);
    auto nc = [&](uint16_t col) -> uint16_t {
      return hudCol(col, st.nightStageOn);
    };
    c.fillScreen(COLOR_BG);

    // Top yellow banner (38px)
    c.fillRect(0, 0, SCREEN_WIDTH, 38, nc(COLOR_YELLOW));
    hudDrawAaText(c, FONT_UI_MD, hudTr(STR_TIMESLIP_TITLE, lang), 12, 10,
                  COLOR_BG, nc(COLOR_YELLOW), 0);
    const StageDef stDef = hudResolveStage(st);
    hudDrawAaText(c, FONT_UI_MD, stDef.name, SCREEN_WIDTH - 12, 10, COLOR_BG,
                  nc(COLOR_YELLOW), 2);

    // Hero ET & Trap Speed boxes (y=44..120)
    c.fillRoundRect(10, 44, 286, 76, 6, COLOR_PANEL);
    c.drawRoundRect(10, 44, 286, 76, 6, COLOR_BORDER);
    c.fillRoundRect(304, 44, 286, 76, 6, COLOR_PANEL);
    c.drawRoundRect(304, 44, 286, 76, 6, COLOR_BORDER);

    char distHdr[28];
    if (st.stageIdx == 0) {
      snprintf(distHdr, sizeof(distHdr), "%s (%.0fm)",
               isEs ? "DRAG LIBRE" : "FREE DRAG", stDef.lengthKm * 1000.0f);
    } else {
      snprintf(
          distHdr, sizeof(distHdr), "%s",
          hudTr(stDef.lengthKm > 0.6f ? STR_HALF_MI_ET : STR_QTR_MI_ET, lang));
    }
    hudDrawAaText(c, FONT_UI_SM, distHdr, 153, 52, nc(COLOR_GRAY), COLOR_PANEL,
                  1);
    hudDrawAaText(c, FONT_UI_SM, hudTr(STR_TRAP_SPEED, lang), 447, 52,
                  nc(COLOR_GRAY), COLOR_PANEL, 1);

    char etBuf[16], spdBuf[16];
    snprintf(etBuf, sizeof(etBuf), "%.3fs",
             st.drag.tQuarter > 0 ? st.drag.tQuarter : st.elapsedSec);
    float trap =
        st.unitsImperial ? st.drag.trapKph * 0.621371f : st.drag.trapKph;
    snprintf(spdBuf, sizeof(spdBuf), "%.1f %s", trap,
             st.unitsImperial ? "MPH" : "KM/H");

    hudDrawAaText(c, FONT_NUM_SM, etBuf, 153, 74,
                  st.drag.falseStart ? nc(COLOR_RED) : nc(COLOR_YELLOW),
                  COLOR_PANEL, 1);
    if (st.drag.rollout1FtOn) {
      c.fillRoundRect(250, 48, 40, 18, 3, nc(COLOR_CYAN_BG));
      c.drawRoundRect(250, 48, 40, 18, 3, nc(COLOR_CYAN));
      hudDrawAaText(c, FONT_UI_SUB, "1FT", 270, 52, nc(COLOR_CYAN),
                    nc(COLOR_CYAN_BG), 1);
    }
    hudDrawAaText(c, FONT_NUM_SM, spdBuf, 447, 74, nc(COLOR_WHITE), COLOR_PANEL,
                  1);

    // 2-Column Split Grid (y=128..394)
    c.drawFastVLine(300, 128, 266, COLOR_BORDER);
    c.drawFastHLine(10, 396, SCREEN_WIDTH - 20, COLOR_BORDER);

    char v[24];
    auto rowL = [&](int r, const char *lbl, const char *val, uint16_t col) {
      int y = 136 + r * 42;
      hudDrawAaText(c, FONT_UI_MD, lbl, 16, y, nc(COLOR_GRAY), COLOR_BG, 0);
      hudDrawAaText(c, FONT_UI_MD, val, 290, y, nc(col), COLOR_BG, 2);
    };
    auto rowR = [&](int r, const char *lbl, const char *val, uint16_t col) {
      int y = 136 + r * 42;
      hudDrawAaText(c, FONT_UI_MD, lbl, 312, y, nc(COLOR_GRAY), COLOR_BG, 0);
      hudDrawAaText(c, FONT_UI_MD, val, 586, y, nc(col), COLOR_BG, 2);
    };

    if (!st.drag.hasReaction && !st.drag.falseStart) {
      snprintf(v, sizeof(v), "%s", "AUTO");
    } else {
      snprintf(v, sizeof(v), "%+.3fs%s", st.drag.reactionTime,
               st.drag.falseStart ? (isEs ? " NULA" : " FOUL") : "");
    }
    rowL(0, "R/T:", v,
         st.drag.falseStart ? COLOR_RED
                            : (st.drag.hasReaction ? COLOR_AMBER : COLOR_CYAN));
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
    rowL(4, isEs ? "VEL 1/8:" : "1/8 SPD:", v, COLOR_EMERALD);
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
    rowR(3, isEs ? "PICO G:" : "PEAK G:", v, COLOR_PURPLE);
    snprintf(v, sizeof(v), "%+.2f%%", st.drag.slopePct);
    const bool downhillBad = (st.drag.slopePct < -1.0f);
    rowR(4, isEs ? "PEND.:" : "SLOPE:", v,
         downhillBad ? COLOR_RED : COLOR_EMERALD);
    const char *stTxt = "25Hz OK";
    uint16_t stCol = COLOR_EMERALD;
    if (st.drag.falseStart) {
      stTxt = isEs ? "NULA ROJA" : "RED FOUL";
      stCol = COLOR_RED;
    } else if (st.demoSimOn) {
      stTxt = st.drag.rollout1FtOn ? "SIM 1FT" : "SIM OK";
      stCol = COLOR_CYAN;
    } else if (!st.drag.slopeValid && downhillBad) {
      stTxt = isEs ? "PEND. INVÁL." : "INVALID SLOPE";
      stCol = COLOR_RED;
    } else if (!st.drag.slopeValid) {
      stTxt = isEs ? "SIN VERIF." : "UNVERIFIED";
      stCol = COLOR_AMBER;
    } else {
      stTxt = st.drag.rollout1FtOn ? "VALID 1FT" : "VALID 25Hz";
      stCol = COLOR_EMERALD;
    }
    rowR(5, isEs ? "ESTADO:" : "STATUS:", stTxt, stCol);

    // Footer Buttons (y=402..446)
    const char *stBtn = hudTr(STR_TS_STAGE_BTN, lang);
    const char *exBtn = hudTr(STR_TS_EXIT_BTN, lang);
    const char *mnBtn = hudTr(STR_TS_MENU_BTN, lang);
    c.fillRoundRect(12, 404, 210, 40, 6, nc(COLOR_YELLOW));
    hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, stBtn, 200), stBtn, 117, 415,
                  COLOR_BG, nc(COLOR_YELLOW), 1);

    c.fillRoundRect(232, 404, 174, 40, 6, nc(COLOR_RED));
    hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, exBtn, 164), exBtn, 319, 415,
                  nc(COLOR_WHITE), nc(COLOR_RED), 1);

    c.fillRoundRect(416, 404, 172, 40, 6, COLOR_DARK_GRAY);
    hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, mnBtn, 162), mnBtn, 502, 415,
                  nc(COLOR_WHITE), COLOR_DARK_GRAY, 1);
  }

private:
  DragTimer() = default;
  float prevDistM_ = 0.0f;
  float prevElapsed_ = 0.0f;
  float prevSpeedKph_ = 0.0f;
  int64_t greenUs_ = 0;
  bool launchCaptured_ = false;
  bool gnssDropout_ = false;
  float gnssLostSec_ = 0.0f;
  std::atomic<bool> redFoulFlash_{false};
  std::atomic<uint32_t> redFoulExpireMs_{0};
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
    if (!refTrace_) {
      refTrace_ = (RefTracePt *)ps_malloc(MAX_TRACE_PTS * sizeof(RefTracePt));
      if (refTrace_) {
        refCap_ = MAX_TRACE_PTS;
      } else {
        refTrace_ = (RefTracePt *)malloc(512 * sizeof(RefTracePt));
        refCap_ = refTrace_ ? 512U : 0U;
      }
    }
    if (!curTrace_) {
      curTrace_ = (RefTracePt *)ps_malloc(MAX_TRACE_PTS * sizeof(RefTracePt));
      if (curTrace_) {
        curCap_ = MAX_TRACE_PTS;
      } else {
        curTrace_ = (RefTracePt *)malloc(512 * sizeof(RefTracePt));
        curCap_ = curTrace_ ? 512U : 0U;
      }
    }
    if (!overallRefTrace_) {
      overallRefTrace_ =
          (RefTracePt *)ps_malloc(MAX_TRACE_PTS * sizeof(RefTracePt));
      if (overallRefTrace_) {
        ovCap_ = MAX_TRACE_PTS;
      } else {
        overallRefTrace_ = (RefTracePt *)malloc(512 * sizeof(RefTracePt));
        ovCap_ = overallRefTrace_ ? 512U : 0U;
      }
    }
    if (!shapeCache_) {
      shapeCache_ = (TrackShapePt *)ps_malloc(
          TrackSessionManager::MAX_TRACK_SHAPE_PTS * sizeof(TrackShapePt));
      if (!shapeCache_) {
        shapeCache_ = (TrackShapePt *)malloc(
            TrackSessionManager::MAX_TRACK_SHAPE_PTS * sizeof(TrackShapePt));
      }
    }
    if (!shapeLocalCache_) {
      shapeLocalCache_ = (LocalShapePt *)ps_malloc(
          TrackSessionManager::MAX_TRACK_SHAPE_PTS * sizeof(LocalShapePt));
      if (!shapeLocalCache_) {
        shapeLocalCache_ = (LocalShapePt *)malloc(
            TrackSessionManager::MAX_TRACK_SHAPE_PTS * sizeof(LocalShapePt));
      }
    }
    if (!pitCache_) {
      pitCache_ = (PitShapePt *)ps_malloc(
          TrackSessionManager::MAX_PIT_SHAPE_PTS * sizeof(PitShapePt));
      if (!pitCache_) {
        pitCache_ = (PitShapePt *)malloc(
            TrackSessionManager::MAX_PIT_SHAPE_PTS * sizeof(PitShapePt));
      }
    }
    if (!pitLocalCache_) {
      pitLocalCache_ = (LocalPitPt *)ps_malloc(
          TrackSessionManager::MAX_PIT_SHAPE_PTS * sizeof(LocalPitPt));
      if (!pitLocalCache_) {
        pitLocalCache_ = (LocalPitPt *)malloc(
            TrackSessionManager::MAX_PIT_SHAPE_PTS * sizeof(LocalPitPt));
      }
    }
    const size_t baseCap = min(refCap_, curCap_);
    traceCap_ = overallRefTrace_ ? min(baseCap, ovCap_) : baseCap;
    for (uint8_t i = 0; i < MAX_RIVAL_SLOTS; i++) {
      if (!rivalSlots_[i].pts) {
        rivalSlots_[i].pts = (RefTracePt *)ps_malloc(MAX_RIVAL_TRACE_PTS *
                                                     sizeof(RefTracePt));
      }
      rivalSlots_[i].valid = false;
      rivalSlots_[i].driverIdx = 255;
      rivalSlots_[i].count = 0;
    }
    resetSessionForStage(S.stageIdx);
  }

  void resetSessionForStage(uint8_t stageIdx) {
    const StageDef st = hudResolveStage(S, stageIdx);
    const TrackGateSpec trk = TrackSessionManager::instance().getActiveTrack();
    // Preserve per-driver rival trace cache when switching drivers on the SAME
    // track/direction; clear it only when changing circuits or direction.
    char trkKeyBuf[28];
    snprintf(trkKeyBuf, sizeof(trkKeyBuf), "%s:%u",
             trk.id[0] ? trk.id : "FREE", S.trackReverseDir ? 1U : 0U);
    if (strncmp(rivalCacheTrackKey_, trkKeyBuf, sizeof(rivalCacheTrackKey_)) !=
        0) {
      strlcpy(rivalCacheTrackKey_, trkKeyBuf, sizeof(rivalCacheTrackKey_));
      clearRivalTraceCache();
    }
    S.track.stint = STINT_HOT;
    S.track.pitLimiterOn = false;
    S.track.inPitLane = false;
    S.track.onMainTrack = false;
    S.track.pitSpeedLimitKph = (g_granularCfg.pitSpeedOverrideKph > 0)
                                   ? g_granularCfg.pitSpeedOverrideKph
                                   : trk.pitSpeedKph;
    pitGateCooldownSec_ = 0.0f;
    onTrackSec_ = 0.0f;
    onTrackDistM_ = 0.0f;
    pitCorridorSec_ = 0.0f;
    pitExitClearSec_ = 0.0f;
    pitExitArmedForSf_ = false;
    pitExitArmedDistM_ = 0.0f;
    lastSurf_ = {};
    S.track.lapHoldSec = 0.0f;
    S.track.lapHoldKind = 0;
    S.track.brakeBoardActive = false;
    S.track.beatingOverallBest = false;
    S.track.overallBadgeTimerSec = 0.0f;
    S.track.vminKph = 0.0f;
    S.track.vmaxKph = 0.0f;
    S.track.vminDelta = 0.0f;
    S.track.cornerVminTemp = 999.0f;
    S.track.inCorner = false;
    cornerVminDist_ = 0.0f;
    hasRealRef_ = false;
    lapStartGnssSec_ = 0.0;
    hasLapStartGnss_ = false;
    refCount_ = 0;
    refLapLenM_ = 0.0f;
    refLapTimeSec_ = 0.0f;
    overallRefCount_ = 0;
    overallRefLapLenM_ = 0.0f;
    overallRefLapTimeSec_ = 0.0f;
    sfCooldownSec_ = 0.0f;
    prevLapSec_ = 0.0f;
    for (int m = 0; m < 12; m++) {
      bestMicroSec_[m] = 0.0f;
      hasBestMicro_[m] = false;
    }

    const DriverProfile &drv =
        S.drivers[S.activeDriverIdx % MAX_DRIVER_PROFILES];
    S.track.bestLapSec = drv.bestLapSec;
    for (int i = 0; i < 3; i++) {
      S.track.curSec[i] = 0.0f;
      S.track.curSecState[i] = 0;
      S.track.bestSec[i] = drv.bestSec[i];
    }

    resetLapRun();
    S.track.curLapFlag =
        (st.type == TYPE_TRACK && !S.demoSimOn) ? LAP_OUTLAP : LAP_VALID;
    S.track.predLapSec =
        (S.track.bestLapSec > 0.0f) ? S.track.bestLapSec : 0.0f;
    if (S.demoSimOn) {
      float simTarget =
          (trk.targetLapSec > 1.0f) ? trk.targetLapSec : st.targetSec;
      refLapLenM_ = ((trk.lengthKm > 0.05f && stageIdx == 0) ? trk.lengthKm
                                                             : st.lengthKm) *
                    1000.0f;
      if (S.track.bestLapSec <= 0.0f) {
        seedSyntheticReference(st, simTarget);
      } else {
        seedSyntheticReference(st, S.track.bestLapSec);
      }
    } else if (st.type == TYPE_TRACK) {
      const uint8_t curDIdx = S.activeDriverIdx % MAX_DRIVER_PROFILES;
      if (!loadDriverRefFromRivalCache(curDIdx)) {
        if (!tryLoadPersistedReference(trk.id, S.trackReverseDir) &&
            S.track.bestLapSec > 2.0f) {
          refLapLenM_ =
              ((trk.lengthKm > 0.05f && stageIdx == 0) ? trk.lengthKm
                                                       : st.lengthKm) *
              1000.0f;
          seedSyntheticReference(st, S.track.bestLapSec);
        }
      }
    }
    S.track.activeRivalIdx = 255;
    strlcpy(S.track.activeRivalTag, "---", sizeof(S.track.activeRivalTag));
    S.track.projRankPos = 0;
    S.track.curRankPos = 0;
    S.track.totalRankedDrivers = 0;
    S.track.projRankDelta = 0;
    S.track.overtakeBannerSec = 0.0f;
  }

  bool tryLoadPersistedReference(const char *trackId, bool reverseDir) {
    if (!trackId || !trackId[0] || !refTrace_ || traceCap_ < 2U)
      return false;
    size_t loadedCnt = 0U;
    float loadedLenM = 0.0f;
    float loadedSec = 0.0f;
    if (!TrackSessionManager::instance().copyPersistedTrackRef(
            trackId, reverseDir, refTrace_, traceCap_, loadedCnt, loadedLenM,
            loadedSec) ||
        loadedCnt < 2U || loadedSec <= 2.0f) {
      return false;
    }
    refCount_ = loadedCnt;
    refLapLenM_ = loadedLenM;
    refLapTimeSec_ = loadedSec;
    hasRealRef_ = true;
    if (overallRefTrace_ && ovCap_ >= loadedCnt) {
      memcpy(overallRefTrace_, refTrace_, loadedCnt * sizeof(RefTracePt));
      overallRefCount_ = loadedCnt;
      overallRefLapLenM_ = loadedLenM;
      overallRefLapTimeSec_ = loadedSec;
    }
    if (S.track.overallBestLapSec <= 0.0f ||
        loadedSec < S.track.overallBestLapSec) {
      S.track.overallBestLapSec = loadedSec;
    }
    if (S.track.bestLapSec <= 0.0f) {
      S.track.bestLapSec = loadedSec;
      seedBestSectorsFromRef(loadedSec);
    }
    S.track.predLapSec = S.track.bestLapSec;
    return true;
  }

  void resetLapRun(bool forceOutlap = false) {
    S.track.lastCrossedIdx = -1;
    S.track.brakeBoardActive = false;
    S.track.inCorner = false;
    S.track.beatingOverallBest = false;
    S.track.cornerVminTemp = 999.0f;
    S.track.predLapSec =
        (S.track.bestLapSec > 0.0f) ? S.track.bestLapSec : 0.0f;
    S.track.lapTopSpeedKph = 0.0f;
    S.track.lapMinApexKph = 999.0f;
    S.track.lapMaxRpm = 0;
    S.track.lapMaxLatG = 0.0f;
    S.track.lapMaxLonG = 0.0f;
    S.track.lapHdopSum = 0.0f;
    S.track.lapHdopCnt = 0;
    S.track.curLapFlag = (forceOutlap || S.track.inPitLane)
                             ? LAP_OUTLAP
                             : (S.track.pitLimiterOn ? LAP_INLAP : LAP_VALID);
    cornerVminDist_ = 0.0f;
    lapStartGnssSec_ = 0.0;
    hasLapStartGnss_ = false;
    secCrossGnssSec_[0] = secCrossGnssSec_[1] = 0.0;
    hasSecCrossGnss_[0] = hasSecCrossGnss_[1] = false;
    prevStepGnssSec_ = 0.0;
    hasPrevStepGnss_ = false;
    for (int i = 0; i < 3; i++) {
      S.track.curSec[i] = 0.0f;
      S.track.curSecState[i] = 0;
    }
    for (int i = 0; i < 12; i++) {
      S.f1MicroSectors[i] = 0;
      microSplitSec_[i] = 0.0f;
    }
    prevStepDistM_ = S.distMeters;
    prevStepElapsedSec_ = S.elapsedSec;
    curCount_ = 0;
    lastSampleDist_ = -10.0f;
    lastMarkerIdx_ = -1;
    refMatchIdx_ = 0;
    refProgressDistM_ = S.distMeters;
    hasSpatialMatch_ = false;
    lastResolvedRivalIdx_ = 255;
    offTrackSec_ = 0.0f;
    edgeEvalAccumSec_ = 0.04f;
    lastEdgeSegIdx_ = -1;
    lastEdgeEv_ = {};
    S.track.edgeProxValid = false;
    S.track.edgeNearSide = 0;
    S.track.edgeNearDistM = 0.0f;
    S.track.edgeHalfSpanM = 6.5f;
  }

  void clearDriverReference() {
    hasRealRef_ = false;
    lapStartGnssSec_ = 0.0;
    hasLapStartGnss_ = false;
    refCount_ = 0;
    refLapLenM_ = 0.0f;
    refLapTimeSec_ = 0.0f;
    prevLapSec_ = 0.0f;
    S.deltaSec = 0.0f;
    for (int m = 0; m < 12; m++) {
      bestMicroSec_[m] = 0.0f;
      hasBestMicro_[m] = false;
    }
  }

  void clearAllReferences() {
    clearDriverReference();
    overallRefCount_ = 0;
    overallRefLapLenM_ = 0.0f;
    overallRefLapTimeSec_ = 0.0f;
    clearRivalTraceCache();
  }

  void clearRivalTraceCache() {
    for (uint8_t i = 0; i < MAX_RIVAL_SLOTS; i++) {
      rivalSlots_[i].valid = false;
      rivalSlots_[i].driverIdx = 255;
      rivalSlots_[i].count = 0;
      rivalSlots_[i].lapLenM = 0.0f;
      rivalSlots_[i].lapTimeSec = 0.0f;
    }
  }

  void storeDriverRefInRivalCache(uint8_t drvIdx, const RefTracePt *src,
                                  size_t cnt, float lapLenM,
                                  float lapTimeSec) {
    if (drvIdx >= MAX_DRIVER_PROFILES || !src || cnt < 2U || lapTimeSec <= 0.1f)
      return;
    int slot = -1;
    for (int i = 0; i < (int)MAX_RIVAL_SLOTS; i++) {
      if (rivalSlots_[i].valid && rivalSlots_[i].driverIdx == drvIdx) {
        slot = i;
        break;
      }
    }
    if (slot < 0) {
      for (int i = 0; i < (int)MAX_RIVAL_SLOTS; i++) {
        if (!rivalSlots_[i].valid && rivalSlots_[i].pts) {
          slot = i;
          break;
        }
      }
    }
    if (slot < 0) {
      // Evict slowest non-P1 slot
      float slowestT = -1.0f;
      for (int i = 0; i < (int)MAX_RIVAL_SLOTS; i++) {
        if (rivalSlots_[i].pts && rivalSlots_[i].lapTimeSec > slowestT) {
          slowestT = rivalSlots_[i].lapTimeSec;
          slot = i;
        }
      }
    }
    if (slot < 0 || !rivalSlots_[slot].pts)
      return;
    DriverRefSlot &dst = rivalSlots_[slot];
    const size_t outCap = MAX_RIVAL_TRACE_PTS;
    if (cnt <= outCap) {
      memcpy(dst.pts, src, cnt * sizeof(RefTracePt));
      dst.count = cnt;
    } else {
      for (size_t i = 0; i < outCap; i++) {
        const size_t srcIdx =
            (i + 1U == outCap) ? (cnt - 1U) : ((i * (cnt - 1U)) / (outCap - 1U));
        dst.pts[i] = src[srcIdx];
      }
      dst.count = outCap;
    }
    dst.driverIdx = drvIdx;
    dst.lapLenM = lapLenM;
    dst.lapTimeSec = lapTimeSec;
    dst.valid = true;
  }

  bool loadDriverRefFromRivalCache(uint8_t drvIdx) {
    if (!refTrace_ || traceCap_ < 2U)
      return false;
    for (uint8_t i = 0; i < MAX_RIVAL_SLOTS; i++) {
      const DriverRefSlot &sl = rivalSlots_[i];
      if (sl.valid && sl.driverIdx == drvIdx && sl.pts && sl.count >= 2U) {
        const size_t n = min(sl.count, traceCap_);
        memcpy(refTrace_, sl.pts, n * sizeof(RefTracePt));
        refCount_ = n;
        refLapLenM_ = sl.lapLenM;
        refLapTimeSec_ = sl.lapTimeSec;
        hasRealRef_ = true;
        return true;
      }
    }
    return false;
  }

  void reassignDriverRefTrace(uint8_t fromIdx, uint8_t toIdx, float newToBestSec) {
    if (fromIdx == toIdx || fromIdx >= MAX_DRIVER_PROFILES ||
        toIdx >= MAX_DRIVER_PROFILES)
      return;
    for (uint8_t i = 0; i < MAX_RIVAL_SLOTS; i++) {
      if (rivalSlots_[i].valid && rivalSlots_[i].driverIdx == fromIdx) {
        if (newToBestSec > 0.1f &&
            fabsf(rivalSlots_[i].lapTimeSec - newToBestSec) < 0.05f) {
          // Move trace ownership to the target driver
          for (uint8_t j = 0; j < MAX_RIVAL_SLOTS; j++) {
            if (j != i && rivalSlots_[j].valid &&
                rivalSlots_[j].driverIdx == toIdx) {
              rivalSlots_[j].valid = false;
            }
          }
          rivalSlots_[i].driverIdx = toIdx;
        }
        break;
      }
    }
  }

  void toggleStint() {
    S.track.stint = (S.track.stint == STINT_HOT) ? STINT_COOL : STINT_HOT;
    showHudToast(hudTr(S.track.stint == STINT_COOL ? STR_TOAST_COOL_LAP
                                                   : STR_TOAST_HOT_LAP,
                       S.uiLang),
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
    S.elapsedSec = 0.0f;
    S.runStartUs = esp_timer_get_time();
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
    showHudToast(S.uiLang == LANG_ES ? "ZONA DE FRENADA 150m"
                                     : "150m BRAKE ZONE ARMED",
                 COLOR_RED, 1100);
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
      const uint8_t stIdx = (S.stageIdx < STAGE_COUNT) ? S.stageIdx : 0;
      S.track.bestLapSec = runTime;
      S.bestTimeSec[stIdx] = runTime;
      appendTraceEndpoint(runDistM, runTime, S.speedKph);
      commitCurTraceAsReference(runDistM, runTime);
      if (isFirstBaseline) {
        seedBestSectorsFromRef(runTime);
      }
    }
  }
  // Continuously tracks pit-lane corridor, pit-in/pit-out gates, and main-track
  // approach while STATE_IDLE so booting in pits/paddock or coming from
  // off-track is handled identically to a live racetrack timing system.
  void updateIdleTrackContext(float dt, double prevLat, double prevLon,
                              double curLat, double curLon, bool gpsValid,
                              bool newGnssEpoch, float gnssDtSec, float hAccM,
                              float speedKph) {
    if (sfCooldownSec_ > 0.0f) {
      sfCooldownSec_ = max(0.0f, sfCooldownSec_ - dt);
    }
    if (pitGateCooldownSec_ > 0.0f) {
      pitGateCooldownSec_ = max(0.0f, pitGateCooldownSec_ - dt);
    }
    const bool gateFixOk = gpsValid && newGnssEpoch && !S.demoSimOn &&
                           (hAccM <= 0.0f || hAccM <= 12.0f);
    if (!gateFixOk)
      return;
    const TrackGateSpec trk = TrackSessionManager::instance().getActiveTrack();
    const float segDt =
        (gnssDtSec >= 0.01f && gnssDtSec <= 0.50f) ? gnssDtSec : dt;
    updateSurfaceAndPitState(trk, prevLat, prevLon, curLat, curLon, segDt,
                             speedKph, false, hAccM, S.hdop, true);
  }

  // Hot Lap Mode: called in STATE_IDLE (Track + STINT_HOT) to auto-start a
  // flying lap the instant the car crosses the S/F line at speed ON TRACK and
  // heading FORWARD (never from pit lane, backwards, or straight off-track).
  bool checkHotLapAutoStart(float dt, double prevLat, double prevLon,
                            double curLat, double curLon, bool gpsValid,
                            bool newGnssEpoch, float gnssDtSec, float hAccM,
                            float speedKph, float &outOverS, float &outOverM,
                            double prevEpochSec = 0.0, double curEpochSec = 0.0,
                            bool gnssTimeValid = false,
                            double *outCrossEpochSec = nullptr,
                            bool *outHasCrossEpoch = nullptr) {
    outOverS = 0.0f;
    outOverM = 0.0f;
    if (outCrossEpochSec)
      *outCrossEpochSec = 0.0;
    if (outHasCrossEpoch)
      *outHasCrossEpoch = false;
    if (sfCooldownSec_ > 0.0f) {
      return false;
    }
    const bool gateFixOk = gpsValid && newGnssEpoch && !S.demoSimOn &&
                           (hAccM <= 0.0f || hAccM <= 6.0f);
    if (!gateFixOk || speedKph < 15.0f)
      return false;

    const bool useGnssEpoch = gnssTimeValid && !S.demoSimOn &&
                              isfinite(prevEpochSec) && isfinite(curEpochSec) &&
                              (curEpochSec >= prevEpochSec);
    const TrackGateSpec trk = TrackSessionManager::instance().getActiveTrack();
    const float segDt =
        (gnssDtSec >= 0.01f && gnssDtSec <= 0.50f) ? gnssDtSec : dt;
    const float carHeadDeg =
        S.poseFusedOk ? S.fusedHeadingDeg : S.gpsHeadingDeg;

    if (trk.sf.valid) {
      const hud_pure::GateLine2D effSf =
          S.trackReverseDir ? flipGate180(trk.sf) : trk.sf;
      const float sfExtraW =
          (!S.track.inPitLane && !lastSurf_.inPitCorridor)
              ? constrain(1.0f + 0.5f * max(0.0f, hAccM - 1.0f), 1.0f, 3.5f)
              : 0.0f;
      float crossT = segDt, frac = 1.0f;
      if (hud_pure::checkGateCrossing2D(prevLat, prevLon, 0.0f, curLat, curLon,
                                        segDt, effSf, crossT, frac, sfExtraW)) {
        const hud_pure::SfCrossingDecision dec =
            hud_pure::evaluateStartFinishCrossing(
                S.track.inPitLane, lastSurf_, speedKph, effSf.hasHeading,
                carHeadDeg, effSf.headingDeg, true, false, false, onTrackDistM_,
                onTrackSec_, 0.0f, 0.0f, trk.lengthKm * 1000.0f,
                trk.validGpsSectorCount > 0, -1, pitExitArmedForSf_,
                max(0.0f, hAccM));
        if (dec != hud_pure::SF_START_OR_FINISH) {
          return false;
        }
        pitExitArmedForSf_ = false;
        pitExitArmedDistM_ = 0.0f;
        if (useGnssEpoch) {
          const double crossGnss =
              hud_pure::interpEpochTimeDouble(prevEpochSec, curEpochSec, frac);
          outOverS = max(0.0f, (float)(curEpochSec - crossGnss));
          if (outCrossEpochSec)
            *outCrossEpochSec = crossGnss;
          if (outHasCrossEpoch)
            *outHasCrossEpoch = true;
        } else {
          outOverS = max(0.0f, segDt - crossT);
        }
        outOverM = outOverS * max(2.0f, speedKph / 3.6f);
        return true;
      }
      return false;
    }

    // Fallback for Free Track custom S/F radius gate (no 2D line loaded)
    if (S.stageIdx == 0 && !S.freeGateSeparated && S.customGateValid[0] &&
        !S.track.inPitLane && !lastSurf_.inPitCorridor) {
      const float dGate =
          hudGpsDistMeters(curLat, curLon, S.customLat[0], S.customLon[0]);
      if (dGate > 35.0f) {
        S.gpsGatePassed = true;
      } else if (S.gpsGatePassed && dGate <= 20.0f) {
        S.gpsGatePassed = false;
        if (useGnssEpoch) {
          if (outCrossEpochSec)
            *outCrossEpochSec = curEpochSec;
          if (outHasCrossEpoch)
            *outHasCrossEpoch = true;
        }
        return true;
      }
    }
    return false;
  }

  void armPostCrossingStart(float overM, float overS, double lat, double lon,
                            float speedKph, double crossEpochSec = 0.0,
                            bool hasCrossEpoch = false,
                            double curEpochSec = 0.0) {
    sfCooldownSec_ = 4.5f;
    prevStepDistM_ = overM;
    prevStepElapsedSec_ = overS;
    lapStartGnssSec_ = hasCrossEpoch ? crossEpochSec : 0.0;
    hasLapStartGnss_ = hasCrossEpoch;
    prevStepGnssSec_ = hasCrossEpoch ? max(crossEpochSec, curEpochSec) : 0.0;
    hasPrevStepGnss_ = hasCrossEpoch;
    refProgressDistM_ = overM;
    refMatchIdx_ = 0;
    hasSpatialMatch_ = false;
    offTrackSec_ = 0.0f;
    if (curTrace_ && traceCap_ > 0) {
      curTrace_[0] = {overM, overS, speedKph, lat, lon};
      curCount_ = 1;
      lastSampleDist_ = overM;
    }
  }
  void step(float dt, bool customGateHit = false) {
    stepWithGnss(dt, S.gpsLat, S.gpsLon, S.gpsLat, S.gpsLon, false, S.hdop,
                 customGateHit);
  }

  void stepWithGnss(float dt, double prevLat, double prevLon, double curLat,
                    double curLon, bool gpsValid, float hdop,
                    bool customGateHit = false, bool newGnssEpoch = true,
                    float gnssDtSec = -1.0f, float hAccM = 0.0f,
                    bool trackLimSettled = true, float poseStdM = 0.0f,
                    double prevEpochSec = 0.0, double curEpochSec = 0.0,
                    bool gnssTimeValid = false) {
    const StageDef st = hudResolveStage(S);
    if (st.type != TYPE_TRACK)
      return;

    if (S.track.lapHoldSec > 0.0f) {
      S.track.lapHoldSec = max(0.0f, S.track.lapHoldSec - dt);
    }
    if (S.track.overallBadgeTimerSec > 0.0f) {
      S.track.overallBadgeTimerSec =
          max(0.0f, S.track.overallBadgeTimerSec - dt);
    }
    if (sfCooldownSec_ > 0.0f) {
      sfCooldownSec_ = max(0.0f, sfCooldownSec_ - dt);
    }
    if (pitGateCooldownSec_ > 0.0f) {
      pitGateCooldownSec_ = max(0.0f, pitGateCooldownSec_ - dt);
    }
    if (S.runState != STATE_RUNNING)
      return;

    const bool gnssClockOk = gnssTimeValid && !S.demoSimOn &&
                             isfinite(prevEpochSec) && isfinite(curEpochSec) &&
                             (curEpochSec >= prevEpochSec);
    if (gnssClockOk && !hasLapStartGnss_) {
      lapStartGnssSec_ = curEpochSec - (double)max(0.0f, S.elapsedSec);
      hasLapStartGnss_ = true;
    }
    const bool useGnssLapTime = gnssClockOk && hasLapStartGnss_;

    // 0. Update per-lap telemetry accumulators
    if (S.speedKph > S.track.lapTopSpeedKph)
      S.track.lapTopSpeedKph = S.speedKph;
    if (S.rpm > S.track.lapMaxRpm)
      S.track.lapMaxRpm = S.rpm;
    float absLat = fabsf(S.latG);
    float absLon = fabsf(S.longG);
    if (absLat > S.track.lapMaxLatG)
      S.track.lapMaxLatG = absLat;
    if (absLon > S.track.lapMaxLonG)
      S.track.lapMaxLonG = absLon;
    if (hdop > 0.0f && isfinite(hdop)) {
      S.track.lapHdopSum += hdop;
      S.track.lapHdopCnt++;
    }
    if (S.track.pitLimiterOn && S.track.curLapFlag == LAP_VALID) {
      S.track.curLapFlag = LAP_INLAP;
    }

    const float liveSpdKph =
        (!S.demoSimOn && S.gpsFixOk) ? S.fusedSpeedKph : S.speedKph;

    const TrackGateSpec trk = TrackSessionManager::instance().getActiveTrack();
    // Lax Free Track + Friends Mode: allow drivers to take different track
    // variants freely around a shared S/F area (Free Track or custom S/F gate)
    // without off-track or shortcut invalidations.
    const bool laxFriendsFree =
        (S.friendsModeLocked && S.stageIdx == 0 &&
         (!trk.sf.valid || trk.customCaptured));
    if (S.track.overtakeBannerSec > 0.0f) {
      S.track.overtakeBannerSec = max(0.0f, S.track.overtakeBannerSec - dt);
    }

    // Build leaderboard snapshot + available spatial trace mask for Auto-Rival
    const uint8_t actDrvIdx = S.activeDriverIdx % MAX_DRIVER_PROFILES;
    float drvBestLaps[MAX_DRIVER_PROFILES];
    for (uint8_t i = 0; i < MAX_DRIVER_PROFILES; i++) {
      drvBestLaps[i] = S.drivers[i].bestLapSec;
    }
    uint32_t traceAvailMask = 0U;
    if (refTrace_ && refCount_ >= 2U && refLapTimeSec_ > 0.0f) {
      traceAvailMask |= (1UL << actDrvIdx);
    }
    for (uint8_t i = 0; i < MAX_RIVAL_SLOTS; i++) {
      if (rivalSlots_[i].valid && rivalSlots_[i].pts &&
          rivalSlots_[i].count >= 2U &&
          rivalSlots_[i].driverIdx < MAX_DRIVER_PROFILES) {
        traceAvailMask |= (1UL << rivalSlots_[i].driverIdx);
      }
    }
    uint8_t rankedTmp[4] = {};
    const uint8_t nRankedTmp = hud_pure::buildFriendsLeaderboard(
        drvBestLaps, MAX_DRIVER_PROFILES, rankedTmp, 4);
    const uint8_t p1DrvIdx = (nRankedTmp > 0U) ? rankedTmp[0] : 255U;
    if (p1DrvIdx < MAX_DRIVER_PROFILES && overallRefTrace_ &&
        overallRefCount_ >= 2U && overallRefLapTimeSec_ > 0.0f) {
      traceAvailMask |= (1UL << p1DrvIdx);
    }

    uint8_t effTargetMode = S.deltaTargetMode;
    if (effTargetMode > (uint8_t)hud_pure::DELTA_TGT_LEADER) {
      effTargetMode = (uint8_t)hud_pure::DELTA_TGT_OWN;
    }
    if (S.friendsModeLocked && S.friendsChaseLeader &&
        effTargetMode == (uint8_t)hud_pure::DELTA_TGT_OWN) {
      effTargetMode = (uint8_t)hud_pure::DELTA_TGT_LEADER;
    }

    const uint8_t chosenRivalIdx = hud_pure::selectAutoRivalDriver(
        effTargetMode, drvBestLaps, MAX_DRIVER_PROFILES, actDrvIdx,
        traceAvailMask);

    const RefTracePt *activeRef = refTrace_;
    size_t activeRefCount = refCount_;
    float activeRefLapSec = refLapTimeSec_;
    float activeRefLenM = refLapLenM_;
    uint8_t resolvedRivalIdx = actDrvIdx;

    if (chosenRivalIdx != actDrvIdx && chosenRivalIdx < MAX_DRIVER_PROFILES) {
      bool foundRival = false;
      for (uint8_t i = 0; i < MAX_RIVAL_SLOTS; i++) {
        const DriverRefSlot &sl = rivalSlots_[i];
        if (sl.valid && sl.driverIdx == chosenRivalIdx && sl.pts &&
            sl.count >= 2U && sl.lapTimeSec > 0.0f) {
          activeRef = sl.pts;
          activeRefCount = sl.count;
          activeRefLapSec = sl.lapTimeSec;
          activeRefLenM = sl.lapLenM;
          resolvedRivalIdx = chosenRivalIdx;
          foundRival = true;
          break;
        }
      }
      if (!foundRival && chosenRivalIdx == p1DrvIdx && overallRefTrace_ &&
          overallRefCount_ >= 2U && overallRefLapTimeSec_ > 0.0f) {
        activeRef = overallRefTrace_;
        activeRefCount = overallRefCount_;
        activeRefLapSec = overallRefLapTimeSec_;
        activeRefLenM = overallRefLapLenM_;
        resolvedRivalIdx = p1DrvIdx;
      }
    } else if (effTargetMode == (uint8_t)hud_pure::DELTA_TGT_LEADER &&
               overallRefTrace_ && overallRefCount_ >= 2U &&
               overallRefLapTimeSec_ > 0.0f) {
      activeRef = overallRefTrace_;
      activeRefCount = overallRefCount_;
      activeRefLapSec = overallRefLapTimeSec_;
      activeRefLenM = overallRefLapLenM_;
      resolvedRivalIdx =
          (p1DrvIdx < MAX_DRIVER_PROFILES) ? p1DrvIdx : actDrvIdx;
    }

    S.track.activeRivalIdx = resolvedRivalIdx;
    if (resolvedRivalIdx < MAX_DRIVER_PROFILES &&
        S.drivers[resolvedRivalIdx].tag[0]) {
      strlcpy(S.track.activeRivalTag, S.drivers[resolvedRivalIdx].tag,
              sizeof(S.track.activeRivalTag));
    } else {
      strlcpy(S.track.activeRivalTag, "---", sizeof(S.track.activeRivalTag));
    }

    const float activeBaseLapSec =
        (activeRefLapSec > 0.0f)
            ? activeRefLapSec
            : ((resolvedRivalIdx < MAX_DRIVER_PROFILES &&
                S.drivers[resolvedRivalIdx].bestLapSec > 0.0f)
                   ? S.drivers[resolvedRivalIdx].bestLapSec
                   : S.track.bestLapSec);
    const bool hasBaseline =
        (activeRefLapSec > 0.0f && activeRef != nullptr && activeRefCount >= 2);
    float stageLenM =
        (activeRefLenM > 1.0f)
            ? activeRefLenM
            : (((S.stageIdx == 0 && trk.lengthKm > 0.05f) ? trk.lengthKm
                                                          : st.lengthKm) *
               1000.0f);

    const bool useFusedTrace =
        !S.demoSimOn && S.poseFusedOk &&
        !hud_pure::isNullIslandCoord(S.fusedLat, S.fusedLon);
    const double traceLat = useFusedTrace ? S.fusedLat : curLat;
    const double traceLon = useFusedTrace ? S.fusedLon : curLon;

    // 1. Record current lap trace into PSRAM with adaptive ~2.5m spacing +
    // fused lat/lon
    const float sampleStepM =
        (traceCap_ > 64U) ? max(2.5f, stageLenM / (float)(traceCap_ - 32U))
                          : 5.0f;
    if (curTrace_ && curCount_ < traceCap_ &&
        (curCount_ == 0 || (S.distMeters - lastSampleDist_) >= sampleStepM)) {
      lastSampleDist_ = S.distMeters;
      curTrace_[curCount_++] = {S.distMeters, S.elapsedSec, liveSpdKph,
                                (gpsValid && !S.demoSimOn) ? traceLat : 0.0,
                                (gpsValid && !S.demoSimOn) ? traceLon : 0.0};
    }

    // 2. Spatial GPS-projected delta + 200 Hz IMU-Kalman inter-epoch prediction
    if (resolvedRivalIdx != lastResolvedRivalIdx_) {
      lastResolvedRivalIdx_ = resolvedRivalIdx;
      refMatchIdx_ = 0;
      hasSpatialMatch_ = false;
    }
    if (hasBaseline &&
        (S.gpsFixOk || S.drActive || S.poseFusedOk || S.demoSimOn)) {
      if (gpsValid && newGnssEpoch && !S.demoSimOn) {
        float mRefT = 0.0f, mRefSpd = 0.0f, mRefDist = 0.0f;
        const float matchRadM = laxFriendsFree ? 35.0f : 25.0f;
        if (hud_pure::matchSpatialRefTrace(
                traceLat, traceLon, activeRef, activeRefCount, refMatchIdx_,
                S.distMeters, matchRadM, mRefT, mRefSpd, mRefDist)) {
          refProgressDistM_ = mRefDist;
          hasSpatialMatch_ = true;
        } else if (laxFriendsFree) {
          // Diverged onto another variant (>35m from ref trace): fall back
          // smoothly to distance progress so delta keeps flowing without
          // stalling until rejoining the shared corridor.
          hasSpatialMatch_ = false;
          refProgressDistM_ = S.distMeters;
        } else if (!hasSpatialMatch_) {
          refProgressDistM_ = S.distMeters;
        }
      } else if (hasSpatialMatch_) {
        refProgressDistM_ += (liveSpdKph / 3.6f) * dt;
      } else {
        refProgressDistM_ = S.distMeters;
      }

      const float refTime =
          interpolateTraceTime(activeRef, activeRefCount, refProgressDistM_);
      S.deltaSec = S.elapsedSec - refTime;
      S.track.predLapSec = max(1.0f, activeRefLapSec + S.deltaSec);
      S.track.beatingOverallBest =
          (S.track.curLapFlag == LAP_VALID &&
           S.track.overallBestLapSec > 0.0f &&
           S.track.predLapSec < S.track.overallBestLapSec - 0.01f);
    } else {
      S.deltaSec = 0.0f;
      S.track.predLapSec = (activeBaseLapSec > 0.0f) ? activeBaseLapSec : 0.0f;
      S.track.beatingOverallBest = false;
    }

    // Live Projected Leaderboard Position (PROJ P1/P2/...)
    if (S.track.curLapFlag == LAP_VALID && hasBaseline &&
        S.track.predLapSec > 1.0f) {
      const hud_pure::ProjectedRankResult pr = hud_pure::computeProjectedRank(
          drvBestLaps, MAX_DRIVER_PROFILES, actDrvIdx, S.track.predLapSec);
      S.track.projRankPos = pr.valid ? pr.projPos : 0U;
      S.track.curRankPos = pr.currentPos;
      S.track.totalRankedDrivers = pr.totalRanked;
      S.track.projRankDelta = pr.posDelta;
    } else {
      const hud_pure::ProjectedRankResult pr = hud_pure::computeProjectedRank(
          drvBestLaps, MAX_DRIVER_PROFILES, actDrvIdx, 0.0f);
      S.track.projRankPos = 0U;
      S.track.curRankPos = pr.currentPos;
      S.track.totalRankedDrivers = pr.totalRanked;
      S.track.projRankDelta = 0;
    }
    // 3. Track Apex Vmin / Straight Vmax
    if (absLat < 0.25f && S.longG <= 0.08f) {
      if (S.speedKph > S.track.vmaxKph)
        S.track.vmaxKph = S.speedKph;
    }
    if (absLat >= 0.45f && S.speedKph > 1.0f) {
      S.track.inCorner = true;
      if (S.speedKph < S.track.cornerVminTemp) {
        S.track.cornerVminTemp = S.speedKph;
        cornerVminDist_ = hasSpatialMatch_ ? refProgressDistM_ : S.distMeters;
      }
    } else if (S.track.inCorner && absLat < 0.30f) {
      S.track.inCorner = false;
      if (S.track.cornerVminTemp < 260.0f && S.track.cornerVminTemp > 0.0f) {
        S.track.vminKph = roundf(S.track.cornerVminTemp);
        if (S.track.vminKph > 4.0f && S.track.vminKph < S.track.lapMinApexKph) {
          S.track.lapMinApexKph = S.track.vminKph;
        }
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

    // 4. 12 Micro-Sectors & S1/S2/S3 Sector Timing (explicit TrackGateSpec
    // gates OR 1/3-2/3 fallback)
    auto scoreSector = [&](int idx, float crossElapsed, double crossGnssSec,
                           bool crossHasGnss) {
      const bool prevSplitCrossed =
          (idx == 0) || (S.splitTimes[idx - 1] > 0.0f);
      S.track.lastCrossedIdx = idx;
      S.splitTimes[idx] = crossElapsed;
      if (crossHasGnss && idx >= 0 && idx < 2) {
        secCrossGnssSec_[idx] = crossGnssSec;
        hasSecCrossGnss_[idx] = true;
      }
      if (!prevSplitCrossed) {
        S.track.curSec[idx] = 0.0f;
        S.track.curSecState[idx] = 0;
        return;
      }
      float secDur = 0.0f;
      if (crossHasGnss && idx == 0 && hasLapStartGnss_) {
        secDur = max(0.5f, (float)(crossGnssSec - lapStartGnssSec_));
      } else if (crossHasGnss && idx == 1 && hasSecCrossGnss_[0]) {
        secDur = max(0.5f, (float)(crossGnssSec - secCrossGnssSec_[0]));
      } else {
        float prevCum = (idx == 0) ? 0.0f : S.splitTimes[idx - 1];
        secDur = max(0.5f, crossElapsed - prevCum);
      }
      S.track.curSec[idx] = secDur;

      // Read-only live HUD scoring; bestSec / overallBestSec are committed only
      // inside applyCompletedLapToStateLocked() when lap.flag == LAP_VALID.
      bool isValid = (S.track.curLapFlag == LAP_VALID);
      bool beatOverall = (S.track.overallBestSec[idx] <= 0.0f ||
                          secDur < S.track.overallBestSec[idx] - 0.02f);
      bool beatDriver = (S.track.bestSec[idx] <= 0.0f ||
                         secDur < S.track.bestSec[idx] - 0.02f);
      if (isValid && beatOverall) {
        S.track.curSecState[idx] = 2; // Purple (overall sector record)
        showHudToast(hudTr(STR_TOAST_PURPLE_SEC, S.uiLang), COLOR_PURPLE, 1100);
      } else if (isValid &&
                 (beatDriver || (S.track.bestSec[idx] > 0.0f &&
                                 secDur <= S.track.bestSec[idx] + 0.25f))) {
        S.track.curSecState[idx] = 1; // Green (driver best / fast)
      } else {
        S.track.curSecState[idx] = 3; // Amber
      }
    };

    const float segDt =
        (gnssDtSec >= 0.01f && gnssDtSec <= 0.50f) ? gnssDtSec : dt;
    const bool gateFixOk = gpsValid && newGnssEpoch && !S.demoSimOn &&
                           (hAccM <= 0.0f || hAccM <= 12.0f);
    const float posUncertM = max(max(0.0f, poseStdM), max(0.0f, hAccM * 0.5f));

    // 4.0 Unified Surface Classification + Pit-In / Pit-Out Gates & Pit
    // Corridor
    if (gateFixOk) {
      updateSurfaceAndPitState(trk, prevLat, prevLon, curLat, curLon, segDt,
                               liveSpdKph, true, hAccM, hdop, trackLimSettled);
    } else if (!S.pitLaneDetectOn) {
      S.track.inPitLane = false;
    }

    // 4a. Live Nearest Track-Edge Proximity + Off-Track Lap Invalidation
    // Evaluated against the 200Hz latency-compensated fused pose (prevents
    // cornering tangent overshoot) with EKF/hAcc uncertainty allowance and
    // post-HDOP-spike reconvergence suppression.
    float limMarginM = 1.5f, limGraceSec = 0.50f;
    bool limEnabled = true;
    hud_pure::trackLimitMarginAndGrace((uint8_t)S.trackLimitStrictness,
                                       limMarginM, limGraceSec, limEnabled);
    if (!limEnabled || S.demoSimOn || laxFriendsFree) {
      offTrackSec_ = 0.0f;
      if (S.demoSimOn || laxFriendsFree) {
        lastEdgeEv_ = {};
        S.track.edgeProxValid = false;
      }
    } else if (!gpsValid || S.track.inPitLane || lastSurf_.inPitCorridor ||
               S.track.curLapFlag != LAP_VALID) {
      offTrackSec_ = 0.0f;
    } else if (newGnssEpoch && !S.farFromTrackWarn && S.elapsedSec >= 3.0f &&
               liveSpdKph >= 8.0f) {
      const bool qualityOkForLimits = trackLimSettled && hAccM > 0.0f &&
                                      hAccM <= 3.2f &&
                                      (hdop <= 0.0f || hdop <= 2.2f);
      if (qualityOkForLimits && lastEdgeEv_.valid) {
        const float uncertAllowM =
            min(2.25f, max(hud_pure::trackLimitHAccMarginM(hAccM),
                           0.75f * max(0.0f, poseStdM)));
        const float effMarginM = limMarginM + uncertAllowM;
        if (lastEdgeEv_.excessM > effMarginM) {
          offTrackSec_ += segDt;
          if (offTrackSec_ >= limGraceSec) {
            S.track.curLapFlag = LAP_INVALID;
            offTrackSec_ = 0.0f;
            AudioEngine::instance().enqueueTone(480, 95, 0.42f, 2, 45, true);
            showHudSevereAlert(
                S.uiLang == LANG_ES ? "FUERA DE PISTA" : "OFF TRACK",
                S.uiLang == LANG_ES ? "VUELTA INVALIDADA" : "LAP INVALIDATED",
                COLOR_RED, 2000UL, SEVERE_ICON_TRACK);
          }
        } else {
          offTrackSec_ = max(0.0f, offTrackSec_ - segDt * 2.0f);
        }
      } else {
        // Decay accumulator during HDOP spikes / reconvergence so transient
        // multipath never ratchets into a false invalidation.
        offTrackSec_ = max(0.0f, offTrackSec_ - segDt * 2.0f);
      }
    }
    if (gateFixOk && trk.validGpsSectorCount > 0) {
      float prevT = max(0.0f, S.elapsedSec - segDt);
      const float secExtraW =
          (!S.track.inPitLane && !lastSurf_.inPitCorridor)
              ? constrain(1.5f + 0.8f * posUncertM, 1.5f, 5.0f)
              : 0.0f;
      int nSecGates = min((int)trk.sectorCount, 2);
      for (int i = 0; i < nSecGates; i++) {
        int srcIdx = S.trackReverseDir ? (nSecGates - 1 - i) : i;
        if (S.track.lastCrossedIdx < i && trk.sectors[srcIdx].valid) {
          hud_pure::GateLine2D effSec = S.trackReverseDir
                                            ? flipGate180(trk.sectors[srcIdx])
                                            : trk.sectors[srcIdx];
          float crossT = S.elapsedSec, frac = 1.0f;
          if (hud_pure::checkGateCrossing2D(prevLat, prevLon, prevT, curLat,
                                            curLon, S.elapsedSec, effSec,
                                            crossT, frac, secExtraW)) {
            if (useGnssLapTime) {
              const double secGnssSec = hud_pure::interpEpochTimeDouble(
                  prevEpochSec, curEpochSec, frac);
              const float gnssCumSec =
                  max(0.05f, (float)(secGnssSec - lapStartGnssSec_));
              scoreSector(i, gnssCumSec, secGnssSec, true);
            } else {
              scoreSector(i, crossT, 0.0, false);
            }
          }
        }
      }
    }

    auto finalizeMicroSectors = [&](float distLimitM, float totalLenM,
                                    float curElapsed) {
      float segLen = totalLenM / 12.0f;
      if (segLen < 1.0f)
        return;
      float pMicroThresh =
          max(0.02f, getPurpleDeltaThresholdSec(TYPE_TRACK) / 12.0f);
      int completedCount = min(12, (int)floorf((distLimitM + 1e-4f) / segLen));
      bool hasPrevLapRef = (S.lapNum > 1 && prevLapSec_ > 0.0f);
      for (int m = 0; m < completedCount; m++) {
        if (S.f1MicroSectors[m] != 0)
          continue;
        float boundaryM = (float)(m + 1) * segLen;
        float crossSec =
            (boundaryM >= distLimitM - 0.01f)
                ? curElapsed
                : hud_pure::interpLinearClamped(prevStepElapsedSec_, curElapsed,
                                                prevStepDistM_, distLimitM,
                                                boundaryM, 0.001f);
        microSplitSec_[m] = crossSec;
        float prevCrossSec = (m == 0) ? 0.0f : microSplitSec_[m - 1];
        float segSec = max(0.05f, crossSec - prevCrossSec);
        if (S.track.curLapFlag == LAP_VALID) {
          S.f1MicroSectors[m] = hud_pure::scoreMicroSector(
              segSec, hasPrevLapRef, hasBestMicro_[m], bestMicroSec_[m],
              pMicroThresh);
        } else {
          bool tmpHasBest = hasBestMicro_[m];
          float tmpBest = bestMicroSec_[m];
          S.f1MicroSectors[m] = hud_pure::scoreMicroSector(
              segSec, hasPrevLapRef, tmpHasBest, tmpBest, pMicroThresh);
        }
      }
    };

    if (stageLenM > 10.0f) {
      finalizeMicroSectors(S.distMeters, stageLenM, S.elapsedSec);

      const int nSecGates = min((int)trk.sectorCount, 2);
      for (int i = 0; i < 2; i++) {
        const int srcIdx =
            (nSecGates > 0 && S.trackReverseDir) ? (nSecGates - 1 - i) : i;
        const bool hasGpsGateForSec =
            (!S.demoSimOn && gpsValid && i < nSecGates && srcIdx >= 0 &&
             srcIdx < 2 && trk.sectors[srcIdx].valid);
        if (!hasGpsGateForSec) {
          float splitM = stageLenM * ((float)(i + 1) / 3.0f);
          if (S.distMeters >= splitM && S.track.lastCrossedIdx < i) {
            if (useGnssLapTime && hasPrevStepGnss_ &&
                curEpochSec >= prevStepGnssSec_) {
              const float dSpan = S.distMeters - prevStepDistM_;
              const float dFrac =
                  (dSpan > 1e-4f)
                      ? constrain((splitM - prevStepDistM_) / dSpan, 0.0f, 1.0f)
                      : 1.0f;
              const double secGnssSec = hud_pure::interpEpochTimeDouble(
                  prevStepGnssSec_, curEpochSec, dFrac);
              const float gnssCumSec =
                  max(0.05f, (float)(secGnssSec - lapStartGnssSec_));
              scoreSector(i, gnssCumSec, secGnssSec, true);
            } else {
              float crossSec = hud_pure::interpLinearClamped(
                  prevStepElapsedSec_, S.elapsedSec, prevStepDistM_,
                  S.distMeters, splitM, 0.001f);
              scoreSector(i, crossSec, 0.0, false);
            }
          }
        }
      }
    }

    // 5. Auto-detect upcoming synthetic Braking Marker Zones (Demo Sim only)
    if (S.demoSimOn) {
      static constexpr float F1_TURN_STEP_M = 180.0f;
      if (!S.track.brakeBoardActive) {
        for (int t = 0; t < 32; t++) {
          int modTurn = t % 6;
          if (modTurn != 0 && modTurn != 2)
            continue;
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

    // 6. Continuous Start/Finish Line Crossing with Racetrack State Validation
    // Allow immediate S/F detection on LAP_OUTLAP even <4s after crossing a
    // pit-exit located just upstream of Start/Finish.
    float sfCrossT = S.elapsedSec;
    float sfFrac = 1.0f;
    double sfCrossGnssSec = curEpochSec;
    bool sfHasGnssCross = false;
    bool lineGateHit = false;
    hud_pure::SfCrossingDecision sfDecision = hud_pure::SF_REJECT;
    const float minSfArmSec = (S.track.curLapFlag == LAP_OUTLAP) ? 0.20f : 4.0f;
    if (trk.sf.valid && !S.demoSimOn) {
      customGateHit = false;
    }
    const bool sfFixOk = gateFixOk && (hAccM <= 0.0f || hAccM <= 6.0f);
    if (!customGateHit && sfFixOk && trk.sf.valid &&
        S.elapsedSec > minSfArmSec && sfCooldownSec_ <= 0.0f) {
      float prevT = max(0.0f, S.elapsedSec - segDt);
      hud_pure::GateLine2D effSf =
          S.trackReverseDir ? flipGate180(trk.sf) : trk.sf;
      const float sfExtraW =
          (!S.track.inPitLane && !lastSurf_.inPitCorridor)
              ? constrain(1.0f + 0.5f * posUncertM, 1.0f, 3.5f)
              : 0.0f;
      if (hud_pure::checkGateCrossing2D(prevLat, prevLon, prevT, curLat, curLon,
                                        S.elapsedSec, effSf, sfCrossT, sfFrac,
                                        sfExtraW)) {
        const float carHeadDeg =
            S.poseFusedOk ? S.fusedHeadingDeg : S.gpsHeadingDeg;
        float estOverS = max(0.0f, S.elapsedSec - sfCrossT);
        float estLapTime = max(0.5f, S.elapsedSec - estOverS);
        double candGnssSec = curEpochSec;
        if (useGnssLapTime) {
          candGnssSec = hud_pure::interpEpochTimeDouble(prevEpochSec,
                                                        curEpochSec, sfFrac);
          estOverS = max(0.0f, (float)(curEpochSec - candGnssSec));
          estLapTime = max(0.5f, (float)(candGnssSec - lapStartGnssSec_));
        }
        const float estLapDist =
            max(0.0f, S.distMeters - estOverS * max(2.0f, liveSpdKph / 3.6f));
        sfDecision = hud_pure::evaluateStartFinishCrossing(
            S.track.inPitLane, lastSurf_, liveSpdKph, effSf.hasHeading,
            carHeadDeg, effSf.headingDeg, false,
            S.track.curLapFlag == LAP_OUTLAP, S.track.curLapFlag == LAP_INLAP,
            onTrackDistM_, onTrackSec_, estLapDist, estLapTime, stageLenM,
            trk.validGpsSectorCount > 0, S.track.lastCrossedIdx,
            pitExitArmedForSf_, posUncertM);
        if (sfDecision != hud_pure::SF_REJECT) {
          lineGateHit = true;
          if (useGnssLapTime) {
            sfCrossGnssSec = candGnssSec;
            sfHasGnssCross = true;
          }
        }
      }
    }
    if (customGateHit && (S.track.inPitLane || lastSurf_.inPitCorridor)) {
      customGateHit = false;
    }

    const bool hasTrackJsonSf = (!S.demoSimOn && trk.sf.valid);
    const bool deferFreeGpsLap =
        hasTrackJsonSf || (S.stageIdx == 0 && !S.demoSimOn &&
                           ((!S.freeGateSeparated && S.customGateValid[0]) ||
                            (S.freeGateSeparated && S.customFinValid[0])));

    if (customGateHit || lineGateHit ||
        (!deferFreeGpsLap && S.distMeters >= stageLenM)) {
      float vms = max(2.0f, liveSpdKph / 3.6f);
      float overM = 0.0f;
      float overS = 0.0f;
      if (lineGateHit) {
        overS = sfHasGnssCross
                    ? max(0.0f, (float)(curEpochSec - sfCrossGnssSec))
                    : max(0.0f, S.elapsedSec - sfCrossT);
        overM = overS * vms;
        sfCooldownSec_ = 4.5f;
      } else if (customGateHit) {
        sfCooldownSec_ = 4.5f;
        if (useGnssLapTime) {
          sfCrossGnssSec = curEpochSec;
          sfHasGnssCross = true;
          overS = 0.0f;
        }
      } else {
        overM = max(0.0f, S.distMeters - stageLenM);
        overS = min(dt, overM / vms);
        if (useGnssLapTime) {
          sfCrossGnssSec = curEpochSec - (double)overS;
          sfHasGnssCross = true;
        }
      }
      float lapTime =
          (sfHasGnssCross && hasLapStartGnss_)
              ? max(1.5f, (float)(sfCrossGnssSec - lapStartGnssSec_))
              : max(1.5f, S.elapsedSec - overS);
      float lapDistM = (customGateHit || lineGateHit)
                           ? max(1.0f, S.distMeters - overM)
                           : max(1.0f, stageLenM);

      float avgHdop = (S.track.lapHdopCnt > 0)
                          ? (S.track.lapHdopSum / (float)S.track.lapHdopCnt)
                          : hdop;
      LapFlag finalFlag = S.track.curLapFlag;
      pitExitArmedForSf_ = false;
      pitExitArmedDistM_ = 0.0f;

      // When Pit Exit is located upstream of Start/Finish (short roll-out
      // < 35% of circuit length), roll seamlessly straight into Timed Lap 1
      // (LAP_VALID) at S/F without logging a junk 3-second outlap row or
      // burning a lap number.
      const float shortRollMaxM = max(250.0f, 0.35f * max(300.0f, stageLenM));
      if (finalFlag == LAP_OUTLAP &&
          sfDecision != hud_pure::SF_PIT_INLAP_FINISH &&
          sfDecision != hud_pure::SF_SHORTCUT_INVALID &&
          lapDistM < shortRollMaxM) {
        S.track.lastLapFlag = LAP_OUTLAP;
        S.track.lapHoldNo = 0;
        S.track.lapHoldSec = 0.0f;
        S.track.lapHoldKind = 0;
        AudioEngine::instance().enqueueTone(1320, 65, 0.35f, 1, 35, false);
        AudioEngine::instance().enqueueTone(1760, 100, 0.42f, 1, 0, false);
        char goMsg[40];
        snprintf(goMsg, sizeof(goMsg),
                 S.uiLang == LANG_ES ? "CRONO INICIADO · VUELTA L%02u!"
                                     : "TIMED LAP STARTED · L%02u GO!",
                 (unsigned)max<uint8_t>(1U, S.lapNum));
        showHudToast(goMsg, COLOR_EMERALD_BRIGHT, 1800);
        hudTriggerLapSyncMarker(max<uint8_t>(1U, S.lapNum), millis());
        hudNotifyCamEvent(CAM_EVT_LAP_SPLIT);
        S.distMeters = overM;
        S.elapsedSec = overS;
        S.runStartUs = esp_timer_get_time() -
                       (int64_t)llround((double)max(0.0f, overS) * 1000000.0);
        S.deltaSec = 0.0f;
        for (int i = 0; i < 5; i++)
          S.splitTimes[i] = 0.0f;
        resetLapRun(false);
        if (sfHasGnssCross) {
          lapStartGnssSec_ = sfCrossGnssSec;
          hasLapStartGnss_ = true;
          prevStepGnssSec_ = curEpochSec;
          hasPrevStepGnss_ = true;
        }
        S.track.curLapFlag = LAP_VALID;
        if (curTrace_ && traceCap_ > 0) {
          curTrace_[0] = {overM, overS, liveSpdKph,
                          (gpsValid && !S.demoSimOn) ? traceLat : 0.0,
                          (gpsValid && !S.demoSimOn) ? traceLon : 0.0};
          curCount_ = 1;
          lastSampleDist_ = overM;
        }
        return;
      }

      if (sfDecision == hud_pure::SF_PIT_INLAP_FINISH) {
        finalFlag = LAP_INLAP;
      } else if (sfDecision == hud_pure::SF_SHORTCUT_INVALID &&
                 !laxFriendsFree) {
        finalFlag = LAP_INVALID;
      } else if (finalFlag == LAP_VALID && !S.demoSimOn &&
                 (avgHdop > (laxFriendsFree ? 6.0f : 4.2f) ||
                  lapTime < 8.0f)) {
        finalFlag = LAP_INVALID;
      }
      S.track.lastLapFlag = finalFlag;

      finalizeMicroSectors(lapDistM, max(lapDistM, stageLenM), lapTime);

      if (S.lastFinishSec > 0.1f) {
        S.track.prevLastLapSec = S.lastFinishSec;
      }
      S.lastFinishSec = lapTime;
      S.lastFinishDelta =
          (S.track.bestLapSec > 0.0f) ? (lapTime - S.track.bestLapSec) : 0.0f;
      if (finalFlag == LAP_OUTLAP) {
        S.track.lapHoldNo = 0;
        S.track.lapHoldSec = 0.0f;
        S.track.lapHoldKind = 0;
      } else {
        S.track.lapHoldNo = S.lapNum;
        S.track.lapHoldSec =
            (float)constrain((int)g_granularCfg.lapHoldDurSec, 2, 8);
      }

      if (S.track.lastCrossedIdx < 2) {
        const bool prevSplitCrossed = (S.splitTimes[1] > 0.0f);
        S.splitTimes[2] = lapTime;
        if (!prevSplitCrossed) {
          S.track.curSec[2] = 0.0f;
          S.track.curSecState[2] = 0;
        } else {
          float secDur =
              (sfHasGnssCross && hasSecCrossGnss_[1])
                  ? max(0.5f, (float)(sfCrossGnssSec - secCrossGnssSec_[1]))
                  : max(0.5f, lapTime - S.splitTimes[1]);
          S.track.curSec[2] = secDur;
          bool isValid = (finalFlag == LAP_VALID);
          bool beatOverall = (S.track.overallBestSec[2] <= 0.0f ||
                              secDur < S.track.overallBestSec[2] - 0.02f);
          bool beatDriver = (S.track.bestSec[2] <= 0.0f ||
                             secDur < S.track.bestSec[2] - 0.02f);
          if (isValid && beatOverall) {
            S.track.curSecState[2] = 2; // Purple (overall sector record)
          } else if (isValid &&
                     (beatDriver || (S.track.bestSec[2] > 0.0f &&
                                     secDur <= S.track.bestSec[2] + 0.25f))) {
            S.track.curSecState[2] = 1; // Green
          } else {
            S.track.curSecState[2] = 3; // Amber
          }
        }
      }

      // Only seed a reference trace from a valid timed lap (never from
      // Outlap/Inlap/Invalid so Lap 1 never compares against pit-exit speed).
      const double endLat = (gpsValid && !S.demoSimOn) ? traceLat : 0.0;
      const double endLon = (gpsValid && !S.demoSimOn) ? traceLon : 0.0;
      float prevOvBest = S.track.overallBestLapSec;
      float prevDrvBest = S.track.bestLapSec;
      bool isDrvBest = (finalFlag == LAP_VALID) &&
                       (prevDrvBest <= 0.0f || lapTime < prevDrvBest);
      bool isOvBest = (finalFlag == LAP_VALID) &&
                      (prevOvBest <= 0.0f || lapTime < prevOvBest);
      const bool needSeedRef =
          (finalFlag == LAP_VALID && (!hasRealRef_ || refCount_ < 2));

      if (needSeedRef || isDrvBest || isOvBest) {
        appendTraceEndpoint(lapDistM, lapTime, liveSpdKph, endLat, endLon);
      }
      if (needSeedRef || isDrvBest) {
        commitCurTraceAsReference(lapDistM, lapTime);
        storeDriverRefInRivalCache(actDrvIdx, curTrace_, curCount_, lapDistM,
                                   lapTime);
      }
      if (isDrvBest) {
        const uint8_t stIdx = (S.stageIdx < STAGE_COUNT) ? S.stageIdx : 0;
        S.bestTimeSec[stIdx] = lapTime;
      }
      if (isOvBest) {
        commitCurTraceAsOverallReference(lapDistM, lapTime);
      }
      if (!S.demoSimOn && finalFlag == LAP_VALID &&
          (needSeedRef || isOvBest || isDrvBest) && trk.id[0]) {
        TrackSessionManager::instance().stagePersistedTrackRef(
            trk.id, S.trackReverseDir, curTrace_, curCount_, lapDistM, lapTime);
      }

      if (finalFlag == LAP_OUTLAP) {
        S.track.lapHoldKind = 0;
        AudioEngine::instance().enqueueTone(1320, 65, 0.35f, 1, 35, false);
        AudioEngine::instance().enqueueTone(1760, 100, 0.42f, 1, 0, false);
        showHudToast(S.uiLang == LANG_ES ? "CRONO INICIADO · VUELTA L01!"
                                         : "TIMED LAP STARTED · L01 GO!",
                     COLOR_EMERALD_BRIGHT, 1800);
      } else if (isOvBest) {
        S.track.lapHoldKind = 2; // Purple: new overall best ONLY
        AudioEngine::instance().enqueueTone(1950, 120, 0.45f, 3, 60, false);
      } else if (isDrvBest || (finalFlag == LAP_VALID && prevLapSec_ > 0.0f &&
                               lapTime <= prevLapSec_)) {
        S.track.lapHoldKind =
            1; // Green: new driver best OR faster/equal vs previous lap
        AudioEngine::instance().enqueueTone(1500, 90, 0.35f, isDrvBest ? 2 : 1,
                                            60, false);
      } else {
        S.track.lapHoldKind = 3; // Red: slower or non-valid lap
      }
      prevLapSec_ = lapTime;

      CompletedLapSummary lapSum = {};
      lapSum.lapNum = S.lapNum;
      lapSum.lapSec = lapTime;
      lapSum.sec[0] = S.track.curSec[0];
      lapSum.sec[1] = S.track.curSec[1];
      lapSum.sec[2] = S.track.curSec[2];
      lapSum.topSpeedKph = S.track.lapTopSpeedKph;
      lapSum.minApexKph =
          (S.track.lapMinApexKph < 900.0f && S.track.lapMinApexKph > 0.0f)
              ? S.track.lapMinApexKph
              : S.speedKph;
      lapSum.maxRpm = S.track.lapMaxRpm;
      lapSum.maxLatG = S.track.lapMaxLatG;
      lapSum.maxLonG = S.track.lapMaxLonG;
      lapSum.avgHdop = avgHdop;
      lapSum.flag = finalFlag;
      const uint32_t lapSyncMs = millis();
      hud_pure::formatLapSyncCode(lapSum.lapNum, lapSyncMs, lapSum.syncCode,
                                  sizeof(lapSum.syncCode));

      float prevRankBests[MAX_DRIVER_PROFILES];
      for (uint8_t i = 0; i < MAX_DRIVER_PROFILES; i++) {
        prevRankBests[i] = S.drivers[i].bestLapSec;
      }

      TrackSessionManager::instance().applyCompletedLapToStateLocked(S, lapSum);

      if (finalFlag == LAP_VALID) {
        float newRankBests[MAX_DRIVER_PROFILES];
        for (uint8_t i = 0; i < MAX_DRIVER_PROFILES; i++) {
          newRankBests[i] = S.drivers[i].bestLapSec;
        }
        const hud_pure::OvertakeResult ov = hud_pure::detectOvertakeOnLap(
            prevRankBests, newRankBests, MAX_DRIVER_PROFILES, actDrvIdx);
        if (ov.climbed) {
          S.track.overtakeBannerSec = 3.5f;
          S.track.overtakeNewPos = ov.newPos;
          S.track.overtakeGain = ov.posGain;
          S.track.overtakeMarginSec = ov.marginSec;
          if (ov.beatenDriverIdx < MAX_DRIVER_PROFILES &&
              S.drivers[ov.beatenDriverIdx].tag[0]) {
            strlcpy(S.track.overtakeBeatenTag,
                    S.drivers[ov.beatenDriverIdx].tag,
                    sizeof(S.track.overtakeBeatenTag));
          } else {
            S.track.overtakeBeatenTag[0] = '\0';
          }
          if (!isOvBest) {
            // Celebratory rising overtake arpeggio when passing a friend!
            AudioEngine::instance().enqueueTone(1320, 65, 0.36f, 1, 25, false);
            AudioEngine::instance().enqueueTone(1760, 110, 0.44f, 1, 0, false);
          }
        }
      }

      hudOnLapCompleted(lapSum);
      hudNotifyCamEvent((isOvBest || isDrvBest) ? CAM_EVT_BEST_LAP
                                                : CAM_EVT_LAP_SPLIT);

      // Seamlessly roll into next lap carrying interpolated overflow
      // time/distance!
      uint16_t nextLap =
          S.drivers[S.activeDriverIdx % MAX_DRIVER_PROFILES].stintLapNum;
      S.lapNum = (uint8_t)constrain((int)(nextLap > 0 ? nextLap : 1), 1, 255);
      hudTriggerLapSyncMarker(S.lapNum, lapSyncMs);
      S.distMeters = overM;
      S.elapsedSec = overS;
      S.runStartUs = esp_timer_get_time() -
                     (int64_t)llround((double)max(0.0f, overS) * 1000000.0);
      S.deltaSec = 0.0f;
      for (int i = 0; i < 5; i++)
        S.splitTimes[i] = 0.0f;
      if (sfDecision == hud_pure::SF_PIT_INLAP_FINISH) {
        S.track.inPitLane = true;
      }
      resetLapRun();
      if (sfHasGnssCross) {
        lapStartGnssSec_ = sfCrossGnssSec;
        hasLapStartGnss_ = true;
        prevStepGnssSec_ = curEpochSec;
        hasPrevStepGnss_ = true;
      }
      if (sfDecision == hud_pure::SF_PIT_INLAP_FINISH) {
        // Stay in OUTLAP while inside pit lane — timed lap only starts after
        // exiting pit lane and crossing S/F on the main track!
        S.track.curLapFlag = LAP_OUTLAP;
      } else if (sfDecision == hud_pure::SF_SHORTCUT_INVALID) {
        showHudToast(S.uiLang == LANG_ES ? "ATAJO · VUELTA INVÁLIDA"
                                         : "SHORTCUT · LAP INVALID",
                     COLOR_RED, 1600);
      }
      if (curTrace_ && traceCap_ > 0) {
        curTrace_[0] = {overM, overS, liveSpdKph,
                        (gpsValid && !S.demoSimOn) ? traceLat : 0.0,
                        (gpsValid && !S.demoSimOn) ? traceLon : 0.0};
        curCount_ = 1;
        lastSampleDist_ = overM;
      }
      return;
    }

    prevStepDistM_ = S.distMeters;
    prevStepElapsedSec_ = S.elapsedSec;
    if (gnssClockOk) {
      prevStepGnssSec_ = curEpochSec;
      hasPrevStepGnss_ = true;
    } else {
      hasPrevStepGnss_ = false;
    }
  }

  static void renderBrakeMarkerPopup(LGFX_Sprite &c, const HUDState &st = S) {
    if (!st.demoSimOn || !st.track.brakeBoardActive || st.activeView != 1)
      return;
    float distLeft = st.track.brakeTargetMeters - st.distMeters;
    if (distLeft <= 0.0f || distLeft > 160.0f)
      return;

    const bool isEs = (st.uiLang == LANG_ES);
    auto nc = [&](uint16_t col) -> uint16_t {
      return hudCol(col, st.nightStageOn);
    };
    uint16_t accent = (distLeft <= 60.0f) ? nc(COLOR_RED) : nc(COLOR_AMBER);

    // Compact horizontal banner pill between hero timer (y=72..242) and
    // tri-strip (y=290..450)
    c.fillRoundRect(110, 244, 380, 42, 8, COLOR_BG);
    c.drawRoundRect(110, 244, 380, 42, 8, accent);

    c.fillRoundRect(113, 247, 128, 30, 5, accent);
    hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, st.track.brakeTurnLabel, 118),
                  st.track.brakeTurnLabel, 177, 254, COLOR_BG, accent, 1);

    char mBuf[16], gBuf[12];
    snprintf(mBuf, sizeof(mBuf), (distLeft <= 55.0f) ? "%dm!" : "%dm",
             (int)roundf(distLeft));
    snprintf(gBuf, sizeof(gBuf), "%s%u", isEs ? "M" : "G",
             (unsigned)st.track.brakeApexGear);

    hudDrawAaText(c, FONT_UI_XL, mBuf, 312, 248, accent, COLOR_BG, 1);

    c.fillRoundRect(426, 247, 60, 30, 5, COLOR_PANEL);
    c.drawRoundRect(426, 247, 60, 30, 5, COLOR_BORDER);
    hudDrawAaText(c, FONT_UI_MD, gBuf, 456, 253, nc(COLOR_WHITE), COLOR_PANEL,
                  1);

    int barW = constrain((int)((distLeft / 155.0f) * 372.0f), 6, 372);
    c.fillRect(114, 280, 372, 4, COLOR_DARK_GRAY);
    c.fillRect(114, 280, barW, 4, accent);
  }

private:
  size_t refMatchIdx_ = 0;
  float refProgressDistM_ = 0.0f;
  bool hasSpatialMatch_ = false;
  uint8_t lastResolvedRivalIdx_ = 255;
  static constexpr uint8_t MAX_RIVAL_SLOTS = 6;
  static constexpr size_t MAX_RIVAL_TRACE_PTS = 512;
  struct DriverRefSlot {
    bool valid = false;
    uint8_t driverIdx = 255;
    size_t count = 0;
    float lapLenM = 0.0f;
    float lapTimeSec = 0.0f;
    RefTracePt *pts = nullptr;
  };
  DriverRefSlot rivalSlots_[MAX_RIVAL_SLOTS] = {};
  char rivalCacheTrackKey_[28] = "";
  double lapStartGnssSec_ = 0.0;
  bool hasLapStartGnss_ = false;
  double secCrossGnssSec_[2] = {0.0, 0.0};
  bool hasSecCrossGnss_[2] = {false, false};
  double prevStepGnssSec_ = 0.0;
  bool hasPrevStepGnss_ = false;

  static hud_pure::GateLine2D flipGate180(const hud_pure::GateLine2D &g) {
    hud_pure::GateLine2D rev = g;
    rev.headingDeg = fmodf(g.headingDeg + 180.0f, 360.0f);
    if (rev.headingDeg < 0.0f)
      rev.headingDeg += 360.0f;
    return rev;
  }
  TrackProEngine() = default;
  static constexpr size_t MAX_TRACE_PTS = 2048;
  struct LocalShapePt {
    float xM;
    float yM;
    uint8_t halfLeftDm;
    uint8_t halfRightDm;
  };
  struct LocalPitPt {
    float xM;
    float yM;
  };
  TrackShapePt *shapeCache_ = nullptr;
  LocalShapePt *shapeLocalCache_ = nullptr;
  PitShapePt *pitCache_ = nullptr;
  LocalPitPt *pitLocalCache_ = nullptr;
  uint16_t shapeCacheCount_ = 0;
  uint16_t pitCacheCount_ = 0;
  uint32_t shapeCacheRev_ = 0xFFFFFFFFUL;
  double shapeRefLat_ = 0.0;
  double shapeRefLon_ = 0.0;
  float shapeKLonM_ = 111320.0f;
  int32_t lastEdgeSegIdx_ = -1;
  float edgeEvalAccumSec_ = 0.04f;
  hud_pure::RoadEdgeEval lastEdgeEv_ = {};
  float offTrackSec_ = 0.0f;
  float onTrackSec_ = 0.0f;
  float onTrackDistM_ = 0.0f;
  float pitCorridorSec_ = 0.0f;
  float pitCorridorRecentSec_ = 0.0f;
  float pitExitClearSec_ = 0.0f;
  bool pitExitArmedForSf_ = false;
  float pitExitArmedDistM_ = 0.0f;
  hud_pure::TrackSurfaceClass lastSurf_ = {};

  void updateSurfaceAndPitState(const TrackGateSpec &trk, double prevLat,
                                double prevLon, double curLat, double curLon,
                                float segDt, float speedKph,
                                bool isRunningState, float hAccM = 0.0f,
                                float hdop = 0.0f,
                                bool trackLimSettled = true) {
    syncShapeCacheIfChanged();
    const bool useFused = S.poseFusedOk && !S.demoSimOn &&
                          !hud_pure::isNullIslandCoord(S.fusedLat, S.fusedLon);
    const double evalLat = useFused ? S.fusedLat : curLat;
    const double evalLon = useFused ? S.fusedLon : curLon;

    const bool hasShape =
        (shapeLocalCache_ != nullptr && shapeCacheCount_ >= 4);
    const bool hasPitPath = (pitLocalCache_ != nullptr && pitCacheCount_ >= 2);

    hud_pure::RoadEdgeEval edgeEv = {};
    if (hasShape) {
      edgeEv = evalRoadEdgeFast(evalLat, evalLon, trk.defaultHalfWidthM,
                                !trk.isStage);
    }
    lastEdgeEv_ = edgeEv;

    if (edgeEv.valid) {
      const float distL = edgeEv.halfLeftM + edgeEv.signedLatM;
      const float distR = edgeEv.halfRightM - edgeEv.signedLatM;
      S.track.edgeProxValid = true;
      if (distL <= distR) {
        S.track.edgeNearSide = -1;
        S.track.edgeNearDistM = distL;
        S.track.edgeHalfSpanM = edgeEv.halfLeftM;
      } else {
        S.track.edgeNearSide = 1;
        S.track.edgeNearDistM = distR;
        S.track.edgeHalfSpanM = edgeEv.halfRightM;
      }
    } else {
      S.track.edgeProxValid = false;
    }

    const float pitDistM =
        hasPitPath ? minDistToPitLocalMeters(evalLat, evalLon) : -1.0f;
    const hud_pure::TrackSurfaceClass surf = hud_pure::classifyTrackSurface(
        edgeEv.valid, edgeEv.valid ? edgeEv.distCenterM : 999.0f,
        edgeEv.valid ? edgeEv.excessM : 999.0f, hasPitPath && pitDistM >= 0.0f,
        pitDistM, trk.pitWidthM, S.pitLaneDetectOn, S.track.inPitLane);
    lastSurf_ = surf;
    S.track.onMainTrack = surf.onMainTrack;

    // Pit-In / Pit-Out 2D directional gates + hardened pit-lane corridor
    if (!S.pitLaneDetectOn) {
      S.track.inPitLane = false;
      pitCorridorSec_ = 0.0f;
      pitCorridorRecentSec_ = 0.0f;
      pitExitClearSec_ = 0.0f;
      pitExitArmedForSf_ = false;
      pitExitArmedDistM_ = 0.0f;
    } else {
      if (surf.inPitCorridor) {
        pitCorridorRecentSec_ = 10.0f;
      } else if (pitCorridorRecentSec_ > 0.0f) {
        pitCorridorRecentSec_ = max(0.0f, pitCorridorRecentSec_ - segDt);
      }
      const float pitLimKph = (S.track.pitSpeedLimitKph > 0)
                                  ? (float)S.track.pitSpeedLimitKph
                                  : 60.0f;
      const float pitEntryMaxKph = max(85.0f, pitLimKph + 25.0f);
      const bool pitLowSpeed = (speedKph <= pitLimKph + 15.0f);
      const float maxPitHAccM = pitLowSpeed ? 5.0f : 3.5f;
      const float maxPitHdop = pitLowSpeed ? 4.5f : 2.4f;
      const bool pitQualityOk = trackLimSettled &&
                                (hAccM <= 0.0f || hAccM <= maxPitHAccM) &&
                                (hdop <= 0.0f || hdop <= maxPitHdop);

      bool pitGateHandled = false;
      if (pitGateCooldownSec_ <= 0.0f &&
          (trk.pitIn.valid || trk.pitOut.valid)) {
        const float prevT =
            isRunningState ? max(0.0f, S.elapsedSec - segDt) : 0.0f;
        const float curT = isRunningState ? S.elapsedSec : segDt;
        const hud_pure::GateLine2D effPitIn =
            S.trackReverseDir ? flipGate180(trk.pitOut) : trk.pitIn;
        const hud_pure::GateLine2D effPitOut =
            S.trackReverseDir ? flipGate180(trk.pitIn) : trk.pitOut;
        float pitCrossT = curT, pitFrac = 1.0f;

        const bool pitInSurfaceOk =
            (!surf.hasShape || surf.mainExcessM > 0.8f ||
             (surf.hasPitPath && surf.pitDistM + 1.0f < surf.mainCenterDistM)) &&
            (speedKph <= pitEntryMaxKph + 25.0f);

        if (!S.track.inPitLane && pitQualityOk && pitInSurfaceOk &&
            effPitIn.valid &&
            hud_pure::checkGateCrossing2D(prevLat, prevLon, prevT, curLat,
                                          curLon, curT, effPitIn, pitCrossT,
                                          pitFrac, 0.5f)) {
          S.track.inPitLane = true;
          pitGateCooldownSec_ = 4.0f;
          pitCorridorSec_ = 0.5f;
          pitExitClearSec_ = 0.0f;
          pitExitArmedForSf_ = false;
          pitExitArmedDistM_ = 0.0f;
          offTrackSec_ = 0.0f;
          onTrackSec_ = 0.0f;
          onTrackDistM_ = 0.0f;
          pitGateHandled = true;
          if (isRunningState && S.track.curLapFlag == LAP_VALID) {
            S.track.curLapFlag = LAP_INLAP;
          }
          AudioEngine::instance().enqueueTone(980, 70, 0.32f, 2, 40, false);
          showHudToast(S.uiLang == LANG_ES ? "ENTRADA BOX · INLAP"
                                           : "PIT IN · INLAP",
                       COLOR_CYAN, 1600);
        } else if ((S.track.inPitLane ||
                    (pitCorridorRecentSec_ > 0.0f &&
                     speedKph <= pitEntryMaxKph)) &&
                   effPitOut.valid &&
                   hud_pure::checkGateCrossing2D(
                       prevLat, prevLon, prevT, curLat, curLon, curT, effPitOut,
                       pitCrossT, pitFrac, 2.0f)) {
          const bool wasInPit = S.track.inPitLane;
          S.track.inPitLane = false;
          pitGateCooldownSec_ = 4.0f;
          pitCorridorSec_ = 0.0f;
          pitCorridorRecentSec_ = 0.0f;
          pitExitClearSec_ = 0.0f;
          pitExitArmedForSf_ = true;
          pitExitArmedDistM_ = 0.0f;
          offTrackSec_ = 0.0f;
          pitGateHandled = true;
          if (isRunningState) {
            S.track.curLapFlag = LAP_OUTLAP;
            if (wasInPit) {
              S.elapsedSec = 0.0f;
              S.runStartUs = esp_timer_get_time();
              S.distMeters = 0.0f;
              prevStepDistM_ = 0.0f;
              prevStepElapsedSec_ = 0.0f;
              S.track.lastCrossedIdx = -1;
              for (int k = 0; k < 5; k++)
                S.splitTimes[k] = 0.0f;
            }
          }
          AudioEngine::instance().enqueueTone(1480, 70, 0.32f, 2, 40, false);
          showHudToast(S.uiLang == LANG_ES ? "SALIDA BOX · OUTLAP"
                                           : "PIT OUT · OUTLAP",
                       COLOR_EMERALD, 1600);
        }
      }

      if (!pitGateHandled) {
        if (surf.inPitCorridor) {
          const bool flyingLap =
              (isRunningState && S.track.curLapFlag == LAP_VALID);
          const bool corridorEntryOk =
              S.track.inPitLane ||
              (pitQualityOk &&
               (!flyingLap || ((!surf.hasShape || surf.mainExcessM > 1.5f) &&
                               speedKph <= pitEntryMaxKph)));
          if (corridorEntryOk) {
            pitCorridorSec_ = min(10.0f, pitCorridorSec_ + segDt);
          } else {
            // Unsettled GNSS or racing speed: decay so jitter never ratchets
            pitCorridorSec_ = max(0.0f, pitCorridorSec_ - segDt * 2.0f);
          }
          pitExitClearSec_ = 0.0f;
          const float enterDwellSec =
              flyingLap ? (trk.pitIn.valid ? 2.0f : 1.4f) : 0.60f;
          if (!S.track.inPitLane && pitCorridorSec_ >= enterDwellSec) {
            S.track.inPitLane = true;
            pitExitArmedForSf_ = false;
            pitExitArmedDistM_ = 0.0f;
            offTrackSec_ = 0.0f;
            onTrackSec_ = 0.0f;
            onTrackDistM_ = 0.0f;
            if (isRunningState && S.track.curLapFlag == LAP_VALID) {
              S.track.curLapFlag = LAP_INLAP;
              AudioEngine::instance().enqueueTone(980, 70, 0.32f, 2, 40, false);
              showHudToast(S.uiLang == LANG_ES ? "BOXES · INLAP"
                                               : "PIT LANE · INLAP",
                           COLOR_CYAN, 1600);
            }
          }
        } else {
          pitCorridorSec_ = 0.0f;
          if (S.track.inPitLane && surf.onMainTrack) {
            const bool clearlyOnMain =
                !surf.hasPitPath ||
                (surf.pitDistM > surf.pitHalfWidthM + 1.5f) ||
                (edgeEv.valid && edgeEv.excessM <= 1.5f &&
                 edgeEv.distCenterM + 1.5f < surf.pitDistM);
            if (clearlyOnMain && speedKph >= 15.0f) {
              pitExitClearSec_ = min(10.0f, pitExitClearSec_ + segDt);
              if (pitExitClearSec_ >= 0.25f) {
                S.track.inPitLane = false;
                pitExitClearSec_ = 0.0f;
                pitExitArmedForSf_ = true;
                pitExitArmedDistM_ = 0.0f;
                offTrackSec_ = 0.0f;
                if (isRunningState) {
                  S.track.curLapFlag = LAP_OUTLAP;
                  S.elapsedSec = 0.0f;
                  S.runStartUs = esp_timer_get_time();
                  S.distMeters = 0.0f;
                  prevStepDistM_ = 0.0f;
                  prevStepElapsedSec_ = 0.0f;
                  S.track.lastCrossedIdx = -1;
                  AudioEngine::instance().enqueueTone(1480, 70, 0.32f, 2, 40,
                                                      false);
                  showHudToast(S.uiLang == LANG_ES ? "SALIDA BOX · OUTLAP"
                                                   : "PIT OUT · OUTLAP",
                               COLOR_EMERALD, 1600);
                }
              }
            } else {
              pitExitClearSec_ = 0.0f;
            }
          } else {
            pitExitClearSec_ = 0.0f;
          }
        }
      }
    }

    if (pitExitArmedForSf_) {
      if (S.track.inPitLane || surf.inPitCorridor || surf.farOffTrack) {
        pitExitArmedForSf_ = false;
        pitExitArmedDistM_ = 0.0f;
      } else if (speedKph >= 5.0f) {
        pitExitArmedDistM_ += (speedKph / 3.6f) * segDt;
        if (pitExitArmedDistM_ > 600.0f) {
          pitExitArmedForSf_ = false;
          pitExitArmedDistM_ = 0.0f;
        }
      }
    }

    // Continuous main-track approach accumulator (prevents starting a lap
    // straight from paddock/off-track across S/F)
    if (S.track.inPitLane || surf.inPitCorridor || surf.farOffTrack) {
      onTrackSec_ = 0.0f;
      onTrackDistM_ = 0.0f;
    } else if (surf.onMainTrack && speedKph >= 8.0f) {
      onTrackSec_ = min(60.0f, onTrackSec_ + segDt);
      onTrackDistM_ = min(5000.0f, onTrackDistM_ + (speedKph / 3.6f) * segDt);
    } else if (surf.hasShape && surf.mainExcessM > 8.0f) {
      onTrackSec_ = max(0.0f, onTrackSec_ - segDt * 2.0f);
      onTrackDistM_ = max(0.0f, onTrackDistM_ - 25.0f * segDt);
    }
  }

  float minDistToPitLocalMeters(double curLat, double curLon) const {
    if (!pitLocalCache_ || pitCacheCount_ < 2 || !isfinite(curLat) ||
        !isfinite(curLon) || hud_pure::isNullIslandCoord(curLat, curLon))
      return -1.0f;
    const float carX = (float)((curLon - shapeRefLon_) * (double)shapeKLonM_);
    const float carY = (float)((curLat - shapeRefLat_) * 111132.0);
    float bestD2 = 1e18f;
    for (uint16_t i = 0; i + 1U < pitCacheCount_; i++) {
      const float vx = pitLocalCache_[i + 1U].xM - pitLocalCache_[i].xM;
      const float vy = pitLocalCache_[i + 1U].yM - pitLocalCache_[i].yM;
      const float len2 = vx * vx + vy * vy;
      const float dx = carX - pitLocalCache_[i].xM;
      const float dy = carY - pitLocalCache_[i].yM;
      float t = 0.0f;
      if (len2 > 1e-4f) {
        t = constrain((dx * vx + dy * vy) / len2, 0.0f, 1.0f);
      }
      const float rx = dx - t * vx;
      const float ry = dy - t * vy;
      const float d2 = rx * rx + ry * ry;
      if (d2 < bestD2)
        bestD2 = d2;
    }
    return (isfinite(bestD2) && bestD2 < 1e17f) ? sqrtf(bestD2) : -1.0f;
  }

  hud_pure::RoadEdgeEval evalRoadEdgeFast(double curLat, double curLon,
                                          float defaultHalfW, bool closedLoop) {
    hud_pure::RoadEdgeEval out = {};
    if (!shapeLocalCache_ || shapeCacheCount_ < 2 || !isfinite(curLat) ||
        !isfinite(curLon) || hud_pure::isNullIslandCoord(curLat, curLon))
      return out;
    const uint16_t segCount = (closedLoop && shapeCacheCount_ >= 3)
                                  ? shapeCacheCount_
                                  : (uint16_t)(shapeCacheCount_ - 1U);
    const float carX = (float)((curLon - shapeRefLon_) * (double)shapeKLonM_);
    const float carY = (float)((curLat - shapeRefLat_) * 111132.0);

    float bestD2 = 1e18f;
    int32_t bestSeg = 0;
    float bestT = 0.0f;
    float bestCross = 0.0f;

    auto evalSeg = [&](uint16_t i) {
      const LocalShapePt &a = shapeLocalCache_[i];
      const LocalShapePt &b = shapeLocalCache_[(i + 1U) % shapeCacheCount_];
      const float vx = b.xM - a.xM;
      const float vy = b.yM - a.yM;
      const float len2 = vx * vx + vy * vy;
      if (len2 <= 1e-4f)
        return;
      const float dx = carX - a.xM;
      const float dy = carY - a.yM;
      const float t = constrain((dx * vx + dy * vy) / len2, 0.0f, 1.0f);
      const float rx = dx - t * vx;
      const float ry = dy - t * vy;
      const float d2 = rx * rx + ry * ry;
      if (d2 < bestD2) {
        bestD2 = d2;
        bestSeg = (int32_t)i;
        bestT = t;
        bestCross = vx * ry - vy * rx;
      }
    };

    if (lastEdgeSegIdx_ >= 0 && lastEdgeSegIdx_ < (int32_t)segCount &&
        segCount > 40U) {
      for (int32_t off = -16; off <= 16; off++) {
        int32_t idx = lastEdgeSegIdx_ + off;
        if (closedLoop) {
          idx %= (int32_t)segCount;
          if (idx < 0)
            idx += (int32_t)segCount;
          evalSeg((uint16_t)idx);
        } else if (idx >= 0 && idx < (int32_t)segCount) {
          evalSeg((uint16_t)idx);
        }
      }
    }
    if (bestD2 > (35.0f * 35.0f)) {
      for (uint16_t i = 0; i < segCount; i++) {
        evalSeg(i);
      }
    }
    if (!isfinite(bestD2) || bestD2 >= 1e17f)
      return out;
    lastEdgeSegIdx_ = bestSeg;

    const float dist = sqrtf(bestD2);
    const LocalShapePt &ba = shapeLocalCache_[(uint16_t)bestSeg];
    const LocalShapePt &bb =
        shapeLocalCache_[((uint16_t)bestSeg + 1U) % shapeCacheCount_];
    const float defHW = max(2.0f, defaultHalfW);
    const float hlA =
        (ba.halfLeftDm > 0) ? ((float)ba.halfLeftDm * 0.1f) : defHW;
    const float hlB =
        (bb.halfLeftDm > 0) ? ((float)bb.halfLeftDm * 0.1f) : defHW;
    const float hrA =
        (ba.halfRightDm > 0) ? ((float)ba.halfRightDm * 0.1f) : defHW;
    const float hrB =
        (bb.halfRightDm > 0) ? ((float)bb.halfRightDm * 0.1f) : defHW;
    float hl = max(2.0f, hlA + bestT * (hlB - hlA));
    float hr = max(2.0f, hrA + bestT * (hrB - hrA));
    // 2D cross(segDir, toCar): + = left of travel (-signedLatM), - = right
    // (+signedLatM)
    float signedLat = (bestCross < 0.0f) ? dist : -dist;
    if (S.trackReverseDir) {
      signedLat = -signedLat;
      const float tmp = hl;
      hl = hr;
      hr = tmp;
    }
    const float distL = hl + signedLat;
    const float distR = hr - signedLat;

    out.valid = true;
    out.distCenterM = dist;
    out.signedLatM = signedLat;
    out.halfLeftM = hl;
    out.halfRightM = hr;
    out.excessM = max(-distL, -distR);
    return out;
  }

  void syncShapeCacheIfChanged() {
    if (!shapeCache_)
      return;
    const uint32_t rev = TrackSessionManager::instance().activeShapeRevision();
    if (rev == shapeCacheRev_)
      return;
    uint16_t nextShapeCnt = 0;
    uint16_t nextPitCnt = 0;
    uint32_t actualRev = rev;
    if (!TrackSessionManager::instance().copyActiveTrackShapeAndPit(
            shapeCache_, TrackSessionManager::MAX_TRACK_SHAPE_PTS, nextShapeCnt,
            pitCache_, pitCache_ ? TrackSessionManager::MAX_PIT_SHAPE_PTS : 0,
            nextPitCnt, &actualRev, 2)) {
      return;
    }
    shapeCacheCount_ = nextShapeCnt;
    pitCacheCount_ = nextPitCnt;
    shapeCacheRev_ = actualRev;
    lastEdgeSegIdx_ = -1;
    lastEdgeEv_ = {};
    edgeEvalAccumSec_ = 0.04f;
    offTrackSec_ = 0.0f;
    if (shapeLocalCache_ && shapeCacheCount_ > 0) {
      shapeRefLat_ = (double)shapeCache_[0].lat;
      shapeRefLon_ = (double)shapeCache_[0].lon;
      shapeKLonM_ =
          111320.0f * max(0.15f, cosf((float)(shapeRefLat_ * DEG_TO_RAD)));
      for (uint16_t i = 0; i < shapeCacheCount_; i++) {
        shapeLocalCache_[i].xM =
            (float)(((double)shapeCache_[i].lon - shapeRefLon_) *
                    (double)shapeKLonM_);
        shapeLocalCache_[i].yM =
            (float)(((double)shapeCache_[i].lat - shapeRefLat_) * 111132.0);
        shapeLocalCache_[i].halfLeftDm = shapeCache_[i].halfLeftDm;
        shapeLocalCache_[i].halfRightDm = shapeCache_[i].halfRightDm;
      }
      if (pitLocalCache_ && pitCache_ && pitCacheCount_ > 0) {
        for (uint16_t i = 0; i < pitCacheCount_; i++) {
          pitLocalCache_[i].xM =
              (float)(((double)pitCache_[i].lon - shapeRefLon_) *
                      (double)shapeKLonM_);
          pitLocalCache_[i].yM =
              (float)(((double)pitCache_[i].lat - shapeRefLat_) * 111132.0);
        }
      }
    }
  }
  RefTracePt *refTrace_ = nullptr;
  RefTracePt *curTrace_ = nullptr;
  RefTracePt *overallRefTrace_ = nullptr;
  size_t refCap_ = 0;
  size_t curCap_ = 0;
  size_t ovCap_ = 0;
  size_t traceCap_ = 0;
  size_t refCount_ = 0;
  size_t curCount_ = 0;
  size_t overallRefCount_ = 0;
  float lastSampleDist_ = -10.0f;
  int8_t lastMarkerIdx_ = -1;
  float refLapLenM_ = 0.0f;
  float refLapTimeSec_ = 0.0f;
  float overallRefLapLenM_ = 0.0f;
  float overallRefLapTimeSec_ = 0.0f;
  bool hasRealRef_ = false;
  float cornerVminDist_ = 0.0f;
  float sfCooldownSec_ = 0.0f;
  float pitGateCooldownSec_ = 0.0f;
  float prevLapSec_ = 0.0f;
  float prevStepDistM_ = 0.0f;
  float prevStepElapsedSec_ = 0.0f;
  float microSplitSec_[12] = {};
  float bestMicroSec_[12] = {};
  bool hasBestMicro_[12] = {};

  void seedSyntheticReference(const StageDef &st, float targetSec = 0.0f) {
    if (!refTrace_ || traceCap_ < 2)
      return;
    refCount_ = min((size_t)200, traceCap_);
    float lenM = (refLapLenM_ > 1.0f) ? refLapLenM_ : (st.lengthKm * 1000.0f);
    float tBest =
        (targetSec > 1.0f)
            ? targetSec
            : ((S.track.bestLapSec > 0.0f) ? S.track.bestLapSec : st.targetSec);
    refLapTimeSec_ = tBest;
    for (size_t i = 0; i < refCount_; i++) {
      float f = (float)i / (float)(refCount_ - 1);
      refTrace_[i] = {f * lenM, f * tBest, 110.0f, 0.0, 0.0};
    }
  }

  void appendTraceEndpoint(float distM, float timeSec, float speedKph,
                           double lat = 0.0, double lon = 0.0) {
    if (!curTrace_ || traceCap_ == 0)
      return;
    if (curCount_ > traceCap_) {
      curCount_ = traceCap_;
    }
    if (curCount_ == 0) {
      curTrace_[curCount_++] = {0.0f, 0.0f, speedKph, lat, lon};
    }
    if (distM > curTrace_[curCount_ - 1].distM + 0.1f) {
      if (curCount_ < traceCap_) {
        curTrace_[curCount_++] = {distM, timeSec, speedKph, lat, lon};
      } else {
        curTrace_[traceCap_ - 1] = {distM, timeSec, speedKph, lat, lon};
      }
    } else {
      curTrace_[curCount_ - 1] = {distM, timeSec, speedKph, lat, lon};
    }
  }

  void commitCurTraceAsReference(float lapDistM, float lapTimeSec) {
    if (lapDistM > 1.0f) {
      refLapLenM_ = lapDistM;
    }
    if (!refTrace_ || !curTrace_ || traceCap_ == 0 || curCount_ < 2)
      return;
    size_t copyCount = min(curCount_, traceCap_);
    memcpy(refTrace_, curTrace_, copyCount * sizeof(RefTracePt));
    refCount_ = copyCount;
    refLapTimeSec_ = lapTimeSec;
    hasRealRef_ = true;
  }

  void commitCurTraceAsOverallReference(float lapDistM, float lapTimeSec) {
    if (lapDistM > 1.0f) {
      overallRefLapLenM_ = lapDistM;
    }
    if (!overallRefTrace_ || !curTrace_ || traceCap_ == 0 || ovCap_ == 0 ||
        curCount_ < 2)
      return;
    size_t copyCount = min(min(curCount_, traceCap_), ovCap_);
    memcpy(overallRefTrace_, curTrace_, copyCount * sizeof(RefTracePt));
    overallRefCount_ = copyCount;
    overallRefLapTimeSec_ = lapTimeSec;
  }

  void seedBestSectorsFromRef(float lapTime) {
    if (refCount_ >= 2 && refLapLenM_ > 1.0f) {
      float t1 = interpolateRefTime(refLapLenM_ * (1.0f / 3.0f));
      float t2 = interpolateRefTime(refLapLenM_ * (2.0f / 3.0f));
      if (S.track.bestSec[0] <= 0.0f)
        S.track.bestSec[0] = max(0.5f, t1);
      if (S.track.bestSec[1] <= 0.0f)
        S.track.bestSec[1] = max(0.5f, t2 - t1);
      if (S.track.bestSec[2] <= 0.0f)
        S.track.bestSec[2] = max(0.5f, lapTime - t2);
    } else {
      for (int i = 0; i < 3; i++) {
        if (S.track.bestSec[i] <= 0.0f)
          S.track.bestSec[i] = max(0.5f, lapTime / 3.0f);
      }
    }
  }

  static float interpolateTraceTime(const RefTracePt *tr, size_t n,
                                    float distM) {
    if (!tr || n < 2)
      return 0.0f;
    if (distM <= tr[0].distM)
      return tr[0].timeSec;
    if (distM >= tr[n - 1].distM)
      return tr[n - 1].timeSec;
    size_t lo = 0, hi = n - 1;
    while (lo + 1 < hi) {
      size_t mid = (lo + hi) >> 1;
      if (tr[mid].distM <= distM)
        lo = mid;
      else
        hi = mid;
    }
    float dSpan = max(0.01f, tr[hi].distM - tr[lo].distM);
    float frac = (distM - tr[lo].distM) / dSpan;
    return tr[lo].timeSec + frac * (tr[hi].timeSec - tr[lo].timeSec);
  }

  static float interpolateTraceSpeed(const RefTracePt *tr, size_t n,
                                     float distM) {
    if (!tr || n < 2)
      return 0.0f;
    if (distM <= tr[0].distM)
      return tr[0].speedKph;
    if (distM >= tr[n - 1].distM)
      return tr[n - 1].speedKph;
    size_t lo = 0, hi = n - 1;
    while (lo + 1 < hi) {
      size_t mid = (lo + hi) >> 1;
      if (tr[mid].distM <= distM)
        lo = mid;
      else
        hi = mid;
    }
    float dSpan = max(0.01f, tr[hi].distM - tr[lo].distM);
    float frac = (distM - tr[lo].distM) / dSpan;
    return tr[lo].speedKph + frac * (tr[hi].speedKph - tr[lo].speedKph);
  }

  float interpolateRefTime(float distM) const {
    return interpolateTraceTime(refTrace_, refCount_, distM);
  }

  float interpolateRefSpeed(float distM) const {
    return interpolateTraceSpeed(refTrace_, refCount_, distM);
  }
};