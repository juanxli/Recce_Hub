#include "../core/hud_runtime.h"


void startStageCountdown() {
  const StageDef st = hudResolveStage(S);
  if (st.type == TYPE_DASH) {
    showHudToast(hudTr(STR_TOAST_DASH_NO_CD, S.uiLang), hudCol(COLOR_SKY),
                 1100);
    return;
  }
  if (!hudHasTimingGpsLock(S)) {
    AudioEngine::instance().enqueueTone(420, 90, 0.32f, 2, 45, false);
    showHudSevereAlert(
        S.uiLang == LANG_ES
            ? (!S.gpsFixOk ? "SIN SEÑAL GPS" : "POCOS SATÉLITES (<6)")
            : (!S.gpsFixOk ? "NO GPS LOCK" : "LOW GPS SATS (<6)"),
        S.uiLang == LANG_ES ? "INICIO BLOQUEADO · ESPERA FIX"
                            : "START BLOCKED · WAIT FOR FIX",
        COLOR_RED, 2000UL, SEVERE_ICON_GNSS);
    return;
  }
  S.menuOpen = false;
  S.pitOverlayOpen = false;
  S.driverTagEditOpen = false;
  S.trackNameEditOpen = false;
  S.timeslipOpen = false;
  S.resultsTimerSec = 0.0f;
  S.rallyJumpStart = false;

  if (st.type == TYPE_DRAG) {
    DragTimer::instance().armTree();
    return;
  }

  resetStageRunState(false);
  S.runState = STATE_STAGING_COUNTDOWN;
  S.greenGoFlash = false;
  S.lastCountdownBeep = -1;
  if (S.demoSimOn) {
    S.gear = 1;
    S.rpm = (uint16_t)(S.redlineRpm * 0.65f);
  }

  if (st.type == TYPE_TRACK) {
    uint32_t randHoldMs = 600 + (esp_random() % 2400);
    S.track.f1StartDurationSec = 5.0f + (float)randHoldMs / 1000.0f;
    S.wrcCountdownSec = S.track.f1StartDurationSec;
    S.track.f1LastLitPod = 0;
    showHudToast(S.uiLang == LANG_ES ? "5 LUCES F1 ACTIVAS"
                                     : "F1 5 LIGHTS ARMED",
                 hudCol(COLOR_RED), 1200);
  } else if (isHillClimbActive(S, st)) {
    S.wrcCountdownSec = 5.0f;
    AudioEngine::instance().enqueueTone(920, 75, 0.35f, 1, 0, false);
    showHudToast(S.uiLang == LANG_ES ? "SUBIDA · SALIDA 5s"
                                     : "HILL CLIMB · 5s START",
                 hudCol(COLOR_EMERALD_BRIGHT), 1200);
  } else {
    S.wrcCountdownSec = 5.0f;
    AudioEngine::instance().enqueueCue(CUE_C_5, false);
    AudioEngine::instance().enqueueTone(880, 75, 0.35f, 1, 0, false);
    showHudToast(S.uiLang == LANG_ES ? "CUENTA ATRÁS WRC 5s"
                                     : "WRC 5s COUNTDOWN",
                 hudCol(COLOR_AMBER), 1200);
  }
  hudNotifyCamEvent(CAM_EVT_TREE_ARM);
}

void releaseStageLaunchNow() {
  const StageDef st = hudResolveStage(S);
  if (!hudHasTimingGpsLock(S)) {
    AudioEngine::instance().enqueueTone(420, 90, 0.32f, 2, 45, false);
    stopActiveStageRunLocked(nullptr, true);
    showHudSevereAlert(
        S.uiLang == LANG_ES
            ? (!S.gpsFixOk ? "SIN SEÑAL GPS" : "POCOS SATÉLITES (<6)")
            : (!S.gpsFixOk ? "NO GPS LOCK" : "LOW GPS SATS (<6)"),
        S.uiLang == LANG_ES ? "INICIO CANCELADO · ESPERA FIX"
                            : "START BLOCKED · WAIT FOR FIX",
        COLOR_RED, 2000UL, SEVERE_ICON_GNSS);
    return;
  }
  if (st.type == TYPE_DRAG) {
    DragTimer::instance().triggerManualOrEarlyLaunch();
    return;
  }

  S.wrcCountdownSec = 0.0f;
  S.runState = STATE_RUNNING;
  S.greenGoFlash = true;
  S.greenGoExpireMs = millis() + 950;
  S.elapsedSec = 0.0f;
  S.runStartUs = esp_timer_get_time();
  S.distMeters = 0.0f;
  S.gpsGatePassed = false;
  if (S.demoSimOn) {
    S.gear = 1;
    S.speedKph = 38.0f;
  }
#if !HUD_TESTING_DISABLE_ERRORS
  else if (!S.gpsFixOk && !S.obdOk) {
    showHudToast(S.uiLang == LANG_ES ? "SIN TELEM. GPS/OBD"
                                     : "NO GPS/OBD TELEM",
                 hudCol(COLOR_AMBER), 1400);
  }
#endif
  hudSetSyncTag("LAUNCH_SYNC");
  hudNotifyCamEvent(CAM_EVT_LAUNCH);

  AudioEngine::instance().enqueueTone(1760, 160, 0.45f, 1, 0, false);
  if (st.type == TYPE_RALLY) {
    RecceEngine::instance().ghostResetRun();
    resetHillClimbRunTelemetry(S.gpsAltM, S.gpsFixOk || S.demoSimOn);
    if (!isHillClimbActive(S, st)) {
      AudioEngine::instance().enqueueCue(CUE_GO, false);
      RecceEngine::instance().resetSpokenFlags();
      float stageLenM = st.lengthKm * 1000.0f;
      RecceNote rn0 = {};
      RecceNote rn1 = {};
      bool hasRn1 = false;
      uint16_t recceCnt = 0;
      if (RecceEngine::instance().copyNotePair(0, rn0, hasRn1, rn1,
                                               &recceCnt) &&
          recceCnt > 0) {
        if (rn0.distM <= 140) {
          int gapNext =
              hasRn1 ? max(0, (int)rn1.distM - (int)rn0.distM - 35) : 100;
          const char *lnk0 = hudRecceLinkToken(rn0.mods);
          const bool expInto0 = (lnk0 != nullptr && strcmp(lnk0, "INTO") == 0);
          const bool passInto0 =
              expInto0 || (!lnk0 && gapNext <= (int)RALLY_LAYOUT_INTO_GAP_M);
          char audioMods0[64] = "";
          hudFormatModsForAudio(rn0.mods, audioMods0, sizeof(audioMods0), true);
          bool isRed = (strcmp(rn0.sev, "RED") == 0);
          bool nearFin = ((float)rn0.distM >= stageLenM - 350.0f);
          AudioEngine::instance().enqueuePacenote((int)rn0.distM, rn0.dir,
                                                  rn0.grade, audioMods0,
                                                  passInto0, isRed, nearFin);
          RecceEngine::instance().markNoteSpoken(0);
          S.activePacenoteIdx = 0;
          S.lastSpokenNoteIdx = 0;
        }
      } else if (RecceEngine::instance().getNoteCount() == 0 &&
                 (S.stageIdx != 0 || S.demoSimOn)) {
        const Pacenote &p0 = PACENOTES[0];
        uint8_t g0 = parsePacenoteGrade(p0.grade, 6);
        bool isInto0 = (p0.distToNext <= RALLY_LAYOUT_INTO_GAP_M);
        AudioEngine::instance().enqueuePacenote(
            (int)RALLY_LAYOUT_FIRST_M, p0.dir, g0, p0.mod, isInto0,
            strcmp(p0.sev, "RED") == 0, stageLenM <= 470.0f);
        S.lastSpokenNoteIdx = 0;
        s_lastFallbackSeq = 0;
      }
    }
  }

  if (st.type == TYPE_TRACK) {
    hudTriggerLapSyncMarker(max<uint8_t>(1U, S.lapNum), millis());
  }
  if (S.littleFsOk) {
    hudStartTelemetryLog();
  }
  showHudToast(S.uiLang == LANG_ES ? "¡LUZ VERDE · YA!" : "GREEN LIGHT · GO!",
               hudCol(COLOR_EMERALD), 1100);
}

// Pre-load GPIO output latches HIGH BEFORE enabling OUTPUT or releasing
// deep-sleep pad hold so PIN_PMU_EN (display/touch rail) and PIN_TP_RST
// (CST226SE reset) stay continuously HIGH with ZERO LOW glitch.
void releaseDeepSleepPinHoldsGlitchFree() {
  gpio_set_level((gpio_num_t)PIN_PMU_EN, 1);
  gpio_set_direction((gpio_num_t)PIN_PMU_EN, GPIO_MODE_OUTPUT);
  gpio_set_level((gpio_num_t)PIN_PMU_EN, 1);
  gpio_set_level((gpio_num_t)PIN_TP_RST, 1);
  gpio_set_direction((gpio_num_t)PIN_TP_RST, GPIO_MODE_OUTPUT);
  gpio_set_level((gpio_num_t)PIN_TP_RST, 1);
  gpio_hold_dis((gpio_num_t)PIN_PMU_EN);
  gpio_hold_dis((gpio_num_t)PIN_TP_RST);
  gpio_deep_sleep_hold_dis();
}

static bool sy6970RawReadReg(uint8_t reg, uint8_t &outVal) {
  Wire.beginTransmission(SY6970_I2C_ADDR);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0)
    return false;
  if (Wire.requestFrom((int)SY6970_I2C_ADDR, 1) != 1)
    return false;
  int v = Wire.read();
  if (v < 0)
    return false;
  outVal = (uint8_t)v;
  return true;
}

static bool sy6970RawWriteReg(uint8_t reg, uint8_t val) {
  Wire.beginTransmission(SY6970_I2C_ADDR);
  Wire.write(reg);
  Wire.write(val);
  return Wire.endTransmission() == 0;
}

bool probeSy6970OffVbusQuick() {
  uint8_t r0b = 0, r11 = 0;
  const bool ok0b = sy6970RawReadReg(0x0B, r0b);
  const bool ok11 = sy6970RawReadReg(0x11, r11);
  return hud_pure::sy6970VbusPresentFromRegs(ok0b, r0b, ok11, r11);
}

void sy6970StopAdcRaw() {
  uint8_t r02 = 0;
  if (sy6970RawReadReg(0x02, r02)) {
    // Clear both CONV_START (bit 7) and CONV_RATE (bit 6) so continuous 1Hz
    // ADC does not stay active during deep sleep.
    sy6970RawWriteReg(0x02, (uint8_t)(r02 & ~0xC0U));
  }
}

static void readSy6970OffAdcLive(float &outBattV, uint16_t &outChgMa,
                                 bool &outFull, uint32_t maxWaitMs = 120UL) {
  // Trigger 1-shot ADC conversion on SY6970 (REG02 bit 7 = CONV_START, bit 6 = 0)
  uint8_t r02 = 0;
  if (sy6970RawReadReg(0x02, r02)) {
    sy6970RawWriteReg(0x02, (uint8_t)((r02 & ~0x40U) | 0x80U));
    const uint32_t tConv0 = millis();
    while ((millis() - tConv0) < maxWaitMs) {
      delay(12);
      uint8_t cur02 = 0;
      if (sy6970RawReadReg(0x02, cur02) && (cur02 & 0x80U) == 0U) {
        break;
      }
    }
  }
  uint8_t r0b = 0, r0e = 0, r12 = 0;
  const bool ok0b = sy6970RawReadReg(0x0B, r0b);
  const bool ok0e = sy6970RawReadReg(0x0E, r0e);
  const bool ok12 = sy6970RawReadReg(0x12, r12);

  const uint8_t chgStat = ok0b ? ((r0b >> 3) & 0x03U) : 0U;
  outFull = (chgStat == 3U);
  if (ok12) {
    outChgMa = (uint16_t)((uint16_t)(r12 & 0x7FU) * 50U);
  }
  if (ok0e) {
    const uint16_t mv = (uint16_t)(2304U + (uint16_t)(r0e & 0x7FU) * 20U);
    float rawV = (float)mv / 1000.0f;
    float irDrop =
        min(0.224f, ((float)max<uint16_t>(outChgMa, 250U) / 1000.0f) *
                        VTC6_IR_OHM);
    outBattV = constrain(rawV - (outFull ? 0.0f : irDrop), 2.80f, 4.22f);
  }
}

void readSy6970OffChargeInfo(uint8_t &outPct, bool &outFull,
                                    bool &outChgOff) {
  outPct = s_rtcSleepBattPct;
  float battV = 0.0f;
  uint16_t chgMa = 0;
  outFull = false;
  outChgOff = false;

  readSy6970OffAdcLive(battV, chgMa, outFull, 45UL);

  Preferences pHud;
  if (pHud.begin("t4s3_hud", true)) {
    outChgOff = pHud.getBool("chgOff", false);
    pHud.end();
  }

  if (outFull) {
    outPct = 100;
    return;
  }
  float ocvSoc = (battV > 2.60f) ? ocvToVtc6Soc(battV) : (float)outPct;
  float chosenSoc = ocvSoc;
  Preferences pBat;
  if (pBat.begin("t4s3_bat", true)) {
    if (pBat.getUChar("v", 0) == 1) {
      float savedMah =
          constrain(pBat.getFloat("remMah", -1.0f), 0.0f, VTC6_CAP_MAH);
      if (savedMah >= 0.0f) {
        float savedSoc = (savedMah / VTC6_CAP_MAH) * 100.0f;
        if (battV <= 2.60f || fabsf(savedSoc - ocvSoc) <= 22.0f) {
          chosenSoc = savedSoc;
        }
      }
    }
    pBat.end();
  }
  outPct = (uint8_t)constrain((int)lroundf(chosenSoc), 0, 100);
}

// Symmetric 12-step perimeter battery-charge LED gauge (sides bottom->top, then
// top outer->center). Zero display/touch interaction — pure LEDs.
void renderChargeLedRingFrame(uint8_t pct, bool isFull,
                                     uint32_t elapsedMs, uint32_t durMs) {
  for (int i = 0; i < TOTAL_LEDS; i++) {
    leds[i] = HudRgb(0, 0, 0);
  }
  if (durMs == 0UL || elapsedMs >= durMs) {
    return;
  }

  const uint8_t cr = isFull ? 0 : (pct <= 20 ? 255 : 0);
  const uint8_t cg = isFull ? 225 : (pct <= 20 ? 165 : 235);
  const uint8_t cb = isFull ? 255 : (pct <= 20 ? 0 : 95);

  const float targetLevel =
      isFull ? 11.5f : constrain(((float)pct / 100.0f) * 11.5f, 1.0f, 11.5f);
  const uint32_t riseMs = min<uint32_t>(550UL, durMs / 3UL);
  const uint32_t fadeMs = min<uint32_t>(450UL, durMs / 3UL);

  float riseFrac = (riseMs > 0UL)
                       ? constrain((float)elapsedMs / (float)riseMs, 0.0f, 1.0f)
                       : 1.0f;
  // Smooth ease-out curve for crisp fill-up
  riseFrac = 1.0f - (1.0f - riseFrac) * (1.0f - riseFrac);
  const float curHead = targetLevel * riseFrac;

  float envScale = 1.0f;
  if (elapsedMs + fadeMs > durMs) {
    envScale = constrain((float)(durMs - elapsedMs) / (float)fadeMs, 0.0f, 1.0f);
  }

  const float breathe =
      0.5f + 0.5f * sinf((float)elapsedMs * (2.0f * 3.1415926f / 900.0f));
  const float shimmerPos =
      fmodf((float)elapsedMs * 0.011f, targetLevel + 3.0f) - 1.5f;

  auto setRing = [&](int ringIdx, uint8_t r, uint8_t g, uint8_t b, float inten) {
    const float clamped = constrain(inten * envScale, 0.0f, 1.0f);
    const HudRgb px(gammaScale(r, clamped), gammaScale(g, clamped),
                    gammaScale(b, clamped));
    if (ringIdx >= 0 && ringIdx <= 6) {
      const int sideI = 6 - ringIdx;
      leds[NUM_TOP_LEDS + sideI] = px;
      leds[NUM_TOP_LEDS + NUM_SIDE_LEDS + sideI] = px;
    } else if (ringIdx >= 7 && ringIdx <= 11) {
      const int dx = ringIdx - 7;
      leds[dx] = px;
      if (dx != 4) {
        leds[8 - dx] = px;
      }
    }
  };

  for (int k = 0; k <= 11; k++) {
    const float d = curHead - (float)k;
    if (d < 0.0f) {
      continue;
    }
    const float fill = constrain(d + 0.20f, 0.0f, 1.0f);
    if (isFull) {
      const float inten = fill * (0.55f + 0.40f * breathe);
      setRing(k, cr, cg, cb, inten);
    } else {
      const bool isTip = (d < 1.05f && riseFrac >= 0.99f);
      float inten = fill * 0.68f;
      if (isTip) {
        inten = 0.28f + 0.72f * breathe;
      } else {
        const float sw = fabsf((float)k - shimmerPos);
        if (sw < 1.6f) {
          inten += (1.0f - sw / 1.6f) * 0.30f;
        }
      }
      setRing(k, cr, cg, cb, inten);
    }
  }
}

// Plays the LED battery-charge gauge while OFF (deep sleep or shutdown) without
// touching AMOLED or CST226SE.
// Returns: 0 = completed/unplugged, 1 = BTN2 pressed (hand over to boot hold),
//          2 = Touch pressed (hand over to boot hold).
static uint8_t playOffChargingLedAnim(uint8_t pct, bool isFull, uint32_t durMs,
                                      bool allowWakeBreak,
                                      bool ledBusAlreadyReady,
                                      bool pollVbusDrop) {
  initGamma22Lut();
  if (!ledBusAlreadyReady) {
    pinMode(PIN_5V_EN, OUTPUT);
    digitalWrite(PIN_5V_EN, HIGH);
    delay(20);
#if HUD_LED_DRIVER_HD107S
    ledBus.begin(PIN_LED_DATA, leds, TOTAL_LEDS, PIN_LED_CLK);
#else
    ledBus.begin(PIN_LED_DATA, leds, TOTAL_LEDS);
#endif
  }
  ledBus.setBrightness(140);
  ledBus.clear(true);

  const uint32_t t0 = millis();
  uint32_t lastVbusCheckMs = t0;
  uint8_t wakeHandover = 0;

  while ((millis() - t0) < durMs) {
    const uint32_t now = millis();
    if (allowWakeBreak) {
      if (digitalRead(PIN_BTN_2) == LOW) {
        wakeHandover = 1;
        break;
      }
      bool tpLift = false;
      if (digitalRead(PIN_TP_INT) == LOW ||
          (pollVbusDrop && cst226WakePollTouched(tpLift))) {
        wakeHandover = 2;
        break;
      }
    }
    if (pollVbusDrop && (now - lastVbusCheckMs) >= 200UL) {
      lastVbusCheckMs = now;
      if (!probeSy6970OffVbusQuick()) {
        s_rtcWasVbusOnSleep = false;
        break;
      }
    }
    renderChargeLedRingFrame(pct, isFull, now - t0, durMs);
    ledBus.show(true);
    delay(16);
  }

  if (wakeHandover != 0) {
    // Keep PIN_5V_EN & ledBus live so caller seamlessly transitions into the
    // 1.1s cyan boot-hold ring.
    ledBus.setBrightness(200);
    return wakeHandover;
  }

  ledBus.clear(true);
  delay(8);
  ledBus.endForSleep();
  if (!ledBusAlreadyReady) {
    digitalWrite(PIN_5V_EN, LOW);
  }
  return 0;
}

void armDeepSleepWakeupsAndSleep(bool waitFingerRelease,
                                        bool keepExistingHold) {
  pinMode(PIN_TP_INT, INPUT_PULLUP);
  pinMode(PIN_BTN_2, INPUT_PULLUP);
  if (waitFingerRelease) {
    uint32_t waitStart = millis();
    uint32_t highSince = 0;
    while ((millis() - waitStart) < 2200UL) {
      if (digitalRead(PIN_TP_INT) == HIGH && digitalRead(PIN_BTN_2) == HIGH) {
        if (highSince == 0)
          highSince = millis();
        if ((millis() - highSince) >= 140UL)
          break;
      } else {
        highSince = 0;
      }
      delay(10);
    }
  }

  // Keep CST226SE touch controller powered & out of reset while AMOLED stays in
  // SLPIN. When keepExistingHold is true (fast wake-and-resleep), leave the
  // existing hardware pad hold untouched so PIN_PMU_EN & PIN_TP_RST never dip.
  if (!keepExistingHold) {
    gpio_set_level((gpio_num_t)PIN_PMU_EN, 1);
    gpio_set_direction((gpio_num_t)PIN_PMU_EN, GPIO_MODE_OUTPUT);
    gpio_set_level((gpio_num_t)PIN_PMU_EN, 1);
    gpio_set_level((gpio_num_t)PIN_TP_RST, 1);
    gpio_set_direction((gpio_num_t)PIN_TP_RST, GPIO_MODE_OUTPUT);
    gpio_set_level((gpio_num_t)PIN_TP_RST, 1);
    gpio_hold_en((gpio_num_t)PIN_PMU_EN);
    gpio_hold_en((gpio_num_t)PIN_TP_RST);
    gpio_deep_sleep_hold_en();
  }

  // Wake Source 1: BTN 2 (RTC_GPIO21 LOW -> instant wake)
  rtc_gpio_init((gpio_num_t)PIN_BTN_2);
  rtc_gpio_set_direction((gpio_num_t)PIN_BTN_2, RTC_GPIO_MODE_INPUT_ONLY);
  rtc_gpio_pullup_en((gpio_num_t)PIN_BTN_2);
  rtc_gpio_pulldown_dis((gpio_num_t)PIN_BTN_2);
  esp_sleep_enable_ext0_wakeup((gpio_num_t)PIN_BTN_2, 0);

  // Wake Source 2: Screen Touch IRQ (RTC_GPIO8 LOW -> instant tap-to-wake) +
  // SY6970 PMU INT (RTC_GPIO5 LOW -> instant LED wake on USB-C plug/unplug).
  rtc_gpio_init((gpio_num_t)PIN_TP_INT);
  rtc_gpio_set_direction((gpio_num_t)PIN_TP_INT, RTC_GPIO_MODE_INPUT_ONLY);
  rtc_gpio_pullup_en((gpio_num_t)PIN_TP_INT);
  rtc_gpio_pulldown_dis((gpio_num_t)PIN_TP_INT);

  rtc_gpio_init((gpio_num_t)PIN_PMU_IRQ);
  rtc_gpio_set_direction((gpio_num_t)PIN_PMU_IRQ, RTC_GPIO_MODE_INPUT_ONLY);
  rtc_gpio_pullup_en((gpio_num_t)PIN_PMU_IRQ);
  rtc_gpio_pulldown_dis((gpio_num_t)PIN_PMU_IRQ);
  delayMicroseconds(50);

  uint64_t ext1Mask = (1ULL << PIN_TP_INT);
  const bool pmuIrqIdleHigh = (rtc_gpio_get_level((gpio_num_t)PIN_PMU_IRQ) == 1);
  if (pmuIrqIdleHigh) {
    ext1Mask |= (1ULL << PIN_PMU_IRQ);
  }
  esp_sleep_enable_ext1_wakeup(ext1Mask, ESP_EXT1_WAKEUP_ANY_LOW);

  // Wake Source 3: 1.5s RTC timer poll so plugging/unplugging USB-C while OFF
  // always triggers the LED charge gauge even if SY6970 INT doesn't fire EXT1.
  // Pad holds stay locked across timer polls and CST226SE I2C is checked on
  // every wake, so touch-to-wake is never reset or missed.
  esp_sleep_enable_timer_wakeup(1500000ULL);

  esp_deep_sleep_start();
}

bool s_wakeHoldCompleted = false;

uint16_t s_gnssDbdSavedEntries = 0;
uint16_t s_gnssDbdRestoredEntries = 0;
volatile bool s_gnssDbdDumpReq = false;

static void saveUbloxSosBackup() {
  uint8_t sosPayload[16] = {0x00, 0x00, 0x00, 0x00};
  ubxPacket sosPkt = {UBX_CLASS_UPD,
                      UBX_UPD_SOS,
                      4,
                      0,
                      0,
                      sosPayload,
                      0,
                      0,
                      SFE_UBLOX_PACKET_VALIDITY_NOT_DEFINED,
                      SFE_UBLOX_PACKET_VALIDITY_NOT_DEFINED};
  (void)ublox.sendCommand(&sosPkt, 200);
}

void enterDeepSleep() {
  static bool s_sleeping = false;
  if (s_sleeping)
    return;
  s_sleeping = true;

  // 1. Stop active camera recording before entering PHASE_SLEEP (~400ms max
  // wait with early exit)
  if (CamBleEngine::instance().stopRecording("SLEEP")) {
    const uint32_t camStopT0 = millis();
    while ((millis() - camStopT0) < 400UL &&
           CamBleEngine::instance().isStopPending()) {
      esp_task_wdt_reset();
      vTaskDelay(pdMS_TO_TICKS(15));
    }
  }

  // 2. Publish PHASE_SLEEP so Core 0 tasks self-park cleanly outside all
  // mutexes
  if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
    S.powerPhase = PHASE_SLEEP;
    if (S.lowBattAutoDimmed) {
      S.scrBrightPct = S.savedScrBrightPct;
      S.lowBattAutoDimmed = false;
    }
    xSemaphoreGive(xDataMutex);
  } else {
    S.powerPhase = PHASE_SLEEP;
  }
  s_sleepPhaseFlag.store(true, std::memory_order_release);
  if (hCore1FsBgTask) {
    xTaskNotifyGive(hCore1FsBgTask);
  }
  AudioEngine::instance().stopAll();
  BleRadioCoordinator::instance().stopAllForSleep();
  BleObdEngine::instance().disconnectClient();
  PhoneBridgeEngine::instance().disconnectClient();
  CamBleEngine::instance().disconnectClient();

  // 3. Cooperative self-park wait (<=2500ms) for all Core 0 tasks + Core 1
  // background LittleFS task
  bool sensorDone = false;
  const uint32_t parkT0 = millis();
  while ((millis() - parkT0) < 2500UL) {
    sensorDone =
        (!hSensorTask) || s_sensorParked.load(std::memory_order_acquire);
    const bool fsBgDone =
        (!hCore1FsBgTask) || s_fsBgParked.load(std::memory_order_acquire);
    const bool audioDone = (!AudioEngine::instance().isInitialized()) ||
                           AudioEngine::instance().isSleepParked();
    const bool obdDone = BleObdEngine::instance().isSleepParked();
    const bool phoneDone = PhoneBridgeEngine::instance().isSleepParked();
    const bool camDone = CamBleEngine::instance().isSleepParked();
    const bool scanDone = BleRadioCoordinator::instance().isSleepParked();
    if (sensorDone && fsBgDone && audioDone && obdDone && phoneDone &&
        camDone && scanDone)
      break;
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  // 4. Disarm Task Watchdog before sleeping & flushing LittleFS logs/queue
  if (hSensorTask) {
    esp_task_wdt_delete(hSensorTask);
  }
  esp_task_wdt_delete(nullptr);
  esp_task_wdt_deinit();

  saveSettingsNvs();
  if (s_saveGranularReq.exchange(false, std::memory_order_acq_rel)) {
    GranularCfg snapCfg{};
    if (xDataMutex &&
        xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
      snapCfg = g_granularCfg;
      xSemaphoreGive(xDataMutex);
    } else {
      snapCfg = g_granularCfg;
    }
    hud_granular::saveCfgNvs(snapCfg);
  }
  s_backupCfgFsReq.store(false, std::memory_order_release);
  (void)saveCalibrationBackupToLittleFs(false);
  saveBattNvs();
  saveFaultsNvs();
  showHudToast(S.uiLang == LANG_ES ? "REPOSO PROFUNDO..." : "DEEP SLEEP...",
               hudCol(COLOR_RED), 400);
  if (RecceEngine::instance().getNoteCount() > 0 &&
      RecceEngine::instance().isUnsavedDirty() && S.littleFsOk) {
    RecceEngine::instance().exportAllFormatsToSd(nullptr);
  }
  TelemetryLogger::instance().closeFile();
  TrackSessionManager::instance().flushSyncBeforeSleep();

  // Flush dark WS2812B frame and stop RMT hardware cleanly
  ledBus.clear(true);
  delay(10);
  ledBus.endForSleep();

  // Only access MAX-M10S UART if Sensor200Hz cleanly parked
  if (sensorDone && S.ubloxOnline) {
    if (S.littleFsOk && S.gpsFixOk && S.satsUsed >= 4) {
      (void)ubloxReadNavigationDatabaseToLittleFs(1800, false);
    }
    saveUbloxSosBackup();
    ublox.powerOff(0, 200);
    delay(25);
  }

  // Snapshot VBUS/battery state for RTC deep-sleep LED charge detection, then
  // put QSPI AMOLED panel into SLPIN (black) immediately while keeping CST226SE
  // alive. If USB-C is plugged in while shutting down, show the LED charge
  // gauge cleanly with the screen already off.
  bool sleepVbus = S.vbusPresent;
  uint8_t sleepPct = S.battPct;
  bool sleepFull = (S.chgStatus == 3 && S.vbusPresent);
  if (xWireMutex && xSemaphoreTake(xWireMutex, pdMS_TO_TICKS(150)) == pdTRUE) {
    sleepVbus = hudIsSy6970VbusPresentLocked();
    if (sleepVbus && S.battPresent) {
      const uint8_t st = (uint8_t)amoled.SY.chargeStatus();
      sleepFull = (st == 3);
      if (sleepFull)
        sleepPct = 100;
    }
    xSemaphoreGive(xWireMutex);
  }
  s_rtcWasVbusOnSleep = sleepVbus;
  s_rtcSleepBattPct = sleepPct;

  DisplayFastEngine::instance().suspendForSleep(500);
  amoled.setBrightness(0);
  amoled.disp_sleep();

  if (sleepVbus && S.battPresent && !S.chargeDisabled) {
    (void)playOffChargingLedAnim(sleepPct, sleepFull, 1800UL, false, false,
                                 false);
  }

  if (xWireMutex && xSemaphoreTake(xWireMutex, pdMS_TO_TICKS(250)) == pdTRUE) {
    if (bmi && S.imuOnline) {
      bmi->suspend();
    }
    // Keep SY6970 hardware buck charger running reliably during deep sleep:
    // disable 40s I2C watchdog so it never resets IINLIM/ICHG while asleep.
    amoled.SY.disableWatchdog();
    amoled.SY.writeRegister(0x0D, 0x91);
    enforceSy6970InputLimit3250Locked();
    if (!S.chargeDisabled && S.battPresent) {
      amoled.SY.enableCharge();
    } else {
      amoled.SY.disableCharge();
      setSy6970FastChargeMa(0);
    }
    setSy6970RegMasked(0x02, 0xC0, 0x00); // Stop CONV_START + CONV_RATE ADC
    amoled.SY.disableOTG();
    xSemaphoreGive(xWireMutex);
  }

  digitalWrite(PIN_5V_EN,
               LOW); // Power down 5V switched boost rail (LEDs + Amp + GNSS)
  if (sensorDone) {
    Wire.end();
  }
  armDeepSleepWakeupsAndSleep(true);
}

// ============================================================================
// WS2812B LED ENGINE (23 LEDs = 9 Top + 7 Left + 7 Right · Gamma 2.2)
// ============================================================================
void setGammaLed(uint8_t idx, uint8_t r, uint8_t g, uint8_t b,
                        float inten) {
  if (idx >= TOTAL_LEDS)
    return;
  leds[idx] =
      HudRgb(gammaScale(r, inten), gammaScale(g, inten), gammaScale(b, inten));
}

void hudTriggerHazardFlash(bool isDanger) {
  s_hazardPulseDanger = isDanger;
  __atomic_add_fetch(&s_hazardPulseSeq, 1U, __ATOMIC_RELEASE);
}

void hudPlaySensorAlarmTone(SensorAlertLevel lvl) {
  if (S.audioMode == AUDIO_MUTED || S.audioMode == AUDIO_VOICE_ONLY ||
      S.audioVolumePct == 0)
    return;
  if (lvl == ALERT_CRIT) {
    AudioEngine::instance().enqueueTone(1280, 75, 0.55f, 3, 20, true);
  } else if (lvl == ALERT_WARN) {
    AudioEngine::instance().enqueueTone(920, 75, 0.45f, 2, 20, false);
  } else if (lvl == ALERT_COLD) {
    AudioEngine::instance().enqueueTone(620, 80, 0.35f, 1, 0, false);
  }
}

void hudRequestObdDtcClear() {
  S.dtcCount = 0;
  S.dtcClearRequested = true;
  S.alarmAckHash = 0;
  S.alarmPopupHash = 0;
  S.alarmForceOpen = false;
}

void computeEvPowerAndBraking(float longG, float speedKph,
                              bool keepCanKw, float dtSec) {
  const bool imuSmoothMode =
      !keepCanKw && !S.demoSimOn && (S.evTelemetrySource == EV_SRC_IMU_FUSION);
  const float effLongG = (imuSmoothMode && s_evImuFilter.initialized)
                             ? s_evImuFilter.outLongG
                             : longG;
  const float m = max(800.0f, (float)S.evMassKg);
  const float g = 9.80665f;
  const float v = max(0.0f, speedKph / 3.6f);
  const float dragForceN = m * g * 0.013f + 0.404f * v * v;
  const float coastDragG = dragForceN / (m * g);
  S.evDragG = coastDragG;

  const float spdTaper =
      (speedKph <= 1.5f)
          ? 0.0f
          : ((speedKph < 12.0f) ? max(0.12f, (speedKph - 1.5f) / 10.5f) : 1.0f);
  float socTaper = 1.0f;
  if (S.evTelemetrySource == EV_SRC_OBD_HV_CAN && S.evSocPct > 85.0f) {
    socTaper = max(0.12f, 1.0f - ((S.evSocPct - 85.0f) / 15.0f) * 0.88f);
  }

  const float maxRegKw = max(15.0f, (float)S.evMaxRegenKw);
  const float maxRegenW = maxRegKw * 1000.0f * spdTaper * socTaper;
  const float maxRegenTorqueG = max(0.08f, S.evMaxRegenG) * spdTaper * socTaper;
  const float powerLimG = maxRegenW / (0.88f * m * g * max(v, 3.5f));
  const float motorRegenCapG = min(maxRegenTorqueG, powerLimG);
  const float nonFricCapG = motorRegenCapG + coastDragG;
  S.evRegenCapG = motorRegenCapG;

  // Hysteretic drive/regen transition prevents zero-crossing flicker on bumps
  bool isBrk = false;
  if (imuSmoothMode) {
    const float enterBrkG = max(0.042f, coastDragG + 0.012f);
    const float exitBrkG = max(0.018f, coastDragG - 0.004f);
    if (!s_evImuFilter.brkLatch && effLongG > enterBrkG) {
      s_evImuFilter.brkLatch = true;
    } else if (s_evImuFilter.brkLatch && effLongG < exitBrkG) {
      s_evImuFilter.brkLatch = false;
    }
    isBrk = s_evImuFilter.brkLatch;
  } else {
    isBrk = (effLongG > 0.03f);
  }

  float tgtPowerKw = 0.0f;
  float tgtRegenKw = 0.0f;
  float tgtRegenG = 0.0f;
  float tgtFricG = 0.0f;
  float tgtRegenFrac = 1.0f;

  if (isBrk) {
    const float totalBrkG = max(0.0f, effLongG);
    float nonFricG = min(totalBrkG, nonFricCapG);
    if (keepCanKw && S.evPowerKw < -0.5f) {
      float canRegenW = min(maxRegKw * 1000.0f, fabsf(S.evPowerKw) * 1000.0f);
      float canMotorG = canRegenW / (0.88f * m * g * max(v, 3.5f));
      nonFricG = min(totalBrkG, canMotorG + coastDragG);
    }
    const float fricG = max(0.0f, totalBrkG - nonFricG);
    const float motorBrkG = max(0.0f, nonFricG - coastDragG);
    float regenKw = keepCanKw ? max(0.0f, -S.evPowerKw)
                              : min(maxRegKw * socTaper,
                                    (motorBrkG * m * g * v * 0.88f) / 1000.0f);
    tgtRegenG = nonFricG;
    tgtFricG = fricG;
    tgtRegenFrac = (totalBrkG > 0.03f) ? (nonFricG / totalBrkG) : 1.0f;
    tgtRegenKw = regenKw;
    tgtPowerKw = -regenKw;
  } else {
    const float wheelForceN = max(0.0f, m * (-effLongG * g) + dragForceN);
    const float accG = max(0.0f, -effLongG);
    const float maxDrvKw = max(30.0f, (float)S.evMaxDriveKw);
    const float rawKw = (wheelForceN * v) / 910.0f +
                        ((accG > 0.05f && v < 8.0f) ? (accG * 14.0f) : 0.0f);
    const float driveKw = (effLongG > 0.018f) ? 0.0f : min(maxDrvKw, rawKw);
    tgtPowerKw = driveKw;
  }

  const bool evAct = isEvPowerActive(S);
  if (imuSmoothMode && dtSec > 0.0005f) {
    const float dt = constrain(dtSec, 0.001f, 0.05f);
    // Snappy output smoothing eliminates residual bump spikes without sluggish
    // overhang on throttle/regen transitions
    const float outTau = 0.045f + s_evImuFilter.bumpEnv * 0.11f;
    const float aOut = dt / (outTau + dt);
    const float maxSlewKw =
        max(220.0f, 1.85f * max(40.0f, (float)S.evMaxDriveKw)) * dt;
    const float dPwr =
        constrain((tgtPowerKw - s_evImuFilter.smoothPowerKw) * aOut, -maxSlewKw,
                  maxSlewKw);
    s_evImuFilter.smoothPowerKw += dPwr;
    if (fabsf(s_evImuFilter.smoothPowerKw) < 0.4f && fabsf(tgtPowerKw) < 0.4f) {
      s_evImuFilter.smoothPowerKw = 0.0f;
    }
    const float dReg =
        constrain((tgtRegenKw - s_evImuFilter.smoothRegenKw) * aOut, -maxSlewKw,
                  maxSlewKw);
    s_evImuFilter.smoothRegenKw = max(0.0f, s_evImuFilter.smoothRegenKw + dReg);
    s_evImuFilter.smoothRegenG +=
        (tgtRegenG - s_evImuFilter.smoothRegenG) * aOut;
    s_evImuFilter.smoothFricG += (tgtFricG - s_evImuFilter.smoothFricG) * aOut;
    if (s_evImuFilter.smoothRegenKw < 0.3f && tgtRegenKw < 0.3f) {
      s_evImuFilter.smoothRegenKw = 0.0f;
    }
    if (s_evImuFilter.smoothFricG < 0.015f && tgtFricG < 0.015f) {
      s_evImuFilter.smoothFricG = 0.0f;
    }
    S.evPowerKw = s_evImuFilter.smoothPowerKw;
    S.evRegenKw = s_evImuFilter.smoothRegenKw;
    S.evRegenG = max(0.0f, s_evImuFilter.smoothRegenG);
    S.evFricG = max(0.0f, s_evImuFilter.smoothFricG);
    const float totSmG = S.evRegenG + S.evFricG;
    S.evRegenFrac = (totSmG > 0.03f) ? (S.evRegenG / totSmG) : 1.0f;
  } else {
    S.evRegenG = tgtRegenG;
    S.evFricG = tgtFricG;
    S.evRegenFrac = tgtRegenFrac;
    S.evRegenKw = tgtRegenKw;
    if (!keepCanKw) {
      S.evPowerKw = tgtPowerKw;
      s_evImuFilter.smoothPowerKw = tgtPowerKw;
      s_evImuFilter.smoothRegenKw = tgtRegenKw;
      s_evImuFilter.smoothRegenG = tgtRegenG;
      s_evImuFilter.smoothFricG = tgtFricG;
    }
  }

  if (evAct) {
    if (S.evPowerKw > S.evPeakDriveKw)
      S.evPeakDriveKw = S.evPowerKw;
    if (S.evRegenKw > S.evPeakRegenKw)
      S.evPeakRegenKw = S.evRegenKw;
  }

  if (!keepCanKw) {
    const float hvNom = (S.evMaxDriveKw >= 400) ? 740.0f : 385.0f;
    const float sagSlope = (S.evMaxDriveKw >= 400) ? 0.06f : 0.09f;
    S.evHvPackV =
        (int16_t)lroundf(hvNom * (0.88f + (S.evSocPct / 100.0f) * 0.18f) -
                         S.evPowerKw * sagSlope);
  }
}

void updateChassisAidStates(uint32_t nowMs) {
  bool demoCycleAbs = false, demoCycleEsc = false, demoCycleTc = false;
  if (S.chassisAidDemoOn) {
    uint8_t phase = (uint8_t)((nowMs / 1500UL) % 3UL);
    demoCycleAbs = (phase == 0);
    demoCycleEsc = (phase == 1);
    demoCycleTc = (phase == 2);
  }
  const ChassisAidThresholds th =
      hud_granular::getChassisAidThresholds(g_granularCfg.chassisAidPreset);
  const float combG = hypotf(S.longG, S.latG);
  S.absActive = S.manualAbs || demoCycleAbs ||
                (th.enabled && S.longG > th.brakeG && S.speedKph > 12.0f);
  S.escActive = S.manualEsc || demoCycleEsc ||
                (th.enabled && (combG > th.combG || fabsf(S.latG) > th.latG));
  S.tcActive = S.manualTc || demoCycleTc ||
               (th.enabled && S.longG < th.accelNegG && S.speedKph < 110.0f);
}

void hudApplyEvPresetLocked(uint8_t idx) {
  if (idx >= EV_PRESET_COUNT)
    idx = 0;
  S.evPresetIdx = idx;
  const EvVehiclePreset &p = EV_VEHICLE_PRESETS[idx];
  S.evMassKg = p.massKg;
  S.evMaxDriveKw = p.maxDriveKw;
  S.evMaxRegenKw = p.maxRegenKw;
  S.evMaxRegenG = p.maxRegenG;
  S.evPeakDriveKw = 0.0f;
  S.evPeakRegenKw = 0.0f;
  s_evImuFilter.reset();
  setEvDisplayLongGAtomic(0.0f);
  computeEvPowerAndBraking(S.longG, S.speedKph, false);
  s_saveSettingsReq = true;
}

void hudSetVehHealthPresetLocked(VehHealthSimPreset preset) {
  S.vehSimPreset = preset;
  S.alarmAckHash = 0;
  S.alarmPopupHash = 0;
  S.alarmForceOpen = false;
  S.dtcCount = 0;
  if (preset == VEH_SIM_NORM) {
    S.oilTempC = 96;
    S.oilPressBar = 4.1f;
    S.ectC = 91;
    S.iatTempC = 32;
    S.boostBar = 0.85f;
    S.car12vV = 14.1f;
    S.evCellTempC = 34;
    S.evInvTempC = 58;
    S.evMotTempC = 66;
    S.evSocPct = 78.0f;
    S.evAux12vV = 13.8f;
    S.evCellDeltaMv = 18;
    S.tpmsMinBar = 2.3f;
    S.brkTempC = 290;
    if (!S.demoSimOn && !isObdActiveState(S)) {
      S.sensorValidMask = 0;
    }
  } else {
    S.sensorValidMask |=
        (VALID_ECT | VALID_BOOST | VALID_OIL_TEMP | VALID_OIL_PRESS |
         VALID_IAT | VALID_CAR_12V | VALID_EV_BMS | VALID_EV_SOC | VALID_TPMS |
         VALID_BRK_TEMP);
    if (preset == VEH_SIM_COLD) {
      S.oilTempC = 46;
      S.oilPressBar = 4.6f;
      S.ectC = 52;
      S.iatTempC = 8;
      S.boostBar = 0.25f;
      S.car12vV = 14.3f;
      S.evCellTempC = 7;
      S.evInvTempC = 22;
      S.evMotTempC = 24;
      S.evSocPct = 62.0f;
      S.evAux12vV = 13.9f;
      S.evCellDeltaMv = 24;
      S.tpmsMinBar = 2.0f;
      S.brkTempC = 85;
    } else if (preset == VEH_SIM_WARN) {
      S.oilTempC = 123;
      S.oilPressBar = 1.6f;
      S.ectC = 102;
      S.iatTempC = 58;
      S.boostBar = 1.68f;
      S.car12vV = 13.6f;
      S.evCellTempC = 46;
      S.evInvTempC = 96;
      S.evMotTempC = 104;
      S.evSocPct = 92.0f;
      S.evAux12vV = 13.2f;
      S.evCellDeltaMv = 74;
      S.tpmsMinBar = 1.72f;
      S.brkTempC = 585;
    } else if (preset == VEH_SIM_CRIT) {
      S.oilTempC = 136;
      S.oilPressBar = 0.8f;
      S.ectC = 109;
      S.iatTempC = 71;
      S.boostBar = 1.92f;
      S.car12vV = 11.4f;
      S.evCellTempC = 53;
      S.evInvTempC = 114;
      S.evMotTempC = 122;
      S.evSocPct = 9.0f;
      S.evAux12vV = 11.5f;
      S.evCellDeltaMv = 138;
      S.tpmsMinBar = 1.32f;
      S.brkTempC = 725;
      S.dtcCount = 1;
      if (S.evMode) {
        snprintf(S.dtcs[0].code, sizeof(S.dtcs[0].code), "P0A80");
        S.dtcs[0].level = ALERT_CRIT;
        snprintf(S.dtcs[0].title, sizeof(S.dtcs[0].title),
                 "HV PACK CELL IMBALANCE");
        snprintf(S.dtcs[0].action, sizeof(S.dtcs[0].action),
                 "THERMAL DERATE / BOX NOW");
      } else {
        snprintf(S.dtcs[0].code, sizeof(S.dtcs[0].code), "P0524");
        S.dtcs[0].level = ALERT_CRIT;
        snprintf(S.dtcs[0].title, sizeof(S.dtcs[0].title), "OIL PRESS TOO LOW");
        snprintf(S.dtcs[0].action, sizeof(S.dtcs[0].action),
                 "KILL ENGINE / PULL OFF NOW");
      }
    } else if (preset == VEH_SIM_TIRE) {
      S.oilTempC = 98;
      S.oilPressBar = 4.0f;
      S.ectC = 92;
      S.iatTempC = 34;
      S.boostBar = 0.90f;
      S.car12vV = 14.1f;
      S.evCellTempC = 36;
      S.evInvTempC = 64;
      S.evMotTempC = 72;
      S.evSocPct = 74.0f;
      S.evAux12vV = 13.8f;
      S.evCellDeltaMv = 22;
      S.tpmsMinBar = 1.35f;
      S.brkTempC = 710;
    }
    if (S.evMode && (preset == VEH_SIM_WARN || preset == VEH_SIM_CRIT ||
                     preset == VEH_SIM_COLD)) {
      S.evTelemetrySource = EV_SRC_OBD_HV_CAN;
    }
    S.alarmForceOpen = true;
  }
  computeEvPowerAndBraking(S.longG, S.speedKph, false);
}

// PSRAM-cached active track polyline for Demo Sim (refreshed off xDataMutex
// in sensorTelemetryTask so stepDemoPhysics stays O(1) and on-track)
static TrackShapePt *s_demoShapePts = nullptr;
static float *s_demoShapeCumM = nullptr;
static uint16_t s_demoShapeCnt = 0;
static uint32_t s_demoShapeRev = 0xFFFFFFFFUL;
static bool s_demoShapeClosed = true;
static float s_demoShapeTotalM = 0.0f;
static uint16_t s_demoShapeSegHint = 0;
static double s_demoFallbackLat = 43.2310;
static double s_demoFallbackLon = -3.8920;

void refreshDemoTrackPolylineOffLock() {
  TrackSessionManager &tsm = TrackSessionManager::instance();
  const uint32_t curRev = tsm.activeShapeRevision();
  if (curRev == s_demoShapeRev)
    return;
  if (!s_demoShapePts) {
    s_demoShapePts = (TrackShapePt *)ps_calloc(
        TrackSessionManager::MAX_TRACK_SHAPE_PTS, sizeof(TrackShapePt));
    if (!s_demoShapePts) {
      s_demoShapePts = (TrackShapePt *)calloc(
          TrackSessionManager::MAX_TRACK_SHAPE_PTS, sizeof(TrackShapePt));
    }
  }
  if (!s_demoShapeCumM) {
    s_demoShapeCumM = (float *)ps_calloc(
        TrackSessionManager::MAX_TRACK_SHAPE_PTS + 1U, sizeof(float));
    if (!s_demoShapeCumM) {
      s_demoShapeCumM = (float *)calloc(
          TrackSessionManager::MAX_TRACK_SHAPE_PTS + 1U, sizeof(float));
    }
  }
  const TrackGateSpec trk = tsm.getActiveTrack();
  if (trk.sf.valid && !hud_pure::isNullIslandCoord(trk.sf.latA, trk.sf.lonA)) {
    s_demoFallbackLat = 0.5 * (trk.sf.latA + trk.sf.latB);
    s_demoFallbackLon = 0.5 * (trk.sf.lonA + trk.sf.lonB);
  }
  s_demoShapeCnt =
      (s_demoShapePts && s_demoShapeCumM)
          ? tsm.copyActiveTrackShape(s_demoShapePts,
                                     TrackSessionManager::MAX_TRACK_SHAPE_PTS)
          : 0;
  s_demoShapeClosed = (!trk.isStage && !trk.fin.valid && s_demoShapeCnt >= 3);
  s_demoShapeTotalM = 0.0f;
  s_demoShapeSegHint = 0;
  if (s_demoShapeCnt >= 2 && s_demoShapePts && s_demoShapeCumM) {
    s_demoShapeCumM[0] = 0.0f;
    float acc = 0.0f;
    const uint16_t segs =
        s_demoShapeClosed ? s_demoShapeCnt : (uint16_t)(s_demoShapeCnt - 1U);
    for (uint16_t i = 0; i < segs; i++) {
      const TrackShapePt &a = s_demoShapePts[i];
      const TrackShapePt &b = s_demoShapePts[(i + 1U) % s_demoShapeCnt];
      acc += max(0.05f, hudGpsDistMeters(a.lat, a.lon, b.lat, b.lon));
      s_demoShapeCumM[i + 1U] = acc;
    }
    s_demoShapeTotalM = acc;
  }
  s_demoShapeRev = curRev;
}

void stepDemoPhysics(float dt, uint32_t nowMs) {
  const StageDef st = hudResolveStage(S);
  float desiredLongG = 0.0f, desiredLatG = 0.0f;

  if (st.type == TYPE_DRAG) {
    float vMs = S.speedKph / 3.6f;
    float acc =
        8.4f * constrain(1.0f - (S.speedKph / 235.0f) * 0.52f, 0.25f, 1.0f);
    S.speedKph = constrain(S.speedKph + acc * 3.6f * dt, 0.0f, 232.0f);
    desiredLongG = -acc / 9.81f;
    desiredLatG = 0.02f * sinf(nowMs * 0.008f);
    S.distMeters += ((vMs + (S.speedKph / 3.6f)) * 0.5f) * dt;
  } else if (st.type == TYPE_TRACK) {
    float phase = fmodf(S.distMeters, 340.0f) / 340.0f;
    float targetKph =
        (phase < 0.45f) ? 192.0f : ((phase < 0.72f) ? 78.0f : 138.0f);
    if (S.track.stint == STINT_COOL)
      targetKph = min(targetKph, 95.0f);
    if (S.track.pitLimiterOn)
      targetKph = min(targetKph, 60.0f);
    float acc = (targetKph > S.speedKph) ? 5.2f : -9.8f;
    S.speedKph = constrain(S.speedKph + acc * 3.6f * dt, 35.0f, 215.0f);
    desiredLongG = -acc / 9.81f;
    desiredLatG = (phase > 0.48f && phase < 0.85f)
                      ? (1.05f * sinf((phase - 0.48f) * 16.98f))
                      : 0.0f;
    S.distMeters += (S.speedKph / 3.6f) * dt;
  } else {
    float cycle = fmodf(S.distMeters, 240.0f) / 240.0f;
    float targetKph =
        (cycle < 0.48f) ? 148.0f : ((cycle < 0.76f) ? 68.0f : 112.0f);
    float acc = (targetKph > S.speedKph) ? 4.8f : -8.5f;
    S.speedKph = constrain(S.speedKph + acc * 3.6f * dt, 28.0f, 185.0f);
    desiredLongG = -acc / 9.81f;
    desiredLatG = (cycle > 0.50f && cycle < 0.88f)
                      ? (0.95f * sinf((cycle - 0.50f) * 16.53f))
                      : 0.0f;
    S.distMeters += (S.speedKph / 3.6f) * dt;
  }

  S.longG += (desiredLongG - S.longG) * min(1.0f, dt * 8.5f);
  S.latG += (desiredLatG - S.latG) * min(1.0f, dt * 8.0f);

  updatePeakGTelemetry();
  if (S.speedKph > S.topSpeedKph)
    S.topSpeedKph = S.speedKph;

  uint8_t g = 6;
  for (uint8_t i = 1; i <= 6; i++) {
    if (S.speedKph <= GEAR_MAX_KPH[i] * 0.985f) {
      g = i;
      break;
    }
  }
  S.gear = g;
  float idleRpm = S.redlineRpm * 0.28f;
  S.rpm = (uint16_t)constrain(idleRpm + (S.speedKph / GEAR_MAX_KPH[g]) *
                                            (S.redlineRpm * 1.01f - idleRpm),
                              idleRpm * 0.75f, (float)S.redlineRpm + 200.0f);
  if (S.vehSimPreset == VEH_SIM_NORM && S.dtcCount == 0) {
    S.boostBar +=
        ((S.longG < -0.1f ? 1.18f : (S.longG > 0.2f ? -0.42f : 0.24f)) -
         S.boostBar) *
        min(1.0f, dt * 6.0f);
    if (S.boostBar > S.peakBoostBar)
      S.peakBoostBar = S.boostBar;
    S.ectC = 91;
    S.oilTempC = 96;
    S.oilPressBar = (S.rpm > 1100)
                        ? constrain(2.2f + (S.rpm / (float)max((uint16_t)4000,
                                                               S.redlineRpm)) *
                                               2.8f,
                                    1.8f, 5.4f)
                        : 1.5f;
    S.iatTempC = 32;
    S.car12vV = 14.1f;
    S.evCellTempC = 34;
    S.evInvTempC = 58;
    S.evMotTempC = 66;
    S.evCellDeltaMv = 18;
    S.evAux12vV = 13.8f;
    S.tpmsMinBar = 2.3f;
    S.brkTempC = 290;
  }
  S.sensorValidMask |=
      (VALID_ECT | VALID_BOOST | VALID_OIL_TEMP | VALID_OIL_PRESS | VALID_IAT |
       VALID_CAR_12V | VALID_EV_BMS | VALID_EV_SOC | VALID_TPMS |
       VALID_BRK_TEMP);
  if (S.evMode) {
    computeEvPowerAndBraking(S.longG, S.speedKph, false);
  }

  // Follow the loaded track/stage polyline during Demo Sim so the car stays
  // on-track (preventing View 2 map-bound thrashing & false off-track alerts).
  if (s_demoShapePts && s_demoShapeCumM && s_demoShapeCnt >= 2 &&
      s_demoShapeTotalM > 20.0f) {
    const uint16_t segs =
        s_demoShapeClosed ? s_demoShapeCnt : (uint16_t)(s_demoShapeCnt - 1U);
    float d = s_demoShapeClosed
                  ? fmodf(max(0.0f, S.distMeters), s_demoShapeTotalM)
                  : constrain(S.distMeters, 0.0f, s_demoShapeTotalM);
    if (d < 0.0f)
      d = 0.0f;
    uint16_t seg = (s_demoShapeSegHint < segs) ? s_demoShapeSegHint : 0;
    if (d < s_demoShapeCumM[seg]) {
      seg = 0;
    }
    while (seg + 1U < segs && d > s_demoShapeCumM[seg + 1U]) {
      seg++;
    }
    s_demoShapeSegHint = seg;
    const TrackShapePt &a = s_demoShapePts[seg];
    const TrackShapePt &b = s_demoShapePts[(seg + 1U) % s_demoShapeCnt];
    const float segLen =
        max(0.05f, s_demoShapeCumM[seg + 1U] - s_demoShapeCumM[seg]);
    const float t = constrain((d - s_demoShapeCumM[seg]) / segLen, 0.0f, 1.0f);
    S.gpsLat = (double)a.lat + ((double)b.lat - (double)a.lat) * (double)t;
    S.gpsLon = (double)a.lon + ((double)b.lon - (double)a.lon) * (double)t;
    const float cosLat = max(0.15f, cosf((float)(S.gpsLat * DEG_TO_RAD)));
    const float dN = (b.lat - a.lat) * 111320.0f;
    const float dE = (b.lon - a.lon) * 111320.0f * cosLat;
    float hdg = atan2f(dE, dN) * RAD_TO_DEG;
    if (hdg < 0.0f)
      hdg += 360.0f;
    S.gpsHeadingDeg = hdg;
  } else {
    // Closed ~320m local oval around the active gate (never drifts off-site)
    double baseLat =
        S.customGateValid[S.stageIdx]
            ? S.customLat[S.stageIdx]
            : (st.lat0 != 0.0f ? (double)st.lat0 : s_demoFallbackLat);
    double baseLon =
        S.customGateValid[S.stageIdx]
            ? S.customLon[S.stageIdx]
            : (st.lon0 != 0.0f ? (double)st.lon0 : s_demoFallbackLon);
    const float ang = S.distMeters / 52.0f;
    const float cosLat = max(0.15f, cosf((float)(baseLat * DEG_TO_RAD)));
    S.gpsLat = baseLat + (double)(52.0f * sinf(ang)) / 111320.0;
    S.gpsLon = baseLon + (double)(82.0f * (1.0f - cosf(ang))) /
                             (111320.0 * (double)cosLat);
    float hdg = atan2f(82.0f * sinf(ang), 52.0f * cosf(ang)) * RAD_TO_DEG;
    if (hdg < 0.0f)
      hdg += 360.0f;
    S.gpsHeadingDeg = hdg;
  }
  S.fusedLat = S.gpsLat;
  S.fusedLon = S.gpsLon;
  S.fusedHeadingDeg = S.gpsHeadingDeg;
  S.poseFusedOk = true;
  S.sats = 18;
  S.satsUsed = 18;
  S.satsTracked = 18;
  S.hdop = 0.78f;
  S.gpsFixOk = true;

  if (st.type == TYPE_RALLY) {
    float env = constrain(S.distMeters / 110.0f, 0.0f, 1.0f);
    S.deltaSec = env * sinf((S.distMeters / 620.0f) * TWO_PI) * 3.8f;
  }
}

float gpsDistApproxM(double lat1, double lon1, double lat2,
                            double lon2) {
  return hudGpsDistMeters(lat1, lon1, lat2, lon2);
}

std::atomic<uint32_t> s_ubxPvtCbCount{0};
uint8_t s_ubxConstellProfile =
    0; // 1=4GNSS(B1C+GLO), 2=3GNSS(B1C), 3=3GNSS(GLO), 4=3GNSS(B1I), 5=2GNSS
uint8_t s_ubxProtoVerHi = 0;
uint8_t s_ubxProtoVerLo = 0;

static void onUbloxAutoPvtCb(UBX_NAV_PVT_data_t * /*pvt*/) {
  s_ubxPvtCbCount.fetch_add(1U, std::memory_order_relaxed);
}

static bool configureUbloxM10Protocols(uint16_t maxWaitMs = 200) {
  // Enforce pure binary UBX I/O on UART1 (disable NMEA I/O without probing
  // unsupported RTCM3X keys that MAX-M10S NACKs). Try RAM+BBR first.
  auto sendUartProt = [&](uint8_t layer) -> bool {
    ublox.newCfgValset(layer);
    ublox.addCfgValset(UBLOX_CFG_UART1OUTPROT_UBX, true);
    ublox.addCfgValset(UBLOX_CFG_UART1OUTPROT_NMEA, false);
    ublox.addCfgValset(UBLOX_CFG_UART1INPROT_UBX, true);
    ublox.addCfgValset(UBLOX_CFG_UART1INPROT_NMEA, false);
    return ublox.sendCfgValset(maxWaitMs);
  };
  bool ok = sendUartProt(VAL_LAYER_RAM_BBR);
  if (!ok) {
    ok = sendUartProt(VAL_LAYER_RAM);
  }

  // Best-effort: mute unused I2C/DDC NMEA + UBX formatters on MAX-M10S.
  ublox.newCfgValset(VAL_LAYER_RAM_BBR);
  ublox.addCfgValset(UBLOX_CFG_I2COUTPROT_NMEA, false);
  ublox.addCfgValset(UBLOX_CFG_I2COUTPROT_UBX, false);
  if (!ublox.sendCfgValset(maxWaitMs)) {
    ublox.newCfgValset(VAL_LAYER_RAM);
    ublox.addCfgValset(UBLOX_CFG_I2COUTPROT_NMEA, false);
    ublox.addCfgValset(UBLOX_CFG_I2COUTPROT_UBX, false);
    (void)ublox.sendCfgValset(maxWaitMs);
  }
  return ok;
}

bool ubloxConstellationsMatchRam(bool twoGnss,
                                        uint16_t maxWaitMs) {
  auto checkBool = [&](uint32_t key, uint8_t expected) -> bool {
    uint8_t v = 0xFFU;
    return ublox.getVal8(key, &v, VAL_LAYER_RAM, maxWaitMs) &&
           ((v ? 1U : 0U) == (expected ? 1U : 0U));
  };
  if (twoGnss) {
    if (checkBool(UBLOX_CFG_SIGNAL_GPS_ENA, 1U) &&
        checkBool(UBLOX_CFG_SIGNAL_GAL_ENA, 1U) &&
        checkBool(UBLOX_CFG_SIGNAL_BDS_ENA, 0U) &&
        checkBool(UBLOX_CFG_SIGNAL_GLO_ENA, 0U) &&
        checkBool(UBLOX_CFG_SIGNAL_SBAS_ENA, 0U)) {
      s_ubxConstellProfile = 5;
      return true;
    }
    return false;
  }
  if (checkBool(UBLOX_CFG_SIGNAL_GPS_ENA, 1U) &&
      checkBool(UBLOX_CFG_SIGNAL_GAL_ENA, 1U) &&
      checkBool(UBLOX_CFG_SIGNAL_BDS_ENA, 1U) &&
      checkBool(UBLOX_CFG_SIGNAL_BDS_B1_ENA, 0U) &&
      checkBool(UBLOX_CFG_SIGNAL_BDS_B1C_ENA, 1U) &&
      checkBool(UBLOX_CFG_SIGNAL_GLO_ENA, 0U) &&
      (!g_granularCfg.gnssSbasOn ? checkBool(UBLOX_CFG_SIGNAL_SBAS_ENA, 0U)
                                 : true)) {
    s_ubxConstellProfile = 1;
    return true;
  }
  return false;
}

template <typename Fn> static bool tryUbxCfgLayers(uint8_t layer, Fn &&fn) {
  if (layer == VAL_LAYER_RAM)
    return fn(VAL_LAYER_RAM);
  return fn(VAL_LAYER_RAM_BBR) || fn(VAL_LAYER_RAM);
}

bool configureUbloxM10Constellations(uint16_t maxWaitMs,
                                            bool twoGnss,
                                            uint8_t layer) {
  if (twoGnss) {
    // High-rate 18Hz / 25Hz Drag: 2-GNSS (GPS L1C/A + Galileo E1) so M10 never
    // throttles or drops epochs.
    auto sendTwo = [&](uint8_t lyr) -> bool {
      ublox.newCfgValset(lyr);
      ublox.addCfgValset(UBLOX_CFG_SIGNAL_GPS_ENA, true);
      ublox.addCfgValset(UBLOX_CFG_SIGNAL_GPS_L1CA_ENA, true);
      ublox.addCfgValset(UBLOX_CFG_SIGNAL_GAL_ENA, true);
      ublox.addCfgValset(UBLOX_CFG_SIGNAL_GAL_E1_ENA, true);
      ublox.addCfgValset(UBLOX_CFG_SIGNAL_BDS_ENA, false);
      ublox.addCfgValset(UBLOX_CFG_SIGNAL_BDS_B1_ENA, false);
      ublox.addCfgValset(UBLOX_CFG_SIGNAL_BDS_B1C_ENA, false);
      ublox.addCfgValset(UBLOX_CFG_SIGNAL_GLO_ENA, false);
      ublox.addCfgValset(UBLOX_CFG_SIGNAL_GLO_L1_ENA, false);
      ublox.addCfgValset(UBLOX_CFG_SIGNAL_SBAS_ENA, false);
      ublox.addCfgValset(UBLOX_CFG_SIGNAL_QZSS_ENA, false);
      return ublox.sendCfgValset(maxWaitMs);
    };
    if (tryUbxCfgLayers(layer, sendTwo)) {
      s_ubxConstellProfile = 5;
      return true;
    }
    return false;
  }

  // Profile 1: 10 Hz 3-GNSS (GPS + Galileo + BDS B1C) + SBAS (EGNOS/WAAS
  // differential corrections for tighter track accuracy), falling back cleanly
  // to SBAS-off if a specific M10 ROM NACKs 4 concurrent signal groups.
  auto sendProf1Sbas = [&](uint8_t lyr) -> bool {
    ublox.newCfgValset(lyr);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GPS_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GPS_L1CA_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GAL_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GAL_E1_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_BDS_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_BDS_B1_ENA, false);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_BDS_B1C_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GLO_ENA, false);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GLO_L1_ENA, false);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_SBAS_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_SBAS_L1CA_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_QZSS_ENA, false);
    ublox.addCfgValset(UBLOX_CFG_PM_OPERATEMODE, (uint8_t)0);
    ublox.addCfgValset(UBLOX_CFG_NAVSPG_FIXMODE, (uint8_t)3);
    return ublox.sendCfgValset(maxWaitMs);
  };
  auto sendProf1Full = [&](uint8_t lyr) -> bool {
    ublox.newCfgValset(lyr);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GPS_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GPS_L1CA_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GAL_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GAL_E1_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_BDS_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_BDS_B1_ENA, false);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_BDS_B1C_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GLO_ENA, false);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GLO_L1_ENA, false);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_SBAS_ENA, false);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_SBAS_L1CA_ENA, false);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_QZSS_ENA, false);
    ublox.addCfgValset(UBLOX_CFG_PM_OPERATEMODE, (uint8_t)0);
    ublox.addCfgValset(UBLOX_CFG_NAVSPG_FIXMODE, (uint8_t)3);
    return ublox.sendCfgValset(maxWaitMs);
  };
  auto sendProf1SigOnly = [&](uint8_t lyr) -> bool {
    ublox.newCfgValset(lyr);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GPS_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GPS_L1CA_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GAL_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GAL_E1_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_BDS_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_BDS_B1_ENA, false);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_BDS_B1C_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GLO_ENA, false);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GLO_L1_ENA, false);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_SBAS_ENA, false);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_SBAS_L1CA_ENA, false);
    return ublox.sendCfgValset(maxWaitMs);
  };
  if ((g_granularCfg.gnssSbasOn && tryUbxCfgLayers(layer, sendProf1Sbas)) ||
      tryUbxCfgLayers(layer, sendProf1Full) ||
      tryUbxCfgLayers(layer, sendProf1SigOnly)) {
    s_ubxConstellProfile = 1;
    return true;
  }

  // Profile 2: Legacy B1I fallback for early M10 ROMs without B1C
  auto sendProf2 = [&](uint8_t lyr) -> bool {
    ublox.newCfgValset(lyr);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GPS_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GPS_L1CA_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GAL_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GAL_E1_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_BDS_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_BDS_B1_ENA, true);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_GLO_ENA, false);
    ublox.addCfgValset(UBLOX_CFG_SIGNAL_SBAS_ENA, false);
    return ublox.sendCfgValset(maxWaitMs);
  };
  if (tryUbxCfgLayers(layer, sendProf2)) {
    s_ubxConstellProfile = 2;
    return true;
  }
  return false;
}

bool configureUbloxM10Sensitivity(bool highRateDrive,
                                         uint16_t maxWaitMs,
                                         uint8_t layer) {
  // Isolate Signal Attenuation Compensation (Auto=255 for enclosed/windshield)
  // so ROMs without this key never NACK the nav filter valset.
  auto sendSigAtt = [&](uint8_t lyr) -> bool {
    ublox.newCfgValset(lyr);
    ublox.addCfgValset(UBLOX_CFG_NAVSPG_SIGATTCOMP, (uint8_t)255);
    return ublox.sendCfgValset(maxWaitMs);
  };
  if (!sendSigAtt(layer) && layer != VAL_LAYER_RAM) {
    (void)sendSigAtt(VAL_LAYER_RAM);
  }

  auto sendInfil = [&](uint8_t lyr) -> bool {
    ublox.newCfgValset(lyr);
    const int8_t drvElev =
        (int8_t)constrain((int)g_granularCfg.gnssMinElevDeg, 5, 15);
    const uint8_t drvCno =
        (uint8_t)constrain((int)g_granularCfg.gnssMinCnoDb, 10, 22);
    ublox.addCfgValset(UBLOX_CFG_NAVSPG_INFIL_MINELEV,
                       (int8_t)(highRateDrive ? drvElev : 5));
    ublox.addCfgValset(UBLOX_CFG_NAVSPG_INFIL_MINCNO,
                       (uint8_t)(highRateDrive ? drvCno : 10));
    return ublox.sendCfgValset(maxWaitMs);
  };
  if (sendInfil(layer))
    return true;
  if (layer != VAL_LAYER_RAM)
    return sendInfil(VAL_LAYER_RAM);
  return false;
}

bool applyUbloxAcq1Mode(uint16_t maxWaitMs,
                               uint8_t layer) {
  ublox.newCfgValset(layer);
  ublox.addCfgValset(UBLOX_CFG_RATE_NAV, (uint16_t)1);
  ublox.addCfgValset(UBLOX_CFG_RATE_MEAS, (uint16_t)1000); // 1 Hz cold acq
  ublox.addCfgValset(UBLOX_CFG_NAVSPG_DYNMODEL, (uint8_t)DYN_MODEL_PORTABLE);
  ublox.addCfgValset(UBLOX_CFG_MOT_GNSSSPEED_THRS, (uint8_t)80);
  ublox.addCfgValset(UBLOX_CFG_MOT_GNSSDIST_THRS, (uint16_t)5);
  ublox.addCfgValset(UBLOX_CFG_MSGOUT_UBX_NAV_DOP_UART1, (uint8_t)1);
  ublox.addCfgValset(UBLOX_CFG_MSGOUT_UBX_NAV_SAT_UART1, (uint8_t)1);
  bool ok = ublox.sendCfgValset(maxWaitMs);
  if (ok) {
    (void)configureUbloxM10Sensitivity(false, maxWaitMs, layer);
  }
  return ok;
}

bool applyUbloxDualMode(bool movingDyn, bool highRate18Hz,
                               uint16_t maxWaitMs,
                               uint8_t layer,
                               bool enableHighRateNavSat) {
  if (highRate18Hz) {
    if (!ubloxConstellationsMatchRam(true, 60)) {
      (void)configureUbloxM10Constellations(maxWaitMs, true, VAL_LAYER_RAM);
    }
  } else {
    if (!ubloxConstellationsMatchRam(false, 60)) {
      (void)configureUbloxM10Constellations(maxWaitMs, false, VAL_LAYER_RAM);
    }
  }
  ublox.newCfgValset(layer);
  ublox.addCfgValset(UBLOX_CFG_RATE_NAV, (uint16_t)1);
  if (highRate18Hz) {
    // Manual 18Hz mode: 2-GNSS (GPS + Galileo), ~18.18 Hz, Airborne <2g
    // dynamics (removes street-car cornering overshoot without AIRBORNE4g's
    // wider noise floor under HDOP 1.2-1.8 cabin sky masking)
    ublox.addCfgValset(UBLOX_CFG_RATE_MEAS, (uint16_t)55);
    ublox.addCfgValset(UBLOX_CFG_NAVSPG_DYNMODEL,
                       (uint8_t)DYN_MODEL_AIRBORNE2g);
    ublox.addCfgValset(UBLOX_CFG_MOT_GNSSSPEED_THRS, (uint8_t)0);
    ublox.addCfgValset(UBLOX_CFG_MOT_GNSSDIST_THRS, (uint16_t)0);
    ublox.addCfgValset(UBLOX_CFG_MSGOUT_UBX_NAV_DOP_UART1, (uint8_t)9);
    ublox.addCfgValset(UBLOX_CFG_MSGOUT_UBX_NAV_SAT_UART1,
                       (uint8_t)(enableHighRateNavSat ? 18 : 0));
  } else if (movingDyn) {
    // Active / moving 10 Hz: 3-GNSS 1575.42 MHz (GPS+GAL+BDS B1C), Airborne
    // <2g motorsport dynamics (handles up to 2G car cornering with zero
    // automotive tangent lag and tighter noise floor at HDOP 1.2-1.8),
    // static hold OFF, DOP 2.0 Hz, NAV-SAT 1.0 Hz.
    ublox.addCfgValset(UBLOX_CFG_RATE_MEAS, (uint16_t)100);
    ublox.addCfgValset(UBLOX_CFG_NAVSPG_DYNMODEL,
                       (uint8_t)DYN_MODEL_AIRBORNE2g);
    ublox.addCfgValset(UBLOX_CFG_MOT_GNSSSPEED_THRS, (uint8_t)0);
    ublox.addCfgValset(UBLOX_CFG_MOT_GNSSDIST_THRS, (uint16_t)0);
    ublox.addCfgValset(UBLOX_CFG_MSGOUT_UBX_NAV_DOP_UART1, (uint8_t)5);
    ublox.addCfgValset(UBLOX_CFG_MSGOUT_UBX_NAV_SAT_UART1, (uint8_t)10);
  } else {
    // Stationary 10 Hz: 3-GNSS 1575.42 MHz (GPS+GAL+BDS B1C), Portable
    // dynamics, static hold < 2.9 km/h, DOP 2.0 Hz, NAV-SAT 1.0 Hz.
    ublox.addCfgValset(UBLOX_CFG_RATE_MEAS, (uint16_t)100);
    ublox.addCfgValset(UBLOX_CFG_NAVSPG_DYNMODEL, (uint8_t)DYN_MODEL_PORTABLE);
    ublox.addCfgValset(UBLOX_CFG_MOT_GNSSSPEED_THRS, (uint8_t)80);
    ublox.addCfgValset(UBLOX_CFG_MOT_GNSSDIST_THRS, (uint16_t)5);
    ublox.addCfgValset(UBLOX_CFG_MSGOUT_UBX_NAV_DOP_UART1, (uint8_t)5);
    ublox.addCfgValset(UBLOX_CFG_MSGOUT_UBX_NAV_SAT_UART1, (uint8_t)10);
  }
  bool ok = ublox.sendCfgValset(maxWaitMs);
  if (ok) {
    (void)configureUbloxM10Sensitivity(highRate18Hz || movingDyn, maxWaitMs,
                                       layer);
  }
  return ok;
}

bool applyUbloxDrag25Mode(bool enableDrag25, bool fallbackMovingDyn,
                                 bool fallback18Hz, uint16_t maxWaitMs,
                                 bool enableHighRateNavSat) {
  if (!enableDrag25) {
    return applyUbloxDualMode(fallbackMovingDyn, fallback18Hz, maxWaitMs,
                              VAL_LAYER_RAM, enableHighRateNavSat);
  }
  if (!ubloxConstellationsMatchRam(true, 60) &&
      !configureUbloxM10Constellations(maxWaitMs, true, VAL_LAYER_RAM)) {
    return false;
  }
  ublox.newCfgValset(VAL_LAYER_RAM);
  ublox.addCfgValset(UBLOX_CFG_RATE_NAV, (uint16_t)1);
  ublox.addCfgValset(UBLOX_CFG_RATE_MEAS, (uint16_t)40); // 25 Hz (2-GNSS)
  ublox.addCfgValset(UBLOX_CFG_NAVSPG_DYNMODEL, (uint8_t)DYN_MODEL_AIRBORNE4g);
  ublox.addCfgValset(UBLOX_CFG_MOT_GNSSSPEED_THRS, (uint8_t)0);
  ublox.addCfgValset(UBLOX_CFG_MOT_GNSSDIST_THRS, (uint16_t)0);
  ublox.addCfgValset(UBLOX_CFG_MSGOUT_UBX_NAV_DOP_UART1, (uint8_t)12);
  ublox.addCfgValset(UBLOX_CFG_MSGOUT_UBX_NAV_SAT_UART1,
                     (uint8_t)(enableHighRateNavSat ? 25 : 0));
  bool ok = ublox.sendCfgValset(maxWaitMs);
  if (ok) {
    (void)configureUbloxM10Sensitivity(true, maxWaitMs, VAL_LAYER_RAM);
  }
  return ok;
}

static uint32_t gnssDbdCrc32(const uint8_t *data, size_t len) {
  uint32_t crc = 0xFFFFFFFFUL;
  for (size_t i = 0; i < len; ++i) {
    crc ^= (uint32_t)data[i];
    for (int b = 0; b < 8; ++b) {
      crc = (crc & 1U) ? ((crc >> 1) ^ 0xEDB88320UL) : (crc >> 1);
    }
  }
  return crc ^ 0xFFFFFFFFUL;
}

// PSRAM-buffered, TWDT-safe UBX-MGA-DBD dump to LittleFS (avoids SparkFun's
// ~43 KB internal-SRAM UBX_MGA_DBD_t leak and 3.1s tight spin).
bool ubloxReadNavigationDatabaseToLittleFs(uint16_t maxWaitMs,
                                                  bool abortOnSleep) {
  if (!S.littleFsOk || !xSdMutex)
    return false;
  if (abortOnSleep && s_sleepPhaseFlag.load(std::memory_order_acquire))
    return false;
  uint8_t *buf = (uint8_t *)ps_malloc(kGnssDbdMaxBytes);
  if (!buf)
    return false;

  auto feedWdt = []() {
    if (esp_task_wdt_status(nullptr) == ESP_OK) {
      esp_task_wdt_reset();
    }
  };
  auto sleepAbort = [&]() -> bool {
    return abortOnSleep && s_sleepPhaseFlag.load(std::memory_order_acquire);
  };

  size_t drained = 0;
  while (GPSSerial.available() > 0 && drained < 2048U) {
    if (sleepAbort()) {
      free(buf);
      return false;
    }
    GPSSerial.read();
    if ((++drained & 255U) == 0U)
      feedWdt();
  }

  if (sleepAbort()) {
    free(buf);
    return false;
  }

  // Poll UBX-MGA-DBD (0x13 0x80, len=0): ckA=0x93, ckB=0xCC
  static const uint8_t kPollDbd[8] = {0xB5, 0x62, 0x13, 0x80,
                                      0x00, 0x00, 0x93, 0xCC};
  GPSSerial.write(kPollDbd, sizeof(kPollDbd));
  GPSSerial.flush();

  enum ParseState : uint8_t {
    SYNC1 = 0,
    SYNC2,
    CLS,
    ID,
    LENL,
    LENH,
    PAYLOAD,
    CKA,
    CKB
  };
  ParseState st = SYNC1;
  uint8_t fCls = 0, fId = 0, fLenL = 0, fLenH = 0;
  uint8_t runCkA = 0, runCkB = 0, rxCkA = 0;
  uint16_t fLen = 0, fIdx = 0;
  uint8_t fPayload[256] = {};

  size_t outLen = 0;
  uint32_t entryCount = 0;
  const uint32_t startMs = millis();
  uint32_t lastDbdRxMs = startMs;
  bool done = false;

  while (!done && (millis() - startMs) < maxWaitMs) {
    if (sleepAbort()) {
      free(buf);
      return false;
    }
    feedWdt();
    if (GPSSerial.available() <= 0) {
      if (entryCount > 0 && (millis() - lastDbdRxMs) >= 350UL) {
        break;
      }
      vTaskDelay(1);
      continue;
    }
    int budget = 512;
    while (budget-- > 0 && GPSSerial.available() > 0 && !done) {
      int bi = GPSSerial.read();
      if (bi < 0)
        break;
      const uint8_t b = (uint8_t)bi;
      switch (st) {
      case SYNC1:
        if (b == 0xB5U)
          st = SYNC2;
        break;
      case SYNC2:
        if (b == 0x62U)
          st = CLS;
        else if (b != 0xB5U)
          st = SYNC1;
        break;
      case CLS:
        fCls = b;
        runCkA = b;
        runCkB = b;
        st = ID;
        break;
      case ID:
        fId = b;
        runCkA = (uint8_t)(runCkA + b);
        runCkB = (uint8_t)(runCkB + runCkA);
        st = LENL;
        break;
      case LENL:
        fLenL = b;
        runCkA = (uint8_t)(runCkA + b);
        runCkB = (uint8_t)(runCkB + runCkA);
        st = LENH;
        break;
      case LENH:
        fLenH = b;
        runCkA = (uint8_t)(runCkA + b);
        runCkB = (uint8_t)(runCkB + runCkA);
        fLen = (uint16_t)fLenL | ((uint16_t)fLenH << 8);
        fIdx = 0;
        if (fLen > 2048U) {
          st = SYNC1;
        } else {
          st = (fLen == 0U) ? CKA : PAYLOAD;
        }
        break;
      case PAYLOAD:
        runCkA = (uint8_t)(runCkA + b);
        runCkB = (uint8_t)(runCkB + runCkA);
        if (fIdx < sizeof(fPayload)) {
          fPayload[fIdx] = b;
        }
        fIdx++;
        if (fIdx >= fLen) {
          st = CKA;
        }
        break;
      case CKA:
        rxCkA = b;
        st = CKB;
        break;
      case CKB:
        if (rxCkA == runCkA && b == runCkB) {
          if (fCls == 0x13U && fId == 0x80U && fLen > 0U &&
              fLen <= sizeof(fPayload)) {
            if ((outLen + 8U + fLen) <= kGnssDbdMaxBytes) {
              buf[outLen++] = 0xB5U;
              buf[outLen++] = 0x62U;
              buf[outLen++] = fCls;
              buf[outLen++] = fId;
              buf[outLen++] = fLenL;
              buf[outLen++] = fLenH;
              memcpy(buf + outLen, fPayload, fLen);
              outLen += fLen;
              buf[outLen++] = rxCkA;
              buf[outLen++] = b;
              entryCount++;
              lastDbdRxMs = millis();
            }
          } else if (fCls == 0x13U && fId == 0x60U && fLen >= 4U &&
                     fPayload[3] == 0x80U) {
            done = true;
          }
        }
        st = SYNC1;
        break;
      }
    }
  }

  if (sleepAbort()) {
    free(buf);
    return false;
  }

  bool savedOk = false;
  if (entryCount > 0 && outLen >= 16U) {
    GnssDbdFileHeader hdr = {};
    hdr.magic = kGnssDbdMagic;
    hdr.dataLen = (uint32_t)outLen;
    hdr.crc32 = gnssDbdCrc32(buf, outLen);
    hdr.entryCount = entryCount;
    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
      const size_t totalBytes = sizeof(hdr) + outLen;
      savedOk = hudLittleFsWriteAtomicLocked(
          kGnssDbdPath,
          [&](File &f) -> bool {
            return f.write((const uint8_t *)&hdr, sizeof(hdr)) == sizeof(hdr) &&
                   f.write(buf, outLen) == outLen;
          },
          totalBytes, totalBytes);
      xSemaphoreGive(xSdMutex);
    }
    if (savedOk) {
      s_gnssDbdSavedEntries =
          (uint16_t)min<uint32_t>(entryCount, (uint32_t)65535U);
      Serial.printf("[GNSS_DBD] saved %lu entries (%u B) in %lums\n",
                    (unsigned long)entryCount, (unsigned)outLen,
                    (unsigned long)(millis() - startMs));
    }
  } else {
    Serial.printf("[GNSS_DBD] dump empty (entries=%lu, %lums)\n",
                  (unsigned long)entryCount,
                  (unsigned long)(millis() - startMs));
  }

  free(buf);
  return savedOk;
}

// Bounds-checked, PSRAM-buffered UBX-MGA-DBD push from LittleFS on GNSS boot.
static bool ubloxPushAssistNowDatabaseFromLittleFs(uint16_t paceMs = 2) {
  if (!S.littleFsOk || !xSdMutex ||
      s_sleepPhaseFlag.load(std::memory_order_acquire))
    return false;
  GnssDbdFileHeader hdr = {};
  uint8_t *buf = nullptr;
  bool readOk = false;

  if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
    File f = hudLittleFsOpenReadWithTmpFallbackLocked(kGnssDbdPath);
    if (f) {
      if (f.read((uint8_t *)&hdr, sizeof(hdr)) == sizeof(hdr) &&
          hdr.magic == kGnssDbdMagic && hdr.dataLen >= 16U &&
          hdr.dataLen <= kGnssDbdMaxBytes) {
        buf = (uint8_t *)ps_malloc(hdr.dataLen);
        if (buf && f.read(buf, hdr.dataLen) == hdr.dataLen) {
          readOk = true;
        }
      }
      f.close();
    }
    xSemaphoreGive(xSdMutex);
  }

  if (!readOk || !buf) {
    if (buf)
      free(buf);
    return false;
  }
  if (gnssDbdCrc32(buf, hdr.dataLen) != hdr.crc32) {
    Serial.println("[GNSS_DBD] CRC mismatch; ignoring cached DB");
    free(buf);
    return false;
  }

  auto feedWdt = []() {
    if (esp_task_wdt_status(nullptr) == ESP_OK) {
      esp_task_wdt_reset();
    }
  };

  if (s_sleepPhaseFlag.load(std::memory_order_acquire)) {
    free(buf);
    return false;
  }

  const uint32_t startMs = millis();
  size_t off = 0;
  uint32_t pktsPushed = 0;
  size_t bytesPushed = 0;
  while (off + 8U <= hdr.dataLen) {
    if (s_sleepPhaseFlag.load(std::memory_order_acquire)) {
      free(buf);
      return false;
    }
    if (buf[off] != 0xB5U || buf[off + 1U] != 0x62U || buf[off + 2U] != 0x13U ||
        buf[off + 3U] != 0x80U) {
      break;
    }
    const uint16_t payloadLen =
        (uint16_t)buf[off + 4U] | ((uint16_t)buf[off + 5U] << 8);
    if (payloadLen == 0U || payloadLen > 256U ||
        (off + 8U + payloadLen) > hdr.dataLen) {
      break;
    }
    uint8_t ckA = 0, ckB = 0;
    for (size_t i = off + 2U; i < (off + 6U + payloadLen); ++i) {
      ckA = (uint8_t)(ckA + buf[i]);
      ckB = (uint8_t)(ckB + ckA);
    }
    if (ckA != buf[off + 6U + payloadLen] ||
        ckB != buf[off + 7U + payloadLen]) {
      break;
    }
    GPSSerial.write(buf + off, 8U + payloadLen);
    if (paceMs > 0)
      delay(paceMs);
    size_t d = 0;
    while (GPSSerial.available() > 0 && d < 256U) {
      GPSSerial.read();
      d++;
    }
    if ((pktsPushed & 7U) == 0U)
      feedWdt();
    off += 8U + payloadLen;
    pktsPushed++;
    bytesPushed += 8U + payloadLen;
  }

  free(buf);
  if (pktsPushed > 0) {
    s_gnssDbdRestoredEntries =
        (uint16_t)min<uint32_t>(pktsPushed, (uint32_t)65535U);
    Serial.printf("[GNSS_DBD] restored %lu entries (%u B) in %lums\n",
                  (unsigned long)pktsPushed, (unsigned)bytesPushed,
                  (unsigned long)(millis() - startMs));
    return true;
  }
  return false;
}

bool initUbloxM10(bool bootDrive, uint32_t &outBaud) {
  auto feedWdt = []() {
    if (esp_task_wdt_status(nullptr) == ESP_OK) {
      esp_task_wdt_reset();
    }
  };
  auto sleepRequested = []() -> bool {
    return s_sleepPhaseFlag.load(std::memory_order_acquire) ||
           S.powerPhase == PHASE_SLEEP;
  };
  auto drainGnssRx = [&](size_t maxBytes = 2048U) {
    size_t n = 0;
    while (GPSSerial.available() > 0 && n < maxBytes) {
      if (sleepRequested())
        return;
      GPSSerial.read();
      if ((++n & 255U) == 0U)
        feedWdt();
    }
  };
  if (sleepRequested())
    return false;
  static const uint32_t kFastBauds[2] = {460800UL, 9600UL};
  static const uint32_t kWakeBauds[5] = {460800UL, 9600UL, 230400UL, 115200UL,
                                         38400UL};
  static uint8_t s_gnssProbeMissCount = 0;
  uint32_t detectedBaud = 0;
  auto probeBaudList = [&](const uint32_t *bauds, uint8_t count) -> uint32_t {
    for (uint8_t bi = 0; bi < count; bi++) {
      if (sleepRequested())
        return 0;
      feedWdt();
      GPSSerial.updateBaudRate(bauds[bi]);
      delay(12);
      if (sleepRequested())
        return 0;
      drainGnssRx();
      if (sleepRequested())
        return 0;
      const uint16_t waitMs = (bauds[bi] >= 115200UL) ? 55U : 115U;
      if (ublox.begin(GPSSerial, waitMs)) {
        return bauds[bi];
      }
    }
    return 0;
  };
  // Phase 1 (<0.5s worst case, ~8ms on 460800 hit): probe primary bauds without
  // disturbing an awake UART.
  feedWdt();
  detectedBaud = probeBaudList(kFastBauds, 2);
  // Phase 2 (~1.3s worst case): send 9600-baud 0xFF wake byte and sweep all
  // possible bauds if Phase 1 missed (e.g. cold boot / powerOff wake).
  if (detectedBaud == 0 && !sleepRequested()) {
    feedWdt();
    GPSSerial.updateBaudRate(9600UL);
    GPSSerial.write((uint8_t)0xFF);
    GPSSerial.flush();
    for (int w = 0; w < 8; w++) {
      if (sleepRequested())
        return false;
      delay(20);
      feedWdt();
    }
    detectedBaud = probeBaudList(kWakeBauds, 5);
  }
  if (sleepRequested())
    return false;
  // Publish initial GNSS success immediately so boot POST screen turns GREEN;
  // leave gnssBootProbeDone for sensorTask on misses so brief retries do not
  // flash transient GNSS ERR.
  s_loopStage = 5;
  if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(15)) == pdTRUE) {
    S.ubloxOnline = (detectedBaud != 0);
    if (detectedBaud != 0) {
      S.gnssBootProbeDone = true;
      S.gnssRaw.uartBaud = detectedBaud;
    }
    xSemaphoreGive(xDataMutex);
  }
  if (detectedBaud != 0) {
    s_gnssProbeMissCount = 0;
  }
  if (detectedBaud == 0) {
    if (sleepRequested())
      return false;
    if (s_gnssProbeMissCount < 255U)
      s_gnssProbeMissCount++;
    if (s_gnssProbeMissCount >= 3U) {
      auto snoopBaud = [&](uint32_t baud, uint8_t hdr[4]) -> uint16_t {
        hdr[0] = hdr[1] = hdr[2] = hdr[3] = 0;
        if (sleepRequested())
          return 0;
        feedWdt();
        GPSSerial.updateBaudRate(baud);
        delay(15);
        if (sleepRequested())
          return 0;
        drainGnssRx();
        const uint32_t t0 = millis();
        uint16_t cnt = 0;
        while ((millis() - t0) < 120UL && !sleepRequested()) {
          feedWdt();
          size_t iterRead = 0;
          while (GPSSerial.available() > 0 && iterRead < 512U) {
            int c = GPSSerial.read();
            if (c < 0)
              break;
            if (cnt < 4U)
              hdr[cnt] = (uint8_t)c;
            if (cnt < 65535U)
              cnt++;
            iterRead++;
          }
          delay(2);
        }
        return cnt;
      };
      uint8_t b230[4] = {}, b115[4] = {};
      const uint16_t rx230 = snoopBaud(230400UL, b230);
      if (sleepRequested())
        return false;
      const uint16_t rx115 = snoopBaud(115200UL, b115);
      if (sleepRequested())
        return false;
      Serial.printf("[GNSS_PROBE] FAIL #%u rx230k=%u(%02X %02X %02X %02X) "
                    "rx115k=%u(%02X %02X %02X %02X)\n",
                    (unsigned)s_gnssProbeMissCount, (unsigned)rx230, b230[0],
                    b230[1], b230[2], b230[3], (unsigned)rx115, b115[0],
                    b115[1], b115[2], b115[3]);
    }
    GPSSerial.updateBaudRate(115200UL);
    outBaud = 115200UL;
    return false;
  }

  uint32_t negotiatedBaud = detectedBaud;
  if (detectedBaud < 460800UL && !sleepRequested()) {
    auto trySetBaud = [&](uint32_t targetBaud) -> bool {
      if (sleepRequested())
        return false;
      feedWdt();
      if (!ublox.setSerialRate(targetBaud, COM_PORT_UART1, VAL_LAYER_RAM_BBR,
                               150)) {
        if (sleepRequested())
          return false;
        ublox.setSerialRate(targetBaud, COM_PORT_UART1, VAL_LAYER_RAM, 150);
      }
      if (sleepRequested())
        return false;
      delay(25);
      if (sleepRequested())
        return false;
      GPSSerial.updateBaudRate(targetBaud);
      drainGnssRx();
      if (sleepRequested())
        return false;
      return ublox.begin(GPSSerial, 150);
    };
    auto restoreDetectedBaud = [&]() {
      if (sleepRequested())
        return;
      GPSSerial.updateBaudRate(detectedBaud);
      delay(15);
      drainGnssRx();
      ublox.begin(GPSSerial, 150);
    };
    if (trySetBaud(460800UL)) {
      negotiatedBaud = 460800UL;
    } else if (sleepRequested()) {
      return false;
    } else {
      restoreDetectedBaud();
      if (sleepRequested())
        return false;
      if (detectedBaud < 230400UL && trySetBaud(230400UL)) {
        negotiatedBaud = 230400UL;
      } else if (sleepRequested()) {
        return false;
      } else if (detectedBaud < 115200UL) {
        restoreDetectedBaud();
        if (sleepRequested())
          return false;
        if (trySetBaud(115200UL)) {
          negotiatedBaud = 115200UL;
        } else if (sleepRequested()) {
          return false;
        } else {
          restoreDetectedBaud();
          negotiatedBaud = detectedBaud;
        }
      } else {
        restoreDetectedBaud();
        negotiatedBaud = detectedBaud;
      }
    }
  }

  if (sleepRequested())
    return false;
  outBaud = negotiatedBaud;
  feedWdt();
  if (!configureUbloxM10Protocols(200)) {
    if (sleepRequested())
      return false;
    delay(60);
    if (sleepRequested())
      return false;
    configureUbloxM10Protocols(200);
  }
  if (sleepRequested())
    return false;
  feedWdt();
  feedWdt();
  bool constellationsRewritten = false;
  const bool boot18Hz = (S.gnssRateMode == GNSS_RATE_18HZ);
  if (!ubloxConstellationsMatchRam(boot18Hz, 80)) {
    if (sleepRequested())
      return false;
    constellationsRewritten = true;
    if (!configureUbloxM10Constellations(200, boot18Hz)) {
      if (sleepRequested())
        return false;
      delay(100);
      if (sleepRequested())
        return false;
      configureUbloxM10Constellations(200, boot18Hz);
    }
    // Rewriting CFG-SIGNAL restarts the M10 GNSS core (~300-500 ms).
    for (int w = 0; w < 5; w++) {
      if (sleepRequested())
        return false;
      delay(100);
      feedWdt();
    }
  } else {
    Serial.printf("[GNSS] CFG-SIGNAL matches prof=%u; skipping rewrite to "
                  "preserve hot-start\n",
                  (unsigned)s_ubxConstellProfile);
  }
  if (sleepRequested())
    return false;
  s_ubxProtoVerHi = ublox.getProtocolVersionHigh(150);
  s_ubxProtoVerLo = ublox.getProtocolVersionLow(150);
  Serial.printf("[GNSS] ver=%u.%u prof=%u baud=%lu\n",
                (unsigned)s_ubxProtoVerHi, (unsigned)s_ubxProtoVerLo,
                (unsigned)s_ubxConstellProfile, (unsigned long)negotiatedBaud);
  if (sleepRequested())
    return false;
  auto sendItfm = [&](uint8_t lyr) -> bool {
    ublox.newCfgValset(lyr);
    ublox.addCfgValset(UBLOX_CFG_ITFM_ENABLE, true);
    ublox.addCfgValset(UBLOX_CFG_ITFM_ANTSETTING, (uint8_t)0);
    return ublox.sendCfgValset(200);
  };
  if (!sendItfm(VAL_LAYER_RAM_BBR) && !sleepRequested()) {
    (void)sendItfm(VAL_LAYER_RAM);
  }
  if (sleepRequested())
    return false;
  auto sendAna = [&](uint8_t lyr) -> bool {
    ublox.newCfgValset(lyr);
    ublox.addCfgValset(UBLOX_CFG_ANA_USE_ANA, true);
    return ublox.sendCfgValset(200);
  };
  if (!sendAna(VAL_LAYER_RAM_BBR) && !sleepRequested()) {
    (void)sendAna(VAL_LAYER_RAM);
  }
  if (sleepRequested())
    return false;
  delay(constellationsRewritten ? 60 : 20);
  if (sleepRequested())
    return false;
  feedWdt();
  const bool bootAcq1 = !bootDrive && (S.gnssRateMode == GNSS_RATE_AUTO);
  if (bootAcq1) {
    if (!applyUbloxAcq1Mode(200, VAL_LAYER_RAM_BBR) && !sleepRequested() &&
        !applyUbloxAcq1Mode(200, VAL_LAYER_RAM)) {
      if (sleepRequested())
        return false;
      delay(80);
      if (sleepRequested())
        return false;
      if (!applyUbloxAcq1Mode(200, VAL_LAYER_RAM_BBR) && !sleepRequested()) {
        applyUbloxAcq1Mode(200, VAL_LAYER_RAM);
      }
    }
  } else {
    const bool bootHighRateNavSat = S.gpsDebugOpen;
    if (!applyUbloxDualMode(bootDrive, boot18Hz, 200, VAL_LAYER_RAM_BBR,
                            bootHighRateNavSat) &&
        !sleepRequested() &&
        !applyUbloxDualMode(bootDrive, boot18Hz, 200, VAL_LAYER_RAM,
                            bootHighRateNavSat)) {
      if (sleepRequested())
        return false;
      delay(80);
      if (sleepRequested())
        return false;
      if (!applyUbloxDualMode(bootDrive, boot18Hz, 200, VAL_LAYER_RAM_BBR,
                              bootHighRateNavSat) &&
          !sleepRequested()) {
        applyUbloxDualMode(bootDrive, boot18Hz, 200, VAL_LAYER_RAM,
                           bootHighRateNavSat);
      }
    }
  }
  if (sleepRequested())
    return false;
  if (!ublox.setAutoPVTcallbackPtr(&onUbloxAutoPvtCb, VAL_LAYER_RAM_BBR, 200) &&
      !sleepRequested() &&
      !ublox.setAutoPVTcallbackPtr(&onUbloxAutoPvtCb, VAL_LAYER_RAM, 200)) {
    if (sleepRequested())
      return false;
    delay(80);
    if (sleepRequested())
      return false;
    if (!ublox.setAutoPVTcallbackPtr(&onUbloxAutoPvtCb, VAL_LAYER_RAM_BBR,
                                     200) &&
        !sleepRequested()) {
      ublox.setAutoPVTcallbackPtr(&onUbloxAutoPvtCb, VAL_LAYER_RAM, 200);
    }
  }
  if (sleepRequested())
    return false;
  const uint8_t dopRate = bootAcq1 ? 1 : (boot18Hz ? 9 : 5);
  const uint8_t satRate =
      bootAcq1 ? 1 : (boot18Hz ? (S.gpsDebugOpen ? 18 : 0) : 10);
  if (!ublox.setAutoDOPrate(dopRate, false, VAL_LAYER_RAM_BBR, 200) &&
      !sleepRequested()) {
    ublox.setAutoDOPrate(dopRate, false, VAL_LAYER_RAM, 200);
  }
  if (sleepRequested())
    return false;
  if (!ublox.setAutoNAVSATrate(satRate, false, VAL_LAYER_RAM_BBR, 200) &&
      !sleepRequested()) {
    ublox.setAutoNAVSATrate(satRate, false, VAL_LAYER_RAM, 200);
  }
  if (sleepRequested())
    return false;
  if (!hud_pure::isNullIslandCoord(s_lastGnssLat, s_lastGnssLon)) {
    uint8_t mgaPayload[20] = {};
    hud_pure::buildUbxMgaIniPosLlh(s_lastGnssLat, s_lastGnssLon, s_lastGnssAlt,
                                   10000000UL, mgaPayload); // 100 km radius
    ubxPacket mgaPkt = {0x13,
                        0x40,
                        20,
                        0,
                        0,
                        mgaPayload,
                        0,
                        0,
                        SFE_UBLOX_PACKET_VALIDITY_NOT_DEFINED,
                        SFE_UBLOX_PACKET_VALIDITY_NOT_DEFINED};
    (void)ublox.sendCommand(&mgaPkt, 0);
  }
  if (sleepRequested())
    return false;
  {
    // Never inject uncalibrated ESP32-S3 RC RTC time after deep sleep;
    // on soft reboot, use wide 600 s uncertainty so Doppler search never
    // stalls.
    const time_t nowEpoch = time(nullptr);
    if (nowEpoch >= 1704067200LL &&
        esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_UNDEFINED) {
      struct tm tmUtc = {};
      gmtime_r(&nowEpoch, &tmUtc);
      uint8_t mgaTimePayload[24] = {};
      if (hud_pure::buildUbxMgaIniTimeUtc(
              (uint16_t)(tmUtc.tm_year + 1900), (uint8_t)(tmUtc.tm_mon + 1),
              (uint8_t)tmUtc.tm_mday, (uint8_t)tmUtc.tm_hour,
              (uint8_t)tmUtc.tm_min, (uint8_t)tmUtc.tm_sec, 600,
              mgaTimePayload) == 24U) {
        ubxPacket mgaTimePkt = {0x13,
                                0x40,
                                24,
                                0,
                                0,
                                mgaTimePayload,
                                0,
                                0,
                                SFE_UBLOX_PACKET_VALIDITY_NOT_DEFINED,
                                SFE_UBLOX_PACKET_VALIDITY_NOT_DEFINED};
        (void)ublox.sendCommand(&mgaTimePkt, 0);
      }
    }
  }
  if (sleepRequested())
    return false;
  (void)ubloxPushAssistNowDatabaseFromLittleFs(2);
  return true;
}
TrackTrailPt s_trackTrail[TRACK_TRAIL_CAP] = {};
uint16_t s_trackTrailCount = 0;
uint16_t s_trackTrailHead = 0;
double s_trackTrailRefLat = 0.0;
double s_trackTrailRefLon = 0.0;
char s_trackTrailId[20] = "";
portMUX_TYPE s_trackTrailMux = portMUX_INITIALIZER_UNLOCKED;

void clearTrackTrail(const char *trackId) {
  portENTER_CRITICAL(&s_trackTrailMux);
  s_trackTrailCount = 0;
  s_trackTrailHead = 0;
  s_trackTrailRefLat = 0.0;
  s_trackTrailRefLon = 0.0;
  strlcpy(s_trackTrailId, trackId ? trackId : "", sizeof(s_trackTrailId));
  portEXIT_CRITICAL(&s_trackTrailMux);
}

void appendTrackTrailSample(const char *trackId, double lat, double lon,
                                   float speedKph, double refLat,
                                   double refLon) {
  if (hud_pure::isNullIslandCoord(lat, lon))
    return;
  if (hud_pure::isNullIslandCoord(refLat, refLon)) {
    refLat = lat;
    refLon = lon;
  }
  const float cosLat = max(0.15f, cosf((float)(refLat * DEG_TO_RAD)));
  const float dLatM = (float)((lat - refLat) * 111320.0);
  const float dLonM = (float)((lon - refLon) * 111320.0 * cosLat);
  const uint8_t band = (speedKph >= 120.0f) ? 2 : ((speedKph >= 60.0f) ? 1 : 0);

  portENTER_CRITICAL(&s_trackTrailMux);
  const char *tid = trackId ? trackId : "";
  if (strcmp(s_trackTrailId, tid) != 0 ||
      fabs(s_trackTrailRefLat - refLat) > 0.01 ||
      fabs(s_trackTrailRefLon - refLon) > 0.01) {
    s_trackTrailCount = 0;
    s_trackTrailHead = 0;
    s_trackTrailRefLat = refLat;
    s_trackTrailRefLon = refLon;
    strlcpy(s_trackTrailId, tid, sizeof(s_trackTrailId));
  } else if (s_trackTrailCount > 0) {
    uint16_t lastIdx =
        (s_trackTrailHead + TRACK_TRAIL_CAP - 1U) % TRACK_TRAIL_CAP;
    float ddx = dLonM - s_trackTrail[lastIdx].dLonM;
    float ddy = dLatM - s_trackTrail[lastIdx].dLatM;
    if ((ddx * ddx + ddy * ddy) < 16.0f) { // < 4m movement
      portEXIT_CRITICAL(&s_trackTrailMux);
      return;
    }
  }
  s_trackTrail[s_trackTrailHead] = {dLatM, dLonM, band};
  s_trackTrailHead = (s_trackTrailHead + 1U) % TRACK_TRAIL_CAP;
  if (s_trackTrailCount < TRACK_TRAIL_CAP)
    s_trackTrailCount++;
  portEXIT_CRITICAL(&s_trackTrailMux);
}

// ============================================================================
// CORE PERIPHERAL HEALTH & MISSING HARDWARE DETECTION
// ============================================================================
uint8_t hudCalcHwWarnMask(const HUDState &hs) {
  uint8_t mask = 0;
  if (!hs.imuOnline)
    mask |= 0x01U;
  if (hs.gnssBootProbeDone && !hs.ubloxOnline)
    mask |= 0x02U;
  if (!hs.littleFsOk)
    mask |= 0x04U;
  if (hs.audioProbeDone && !hs.audioOk)
    mask |= 0x08U;
  if (hs.pmicLiveFault || hs.pmicNtcFault)
    mask |= 0x10U;
  return mask;
}

// ============================================================================
// CORE 0 HIGH-RATE SENSOR & TELEMETRY TASK (200Hz IMU · 25Hz GNSS/SD/RECCE)
// ============================================================================
volatile bool s_pollMonRfReq = false;
