#include "../core/hud_runtime.h"

MenuScrollState s_menuScroll;

static void buildMenuLayout(const HUDState &st, MenuTab tab, MenuLayout &out) {
  out.rowCount = 0;
  out.secCount = 0;
  out.viewTop = MENU_VIEW_TOP;
  out.viewBottom =
      (tab == TAB_VEHICLE) ? MENU_VIEW_BOT_CAR : MENU_VIEW_BOT_FULL;
  int16_t cy = 4;

  auto addSec = [&](const char *pillEn, const char *pillEs, const char *hdrEn,
                    const char *hdrEs, uint16_t col, bool drawHdr) {
    if (out.secCount < MenuLayout::MAX_SECS) {
      out.secs[out.secCount++] = {pillEn, pillEs, max<int16_t>(0, cy - 2), col};
    }
    if (drawHdr && out.rowCount < MenuLayout::MAX_ROWS) {
      out.rows[out.rowCount++] = {MROW_SECTION, cy, MENU_SEC_HDR_H, -1, -1,
                                  hdrEn, hdrEs, col};
      cy += MENU_SEC_HDR_H + 4;
    }
  };
  auto addPair = [&](int8_t lIdx, int8_t rIdx) {
    if (out.rowCount < MenuLayout::MAX_ROWS) {
      out.rows[out.rowCount++] = {MROW_PAIR, cy, MENU_ROW_TILE_H, lIdx, rIdx,
                                  nullptr, nullptr, COLOR_CYAN};
      cy += MENU_ROW_TILE_H + MENU_ROW_GAP;
    }
  };
  auto addFull = [&](int8_t idx) {
    if (out.rowCount < MenuLayout::MAX_ROWS) {
      out.rows[out.rowCount++] = {MROW_FULL, cy, MENU_ROW_TILE_H, idx, -1,
                                  nullptr, nullptr, COLOR_CYAN};
      cy += MENU_ROW_TILE_H + MENU_ROW_GAP;
    }
  };
  auto addSlider = [&](int8_t idx) {
    if (out.rowCount < MenuLayout::MAX_ROWS) {
      out.rows[out.rowCount++] = {MROW_SLIDER, cy, MENU_ROW_TILE_H, idx, -1,
                                  nullptr, nullptr, COLOR_CYAN};
      cy += MENU_ROW_TILE_H + MENU_ROW_GAP;
    }
  };

  if (tab == TAB_STAGES) {
    addSec("SESSION", "SESIÓN", nullptr, nullptr, COLOR_EMERALD_BRIGHT, false);
    if (out.rowCount < MenuLayout::MAX_ROWS) {
      out.rows[out.rowCount++] = {MROW_DRIVE_SESSION, 0, MENU_DRIVE_SESSION_H,
                                  0, -1, nullptr, nullptr,
                                  COLOR_EMERALD_BRIGHT};
    }
    cy = MENU_DRIVE_SESSION_H + 8;

    addSec("TRACK & PIT", "PISTA Y BOX", "TRACK & PIT RULES",
           "REGLAS PISTA Y BOXES", COLOR_CYAN, true);
    addPair(DRV_IDX_STINT, DRV_IDX_TRACK_LIMITS);
    addPair(DRV_IDX_PIT_LANE, DRV_IDX_PIT_SPEED);
    addPair(DRV_IDX_FRIENDS, DRV_IDX_AUTO_POPUPS);
    cy += 4;

    addSec("RALLY & DRAG", "RALLY Y DRAG", "RALLY & DRAG TUNING",
           "AJUSTES RALLY Y DRAG", COLOR_AMBER, true);
    addSlider(DRV_IDX_CODRIVER_LEAD);
    addPair(DRV_IDX_RECCE_SENS, DRV_IDX_FLYING_START);
    addPair(DRV_IDX_DRAG_TREE, DRV_IDX_DRAG_ROLLOUT);
    addPair(DRV_IDX_DRAG_LAUNCH_G, DRV_IDX_DRAG_AUTO_ARM);
  } else if (tab == TAB_VEHICLE) {
    addSec("POWERTRAIN", "MOTOR", "POWERTRAIN", "MOTOR Y POTENCIA",
           COLOR_EMERALD_BRIGHT, true);
    addPair(VEH_IDX_DATA_SRC, VEH_IDX_MODE);
    addSlider(VEH_IDX_DRV_KW_RPM);
    addSlider(VEH_IDX_REG_KW_SHF);
    if (st.evMode) {
      addPair(VEH_IDX_EV_PRESET, VEH_IDX_OBD_EV_PROF);
    } else {
      addPair(VEH_IDX_SHIFT_LIGHTS, VEH_IDX_SHIFT_BEEP);
    }
    cy += 4;

    addSec("CHASSIS", "CHASIS", "CHASSIS & MOUNT", "CHASIS Y MONTAJE",
           COLOR_CYAN, true);
    addPair(VEH_IDX_MOUNT_POS, VEH_IDX_IMU_CAL);
    addPair(VEH_IDX_G_RANGE, VEH_IDX_CHASSIS_AID);
    if (st.evMode) {
      addSlider(VEH_IDX_EV_MASS);
      addFull(VEH_IDX_EV_REGEN_G);
    }
    cy += 4;

    addSec("ALERTS", "AVISOS", "VEHICLE ALERTS", "AVISOS DEL VEHÍCULO",
           COLOR_AMBER, true);
    addPair(VEH_IDX_OIL_WARN, VEH_IDX_ECT_WARN);
    addPair(VEH_IDX_BOOST_WARN, VEH_IDX_TPMS_WARN);
    addPair(VEH_IDX_COLD_ALERTS, VEH_IDX_NONCRIT_POP);
  } else if (tab == TAB_HUD) {
    addSec("DISPLAY", "PANTALLA", "DISPLAY & GENERAL", "PANTALLA Y GENERAL",
           COLOR_CYAN, true);
    addSlider(HUD_IDX_OLED_BRT);
    addPair(HUD_IDX_NIGHT_STAGE, HUD_IDX_BOOT_VIEW);
    addPair(HUD_IDX_SCR_SLEEP, HUD_IDX_SCR_TIMEOUT);
    addPair(HUD_IDX_UNITS, HUD_IDX_LANG);
    cy += 4;

    addSec("LEDS", "LEDS", "LED STRIPS", "BARRAS LED", COLOR_EMERALD_BRIGHT,
           true);
    addSlider(HUD_IDX_LED_BRT);
    addPair(HUD_IDX_SIDE_LED, HUD_IDX_DELTA_LED);
    addPair(HUD_IDX_LED_DELTA, HUD_IDX_LED_SIDE_G);
    addPair(HUD_IDX_LED_CHASSIS, HUD_IDX_LED_HAZARD);
    cy += 4;

    addSec("AUDIO", "AUDIO", "AUDIO & MIC", "AUDIO Y MICRÓFONO", COLOR_PURPLE,
           true);
    addSlider(HUD_IDX_VOLUME);
    addPair(HUD_IDX_AUDIO_MODE, HUD_IDX_SHIFT_BEEP);
    addPair(HUD_IDX_MIC_CLAP, HUD_IDX_AUDIO_TEST);
    cy += 4;

    addSec("DELTA", "DELTA", "DELTA & LAPS", "DELTA Y VUELTAS", COLOR_AMBER,
           true);
    addPair(HUD_IDX_DELTA_SCALE, HUD_IDX_PURPLE_DELTA);
    addPair(HUD_IDX_COLOR_FILL, HUD_IDX_LAP_HOLD);
    addPair(HUD_IDX_DELTA_CURVE, HUD_IDX_LED_SPILL);
    addFull(HUD_IDX_QUICK_LEGEND);
  } else {
    addSec("CONNECT", "CONEX.", "CONNECTIONS & SETUP", "CONEXIONES Y CALIB.",
           COLOR_CYAN, true);
    addPair(SYS_IDX_BLE, SYS_IDX_GNSS_DBG);
    addPair(SYS_IDX_IMU_CAL, SYS_IDX_CLEAR_FAULTS);
    addPair(SYS_IDX_TOUCH_CAL, SYS_IDX_TOUCH_RST);
    addFull(SYS_IDX_SLEEP);
    cy += 4;

    addSec("GNSS", "GNSS", "GNSS & EKF", "GNSS Y FILTRO EKF",
           COLOR_EMERALD_BRIGHT, true);
    addPair(SYS_IDX_GNSS_RATE, SYS_IDX_GNSS_SBAS);
    addPair(SYS_IDX_GNSS_ELEV, SYS_IDX_GNSS_CNO);
    addFull(SYS_IDX_EKF_LAG);
    cy += 4;

    addSec("POWER", "ENERGÍA", "POWER & CHARGING", "ENERGÍA Y CARGA",
           COLOR_AMBER, true);
    addSlider(SYS_IDX_LED_HW_CAP);
    addPair(SYS_IDX_BATT_CHG, SYS_IDX_IGN_SLEEP);
    addPair(SYS_IDX_PMIC_MAX_CHG, SYS_IDX_PMIC_VREG);
    addFull(SYS_IDX_PMIC_COMP);
    cy += 4;

    addSec("DIAG", "DIAG.", "DIAGNOSTICS & SIM", "DIAGNÓSTICO Y SIM.",
           COLOR_RED, true);
    addPair(SYS_IDX_DEMO_SIM, SYS_IDX_VEH_SIM);
    addPair(SYS_IDX_AIDS_SIM, SYS_IDX_SWEEP_TEST);
    addPair(SYS_IDX_LED_TEST, SYS_IDX_AUDIO_TEST);
    addPair(SYS_IDX_DEBUG_BAR, SYS_IDX_LAP_DEBUG);
    addFull(SYS_IDX_SHOW_MODE);
  }

  out.contentHeight = cy + 6;
}

static inline float menuMaxScrollForLayout(const MenuLayout &lay) {
  const int16_t viewH = lay.viewBottom - lay.viewTop;
  return (float)max<int16_t>(0, lay.contentHeight - viewH);
}

static inline uint8_t menuActiveSectionIdx(const MenuLayout &lay,
                                           float scrollY) {
  if (lay.secCount == 0)
    return 0;
  const float probe = scrollY + 34.0f;
  uint8_t act = 0;
  for (uint8_t i = 0; i < lay.secCount; i++) {
    if (probe >= (float)lay.secs[i].y)
      act = i;
  }
  return act;
}

static void menuResetScrollLocked(MenuTab tab, bool immediate = true) {
  const uint8_t t = (uint8_t)tab % MENU_TAB_COUNT;
  s_menuScroll.velY = 0.0f;
  s_menuScroll.dragging = false;
  if (immediate) {
    s_menuScroll.y[t] = 0.0f;
    s_menuScroll.animTargetActive = false;
    s_menuScroll.animTargetY = 0.0f;
  } else {
    s_menuScroll.animTargetActive = true;
    s_menuScroll.animTargetY = 0.0f;
  }
}

static void menuScrollJumpToSectionLocked(MenuTab tab, uint8_t secIdx,
                                          bool immediate = false) {
  MenuLayout lay;
  buildMenuLayout(S, tab, lay);
  if (secIdx >= lay.secCount)
    return;
  const uint8_t t = (uint8_t)tab % MENU_TAB_COUNT;
  const float maxS = menuMaxScrollForLayout(lay);
  const float tgt = constrain((float)lay.secs[secIdx].y, 0.0f, maxS);
  s_menuScroll.velY = 0.0f;
  s_menuScroll.dragging = false;
  if (immediate) {
    s_menuScroll.y[t] = tgt;
    s_menuScroll.animTargetActive = false;
    s_menuScroll.animTargetY = tgt;
  } else {
    s_menuScroll.animTargetActive = true;
    s_menuScroll.animTargetY = tgt;
  }
}

static void menuScrollFocusIntoViewLocked(MenuTab tab, int itemIdx,
                                          bool immediate = false) {
  MenuLayout lay;
  buildMenuLayout(S, tab, lay);
  const uint8_t t = (uint8_t)tab % MENU_TAB_COUNT;
  const float maxS = menuMaxScrollForLayout(lay);
  const float viewH = (float)(lay.viewBottom - lay.viewTop);
  float tgt = constrain(s_menuScroll.y[t], 0.0f, maxS);
  if (tab == TAB_STAGES && itemIdx < DRV_IDX_FIRST) {
    tgt = 0.0f;
  } else {
    for (uint8_t i = 0; i < lay.rowCount; i++) {
      const MenuRowDef &r = lay.rows[i];
      if (r.kind == MROW_SECTION || r.kind == MROW_DRIVE_SESSION)
        continue;
      if (r.leftItem == itemIdx || r.rightItem == itemIdx) {
        const float rTop = (float)r.y;
        const float rBot = (float)(r.y + r.h);
        if (rTop < tgt + 14.0f) {
          tgt = max(0.0f, rTop - 28.0f);
        } else if (rBot > tgt + viewH - 14.0f) {
          tgt = min(maxS, rBot - viewH + 18.0f);
        }
        break;
      }
    }
  }
  s_menuScroll.velY = 0.0f;
  s_menuScroll.dragging = false;
  if (immediate) {
    s_menuScroll.y[t] = constrain(tgt, 0.0f, maxS);
    s_menuScroll.animTargetActive = false;
    s_menuScroll.animTargetY = s_menuScroll.y[t];
  } else {
    s_menuScroll.animTargetActive = true;
    s_menuScroll.animTargetY = constrain(tgt, 0.0f, maxS);
  }
}

static int8_t menuStepFocusableItemLocked(const HUDState &st, MenuTab tab,
                                          int8_t curIdx, int dir) {
  MenuLayout lay;
  buildMenuLayout(st, tab, lay);
  int8_t items[40];
  uint8_t n = 0;
  if (tab == TAB_STAGES) {
    for (uint8_t s = 0; s < STAGE_COUNT && n < 40; s++)
      items[n++] = (int8_t)s;
  }
  for (uint8_t i = 0; i < lay.rowCount && n < 40; i++) {
    const MenuRowDef &r = lay.rows[i];
    if (r.kind == MROW_PAIR) {
      if (r.leftItem >= 0 && n < 40)
        items[n++] = r.leftItem;
      if (r.rightItem >= 0 && n < 40)
        items[n++] = r.rightItem;
    } else if ((r.kind == MROW_FULL || r.kind == MROW_SLIDER) &&
               r.leftItem >= 0) {
      items[n++] = r.leftItem;
    }
  }
  if (n == 0)
    return 0;
  int found = -1;
  for (uint8_t i = 0; i < n; i++) {
    if (items[i] == curIdx) {
      found = (int)i;
      break;
    }
  }
  if (found < 0)
    return items[0];
  int next = (found + (dir >= 0 ? 1 : (int)n - 1)) % (int)n;
  return items[next];
}

void stepMenuScrollAnimLocked(float dtSec) {
  if (!S.menuOpen) {
    s_menuScroll.velY = 0.0f;
    s_menuScroll.dragging = false;
    s_menuScroll.animTargetActive = false;
    return;
  }
  const uint8_t t = (uint8_t)S.menuTab % MENU_TAB_COUNT;
  MenuLayout lay;
  buildMenuLayout(S, S.menuTab, lay);
  const float maxS = menuMaxScrollForLayout(lay);
  const float dt = constrain(dtSec, 0.001f, 0.050f);

  if (s_menuScroll.dragging) {
    return;
  }
  if (s_menuScroll.animTargetActive) {
    const float tgt = constrain(s_menuScroll.animTargetY, 0.0f, maxS);
    const float diff = tgt - s_menuScroll.y[t];
    if (fabsf(diff) <= 1.0f) {
      s_menuScroll.y[t] = tgt;
      s_menuScroll.animTargetActive = false;
    } else {
      s_menuScroll.y[t] += diff * (1.0f - expf(-16.0f * dt));
    }
    return;
  }
  // Soft spring back if overscrolled past bounds
  if (s_menuScroll.y[t] < 0.0f) {
    s_menuScroll.velY = 0.0f;
    s_menuScroll.y[t] *= expf(-18.0f * dt);
    if (s_menuScroll.y[t] > -0.75f)
      s_menuScroll.y[t] = 0.0f;
    return;
  }
  if (s_menuScroll.y[t] > maxS) {
    s_menuScroll.velY = 0.0f;
    const float over = s_menuScroll.y[t] - maxS;
    s_menuScroll.y[t] = maxS + over * expf(-18.0f * dt);
    if ((s_menuScroll.y[t] - maxS) < 0.75f)
      s_menuScroll.y[t] = maxS;
    return;
  }
  // Inertial coasting
  if (fabsf(s_menuScroll.velY) > 12.0f) {
    s_menuScroll.y[t] += s_menuScroll.velY * dt;
    s_menuScroll.velY *= expf(-6.2f * dt);
    if (s_menuScroll.y[t] < 0.0f) {
      s_menuScroll.y[t] = 0.0f;
      s_menuScroll.velY = 0.0f;
    } else if (s_menuScroll.y[t] > maxS) {
      s_menuScroll.y[t] = maxS;
      s_menuScroll.velY = 0.0f;
    }
  } else {
    s_menuScroll.velY = 0.0f;
    s_menuScroll.y[t] = constrain(s_menuScroll.y[t], 0.0f, maxS);
  }
}
MenuScrollSurface s_menuSurf;

static bool ensureMenuSurfBuf(uint16_t needH) {
  if (needH < 64U)
    needH = 64U;
  if (s_menuSurf.buf && s_menuSurf.capH >= needH)
    return true;
  if (s_menuSurf.buf) {
    free(s_menuSurf.buf);
    s_menuSurf.buf = nullptr;
    s_menuSurf.capH = 0;
    s_menuSurf.valid = false;
  }
  const uint16_t allocH = max<uint16_t>(needH, 1360U);
  const size_t bytes = (size_t)SCREEN_WIDTH * (size_t)allocH * sizeof(uint16_t);
  s_menuSurf.buf = (uint16_t *)ps_malloc(bytes);
  if (!s_menuSurf.buf && allocH > needH) {
    s_menuSurf.buf = (uint16_t *)ps_malloc(
        (size_t)SCREEN_WIDTH * (size_t)needH * sizeof(uint16_t));
    if (s_menuSurf.buf)
      s_menuSurf.capH = needH;
  } else if (s_menuSurf.buf) {
    s_menuSurf.capH = allocH;
  }
  s_menuSurf.valid = false;
  s_menuSurf.chromeSynced = false;
  return s_menuSurf.buf != nullptr;
}

void releaseMenuSurfBuf() {
  if (s_menuSurf.buf) {
    DisplayFastEngine::instance().waitIdle();
    free(s_menuSurf.buf);
    s_menuSurf.buf = nullptr;
  }
  s_menuSurf.capH = 0;
  s_menuSurf.contentH = 0;
  s_menuSurf.valid = false;
  s_menuSurf.chromeSynced = false;
  s_menuSurf.lastSecIdx = 255;
  s_menuSurf.lastBlitScrollPx = -32768;
}

static uint32_t calcMenuContentHash(const HUDState &st) {
  uint32_t h = 2166136261UL;
  auto mix = [&](uint32_t v) {
    h ^= v;
    h *= 16777619UL;
  };
  mix((uint32_t)st.menuTab | ((uint32_t)(uint8_t)st.menuFocusIdx << 4) |
      ((uint32_t)st.uiLang << 12) | (st.nightStageOn ? (1U << 16) : 0U) |
      (st.unitsImperial ? (1U << 17) : 0U) | (st.evMode ? (1U << 18) : 0U) |
      (s_hillClimbMode ? (1U << 19) : 0U) |
      (st.freeGateSeparated ? (1U << 20) : 0U) |
      (st.obdOk ? (1U << 21) : 0U) | (st.demoSimOn ? (1U << 22) : 0U) |
      (st.ubloxOnline ? (1U << 23) : 0U) | (st.imuOnline ? (1U << 24) : 0U) |
      (st.audioOk ? (1U << 25) : 0U) | (st.audioProbeDone ? (1U << 26) : 0U) |
      (st.clapFlashActive ? (1U << 27) : 0U) |
      (s_sleepConfirmArmed ? (1U << 28) : 0U));
  mix((uint32_t)st.stageIdx | ((uint32_t)st.freeStageType << 8) |
      ((uint32_t)s_activeCarProfile << 16) |
      ((uint32_t)st.activeDriverIdx << 24));
  mix((uint32_t)st.dataSource | ((uint32_t)st.evTelemetrySource << 4) |
      ((uint32_t)st.evPresetIdx << 8) | ((uint32_t)st.obdEvProfile << 16) |
      ((uint32_t)st.shiftStartPct << 24));
  mix((uint32_t)st.evMaxDriveKw | ((uint32_t)st.evMaxRegenKw << 16));
  mix((uint32_t)st.redlineRpm | ((uint32_t)st.evMassKg << 16));
  mix((uint32_t)lroundf(st.evMaxRegenG * 100.0f) |
      ((uint32_t)lroundf(st.gMeterRangeG * 10.0f) << 12) |
      ((uint32_t)lroundf(st.deltaScaleSec * 10.0f) << 20));
  mix((uint32_t)st.scrBrightPct | ((uint32_t)st.ledBrightPct << 8) |
      ((uint32_t)st.audioVolumePct << 16) | ((uint32_t)st.audioMode << 24) |
      (st.lowBattAutoDimmed ? (1U << 28) : 0U) |
      (st.shiftLightsOn ? (1U << 29) : 0U) |
      (st.colorFillOn ? (1U << 30) : 0U) | (st.debugHud ? (1U << 31) : 0U));
  mix((uint32_t)st.sideLedMode | ((uint32_t)st.evSideLedStyle << 4) |
      ((uint32_t)st.deltaLedMode << 8) | ((uint32_t)st.screenSleepMode << 12) |
      ((uint32_t)st.trackLimitStrictness << 16) |
      ((uint32_t)st.gnssRateMode << 20) | ((uint32_t)st.vehSimPreset << 24) |
      (st.pitLaneDetectOn ? (1U << 28) : 0U) |
      (st.friendsModeLocked ? (1U << 29) : 0U) |
      (st.rallyFlyingStart ? (1U << 30) : 0U) |
      (st.drag.rollout1FtOn ? (1U << 31) : 0U));
  mix((uint32_t)st.track.stint | ((uint32_t)st.drag.treeType << 4) |
      (st.chargeDisabled ? (1U << 8) : 0U) |
      (st.maxChgOverride ? (1U << 9) : 0U) |
      (st.vbusPresent ? (1U << 10) : 0U) |
      (st.battPresent ? (1U << 11) : 0U) | (st.isCharging ? (1U << 12) : 0U) |
      (s_alarmDemoLoopOn ? (1U << 13) : 0U) |
      (st.manualAbs ? (1U << 14) : 0U) | (st.manualEsc ? (1U << 15) : 0U) |
      (st.manualTc ? (1U << 16) : 0U) |
      (st.chassisAidDemoOn ? (1U << 17) : 0U) |
      (s_touchCal.valid ? (1U << 18) : 0U) |
      (st.imuOrientCalOk ? (1U << 19) : 0U) |
      (st.gpsFixOk ? (1U << 20) : 0U) | (st.gnssDriveMode ? (1U << 21) : 0U) |
      (st.customGateValid[0] ? (1U << 22) : 0U) |
      (st.customFinValid[0] ? (1U << 23) : 0U));
  mix((uint32_t)st.dtcCount | ((uint32_t)st.wdtResetCount << 8) |
      ((uint32_t)st.brownoutCount << 16) | ((uint32_t)st.panicResetCount << 24));
  float mntR = 0.0f, mntF = 0.0f;
  getCarMountOffsetsAtomic(mntR, mntF);
  mix(((uint32_t)s_carMountPreset) ^
      ((uint32_t)(uint16_t)(int16_t)lroundf(mntR * 100.0f) << 8) ^
      ((uint32_t)(uint16_t)(int16_t)lroundf(mntF * 100.0f) << 20));
  if (st.menuTab == TAB_STAGES) {
    mix((uint32_t)st.sats | ((uint32_t)st.pendingSyncLaps << 8) |
        ((uint32_t)st.activeStintNum << 20));
    for (size_t i = 0; i < sizeof(st.activeTrackName) && st.activeTrackName[i];
         i++) {
      mix((uint8_t)st.activeTrackName[i]);
    }
    for (size_t i = 0; i < sizeof(st.activeRecceName) && st.activeRecceName[i];
         i++) {
      mix((uint8_t)st.activeRecceName[i]);
    }
  } else if (st.menuTab == TAB_SYSTEM) {
    mix((uint32_t)st.satsUsed | ((uint32_t)st.satsTracked << 8) |
        ((uint32_t)lroundf(st.gnssRaw.pvtHz * 2.0f) << 16));
  }
  // Only mix live Mic VU bar into content hash when NOT actively scrolling
  if ((st.menuTab == TAB_HUD || st.menuTab == TAB_SYSTEM) &&
      !s_menuScroll.dragging && fabsf(s_menuScroll.velY) <= 10.0f &&
      !s_menuScroll.animTargetActive) {
    mix((uint32_t)(uint8_t)constrain((int)lroundf((st.micDbFs + 60.0f) * 2.0f),
                                     0, 120));
  }
  const uint8_t *cfgBytes = reinterpret_cast<const uint8_t *>(&g_granularCfg);
  for (size_t i = 0; i < sizeof(GranularCfg); i++) {
    mix(cfgBytes[i]);
  }
  return h;
}

static void blitMenuScrollViewport(uint16_t *dstFrame, const MenuLayout &lay,
                                   int16_t scrollPx, float maxS, bool ng) {
  if (!dstFrame || !s_menuSurf.buf || !s_menuSurf.valid)
    return;
  const int16_t viewTop = lay.viewTop;
  const int16_t viewBot = lay.viewBottom;
  const int16_t viewH = viewBot - viewTop;
  const int16_t contentH = (int16_t)s_menuSurf.contentH;
  if (viewH <= 0 || contentH <= 0)
    return;

  // Fast contiguous memcpy of visible band into dstFrame (swapped RGB565)
  const int16_t topPad = (scrollPx < 0) ? min<int16_t>(viewH, -scrollPx) : 0;
  if (topPad > 0) {
    memset(dstFrame + (size_t)viewTop * SCREEN_WIDTH, 0,
           (size_t)topPad * SCREEN_WIDTH * sizeof(uint16_t));
  }
  const int16_t srcY = max<int16_t>(0, scrollPx);
  const int16_t dstStartY = viewTop + topPad;
  const int16_t availDst = viewBot - dstStartY;
  const int16_t availSrc = max<int16_t>(0, contentH - srcY);
  const int16_t copyH = min<int16_t>(availDst, availSrc);
  if (copyH > 0) {
    memcpy(dstFrame + (size_t)dstStartY * SCREEN_WIDTH,
           s_menuSurf.buf + (size_t)srcY * SCREEN_WIDTH,
           (size_t)copyH * SCREEN_WIDTH * sizeof(uint16_t));
  }
  const int16_t botStartY = dstStartY + copyH;
  const int16_t botPad = viewBot - botStartY;
  if (botPad > 0) {
    memset(dstFrame + (size_t)botStartY * SCREEN_WIDTH, 0,
           (size_t)botPad * SCREEN_WIDTH * sizeof(uint16_t));
  }

  // Direct 4px scrollbar paint into dstFrame (< 50 us, zero LovyanGFX overhead)
  if (maxS > 2.0f) {
    const int trkY = viewTop + 4;
    const int trkH = viewH - 8;
    const float visFrac =
        constrain((float)viewH / (float)max<int16_t>(1, contentH), 0.14f, 1.0f);
    const int thumbH = max(22, (int)lroundf((float)trkH * visFrac));
    const float prog = constrain((float)scrollPx / maxS, 0.0f, 1.0f);
    const int thumbY = trkY + (int)lroundf((float)(trkH - thumbH) * prog);
    const uint16_t trkSw = lgfx::getSwap16(hudCol(PAL_SURFACE, ng));
    const uint16_t thSw = lgfx::getSwap16(
        hudCol((s_menuScroll.dragging || fabsf(s_menuScroll.velY) > 15.0f)
                   ? COLOR_CYAN
                   : COLOR_GRAY,
               ng));
    for (int y = trkY; y < trkY + trkH; y++) {
      uint16_t *p = dstFrame + (size_t)y * SCREEN_WIDTH + MENU_SCROLLBAR_X;
      const uint16_t c = (y >= thumbY && y < thumbY + thumbH) ? thSw : trkSw;
      p[0] = c;
      p[1] = c;
      p[2] = c;
      p[3] = c;
    }
  }
}

static void drawMenuSectionPillBar(const HUDState &st, const MenuLayout &lay,
                                   uint8_t actSec, bool ng) {
  const bool isEs = (st.uiLang == LANG_ES);
  canvas.fillRect(0, MENU_SEC_BAR_Y - 1, SCREEN_WIDTH, MENU_SEC_BAR_H + 3,
                  COLOR_BG);
  if (lay.secCount > 0) {
    const int gap = 6;
    const int totalW = 580;
    const int pillW =
        (totalW - gap * ((int)lay.secCount - 1)) / (int)lay.secCount;
    for (uint8_t s = 0; s < lay.secCount; s++) {
      const int px = 10 + (int)s * (pillW + gap);
      const int pw = (s + 1U == lay.secCount) ? (590 - px) : pillW;
      const bool act = (s == actSec);
      const uint16_t ac = hudCol(lay.secs[s].accentCol, ng);
      const uint16_t pBg = act ? ac : hudCol(COLOR_PANEL, ng);
      const uint16_t pFg = act ? COLOR_BG : hudCol(COLOR_GRAY, ng);
      const uint16_t pBrd = act ? ac : hudCol(COLOR_BORDER, ng);
      canvas.fillRoundRect(px, MENU_SEC_BAR_Y, pw, MENU_SEC_BAR_H, 6, pBg);
      canvas.drawRoundRect(px, MENU_SEC_BAR_Y, pw, MENU_SEC_BAR_H, 6, pBrd);
      const char *lbl = isEs ? lay.secs[s].pillEs : lay.secs[s].pillEn;
      static const HudAaFont *const pFonts[] = {&FONT_UI_SUB, &FONT_UI_SM};
      const HudAaFont &pf = hudPickFitFont(lbl, pw - 10, pFonts, 2);
      hudDrawAaText(canvas, pf, lbl, px + pw / 2,
                    MENU_SEC_BAR_Y + (MENU_SEC_BAR_H - (int)pf.capHeight) / 2,
                    pFg, pBg, 1);
    }
  }
  canvas.drawFastHLine(0, MENU_VIEW_TOP - 1, SCREEN_WIDTH,
                       hudCol(COLOR_BORDER, ng));
}

static inline bool hudHasObdData(const HUDState &st) {
  return isObdActiveState(st) || st.demoSimOn;
}

static DisabledFixKind hudSettingDisabledInfo(const HUDState &st, MenuTab tab,
                                              int idx,
                                              const char **outBadge = nullptr) {
  const bool isEs = (st.uiLang == LANG_ES);
  const bool hasObd = hudHasObdData(st);
  const StageDef stDef = hudResolveStage(st);
  const bool noAudioHw =
      (st.audioProbeDone && !st.audioOk && st.phone.state != PHN_LINKED);
  auto ret = [&](DisabledFixKind fk, const char *b) -> DisabledFixKind {
    if (outBadge)
      *outBadge = b;
    return fk;
  };
  if (outBadge)
    *outBadge = nullptr;

  if (tab == TAB_STAGES) {
    switch (idx) {
    case DRV_IDX_STINT:
    case DRV_IDX_TRACK_LIMITS:
    case DRV_IDX_PIT_LANE:
      if (stDef.type != TYPE_TRACK)
        return ret(DFIX_STAGES, isEs ? "PISTA >" : "TRACK >");
      break;
    default:
      break;
    }
  } else if (tab == TAB_VEHICLE) {
    switch (idx) {
    case VEH_IDX_DATA_SRC:
      if (!hasObd)
        return ret(DFIX_BLE_OBD, isEs ? "OBD >" : "NO OBD >");
      break;
    case VEH_IDX_DRV_KW_RPM:
      if (!st.evMode && !hasObd)
        return ret(DFIX_BLE_OBD, isEs ? "OBD >" : "NO OBD >");
      break;
    case VEH_IDX_REG_KW_SHF:
      if (!st.evMode && !hasObd)
        return ret(DFIX_BLE_OBD, isEs ? "OBD >" : "NO OBD >");
      if (!st.evMode && !st.shiftLightsOn)
        return ret(DFIX_VEH_MODE, isEs ? "LEDS OFF >" : "SHF OFF >");
      break;
    case VEH_IDX_SHIFT_LIGHTS:
      if (!hasObd)
        return ret(DFIX_BLE_OBD, isEs ? "OBD >" : "NO OBD >");
      break;
    case VEH_IDX_SHIFT_BEEP:
      if (noAudioHw)
        return ret(DFIX_NONE, isEs ? "SIN AUDIO" : "NO AUDIO");
      break;
    case VEH_IDX_G_RANGE:
      if (!st.imuOnline && !st.demoSimOn)
        return ret(DFIX_NONE, isEs ? "SIN IMU" : "NO IMU");
      break;
    case VEH_IDX_IMU_CAL:
      if (!st.imuOnline)
        return ret(DFIX_NONE, isEs ? "SIN IMU" : "NO IMU");
      break;
    case VEH_IDX_EV_PRESET:
    case VEH_IDX_EV_REGEN_G:
    case VEH_IDX_OBD_EV_PROF:
    case VEH_IDX_EV_MASS:
      if (!st.evMode)
        return ret(DFIX_VEH_MODE, isEs ? "SOLO EV >" : "EV ONLY >");
      break;
    default:
      break;
    }
  } else if (tab == TAB_HUD) {
    switch (idx) {
    case HUD_IDX_VOLUME:
      if (st.audioMode == AUDIO_MUTED)
        return ret(DFIX_UNMUTE, isEs ? "SILENC. >" : "MUTED >");
      if (noAudioHw)
        return ret(DFIX_NONE, isEs ? "SIN AUDIO" : "NO AUDIO");
      break;
    case HUD_IDX_AUDIO_MODE:
    case HUD_IDX_SHIFT_BEEP:
      if (noAudioHw)
        return ret(DFIX_NONE, isEs ? "SIN AUDIO" : "NO AUDIO");
      break;
    case HUD_IDX_AUDIO_TEST:
      if (st.audioMode == AUDIO_MUTED)
        return ret(DFIX_UNMUTE, isEs ? "SILENC. >" : "MUTED >");
      if (noAudioHw)
        return ret(DFIX_NONE, isEs ? "SIN AUDIO" : "NO AUDIO");
      break;
    case HUD_IDX_MIC_CLAP:
      if (st.audioProbeDone && !st.audioOk)
        return ret(DFIX_NONE, isEs ? "SIN MIC" : "NO MIC");
      break;
    case HUD_IDX_SIDE_LED:
      if (st.ledBrightPct == 0)
        return ret(DFIX_LED_BRT, "LEDS 0% >");
      if (!st.evMode && !hasObd)
        return ret(DFIX_BLE_OBD, isEs ? "OBD >" : "NO OBD >");
      break;
    case HUD_IDX_DELTA_LED:
      if (st.ledBrightPct == 0)
        return ret(DFIX_LED_BRT, "LEDS 0% >");
      if (stDef.type == TYPE_DASH)
        return ret(DFIX_STAGES, isEs ? "CUADRO >" : "NO DASH >");
      break;
    case HUD_IDX_DELTA_SCALE:
      if (stDef.type == TYPE_DASH)
        return ret(DFIX_STAGES, isEs ? "CUADRO >" : "NO DASH >");
      break;
    case HUD_IDX_DELTA_CURVE:
    case HUD_IDX_LED_DELTA:
    case HUD_IDX_LED_SIDE_G:
    case HUD_IDX_LED_CHASSIS:
    case HUD_IDX_LED_HAZARD:
    case HUD_IDX_LED_SPILL:
      if (st.ledBrightPct == 0)
        return ret(DFIX_LED_BRT, "LEDS 0% >");
      break;
    default:
      break;
    }
  } else if (tab == TAB_SYSTEM) {
    switch (idx) {
    case SYS_IDX_GNSS_RATE:
    case SYS_IDX_GNSS_ELEV:
    case SYS_IDX_GNSS_CNO:
    case SYS_IDX_GNSS_SBAS:
      if (!st.ubloxOnline && !st.demoSimOn)
        return ret(DFIX_GNSS_DBG, isEs ? "GNSS >" : "NO GNSS >");
      break;
    case SYS_IDX_IMU_CAL:
      if (!st.imuOnline)
        return ret(DFIX_NONE, isEs ? "SIN IMU" : "NO IMU");
      break;
    case SYS_IDX_AUDIO_TEST:
      if (st.audioMode == AUDIO_MUTED)
        return ret(DFIX_UNMUTE, isEs ? "SILENC. >" : "MUTED >");
      if (noAudioHw)
        return ret(DFIX_NONE, isEs ? "SIN AUDIO" : "NO AUDIO");
      break;
    case SYS_IDX_SWEEP_TEST:
      if (stDef.type != TYPE_TRACK && st.ledBrightPct == 0)
        return ret(DFIX_LED_BRT, "LEDS 0% >");
      break;
    case SYS_IDX_LED_TEST:
      if (st.ledBrightPct == 0)
        return ret(DFIX_LED_BRT, "LEDS 0% >");
      break;
    default:
      break;
    }
  }
  return DFIX_NONE;
}

static const char *hudSettingDisabledReason(const HUDState &st, MenuTab tab,
                                            int idx) {
  const char *badge = nullptr;
  (void)hudSettingDisabledInfo(st, tab, idx, &badge);
  return badge;
}

static bool handleDisabledSettingActionLocked(MenuTab tab, int idx) {
  const char *badge = nullptr;
  const DisabledFixKind fk = hudSettingDisabledInfo(S, tab, idx, &badge);
  if (!badge)
    return false;
  const bool isEs = (S.uiLang == LANG_ES);
  switch (fk) {
  case DFIX_BLE_OBD:
    S.menuOpen = false;
    S.bleOverlayOpen = true;
    S.bleTab = BLE_TAB_OBD;
    AudioEngine::instance().enqueueTone(1550, 22, 0.22f, 1, 0, false);
    showHudToast(isEs ? "ABRIR VINCULACIÓN OBD BLE" : "OPENING BLE OBD PAIR",
                 hudCol(COLOR_CYAN), 1200);
    break;
  case DFIX_GNSS_DBG:
    S.menuOpen = false;
    S.gpsDebugOpen = true;
    S.gpsDebugTab = 0;
    AudioEngine::instance().enqueueTone(1550, 22, 0.22f, 1, 0, false);
    showHudToast(isEs ? "ABRIENDO SATÉLITES GNSS" : "OPENING GNSS SATS",
                 hudCol(COLOR_CYAN), 1200);
    break;
  case DFIX_LED_BRT:
    S.menuTab = TAB_HUD;
    S.menuFocusIdx = HUD_IDX_LED_BRT;
    menuScrollFocusIntoViewLocked(TAB_HUD, HUD_IDX_LED_BRT, false);
    AudioEngine::instance().enqueueTone(1550, 22, 0.22f, 1, 0, false);
    showHudToast(isEs ? "SUBE BRILLO DE LEDS" : "RAISE LED BRIGHTNESS",
                 hudCol(COLOR_AMBER), 1200);
    break;
  case DFIX_UNMUTE:
    S.audioMode = AUDIO_ALL_ON;
    if (S.audioVolumePct == 0) {
      S.audioVolumePct = (S.lastNonZeroVolPct > 0) ? S.lastNonZeroVolPct : 75;
    }
    s_saveSettingsReq = true;
    AudioEngine::instance().enqueueTone(1650, 26, 0.25f, 1, 0, false);
    showHudToast(isEs ? "AUDIO ACTIVADO (DESILENCIADO)" : "AUDIO UNMUTED",
                 hudCol(COLOR_EMERALD_BRIGHT), 1200);
    break;
  case DFIX_VEH_MODE:
    S.menuTab = TAB_VEHICLE;
    S.menuFocusIdx = (!S.evMode && !S.shiftLightsOn) ? VEH_IDX_SHIFT_LIGHTS
                                                     : VEH_IDX_MODE;
    menuScrollFocusIntoViewLocked(TAB_VEHICLE, S.menuFocusIdx, false);
    AudioEngine::instance().enqueueTone(1550, 22, 0.22f, 1, 0, false);
    showHudToast(isEs ? "AJUSTA MODO MOTOR AQUÍ" : "ADJUST POWERTRAIN HERE",
                 hudCol(COLOR_AMBER), 1200);
    break;
  case DFIX_STAGES:
    S.menuTab = TAB_STAGES;
    S.menuFocusIdx = 0;
    menuResetScrollLocked(TAB_STAGES, false);
    AudioEngine::instance().enqueueTone(1550, 22, 0.22f, 1, 0, false);
    showHudToast(isEs ? "ELIGE MODO PISTA / TRAMO"
                      : "SELECT TRACK / STAGE MODE",
                 hudCol(COLOR_AMBER), 1200);
    break;
  default: {
    AudioEngine::instance().enqueueTone(480, 45, 0.25f, 1, 0, false);
    char msg[44];
    snprintf(msg, sizeof(msg), "%s: %s", isEs ? "SIN HARDWARE" : "OFFLINE",
             badge);
    showHudToast(msg, hudCol(PAL_MUTED), 1100);
    break;
  }
  }
  return true;
}

static void drawMenuTile(int bx, int by, int w, int h, bool focused,
                         uint16_t focusBrd, uint16_t fillBg, const char *title,
                         const char *val, uint16_t valCol, bool ng,
                         MenuIconId icon = MICON_NONE, uint16_t iconCol = 0,
                         uint16_t cardBrd = 0, bool disabled = false,
                         const char *badgeTxt = nullptr) {
  uint16_t bg = hudCol(disabled ? PAL_BG : fillBg, ng);
  uint16_t brd =
      disabled
          ? hudCol(focused ? PAL_MUTED : PAL_BORDER, ng)
          : hudCol(focused
                       ? COLOR_WHITE
                       : (cardBrd ? cardBrd : (iconCol ? iconCol : focusBrd)),
                   ng);
  canvas.fillRoundRect(bx, by, w, h, 8, bg);
  canvas.drawRoundRect(bx, by, w, h, 8, brd);
  if (focused && !disabled) {
    canvas.drawRoundRect(bx + 1, by + 1, w - 2, h - 2, 7, brd);
  }
  int textX = bx + 12;
  int textW = w - 22;
  const bool bigTile = (h >= 64);
  if (icon != MICON_NONE) {
    const uint16_t ic = disabled ? hudCol(PAL_BORDER, ng)
                                 : hudCol(iconCol ? iconCol : valCol, ng);
    const int ir = bigTile ? 22 : ((h < 50) ? 16 : 18);
    const int icx = bigTile ? (bx + 35) : (bx + 28);
    drawMenuIcon(canvas, icon, icx, by + h / 2, ir, ic, bg);
    textX = bigTile ? (bx + 68) : (bx + 54);
    textW = bigTile ? (w - 76) : (w - 60);
  }
  int badgeReserve = 0;
  if (badgeTxt && badgeTxt[0]) {
    const int bw = min(104, hudTextWidth(FONT_UI_SM, badgeTxt) + 12);
    const int rx = bx + w - bw - 8;
    const int ry = by + 7;
    const uint16_t bBg = hudCol(PAL_SURFACE, ng);
    const uint16_t bBrd = hudCol(disabled ? PAL_BORDER : COLOR_AMBER, ng);
    const uint16_t bFg = hudCol(disabled ? PAL_MUTED : COLOR_AMBER, ng);
    canvas.fillRoundRect(rx, ry, bw, 20, 4, bBg);
    canvas.drawRoundRect(rx, ry, bw, 20, 4, bBrd);
    const HudAaFont &bf = hudPickFitFont(FONT_UI_SM, badgeTxt, bw - 6);
    hudDrawAaText(canvas, bf, badgeTxt, rx + bw / 2,
                  ry + (20 - (int)bf.capHeight) / 2, bFg, bBg, 1);
    badgeReserve = bw + 8;
  }
  int titleDy = bigTile ? 10 : ((h < 56) ? 6 : 9);
  const int titleMaxW = max(48, textW - badgeReserve);
  static const HudAaFont *const tFontsSmall[] = {&FONT_UI_SUB, &FONT_UI_SM};
  static const HudAaFont *const tFontsBig[] = {&FONT_UI_MD, &FONT_UI_SUB,
                                               &FONT_UI_SM};
  const HudAaFont &tf = bigTile
                            ? hudPickFitFont(title, titleMaxW, tFontsBig, 3)
                            : hudPickFitFont(title, titleMaxW, tFontsSmall, 2);
  static const HudAaFont *const vFontsSmall[] = {&FONT_UI_LG, &FONT_UI_MD,
                                                 &FONT_UI_SUB};
  static const HudAaFont *const vFontsBig[] = {&FONT_UI_XL, &FONT_UI_LG,
                                               &FONT_UI_MD, &FONT_UI_SUB};
  const HudAaFont &vf = bigTile ? hudPickFitFont(val, textW, vFontsBig, 4)
                                : hudPickFitFont(val, textW, vFontsSmall, 3);
  int valDy =
      bigTile ? (h - vf.capHeight - 11)
              : ((h < 56) ? (h - vf.capHeight - 6) : (h - vf.capHeight - 10));
  const uint16_t titleCol = hudCol(disabled ? PAL_BORDER : COLOR_GRAY, ng);
  const uint16_t effValCol = hudCol(disabled ? PAL_MUTED : valCol, ng);
  int32_t prevCx = 0, prevCy = 0, prevCw = SCREEN_WIDTH, prevCh = SCREEN_HEIGHT;
  canvas.getClipRect(&prevCx, &prevCy, &prevCw, &prevCh);
  const int32_t ix0 = max<int32_t>(prevCx, bx + 4);
  const int32_t iy0 = max<int32_t>(prevCy, by + 2);
  const int32_t ix1 = min<int32_t>(prevCx + prevCw, bx + w - 4);
  const int32_t iy1 = min<int32_t>(prevCy + prevCh, by + h - 2);
  if (ix1 > ix0 && iy1 > iy0) {
    canvas.setClipRect(ix0, iy0, ix1 - ix0, iy1 - iy0);
    hudDrawAaText(canvas, tf, title, textX, by + titleDy, titleCol, bg, 0);
    hudDrawAaText(canvas, vf, val, textX, by + valDy, effValCol, bg, 0);
  }
  canvas.setClipRect(prevCx, prevCy, prevCw, prevCh);
}

void renderPaddockMenu(const HUDState &st) {
  canvas.fillScreen(COLOR_BG);
  const bool ng = st.nightStageOn;
  const UiLang lang = st.uiLang;
  const bool isEs = (lang == LANG_ES);

  // Full-screen Track Map override when opened from DRIVE -> TRACK MAP
  if (st.menuTab == TAB_STAGES && st.menuFocusIdx == STAGE_COUNT) {
    renderView2TrackMap(st, hudResolveStage(st), ng, true);
    return;
  }

  MenuLayout lay;
  buildMenuLayout(st, st.menuTab, lay);
  const uint8_t tabIdx = (uint8_t)st.menuTab % MENU_TAB_COUNT;
  const float maxS = menuMaxScrollForLayout(lay);
  const float scrollY = constrain(s_menuScroll.y[tabIdx], -32.0f, maxS + 32.0f);
  const int16_t scrollPx = (int16_t)lroundf(scrollY);
  const int16_t viewTop = lay.viewTop;
  const int16_t viewBot = lay.viewBottom;
  const int16_t viewH = viewBot - viewTop;

  auto drawSetupSliderRow = [&](int sy, bool focused, const char *title,
                                const char *valTxt, uint8_t pct,
                                uint16_t accentCol, uint16_t tileFillCol,
                                MenuIconId icon,
                                const char *disabledReason = nullptr) {
    const int sh = MENU_ROW_TILE_H;
    const bool dis = (disabledReason != nullptr && disabledReason[0] != '\0');
    const uint16_t sBg = hudCol(dis ? PAL_BG : tileFillCol, ng);
    const uint16_t sBrd = dis ? hudCol(focused ? PAL_MUTED : PAL_BORDER, ng)
                              : hudCol(focused ? COLOR_WHITE : accentCol, ng);
    const uint16_t ac = hudCol(dis ? PAL_MUTED : accentCol, ng);
    canvas.fillRoundRect(MENU_CONTENT_X, sy, MENU_FULL_W, sh, 8, sBg);
    canvas.drawRoundRect(MENU_CONTENT_X, sy, MENU_FULL_W, sh, 8, sBrd);
    if (focused && !dis) {
      canvas.drawRoundRect(MENU_CONTENT_X + 1, sy + 1, MENU_FULL_W - 2, sh - 2,
                           7, sBrd);
    }
    drawMenuIcon(canvas, icon, MENU_CONTENT_X + 32, sy + sh / 2, 22,
                 dis ? hudCol(PAL_BORDER, ng) : ac, sBg);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, title, 174), title, 72,
                  sy + 10, hudCol(dis ? PAL_BORDER : COLOR_GRAY, ng), sBg, 0);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_XL, valTxt, 174), valTxt, 72,
                  sy + 37, ac, sBg, 0);

    const uint16_t ctrlBg = hudCol(dis ? PAL_BG : COLOR_BG, ng);
    const uint16_t ctrlBrd = dis ? hudCol(PAL_BORDER, ng) : sBrd;
    const uint16_t ctrlFg = hudCol(dis ? PAL_BORDER : COLOR_WHITE, ng);

    canvas.fillRoundRect(256, sy + 9, 54, 54, 7, ctrlBg);
    canvas.drawRoundRect(256, sy + 9, 54, 54, 7, ctrlBrd);
    hudDrawAaText(canvas, FONT_UI_XL, "-", 283,
                  sy + 9 + (54 - FONT_UI_XL.capHeight) / 2 - 2, ctrlFg, ctrlBg,
                  1);

    canvas.fillRoundRect(318, sy + 23, 204, 26, 6, ctrlBg);
    canvas.drawRoundRect(318, sy + 23, 204, 26, 6, ctrlBrd);
    const int fillW =
        (int)lroundf((200.0f * (float)min((uint8_t)100, pct)) / 100.0f);
    if (fillW > 0) {
      canvas.fillRoundRect(320, sy + 25, fillW, 22, 4,
                           hudCol(dis ? PAL_SURFACE : accentCol, ng));
    }
    if (dis) {
      const uint16_t bBg = hudCol(PAL_SURFACE, ng);
      canvas.fillRoundRect(360, sy + 21, 120, 30, 5, bBg);
      canvas.drawRoundRect(360, sy + 21, 120, 30, 5, hudCol(PAL_BORDER, ng));
      const HudAaFont &df = hudPickFitFont(FONT_UI_MD, disabledReason, 110);
      hudDrawAaText(canvas, df, disabledReason, 420,
                    sy + 21 + (30 - (int)df.capHeight) / 2,
                    hudCol(PAL_MUTED, ng), bBg, 1);
    } else {
      const int knobX = constrain(320 + fillW - 5, 319, 511);
      canvas.fillRoundRect(knobX, sy + 17, 10, 38, 3, hudCol(COLOR_WHITE, ng));
    }

    canvas.fillRoundRect(530, sy + 9, 54, 54, 7, ctrlBg);
    canvas.drawRoundRect(530, sy + 9, 54, 54, 7, ctrlBrd);
    hudDrawAaText(canvas, FONT_UI_XL, "+", 557,
                  sy + 9 + (54 - FONT_UI_XL.capHeight) / 2, ctrlFg, ctrlBg, 1);
  };

  auto drawAudioTestTile = [&](int bx, int by, int bw, int bh, bool focused,
                               const char *dis) {
    char micVal[32];
    if (st.audioProbeDone && !st.audioOk)
      snprintf(micVal, sizeof(micVal), "%s",
               isEs ? "SIN MIC · TEST" : "NO MIC · TEST");
    else if (st.clapFlashActive)
      snprintf(micVal, sizeof(micVal), "CLAP! %.0fdB", (double)st.micDbFs);
    else if (st.audioOk)
      snprintf(micVal, sizeof(micVal), "MIC OK · %.0fdB", (double)st.micDbFs);
    else
      snprintf(micVal, sizeof(micVal), "%s",
               isEs ? "TEST VOZ + MIC" : "TEST VOICE + MIC");
    const uint16_t aBg = (st.audioProbeDone && !st.audioOk)
                             ? COLOR_RED_BG
                             : (st.clapFlashActive ? COLOR_PURPLE_BG
                                                   : COLOR_EMERALD_BG);
    const uint16_t aCol = (st.audioProbeDone && !st.audioOk)
                              ? COLOR_RED
                              : (st.clapFlashActive ? COLOR_PURPLE
                                                    : COLOR_EMERALD_BRIGHT);
    drawMenuTile(bx, by, bw, bh, focused, COLOR_WHITE, aBg,
                 hudTr(STR_DBG_9, lang), micVal, aCol, ng,
                 (st.audioProbeDone && !st.audioOk) ? MICON_AUDIO_MUTE
                                                    : MICON_AUDIO,
                 aCol, aCol, dis != nullptr, dis);
    const int vx = bx + 56;
    const int vy = by + bh - 9;
    const int vw = bw - 68;
    if (vw > 20) {
      canvas.fillRoundRect(vx, vy, vw, 5, 2, hudCol(COLOR_BG, ng));
      if (st.audioOk) {
        const float norm = constrain((st.micDbFs + 60.0f) / 56.0f, 0.0f, 1.0f);
        const int fw = (int)lroundf((float)(vw - 2) * norm);
        if (fw > 0) {
          const uint16_t barCol =
              st.clapFlashActive
                  ? COLOR_PURPLE
                  : ((st.micDbFs > -12.0f)
                         ? COLOR_RED
                         : ((st.micDbFs > -24.0f) ? COLOR_AMBER
                                                  : COLOR_EMERALD_BRIGHT));
          canvas.fillRoundRect(vx + 1, vy + 1, fw, 3, 1, hudCol(barCol, ng));
        }
      }
    }
  };

  auto drawDriveSessionBlock = [&](int baseY) {
    const uint8_t curIdx = min((uint8_t)(STAGE_COUNT - 1), st.stageIdx);
    const StageDef cs = hudResolveStage(st, curIdx);
    const bool isTrack = (curIdx == 0 && cs.type == TYPE_TRACK);
    const bool isHillClimb =
        (curIdx == 0 && cs.type == TYPE_RALLY && s_hillClimbMode);
    const bool isRally =
        (curIdx == 0 && cs.type == TYPE_RALLY && !s_hillClimbMode);
    const bool isDrag = (curIdx != 0 || cs.type == TYPE_DRAG);
    const bool isDash = (curIdx == 0 && cs.type == TYPE_DASH);
    const bool hasSt0 = st.customGateValid[0];
    const bool hasFn0 = st.customFinValid[0];
    const bool unifiedSf =
        (curIdx == 0) ? !st.freeGateSeparated : (cs.type == TYPE_TRACK);
    const DriverProfile &drv =
        st.drivers[st.activeDriverIdx % MAX_DRIVER_PROFILES];
    const uint16_t stintDisplay =
        (st.activeStintNum > 0) ? (uint16_t)st.activeStintNum : 1U;

    // Row 0 (baseY+4..+44): 1-Tap Discipline / Mode Selector Bar
    struct ModePill {
      const char *lbl;
      MenuIconId icon;
      bool active;
      uint16_t fillCol;
      uint16_t accentCol;
      int x;
      int w;
    };
    const ModePill pills[5] = {
        {isEs ? "PISTA" : "TRACK", MICON_TRACK, isTrack, COLOR_EMERALD_BG,
         COLOR_EMERALD_BRIGHT, 10, 111},
        {"RALLY", MICON_FLAG, isRally, COLOR_AMBER_BG, COLOR_AMBER, 126, 111},
        {isEs ? "SUBIDA" : "HILL", MICON_GAUGE, isHillClimb, COLOR_EMERALD_BG,
         COLOR_CYAN, 242, 111},
        {"DRAG", MICON_DRAG, isDrag, COLOR_CYAN_BG, COLOR_CYAN, 358, 111},
        {isEs ? "CUADRO" : "DASH", MICON_RPM, isDash, COLOR_CYAN_BG, COLOR_SKY,
         474, 114},
    };
    const int pillY = baseY + 4;
    for (int p = 0; p < 5; p++) {
      const ModePill &mp = pills[p];
      const uint16_t pBg = hudCol(mp.active ? mp.fillCol : COLOR_PANEL, ng);
      const uint16_t pBrd = hudCol(mp.active ? mp.accentCol : COLOR_BORDER, ng);
      const uint16_t pFg = hudCol(mp.active ? COLOR_WHITE : COLOR_GRAY, ng);
      const uint16_t pIc = hudCol(mp.active ? mp.accentCol : COLOR_GRAY, ng);
      canvas.fillRoundRect(mp.x, pillY, mp.w, 40, 8, pBg);
      canvas.drawRoundRect(mp.x, pillY, mp.w, 40, 8, pBrd);
      if (mp.active) {
        canvas.drawRoundRect(mp.x + 1, pillY + 1, mp.w - 2, 38, 7, pBrd);
      }
      drawMenuIcon(canvas, mp.icon, mp.x + 17, pillY + 20, 8, pIc, pBg);
      static const HudAaFont *const mFonts[] = {&FONT_UI_MD, &FONT_UI_SUB,
                                                &FONT_UI_SM};
      const HudAaFont &mf = hudPickFitFont(mp.lbl, mp.w - 32, mFonts, 3);
      hudDrawAaText(canvas, mf, mp.lbl, mp.x + 28 + (mp.w - 32) / 2,
                    pillY + (40 - (int)mf.capHeight) / 2, pFg, pBg, 1);
    }

    auto drawGateBadge = [&](int bx, int by, int bw, int bh, const char *txt,
                             uint16_t bgRaw, uint16_t fgRaw) {
      const uint16_t bBg = hudCol(bgRaw, ng);
      const uint16_t bFg = hudCol(fgRaw, ng);
      canvas.fillRoundRect(bx, by, bw, bh, 6, bBg);
      canvas.drawRoundRect(bx, by, bw, bh, 6, bFg);
      const HudAaFont &bf = hudPickFitFont(FONT_UI_SM, txt, bw - 10);
      hudDrawAaText(canvas, bf, txt, bx + bw / 2,
                    by + (bh - (int)bf.capHeight) / 2, bFg, bBg, 1);
    };

    const char *fTag0 =
        (hasSt0 && hasFn0)
            ? hudTr(STR_SP_READY, lang)
            : (hasSt0
                   ? hudTr(!st.freeGateSeparated ? STR_SF_LOCKED
                                                 : STR_START_LOCKED,
                           lang)
                   : hudTr(hasFn0 ? STR_FINISH_ONLY : STR_NO_GPS_FLAGS, lang));
    const bool gateReady0 = (hasSt0 && (hasFn0 || !st.freeGateSeparated));
    const uint16_t fBg0 =
        gateReady0 ? COLOR_EMERALD_FILL
                   : ((hasSt0 || hasFn0) ? COLOR_AMBER_BG : COLOR_DARK_GRAY);
    const uint16_t fFg0 = gateReady0
                              ? COLOR_WHITE
                              : ((hasSt0 || hasFn0) ? COLOR_AMBER : COLOR_GRAY);

    const int banY = baseY + 50;
    const int r1Y = baseY + 124;
    const int r2Y = baseY + 200;

    if (isTrack) {
      const uint16_t bBg = hudCol(COLOR_EMERALD_BG, ng);
      const uint16_t bBrd = hudCol(COLOR_EMERALD, ng);
      canvas.fillRoundRect(MENU_CONTENT_X, banY, MENU_FULL_W, 68, 8, bBg);
      canvas.drawRoundRect(MENU_CONTENT_X, banY, MENU_FULL_W, 68, 8, bBrd);
      drawMenuIcon(canvas, MICON_TRACK, 44, banY + 34, 20,
                   hudCol(COLOR_EMERALD_BRIGHT, ng), bBg);
      static const HudAaFont *const tTitleFonts[] = {&FONT_UI_LG, &FONT_UI_MD};
      const HudAaFont &ttf =
          hudPickFitFont(st.activeTrackName, 330, tTitleFonts, 2);
      hudDrawAaText(canvas, ttf, st.activeTrackName, 74, banY + 10,
                    hudCol(COLOR_WHITE, ng), bBg, 0);
      char trkSub[72];
      if (st.track.bestLapSec > 0.0f) {
        snprintf(trkSub, sizeof(trkSub),
                 isEs ? "%s · T%u · MEJOR %.2fs · %u EN COLA"
                      : "%s · S%u · BEST %.2fs · %u QUEUED",
                 drv.tag, (unsigned)stintDisplay, st.track.bestLapSec,
                 (unsigned)st.pendingSyncLaps);
      } else {
        snprintf(trkSub, sizeof(trkSub),
                 isEs ? "%s · T%u · %s · %u EN COLA"
                      : "%s · S%u · %s · %u QUEUED",
                 drv.tag, (unsigned)stintDisplay,
                 st.freeGateSeparated ? hudTr(STR_SEP_ST_FIN, lang)
                                      : hudTr(STR_SF_LOOP, lang),
                 (unsigned)st.pendingSyncLaps);
      }
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, trkSub, 334), trkSub, 74,
                    banY + 42, hudCol(COLOR_GRAY, ng), bBg, 0);
      drawGateBadge(424, banY + 17, 152, 34, fTag0, fBg0, fFg0);

      drawMenuTile(MENU_CONTENT_X, r1Y, MENU_HALF_W, 70, false,
                   COLOR_EMERALD_BRIGHT, COLOR_EMERALD_BG,
                   isEs ? "MAPA CIRCUITO" : "TRACK MAP",
                   isEs ? "VER Y SECTORES" : "VIEW & SECTORS",
                   COLOR_EMERALD_BRIGHT, ng, MICON_TRACK, COLOR_EMERALD_BRIGHT,
                   COLOR_EMERALD);
      drawMenuTile(MENU_RIGHT_X, r1Y, MENU_HALF_W, 70, false, COLOR_CYAN,
                   COLOR_CYAN_BG, isEs ? "CIRCUITOS" : "CIRCUITS",
                   isEs ? "ELEGIR / GUARD." : "SELECT / SAVED", COLOR_CYAN, ng,
                   MICON_FLAG, COLOR_CYAN, COLOR_CYAN);

      char drvVal[32];
      snprintf(drvVal, sizeof(drvVal), isEs ? "%s · T%u (%u)" : "%s · S%u (%u)",
               drv.tag, (unsigned)stintDisplay, (unsigned)st.pendingSyncLaps);
      drawMenuTile(MENU_CONTENT_X, r2Y, MENU_HALF_W, 70, false, COLOR_SKY,
                   COLOR_CYAN_BG, isEs ? "PILOTOS Y PIT" : "DRIVERS & PIT",
                   drvVal, COLOR_SKY, ng, MICON_DRIVERS, COLOR_SKY, COLOR_SKY);
      drawMenuTile(MENU_RIGHT_X, r2Y, MENU_HALF_W, 70, false, COLOR_AMBER,
                   COLOR_AMBER_BG, isEs ? "PUERTAS GPS" : "GPS GATES",
                   st.freeGateSeparated ? hudTr(STR_SEP_ST_FIN, lang)
                                        : hudTr(STR_SF_LOOP, lang),
                   COLOR_YELLOW, ng, MICON_GNSS, COLOR_AMBER, COLOR_AMBER);
    } else if (isRally) {
      const uint16_t bBg = hudCol(COLOR_AMBER_BG, ng);
      const uint16_t bBrd = hudCol(COLOR_AMBER, ng);
      canvas.fillRoundRect(MENU_CONTENT_X, banY, MENU_FULL_W, 68, 8, bBg);
      canvas.drawRoundRect(MENU_CONTENT_X, banY, MENU_FULL_W, 68, 8, bBrd);
      drawMenuIcon(canvas, MICON_FLAG, 44, banY + 34, 20,
                   hudCol(COLOR_AMBER, ng), bBg);
      const TrackGateSpec actStageSpec =
          TrackSessionManager::instance().getActiveTrack();
      const bool hasNamedStage = actStageSpec.isStage &&
                                 st.activeTrackName[0] &&
                                 strcmp(st.activeTrackName, "FREE TRACK") != 0;
      const char *rTitle =
          hasNamedStage
              ? st.activeTrackName
              : (st.activeRecceName[0]
                     ? st.activeRecceName
                     : (isEs ? "TRAMO RALLY LIBRE" : "FREE RALLY STAGE"));
      static const HudAaFont *const rTitleFonts[] = {&FONT_UI_LG, &FONT_UI_MD};
      hudDrawAaText(canvas, hudPickFitFont(rTitle, 330, rTitleFonts, 2), rTitle,
                    74, banY + 10, hudCol(COLOR_WHITE, ng), bBg, 0);

      const uint16_t liveRecceN = RecceEngine::instance().getNoteCount();
      char rSub[84];
      if (hasNamedStage || liveRecceN > 0) {
        if (liveRecceN > 0) {
          snprintf(rSub, sizeof(rSub), "%.2f KM · RECCE %uN (P%u)%s",
                   (double)cs.lengthKm, (unsigned)liveRecceN,
                   (unsigned)max((uint8_t)1, st.recce.passNum),
                   st.activeRecceReversed ? " REV" : "");
        } else {
          snprintf(rSub, sizeof(rSub),
                   isEs ? "%.2f KM · SIN RECCE VINCULADO"
                        : "%.2f KM · NO LINKED RECCE",
                   (double)cs.lengthKm);
        }
      } else if (hasSt0 && hasFn0 && !unifiedSf) {
        snprintf(rSub, sizeof(rSub), "%s %.4f,%.4f · %s %.4f,%.4f",
                 isEs ? "SAL" : "ST", st.customLat[0], st.customLon[0],
                 isEs ? "MET" : "FN", st.customFinLat[0], st.customFinLon[0]);
      } else if (hasSt0) {
        snprintf(rSub, sizeof(rSub), "%s %.4f,%.4f · %.2f KM",
                 unifiedSf ? "S/F" : (isEs ? "SAL" : "START"), st.customLat[0],
                 st.customLon[0], cs.lengthKm);
      } else if (st.bestTimeSec[0] > 0.0f) {
        snprintf(rSub, sizeof(rSub),
                 isEs ? "%.2f KM · MEJOR %.2fs · %s"
                      : "%.2f KM · BEST %.2fs · %s",
                 cs.lengthKm, st.bestTimeSec[0],
                 st.freeGateSeparated ? hudTr(STR_SEP_ST_FIN, lang)
                                      : hudTr(STR_SF_LOOP, lang));
      } else {
        snprintf(rSub, sizeof(rSub),
                 isEs ? "BALIZA LIBRE · %.2f KM · %s"
                      : "FREE FLAGS · %.2f KM · %s",
                 cs.lengthKm,
                 st.freeGateSeparated ? hudTr(STR_SEP_ST_FIN, lang)
                                      : hudTr(STR_SF_LOOP, lang));
      }
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, rSub, 334), rSub, 74,
                    banY + 42,
                    hudCol(liveRecceN > 0 ? COLOR_PURPLE : COLOR_GRAY, ng), bBg,
                    0);
      drawGateBadge(424, banY + 17, 152, 34, fTag0, fBg0, fFg0);

      char stgTileSub[32];
      snprintf(stgTileSub, sizeof(stgTileSub),
               isEs ? "%u TRAMOS · %u RECCE" : "%u STAGES · %u RECCE",
               (unsigned)TrackSessionManager::instance().filteredStageCount(),
               (unsigned)RecceEngine::instance().savedCount());
      drawMenuTile(MENU_CONTENT_X, r1Y, MENU_HALF_W, 70, false, COLOR_PURPLE,
                   COLOR_PURPLE_BG, isEs ? "TRAMOS Y RECCE" : "STAGES & RECCE",
                   stgTileSub, COLOR_PURPLE, ng, MICON_FLAG, COLOR_PURPLE,
                   COLOR_PURPLE);
      drawMenuTile(MENU_RIGHT_X, r1Y, MENU_HALF_W, 70, false, COLOR_AMBER,
                   COLOR_AMBER_BG, isEs ? "PUERTAS GPS" : "GPS GATES",
                   st.freeGateSeparated ? hudTr(STR_SEP_ST_FIN, lang)
                                        : hudTr(STR_SF_LOOP, lang),
                   COLOR_YELLOW, ng, MICON_GNSS, COLOR_AMBER, COLOR_AMBER);

      const float cdSec =
          (float)constrain((int)g_granularCfg.codriverLookaheadTenths, 15, 45) *
          0.1f;
      const char *cdTag =
          (st.codriverTiming == 0)
              ? (isEs ? "TEMP." : "EARLY")
              : ((st.codriverTiming >= 2) ? (isEs ? "TARDE" : "LATE") : "NORM");
      char cdVal[24];
      snprintf(cdVal, sizeof(cdVal), "%.1fs (%s)", (double)cdSec, cdTag);
      drawMenuTile(MENU_CONTENT_X, r2Y, MENU_HALF_W, 70, false, COLOR_CYAN,
                   COLOR_CYAN_BG, isEs ? "COPILOTO" : "CO-DRIVER", cdVal,
                   COLOR_CYAN, ng, MICON_AUDIO, COLOR_CYAN, COLOR_CYAN);
      drawMenuTile(MENU_RIGHT_X, r2Y, MENU_HALF_W, 70, false,
                   COLOR_EMERALD_BRIGHT,
                   st.rallyFlyingStart ? COLOR_EMERALD_BG : COLOR_PANEL,
                   isEs ? "SALIDA LANZADA" : "FLYING START",
                   st.rallyFlyingStart ? "ON" : "OFF",
                   st.rallyFlyingStart ? COLOR_EMERALD_BRIGHT : COLOR_GRAY, ng,
                   MICON_BOLT,
                   st.rallyFlyingStart ? COLOR_EMERALD_BRIGHT : COLOR_GRAY,
                   st.rallyFlyingStart ? COLOR_EMERALD : COLOR_BORDER);
    } else if (isHillClimb) {
      const uint16_t bBg = hudCol(COLOR_CYAN_BG, ng);
      const uint16_t bBrd = hudCol(COLOR_EMERALD_BRIGHT, ng);
      canvas.fillRoundRect(MENU_CONTENT_X, banY, MENU_FULL_W, 68, 8, bBg);
      canvas.drawRoundRect(MENU_CONTENT_X, banY, MENU_FULL_W, 68, 8, bBrd);
      drawMenuIcon(canvas, MICON_GAUGE, 44, banY + 34, 20,
                   hudCol(COLOR_EMERALD_BRIGHT, ng), bBg);
      const TrackGateSpec actStageSpec =
          TrackSessionManager::instance().getActiveTrack();
      const bool hasNamedStage = actStageSpec.isStage &&
                                 st.activeTrackName[0] &&
                                 strcmp(st.activeTrackName, "FREE TRACK") != 0;
      const char *hcTitle =
          hasNamedStage ? st.activeTrackName
                        : (isEs ? "SUBIDA LIBRE (CRONO)" : "FREE HILL CLIMB");
      static const HudAaFont *const hcTitleFonts[] = {&FONT_UI_LG, &FONT_UI_MD};
      hudDrawAaText(canvas, hudPickFitFont(hcTitle, 330, hcTitleFonts, 2),
                    hcTitle, 74, banY + 10, hudCol(COLOR_WHITE, ng), bBg, 0);

      char hcSub[84];
      const float altShow =
          st.unitsImperial ? (st.gpsAltM * 3.28084f) : st.gpsAltM;
      const char *altUnit = st.unitsImperial ? "ft" : "m";
      if (st.bestTimeSec[0] > 0.0f) {
        snprintf(hcSub, sizeof(hcSub),
                 isEs ? "%.2f KM · SIN NOTAS · MEJ %.2fs · ALT %.0f%s"
                      : "%.2f KM · NO NOTES · BEST %.2fs · ALT %.0f%s",
                 (double)cs.lengthKm, (double)st.bestTimeSec[0],
                 (double)altShow, altUnit);
      } else {
        snprintf(hcSub, sizeof(hcSub),
                 isEs ? "%.2f KM · SIN NOTAS · ALT %.0f%s · %s"
                      : "%.2f KM · NO NOTES · ALT %.0f%s · %s",
                 (double)cs.lengthKm, (double)altShow, altUnit,
                 st.freeGateSeparated ? hudTr(STR_SEP_ST_FIN, lang)
                                      : hudTr(STR_SF_LOOP, lang));
      }
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, hcSub, 334), hcSub, 74,
                    banY + 42, hudCol(COLOR_CYAN, ng), bBg, 0);
      drawGateBadge(424, banY + 17, 152, 34, fTag0, fBg0, fFg0);

      char hcStgSub[32];
      snprintf(hcStgSub, sizeof(hcStgSub),
               isEs ? "%u TRAMOS ABIERTOS" : "%u OPEN STAGES",
               (unsigned)TrackSessionManager::instance().filteredStageCount());
      drawMenuTile(MENU_CONTENT_X, r1Y, MENU_HALF_W, 70, false, COLOR_CYAN,
                   COLOR_CYAN_BG, isEs ? "TRAMOS SUBIDA" : "OPEN STAGES",
                   hcStgSub, COLOR_CYAN, ng, MICON_FLAG, COLOR_CYAN,
                   COLOR_CYAN);
      drawMenuTile(MENU_RIGHT_X, r1Y, MENU_HALF_W, 70, false, COLOR_AMBER,
                   COLOR_AMBER_BG, isEs ? "PUERTAS GPS" : "GPS GATES",
                   st.freeGateSeparated ? hudTr(STR_SEP_ST_FIN, lang)
                                        : hudTr(STR_SF_LOOP, lang),
                   COLOR_YELLOW, ng, MICON_GNSS, COLOR_AMBER, COLOR_AMBER);
      drawMenuTile(MENU_CONTENT_X, r2Y, MENU_HALF_W, 70, false,
                   COLOR_EMERALD_BRIGHT, COLOR_EMERALD_BG,
                   isEs ? "MAPA Y PERFIL" : "STAGE MAP",
                   isEs ? "TRAZADO Y ALTIMETRÍA" : "MAP & ELEVATION",
                   COLOR_EMERALD_BRIGHT, ng, MICON_TRACK, COLOR_EMERALD_BRIGHT,
                   COLOR_EMERALD);
      drawMenuTile(MENU_RIGHT_X, r2Y, MENU_HALF_W, 70, false,
                   COLOR_EMERALD_BRIGHT,
                   st.rallyFlyingStart ? COLOR_EMERALD_BG : COLOR_PANEL,
                   isEs ? "SALIDA LANZADA" : "FLYING START",
                   st.rallyFlyingStart ? "ON" : "OFF",
                   st.rallyFlyingStart ? COLOR_EMERALD_BRIGHT : COLOR_GRAY, ng,
                   MICON_BOLT,
                   st.rallyFlyingStart ? COLOR_EMERALD_BRIGHT : COLOR_GRAY,
                   st.rallyFlyingStart ? COLOR_EMERALD : COLOR_BORDER);
    } else if (isDrag) {
      for (int i = 1; i < STAGE_COUNT; i++) {
        const int bx = (i == 1) ? MENU_CONTENT_X : MENU_RIGHT_X;
        const bool sel = (st.stageIdx == i);
        const uint16_t cBg = hudCol(sel ? COLOR_EMERALD_BG : COLOR_PANEL, ng);
        const uint16_t dc = hudCol(sel ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, ng);
        const uint16_t brd =
            hudCol(sel ? COLOR_EMERALD_BRIGHT : COLOR_BORDER, ng);
        canvas.fillRoundRect(bx, banY, MENU_HALF_W, 84, 9, cBg);
        canvas.drawRoundRect(bx, banY, MENU_HALF_W, 84, 9, brd);
        if (sel) {
          canvas.drawRoundRect(bx + 1, banY + 1, MENU_HALF_W - 2, 82, 8, brd);
        }
        drawMenuIcon(canvas, MICON_DRAG, bx + 35, banY + 42, 22, dc, cBg);
        static const HudAaFont *const nFonts[] = {&FONT_UI_LG, &FONT_UI_MD};
        const HudAaFont &nf = hudPickFitFont(STAGES[i].name, 204, nFonts, 2);
        hudDrawAaText(canvas, nf, STAGES[i].name, bx + 66, banY + 14,
                      hudCol(COLOR_WHITE, ng), cBg, 0);
        char meta[48];
        if (st.bestTimeSec[i] > 0.0f) {
          snprintf(meta, sizeof(meta),
                   isEs ? "%.2f KM · MEJOR %.2fs" : "%.2f KM · BEST %.2fs",
                   STAGES[i].lengthKm, st.bestTimeSec[i]);
        } else {
          snprintf(meta, sizeof(meta), "%.2f KM · REF %.1fs",
                   STAGES[i].lengthKm, STAGES[i].targetSec);
        }
        hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, meta, 204), meta,
                      bx + 66, banY + 50,
                      hudCol(sel ? COLOR_EMERALD : COLOR_GRAY, ng), cBg, 0);
      }

      const int dTileY = baseY + 142;
      drawMenuTile(MENU_CONTENT_X, dTileY, MENU_HALF_W, 72, false, COLOR_AMBER,
                   COLOR_AMBER_BG, isEs ? "ÁRBOL DRAG" : "DRAG TREE",
                   st.drag.treeType == TREE_PRO ? "PRO 0.400s"
                                                : "SPORTSMAN 0.500s",
                   COLOR_YELLOW, ng, MICON_BOLT, COLOR_AMBER, COLOR_AMBER);
      drawMenuTile(
          MENU_RIGHT_X, dTileY, MENU_HALF_W, 72, false, COLOR_CYAN,
          st.drag.rollout1FtOn ? COLOR_CYAN_BG : COLOR_PANEL, "1FT ROLLOUT",
          st.drag.rollout1FtOn ? "ON (NHRA)"
                               : (isEs ? "OFF (0 PIES)" : "OFF (0-FT)"),
          st.drag.rollout1FtOn ? COLOR_CYAN : COLOR_GRAY, ng, MICON_DRAG,
          st.drag.rollout1FtOn ? COLOR_CYAN : COLOR_GRAY,
          st.drag.rollout1FtOn ? COLOR_CYAN : COLOR_BORDER);

      const int dInfoY = baseY + 220;
      const uint16_t dBg = hudCol(COLOR_PANEL, ng);
      canvas.fillRoundRect(MENU_CONTENT_X, dInfoY, MENU_FULL_W, 48, 8, dBg);
      canvas.drawRoundRect(MENU_CONTENT_X, dInfoY, MENU_FULL_W, 48, 8,
                           hudCol(COLOR_BORDER, ng));
      const char *dNote =
          isEs ? "ODÓMETRO + GNSS 25Hz · 0-100 / 100-200 / 60FT · SALIDA AUTO"
               : "ODOMETER + 25Hz GNSS · 0-100 / 100-200 / 60FT · AUTO LAUNCH";
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, dNote, 558), dNote, 299,
                    dInfoY + 18, hudCol(COLOR_CYAN, ng), dBg, 1);
    } else {
      const uint16_t dBg = hudCol(COLOR_CYAN_BG, ng);
      canvas.fillRoundRect(MENU_CONTENT_X, banY, MENU_FULL_W, 112, 8, dBg);
      canvas.drawRoundRect(MENU_CONTENT_X, banY, MENU_FULL_W, 112, 8,
                           hudCol(COLOR_SKY, ng));
      drawMenuIcon(canvas, MICON_RPM, 48, banY + 56, 26, hudCol(COLOR_SKY, ng),
                   dBg);
      const char *dashTitle = isEs ? "CUADRO LIBRE" : "FREE DASHBOARD";
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_XL, dashTitle, 340),
                    dashTitle, 86, banY + 20, hudCol(COLOR_WHITE, ng), dBg, 0);
      const char *dashSub =
          isEs ? "OBD + GNSS + IMU EN VIVO · SIN CRONO NI PUERTAS"
               : "LIVE OBD + GNSS + IMU · NO TIMERS OR GATES";
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, dashSub, 344), dashSub,
                    86, banY + 68, hudCol(COLOR_GRAY, ng), dBg, 0);
      drawGateBadge(440, banY + 39, 134, 34, hudTr(STR_DASHBOARD_TAG, lang),
                    COLOR_EMERALD_FILL, COLOR_WHITE);

      char drvVal[32];
      snprintf(drvVal, sizeof(drvVal), "%s · S%u", drv.tag,
               (unsigned)stintDisplay);
      drawMenuTile(MENU_CONTENT_X, r2Y - 22, MENU_HALF_W, 74, false, COLOR_CYAN,
                   COLOR_CYAN_BG, isEs ? "PILOTOS Y PIT" : "DRIVERS & PIT",
                   drvVal, COLOR_CYAN, ng, MICON_DRIVERS, COLOR_CYAN,
                   COLOR_CYAN);
      drawMenuTile(MENU_RIGHT_X, r2Y - 22, MENU_HALF_W, 74, false, COLOR_SKY,
                   COLOR_PANEL, isEs ? "AJUSTES PANT." : "HUD SETTINGS",
                   isEs ? "RELOJES Y TEMA" : "GAUGES & THEME", COLOR_SKY, ng,
                   MICON_SLIDERS, COLOR_SKY, COLOR_BORDER);
    }

    // Live GNSS / Gate Status Strip (baseY+276..+302)
    {
      char guideInfo[88];
      uint16_t guideCol = COLOR_GRAY;
      if (isDrag) {
        if (st.gpsFixOk || st.demoSimOn) {
          snprintf(guideInfo, sizeof(guideInfo),
                   isEs ? "GNSS 3D LISTO (%uSV) · ARMA ÁRBOL PARA SALIR"
                        : "GNSS 3D READY (%uSV) · STAGE TREE WHEN READY",
                   (unsigned)st.sats);
          guideCol = COLOR_EMERALD;
        } else {
          snprintf(guideInfo, sizeof(guideInfo),
                   isEs ? "SIN FIJO GNSS (%uSV) · ESPERA FUERA O USA SIM"
                        : "NO GNSS FIX (%uSV) · WAIT OUTSIDE OR USE SIM",
                   (unsigned)st.sats);
          guideCol = COLOR_AMBER;
        }
      } else if (isDash) {
        snprintf(guideInfo, sizeof(guideInfo), "GNSS %uSV · %s · %s",
                 (unsigned)st.sats,
                 hudTr(st.dataSource == SRC_OBD_GPS ? STR_VAL_OBD_GPS
                                                    : STR_VAL_GPS_ONLY,
                       lang),
                 st.evMode ? "EV" : "ICE");
        guideCol = st.gpsFixOk ? COLOR_SKY : COLOR_GRAY;
      } else if (hasSt0 && (st.gpsFixOk || st.demoSimOn)) {
        const float dStM = hudGpsDistMeters(st.gpsLat, st.gpsLon,
                                            st.customLat[0], st.customLon[0]);
        if (dStM <= 25.0f) {
          snprintf(guideInfo, sizeof(guideInfo),
                   isEs ? "EN LÍNEA DE SALIDA (%.0fm) · ¡LISTO PARA SALIR!"
                        : "AT START LINE (%.0fm) · READY TO LAUNCH!",
                   dStM);
          guideCol = COLOR_EMERALD;
        } else {
          snprintf(guideInfo, sizeof(guideInfo),
                   isEs ? "VOLVER A SALIDA: A %.0fm · ACTUALMENTE %uSV"
                        : "GO BACK TO START: %.0fm AWAY · CURRENTLY %uSV",
                   dStM, (unsigned)st.sats);
          guideCol = COLOR_AMBER;
        }
      } else if (hasSt0) {
        snprintf(guideInfo, sizeof(guideInfo),
                 isEs ? "SALIDA GUARDADA · ESPERANDO FIJO GPS (%uSV)"
                      : "START SAVED · WAIT FOR GPS FIX (%uSV)",
                 (unsigned)st.sats);
        guideCol = COLOR_AMBER;
      } else if (st.gpsFixOk) {
        snprintf(guideInfo, sizeof(guideInfo),
                 isEs ? "GNSS 3D LISTO (%uSV) · FIJA SALIDA O META ABAJO"
                      : "GNSS 3D READY (%uSV) · LOCK START / S/F BELOW",
                 (unsigned)st.sats);
        guideCol = COLOR_CYAN;
      } else {
        snprintf(guideInfo, sizeof(guideInfo),
                 isEs ? "SIN FIJO GNSS (%uSV) · SAL FUERA O ACTIVA SIM"
                      : "NO GNSS FIX (%uSV) · WAIT OUTSIDE OR ENABLE SIM",
                 (unsigned)st.sats);
      }
      const int gY = baseY + 276;
      const uint16_t sBg = hudCol(COLOR_PANEL, ng);
      canvas.fillRoundRect(MENU_CONTENT_X, gY, MENU_FULL_W, 26, 6, sBg);
      canvas.drawRoundRect(MENU_CONTENT_X, gY, MENU_FULL_W, 26, 6,
                           hudCol(COLOR_BORDER, ng));
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, guideInfo, 558),
                    guideInfo, 299, gY + 6, hudCol(guideCol, ng), sBg, 1);
    }

    // Bottom Launch / Gate Action Bar (baseY+308..+344)
    const int actY = baseY + 308;
    if (isDash) {
      const char *bLbl = hudTr(STR_OPEN_HUD, lang);
      const uint16_t bCol = hudCol(COLOR_SKY, ng);
      canvas.fillRoundRect(MENU_CONTENT_X, actY, MENU_FULL_W, 36, 8, bCol);
      static const HudAaFont *const bfList[] = {&FONT_UI_LG, &FONT_UI_MD};
      const HudAaFont &bf = hudPickFitFont(bLbl, 540, bfList, 2);
      hudDrawAaText(canvas, bf, bLbl, 299, actY + (36 - (int)bf.capHeight) / 2,
                    COLOR_BG, bCol, 1);
    } else if (isDrag) {
      const char *lbls[3] = {hudTr(STR_STAGE_TREE, lang),
                             hudTr(STR_DRAG_VIEW, lang),
                             isEs ? "PILOTOS / PIT" : "DRIVERS / PIT"};
      const uint16_t bCols[3] = {hudCol(COLOR_EMERALD, ng),
                                 hudCol(COLOR_CYAN, ng), hudCol(COLOR_SKY, ng)};
      const int xs[3] = {10, 204, 399};
      const int ws[3] = {186, 187, 189};
      for (int b = 0; b < 3; b++) {
        canvas.fillRoundRect(xs[b], actY, ws[b], 36, 8, bCols[b]);
        static const HudAaFont *const bfList[] = {&FONT_UI_MD, &FONT_UI_SUB,
                                                  &FONT_UI_SM};
        const HudAaFont &bf = hudPickFitFont(lbls[b], ws[b] - 12, bfList, 3);
        hudDrawAaText(canvas, bf, lbls[b], xs[b] + ws[b] / 2,
                      actY + (36 - (int)bf.capHeight) / 2, COLOR_BG, bCols[b],
                      1);
      }
    } else {
      const char *b0 =
          hudTr(isTrack ? STR_F1_5_LIGHTS : STR_WRC_5S_START, lang);
      const uint16_t c0 = hudCol(isTrack ? COLOR_RED : COLOR_AMBER, ng);
      const char *b1 =
          unifiedSf ? hudTr(hasSt0 ? STR_CLR_SF : STR_LOCK_SF, lang)
                    : hudTr(hasSt0 ? STR_CLR_START : STR_SET_START, lang);
      const uint16_t c1 = hudCol(hasSt0 ? COLOR_AMBER : COLOR_EMERALD, ng);
      const char *b2 = hudTr(
          hasFn0 ? STR_CLR_FIN : (unifiedSf ? STR_SEP_FIN : STR_SET_FIN), lang);
      const uint16_t c2 = hudCol(hasFn0 ? COLOR_AMBER : COLOR_CYAN, ng);
      const char *lbls[3] = {b0, b1, b2};
      const uint16_t bCols[3] = {c0, c1, c2};
      const int xs[3] = {10, 204, 399};
      const int ws[3] = {186, 187, 189};
      for (int b = 0; b < 3; b++) {
        canvas.fillRoundRect(xs[b], actY, ws[b], 36, 8, bCols[b]);
        static const HudAaFont *const bfList[] = {&FONT_UI_MD, &FONT_UI_SUB,
                                                  &FONT_UI_SM};
        const HudAaFont &bf = hudPickFitFont(lbls[b], ws[b] - 12, bfList, 3);
        hudDrawAaText(canvas, bf, lbls[b], xs[b] + ws[b] / 2,
                      actY + (36 - (int)bf.capHeight) / 2, COLOR_BG, bCols[b],
                      1);
      }
    }
  };

  const uint8_t eIdx = min((uint8_t)(EV_PRESET_COUNT - 1), st.evPresetIdx);
  const EvVehiclePreset &ep = EV_VEHICLE_PRESETS[eIdx];
  const bool evCustom =
      (st.evMaxDriveKw != ep.maxDriveKw || st.evMaxRegenKw != ep.maxRegenKw ||
       st.evMassKg != ep.massKg ||
       fabsf(st.evMaxRegenG - ep.maxRegenG) > 0.015f);
  const StageDef curStDef = hudResolveStage(st);
  const bool hasObd = hudHasObdData(st);

  auto drawMenuItem = [&](MenuTab tab, int idx, int bx, int by, int bw,
                          int bh) {
    const bool foc = (st.menuFocusIdx == idx);
    const char *dis = hudSettingDisabledReason(st, tab, idx);

    if (tab == TAB_STAGES) {
      switch (idx) {
      case DRV_IDX_STINT: {
        const char *stintVal = (st.track.stint == STINT_COOL)
                                   ? (isEs ? "TANDA FRÍA" : "COOL LAP")
                                   : (isEs ? "TANDA RÁP." : "HOT LAP");
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_EMERALD_BG,
                     isEs ? "MODO TANDA" : "TRACK STINT", stintVal,
                     COLOR_EMERALD_BRIGHT, ng, MICON_FLAG, COLOR_EMERALD_BRIGHT,
                     COLOR_EMERALD_BRIGHT, dis != nullptr, dis);
        break;
      }
      case DRV_IDX_TRACK_LIMITS: {
        const TrackLimitStrictness tl = st.trackLimitStrictness;
        const char *tlVal =
            (tl == TRK_LIM_STRICT)
                ? (isEs ? "ESTRICTO (+0m)" : "STRICT (+0.0m)")
                : ((tl == TRK_LIM_RELAXED)
                       ? (isEs ? "AMPLIO (+3.5m)" : "RELAXED (+3.5m)")
                       : ((tl == TRK_LIM_OFF)
                              ? (isEs ? "DESACTIVADO" : "OFF (NO PEN.)")
                              : (isEs ? "NORMAL (+1.5m)" : "NORMAL (+1.5m)")));
        const uint16_t tlBg =
            (tl == TRK_LIM_STRICT)
                ? COLOR_RED_BG
                : ((tl == TRK_LIM_RELAXED)
                       ? COLOR_EMERALD_BG
                       : ((tl == TRK_LIM_OFF) ? COLOR_AMBER_BG
                                              : COLOR_CYAN_BG));
        const uint16_t tlCol =
            (tl == TRK_LIM_STRICT)
                ? COLOR_RED
                : ((tl == TRK_LIM_RELAXED)
                       ? COLOR_EMERALD_BRIGHT
                       : ((tl == TRK_LIM_OFF) ? COLOR_AMBER : COLOR_CYAN));
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, tlBg,
                     isEs ? "LÍMITES PISTA" : "TRACK LIMITS", tlVal, tlCol, ng,
                     MICON_GAUGE, tlCol, tlCol, dis != nullptr, dis);
        break;
      }
      case DRV_IDX_PIT_LANE: {
        const bool pitOn = st.pitLaneDetectOn;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     pitOn ? COLOR_CYAN_BG : COLOR_AMBER_BG,
                     isEs ? "DETECCIÓN BOXES" : "PIT LANE",
                     pitOn ? (isEs ? "ACTIVO (IN/OUT)" : "ACTIVE (IN/OUT)")
                           : (isEs ? "DESACTIVADO" : "OFF (DISABLED)"),
                     pitOn ? COLOR_CYAN : COLOR_AMBER, ng, MICON_TRACK,
                     pitOn ? COLOR_CYAN : COLOR_AMBER, COLOR_CYAN,
                     dis != nullptr, dis);
        break;
      }
      case DRV_IDX_PIT_SPEED: {
        char pitSpdVal[28];
        if (g_granularCfg.pitSpeedOverrideKph == 0) {
          snprintf(pitSpdVal, sizeof(pitSpdVal), "TRACK DB (%d %s)",
                   (int)lroundf(fmtSpeed((float)st.track.pitSpeedLimitKph,
                                         st.unitsImperial)),
                   speedUnitStr(st.unitsImperial));
        } else {
          snprintf(
              pitSpdVal, sizeof(pitSpdVal), "%d %s",
              (int)lroundf(fmtSpeed((float)g_granularCfg.pitSpeedOverrideKph,
                                    st.unitsImperial)),
              speedUnitStr(st.unitsImperial));
        }
        const bool pitCustom = (g_granularCfg.pitSpeedOverrideKph > 0);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     pitCustom ? COLOR_AMBER_BG : COLOR_CYAN_BG,
                     isEs ? "VEL. LÍMITE BOXES" : "PIT SPEED LIMIT", pitSpdVal,
                     pitCustom ? COLOR_AMBER : COLOR_CYAN, ng, MICON_TRACK,
                     pitCustom ? COLOR_AMBER : COLOR_CYAN, COLOR_CYAN);
        break;
      }
      case DRV_IDX_FRIENDS:
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     st.friendsModeLocked ? COLOR_AMBER_BG : COLOR_CYAN_BG,
                     isEs ? "CARRERA AMIGOS" : "FRIENDS MODE",
                     st.friendsModeLocked ? (isEs ? "BLOQUEADO" : "LOCKED")
                                          : (isEs ? "DESBLOQ." : "UNLOCKED"),
                     st.friendsModeLocked ? COLOR_AMBER : COLOR_CYAN, ng,
                     MICON_DRIVERS,
                     st.friendsModeLocked ? COLOR_AMBER : COLOR_CYAN,
                     COLOR_CYAN);
        break;
      case DRV_IDX_AUTO_POPUPS: {
        const bool apOn = g_granularCfg.autoPopupsOn;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     apOn ? COLOR_EMERALD_BG : COLOR_AMBER_BG,
                     isEs ? "AUTO-POPUPS BOX" : "AUTO-POPUPS",
                     apOn ? (isEs ? "ON (BOX/RELEVO)" : "ON (PIT/TILT)")
                          : "OFF",
                     apOn ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, ng,
                     MICON_DRIVERS, apOn ? COLOR_EMERALD_BRIGHT : COLOR_AMBER,
                     COLOR_EMERALD);
        break;
      }
      case DRV_IDX_CODRIVER_LEAD: {
        const uint8_t cdT = constrain(g_granularCfg.codriverLookaheadTenths,
                                      (uint8_t)15, (uint8_t)45);
        char cdTxt[20];
        snprintf(cdTxt, sizeof(cdTxt), "%.1f s", (double)cdT * 0.1);
        const uint8_t cdPct =
            (uint8_t)constrain(((int)cdT - 15) * 100 / 30, 0, 100);
        drawSetupSliderRow(by, foc,
                           isEs ? "ANTICIP. COPILOTO" : "CO-DRIVER LEAD", cdTxt,
                           cdPct, COLOR_CYAN, COLOR_CYAN_BG, MICON_AUDIO);
        break;
      }
      case DRV_IDX_RECCE_SENS: {
        const uint8_t rSens = min((uint8_t)2, g_granularCfg.recceCornerSens);
        const char *rSensLbl = (rSens == 0)
                                   ? (isEs ? "BAJA" : "LOW")
                                   : ((rSens == 2) ? (isEs ? "ALTA" : "HIGH")
                                                   : (isEs ? "MEDIA" : "MED"));
        const uint16_t rSensCol =
            (rSens == 1) ? COLOR_EMERALD_BRIGHT
                         : ((rSens == 2) ? COLOR_AMBER : COLOR_CYAN);
        const uint16_t rSensBg =
            (rSens == 1) ? COLOR_EMERALD_BG
                         : ((rSens == 2) ? COLOR_AMBER_BG : COLOR_CYAN_BG);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, rSensBg,
                     isEs ? "SENS. CURVAS RECCE" : "RECCE CORNER SENS",
                     rSensLbl, rSensCol, ng, MICON_FLAG, rSensCol, rSensCol);
        break;
      }
      case DRV_IDX_FLYING_START:
        drawMenuTile(
            bx, by, bw, bh, foc, COLOR_WHITE,
            st.rallyFlyingStart ? COLOR_EMERALD_BG : COLOR_PANEL,
            isEs ? "SALIDA LANZADA" : "FLYING START",
            st.rallyFlyingStart ? "ON" : "OFF",
            st.rallyFlyingStart ? COLOR_EMERALD_BRIGHT : COLOR_GRAY, ng,
            MICON_BOLT, st.rallyFlyingStart ? COLOR_EMERALD_BRIGHT : COLOR_GRAY,
            st.rallyFlyingStart ? COLOR_EMERALD : COLOR_BORDER);
        break;
      case DRV_IDX_DRAG_TREE:
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_AMBER_BG,
                     isEs ? "ÁRBOL DRAG" : "DRAG TREE",
                     st.drag.treeType == TREE_PRO ? "PRO 0.400s"
                                                  : "SPORTSMAN 0.500s",
                     COLOR_YELLOW, ng, MICON_BOLT, COLOR_AMBER, COLOR_AMBER);
        break;
      case DRV_IDX_DRAG_ROLLOUT:
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     st.drag.rollout1FtOn ? COLOR_CYAN_BG : COLOR_PANEL,
                     "1FT ROLLOUT",
                     st.drag.rollout1FtOn
                         ? "ON (NHRA)"
                         : (isEs ? "OFF (0 PIES)" : "OFF (0-FT)"),
                     st.drag.rollout1FtOn ? COLOR_CYAN : COLOR_GRAY, ng,
                     MICON_DRAG, st.drag.rollout1FtOn ? COLOR_CYAN : COLOR_GRAY,
                     st.drag.rollout1FtOn ? COLOR_CYAN : COLOR_BORDER);
        break;
      case DRV_IDX_DRAG_LAUNCH_G: {
        char dlTxt[20];
        snprintf(dlTxt, sizeof(dlTxt), "%.2f G",
                 (double)g_granularCfg.dragLaunchGHund * 0.01);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     isEs ? "SENS. SALIDA DRAG" : "DRAG LAUNCH G", dlTxt,
                     COLOR_CYAN, ng, MICON_DRAG, COLOR_CYAN, COLOR_CYAN);
        break;
      }
      case DRV_IDX_DRAG_AUTO_ARM: {
        const bool dArm = g_granularCfg.dragAutoArmOn;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     dArm ? COLOR_EMERALD_BG : COLOR_AMBER_BG,
                     isEs ? "AUTO-ARME DRAG" : "DRAG AUTO-ARM",
                     dArm ? "ON" : "OFF",
                     dArm ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, ng, MICON_DRAG,
                     dArm ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, COLOR_EMERALD);
        break;
      }
      default:
        break;
      }
    } else if (tab == TAB_VEHICLE) {
      switch (idx) {
      case VEH_IDX_DATA_SRC: {
        const bool effObdSrc = hasObd && (st.dataSource == SRC_OBD_GPS);
        drawMenuTile(
            bx, by, bw, bh, foc, COLOR_WHITE,
            effObdSrc ? COLOR_EMERALD_BG : COLOR_CYAN_BG,
            isEs ? "ORIGEN DATOS" : "DATA SOURCE",
            hudTr(effObdSrc ? STR_VAL_OBD_GPS : STR_VAL_GPS_ONLY, lang),
            effObdSrc ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, ng,
            effObdSrc ? MICON_BLE : MICON_GNSS,
            effObdSrc ? COLOR_EMERALD_BRIGHT : COLOR_CYAN,
            effObdSrc ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, dis != nullptr, dis);
        break;
      }
      case VEH_IDX_MODE: {
        const bool effEvCan =
            st.evMode && hasObd && (st.evTelemetrySource == EV_SRC_OBD_HV_CAN);
        const char *modeVal =
            st.evMode ? (effEvCan ? "EV HV CAN" : "EV UNIV IMU")
                      : (isEs ? "MOTOR ICE" : "ICE ENGINE");
        const uint16_t modeBg = st.evMode ? COLOR_EMERALD_BG : COLOR_CYAN_BG;
        const uint16_t modeCol =
            st.evMode ? COLOR_EMERALD_BRIGHT : COLOR_CYAN;
        const char *modeLimBadge =
            (!hasObd) ? (isEs ? "OBD >" : "NO OBD >") : nullptr;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, modeBg,
                     isEs ? "MODO MOTOR" : "POWERTRAIN", modeVal, modeCol, ng,
                     st.evMode ? MICON_BOLT : MICON_RPM, modeCol, modeCol,
                     false, modeLimBadge);
        break;
      }
      case VEH_IDX_DRV_KW_RPM:
        if (st.evMode) {
          char drvTxt[20];
          snprintf(drvTxt, sizeof(drvTxt), "%u kW", (unsigned)st.evMaxDriveKw);
          const uint8_t drvPct = (uint8_t)constrain(
              ((int)st.evMaxDriveKw - 50) * 100 / 750, 0, 100);
          drawSetupSliderRow(by, foc, isEs ? "POTENCIA MÁX EV" : "EV MAX DRIVE",
                             drvTxt, drvPct, COLOR_EMERALD_BRIGHT,
                             COLOR_EMERALD_BG, MICON_BOLT, dis);
        } else {
          char rpmTxt[20];
          snprintf(rpmTxt, sizeof(rpmTxt), "%u RPM", (unsigned)st.redlineRpm);
          const uint8_t rpmPct = (uint8_t)constrain(
              ((int)st.redlineRpm - 4500) * 100 / 6500, 0, 100);
          drawSetupSliderRow(by, foc, isEs ? "CORTE RPM" : "REDLINE RPM",
                             rpmTxt, rpmPct, COLOR_AMBER, COLOR_AMBER_BG,
                             MICON_RPM, dis);
        }
        break;
      case VEH_IDX_REG_KW_SHF:
        if (st.evMode) {
          char regTxt[20];
          snprintf(regTxt, sizeof(regTxt), "%u kW", (unsigned)st.evMaxRegenKw);
          const uint8_t regPct = (uint8_t)constrain(
              ((int)st.evMaxRegenKw - 20) * 100 / 280, 0, 100);
          drawSetupSliderRow(by, foc, isEs ? "REGEN MÁX EV" : "EV MAX REGEN",
                             regTxt, regPct, COLOR_CYAN, COLOR_CYAN_BG,
                             MICON_BOLT, dis);
        } else {
          char shfTxt[24];
          snprintf(shfTxt, sizeof(shfTxt), "%u%% (%u)",
                   (unsigned)st.shiftStartPct, (unsigned)st.shiftStartRpm);
          const uint8_t shfPct = (uint8_t)constrain(
              ((int)st.shiftStartPct - 70) * 100 / 24, 0, 100);
          drawSetupSliderRow(by, foc, isEs ? "INICIO CAMBIO" : "SHIFT START",
                             shfTxt, shfPct, COLOR_CYAN, COLOR_CYAN_BG,
                             MICON_LEDS, dis);
        }
        break;
      case VEH_IDX_SHIFT_LIGHTS: {
        const bool on = st.shiftLightsOn;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     on ? COLOR_EMERALD_BG : COLOR_AMBER_BG,
                     isEs ? "LEDS CAMBIO" : "SHIFT LIGHTS",
                     on ? (isEs ? "ON (ESTROBO)" : "ON (STROBE)") : "OFF",
                     on ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, ng, MICON_LEDS,
                     on ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, COLOR_EMERALD,
                     dis != nullptr, dis);
        break;
      }
      case VEH_IDX_SHIFT_BEEP: {
        const bool sbOn = g_granularCfg.shiftBeepOn;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     sbOn ? COLOR_EMERALD_BG : COLOR_AMBER_BG,
                     isEs ? "PITIDO CORTE RPM" : "REDLINE BEEP",
                     sbOn ? "ON" : "OFF",
                     sbOn ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, ng,
                     sbOn ? MICON_AUDIO : MICON_AUDIO_MUTE,
                     sbOn ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, COLOR_EMERALD,
                     dis != nullptr, dis);
        break;
      }
      case VEH_IDX_EV_PRESET: {
        char evPVal[28];
        snprintf(evPVal, sizeof(evPVal), "%s (%uKW)",
                 evCustom ? (isEs ? "PERS." : "CUSTOM") : ep.id,
                 (unsigned)st.evMaxDriveKw);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     evCustom ? COLOR_AMBER_BG : COLOR_EMERALD_BG,
                     isEs ? "PERFIL EV" : "EV PRESET", evPVal,
                     evCustom ? COLOR_AMBER : COLOR_EMERALD_BRIGHT, ng,
                     MICON_BOLT, evCustom ? COLOR_AMBER : COLOR_EMERALD_BRIGHT,
                     COLOR_EMERALD_BRIGHT, dis != nullptr, dis);
        break;
      }
      case VEH_IDX_OBD_EV_PROF: {
        const char *evProfVal =
            (st.obdEvProfile == EV_PROF_HYUNDAI_EGMP)
                ? "HYUNDAI E-GMP"
                : ((st.obdEvProfile == EV_PROF_VW_MEB) ? "VW MEB" : "AUTO UDS");
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     st.obdEvProfile == EV_PROF_AUTO_UDS ? COLOR_EMERALD_BG
                                                         : COLOR_CYAN_BG,
                     isEs ? "CAN EV OBD" : "OBD EV PROFILE", evProfVal,
                     st.obdEvProfile == EV_PROF_AUTO_UDS ? COLOR_EMERALD_BRIGHT
                                                         : COLOR_CYAN,
                     ng, MICON_BLE,
                     st.obdEvProfile == EV_PROF_AUTO_UDS ? COLOR_EMERALD_BRIGHT
                                                         : COLOR_CYAN,
                     COLOR_CYAN, dis != nullptr, dis);
        break;
      }
      case VEH_IDX_MOUNT_POS: {
        float mntR = 0.0f, mntF = 0.0f;
        getCarMountOffsetsAtomic(mntR, mntF);
        const uint8_t mId = s_carMountPreset;
        const bool mCust = isCarMountCustom(mId, mntR, mntF);
        const bool hasOff = (fabsf(mntR) >= 0.01f || fabsf(mntF) >= 0.01f);
        char mntVal[28];
        if (mCust) {
          snprintf(mntVal, sizeof(mntVal), "%+.2f / %+.2fm", (double)mntR,
                   (double)mntF);
        } else {
          const char *sLbl = isEs ? kCarMountPresets[mId].shortEs
                                  : kCarMountPresets[mId].shortEn;
          if (hasOff) {
            snprintf(mntVal, sizeof(mntVal), "%s (%+.2f)", sLbl,
                     (double)(fabsf(mntR) >= 0.01f ? mntR : mntF));
          } else {
            snprintf(mntVal, sizeof(mntVal), "%s (0m)", sLbl);
          }
        }
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     hasOff ? COLOR_EMERALD_BG : COLOR_PANEL,
                     isEs ? "POS. EN COCHE" : "CAR MOUNT POS", mntVal,
                     hasOff ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, ng,
                     MICON_TRACK, hasOff ? COLOR_EMERALD_BRIGHT : COLOR_CYAN,
                     hasOff ? COLOR_EMERALD : COLOR_CYAN);
        break;
      }
      case VEH_IDX_IMU_CAL: {
        char imuVal[32];
        if (st.imuOrientCalOk && hud_pure::isValidImuRotMat(st.imuRotMat)) {
          hud_pure::formatImuAxisMap(st.imuRotMat, imuVal, sizeof(imuVal));
        } else {
          snprintf(imuVal, sizeof(imuVal),
                   isEs ? "ORIENTAR 3 POSES" : "3-POSE ORIENT CAL");
        }
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     isEs ? "CAL. IMU" : "IMU ORIENT CAL", imuVal, COLOR_CYAN,
                     ng, MICON_IMU, COLOR_CYAN, COLOR_CYAN, dis != nullptr,
                     dis);
        break;
      }
      case VEH_IDX_G_RANGE: {
        char gTxt[20];
        snprintf(gTxt, sizeof(gTxt), "%.1f G",
                 (double)constrain(st.gMeterRangeG, 1.0f, 3.0f));
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     isEs ? "RANGO MEDIDOR G" : "G-METER RANGE", gTxt,
                     COLOR_CYAN, ng, MICON_IMU, COLOR_CYAN, COLOR_CYAN,
                     dis != nullptr, dis);
        break;
      }
      case VEH_IDX_CHASSIS_AID: {
        const uint8_t aidP = min((uint8_t)3, g_granularCfg.chassisAidPreset);
        const char *aidPNames[4] = {isEs ? "CALLE (0.92G)" : "STREET (0.92G)",
                                    isEs ? "CIRCUITO (1.1G)" : "TRACK (1.10G)",
                                    "SLICK (1.30G)", "OFF"};
        const uint16_t aidCol =
            (aidP == 3) ? COLOR_AMBER
                        : ((aidP == 0) ? COLOR_CYAN : COLOR_EMERALD_BRIGHT);
        const uint16_t aidBg =
            (aidP == 3) ? COLOR_AMBER_BG
                        : ((aidP == 0) ? COLOR_CYAN_BG : COLOR_EMERALD_BG);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, aidBg,
                     isEs ? "UMBRAL AYUDAS G" : "CHASSIS AID G",
                     aidPNames[aidP], aidCol, ng, MICON_IMU, aidCol, aidCol);
        break;
      }
      case VEH_IDX_EV_MASS: {
        const uint16_t massKg = hud_granular::clampEvMassKg(st.evMassKg);
        char massTxt[20];
        snprintf(massTxt, sizeof(massTxt), "%u kg", (unsigned)massKg);
        const uint8_t massPct =
            (uint8_t)constrain(((int)massKg - 800) * 100 / 2200, 0, 100);
        drawSetupSliderRow(by, foc,
                           isEs ? "MASA VEHÍCULO EV" : "EV VEHICLE MASS",
                           massTxt, massPct, COLOR_EMERALD_BRIGHT,
                           COLOR_EMERALD_BG, MICON_BOLT, dis);
        break;
      }
      case VEH_IDX_EV_REGEN_G: {
        char regGTxt[20];
        snprintf(regGTxt, sizeof(regGTxt), "%.2f G", (double)st.evMaxRegenG);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     isEs ? "REGEN MÁX G (IMU)" : "EV MAX REGEN G", regGTxt,
                     COLOR_CYAN, ng, MICON_BOLT, COLOR_CYAN, COLOR_CYAN,
                     dis != nullptr, dis);
        break;
      }
      case VEH_IDX_OIL_WARN: {
        char oilTxt[20];
        snprintf(oilTxt, sizeof(oilTxt), "%d %s",
                 fmtTempVal((float)g_granularCfg.oilWarnC, st.unitsImperial),
                 tempUnitStr(st.unitsImperial));
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_AMBER_BG,
                     isEs ? "AVISO TEMP ACEITE" : "OIL TEMP WARN", oilTxt,
                     COLOR_AMBER, ng, MICON_WARN, COLOR_AMBER, COLOR_AMBER);
        break;
      }
      case VEH_IDX_ECT_WARN: {
        char ectTxt[20];
        snprintf(ectTxt, sizeof(ectTxt), "%d %s",
                 fmtTempVal((float)g_granularCfg.ectWarnC, st.unitsImperial),
                 tempUnitStr(st.unitsImperial));
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_AMBER_BG,
                     isEs ? "AVISO TEMP REFRIG" : "COOLANT ECT WARN", ectTxt,
                     COLOR_AMBER, ng, MICON_WARN, COLOR_AMBER, COLOR_AMBER);
        break;
      }
      case VEH_IDX_BOOST_WARN: {
        char bstTxt[20];
        formatPressStr(bstTxt, sizeof(bstTxt),
                       (float)g_granularCfg.boostWarnTenthsBar * 0.1f,
                       st.unitsImperial);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     isEs ? "AVISO TURBO MÁX" : "BOOST WARN", bstTxt,
                     COLOR_CYAN, ng, MICON_GAUGE, COLOR_CYAN, COLOR_CYAN);
        break;
      }
      case VEH_IDX_TPMS_WARN: {
        char tpmsTxt[20];
        formatPressStr(tpmsTxt, sizeof(tpmsTxt),
                       (float)g_granularCfg.tpmsMinTenthsBar * 0.1f,
                       st.unitsImperial);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     isEs ? "TPMS MÍN AVISO" : "TPMS MIN WARN", tpmsTxt,
                     COLOR_CYAN, ng, MICON_GAUGE, COLOR_CYAN, COLOR_CYAN);
        break;
      }
      case VEH_IDX_COLD_ALERTS: {
        const bool coldOn = g_granularCfg.coldAlertsOn;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     coldOn ? COLOR_CYAN_BG : COLOR_AMBER_BG,
                     isEs ? "AVISOS MOTOR FRÍO" : "COLD ALERTS",
                     coldOn ? "ON" : "OFF", coldOn ? COLOR_CYAN : COLOR_AMBER,
                     ng, MICON_WARN, coldOn ? COLOR_CYAN : COLOR_AMBER,
                     COLOR_CYAN);
        break;
      }
      case VEH_IDX_NONCRIT_POP: {
        const bool ncOn = g_granularCfg.nonCritPopupsOn;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     ncOn ? COLOR_EMERALD_BG : COLOR_AMBER_BG,
                     isEs ? "POPUPS NO CRÍT." : "NON-CRIT POPUPS",
                     ncOn ? "ON" : "OFF (PILL ONLY)",
                     ncOn ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, ng, MICON_WARN,
                     ncOn ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, COLOR_EMERALD);
        break;
      }
      default:
        break;
      }
    } else if (tab == TAB_HUD) {
      switch (idx) {
      case HUD_IDX_OLED_BRT: {
        const uint8_t oledPct =
            constrain(st.scrBrightPct, (uint8_t)5, (uint8_t)100);
        char oledTxt[20];
        snprintf(oledTxt, sizeof(oledTxt), "%u%%%s", (unsigned)oledPct,
                 st.lowBattAutoDimmed ? (isEs ? " BAT" : " DIM") : "");
        drawSetupSliderRow(
            by, foc, isEs ? "BRILLO OLED" : "OLED BRIGHTNESS", oledTxt, oledPct,
            st.lowBattAutoDimmed ? COLOR_AMBER : COLOR_CYAN,
            st.lowBattAutoDimmed ? COLOR_AMBER_BG : COLOR_CYAN_BG, MICON_SUN);
        break;
      }
      case HUD_IDX_NIGHT_STAGE: {
        const char *brightPresetLbl =
            st.nightStageOn
                ? (isEs ? "NOCHE 25%" : "NIGHT 25%")
                : ((st.scrBrightPct <= 75) ? (isEs ? "TARDE 60%" : "DUSK 60%")
                                           : (isEs ? "DÍA 100%" : "DAY 100%"));
        const uint16_t ngBg =
            st.nightStageOn
                ? COLOR_AMBER_BG
                : ((st.scrBrightPct > 75) ? COLOR_EMERALD_BG : COLOR_CYAN_BG);
        const uint16_t ngCol =
            st.nightStageOn
                ? COLOR_AMBER
                : ((st.scrBrightPct > 75) ? COLOR_EMERALD_BRIGHT : COLOR_CYAN);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, ngBg,
                     isEs ? "MODO NOCHE" : "NIGHT STAGE", brightPresetLbl,
                     ngCol, ng, st.nightStageOn ? MICON_MOON : MICON_SUN, ngCol,
                     ngCol);
        break;
      }
      case HUD_IDX_BOOT_VIEW: {
        static const char *const kBootViewEn[5] = {"DELTA", "CRONO",
                                                   "MAP-NOTES", "G-METER",
                                                   "VITALS"};
        static const char *const kBootViewEs[5] = {"DELTA", "CRONO",
                                                   "MAPA-NOTAS", "MEDIDOR G",
                                                   "MOTOR/VIT"};
        const uint8_t bv = min((uint8_t)4, g_granularCfg.bootViewIdx);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     isEs ? "VISTA INICIAL" : "DEFAULT BOOT VIEW",
                     (isEs ? kBootViewEs : kBootViewEn)[bv], COLOR_CYAN, ng,
                     MICON_GAUGE, COLOR_CYAN, COLOR_CYAN);
        break;
      }
      case HUD_IDX_SCR_SLEEP: {
        const bool isOff = (st.screenSleepMode == SCR_SLEEP_OFF);
        const bool isDrv5k = (st.screenSleepMode == SCR_SLEEP_DRIVE_5K);
        char slpOnLbl[20];
        if (g_granularCfg.screenTimeoutSec < 60) {
          snprintf(slpOnLbl, sizeof(slpOnLbl), "ON (%us)",
                   (unsigned)g_granularCfg.screenTimeoutSec);
        } else {
          snprintf(slpOnLbl, sizeof(slpOnLbl), "ON (%u MIN)",
                   (unsigned)(g_granularCfg.screenTimeoutSec / 60U));
        }
        const char *slpVal =
            isOff ? "OFF"
                  : (isDrv5k ? (isEs ? "NO >5 KPH" : "OFF >5 KPH") : slpOnLbl);
        const uint16_t slpBg =
            isOff ? COLOR_AMBER_BG
                  : (isDrv5k ? COLOR_EMERALD_BG : COLOR_CYAN_BG);
        const uint16_t slpCol =
            isOff ? COLOR_AMBER : (isDrv5k ? COLOR_EMERALD_BRIGHT : COLOR_CYAN);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, slpBg,
                     isEs ? "REPOSO PANTALLA" : "SCREEN SLEEP", slpVal, slpCol,
                     ng, isOff ? MICON_SUN : MICON_MOON, slpCol, slpCol);
        break;
      }
      case HUD_IDX_SCR_TIMEOUT: {
        char tmoVal[16];
        if (g_granularCfg.screenTimeoutSec < 60) {
          snprintf(tmoVal, sizeof(tmoVal), "%u s",
                   (unsigned)g_granularCfg.screenTimeoutSec);
        } else {
          snprintf(tmoVal, sizeof(tmoVal), "%u min",
                   (unsigned)(g_granularCfg.screenTimeoutSec / 60U));
        }
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     isEs ? "TIEMPO REPOSO" : "SLEEP TIMEOUT", tmoVal,
                     COLOR_CYAN, ng, MICON_MOON, COLOR_CYAN, COLOR_CYAN);
        break;
      }
      case HUD_IDX_UNITS:
        drawMenuTile(
            bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
            isEs ? "UNIDADES" : "UNITS",
            hudTr(st.unitsImperial ? STR_VAL_IMPERIAL : STR_VAL_METRIC, lang),
            COLOR_CYAN, ng, MICON_GAUGE, COLOR_CYAN, COLOR_CYAN);
        break;
      case HUD_IDX_LANG:
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_EMERALD_BG,
                     hudTr(STR_SET_C_LANG, lang), hudTr(STR_LANG_VAL, lang),
                     COLOR_EMERALD_BRIGHT, ng, MICON_GLOBE,
                     COLOR_EMERALD_BRIGHT, COLOR_EMERALD);
        break;
      case HUD_IDX_LED_BRT: {
        const uint8_t ledPct = min((uint8_t)100, st.ledBrightPct);
        char ledTxt[20];
        if (ledPct == 0)
          snprintf(ledTxt, sizeof(ledTxt), isEs ? "0%% APAG." : "0%% OFF");
        else
          snprintf(ledTxt, sizeof(ledTxt), "%u%%", (unsigned)ledPct);
        drawSetupSliderRow(
            by, foc, isEs ? "BRILLO LEDS" : "LED BRIGHTNESS", ledTxt, ledPct,
            (ledPct == 0) ? COLOR_RED : COLOR_EMERALD_BRIGHT,
            (ledPct == 0) ? COLOR_RED_BG : COLOR_EMERALD_BG, MICON_LEDS);
        break;
      }
      case HUD_IDX_SIDE_LED: {
        const bool effRpmLadder =
            (!st.evMode && hasObd && st.sideLedMode == SIDE_RPM_LADDER);
        const char *sideVal =
            st.evMode ? (st.evSideLedStyle == EV_TOWERS_OPPOSE
                             ? (isEs ? "EV OPUESTAS" : "EV OPPOSE")
                             : (isEs ? "EV APILADAS" : "EV STACKED"))
                      : (effRpmLadder ? (isEs ? "ESCALA RPM" : "RPM LADDER")
                                      : (isEs ? "BARRAS G" : "G-BARS"));
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     st.evMode ? COLOR_EMERALD_BG : COLOR_CYAN_BG,
                     isEs ? "LEDS LATERALES" : "SIDE LED STYLE", sideVal,
                     st.evMode ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, ng,
                     st.evMode ? MICON_BOLT
                               : (effRpmLadder ? MICON_RPM : MICON_IMU),
                     st.evMode ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, COLOR_CYAN,
                     dis != nullptr, dis);
        break;
      }
      case HUD_IDX_DELTA_LED:
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_EMERALD_BG,
                     isEs ? "ESTILO LED DELTA" : "DELTA LED STYLE",
                     hudTr(st.deltaLedMode == DELTA_LEFT ? STR_VAL_LEFT_RIGHT
                                                         : STR_VAL_SIDES_LR,
                           lang),
                     COLOR_EMERALD_BRIGHT, ng, MICON_DELTA,
                     COLOR_EMERALD_BRIGHT, COLOR_EMERALD_BRIGHT, dis != nullptr,
                     dis);
        break;
      case HUD_IDX_LED_DELTA: {
        const bool on = g_granularCfg.ledDeltaOn;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     on ? COLOR_EMERALD_BG : COLOR_AMBER_BG,
                     isEs ? "LEDS DELTA" : "DELTA LEDS", on ? "ON" : "OFF",
                     on ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, ng, MICON_DELTA,
                     on ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, COLOR_EMERALD,
                     dis != nullptr, dis);
        break;
      }
      case HUD_IDX_LED_SIDE_G: {
        const bool on = g_granularCfg.ledSideGOn;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     on ? COLOR_EMERALD_BG : COLOR_AMBER_BG,
                     isEs ? "LEDS G LATERALES" : "SIDE G-FORCE LEDS",
                     on ? "ON" : "OFF", on ? COLOR_EMERALD_BRIGHT : COLOR_AMBER,
                     ng, MICON_IMU, on ? COLOR_EMERALD_BRIGHT : COLOR_AMBER,
                     COLOR_EMERALD, dis != nullptr, dis);
        break;
      }
      case HUD_IDX_LED_CHASSIS: {
        const bool on = g_granularCfg.ledChassisAidOn;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     on ? COLOR_EMERALD_BG : COLOR_AMBER_BG,
                     isEs ? "LEDS AYUDAS G" : "CHASSIS AID LEDS",
                     on ? "ON" : "OFF", on ? COLOR_EMERALD_BRIGHT : COLOR_AMBER,
                     ng, MICON_LEDS, on ? COLOR_EMERALD_BRIGHT : COLOR_AMBER,
                     COLOR_EMERALD, dis != nullptr, dis);
        break;
      }
      case HUD_IDX_LED_HAZARD: {
        const bool on = g_granularCfg.ledHazardOn;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     on ? COLOR_EMERALD_BG : COLOR_AMBER_BG,
                     isEs ? "LEDS PELIGRO" : "HAZARD PERIM. LEDS",
                     on ? "ON" : "OFF", on ? COLOR_EMERALD_BRIGHT : COLOR_AMBER,
                     ng, MICON_WARN, on ? COLOR_EMERALD_BRIGHT : COLOR_AMBER,
                     COLOR_EMERALD, dis != nullptr, dis);
        break;
      }
      case HUD_IDX_VOLUME: {
        const uint8_t volPct = min((uint8_t)100, st.audioVolumePct);
        const uint16_t volCol =
            (volPct == 0) ? COLOR_RED
                          : ((st.audioMode == AUDIO_MUTED)
                                 ? COLOR_AMBER
                                 : COLOR_EMERALD_BRIGHT);
        const uint16_t volBg =
            (volPct == 0) ? COLOR_RED_BG
                          : ((st.audioMode == AUDIO_MUTED) ? COLOR_AMBER_BG
                                                           : COLOR_EMERALD_BG);
        char volTxt[20];
        if (volPct == 0)
          snprintf(volTxt, sizeof(volTxt), isEs ? "0%% SILENCIO" : "0%% SILENT");
        else if (st.audioMode == AUDIO_MUTED)
          snprintf(volTxt, sizeof(volTxt), isEs ? "%u%% SIL." : "%u%% MUTED",
                   (unsigned)volPct);
        else
          snprintf(volTxt, sizeof(volTxt), "%u%%", (unsigned)volPct);
        drawSetupSliderRow(
            by, foc, hudTr(STR_SET_A_VOL, lang), volTxt, volPct, volCol, volBg,
            (volPct == 0 || st.audioMode == AUDIO_MUTED) ? MICON_AUDIO_MUTE
                                                         : MICON_AUDIO,
            dis);
        break;
      }
      case HUD_IDX_AUDIO_MODE: {
        const char *audioLbls[] = {
            hudTr(STR_VAL_ALL_ON, lang), hudTr(STR_VAL_MUTED, lang),
            hudTr(STR_VAL_BEEP_ONLY, lang), hudTr(STR_VAL_VOICE_ONLY, lang)};
        const uint16_t audBg =
            (st.audioMode == AUDIO_MUTED)
                ? COLOR_AMBER_BG
                : ((st.audioMode == AUDIO_ALL_ON) ? COLOR_EMERALD_BG
                                                  : COLOR_CYAN_BG);
        const uint16_t audCol =
            (st.audioMode == AUDIO_MUTED)
                ? COLOR_AMBER
                : ((st.audioMode == AUDIO_ALL_ON) ? COLOR_EMERALD_BRIGHT
                                                  : COLOR_CYAN);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, audBg,
                     isEs ? "AUDIO / SILENCIO" : "AUDIO MODE",
                     audioLbls[min((int)st.audioMode, 3)], audCol, ng,
                     (st.audioMode == AUDIO_MUTED) ? MICON_AUDIO_MUTE
                                                   : MICON_AUDIO,
                     audCol, audCol, dis != nullptr, dis);
        break;
      }
      case HUD_IDX_SHIFT_BEEP: {
        const bool sbOn = g_granularCfg.shiftBeepOn;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     sbOn ? COLOR_EMERALD_BG : COLOR_AMBER_BG,
                     isEs ? "PITIDO CORTE RPM" : "REDLINE BEEP",
                     sbOn ? "ON" : "OFF",
                     sbOn ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, ng,
                     sbOn ? MICON_AUDIO : MICON_AUDIO_MUTE,
                     sbOn ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, COLOR_EMERALD,
                     dis != nullptr, dis);
        break;
      }
      case HUD_IDX_MIC_CLAP: {
        char clapVal[20];
        const bool clapOn = (g_granularCfg.micClapDbfs < 0);
        if (!clapOn)
          snprintf(clapVal, sizeof(clapVal), "OFF");
        else
          snprintf(clapVal, sizeof(clapVal), "%d dBFS",
                   (int)g_granularCfg.micClapDbfs);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     clapOn ? COLOR_PURPLE_BG : COLOR_AMBER_BG,
                     isEs ? "UMBRAL PALMADA" : "MIC CLAP SYNC", clapVal,
                     clapOn ? COLOR_PURPLE : COLOR_AMBER, ng,
                     clapOn ? MICON_AUDIO : MICON_AUDIO_MUTE,
                     clapOn ? COLOR_PURPLE : COLOR_AMBER, COLOR_PURPLE,
                     dis != nullptr, dis);
        break;
      }
      case HUD_IDX_AUDIO_TEST:
        drawAudioTestTile(bx, by, bw, bh, foc, dis);
        break;
      case HUD_IDX_DELTA_SCALE: {
        char dltTxt[24];
        if (st.deltaScaleSec < 0.05f) {
          snprintf(dltTxt, sizeof(dltTxt),
                   curStDef.type == TYPE_TRACK
                       ? "AUTO (1.5s)"
                       : (isHillClimbActive(st, curStDef) ? "AUTO (2.5s)"
                                                          : "AUTO (4.5s)"));
        } else {
          snprintf(dltTxt, sizeof(dltTxt), "+/- %.1fs",
                   (double)st.deltaScaleSec);
        }
        drawMenuTile(
            bx, by, bw, bh, foc, COLOR_WHITE,
            st.deltaScaleSec < 0.05f ? COLOR_EMERALD_BG : COLOR_CYAN_BG,
            isEs ? "ESCALA BARRA DELTA" : "DELTA BAR SCALE", dltTxt,
            st.deltaScaleSec < 0.05f ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, ng,
            MICON_DELTA,
            st.deltaScaleSec < 0.05f ? COLOR_EMERALD_BRIGHT : COLOR_CYAN,
            COLOR_CYAN, dis != nullptr, dis);
        break;
      }
      case HUD_IDX_PURPLE_DELTA: {
        char purpVal[20];
        if (g_granularCfg.purpleDeltaTenths == 0) {
          snprintf(purpVal, sizeof(purpVal), "AUTO (%.1fs)",
                   (double)hudPurpleDeltaThresholdSec(st, curStDef.type));
        } else {
          snprintf(purpVal, sizeof(purpVal), "-%.1f s",
                   (double)g_granularCfg.purpleDeltaTenths * 0.1);
        }
        const bool purpAuto = (g_granularCfg.purpleDeltaTenths == 0);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     purpAuto ? COLOR_EMERALD_BG : COLOR_PURPLE_BG,
                     isEs ? "UMBRAL MORADO" : "PURPLE DELTA", purpVal,
                     purpAuto ? COLOR_EMERALD_BRIGHT : COLOR_PURPLE, ng,
                     MICON_DELTA,
                     purpAuto ? COLOR_EMERALD_BRIGHT : COLOR_PURPLE,
                     COLOR_PURPLE);
        break;
      }
      case HUD_IDX_COLOR_FILL:
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     st.colorFillOn ? COLOR_EMERALD_BG : COLOR_CYAN_BG,
                     isEs ? "FONDO CAJA DELTA" : "DELTA BOX FILL",
                     st.colorFillOn ? (isEs ? "RELLENO SÓLIDO" : "SOLID FILL")
                                    : (isEs ? "SOLO BORDE" : "BORDER ONLY"),
                     st.colorFillOn ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, ng,
                     MICON_DELTA,
                     st.colorFillOn ? COLOR_EMERALD_BRIGHT : COLOR_CYAN,
                     COLOR_CYAN);
        break;
      case HUD_IDX_LAP_HOLD: {
        char holdVal[16];
        snprintf(holdVal, sizeof(holdVal), "%u s",
                 (unsigned)g_granularCfg.lapHoldDurSec);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     isEs ? "PAUSA META VUELTA" : "LAP HOLD TIME", holdVal,
                     COLOR_CYAN, ng, MICON_FLAG, COLOR_CYAN, COLOR_CYAN);
        break;
      }
      case HUD_IDX_DELTA_CURVE: {
        const bool dLin = g_granularCfg.deltaLedLinear;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     dLin ? COLOR_CYAN_BG : COLOR_EMERALD_BG,
                     isEs ? "CURVA LED DELTA" : "DELTA LED CURVE",
                     dLin ? (isEs ? "LINEAL" : "LINEAR") : "NON-LIN (1/5s)",
                     dLin ? COLOR_CYAN : COLOR_EMERALD_BRIGHT, ng, MICON_DELTA,
                     dLin ? COLOR_CYAN : COLOR_EMERALD_BRIGHT, COLOR_CYAN,
                     dis != nullptr, dis);
        break;
      }
      case HUD_IDX_LED_SPILL: {
        const bool on = g_granularCfg.ledDeltaSpillOn;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     on ? COLOR_EMERALD_BG : COLOR_AMBER_BG,
                     isEs ? "EXT. DELTA LAT." : "DELTA SIDE SPILL",
                     on ? "ON" : "OFF", on ? COLOR_EMERALD_BRIGHT : COLOR_AMBER,
                     ng, MICON_LEDS, on ? COLOR_EMERALD_BRIGHT : COLOR_AMBER,
                     COLOR_EMERALD, dis != nullptr, dis);
        break;
      }
      case HUD_IDX_QUICK_LEGEND:
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, PAL_SURFACE,
                     isEs ? "GUÍA RÁPIDA HUD" : "HUD QUICK LEGEND",
                     isEs ? "COLORES Y CONTROLES (1 PÁG)"
                          : "COLOR KEY & CONTROLS (1-PAGE)",
                     PAL_GREEN, ng, MICON_FLAG, PAL_GREEN, PAL_GREEN);
        break;
      default:
        break;
      }
    } else {
      // TAB_SYSTEM
      switch (idx) {
      case SYS_IDX_BLE:
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     hudTr(STR_SET_B_BLE, lang),
                     isEs ? "OBD / MÓVIL / CÁM." : "OBD / PHONE / CAM",
                     COLOR_CYAN, ng, MICON_BLE, COLOR_CYAN, COLOR_CYAN);
        break;
      case SYS_IDX_GNSS_DBG: {
        char gnssDbgVal[28];
        snprintf(gnssDbgVal, sizeof(gnssDbgVal), "%u/%u SV · %.1fHz",
                 (unsigned)st.satsUsed, (unsigned)st.satsTracked,
                 (double)st.gnssRaw.pvtHz);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     st.gpsFixOk ? COLOR_EMERALD_BG : COLOR_CYAN_BG,
                     isEs ? "SATÉLITES / RF" : "GNSS SATS & RF", gnssDbgVal,
                     st.gpsFixOk ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, ng,
                     MICON_GNSS,
                     st.gpsFixOk ? COLOR_EMERALD_BRIGHT : COLOR_CYAN,
                     COLOR_CYAN);
        break;
      }
      case SYS_IDX_IMU_CAL: {
        char imuVal[32];
        if (st.imuOrientCalOk && hud_pure::isValidImuRotMat(st.imuRotMat)) {
          hud_pure::formatImuAxisMap(st.imuRotMat, imuVal, sizeof(imuVal));
        } else {
          snprintf(imuVal, sizeof(imuVal),
                   isEs ? "ORIENTAR 3 POSES" : "3-POSE ORIENT CAL");
        }
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     isEs ? "CAL. IMU" : "IMU CAL", imuVal, COLOR_CYAN, ng,
                     MICON_IMU, COLOR_CYAN, COLOR_CYAN, dis != nullptr, dis);
        break;
      }
      case SYS_IDX_CLEAR_FAULTS: {
        char dtcVal[32];
        snprintf(dtcVal, sizeof(dtcVal), "DTC:%u W%u B%u P%u",
                 (unsigned)st.dtcCount, st.wdtResetCount, st.brownoutCount,
                 st.panicResetCount);
        const bool hasFlt =
            (st.dtcCount > 0 || st.wdtResetCount || st.brownoutCount ||
             st.panicResetCount || st.pmicFaultCount);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     hasFlt ? COLOR_RED_BG : COLOR_EMERALD_BG,
                     isEs ? "BORRAR FALLOS" : "CLEAR FAULTS", dtcVal,
                     hasFlt ? COLOR_RED : COLOR_EMERALD_BRIGHT, ng, MICON_TRASH,
                     hasFlt ? COLOR_RED : COLOR_EMERALD_BRIGHT, COLOR_EMERALD);
        break;
      }
      case SYS_IDX_TOUCH_CAL: {
        char tcVal[32];
        if (s_touchCal.valid)
          snprintf(tcVal, sizeof(tcVal), "CAL [%d..%d]", s_touchCal.xMin,
                   s_touchCal.xMax);
        else
          snprintf(tcVal, sizeof(tcVal),
                   isEs ? "DEFECTO (TOCA CAL)" : "DEFAULT (TAP TO CAL)");
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     s_touchCal.valid ? COLOR_EMERALD_BG : COLOR_CYAN_BG,
                     hudTr(STR_DBG_C, lang), tcVal,
                     s_touchCal.valid ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, ng,
                     MICON_TOUCH,
                     s_touchCal.valid ? COLOR_EMERALD_BRIGHT : COLOR_CYAN,
                     COLOR_CYAN);
        break;
      }
      case SYS_IDX_TOUCH_RST: {
        char trVal[32];
        if (s_lastRawTouchX >= 0)
          snprintf(trVal, sizeof(trVal), "RAW:%d,%d", s_lastRawTouchX,
                   s_lastRawTouchY);
        else
          snprintf(trVal, sizeof(trVal),
                   s_touchCal.valid
                       ? (isEs ? "RESTAURAR 600x450" : "RESTORE 600x450")
                       : (isEs ? "FÁBRICA 600x450" : "FACTORY 600x450"));
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     hudTr(STR_DBG_D, lang), trVal, COLOR_CYAN, ng, MICON_TOUCH,
                     COLOR_CYAN, COLOR_CYAN);
        break;
      }
      case SYS_IDX_SLEEP:
        drawMenuTile(
            bx, by, bw, bh, foc, COLOR_WHITE,
            s_sleepConfirmArmed ? COLOR_RED : COLOR_RED_BG,
            hudTr(s_sleepConfirmArmed ? STR_CONFIRM_SLEEP : STR_SET_D_SLEEP,
                  lang),
            hudTr(s_sleepConfirmArmed ? STR_TAP_AGAIN_SLEEP : STR_SLEEP_SUB,
                  lang),
            s_sleepConfirmArmed ? COLOR_WHITE : COLOR_RED, ng, MICON_POWER,
            s_sleepConfirmArmed ? COLOR_WHITE : COLOR_RED, COLOR_RED);
        break;
      case SYS_IDX_GNSS_RATE: {
        char gnssRateVal[28];
        if (st.gnssRateMode == GNSS_RATE_10HZ)
          snprintf(gnssRateVal, sizeof(gnssRateVal), "MAN 10Hz (ACQ)");
        else if (st.gnssRateMode == GNSS_RATE_18HZ)
          snprintf(gnssRateVal, sizeof(gnssRateVal), "MAN 18Hz (DRV)");
        else
          snprintf(gnssRateVal, sizeof(gnssRateVal), "AUTO (%s)",
                   st.gnssDriveMode ? "18Hz" : "10Hz");
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_EMERALD_BG,
                     isEs ? "TASA GNSS" : "GNSS RATE", gnssRateVal,
                     COLOR_EMERALD_BRIGHT, ng, MICON_GNSS, COLOR_EMERALD_BRIGHT,
                     COLOR_EMERALD_BRIGHT, dis != nullptr, dis);
        break;
      }
      case SYS_IDX_GNSS_SBAS: {
        const bool sbasOn = g_granularCfg.gnssSbasOn;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     sbasOn ? COLOR_EMERALD_BG : COLOR_AMBER_BG, "GNSS SBAS",
                     sbasOn ? "ON (EGNOS/WAAS)" : "OFF",
                     sbasOn ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, ng,
                     MICON_GNSS, sbasOn ? COLOR_EMERALD_BRIGHT : COLOR_AMBER,
                     COLOR_EMERALD, dis != nullptr, dis);
        break;
      }
      case SYS_IDX_GNSS_ELEV: {
        char elevVal[16];
        snprintf(elevVal, sizeof(elevVal), "%u deg",
                 (unsigned)g_granularCfg.gnssMinElevDeg);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     isEs ? "ELEV. MÍN GNSS" : "GNSS MIN ELEV", elevVal,
                     COLOR_CYAN, ng, MICON_GNSS, COLOR_CYAN, COLOR_CYAN,
                     dis != nullptr, dis);
        break;
      }
      case SYS_IDX_GNSS_CNO: {
        char cnoVal[20];
        snprintf(cnoVal, sizeof(cnoVal), "%u dB-Hz",
                 (unsigned)g_granularCfg.gnssMinCnoDb);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     isEs ? "C/N0 MÍN GNSS" : "GNSS MIN C/N0", cnoVal,
                     COLOR_CYAN, ng, MICON_GNSS, COLOR_CYAN, COLOR_CYAN,
                     dis != nullptr, dis);
        break;
      }
      case SYS_IDX_EKF_LAG: {
        char lagVal[20];
        const bool lagAuto = (g_granularCfg.ekfGnssLagMs == 0);
        if (lagAuto)
          snprintf(lagVal, sizeof(lagVal), "AUTO (55-92ms)");
        else
          snprintf(lagVal, sizeof(lagVal), "%u ms",
                   (unsigned)g_granularCfg.ekfGnssLagMs);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     lagAuto ? COLOR_EMERALD_BG : COLOR_CYAN_BG, "EKF GNSS LAG",
                     lagVal, lagAuto ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, ng,
                     MICON_IMU, lagAuto ? COLOR_EMERALD_BRIGHT : COLOR_CYAN,
                     COLOR_CYAN);
        break;
      }
      case SYS_IDX_LED_HW_CAP: {
        const uint8_t capPct =
            constrain(g_granularCfg.ledHwCapPct, (uint8_t)30, (uint8_t)100);
        char capTxt[20];
        snprintf(capTxt, sizeof(capTxt), "%u%%", (unsigned)capPct);
        const uint8_t capBarPct =
            (uint8_t)constrain(((int)capPct - 30) * 100 / 70, 0, 100);
        const uint16_t capCol =
            (capPct > 75) ? COLOR_AMBER : COLOR_EMERALD_BRIGHT;
        const uint16_t capBg =
            (capPct > 75) ? COLOR_AMBER_BG : COLOR_EMERALD_BG;
        drawSetupSliderRow(by, foc,
                           isEs ? "LÍMITE CORRIENTE LED" : "HD107S CURRENT CAP",
                           capTxt, capBarPct, capCol, capBg, MICON_LEDS);
        break;
      }
      case SYS_IDX_BATT_CHG: {
        const char *chgVal =
            st.chargeDisabled
                ? (isEs ? "CARGA OFF (GUARD.)" : "CHG OFF (SAVED)")
                : (st.maxChgOverride
                       ? (isEs ? "¡2.5A MÁX FORZADO!" : "WARN: 2.5A MAX ON!")
                       : ((st.vbusPresent && !st.battPresent)
                              ? (isEs ? "SIN BAT (2.5A / OFF)"
                                      : "NO BATT (2.5A / OFF)")
                              : (st.isCharging
                                     ? (isEs ? "1A OK (2.5A / OFF)"
                                             : "1A OK (2.5A / OFF)")
                                     : (isEs ? "BAT OK (2.5A / OFF)"
                                             : "BATT OK (2.5A / OFF)"))));
        const uint16_t chgBg =
            st.chargeDisabled
                ? COLOR_AMBER_BG
                : (st.maxChgOverride ? COLOR_RED_BG : COLOR_EMERALD_BG);
        const uint16_t chgCol =
            st.chargeDisabled
                ? COLOR_AMBER
                : (st.maxChgOverride ? COLOR_RED : COLOR_EMERALD_BRIGHT);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, chgBg,
                     isEs ? "CARGA BATERÍA" : "BATTERY CHARGE", chgVal, chgCol,
                     ng, MICON_PMU, chgCol, chgCol);
        break;
      }
      case SYS_IDX_IGN_SLEEP: {
        char ignVal[16];
        const bool ignOn = (g_granularCfg.ignSleepDelaySec > 0);
        if (!ignOn)
          snprintf(ignVal, sizeof(ignVal), "OFF");
        else
          snprintf(ignVal, sizeof(ignVal), "%u s",
                   (unsigned)g_granularCfg.ignSleepDelaySec);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     ignOn ? COLOR_EMERALD_BG : COLOR_AMBER_BG,
                     isEs ? "REPOSO CONTACTO" : "IGN AUTO-SLEEP", ignVal,
                     ignOn ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, ng,
                     MICON_POWER, ignOn ? COLOR_EMERALD_BRIGHT : COLOR_AMBER,
                     COLOR_EMERALD);
        break;
      }
      case SYS_IDX_PMIC_MAX_CHG: {
        char chgMaVal[20];
        snprintf(chgMaVal, sizeof(chgMaVal), "%u mA",
                 (unsigned)g_granularCfg.pmicMaxChgMa);
        const bool highChg = (g_granularCfg.pmicMaxChgMa > 1024U);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     highChg ? COLOR_AMBER_BG : COLOR_EMERALD_BG,
                     isEs ? "CARGA MÁX SY6970" : "SY6970 MAX CHG", chgMaVal,
                     highChg ? COLOR_AMBER : COLOR_EMERALD_BRIGHT, ng,
                     MICON_PMU, highChg ? COLOR_AMBER : COLOR_EMERALD_BRIGHT,
                     COLOR_EMERALD);
        break;
      }
      case SYS_IDX_PMIC_VREG: {
        const bool vr410 = g_granularCfg.pmicVreg410;
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     vr410 ? COLOR_CYAN_BG : COLOR_EMERALD_BG,
                     isEs ? "VOLTAJE CARGA" : "SY6970 VREG",
                     vr410 ? "4.10 V (LONG LIFE)" : "4.20 V (100%)",
                     vr410 ? COLOR_CYAN : COLOR_EMERALD_BRIGHT, ng, MICON_PMU,
                     vr410 ? COLOR_CYAN : COLOR_EMERALD_BRIGHT, COLOR_CYAN);
        break;
      }
      case SYS_IDX_PMIC_COMP: {
        char compVal[16];
        snprintf(compVal, sizeof(compVal), "%u mOhm",
                 (unsigned)g_granularCfg.pmicBatCompMohm);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     isEs ? "COMP. IR SY6970" : "SY6970 BAT COMP", compVal,
                     COLOR_CYAN, ng, MICON_PMU, COLOR_CYAN, COLOR_CYAN);
        break;
      }
      case SYS_IDX_DEMO_SIM:
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     st.demoSimOn ? COLOR_EMERALD_BG : COLOR_CYAN_BG,
                     hudTr(STR_DBG_1, lang),
                     st.demoSimOn
                         ? (isEs ? "ON (SIMULADOR)" : "ON (BENCH SIM)")
                         : (isEs ? "OFF (SENSORES)" : "OFF (SENSORS)"),
                     st.demoSimOn ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, ng,
                     MICON_RPM,
                     st.demoSimOn ? COLOR_EMERALD_BRIGHT : COLOR_CYAN,
                     COLOR_CYAN);
        break;
      case SYS_IDX_VEH_SIM: {
        const char *simNames[5] = {isEs ? "NORM (OK)" : "NORM (OK)",
                                   isEs ? "LÍM. FRÍO" : "COLD LMT",
                                   isEs ? "LÍM. AVISO" : "WARN LMT", "CRIT+DTC",
                                   isEs ? "RUEDAS/FR." : "TIRE/BRK"};
        const uint8_t sIdx = min((uint8_t)4, (uint8_t)st.vehSimPreset);
        const bool normOk =
            (st.vehSimPreset == VEH_SIM_NORM && !s_alarmDemoLoopOn);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     normOk ? COLOR_EMERALD_BG : COLOR_RED_BG,
                     hudTr(STR_DBG_6, lang),
                     s_alarmDemoLoopOn ? (isEs ? "BUCLE ALARMAS" : "ALARM LOOP")
                                       : simNames[sIdx],
                     normOk ? COLOR_EMERALD_BRIGHT : COLOR_RED, ng, MICON_WARN,
                     normOk ? COLOR_EMERALD_BRIGHT : COLOR_RED,
                     normOk ? COLOR_EMERALD : COLOR_RED);
        break;
      }
      case SYS_IDX_AIDS_SIM: {
        const char *aidStr =
            st.chassisAidDemoOn
                ? (isEs ? "CICLO AUTO" : "AUTO CYCLE")
                : ((st.manualAbs && st.manualEsc && st.manualTc)
                       ? (isEs ? "LOS 3 PARPAD." : "ALL 3 FLASH")
                       : (st.manualAbs
                              ? "ABS"
                              : (st.manualEsc
                                     ? "ESC"
                                     : (st.manualTc ? "TC"
                                                    : (isEs ? "SOLO AUTO"
                                                            : "AUTO ONLY")))));
        const bool act = (st.manualAbs || st.manualEsc || st.manualTc ||
                          st.chassisAidDemoOn);
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     act ? COLOR_EMERALD_BG : COLOR_CYAN_BG,
                     hudTr(STR_DBG_7, lang), aidStr,
                     act ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, ng, MICON_LEDS,
                     act ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, COLOR_CYAN);
        break;
      }
      case SYS_IDX_SWEEP_TEST:
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     hudTr(STR_DBG_0, lang),
                     curStDef.type == TYPE_TRACK
                         ? (isEs ? "ZONA FRENO 150m" : "150m BRAKE ZONE")
                         : (isEs ? "BARRIDO LEDS RPM" : "SHIFT LIGHT SWEEP"),
                     COLOR_CYAN, ng, MICON_RPM, COLOR_CYAN, COLOR_CYAN,
                     dis != nullptr, dis);
        break;
      case SYS_IDX_LED_TEST:
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_CYAN_BG,
                     hudTr(STR_DBG_A, lang),
                     isEs ? "4s 23-LEDS GAMMA" : "4s 23-LED GAMMA", COLOR_CYAN,
                     ng, MICON_LEDS, COLOR_CYAN, COLOR_CYAN, dis != nullptr,
                     dis);
        break;
      case SYS_IDX_AUDIO_TEST:
        drawAudioTestTile(bx, by, bw, bh, foc, dis);
        break;
      case SYS_IDX_DEBUG_BAR:
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE,
                     st.debugHud ? COLOR_EMERALD_BG : COLOR_CYAN_BG,
                     isEs ? "BARRA DEBUG" : "HUD DEBUG STRIP",
                     st.debugHud ? "ON (HUD BAR)" : "OFF",
                     st.debugHud ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, ng,
                     MICON_SLIDERS,
                     st.debugHud ? COLOR_EMERALD_BRIGHT : COLOR_CYAN,
                     COLOR_CYAN);
        break;
      case SYS_IDX_LAP_DEBUG:
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_AMBER_BG,
                     isEs ? "DEBUG VUELTA" : "LIVE LAP DEBUG",
                     isEs ? "BORDE · HDOP · SAT" : "EDGE · HDOP · SATS",
                     COLOR_AMBER, ng, MICON_GAUGE, COLOR_AMBER, COLOR_AMBER);
        break;
      case SYS_IDX_SHOW_MODE:
        drawMenuTile(bx, by, bw, bh, foc, COLOR_WHITE, COLOR_PURPLE_BG,
                     isEs ? "MODO SHOW PISTA (TOUR 9 PANTALLAS)"
                          : "TRACK SHOW MODE (9-SCREEN TOUR)",
                     isEs ? "PROY. P# · AUTO-RIVAL · ADELANTAM. · PASA HUD"
                          : "PROJ P# · AUTO-RIVAL · OVERTAKE · PASS HUD · REASSIGN",
                     COLOR_PURPLE, ng, MICON_FLAG, COLOR_PURPLE,
                     COLOR_EMERALD_BRIGHT);
        break;
      default:
        break;
      }
    }
  };

  // 1. Render or reuse cached PSRAM scrollable surface (rebuilt ONLY when
  //    content changes, NEVER while scrolling!)
  auto drawRowAt = [&](const MenuRowDef &r, int sy) {
    if (r.kind == MROW_SECTION) {
      const char *hdr = isEs ? r.secEs : r.secEn;
      const uint16_t ac = hudCol(r.secCol, ng);
      canvas.fillRoundRect(MENU_CONTENT_X, sy + 5, 4, 16, 2, ac);
      const HudAaFont &hf = hudPickFitFont(FONT_UI_SM, hdr, 280);
      const int tw = hudTextWidth(hf, hdr);
      hudDrawAaText(canvas, hf, hdr, MENU_CONTENT_X + 10,
                    sy + (r.h - (int)hf.capHeight) / 2, ac, COLOR_BG, 0);
      const int lineX = MENU_CONTENT_X + 18 + tw;
      if (lineX < MENU_CONTENT_X + MENU_FULL_W) {
        canvas.drawFastHLine(lineX, sy + r.h / 2,
                             MENU_CONTENT_X + MENU_FULL_W - lineX,
                             hudCol(COLOR_BORDER, ng));
      }
    } else if (r.kind == MROW_DRIVE_SESSION) {
      drawDriveSessionBlock(sy);
    } else if (r.kind == MROW_PAIR) {
      if (r.leftItem >= 0) {
        drawMenuItem(st.menuTab, r.leftItem, MENU_CONTENT_X, sy, MENU_HALF_W,
                     r.h);
      }
      if (r.rightItem >= 0) {
        drawMenuItem(st.menuTab, r.rightItem, MENU_RIGHT_X, sy, MENU_HALF_W,
                     r.h);
      }
    } else if (r.kind == MROW_FULL || r.kind == MROW_SLIDER) {
      if (r.leftItem >= 0) {
        drawMenuItem(st.menuTab, r.leftItem, MENU_CONTENT_X, sy, MENU_FULL_W,
                     r.h);
      }
    }
  };

  const uint32_t cHash = calcMenuContentHash(st);
  const bool haveSurf =
      ensureMenuSurfBuf((uint16_t)max<int16_t>(1, lay.contentHeight));
  if (haveSurf) {
    const bool needRebuild =
        (!s_menuSurf.valid || s_menuSurf.tab != st.menuTab ||
         s_menuSurf.contentH != (uint16_t)lay.contentHeight ||
         s_menuSurf.contentHash != cHash);
    if (needRebuild) {
      // Render entire tab content ONCE into PSRAM surface in 450px bands
      const uint16_t *cBuf = (const uint16_t *)canvas.getBuffer();
      for (int bandY = 0; bandY < lay.contentHeight; bandY += SCREEN_HEIGHT) {
        const int bandH = min<int>(SCREEN_HEIGHT, lay.contentHeight - bandY);
        canvas.setClipRect(0, 0, SCREEN_WIDTH, bandH);
        canvas.fillRect(0, 0, SCREEN_WIDTH, bandH, COLOR_BG);
        for (uint8_t i = 0; i < lay.rowCount; i++) {
          const MenuRowDef &r = lay.rows[i];
          const int sy = (int)r.y - bandY;
          if (sy + (int)r.h <= 0 || sy >= bandH)
            continue;
          drawRowAt(r, sy);
        }
        canvas.clearClipRect();
        if (cBuf) {
          memcpy(s_menuSurf.buf + (size_t)bandY * SCREEN_WIDTH, cBuf,
                 (size_t)bandH * SCREEN_WIDTH * sizeof(uint16_t));
        }
      }
      s_menuSurf.valid = true;
      s_menuSurf.tab = st.menuTab;
      s_menuSurf.contentH = (uint16_t)lay.contentHeight;
      s_menuSurf.contentHash = cHash;
    }
    blitMenuScrollViewport((uint16_t *)canvas.getBuffer(), lay, scrollPx, maxS,
                           ng);
  } else {
    // Fallback if PSRAM is exhausted: clipped direct render
    canvas.setClipRect(0, viewTop, SCREEN_WIDTH, viewH);
    for (uint8_t i = 0; i < lay.rowCount; i++) {
      const MenuRowDef &r = lay.rows[i];
      const int sy = (int)viewTop + (int)r.y - (int)scrollPx;
      if (sy + (int)r.h < (int)viewTop || sy > (int)viewBot)
        continue;
      drawRowAt(r, sy);
    }
    canvas.clearClipRect();
    if (maxS > 2.0f) {
      const int trkY = viewTop + 4;
      const int trkH = viewH - 8;
      canvas.fillRoundRect(MENU_SCROLLBAR_X, trkY, 4, trkH, 2,
                           hudCol(PAL_SURFACE, ng));
      const float visFrac =
          constrain((float)viewH / (float)max<int16_t>(1, lay.contentHeight),
                    0.14f, 1.0f);
      const int thumbH = max(22, (int)lroundf((float)trkH * visFrac));
      const float prog = constrain(scrollY / maxS, 0.0f, 1.0f);
      const int thumbY = trkY + (int)lroundf((float)(trkH - thumbH) * prog);
      const uint16_t thumbCol =
          hudCol((s_menuScroll.dragging || fabsf(s_menuScroll.velY) > 15.0f)
                     ? COLOR_CYAN
                     : COLOR_GRAY,
                 ng);
      canvas.fillRoundRect(MENU_SCROLLBAR_X, thumbY, 4, thumbH, 2, thumbCol);
    }
  }

  // 2. Fixed Top Tab Bar (y=0..42)
  canvas.fillRect(0, 0, SCREEN_WIDTH, MENU_SEC_BAR_Y - 1, COLOR_BG);
  const char *tabs[4] = {isEs ? "MODOS" : "DRIVE", isEs ? "COCHE" : "CAR",
                         isEs ? "PANT." : "HUD", isEs ? "SIST." : "SYSTEM"};
  const MenuIconId tabIcons[4] = {MICON_FLAG, MICON_GAUGE, MICON_SLIDERS,
                                  MICON_GEAR};
  for (int t = 0; t < 4; t++) {
    const bool act = ((int)st.menuTab == t);
    const uint16_t tBg = hudCol(act ? COLOR_AMBER : COLOR_PANEL, ng);
    const uint16_t tFg = act ? COLOR_BG : hudCol(COLOR_GRAY, ng);
    const int tx0 = t * 128;
    canvas.fillRect(tx0, 0, 126, MENU_TAB_BAR_H, tBg);
    drawMenuIcon(canvas, tabIcons[t], tx0 + 15, 21, 7, tFg, tBg);
    const HudAaFont &tf = hudPickFitFont(FONT_UI_MD, tabs[t], 92);
    hudDrawAaText(canvas, tf, tabs[t], tx0 + 75,
                  (MENU_TAB_BAR_H - tf.capHeight) / 2, tFg, tBg, 1);
  }
  const uint16_t exBg = hudCol(COLOR_RED, ng);
  const char *exLbl = hudTr(STR_EXIT, lang);
  canvas.fillRect(512, 0, 88, MENU_TAB_BAR_H, exBg);
  const uint16_t exFg = hudCol(COLOR_WHITE, ng);
  canvas.drawLine(520, 15, 530, 25, exFg);
  canvas.drawLine(521, 15, 531, 25, exFg);
  canvas.drawLine(520, 25, 530, 15, exFg);
  canvas.drawLine(521, 25, 531, 15, exFg);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_LG, exLbl, 56), exLbl, 563,
                (MENU_TAB_BAR_H - FONT_UI_LG.capHeight) / 2, exFg, exBg, 1);
  canvas.drawFastHLine(0, 43, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));

  // 3. Slim Quick-Jump & Scroll-Spy Section Pill Bar (y=45..73)
  const uint8_t actSec = menuActiveSectionIdx(lay, scrollY);
  drawMenuSectionPillBar(st, lay, actSec, ng);

  // 4. Pinned Bottom Car Profile Switcher for CAR tab (y=376..428)
  if (st.menuTab == TAB_VEHICLE) {
    canvas.fillRect(0, MENU_VIEW_BOT_CAR + 1, SCREEN_WIDTH,
                    430 - (MENU_VIEW_BOT_CAR + 1), COLOR_BG);
    canvas.drawFastHLine(0, MENU_VIEW_BOT_CAR + 1, SCREEN_WIDTH,
                         hudCol(COLOR_BORDER, ng));
    const int by = 377, bh = 50;
    const int cw = 188, cGap = 8;
    for (uint8_t ci = 0; ci < CAR_PROFILE_COUNT; ci++) {
      const int cx = 10 + (int)ci * (cw + cGap);
      const bool isAct = (s_activeCarProfile == ci);
      const bool slotEv =
          isAct ? st.evMode
                : (s_carProfiles[ci].valid ? s_carProfiles[ci].evMode
                                           : (ci == 1));
      const uint16_t cBg = hudCol(
          isAct ? (slotEv ? COLOR_EMERALD_BG : COLOR_CYAN_BG) : COLOR_PANEL,
          ng);
      const uint16_t cBrd = hudCol(
          isAct ? (slotEv ? COLOR_EMERALD_BRIGHT : COLOR_CYAN) : COLOR_BORDER,
          ng);
      const uint16_t cFg = hudCol(
          isAct ? (slotEv ? COLOR_EMERALD_BRIGHT : COLOR_WHITE) : COLOR_GRAY,
          ng);
      canvas.fillRoundRect(cx, by, cw, bh, 8, cBg);
      canvas.drawRoundRect(cx, by, cw, bh, 8, cBrd);
      if (isAct) {
        canvas.drawRoundRect(cx + 1, by + 1, cw - 2, bh - 2, 7, cBrd);
      }
      char cLbl[16];
      snprintf(cLbl, sizeof(cLbl), "%s %u", isEs ? "COCHE" : "CAR",
               (unsigned)(ci + 1U));
      const char *cSub = slotEv ? "EV" : "ICE";
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, cLbl, cw - 12), cLbl,
                    cx + cw / 2, by + 7, cFg, cBg, 1);
      hudDrawAaText(canvas, FONT_UI_SM, cSub, cx + cw / 2, by + 31,
                    hudCol(isAct ? COLOR_AMBER : PAL_MUTED, ng), cBg, 1);
    }
  }

  // 5. Fixed Bottom Status Strip (y=431..449)
  canvas.drawFastHLine(0, 430, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));
  drawHudStatusStrip(st, 431, 19, COLOR_BG);

  s_menuSurf.lastSecIdx = actSec;
  s_menuSurf.lastBlitScrollPx = scrollPx;
  s_menuSurf.chromeSynced = true;
}

void renderTouchCalOverlay() {
  if (!s_canvasReady)
    return;
  canvas.fillScreen(COLOR_BG);
  // 1px outer frame to verify edge-to-edge bezel touch mapping
  canvas.drawRect(0, 0, SCREEN_WIDTH, SCREEN_HEIGHT, COLOR_BORDER);
  canvas.drawRect(10, 10, SCREEN_WIDTH - 20, SCREEN_HEIGHT - 20, 0x2104);

  auto drawCrosshair = [&](int16_t cx, int16_t cy, uint16_t col, bool holding) {
    canvas.drawCircle(cx, cy, holding ? 22 : 18, col);
    canvas.drawCircle(cx, cy, 8, COLOR_WHITE);
    canvas.drawLine(cx - 28, cy, cx + 28, cy, col);
    canvas.drawLine(cx, cy - 28, cx, cy + 28, col);
    canvas.fillCircle(cx, cy, 3, col);
  };

  const UiLang lang = S.uiLang;
  if (s_touchCalStep == 1 || s_touchCalStep == 2) {
    const int16_t tx =
        (s_touchCalStep == 1) ? TOUCH_CAL_PT0_X : TOUCH_CAL_PT1_X;
    const int16_t ty =
        (s_touchCalStep == 1) ? TOUCH_CAL_PT0_Y : TOUCH_CAL_PT1_Y;
    const bool holding =
        (!s_touchCalWaitRelease && s_touchCalTouchDown && s_touchCalAccN > 0);
    drawCrosshair(tx, ty, holding ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, holding);

    hudDrawAaText(canvas, FONT_UI_LG,
                  hudTr(s_touchCalStep == 1 ? STR_TCAL_1 : STR_TCAL_2, lang),
                  SCREEN_WIDTH / 2, 138, COLOR_WHITE, COLOR_BG, 1);
    const char *calHint = hudTr(
        s_touchCalWaitRelease
            ? STR_TCAL_LIFT
            : (holding ? STR_TCAL_HOLD
                       : (s_touchCalStep == 1 ? STR_TCAL_TL : STR_TCAL_BR)),
        lang);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, calHint, 540), calHint,
                  SCREEN_WIDTH / 2, 182,
                  holding ? COLOR_EMERALD_BRIGHT : COLOR_CYAN, COLOR_BG, 1);

    if (holding) {
      int pct = constrain((int)(s_touchCalAccN * 14U), 8, 100);
      canvas.drawRoundRect(180, 224, 240, 16, 6, COLOR_CYAN);
      canvas.fillRoundRect(182, 226, (236 * pct) / 100, 12, 5,
                           COLOR_EMERALD_BRIGHT);
    }

    char rawBuf[84];
    snprintf(rawBuf, sizeof(rawBuf), "RAW: %d, %d  |  CUR [%d..%d, %d..%d]",
             s_lastRawTouchX, s_lastRawTouchY, s_touchCal.xMin, s_touchCal.xMax,
             s_touchCal.yMin, s_touchCal.yMax);
    hudDrawAaText(canvas, FONT_UI_SM, rawBuf, SCREEN_WIDTH / 2, 268,
                  COLOR_MUTED, COLOR_BG, 1);

    // Place CANCEL away from whichever corner target is active
    const int bx = (s_touchCalStep == 1) ? 200 : 24;
    const int bw = (s_touchCalStep == 1) ? 200 : 156;
    canvas.fillRoundRect(bx, 386, bw, 46, 8, COLOR_PANEL);
    canvas.drawRoundRect(bx, 386, bw, 46, 8, COLOR_RED);
    hudDrawAaText(canvas, FONT_UI_MD, hudTr(STR_CANCEL, lang), bx + bw / 2, 398,
                  COLOR_RED, COLOR_PANEL, 1);
  } else {
    // Step 3: Live Verification & Test Crosshair
    drawCrosshair(SCREEN_WIDTH / 2, SCREEN_HEIGHT / 2, COLOR_AMBER, false);
    const char *verHdr = hudTr(STR_TCAL_VER, lang);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_LG, verHdr, 560), verHdr,
                  SCREEN_WIDTH / 2, 42, COLOR_EMERALD_BRIGHT, COLOR_BG, 1);

    char errBuf[20];
    if (s_touchCalLastErrPx >= 0) {
      snprintf(errBuf, sizeof(errBuf), "%dpx", s_touchCalLastErrPx);
    } else {
      snprintf(errBuf, sizeof(errBuf),
               lang == LANG_ES ? "TOCA (+) CENTRO" : "TAP (+) CENTER");
    }
    char calLine[80];
    snprintf(calLine, sizeof(calLine), "X[%d..%d]  Y[%d..%d]  |  %s: %s",
             s_touchCal.xMin, s_touchCal.xMax, s_touchCal.yMin, s_touchCal.yMax,
             lang == LANG_ES ? "ERR CENTRO" : "CENTER ERR", errBuf);
    hudDrawAaText(canvas, FONT_UI_SM, calLine, SCREEN_WIDTH / 2, 82,
                  COLOR_WHITE, COLOR_BG, 1);

    char coordLine[64];
    snprintf(coordLine, sizeof(coordLine), "RAW (%d, %d)  ->  %s (%d, %d)",
             s_lastRawTouchX, s_lastRawTouchY,
             lang == LANG_ES ? "PANTALLA" : "SCREEN", s_lastCalTouchX,
             s_lastCalTouchY);
    hudDrawAaText(canvas, FONT_UI_MD, coordLine, SCREEN_WIDTH / 2, 114,
                  COLOR_CYAN, COLOR_BG, 1);

    if (s_touchCalTouchDown && s_lastCalTouchX >= 0 && s_lastCalTouchY >= 0) {
      canvas.fillCircle(s_lastCalTouchX, s_lastCalTouchY, 9,
                        COLOR_EMERALD_BRIGHT);
      canvas.drawCircle(s_lastCalTouchX, s_lastCalTouchY, 16, COLOR_CYAN);
      canvas.drawLine(s_lastCalTouchX - 24, s_lastCalTouchY,
                      s_lastCalTouchX + 24, s_lastCalTouchY, COLOR_CYAN);
      canvas.drawLine(s_lastCalTouchX, s_lastCalTouchY - 24, s_lastCalTouchX,
                      s_lastCalTouchY + 24, COLOR_CYAN);
    }

    canvas.fillRoundRect(24, 386, 170, 46, 8, COLOR_PANEL);
    canvas.drawRoundRect(24, 386, 170, 46, 8, COLOR_AMBER);
    hudDrawAaText(canvas, FONT_UI_MD, hudTr(STR_REDO, lang), 109, 398,
                  COLOR_AMBER, COLOR_PANEL, 1);

    canvas.fillRoundRect(406, 386, 170, 46, 8, COLOR_EMERALD_BG);
    canvas.drawRoundRect(406, 386, 170, 46, 8, COLOR_EMERALD_BRIGHT);
    hudDrawAaText(canvas, FONT_UI_MD, hudTr(STR_SAVE_DONE, lang), 491, 398,
                  COLOR_EMERALD_BRIGHT, COLOR_EMERALD_BG, 1);
  }
}

void startImuCalibrationLocked() {
  s_imuCalStep = 1;
  s_imuCalCaptureReq = false;
  s_imuCalSampleReady = false;
  s_imuCalErrMsg[0] = '\0';
  s_imuCalErrUntilMs = 0;
  s_imuCalCandOrthoErr = 0.0f;
  S.menuOpen = false;
  S.bleOverlayOpen = false;
  S.pitOverlayOpen = false;
  S.gpsDebugOpen = false;
  S.timeslipOpen = false;
  S.screenIdleSec = 0.0f;
  AudioEngine::instance().enqueueTone(1650, 24, 0.24f, 1, 0, false);
}

static void commitImuOrientationLocked(const float newR[9], bool isCustom,
                                       const float *optGyroBias = nullptr) {
  if (isCustom && hud_pure::isValidImuRotMat(newR)) {
    memcpy(S.imuRotMat, newR, sizeof(S.imuRotMat));
    S.imuOrientCalOk = true;
  } else {
    hud_pure::setIdentityImuRotMat(S.imuRotMat);
    S.imuOrientCalOk = false;
  }
  portENTER_CRITICAL(&hudFastMux());
  memcpy(s_imuRotMatFast, S.imuRotMat, sizeof(s_imuRotMatFast));
  s_imuYawEst.reset();
  portEXIT_CRITICAL(&hudFastMux());

  S.imuMountYawDeg = 0.0f;
  S.imuYawLocked = false;
  s_lastSavedYawDeg = 0.0f;
  s_poseFusion.resetYawSignCal(-1.0f);
  s_lastSavedPoseYawSign = 0;
  if (optGyroBias) {
    S.imuGyroBiasX = constrain(optGyroBias[0], -0.25f, 0.25f);
    S.imuGyroBiasY = constrain(optGyroBias[1], -0.25f, 0.25f);
    S.imuGyroBiasZ = constrain(optGyroBias[2], -0.25f, 0.25f);
  }
  S.longG = S.latG = S.peakG = S.peakLongG = S.peakLatG = S.peakAccelG =
      S.peakBrakeG = S.peakLatMaxG = 0.0f;
  s_zeroImuReq = true;
  s_saveSettingsReq = true;
  s_imuCalStep = 0;
  s_imuCalCaptureReq = false;
  s_imuCalSampleReady = false;
  AudioEngine::instance().enqueueTone(2150, 32, 0.28f, 2, 45, false);
  showHudToast(S.uiLang == LANG_ES
                   ? (S.imuOrientCalOk ? "ORIENTACIÓN IMU GUARDADA"
                                       : "ORIENTACIÓN IMU: FÁBRICA")
                   : (S.imuOrientCalOk ? "IMU ORIENTATION SAVED"
                                       : "IMU ORIENTATION: FACTORY"),
               hudCol(COLOR_EMERALD_BRIGHT), 1400);
}

static void setImuCalErrorLocked(const char *enMsg, const char *esMsg) {
  strlcpy(s_imuCalErrMsg, (S.uiLang == LANG_ES) ? esMsg : enMsg,
          sizeof(s_imuCalErrMsg));
  s_imuCalErrUntilMs = millis() + 3500UL;
  AudioEngine::instance().enqueueTone(520, 65, 0.30f, 2, 40, false);
}

void processImuCalCaptureLocked() {
  if (!s_imuCalSampleReady || s_imuCalStep < 1 || s_imuCalStep > 3)
    return;
  s_imuCalSampleReady = false;

  float capA[3], capW[3], spreadG = 0.0f, maxW = 0.0f;
  portENTER_CRITICAL(&hudFastMux());
  memcpy(capA, s_imuCalCapA, sizeof(capA));
  memcpy(capW, s_imuCalCapW, sizeof(capW));
  spreadG = s_imuCalCapSpreadG;
  maxW = s_imuCalCapMaxW;
  portEXIT_CRITICAL(&hudFastMux());

  if (!S.imuOnline) {
    setImuCalErrorLocked("BMI088 OFFLINE", "BMI088 DESCONECTADO");
    return;
  }
  if (maxW > 0.20f || spreadG > 0.12f) {
    setImuCalErrorLocked("KEEP STILL — RETRY", "MANTÉN QUIETO — REINTENTA");
    return;
  }
  const float norm =
      hud_pure::ImuGravityFilter::hypot3(capA[0], capA[1], capA[2]);
  if (norm < 0.65f || norm > 1.35f || !isfinite(norm)) {
    setImuCalErrorLocked("BAD 1G SAMPLE — RETRY", "LECTURA 1G INVÁLIDA");
    return;
  }

  const uint8_t step = s_imuCalStep;
  memcpy(s_imuCalPoseA[step - 1], capA, sizeof(capA));
  if (step == 1) {
    memcpy(s_imuCalPoseW0, capW, sizeof(capW));
    s_imuCalErrMsg[0] = '\0';
    s_imuCalStep = 2;
    AudioEngine::instance().enqueueTone(1800, 26, 0.24f, 1, 0, false);
  } else if (step == 2) {
    const float n0 = hud_pure::ImuGravityFilter::hypot3(
        s_imuCalPoseA[0][0], s_imuCalPoseA[0][1], s_imuCalPoseA[0][2]);
    const float d =
        (s_imuCalPoseA[0][0] * capA[0] + s_imuCalPoseA[0][1] * capA[1] +
         s_imuCalPoseA[0][2] * capA[2]) /
        max(0.01f, n0 * norm);
    if (fabsf(d) >= 0.70f) {
      setImuCalErrorLocked("TILT >= 45 DEG (SCREEN UP)",
                           "INCLINA >= 45° (PANTALLA ARRIBA)");
      return;
    }
    s_imuCalErrMsg[0] = '\0';
    s_imuCalStep = 3;
    AudioEngine::instance().enqueueTone(1950, 26, 0.24f, 1, 0, false);
  } else if (step == 3) {
    float candR[9] = {};
    float oErr = 0.0f;
    const hud_pure::ImuOrientErr err = hud_pure::solveImuOrientation3Pose(
        s_imuCalPoseA[0], s_imuCalPoseA[1], s_imuCalPoseA[2], candR, &oErr);
    if (err == hud_pure::IMU_CAL_TOO_CLOSE) {
      setImuCalErrorLocked("TILT >= 45 DEG (RIGHT EDGE UP)",
                           "INCLINA >= 45° (BORDE DER. ARRIBA)");
      return;
    }
    if (err == hud_pure::IMU_CAL_WRONG_HAND) {
      setImuCalErrorLocked("WRONG EDGE — RIGHT SIDE UP!",
                           "LADO ERRÓNEO — PON DER. ARRIBA");
      return;
    }
    if (err != hud_pure::IMU_CAL_OK) {
      setImuCalErrorLocked("CAL SOLVE FAILED — RETRY",
                           "ERROR DE CÁLCULO — REINTENTA");
      return;
    }
    memcpy(s_imuCalCandR, candR, sizeof(candR));
    s_imuCalCandOrthoErr = oErr;
    hud_pure::applyImuRotMat(s_imuCalCandR, s_imuCalPoseW0[0],
                             s_imuCalPoseW0[1], s_imuCalPoseW0[2],
                             s_imuCalCandGyroBias[0], s_imuCalCandGyroBias[1],
                             s_imuCalCandGyroBias[2]);
    s_imuCalErrMsg[0] = '\0';
    s_imuCalStep = 4;
    AudioEngine::instance().enqueueTone(2150, 28, 0.28f, 2, 40, false);
  }
}

static void handleImuCalTapLocked(int16_t tx, int16_t ty) {
  if (s_imuCalCaptureReq)
    return;
  if (ty < 376) {
    if (s_imuCalStep >= 1 && s_imuCalStep <= 3 && tx >= 240 && ty >= 260) {
      s_imuCalErrMsg[0] = '\0';
      s_imuCalSampleReady = false;
      s_imuCalCaptureReq = true;
      AudioEngine::instance().enqueueTone(1500, 18, 0.20f, 1, 0, false);
    }
    return;
  }
  if (s_imuCalStep == 1) {
    if (tx < 154) {
      s_imuCalStep = 0;
      AudioEngine::instance().enqueueTone(1150, 20, 0.22f, 1, 0, false);
    } else if (tx < 332) {
      s_imuCalStep = 0;
      s_zeroImuReq = true;
      S.longG = S.latG = S.peakG = S.peakLongG = S.peakLatG = S.peakAccelG =
          S.peakBrakeG = S.peakLatMaxG = 0.0f;
      showHudToast(hudTr(STR_TOAST_IMU_ZEROED, S.uiLang), hudCol(COLOR_CYAN),
                   1000);
    } else {
      s_imuCalErrMsg[0] = '\0';
      s_imuCalSampleReady = false;
      s_imuCalCaptureReq = true;
      AudioEngine::instance().enqueueTone(1500, 18, 0.22f, 1, 0, false);
    }
  } else if (s_imuCalStep == 2 || s_imuCalStep == 3) {
    if (tx < 154) {
      s_imuCalStep = 0;
      AudioEngine::instance().enqueueTone(1150, 20, 0.22f, 1, 0, false);
    } else if (tx < 292) {
      s_imuCalStep--;
      s_imuCalErrMsg[0] = '\0';
      AudioEngine::instance().enqueueTone(1350, 18, 0.20f, 1, 0, false);
    } else {
      s_imuCalErrMsg[0] = '\0';
      s_imuCalSampleReady = false;
      s_imuCalCaptureReq = true;
      AudioEngine::instance().enqueueTone(1500, 18, 0.22f, 1, 0, false);
    }
  } else if (s_imuCalStep == 4) {
    if (tx < 154) {
      s_imuCalStep = 1;
      s_imuCalErrMsg[0] = '\0';
      AudioEngine::instance().enqueueTone(1450, 20, 0.22f, 1, 0, false);
    } else if (tx < 314) {
      float idR[9];
      hud_pure::setIdentityImuRotMat(idR);
      commitImuOrientationLocked(idR, false, nullptr);
    } else {
      commitImuOrientationLocked(s_imuCalCandR, true, s_imuCalCandGyroBias);
    }
  }
}

void renderImuCalOverlay(const HUDState &hs) {
  const UiLang lang = hs.uiLang;
  const bool isEs = (lang == LANG_ES);
  canvas.fillScreen(COLOR_BG);

  // Header bar (y=0..46)
  canvas.fillRect(0, 0, SCREEN_WIDTH, 44, COLOR_PANEL);
  canvas.drawFastHLine(0, 44, SCREEN_WIDTH, COLOR_BORDER);
  hudDrawAaText(canvas, FONT_UI_MD,
                isEs ? "CALIBRACIÓN ORIENTACIÓN IMU" : "IMU ORIENTATION CAL",
                14, 13, COLOR_WHITE, COLOR_PANEL, 0);
  const char *stepTag =
      (s_imuCalStep == 1)
          ? (isEs ? "PASO 1/3 · NORMAL" : "1/3 · UPRIGHT")
          : ((s_imuCalStep == 2)
                 ? (isEs ? "PASO 2/3 · PANTALLA" : "2/3 · SCREEN UP")
                 : ((s_imuCalStep == 3)
                        ? (isEs ? "PASO 3/3 · DERECHA" : "3/3 · RIGHT UP")
                        : (isEs ? "4/4 · VERIFICAR" : "4/4 · VERIFY")));
  const uint16_t stepBg =
      (s_imuCalStep == 4) ? COLOR_EMERALD_BG : COLOR_CYAN_BG;
  const uint16_t stepCol =
      (s_imuCalStep == 4) ? COLOR_EMERALD_BRIGHT : COLOR_CYAN;
  canvas.fillRoundRect(416, 7, 172, 30, 6, stepBg);
  canvas.drawRoundRect(416, 7, 172, 30, 6, stepCol);
  hudDrawAaText(canvas, FONT_UI_SM, stepTag, 502, 16, stepCol, stepBg, 1);

  float rawA[3], rawW[3];
  portENTER_CRITICAL(&hudFastMux());
  memcpy(rawA, s_imuCalLiveRawA, sizeof(rawA));
  memcpy(rawW, s_imuCalLiveRawW, sizeof(rawW));
  portEXIT_CRITICAL(&hudFastMux());
  const float rawNorm =
      hud_pure::ImuGravityFilter::hypot3(rawA[0], rawA[1], rawA[2]);
  const float rawWMag =
      hud_pure::ImuGravityFilter::hypot3(rawW[0], rawW[1], rawW[2]);
  const bool isStill = (rawWMag < 0.08f && rawNorm > 0.80f && rawNorm < 1.20f);

  if (s_imuCalStep >= 1 && s_imuCalStep <= 3) {
    // Left card: visual pose illustration
    canvas.fillRoundRect(14, 54, 216, 320, 8, COLOR_PANEL);
    canvas.drawRoundRect(14, 54, 216, 320, 8, COLOR_BORDER);
    const int cx = 122, cy = 200;
    // Gravity "UP" reference arrow (top of card)
    hudDrawAaText(canvas, FONT_UI_SUB, isEs ? "CIELO / ARRIBA" : "UP (SKY)", cx,
                  66, COLOR_EMERALD_BRIGHT, COLOR_PANEL, 1);
    canvas.drawLine(cx, 122, cx, 84, COLOR_EMERALD_BRIGHT);
    canvas.fillTriangle(cx, 78, cx - 7, 90, cx + 7, 90, COLOR_EMERALD_BRIGHT);
    if (s_imuCalStep == 1) {
      // Upright vertical face-on view
      canvas.fillRoundRect(cx - 64, cy - 38, 128, 84, 8, COLOR_BG);
      canvas.drawRoundRect(cx - 64, cy - 38, 128, 84, 8, COLOR_CYAN);
      canvas.fillRect(cx - 56, cy - 30, 112, 68, COLOR_CYAN_BG);
      hudDrawAaText(canvas, FONT_UI_SM, "AMOLED", cx, cy - 6, COLOR_CYAN,
                    COLOR_CYAN_BG, 1);
      canvas.fillRect(cx - 32, cy - 42, 64, 5, COLOR_EMERALD_BRIGHT);
      hudDrawAaText(canvas, FONT_UI_SUB,
                    isEs ? "BORDE SUP. ARRIBA" : "TOP EDGE UP", cx, cy + 58,
                    COLOR_WHITE, COLOR_PANEL, 1);
    } else if (s_imuCalStep == 2) {
      // Lying flat on back, AMOLED facing ceiling
      canvas.fillRoundRect(cx - 72, cy + 4, 144, 34, 6, COLOR_BG);
      canvas.drawRoundRect(cx - 72, cy + 4, 144, 34, 6, COLOR_BORDER);
      canvas.fillRect(cx - 64, cy + 2, 128, 8, COLOR_CYAN);
      hudDrawAaText(canvas, FONT_UI_SM, "AMOLED", cx, cy - 16, COLOR_CYAN,
                    COLOR_PANEL, 1);
      hudDrawAaText(canvas, FONT_UI_SUB,
                    isEs ? "PANTALLA AL TECHO" : "SCREEN FACING UP", cx,
                    cy + 58, COLOR_WHITE, COLOR_PANEL, 1);
    } else {
      // Standing on left edge, right side facing ceiling
      canvas.fillRoundRect(cx - 26, cy - 52, 52, 108, 6, COLOR_BG);
      canvas.drawRoundRect(cx - 26, cy - 52, 52, 108, 6, COLOR_BORDER);
      canvas.fillRect(cx - 28, cy - 44, 6, 92, COLOR_CYAN);
      canvas.fillRect(cx - 20, cy - 55, 40, 6, COLOR_EMERALD_BRIGHT);
      hudDrawAaText(canvas, FONT_UI_SM, isEs ? "DER" : "RGT", cx + 4, cy - 6,
                    COLOR_EMERALD_BRIGHT, COLOR_BG, 1);
      hudDrawAaText(canvas, FONT_UI_SUB,
                    isEs ? "BORDE DER. ARRIBA" : "RIGHT EDGE UP", cx, cy + 68,
                    COLOR_WHITE, COLOR_PANEL, 1);
    }
    hudDrawAaText(canvas, FONT_UI_SUB,
                  isEs ? "(aprox. basta)" : "(approx. angle OK)", cx, 352,
                  COLOR_GRAY, COLOR_PANEL, 1);

    // Right card: instructions + live sensor readout
    canvas.fillRoundRect(242, 54, 344, 320, 8, COLOR_PANEL);
    canvas.drawRoundRect(242, 54, 344, 320, 8, COLOR_BORDER);
    const char *title =
        (s_imuCalStep == 1)
            ? (isEs ? "1. POSICIÓN NORMAL DE CONDUCCIÓN"
                    : "1. NORMAL DRIVING MOUNT")
            : ((s_imuCalStep == 2) ? (isEs ? "2. TUMBADO PANTALLA ARRIBA"
                                           : "2. LAY SCREEN FACING UP")
                                   : (isEs ? "3. DE LADO (DERECHA ARRIBA)"
                                           : "3. REST RIGHT EDGE UP"));
    const char *desc1 =
        (s_imuCalStep == 1)
            ? (isEs ? "Coloca el HUD derecho en su"
                    : "Hold or rest HUD upright in")
            : ((s_imuCalStep == 2) ? (isEs ? "Apoya la parte trasera plana"
                                           : "Lay back of case flat so the")
                                   : (isEs ? "Apoya el borde izquierdo abajo"
                                           : "Stand box on its left side so"));
    const char *desc2 =
        (s_imuCalStep == 1)
            ? (isEs ? "orientación de montaje real."
                    : "its normal driving orientation.")
            : ((s_imuCalStep == 2)
                   ? (isEs ? "con la pantalla mirando al techo."
                           : "AMOLED faces the ceiling.")
                   : (isEs ? "con el lado derecho mirando arriba."
                           : "the RIGHT edge points up."));
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, title, 320), title, 256,
                  68, COLOR_CYAN, COLOR_PANEL, 0);
    hudDrawAaText(canvas, FONT_UI_SM, desc1, 256, 102, COLOR_WHITE, COLOR_PANEL,
                  0);
    hudDrawAaText(canvas, FONT_UI_SM, desc2, 256, 124, COLOR_WHITE, COLOR_PANEL,
                  0);

    // Raw BMI088 Telemetry Box
    canvas.fillRoundRect(256, 158, 316, 106, 6, COLOR_BG);
    canvas.drawRoundRect(256, 158, 316, 106, 6, COLOR_BORDER);
    char rBuf[48];
    snprintf(rBuf, sizeof(rBuf), "RAW A: %+.2f  %+.2f  %+.2f g",
             (double)rawA[0], (double)rawA[1], (double)rawA[2]);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, rBuf, 300), rBuf, 266, 172,
                  COLOR_WHITE, COLOR_BG, 0);
    snprintf(rBuf, sizeof(rBuf), "|a|=%.3fg   |w|=%.2f dps", (double)rawNorm,
             (double)(rawWMag * 57.2958f));
    hudDrawAaText(canvas, FONT_UI_SM, rBuf, 266, 198, COLOR_CYAN, COLOR_BG, 0);

    const uint16_t stBg = s_imuCalCaptureReq
                              ? COLOR_AMBER_BG
                              : (isStill ? COLOR_EMERALD_BG : COLOR_AMBER_BG);
    const uint16_t stCol = s_imuCalCaptureReq
                               ? COLOR_AMBER
                               : (isStill ? COLOR_EMERALD_BRIGHT : COLOR_AMBER);
    const char *stTxt =
        s_imuCalCaptureReq
            ? (isEs ? "CAPTURANDO 64 MUESTRAS..." : "SAMPLING 64 FRAMES...")
            : (!hs.imuOnline ? "BMI088 OFFLINE"
                             : (isStill ? (isEs ? "QUIETO · LISTO PARA CAPTURAR"
                                                : "STILL · READY TO CAPTURE")
                                        : (isEs ? "MOVIENDO · MANTÉN QUIETO"
                                                : "MOVING · HOLD STEADY")));
    canvas.fillRoundRect(266, 224, 296, 30, 5, stBg);
    canvas.drawRoundRect(266, 224, 296, 30, 5, stCol);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, stTxt, 286), stTxt, 414,
                  233, stCol, stBg, 1);

    // Inline error banner or tip (y=276..362)
    if (s_imuCalErrMsg[0] && millis() < s_imuCalErrUntilMs) {
      canvas.fillRoundRect(256, 280, 316, 44, 6, COLOR_RED_BG);
      canvas.drawRoundRect(256, 280, 316, 44, 6, COLOR_RED);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, s_imuCalErrMsg, 304),
                    s_imuCalErrMsg, 414, 296, COLOR_RED, COLOR_RED_BG, 1);
    } else {
      hudDrawAaText(canvas, FONT_UI_SUB,
                    isEs ? "Pulsa CAPTURAR (o BOTÓN 2/3) sin mover"
                         : "Tap CAPTURE (or press BTN 2/3) while still",
                    414, 300, COLOR_GRAY, COLOR_PANEL, 1);
    }

    // Bottom action buttons (y=386..436)
    canvas.fillRoundRect(14, 386, 134, 50, 8, COLOR_PANEL);
    canvas.drawRoundRect(14, 386, 134, 50, 8, COLOR_RED);
    hudDrawAaText(canvas, FONT_UI_SM, isEs ? "CANCELAR" : "CANCEL", 81, 405,
                  COLOR_RED, COLOR_PANEL, 1);

    if (s_imuCalStep == 1) {
      canvas.fillRoundRect(160, 386, 166, 50, 8, COLOR_PANEL);
      canvas.drawRoundRect(160, 386, 166, 50, 8, COLOR_AMBER);
      hudDrawAaText(canvas, FONT_UI_SM, isEs ? "CERO RÁPIDO" : "QUICK ZERO",
                    243, 405, COLOR_AMBER, COLOR_PANEL, 1);
      canvas.fillRoundRect(338, 386, 248, 50, 8, COLOR_CYAN_BG);
      canvas.drawRoundRect(338, 386, 248, 50, 8, COLOR_CYAN);
      hudDrawAaText(canvas, FONT_UI_MD,
                    s_imuCalCaptureReq
                        ? (isEs ? "LEYENDO..." : "SAMPLING...")
                        : (isEs ? "CAPTURAR 1/3" : "CAPTURE 1/3"),
                    462, 402, COLOR_CYAN, COLOR_CYAN_BG, 1);
    } else {
      canvas.fillRoundRect(160, 386, 126, 50, 8, COLOR_PANEL);
      canvas.drawRoundRect(160, 386, 126, 50, 8, COLOR_BORDER);
      hudDrawAaText(canvas, FONT_UI_SM, isEs ? "ATRÁS" : "BACK", 223, 405,
                    COLOR_WHITE, COLOR_PANEL, 1);
      char capLbl[20];
      snprintf(capLbl, sizeof(capLbl),
               s_imuCalCaptureReq ? (isEs ? "LEYENDO..." : "SAMPLING...")
                                  : (isEs ? "CAPTURAR %u/3" : "CAPTURE %u/3"),
               (unsigned)s_imuCalStep);
      canvas.fillRoundRect(298, 386, 288, 50, 8, COLOR_CYAN_BG);
      canvas.drawRoundRect(298, 386, 288, 50, 8, COLOR_CYAN);
      hudDrawAaText(canvas, FONT_UI_MD, capLbl, 442, 402, COLOR_CYAN,
                    COLOR_CYAN_BG, 1);
    }
  } else {
    // Step 4: Live Preview & Save
    float bAx = 0.0f, bAy = 0.0f, bAz = 1.0f;
    float bWx = 0.0f, bWy = 0.0f, bWz = 0.0f;
    hud_pure::applyImuRotMat(s_imuCalCandR, rawA[0], rawA[1], rawA[2], bAx, bAy,
                             bAz);
    hud_pure::applyImuRotMat(s_imuCalCandR, rawW[0], rawW[1], rawW[2], bWx, bWy,
                             bWz);
    const float wYawDps = (bWz - s_imuCalCandGyroBias[2]) * 57.2958f;
    const float tiltDeg =
        acosf(hud_pure::ImuGravityFilter::clampf(bAz, -1.0f, 1.0f)) * 57.2958f;

    // Left panel: Live G-ball verify radar
    canvas.fillRoundRect(14, 54, 250, 320, 8, COLOR_PANEL);
    canvas.drawRoundRect(14, 54, 250, 320, 8, COLOR_BORDER);
    const int cx = 139, cy = 208, R = 96;
    canvas.fillCircle(cx, cy, R, COLOR_BG);
    canvas.drawCircle(cx, cy, R, COLOR_BORDER);
    canvas.drawCircle(cx, cy, R / 2, COLOR_DARK_GRAY);
    canvas.drawFastHLine(cx - R, cy, R * 2, COLOR_BORDER);
    canvas.drawFastVLine(cx, cy - R, R * 2, COLOR_BORDER);
    hudDrawAaText(canvas, FONT_UI_SUB, "BRK+", cx, cy - R - 16, COLOR_CYAN,
                  COLOR_PANEL, 1);
    hudDrawAaText(canvas, FONT_UI_SUB, "ACC-", cx, cy + R + 6,
                  COLOR_EMERALD_BRIGHT, COLOR_PANEL, 1);
    hudDrawAaText(canvas, FONT_UI_SUB, "L", cx - R - 12, cy - 5, COLOR_WHITE,
                  COLOR_PANEL, 1);
    hudDrawAaText(canvas, FONT_UI_SUB, "R", cx + R + 12, cy - 5, COLOR_WHITE,
                  COLOR_PANEL, 1);
    int px = cx + constrain((int)lroundf(bAy * (float)R), -R + 8, R - 8);
    int py = cy - constrain((int)lroundf(bAx * (float)R), -R + 8, R - 8);
    canvas.fillCircle(px, py, 10, COLOR_EMERALD_BRIGHT);
    canvas.drawCircle(px, py, 12, COLOR_WHITE);
    hudDrawAaText(canvas, FONT_UI_SUB,
                  isEs ? "Inclina para probar L/R/BRK/ACC"
                       : "Tilt HUD to verify L/R/BRK/ACC",
                  cx, 350, COLOR_GRAY, COLOR_PANEL, 1);

    // Right panel: Solved axis map + live components
    canvas.fillRoundRect(276, 54, 310, 320, 8, COLOR_PANEL);
    canvas.drawRoundRect(276, 54, 310, 320, 8, COLOR_BORDER);
    char mapBuf[32];
    hud_pure::formatImuAxisMap(s_imuCalCandR, mapBuf, sizeof(mapBuf));
    hudDrawAaText(canvas, FONT_UI_SUB,
                  isEs ? "MAPA RESUELTO" : "SOLVED AXIS MAP", 290, 68,
                  COLOR_GRAY, COLOR_PANEL, 0);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, mapBuf, 282), mapBuf, 290,
                  88, COLOR_EMERALD_BRIGHT, COLOR_PANEL, 0);

    char vBuf[44];
    snprintf(vBuf, sizeof(vBuf),
             isEs ? "ERROR ORTO: %.1f deg" : "ORTHO ERR: %.1f deg",
             (double)s_imuCalCandOrthoErr);
    hudDrawAaText(canvas, FONT_UI_SM, vBuf, 290, 122,
                  (s_imuCalCandOrthoErr < 12.0f) ? COLOR_CYAN : COLOR_AMBER,
                  COLOR_PANEL, 0);

    canvas.fillRoundRect(290, 152, 282, 168, 6, COLOR_BG);
    canvas.drawRoundRect(290, 152, 282, 168, 6, COLOR_BORDER);
    snprintf(vBuf, sizeof(vBuf), "LONG (X): %+.2fg", (double)bAx);
    hudDrawAaText(canvas, FONT_UI_SM, vBuf, 304, 168, COLOR_WHITE, COLOR_BG, 0);
    snprintf(vBuf, sizeof(vBuf), "LAT  (Y): %+.2fg", (double)bAy);
    hudDrawAaText(canvas, FONT_UI_SM, vBuf, 304, 196, COLOR_WHITE, COLOR_BG, 0);
    snprintf(vBuf, sizeof(vBuf), "UP   (Z): %+.2fg", (double)bAz);
    hudDrawAaText(canvas, FONT_UI_SM, vBuf, 304, 224,
                  (bAz > 0.7f) ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, COLOR_BG,
                  0);
    snprintf(vBuf, sizeof(vBuf), "TILT: %.1f deg   YAW: %+.1f", (double)tiltDeg,
             (double)wYawDps);
    hudDrawAaText(canvas, FONT_UI_SM, vBuf, 304, 256, COLOR_CYAN, COLOR_BG, 0);
    snprintf(vBuf, sizeof(vBuf), "GYRO B: %.2f,%.2f,%.2f",
             (double)s_imuCalCandGyroBias[0], (double)s_imuCalCandGyroBias[1],
             (double)s_imuCalCandGyroBias[2]);
    hudDrawAaText(canvas, FONT_UI_SUB, vBuf, 304, 290, COLOR_GRAY, COLOR_BG, 0);

    hudDrawAaText(canvas, FONT_UI_SUB,
                  isEs ? "Arriba debe dar Z=+1.00g y TILT~0°"
                       : "Upright should read UP(Z)=+1.00g, TILT~0",
                  431, 344, COLOR_GRAY, COLOR_PANEL, 1);

    // Step 4 buttons (y=386..436)
    canvas.fillRoundRect(14, 386, 134, 50, 8, COLOR_PANEL);
    canvas.drawRoundRect(14, 386, 134, 50, 8, COLOR_AMBER);
    hudDrawAaText(canvas, FONT_UI_SM, isEs ? "REPETIR" : "REDO", 81, 405,
                  COLOR_AMBER, COLOR_PANEL, 1);

    canvas.fillRoundRect(160, 386, 148, 50, 8, COLOR_PANEL);
    canvas.drawRoundRect(160, 386, 148, 50, 8, COLOR_BORDER);
    hudDrawAaText(canvas, FONT_UI_SM, isEs ? "FÁBRICA" : "FACTORY", 234, 405,
                  COLOR_WHITE, COLOR_PANEL, 1);

    canvas.fillRoundRect(320, 386, 266, 50, 8, COLOR_EMERALD_BG);
    canvas.drawRoundRect(320, 386, 266, 50, 8, COLOR_EMERALD_BRIGHT);
    hudDrawAaText(canvas, FONT_UI_MD,
                  isEs ? "GUARDAR Y APLICAR" : "SAVE & APPLY", 453, 402,
                  COLOR_EMERALD_BRIGHT, COLOR_EMERALD_BG, 1);
  }
}

// ============================================================================
// DIODE-MATRIX BUTTON SCANNER & CAPACITIVE TOUCH INPUT
// ============================================================================
static bool cancelSleepOrFaultBannerLocked() {
  if (S.ignSleepActive) {
    S.ignSleepActive = false;
    S.ignSleepDismissed = true;
    S.ignSleepRemSec = 0.0f;
    showHudToast(S.uiLang == LANG_ES ? "AUTO-REPOSO CANCELADO"
                                     : "AUTO-SLEEP CANCELED",
                 COLOR_CYAN, 1100);
    return true;
  }
  if (!S.faultBannerDismissed) {
    S.faultBannerDismissed = true;
    showHudToast(S.uiLang == LANG_ES ? "AVISO REINICIO CERRADO"
                                     : "RESET NOTICE DISMISSED",
                 COLOR_CYAN, 900);
    return true;
  }
  if (S.farFromTrackWarn && !S.farFromTrackDismissed && !S.menuOpen &&
      !S.bleOverlayOpen && !S.pitOverlayOpen && !S.gpsDebugOpen &&
      !S.alarmPopupVisible && !S.timeslipOpen && S.activeView <= 3) {
    S.farFromTrackDismissed = true;
    showHudToast(S.uiLang == LANG_ES ? "AVISO DISTANCIA CERRADO"
                                     : "FAR TRACK WARN DISMISSED",
                 COLOR_AMBER, 900);
    return true;
  }
  return false;
}

static void hudSetGnssRateModeLocked(GnssRateMode mode, bool showToast = true) {
  S.gnssRateMode = mode;
  s_saveSettingsReq = true;
  if (!showToast)
    return;
  if (mode == GNSS_RATE_10HZ) {
    showHudToast("GNSS: MAN 10Hz ACQ", hudCol(COLOR_CYAN), 1100);
  } else if (mode == GNSS_RATE_18HZ) {
    showHudToast("GNSS: MAN 18Hz DRV", hudCol(COLOR_AMBER), 1100);
  } else {
    showHudToast(S.uiLang == LANG_ES ? "GNSS: AUTO (10/18Hz)"
                                     : "GNSS: AUTO (10/18Hz)",
                 hudCol(COLOR_EMERALD), 1100);
  }
}

static inline int hudMenuMaxItems(MenuTab tab) {
  if (tab == TAB_STAGES)
    return DRV_ITEM_COUNT;
  if (tab == TAB_VEHICLE)
    return VEH_MENU_TOTAL_ITEMS;
  if (tab == TAB_HUD)
    return HUD_ITEM_COUNT;
  return SYS_ITEM_COUNT;
}

static void hudSetAudioVolumeLocked(int newPct, bool playPreview = true) {
  uint8_t clamped = (uint8_t)constrain(newPct, 0, 100);
  S.audioVolumePct = clamped;
  if (clamped > 0) {
    S.lastNonZeroVolPct = clamped;
    if (S.audioMode == AUDIO_MUTED)
      S.audioMode = AUDIO_ALL_ON;
  } else {
    AudioEngine::instance().stopAll();
  }
  s_saveSettingsReq = true;
  if (clamped == 0) {
    showHudToast(S.uiLang == LANG_ES ? "ALTAVOZ 0% (SILENCIO)"
                                     : "SPK VOLUME 0% (SILENT)",
                 hudCol(COLOR_RED), 900);
  } else {
    char msg[24];
    snprintf(msg, sizeof(msg),
             S.uiLang == LANG_ES ? "VOLUMEN %u%%" : "SPEAKER VOL %u%%",
             (unsigned)clamped);
    showHudToast(msg, hudCol(COLOR_EMERALD), 850);
    if (playPreview && S.audioMode != AUDIO_MUTED)
      AudioEngine::instance().playVolumePreviewBeep();
  }
}

static void hudCycleVolumePresetLocked() {
  static const uint8_t kVolPresets[] = {100, 75, 50, 25, 0};
  uint8_t nextVol = 100;
  for (uint8_t p : kVolPresets) {
    if (p < S.audioVolumePct) {
      nextVol = p;
      break;
    }
  }
  hudSetAudioVolumeLocked(nextVol, true);
}

static void hudSetOledBrightLocked(int newPct, bool toastOn = true) {
  uint8_t clamped = (uint8_t)constrain(newPct, 5, 100);
  S.lowBattAutoDimmed = false;
  S.scrBrightPct = clamped;
  S.savedScrBrightPct = clamped;
  s_saveSettingsReq = true;
  if (toastOn) {
    char msg[24];
    snprintf(msg, sizeof(msg),
             S.uiLang == LANG_ES ? "BRILLO OLED %u%%" : "OLED BRIGHT %u%%",
             (unsigned)clamped);
    showHudToast(msg, hudCol(COLOR_CYAN), 800);
  }
}

static void hudCycleOledBrightPresetLocked() {
  static const uint8_t kOledPresets[] = {100, 75, 50, 25, 10};
  uint8_t nextBrt = 100;
  for (uint8_t p : kOledPresets) {
    if (p < S.scrBrightPct) {
      nextBrt = p;
      break;
    }
  }
  hudSetOledBrightLocked(nextBrt, true);
}

static void hudSetLedBrightLocked(int newPct, bool toastOn = true) {
  uint8_t clamped = (uint8_t)constrain(newPct, 0, 100);
  S.ledBrightPct = clamped;
  S.ledPreviewTimerSec = 0.9f;
  s_saveSettingsReq = true;
  if (toastOn) {
    if (clamped == 0) {
      showHudToast(S.uiLang == LANG_ES ? "LEDS 0% (APAGADOS)"
                                       : "LED BRIGHT 0% (OFF)",
                   hudCol(COLOR_RED), 850);
    } else {
      char msg[24];
      snprintf(msg, sizeof(msg),
               S.uiLang == LANG_ES ? "BRILLO LEDS %u%%" : "LED BRIGHT %u%%",
               (unsigned)clamped);
      showHudToast(msg, hudCol(COLOR_AMBER), 800);
    }
  }
}

static void hudCycleLedBrightPresetLocked() {
  static const uint8_t kLedPresets[] = {100, 75, 50, 25, 0};
  uint8_t nextLed = 100;
  for (uint8_t p : kLedPresets) {
    if (p < S.ledBrightPct) {
      nextLed = p;
      break;
    }
  }
  hudSetLedBrightLocked(nextLed, true);
}

static void hudSetEvDriveKwLocked(int newKw, bool toastOn = true) {
  uint16_t snapped = (uint16_t)constrain(((newKw + 5) / 10) * 10, 50, 800);
  S.evMaxDriveKw = snapped;
  s_saveSettingsReq = true;
  if (toastOn) {
    char msg[28];
    snprintf(msg, sizeof(msg),
             S.uiLang == LANG_ES ? "POTENCIA EV: %u kW" : "EV DRIVE: %u kW",
             (unsigned)snapped);
    showHudToast(msg, hudCol(COLOR_EMERALD), 850);
  }
}

static void hudSetEvRegenKwLocked(int newKw, bool toastOn = true) {
  uint16_t snapped = (uint16_t)constrain(((newKw + 2) / 5) * 5, 20, 300);
  S.evMaxRegenKw = snapped;
  s_saveSettingsReq = true;
  if (toastOn) {
    char msg[28];
    snprintf(msg, sizeof(msg),
             S.uiLang == LANG_ES ? "REGEN EV: %u kW" : "EV REGEN: %u kW",
             (unsigned)snapped);
    showHudToast(msg, hudCol(COLOR_CYAN), 850);
  }
}

static void hudSetEvMassKgLocked(int newKg, bool toastOn = true) {
  uint16_t snapped = hud_granular::clampEvMassKg(newKg);
  S.evMassKg = snapped;
  S.evPeakDriveKw = 0.0f;
  S.evPeakRegenKw = 0.0f;
  computeEvPowerAndBraking(S.longG, S.speedKph, false);
  s_saveSettingsReq = true;
  if (toastOn) {
    char msg[28];
    snprintf(msg, sizeof(msg),
             S.uiLang == LANG_ES ? "MASA EV: %u kg" : "EV MASS: %u kg",
             (unsigned)snapped);
    showHudToast(msg, hudCol(COLOR_EMERALD), 850);
  }
}

static void hudSetCodriverLeadTenthsLocked(int newTenths, bool toastOn = true) {
  int c = constrain(newTenths, 15, 45);
  c = 15 + ((c - 15 + 1) / 2) * 2;
  g_granularCfg.codriverLookaheadTenths = (uint8_t)constrain(c, 15, 45);
  S.codriverTiming = hud_granular::legacyCodriverTimingBucket(
      g_granularCfg.codriverLookaheadTenths);
  s_saveGranularReq = true;
  s_saveSettingsReq = true;
  if (toastOn) {
    char msg[28];
    snprintf(msg, sizeof(msg),
             S.uiLang == LANG_ES ? "COPILOTO: %.1fs" : "CO-DRIVER: %.1fs",
             (double)g_granularCfg.codriverLookaheadTenths * 0.1);
    showHudToast(msg, hudCol(COLOR_CYAN), 850);
  }
}

static void hudSetLedHwCapPctLocked(int newPct, bool toastOn = true) {
  int c = constrain(newPct, 30, 100);
  c = ((c + 2) / 5) * 5;
  g_granularCfg.ledHwCapPct = (uint8_t)constrain(c, 30, 100);
  ledBus.setHardwareCurrentCapPct(g_granularCfg.ledHwCapPct);
  S.ledPreviewTimerSec = 0.9f;
  s_saveGranularReq = true;
  if (toastOn) {
    char msg[32];
    snprintf(msg, sizeof(msg),
             S.uiLang == LANG_ES ? "LÍM. LED HW: %u%%" : "LED HW CAP: %u%%",
             (unsigned)g_granularCfg.ledHwCapPct);
    showHudToast(
        msg,
        hudCol(g_granularCfg.ledHwCapPct > 75 ? COLOR_AMBER : COLOR_EMERALD),
        850);
  }
}

static void hudSetRedlineRpmLocked(int newRpm, bool toastOn = true) {
  uint16_t snapped =
      (uint16_t)constrain(((newRpm + 125) / 250) * 250, 4500, 11000);
  S.redlineRpm = snapped;
  S.shiftStartRpm = (uint16_t)lroundf((float)S.redlineRpm *
                                      ((float)S.shiftStartPct / 100.0f));
  s_saveSettingsReq = true;
  if (toastOn) {
    char msg[28];
    snprintf(msg, sizeof(msg),
             S.uiLang == LANG_ES ? "CORTE: %u RPM" : "REDLINE: %u RPM",
             (unsigned)snapped);
    showHudToast(msg, hudCol(COLOR_AMBER), 850);
  }
}

static void hudSetShiftStartPctLocked(int newPct, bool toastOn = true) {
  uint8_t snapped = (uint8_t)constrain(((newPct + 1) / 2) * 2, 70, 94);
  S.shiftStartPct = snapped;
  S.shiftStartRpm = (uint16_t)lroundf((float)S.redlineRpm *
                                      ((float)S.shiftStartPct / 100.0f));
  s_saveSettingsReq = true;
  if (toastOn) {
    char msg[28];
    snprintf(msg, sizeof(msg),
             S.uiLang == LANG_ES ? "CAMBIO: %u%% (%u)" : "SHIFT: %u%% (%u)",
             (unsigned)snapped, (unsigned)S.shiftStartRpm);
    showHudToast(msg, hudCol(COLOR_CYAN), 850);
  }
}

static void hudCycleGMeterRangeLocked() {
  static const float kRanges[5] = {1.0f, 1.5f, 2.0f, 2.5f, 3.0f};
  uint8_t nextIdx = 0;
  for (uint8_t i = 0; i < 5; i++) {
    if (fabsf(S.gMeterRangeG - kRanges[i]) < 0.08f) {
      nextIdx = (i + 1U) % 5U;
      break;
    }
  }
  S.gMeterRangeG = kRanges[nextIdx];
  s_saveSettingsReq = true;
  char msg[28];
  snprintf(msg, sizeof(msg),
           S.uiLang == LANG_ES ? "RANGO G: %.1f G" : "G-METER: %.1f G",
           (double)S.gMeterRangeG);
  showHudToast(msg, hudCol(COLOR_CYAN), 950);
}

static void hudCycleDeltaScaleLocked() {
  static const float kScales[6] = {0.0f, 0.5f, 1.0f, 2.0f, 3.0f, 5.0f};
  uint8_t nextIdx = 0;
  for (uint8_t i = 0; i < 6; i++) {
    if (fabsf(S.deltaScaleSec - kScales[i]) < 0.08f) {
      nextIdx = (i + 1U) % 6U;
      break;
    }
  }
  S.deltaScaleSec = kScales[nextIdx];
  s_saveSettingsReq = true;
  char msg[28];
  if (S.deltaScaleSec < 0.05f) {
    snprintf(msg, sizeof(msg),
             S.uiLang == LANG_ES ? "ESCALA DELTA: AUTO" : "DELTA SCALE: AUTO");
  } else {
    snprintf(msg, sizeof(msg),
             S.uiLang == LANG_ES ? "DELTA: +/-%.1fs" : "DELTA: +/-%.1fs",
             (double)S.deltaScaleSec);
  }
  showHudToast(msg, hudCol(COLOR_EMERALD), 950);
}

static void hudCycleEvRegenGLocked() {
  static const float kRegGs[8] = {0.15f, 0.20f, 0.25f, 0.30f,
                                  0.35f, 0.40f, 0.45f, 0.50f};
  uint8_t nextIdx = 0;
  for (uint8_t i = 0; i < 8; i++) {
    if (fabsf(S.evMaxRegenG - kRegGs[i]) < 0.02f) {
      nextIdx = (i + 1U) % 8U;
      break;
    }
  }
  S.evMaxRegenG = kRegGs[nextIdx];
  s_saveSettingsReq = true;
  char msg[28];
  snprintf(msg, sizeof(msg),
           S.uiLang == LANG_ES ? "REGEN MAX G: %.2f G" : "EV REGEN G: %.2f G",
           (double)S.evMaxRegenG);
  showHudToast(msg, hudCol(COLOR_SKY), 950);
}

static void hudCycleAudioModeLocked() {
  S.audioMode = (AudioMode)((S.audioMode + 1) % 4);
  if (S.audioMode == AUDIO_MUTED) {
    AudioEngine::instance().stopAll();
  } else if (S.audioVolumePct == 0) {
    S.audioVolumePct = (S.lastNonZeroVolPct > 0) ? S.lastNonZeroVolPct : 75;
  }
  s_saveSettingsReq = true;
  const bool isEs = (S.uiLang == LANG_ES);
  static const char *const kModeToastEn[4] = {
      "AUDIO: ALL ON", "AUDIO: MUTED", "AUDIO: BEEP ONLY", "AUDIO: VOICE ONLY"};
  static const char *const kModeToastEs[4] = {
      "AUDIO: TODO ACTIVO", "AUDIO: SILENCIO", "AUDIO: SOLO PITIDOS",
      "AUDIO: SOLO VOZ"};
  showHudToast((isEs ? kModeToastEs : kModeToastEn)[(uint8_t)S.audioMode],
               hudCol(S.audioMode == AUDIO_MUTED ? COLOR_AMBER : COLOR_CYAN),
               1000);
}

static bool menuSliderApplyNormLocked(MenuTab tab, int itemIdx, float norm,
                                      bool toastOrPreview) {
  norm = constrain(norm, 0.0f, 1.0f);
  if (tab == TAB_STAGES && itemIdx == DRV_IDX_CODRIVER_LEAD) {
    const int rawT = constrain((int)lroundf(15.0f + norm * 30.0f), 15, 45);
    const uint8_t tgt =
        (uint8_t)constrain(15 + ((rawT - 15 + 1) / 2) * 2, 15, 45);
    if (toastOrPreview || g_granularCfg.codriverLookaheadTenths != tgt) {
      hudSetCodriverLeadTenthsLocked(tgt, toastOrPreview);
    }
    return true;
  }
  if (tab == TAB_VEHICLE) {
    if (itemIdx == VEH_IDX_DRV_KW_RPM) {
      if (S.evMode) {
        const uint16_t tgt = (uint16_t)constrain(
            ((int)lroundf(50.0f + norm * 750.0f) + 5) / 10 * 10, 50, 800);
        if (toastOrPreview || S.evMaxDriveKw != tgt)
          hudSetEvDriveKwLocked(tgt, toastOrPreview);
      } else {
        const uint16_t tgt = (uint16_t)constrain(
            ((int)lroundf(4500.0f + norm * 6500.0f) + 125) / 250 * 250, 4500,
            11000);
        if (toastOrPreview || S.redlineRpm != tgt)
          hudSetRedlineRpmLocked(tgt, toastOrPreview);
      }
      return true;
    }
    if (itemIdx == VEH_IDX_REG_KW_SHF) {
      if (S.evMode) {
        const uint16_t tgt = (uint16_t)constrain(
            ((int)lroundf(20.0f + norm * 280.0f) + 2) / 5 * 5, 20, 300);
        if (toastOrPreview || S.evMaxRegenKw != tgt)
          hudSetEvRegenKwLocked(tgt, toastOrPreview);
      } else {
        const uint8_t tgt = (uint8_t)constrain(
            ((int)lroundf(70.0f + norm * 24.0f) + 1) / 2 * 2, 70, 94);
        if (toastOrPreview || S.shiftStartPct != tgt)
          hudSetShiftStartPctLocked(tgt, toastOrPreview);
      }
      return true;
    }
    if (itemIdx == VEH_IDX_EV_MASS) {
      const uint16_t tgt =
          hud_granular::clampEvMassKg((int)lroundf(800.0f + norm * 2200.0f));
      if (toastOrPreview || S.evMassKg != tgt)
        hudSetEvMassKgLocked(tgt, toastOrPreview);
      return true;
    }
  }
  if (tab == TAB_HUD) {
    const int pct =
        ((constrain((int)lroundf(norm * 100.0f), 0, 100) + 2) / 5) * 5;
    if (itemIdx == HUD_IDX_OLED_BRT) {
      const int tgt = max(5, pct);
      if (toastOrPreview || (int)S.scrBrightPct != tgt)
        hudSetOledBrightLocked(tgt, toastOrPreview);
      return true;
    }
    if (itemIdx == HUD_IDX_LED_BRT) {
      if (toastOrPreview || (int)S.ledBrightPct != pct)
        hudSetLedBrightLocked(pct, toastOrPreview);
      return true;
    }
    if (itemIdx == HUD_IDX_VOLUME) {
      if (toastOrPreview || (int)S.audioVolumePct != pct)
        hudSetAudioVolumeLocked(pct, toastOrPreview);
      return true;
    }
  }
  if (tab == TAB_SYSTEM && itemIdx == SYS_IDX_LED_HW_CAP) {
    const int rawC = constrain((int)lroundf(30.0f + norm * 70.0f), 30, 100);
    const uint8_t tgt = (uint8_t)constrain(((rawC + 2) / 5) * 5, 30, 100);
    if (toastOrPreview || g_granularCfg.ledHwCapPct != tgt)
      hudSetLedHwCapPctLocked(tgt, toastOrPreview);
    return true;
  }
  return false;
}

static bool menuSliderStepLocked(MenuTab tab, int itemIdx, int dir) {
  const int s = (dir >= 0) ? 1 : -1;
  if (tab == TAB_STAGES && itemIdx == DRV_IDX_CODRIVER_LEAD) {
    hudSetCodriverLeadTenthsLocked(
        (int)g_granularCfg.codriverLookaheadTenths + s * 2);
    return true;
  }
  if (tab == TAB_VEHICLE) {
    if (itemIdx == VEH_IDX_DRV_KW_RPM) {
      if (S.evMode)
        hudSetEvDriveKwLocked((int)S.evMaxDriveKw + s * 10);
      else
        hudSetRedlineRpmLocked((int)S.redlineRpm + s * 250);
      return true;
    }
    if (itemIdx == VEH_IDX_REG_KW_SHF) {
      if (S.evMode)
        hudSetEvRegenKwLocked((int)S.evMaxRegenKw + s * 5);
      else
        hudSetShiftStartPctLocked((int)S.shiftStartPct + s * 2);
      return true;
    }
    if (itemIdx == VEH_IDX_EV_MASS) {
      hudSetEvMassKgLocked((int)S.evMassKg + s * 25);
      return true;
    }
  }
  if (tab == TAB_HUD) {
    if (itemIdx == HUD_IDX_OLED_BRT) {
      hudSetOledBrightLocked((int)S.scrBrightPct + s * 5);
      return true;
    }
    if (itemIdx == HUD_IDX_LED_BRT) {
      hudSetLedBrightLocked((int)S.ledBrightPct + s * 5);
      return true;
    }
    if (itemIdx == HUD_IDX_VOLUME) {
      hudSetAudioVolumeLocked((int)S.audioVolumePct + s * 5);
      return true;
    }
  }
  if (tab == TAB_SYSTEM && itemIdx == SYS_IDX_LED_HW_CAP) {
    hudSetLedHwCapPctLocked((int)g_granularCfg.ledHwCapPct + s * 5);
    return true;
  }
  return false;
}

static bool menuHitTestSliderTrackLocked(int16_t tx, int16_t ty,
                                         MenuTab &outTab, int &outItem) {
  if (!S.menuOpen || (S.menuTab == TAB_STAGES && S.menuFocusIdx == STAGE_COUNT))
    return false;
  if (tx < 314 || tx > 528)
    return false;
  MenuLayout lay;
  buildMenuLayout(S, S.menuTab, lay);
  if (ty < lay.viewTop || ty > lay.viewBottom)
    return false;
  const uint8_t tIdx = (uint8_t)S.menuTab % MENU_TAB_COUNT;
  const int contentY = (int)(ty - lay.viewTop) + (int)lroundf(s_menuScroll.y[tIdx]);
  for (uint8_t i = 0; i < lay.rowCount; i++) {
    const MenuRowDef &r = lay.rows[i];
    if (r.kind != MROW_SLIDER || r.leftItem < 0)
      continue;
    if (contentY >= r.y && contentY <= (r.y + r.h)) {
      if (hudSettingDisabledReason(S, S.menuTab, r.leftItem) != nullptr)
        return false;
      outTab = S.menuTab;
      outItem = r.leftItem;
      return true;
    }
  }
  return false;
}

static void maybeAutoScanPhoneTabLocked() {
  if (S.bleTab == BLE_TAB_PHONE && S.phone.state == PHN_UNPAIRED &&
      S.phone.candidateCount == 0 &&
      !BleRadioCoordinator::instance().isScanning()) {
    queueDeferredBleOp(DEF_PHN_SCAN, 4);
  }
}

static void setFriendsModeLocked(bool enable);
static void switchFriendsDriverLocked(uint8_t idx, bool closeOverlay = true);

void executeShortTap(uint8_t btnIdx) {
  (void)btnIdx;
  if (s_touchCalStep > 0) {
    if (s_touchCalStep == 3)
      s_saveSettingsReq = true;
    s_touchCalStep = 0;
    s_touchCalTouchDown = false;
    showHudToast(S.uiLang == LANG_ES ? "CAL TÁCTIL CERRADA"
                                     : "TOUCH CAL CLOSED",
                 COLOR_CYAN, 800);
    return;
  }
  if (s_imuCalStep > 0) {
    if (btnIdx == 0) {
      if (s_imuCalCaptureReq)
        return;
      if (s_imuCalStep == 2 || s_imuCalStep == 3) {
        s_imuCalStep--;
        s_imuCalErrMsg[0] = '\0';
        AudioEngine::instance().enqueueTone(1350, 18, 0.20f, 1, 0, false);
      } else {
        s_imuCalStep = 0;
        AudioEngine::instance().enqueueTone(1150, 20, 0.22f, 1, 0, false);
      }
    } else {
      if (s_imuCalStep <= 3) {
        if (!s_imuCalCaptureReq) {
          s_imuCalErrMsg[0] = '\0';
          s_imuCalSampleReady = false;
          s_imuCalCaptureReq = true;
          AudioEngine::instance().enqueueTone(1500, 18, 0.22f, 1, 0, false);
        }
      } else {
        commitImuOrientationLocked(s_imuCalCandR, true, s_imuCalCandGyroBias);
      }
    }
    return;
  }
  if (S.powerPhase == PHASE_BOOT) {
    S.powerPhase = PHASE_RUN;
    S.faultBannerDismissed = true;
    AudioEngine::instance().enqueueTone(1650, 18, 0.18f, 1, 0, false);
    return;
  }
  if (isHudSevereAlertActive(millis()) || s_alarmDemoLoopOn) {
    stopAlarmDemoLoopLocked(true);
    return;
  }
  if (cancelSleepOrFaultBannerLocked())
    return;
  if (s_lapDebugOpen) {
    if (btnIdx == 0) {
      s_lapDebugPage = (uint8_t)((s_lapDebugPage + 1U) & 1U);
      AudioEngine::instance().enqueueTone(1550, 18, 0.20f, 1, 0, false);
    } else {
      s_lapDebugOpen = false;
      AudioEngine::instance().enqueueTone(1350, 18, 0.20f, 1, 0, false);
    }
    return;
  }
  if (s_mountPickerOpen) {
    if (btnIdx == 0) {
      applyCarMountPresetLocked(
          (uint8_t)((s_carMountPreset + 1U) % CAR_MOUNT_PRESET_COUNT));
      AudioEngine::instance().enqueueTone(1580, 18, 0.20f, 1, 0, false);
    } else {
      s_mountPickerOpen = false;
      s_saveSettingsReq = true;
      AudioEngine::instance().enqueueTone(1650, 20, 0.22f, 1, 0, false);
    }
    return;
  }
  if (s_quickLegendOpen) {
    s_quickLegendOpen = false;
    AudioEngine::instance().enqueueTone(1450, 18, 0.20f, 1, 0, false);
    return;
  }
  if (s_reassignPickerOpen) {
    s_reassignPickerOpen = false;
    AudioEngine::instance().enqueueTone(1450, 18, 0.20f, 1, 0, false);
    return;
  }
  if (s_pitRecapOpen) {
    s_pitRecapOpen = false;
    s_pitRecapDismissed = true;
    AudioEngine::instance().enqueueTone(1450, 18, 0.20f, 1, 0, false);
    return;
  }
  if (S.alarmPopupVisible &&
      (S.powerPhase == PHASE_RUN || S.powerPhase == PHASE_LOCK_FLASH) &&
      !S.menuOpen && !S.bleOverlayOpen && !S.gpsDebugOpen && !S.recce.active &&
      !S.timeslipOpen) {
    S.alarmAckHash = S.alarmPopupHash;
    S.alarmForceOpen = false;
    S.alarmPopupVisible = false;
    if (btnIdx == 0 && !S.friendsModeLocked) {
      S.pitOverlayOpen = false;
      S.driverTagEditOpen = false;
      S.trackNameEditOpen = false;
      S.activeView = 4;
    }
    AudioEngine::instance().enqueueTone(1450, 18, 0.20f, 1, 0, false);
    return;
  }
  if (S.friendsModeLocked) {
    if (btnIdx == 0) {
      if (!S.pitOverlayOpen) {
        cycleDrivingView(+1);
        AudioEngine::instance().enqueueTone(1850, 18, 0.20f, 1, 0, false);
      } else if (S.friendsOverlayTab == 0) {
        uint8_t created[MAX_DRIVER_PROFILES] = {};
        const uint8_t createdCnt = hudBuildFriendsCreatedDrivers(S, created);
        if (createdCnt > 1) {
          const uint8_t nextIdx = hud_pure::stepCreatedDriver(
              created, createdCnt, S.activeDriverIdx, +1);
          switchFriendsDriverLocked(nextIdx, false);
          TrackSessionManager::instance().requestSaveDriversAndNvs();
        } else {
          AudioEngine::instance().enqueueTone(1550, 16, 0.16f, 1, 0, false);
        }
      } else {
        S.friendsOverlayTab = 0;
        S.pitFocusIdx = (int8_t)S.activeDriverIdx;
        AudioEngine::instance().enqueueTone(1550, 18, 0.20f, 1, 0, false);
      }
    } else if (btnIdx == 1) {
      if (!S.pitOverlayOpen) {
        if (S.speedKph < 15.0f) {
          uint8_t created[MAX_DRIVER_PROFILES] = {};
          const uint8_t createdCnt = hudBuildFriendsCreatedDrivers(S, created);
          bool isCreated = false;
          for (uint8_t c = 0; c < createdCnt; c++) {
            if (created[c] == S.activeDriverIdx) {
              isCreated = true;
              break;
            }
          }
          if (!isCreated) {
            hudSelectDriverUnifiedLocked(created[0]);
          }
          S.pitOverlayOpen = true;
          S.pitTab = PIT_TAB_DRIVERS;
          S.friendsOverlayTab = 0;
          S.pitFocusIdx = (int8_t)S.activeDriverIdx;
          AudioEngine::instance().enqueueTone(1550, 18, 0.20f, 1, 0, false);
        }
      } else if (S.friendsOverlayTab == 0) {
        S.pitOverlayOpen = false;
        AudioEngine::instance().enqueueTone(1850, 18, 0.20f, 1, 0, false);
      } else {
        S.friendsOverlayTab = 0;
        S.pitFocusIdx = (int8_t)S.activeDriverIdx;
        AudioEngine::instance().enqueueTone(1550, 18, 0.20f, 1, 0, false);
      }
    } else if (S.pitOverlayOpen) {
      S.pitOverlayOpen = false;
    }
    return;
  }
  if (btnIdx == 0) { // BTN 1 (GPIO 38): View Cycle / Menu Nav / Recce Nav
    if (S.recce.active) {
      if (S.recce.activeTab == RECCE_TAB_LIVE) {
        S.recce.modPage = (S.recce.modPage + 1) & 0x03;
      } else if (S.recce.activeTab == RECCE_TAB_NOTES) {
        RecceEngine::instance().selectNoteDelta(+1);
      } else if (S.recce.activeTab == RECCE_TAB_STAGES) {
        RecceEngine::instance().selectStageDelta(+1);
      } else {
        S.recce.toolFocusIdx = (uint8_t)((S.recce.toolFocusIdx + 1) % 8);
      }
      return;
    }
    if (S.bleOverlayOpen) {
      if (S.bleTab == BLE_TAB_OBD) {
        if (S.bleCandidateCount > 0)
          S.bleFocusIdx = (S.bleFocusIdx + 1) % S.bleCandidateCount;
      } else if (S.bleTab == BLE_TAB_PHONE) {
        if (S.phone.state != PHN_LINKED && S.phone.candidateCount > 0)
          S.phone.focusIdx = (S.phone.focusIdx + 1) % S.phone.candidateCount;
        else
          queueDeferredBleOp(DEF_PHN_TOGGLE_ROUTE);
      } else {
        if (S.cam.state == CAM_LINKED && S.cam.recording)
          CamBleEngine::instance().triggerHiLight("BTN1");
        else if (S.cam.candidateCount > 0)
          S.cam.focusIdx = (S.cam.focusIdx + 1) % S.cam.candidateCount;
        else
          queueDeferredBleOp(DEF_CAM_TOGGLE_AUTOREC);
      }
      return;
    }
    if (S.gpsDebugOpen) {
      S.gpsDebugTab = (S.gpsDebugTab == 0) ? 1U : 0U;
      AudioEngine::instance().enqueueTone(1650, 18, 0.20f, 1, 0, false);
      return;
    }
    if (S.pitOverlayOpen) {
      if (S.driverTagEditOpen || S.trackNameEditOpen) {
        S.kbFocusIdx = (S.kbFocusIdx + 1) % 41;
      } else if (s_pitLapsViewOpen) {
        const uint8_t maxScr =
            (s_stintLapCount > 6U) ? (s_stintLapCount - 6U) : 0U;
        s_stintLapScroll = (s_stintLapScroll < maxScr)
                               ? min<uint8_t>(maxScr, s_stintLapScroll + 3U)
                               : 0U;
      } else if (S.pitTab == PIT_TAB_DRIVERS) {
        S.pitFocusIdx = (S.pitFocusIdx + 1) % MAX_DRIVER_PROFILES;
      } else if (S.pitTab == PIT_TAB_TRACKS) {
        TrackSessionManager &tm = TrackSessionManager::instance();
        uint8_t cnt =
            (S.pitTrackFilter == 6)
                ? max((uint8_t)1, hudStageBrowserCount())
                : max((uint8_t)1,
                      s_pitOpenTrackGroup[0]
                          ? tm.groupLayoutCount(S.pitTrackFilter,
                                                s_pitOpenTrackGroup)
                          : tm.groupedBrowserCount(S.pitTrackFilter));
        S.pitFocusIdx = (int8_t)((S.pitFocusIdx + 1) % cnt);
      }
      return;
    }
    if (S.menuOpen) {
      if (S.menuTab == TAB_STAGES && S.menuFocusIdx == STAGE_COUNT) {
        S.menuFocusIdx = 0;
        menuResetScrollLocked(TAB_STAGES, false);
      } else {
        S.menuFocusIdx =
            menuStepFocusableItemLocked(S, S.menuTab, S.menuFocusIdx, +1);
        menuScrollFocusIntoViewLocked(S.menuTab, S.menuFocusIdx, false);
      }
      return;
    }
    if (S.timeslipOpen) {
      S.timeslipOpen = false;
      S.menuOpen = true;
      S.menuTab = TAB_STAGES;
      return;
    }
    cycleDrivingView(+1);
    AudioEngine::instance().enqueueTone(1950, 22, 0.25f, 1, 0, false);
  } else if (btnIdx == 1) { // BTN 2 (RTC_GPIO 21): Start / Apply / Drag
                            // Launch / Mark
    if (S.recce.active) {
      if (S.recce.activeTab == RECCE_TAB_LIVE) {
        RecceEngine::instance().commitManualNote();
      } else if (S.recce.activeTab == RECCE_TAB_NOTES) {
        RecceEngine::instance().playSelectedNote();
      } else if (S.recce.activeTab == RECCE_TAB_STAGES) {
        S.recce.verifyMode = false;
        S.recce.activeTab = RECCE_TAB_NOTES;
        RecceEngine::instance().requestLoadSavedRecce(S.recce.selectedStageIdx);
      } else {
        RecceEngine::instance().executeToolAction(S.recce.toolFocusIdx);
      }
      return;
    }
    if (S.bleOverlayOpen) {
      if (S.bleTab == BLE_TAB_OBD) {
        if (S.bleState == BLE_LIST && S.bleCandidateCount > 0)
          queueDeferredBleOp(DEF_OBD_CONNECT_CAND, S.bleFocusIdx);
        else
          queueDeferredBleOp(DEF_OBD_SCAN, 4);
      } else if (S.bleTab == BLE_TAB_PHONE) {
        if (S.phone.state == PHN_LINKED)
          queueDeferredBleOp(DEF_PHN_TOGGLE_OUT);
        else if (S.phone.candidateCount > 0 && S.phone.state != PHN_CONNECTING)
          queueDeferredBleOp(DEF_PHN_CONNECT_CAND, S.phone.focusIdx);
        else
          queueDeferredBleOp(DEF_PHN_SCAN, 4);
      } else {
        if (S.cam.state == CAM_LINKED) {
          if (S.cam.recording)
            CamBleEngine::instance().stopRecording("BTN2");
          else
            CamBleEngine::instance().startRecording("BTN2");
        } else if (S.cam.candidateCount > 0 && S.cam.state != CAM_CONNECTING &&
                   S.cam.state != CAM_ADV_INSTA) {
          queueDeferredBleOp(DEF_CAM_CONNECT_CAND, S.cam.focusIdx);
        } else {
          queueDeferredBleOp(DEF_CAM_SCAN, 4);
        }
      }
      return;
    }
    if (S.gpsDebugOpen) {
      S.gpsDebugOpen = false;
      return;
    }
    if (S.pitOverlayOpen) {
      if (S.driverTagEditOpen || S.trackNameEditOpen) {
        executePitKbKeyActionLocked(S.kbFocusIdx);
      } else if (S.pitTab == PIT_TAB_DRIVERS) {
        uint8_t idx =
            (uint8_t)constrain((int)S.pitFocusIdx, 0, MAX_DRIVER_PROFILES - 1);
        hudSelectDriverUnifiedLocked(idx);
        s_handoverPromptActive = false;
        s_handoverDismissed = true;
        s_pitRecapOpen = false;
        s_pitRecapLaps = 0;
        s_pitRecapBestSec = 0.0f;
        char tMsg[36];
        snprintf(tMsg, sizeof(tMsg), "%s: %s",
                 hudTr(STR_DRIVER_SWITCHED, S.uiLang), S.drivers[idx].name);
        showHudToast(tMsg, COLOR_EMERALD, 1100);
      } else if (S.pitTab == PIT_TAB_TRACKS) {
        if (S.pitTrackFilter == 6) {
          const uint8_t stgTotal = hudStageBrowserCount();
          if (stgTotal > 0) {
            bool itemIsStage = false;
            int16_t itemIdx = -1;
            uint8_t pos =
                (uint8_t)constrain((int)S.pitFocusIdx, 0, (int)stgTotal - 1);
            if (hudStageBrowserResolve(pos, itemIsStage, itemIdx)) {
              if (itemIsStage) {
                TrackSessionManager::instance().requestSelectTrackByIndex(
                    (uint8_t)itemIdx);
              } else {
                RecceEngine::instance().requestLoadSavedRecce((uint8_t)itemIdx);
              }
            }
          }
        } else if (s_pitOpenTrackGroup[0] != '\0') {
          int16_t realIdx =
              TrackSessionManager::instance().groupLayoutTrackIndex(
                  S.pitTrackFilter, s_pitOpenTrackGroup,
                  (uint8_t)max((int8_t)0, S.pitFocusIdx));
          if (realIdx >= 0) {
            TrackSessionManager::instance().requestSelectTrackByIndex(
                (uint8_t)realIdx);
          }
        } else {
          TrackBrowserItem item = {};
          if (TrackSessionManager::instance().groupedBrowserItem(
                  S.pitTrackFilter, (uint8_t)max((int8_t)0, S.pitFocusIdx),
                  S.activeTrackId, item)) {
            if (item.isGroup) {
              strlcpy(s_pitOpenTrackGroup, item.groupName,
                      sizeof(s_pitOpenTrackGroup));
              S.pitFocusIdx = 0;
              AudioEngine::instance().enqueueTone(1650, 18, 0.20f, 1, 0, false);
            } else if (item.trackIdx >= 0) {
              TrackSessionManager::instance().requestSelectTrackByIndex(
                  (uint8_t)item.trackIdx);
            }
          }
        }
      } else {
        HudUsbDrive::instance().requestRefresh(true);
        AudioEngine::instance().enqueueTone(1680, 30, 0.28f, 2, 18, false);
        showHudToast(S.uiLang == LANG_ES ? "UNIDAD USB LISTA (RECCE_HUD)"
                                         : "USB DRIVE READY (RECCE_HUD)",
                     COLOR_CYAN, 1600);
      }
      return;
    }
    if (S.menuOpen) {
      if (S.menuTab == TAB_STAGES) {
        if (S.menuFocusIdx == STAGE_COUNT) {
          S.menuFocusIdx = 0;
        } else if (S.menuFocusIdx < STAGE_COUNT) {
          selectStage((uint8_t)S.menuFocusIdx);
          S.menuOpen = false;
        } else {
          if (handleDisabledSettingActionLocked(TAB_STAGES, S.menuFocusIdx)) {
            return;
          }
          switch (S.menuFocusIdx) {
          case DRV_IDX_STINT:
            TrackProEngine::instance().toggleStint();
            break;
          case DRV_IDX_TRACK_LIMITS: {
            S.trackLimitStrictness =
                (TrackLimitStrictness)(((uint8_t)S.trackLimitStrictness + 1U) %
                                       4U);
            const char *msg =
                (S.trackLimitStrictness == TRK_LIM_STRICT)
                    ? (S.uiLang == LANG_ES ? "LÍM. PISTA: ESTRICTO (+0m)"
                                           : "TRACK LIMITS: STRICT (+0.0m)")
                    : ((S.trackLimitStrictness == TRK_LIM_RELAXED)
                           ? (S.uiLang == LANG_ES
                                  ? "LÍM. PISTA: AMPLIO (+3.5m)"
                                  : "TRACK LIMITS: RELAXED (+3.5m)")
                           : ((S.trackLimitStrictness == TRK_LIM_OFF)
                                  ? (S.uiLang == LANG_ES ? "LÍM. PISTA: OFF"
                                                         : "TRACK LIMITS: OFF")
                                  : (S.uiLang == LANG_ES
                                         ? "LÍM. PISTA: NORMAL (+1.5m)"
                                         : "TRACK LIMITS: NORMAL (+1.5m)")));
            const uint16_t col =
                (S.trackLimitStrictness == TRK_LIM_STRICT)
                    ? COLOR_RED
                    : ((S.trackLimitStrictness == TRK_LIM_RELAXED)
                           ? COLOR_EMERALD_BRIGHT
                           : ((S.trackLimitStrictness == TRK_LIM_OFF)
                                  ? COLOR_AMBER
                                  : COLOR_CYAN));
            showHudToast(msg, col, 1200);
            s_saveSettingsReq = true;
            break;
          }
          case DRV_IDX_PIT_LANE:
            S.pitLaneDetectOn = !S.pitLaneDetectOn;
            if (!S.pitLaneDetectOn) {
              S.track.inPitLane = false;
            }
            s_saveSettingsReq = true;
            showHudToast(
                S.pitLaneDetectOn
                    ? (S.uiLang == LANG_ES ? "BOXES: ACTIVO"
                                           : "PIT LANE: ACTIVE")
                    : (S.uiLang == LANG_ES ? "BOXES: DESACTIVADO"
                                           : "PIT LANE: OFF"),
                S.pitLaneDetectOn ? COLOR_CYAN : COLOR_AMBER, 1200);
            break;
          case DRV_IDX_PIT_SPEED: {
            g_granularCfg.pitSpeedOverrideKph =
                hud_granular::cyclePitSpeedOverride(
                    g_granularCfg.pitSpeedOverrideKph);
            const TrackGateSpec trk =
                TrackSessionManager::instance().getActiveTrack();
            S.track.pitSpeedLimitKph = (g_granularCfg.pitSpeedOverrideKph > 0)
                                           ? g_granularCfg.pitSpeedOverrideKph
                                           : trk.pitSpeedKph;
            s_saveGranularReq = true;
            char msg[32];
            if (g_granularCfg.pitSpeedOverrideKph == 0) {
              snprintf(msg, sizeof(msg), "PIT: TRACK DB (%u)",
                       (unsigned)S.track.pitSpeedLimitKph);
            } else {
              snprintf(
                  msg, sizeof(msg), "PIT LIMIT: %d %s",
                  (int)lroundf(fmtSpeed(
                      (float)g_granularCfg.pitSpeedOverrideKph,
                      S.unitsImperial)),
                  speedUnitStr(S.unitsImperial));
            }
            showHudToast(msg, hudCol(COLOR_CYAN), 1000);
            break;
          }
          case DRV_IDX_FRIENDS:
            setFriendsModeLocked(!S.friendsModeLocked);
            return;
          case DRV_IDX_AUTO_POPUPS:
            g_granularCfg.autoPopupsOn = !g_granularCfg.autoPopupsOn;
            if (!g_granularCfg.autoPopupsOn) {
              s_pitRecapOpen = false;
              s_handoverPromptActive = false;
              s_imuRemountTiltWarn = false;
            }
            s_saveGranularReq = true;
            showHudToast(
                g_granularCfg.autoPopupsOn ? "AUTO-POPUPS: ON"
                                           : "AUTO-POPUPS: OFF",
                hudCol(g_granularCfg.autoPopupsOn ? COLOR_EMERALD
                                                  : COLOR_AMBER),
                950);
            break;
          case DRV_IDX_CODRIVER_LEAD:
            hudCycleCodriverTimingLocked();
            break;
          case DRV_IDX_RECCE_SENS: {
            g_granularCfg.recceCornerSens =
                (uint8_t)((g_granularCfg.recceCornerSens + 1U) % 3U);
            s_saveGranularReq = true;
            const bool isEs = (S.uiLang == LANG_ES);
            const char *msg =
                (g_granularCfg.recceCornerSens == 0)
                    ? (isEs ? "CURVAS RECCE: BAJA" : "RECCE SENS: LOW")
                    : ((g_granularCfg.recceCornerSens == 2)
                           ? (isEs ? "CURVAS RECCE: ALTA" : "RECCE SENS: HIGH")
                           : (isEs ? "CURVAS RECCE: MEDIA"
                                   : "RECCE SENS: MED"));
            showHudToast(msg, hudCol(COLOR_CYAN), 1000);
            break;
          }
          case DRV_IDX_FLYING_START:
            S.rallyFlyingStart = !S.rallyFlyingStart;
            s_saveSettingsReq = true;
            AudioEngine::instance().enqueueTone(
                S.rallyFlyingStart ? 1680 : 1180, 26, 0.24f, 1, 0, false);
            showHudToast(S.rallyFlyingStart
                             ? (S.uiLang == LANG_ES ? "SALIDA LANZADA: ON"
                                                    : "FLYING START: ON")
                             : (S.uiLang == LANG_ES ? "SALIDA LANZADA: OFF"
                                                    : "FLYING START: OFF"),
                         S.rallyFlyingStart ? COLOR_EMERALD : COLOR_GRAY, 1000);
            break;
          case DRV_IDX_DRAG_TREE:
            S.drag.treeType =
                (S.drag.treeType == TREE_PRO) ? TREE_SPORTSMAN : TREE_PRO;
            s_saveSettingsReq = true;
            showHudToast(S.drag.treeType == TREE_PRO
                             ? (S.uiLang == LANG_ES ? "ÁRBOL DRAG: PRO 0.4s"
                                                    : "DRAG TREE: PRO 0.4s")
                             : (S.uiLang == LANG_ES ? "ÁRBOL DRAG: SPORTSMAN"
                                                    : "DRAG TREE: SPORTSMAN"),
                         hudCol(COLOR_AMBER), 1000);
            break;
          case DRV_IDX_DRAG_ROLLOUT:
            S.drag.rollout1FtOn = !S.drag.rollout1FtOn;
            s_saveSettingsReq = true;
            AudioEngine::instance().enqueueTone(
                S.drag.rollout1FtOn ? 1850 : 1250, 24, 0.22f, 1, 0, false);
            showHudToast(
                S.drag.rollout1FtOn
                    ? (S.uiLang == LANG_ES ? "ROLLOUT 1FT: ACTIVADO"
                                           : "1FT ROLLOUT: ON")
                    : (S.uiLang == LANG_ES ? "ROLLOUT 1FT: DESACTIVADO"
                                           : "1FT ROLLOUT: OFF"),
                hudCol(S.drag.rollout1FtOn ? COLOR_CYAN : COLOR_GRAY), 1000);
            break;
          case DRV_IDX_DRAG_LAUNCH_G: {
            g_granularCfg.dragLaunchGHund = hud_granular::cycleDragLaunchGHund(
                g_granularCfg.dragLaunchGHund);
            s_saveGranularReq = true;
            char msg[28];
            snprintf(msg, sizeof(msg), "DRAG LAUNCH: %.2f G",
                     (double)g_granularCfg.dragLaunchGHund * 0.01);
            showHudToast(msg, hudCol(COLOR_CYAN), 950);
            break;
          }
          case DRV_IDX_DRAG_AUTO_ARM:
            g_granularCfg.dragAutoArmOn = !g_granularCfg.dragAutoArmOn;
            if (!g_granularCfg.dragAutoArmOn) {
              S.drag.autoArmed = false;
              S.drag.stillSec = 0.0f;
            }
            s_saveGranularReq = true;
            showHudToast(g_granularCfg.dragAutoArmOn ? "DRAG AUTO-ARM: ON"
                                                     : "DRAG AUTO-ARM: OFF",
                         hudCol(g_granularCfg.dragAutoArmOn ? COLOR_EMERALD
                                                            : COLOR_AMBER),
                         950);
            break;
          default:
            break;
          }
        }
      } else if (S.menuTab == TAB_VEHICLE) {
        if (handleDisabledSettingActionLocked(TAB_VEHICLE, S.menuFocusIdx)) {
          return;
        }
        switch (S.menuFocusIdx) {
        case VEH_IDX_DATA_SRC:
          S.dataSource =
              (S.dataSource == SRC_OBD_GPS) ? SRC_GPS_ONLY : SRC_OBD_GPS;
          break;
        case VEH_IDX_MODE: {
          const bool hasObd = hudHasObdData(S);
          if (!S.evMode) {
            S.evMode = true;
            S.evTelemetrySource = EV_SRC_IMU_FUSION;
            if (S.evMaxDriveKw == 0) {
              hudApplyEvPresetLocked(S.evPresetIdx);
            }
            showHudToast(S.uiLang == LANG_ES ? "MODO EV: IMU UNIV."
                                             : "EV MODE: UNIV IMU",
                         COLOR_SKY, 1100);
          } else if (hasObd && S.evTelemetrySource == EV_SRC_IMU_FUSION) {
            S.evTelemetrySource = EV_SRC_OBD_HV_CAN;
            showHudToast(S.uiLang == LANG_ES ? "MODO EV: CAN/UDS HV"
                                             : "EV MODE: HV CAN/UDS",
                         COLOR_CYAN, 1100);
          } else {
            S.evMode = false;
            showHudToast(S.uiLang == LANG_ES ? "MODO MOTOR ICE"
                                             : "ICE ENGINE MODE",
                         COLOR_AMBER, 1100);
          }
          break;
        }
        case VEH_IDX_DRV_KW_RPM:
          if (S.evMode) {
            static const uint16_t kEvDrvSteps[] = {120, 160, 220, 300,
                                                   420, 560, 750};
            uint16_t nextKw = kEvDrvSteps[0];
            for (uint8_t i = 0; i < 7; i++) {
              if (kEvDrvSteps[i] > S.evMaxDriveKw) {
                nextKw = kEvDrvSteps[i];
                break;
              }
            }
            hudSetEvDriveKwLocked(nextKw, true);
          } else {
            uint8_t next = 0;
            for (uint8_t i = 0; i < REDLINE_PRESET_COUNT; i++) {
              if (REDLINE_PRESETS[i] == S.redlineRpm) {
                next = (i + 1) % REDLINE_PRESET_COUNT;
                break;
              }
            }
            hudSetRedlineRpmLocked(REDLINE_PRESETS[next], true);
          }
          break;
        case VEH_IDX_REG_KW_SHF:
          if (S.evMode) {
            static const uint16_t kEvRegSteps[] = {50, 70, 100, 150, 220};
            uint16_t nextReg = kEvRegSteps[0];
            for (uint8_t i = 0; i < 5; i++) {
              if (kEvRegSteps[i] > S.evMaxRegenKw) {
                nextReg = kEvRegSteps[i];
                break;
              }
            }
            hudSetEvRegenKwLocked(nextReg, true);
          } else {
            static const uint8_t kShfSteps[] = {74, 78, 82, 86, 90};
            uint8_t nextPct = kShfSteps[0];
            for (uint8_t i = 0; i < 5; i++) {
              if (kShfSteps[i] > S.shiftStartPct) {
                nextPct = kShfSteps[i];
                break;
              }
            }
            hudSetShiftStartPctLocked(nextPct, true);
          }
          break;
        case VEH_IDX_SHIFT_LIGHTS:
          S.shiftLightsOn = !S.shiftLightsOn;
          showHudToast(S.shiftLightsOn
                           ? (S.uiLang == LANG_ES ? "LEDS CAMBIO: ON"
                                                  : "SHIFT LIGHTS: ON")
                           : (S.uiLang == LANG_ES ? "LEDS CAMBIO: OFF"
                                                  : "SHIFT LIGHTS: OFF"),
                       S.shiftLightsOn ? COLOR_EMERALD : COLOR_AMBER, 1000);
          break;
        case VEH_IDX_SHIFT_BEEP:
          g_granularCfg.shiftBeepOn = !g_granularCfg.shiftBeepOn;
          s_saveGranularReq = true;
          showHudToast(
              g_granularCfg.shiftBeepOn ? "REDLINE BEEP: ON"
                                        : "REDLINE BEEP: OFF",
              hudCol(g_granularCfg.shiftBeepOn ? COLOR_EMERALD : COLOR_AMBER),
              950);
          return;
        case VEH_IDX_EV_PRESET: {
          const uint8_t nextEv =
              (uint8_t)((S.evPresetIdx + 1) % EV_PRESET_COUNT);
          hudApplyEvPresetLocked(nextEv);
          showHudToast(EV_VEHICLE_PRESETS[nextEv].name, COLOR_SKY, 1000);
          break;
        }
        case VEH_IDX_OBD_EV_PROF: {
          S.obdEvProfile =
              (ObdEvProfileId)(((uint8_t)S.obdEvProfile + 1U) % 3U);
          const char *pLbl =
              (S.obdEvProfile == EV_PROF_HYUNDAI_EGMP)
                  ? "OBD EV: HYUNDAI E-GMP"
                  : ((S.obdEvProfile == EV_PROF_VW_MEB) ? "OBD EV: VW MEB"
                                                        : "OBD EV: AUTO UDS");
          showHudToast(pLbl, hudCol(COLOR_CYAN), 1000);
          break;
        }
        case VEH_IDX_MOUNT_POS:
          s_mountPickerOpen = true;
          AudioEngine::instance().enqueueTone(1550, 18, 0.20f, 1, 0, false);
          return;
        case VEH_IDX_IMU_CAL:
          startImuCalibrationLocked();
          return;
        case VEH_IDX_G_RANGE:
          hudCycleGMeterRangeLocked();
          break;
        case VEH_IDX_CHASSIS_AID: {
          g_granularCfg.chassisAidPreset =
              (uint8_t)((g_granularCfg.chassisAidPreset + 1U) % 4U);
          s_saveGranularReq = true;
          static const char *const kAidToast[4] = {
              "AIDS G: STREET (0.92G)", "AIDS G: TRACK (1.10G)",
              "AIDS G: SLICK (1.30G)", "AIDS G: OFF"};
          showHudToast(kAidToast[g_granularCfg.chassisAidPreset],
                       hudCol(g_granularCfg.chassisAidPreset == 3
                                  ? COLOR_AMBER
                                  : COLOR_EMERALD),
                       1000);
          return;
        }
        case VEH_IDX_EV_MASS: {
          int nextKg = (int)hud_granular::clampEvMassKg(S.evMassKg) + 25;
          if (nextKg > 3000)
            nextKg = 800;
          hudSetEvMassKgLocked(nextKg, true);
          return;
        }
        case VEH_IDX_EV_REGEN_G:
          hudCycleEvRegenGLocked();
          break;
        case VEH_IDX_OIL_WARN: {
          g_granularCfg.oilWarnC =
              hud_granular::cycleOilWarnC(g_granularCfg.oilWarnC);
          s_saveGranularReq = true;
          char msg[28];
          snprintf(msg, sizeof(msg), "OIL WARN: %d %s",
                   fmtTempVal((float)g_granularCfg.oilWarnC, S.unitsImperial),
                   tempUnitStr(S.unitsImperial));
          showHudToast(msg, hudCol(COLOR_AMBER), 950);
          return;
        }
        case VEH_IDX_ECT_WARN: {
          g_granularCfg.ectWarnC =
              hud_granular::cycleEctWarnC(g_granularCfg.ectWarnC);
          s_saveGranularReq = true;
          char msg[28];
          snprintf(msg, sizeof(msg), "ECT WARN: %d %s",
                   fmtTempVal((float)g_granularCfg.ectWarnC, S.unitsImperial),
                   tempUnitStr(S.unitsImperial));
          showHudToast(msg, hudCol(COLOR_AMBER), 950);
          return;
        }
        case VEH_IDX_BOOST_WARN: {
          g_granularCfg.boostWarnTenthsBar = hud_granular::cycleBoostWarnTenths(
              g_granularCfg.boostWarnTenthsBar);
          s_saveGranularReq = true;
          char pStr[16], msg[32];
          formatPressStr(pStr, sizeof(pStr),
                         (float)g_granularCfg.boostWarnTenthsBar * 0.1f,
                         S.unitsImperial);
          snprintf(msg, sizeof(msg), "BOOST WARN: %s", pStr);
          showHudToast(msg, hudCol(COLOR_CYAN), 950);
          return;
        }
        case VEH_IDX_TPMS_WARN: {
          g_granularCfg.tpmsMinTenthsBar =
              hud_granular::cycleTpmsMinTenths(g_granularCfg.tpmsMinTenthsBar);
          s_saveGranularReq = true;
          char pStr[16], msg[32];
          formatPressStr(pStr, sizeof(pStr),
                         (float)g_granularCfg.tpmsMinTenthsBar * 0.1f,
                         S.unitsImperial);
          snprintf(msg, sizeof(msg), "TPMS MIN: %s", pStr);
          showHudToast(msg, hudCol(COLOR_CYAN), 950);
          return;
        }
        case VEH_IDX_COLD_ALERTS:
          g_granularCfg.coldAlertsOn = !g_granularCfg.coldAlertsOn;
          s_saveGranularReq = true;
          showHudToast(
              g_granularCfg.coldAlertsOn ? "COLD ALERTS: ON"
                                         : "COLD ALERTS: OFF",
              hudCol(g_granularCfg.coldAlertsOn ? COLOR_CYAN : COLOR_AMBER),
              950);
          return;
        case VEH_IDX_NONCRIT_POP:
          g_granularCfg.nonCritPopupsOn = !g_granularCfg.nonCritPopupsOn;
          s_saveGranularReq = true;
          showHudToast(g_granularCfg.nonCritPopupsOn ? "NON-CRIT POPUPS: ON"
                                                     : "NON-CRIT POPUPS: OFF",
                       hudCol(g_granularCfg.nonCritPopupsOn ? COLOR_EMERALD
                                                            : COLOR_AMBER),
                       950);
          return;
        default:
          break;
        }
        s_saveSettingsReq = true;
      } else if (S.menuTab == TAB_HUD) {
        if (handleDisabledSettingActionLocked(TAB_HUD, S.menuFocusIdx)) {
          return;
        }
        switch (S.menuFocusIdx) {
        case HUD_IDX_OLED_BRT:
          hudCycleOledBrightPresetLocked();
          break;
        case HUD_IDX_NIGHT_STAGE:
          if (S.nightStageOn) {
            S.nightStageOn = false;
            hudSetOledBrightLocked(100, false);
            hudSetLedBrightLocked(100, false);
            showHudToast(S.uiLang == LANG_ES ? "MODO DÍA · 100%"
                                             : "DAY MODE · 100%",
                         hudCol(COLOR_CYAN), 1000);
          } else if (S.scrBrightPct > 75) {
            S.nightStageOn = false;
            hudSetOledBrightLocked(60, false);
            hudSetLedBrightLocked(60, false);
            showHudToast(S.uiLang == LANG_ES ? "MODO TARDE · 60%"
                                             : "DUSK MODE · 60%",
                         hudCol(COLOR_SKY), 1000);
          } else {
            S.nightStageOn = true;
            hudSetOledBrightLocked(25, false);
            hudSetLedBrightLocked(30, false);
            showHudToast(S.uiLang == LANG_ES ? "MODO NOCHE · 25%"
                                             : "NIGHT MODE · 25%",
                         hudCol(COLOR_AMBER), 1000);
          }
          break;
        case HUD_IDX_BOOT_VIEW: {
          g_granularCfg.bootViewIdx =
              (uint8_t)((g_granularCfg.bootViewIdx + 1U) % 5U);
          s_saveGranularReq = true;
          static const char *const kBvLbl[5] = {
              "BOOT VIEW: DELTA", "BOOT VIEW: CRONO", "BOOT VIEW: MAP-NOTES",
              "BOOT VIEW: G-METER", "BOOT VIEW: VITALS"};
          showHudToast(kBvLbl[g_granularCfg.bootViewIdx], hudCol(COLOR_CYAN),
                       950);
          return;
        }
        case HUD_IDX_SCR_SLEEP: {
          S.screenSleepMode =
              (ScreenSleepMode)(((uint8_t)S.screenSleepMode + 1U) % 3U);
          S.screenIdleSec = 0.0f;
          S.screenTimedOut = false;
          const char *msg =
              (S.screenSleepMode == SCR_SLEEP_OFF)
                  ? (S.uiLang == LANG_ES ? "REPOSO PANTALLA: OFF"
                                         : "SCR SLEEP: OFF")
                  : ((S.screenSleepMode == SCR_SLEEP_DRIVE_5K)
                         ? (S.uiLang == LANG_ES ? "NO REPOSO >5 KPH"
                                                : "NO SLEEP >5 KPH")
                         : (S.uiLang == LANG_ES ? "REPOSO PANTALLA: ON"
                                                : "SCR SLEEP: ON"));
          showHudToast(msg,
                       (S.screenSleepMode == SCR_SLEEP_OFF)
                           ? COLOR_AMBER
                           : ((S.screenSleepMode == SCR_SLEEP_DRIVE_5K)
                                  ? COLOR_EMERALD
                                  : COLOR_CYAN),
                       1200);
          break;
        }
        case HUD_IDX_SCR_TIMEOUT: {
          g_granularCfg.screenTimeoutSec = hud_granular::cycleScreenTimeoutSec(
              g_granularCfg.screenTimeoutSec);
          S.screenIdleSec = 0.0f;
          S.screenTimedOut = false;
          s_saveGranularReq = true;
          char msg[28];
          if (g_granularCfg.screenTimeoutSec < 60)
            snprintf(msg, sizeof(msg), "SLEEP TIMEOUT: %u s",
                     (unsigned)g_granularCfg.screenTimeoutSec);
          else
            snprintf(msg, sizeof(msg), "SLEEP TIMEOUT: %u MIN",
                     (unsigned)(g_granularCfg.screenTimeoutSec / 60U));
          showHudToast(msg, hudCol(COLOR_CYAN), 950);
          return;
        }
        case HUD_IDX_UNITS:
          S.unitsImperial = !S.unitsImperial;
          showHudToast(
              hudTr(S.unitsImperial ? STR_VAL_IMPERIAL : STR_VAL_METRIC,
                    S.uiLang),
              COLOR_CYAN, 1000);
          break;
        case HUD_IDX_LANG:
          S.uiLang = (S.uiLang == LANG_EN) ? LANG_ES : LANG_EN;
          HudI18n::instance().requestLangReload(S.uiLang);
          showHudToast(hudTr(STR_LANG_VAL, S.uiLang), COLOR_CYAN, 1100);
          break;
        case HUD_IDX_LED_BRT:
          hudCycleLedBrightPresetLocked();
          break;
        case HUD_IDX_SIDE_LED:
          if (S.evMode) {
            S.evSideLedStyle = (S.evSideLedStyle == EV_TOWERS_OPPOSE)
                                   ? EV_TOWERS_STACKED
                                   : EV_TOWERS_OPPOSE;
            showHudToast(S.evSideLedStyle == EV_TOWERS_OPPOSE
                             ? (S.uiLang == LANG_ES ? "LEDS EV: OPUESTOS"
                                                    : "EV LEDS: OPPOSE")
                             : (S.uiLang == LANG_ES ? "LEDS EV: APILADOS"
                                                    : "EV LEDS: STACKED"),
                         COLOR_SKY, 950);
          } else {
            S.sideLedMode = (S.sideLedMode == SIDE_RPM_LADDER)
                                ? SIDE_G_METERS
                                : SIDE_RPM_LADDER;
            showHudToast(S.sideLedMode == SIDE_RPM_LADDER
                             ? (S.uiLang == LANG_ES ? "LEDS LAT.: ESCALA RPM"
                                                    : "SIDE LEDS: RPM LADDER")
                             : (S.uiLang == LANG_ES ? "LEDS LAT.: BARRAS G"
                                                    : "SIDE LEDS: G-BARS"),
                         COLOR_AMBER, 950);
          }
          break;
        case HUD_IDX_DELTA_LED:
          S.deltaLedMode =
              (S.deltaLedMode == DELTA_LEFT) ? DELTA_SIDES : DELTA_LEFT;
          S.deltaLedCenterOut = (S.deltaLedMode == DELTA_SIDES);
          showHudToast(S.deltaLedMode == DELTA_LEFT
                           ? (S.uiLang == LANG_ES ? "BARRA DELTA: IZQ->DER"
                                                  : "DELTA BAR: L -> R")
                           : (S.uiLang == LANG_ES ? "BARRA DELTA: LADOS"
                                                  : "DELTA BAR: SIDES"),
                       COLOR_CYAN, 950);
          break;
        case HUD_IDX_LED_DELTA:
          g_granularCfg.ledDeltaOn = !g_granularCfg.ledDeltaOn;
          s_saveGranularReq = true;
          showHudToast(
              g_granularCfg.ledDeltaOn ? "DELTA LEDS: ON" : "DELTA LEDS: OFF",
              hudCol(g_granularCfg.ledDeltaOn ? COLOR_EMERALD : COLOR_AMBER),
              950);
          return;
        case HUD_IDX_LED_SIDE_G:
          g_granularCfg.ledSideGOn = !g_granularCfg.ledSideGOn;
          s_saveGranularReq = true;
          showHudToast(
              g_granularCfg.ledSideGOn ? "SIDE G-LEDS: ON" : "SIDE G-LEDS: OFF",
              hudCol(g_granularCfg.ledSideGOn ? COLOR_EMERALD : COLOR_AMBER),
              950);
          return;
        case HUD_IDX_LED_CHASSIS:
          g_granularCfg.ledChassisAidOn = !g_granularCfg.ledChassisAidOn;
          s_saveGranularReq = true;
          showHudToast(
              g_granularCfg.ledChassisAidOn ? "CHASSIS AID LEDS: ON"
                                            : "CHASSIS AID LEDS: OFF",
              hudCol(g_granularCfg.ledChassisAidOn ? COLOR_EMERALD
                                                   : COLOR_AMBER),
              950);
          return;
        case HUD_IDX_LED_HAZARD:
          g_granularCfg.ledHazardOn = !g_granularCfg.ledHazardOn;
          s_saveGranularReq = true;
          showHudToast(
              g_granularCfg.ledHazardOn ? "HAZARD LEDS: ON"
                                        : "HAZARD LEDS: OFF",
              hudCol(g_granularCfg.ledHazardOn ? COLOR_EMERALD : COLOR_AMBER),
              950);
          return;
        case HUD_IDX_VOLUME:
          hudCycleVolumePresetLocked();
          break;
        case HUD_IDX_AUDIO_MODE:
          hudCycleAudioModeLocked();
          break;
        case HUD_IDX_SHIFT_BEEP:
          g_granularCfg.shiftBeepOn = !g_granularCfg.shiftBeepOn;
          s_saveGranularReq = true;
          showHudToast(
              g_granularCfg.shiftBeepOn ? "REDLINE BEEP: ON"
                                        : "REDLINE BEEP: OFF",
              hudCol(g_granularCfg.shiftBeepOn ? COLOR_EMERALD : COLOR_AMBER),
              950);
          return;
        case HUD_IDX_MIC_CLAP: {
          g_granularCfg.micClapDbfs =
              hud_granular::cycleMicClapDbfs(g_granularCfg.micClapDbfs);
          s_saveGranularReq = true;
          char msg[28];
          if (g_granularCfg.micClapDbfs == 0)
            snprintf(msg, sizeof(msg), "MIC CLAP SYNC: OFF");
          else
            snprintf(msg, sizeof(msg), "MIC CLAP: %d dBFS",
                     (int)g_granularCfg.micClapDbfs);
          showHudToast(msg,
                       hudCol(g_granularCfg.micClapDbfs < 0 ? COLOR_PURPLE
                                                            : COLOR_AMBER),
                       950);
          return;
        }
        case HUD_IDX_AUDIO_TEST:
          if (S.phone.state == PHN_LINKED) {
            PhoneBridgeEngine::instance().testVoiceCue();
          } else {
            AudioEngine::instance().enqueuePacenote(80, "R", 4, "CAUTION|CREST",
                                                    true);
          }
          return;
        case HUD_IDX_DELTA_SCALE:
          hudCycleDeltaScaleLocked();
          break;
        case HUD_IDX_PURPLE_DELTA: {
          g_granularCfg.purpleDeltaTenths =
              hud_granular::cyclePurpleDeltaTenths(
                  g_granularCfg.purpleDeltaTenths);
          s_saveGranularReq = true;
          char msg[28];
          if (g_granularCfg.purpleDeltaTenths == 0)
            snprintf(msg, sizeof(msg), "PURPLE DELTA: AUTO");
          else
            snprintf(msg, sizeof(msg), "PURPLE DELTA: -%.1f s",
                     (double)g_granularCfg.purpleDeltaTenths * 0.1);
          showHudToast(msg, hudCol(COLOR_PURPLE), 950);
          return;
        }
        case HUD_IDX_COLOR_FILL:
          S.colorFillOn = !S.colorFillOn;
          showHudToast(S.colorFillOn
                           ? (S.uiLang == LANG_ES ? "CAJA DELTA: RELLENO SÓLIDO"
                                                  : "DELTA BOX: SOLID FILL")
                           : (S.uiLang == LANG_ES ? "CAJA DELTA: SOLO BORDE"
                                                  : "DELTA BOX: BORDER ONLY"),
                       hudCol(S.colorFillOn ? COLOR_EMERALD : COLOR_CYAN), 950);
          break;
        case HUD_IDX_LAP_HOLD: {
          g_granularCfg.lapHoldDurSec =
              hud_granular::cycleLapHoldSec(g_granularCfg.lapHoldDurSec);
          s_saveGranularReq = true;
          char msg[28];
          snprintf(msg, sizeof(msg), "LAP HOLD: %u s",
                   (unsigned)g_granularCfg.lapHoldDurSec);
          showHudToast(msg, hudCol(COLOR_CYAN), 950);
          return;
        }
        case HUD_IDX_DELTA_CURVE:
          g_granularCfg.deltaLedLinear = !g_granularCfg.deltaLedLinear;
          s_saveGranularReq = true;
          showHudToast(g_granularCfg.deltaLedLinear
                           ? "DELTA CURVE: LINEAR"
                           : "DELTA CURVE: NON-LIN (1/5s)",
                       hudCol(g_granularCfg.deltaLedLinear ? COLOR_CYAN
                                                           : COLOR_EMERALD),
                       950);
          return;
        case HUD_IDX_LED_SPILL:
          g_granularCfg.ledDeltaSpillOn = !g_granularCfg.ledDeltaSpillOn;
          s_saveGranularReq = true;
          showHudToast(
              g_granularCfg.ledDeltaSpillOn ? "DELTA SIDE SPILL: ON"
                                            : "DELTA SIDE SPILL: OFF",
              hudCol(g_granularCfg.ledDeltaSpillOn ? COLOR_EMERALD
                                                   : COLOR_AMBER),
              950);
          return;
        case HUD_IDX_QUICK_LEGEND:
          S.menuOpen = false;
          s_quickLegendOpen = true;
          AudioEngine::instance().enqueueTone(1650, 20, 0.22f, 1, 0, false);
          return;
        default:
          break;
        }
        s_saveSettingsReq = true;
      } else {
        if (handleDisabledSettingActionLocked(TAB_SYSTEM, S.menuFocusIdx)) {
          return;
        }
        switch (S.menuFocusIdx) {
        case SYS_IDX_BLE:
          S.menuOpen = false;
          S.bleOverlayOpen = true;
          break;
        case SYS_IDX_GNSS_DBG:
          S.gpsDebugOpen = true;
          S.menuOpen = false;
          break;
        case SYS_IDX_IMU_CAL:
          startImuCalibrationLocked();
          break;
        case SYS_IDX_CLEAR_FAULTS:
          hudRequestObdDtcClear();
          S.dtcCount = 0;
          S.vehSimPreset = VEH_SIM_NORM;
          S.alarmForceOpen = false;
          S.alarmPopupVisible = false;
          S.alarmAckHash = 0;
          S.alarmPopupHash = 0;
          s_clearFaultsReq = true;
          showHudToast(S.uiLang == LANG_ES ? "DTCS Y FALLOS BORRADOS"
                                           : "DTCS & FAULT LOGS CLEARED",
                       COLOR_CYAN, 1100);
          break;
        case SYS_IDX_TOUCH_CAL:
          if (hudBlockUnsafeWhileDrivingLocked())
            break;
          startTouchCalibrationLocked();
          break;
        case SYS_IDX_TOUCH_RST:
          if (hudBlockUnsafeWhileDrivingLocked())
            break;
          resetTouchCalibrationLocked();
          break;
        case SYS_IDX_SLEEP:
          if (hudBlockUnsafeWhileDrivingLocked())
            return;
          if (!s_sleepConfirmArmed) {
            s_sleepConfirmArmed = true;
            showHudToast(S.uiLang == LANG_ES ? "TOCA OTRA VEZ PARA APAGAR"
                                             : "TAP AGAIN TO SLEEP",
                         COLOR_RED, 1600);
            return;
          }
          s_sleepConfirmArmed = false;
          s_saveSettingsReq = true;
          s_sleepRequested = true;
          return;
        case SYS_IDX_GNSS_RATE:
          hudSetGnssRateModeLocked(
              (GnssRateMode)(((uint8_t)S.gnssRateMode + 1) % 3));
          break;
        case SYS_IDX_GNSS_SBAS: {
          g_granularCfg.gnssSbasOn = !g_granularCfg.gnssSbasOn;
          s_gnssCfgDirty.store(true, std::memory_order_release);
          s_saveGranularReq = true;
          const bool gnssDeferred =
              !(S.runState == STATE_IDLE && S.speedKph < 2.0f);
          showHudToast(
              gnssDeferred
                  ? "APPLIES WHEN STOPPED"
                  : (g_granularCfg.gnssSbasOn ? "GNSS SBAS: ON"
                                              : "GNSS SBAS: OFF"),
              hudCol(gnssDeferred
                         ? COLOR_AMBER
                         : (g_granularCfg.gnssSbasOn ? COLOR_EMERALD
                                                     : COLOR_AMBER)),
              950);
          break;
        }
        case SYS_IDX_GNSS_ELEV: {
          g_granularCfg.gnssMinElevDeg =
              hud_granular::cycleGnssElevDeg(g_granularCfg.gnssMinElevDeg);
          s_gnssCfgDirty.store(true, std::memory_order_release);
          s_saveGranularReq = true;
          const bool gnssDeferred =
              !(S.runState == STATE_IDLE && S.speedKph < 2.0f);
          char msg[28];
          if (gnssDeferred) {
            snprintf(msg, sizeof(msg), "APPLIES WHEN STOPPED");
          } else {
            snprintf(msg, sizeof(msg), "GNSS MIN ELEV: %u deg",
                     (unsigned)g_granularCfg.gnssMinElevDeg);
          }
          showHudToast(msg, hudCol(gnssDeferred ? COLOR_AMBER : COLOR_CYAN),
                       950);
          break;
        }
        case SYS_IDX_GNSS_CNO: {
          g_granularCfg.gnssMinCnoDb =
              hud_granular::cycleGnssCnoDb(g_granularCfg.gnssMinCnoDb);
          s_gnssCfgDirty.store(true, std::memory_order_release);
          s_saveGranularReq = true;
          const bool gnssDeferred =
              !(S.runState == STATE_IDLE && S.speedKph < 2.0f);
          char msg[28];
          if (gnssDeferred) {
            snprintf(msg, sizeof(msg), "APPLIES WHEN STOPPED");
          } else {
            snprintf(msg, sizeof(msg), "GNSS MIN C/N0: %u dB-Hz",
                     (unsigned)g_granularCfg.gnssMinCnoDb);
          }
          showHudToast(msg, hudCol(gnssDeferred ? COLOR_AMBER : COLOR_CYAN),
                       950);
          break;
        }
        case SYS_IDX_EKF_LAG: {
          g_granularCfg.ekfGnssLagMs =
              hud_granular::cycleEkfLagMs(g_granularCfg.ekfGnssLagMs);
          s_saveGranularReq = true;
          char msg[28];
          if (g_granularCfg.ekfGnssLagMs == 0)
            snprintf(msg, sizeof(msg), "EKF GNSS LAG: AUTO");
          else
            snprintf(msg, sizeof(msg), "EKF GNSS LAG: %u ms",
                     (unsigned)g_granularCfg.ekfGnssLagMs);
          showHudToast(msg, hudCol(COLOR_CYAN), 950);
          break;
        }
        case SYS_IDX_LED_HW_CAP: {
          int nextCap = (int)g_granularCfg.ledHwCapPct + 5;
          if (nextCap > 100)
            nextCap = 30;
          hudSetLedHwCapPctLocked(nextCap, true);
          break;
        }
        case SYS_IDX_BATT_CHG:
          if (S.chargeDisabled) {
            S.chargeDisabled = false;
            s_maxChgOverrideVol = false;
            S.maxChgOverride = false;
            s_reprobeBattReq = true;
            s_saveSettingsReq = true;
            AudioEngine::instance().enqueueTone(1480, 45, 0.28f, 1, 0, false);
            showHudToast(S.uiLang == LANG_ES ? "CARGA SEGURA 1.0A RESTAURADA"
                                             : "SAFE 1.0A CHARGE RESTORED",
                         hudCol(COLOR_EMERALD), 1600);
          } else if (S.maxChgOverride) {
            s_maxChgOverrideVol = false;
            S.maxChgOverride = false;
            S.chargeDisabled = true;
            S.isCharging = false;
            S.chargeLimitMa = 0U;
            S.actualChgMa = 0U;
            s_saveSettingsReq = true;
            AudioEngine::instance().enqueueTone(920, 65, 0.32f, 2, 35, false);
            showHudToast(S.uiLang == LANG_ES ? "CARGA DESACTIVADA (GUARDADO)"
                                             : "CHARGING DISABLED (SAVED)",
                         hudCol(COLOR_AMBER), 2000);
          } else if (S.vbusPresent) {
            s_maxChgOverrideVol = true;
            S.maxChgOverride = true;
            S.chargeDisabled = false;
            S.battPresent = true;
            S.chargeLimitMa = BMS_MAX_CHARGE_MA;
            AudioEngine::instance().enqueueTone(520, 140, 0.45f, 3, 70, false);
            showHudToast(S.uiLang == LANG_ES
                             ? "¡PELIGRO! CARGA 2.5A FORZADA (SIN TEMP/SENS)"
                             : "WARN: 2.5A MAX CHG FORCED (NO TEMP/SENS!)",
                         hudCol(COLOR_RED), 2800);
          } else {
            s_maxChgOverrideVol = false;
            S.maxChgOverride = false;
            S.chargeDisabled = true;
            S.isCharging = false;
            S.chargeLimitMa = 0U;
            S.actualChgMa = 0U;
            s_saveSettingsReq = true;
            AudioEngine::instance().enqueueTone(920, 65, 0.32f, 2, 35, false);
            showHudToast(S.uiLang == LANG_ES ? "CARGA DESACTIVADA (GUARDADO)"
                                             : "CHARGING DISABLED (SAVED)",
                         hudCol(COLOR_AMBER), 2000);
          }
          break;
        case SYS_IDX_IGN_SLEEP: {
          g_granularCfg.ignSleepDelaySec =
              hud_granular::cycleIgnSleepSec(g_granularCfg.ignSleepDelaySec);
          if (g_granularCfg.ignSleepDelaySec == 0) {
            S.ignSleepActive = false;
            S.ignSleepRemSec = 0.0f;
          }
          s_saveGranularReq = true;
          char msg[28];
          if (g_granularCfg.ignSleepDelaySec == 0)
            snprintf(msg, sizeof(msg), "IGN AUTO-SLEEP: OFF");
          else
            snprintf(msg, sizeof(msg), "IGN AUTO-SLEEP: %u s",
                     (unsigned)g_granularCfg.ignSleepDelaySec);
          showHudToast(msg,
                       hudCol(g_granularCfg.ignSleepDelaySec > 0 ? COLOR_EMERALD
                                                                 : COLOR_AMBER),
                       950);
          break;
        }
        case SYS_IDX_PMIC_MAX_CHG: {
          g_granularCfg.pmicMaxChgMa =
              hud_granular::cycleMaxChgMa(g_granularCfg.pmicMaxChgMa);
          s_pmicCfgDirty.store(true, std::memory_order_release);
          s_saveGranularReq = true;
          char msg[28];
          snprintf(msg, sizeof(msg), "SY6970 MAX CHG: %u mA",
                   (unsigned)g_granularCfg.pmicMaxChgMa);
          showHudToast(msg,
                       hudCol(g_granularCfg.pmicMaxChgMa > 1024U
                                  ? COLOR_AMBER
                                  : COLOR_EMERALD),
                       950);
          break;
        }
        case SYS_IDX_PMIC_VREG:
          g_granularCfg.pmicVreg410 = !g_granularCfg.pmicVreg410;
          s_pmicCfgDirty.store(true, std::memory_order_release);
          s_saveGranularReq = true;
          showHudToast(
              g_granularCfg.pmicVreg410 ? "SY6970 VREG: 4.10V"
                                        : "SY6970 VREG: 4.20V",
              hudCol(g_granularCfg.pmicVreg410 ? COLOR_CYAN : COLOR_EMERALD),
              950);
          break;
        case SYS_IDX_PMIC_COMP: {
          g_granularCfg.pmicBatCompMohm =
              hud_granular::cycleBatCompMohm(g_granularCfg.pmicBatCompMohm);
          s_pmicCfgDirty.store(true, std::memory_order_release);
          s_saveGranularReq = true;
          char msg[28];
          snprintf(msg, sizeof(msg), "SY6970 BAT COMP: %u mOhm",
                   (unsigned)g_granularCfg.pmicBatCompMohm);
          showHudToast(msg, hudCol(COLOR_CYAN), 950);
          break;
        }
        case SYS_IDX_DEMO_SIM:
          S.demoSimOn = !S.demoSimOn;
          S.gpsFixOk = S.demoSimOn ? true
                                   : (S.ubloxOnline && g_lastGnssRxMs != 0 &&
                                      (millis() - g_lastGnssRxMs) < 1500);
          if (!S.demoSimOn && S.vehSimPreset == VEH_SIM_NORM &&
              !isObdActiveState(S)) {
            S.sensorValidMask = 0;
          }
          if (hudResolveStage(S).type == TYPE_TRACK) {
            TrackProEngine::instance().resetSessionForStage(S.stageIdx);
          }
          break;
        case SYS_IDX_VEH_SIM: {
          if (s_alarmDemoLoopOn) {
            stopAlarmDemoLoopLocked(false);
            hudSetVehHealthPresetLocked(VEH_SIM_NORM);
            showHudToast(S.uiLang == LANG_ES ? "SIM FALLOS: NORMAL"
                                             : "FAULT SIM: NORMAL",
                         COLOR_EMERALD, 1100);
          } else if (S.vehSimPreset == VEH_SIM_TIRE) {
            hudSetVehHealthPresetLocked(VEH_SIM_NORM);
            startAlarmDemoLoopLocked(millis());
          } else {
            const VehHealthSimPreset nextPreset =
                (VehHealthSimPreset)((int)S.vehSimPreset + 1);
            hudSetVehHealthPresetLocked(nextPreset);
            static const char *const SIM_TOAST_EN[5] = {
                "FAULT SIM: NORMAL", "FAULT SIM: COLD LIMIT", "FAULT SIM: WARN",
                "FAULT SIM: CRIT + DTC", "FAULT SIM: TIRE / BRK"};
            static const char *const SIM_TOAST_ES[5] = {
                "SIM FALLOS: NORMAL", "SIM FALLOS: LÍMITE FRÍO",
                "SIM FALLOS: AVISO", "SIM FALLOS: CRÍT + DTC",
                "SIM FALLOS: GOMA / FRENO"};
            showHudToast(
                (S.uiLang == LANG_ES ? SIM_TOAST_ES : SIM_TOAST_EN)[nextPreset],
                nextPreset == VEH_SIM_NORM
                    ? COLOR_EMERALD
                    : (nextPreset == VEH_SIM_CRIT ? COLOR_RED : COLOR_AMBER),
                1100);
          }
          break;
        }
        case SYS_IDX_AIDS_SIM:
          if (!S.manualAbs && !S.manualEsc && !S.manualTc &&
              !S.chassisAidDemoOn) {
            S.manualAbs = true;
            showHudToast(S.uiLang == LANG_ES ? "PRUEBA DESTELLO ABS"
                                             : "ABS FLASH TEST",
                         COLOR_RED, 900);
          } else if (S.manualAbs && !S.manualEsc && !S.manualTc) {
            S.manualAbs = false;
            S.manualEsc = true;
            showHudToast(S.uiLang == LANG_ES ? "PRUEBA DESTELLO ESC"
                                             : "ESC FLASH TEST",
                         COLOR_YELLOW, 900);
          } else if (S.manualEsc && !S.manualTc) {
            S.manualEsc = false;
            S.manualTc = true;
            showHudToast(S.uiLang == LANG_ES ? "PRUEBA DESTELLO TC"
                                             : "TC FLASH TEST",
                         COLOR_BLUE, 900);
          } else if (S.manualTc && !S.manualAbs) {
            S.manualAbs = S.manualEsc = S.manualTc = true;
            showHudToast(S.uiLang == LANG_ES ? "DESTELLO ABS+ESC+TC"
                                             : "ABS+ESC+TC ALL FLASH",
                         COLOR_CYAN, 900);
          } else if (S.manualAbs && S.manualEsc && S.manualTc) {
            S.manualAbs = S.manualEsc = S.manualTc = false;
            S.chassisAidDemoOn = true;
            showHudToast(S.uiLang == LANG_ES ? "AYUDAS CHASIS: AUTO"
                                             : "CHASSIS AIDS: AUTO CYC",
                         COLOR_EMERALD, 900);
          } else {
            S.manualAbs = S.manualEsc = S.manualTc = S.chassisAidDemoOn = false;
            showHudToast(S.uiLang == LANG_ES ? "AYUDAS CHASIS: OFF"
                                             : "CHASSIS AIDS: OFF",
                         COLOR_GRAY, 900);
          }
          break;
        case SYS_IDX_SWEEP_TEST:
          if (hudResolveStage(S).type == TYPE_TRACK) {
            S.menuOpen = false;
            TrackProEngine::instance().armBrakeZoneDemo();
          } else {
            S.shiftPreTestRpm = S.rpm;
            S.rpm = S.redlineRpm;
            S.shiftTestTimerSec = 3.0f;
            S.menuOpen = false;
            showHudToast(S.uiLang == LANG_ES ? "BARRIDO LEDS CAMBIO"
                                             : "SHIFT LIGHT SWEEP",
                         hudCol(COLOR_AMBER), 1100);
          }
          break;
        case SYS_IDX_LED_TEST:
#if HUD_LED_DRIVER_HD107S && HUD_LED_BENCH_DIAG_ON_BOOT
          s_ledBenchDiagReq = true;
          S.menuOpen = false;
#else
          S.ledTestTimerSec = 20.0f;
          S.menuOpen = false;
#endif
          break;
        case SYS_IDX_AUDIO_TEST:
          if (S.phone.state == PHN_LINKED) {
            PhoneBridgeEngine::instance().testVoiceCue();
          } else {
            AudioEngine::instance().enqueuePacenote(80, "R", 4, "CAUTION|CREST",
                                                    true);
          }
          break;
        case SYS_IDX_DEBUG_BAR:
          S.debugHud = !S.debugHud;
          s_saveSettingsReq = true;
          showHudToast(S.debugHud ? (S.uiLang == LANG_ES ? "PANEL DEBUG ON"
                                                         : "DEBUG OVERLAY ON")
                                  : (S.uiLang == LANG_ES ? "PANEL DEBUG OFF"
                                                         : "DEBUG OVERLAY OFF"),
                       hudCol(COLOR_CYAN), 950);
          break;
        case SYS_IDX_LAP_DEBUG:
          S.menuOpen = false;
          s_lapDebugOpen = true;
          AudioEngine::instance().enqueueTone(1650, 20, 0.22f, 1, 0, false);
          break;
        case SYS_IDX_SHOW_MODE:
          startTrackShowModeLocked();
          break;
        default:
          break;
        }
      }
      return;
    }
    if (S.timeslipOpen) {
      S.timeslipOpen = false;
      startStageCountdown();
      return;
    }
    if (S.runState == STATE_STAGING_COUNTDOWN) {
      if (hudResolveStage(S).type == TYPE_DRAG && S.drag.treeHoldWaiting) {
        DragTimer::instance().beginLightSequence();
      } else {
        releaseStageLaunchNow();
      }
    } else if (S.runState == STATE_IDLE || S.runState == STATE_FINISHED) {
      startStageCountdown();
    } else if (hudResolveStage(S).type == TYPE_TRACK) {
      S.track.pitLimiterOn = !S.track.pitLimiterOn;
      showHudToast(
          hudTr(S.track.pitLimiterOn ? STR_PIT_LIMITER_ON : STR_PIT_LIMITER_OFF,
                S.uiLang),
          hudCol(COLOR_CYAN), 1000);
    } else {
      cycleDrivingView(-1);
      AudioEngine::instance().enqueueTone(1750, 22, 0.22f, 1, 0, false);
    }
  } else if (btnIdx == 2) { // BTN 3 (Diode Matrix GPIO 38 + 21): Menu /
                            // Exit / Abort
    if (S.recce.active) {
      if (S.recce.activeTab == RECCE_TAB_TOOLS) {
        RecceEngine::instance().exitRecce();
      } else {
        S.recce.activeTab = (RecceTab)((int)S.recce.activeTab + 1);
        S.recce.editingNoteIdx = -1;
        if (S.recce.activeTab == RECCE_TAB_STAGES) {
          RecceEngine::instance().requestRefreshSavedList();
        }
        AudioEngine::instance().enqueueTone(1480, 22, 0.22f, 1, 0, false);
      }
      return;
    }
    if (S.bleOverlayOpen) {
      if (S.bleTab == BLE_TAB_OBD) {
        S.bleTab = BLE_TAB_PHONE;
        maybeAutoScanPhoneTabLocked();
      } else if (S.bleTab == BLE_TAB_PHONE)
        S.bleTab = BLE_TAB_CAM;
      else {
        S.bleTab = BLE_TAB_OBD;
        S.bleOverlayOpen = false;
      }
      return;
    }
    if (S.gpsDebugOpen) {
      S.gpsDebugOpen = false;
      return;
    }
    if (S.pitOverlayOpen) {
      if (S.driverTagEditOpen || S.trackNameEditOpen) {
        if (S.trackNameEditOpen) {
          S.editTrackIsStage = !S.editTrackIsStage;
        } else if (S.driverEditField == 0) {
          S.driverEditField = 1;
        } else {
          executePitKbKeyActionLocked(40);
        }
      } else if (s_pitLapsViewOpen) {
        s_pitLapsViewOpen = false;
        S.pitTab = PIT_TAB_SYNC;
        S.pitFocusIdx = 0;
        TrackSessionManager::instance().requestRefreshFsStats();
      } else if (S.pitTab == PIT_TAB_SYNC) {
        s_pitLapsViewOpen = false;
        S.pitTab = PIT_TAB_DRIVERS;
        S.pitOverlayOpen = false;
      } else if (S.pitTab == PIT_TAB_TRACKS) {
        s_pitLapsViewOpen = true;
      } else {
        S.pitTab = (PitOverlayTab)((int)S.pitTab + 1);
        S.pitFocusIdx = 0;
        if (S.pitTab == PIT_TAB_TRACKS &&
            TrackSessionManager::instance().trackCount() == 0)
          TrackSessionManager::instance().requestRefreshTracks();
      }
      return;
    }
    if (S.timeslipOpen) {
      S.timeslipOpen = false;
      S.runState = STATE_IDLE;
      return;
    }
    if (S.runState == STATE_STAGING_COUNTDOWN) {
      stopActiveStageRunLocked("COUNTDOWN ABORTED");
      return;
    }
    if (S.menuOpen) {
      if (S.menuTab == TAB_SYSTEM) {
        S.menuOpen = false;
      } else {
        S.menuTab = (MenuTab)((int)S.menuTab + 1);
        S.menuFocusIdx = 0;
        s_menuScroll.velY = 0.0f;
        s_menuScroll.animTargetActive = false;
      }
    } else {
      if (hudBlockUnsafeWhileDrivingLocked())
        return;
      S.menuOpen = true;
      S.menuFocusIdx = 0;
      menuResetScrollLocked(S.menuTab, true);
    }
    AudioEngine::instance().enqueueTone(1400, 30, 0.25f, 1, 0, false);
  }
}

void executeLongHold(uint8_t btnIdx) {
  if (cancelSleepOrFaultBannerLocked())
    return;
  if (s_imuCalStep > 0)
    return;
  if (S.friendsModeLocked)
    return;
  if (S.recce.active) {
    if (btnIdx == 0) {
      S.recce.activeTab = (RecceTab)(((int)S.recce.activeTab + 1) % 4);
      S.recce.editingNoteIdx = -1;
      if (S.recce.activeTab == RECCE_TAB_STAGES) {
        RecceEngine::instance().requestRefreshSavedList();
      }
      AudioEngine::instance().enqueueTone(1520, 22, 0.22f, 1, 0, false);
    } else if (btnIdx == 1) {
      if (S.recce.activeTab == RECCE_TAB_NOTES) {
        RecceEngine::instance().deleteSelectedNote();
      } else if (S.recce.activeTab == RECCE_TAB_LIVE) {
        RecceEngine::instance().undoLastNote();
      } else if (S.recce.activeTab == RECCE_TAB_STAGES) {
        RecceEngine::instance().requestRefreshSavedList();
      } else {
        RecceEngine::instance().executeToolAction(S.recce.toolFocusIdx);
      }
    } else if (btnIdx == 2) {
      RecceEngine::instance().exitRecce();
    }
    return;
  }
  if (S.timeslipOpen) {
    S.timeslipOpen = false;
    S.runState = STATE_IDLE;
    return;
  }
  if (S.bleOverlayOpen) {
    if (btnIdx == 0) {
      if (S.bleTab == BLE_TAB_OBD && S.bleCandidateCount > 0) {
        S.bleFocusIdx =
            (S.bleFocusIdx + S.bleCandidateCount - 1) % S.bleCandidateCount;
      } else if (S.bleTab == BLE_TAB_PHONE && S.phone.candidateCount > 0) {
        S.phone.focusIdx = (S.phone.focusIdx + S.phone.candidateCount - 1) %
                           S.phone.candidateCount;
      } else if (S.bleTab == BLE_TAB_CAM && S.cam.candidateCount > 0) {
        S.cam.focusIdx =
            (S.cam.focusIdx + S.cam.candidateCount - 1) % S.cam.candidateCount;
      }
    } else if (btnIdx == 1) {
      if (S.bleTab == BLE_TAB_OBD)
        queueDeferredBleOp(DEF_OBD_SCAN, 4);
      else if (S.bleTab == BLE_TAB_PHONE)
        queueDeferredBleOp(DEF_PHN_SCAN, 4);
      else
        queueDeferredBleOp(DEF_CAM_SCAN, 4);
    } else if (btnIdx == 2) {
      s_saveSettingsReq = true;
      s_sleepRequested = true;
    }
    return;
  }
  if (S.gpsDebugOpen) {
    if (btnIdx == 0) {
      hudSetGnssRateModeLocked(
          (GnssRateMode)(((uint8_t)S.gnssRateMode + 1) % 3));
    } else {
      S.gpsDebugOpen = false;
    }
    return;
  }
  if (S.pitOverlayOpen) {
    if (btnIdx == 0) {
      if (S.driverTagEditOpen || S.trackNameEditOpen) {
        S.kbFocusIdx = (S.kbFocusIdx + 40) % 41;
      } else if (S.pitTab == PIT_TAB_DRIVERS) {
        S.pitFocusIdx =
            (S.pitFocusIdx + MAX_DRIVER_PROFILES - 1) % MAX_DRIVER_PROFILES;
      } else if (S.pitTab == PIT_TAB_TRACKS) {
        TrackSessionManager &tm = TrackSessionManager::instance();
        uint8_t cnt =
            (S.pitTrackFilter == 6)
                ? max((uint8_t)1, hudStageBrowserCount())
                : max((uint8_t)1,
                      s_pitOpenTrackGroup[0]
                          ? tm.groupLayoutCount(S.pitTrackFilter,
                                                s_pitOpenTrackGroup)
                          : tm.groupedBrowserCount(S.pitTrackFilter));
        S.pitFocusIdx = (int8_t)((S.pitFocusIdx + cnt - 1) % cnt);
      }
    } else if (btnIdx == 1) {
      executeShortTap(1);
    } else if (btnIdx == 2) {
      if (S.driverTagEditOpen || S.trackNameEditOpen) {
        S.driverTagEditOpen = false;
        S.trackNameEditOpen = false;
      } else if (S.pitTab == PIT_TAB_TRACKS && s_pitOpenTrackGroup[0] != '\0') {
        s_pitOpenTrackGroup[0] = '\0';
        S.pitFocusIdx = 0;
      } else {
        s_pitOpenTrackGroup[0] = '\0';
        S.pitOverlayOpen = false;
      }
    }
    return;
  }
  if (S.menuOpen) {
    if (btnIdx == 0) {
      if (S.menuTab == TAB_STAGES && S.menuFocusIdx == STAGE_COUNT) {
        S.menuFocusIdx = 0;
        menuResetScrollLocked(TAB_STAGES, false);
      } else {
        S.menuFocusIdx =
            menuStepFocusableItemLocked(S, S.menuTab, S.menuFocusIdx, -1);
        menuScrollFocusIntoViewLocked(S.menuTab, S.menuFocusIdx, false);
      }
    } else if (btnIdx == 1) {
      executeShortTap(1);
    } else if (btnIdx == 2) {
      S.menuOpen = false;
    }
    return;
  }
  if (btnIdx == 0) {
    if (hudResolveStage(S).type != TYPE_RALLY || isHillClimbActive(S)) {
      showHudToast(hudTr(STR_HOLD_RECCE_NA, S.uiLang), COLOR_AMBER, 1000);
    } else {
      if (S.runState == STATE_RUNNING ||
          S.runState == STATE_STAGING_COUNTDOWN) {
        stopActiveStageRunLocked(nullptr);
      }
      S.bleOverlayOpen = false;
      S.timeslipOpen = false;
      RecceEngine::instance().enterRecce();
    }
  } else if (btnIdx == 1) {
    if (S.runState == STATE_RUNNING) {
      stopActiveStageRunLocked("RUN STOPPED");
    } else if (S.runState == STATE_STAGING_COUNTDOWN) {
      stopActiveStageRunLocked("COUNTDOWN ABORTED");
    } else {
      startStageCountdown();
    }
  } else if (btnIdx == 2) {
    s_saveSettingsReq = true;
    s_sleepRequested = true;
  }
}

uint8_t
hudBuildFriendsCreatedDrivers(const HUDState &st,
                              uint8_t outIdx[MAX_DRIVER_PROFILES]) {
  bool createdFlags[MAX_DRIVER_PROFILES] = {};
  for (uint8_t i = 0; i < MAX_DRIVER_PROFILES; i++) {
    const DriverProfile &d = st.drivers[i];
    createdFlags[i] = hud_pure::isDriverSlotCreated(i, d.name, d.tag,
                                                    d.validLaps, d.bestLapSec);
  }
  return hud_pure::buildCreatedDriverList(createdFlags, MAX_DRIVER_PROFILES,
                                          outIdx, MAX_DRIVER_PROFILES);
}

static void setFriendsModeLocked(bool enable) {
  S.friendsModeLocked = enable;
  S.friendsUnlockHoldMs = 0;
  s_sleepConfirmArmed = false;
  if (enable) {
    if (S.activeView != 0 && S.activeView != 1 && S.activeView != 3) {
      S.activeView = 0;
    }
    uint8_t created[MAX_DRIVER_PROFILES] = {};
    const uint8_t createdCnt = hudBuildFriendsCreatedDrivers(S, created);
    bool curCreated = false;
    for (uint8_t c = 0; c < createdCnt; c++) {
      if (created[c] == S.activeDriverIdx) {
        curCreated = true;
        break;
      }
    }
    if (!curCreated) {
      hudSelectDriverUnifiedLocked(created[0]);
    }
    S.friendsOverlayTab = 0;
    S.friendsAutoTarePending = true;
    S.friendsStillTareSec = 0.0f;
    S.menuOpen = false;
    S.bleOverlayOpen = false;
    S.gpsDebugOpen = false;
    S.pitOverlayOpen = false;
    S.driverTagEditOpen = false;
    S.trackNameEditOpen = false;
    S.timeslipOpen = false;
    if (S.recce.active) {
      RecceEngine::instance().exitRecce();
    }
    AudioEngine::instance().enqueueTone(1100, 40, 0.25f, 2, 30, false);
    showHudToast(S.uiLang == LANG_ES ? "MODO AMIGOS: MANTÉN 10s"
                                     : "FRIENDS LOCKED (HOLD 10s)",
                 COLOR_AMBER, 1600);
  } else {
    S.friendsAutoTarePending = false;
    S.friendsStillTareSec = 0.0f;
    AudioEngine::instance().enqueueTone(1850, 40, 0.25f, 2, 25, false);
    showHudToast(S.uiLang == LANG_ES ? "MODO AMIGOS DESBLOQUEADO"
                                     : "FRIENDS MODE UNLOCKED",
                 COLOR_EMERALD, 1200);
  }
  s_saveSettingsReq = true;
}

static void switchFriendsDriverLocked(uint8_t idx, bool closeOverlay) {
  idx = idx % MAX_DRIVER_PROFILES;
  const bool discardJunk =
      (S.runState == STATE_RUNNING || S.runState == STATE_STAGING_COUNTDOWN) &&
      hud_pure::shouldDiscardFriendsRun(S.friendsStintLaps, S.friendsStintDistM,
                                        S.elapsedSec);
  hudSelectDriverUnifiedLocked(idx, discardJunk);
  S.pitFocusIdx = (int8_t)idx;
  S.friendsStintLaps = 0;
  S.friendsStintBestSec = 0.0f;
  S.friendsStintTopSpeedKph = 0.0f;
  S.friendsStintMaxG = 0.0f;
  S.friendsStintDistM = 0.0f;
  S.friendsSummaryReady = false;
  S.friendsAutoTarePending = true;
  S.friendsStillTareSec = 0.0f;
  AudioEngine::instance().enqueueTone(1700, 24, 0.22f, 1, 0, false);
  if (closeOverlay) {
    S.pitOverlayOpen = false;
    char tMsg[44];
    snprintf(tMsg, sizeof(tMsg), "[%s] %s · %s", S.drivers[idx].tag,
             S.drivers[idx].name, S.friendsChaseLeader ? "VS P1" : "VS PB");
    showHudToast(tMsg, S.friendsChaseLeader ? COLOR_PURPLE : COLOR_EMERALD,
                 1300);
  }
}

void hudDispatchPhoneRemoteCmd(uint8_t opcode, uint8_t arg) {
  switch ((PhoneRemoteOpcode)opcode) {
  case PHN_CMD_CYCLE_VIEW:
    if (S.pitOverlayOpen || S.driverTagEditOpen || S.trackNameEditOpen)
      break;
    if (S.recce.active) {
      if (S.recce.activeTab == RECCE_TAB_LIVE)
        S.recce.modPage = (S.recce.modPage + 1) & 0x03;
      else if (S.recce.activeTab == RECCE_TAB_NOTES)
        RecceEngine::instance().selectNoteDelta(+1);
      else
        S.recce.toolFocusIdx = (uint8_t)((S.recce.toolFocusIdx + 1) % 8);
    } else {
      cycleDrivingView(+1);
    }
    break;
  case PHN_CMD_START_OR_MARK:
    if (S.driverTagEditOpen || S.trackNameEditOpen)
      break;
    if (S.recce.active) {
      if (S.recce.activeTab == RECCE_TAB_LIVE)
        RecceEngine::instance().commitManualNote();
      else if (S.recce.activeTab == RECCE_TAB_NOTES)
        RecceEngine::instance().playSelectedNote();
      else
        RecceEngine::instance().executeToolAction(S.recce.toolFocusIdx);
      break;
    }
    if (hudResolveStage(S).type == TYPE_DASH) {
      showHudToast(hudTr(STR_TOAST_DASH_NO_CD, S.uiLang), hudCol(COLOR_SKY),
                   1100);
      break;
    }
    S.menuOpen = false;
    S.bleOverlayOpen = false;
    S.pitOverlayOpen = false;
    S.gpsDebugOpen = false;
    if (S.timeslipOpen) {
      S.timeslipOpen = false;
      startStageCountdown();
    } else if (S.runState == STATE_STAGING_COUNTDOWN) {
      if (hudResolveStage(S).type == TYPE_DRAG && S.drag.treeHoldWaiting)
        DragTimer::instance().beginLightSequence();
      else
        releaseStageLaunchNow();
    } else if (S.runState == STATE_IDLE || S.runState == STATE_FINISHED) {
      startStageCountdown();
    } else {
      showHudToast(S.uiLang == LANG_ES ? "TRAMO YA EN CURSO"
                                       : "STAGE ALREADY RUNNING",
                   COLOR_AMBER, 900);
    }
    break;
  case PHN_CMD_TOGGLE_MENU:
    if (S.driverTagEditOpen || S.trackNameEditOpen) {
      S.driverTagEditOpen = false;
      S.trackNameEditOpen = false;
    } else if (S.pitOverlayOpen)
      S.pitOverlayOpen = false;
    else if (S.bleOverlayOpen)
      S.bleOverlayOpen = false;
    else if (S.gpsDebugOpen)
      S.gpsDebugOpen = false;
    else
      S.menuOpen = !S.menuOpen;
    break;
  case PHN_CMD_CYCLE_AUDIO_MODE:
    hudCycleAudioModeLocked();
    break;
  case PHN_CMD_SET_ROUTE_MODE:
    S.phone.routeMode = (arg == 1) ? PHONE_HFP_CALL : PHONE_NAV_DUCK;
    queueDeferredBleOp(DEF_PHN_SAVE_PREFS);
    appendLogRing(S.phone.logLines, S.phone.logCount,
                  S.phone.routeMode == PHONE_HFP_CALL
                      ? "[0xFF13] Route -> HFP Call"
                      : "[0xFF13] Route -> Nav Duck");
    break;
  case PHN_CMD_CAM_REC_TOGGLE:
    if (arg == 1)
      CamBleEngine::instance().startRecording("PHONE");
    else if (arg == 2)
      CamBleEngine::instance().stopRecording("PHONE");
    else if (S.cam.recording)
      CamBleEngine::instance().stopRecording("PHONE");
    else
      CamBleEngine::instance().startRecording("PHONE");
    break;
  case PHN_CMD_CAM_HILIGHT:
    CamBleEngine::instance().triggerHiLight("PHONE");
    break;
  case PHN_CMD_SET_AUDIO_OUT:
    queueDeferredBleOp(DEF_PHN_SET_OUT, arg == 1 ? 1 : 0);
    break;
  case PHN_CMD_LOCK_START_FLAG:
    if (S.pitOverlayOpen || S.driverTagEditOpen || S.trackNameEditOpen)
      break;
    if (hudResolveStage(S).type == TYPE_DASH) {
      showHudToast(hudTr(STR_TOAST_DASH_NO_CD, S.uiLang), hudCol(COLOR_SKY),
                   1000);
      break;
    }
    hudToggleStageFlagLocked(S.stageIdx, false);
    break;
  case PHN_CMD_LOCK_FINISH_FLAG:
    if (S.pitOverlayOpen || S.driverTagEditOpen || S.trackNameEditOpen)
      break;
    if (hudResolveStage(S).type == TYPE_DASH) {
      showHudToast(hudTr(STR_TOAST_DASH_NO_CD, S.uiLang), hudCol(COLOR_SKY),
                   1000);
      break;
    }
    hudToggleStageFlagLocked(S.stageIdx, true);
    break;
  case PHN_CMD_CYCLE_STAGE:
    if (S.pitOverlayOpen || S.driverTagEditOpen || S.trackNameEditOpen)
      break;
    selectStage((uint8_t)((S.stageIdx + 1) % STAGE_COUNT));
    break;
  case PHN_CMD_ABORT_COUNTDOWN:
    if (S.runState == STATE_STAGING_COUNTDOWN) {
      stopActiveStageRunLocked("COUNTDOWN ABORTED");
    } else if (S.runState == STATE_RUNNING) {
      stopActiveStageRunLocked("RUN STOPPED");
    }
    break;
  case PHN_CMD_CYCLE_FREE_TYPE:
    if (S.pitOverlayOpen || S.driverTagEditOpen || S.trackNameEditOpen)
      break;
    hudCycleFreeStageTypeLocked();
    break;
  case PHN_CMD_TOGGLE_GATE_MODE:
    if (S.pitOverlayOpen || S.driverTagEditOpen || S.trackNameEditOpen)
      break;
    hudToggleFreeGateModeLocked();
    break;
  case PHN_CMD_OPEN_TRACK_MAP:
    if (S.driverTagEditOpen || S.trackNameEditOpen)
      break;
    S.menuOpen = false;
    S.bleOverlayOpen = false;
    S.pitOverlayOpen = false;
    S.gpsDebugOpen = false;
    if (S.stageIdx != 0 || S.freeStageType != TYPE_TRACK || S.recce.active) {
      hudSetFreeStageTypeLocked(TYPE_TRACK);
    }
    S.activeView = 2;
    if (TrackSessionManager::instance().trackCount() == 0)
      TrackSessionManager::instance().requestRefreshTracks();
    showHudToast(S.uiLang == LANG_ES ? "MAPA PISTA" : "TRACK MAP", COLOR_CYAN,
                 1000);
    break;
  case PHN_CMD_SELECT_DRIVER: {
    uint8_t idx = arg % MAX_DRIVER_PROFILES;
    if (S.friendsModeLocked) {
      switchFriendsDriverLocked(idx);
    } else {
      hudSelectDriverUnifiedLocked(idx);
      showHudToast(S.drivers[idx].name, COLOR_AMBER, 1000);
    }
    TrackSessionManager::instance().requestSaveDriversAndNvs();
    break;
  }
  case PHN_CMD_TOGGLE_REVERSE:
    hudToggleTrackReverseDirLocked(false);
    break;
  case PHN_CMD_CYCLE_GNSS_RATE: {
    const GnssRateMode nextRm =
        (arg <= 2) ? (GnssRateMode)arg
                   : (GnssRateMode)(((uint8_t)S.gnssRateMode + 1U) % 3U);
    hudSetGnssRateModeLocked(nextRm);
    break;
  }
  case PHN_CMD_RESET_GNSS_JITTER:
    s_gnssJitter.resetAnchor();
    S.gnssRaw.cep50M = 0.0f;
    S.gnssRaw.r95M = 0.0f;
    AudioEngine::instance().enqueueTone(1820, 20, 0.20f, 1, 0, false);
    showHudToast(S.uiLang == LANG_ES ? "JITTER REINICIADO"
                                     : "GNSS JITTER RESET",
                 COLOR_AMBER, 950);
    break;
  case PHN_CMD_SET_FRIENDS_MODE: {
    const bool nextLock = (arg == 2) ? !S.friendsModeLocked : (arg != 0);
    setFriendsModeLocked(nextLock);
    break;
  }
  case PHN_CMD_SET_FRIENDS_CHASE: {
    if (arg == 2) {
      cycleDeltaTargetModeLocked();
    } else {
      S.deltaTargetMode =
          (arg == 1) ? (uint8_t)hud_pure::DELTA_TGT_LEADER
                     : ((arg == 3) ? (uint8_t)hud_pure::DELTA_TGT_AUTO_RIVAL
                                   : (uint8_t)hud_pure::DELTA_TGT_OWN);
      S.friendsChaseLeader =
          (S.deltaTargetMode != (uint8_t)hud_pure::DELTA_TGT_OWN);
      s_saveSettingsReq = true;
      AudioEngine::instance().enqueueTone(S.friendsChaseLeader ? 1900 : 1550,
                                          22, 0.22f, 1, 0, false);
      showHudToast(
          S.deltaTargetMode == (uint8_t)hud_pure::DELTA_TGT_AUTO_RIVAL
              ? (S.uiLang == LANG_ES ? "DELTA: AUTO-RIVAL"
                                     : "DELTA: AUTO-RIVAL")
              : (S.friendsChaseLeader
                     ? (S.uiLang == LANG_ES ? "DELTA: PERSEGUIR P1"
                                            : "DELTA: CHASE P1 LEADER")
                     : (S.uiLang == LANG_ES ? "DELTA: SU PROPIO MEJOR"
                                            : "DELTA: VS OWN BEST")),
          S.deltaTargetMode == (uint8_t)hud_pure::DELTA_TGT_AUTO_RIVAL
              ? COLOR_CYAN
              : (S.friendsChaseLeader ? COLOR_PURPLE : COLOR_EMERALD),
          1200);
    }
    break;
  }
  case PHN_CMD_HAND_TO_FRIEND: {
    const uint8_t idx = arg % MAX_DRIVER_PROFILES;
    switchFriendsDriverLocked(idx);
    setFriendsModeLocked(true);
    TrackSessionManager::instance().requestSaveDriversAndNvs();
    char hMsg[44];
    snprintf(hMsg, sizeof(hMsg), "%s: [%s] %s",
             S.uiLang == LANG_ES ? "ENTREGADO" : "HANDOFF", S.drivers[idx].tag,
             S.drivers[idx].name);
    showHudToast(hMsg, COLOR_AMBER, 1500);
    break;
  }
  default:
    break;
  }
}

bool hudImportDriversJsonFromBle(const char *json, size_t len) {
  bool ok = TrackSessionManager::instance().importDriversJson(json, len);
  if (ok)
    HudUsbDrive::instance().requestRefresh(true);
  return ok;
}

void hudFlushTelemetryLogNow() { TelemetryLogger::instance().flushPending(); }

bool hudImportCustomTrackJsonFromBle(const char *fileName, const char *json,
                                     size_t len) {
  bool ok = TrackSessionManager::instance().importCustomTrackJson(fileName,
                                                                  json, len);
  if (ok) {
    TrackGateSpec upTrk = TrackSessionManager::instance().getActiveTrack();
    if (upTrk.isStage) {
      RecceEngine::instance().importNotesFromTrackJson(upTrk, json, len, true);
    }
    HudUsbDrive::instance().requestRefresh(true, 2500UL);
  }
  return ok;
}

bool hudImportStartFinishGateFromBle(const char *json, size_t len) {
  if (!json || len < 8)
    return false;
  auto extractNum = [&](const char *key, double &outVal) -> bool {
    char pat[20];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p)
      return false;
    p = strchr(p + strlen(pat), ':');
    if (!p)
      return false;
    p++;
    while (*p == ' ' || *p == '\t')
      p++;
    char *endp = nullptr;
    const double v = strtod(p, &endp);
    if (endp == p || !isfinite(v))
      return false;
    outVal = v;
    return true;
  };
  auto extractBool = [&](const char *key, bool &outVal) -> bool {
    char pat[20];
    snprintf(pat, sizeof(pat), "\"%s\"", key);
    const char *p = strstr(json, pat);
    if (!p)
      return false;
    p = strchr(p + strlen(pat), ':');
    if (!p)
      return false;
    p++;
    while (*p == ' ' || *p == '\t')
      p++;
    if (strncmp(p, "true", 4) == 0 || *p == '1') {
      outVal = true;
      return true;
    }
    if (strncmp(p, "false", 5) == 0 || *p == '0') {
      outVal = false;
      return true;
    }
    return false;
  };

  double lat = 0.0, lon = 0.0, hdg = 0.0, hw = 14.0, finLat = 0.0, finLon = 0.0;
  if (!extractNum("lat", lat) || !extractNum("lon", lon))
    return false;
  const bool hasHdg = extractNum("hdg", hdg);
  (void)extractNum("hw", hw);
  bool sep = false;
  (void)extractBool("sep", sep);
  const bool hasFin =
      extractNum("finLat", finLat) && extractNum("finLon", finLon);

  const bool ok = TrackSessionManager::instance().captureCustomStartFinishFromBle(
      lat, lon, (float)hdg, (float)hw, hasHdg, sep, finLat, finLon, hasFin);
  if (ok) {
    if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
      if (S.runState == STATE_RUNNING ||
          S.runState == STATE_STAGING_COUNTDOWN) {
        stopActiveStageRunLocked(nullptr);
      }
      TrackProEngine::instance().resetSessionForStage(0);
      xSemaphoreGive(xDataMutex);
    }
    s_saveSettingsReq = true;
    AudioEngine::instance().enqueueTone(1760, 45, 0.28f, 2, 40, false);
    HudUsbDrive::instance().requestRefresh(true, 2500UL);
  }
  return ok;
}

static inline void syncHoldPreviewState(int8_t btnIdx, uint32_t elapsedMs,
                                        uint16_t targetMs) {
  if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
    S.activeHoldBtn = btnIdx;
    S.activeHoldElapsedMs = elapsedMs;
    S.activeHoldTargetMs = targetMs;
    xSemaphoreGive(xDataMutex);
  }
}

void checkHardwareButtons() {
  static int8_t latchedKey = -1;
  static uint32_t settleStartMs = 0;
  static int8_t candKey = -1;
  static uint32_t btnDownTime[3] = {0, 0, 0};
  static bool btnHoldFired[3] = {false, false, false};
  static bool btnPreviewShown[3] = {false, false, false};
  static bool holdOverlayPublished = false;
  static bool btnWakeSwallow = false;
  static uint32_t s_btn3TargetHoldMs = BTN_SLEEP_HOLD_MS;

  bool b1 = (digitalRead(PIN_BTN_1) == LOW);
  bool b2 = (digitalRead(PIN_BTN_2) == LOW);
  bool b3 = (digitalRead(PIN_BTN_3) == LOW);
  bool boot = (digitalRead(PIN_BTN_BOOT) == LOW);

  // Direct 3-pin buttons: BTN 1 (GPIO 38), BTN 2 (RTC_GPIO 21), BTN 3 (GPIO 1 /
  // BOOT GPIO 0)
  int8_t rawKey = -1;
  if (b3 || boot)
    rawKey = 2;
  else if (b1)
    rawKey = 0;
  else if (b2)
    rawKey = 1;

  uint32_t now = millis();

  if (latchedKey < 0) {
    if (holdOverlayPublished) {
      syncHoldPreviewState(-1, 0, BTN_HOLD_ACTION_MS);
      holdOverlayPublished = false;
    }
    if (rawKey >= 0) {
      if (candKey != rawKey) {
        candKey = rawKey;
        settleStartMs = now;
      } else if ((now - settleStartMs) >= 28) {
        latchedKey = candKey;
        btnDownTime[latchedKey] = now;
        btnHoldFired[latchedKey] = false;
        btnPreviewShown[latchedKey] = false;
        btnWakeSwallow = false;
        s_btn3TargetHoldMs = BTN_SLEEP_HOLD_MS;
        if (xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
          btnWakeSwallow = noteUserActivityResetTimeoutLocked();
          xSemaphoreGive(xDataMutex);
        }
      }
    } else {
      candKey = -1;
    }
    return;
  }

  if (rawKey >= 0 && latchedKey == rawKey) {
    if (btnWakeSwallow) {
      return;
    }
    const uint32_t heldMs = now - btnDownTime[latchedKey];
    bool friendsLocked = false;
    if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(3)) == pdTRUE) {
      S.screenIdleSec = 0.0f;
      friendsLocked = S.friendsModeLocked;
      if (latchedKey == 2) {
        if (S.bleOverlayOpen) {
          s_btn3TargetHoldMs = 3000UL;
        } else if (!S.menuOpen && !S.timeslipOpen && !S.pitOverlayOpen &&
                   !S.recce.active) {
          s_btn3TargetHoldMs = BTN_SLEEP_HOLD_MS;
        } else {
          s_btn3TargetHoldMs = BTN_HOLD_ACTION_MS;
        }
      }
      xSemaphoreGive(xDataMutex);
    }
    const uint32_t targetHoldMs =
        (latchedKey == 2) ? s_btn3TargetHoldMs : BTN_HOLD_ACTION_MS;
    if (!friendsLocked && !btnHoldFired[latchedKey] &&
        heldMs >= BTN_HOLD_PREVIEW_DELAY_MS && heldMs < targetHoldMs) {
      btnPreviewShown[latchedKey] = true;
      syncHoldPreviewState(latchedKey, heldMs, (uint16_t)targetHoldMs);
      holdOverlayPublished = true;
    }
    if (!friendsLocked && heldMs >= targetHoldMs && !btnHoldFired[latchedKey]) {
      btnHoldFired[latchedKey] = true;
      holdOverlayPublished = false;
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
        S.activeHoldBtn = -1;
        S.activeHoldElapsedMs = 0;
        executeLongHold((uint8_t)latchedKey);
        xSemaphoreGive(xDataMutex);
      }
    }
  } else if (rawKey < 0) {
    if (btnWakeSwallow) {
      btnWakeSwallow = false;
      holdOverlayPublished = false;
      latchedKey = -1;
      candKey = -1;
      return;
    }
    if (!btnHoldFired[latchedKey] && !btnPreviewShown[latchedKey]) {
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
        S.activeHoldBtn = -1;
        S.activeHoldElapsedMs = 0;
        executeShortTap((uint8_t)latchedKey);
        xSemaphoreGive(xDataMutex);
      }
    } else if (holdOverlayPublished) {
      // Released after hold preview appeared (>= 150ms): cancel silently
      // without firing short tap
      syncHoldPreviewState(-1, 0, BTN_HOLD_ACTION_MS);
    }
    holdOverlayPublished = false;
    latchedKey = -1;
    candKey = -1;
  }
}

static void handleTouchPointLocked(int16_t tx, int16_t ty) {
  if (s_showModeActive) {
    handleTrackShowModeTouchLocked(tx, ty);
    return;
  }
  if (S.powerPhase == PHASE_BOOT) {
    S.powerPhase = PHASE_RUN;
    S.faultBannerDismissed = true;
    AudioEngine::instance().enqueueTone(1650, 18, 0.18f, 1, 0, false);
    return;
  }
  if (isHudSevereAlertActive(millis()) || s_alarmDemoLoopOn) {
    stopAlarmDemoLoopLocked(true);
    return;
  }
  if (cancelSleepOrFaultBannerLocked())
    return;
  if (s_imuCalStep > 0) {
    handleImuCalTapLocked(tx, ty);
    return;
  }
  if (s_lapDebugOpen) {
    handleLapDebugTapLocked(tx, ty);
    return;
  }
  if (s_mountPickerOpen) {
    handleCarMountPickerTapLocked(tx, ty);
    return;
  }
  if (s_quickLegendOpen) {
    s_quickLegendOpen = false;
    AudioEngine::instance().enqueueTone(1450, 18, 0.20f, 1, 0, false);
    return;
  }
  if (s_reassignPickerOpen) {
    handleReassignDriverTapLocked(tx, ty);
    return;
  }
  if (S.autoDetectTrackReady && S.autoDetectTrackId[0] && !S.menuOpen &&
      !S.bleOverlayOpen && !S.pitOverlayOpen && !S.gpsDebugOpen &&
      !S.alarmPopupVisible && !S.timeslipOpen && S.activeView <= 3) {
    int wy = (S.activeView <= 1) ? 79 : 44;
    if (!HUD_TESTING_DISABLE_ERRORS && S.storageFullWarn) {
      wy += 42;
    }
    if (ty >= wy - 4 && ty <= wy + 44) {
      if (tx >= 522) {
        strlcpy(S.autoDetectDismissedId, S.autoDetectTrackId,
                sizeof(S.autoDetectDismissedId));
        S.autoDetectTrackReady = false;
        AudioEngine::instance().enqueueTone(1350, 16, 0.18f, 1, 0, false);
      } else {
        char loadId[20], loadName[24];
        strlcpy(loadId, S.autoDetectTrackId, sizeof(loadId));
        strlcpy(loadName, S.autoDetectTrackName, sizeof(loadName));
        S.autoDetectTrackReady = false;
        S.farFromTrackDismissed = true;
        TrackSessionManager::instance().requestSelectTrackById(loadId);
        AudioEngine::instance().enqueueTone(1780, 26, 0.24f, 2, 24, false);
        char msg[44];
        snprintf(msg, sizeof(msg),
                 S.uiLang == LANG_ES ? "CARGANDO %s..." : "LOADING %s...",
                 loadName);
        showHudToast(msg, COLOR_EMERALD, 1600);
      }
      return;
    }
  }
  if (s_pitRecapOpen) {
    if (ty >= 340 && ty <= 416) {
      if (tx >= 36 && tx <= 248) {
        // NEXT FRIEND >
        s_pitRecapOpen = false;
        s_pitRecapDismissed = true;
        s_handoverPromptActive = false;
        s_handoverDismissed = true;
        s_pitLapsViewOpen = false;
        S.pitOverlayOpen = true;
        S.pitTab = PIT_TAB_DRIVERS;
        S.friendsOverlayTab = 0;
        S.pitFocusIdx = (int8_t)S.activeDriverIdx;
        AudioEngine::instance().enqueueTone(1650, 20, 0.22f, 1, 0, false);
        return;
      }
      if (tx >= 252 && tx <= 444) {
        // WRONG DRIVER? -> Open Reassign Stint Picker
        s_reassignFromDrvIdx = s_pitRecapDrvIdx;
        s_reassignLapHistIdx = -1; // Reassign entire trailing stint
        s_reassignPickerOpen = true;
        AudioEngine::instance().enqueueTone(1550, 18, 0.20f, 1, 0, false);
        return;
      }
    }
    s_pitRecapOpen = false;
    s_pitRecapDismissed = true;
    AudioEngine::instance().enqueueTone(1450, 18, 0.20f, 1, 0, false);
    return;
  }
  if (S.alarmPopupVisible &&
      (S.powerPhase == PHASE_RUN || S.powerPhase == PHASE_LOCK_FLASH) &&
      !S.menuOpen && !S.bleOverlayOpen && !S.gpsDebugOpen && !S.recce.active &&
      !S.timeslipOpen) {
    S.alarmAckHash = S.alarmPopupHash;
    S.alarmForceOpen = false;
    S.alarmPopupVisible = false;
    if (!S.friendsModeLocked && ty >= 314 && ty <= 386 && tx >= 36 &&
        tx <= 290) {
      S.pitOverlayOpen = false;
      S.driverTagEditOpen = false;
      S.trackNameEditOpen = false;
      S.activeView = 4;
    }
    AudioEngine::instance().enqueueTone(1450, 18, 0.20f, 1, 0, false);
    return;
  }
  if (S.friendsModeLocked) {
    if (S.pitOverlayOpen) {
      if (ty <= 42) {
        if (tx >= 496) {
          S.pitOverlayOpen = false;
        } else {
          S.friendsOverlayTab = (tx < 168) ? 0U : ((tx < 332) ? 1U : 2U);
          AudioEngine::instance().enqueueTone(1650, 14, 0.16f, 1, 0, false);
        }
        return;
      }
      if (S.friendsOverlayTab == 2) {
        if (ty >= 98 && ty < 376 && s_stintLapCount > 0U) {
          // Tap any lap row -> open 1-tap Reassign Driver modal!
          const uint8_t row = (uint8_t)((ty - 98) / 46);
          const uint8_t dispIdx = s_stintLapScroll + row;
          if (row < 6U && dispIdx < s_stintLapCount) {
            const uint8_t arrIdx = (uint8_t)(s_stintLapCount - 1U - dispIdx);
            uint8_t fromIdx = S.activeDriverIdx % MAX_DRIVER_PROFILES;
            portENTER_CRITICAL(&s_stintLapMux);
            if (s_stintLapHist && arrIdx < s_stintLapCount) {
              fromIdx = s_stintLapHist[arrIdx].driverIdx;
            }
            portEXIT_CRITICAL(&s_stintLapMux);
            s_reassignFromDrvIdx = fromIdx;
            s_reassignLapHistIdx = (int16_t)arrIdx;
            s_reassignPickerOpen = true;
            AudioEngine::instance().enqueueTone(1600, 18, 0.20f, 1, 0, false);
          }
          return;
        }
        if (ty >= 380) {
          const uint8_t maxScr =
              (s_stintLapCount > 6U) ? (s_stintLapCount - 6U) : 0U;
          if (tx < 156) {
            s_stintLapScroll =
                (s_stintLapScroll >= 4U) ? (s_stintLapScroll - 4U) : 0U;
          } else if (tx >= 304 && tx < 454) {
            s_stintLapScroll = min<uint8_t>(maxScr, s_stintLapScroll + 4U);
          } else if (tx >= 454) {
            S.friendsOverlayTab = 0U;
          }
          AudioEngine::instance().enqueueTone(1550, 16, 0.18f, 1, 0, false);
        }
        return;
      }
      if (ty >= 380) {
        if (tx < 300) {
          cycleDeltaTargetModeLocked();
        } else {
          S.friendsOverlayTab = (S.friendsOverlayTab == 0) ? 1U : 0U;
          AudioEngine::instance().enqueueTone(1550, 18, 0.18f, 1, 0, false);
        }
        return;
      }
      if (S.friendsOverlayTab == 0) {
        if (ty >= 44 && ty <= 378) {
          uint8_t created[MAX_DRIVER_PROFILES] = {};
          const uint8_t createdCnt = hudBuildFriendsCreatedDrivers(S, created);
          if (createdCnt > 1) {
            const uint8_t nextIdx = hud_pure::stepCreatedDriver(
                created, createdCnt, S.activeDriverIdx, +1);
            switchFriendsDriverLocked(nextIdx, false);
            TrackSessionManager::instance().requestSaveDriversAndNvs();
          } else {
            AudioEngine::instance().enqueueTone(1550, 16, 0.16f, 1, 0, false);
          }
          return;
        }
      }
      return;
    }
    if (S.speedKph >= 15.0f) {
      return;
    }
    uint8_t created[MAX_DRIVER_PROFILES] = {};
    const uint8_t createdCnt = hudBuildFriendsCreatedDrivers(S, created);
    bool curCreated = false;
    for (uint8_t c = 0; c < createdCnt; c++) {
      if (created[c] == S.activeDriverIdx) {
        curCreated = true;
        break;
      }
    }
    if (!curCreated) {
      hudSelectDriverUnifiedLocked(created[0]);
    }
    S.pitOverlayOpen = true;
    S.pitTab = PIT_TAB_DRIVERS;
    S.friendsOverlayTab = 0;
    S.pitFocusIdx = (int8_t)S.activeDriverIdx;
    AudioEngine::instance().enqueueTone(1550, 18, 0.20f, 1, 0, false);
    return;
  }
  if (S.recce.active) {
    RecceEngine::instance().handleTouch(tx, ty);
    return;
  }
  if (S.gpsDebugOpen) {
    if (ty <= 42) {
      if (tx >= 496) {
        S.gpsDebugOpen = false;
      } else if (tx >= 344) {
        hudSetGnssRateModeLocked(
            (GnssRateMode)(((uint8_t)S.gnssRateMode + 1) % 3));
      } else if (tx >= 222) {
        S.gpsDebugTab = 1;
        AudioEngine::instance().enqueueTone(1650, 14, 0.16f, 1, 0, false);
      } else if (tx >= 120) {
        S.gpsDebugTab = 0;
        AudioEngine::instance().enqueueTone(1650, 14, 0.16f, 1, 0, false);
      }
      return;
    }
    if (ty >= 44 && ty <= 138 && tx >= 304) {
      S.gpsDebugTab = (S.gpsDebugTab == 0) ? 1U : 0U;
      AudioEngine::instance().enqueueTone(1650, 14, 0.16f, 1, 0, false);
      return;
    }
    if (S.gpsDebugTab == 1 && ty >= 178 && ty <= 390 && tx >= 10 && tx <= 302) {
      s_gnssJitter.resetAnchor();
      AudioEngine::instance().enqueueTone(1820, 20, 0.20f, 1, 0, false);
      showHudToast(S.uiLang == LANG_ES ? "JITTER REINICIADO" : "JITTER RESET",
                   COLOR_AMBER, 900);
      return;
    }
    if (ty >= 394) {
      if (tx < 152) {
        hudSetGnssRateModeLocked(GNSS_RATE_AUTO);
      } else if (tx < 298) {
        hudSetGnssRateModeLocked(GNSS_RATE_10HZ);
      } else if (tx < 444) {
        hudSetGnssRateModeLocked(GNSS_RATE_18HZ);
      } else {
        S.gpsDebugOpen = false;
      }
      return;
    }
    return;
  }
  if (S.bleOverlayOpen) {
    if (ty <= 42) {
      if (tx >= 500)
        S.bleOverlayOpen = false;
      else {
        S.bleTab = (BleOverlayTab)constrain(tx / 166, 0, 2);
        maybeAutoScanPhoneTabLocked();
      }
      return;
    }
    if (ty >= 70 && ty <= 366 && tx < 300) {
      if (S.bleTab == BLE_TAB_OBD) {
        if (S.bleCandidateCount > 0 &&
            !(S.bleState == BLE_LINKED && S.bleCandidateCount == 0)) {
          S.bleFocusIdx =
              constrain((ty - 76) / 46, 0, (int)S.bleCandidateCount - 1);
        }
      } else if (S.bleTab == BLE_TAB_PHONE) {
        if (S.phone.state == PHN_LINKED) {
          if (ty < 146)
            queueDeferredBleOp(DEF_PHN_TOGGLE_OUT);
          else if (ty < 218)
            queueDeferredBleOp(DEF_PHN_TOGGLE_ROUTE);
          else if (ty < 292)
            PhoneBridgeEngine::instance().testVoiceCue();
        } else if (S.phone.candidateCount > 0) {
          int tapped =
              constrain((ty - 76) / 46, 0, (int)S.phone.candidateCount - 1);
          if (tapped == S.phone.focusIdx && S.phone.state != PHN_CONNECTING) {
            queueDeferredBleOp(DEF_PHN_CONNECT_CAND, (int16_t)tapped);
          } else {
            S.phone.focusIdx = tapped;
          }
        } else if (ty >= 264) {
          queueDeferredBleOp(DEF_PHN_TOGGLE_ROUTE);
        }
      } else {
        if (S.cam.state == CAM_LINKED) {
          if (ty < 146) {
            if (S.cam.recording)
              CamBleEngine::instance().stopRecording("TOUCH");
            else
              CamBleEngine::instance().startRecording("TOUCH");
          } else if (ty < 216) {
            CamBleEngine::instance().triggerHiLight("TOUCH");
          } else if (ty < 286) {
            queueDeferredBleOp(DEF_CAM_TOGGLE_AUTOREC);
          } else if (tx < 152) {
            if (ty < 322)
              queueDeferredBleOp(DEF_CAM_TOGGLE_HILIGHT);
            else
              queueDeferredBleOp(DEF_CAM_TOGGLE_GPSPUSH);
          }
        } else if (S.cam.candidateCount > 0 && S.cam.state != CAM_ADV_INSTA) {
          int tapped =
              constrain((ty - 76) / 46, 0, (int)S.cam.candidateCount - 1);
          if (tapped == S.cam.focusIdx && S.cam.state != CAM_CONNECTING) {
            queueDeferredBleOp(DEF_CAM_CONNECT_CAND, (int16_t)tapped);
          } else {
            S.cam.focusIdx = tapped;
          }
        }
      }
      return;
    }
    if (ty >= 372 && ty <= 430) {
      if (S.bleTab == BLE_TAB_OBD) {
        if (tx < 198)
          queueDeferredBleOp(DEF_OBD_SCAN, 4);
        else if (tx < 395) {
          if (S.bleState == BLE_LINKED)
            queueDeferredBleOp(DEF_OBD_DISCONNECT);
          else if (S.bleCandidateCount > 0)
            queueDeferredBleOp(DEF_OBD_CONNECT_CAND, S.bleFocusIdx);
          else
            queueDeferredBleOp(DEF_OBD_SCAN, 4);
        } else {
          queueDeferredBleOp(DEF_OBD_FORGET);
        }
      } else if (S.bleTab == BLE_TAB_PHONE) {
        if (tx < 198)
          queueDeferredBleOp(DEF_PHN_SCAN, 4);
        else if (tx < 395) {
          if (S.phone.state == PHN_LINKED)
            queueDeferredBleOp(DEF_PHN_TOGGLE_OUT);
          else if (S.phone.state == PHN_CONNECTING)
            showHudToast(S.uiLang == LANG_ES ? "CONECTANDO MÓVIL..."
                                             : "CONNECTING TO PHONE...",
                         COLOR_AMBER, 800);
          else if (S.phone.candidateCount > 0)
            queueDeferredBleOp(DEF_PHN_CONNECT_CAND, S.phone.focusIdx);
          else
            queueDeferredBleOp(DEF_PHN_ARM_ADV, 0);
        } else {
          queueDeferredBleOp(DEF_PHN_FORGET);
        }
      } else {
        if (tx < 198)
          queueDeferredBleOp(DEF_CAM_SCAN, 4);
        else if (tx < 395) {
          if (S.cam.state == CAM_LINKED) {
            if (S.cam.recording)
              CamBleEngine::instance().stopRecording("TOUCH");
            else
              CamBleEngine::instance().startRecording("TOUCH");
          } else if (S.cam.state == CAM_CONNECTING) {
            showHudToast(S.uiLang == LANG_ES ? "CONECTANDO CÁMARA..."
                                             : "CONNECTING TO CAMERA...",
                         COLOR_AMBER, 800);
          } else if (S.cam.candidateCount > 0) {
            queueDeferredBleOp(DEF_CAM_CONNECT_CAND, S.cam.focusIdx);
          } else {
            queueDeferredBleOp(DEF_CAM_ARM_INSTA_ADV);
          }
        } else {
          queueDeferredBleOp(DEF_CAM_FORGET);
        }
      }
    }
    return;
  }
  if (S.pitOverlayOpen) {
    if (ty <= 42) {
      s_delRecceConfirmUntilMs = 0;
      s_delRecceConfirmIdx = -1;
      s_trackActionConfirmUntilMs = 0;
      s_pitLapsClearConfirmUntilMs = 0;
      if (tx >= 500) {
        S.driverTagEditOpen = false;
        S.trackNameEditOpen = false;
        s_pitLapsViewOpen = false;
        s_pitOpenTrackGroup[0] = '\0';
        S.pitOverlayOpen = false;
      } else {
        S.driverTagEditOpen = false;
        S.trackNameEditOpen = false;
        s_pitOpenTrackGroup[0] = '\0';
        const int tabHit = constrain(tx / 125, 0, 3);
        if (tabHit == 2) {
          s_pitLapsViewOpen = true;
        } else {
          s_pitLapsViewOpen = false;
          S.pitTab = (tabHit == 3) ? PIT_TAB_SYNC : (PitOverlayTab)tabHit;
          S.pitFocusIdx = 0;
          if (S.pitTab == PIT_TAB_TRACKS &&
              TrackSessionManager::instance().trackCount() == 0)
            TrackSessionManager::instance().requestRefreshTracks();
          if (S.pitTab == PIT_TAB_SYNC)
            TrackSessionManager::instance().requestRefreshFsStats();
        }
        AudioEngine::instance().enqueueTone(1550, 14, 0.16f, 1, 0, false);
      }
      return;
    }
    if (s_pitLapsViewOpen && !S.driverTagEditOpen && !S.trackNameEditOpen) {
      if (ty >= 98 && ty < 376 && s_stintLapCount > 0U) {
        const uint8_t row = (uint8_t)((ty - 98) / 46);
        const uint8_t dispIdx = s_stintLapScroll + row;
        if (row < 6U && dispIdx < s_stintLapCount) {
          const uint8_t arrIdx = (uint8_t)(s_stintLapCount - 1U - dispIdx);
          uint8_t fromIdx = S.activeDriverIdx % MAX_DRIVER_PROFILES;
          portENTER_CRITICAL(&s_stintLapMux);
          if (s_stintLapHist && arrIdx < s_stintLapCount) {
            fromIdx = s_stintLapHist[arrIdx].driverIdx;
          }
          portEXIT_CRITICAL(&s_stintLapMux);
          s_reassignFromDrvIdx = fromIdx;
          s_reassignLapHistIdx = (int16_t)arrIdx;
          s_reassignPickerOpen = true;
          AudioEngine::instance().enqueueTone(1600, 18, 0.20f, 1, 0, false);
        }
        return;
      }
      if (ty >= 380) {
        const uint8_t maxScr =
            (s_stintLapCount > 6U) ? (s_stintLapCount - 6U) : 0U;
        if (tx < 156) {
          s_pitLapsClearConfirmUntilMs = 0;
          s_stintLapScroll =
              (s_stintLapScroll >= 4U) ? (s_stintLapScroll - 4U) : 0U;
          AudioEngine::instance().enqueueTone(1550, 16, 0.18f, 1, 0, false);
        } else if (tx >= 304 && tx < 454) {
          s_pitLapsClearConfirmUntilMs = 0;
          s_stintLapScroll = min<uint8_t>(maxScr, s_stintLapScroll + 4U);
          AudioEngine::instance().enqueueTone(1550, 16, 0.18f, 1, 0, false);
        } else if (tx >= 454) {
          if (s_stintLapCount == 0U) {
            s_pitLapsClearConfirmUntilMs = 0;
          } else {
            const uint32_t nowMs = millis();
            if (s_pitLapsClearConfirmUntilMs == 0 ||
                (int32_t)(nowMs - s_pitLapsClearConfirmUntilMs) >= 0) {
              s_pitLapsClearConfirmUntilMs = nowMs + 3800UL;
              AudioEngine::instance().enqueueTone(920, 36, 0.30f, 2, 24, false);
              showHudToast(S.uiLang == LANG_ES ? "TOCA OTRA VEZ PARA BORRAR"
                                               : "TAP AGAIN TO CLEAR LAPS",
                           COLOR_RED, 2000);
            } else {
              s_pitLapsClearConfirmUntilMs = 0;
              clearStintLapHistory();
              AudioEngine::instance().enqueueTone(1150, 22, 0.22f, 1, 0, false);
              showHudToast(S.uiLang == LANG_ES ? "HISTORIAL VUELTAS BORRADO"
                                               : "STINT LAP TABLE CLEARED",
                           hudCol(COLOR_AMBER), 1000);
            }
          }
        }
      }
      return;
    }
    if (S.driverTagEditOpen || S.trackNameEditOpen) {
      if (ty >= 42 && ty <= 96) {
        if (tx >= 414 && S.trackNameEditOpen) {
          S.editTrackIsStage = !S.editTrackIsStage;
        } else if (!S.trackNameEditOpen) {
          S.driverEditField = (tx >= 414) ? 1 : 0;
        }
        AudioEngine::instance().enqueueTone(1650, 14, 0.14f, 1, 0, false);
        return;
      }
      if (ty >= 98 && ty <= 152) {
        int c = constrain((tx - 10) / 58, 0, 9);
        executePitKbKeyActionLocked((uint8_t)c);
        return;
      }
      if (ty >= 153 && ty <= 210) {
        int c = constrain((tx - 10) / 58, 0, 9);
        executePitKbKeyActionLocked((uint8_t)(10 + c));
        return;
      }
      if (ty >= 211 && ty <= 268) {
        int c = constrain((tx - 12) / 64, 0, 8);
        executePitKbKeyActionLocked((uint8_t)(20 + c));
        return;
      }
      if (ty >= 269 && ty <= 327) {
        if (tx >= 444)
          executePitKbKeyActionLocked(36);
        else {
          int c = constrain((tx - 10) / 62, 0, 6);
          executePitKbKeyActionLocked((uint8_t)(29 + c));
        }
        return;
      }
      if (ty >= 328 && ty <= 398) {
        if (tx < 129)
          executePitKbKeyActionLocked(37);
        else if (tx < 231)
          executePitKbKeyActionLocked(38);
        else if (tx < 427)
          executePitKbKeyActionLocked(39);
        else
          executePitKbKeyActionLocked(40);
        return;
      }
      return;
    }
    if (S.pitTab == PIT_TAB_DRIVERS) {
      const int totalDrvPages = max(1, (int)((MAX_DRIVER_PROFILES + 7) / 8));
      const int drvPage =
          constrain((int)S.pitFocusIdx / 8, 0, totalDrvPages - 1);
      // 2x4 Driver Profile Grid (y=80..316)
      if (ty >= 80 && ty <= 316) {
        int col = (tx >= 300) ? 1 : 0;
        int row = constrain((ty - 82) / 58, 0, 3);
        uint8_t idx = (uint8_t)min((int)(MAX_DRIVER_PROFILES - 1),
                                   drvPage * 8 + row * 2 + col);
        S.pitFocusIdx = idx;
        hudSelectDriverUnifiedLocked(idx);
        s_handoverPromptActive = false;
        s_handoverDismissed = true;
        s_pitRecapOpen = false;
        s_pitRecapLaps = 0;
        s_pitRecapBestSec = 0.0f;
        char tMsg[36];
        snprintf(tMsg, sizeof(tMsg), "%s: %s",
                 hudTr(STR_DRIVER_SWITCHED, S.uiLang), S.drivers[idx].name);
        showHudToast(tMsg, COLOR_EMERALD, 1100);
        return;
      }
      // Pagination Strip (y=318..372, matching PIT_TAB_TRACKS)
      if (ty >= 318 && ty <= 372) {
        if (tx < 136 && totalDrvPages > 1) {
          int prevPage = (drvPage - 1 + totalDrvPages) % totalDrvPages;
          S.pitFocusIdx = (int8_t)(prevPage * 8);
          AudioEngine::instance().enqueueTone(1550, 20, 0.20f, 1, 0, false);
        } else if (tx > 468 && totalDrvPages > 1) {
          int nextPage = (drvPage + 1) % totalDrvPages;
          S.pitFocusIdx = (int8_t)(nextPage * 8);
          AudioEngine::instance().enqueueTone(1550, 20, 0.20f, 1, 0, false);
        }
        return;
      }
      if (ty >= 376) {
        if (tx < 198) {
          TrackSessionManager::instance().startNewStintLocked(S);
          if (S.littleFsOk && S.runState == STATE_RUNNING) {
            hudStartTelemetryLog();
          }
          hudTriggerLapSyncMarker(1U, millis());
          showHudToast(hudTr(STR_STINT_STARTED, S.uiLang), COLOR_CYAN, 1100);
        } else if (tx < 395) {
          TrackSessionManager::instance().beginDriverKeyboardLocked(S);
        } else {
          S.track.curLapFlag =
              (S.track.curLapFlag == LAP_INLAP) ? LAP_VALID : LAP_INLAP;
          showHudToast(hudTr(S.track.curLapFlag == LAP_INLAP
                                 ? STR_INLAP_ON
                                 : STR_TOAST_LAP_VALID,
                             S.uiLang),
                       COLOR_PURPLE, 1000);
        }
        return;
      }
    } else if (S.pitTab == PIT_TAB_TRACKS) {
      TrackSessionManager &tm = TrackSessionManager::instance();
      RecceEngine &re = RecceEngine::instance();
      const uint8_t flt = (S.pitTrackFilter <= 6) ? S.pitTrackFilter : 0;
      const bool isRecceSub = (flt == 6);
      const bool inTrackGroup = (!isRecceSub && s_pitOpenTrackGroup[0] != '\0');
      const uint8_t nFlt =
          isRecceSub ? hudStageBrowserCount()
                     : (inTrackGroup
                            ? tm.groupLayoutCount(flt, s_pitOpenTrackGroup)
                            : tm.groupedBrowserCount(flt));
      const int totalPages = max(1, (int)((nFlt + 5) / 6));
      const int curPage =
          (nFlt > 0) ? constrain((int)S.pitFocusIdx / 6, 0, totalPages - 1) : 0;

      // 2-Row Large Category Filter Buttons (y=41..132) or Group Back Banner
      if (ty >= 41 && ty <= 132) {
        if (inTrackGroup && ty > 86) {
          if (tx <= 146) {
            s_pitOpenTrackGroup[0] = '\0';
            S.pitFocusIdx = 0;
            AudioEngine::instance().enqueueTone(1350, 14, 0.16f, 1, 0, false);
          }
          return;
        }
        int newFlt = 0;
        if (ty <= 86) {
          newFlt = (tx < 154) ? 0 : ((tx < 300) ? 1 : ((tx < 446) ? 2 : 3));
        } else {
          newFlt = (tx < 202) ? 4 : ((tx < 398) ? 5 : 6);
        }
        s_pitOpenTrackGroup[0] = '\0';
        S.pitTrackFilter = (uint8_t)newFlt;
        S.pitFocusIdx = 0;
        s_delRecceConfirmUntilMs = 0;
        s_delRecceConfirmIdx = -1;
        s_trackActionConfirmUntilMs = 0;
        AudioEngine::instance().enqueueTone(1550, 14, 0.16f, 1, 0, false);
        if (newFlt == 6) {
          re.requestRefreshSavedList();
        }
        return;
      }
      // 3 Rows x 2 Columns Track / Recce Grid (y=133..325)
      if (ty >= 133 && ty <= 325 && nFlt > 0) {
        int row = constrain((ty - 136) / 64, 0, 2);
        int col = (tx >= 300) ? 1 : 0;
        int pos = curPage * 6 + row * 2 + col;
        if (pos < (int)nFlt) {
          S.pitFocusIdx = (int8_t)pos;
          s_delRecceConfirmUntilMs = 0;
          s_delRecceConfirmIdx = -1;
          s_trackActionConfirmUntilMs = 0;
          if (isRecceSub) {
            bool itemIsStage = false;
            int16_t itemIdx = -1;
            if (hudStageBrowserResolve((uint8_t)pos, itemIsStage, itemIdx)) {
              if (itemIsStage) {
                tm.requestSelectTrackByIndex((uint8_t)itemIdx);
              } else {
                re.requestLoadSavedRecce((uint8_t)itemIdx);
              }
            }
          } else if (inTrackGroup) {
            int16_t realIdx =
                tm.groupLayoutTrackIndex(flt, s_pitOpenTrackGroup, (uint8_t)pos);
            if (realIdx >= 0) {
              tm.requestSelectTrackByIndex((uint8_t)realIdx);
            }
          } else {
            TrackBrowserItem item = {};
            if (tm.groupedBrowserItem(flt, (uint8_t)pos, S.activeTrackId,
                                      item)) {
              if (item.isGroup) {
                strlcpy(s_pitOpenTrackGroup, item.groupName,
                        sizeof(s_pitOpenTrackGroup));
                S.pitFocusIdx = 0;
                AudioEngine::instance().enqueueTone(1650, 18, 0.20f, 1, 0,
                                                    false);
              } else if (item.trackIdx >= 0) {
                tm.requestSelectTrackByIndex((uint8_t)item.trackIdx);
              }
            }
          }
        }
        return;
      }
      // Pagination & Reverse-Direction Strip (y=326..377)
      if (ty >= 326 && ty <= 377) {
        s_trackActionConfirmUntilMs = 0;
        if (tx < 136 && totalPages > 1) {
          int prevPage = (curPage - 1 + totalPages) % totalPages;
          S.pitFocusIdx = (int8_t)(prevPage * 6);
        } else if (tx >= 330 && tx <= 468) {
          if (isRecceSub) {
            re.reverseStageNotes();
          } else {
            hudToggleTrackReverseDirLocked(true);
          }
        } else if (tx > 468 && totalPages > 1) {
          int nextPage = (curPage + 1) % totalPages;
          S.pitFocusIdx = (int8_t)(nextPage * 6);
        }
        return;
      }
      if (ty >= 378) {
        if (isRecceSub) {
          if (tx < 202) {
            if (S.runState == STATE_RUNNING ||
                S.runState == STATE_STAGING_COUNTDOWN) {
              stopActiveStageRunLocked(nullptr);
            }
            S.pitOverlayOpen = false;
            S.stageIdx = 0;
            S.freeStageType = TYPE_RALLY;
            re.enterRecce();
          } else if (tx < 396) {
            if (nFlt > 0) {
              int pos = constrain((int)S.pitFocusIdx, 0, (int)nFlt - 1);
              uint32_t nowMs = millis();
              if (s_delRecceConfirmIdx == pos &&
                  s_delRecceConfirmUntilMs != 0 &&
                  (int32_t)(nowMs - s_delRecceConfirmUntilMs) < 0) {
                s_delRecceConfirmUntilMs = 0;
                s_delRecceConfirmIdx = -1;
                bool itemIsStage = false;
                int16_t itemIdx = -1;
                if (hudStageBrowserResolve((uint8_t)pos, itemIsStage,
                                           itemIdx)) {
                  if (itemIsStage) {
                    const TrackListEntry e = tm.trackEntry((uint8_t)itemIdx);
                    tm.requestDeleteCustomTrack(e.id);
                    showHudToast(S.uiLang == LANG_ES ? "BORRANDO TRAMO..."
                                                     : "DELETING STAGE...",
                                 COLOR_RED, 1200);
                  } else {
                    re.requestDeleteSavedRecce((uint8_t)itemIdx);
                  }
                }
                if (S.pitFocusIdx > 0 && S.pitFocusIdx >= (int8_t)(nFlt - 1)) {
                  S.pitFocusIdx--;
                }
              } else {
                s_delRecceConfirmIdx = pos;
                s_delRecceConfirmUntilMs = nowMs + 3500UL;
                AudioEngine::instance().enqueueTone(920, 36, 0.30f, 2, 24,
                                                    false);
                showHudToast(S.uiLang == LANG_ES ? "TOCA OTRA VEZ PARA BORRAR"
                                                 : "TAP AGAIN TO DELETE",
                             COLOR_RED, 2000);
              }
            }
          } else {
            if (S.runState == STATE_RUNNING ||
                S.runState == STATE_STAGING_COUNTDOWN) {
              stopActiveStageRunLocked(nullptr);
            }
            S.pitOverlayOpen = false;
            S.stageIdx = 0;
            S.freeStageType = TYPE_RALLY;
            re.clearSession();
            re.enterRecce();
          }
        } else if (tx < 300) {
          s_trackActionConfirmUntilMs = 0;
          if (S.gpsFixOk || S.demoSimOn) {
            tm.beginTrackNameKeyboardLocked(S, S.freeStageType == TYPE_RALLY);
          } else {
            showHudToast(hudTr(STR_TOAST_NO_GPS_FIX, S.uiLang), COLOR_RED,
                         1200);
          }
        } else {
          const TrackGateSpec actDelSpec = tm.getActiveTrack();
          const bool isCustActive =
              actDelSpec.isCustom ||
              ((actDelSpec.seriesMask & TRACK_CAT_CUSTOM) != 0) ||
              (strncmp(S.activeTrackId, "CUST", 4) == 0);
          const uint32_t nowMs = millis();
          if (s_trackActionConfirmUntilMs == 0 ||
              (int32_t)(nowMs - s_trackActionConfirmUntilMs) >= 0) {
            s_trackActionConfirmUntilMs = nowMs + 3800UL;
            AudioEngine::instance().enqueueTone(920, 36, 0.30f, 2, 24, false);
            showHudToast(
                isCustActive
                    ? (S.uiLang == LANG_ES ? "TOCA OTRA VEZ PARA BORRAR"
                                           : "TAP AGAIN TO DELETE TRACK")
                    : (S.uiLang == LANG_ES ? "TOCA OTRA VEZ PARA RESETEAR"
                                           : "TAP AGAIN TO RESET BESTS"),
                COLOR_RED, 2000);
          } else {
            s_trackActionConfirmUntilMs = 0;
            if (isCustActive) {
              tm.requestDeleteCustomTrack(S.activeTrackId);
              showHudToast(S.uiLang == LANG_ES ? "BORRANDO PERS..."
                                               : "DELETING CUSTOM...",
                           COLOR_RED, 1100);
            } else {
              tm.resetSessionOverallBestsLocked(S);
              clearStintLapHistory();
              TrackProEngine::instance().resetLapRun();
              showHudToast(hudTr(STR_TOAST_BESTS_CLR, S.uiLang), COLOR_AMBER,
                           1100);
            }
          }
        }
        return;
      }
    } else {
      if (ty >= 76 && ty <= 146 && tx >= 408) {
        if (hudBlockUnsafeWhileDrivingLocked())
          return;
        const uint32_t nowMs = millis();
        if (s_emptyDataConfirmUntilMs == 0 ||
            (int32_t)(nowMs - s_emptyDataConfirmUntilMs) >= 0) {
          s_emptyDataConfirmUntilMs = nowMs + 4000UL;
          AudioEngine::instance().enqueueTone(920, 36, 0.30f, 2, 24, false);
          showHudToast(S.uiLang == LANG_ES ? "TOCA OTRA VEZ PARA VACIAR DATOS"
                                           : "TAP AGAIN TO EMPTY SAVED DATA",
                       COLOR_RED, 2200);
        } else {
          s_emptyDataConfirmUntilMs = 0;
          s_wipeRecordedDataReq = true;
          AudioEngine::instance().enqueueTone(1380, 42, 0.30f, 1, 0, false);
          showHudToast(S.uiLang == LANG_ES ? "VACIANDO DATOS..."
                                           : "EMPTYING DATA...",
                       COLOR_AMBER, 1200);
        }
        return;
      }
      if (ty >= 194 && ty <= 284) {
        S.logRateMode = (uint8_t)((S.logRateMode + 1U) % 4U);
        s_saveSettingsReq = true;
        AudioEngine::instance().enqueueTone(1450, 24, 0.24f, 1, 0, false);
        const char *rmToast =
            (S.logRateMode == 0)
                ? (S.uiLang == LANG_ES ? "GRABAR: 10Hz BIN (DELTA 25Hz)"
                                       : "LOG: 10Hz BIN (TIMING 25Hz)")
                : ((S.logRateMode == 1)
                       ? (S.uiLang == LANG_ES ? "GRABAR: 25Hz BIN (MAX)"
                                              : "LOG: 25Hz BIN (MAX)")
                       : ((S.logRateMode == 2)
                              ? (S.uiLang == LANG_ES
                                     ? "GRABAR: 5Hz BIN (LARGA)"
                                     : "LOG: 5Hz BIN (ENDURANCE)")
                              : (S.uiLang == LANG_ES
                                     ? "SOLO VUELTAS (DELTA 25Hz)"
                                     : "LAPS ONLY (TIMING 25Hz)")));
        showHudToast(rmToast, S.logRateMode == 3 ? COLOR_AMBER : COLOR_BLUE,
                     1400);
        return;
      }
      if (ty >= 292) {
        HudUsbDrive::instance().requestRefresh(true);
        AudioEngine::instance().enqueueTone(1680, 30, 0.28f, 2, 18, false);
        showHudToast(S.uiLang == LANG_ES ? "UNIDAD USB LISTA (RECCE_HUD)"
                                         : "USB DRIVE READY (RECCE_HUD)",
                     COLOR_CYAN, 1600);
        return;
      }
    }
    return;
  }
  if (S.timeslipOpen) {
    if (ty >= 400) {
      if (tx < 225) {
        S.timeslipOpen = false;
        startStageCountdown();
      } else if (tx < 400) {
        S.timeslipOpen = false;
        S.runState = STATE_IDLE;
      } else {
        S.timeslipOpen = false;
        S.menuOpen = true;
        S.menuTab = TAB_STAGES;
      }
    }
    return;
  }
  if (S.runState == STATE_STAGING_COUNTDOWN) {
    if (hudResolveStage(S).type == TYPE_DRAG) {
      if (tx >= 344 && ty >= 50 && ty <= 152) {
        if (S.drag.treeHoldWaiting) {
          S.drag.treeType = (tx < 467) ? TREE_SPORTSMAN : TREE_PRO;
          s_saveSettingsReq = true;
          AudioEngine::instance().enqueueTone(1650, 24, 0.25f, 1, 0, false);
          showHudToast(S.drag.treeType == TREE_PRO
                           ? (S.uiLang == LANG_ES ? "ÁRBOL: PRO (0.400s)"
                                                  : "TREE: PRO (0.400s)")
                           : (S.uiLang == LANG_ES ? "ÁRBOL: SPORTSMAN (0.5s)"
                                                  : "TREE: SPORTSMAN (0.500s)"),
                       hudCol(COLOR_AMBER), 1000);
        } else {
          showHudToast(S.uiLang == LANG_ES ? "ABORTA ÁRBOL PARA CAMBIAR"
                                           : "ABORT TREE FIRST TO SWITCH",
                       hudCol(COLOR_RED), 900);
        }
      } else if (tx >= 344 && ty >= 266 && ty <= 306) {
        if (S.drag.treeHoldWaiting) {
          S.drag.rollout1FtOn = !S.drag.rollout1FtOn;
          s_saveSettingsReq = true;
          AudioEngine::instance().enqueueTone(S.drag.rollout1FtOn ? 1850 : 1250,
                                              24, 0.25f, 1, 0, false);
          showHudToast(S.drag.rollout1FtOn
                           ? (S.uiLang == LANG_ES ? "ROLLOUT 1FT: ACTIVADO"
                                                  : "1FT ROLLOUT: ON")
                           : (S.uiLang == LANG_ES ? "ROLLOUT 1FT: DESACTIVADO"
                                                  : "1FT ROLLOUT: OFF"),
                       hudCol(S.drag.rollout1FtOn ? COLOR_CYAN : COLOR_GRAY),
                       950);
        } else {
          showHudToast(S.uiLang == LANG_ES ? "ABORTA ÁRBOL PARA CAMBIAR"
                                           : "ABORT TREE FIRST TO SWITCH",
                       hudCol(COLOR_RED), 900);
        }
      } else if (tx >= 344 && ty >= 310 && ty <= 398) {
        stopActiveStageRunLocked("TREE ABORTED");
      } else if (S.drag.treeHoldWaiting) {
        DragTimer::instance().beginLightSequence();
      } else {
        releaseStageLaunchNow();
      }
    } else if (ty >= 372) {
      if (tx < 300) {
        releaseStageLaunchNow();
      } else {
        stopActiveStageRunLocked("COUNTDOWN ABORTED");
      }
    }
    return;
  }
  if (S.menuOpen) {
    // Full-screen Track Map inside DRIVE tab
    if (S.menuTab == TAB_STAGES && S.menuFocusIdx == STAGE_COUNT) {
      auto openPitFromMap = [&](PitOverlayTab tab) {
        S.menuOpen = false;
        S.pitOverlayOpen = true;
        S.pitTab = tab;
        S.pitFocusIdx = 0;
        if (tab == PIT_TAB_TRACKS &&
            TrackSessionManager::instance().trackCount() == 0) {
          TrackSessionManager::instance().requestRefreshTracks();
        }
      };
      if (ty <= 44) {
        if (tx > 510) {
          S.menuOpen = false;
        } else {
          S.menuTab = (MenuTab)constrain(tx / 128, 0, 3);
          S.menuFocusIdx = 0;
          s_menuScroll.velY = 0.0f;
          s_menuScroll.animTargetActive = false;
        }
        return;
      }
      if (ty >= 390) {
        if (tx < 150) {
          S.menuFocusIdx = 0;
        } else if (tx < 294) {
          openPitFromMap(PIT_TAB_TRACKS);
        } else if (tx < 438) {
          openPitFromMap(PIT_TAB_DRIVERS);
        } else {
          hudToggleTrackReverseDirLocked(true);
        }
        return;
      }
      if (tx >= 362) {
        openPitFromMap(ty >= 298 ? PIT_TAB_DRIVERS : PIT_TAB_TRACKS);
      }
      return;
    }

    // 1. Fixed Top Tab Bar (y=0..44)
    if (ty <= 44) {
      if (tx > 510) {
        S.menuOpen = false;
      } else {
        S.menuTab = (MenuTab)constrain(tx / 128, 0, 3);
        S.menuFocusIdx = 0;
        s_menuScroll.velY = 0.0f;
        s_menuScroll.animTargetActive = false;
      }
      return;
    }

    MenuLayout lay;
    buildMenuLayout(S, S.menuTab, lay);

    // 2. Slim Section Quick-Jump Bar (y=45..75)
    if (ty <= MENU_VIEW_TOP - 1) {
      if (lay.secCount > 0 && tx >= 6 && tx <= 594) {
        const int gap = 6;
        const int totalW = 580;
        const int pillW =
            (totalW - gap * ((int)lay.secCount - 1)) / (int)lay.secCount;
        for (uint8_t s = 0; s < lay.secCount; s++) {
          const int px = 10 + (int)s * (pillW + gap);
          const int pw = (s + 1U == lay.secCount) ? (590 - px) : pillW;
          if (tx >= px - 3 && tx <= px + pw + 3) {
            menuScrollJumpToSectionLocked(S.menuTab, s, false);
            AudioEngine::instance().enqueueTone(1550, 16, 0.18f, 1, 0, false);
            break;
          }
        }
      }
      return;
    }

    // 3. Pinned Car Profile Bar for CAR tab (y=374..429)
    if (S.menuTab == TAB_VEHICLE && ty > MENU_VIEW_BOT_CAR) {
      if (ty <= 430) {
        if (tx < 202)
          switchCarProfileLocked(0);
        else if (tx < 398)
          switchCarProfileLocked(1);
        else
          switchCarProfileLocked(2);
      }
      return;
    }

    if (ty > lay.viewBottom) {
      return;
    }

    // 4. Hit-Test Scrollable Content
    const uint8_t tabIdx = (uint8_t)S.menuTab % MENU_TAB_COUNT;
    const int contentY =
        (int)(ty - lay.viewTop) + (int)lroundf(s_menuScroll.y[tabIdx]);
    for (uint8_t i = 0; i < lay.rowCount; i++) {
      const MenuRowDef &r = lay.rows[i];
      if (contentY < r.y || contentY > (r.y + r.h))
        continue;

      if (r.kind == MROW_SECTION) {
        return;
      }

      if (r.kind == MROW_DRIVE_SESSION) {
        const int ly = contentY - r.y;
        const uint8_t curIdx = min((uint8_t)(STAGE_COUNT - 1), S.stageIdx);
        const StageDef cs = hudResolveStage(S, curIdx);
        const bool isTrack = (curIdx == 0 && cs.type == TYPE_TRACK);
        const bool isHillClimb =
            (curIdx == 0 && cs.type == TYPE_RALLY && s_hillClimbMode);
        const bool isRally =
            (curIdx == 0 && cs.type == TYPE_RALLY && !s_hillClimbMode);
        const bool isDrag = (curIdx != 0 || cs.type == TYPE_DRAG);

        auto openPitTab = [&](PitOverlayTab tab, uint8_t trkFilter) {
          S.menuOpen = false;
          S.pitOverlayOpen = true;
          S.pitTab = tab;
          S.pitFocusIdx = 0;
          if (tab == PIT_TAB_TRACKS) {
            S.pitTrackFilter = trkFilter;
            if (trkFilter == 6) {
              RecceEngine::instance().requestRefreshSavedList();
            } else if (TrackSessionManager::instance().trackCount() == 0) {
              TrackSessionManager::instance().requestRefreshTracks();
            }
          }
        };

        // Discipline Selector Pills (ly=0..46)
        if (ly <= 46) {
          if (tx < 123) {
            hudSetFreeStageTypeLocked(TYPE_TRACK);
            S.menuFocusIdx = 0;
          } else if (tx < 239) {
            hudSetOpenLoopModeLocked(false);
            S.menuFocusIdx = 0;
          } else if (tx < 355) {
            hudSetOpenLoopModeLocked(true);
            S.menuFocusIdx = 0;
          } else if (tx < 471) {
            if (S.stageIdx == 0) {
              selectStage(1);
              S.menuFocusIdx = 1;
            }
          } else {
            hudSetFreeStageTypeLocked(TYPE_DASH);
            S.menuFocusIdx = 0;
          }
          return;
        }

        // Bottom Launch / Gate Action Bar (ly >= 305)
        if (ly >= 305) {
          if (!isTrack && !isRally && !isHillClimb && !isDrag) {
            S.menuOpen = false;
          } else if (isDrag) {
            if (tx < 200) {
              startStageCountdown();
            } else if (tx < 395) {
              S.activeView = 2;
              S.menuOpen = false;
            } else {
              openPitTab(PIT_TAB_DRIVERS, 0);
            }
          } else {
            if (tx < 200) {
              startStageCountdown();
            } else if (tx < 395) {
              hudToggleStageFlagLocked(0, false);
            } else {
              hudToggleStageFlagLocked(0, true);
            }
          }
          return;
        }

        // Mode-Specific Workspace (ly=48..274)
        if (ly >= 48 && ly <= 274) {
          if (isTrack) {
            S.menuFocusIdx = 0;
            if (ly < 121) {
              S.menuOpen = false;
            } else if (ly < 197) {
              if (tx < 299) {
                S.menuFocusIdx = STAGE_COUNT;
                if (TrackSessionManager::instance().trackCount() == 0) {
                  TrackSessionManager::instance().requestRefreshTracks();
                }
              } else {
                openPitTab(PIT_TAB_TRACKS, 0);
              }
            } else {
              if (tx < 299) {
                openPitTab(PIT_TAB_DRIVERS, 0);
              } else {
                hudToggleFreeGateModeLocked();
              }
            }
          } else if (isRally) {
            S.menuFocusIdx = 0;
            if (ly < 121) {
              S.menuOpen = false;
            } else if (ly < 197) {
              if (tx < 299) {
                openPitTab(PIT_TAB_TRACKS, 6);
              } else {
                hudToggleFreeGateModeLocked();
              }
            } else {
              if (tx < 299) {
                hudCycleCodriverTimingLocked();
              } else {
                S.rallyFlyingStart = !S.rallyFlyingStart;
                s_saveSettingsReq = true;
                AudioEngine::instance().enqueueTone(
                    S.rallyFlyingStart ? 1680 : 1180, 26, 0.24f, 1, 0, false);
                showHudToast(S.rallyFlyingStart
                                 ? (S.uiLang == LANG_ES ? "SALIDA LANZADA: ON"
                                                        : "FLYING START: ON")
                                 : (S.uiLang == LANG_ES ? "SALIDA LANZADA: OFF"
                                                        : "FLYING START: OFF"),
                             S.rallyFlyingStart ? COLOR_EMERALD : COLOR_GRAY,
                             1000);
              }
            }
          } else if (isHillClimb) {
            S.menuFocusIdx = 0;
            if (ly < 121) {
              S.menuOpen = false;
            } else if (ly < 197) {
              if (tx < 299) {
                openPitTab(PIT_TAB_TRACKS, 6);
              } else {
                hudToggleFreeGateModeLocked();
              }
            } else {
              if (tx < 299) {
                S.menuFocusIdx = STAGE_COUNT;
                if (TrackSessionManager::instance().trackCount() == 0) {
                  TrackSessionManager::instance().requestRefreshTracks();
                }
              } else {
                S.rallyFlyingStart = !S.rallyFlyingStart;
                s_saveSettingsReq = true;
                AudioEngine::instance().enqueueTone(
                    S.rallyFlyingStart ? 1680 : 1180, 26, 0.24f, 1, 0, false);
                showHudToast(S.rallyFlyingStart
                                 ? (S.uiLang == LANG_ES ? "SALIDA LANZADA: ON"
                                                        : "FLYING START: ON")
                                 : (S.uiLang == LANG_ES ? "SALIDA LANZADA: OFF"
                                                        : "FLYING START: OFF"),
                             S.rallyFlyingStart ? COLOR_EMERALD : COLOR_GRAY,
                             1000);
              }
            }
          } else if (isDrag) {
            if (ly < 138) {
              const int idx = (tx < 299) ? 1 : 2;
              S.menuFocusIdx = idx;
              if (idx != (int)S.stageIdx) {
                selectStage((uint8_t)idx);
              } else {
                S.menuOpen = false;
              }
            } else if (ly < 218) {
              if (tx < 299) {
                S.drag.treeType =
                    (S.drag.treeType == TREE_PRO) ? TREE_SPORTSMAN : TREE_PRO;
                s_saveSettingsReq = true;
                AudioEngine::instance().enqueueTone(1550, 20, 0.22f, 1, 0,
                                                    false);
                showHudToast(S.drag.treeType == TREE_PRO
                                 ? "TREE: PRO (0.400s)"
                                 : "TREE: SPORTSMAN (0.500s)",
                             hudCol(COLOR_YELLOW), 1000);
              } else {
                S.drag.rollout1FtOn = !S.drag.rollout1FtOn;
                s_saveSettingsReq = true;
                AudioEngine::instance().enqueueTone(
                    S.drag.rollout1FtOn ? 1850 : 1250, 24, 0.22f, 1, 0, false);
                showHudToast(
                    S.drag.rollout1FtOn
                        ? (S.uiLang == LANG_ES ? "ROLLOUT 1FT: ACTIVADO"
                                               : "1FT ROLLOUT: ON")
                        : (S.uiLang == LANG_ES ? "ROLLOUT 1FT: DESACTIVADO"
                                               : "1FT ROLLOUT: OFF"),
                    hudCol(S.drag.rollout1FtOn ? COLOR_CYAN : COLOR_GRAY),
                    1000);
              }
            }
          } else {
            // DASH mode
            S.menuFocusIdx = 0;
            if (ly < 166) {
              S.menuOpen = false;
            } else if (ly < 254) {
              if (tx < 299) {
                openPitTab(PIT_TAB_DRIVERS, 0);
              } else {
                S.menuTab = TAB_HUD;
                S.menuFocusIdx = 0;
                menuResetScrollLocked(TAB_HUD, true);
              }
            }
          }
        }
        return;
      }

      if (r.kind == MROW_SLIDER && r.leftItem >= 0) {
        S.menuFocusIdx = r.leftItem;
        if (handleDisabledSettingActionLocked(S.menuTab, r.leftItem)) {
          return;
        }
        if (tx >= 250 && tx < 314) {
          menuSliderStepLocked(S.menuTab, r.leftItem, -1);
        } else if (tx > 526 && tx <= 592) {
          menuSliderStepLocked(S.menuTab, r.leftItem, +1);
        } else if (tx >= 314 && tx <= 526) {
          const float norm = constrain((float)(tx - 320) / 200.0f, 0.0f, 1.0f);
          menuSliderApplyNormLocked(S.menuTab, r.leftItem, norm, true);
        } else {
          executeShortTap(1);
        }
        return;
      }

      if (r.kind == MROW_PAIR) {
        const int8_t hitItem = (tx < 299) ? r.leftItem : r.rightItem;
        if (hitItem < 0)
          return;
        // Quick tap on "NO OBD >" badge inside Powertrain tile opens BLE OBD
        if (S.menuTab == TAB_VEHICLE && hitItem == VEH_IDX_MODE &&
            !hudHasObdData(S) && tx >= 476 && (contentY - r.y) <= 36) {
          S.menuOpen = false;
          S.bleOverlayOpen = true;
          S.bleTab = BLE_TAB_OBD;
          AudioEngine::instance().enqueueTone(1550, 22, 0.22f, 1, 0, false);
          showHudToast(S.uiLang == LANG_ES ? "ABRIR VINCULACIÓN OBD BLE"
                                           : "OPENING BLE OBD PAIR",
                       hudCol(COLOR_CYAN), 1200);
          return;
        }
        S.menuFocusIdx = hitItem;
        executeShortTap(1);
        return;
      }

      if (r.kind == MROW_FULL && r.leftItem >= 0) {
        S.menuFocusIdx = r.leftItem;
        executeShortTap(1);
        return;
      }
    }
    return;
  }

  if (S.activeView <= 3 && S.alarmPopupHash != 0) {
    int cx = 0, cy = 0, cw = 0, ch = 0;
    getSensorCueRect(S.activeView, cx, cy, cw, ch);
    if (tx >= cx - 6 && tx <= cx + cw + 6 && ty >= cy - 6 &&
        ty <= cy + ch + 6) {
      S.alarmForceOpen = true;
      return;
    }
  }

  if (S.activeView == 4) {
    if (ty <= 48) {
      if (tx < 260) {
        S.menuOpen = true;
        S.menuTab = TAB_VEHICLE;
        S.menuFocusIdx = 0;
        return;
      }
      if (tx >= 445) {
        S.bleOverlayOpen = true;
        S.bleTab = BLE_TAB_OBD;
        return;
      }
      if (!hudHasObdData(S)) {
        S.bleOverlayOpen = true;
        S.bleTab = BLE_TAB_OBD;
        AudioEngine::instance().enqueueTone(1550, 22, 0.22f, 1, 0, false);
        showHudToast(S.uiLang == LANG_ES ? "ABRIR VINCULACIÓN OBD BLE"
                                         : "OPENING BLE OBD PAIR",
                     hudCol(COLOR_CYAN), 1200);
        return;
      }
      if (S.evMode) {
        S.evTelemetrySource = (S.evTelemetrySource == EV_SRC_IMU_FUSION)
                                  ? EV_SRC_OBD_HV_CAN
                                  : EV_SRC_IMU_FUSION;
      } else {
        S.dataSource =
            (S.dataSource == SRC_OBD_GPS) ? SRC_GPS_ONLY : SRC_OBD_GPS;
        showHudToast(
            S.dataSource == SRC_OBD_GPS
                ? (S.uiLang == LANG_ES ? "BUS: OBD BLE+GPS"
                                       : "BUS: BLE OBD+GPS")
                : (S.uiLang == LANG_ES ? "BUS: SOLO GPS" : "BUS: GPS ONLY"),
            COLOR_CYAN, 1000);
      }
      s_saveSettingsReq = true;
      computeEvPowerAndBraking(S.longG, S.speedKph, false);
      return;
    }
    if (tx < 300 && ty >= 50 && ty <= 205 && !isObdActiveState(S)) {
      S.bleOverlayOpen = true;
      S.bleTab = BLE_TAB_OBD;
      return;
    }
    if (ty >= 370) {
      S.menuOpen = true;
      S.menuTab = TAB_SYSTEM;
      S.menuFocusIdx = 0;
      return;
    }
  }

  if (S.activeView == 3) {
    if (ty <= 50) {
      if (tx < 160) {
        S.menuOpen = true;
        S.menuTab = TAB_STAGES;
        S.menuFocusIdx = 0;
        return;
      }
      if (tx >= 530) {
        S.menuOpen = true;
        S.menuTab = TAB_VEHICLE;
        S.menuFocusIdx = 0;
        return;
      }
      if (tx >= 280) {
        s_zeroImuReq = true;
        S.longG = S.latG = S.peakG = S.peakLongG = S.peakLatG = S.peakAccelG =
            S.peakBrakeG = S.peakLatMaxG = 0.0f;
        showHudToast(hudTr(STR_TOAST_IMU_ZEROED, S.uiLang), hudCol(COLOR_CYAN),
                     1000);
        return;
      }
    }
    if ((tx >= 350 && ty >= 290) ||
        (s_imuRemountTiltWarn && tx < 346 && ty >= 392)) {
      s_zeroImuReq = true;
      s_imuRemountTiltWarn = false;
      s_imuRemountTiltDeg = 0.0f;
      s_imuRemountStillSec = 0.0f;
      S.longG = S.latG = S.peakG = S.peakLongG = S.peakLatG = S.peakAccelG =
          S.peakBrakeG = S.peakLatMaxG = 0.0f;
      AudioEngine::instance().enqueueTone(1680, 32, 0.26f, 2, 24, false);
      showHudToast(hudTr(STR_TOAST_IMU_ZEROED, S.uiLang), hudCol(COLOR_CYAN),
                   1000);
      return;
    }
  }

  if (S.runState == STATE_FINISHED && S.activeView <= 2 && ty >= 245 &&
      ty <= 316 && tx >= 76 && tx <= 524) {
    if (tx < 300) {
      startStageCountdown();
    } else {
      S.pitOverlayOpen = true;
      S.pitTab = PIT_TAB_SYNC;
      S.pitFocusIdx = 0;
      TrackSessionManager::instance().requestRefreshFsStats();
    }
    return;
  }

  // Drag Hub View (View 2): Tree Mode pills, Stage/Start Tree button,
  // Stages/Menu/View navigation
  if (S.activeView == 2 && hudResolveStage(S).type == TYPE_DRAG) {
    if (ty < 64) {
      if (tx < 170) {
        S.menuOpen = true;
        S.menuTab = TAB_STAGES;
        S.menuFocusIdx = 0;
      } else if (tx < 430) {
        S.drag.treeType = (tx < 296) ? TREE_SPORTSMAN : TREE_PRO;
        s_saveSettingsReq = true;
        AudioEngine::instance().enqueueTone(1650, 24, 0.25f, 1, 0, false);
        showHudToast(S.drag.treeType == TREE_PRO
                         ? (S.uiLang == LANG_ES ? "ÁRBOL: PRO (0.400s)"
                                                : "TREE: PRO (0.400s)")
                         : (S.uiLang == LANG_ES ? "ÁRBOL: SPORTSMAN (0.5s)"
                                                : "TREE: SPORTSMAN (0.500s)"),
                     hudCol(COLOR_AMBER), 1000);
      } else {
        S.menuOpen = true;
        S.menuTab = TAB_VEHICLE;
        S.menuFocusIdx = 0;
      }
      return;
    }
    if (ty >= 390 && tx >= 436) {
      cycleDrivingView(+1);
      return;
    }
    if (S.runState != STATE_RUNNING) {
      startStageCountdown();
    } else {
      cycleDrivingView(+1);
    }
    return;
  }

  // Track Map Hub View (View 2 in Track Mode / Custom Stage Map): Header
  // pills, Sectors/Driver cards & bottom bar (TRACKS | DRIVER |
  // START/VIEW)
  if (S.activeView == 2 && hudUseView2TrackMap(S, hudResolveStage(S))) {
    auto openPitTab = [&](PitOverlayTab tab) {
      s_pitLapsViewOpen = false;
      S.pitOverlayOpen = true;
      S.pitTab = tab;
      S.pitFocusIdx = 0;
      if (TrackSessionManager::instance().trackCount() == 0)
        TrackSessionManager::instance().requestRefreshTracks();
    };
    if (ty < 56) {
      if (tx < 216) {
        openPitTab(PIT_TAB_TRACKS);
      } else if (tx < 326) {
        openPitTab(PIT_TAB_DRIVERS);
      } else if (tx < 424) {
        hudToggleTrackReverseDirLocked(true);
      } else {
        S.menuOpen = true;
        S.menuTab = TAB_VEHICLE;
        S.menuFocusIdx = 0;
      }
      return;
    }
    if (ty >= 390) {
      if (tx < 200) {
        openPitTab(PIT_TAB_TRACKS);
      } else if (tx < 394) {
        openPitTab(PIT_TAB_DRIVERS);
      } else if (S.runState == STATE_IDLE || S.runState == STATE_FINISHED) {
        startStageCountdown();
      } else {
        cycleDrivingView(+1);
      }
      return;
    }
    if (tx >= 362) {
      if (ty >= 298) {
        openPitTab(PIT_TAB_DRIVERS);
      } else {
        openPitTab(PIT_TAB_TRACKS);
      }
      return;
    }
    const uint8_t v2StIdx = (S.stageIdx < STAGE_COUNT) ? S.stageIdx : 0;
    if (!TrackSessionManager::instance().getActiveTrack().sf.valid &&
        hud_pure::isNullIslandCoord(S.customLat[v2StIdx],
                                    S.customLon[v2StIdx])) {
      openPitTab(PIT_TAB_TRACKS);
    }
    return;
  }

  const StageDef curSt = hudResolveStage(S);

  // Pit-Lane Pre-Flight Readiness Bar (y=240..288 in idle hero footer)
  if (shouldShowPitPreflight(S, curSt) && ty >= 240 && ty <= 288) {
    if (tx < 192) {
      if (s_imuRemountTiltWarn && S.imuOnline && !S.demoSimOn) {
        s_zeroImuReq = true;
        s_imuRemountTiltWarn = false;
        s_imuRemountTiltDeg = 0.0f;
        s_imuRemountStillSec = 0.0f;
        AudioEngine::instance().enqueueTone(1680, 32, 0.26f, 2, 24, false);
        showHudToast(S.uiLang == LANG_ES ? "IMU PUESTO A CERO (NIVEL OK)"
                                         : "IMU TARED (LEVEL OK)",
                     hudCol(PAL_GREEN), 1400);
      } else {
        S.gpsDebugOpen = true;
        AudioEngine::instance().enqueueTone(1550, 18, 0.20f, 1, 0, false);
      }
    } else if (tx < 400) {
      const TrackGateSpec actTrk =
          TrackSessionManager::instance().getActiveTrack();
      const bool hasTrackGate =
          actTrk.sf.valid ||
          (S.stageIdx < STAGE_COUNT && S.customGateValid[S.stageIdx]);
      if (!hasTrackGate && (S.gpsFixOk || S.demoSimOn)) {
        hudToggleStageFlagLocked(S.stageIdx, false);
      } else {
        s_pitLapsViewOpen = false;
        S.pitOverlayOpen = true;
        S.pitTab = PIT_TAB_TRACKS;
        S.pitFocusIdx = 0;
        if (TrackSessionManager::instance().trackCount() == 0) {
          TrackSessionManager::instance().requestRefreshTracks();
        }
        AudioEngine::instance().enqueueTone(1550, 18, 0.20f, 1, 0, false);
      }
    } else {
      s_handoverPromptActive = false;
      s_handoverDismissed = true;
      s_pitLapsViewOpen = false;
      S.pitOverlayOpen = true;
      S.pitTab = PIT_TAB_DRIVERS;
      S.pitFocusIdx = (int8_t)S.activeDriverIdx;
      AudioEngine::instance().enqueueTone(1550, 18, 0.20f, 1, 0, false);
    }
    return;
  }

  // Rally Repeat Last Pacenote Tap Zone (View 0 center-header or View 2
  // left severity tile) — placed above header speed-lock so driver can replay
  // notes while moving
  if (curSt.type == TYPE_RALLY && !isHillClimbActive(S, curSt) &&
      ((S.activeView == 0 && ty >= 14 && ty <= 76 && tx >= 185 && tx < 400) ||
       (S.activeView == 2 && !hudUseView2TrackMap(S, curSt) && ty >= 12 &&
        ty <= 318 && tx < 300))) {
    hudRepeatLastPacenoteLocked();
    return;
  }

  // Top Header interactive zones (Views 0, 1, 2) — Speed-Locked > 10 km/h
  if (ty < 76) {
    if (hudBlockUnsafeWhileDrivingLocked()) {
      return;
    }
    if (S.activeView <= 1 && curSt.type == TYPE_TRACK && tx < 116) {
      // Tap 3-letter Green Driver Pill -> open Driver Switcher directly
      s_handoverPromptActive = false;
      s_handoverDismissed = true;
      s_pitLapsViewOpen = false;
      S.pitOverlayOpen = true;
      S.pitTab = PIT_TAB_DRIVERS;
      S.pitFocusIdx = (int8_t)S.activeDriverIdx;
      AudioEngine::instance().enqueueTone(1550, 18, 0.20f, 1, 0, false);
      return;
    }
    if (tx < 185) {
      S.menuOpen = true;
      S.menuTab = TAB_STAGES;
      S.menuFocusIdx = 0;
      return;
    }
    if ((tx >= 400) || (ty < 42 && tx >= 185)) {
      S.menuOpen = true;
      S.menuTab = TAB_VEHICLE;
      S.menuFocusIdx = 0;
      return;
    }
  }

  // Left Stop Rail on Views 0..2 when RUNNING
  if (S.activeView <= 2 && curSt.type != TYPE_DASH &&
      !(S.activeView == 2 && curSt.type == TYPE_DRAG) &&
      S.runState == STATE_RUNNING && tx <= 46 && ty >= 142 && ty <= 248) {
    stopActiveStageRunLocked("RUN STOPPED");
    return;
  }

  // Bottom Edge Recce Pull Handle (Rally/Stage mode only — disabled in Hill
  // Climb)
  if (ty >= 418 && tx >= 200 && tx <= 400 && curSt.type == TYPE_RALLY &&
      !isHillClimbActive(S, curSt)) {
    if (S.runState == STATE_RUNNING || S.runState == STATE_STAGING_COUNTDOWN) {
      stopActiveStageRunLocked(nullptr);
    }
    RecceEngine::instance().enterRecce();
    return;
  }

  // View 0 Track Running Gear Box -> Pit Limiter Toggle
  if (S.activeView == 0 && curSt.type == TYPE_TRACK &&
      S.runState == STATE_RUNNING && ty >= 320 && tx >= 300 && tx <= 400) {
    S.track.pitLimiterOn = !S.track.pitLimiterOn;
    showHudToast(S.track.pitLimiterOn ? "PIT LIMITER ON (60)"
                                      : "PIT LIMITER OFF",
                 hudCol(COLOR_CYAN), 1000);
    return;
  }

  cycleDrivingView(+1);
  AudioEngine::instance().enqueueTone(1950, 18, 0.20f, 1, 0, false);
}

bool isAnyModalOverlayOpenLocked(uint32_t nowMs) {
  return S.menuOpen || S.bleOverlayOpen || S.recce.active || S.pitOverlayOpen ||
         S.gpsDebugOpen || S.timeslipOpen || S.driverTagEditOpen ||
         S.trackNameEditOpen || s_lapDebugOpen || s_mountPickerOpen ||
         s_quickLegendOpen || s_pitRecapOpen || s_imuCalStep > 0 ||
         s_touchCalStep > 0 || S.alarmPopupVisible || S.ignSleepActive ||
         !S.faultBannerDismissed || isHudSevereAlertActive(nowMs);
}

static void handleTouchSwipeLocked(int16_t dx, int16_t dy, int16_t startX,
                                   int16_t startY) {
  if (isHudSevereAlertActive(millis()) || s_alarmDemoLoopOn) {
    stopAlarmDemoLoopLocked(true);
    return;
  }
  if (cancelSleepOrFaultBannerLocked())
    return;
  if (s_imuCalStep > 0 || s_touchCalStep > 0 || s_mountPickerOpen ||
      s_quickLegendOpen || s_pitRecapOpen)
    return;
  if (S.friendsModeLocked) {
    if (S.pitOverlayOpen && S.friendsOverlayTab == 0 && abs(dx) > abs(dy) &&
        abs(dx) >= 40) {
      uint8_t created[MAX_DRIVER_PROFILES] = {};
      const uint8_t createdCnt = hudBuildFriendsCreatedDrivers(S, created);
      if (createdCnt > 1) {
        const uint8_t nextIdx = hud_pure::stepCreatedDriver(
            created, createdCnt, S.activeDriverIdx, (dx < 0) ? +1 : -1);
        switchFriendsDriverLocked(nextIdx, false);
        TrackSessionManager::instance().requestSaveDriversAndNvs();
      } else {
        AudioEngine::instance().enqueueTone(1550, 16, 0.16f, 1, 0, false);
      }
      return;
    }
    if (S.pitOverlayOpen && S.friendsOverlayTab == 2 && abs(dy) >= abs(dx) &&
        abs(dy) >= 32) {
      portENTER_CRITICAL(&s_stintLapMux);
      const uint8_t maxScr =
          (s_stintLapCount > 6U) ? (s_stintLapCount - 6U) : 0U;
      if (dy < 0) {
        s_stintLapScroll = min<uint8_t>(maxScr, s_stintLapScroll + 3U);
      } else {
        s_stintLapScroll =
            (s_stintLapScroll >= 3U) ? (s_stintLapScroll - 3U) : 0U;
      }
      portEXIT_CRITICAL(&s_stintLapMux);
      AudioEngine::instance().enqueueTone(1550, 14, 0.16f, 1, 0, false);
      return;
    }
    if (!S.pitOverlayOpen && abs(dx) > abs(dy) && abs(dx) >= 40) {
      cycleDrivingView(dx < 0 ? +1 : -1);
      AudioEngine::instance().enqueueTone(1850, 18, 0.20f, 1, 0, false);
    }
    return;
  }
  if (S.powerPhase == PHASE_BOOT || S.powerPhase == PHASE_GNSS_ACQ ||
      S.powerPhase == PHASE_SLEEP)
    return;

  const int16_t adx = abs(dx);
  const int16_t ady = abs(dy);

  if (s_lapDebugOpen && adx > ady && adx >= 36) {
    s_lapDebugPage = (uint8_t)((s_lapDebugPage + 1U) & 1U);
    AudioEngine::instance().enqueueTone(1550, 18, 0.20f, 1, 0, false);
    return;
  }

  if (S.pitOverlayOpen && !S.friendsModeLocked && s_pitLapsViewOpen &&
      ady >= adx && ady >= 32) {
    portENTER_CRITICAL(&s_stintLapMux);
    const uint8_t maxScr = (s_stintLapCount > 6U) ? (s_stintLapCount - 6U) : 0U;
    if (dy < 0) {
      s_stintLapScroll = min<uint8_t>(maxScr, s_stintLapScroll + 3U);
    } else {
      s_stintLapScroll =
          (s_stintLapScroll >= 3U) ? (s_stintLapScroll - 3U) : 0U;
    }
    portEXIT_CRITICAL(&s_stintLapMux);
    AudioEngine::instance().enqueueTone(1550, 14, 0.16f, 1, 0, false);
    return;
  }

  // 1. Vertical Swipes: Pull Down from Top (Settings / Close Overlays) |
  // Pull Up from Bottom (Recce / Close Menu)
  if (ady >= adx) {
    if (dy > 0 && startY < 135) {
      if (s_lapDebugOpen) {
        s_lapDebugOpen = false;
      } else if (S.gpsDebugOpen) {
        S.gpsDebugOpen = false;
      } else if (S.pitOverlayOpen) {
        S.driverTagEditOpen = false;
        S.trackNameEditOpen = false;
        S.pitOverlayOpen = false;
      } else if (S.recce.active) {
        RecceEngine::instance().exitRecce();
      } else if (S.bleOverlayOpen) {
        S.bleOverlayOpen = false;
      } else if (S.timeslipOpen) {
        S.timeslipOpen = false;
        S.runState = STATE_IDLE;
      } else if (!S.menuOpen && S.runState != STATE_STAGING_COUNTDOWN) {
        if (hudBlockUnsafeWhileDrivingLocked())
          return;
        S.menuOpen = true;
        S.menuTab = TAB_VEHICLE;
        S.menuFocusIdx = 0;
        menuResetScrollLocked(TAB_VEHICLE, true);
        AudioEngine::instance().enqueueTone(1450, 22, 0.22f, 1, 0, false);
      }
      return;
    }
    if (dy < 0 && startY >= 240) {
      if (s_lapDebugOpen) {
        s_lapDebugOpen = false;
      } else if (S.gpsDebugOpen) {
        S.gpsDebugOpen = false;
      } else if (S.pitOverlayOpen) {
        S.driverTagEditOpen = false;
        S.trackNameEditOpen = false;
        S.pitOverlayOpen = false;
      } else if (S.menuOpen) {
        if (S.menuTab == TAB_STAGES && S.menuFocusIdx == STAGE_COUNT) {
          S.menuOpen = false;
          AudioEngine::instance().enqueueTone(1250, 20, 0.20f, 1, 0, false);
        }
      } else if (S.bleOverlayOpen) {
        S.bleOverlayOpen = false;
      } else if (S.timeslipOpen) {
        S.timeslipOpen = false;
        S.runState = STATE_IDLE;
      } else if (!S.recce.active && S.runState != STATE_STAGING_COUNTDOWN &&
                 startY >= 310) {
        if (hudResolveStage(S).type == TYPE_RALLY && !isHillClimbActive(S)) {
          if (S.runState == STATE_RUNNING ||
              S.runState == STATE_STAGING_COUNTDOWN) {
            stopActiveStageRunLocked(nullptr);
          }
          S.bleOverlayOpen = false;
          S.timeslipOpen = false;
          RecceEngine::instance().enterRecce();
        }
      }
      return;
    }
    return;
  }

  // 2. Left-Edge Slide-to-Start Sequence (startX < 105, sliding right)
  if (!S.menuOpen && !S.recce.active && !S.bleOverlayOpen &&
      !S.pitOverlayOpen && !S.gpsDebugOpen && startX < 105 && dx > 0) {
    if (S.runState == STATE_STAGING_COUNTDOWN) {
      if (hudResolveStage(S).type == TYPE_DRAG && S.drag.treeHoldWaiting) {
        DragTimer::instance().beginLightSequence();
      } else {
        releaseStageLaunchNow();
      }
    } else if (S.runState == STATE_IDLE || S.runState == STATE_FINISHED) {
      startStageCountdown();
    } else {
      cycleDrivingView(-1);
      AudioEngine::instance().enqueueTone(1850, 18, 0.20f, 1, 0, false);
    }
    return;
  }

  // 3. Horizontal Swipes: Tabs inside Overlays, or Views 0..4 navigation
  if (S.menuOpen) {
    S.menuTab = (MenuTab)(((int)S.menuTab + (dx < 0 ? 1 : 3)) % 4);
    S.menuFocusIdx = 0;
    AudioEngine::instance().enqueueTone(1650, 18, 0.20f, 1, 0, false);
    return;
  }
  if (S.bleOverlayOpen) {
    S.bleTab = (BleOverlayTab)(((int)S.bleTab + (dx < 0 ? 1 : 2)) % 3);
    maybeAutoScanPhoneTabLocked();
    AudioEngine::instance().enqueueTone(1650, 18, 0.20f, 1, 0, false);
    return;
  }
  if (S.recce.active) {
    S.recce.modPage = (uint8_t)((S.recce.modPage + (dx < 0 ? 1 : 3)) & 0x03);
    return;
  }
  if (S.runState == STATE_STAGING_COUNTDOWN) {
    if (dx < 0) {
      stopActiveStageRunLocked("COUNTDOWN ABORTED");
    }
    return;
  }
  if (!S.timeslipOpen && !S.pitOverlayOpen && !S.gpsDebugOpen) {
    cycleDrivingView(dx < 0 ? +1 : -1);
    AudioEngine::instance().enqueueTone(1850, 18, 0.20f, 1, 0, false);
  }
}

HUDState *s_renderSnapPtr =
    nullptr; // PSRAM-backed Core-1 snapshot (saves 11.2KB internal DRAM)
HUDState *s_dragSnapStatePtr = nullptr;
FingerDragKind s_fDragKind = FDRAG_NONE;
static int8_t s_fDragDir = 0;
static uint8_t s_fDragTargetIdx = 0;
float s_fDragOff = 0.0f;
static float s_fVelX = 0.0f;
static float s_fVelY = 0.0f;
bool s_fAnimActive = false;
static float s_fAnimTarget = 0.0f;
static float s_fAnimVel = 0.0f;
static int16_t s_prevDragVertVis = -1;
static bool s_fAnimCommit = false;
static bool s_fDragCloseIsBle = false;
static int16_t s_fDragAnchorX = 0;
static int16_t s_fDragAnchorY = 0;
volatile bool s_touchDownLive = false;

static bool sampleTouchPointFast(int16_t &outX, int16_t &outY) {
  if (!xWireMutex || xSemaphoreTake(xWireMutex, pdMS_TO_TICKS(2)) != pdTRUE) {
    return false;
  }
  bool ok = false;
  int16_t rx = 0, ry = 0;
  if (amoled.hasTouch()) {
    uint8_t pts = amoled.getPoint(&rx, &ry, 1);
    if (pts > 0 && rx >= -60 && rx <= SCREEN_WIDTH + 60 && ry >= -60 &&
        ry <= SCREEN_HEIGHT + 60) {
      s_lastRawTouchX = rx;
      s_lastRawTouchY = ry;
      applyTouchCalibration(rx, ry, outX, outY);
      s_lastCalTouchX = outX;
      s_lastCalTouchY = outY;
      ok = true;
    }
  }
  xSemaphoreGive(xWireMutex);
  return ok;
}

static void renderHudStateIntoBuf(const HUDState &st,
                                  const HudDisplayNote &note, uint16_t *dstBuf,
                                  bool reuseLiveCanvas) {
  if (!s_canvasReady || !dstBuf)
    return;
  if (reuseLiveCanvas) {
    if (s_canvasHasLiveFrame) {
      memcpy(dstBuf, canvas.getBuffer(), DisplayFastEngine::FRAME_BYTES);
      return;
    }
    DisplayFastEngine &disp = DisplayFastEngine::instance();
    if (disp.isReady() && disp.txBuf()) {
      disp.waitIdle();
      memcpy(dstBuf, disp.txBuf(), DisplayFastEngine::FRAME_BYTES);
      return;
    }
  }
  const bool prevRecRects = s_recordingLiveHitRects;
  s_recordingLiveHitRects = false;
  renderDisplayScene(st, note);
  s_recordingLiveHitRects = prevRecRects;
  s_canvasHasLiveFrame = false;
  memcpy(dstBuf, canvas.getBuffer(), DisplayFastEngine::FRAME_BYTES);
}

static void executeFingerDragRenderOffLock(const FingerDragRenderJob &job) {
  if (!job.active || !s_renderSnapPtr || !s_dragSnapStatePtr)
    return;
  DisplayFastEngine &disp = DisplayFastEngine::instance();
  if (!disp.isReady() || !disp.snapA() || !disp.snapB())
    return;
  uint16_t *baseBuf = job.swapAB ? disp.snapB() : disp.snapA();
  uint16_t *targetBuf = job.swapAB ? disp.snapA() : disp.snapB();
  // Base runs first so it can fast-copy live canvas before target
  // overwrites it.
  renderHudStateIntoBuf(s_renderSnap, job.note, baseBuf, true);
  if (job.needTarget) {
    renderHudStateIntoBuf(s_dragSnapState, job.note, targetBuf, false);
  }
}

static bool engageFingerDragLocked(int16_t startX, int16_t startY, int16_t dx,
                                   int16_t dy, FingerDragRenderJob &job) {
  job = {};
  if (!s_renderSnapPtr || !s_dragSnapStatePtr)
    return false;
  if (S.powerPhase == PHASE_BOOT || S.powerPhase == PHASE_GNSS_ACQ ||
      S.powerPhase == PHASE_SLEEP)
    return false;
  if (S.pitOverlayOpen || S.gpsDebugOpen || S.driverTagEditOpen ||
      S.trackNameEditOpen)
    return false;
  DisplayFastEngine &disp = DisplayFastEngine::instance();
  if (!disp.isReady() || !disp.snapA() || !disp.snapB())
    return false;
  if (S.alarmPopupVisible || S.ignSleepActive || !S.faultBannerDismissed ||
      s_imuCalStep > 0 || s_touchCalStep > 0 || s_pitRecapOpen ||
      isHudSevereAlertActive(millis()))
    return false;

  const int16_t adx = abs(dx), ady = abs(dy);
  bool horiz = false;
  if (adx * 10 >= ady * 11 && adx >= 5) {
    horiz = true;
  } else if (ady * 10 >= adx * 13 && ady >= 5) {
    horiz = false;
  } else if (max(adx, ady) >= 12) {
    horiz = (adx >= ady);
  } else {
    return false;
  }
  if (S.friendsModeLocked && !horiz)
    return false;

  const int16_t sdx = dx;
  const int16_t sdy = dy;
  s_fAnimActive = false;
  s_fAnimVel = 0.0f;
  s_prevDragVertVis = -1;
  s_fDragCloseIsBle = false;

  auto prepareJob = [&](bool needTarget, bool swapAB) {
    s_renderSnap = S;
    if (needTarget) {
      s_dragSnapState = S;
    }
    const StageDef curSt = hudResolveStage(S);
    job.note = resolveActiveHudNote(curSt, S);
    job.active = true;
    job.needTarget = needTarget;
    job.swapAB = swapAB;
  };

  if (S.bleOverlayOpen) {
    if (horiz) {
      s_fDragKind = FDRAG_BLE_TAB_H;
      s_fDragDir = (dx < 0) ? +1 : -1;
      s_fDragTargetIdx =
          (uint8_t)(((int)S.bleTab + (s_fDragDir > 0 ? 1 : 2)) % 3);
      prepareJob(true, false);
      s_dragSnapState.bleTab = (BleOverlayTab)s_fDragTargetIdx;
      s_fDragOff = constrain((float)sdx, -600.0f, 600.0f);
      return true;
    }
    if (dy < 0 && startY >= 160) {
      s_fDragKind = FDRAG_OVERLAY_PUSH_UP;
      s_fDragCloseIsBle = true;
      prepareJob(true, true);
      s_dragSnapState.bleOverlayOpen = false;
      s_fDragOff = constrain((float)sdy, -450.0f, 0.0f);
      return true;
    }
    return false;
  }

  if (s_lapDebugOpen || s_mountPickerOpen || s_quickLegendOpen) {
    return false;
  }

  if (S.menuOpen) {
    if (horiz && abs(dx) * 5 >= abs(dy) * 7) {
      s_fDragKind = FDRAG_MENU_TAB_H;
      s_fDragDir = (dx < 0) ? +1 : -1;
      s_fDragTargetIdx =
          (uint8_t)(((int)S.menuTab + (s_fDragDir > 0 ? 1 : 3)) % 4);
      prepareJob(true, false);
      s_dragSnapState.menuTab = (MenuTab)s_fDragTargetIdx;
      s_dragSnapState.menuFocusIdx = 0;
      s_fDragOff = constrain((float)sdx, -600.0f, 600.0f);
      return true;
    }
    if (S.menuTab == TAB_STAGES && S.menuFocusIdx == STAGE_COUNT && dy < 0 &&
        startY >= 160) {
      s_fDragKind = FDRAG_OVERLAY_PUSH_UP;
      s_fDragCloseIsBle = false;
      prepareJob(true, true);
      s_dragSnapState.menuOpen = false;
      s_fDragOff = constrain((float)sdy, -450.0f, 0.0f);
      return true;
    }
    return false;
  }

  if (S.recce.active) {
    if (!horiz && dy > 0 && startY < 160) {
      s_fDragKind = FDRAG_RECCE_PUSH_DOWN;
      prepareJob(true, true);
      s_dragSnapState.recce.active = false;
      s_fDragOff = constrain((float)sdy, 0.0f, 450.0f);
      return true;
    }
    return false;
  }

  if (S.timeslipOpen || S.runState == STATE_STAGING_COUNTDOWN)
    return false;

  if (horiz) {
    s_fDragKind = FDRAG_VIEW_H;
    s_fDragDir = (dx < 0) ? +1 : -1;
    s_fDragTargetIdx =
        S.friendsModeLocked
            ? nextFriendsDrivingView(S.activeView, s_fDragDir)
            : hud_pure::nextDrivingView(
                  S.activeView, (uint8_t)hudResolveStage(S).type, s_fDragDir);
    prepareJob(true, false);
    s_dragSnapState.activeView = s_fDragTargetIdx;
    s_fDragOff = constrain((float)sdx, -600.0f, 600.0f);
    return true;
  }

  if (dy > 0 && startY < 160) {
    if (S.speedKph > 10.0f && !S.demoSimOn) {
      return false;
    }
    s_fDragKind = FDRAG_MENU_PULL_DOWN;
    prepareJob(true, false);
    s_dragSnapState.menuOpen = true;
    s_dragSnapState.menuTab = TAB_VEHICLE;
    s_dragSnapState.menuFocusIdx = 0;
    s_fDragOff = constrain((float)sdy, 0.0f, 450.0f);
    return true;
  }

  if (dy < 0 && startY >= 240) {
    if (hudResolveStage(S).type != TYPE_RALLY || isHillClimbActive(S)) {
      return false;
    }
    s_fDragKind = FDRAG_RECCE_PULL_UP;
    prepareJob(true, false);
    s_dragSnapState.recce.active = true;
    s_dragSnapState.recce.recState = 1;
    s_fDragOff = constrain((float)sdy, -450.0f, 0.0f);
    return true;
  }

  return false;
}

static void updateFingerDragLocked(int16_t dx, int16_t dy, bool &needReRenderB,
                                   HudDisplayNote &noteB) {
  needReRenderB = false;
  if (!s_dragSnapStatePtr)
    return;
  switch (s_fDragKind) {
  case FDRAG_VIEW_H:
  case FDRAG_MENU_TAB_H:
  case FDRAG_BLE_TAB_H: {
    if (dx != 0) {
      int8_t wantDir = (dx < 0) ? +1 : -1;
      if (wantDir != s_fDragDir) {
        s_fDragDir = wantDir;
        s_dragSnapState = S;
        if (s_fDragKind == FDRAG_VIEW_H) {
          s_fDragTargetIdx =
              S.friendsModeLocked
                  ? nextFriendsDrivingView(S.activeView, wantDir)
                  : hud_pure::nextDrivingView(S.activeView,
                                              (uint8_t)hudResolveStage(S).type,
                                              wantDir);
          s_dragSnapState.activeView = s_fDragTargetIdx;
        } else if (s_fDragKind == FDRAG_MENU_TAB_H) {
          s_fDragTargetIdx =
              (uint8_t)(((int)S.menuTab + (wantDir > 0 ? 1 : 3)) % 4);
          s_dragSnapState.menuTab = (MenuTab)s_fDragTargetIdx;
          s_dragSnapState.menuFocusIdx = 0;
        } else {
          s_fDragTargetIdx =
              (uint8_t)(((int)S.bleTab + (wantDir > 0 ? 1 : 2)) % 3);
          s_dragSnapState.bleTab = (BleOverlayTab)s_fDragTargetIdx;
        }
        const StageDef curSt = hudResolveStage(S);
        noteB = resolveActiveHudNote(curSt, S);
        needReRenderB = true;
      }
    }
    s_fDragOff = constrain((float)dx, -600.0f, 600.0f);
    break;
  }
  case FDRAG_MENU_PULL_DOWN:
  case FDRAG_RECCE_PUSH_DOWN:
    s_fDragOff = constrain((float)dy, 0.0f, 450.0f);
    break;
  case FDRAG_OVERLAY_PUSH_UP:
  case FDRAG_RECCE_PULL_UP:
    s_fDragOff = constrain((float)dy, -450.0f, 0.0f);
    break;
  case FDRAG_BLOCKED_BOUNCE:
    s_fDragOff = constrain((float)dy * 0.32f, -64.0f, 0.0f);
    break;
  default:
    break;
  }
}

static inline float clampDragSpringVel(float rawPxPerSec, float remPx,
                                       float omega) {
  if ((rawPxPerSec * remPx) <= 0.0f)
    return 0.0f;
  const float maxMag = min(3200.0f, omega * fabsf(remPx));
  return (remPx >= 0.0f) ? min(rawPxPerSec, maxMag) : max(rawPxPerSec, -maxMag);
}

void releaseFingerDragLocked() {
  static constexpr float kSpringOmega = 20.0f;
  switch (s_fDragKind) {
  case FDRAG_VIEW_H:
  case FDRAG_MENU_TAB_H:
  case FDRAG_BLE_TAB_H: {
    bool fastFlick = ((s_fDragOff * s_fVelX) > 0.0f) &&
                     fabsf(s_fVelX) >= 0.38f && fabsf(s_fDragOff) >= 28.0f;
    bool commit = (fabsf(s_fDragOff) >= 135.0f) || fastFlick;
    s_fAnimCommit = commit;
    s_fAnimTarget = commit ? ((s_fDragOff < 0.0f) ? -600.0f : 600.0f) : 0.0f;
    s_fAnimVel = clampDragSpringVel(s_fVelX * 1000.0f,
                                    s_fAnimTarget - s_fDragOff, kSpringOmega);
    s_fAnimActive = true;
    break;
  }
  case FDRAG_MENU_PULL_DOWN:
  case FDRAG_RECCE_PUSH_DOWN: {
    bool commit =
        (s_fDragOff >= 105.0f) || (s_fVelY >= 0.35f && s_fDragOff >= 28.0f);
    s_fAnimCommit = commit;
    s_fAnimTarget = commit ? 450.0f : 0.0f;
    s_fAnimVel = clampDragSpringVel(s_fVelY * 1000.0f,
                                    s_fAnimTarget - s_fDragOff, kSpringOmega);
    s_fAnimActive = true;
    break;
  }
  case FDRAG_OVERLAY_PUSH_UP:
  case FDRAG_RECCE_PULL_UP: {
    bool commit =
        (s_fDragOff <= -105.0f) || (s_fVelY <= -0.35f && s_fDragOff <= -28.0f);
    s_fAnimCommit = commit;
    s_fAnimTarget = commit ? -450.0f : 0.0f;
    s_fAnimVel = clampDragSpringVel(s_fVelY * 1000.0f,
                                    s_fAnimTarget - s_fDragOff, kSpringOmega);
    s_fAnimActive = true;
    break;
  }
  case FDRAG_BLOCKED_BOUNCE:
    s_fAnimCommit = false;
    s_fAnimTarget = 0.0f;
    s_fAnimVel = 0.0f;
    s_fAnimActive = true;
    showHudToast("RECCE N/A IN DRAG", COLOR_AMBER, 950);
    break;
  default:
    s_fAnimActive = false;
    break;
  }
}

void stepFingerDragAnimLocked(float dtSec) {
  if (s_fDragKind == FDRAG_NONE || !s_fAnimActive)
    return;
  // Analytical closed-form critically-damped decay (zero
  // overshoot/oscillation)
  const float dt = constrain(dtSec, 0.001f, 0.050f);
  static constexpr float kSpringOmega = 20.0f;
  const float x0 = s_fDragOff - s_fAnimTarget;
  const float v0 = s_fAnimVel;
  const float e = expf(-kSpringOmega * dt);
  const float c2 = v0 + kSpringOmega * x0;
  const float nextX = (x0 + c2 * dt) * e;
  s_fDragOff = s_fAnimTarget + nextX;
  s_fAnimVel = (v0 - kSpringOmega * c2 * dt) * e;
  if (s_fDragKind == FDRAG_VIEW_H || s_fDragKind == FDRAG_MENU_TAB_H ||
      s_fDragKind == FDRAG_BLE_TAB_H) {
    if (s_fDragOff < -600.0f) {
      s_fDragOff = -600.0f;
      s_fAnimVel = 0.0f;
    } else if (s_fDragOff > 600.0f) {
      s_fDragOff = 600.0f;
      s_fAnimVel = 0.0f;
    }
  } else if (s_fDragKind == FDRAG_MENU_PULL_DOWN ||
             s_fDragKind == FDRAG_RECCE_PUSH_DOWN) {
    if (s_fDragOff < 0.0f) {
      s_fDragOff = 0.0f;
      s_fAnimVel = 0.0f;
    } else if (s_fDragOff > 450.0f) {
      s_fDragOff = 450.0f;
      s_fAnimVel = 0.0f;
    }
  } else if (s_fDragKind == FDRAG_OVERLAY_PUSH_UP ||
             s_fDragKind == FDRAG_RECCE_PULL_UP) {
    if (s_fDragOff < -450.0f) {
      s_fDragOff = -450.0f;
      s_fAnimVel = 0.0f;
    } else if (s_fDragOff > 0.0f) {
      s_fDragOff = 0.0f;
      s_fAnimVel = 0.0f;
    }
  }
  const float remAfter = s_fDragOff - s_fAnimTarget;
  const bool crossedTarget = ((x0 * remAfter) <= 0.0f);
  const bool settled = crossedTarget || (fabsf(remAfter) <= 3.0f);
  if (!settled)
    return;

  s_fDragOff = s_fAnimTarget;
  s_fAnimVel = 0.0f;
  s_prevDragVertVis = -1;
  if (s_fAnimCommit) {
    switch (s_fDragKind) {
    case FDRAG_VIEW_H:
      S.activeView = s_fDragTargetIdx;
      AudioEngine::instance().enqueueTone(1850, 18, 0.20f, 1, 0, false);
      break;
    case FDRAG_MENU_TAB_H:
      S.menuTab = (MenuTab)s_fDragTargetIdx;
      S.menuFocusIdx = 0;
      s_menuScroll.velY = 0.0f;
      s_menuScroll.animTargetActive = false;
      AudioEngine::instance().enqueueTone(1650, 18, 0.20f, 1, 0, false);
      break;
    case FDRAG_BLE_TAB_H:
      S.bleTab = (BleOverlayTab)s_fDragTargetIdx;
      maybeAutoScanPhoneTabLocked();
      AudioEngine::instance().enqueueTone(1650, 18, 0.20f, 1, 0, false);
      break;
    case FDRAG_MENU_PULL_DOWN:
      S.menuOpen = true;
      S.menuTab = TAB_VEHICLE;
      S.menuFocusIdx = 0;
      menuResetScrollLocked(TAB_VEHICLE, true);
      AudioEngine::instance().enqueueTone(1450, 22, 0.22f, 1, 0, false);
      break;
    case FDRAG_OVERLAY_PUSH_UP:
      if (s_fDragCloseIsBle)
        S.bleOverlayOpen = false;
      else
        S.menuOpen = false;
      AudioEngine::instance().enqueueTone(1250, 20, 0.20f, 1, 0, false);
      break;
    case FDRAG_RECCE_PULL_UP:
      if (S.runState == STATE_RUNNING ||
          S.runState == STATE_STAGING_COUNTDOWN) {
        stopActiveStageRunLocked(nullptr);
      }
      S.bleOverlayOpen = false;
      S.timeslipOpen = false;
      RecceEngine::instance().enterRecce();
      break;
    case FDRAG_RECCE_PUSH_DOWN:
      RecceEngine::instance().exitRecce();
      break;
    default:
      break;
    }
  }
  s_fDragKind = FDRAG_NONE;
  s_fAnimActive = false;
  s_fDragOff = 0.0f;
}

void renderFingerDragComposite(uint8_t brtVal) {
  DisplayFastEngine &disp = DisplayFastEngine::instance();
  if (!disp.snapA())
    return;
  s_canvasHasLiveFrame = false;

  if (s_fDragKind != FDRAG_BLOCKED_BOUNCE) {
    uint16_t *txDst = disp.beginDirectTxBuf();
    if (txDst) {
      if (s_touchDownLive && !s_fAnimActive) {
        int16_t fx = 0, fy = 0;
        if (sampleTouchPointFast(fx, fy)) {
          const int16_t fdx = fx - s_fDragAnchorX;
          const int16_t fdy = fy - s_fDragAnchorY;
          switch (s_fDragKind) {
          case FDRAG_VIEW_H:
          case FDRAG_MENU_TAB_H:
          case FDRAG_BLE_TAB_H:
            if (fdx == 0 || ((fdx < 0) ? +1 : -1) == s_fDragDir) {
              s_fDragOff = constrain((float)fdx, -600.0f, 600.0f);
            }
            break;
          case FDRAG_MENU_PULL_DOWN:
          case FDRAG_RECCE_PUSH_DOWN:
            s_fDragOff = constrain((float)fdy, 0.0f, 450.0f);
            break;
          case FDRAG_OVERLAY_PUSH_UP:
          case FDRAG_RECCE_PULL_UP:
            s_fDragOff = constrain((float)fdy, -450.0f, 0.0f);
            break;
          default:
            break;
          }
        }
      }
      uint64_t dirtyMask = DisplayFastEngine::ALL_STRIPS_MASK;
      switch (s_fDragKind) {
      case FDRAG_VIEW_H:
      case FDRAG_MENU_TAB_H:
      case FDRAG_BLE_TAB_H:
        DisplayFastEngine::compositeHoriz(txDst, disp.snapA(), disp.snapB(),
                                          (int16_t)lroundf(s_fDragOff),
                                          lgfx::getSwap16(COLOR_BORDER));
        break;
      case FDRAG_MENU_PULL_DOWN: {
        int16_t vis = (int16_t)constrain((int)lroundf(s_fDragOff), 0, 450);
        DisplayFastEngine::compositeVertDrawerFast(
            txDst, disp.snapA(), disp.snapB(), vis, s_prevDragVertVis, true,
            lgfx::getSwap16(COLOR_CYAN), dirtyMask);
        s_prevDragVertVis = vis;
        break;
      }
      case FDRAG_OVERLAY_PUSH_UP: {
        int16_t vis =
            (int16_t)constrain(450 + (int)lroundf(s_fDragOff), 0, 450);
        DisplayFastEngine::compositeVertDrawerFast(
            txDst, disp.snapA(), disp.snapB(), vis, s_prevDragVertVis, true,
            lgfx::getSwap16(COLOR_AMBER), dirtyMask);
        s_prevDragVertVis = vis;
        break;
      }
      case FDRAG_RECCE_PULL_UP: {
        int16_t vis = (int16_t)constrain(-(int)lroundf(s_fDragOff), 0, 450);
        DisplayFastEngine::compositeVertDrawerFast(
            txDst, disp.snapA(), disp.snapB(), vis, s_prevDragVertVis, false,
            lgfx::getSwap16(COLOR_EMERALD_BRIGHT), dirtyMask);
        s_prevDragVertVis = vis;
        break;
      }
      case FDRAG_RECCE_PUSH_DOWN: {
        int16_t vis =
            (int16_t)constrain(450 - (int)lroundf(s_fDragOff), 0, 450);
        DisplayFastEngine::compositeVertDrawerFast(
            txDst, disp.snapA(), disp.snapB(), vis, s_prevDragVertVis, false,
            lgfx::getSwap16(COLOR_EMERALD_BRIGHT), dirtyMask);
        s_prevDragVertVis = vis;
        break;
      }
      default:
        dirtyMask = 0ULL;
        break;
      }
      disp.commitDirectTxBuf(dirtyMask, brtVal);
      return;
    }
    s_prevDragVertVis = -1;
  }

  uint16_t *dst = (uint16_t *)canvas.getBuffer();
  if (!dst)
    return;
  switch (s_fDragKind) {
  case FDRAG_VIEW_H:
  case FDRAG_MENU_TAB_H:
  case FDRAG_BLE_TAB_H:
    DisplayFastEngine::compositeHoriz(dst, disp.snapA(), disp.snapB(),
                                      (int16_t)lroundf(s_fDragOff),
                                      lgfx::getSwap16(COLOR_BORDER));
    break;
  case FDRAG_MENU_PULL_DOWN:
    DisplayFastEngine::compositeVertDrawer(
        dst, disp.snapA(), disp.snapB(),
        (int16_t)constrain((int)lroundf(s_fDragOff), 0, 450), true,
        lgfx::getSwap16(COLOR_CYAN));
    break;
  case FDRAG_OVERLAY_PUSH_UP:
    DisplayFastEngine::compositeVertDrawer(
        dst, disp.snapA(), disp.snapB(),
        (int16_t)constrain(450 + (int)lroundf(s_fDragOff), 0, 450), true,
        lgfx::getSwap16(COLOR_AMBER));
    break;
  case FDRAG_RECCE_PULL_UP:
    DisplayFastEngine::compositeVertDrawer(
        dst, disp.snapA(), disp.snapB(),
        (int16_t)constrain(-(int)lroundf(s_fDragOff), 0, 450), false,
        lgfx::getSwap16(COLOR_EMERALD_BRIGHT));
    break;
  case FDRAG_RECCE_PUSH_DOWN:
    DisplayFastEngine::compositeVertDrawer(
        dst, disp.snapA(), disp.snapB(),
        (int16_t)constrain(450 - (int)lroundf(s_fDragOff), 0, 450), false,
        lgfx::getSwap16(COLOR_EMERALD_BRIGHT));
    break;
  case FDRAG_BLOCKED_BOUNCE: {
    memcpy(dst, disp.snapA(), DisplayFastEngine::FRAME_BYTES);
    int h = constrain(-(int)lroundf(s_fDragOff), 0, 64);
    if (h > 4) {
      int ry = SCREEN_HEIGHT - h;
      canvas.fillRoundRect(180, ry, 240, 34, 8, COLOR_AMBER_BG);
      canvas.drawRoundRect(180, ry, 240, 34, 8, COLOR_AMBER);
      hudDrawAaText(canvas, FONT_UI_SM, "RECCE N/A IN DRAG", 300, ry + 11,
                    COLOR_AMBER, COLOR_AMBER_BG, 1);
    }
    break;
  }
  default:
    break;
  }
  disp.submitFrame(dst, brtVal);
}

bool renderMenuFastScrollDirect(const HUDState &st, uint8_t brtVal) {
  DisplayFastEngine &disp = DisplayFastEngine::instance();
  if (!disp.isReady() || !s_menuSurf.buf || !s_menuSurf.valid ||
      !s_menuSurf.chromeSynced || s_menuSurf.tab != st.menuTab) {
    return false;
  }
  MenuLayout lay;
  buildMenuLayout(st, st.menuTab, lay);
  const uint8_t tabIdx = (uint8_t)st.menuTab % MENU_TAB_COUNT;
  const float maxS = menuMaxScrollForLayout(lay);

  uint16_t *txDst = disp.beginDirectTxBuf();
  if (!txDst) {
    s_menuSurf.chromeSynced = false;
    return false;
  }

  // Re-sample touch RIGHT after TE DMA wake so scroll tracks finger 1:1 with
  // zero frame lag (same trick as renderFingerDragComposite)
  if (s_menuScroll.dragging && s_touchDownLive) {
    int16_t fx = 0, fy = 0;
    if (sampleTouchPointFast(fx, fy)) {
      float nextY =
          s_menuScroll.startScrollY - (float)(fy - s_menuScroll.dragStartY);
      if (nextY < 0.0f) {
        nextY = max(-28.0f, nextY * 0.35f);
      } else if (nextY > maxS) {
        nextY = maxS + min(28.0f, (nextY - maxS) * 0.35f);
      }
      s_menuScroll.y[tabIdx] = nextY;
    }
  }

  const float scrollY = constrain(s_menuScroll.y[tabIdx], -32.0f, maxS + 32.0f);
  const int16_t scrollPx = (int16_t)lroundf(scrollY);
  const uint8_t actSec = menuActiveSectionIdx(lay, scrollY);

  if (scrollPx == s_menuSurf.lastBlitScrollPx &&
      actSec == s_menuSurf.lastSecIdx) {
    disp.commitDirectTxBuf(0ULL, brtVal);
    return false;
  }

  const bool ng = st.nightStageOn;
  blitMenuScrollViewport(txDst, lay, scrollPx, maxS, ng);

  // Dirty mask covers ONLY the scrollable viewport strips
  uint64_t dirtyMask = 0ULL;
  const uint8_t s0 =
      (uint8_t)(lay.viewTop / (int16_t)DisplayFastEngine::STRIP_H);
  const uint8_t s1 = min<uint8_t>(
      DisplayFastEngine::STRIP_COUNT - 1U,
      (uint8_t)((lay.viewBottom - 1) / (int16_t)DisplayFastEngine::STRIP_H));
  for (uint8_t s = s0; s <= s1; s++) {
    dirtyMask |= (1ULL << s);
  }

  // Update the 28px section pill bar ONLY when active section changes
  if (actSec != s_menuSurf.lastSecIdx && s_canvasReady &&
      canvas.getBuffer() != nullptr) {
    drawMenuSectionPillBar(st, lay, actSec, ng);
    const uint16_t *cBuf = (const uint16_t *)canvas.getBuffer();
    const int secY0 = MENU_SEC_BAR_Y - 1;
    const int secH = MENU_SEC_BAR_H + 3;
    memcpy(txDst + (size_t)secY0 * SCREEN_WIDTH,
           cBuf + (size_t)secY0 * SCREEN_WIDTH,
           (size_t)secH * SCREEN_WIDTH * sizeof(uint16_t));
    for (uint8_t s = (uint8_t)(secY0 / (int)DisplayFastEngine::STRIP_H);
         s <= (uint8_t)((secY0 + secH - 1) / (int)DisplayFastEngine::STRIP_H);
         s++) {
      dirtyMask |= (1ULL << s);
    }
    s_menuSurf.lastSecIdx = actSec;
  }

  s_menuSurf.lastBlitScrollPx = scrollPx;
  s_canvasHasLiveFrame = false;
  disp.commitDirectTxBuf(dirtyMask, brtVal);
  return true;
}

static void processTouchCalInputLocked(bool touched, int16_t rawX, int16_t rawY,
                                       int16_t tx, int16_t ty, uint32_t now) {
  static uint32_t calLastSeenMs = 0;
  if (!touched) {
    if ((now - calLastSeenMs) >= 35UL) {
      s_touchCalTouchDown = false;
      s_touchCalWaitRelease = false;
      if (s_touchCalAccN > 0 && (s_touchCalStep == 1 || s_touchCalStep == 2)) {
        s_touchCalAccN = 0;
        s_touchCalAccX = 0;
        s_touchCalAccY = 0;
        s_touchCalHoldStartMs = 0;
      }
    }
    return;
  }

  calLastSeenMs = now;
  if (s_touchCalWaitRelease)
    return;

  if (s_touchCalStep == 1 || s_touchCalStep == 2) {
    const int bx0 = (s_touchCalStep == 1) ? 196 : 16;
    const int bx1 = (s_touchCalStep == 1) ? 404 : 186;
    if (tx >= bx0 && tx <= bx1 && ty >= 380) {
      s_touchCalStep = 0;
      s_touchCalTouchDown = false;
      s_touchCalAccN = 0;
      s_touchCalAccX = 0;
      s_touchCalAccY = 0;
      s_touchCalWaitRelease = true;
      AudioEngine::instance().enqueueTone(950, 22, 0.22f, 1, 0, false);
      showHudToast("TOUCH CAL CANCELED", COLOR_AMBER, 900);
      return;
    }

    s_touchCalTouchDown = true;
    if (s_touchCalAccN == 0U) {
      s_touchCalHoldStartMs = now;
      s_touchCalAccX = rawX;
      s_touchCalAccY = rawY;
      s_touchCalAccN = 1U;
    } else {
      const int32_t avgX = s_touchCalAccX / (int32_t)s_touchCalAccN;
      const int32_t avgY = s_touchCalAccY / (int32_t)s_touchCalAccN;
      if (abs((int32_t)rawX - avgX) <= 32 && abs((int32_t)rawY - avgY) <= 32) {
        s_touchCalAccX += rawX;
        s_touchCalAccY += rawY;
        s_touchCalAccN++;
      }
    }

    if (s_touchCalAccN >= 5U && (now - s_touchCalHoldStartMs) >= 130UL) {
      const int16_t medX =
          (int16_t)((s_touchCalAccX + (int32_t)(s_touchCalAccN / 2U)) /
                    (int32_t)s_touchCalAccN);
      const int16_t medY =
          (int16_t)((s_touchCalAccY + (int32_t)(s_touchCalAccN / 2U)) /
                    (int32_t)s_touchCalAccN);
      s_touchCalAccN = 0;
      s_touchCalAccX = 0;
      s_touchCalAccY = 0;
      s_touchCalTouchDown = false;
      s_touchCalWaitRelease = true;

      if (s_touchCalStep == 1) {
        s_touchCalPt0X = medX;
        s_touchCalPt0Y = medY;
        s_touchCalStep = 2;
        AudioEngine::instance().enqueueTone(1700, 22, 0.25f, 1, 0, false);
      } else {
        s_touchCalPt1X = medX;
        s_touchCalPt1Y = medY;
        const int32_t spanX = (int32_t)s_touchCalPt1X - (int32_t)s_touchCalPt0X;
        const int32_t spanY = (int32_t)s_touchCalPt1Y - (int32_t)s_touchCalPt0Y;
        TouchCalData cand;
        if (spanX != 0 && spanY != 0) {
          const float scaleX =
              (float)(TOUCH_CAL_PT1_X - TOUCH_CAL_PT0_X) / (float)spanX;
          const float scaleY =
              (float)(TOUCH_CAL_PT1_Y - TOUCH_CAL_PT0_Y) / (float)spanY;
          cand.valid = true;
          cand.xMin = (int16_t)lroundf((float)s_touchCalPt0X -
                                       (float)TOUCH_CAL_PT0_X / scaleX);
          cand.xMax = (int16_t)lroundf(
              (float)s_touchCalPt0X +
              (float)(SCREEN_WIDTH - 1 - TOUCH_CAL_PT0_X) / scaleX);
          cand.yMin = (int16_t)lroundf((float)s_touchCalPt0Y -
                                       (float)TOUCH_CAL_PT0_Y / scaleY);
          cand.yMax = (int16_t)lroundf(
              (float)s_touchCalPt0Y +
              (float)(SCREEN_HEIGHT - 1 - TOUCH_CAL_PT0_Y) / scaleY);
        }
        if (cand.valid && isTouchCalSane(cand)) {
          s_touchCal = cand;
          s_touchCalLastErrPx = -1;
          s_touchCalStep = 3;
          AudioEngine::instance().enqueueTone(2000, 26, 0.28f, 1, 0, false);
        } else {
          AudioEngine::instance().enqueueTone(650, 40, 0.28f, 1, 0, false);
          showHudToast("RETRY: TAP BOTTOM-RIGHT (+)", COLOR_AMBER, 1100);
        }
      }
    }
    return;
  }

  // Step 3: Live Verify Crosshair + REDO / SAVE & DONE
  s_touchCalTouchDown = true;
  if (tx >= 18 && tx <= 198 && ty >= 380) {
    s_touchCalStep = 1;
    s_touchCalWaitRelease = true;
    s_touchCalTouchDown = false;
    s_touchCalLastErrPx = -1;
    AudioEngine::instance().enqueueTone(1450, 20, 0.24f, 1, 0, false);
    return;
  }
  if (tx >= 400 && tx <= 582 && ty >= 380) {
    s_touchCalStep = 0;
    s_touchCalTouchDown = false;
    s_touchCalWaitRelease = false;
    s_saveSettingsReq = true;
    AudioEngine::instance().enqueueTone(2150, 28, 0.28f, 1, 0, false);
    showHudToast("TOUCH CALIBRATION SAVED", COLOR_EMERALD_BRIGHT, 1100);
    return;
  }
  if (abs(tx - SCREEN_WIDTH / 2) <= 70 && abs(ty - SCREEN_HEIGHT / 2) <= 70) {
    s_touchCalLastErrPx = (int16_t)lroundf(hypotf(
        (float)(tx - SCREEN_WIDTH / 2), (float)(ty - SCREEN_HEIGHT / 2)));
  }
}

volatile bool s_tpIrqLatched = false;
void IRAM_ATTR onTouchIrqFalling() { s_tpIrqLatched = true; }

void pollTouchInput() {
  static bool touchActive = false;
  struct TouchLiveSync {
    bool &activeRef;
    ~TouchLiveSync() { s_touchDownLive = activeRef; }
  } touchLiveSync{touchActive};
  static int16_t startX = 0, startY = 0;
  static int16_t anchorX = 0, anchorY = 0;
  static int16_t curX = 0, curY = 0;
  static int16_t prevSampleX = 0, prevSampleY = 0;
  static float fltX = 0.0f, fltY = 0.0f;
  static uint32_t prevSampleMs = 0;
  static uint32_t downMs = 0;
  static uint32_t lastSeenMs = 0;
  static uint32_t lastIdlePollMs = 0;
  static uint32_t lastReleaseTapMs = 0;
  static uint32_t lastActivityResetMs = 0;
  static bool dragEngaged = false;
  static bool holdFired = false;
  static bool holdPreviewShown = false;
  static bool satHoldArmed = false;
  static bool lapDbgHoldArmed = false;
  static bool wakeSwallow = false;
  static MenuTab activeSliderTab = TAB_HUD;
  static int8_t activeSliderItem = -1;
  static MenuTab pendingSliderTab = TAB_HUD;
  static int8_t pendingSliderItem = -1;
  static bool menuScrollArmed = false;
  static bool menuScrollEngaged = false;
  static bool menuScrollCaughtCoast = false;
  static uint8_t outlierStreak = 0;

  // 8-sample velocity ring buffer over ~20..75ms window for crisp,
  // glitch-free flick commits
  static constexpr int VEL_HIST_N = 8;
  static int16_t vhX[VEL_HIST_N] = {};
  static int16_t vhY[VEL_HIST_N] = {};
  static uint32_t vhMs[VEL_HIST_N] = {};
  static uint8_t vhHead = 0, vhCount = 0;

  auto pushVelSample = [&](int16_t x, int16_t y, uint32_t tMs) {
    vhX[vhHead] = x;
    vhY[vhHead] = y;
    vhMs[vhHead] = tMs;
    vhHead = (uint8_t)((vhHead + 1U) % VEL_HIST_N);
    if (vhCount < VEL_HIST_N)
      vhCount++;
  };

  auto computeWindowVelocity = [&](uint32_t tMs, float &outVx, float &outVy) {
    if (vhCount < 2U)
      return;
    const uint8_t newestIdx =
        (uint8_t)((vhHead + VEL_HIST_N - 1U) % VEL_HIST_N);
    const uint32_t tNew = vhMs[newestIdx];
    int bestIdx = -1;
    for (uint8_t age = 1U; age < vhCount; age++) {
      const uint8_t idx =
          (uint8_t)((vhHead + VEL_HIST_N - 1U - age) % VEL_HIST_N);
      const uint32_t span = tNew - vhMs[idx];
      if (span >= 18UL && span <= 85UL) {
        bestIdx = idx;
      } else if (span > 85UL && bestIdx >= 0) {
        break;
      } else if (bestIdx < 0 && span >= 6UL) {
        bestIdx = idx;
      }
    }
    if (bestIdx >= 0 && (tMs - tNew) < 55UL) {
      const uint32_t dt = max<uint32_t>(6U, tNew - vhMs[bestIdx]);
      outVx = (float)(vhX[newestIdx] - vhX[bestIdx]) / (float)dt;
      outVy = (float)(vhY[newestIdx] - vhY[bestIdx]) / (float)dt;
    }
  };

  const uint32_t now = millis();
  int16_t rawX = 0, rawY = 0;
  int16_t tx = 0, ty = 0;
  bool touched = false;
  bool gotI2cSample = false;

  // Skip I2C poll when idle & CST226SE IRQ (GPIO 8) is HIGH (with 20ms
  // safety poll; latched falling IRQ ensures zero missed fast
  // taps/swipes)
  bool irqHit = s_tpIrqLatched;
  if (irqHit)
    s_tpIrqLatched = false;
  const bool wantPoll = touchActive || irqHit || (s_touchCalStep > 0) ||
                        (digitalRead(PIN_TP_INT) == LOW) ||
                        ((now - lastIdlePollMs) >= 10UL);

  if (wantPoll && xWireMutex &&
      xSemaphoreTake(xWireMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
    lastIdlePollMs = now;
    gotI2cSample = true;
    if (amoled.hasTouch()) {
      uint8_t pts = amoled.getPoint(&rawX, &rawY, 1);
      const bool timedOutNow =
          (s_renderSnapPtr && s_renderSnapPtr->screenTimedOut);
      if (pts > 0 && rawX >= -60 && rawX <= SCREEN_WIDTH + 60 && rawY >= -60 &&
          rawY <= SCREEN_HEIGHT + 60) {
        touched = true;
        s_lastRawTouchX = rawX;
        s_lastRawTouchY = rawY;
        applyTouchCalibration(rawX, rawY, tx, ty);
        s_lastCalTouchX = tx;
        s_lastCalTouchY = ty;
      } else if (pts > 0 && timedOutNow) {
        touched = true;
        tx = SCREEN_WIDTH / 2;
        ty = SCREEN_HEIGHT / 2;
      }
    }
    xSemaphoreGive(xWireMutex);
  }

  if (s_touchCalStep > 0) {
    if (gotI2cSample) {
      touchActive = false;
      dragEngaged = false;
      satHoldArmed = false;
      lapDbgHoldArmed = false;
      activeSliderItem = -1;
      pendingSliderItem = -1;
      menuScrollArmed = false;
      menuScrollEngaged = false;
      menuScrollCaughtCoast = false;
      processTouchCalInputLocked(touched, rawX, rawY, tx, ty, now);
    }
    return;
  }

  if (touched) {
    if (!touchActive) {
      lastSeenMs = now;
      lastActivityResetMs = now;
      touchActive = true;
      startX = anchorX = prevSampleX = curX = tx;
      startY = anchorY = prevSampleY = curY = ty;
      fltX = (float)tx;
      fltY = (float)ty;
      downMs = prevSampleMs = now;
      dragEngaged = false;
      holdFired = false;
      holdPreviewShown = false;
      satHoldArmed = false;
      lapDbgHoldArmed = false;
      wakeSwallow = false;
      activeSliderItem = -1;
      pendingSliderItem = -1;
      menuScrollArmed = false;
      menuScrollEngaged = false;
      menuScrollCaughtCoast = false;
      outlierStreak = 0;
      s_fVelX = 0.0f;
      s_fVelY = 0.0f;
      vhHead = 0;
      vhCount = 0;
      pushVelSample(tx, ty, now);
      s_touchSwipeHintMode = 0;
      s_touchSwipePct = 0.0f;

      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
        if (noteUserActivityResetTimeoutLocked()) {
          wakeSwallow = true;
          xSemaphoreGive(xDataMutex);
          return;
        }
        // Pressing while an animation settles cancels anim immediately to
        // catch the screen
        if (s_fDragKind != FDRAG_NONE && s_fAnimActive) {
          s_fAnimActive = false;
          s_fDragKind = FDRAG_NONE;
          s_fAnimVel = 0.0f;
          s_prevDragVertVis = -1;
        }
        // Arm vertical menu scroll & directional slider disambiguation
        if (S.menuOpen &&
            !(S.menuTab == TAB_STAGES && S.menuFocusIdx == STAGE_COUNT) &&
            !s_mountPickerOpen && !s_quickLegendOpen && !s_lapDebugOpen &&
            !S.bleOverlayOpen && !S.pitOverlayOpen && !S.gpsDebugOpen) {
          MenuLayout lay;
          buildMenuLayout(S, S.menuTab, lay);
          if (ty >= lay.viewTop && ty <= lay.viewBottom) {
            if (fabsf(s_menuScroll.velY) > 120.0f ||
                s_menuScroll.animTargetActive) {
              s_menuScroll.velY = 0.0f;
              s_menuScroll.animTargetActive = false;
              menuScrollCaughtCoast = true;
            }
            if (menuMaxScrollForLayout(lay) > 2.0f) {
              menuScrollArmed = true;
            }
            MenuTab hitTab = S.menuTab;
            int hitItem = -1;
            if (menuHitTestSliderTrackLocked(tx, ty, hitTab, hitItem)) {
              pendingSliderTab = hitTab;
              pendingSliderItem = (int8_t)hitItem;
            }
          }
        }
        const bool canArmSatHold =
            (!isAnyModalOverlayOpenLocked(now) &&
             S.runState != STATE_STAGING_COUNTDOWN &&
             S.powerPhase == PHASE_RUN && !S.friendsModeLocked);
        const bool onV4GnssCard = (S.activeView == 4 && tx >= 10 && tx <= 295 &&
                                   ty >= 212 && ty <= 364);
        satHoldArmed =
            canArmSatHold && (isTouchOnSatBadge(tx, ty) || onV4GnssCard);
        // Hidden mid-lap gesture: hold bottom-left corner (x<150, y>=340) 3.0s
        lapDbgHoldArmed =
            canArmSatHold && !satHoldArmed && (tx < 150 && ty >= 340);
        xSemaphoreGive(xDataMutex);
      }
      return;
    }

    if (wakeSwallow) {
      lastSeenMs = now;
      return;
    }

    // Reject single-frame CST226SE release/glitched spikes (>160px jump
    // in <35ms)
    const int16_t jumpDist = abs(tx - prevSampleX) + abs(ty - prevSampleY);
    if ((now - lastSeenMs) < 35UL && jumpDist > 160 && outlierStreak == 0U) {
      outlierStreak = 1U;
      return;
    }
    outlierStreak = 0U;
    prevSampleX = tx;
    prevSampleY = ty;
    lastSeenMs = now;

    if ((now - lastActivityResetMs) >= 400UL && xDataMutex &&
        xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(2)) == pdTRUE) {
      S.screenIdleSec = 0.0f;
      lastActivityResetMs = now;
      xSemaphoreGive(xDataMutex);
    }

    // 1:1 zero-lag raw coordinates during active drag, scroll, or slider;
    // light noise filter only while stationary prior to drag engagement
    if (dragEngaged || activeSliderItem >= 0 || menuScrollEngaged) {
      fltX = (float)tx;
      fltY = (float)ty;
      curX = tx;
      curY = ty;
    } else {
      const uint32_t sdt = max<uint32_t>(1U, now - prevSampleMs);
      const float stepDist = hypotf((float)tx - fltX, (float)ty - fltY);
      const float instSpd = stepDist / (float)sdt;
      const float alpha = constrain(0.75f + instSpd * 0.45f, 0.75f, 1.0f);
      fltX += ((float)tx - fltX) * alpha;
      fltY += ((float)ty - fltY) * alpha;
      curX = (int16_t)lroundf(fltX);
      curY = (int16_t)lroundf(fltY);
    }
    prevSampleMs = now;

    pushVelSample(curX, curY, now);
    computeWindowVelocity(now, s_fVelX, s_fVelY);

    const int16_t dx = curX - startX;
    const int16_t dy = curY - startY;
    const int16_t rawDx = tx - startX;
    const int16_t rawDy = ty - startY;
    const int16_t adx = abs(dx);
    const int16_t ady = abs(dy);

    // Directional intent lock when starting on a menu slider track
    if (pendingSliderItem >= 0 && activeSliderItem < 0 && !menuScrollEngaged) {
      if (abs(rawDx) >= 6 && abs(rawDx) >= abs(rawDy)) {
        activeSliderTab = pendingSliderTab;
        activeSliderItem = pendingSliderItem;
        pendingSliderItem = -1;
        menuScrollArmed = false;
        if (xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(8)) == pdTRUE) {
          S.menuFocusIdx = activeSliderItem;
          const float norm = constrain((float)(tx - 320) / 200.0f, 0.0f, 1.0f);
          menuSliderApplyNormLocked(activeSliderTab, activeSliderItem, norm,
                                    false);
          xSemaphoreGive(xDataMutex);
        }
        return;
      } else if (menuScrollArmed && abs(rawDy) >= 6 && abs(rawDy) > abs(rawDx)) {
        pendingSliderItem = -1;
      }
    }

    // Live finger drag on any active menu slider bar (raw tx for zero lag)
    if (activeSliderItem >= 0) {
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(8)) == pdTRUE) {
        const float norm = constrain((float)(tx - 320) / 200.0f, 0.0f, 1.0f);
        menuSliderApplyNormLocked(activeSliderTab, activeSliderItem, norm,
                                  false);
        xSemaphoreGive(xDataMutex);
      }
      return;
    }

    // Live 1:1 vertical menu scroll drag (with soft rubber-band overscroll)
    if (menuScrollEngaged) {
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(8)) == pdTRUE) {
        const uint8_t tIdx = (uint8_t)S.menuTab % MENU_TAB_COUNT;
        MenuLayout lay;
        buildMenuLayout(S, S.menuTab, lay);
        const float maxS = menuMaxScrollForLayout(lay);
        float nextY = s_menuScroll.startScrollY -
                      (float)(curY - s_menuScroll.dragStartY);
        if (nextY < 0.0f) {
          nextY = max(-28.0f, nextY * 0.35f);
        } else if (nextY > maxS) {
          nextY = maxS + min(28.0f, (nextY - maxS) * 0.35f);
        }
        s_menuScroll.y[tIdx] = nextY;
        s_menuScroll.velY = 0.0f;
        s_menuScroll.animTargetActive = false;
        xSemaphoreGive(xDataMutex);
      }
      return;
    }

    if (menuScrollArmed && !dragEngaged && !holdFired && abs(rawDy) >= 6 &&
        abs(rawDy) >= abs(rawDx)) {
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(8)) == pdTRUE) {
        const uint8_t tIdx = (uint8_t)S.menuTab % MENU_TAB_COUNT;
        menuScrollEngaged = true;
        pendingSliderItem = -1;
        s_menuScroll.dragging = true;
        s_menuScroll.velY = 0.0f;
        s_menuScroll.animTargetActive = false;
        s_menuScroll.startScrollY = s_menuScroll.y[tIdx];
        s_menuScroll.dragStartY = curY;
        fltX = (float)tx;
        fltY = (float)ty;
        curX = tx;
        curY = ty;
        xSemaphoreGive(xDataMutex);
      }
      return;
    }

    if (dragEngaged) {
      bool needReRenderB = false;
      HudDisplayNote noteB = {};
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(8)) == pdTRUE) {
        updateFingerDragLocked(curX - anchorX, curY - anchorY, needReRenderB,
                               noteB);
        xSemaphoreGive(xDataMutex);
      }
      if (needReRenderB) {
        DisplayFastEngine &disp = DisplayFastEngine::instance();
        if (disp.isReady() && disp.snapB()) {
          renderHudStateIntoBuf(s_dragSnapState, noteB, disp.snapB(), false);
        }
      }
      return;
    }

    const uint32_t heldMs = now - downMs;
    if (satHoldArmed && !holdFired) {
      if (abs(rawDx) > 16 || abs(rawDy) > 16) {
        satHoldArmed = false;
        if (holdPreviewShown) {
          syncHoldPreviewState(-1, 0, BTN_HOLD_ACTION_MS);
          s_canvasHasLiveFrame = false;
          holdPreviewShown = false;
        }
      } else {
        if (heldMs >= 160 && xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
          if (heldMs >= 500) {
            holdFired = true;
            satHoldArmed = false;
            holdPreviewShown = false;
            S.activeHoldBtn = -1;
            S.activeHoldElapsedMs = 0;
            S.gpsDebugOpen = true;
            S.gpsDebugTab = 0;
            AudioEngine::instance().enqueueTone(1760, 26, 0.22f, 1, 0, false);
          } else {
            S.activeHoldBtn = 3;
            S.activeHoldElapsedMs = heldMs;
            S.activeHoldTargetMs = 500;
            holdPreviewShown = true;
          }
          xSemaphoreGive(xDataMutex);
        }
        return;
      }
    }
    if (lapDbgHoldArmed && !holdFired) {
      if (abs(rawDx) > 22 || abs(rawDy) > 22) {
        lapDbgHoldArmed = false;
      } else {
        if (heldMs >= 3000UL && xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
          holdFired = true;
          lapDbgHoldArmed = false;
          holdPreviewShown = false;
          S.activeHoldBtn = -1;
          S.activeHoldElapsedMs = 0;
          s_lapDebugOpen = true;
          s_lapDebugPage = 0;
          AudioEngine::instance().enqueueTone(1760, 26, 0.22f, 1, 0, false);
          xSemaphoreGive(xDataMutex);
        }
        return;
      }
    }
    if (S.friendsModeLocked) {
      if (!holdFired && heldMs < 900UL && S.friendsUnlockHoldMs == 0 &&
          abs(rawDx) >= 14 && abs(rawDx) > abs(rawDy)) {
        FingerDragRenderJob dragJob = {};
        if (xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(15)) == pdTRUE) {
          if (engageFingerDragLocked(startX, startY, rawDx, rawDy, dragJob)) {
            dragEngaged = true;
            fltX = (float)tx;
            fltY = (float)ty;
            curX = tx;
            curY = ty;
            anchorX = startX;
            anchorY = startY;
            s_fDragAnchorX = startX;
            s_fDragAnchorY = startY;
            xSemaphoreGive(xDataMutex);
            executeFingerDragRenderOffLock(dragJob);
            int16_t freshX = 0, freshY = 0;
            if (sampleTouchPointFast(freshX, freshY)) {
              const uint32_t freshMs = millis();
              curX = prevSampleX = freshX;
              curY = prevSampleY = freshY;
              fltX = (float)freshX;
              fltY = (float)freshY;
              lastSeenMs = prevSampleMs = freshMs;
              pushVelSample(freshX, freshY, freshMs);
              bool needReRenderB = false;
              HudDisplayNote noteB = {};
              if (xDataMutex &&
                  xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(8)) == pdTRUE) {
                updateFingerDragLocked(freshX - anchorX, freshY - anchorY,
                                       needReRenderB, noteB);
                xSemaphoreGive(xDataMutex);
              }
              if (needReRenderB) {
                DisplayFastEngine &disp = DisplayFastEngine::instance();
                if (disp.isReady() && disp.snapB()) {
                  renderHudStateIntoBuf(s_dragSnapState, noteB, disp.snapB(),
                                        false);
                }
              }
            }
            return;
          }
          xSemaphoreGive(xDataMutex);
        }
      }
      if (!dragEngaged && !holdFired) {
        if (abs(rawDx) <= 32 && abs(rawDy) <= 32) {
          if (xDataMutex &&
              xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
            if (S.friendsModeLocked) {
              if (heldMs >= 10000UL) {
                holdFired = true;
                setFriendsModeLocked(false);
              } else if (heldMs >= 1500UL) {
                S.friendsUnlockHoldMs = heldMs;
              }
            }
            xSemaphoreGive(xDataMutex);
          }
        } else if (S.friendsUnlockHoldMs != 0 && xDataMutex &&
                   xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
          S.friendsUnlockHoldMs = 0;
          xSemaphoreGive(xDataMutex);
        }
      }
      return;
    }

    if (!holdFired && (abs(rawDx) >= 5 || abs(rawDy) >= 5)) {
      if (holdPreviewShown) {
        syncHoldPreviewState(-1, 0, BTN_HOLD_ACTION_MS);
        s_canvasHasLiveFrame = false;
        holdPreviewShown = false;
      }
      FingerDragRenderJob dragJob = {};
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(15)) == pdTRUE) {
        if (engageFingerDragLocked(startX, startY, rawDx, rawDy, dragJob)) {
          dragEngaged = true;
          fltX = (float)tx;
          fltY = (float)ty;
          curX = tx;
          curY = ty;
          anchorX = startX;
          anchorY = startY;
          s_fDragAnchorX = startX;
          s_fDragAnchorY = startY;
          xSemaphoreGive(xDataMutex);
          executeFingerDragRenderOffLock(dragJob);
          // Re-sample right after snapshot build so screen catches up to
          // finger immediately
          int16_t freshX = 0, freshY = 0;
          if (sampleTouchPointFast(freshX, freshY)) {
            const uint32_t freshMs = millis();
            curX = prevSampleX = freshX;
            curY = prevSampleY = freshY;
            fltX = (float)freshX;
            fltY = (float)freshY;
            lastSeenMs = prevSampleMs = freshMs;
            pushVelSample(freshX, freshY, freshMs);
            bool needReRenderB = false;
            HudDisplayNote noteB = {};
            if (xDataMutex &&
                xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(8)) == pdTRUE) {
              updateFingerDragLocked(freshX - anchorX, freshY - anchorY,
                                     needReRenderB, noteB);
              xSemaphoreGive(xDataMutex);
            }
            if (needReRenderB) {
              DisplayFastEngine &disp = DisplayFastEngine::instance();
              if (disp.isReady() && disp.snapB()) {
                renderHudStateIntoBuf(s_dragSnapState, noteB, disp.snapB(),
                                      false);
              }
            }
          }
          return;
        }
        // Fallback discrete swipe for Staging Countdown abort / overlay
        // close
        if (adx >= 60 || ady >= 60) {
          dragEngaged = true;
          handleTouchSwipeLocked(dx, dy, startX, startY);
          xSemaphoreGive(xDataMutex);
          return;
        }
        xSemaphoreGive(xDataMutex);
      }
      return;
    }

    // Stationary Long Press: Start / Stop Sequence (650ms)
    if (!holdFired && heldMs >= 220 && adx < 18 && ady < 18) {
      bool canTouchHold = false;
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
        canTouchHold = (!isAnyModalOverlayOpenLocked(now) &&
                        S.runState != STATE_STAGING_COUNTDOWN &&
                        S.powerPhase == PHASE_RUN);
        if (canTouchHold) {
          S.activeHoldBtn = 1;
          S.activeHoldElapsedMs = heldMs;
          S.activeHoldTargetMs = 650;
          holdPreviewShown = true;
        }
        xSemaphoreGive(xDataMutex);
      }
      if (canTouchHold && heldMs >= 650) {
        holdFired = true;
        holdPreviewShown = false;
        if (xDataMutex &&
            xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(15)) == pdTRUE) {
          S.activeHoldBtn = -1;
          S.activeHoldElapsedMs = 0;
          if (S.runState == STATE_RUNNING) {
            stopActiveStageRunLocked("RUN STOPPED");
          } else {
            startStageCountdown();
          }
          xSemaphoreGive(xDataMutex);
        }
      }
    }
    return;
  }

  // Only count release time if we actually got an I2C touch sample (avoid
  // BMI088 contention false releases)
  if (touchActive) {
    if (!gotI2cSample || (now - lastSeenMs) < 8UL) {
      return;
    }
    if (S.friendsUnlockHoldMs != 0 && xDataMutex &&
        xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(15)) == pdTRUE) {
      S.friendsUnlockHoldMs = 0;
      xSemaphoreGive(xDataMutex);
    }
    s_touchSwipeHintMode = 0;
    s_touchSwipePct = 0.0f;

    if (holdPreviewShown) {
      syncHoldPreviewState(-1, 0, BTN_HOLD_ACTION_MS);
      holdPreviewShown = false;
    }

    if (wakeSwallow) {
      wakeSwallow = false;
      touchActive = false;
      satHoldArmed = false;
      activeSliderItem = -1;
      pendingSliderItem = -1;
      menuScrollArmed = false;
      menuScrollEngaged = false;
      menuScrollCaughtCoast = false;
      return;
    }

    if (activeSliderItem >= 0) {
      const MenuTab doneTab = activeSliderTab;
      const int8_t doneItem = activeSliderItem;
      activeSliderItem = -1;
      pendingSliderItem = -1;
      menuScrollArmed = false;
      menuScrollEngaged = false;
      menuScrollCaughtCoast = false;
      touchActive = false;
      if (doneTab == TAB_HUD && doneItem == HUD_IDX_VOLUME && xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
        if (S.audioMode != AUDIO_MUTED && S.audioVolumePct > 0) {
          AudioEngine::instance().playVolumePreviewBeep();
        }
        xSemaphoreGive(xDataMutex);
      }
      return;
    }

    if (menuScrollEngaged) {
      menuScrollEngaged = false;
      menuScrollArmed = false;
      menuScrollCaughtCoast = false;
      pendingSliderItem = -1;
      touchActive = false;
      computeWindowVelocity(now, s_fVelX, s_fVelY);
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(25)) == pdTRUE) {
        s_menuScroll.dragging = false;
        s_menuScroll.velY = constrain(-s_fVelY * 1000.0f, -2600.0f, 2600.0f);
        xSemaphoreGive(xDataMutex);
      }
      return;
    }

    if (dragEngaged) {
      dragEngaged = false;
      menuScrollArmed = false;
      menuScrollCaughtCoast = false;
      pendingSliderItem = -1;
      touchActive = false;
      computeWindowVelocity(now, s_fVelX, s_fVelY);
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        if (s_fDragKind != FDRAG_NONE)
          releaseFingerDragLocked();
        xSemaphoreGive(xDataMutex);
      } else if (s_fDragKind != FDRAG_NONE) {
        // Self-heal in loop() if xDataMutex was momentarily contested on lift
        s_touchDownLive = false;
      }
      return;
    }

    const int16_t dx = curX - startX;
    const int16_t dy = curY - startY;
    const bool partialFriendsHold =
        (S.friendsModeLocked && (now - downMs) >= 550UL);
    const bool suppressTapForCoast = menuScrollCaughtCoast;
    menuScrollArmed = false;
    menuScrollCaughtCoast = false;
    pendingSliderItem = -1;
    if (!holdFired && !partialFriendsHold && !suppressTapForCoast &&
        abs(dx) < 20 && abs(dy) < 20 && (now - lastReleaseTapMs) >= 55UL) {
      lastReleaseTapMs = now;
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(15)) == pdTRUE) {
        handleTouchPointLocked(startX, startY);
        xSemaphoreGive(xDataMutex);
      }
    }
    touchActive = false;
    satHoldArmed = false;
    lapDbgHoldArmed = false;
  } else if (S.friendsUnlockHoldMs != 0 && xDataMutex &&
             xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(10)) == pdTRUE) {
    S.friendsUnlockHoldMs = 0;
    xSemaphoreGive(xDataMutex);
  }
}
