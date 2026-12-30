#include "../core/hud_runtime.h"


bool cst226WakePollTouched(bool &outExplicitLift) {
  outExplicitLift = false;
  uint8_t buf[7] = {0};
  Wire.beginTransmission(CST226SE_I2C_ADDR);
  Wire.write((uint8_t)0x00);
  if (Wire.endTransmission(false) != 0)
    return false;
  if (Wire.requestFrom((int)CST226SE_I2C_ADDR, 7) != 7)
    return false;
  for (int i = 0; i < 7; i++)
    buf[i] = Wire.read();

  if (buf[5] == 0x80) {
    outExplicitLift = true;
    return false;
  }
  if (buf[6] != 0xAB || buf[0] == 0xAB)
    return false;

  const uint8_t pts = buf[5] & 0x7F;
  const uint8_t st0 = buf[0] & 0x0F;
  if (pts >= 1 && pts <= 5) {
    if (st0 == 0x00) {
      outExplicitLift = true;
      return false;
    }
    return true;
  }
  Wire.beginTransmission(CST226SE_I2C_ADDR);
  Wire.write((uint8_t)0x00);
  Wire.write((uint8_t)0xAB);
  Wire.endTransmission();
  outExplicitLift = true;
  return false;
}

void verifyTouchLongPressWakeOrResleep() {
  const esp_sleep_wakeup_cause_t wakeCause = esp_sleep_get_wakeup_cause();
  const uint64_t ext1Status =
      (wakeCause == ESP_SLEEP_WAKEUP_EXT1) ? esp_sleep_get_ext1_wakeup_status()
                                           : 0ULL;
  rtc_gpio_deinit((gpio_num_t)PIN_BTN_2);
  rtc_gpio_deinit((gpio_num_t)PIN_TP_INT);
  rtc_gpio_deinit((gpio_num_t)PIN_PMU_IRQ);
  pinMode(PIN_BTN_2, INPUT_PULLUP);
  pinMode(PIN_TP_INT, INPUT_PULLUP);
  pinMode(PIN_PMU_IRQ, INPUT_PULLUP);

  // Determine effective wake source:
  // - EXT1 on PIN_PMU_IRQ (SY6970 INT on USB-C plug/unplug) or fallback TIMER
  //   drives the LED-only charging gauge WITHOUT ever waking AMOLED or
  //   disturbing PIN_PMU_EN/PIN_TP_RST hold!
  // - Always give live BTN2 or touch press priority so touch-to-wake is never
  //   interrupted.
  const bool wokeByTouch =
      (wakeCause == ESP_SLEEP_WAKEUP_EXT1) &&
      ((ext1Status & (1ULL << PIN_TP_INT)) != 0ULL);
  const bool wokeByPmuIrq =
      (wakeCause == ESP_SLEEP_WAKEUP_EXT1) && !wokeByTouch &&
      ((ext1Status & (1ULL << PIN_PMU_IRQ)) != 0ULL);

  esp_sleep_wakeup_cause_t effWakeCause = wakeCause;
  bool ledBusAlreadyUp = false;
  bool wireAlreadyUp = false;
  if (wokeByPmuIrq || wakeCause == ESP_SLEEP_WAKEUP_TIMER) {
    const bool btnPressedNow = (digitalRead(PIN_BTN_2) == LOW);
    const bool tpPressedNow = (digitalRead(PIN_TP_INT) == LOW);
    if (btnPressedNow) {
      effWakeCause = ESP_SLEEP_WAKEUP_EXT0;
    } else if (tpPressedNow) {
      effWakeCause = ESP_SLEEP_WAKEUP_EXT1;
    } else {
      Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
      // Also poll CST226SE over I2C: if a finger landed during the ~150ms ROM
      // wake window, PIN_TP_INT may already be HIGH again while I2C still
      // reports an active touch — immediately promote to touch-to-wake!
      bool tpWakeLift = false;
      if (cst226WakePollTouched(tpWakeLift)) {
        effWakeCause = ESP_SLEEP_WAKEUP_EXT1;
        wireAlreadyUp = true;
      } else {
        bool vbusNow = probeSy6970OffVbusQuick();
        // Right on SY6970 INT edge, allow brief qualification settle if first
        // read saw 0 before BUS_GD/PG_STAT latched.
        if (!vbusNow && wokeByPmuIrq) {
          delay(45);
          vbusNow = probeSy6970OffVbusQuick();
        }
        if (!vbusNow) {
          s_rtcWasVbusOnSleep = false;
          Wire.end();
          armDeepSleepWakeupsAndSleep(false, true);
        }
        if (s_rtcWasVbusOnSleep) {
          // Already plugged in & already showed LED charge gauge — re-sleep
          // fast while keeping PIN_PMU_EN & PIN_TP_RST continuously held HIGH.
          Wire.end();
          armDeepSleepWakeupsAndSleep(false, true);
        }
        s_rtcWasVbusOnSleep = true;
        uint8_t pct = s_rtcSleepBattPct;
        bool isFull = false;
        bool chgOff = false;
        readSy6970OffChargeInfo(pct, isFull, chgOff);
        s_rtcSleepBattPct = pct;
        sy6970StopAdcRaw();
        if (chgOff) {
          Wire.end();
          armDeepSleepWakeupsAndSleep(false, true);
        }
        const uint8_t wakeHandover = playOffChargingLedAnim(
            pct, isFull, CHARGE_INDICATOR_MS, true, false, true);
        if (wakeHandover == 0) {
          Wire.end();
          armDeepSleepWakeupsAndSleep(false, true);
        }
        // User pressed BTN2 or touched screen mid-LED-animation: hand straight
        // into the 1.1s cyan boot-hold ring with zero gap.
        effWakeCause = (wakeHandover == 1) ? ESP_SLEEP_WAKEUP_EXT0
                                           : ESP_SLEEP_WAKEUP_EXT1;
        ledBusAlreadyUp = true;
        wireAlreadyUp = true;
      }
    }
  }

  // Glitch-free handoff of PIN_PMU_EN & PIN_TP_RST from deep-sleep hold to
  // normal HIGH outputs (keeps CST226SE alive with zero reset pulse!).
  releaseDeepSleepPinHoldsGlitchFree();

  if (effWakeCause != ESP_SLEEP_WAKEUP_EXT0 &&
      effWakeCause != ESP_SLEEP_WAKEUP_EXT1) {
    return;
  }

  if (!ledBusAlreadyUp) {
    pinMode(PIN_5V_EN, OUTPUT);
    digitalWrite(PIN_5V_EN, HIGH);
    initGamma22Lut();
    delay(25);

#if HUD_LED_DRIVER_HD107S
    ledBus.begin(PIN_LED_DATA, leds, TOTAL_LEDS, PIN_LED_CLK);
#else
    ledBus.begin(PIN_LED_DATA, leds, TOTAL_LEDS);
#endif
    ledBus.setBrightness(200);
    ledBus.clear(true);
  }

  if (effWakeCause == ESP_SLEEP_WAKEUP_EXT1 && !wireAlreadyUp) {
    Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
    wireAlreadyUp = true;
  }

  constexpr uint32_t kHoldMs = 1100UL;
  const uint32_t startMs = millis();
  uint32_t lastHeldMs = startMs;
  bool heldFull = false;

  auto setBootHoldRing = [&](int ringIdx, uint8_t r, uint8_t g, uint8_t b,
                             float inten) {
    if (ringIdx >= 0 && ringIdx <= 6) {
      const int sideI = 6 - ringIdx;
      setGammaLed((uint8_t)(NUM_TOP_LEDS + sideI), r, g, b, inten);
      setGammaLed((uint8_t)(NUM_TOP_LEDS + NUM_SIDE_LEDS + sideI), r, g, b,
                  inten);
    } else if (ringIdx >= 7 && ringIdx <= 11) {
      const int dx = ringIdx - 7;
      setGammaLed((uint8_t)dx, r, g, b, inten);
      if (dx != 4) {
        setGammaLed((uint8_t)(8 - dx), r, g, b, inten);
      }
    }
  };

  while (true) {
    const uint32_t now = millis();
    const bool btnHeld = (digitalRead(PIN_BTN_2) == LOW);
    bool touchHeld = false;
    if (effWakeCause == ESP_SLEEP_WAKEUP_EXT1) {
      bool explicitLift = false;
      const bool i2cTouched = cst226WakePollTouched(explicitLift);
      const bool irqLow = (digitalRead(PIN_TP_INT) == LOW);
      touchHeld = i2cTouched || (irqLow && !explicitLift);
      if (explicitLift && !btnHeld && (now - startMs) >= 120UL) {
        break;
      }
    }
    if (btnHeld || touchHeld) {
      lastHeldMs = now;
    }
    const uint32_t releaseTimeoutMs =
        (effWakeCause == ESP_SLEEP_WAKEUP_EXT0) ? 45UL : 130UL;
    if ((now - lastHeldMs) >= releaseTimeoutMs) {
      break;
    }

    const float frac =
        constrain((float)(now - startMs) / (float)kHoldMs, 0.0f, 1.0f);
    const float head = frac * 11.5f;
    for (int i = 0; i < TOTAL_LEDS; i++)
      leds[i] = HudRgb(0, 0, 0);
    for (int k = 0; k <= 11; k++) {
      const float d = head - (float)k;
      if (d >= 0.0f) {
        const float pwm = constrain(d + 0.15f, 0.0f, 1.0f);
        const bool isLead = (d < 1.15f);
        setBootHoldRing(k, isLead ? 220 : 0, isLead ? 252 : 215, 255, pwm);
      }
    }
    ledBus.show(true);

    if ((now - startMs) >= kHoldMs) {
      heldFull = true;
      break;
    }
    delay(16);
  }

  if (!heldFull) {
    for (int step = 5; step >= 0; step--) {
      const float sc = (float)step / 6.0f;
      for (int i = 0; i < TOTAL_LEDS; i++) {
        leds[i].r = (uint8_t)((float)leds[i].r * sc);
        leds[i].g = (uint8_t)((float)leds[i].g * sc);
        leds[i].b = (uint8_t)((float)leds[i].b * sc);
      }
      ledBus.show(true);
      delay(30);
    }
    // If charging while OFF, a short tap/button press shows the 3-second
    // LED battery-charge gauge without touching AMOLED or CST226SE.
    if (!wireAlreadyUp) {
      Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL, 400000);
      wireAlreadyUp = true;
    }
    const bool vbusNow = probeSy6970OffVbusQuick();
    s_rtcWasVbusOnSleep = vbusNow;
    bool showedChgLeds = false;
    if (vbusNow) {
      uint8_t pct = s_rtcSleepBattPct;
      bool isFull = false;
      bool chgOff = false;
      readSy6970OffChargeInfo(pct, isFull, chgOff);
      s_rtcSleepBattPct = pct;
      sy6970StopAdcRaw();
      if (!chgOff) {
        (void)playOffChargingLedAnim(pct, isFull, CHARGE_INDICATOR_MS, false,
                                     true, true);
        showedChgLeds = true;
      }
    }
    if (!showedChgLeds) {
      ledBus.clear(true);
      delay(8);
      ledBus.endForSleep();
    }
    Wire.end();
    digitalWrite(PIN_5V_EN, LOW);
    armDeepSleepWakeupsAndSleep(false, false);
  }

  for (int i = 0; i < TOTAL_LEDS; i++)
    setGammaLed((uint8_t)i, 0, 240, 150, 1.0f);
  ledBus.show(true);
  delay(150);
  for (int i = 0; i < TOTAL_LEDS; i++)
    leds[i] = HudRgb(0, 0, 0);
  setGammaLed(3, 0, 230, 140, 0.35f);
  setGammaLed(4, 0, 229, 255, 0.50f);
  setGammaLed(5, 0, 230, 140, 0.35f);
  ledBus.show(true);
  ledBus.endForSleep();

  if (wireAlreadyUp) {
    Wire.end();
  }
  s_wakeHoldCompleted = true;
}

static void renderSingleSideTower(uint8_t baseOffset, float sideLatG,
                                  float dispLongG, const HUDState &st) {
  const float gScale = constrain(st.gMeterRangeG, 1.0f, 3.0f) / 1.5f;
  const bool latActive = (sideLatG > 0.03f);
  const float latUnits =
      latActive ? ((sideLatG - 0.03f) / (1.18f * gScale)) * 3.5f : 0.0f;
  const bool evImuSmooth =
      st.evMode && !st.demoSimOn && (st.evTelemetrySource == EV_SRC_IMU_FUSION);
  const float effLongG = evImuSmooth ? getEvLedLongGAtomic() : dispLongG;
  const float enterBrkG =
      evImuSmooth ? max(0.036f, st.evDragG + 0.010f) : 0.03f;
  const bool isBrk = evImuSmooth ? (effLongG > enterBrkG) : (dispLongG > 0.03f);
  const bool isAcc = !isBrk && (effLongG < -0.03f);

  if (st.evMode) {
    const bool opp = (st.evSideLedStyle == EV_TOWERS_OPPOSE);
    // Derive instant EV regen/friction split from crisp effLongG in IMU fusion
    // mode so LED bars respond without screen kW double-LPF lag, while keeping
    // live CAN BMS power in OBD HV CAN mode.
    float ledRegenG = st.evRegenG;
    float ledFricG = st.evFricG;
    float ledRegenNorm = constrain(
        st.evRegenKw / max(25.0f, (float)st.evMaxRegenKw), 0.0f, 1.0f);
    if (evImuSmooth) {
      if (isBrk) {
        const float nonFricCapG = max(0.04f, st.evRegenCapG + st.evDragG);
        ledRegenG = min(effLongG, nonFricCapG);
        ledFricG = max(0.0f, effLongG - ledRegenG);
        const float motorBrkG = max(0.0f, ledRegenG - st.evDragG);
        const float vMps = max(0.0f, st.speedKph / 3.6f);
        const float mKg = max(800.0f, (float)st.evMassKg);
        const float fastRegenKw =
            (motorBrkG * mKg * 9.80665f * vMps * 0.88f) / 1000.0f;
        ledRegenNorm =
            constrain(max(fastRegenKw / max(25.0f, (float)st.evMaxRegenKw),
                          motorBrkG / max(0.15f, st.evMaxRegenG)),
                      0.0f, 1.0f);
      } else {
        ledRegenG = 0.0f;
        ledFricG = 0.0f;
        ledRegenNorm = 0.0f;
      }
    }
    uint8_t rr = 0, rg = 0, rb = 0, fr = 0, fg = 0, fb = 0;
    getEvRegenToneRgb(max(0.20f, ledRegenNorm), rr, rg, rb);
    getBrakeToneRgb(max(0.50f, ledFricG * 1.1f), fr, fg, fb);

    const bool hasFric = (ledFricG > 0.03f);
    const float totBrkUnits =
        isBrk
            ? min(7.0f, (max(0.0f, effLongG - 0.03f) / (1.07f * gScale)) * 7.0f)
            : 0.0f;
    const float sumG = max(0.001f, ledRegenG + ledFricG);
    const float fricShare = hasFric ? min(1.0f, ledFricG / sumG) : 0.0f;
    const float fricUnits =
        hasFric ? max(min(totBrkUnits, 0.95f), totBrkUnits * fricShare) : 0.0f;
    const float oppFricUnits =
        hasFric ? constrain(((ledFricG - 0.02f) / (0.85f * gScale)) * 7.0f,
                            1.0f, 7.0f)
                : 0.0f;
    const float oppRegenUnits =
        isBrk && opp
            ? min(5.0f, max((ledRegenG / max(0.25f, st.evMaxRegenG)) * 4.2f,
                            ledRegenNorm * 4.8f))
            : 0.0f;

    const float absAccG = isAcc ? (-effLongG) : 0.0f;
    const float drvUnits =
        isAcc ? min(7.0f, ((absAccG - 0.03f) / (0.92f * gScale)) * 7.0f) : 0.0f;

    for (int i = 0; i < NUM_SIDE_LEDS; i++) {
      float longInt = 0.0f;
      uint8_t lr = 0, lg = 0, lb = 0;
      if (isBrk) {
        if (opp) {
          float fc = constrain(oppFricUnits - (float)i, 0.0f, 1.0f);
          float rc = constrain(oppRegenUnits - (float)(6 - i), 0.0f, 1.0f);
          if (fc >= rc && fc > 0.025f) {
            longInt = fc;
            lr = fr;
            lg = fg;
            lb = fb;
          } else if (rc > 0.025f) {
            longInt = rc;
            lr = rr;
            lg = rg;
            lb = rb;
          }
        } else {
          float fc = constrain(fricUnits - (float)i, 0.0f, 1.0f);
          float topCum = min(totBrkUnits, (float)(i + 1));
          float rc = max(0.0f, topCum - max(fricUnits, (float)i));
          if (fc > 0.025f || rc > 0.025f) {
            longInt = min(1.0f, fc + rc);
            if (fc >= rc) {
              lr = fr;
              lg = fg;
              lb = fb;
            } else {
              lr = rr;
              lg = rg;
              lb = rb;
            }
          }
        }
      } else if (isAcc) {
        longInt = constrain(drvUnits - (float)(6 - i), 0.0f, 1.0f);
        if (longInt > 0.025f) {
          float posNorm = (float)(6 - i) / 6.0f;
          getEvDriveToneRgb(
              min(1.0f, absAccG * 0.58f + posNorm * min(1.0f, absAccG) * 0.42f),
              lr, lg, lb);
        }
      }

      float latInt = latActive
                         ? constrain(latUnits - (float)abs(i - 3), 0.0f, 1.0f)
                         : 0.0f;
      uint8_t ar = 0, ag = 0, ab = 0;
      if (latInt > 0.025f) {
        float distNorm = (float)abs(i - 3) / 3.0f;
        getEvLatToneRgb(sideLatG * 0.74f +
                            distNorm * min(1.35f, sideLatG) * 0.38f,
                        ar, ag, ab);
      }

      uint8_t idx = baseOffset + (uint8_t)i;
      if (longInt > 0.025f && latInt > 0.025f) {
        float sumW = longInt + latInt;
        uint8_t mr =
            (uint8_t)(((float)lr * longInt + (float)ar * latInt) / sumW);
        uint8_t mg =
            (uint8_t)(((float)lg * longInt + (float)ag * latInt) / sumW);
        uint8_t mb =
            (uint8_t)(((float)lb * longInt + (float)ab * latInt) / sumW);
        setGammaLed(
            idx, mr, mg, mb,
            constrain(max(longInt, latInt) + 0.35f * min(longInt, latInt), 0.0f,
                      1.0f));
      } else if (longInt > 0.025f) {
        setGammaLed(idx, lr, lg, lb, longInt);
      } else if (latInt > 0.025f) {
        setGammaLed(idx, ar, ag, ab, latInt);
      }
    }
    return;
  }

  // ICE Dual-Axis Longitudinal (Red Brake / Green Accel) + Cyan Lateral G
  const float brakeUnits =
      isBrk ? ((dispLongG - 0.03f) / (1.07f * gScale)) * 7.0f : 0.0f;
  const float accelUnits =
      isAcc ? ((-dispLongG - 0.03f) / (0.92f * gScale)) * 7.0f : 0.0f;
  const float absLong = fabsf(dispLongG);

  for (int i = 0; i < NUM_SIDE_LEDS; i++) {
    float longInt = 0.0f;
    uint8_t lr = 0, lg = 0, lb = 0;
    if (isBrk) {
      longInt = constrain(brakeUnits - (float)i, 0.0f, 1.0f);
      float posNorm = (float)i / 6.0f;
      getBrakeToneRgb(absLong * 0.72f + posNorm * min(1.25f, absLong) * 0.40f,
                      lr, lg, lb);
    } else if (isAcc) {
      longInt = constrain(accelUnits - (float)(6 - i), 0.0f, 1.0f);
      float posNorm = (float)(6 - i) / 6.0f;
      getAccelToneRgb(absLong * 0.70f + posNorm * min(1.15f, absLong) * 0.48f,
                      lr, lg, lb);
    }

    float latInt =
        latActive ? constrain(latUnits - (float)abs(i - 3), 0.0f, 1.0f) : 0.0f;
    uint8_t ar = 0, ag = 0, ab = 0;
    if (latInt > 0.025f) {
      float distNorm = (float)abs(i - 3) / 3.0f;
      getLatToneRgb(sideLatG * 0.74f + distNorm * min(1.35f, sideLatG) * 0.38f,
                    ar, ag, ab);
    }

    uint8_t idx = baseOffset + (uint8_t)i;
    if (longInt > 0.025f && latInt > 0.025f) {
      float sumW = longInt + latInt;
      uint8_t mr = (uint8_t)(((float)lr * longInt + (float)ar * latInt) / sumW);
      uint8_t mg = (uint8_t)(((float)lg * longInt + (float)ag * latInt) / sumW);
      uint8_t mb = (uint8_t)(((float)lb * longInt + (float)ab * latInt) / sumW);
      setGammaLed(idx, mr, mg, mb,
                  constrain(max(longInt, latInt) + 0.35f * min(longInt, latInt),
                            0.0f, 1.0f));
    } else if (longInt > 0.025f) {
      setGammaLed(idx, lr, lg, lb, longInt);
    } else if (latInt > 0.025f) {
      setGammaLed(idx, ar, ag, ab, latInt);
    }
  }
}

void renderSideGTowers(const HUDState &st) {
  if (!st.evMode && st.sideLedMode == SIDE_RPM_LADDER &&
      (st.shiftTestTimerSec > 0.0f ||
       (st.shiftLightsOn && (st.obdOk || st.demoSimOn)))) {
    return; // RPM Ladder owns the side towers
  }
  static float s_ledLatG = 0.0f;
  static float s_ledLongG = 0.0f;
  static uint32_t s_ledGPrevMs = 0;
  const uint32_t nowMs = millis();
  const float targetLatG = hud_pure::inertialLatG(st.latG);
  if (st.powerPhase != PHASE_RUN || (!st.imuOnline && !st.demoSimOn)) {
    s_ledLatG = 0.0f;
    s_ledLongG = 0.0f;
    s_ledGPrevMs = nowMs;
  } else {
    float dt =
        (s_ledGPrevMs > 0) ? ((float)(nowMs - s_ledGPrevMs) * 0.001f) : 0.016f;
    s_ledGPrevMs = nowMs;
    dt = constrain(dt, 0.004f, 0.12f);
    // Fast-attack (~12ms) / clean-release (~22ms) filter eliminates sluggish
    // overhang while preventing single-frame LED boundary chatter.
    const bool latRising = (fabsf(targetLatG) >= fabsf(s_ledLatG)) ||
                           ((targetLatG * s_ledLatG) < 0.0f);
    const bool longRising = (fabsf(st.longG) >= fabsf(s_ledLongG)) ||
                            ((st.longG * s_ledLongG) < 0.0f);
    const float alphaLat = 1.0f - expf(-dt / (latRising ? 0.012f : 0.022f));
    const float alphaLong = 1.0f - expf(-dt / (longRising ? 0.012f : 0.022f));
    s_ledLatG += (targetLatG - s_ledLatG) * alphaLat;
    s_ledLongG += (st.longG - s_ledLongG) * alphaLong;
    if (fabsf(s_ledLatG) < 0.010f && fabsf(targetLatG) < 0.015f)
      s_ledLatG = 0.0f;
    if (fabsf(s_ledLongG) < 0.010f && fabsf(st.longG) < 0.015f)
      s_ledLongG = 0.0f;
  }
  const float leftLatG = (s_ledLatG < 0.0f) ? (-s_ledLatG) : 0.0f;
  const float rightLatG = (s_ledLatG > 0.0f) ? s_ledLatG : 0.0f;
  renderSingleSideTower(NUM_TOP_LEDS, leftLatG, s_ledLongG, st);
  renderSingleSideTower(NUM_TOP_LEDS + NUM_SIDE_LEDS, rightLatG, s_ledLongG,
                        st);
}

static void renderOuterChassisAids(const HUDState &st, uint32_t nowMs) {
  struct AidColor {
    bool lit;
    uint8_t r, g, b;
  };
  AidColor aids[3];
  uint8_t count = 0;

  if (st.absActive) {
    bool even = ((nowMs / 85UL) % 2UL) == 0;
    aids[count++] = {true, 255, even ? (uint8_t)23 : (uint8_t)255,
                     even ? (uint8_t)68 : (uint8_t)255};
  }
  if (st.escActive) {
    bool on = ((nowMs / 115UL) % 2UL) == 0;
    aids[count++] = {on, 255, 234, 0};
  }
  if (st.tcActive) {
    bool on = ((nowMs / 95UL) % 2UL) == 0;
    aids[count++] = {on, 0, 176, 255};
  }

  auto applySlot = [](uint8_t idx, const AidColor &c) {
    if (c.lit)
      setGammaLed(idx, c.r, c.g, c.b, 1.0f);
    else
      leds[idx] = HudRgb(0, 0, 0);
  };

  if (count == 1) {
    const uint8_t slots[4] = {0, 1, 7, 8};
    for (uint8_t s : slots)
      applySlot(s, aids[0]);
  } else if (count == 2) {
    applySlot(0, aids[0]);
    applySlot(1, aids[0]);
    applySlot(7, aids[1]);
    applySlot(8, aids[1]);
  } else if (count >= 3) {
    // Simultaneous 3-aid split on outer 2x2: ABS=[0,8], ESC=[1], TC=[7]
    applySlot(0, aids[0]);
    applySlot(8, aids[0]);
    applySlot(1, aids[1]);
    applySlot(7, aids[2]);
  }
}
volatile bool s_ledBenchDiagReq = false;
bool s_ledWalkDiag = false;

// ---- Thermal stress test (serial: THERMAL_STRESS [sec] / THERMAL_STOP) ----
// Burns both cores at low priority while S.thermalStressSec > 0. Yields 1 tick
// per ~18 ms so the idle-task watchdog is still fed.
static TaskHandle_t s_thermalBurnTasks[2] = {nullptr, nullptr};
static void thermalBurnTask(void *) {
  volatile uint32_t acc = 1;
  for (;;) {
    if (S.thermalStressSec > 0.0f) {
      const uint32_t t0 = millis();
      while ((uint32_t)(millis() - t0) < 18U) {
        for (int i = 0; i < 2000; i++)
          acc = acc * 1664525U + 1013904223U;
      }
      vTaskDelay(1);
    } else {
      vTaskDelay(pdMS_TO_TICKS(100));
    }
  }
}
void thermalStressEnsureBurnTasks() {
  for (int c = 0; c < 2; c++) {
    if (!s_thermalBurnTasks[c])
      xTaskCreatePinnedToCore(thermalBurnTask, "thermBurn", 2048, nullptr, 1,
                              &s_thermalBurnTasks[c], c);
  }
}

#if HUD_LED_DRIVER_HD107S
void runStandaloneLedBenchDiag() {
  Serial.printf(
      "[LED_BENCH] PHASE 1 (6s): DATA=GPIO%d (500Hz) CLK=GPIO%d (250Hz)\n",
      PIN_LED_DATA, PIN_LED_CLK);
  AudioEngine::instance().enqueueTone(1200, 70, 0.30f, 1, 0, false);
  ledBus.releaseBusForDiag();
  const uint32_t t0 = millis();
  uint32_t step = 0;
  while ((uint32_t)(millis() - t0) < 6000UL) {
    digitalWrite(PIN_LED_DATA, (step & 1U) ? HIGH : LOW);
    digitalWrite(PIN_LED_CLK, (step & 2U) ? HIGH : LOW);
    step++;
    delay(1);
    if ((step & 0x7FU) == 0) {
      esp_task_wdt_reset();
    }
  }

  Serial.printf("[LED_BENCH] PHASE 2 (50kHz bitbang walk 1..%u)\n",
                (unsigned)TOTAL_LEDS);
  AudioEngine::instance().enqueueTone(1800, 60, 0.30f, 2, 60, false);
  ledBus.bitbangSingleRed(-1);
  delay(150);
  for (int idx = 0; idx < TOTAL_LEDS; idx++) {
    ledBus.bitbangSingleRed(idx, 24, 4);
    esp_task_wdt_reset();
    delay(220);
  }
  ledBus.bitbangSingleRed(-1);

  const bool ok = ledBus.reinitAfterDiag();
  ledBus.clear(true);
  AudioEngine::instance().enqueueTone(800, 80, 0.28f, 1, 0, false);
  Serial.printf("[LED_BENCH] DONE reinit=%d err=%d\n", ok ? 1 : 0,
                ledBus.lastInitErr());
}
#endif

HudLedTestInfo hudGetLedTestInfo(float ledTestTimerSec, bool isEs) {
  const float elapsed = constrain(20.0f - ledTestTimerSec, 0.0f, 19.999f);
  int stage = 11;
  if (elapsed < 2.0f)
    stage = 0;
  else if (elapsed < 3.8f)
    stage = 1;
  else if (elapsed < 5.4f)
    stage = 2;
  else if (elapsed < 7.0f)
    stage = 3;
  else if (elapsed < 8.6f)
    stage = 4;
  else if (elapsed < 10.6f)
    stage = 5;
  else if (elapsed < 12.0f)
    stage = 6;
  else if (elapsed < 13.8f)
    stage = 7;
  else if (elapsed < 15.4f)
    stage = 8;
  else if (elapsed < 17.0f)
    stage = 9;
  else if (elapsed < 18.5f)
    stage = 10;

  static const char *const kNamesEn[12] = {
      "1/12 RGBW CHECK",       "2/12 ARCH ORDER 1-23",
      "3/12 DELTA - (AHEAD)",  "4/12 DELTA PURPLE PB",
      "5/12 DELTA + (BEHIND)", "6/12 SHIFT + RPM LADDER",
      "7/12 REDLINE STROBE",   "8/12 G-FORCE ACC/BRK/LAT",
      "9/12 EV REGEN / FRIC",  "10/12 ABS / ESC / TC",
      "11/12 PIT / OUTLAP",    "12/12 SEVERE ERROR"};
  static const char *const kNamesEs[12] = {
      "1/12 TEST RGBW",       "2/12 ORDEN ARCO 1-23", "3/12 DELTA - (MEJOR)",
      "4/12 DELTA MORADO PB", "5/12 DELTA + (PEOR)",  "6/12 CAMBIO + RPM",
      "7/12 CORTE RPM",       "8/12 FUERZAS G",       "9/12 EV REGEN / FRENO",
      "10/12 ABS / ESC / TC", "11/12 PIT / OUTLAP",   "12/12 ERROR GRAVE"};
  static const char *const kDescEn[12] = {"ALL 23: RED GREEN BLUE WHITE",
                                          "LEFT -> TOP -> RIGHT",
                                          "LEFT -> RIGHT GREEN",
                                          "GREEN -> PURPLE (CONTINUOUS)",
                                          "RIGHT -> LEFT RED",
                                          "TOP SHIFT + SIDE RPM",
                                          "ALL 23 RED STROBE",
                                          "SIDE BARS LONG + LAT G",
                                          "CYAN REGEN + RED FRIC",
                                          "TOP CORNER STROBES",
                                          "BLUE PIT / AMBER OUTLAP",
                                          "RED / WHITE ALARM FLASH"};
  static const char *const kDescEs[12] = {"TODOS: ROJO VERDE AZUL BLANCO",
                                          "IZQ -> ARRIBA -> DER",
                                          "IZQ -> DER VERDE",
                                          "VERDE -> MORADO (SIN REINICIO)",
                                          "DER -> IZQ ROJO",
                                          "CAMBIO ARRIBA + RPM LADOS",
                                          "DESTELLO ROJO CORTE",
                                          "BARRAS LAT Y LONG G",
                                          "CIAN REGEN + ROJO FRENO",
                                          "DESTELLOS ABS ESC TC",
                                          "AZUL PIT / AMBAR OUTLAP",
                                          "FLASH ROJO / BLANCO ALARMA"};
  static const uint16_t kCols[12] = {COLOR_WHITE,  COLOR_CYAN,  COLOR_EMERALD,
                                     COLOR_PURPLE, COLOR_RED,   COLOR_AMBER,
                                     COLOR_RED,    COLOR_CYAN,  COLOR_CYAN,
                                     COLOR_YELLOW, COLOR_AMBER, COLOR_RED};

  HudLedTestInfo info;
  info.stage = stage;
  info.title = isEs ? kNamesEs[stage] : kNamesEn[stage];
  info.desc = isEs ? kDescEs[stage] : kDescEn[stage];
  info.color = kCols[stage];
  info.totalPct = elapsed / 20.0f;
  return info;
}

void updateHardwareLeds(const HUDState &st) {
  if (st.powerPhase == PHASE_SLEEP) {
    ledBus.clear(true);
    return;
  }

  if (s_ledWalkDiag) {
    static uint32_t s_walkLastMs = 0;
    static uint8_t s_walkIdx = 0;
    const uint32_t nowMs = millis();
    if (s_walkLastMs == 0 || (uint32_t)(nowMs - s_walkLastMs) >= 250UL) {
      s_walkLastMs = nowMs;
      s_walkIdx = (uint8_t)((s_walkIdx + 1U) % TOTAL_LEDS);
      Serial.printf("[LED_WALK] idx=%u/%u tx=%lu txErr=%d\n",
                    (unsigned)s_walkIdx, (unsigned)TOTAL_LEDS,
                    (unsigned long)ledBus.txCount(), ledBus.lastTxErr());
    }
    ledBus.setBrightness(255);
    for (int i = 0; i < TOTAL_LEDS; i++) {
      leds[i] = (i == (int)s_walkIdx) ? HudRgb(24, 0, 0) : HudRgb(0, 0, 0);
    }
    ledBus.show(true);
    return;
  }

  ledBus.setHardwareCurrentCapPct(g_granularCfg.ledHwCapPct);

  // Thermal stress: all LEDs full white, obeying configurable hardware current
  // cap.
  if (st.thermalStressSec > 0.0f) {
    ledBus.setUncapped(false);
    ledBus.setBrightness(255);
    for (int i = 0; i < TOTAL_LEDS; i++)
      leds[i] = HudRgb(255, 255, 255);
    ledBus.show(true);
    return;
  }
  ledBus.setUncapped(false);

  uint8_t ledPct = min((uint8_t)100, st.ledBrightPct);
  uint8_t masterBrt =
      (uint8_t)constrain((int)lroundf((float)ledPct * 255.0f / 100.0f), 0, 255);
  ledBus.setBrightness(masterBrt);
  for (int i = 0; i < TOTAL_LEDS; i++)
    leds[i] = HudRgb(0, 0, 0);

  uint32_t nowMs = millis();

  static uint32_t s_bootAnimT0 = 0;
  if (st.powerPhase != PHASE_BOOT) {
    s_bootAnimT0 = 0;
  } else {
    // GT3 Symmetric Ignition Sweep: climbs left & right towers bottom->top,
    // meets at top-center in a white/cyan flash, then settles into a calm halo.
    if (s_bootAnimT0 == 0) {
      s_bootAnimT0 = nowMs;
    }
    const float t = (float)(nowMs - s_bootAnimT0) * 0.001f;
    auto setBootRing = [&](int ringIdx, uint8_t r, uint8_t g, uint8_t b,
                           float inten) {
      if (ringIdx >= 0 && ringIdx <= 6) {
        const int sideI = 6 - ringIdx; // 0=bottom (6), 6=top (0)
        setGammaLed((uint8_t)(NUM_TOP_LEDS + sideI), r, g, b, inten);
        setGammaLed((uint8_t)(NUM_TOP_LEDS + NUM_SIDE_LEDS + sideI), r, g, b,
                    inten);
      } else if (ringIdx >= 7 && ringIdx <= 11) {
        const int dx = ringIdx - 7; // 0..4 from outer edge to center
        setGammaLed((uint8_t)dx, r, g, b, inten);
        if (dx != 4) {
          setGammaLed((uint8_t)(8 - dx), r, g, b, inten);
        }
      }
    };
    if (t < 0.95f) {
      const float head = (t / 0.95f) * 11.5f;
      for (int k = 0; k <= 11; k++) {
        const float d = head - (float)k;
        if (d >= 0.0f && d < 3.4f) {
          const float inten = constrain(1.0f - (d / 3.4f), 0.08f, 1.0f);
          const bool isLead = (d < 0.9f);
          setBootRing(k, isLead ? 180 : 0, isLead ? 248 : 230,
                      isLead ? 255 : 150, inten);
        }
      }
    } else if (t < 1.50f) {
      const float u = (t - 0.95f) / 0.55f;
      const float wave = u * 11.5f;
      for (int k = 0; k <= 11; k++) {
        const int ringFromBase = 11 - k; // 0=center -> 11=bottom towers
        const float dist = fabsf(wave - (float)ringFromBase);
        if (dist < 2.6f) {
          const float inten =
              constrain((1.0f - dist / 2.6f) * (1.0f - u * 0.35f), 0.06f, 1.0f);
          setBootRing(k, (u < 0.25f) ? 255 : 0, 235, 255, inten);
        }
      }
    } else {
      const float breath = 0.30f + 0.25f * sinf((t - 1.50f) * 4.2f);
      setGammaLed(3, 0, 230, 140, breath * 0.75f);
      setGammaLed(4, 0, 229, 255, breath);
      setGammaLed(5, 0, 230, 140, breath * 0.75f);
    }
    ledBus.show(true);
    return;
  }

  if (st.powerPhase == PHASE_GNSS_ACQ) {
    // Low-EMI GNSS adequacy progress bar: pure DC (0/255 only, zero PWM
    // chopping), capped brightness, turns off once adequate fix is achieved.
    const hud_pure::GnssAdequacyState adeq = hud_pure::evalGnssAdequacyProgress(
        st.ubloxOnline, st.gpsFixOk, st.satsTracked, st.satsUsed, st.hdop,
        st.gnssRaw.hAccM, false, NUM_TOP_LEDS);
    const bool acqBlinkOn = ((nowMs / 1000UL) & 1UL) == 0;
    if (masterBrt > 0 && !adeq.adequate && adeq.litLeds > 0) {
      uint8_t sr = 255, sg = 0, sb = 0;
      if (adeq.progress >= 0.68f) {
        sr = 0;
        sg = 255;
        sb = 255;
      } else if (adeq.progress >= 0.35f) {
        sr = 255;
        sg = 255;
        sb = 0;
      }
      for (uint8_t k = 0; k < adeq.litLeds && k < NUM_TOP_LEDS; k++) {
        if (k + 1U == adeq.litLeds && !acqBlinkOn)
          continue;
        leds[k] = HudRgb(sr, sg, sb);
      }
    }
    ledBus.setBrightness(min<uint8_t>(masterBrt, 40U));
    ledBus.show();
    return;
  }

  if (st.powerPhase == PHASE_LOCK_FLASH) {
    for (int i = 0; i < TOTAL_LEDS; i++)
      setGammaLed((uint8_t)i, 0, 230, 118, 1.0f);
    ledBus.show();
    return;
  }

  static bool s_gnssAdeqLatch = false;
  static uint32_t s_gnssAdeqFlashUntilMs = 0;
  if (st.powerPhase != PHASE_RUN || st.demoSimOn) {
    s_gnssAdeqLatch = false;
    s_gnssAdeqFlashUntilMs = 0;
  }

  // 1. LED Test Override — 20-second 12-stage Full HUD Function Showcase
  if (st.ledTestTimerSec > 0.0f) {
    const float elapsed = constrain(20.0f - st.ledTestTimerSec, 0.0f, 19.999f);
    const HudLedTestInfo info =
        hudGetLedTestInfo(st.ledTestTimerSec, st.uiLang == LANG_ES);
    const int stage = info.stage;

    if (stage == 0) {
      const int sub = constrain((int)(elapsed * 2.0f), 0, 3);
      const HudRgb pal[4] = {HudRgb(255, 0, 0), HudRgb(0, 255, 0),
                             HudRgb(0, 0, 255), HudRgb(255, 255, 255)};
      for (int i = 0; i < TOTAL_LEDS; i++)
        leds[i] = pal[sub];
    } else if (stage == 1) {
      static const uint8_t kArchSeq[TOTAL_LEDS] = {15, 14, 13, 12, 11, 10, 9, 0,
                                                   1,  2,  3,  4,  5,  6,  7, 8,
                                                   16, 17, 18, 19, 20, 21, 22};
      const int pIdx =
          constrain((int)(((elapsed - 2.0f) / 1.8f) * (float)TOTAL_LEDS), 0,
                    TOTAL_LEDS - 1);
      setGammaLed(kArchSeq[pIdx], 0, 229, 255, 1.0f);
      if (pIdx > 0)
        setGammaLed(kArchSeq[pIdx - 1], 0, 120, 180, 0.35f);
    } else if (stage == 2 || stage == 3 || stage == 4) {
      const float t0 = (stage == 2) ? 3.8f : ((stage == 3) ? 5.4f : 7.0f);
      const float u = constrain((elapsed - t0) / 1.6f, 0.0f, 1.0f);
      const float prog = (stage == 2)
                             ? (4.5f * u)
                             : ((stage == 3) ? (4.5f + 2.5f * u) : (7.0f * u));
      const uint8_t r = (stage == 4) ? 255 : ((stage == 3) ? 224 : 0);
      const uint8_t g = (stage == 4) ? 23 : ((stage == 3) ? 64 : 230);
      const uint8_t b = (stage == 4) ? 68 : ((stage == 3) ? 251 : 118);
      const bool isAhead = (stage == 2 || stage == 3);
      for (int k = 0; k < 7; k++) {
        const float pwm = constrain(prog - (float)k, 0.0f, 1.0f);
        if (pwm > 0.04f) {
          const int idx = isAhead ? (1 + k) : (7 - k);
          setGammaLed((uint8_t)idx, r, g, b, pwm);
        }
      }
    } else if (stage == 5) {
      const float u = constrain((elapsed - 8.6f) / 2.0f, 0.0f, 1.0f);
      const float prog5 = u * 5.0f;
      for (int k = 0; k < NUM_TOP_LEDS; k++) {
        const float pwm = constrain(prog5 - (float)abs(k - 4), 0.0f, 1.0f);
        if (pwm > 0.04f) {
          const bool ctr = (k >= 3 && k <= 5);
          const bool edge = (k == 0 || k == 8);
          setGammaLed((uint8_t)k, ctr ? 0 : 255, ctr ? 230 : (edge ? 23 : 234),
                      ctr ? 118 : (edge ? 68 : 0), pwm);
        }
      }
      const int litSide = min(7, (int)lroundf(u * 7.0f));
      for (int i = 0; i < NUM_SIDE_LEDS; i++) {
        const int barIdx = 6 - i;
        if (barIdx < litSide) {
          const uint8_t sr = (barIdx < 4) ? 0 : 255;
          const uint8_t sg = (barIdx < 4) ? 230 : 234;
          const uint8_t sb = (barIdx < 4) ? 118 : 0;
          setGammaLed((uint8_t)(NUM_TOP_LEDS + i), sr, sg, sb, 1.0f);
          setGammaLed((uint8_t)(NUM_TOP_LEDS + NUM_SIDE_LEDS + i), sr, sg, sb,
                      1.0f);
        }
      }
    } else if (stage == 6) {
      if (((nowMs / 160UL) % 2UL) == 0) {
        for (int i = 0; i < TOTAL_LEDS; i++)
          setGammaLed((uint8_t)i, 255, 23, 68, 1.0f);
      }
    } else if (stage == 7) {
      const float loc = elapsed - 12.0f;
      const bool brkPhase = (loc >= 0.9f);
      const float u =
          constrain((brkPhase ? (loc - 0.9f) : loc) / 0.9f, 0.0f, 1.0f);
      const float units = u * 7.0f;
      const float latUnits = u * 3.5f;
      for (int i = 0; i < NUM_SIDE_LEDS; i++) {
        const float longI =
            constrain(units - (float)(brkPhase ? i : (6 - i)), 0.0f, 1.0f);
        if (longI > 0.04f) {
          setGammaLed((uint8_t)(NUM_TOP_LEDS + i), brkPhase ? 255 : 0,
                      brkPhase ? 23 : 230, brkPhase ? 68 : 118, longI);
          setGammaLed((uint8_t)(NUM_TOP_LEDS + NUM_SIDE_LEDS + i),
                      brkPhase ? 255 : 0, brkPhase ? 23 : 230,
                      brkPhase ? 68 : 118, longI);
        }
        const float latI = constrain(latUnits - (float)abs(i - 3), 0.0f, 1.0f);
        if (latI > 0.04f) {
          const uint8_t sideBase =
              brkPhase ? (NUM_TOP_LEDS + NUM_SIDE_LEDS) : NUM_TOP_LEDS;
          setGammaLed((uint8_t)(sideBase + i), 0, 229, 255, latI);
        }
      }
    } else if (stage == 8) {
      const float u = constrain((elapsed - 13.8f) / 1.6f, 0.0f, 1.0f);
      const int regenLeds = 1 + (int)floorf(u * 4.0f);
      for (int i = 0; i < NUM_SIDE_LEDS; i++) {
        const bool fric = (i < 2);
        const bool reg = ((6 - i) < regenLeds);
        if (fric || reg) {
          setGammaLed((uint8_t)(NUM_TOP_LEDS + i), fric ? 255 : 0,
                      fric ? 35 : 229, fric ? 60 : 220, 0.95f);
          setGammaLed((uint8_t)(NUM_TOP_LEDS + NUM_SIDE_LEDS + i),
                      fric ? 255 : 0, fric ? 35 : 229, fric ? 60 : 220, 0.95f);
        }
      }
    } else if (stage == 9) {
      const bool absEven = ((nowMs / 85UL) % 2UL) == 0;
      const bool escOn = ((nowMs / 115UL) % 2UL) == 0;
      const bool tcOn = ((nowMs / 95UL) % 2UL) == 0;
      setGammaLed(0, 255, absEven ? 23 : 255, absEven ? 68 : 255, 1.0f);
      setGammaLed(8, 255, absEven ? 23 : 255, absEven ? 68 : 255, 1.0f);
      if (escOn)
        setGammaLed(1, 255, 234, 0, 1.0f);
      if (tcOn)
        setGammaLed(7, 0, 176, 255, 1.0f);
    } else if (stage == 10) {
      if ((elapsed - 17.0f) < 0.75f) {
        const bool flip = ((nowMs / 130UL) % 2UL) == 0;
        for (int i = 0; i < NUM_TOP_LEDS; i++) {
          const bool isBlue = (((i + (flip ? 1 : 0)) & 1) == 0);
          setGammaLed((uint8_t)i, 0, isBlue ? 176 : 229, isBlue ? 255 : 249,
                      0.95f);
        }
      } else {
        const float phase = (float)(nowMs % 1400UL) / 1400.0f * 4.2f;
        for (int k = 0; k < 5; k++) {
          const float inten = max(0.18f, 1.0f - fabsf((float)k - phase) * 0.5f);
          setGammaLed((uint8_t)(4 - k), 255, 175, 0, inten);
          setGammaLed((uint8_t)(4 + k), 255, 175, 0, inten);
        }
      }
    } else {
      const bool redPhase = ((nowMs / 160UL) % 2UL) == 0;
      for (int i = 0; i < TOTAL_LEDS; i++) {
        setGammaLed((uint8_t)i, 255, redPhase ? 23 : 255, redPhase ? 68 : 255,
                    1.0f);
      }
    }
    ledBus.show(true);
    return;
  }

  // 1b. Live LED Brightness Slider Preview Bar (shows exact physical brightness
  // while sliding)
  if (st.ledPreviewTimerSec > 0.0f) {
    if (masterBrt > 0) {
      for (int i = 0; i < TOTAL_LEDS; i++) {
        leds[i] =
            (i < NUM_TOP_LEDS) ? HudRgb(255, 255, 255) : HudRgb(0, 229, 255);
      }
    }
    ledBus.show();
    return;
  }

  // 2. Green GO Flash
  if (st.greenGoFlash && nowMs < st.greenGoExpireMs) {
    bool on = ((nowMs / 65) % 2) == 0;
    if (on) {
      for (int i = 0; i < TOTAL_LEDS; i++)
        setGammaLed(i, 0, 230, 118, 1.0f);
    }
    ledBus.show();
    return;
  }

  // 2b. Red-Light Foul Flash (~1200 ms, survives transition to STATE_RUNNING)
  if (DragTimer::instance().isRedFoulFlashActive(nowMs)) {
    bool on = ((nowMs / 100UL) % 2UL) == 0;
    if (on) {
      for (int i = 0; i < TOTAL_LEDS; i++)
        setGammaLed((uint8_t)i, 255, 23, 68, 1.0f);
    }
    ledBus.show();
    return;
  }

  // 3. Staging / Countdown Sequences
  const StageDef activeStageDef = hudResolveStage(st);
  if (st.runState == STATE_STAGING_COUNTDOWN) {
    if (activeStageDef.type == TYPE_DRAG) {
      if (st.drag.redLit) {
        bool on = ((nowMs / 120) % 2) == 0;
        if (on)
          for (int i = 0; i < NUM_TOP_LEDS; i++)
            setGammaLed(i, 255, 23, 68, 1.0f);
      } else if (st.drag.greenLit) {
        for (int i = 0; i < NUM_TOP_LEDS; i++)
          setGammaLed(i, 0, 230, 118, 1.0f);
      } else {
        setGammaLed(0, 0, 229, 255, 0.9f);
        setGammaLed(1, 0, 229, 255, 0.9f);
        setGammaLed(7, 0, 229, 255, 0.9f);
        setGammaLed(8, 0, 229, 255, 0.9f);
        if (st.drag.amberLit[0]) {
          setGammaLed(2, 255, 234, 0, 1.0f);
          setGammaLed(6, 255, 234, 0, 1.0f);
        }
        if (st.drag.amberLit[1]) {
          setGammaLed(3, 255, 234, 0, 1.0f);
          setGammaLed(5, 255, 234, 0, 1.0f);
        }
        if (st.drag.amberLit[2]) {
          setGammaLed(4, 255, 234, 0, 1.0f);
        }
      }
      // Side towers remain dark during Drag staging countdown
    } else if (activeStageDef.type == TYPE_TRACK) {
      static const uint8_t pods[5] = {0, 2, 4, 6, 8};
      float elapsed =
          max(0.0f, st.track.f1StartDurationSec - st.wrcCountdownSec);
      int litPods = constrain((int)floorf(elapsed), 0, 5);
      for (int p = 0; p < litPods; p++)
        setGammaLed(pods[p], 255, 23, 68, 1.0f);
      for (int i = 0; i < NUM_SIDE_LEDS; i++) {
        if (i < litPods) {
          setGammaLed((uint8_t)(NUM_TOP_LEDS + i), 255, 23, 68, 0.95f);
          setGammaLed((uint8_t)(NUM_TOP_LEDS + NUM_SIDE_LEDS + i), 255, 23, 68,
                      0.95f);
        }
      }
    } else {
      int secsLeft = constrain((int)ceilf(st.wrcCountdownSec), 0, 5);
      int activeTop =
          min((int)NUM_TOP_LEDS, (int)lroundf((float)secsLeft * 1.8f));
      int activeSide =
          min((int)NUM_SIDE_LEDS, (int)lroundf((float)secsLeft * 1.4f));
      bool isAmber = (st.wrcCountdownSec <= 2.0f);
      uint8_t wr = 255, wg = isAmber ? 234 : 23, wb = isAmber ? 0 : 68;
      for (int i = 0; i < activeTop; i++)
        setGammaLed((uint8_t)i, wr, wg, wb, 1.0f);
      for (int i = 0; i < NUM_SIDE_LEDS; i++) {
        if ((NUM_SIDE_LEDS - i) <= activeSide) {
          setGammaLed((uint8_t)(NUM_TOP_LEDS + i), wr, wg, wb, 0.95f);
          setGammaLed((uint8_t)(NUM_TOP_LEDS + NUM_SIDE_LEDS + i), wr, wg, wb,
                      0.95f);
        }
      }
    }
    ledBus.show();
    return;
  }

  // 3a. 2-Second Full-Screen Severe Alert 160ms Red/White LED Strobe
  if (isHudSevereAlertActive(nowMs)) {
    bool hi = ((nowMs / 160UL) % 2UL) == 0;
    for (int i = 0; i < TOTAL_LEDS; i++) {
      if (hi)
        setGammaLed((uint8_t)i, 255, 23, 68, 1.0f);
      else if (i < NUM_TOP_LEDS)
        setGammaLed((uint8_t)i, 255, 255, 255, 0.85f);
    }
    ledBus.show();
    return;
  }

  // 3b. Track Pit Limiter 180ms #00b0ff / #d500f9 alternating strobe on all 23
  // LEDs
  if (activeStageDef.type == TYPE_TRACK && st.track.pitLimiterOn &&
      st.resultsTimerSec <= 0.0f) {
    int flip = (int)((nowMs / 180UL) % 2UL);
    for (int i = 0; i < TOTAL_LEDS; i++) {
      bool isBlue = (((i + flip) & 1) == 0);
      setGammaLed((uint8_t)i, isBlue ? 0 : 213, isBlue ? 176 : 0,
                  isBlue ? 255 : 249, 0.95f);
    }
    ledBus.show();
    return;
  }

  // 3c. Stage Finished 250ms white alternating top-bar flash during results
  // banner
  if (st.resultsTimerSec > 0.0f) {
    int flip = (int)((nowMs / 250UL) % 2UL);
    for (int i = 0; i < NUM_TOP_LEDS; i++) {
      if (((i + flip) & 1) == 0) {
        setGammaLed((uint8_t)i, 255, 255, 255, 1.0f);
      }
    }
    ledBus.show();
    return;
  }

  // 3d. Track Post-Lap Hold 200ms flash on all 23 LEDs (first 0.8s of hold)
  const float lapFlashFloorSec = max(
      0.2f, (float)constrain((int)g_granularCfg.lapHoldDurSec, 2, 8) - 0.8f);
  if (activeStageDef.type == TYPE_TRACK &&
      st.track.lapHoldSec > lapFlashFloorSec && st.track.lapHoldKind != 0) {
    bool on = ((nowMs / 200UL) % 2UL) == 0;
    if (on) {
      uint8_t hr = (st.track.lapHoldKind == 2)
                       ? 224
                       : ((st.track.lapHoldKind == 1) ? 0 : 255);
      uint8_t hg = (st.track.lapHoldKind == 2)
                       ? 64
                       : ((st.track.lapHoldKind == 1) ? 230 : 23);
      uint8_t hb = (st.track.lapHoldKind == 2)
                       ? 251
                       : ((st.track.lapHoldKind == 1) ? 118 : 68);
      for (int i = 0; i < TOTAL_LEDS; i++) {
        setGammaLed((uint8_t)i, hr, hg, hb, 1.0f);
      }
    }
    ledBus.show();
    return;
  }

  // 4. GT3 Redline Blink-Only Flash (ICE only; Green -> Yellow -> 160ms
  // Blinking Red, NO solid Red)
  const uint16_t flashRpm = (uint16_t)(st.redlineRpm * 0.965f);
  const bool shiftGateActive =
      !st.evMode && (st.shiftTestTimerSec > 0.0f ||
                     (st.shiftLightsOn && (st.obdOk || st.demoSimOn)));
  const bool inRedlineStrobe = shiftGateActive && (st.rpm >= flashRpm);

  const bool enableDeltaLeds = g_granularCfg.ledDeltaOn;
  const bool spillDeltaToSides = g_granularCfg.ledDeltaSpillOn;
  const bool enableHazardLeds = g_granularCfg.ledHazardOn;
  const bool enableChassisAidLeds = g_granularCfg.ledChassisAidOn;
  const bool enableSideGForceLeds = g_granularCfg.ledSideGOn;
  const bool linearDeltaCurve = g_granularCfg.deltaLedLinear;
  if (inRedlineStrobe) {
    bool strobeOn = ((nowMs / 160UL) % 2UL) == 0;
    if (strobeOn) {
      for (int i = 0; i < NUM_TOP_LEDS; i++)
        setGammaLed(i, 255, 23, 68, 1.0f);
      if (st.sideLedMode == SIDE_RPM_LADDER) {
        for (int i = NUM_TOP_LEDS; i < TOTAL_LEDS; i++)
          setGammaLed(i, 255, 23, 68, 1.0f);
      }
    }
  } else if (activeStageDef.type == TYPE_DASH) {
    // 5b. Free Mode Dashboard: 9-LED Horizontal RPM Shift Bar
    //     3 center GREEN [3,4,5], 2 on each side YELLOW [1,2] & [6,7], 1 on
    //     each edge RED [0] & [8]
    uint16_t minRpmDash = (uint16_t)(st.redlineRpm * 0.32f);
    float spanDash = (float)max(1, (int)flashRpm - (int)minRpmDash);
    float normDash =
        st.evMode ? constrain(fabsf(st.evPowerKw) /
                                  max(40.0f, (float)st.evMaxDriveKw),
                              0.0f, 1.0f)
                  : ((st.obdOk || st.demoSimOn || st.shiftTestTimerSec > 0.0f)
                         ? constrain((float)((int)st.rpm - (int)minRpmDash) /
                                         spanDash,
                                     0.0f, 1.0f)
                         : 0.0f);
    float prog5 = normDash * 5.0f;
    for (int k = 0; k < NUM_TOP_LEDS; k++) {
      int dist = abs(k - 4);
      float pwm = constrain(prog5 - (float)dist, 0.0f, 1.0f);
      if (pwm > 0.04f) {
        const bool isCenterGreen = (k >= 3 && k <= 5);
        const bool isEdgeRed = (k == 0 || k == 8);
        uint8_t lr = isCenterGreen ? 0 : 255;
        uint8_t lg = isCenterGreen ? 230 : (isEdgeRed ? 23 : 234);
        uint8_t lb = isCenterGreen ? 118 : (isEdgeRed ? 68 : 0);
        setGammaLed((uint8_t)k, lr, lg, lb, pwm);
      }
    }
    if (shiftGateActive && st.sideLedMode == SIDE_RPM_LADDER) {
      int litSide = min(7, (int)floorf(normDash * 7.0f));
      for (int i = 0; i < NUM_SIDE_LEDS; i++) {
        int barIdx = 6 - i;
        if (barIdx < litSide) {
          uint8_t sr = (barIdx < 4) ? 0 : 255;
          uint8_t sg = (barIdx < 4) ? 230 : 234;
          uint8_t sb = (barIdx < 4) ? 118 : 0;
          setGammaLed((uint8_t)(NUM_TOP_LEDS + i), sr, sg, sb, 1.0f);
          setGammaLed((uint8_t)(NUM_TOP_LEDS + NUM_SIDE_LEDS + i), sr, sg, sb,
                      1.0f);
        }
      }
    }
  } else if (activeStageDef.type == TYPE_TRACK &&
             st.track.stint == STINT_COOL && st.runState == STATE_RUNNING) {
    // 5. Track Cool-Down Stint Cyan Wave
    float phase = (float)(nowMs % 1600) / 1600.0f * 4.5f;
    for (int k = 0; k < 5; k++) {
      float inten = max(0.15f, 1.0f - fabsf((float)k - phase) * 0.45f);
      setGammaLed(4 - k, 0, 229, 255, inten);
      setGammaLed(4 + k, 0, 229, 255, inten);
    }
  } else if (activeStageDef.type == TYPE_TRACK &&
             st.runState == STATE_RUNNING &&
             !(st.track.lapHoldSec > 0.0f && st.track.lapHoldKind != 0) &&
             !st.track.pitLimiterOn && st.track.curLapFlag == LAP_OUTLAP) {
    // 5b. Track Outlap Armed Amber Wave ("TIMED LAP STARTS AT S/F")
    float phase = (float)(nowMs % 1400UL) / 1400.0f * 4.2f;
    for (int k = 0; k < 5; k++) {
      float inten = max(0.18f, 1.0f - fabsf((float)k - phase) * 0.50f);
      setGammaLed(4 - k, 255, 175, 0, inten);
      setGammaLed(4 + k, 255, 175, 0, inten);
    }
  } else if (st.powerPhase == PHASE_RUN && st.runState == STATE_IDLE &&
             !st.demoSimOn && activeStageDef.type != TYPE_DASH &&
             st.resultsTimerSec <= 0.0f && !st.track.pitLimiterOn) {
    // 5c. Idle GNSS Adequacy Progress Bar (turns off once adequate fix is held)
    const hud_pure::GnssAdequacyState adeq = hud_pure::evalGnssAdequacyProgress(
        st.ubloxOnline, st.gpsFixOk, st.satsTracked, st.satsUsed, st.hdop,
        st.gnssRaw.hAccM, s_gnssAdeqLatch, NUM_TOP_LEDS);
    if (adeq.adequate && !s_gnssAdeqLatch) {
      s_gnssAdeqFlashUntilMs = nowMs + 650UL;
    }
    s_gnssAdeqLatch = adeq.adequate;

    if (!adeq.adequate) {
      if (adeq.progress > 0.0f) {
        uint8_t pr = 255, pg = 28, pb = 48;
        if (adeq.progress >= 0.68f) {
          pr = 0;
          pg = 229;
          pb = 255;
        } else if (adeq.progress >= 0.35f) {
          pr = 255;
          pg = 175;
          pb = 0;
        }
        const float maxInten = st.gpsFixOk ? 0.65f : 0.35f;
        const float fillPos = adeq.progress * (float)NUM_TOP_LEDS;
        const float pulse =
            0.55f + 0.45f * sinf((float)(nowMs % 833UL) * 0.0075428f);
        for (int k = 0; k < NUM_TOP_LEDS; k++) {
          float frac = constrain(fillPos - (float)k, 0.0f, 1.0f);
          if (frac <= 0.02f)
            continue;
          const bool isLead = (k + 1 == (int)adeq.litLeds);
          float inten = maxInten * frac * (isLead ? pulse : 1.0f);
          setGammaLed((uint8_t)k, pr, pg, pb, inten);
        }
      }
    } else if (s_gnssAdeqFlashUntilMs != 0 &&
               (int32_t)(nowMs - s_gnssAdeqFlashUntilMs) < 0) {
      for (int k = 0; k < NUM_TOP_LEDS; k++) {
        setGammaLed((uint8_t)k, 0, 230, 118, 0.70f);
      }
    } else {
      s_gnssAdeqFlashUntilMs = 0;
    }
  } else if (activeStageDef.type == TYPE_TRACK &&
             st.track.overtakeBannerSec > 1.8f && enableDeltaLeds) {
    // Celebratory Overtake LED Wave (Purple for P1, Emerald/Cyan for P2+)
    const bool tookP1 = (st.track.overtakeNewPos == 1);
    const uint32_t phase = (nowMs / 55UL) % 10UL;
    const int radius = (phase <= 4UL) ? (int)phase : (int)(9UL - phase);
    const uint8_t cr = tookP1 ? 224 : 0;
    const uint8_t cg = tookP1 ? 64 : 235;
    const uint8_t cb = tookP1 ? 251 : 170;
    for (int k = 0; k < NUM_TOP_LEDS; k++) {
      const int d = abs(k - 4);
      const float brt = (d == radius) ? 1.0f : ((d < radius) ? 0.35f : 0.08f);
      setGammaLed((uint8_t)k, cr, cg, cb, brt);
    }
  } else {
    // 6. Center-Out Delta LEDs (Non-Linear 0..1s->2.5, 1..5s->MAX or Linear)
    if (enableDeltaLeds &&
        (st.gpsFixOk || st.demoSimOn || activeStageDef.type == TYPE_DRAG)) {
      static const uint8_t kDeltaAheadSeq[12] = {4,  5,  6,  7,  8,  16,
                                                 17, 18, 19, 20, 21, 22};
      static const uint8_t kDeltaBehindSeq[12] = {4,  3,  2,  1,  0,  9,
                                                  10, 11, 12, 13, 14, 15};

      const bool noObd = !shiftGateActive;
      const int maxLeds =
          (noObd && !enableSideGForceLeds && spillDeltaToSides)
              ? 12
              : (noObd ? 5 : 4);

      const float purpleThresh =
          hudPurpleDeltaThresholdSec(st, activeStageDef.type);
      const float absD = fabsf(st.deltaSec);
      float progress = 0.0f;
      if (linearDeltaCurve) {
        const float maxScaleSec =
            hudAutoDeltaScaleSec(st, activeStageDef.type);
        progress =
            constrain((absD / maxScaleSec) * (float)maxLeds, 0.0f,
                      (float)maxLeds);
      } else if (absD <= 1.0f) {
        progress = absD * 2.5f;
      } else {
        const float tailFrac = constrain((absD - 1.0f) / 4.0f, 0.0f, 1.0f);
        progress = 2.5f + tailFrac * ((float)maxLeds - 2.5f);
      }

      const bool isAhead = (st.deltaSec <= 0.0f);
      const bool isPurple = (st.deltaSec <= -purpleThresh);
      const uint8_t dr = isAhead ? (isPurple ? 224 : 0) : 255;
      const uint8_t dg = isAhead ? (isPurple ? 64 : 230) : 23;
      const uint8_t db = isAhead ? (isPurple ? 251 : 118) : 68;
      const uint8_t *seq = isAhead ? kDeltaAheadSeq : kDeltaBehindSeq;

      for (int k = 0; k < maxLeds; k++) {
        const float pwm = constrain(progress - (float)k, 0.0f, 1.0f);
        if (pwm > 0.02f) {
          setGammaLed(seq[k], dr, dg, db, pwm);
        }
      }
    }

    // 7. Hazard Perimeter Pulse [0,8] from CAUTION / DANGER pacenotes
    if (enableHazardLeds && st.hazardLedTimerSec > 0.0f &&
        ((nowMs / 200UL) % 2UL) == 0) {
      uint8_t hr = 255, hg = st.hazardLedRed ? 23 : 234,
              hb = st.hazardLedRed ? 68 : 0;
      setGammaLed(0, hr, hg, hb, 0.85f);
      setGammaLed(8, hr, hg, hb, 0.85f);
    }
  }

  // 8. ICE Shift Progression [0,8] & Optional SIDE_RPM_LADDER (Green ->
  // Yellow ONLY before blinking Red; gear-adaptive early lead-in in G1/G2).
  // Kept active during Track STINT_COOL cooldown laps and LAP_OUTLAP outlaps.
  if (!inRedlineStrobe && activeStageDef.type != TYPE_DASH) {
    const uint16_t effShiftStart = hud_pure::gearAdaptiveShiftStartRpm(
        st.shiftStartRpm, st.redlineRpm, st.gear);
    if (shiftGateActive && st.rpm >= effShiftStart) {
      float p = constrain((float)(st.rpm - effShiftStart) /
                              (float)max(1, (int)flashRpm - (int)effShiftStart),
                          0.0f, 1.0f);
      uint8_t sr = (p < 0.50f) ? 0 : 255;
      uint8_t sg = (p < 0.50f) ? 230 : 234;
      uint8_t sb = (p < 0.50f) ? 118 : 0;
      setGammaLed(0, sr, sg, sb, 1.0f);
      setGammaLed(8, sr, sg, sb, 1.0f);

      if (st.sideLedMode == SIDE_RPM_LADDER) {
        int litCount = min(7, (int)floorf(p * 7.0f) + 1);
        for (int i = 0; i < NUM_SIDE_LEDS; i++) {
          int barIdx = 6 - i; // bottom-up
          if (barIdx < litCount) {
            uint8_t lr = (barIdx < 4) ? 0 : 255;
            uint8_t lg = (barIdx < 4) ? 230 : 234;
            uint8_t lb = (barIdx < 4) ? 118 : 0;
            setGammaLed((uint8_t)(NUM_TOP_LEDS + i), lr, lg, lb, 1.0f);
            setGammaLed((uint8_t)(NUM_TOP_LEDS + NUM_SIDE_LEDS + i), lr, lg, lb,
                        1.0f);
          }
        }
      }
    }
  }

  // 9. Outer 2-Per-Side Chassis Safety Aids [0,1] & [7,8]
  if (enableChassisAidLeds) {
    renderOuterChassisAids(st, nowMs);
  }

  // 10. Side 2x7 Towers: EV Dual-Regen/Fric or ICE Dual-Axis G-Bars
  if (enableSideGForceLeds) {
    renderSideGTowers(st);
  }
  ledBus.show();
}

// ============================================================================
// REAL-TIME DEMO / VIRTUAL PHYSICS ENGINE (WHEN DEMO MODE ENABLED ON BENCH)
// ============================================================================
void updatePeakGTelemetry() {
  float totG = hypotf(S.latG, S.longG);
  if (totG > S.peakG) {
    S.peakG = totG;
    S.peakLongG = S.longG;
    S.peakLatG = S.latG;
  }
  if (S.longG < -0.04f && (-S.longG) > S.peakAccelG)
    S.peakAccelG = -S.longG;
  if (S.longG > 0.04f && S.longG > S.peakBrakeG)
    S.peakBrakeG = S.longG;
  if (fabsf(S.latG) > S.peakLatMaxG)
    S.peakLatMaxG = fabsf(S.latG);
}
