#include "../core/hud_runtime.h"


// ============================================================================
// DISPLAY RENDERERS (600x450 RM690B0 AMOLED)
// ============================================================================
void drawTurnArrow(int cx, int cy, const char *dir, uint16_t color) {
  if (strcmp(dir, "SQR_R") == 0) {
    // Sharp 90-degree square right elbow
    canvas.fillRect(cx - 28, cy + 4, 24, 52, color);
    canvas.fillRect(cx - 28, cy - 18, 60, 24, color);
    canvas.fillTriangle(cx + 52, cy - 6, cx + 24, cy - 36, cx + 24, cy + 24,
                        color);
  } else if (strcmp(dir, "SQR_L") == 0) {
    // Sharp 90-degree square left elbow
    canvas.fillRect(cx + 4, cy + 4, 24, 52, color);
    canvas.fillRect(cx - 32, cy - 18, 60, 24, color);
    canvas.fillTriangle(cx - 52, cy - 6, cx - 24, cy - 36, cx - 24, cy + 24,
                        color);
  } else if (strcmp(dir, "R") == 0) {
    canvas.fillRoundRect(cx - 40, cy + 30, 80, 24, 6, color);
    canvas.fillRoundRect(cx + 10, cy - 50, 30, 90, 6, color);
    canvas.fillTriangle(cx + 25, cy - 75, cx - 15, cy - 35, cx + 65, cy - 35,
                        color);
  } else if (strcmp(dir, "L") == 0) {
    canvas.fillRoundRect(cx - 40, cy + 30, 80, 24, 6, color);
    canvas.fillRoundRect(cx - 40, cy - 50, 30, 90, 6, color);
    canvas.fillTriangle(cx - 25, cy - 75, cx - 65, cy - 35, cx + 15, cy - 35,
                        color);
  } else if (strcmp(dir, "HP_R") == 0) {
    canvas.drawArc(cx, cy - 10, 50, 28, 180, 360, color);
    canvas.fillTriangle(cx + 40, cy + 35, cx + 15, cy + 5, cx + 65, cy + 5,
                        color);
  } else if (strcmp(dir, "HP_L") == 0) {
    canvas.drawArc(cx, cy - 10, 50, 28, 0, 180, color);
    canvas.fillTriangle(cx - 40, cy + 35, cx - 65, cy + 5, cx - 15, cy + 5,
                        color);
  } else if (strcmp(dir, "CHICANE") == 0) {
    canvas.fillRoundRect(cx - 50, cy + 30, 50, 20, 4, color);
    canvas.fillRoundRect(cx - 15, cy - 15, 30, 55, 4, color);
    canvas.fillRoundRect(cx, cy - 50, 50, 20, 4, color);
  } else {
    canvas.fillRoundRect(cx - 14, cy - 40, 28, 90, 6, color);
    canvas.fillTriangle(cx, cy - 75, cx - 35, cy - 35, cx + 35, cy - 35, color);
  }
}

void drawMiniTurnArrow(int cx, int cy, const char *dir, uint16_t color) {
  if (!dir)
    return;
  if (strcmp(dir, "SQR_R") == 0) {
    canvas.fillRect(cx - 5, cy, 4, 8, color);
    canvas.fillRect(cx - 5, cy - 3, 10, 4, color);
    canvas.fillTriangle(cx + 9, cy - 1, cx + 3, cy - 6, cx + 3, cy + 4, color);
  } else if (strcmp(dir, "SQR_L") == 0) {
    canvas.fillRect(cx + 1, cy, 4, 8, color);
    canvas.fillRect(cx - 5, cy - 3, 10, 4, color);
    canvas.fillTriangle(cx - 9, cy - 1, cx - 3, cy - 6, cx - 3, cy + 4, color);
  } else if (strcmp(dir, "R") == 0) {
    canvas.fillRoundRect(cx - 6, cy + 4, 12, 4, 1, color);
    canvas.fillRoundRect(cx + 1, cy - 7, 5, 13, 1, color);
    canvas.fillTriangle(cx + 3, cy - 11, cx - 3, cy - 5, cx + 9, cy - 5, color);
  } else if (strcmp(dir, "L") == 0) {
    canvas.fillRoundRect(cx - 6, cy + 4, 12, 4, 1, color);
    canvas.fillRoundRect(cx - 6, cy - 7, 5, 13, 1, color);
    canvas.fillTriangle(cx - 4, cy - 11, cx - 10, cy - 5, cx + 2, cy - 5,
                        color);
  } else if (strcmp(dir, "HP_R") == 0) {
    canvas.drawArc(cx, cy, 7, 4, 180, 360, color);
    canvas.fillTriangle(cx + 6, cy + 7, cx + 2, cy + 1, cx + 10, cy + 1, color);
  } else if (strcmp(dir, "HP_L") == 0) {
    canvas.drawArc(cx, cy, 7, 4, 0, 180, color);
    canvas.fillTriangle(cx - 6, cy + 7, cx - 10, cy + 1, cx - 2, cy + 1, color);
  } else if (strcmp(dir, "CHICANE") == 0) {
    canvas.drawLine(cx - 4, cy + 8, cx + 4, cy, color);
    canvas.drawLine(cx + 4, cy, cx - 4, cy - 8, color);
    canvas.fillTriangle(cx - 4, cy - 11, cx - 8, cy - 5, cx, cy - 5, color);
  } else {
    canvas.fillRoundRect(cx - 2, cy - 5, 5, 13, 1, color);
    canvas.fillTriangle(cx, cy - 11, cx - 6, cy - 4, cx + 6, cy - 4, color);
  }
}

void drawStatusPill(int rightX, int y, const char *txt, uint16_t bgCol,
                    uint16_t brdCol, uint16_t txtCol, int minW, bool nightOn) {
  int tw = hudTextWidth(FONT_UI_SUB, txt);
  int w = max(minW, tw + 14);
  int x = rightX - w;
  uint16_t bg = hudCol(bgCol, nightOn);
  canvas.fillRoundRect(x, y, w, 22, 4, bg);
  canvas.drawRoundRect(x, y, w, 22, 4, hudCol(brdCol, nightOn));
  hudDrawAaText(canvas, FONT_UI_SUB, txt, x + w / 2,
                y + (22 - FONT_UI_SUB.capHeight) / 2, hudCol(txtCol, nightOn),
                bg, 1);
}

uint8_t nextFriendsDrivingView(uint8_t curView, int8_t dir) {
  // Friends Mode allowed views: 0 = Delta, 1 = Sector/Chrono, 3 = G-Meter
  static const uint8_t kFriendsViews[3] = {0, 1, 3};
  int pos = -1;
  for (int i = 0; i < 3; i++) {
    if (kFriendsViews[i] == curView) {
      pos = i;
      break;
    }
  }
  if (pos < 0)
    return 0;
  return kFriendsViews[(pos + 3 + (dir >= 0 ? 1 : -1)) % 3];
}

void cycleDrivingView(int8_t dir) {
  S.activeView = S.friendsModeLocked
                     ? nextFriendsDrivingView(S.activeView, dir)
                     : hud_pure::nextDrivingView(
                           S.activeView, (uint8_t)hudResolveStage(S).type, dir);
}

void getSensorCueRect(uint8_t activeView, int &x, int &y, int &w,
                                    int &h) {
  if (activeView == 0 || activeView == 1) {
    x = 416;
    y = 79;
    w = 176;
    h = 24;
  } else if (activeView == 2) {
    x = 408;
    y = 64;
    w = 178;
    h = 26;
  } else if (activeView == 3) {
    x = 198;
    y = 7;
    w = 192;
    h = 24;
  } else {
    x = 416;
    y = 79;
    w = 176;
    h = 24;
  }
}

void
evaluateVehicleSensorAlerts(const HUDState &hs,
                            VehicleSensorAlert out[MAX_SENSOR_ALERTS],
                            uint8_t &outCount) {
#if HUD_TESTING_DISABLE_ERRORS
  (void)hs;
  (void)out;
  outCount = 0;
  return;
#else
  outCount = 0;
  auto pushAlert = [&](const char *key, SensorAlertLevel lvl,
                       const char *shortTxt, const char *title,
                       const char *valStr, const char *rangeStr,
                       const char *actionStr) {
    if (outCount >= MAX_SENSOR_ALERTS)
      return;
    VehicleSensorAlert &a = out[outCount++];
    strncpy(a.key, key, sizeof(a.key) - 1);
    a.key[sizeof(a.key) - 1] = '\0';
    a.level = lvl;
    strncpy(a.shortTxt, shortTxt, sizeof(a.shortTxt) - 1);
    a.shortTxt[sizeof(a.shortTxt) - 1] = '\0';
    strncpy(a.title, title, sizeof(a.title) - 1);
    a.title[sizeof(a.title) - 1] = '\0';
    strncpy(a.valStr, valStr, sizeof(a.valStr) - 1);
    a.valStr[sizeof(a.valStr) - 1] = '\0';
    strncpy(a.rangeStr, rangeStr, sizeof(a.rangeStr) - 1);
    a.rangeStr[sizeof(a.rangeStr) - 1] = '\0';
    strncpy(a.actionStr, actionStr, sizeof(a.actionStr) - 1);
    a.actionStr[sizeof(a.actionStr) - 1] = '\0';
  };

  const bool imp = hs.unitsImperial;
  const char *tu = tempUnitStr(imp);
  const char *pu = pressUnitStr(imp);
  const char *psu = pressShortUnitStr(imp);
  const bool simOrPreset = hs.demoSimOn || (hs.vehSimPreset != VEH_SIM_NORM);
  const bool obdLive = isObdActiveState(hs) || simOrPreset;

  char sBuf[24], vBuf[24], rBuf[32];

  if (!hs.evMode && obdLive) {
    if (hs.sensorValidMask & VALID_OIL_PRESS) {
      float opv = fmtPressVal(hs.oilPressBar, imp);
      float opMinCrit = fmtPressVal(1.2f, imp);
      float opMinWarn = fmtPressVal(1.8f, imp);
      float opMaxWarn = fmtPressVal(6.8f, imp);
      if (hs.rpm > 1100 && hs.oilPressBar < 1.2f) {
        snprintf(sBuf, sizeof(sBuf), imp ? "OIL %.0f%s" : "OIL %.1f%s", opv,
                 psu);
        snprintf(vBuf, sizeof(vBuf), imp ? "%.0f %s" : "%.1f %s", opv, pu);
        snprintf(rBuf, sizeof(rBuf), imp ? "SAFE >=%.0f %s" : "SAFE >=%.1f %s",
                 opMinWarn, pu);
        pushAlert("OILP", ALERT_CRIT, sBuf,
                  hs.uiLang == LANG_ES ? "PRESIÓN ACEITE BAJA"
                                       : "LOW OIL PRESSURE",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "PARAR MOTOR / SALIR AHORA"
                                       : "KILL ENGINE / PULL OFF NOW");
      } else if (hs.rpm > 1100 && hs.oilPressBar < 1.8f) {
        snprintf(sBuf, sizeof(sBuf), imp ? "OIL %.0f%s" : "OIL %.1f%s", opv,
                 psu);
        snprintf(vBuf, sizeof(vBuf), imp ? "%.0f %s" : "%.1f %s", opv, pu);
        snprintf(rBuf, sizeof(rBuf), imp ? "SAFE >=%.0f %s" : "SAFE >=%.1f %s",
                 opMinWarn, pu);
        pushAlert("OILP", ALERT_WARN, sBuf,
                  hs.uiLang == LANG_ES ? "PRES. ACEITE BAJA" : "LOW OIL PRESS",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "AFLOJAR GAS / REVISAR ACEITE"
                                       : "EASE THROTTLE / CHECK OIL");
      } else if (hs.oilPressBar > 6.8f) {
        snprintf(sBuf, sizeof(sBuf), imp ? "OIL %.0f%s" : "OIL %.1f%s", opv,
                 psu);
        snprintf(vBuf, sizeof(vBuf), imp ? "%.0f %s" : "%.1f %s", opv, pu);
        snprintf(rBuf, sizeof(rBuf), imp ? "SAFE <=%.0f %s" : "SAFE <=%.1f %s",
                 opMaxWarn, pu);
        pushAlert("OILP", ALERT_WARN, sBuf,
                  hs.uiLang == LANG_ES ? "PRESIÓN ACEITE ALTA"
                                       : "HIGH OIL PRESSURE",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "ACEITE FRÍO / LIMITAR RPM"
                                       : "COLD OIL RELIEF / LIMIT RPM");
      }
      (void)opMinCrit;
    }
    if (hs.sensorValidMask & VALID_OIL_TEMP) {
      const int oilWrn = constrain((int)g_granularCfg.oilWarnC, 110, 135);
      const int oilCrit = oilWrn + 14;
      int ot = fmtTempVal(hs.oilTempC, imp);
      if (hs.oilTempC >= oilCrit) {
        snprintf(sBuf, sizeof(sBuf), "OIL %d%s", ot, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", ot, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE 80-%d%s", fmtTempVal(oilWrn, imp),
                 tu);
        pushAlert("OILT", ALERT_CRIT, sBuf,
                  hs.uiLang == LANG_ES ? "SOBRECALENT. ACEITE" : "OIL OVERHEAT",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "VUELTA DE REFRIG. YA"
                                       : "COOL DOWN LAP IMMEDIATELY");
      } else if (hs.oilTempC >= oilWrn) {
        snprintf(sBuf, sizeof(sBuf), "OIL %d%s", ot, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", ot, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE 80-%d%s", fmtTempVal(oilWrn, imp),
                 tu);
        pushAlert("OILT", ALERT_WARN, sBuf,
                  hs.uiLang == LANG_ES ? "TEMP. ACEITE ALTA" : "OIL TEMP HIGH",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "CAMBIAR ANTES / MÁS AIRE"
                                       : "SHORT-SHIFT / IMPROVE AIRFLOW");
      } else if (g_granularCfg.coldAlertsOn && hs.oilTempC < 65) {
        snprintf(sBuf, sizeof(sBuf), "OIL %d%s", ot, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", ot, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE >=%d%s", fmtTempVal(65, imp), tu);
        pushAlert("OILT", ALERT_COLD, sBuf,
                  hs.uiLang == LANG_ES ? "ACEITE MOTOR FRÍO"
                                       : "ENGINE OIL COLD",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "MANTENER <4000 RPM"
                                       : "KEEP <4000 RPM UNTIL WARM");
      }
    }
    if (hs.sensorValidMask & VALID_ECT) {
      const int ectWrn = constrain((int)g_granularCfg.ectWarnC, 95, 110);
      const int ectCrit = ectWrn + 8;
      int ec = fmtTempVal(hs.ectC, imp);
      if (hs.ectC >= ectCrit) {
        snprintf(sBuf, sizeof(sBuf), "ECT %d%s", ec, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", ec, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE 75-%d%s", fmtTempVal(ectWrn, imp),
                 tu);
        pushAlert("ECT", ALERT_CRIT, sBuf,
                  hs.uiLang == LANG_ES ? "RECALENT. REFRIGER."
                                       : "COOLANT OVERHEAT",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "SOLTAR GAS / CALEF. MÁX"
                                       : "LIFT / HEATER MAX / CHECK FAN");
      } else if (hs.ectC >= ectWrn) {
        snprintf(sBuf, sizeof(sBuf), "ECT %d%s", ec, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", ec, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE 75-%d%s", fmtTempVal(ectWrn, imp),
                 tu);
        pushAlert("ECT", ALERT_WARN, sBuf,
                  hs.uiLang == LANG_ES ? "REFRIGER. CALIENTE" : "COOLANT HOT",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "BAJAR RITMO PARA ENFRIAR"
                                       : "BACK OFF PACE TO COOL");
      } else if (g_granularCfg.coldAlertsOn && hs.ectC < 70) {
        snprintf(sBuf, sizeof(sBuf), "ECT %d%s", ec, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", ec, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE >=%d%s", fmtTempVal(70, imp), tu);
        pushAlert("ECT", ALERT_COLD, sBuf,
                  hs.uiLang == LANG_ES ? "REFRIGERANTE FRÍO" : "COOLANT COLD",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "ESPERAR ANTES DE SOPLAR"
                                       : "WAIT BEFORE FULL BOOST");
      }
    }
    if (hs.sensorValidMask & VALID_IAT) {
      int iat = fmtTempVal(hs.iatTempC, imp);
      if (hs.iatTempC >= 68) {
        snprintf(sBuf, sizeof(sBuf), "IAT %d%s", iat, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", iat, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE <%d%s", fmtTempVal(55, imp), tu);
        pushAlert("IAT", ALERT_CRIT, sBuf,
                  hs.uiLang == LANG_ES ? "CALOR ADMISIÓN EXT."
                                       : "INTAKE HEAT-SOAK",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "RIESGO PICADO / BAJAR SOPL."
                                       : "KNOCK RISK / REDUCE BOOST");
      } else if (hs.iatTempC >= 55) {
        snprintf(sBuf, sizeof(sBuf), "IAT %d%s", iat, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", iat, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE <%d%s", fmtTempVal(55, imp), tu);
        pushAlert("IAT", ALERT_WARN, sBuf,
                  hs.uiLang == LANG_ES ? "TEMP. ADMISIÓN ALTA"
                                       : "HIGH INTAKE TEMP",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "IC CALIENTE / VIGILAR ENC."
                                       : "INTERCOOLER HOT / WATCH TIMING");
      }
    }
    if (hs.sensorValidMask & VALID_BOOST) {
      const float bstWrnBar =
          (float)constrain((int)g_granularCfg.boostWarnTenthsBar, 12, 24) *
          0.1f;
      const float bstCritBar = bstWrnBar + 0.20f;
      float bv = fmtPressVal(hs.boostBar, imp);
      float bLim = fmtPressVal(bstWrnBar, imp);
      if (hs.boostBar >= bstCritBar) {
        snprintf(sBuf, sizeof(sBuf), imp ? "BST %+.0fP" : "BST %+.2fB", bv);
        snprintf(vBuf, sizeof(vBuf), imp ? "%+.1f PSI" : "%+.2f BAR", bv);
        snprintf(rBuf, sizeof(rBuf),
                 imp ? "SAFE <=%+.1f PSI" : "SAFE <=%+.2f BAR", bLim);
        pushAlert("BOOST", ALERT_CRIT, sBuf,
                  hs.uiLang == LANG_ES ? "PICO SOBREPRESIÓN"
                                       : "OVERBOOST SPIKE",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "SOLTAR GAS / WASTEGATE"
                                       : "LIFT THROTTLE / WASTEGATE");
      } else if (hs.boostBar >= bstWrnBar) {
        snprintf(sBuf, sizeof(sBuf), imp ? "BST %+.0fP" : "BST %+.2fB", bv);
        snprintf(vBuf, sizeof(vBuf), imp ? "%+.1f PSI" : "%+.2f BAR", bv);
        snprintf(rBuf, sizeof(rBuf),
                 imp ? "SAFE <=%+.1f PSI" : "SAFE <=%+.2f BAR", bLim);
        pushAlert("BOOST", ALERT_WARN, sBuf,
                  hs.uiLang == LANG_ES ? "LÍMITE PRESIÓN ALTO"
                                       : "HIGH BOOST LIMIT",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "MODULAR PICO DE GAS"
                                       : "MODULATE THROTTLE PEAK");
      }
    }
    if (hs.sensorValidMask & VALID_CAR_12V) {
      if (hs.car12vV < 11.8f || hs.car12vV >= 15.2f) {
        snprintf(sBuf, sizeof(sBuf), "12V %.1fV", hs.car12vV);
        snprintf(vBuf, sizeof(vBuf), "%.1f V", hs.car12vV);
        pushAlert("ALT", ALERT_CRIT, sBuf,
                  hs.car12vV >= 15.2f
                      ? (hs.uiLang == LANG_ES ? "SOBRETENSIÓN ALT."
                                              : "ALT OVERVOLTAGE")
                      : (hs.uiLang == LANG_ES ? "FALLO ALTERNADOR"
                                              : "ALTERNATOR FAULT"),
                  vBuf, "SAFE 12.6-14.8 V",
                  hs.uiLang == LANG_ES ? "REVISAR CORREA / REGUL."
                                       : "CHECK BELT / REGULATOR");
      } else if (hs.rpm > 1100 && hs.car12vV < 12.6f) {
        snprintf(sBuf, sizeof(sBuf), "12V %.1fV", hs.car12vV);
        snprintf(vBuf, sizeof(vBuf), "%.1f V", hs.car12vV);
        pushAlert("ALT", ALERT_WARN, sBuf,
                  hs.uiLang == LANG_ES ? "CARGA 12V DÉBIL" : "WEAK 12V CHARGE",
                  vBuf, "SAFE 13.2-14.8 V",
                  hs.uiLang == LANG_ES ? "BAJA SALIDA ALTERNADOR"
                                       : "LOW ALTERNATOR OUTPUT");
      }
    }
  } else if (hs.evMode && hs.evTelemetrySource == EV_SRC_OBD_HV_CAN &&
             obdLive && (hs.sensorValidMask & (VALID_EV_BMS | VALID_EV_SOC))) {
    const bool hasFullBms = (hs.sensorValidMask & VALID_EV_BMS) != 0;
    if (hasFullBms) {
      int invT = fmtTempVal(hs.evInvTempC, imp);
      int motT = fmtTempVal(hs.evMotTempC, imp);
      int maxDrv = max(hs.evInvTempC, hs.evMotTempC);
      if (hs.evInvTempC >= 110 || hs.evMotTempC >= 118) {
        snprintf(sBuf, sizeof(sBuf),
                 hs.evMotTempC > hs.evInvTempC + 6 ? "MOT %d%s" : "INV %d%s",
                 hs.evMotTempC > hs.evInvTempC + 6 ? motT : invT, tu);
        snprintf(vBuf, sizeof(vBuf), "%d/%d%s", invT, motT, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE <%d/%d%s", fmtTempVal(92, imp),
                 fmtTempVal(100, imp), tu);
        pushAlert("INV", ALERT_CRIT, sBuf,
                  hs.uiLang == LANG_ES ? "CALENT. INV / MOTOR"
                                       : "INV / MOTOR OVERHEAT",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "CORTE TÉRM. / ENFRIAR"
                                       : "THERMAL CUT / COOL DOWN LAP");
      } else if (maxDrv >= 92 || hs.evMotTempC >= 100) {
        snprintf(sBuf, sizeof(sBuf),
                 hs.evMotTempC > hs.evInvTempC + 6 ? "MOT %d%s" : "INV %d%s",
                 hs.evMotTempC > hs.evInvTempC + 6 ? motT : invT, tu);
        snprintf(vBuf, sizeof(vBuf), "%d/%d%s", invT, motT, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE <%d/%d%s", fmtTempVal(92, imp),
                 fmtTempVal(100, imp), tu);
        pushAlert("INV", ALERT_WARN, sBuf,
                  hs.uiLang == LANG_ES ? "DERATE TRACCIÓN EV"
                                       : "EV POWERTRAIN DERATE",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "PAR REDUCIDO / AFLOJAR"
                                       : "TORQUE DERATING / BACK OFF");
      }

      int pkT = fmtTempVal(hs.evCellTempC, imp);
      if (hs.evCellTempC >= 52) {
        snprintf(sBuf, sizeof(sBuf), "PACK %d%s", pkT, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", pkT, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE 15-%d%s", fmtTempVal(44, imp), tu);
        pushAlert("PACK", ALERT_CRIT, sBuf,
                  hs.uiLang == LANG_ES ? "SOBRETEMP. BATERÍA HV"
                                       : "HV PACK OVERHEAT",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "CELDAS CALIENTES / BOX YA"
                                       : "HIGH CELL TEMP / BOX NOW");
      } else if (hs.evCellTempC >= 44) {
        snprintf(sBuf, sizeof(sBuf), "PACK %d%s", pkT, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", pkT, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE 15-%d%s", fmtTempVal(44, imp), tu);
        pushAlert("PACK", ALERT_WARN, sBuf,
                  hs.uiLang == LANG_ES ? "BATERÍA HV CALIENTE" : "HV PACK WARM",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "REDUCIR CARGA kW CONT."
                                       : "REDUCE SUSTAINED kW LOAD");
      } else if (g_granularCfg.coldAlertsOn && hs.evCellTempC < 12) {
        snprintf(sBuf, sizeof(sBuf), "COLD %d%s", pkT, tu);
        snprintf(vBuf, sizeof(vBuf), "%d %s", pkT, tu);
        snprintf(rBuf, sizeof(rBuf), "SAFE >=%d%s", fmtTempVal(12, imp), tu);
        pushAlert("PACK", ALERT_COLD, sBuf,
                  hs.uiLang == LANG_ES ? "BATERÍA HV FRÍA" : "COLD HV BATTERY",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "REGEN Y POTENCIA LIMIT."
                                       : "REGEN & PEAK PWR CAPPED");
      }

      if (hs.evCellDeltaMv >= 120) {
        snprintf(sBuf, sizeof(sBuf), "CELL %umV", hs.evCellDeltaMv);
        snprintf(vBuf, sizeof(vBuf), "%u mV", hs.evCellDeltaMv);
        pushAlert("CELLD", ALERT_CRIT, sBuf,
                  hs.uiLang == LANG_ES ? "DESBALANCE CELDAS HV"
                                       : "HV CELL IMBALANCE",
                  vBuf, "SAFE <60 mV",
                  hs.uiLang == LANG_ES ? "CELDA DÉBIL / MODO LIMP"
                                       : "WEAK CELL / LIMP MODE RISK");
      } else if (hs.evCellDeltaMv >= 60) {
        snprintf(sBuf, sizeof(sBuf), "CELL %umV", hs.evCellDeltaMv);
        snprintf(vBuf, sizeof(vBuf), "%u mV", hs.evCellDeltaMv);
        pushAlert("CELLD", ALERT_WARN, sBuf,
                  hs.uiLang == LANG_ES ? "DELTA CELDAS ALTO"
                                       : "CELL DELTA HIGH",
                  vBuf, "SAFE <60 mV",
                  hs.uiLang == LANG_ES ? "EQUILIBRAR CARGA PRONTO"
                                       : "BALANCE CHARGE PACK SOON");
      }
    }

    int socR = (int)lroundf(hs.evSocPct);
    if (socR <= 10) {
      snprintf(sBuf, sizeof(sBuf), "SoC %d%%", socR);
      snprintf(vBuf, sizeof(vBuf), "%d%%", socR);
      pushAlert("SOC", ALERT_CRIT, sBuf,
                hs.uiLang == LANG_ES ? "SoC CRÍTICO BAJO" : "CRITICAL LOW SoC",
                vBuf, "SAFE 18-88%",
                hs.uiLang == LANG_ES ? "LÍMITE POT. / CARGAR YA"
                                     : "POWER LIMIT / CHARGE SOON");
    } else if (socR <= 18) {
      snprintf(sBuf, sizeof(sBuf), "SoC %d%%", socR);
      snprintf(vBuf, sizeof(vBuf), "%d%%", socR);
      pushAlert("SOC", ALERT_WARN, sBuf,
                hs.uiLang == LANG_ES ? "SoC HV BAJO" : "HV SoC LOW", vBuf,
                "SAFE 18-88%",
                hs.uiLang == LANG_ES ? "PLANIFICAR PARADA BOX"
                                     : "PLAN PIT / CHARGER STOP");
    } else if (socR > 88) {
      snprintf(sBuf, sizeof(sBuf), "SoC %d%%", socR);
      snprintf(vBuf, sizeof(vBuf), "%d%%", socR);
      pushAlert("SOC", ALERT_WARN, sBuf,
                hs.uiLang == LANG_ES ? "REGEN LIMITADA" : "REGEN DERATED", vBuf,
                "FULL REG <=88%",
                hs.uiLang == LANG_ES ? "MAYOR CARGA FRENO MEC."
                                     : "FRICTION BRAKE LOAD HIGHER");
    }

    if (hasFullBms) {
      int hvMinCrit = (hs.evMaxDriveKw >= 400) ? 600 : 300;
      if (hs.evHvPackV < hvMinCrit) {
        snprintf(sBuf, sizeof(sBuf), "HV %dV", hs.evHvPackV);
        snprintf(vBuf, sizeof(vBuf), "%d V", hs.evHvPackV);
        snprintf(rBuf, sizeof(rBuf), "SAFE >=%d V", hvMinCrit);
        pushAlert("HVV", ALERT_CRIT, sBuf,
                  hs.uiLang == LANG_ES ? "CAÍDA TENSIÓN HV" : "HV VOLTAGE SAG",
                  vBuf, rBuf,
                  hs.uiLang == LANG_ES ? "SOLTAR GAS / CAÍDA PACK"
                                       : "LIFT THROTTLE / PACK SAG");
      }
    }

    if (hs.sensorValidMask & VALID_CAR_12V) {
      if (hs.evAux12vV < 11.8f || hs.evAux12vV >= 15.2f) {
        snprintf(sBuf, sizeof(sBuf), "12V %.1fV", hs.evAux12vV);
        snprintf(vBuf, sizeof(vBuf), "%.1f V", hs.evAux12vV);
        pushAlert("12V", ALERT_CRIT, sBuf,
                  hs.uiLang == LANG_ES ? "FALLO DC-DC AUX 12V"
                                       : "AUX 12V DC-DC FAULT",
                  vBuf, "SAFE 12.6-14.8 V",
                  hs.uiLang == LANG_ES ? "FALLO DC-DC / RIESGO PARO"
                                       : "DC-DC FAULT / SHUTDOWN RISK");
      } else if (hs.evAux12vV < 12.4f) {
        snprintf(sBuf, sizeof(sBuf), "12V %.1fV", hs.evAux12vV);
        snprintf(vBuf, sizeof(vBuf), "%.1f V", hs.evAux12vV);
        pushAlert("12V", ALERT_WARN, sBuf,
                  hs.uiLang == LANG_ES ? "AUX 12V BAJA" : "AUX 12V LOW", vBuf,
                  "SAFE >=12.6 V",
                  hs.uiLang == LANG_ES ? "REVISAR CONV. DC-DC"
                                       : "CHECK DC-DC CONVERTER");
      }
    }
  }

  if (hs.sensorValidMask & VALID_TPMS) {
    const float tpMinBar =
        (float)constrain((int)g_granularCfg.tpmsMinTenthsBar, 14, 21) * 0.1f;
    const float tpCritBar = max(1.05f, tpMinBar - 0.35f);
    float tpv = fmtPressVal(hs.tpmsMinBar, imp);
    float tpMin = fmtPressVal(tpMinBar, imp);
    float tpMax = fmtPressVal(3.0f, imp);
    if (hs.tpmsMinBar < tpCritBar) {
      snprintf(sBuf, sizeof(sBuf), imp ? "TIRE %.0f%s" : "TIRE %.1f%s", tpv,
               psu);
      snprintf(vBuf, sizeof(vBuf), imp ? "%.0f %s" : "%.1f %s", tpv, pu);
      snprintf(rBuf, sizeof(rBuf),
               imp ? "SAFE %.0f-%.0f %s" : "SAFE %.1f-%.1f %s", tpMin, tpMax,
               pu);
      pushAlert("TPMS", ALERT_CRIT, sBuf,
                hs.uiLang == LANG_ES ? "PINCHAZO / RUEDA BAJA"
                                     : "TIRE FLAT / PUNCTURE",
                vBuf, rBuf,
                hs.uiLang == LANG_ES ? "APARTARSE / REVISAR GOMA"
                                     : "PULL OFF SAFELY / CHECK TIRE");
    } else if (hs.tpmsMinBar < tpMinBar) {
      snprintf(sBuf, sizeof(sBuf), imp ? "TIRE %.0f%s" : "TIRE %.1f%s", tpv,
               psu);
      snprintf(vBuf, sizeof(vBuf), imp ? "%.0f %s" : "%.1f %s", tpv, pu);
      snprintf(rBuf, sizeof(rBuf),
               imp ? "SAFE %.0f-%.0f %s" : "SAFE %.1f-%.1f %s", tpMin, tpMax,
               pu);
      pushAlert("TPMS", ALERT_WARN, sBuf,
                hs.uiLang == LANG_ES ? "PRESIÓN GOMA BAJA"
                                     : "LOW TIRE PRESSURE",
                vBuf, rBuf,
                hs.uiLang == LANG_ES ? "ENTRAR A BOX / FUGA LENTA"
                                     : "PIT AFTER RUN / SLOW LEAK");
    } else if (hs.tpmsMinBar > 3.1f) {
      snprintf(sBuf, sizeof(sBuf), imp ? "TIRE %.0f%s" : "TIRE %.1f%s", tpv,
               psu);
      snprintf(vBuf, sizeof(vBuf), imp ? "%.0f %s" : "%.1f %s", tpv, pu);
      snprintf(rBuf, sizeof(rBuf), imp ? "SAFE <=%.0f %s" : "SAFE <=%.1f %s",
               tpMax, pu);
      pushAlert("TPMS", ALERT_WARN, sBuf,
                hs.uiLang == LANG_ES ? "PRESIÓN GOMA ALTA"
                                     : "HIGH TIRE PRESSURE",
                vBuf, rBuf,
                hs.uiLang == LANG_ES ? "SANGRAR PRESIÓN EN CAL."
                                     : "BLEED HOT TIRE PRESSURES");
    }
  }

  if (hs.sensorValidMask & VALID_BRK_TEMP) {
    int bt = fmtTempVal(hs.brkTempC, imp);
    if (hs.brkTempC >= 700) {
      snprintf(sBuf, sizeof(sBuf), "BRK %d%s", bt, tu);
      snprintf(vBuf, sizeof(vBuf), "%d %s", bt, tu);
      snprintf(rBuf, sizeof(rBuf), "SAFE <%d%s", fmtTempVal(560, imp), tu);
      pushAlert("BRK", ALERT_CRIT, sBuf,
                hs.uiLang == LANG_ES ? "FADING / FRENOS HIRV."
                                     : "BRAKE FADE / BOIL",
                vBuf, rBuf,
                hs.uiLang == LANG_ES ? "ANTICIPAR FRENO / ENFRIAR"
                                     : "EXTEND BRAKE ZONES / COOL");
    } else if (hs.brkTempC >= 560) {
      snprintf(sBuf, sizeof(sBuf), "BRK %d%s", bt, tu);
      snprintf(vBuf, sizeof(vBuf), "%d %s", bt, tu);
      snprintf(rBuf, sizeof(rBuf), "SAFE <%d%s", fmtTempVal(560, imp), tu);
      pushAlert("BRK", ALERT_WARN, sBuf,
                hs.uiLang == LANG_ES ? "FRENOS CALIENTES" : "BRAKES HOT", vBuf,
                rBuf,
                hs.uiLang == LANG_ES ? "CUIDAR PEDAL / MÁS REGEN"
                                     : "MANAGE PEDAL / MORE REGEN");
    }
  }

  for (uint8_t i = 0; i < hs.dtcCount && i < MAX_ACTIVE_DTCS; i++) {
    const VehicleDtc &d = hs.dtcs[i];
    char keyBuf[12];
    snprintf(keyBuf, sizeof(keyBuf), "D_%s", d.code);
    snprintf(sBuf, sizeof(sBuf), "DTC %s", d.code);
    char msgBuf[28];
    snprintf(msgBuf, sizeof(msgBuf), "%s %s", d.code, d.title);
    pushAlert(keyBuf, d.level, sBuf, msgBuf,
              hs.uiLang == LANG_ES ? "DTC ACTIVO" : "ACTIVE DTC",
              hs.uiLang == LANG_ES ? "SEGURO: 0 DTCs" : "SAFE: 0 DTCs",
              d.action[0] ? d.action
                          : (hs.uiLang == LANG_ES ? "LEVANTAR / ESCANEAR ECU"
                                                  : "LIFT / SCAN ECU FAULT"));
  }

  // Insertion sort descending by alert severity (CRIT > WARN > COLD)
  for (uint8_t i = 1; i < outCount; i++) {
    VehicleSensorAlert cur = out[i];
    int j = (int)i - 1;
    while (j >= 0 && out[j].level < cur.level) {
      out[j + 1] = out[j];
      j--;
    }
    out[j + 1] = cur;
  }
#endif
}

static uint32_t computeAlertSignatureHash(const VehicleSensorAlert *alerts,
                                          uint8_t count) {
  uint32_t h = 2166136261UL;
  for (uint8_t i = 0; i < count; i++) {
    for (const char *p = alerts[i].key; *p; p++) {
      h ^= (uint8_t)(*p);
      h *= 16777619UL;
    }
    h ^= (uint8_t)alerts[i].level;
    h *= 16777619UL;
  }
  return h ? h : 1UL;
}

void stepSensorAlarmPopup(float dt) {
  VehicleSensorAlert alerts[MAX_SENSOR_ALERTS];
  uint8_t count = 0;
  evaluateVehicleSensorAlerts(S, alerts, count);

  const bool canShow =
      (S.powerPhase == PHASE_RUN || S.powerPhase == PHASE_LOCK_FLASH) &&
      !S.menuOpen && !S.bleOverlayOpen && !S.gpsDebugOpen && !s_lapDebugOpen &&
      !S.recce.active && !S.timeslipOpen && S.resultsTimerSec <= 0.0f &&
      S.runState != STATE_STAGING_COUNTDOWN;

  if (count == 0) {
    S.alarmPopupHash = 0;
    S.alarmAckHash = 0;
    S.alarmPopupTimerSec = 0.0f;
    S.alarmForceOpen = false;
    S.alarmPopupVisible = false;
    return;
  }

  uint32_t sig = computeAlertSignatureHash(alerts, count);
  const bool suppressNonCrit =
      (!g_granularCfg.nonCritPopupsOn && alerts[0].level != ALERT_CRIT);
  if (sig != S.alarmPopupHash) {
    S.alarmPopupHash = sig;
    if (sig != S.alarmAckHash) {
      S.alarmForceOpen = false;
      if (suppressNonCrit) {
        S.alarmAckHash = sig;
        S.alarmPopupTimerSec = 0.0f;
      } else {
        S.alarmPopupTimerSec = (alerts[0].level == ALERT_CRIT) ? 0.0f : 3.0f;
        if (canShow)
          hudPlaySensorAlarmTone(alerts[0].level);
      }
    }
  } else if (suppressNonCrit && !S.alarmForceOpen) {
    S.alarmAckHash = sig;
    S.alarmPopupTimerSec = 0.0f;
  } else if (S.alarmPopupTimerSec > 0.0f && canShow && !S.alarmForceOpen) {
    S.alarmPopupTimerSec = max(0.0f, S.alarmPopupTimerSec - dt);
    if (S.alarmPopupTimerSec <= 0.0f) {
      S.alarmAckHash = sig;
    }
  }

  S.alarmPopupVisible = canShow && (S.alarmForceOpen || S.alarmAckHash != sig);
}

void drawSensorCuePill(const HUDState &hs,
                              const VehicleSensorAlert *alerts, uint8_t count) {
  if (count == 0 || hs.activeView > 3 || hs.alarmPopupVisible)
    return;
  int x = 0, y = 0, w = 0, h = 0;
  getSensorCueRect(hs.activeView, x, y, w, h);
  const VehicleSensorAlert &top = alerts[0];
  bool ng = hs.nightStageOn;
  bool blink = (top.level == ALERT_CRIT) && (((millis() / 320UL) % 2UL) == 1);
  uint16_t bgCol = (top.level == ALERT_CRIT)
                       ? (blink ? COLOR_RED_BG : COLOR_RED)
                       : ((top.level == ALERT_WARN) ? COLOR_AMBER : COLOR_CYAN);
  uint16_t fgCol = (top.level == ALERT_CRIT) ? COLOR_WHITE : COLOR_BG;
  canvas.fillRoundRect(x, y, w, h, 4, hudCol(bgCol, ng));
  canvas.drawRoundRect(x, y, w, h, 4, hudCol(COLOR_WHITE, ng));
  char cueTxt[28];
  if (count > 1)
    snprintf(cueTxt, sizeof(cueTxt), "! %s +%u", top.shortTxt,
             (unsigned)(count - 1));
  else
    snprintf(cueTxt, sizeof(cueTxt), "! %s", top.shortTxt);
  const HudAaFont &cf = hudPickFitFont(FONT_UI_SM, cueTxt, max(40, w - 8));
  hudDrawAaText(canvas, cf, cueTxt, x + w / 2, y + (h - (int)cf.capHeight) / 2,
                hudCol(fgCol, ng), hudCol(bgCol, ng), 1);
}

void renderSensorAlarmPopup(const HUDState &hs,
                                   const VehicleSensorAlert *alerts,
                                   uint8_t count) {
  if (!hs.alarmPopupVisible || count == 0)
    return;
  const VehicleSensorAlert &top = alerts[0];
  const UiLang lang = hs.uiLang;
  const bool isEs = (lang == LANG_ES);
  const bool ng = hs.nightStageOn;
  const uint16_t sevCol =
      (top.level == ALERT_CRIT)
          ? COLOR_RED
          : ((top.level == ALERT_WARN) ? COLOR_AMBER : COLOR_CYAN);
  const uint16_t sevBg =
      (top.level == ALERT_CRIT)
          ? COLOR_RED_BG
          : ((top.level == ALERT_WARN) ? COLOR_AMBER_BG : COLOR_CYAN_BG);
  const char *sevLbl =
      hudTr(top.level == ALERT_CRIT
                ? STR_AL_CRIT
                : (top.level == ALERT_WARN ? STR_AL_WARN : STR_AL_COLD),
            lang);

  canvas.fillRoundRect(24, 46, 552, 344, 12, hudCol(COLOR_BG, ng));
  canvas.drawRoundRect(24, 46, 552, 344, 12, hudCol(sevCol, ng));
  canvas.drawRoundRect(25, 47, 550, 342, 11, hudCol(sevCol, ng));

  // Top Header
  canvas.fillRoundRect(42, 62, 152, 28, 5, hudCol(sevCol, ng));
  const HudAaFont &sf = hudPickFitFont(FONT_UI_MD, sevLbl, 144);
  hudDrawAaText(canvas, sf, sevLbl, 118, 62 + (28 - (int)sf.capHeight) / 2,
                top.level == ALERT_CRIT ? hudCol(COLOR_WHITE, ng) : COLOR_BG,
                hudCol(sevCol, ng), 1);

  char cntBuf[28];
  snprintf(cntBuf, sizeof(cntBuf),
           isEs ? "%u FUERA DE RANGO" : "%u OUT OF RANGE", (unsigned)count);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, cntBuf, 340), cntBuf, 558,
                66, hudCol(COLOR_GRAY, ng), hudCol(COLOR_BG, ng), 2);

  // Big Title + Value
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_XL, top.title, 330), top.title,
                42, 112, hudCol(COLOR_WHITE, ng), hudCol(COLOR_BG, ng), 0);

  static const HudAaFont *const alValFonts[] = {&FONT_NUM_MD, &FONT_NUM_SM,
                                                &FONT_UI_XL};
  const HudAaFont &avf = hudPickFitFont(top.valStr, 200, alValFonts, 3);
  hudDrawAaText(canvas, avf, top.valStr, 558, 148, hudCol(sevCol, ng),
                hudCol(COLOR_BG, ng), 2);

  // Safe range & action
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, top.rangeStr, 310),
                top.rangeStr, 42, 162, hudCol(COLOR_GRAY, ng),
                hudCol(COLOR_BG, ng), 0);

  canvas.fillRoundRect(42, 208, 516, 46, 7, hudCol(sevBg, ng));
  canvas.drawRoundRect(42, 208, 516, 46, 7, hudCol(sevCol, ng));
  const HudAaFont &actf = hudPickFitFont(FONT_UI_MD, top.actionStr, 500);
  hudDrawAaText(canvas, actf, top.actionStr, SCREEN_WIDTH / 2,
                208 + (46 - (int)actf.capHeight) / 2, hudCol(COLOR_WHITE, ng),
                hudCol(sevBg, ng), 1);

  if (count > 1) {
    char sec[72];
    snprintf(sec, sizeof(sec), isEs ? "+%u MÁS: %s%s%s" : "+%u MORE: %s%s%s",
             (unsigned)(count - 1), alerts[1].shortTxt,
             (count > 2) ? " | " : "", (count > 2) ? alerts[2].shortTxt : "");
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, sec, 512), sec, 42, 274,
                  hudCol(COLOR_AMBER, ng), hudCol(COLOR_BG, ng), 0);
  }

  // Footer Buttons: Sensors V4 (x=42..282, y=322..370) & Dismiss (x=318..558,
  // y=322..370); in Friends Mode suppress View 4 jump and show full-width
  // Dismiss
  const char *dismBtn = hudTr(STR_DISMISS_BTN, lang);
  if (hs.friendsModeLocked) {
    canvas.fillRoundRect(42, 322, 516, 48, 8, hudCol(sevCol, ng));
    const HudAaFont &dbF = hudPickFitFont(FONT_UI_MD, dismBtn, 496);
    hudDrawAaText(canvas, dbF, dismBtn, SCREEN_WIDTH / 2,
                  322 + (48 - (int)dbF.capHeight) / 2,
                  top.level == ALERT_CRIT ? hudCol(COLOR_WHITE, ng) : COLOR_BG,
                  hudCol(sevCol, ng), 1);
  } else {
    const char *sensBtn = hudTr(STR_SENS_BTN, lang);
    canvas.fillRoundRect(42, 322, 240, 48, 8, hudCol(COLOR_PANEL, ng));
    canvas.drawRoundRect(42, 322, 240, 48, 8, hudCol(COLOR_CYAN, ng));
    const HudAaFont &sbF = hudPickFitFont(FONT_UI_MD, sensBtn, 224);
    hudDrawAaText(canvas, sbF, sensBtn, 162,
                  322 + (48 - (int)sbF.capHeight) / 2, hudCol(COLOR_CYAN, ng),
                  hudCol(COLOR_PANEL, ng), 1);

    canvas.fillRoundRect(318, 322, 240, 48, 8, hudCol(sevCol, ng));
    const HudAaFont &dbF = hudPickFitFont(FONT_UI_MD, dismBtn, 224);
    hudDrawAaText(canvas, dbF, dismBtn, 438,
                  322 + (48 - (int)dbF.capHeight) / 2,
                  top.level == ALERT_CRIT ? hudCol(COLOR_WHITE, ng) : COLOR_BG,
                  hudCol(sevCol, ng), 1);
  }
}

static void drawHwWarnTriangle(LGFX_Sprite &c, int cx, int cy, int r,
                               uint16_t fg, uint16_t bg) {
  c.fillTriangle(cx, cy - r + 1, cx - r, cy + r - 1, cx + r, cy + r - 1, fg);
  const int bw = max(2, r / 4);
  const int bh = max(3, (r * 2) / 3);
  c.fillRoundRect(cx - bw / 2, cy - r / 3, bw, bh, max(1, bw / 2), bg);
  c.fillCircle(cx, cy + (r * 2) / 3, max(1, bw / 2), bg);
}

static void drawHwDeviceIcon(LGFX_Sprite &c, HwDeviceIconId id, int cx, int cy,
                             int r, uint16_t fg, uint16_t bg,
                             bool faultStyle = false) {
  if (id == HW_ICON_IMU) {
    const int gr = max(4, (r * 7) / 10);
    c.drawCircle(cx, cy, gr, fg);
    if (r >= 14)
      c.drawCircle(cx, cy, gr - 1, fg);
    c.drawFastHLine(cx - r, cy, 2 * r + 1, fg);
    c.drawFastVLine(cx, cy - r, 2 * r + 1, fg);
    const int ah = max(2, r / 5);
    c.fillTriangle(cx, cy - r, cx - ah, cy - r + ah + 1, cx + ah,
                   cy - r + ah + 1, fg);
    c.fillTriangle(cx + r, cy, cx + r - ah - 1, cy - ah, cx + r - ah - 1,
                   cy + ah, fg);
    c.fillCircle(cx, cy, max(2, r / 5), fg);
    c.drawArc(cx, cy, r, max(r - 2, (r * 84) / 100), 205, 295, fg);
  } else if (id == HW_ICON_GNSS) {
    const int b = max(2, r / 4);
    const int pw = max(3, (r * 38) / 100);
    const int ph = max(3, (r * 30) / 100);
    const int sy = cy - max(2, r / 4);
    c.drawFastHLine(cx - r, sy, 2 * r + 1, fg);
    c.fillRoundRect(cx - r, sy - ph / 2, pw, ph, 1, fg);
    c.fillRoundRect(cx + r - pw, sy - ph / 2, pw, ph, 1, fg);
    c.fillRoundRect(cx - b, sy - b - 1, 2 * b, 2 * b + 2, 2, fg);
    const int arc1Out = max(4, (r * 58) / 100);
    const int arc1In = max(3, arc1Out - max(1, r / 9));
    c.drawArc(cx, sy + 2, arc1Out, arc1In, 42, 138, fg);
    c.drawArc(cx, sy + 2, r, max(r - 2, (r * 86) / 100), 36, 144, fg);
  } else if (id == HW_ICON_FLASH) {
    const int cw = max(8, (r * 11) / 10);
    const int x0 = cx - cw / 2;
    const int y0 = cy - cw / 2;
    c.fillRoundRect(x0, y0, cw, cw, max(2, cw / 6), fg);
    const int iw = max(4, cw / 2);
    c.fillRect(cx - iw / 2, cy - iw / 2, iw, iw, bg);
    c.drawRect(cx - iw / 2, cy - iw / 2, iw, iw, fg);
    const int pinLen = max(2, (r - cw / 2));
    for (int k = -1; k <= 1; k++) {
      const int pOff = k * max(2, cw / 3);
      c.drawFastVLine(cx + pOff, y0 - pinLen, pinLen, fg);
      c.drawFastVLine(cx + pOff, y0 + cw, pinLen, fg);
      c.drawFastHLine(x0 - pinLen, cy + pOff, pinLen, fg);
      c.drawFastHLine(x0 + cw, cy + pOff, pinLen, fg);
    }
  } else if (id == HW_ICON_AUDIO) {
    const int sx = cx - r / 2;
    const int bw = max(3, r / 3);
    const int bh = max(5, (r * 55) / 100);
    c.fillRoundRect(sx - bw, cy - bh / 2, bw + 1, bh, 1, fg);
    c.fillTriangle(sx - 1, cy - bh / 2, sx + r / 4, cy - (r * 7) / 10,
                   sx + r / 4, cy + (r * 7) / 10, fg);
    c.fillTriangle(sx - 1, cy - bh / 2, sx - 1, cy + bh / 2, sx + r / 4,
                   cy + (r * 7) / 10, fg);
    const int wx = cx - r / 10;
    const int w1Out = max(4, (r * 55) / 100);
    const int w1In = max(3, w1Out - max(1, r / 9));
    c.drawArc(wx, cy, w1Out, w1In, 315, 360, fg);
    c.drawArc(wx, cy, w1Out, w1In, 0, 45, fg);
    c.drawArc(wx, cy, r, max(r - 2, (r * 86) / 100), 312, 360, fg);
    c.drawArc(wx, cy, r, max(r - 2, (r * 86) / 100), 0, 48, fg);
  } else if (id == HW_ICON_PMU) {
    const int bw = max(12, (r * 16) / 10);
    const int bh = max(8, r);
    const int bx = cx - bw / 2 - 1;
    const int by = cy - bh / 2;
    c.drawRoundRect(bx, by, bw, bh, max(2, bh / 5), fg);
    if (r >= 14)
      c.drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, max(2, bh / 5), fg);
    c.fillRect(bx + bw, cy - max(2, bh / 4), max(2, r / 5), max(4, bh / 2), fg);
    const int lx = bx + bw / 2;
    const int lh = max(3, (bh * 35) / 100);
    c.fillTriangle(lx + 1, cy - lh, lx - max(3, r / 4), cy + 1, lx + 1, cy + 1,
                   fg);
    c.fillTriangle(lx - 1, cy - 1, lx + max(3, r / 4), cy - 1, lx - 1, cy + lh,
                   fg);
  } else {
    if (faultStyle) {
      drawHwWarnTriangle(c, cx, cy, r, fg, bg);
    } else {
      const int sw = max(10, (r * 13) / 10);
      const int sh = max(7, (r * 85) / 100);
      c.fillRoundRect(cx - sw / 2, cy - r + 2, sw, sh, 3, fg);
      c.fillTriangle(cx - sw / 2, cy - r + 2 + sh - 3, cx + sw / 2,
                     cy - r + 2 + sh - 3, cx, cy + r - 1, fg);
      c.drawLine(cx - r / 3, cy, cx - r / 10, cy + r / 3, bg);
      c.drawLine(cx - r / 10, cy + r / 3, cx + r / 2, cy - r / 3, bg);
      c.drawLine(cx - r / 3, cy - 1, cx - r / 10, cy + r / 3 - 1, bg);
      c.drawLine(cx - r / 10, cy + r / 3 - 1, cx + r / 2, cy - r / 3 - 1, bg);
    }
  }
}

void drawMenuIcon(LGFX_Sprite &c, MenuIconId id, int cx, int cy, int r,
                         uint16_t fg, uint16_t bg) {
  if (id == MICON_NONE || r < 4)
    return;
  if (id == MICON_IMU) {
    drawHwDeviceIcon(c, HW_ICON_IMU, cx, cy, r, fg, bg, false);
  } else if (id == MICON_GNSS) {
    drawHwDeviceIcon(c, HW_ICON_GNSS, cx, cy, r, fg, bg, false);
  } else if (id == MICON_FLASH) {
    drawHwDeviceIcon(c, HW_ICON_FLASH, cx, cy, r, fg, bg, false);
  } else if (id == MICON_AUDIO) {
    drawHwDeviceIcon(c, HW_ICON_AUDIO, cx, cy, r, fg, bg, false);
  } else if (id == MICON_AUDIO_MUTE) {
    drawHwDeviceIcon(c, HW_ICON_AUDIO, cx, cy, r, fg, bg, false);
    c.drawLine(cx - r + 1, cy + r - 1, cx + r - 1, cy - r + 1, bg);
    c.drawLine(cx - r + 1, cy + r - 2, cx + r - 2, cy - r + 1, fg);
    c.drawLine(cx - r + 2, cy + r - 1, cx + r - 1, cy - r + 2, fg);
  } else if (id == MICON_PMU) {
    drawHwDeviceIcon(c, HW_ICON_PMU, cx, cy, r, fg, bg, false);
  } else if (id == MICON_WARN) {
    drawHwWarnTriangle(c, cx, cy, r, fg, bg);
  } else if (id == MICON_FLAG) {
    const int px = cx - (r * 3) / 4;
    c.fillRect(px, cy - r + 1, 2, 2 * r - 1, fg);
    const int cw = max(3, (r * 3) / 4);
    const int ch = max(3, r / 2);
    const int fx = px + 3;
    const int fy = cy - r + 2;
    c.drawRect(fx - 1, fy - 1, cw * 2 + 2, ch * 2 + 2, fg);
    c.fillRect(fx, fy, cw, ch, fg);
    c.fillRect(fx + cw, fy + ch, cw, ch, fg);
  } else if (id == MICON_SLIDERS) {
    const int dy[3] = {cy - (r * 2) / 3, cy, cy + (r * 2) / 3};
    const int kx[3] = {cx - r / 3, cx + r / 2, cx - r / 10};
    const int kr = max(2, r / 4);
    for (int i = 0; i < 3; i++) {
      c.drawFastHLine(cx - r + 1, dy[i], 2 * r - 1, fg);
      c.fillCircle(kx[i], dy[i], kr, fg);
    }
  } else if (id == MICON_GEAR) {
    const int gr = max(4, (r * 62) / 100);
    c.drawCircle(cx, cy, gr, fg);
    c.drawCircle(cx, cy, max(3, gr - 1), fg);
    c.fillCircle(cx, cy, max(2, r / 4), bg);
    c.drawCircle(cx, cy, max(2, r / 4), fg);
    for (int a = 0; a < 8; a++) {
      const float ang = (float)a * 0.78539816f;
      const int x0 = cx + (int)lroundf(cosf(ang) * (float)(gr));
      const int y0 = cy + (int)lroundf(sinf(ang) * (float)(gr));
      const int x1 = cx + (int)lroundf(cosf(ang) * (float)r);
      const int y1 = cy + (int)lroundf(sinf(ang) * (float)r);
      c.drawLine(x0, y0, x1, y1, fg);
      c.drawLine(x0 + 1, y0, x1 + 1, y1, fg);
    }
  } else if (id == MICON_POWER) {
    const int inR = max(3, (r * 66) / 100);
    c.fillSmoothCircle(cx, cy, r, fg);
    c.fillSmoothCircle(cx, cy, inR, bg);
    const int nw = max(4, (r * 6) / 10);
    c.fillRect(cx - nw / 2, cy - r - 1, nw, max(4, r - inR + 3), bg);
    const int sw = max(2, r / 4);
    c.fillRoundRect(cx - sw / 2, cy - r - 1, sw, r, max(1, sw / 2), fg);
  } else if (id == MICON_SUN) {
    const int sr = max(3, (r * 44) / 100);
    c.fillSmoothCircle(cx, cy, sr, fg);
    for (int a = 0; a < 8; a++) {
      const float ang = (float)a * 0.78539816f;
      const int x0 = cx + (int)lroundf(cosf(ang) * (float)(sr + 2));
      const int y0 = cy + (int)lroundf(sinf(ang) * (float)(sr + 2));
      const int x1 = cx + (int)lroundf(cosf(ang) * (float)r);
      const int y1 = cy + (int)lroundf(sinf(ang) * (float)r);
      c.drawLine(x0, y0, x1, y1, fg);
    }
  } else if (id == MICON_MOON) {
    const int mr = max(4, (r * 85) / 100);
    c.fillSmoothCircle(cx - 1, cy, mr, fg);
    c.fillSmoothCircle(cx + max(3, (r * 40) / 100), cy - max(2, r / 4),
                       max(3, (r * 72) / 100), bg);
  } else if (id == MICON_LEDS) {
    const int fh = max(6, (r * 9) / 10);
    c.drawRoundRect(cx - r, cy - fh / 2, 2 * r + 1, fh, 2, fg);
    const int pr = max(2, r / 5);
    c.fillCircle(cx - (r * 55) / 100, cy, pr, fg);
    c.fillCircle(cx, cy, pr, fg);
    c.fillCircle(cx + (r * 55) / 100, cy, pr, fg);
  } else if (id == MICON_RPM) {
    const int ry = cy + max(1, r / 5);
    const int rIn = max(4, (r * 78) / 100);
    c.drawArc(cx, ry, r, rIn, 150, 360, fg);
    c.drawArc(cx, ry, r, rIn, 0, 30, fg);
    c.fillCircle(cx, ry, max(2, r / 5), fg);
    const int nx = cx + (r * 6) / 10;
    const int ny = ry - (r * 55) / 100;
    c.drawLine(cx, ry, nx, ny, fg);
    c.drawLine(cx + 1, ry, nx + 1, ny, fg);
  } else if (id == MICON_BOLT) {
    const int bh = max(5, (r * 85) / 100);
    c.fillTriangle(cx + 2, cy - bh, cx - max(3, r / 2), cy + 1, cx + 1, cy + 1,
                   fg);
    c.fillTriangle(cx - 1, cy - 1, cx + max(3, r / 2), cy - 1, cx - 2, cy + bh,
                   fg);
  } else if (id == MICON_DELTA) {
    c.drawFastVLine(cx, cy - r + 1, 2 * r - 1, fg);
    const int aw = max(3, (r * 6) / 10);
    const int ah = max(3, r / 2);
    c.fillTriangle(cx - r, cy, cx - r + aw, cy - ah, cx - r + aw, cy + ah, fg);
    c.fillTriangle(cx + r, cy, cx + r - aw, cy - ah, cx + r - aw, cy + ah, fg);
  } else if (id == MICON_GAUGE) {
    const int bw = max(2, (r * 38) / 100);
    const int b0y = cy + (r * 7) / 10;
    c.fillRect(cx - (r * 8) / 10, b0y - (r * 5) / 10, bw, (r * 5) / 10, fg);
    c.fillRect(cx - bw / 2, b0y - r, bw, r, fg);
    c.fillRect(cx + (r * 8) / 10 - bw, b0y - (r * 14) / 10, bw, (r * 14) / 10,
               fg);
  } else if (id == MICON_BLE) {
    const int h = max(5, r - 1);
    const int w = max(4, (r * 58) / 100);
    c.drawFastVLine(cx, cy - h, 2 * h + 1, fg);
    c.drawFastVLine(cx - 1, cy - h, 2 * h + 1, fg);
    c.drawLine(cx, cy - h, cx + w, cy - h / 2, fg);
    c.drawLine(cx + w, cy - h / 2, cx - w, cy + h / 2, fg);
    c.drawLine(cx - w, cy - h / 2, cx + w, cy + h / 2, fg);
    c.drawLine(cx + w, cy + h / 2, cx, cy + h, fg);
  } else if (id == MICON_PHONE) {
    const int pw = max(7, (r * 11) / 10);
    const int ph = max(10, (r * 18) / 10);
    c.fillRoundRect(cx - pw / 2, cy - ph / 2, pw, ph, 2, fg);
    c.fillRect(cx - pw / 2 + 2, cy - ph / 2 + 3, max(3, pw - 4), max(4, ph - 7),
               bg);
    c.fillCircle(cx, cy + ph / 2 - 2, 1, bg);
  } else if (id == MICON_CAM) {
    const int cw = max(10, (r * 16) / 10);
    const int ch = max(7, (r * 11) / 10);
    const int cy0 = cy - ch / 2 + 1;
    c.fillRoundRect(cx - cw / 2, cy0, cw, ch, 2, fg);
    c.fillRect(cx - cw / 5, cy0 - max(2, r / 4), max(4, (cw * 2) / 5),
               max(2, r / 4) + 1, fg);
    const int lr = max(2, (ch * 36) / 100);
    c.fillCircle(cx, cy + 1, lr, bg);
    c.drawCircle(cx, cy + 1, max(1, lr - 1), fg);
  } else if (id == MICON_GLOBE) {
    const int gr = max(5, (r * 86) / 100);
    c.drawCircle(cx, cy, gr, fg);
    c.drawFastHLine(cx - gr, cy, 2 * gr + 1, fg);
    c.drawFastVLine(cx, cy - gr, 2 * gr + 1, fg);
    c.drawEllipse(cx, cy, max(2, gr / 2), gr, fg);
  } else if (id == MICON_DRIVERS) {
    const int hr = max(3, (r * 42) / 100);
    c.fillSmoothCircle(cx, cy - r / 3, hr, fg);
    c.fillRect(cx - hr + 2, cy - r / 3 - 1, max(3, 2 * hr - 3), max(2, hr / 2),
               bg);
    const int sw = max(8, (r * 15) / 10);
    const int sh = max(4, (r * 6) / 10);
    c.fillRoundRect(cx - sw / 2, cy + r / 6, sw, sh, max(2, sh / 2), fg);
  } else if (id == MICON_TRACK) {
    const int tw = max(10, (r * 17) / 10);
    const int th = max(7, (r * 12) / 10);
    c.drawRoundRect(cx - tw / 2, cy - th / 2, tw, th, max(3, th / 2), fg);
    c.drawRoundRect(cx - tw / 2 + 1, cy - th / 2 + 1, tw - 2, th - 2,
                    max(2, th / 2 - 1), fg);
    c.fillRect(cx - 1, cy + th / 2 - 3, 3, 5, fg);
  } else if (id == MICON_CLOUD) {
    const int cyB = cy + r / 3;
    c.fillSmoothCircle(cx - r / 2, cyB - r / 5, max(3, (r * 42) / 100), fg);
    c.fillSmoothCircle(cx + r / 2, cyB - r / 6, max(3, (r * 38) / 100), fg);
    c.fillSmoothCircle(cx, cyB - (r * 45) / 100, max(4, (r * 52) / 100), fg);
    c.fillRect(cx - r / 2, cyB - r / 4, r + 1, r / 3 + 2, fg);
    c.fillTriangle(cx, cyB - (r * 55) / 100, cx - r / 3, cyB - r / 8,
                   cx + r / 3, cyB - r / 8, bg);
  } else if (id == MICON_USB) {
    const int h = max(5, r - 1);
    c.drawFastVLine(cx, cy - h + 2, 2 * h - 3, fg);
    c.fillTriangle(cx, cy - h, cx - max(2, r / 4), cy - h + max(3, r / 3),
                   cx + max(2, r / 4), cy - h + max(3, r / 3), fg);
    c.fillCircle(cx, cy + h - 1, max(2, r / 4), fg);
    const int bx = max(3, (r * 6) / 10);
    c.drawLine(cx, cy + r / 5, cx - bx, cy - r / 5, fg);
    c.fillRect(cx - bx - 1, cy - r / 5 - 2, 3, 3, fg);
    c.drawLine(cx, cy, cx + bx, cy - (r * 4) / 10, fg);
    c.fillCircle(cx + bx, cy - (r * 4) / 10, max(1, r / 6), fg);
  } else if (id == MICON_TOUCH) {
    c.drawCircle(cx, cy, max(4, (r * 75) / 100), fg);
    c.fillCircle(cx, cy, max(2, r / 4), fg);
    c.drawFastHLine(cx - r, cy, max(2, r / 3), fg);
    c.drawFastHLine(cx + r - max(2, r / 3), cy, max(2, r / 3) + 1, fg);
    c.drawFastVLine(cx, cy - r, max(2, r / 3), fg);
    c.drawFastVLine(cx, cy + r - max(2, r / 3), max(2, r / 3) + 1, fg);
  } else if (id == MICON_TRASH) {
    const int bw = max(7, (r * 11) / 10);
    const int bh = max(7, (r * 11) / 10);
    c.drawFastHLine(cx - bw / 2 - 2, cy - bh / 2 - 1, bw + 5, fg);
    c.fillRect(cx - max(2, bw / 4), cy - bh / 2 - 3, max(4, bw / 2), 2, fg);
    c.fillRoundRect(cx - bw / 2, cy - bh / 2 + 1, bw, bh, 2, fg);
    c.drawFastVLine(cx - max(2, bw / 4), cy - bh / 2 + 3, max(3, bh - 4), bg);
    c.drawFastVLine(cx + max(2, bw / 4), cy - bh / 2 + 3, max(3, bh - 4), bg);
  } else if (id == MICON_DRAG) {
    const int pr = max(2, r / 5);
    c.drawFastVLine(cx, cy - r + 1, 2 * r - 1, fg);
    c.fillCircle(cx, cy - (r * 55) / 100, pr, fg);
    c.fillCircle(cx, cy, pr, fg);
    c.fillCircle(cx, cy + (r * 55) / 100, pr, fg);
  } else if (id == MICON_WIFI) {
    const int wy = cy + (r * 55) / 100;
    c.fillCircle(cx, wy, max(2, r / 5), fg);
    const int w1Out = max(4, (r * 68) / 100);
    const int w1In = max(3, w1Out - max(1, r / 8));
    c.drawArc(cx, wy, w1Out, w1In, 225, 315, fg);
    c.drawArc(cx, wy, r + r / 5, max(r, r + r / 5 - 2), 222, 318, fg);
  }
}
static HudTouchRect s_satBadgeRect;
static portMUX_TYPE s_satRectMux = portMUX_INITIALIZER_UNLOCKED;
bool s_recordingLiveHitRects = true;

void setSatBadgeHitRect(int16_t x, int16_t y, int16_t w, int16_t h) {
  if (!s_recordingLiveHitRects)
    return;
  portENTER_CRITICAL(&s_satRectMux);
  s_satBadgeRect.x = x;
  s_satBadgeRect.y = y;
  s_satBadgeRect.w = w;
  s_satBadgeRect.h = h;
  s_satBadgeRect.valid = (w > 0 && h > 0);
  portEXIT_CRITICAL(&s_satRectMux);
}

void clearSatBadgeHitRect() {
  if (!s_recordingLiveHitRects)
    return;
  portENTER_CRITICAL(&s_satRectMux);
  s_satBadgeRect.valid = false;
  portEXIT_CRITICAL(&s_satRectMux);
}

bool isTouchOnSatBadge(int16_t tx, int16_t ty) {
  portENTER_CRITICAL(&s_satRectMux);
  const HudTouchRect r = s_satBadgeRect;
  portEXIT_CRITICAL(&s_satRectMux);
  if (!r.valid)
    return false;
  return (tx >= r.x - 14 && tx <= r.x + r.w + 14 && ty >= r.y - 16 &&
          ty <= r.y + r.h + 16);
}

int drawHudStatusBadges(int rightX, int y, const HUDState &st,
                        int minLeftX) {
  int rx = rightX;
  const uint32_t nowMs = millis();
  const bool ng = st.nightStageOn;

  auto canFitPill = [&](int w) -> bool {
    return (minLeftX <= 0) || ((rx - w) >= minLeftX);
  };

  // 1. Mini Battery / Charging Pill (rightmost corner)
  if (st.vbusPresent && !st.battPresent) {
    int w = max(44, hudTextWidth(FONT_UI_SUB, "USB") + 14);
    drawStatusPill(rx, y, "USB", COLOR_CYAN_BG, COLOR_CYAN, COLOR_CYAN, w, ng);
    rx -= (w + 4);
  } else if (st.thermalPaused) {
    char batTxt[16];
    snprintf(batTxt, sizeof(batTxt), "THM %u%%", st.battPct);
    int w = max(54, hudTextWidth(FONT_UI_SUB, batTxt) + 14);
    drawStatusPill(rx, y, batTxt, COLOR_RED_BG, COLOR_RED, COLOR_RED, w, ng);
    rx -= (w + 4);
  } else {
    const bool charging = (st.vbusPresent && st.isCharging);
    const bool usbFull =
        (st.vbusPresent && !st.isCharging && st.chgStatus == 3);
    uint16_t batBgRaw = COLOR_PANEL;
    uint16_t batBrdRaw = COLOR_CYAN;
    uint16_t batFgRaw = COLOR_WHITE;
    uint16_t barRaw = COLOR_EMERALD;
    if (charging || usbFull) {
      batBgRaw = COLOR_EMERALD_BG;
      batBrdRaw = COLOR_EMERALD;
      batFgRaw = COLOR_EMERALD;
      barRaw = COLOR_EMERALD;
    } else if (st.vbusPresent) {
      batBgRaw = COLOR_CYAN_BG;
      batBrdRaw = COLOR_CYAN;
      batFgRaw = COLOR_CYAN;
      barRaw = COLOR_CYAN;
    } else if (st.battPct <= 10) {
      batBgRaw = COLOR_RED_BG;
      batBrdRaw = COLOR_RED;
      batFgRaw = COLOR_RED;
      barRaw = COLOR_RED;
    } else if (st.battPct <= 20) {
      batBgRaw = COLOR_AMBER_BG;
      batBrdRaw = COLOR_AMBER;
      batFgRaw = COLOR_AMBER;
      barRaw = COLOR_AMBER;
    }

    char pctTxt[8];
    snprintf(pctTxt, sizeof(pctTxt), "%u%%", (unsigned)st.battPct);
    const int iconW = 22; // 20x10 body + 2x4 nub
    const int boltW = charging ? 9 : 0;
    const int txtW = hudTextWidth(FONT_UI_SUB, pctTxt);
    const int w = max(62, 6 + iconW + boltW + 4 + txtW + 6);
    const int x = rx - w;
    const uint16_t bg = hudCol(batBgRaw, ng);
    const uint16_t brd = hudCol(batBrdRaw, ng);
    const uint16_t fg = hudCol(batFgRaw, ng);
    const uint16_t barCol = hudCol(barRaw, ng);

    canvas.fillRoundRect(x, y, w, 22, 4, bg);
    canvas.drawRoundRect(x, y, w, 22, 4, brd);

    // 20x10 battery outline + 2x4 right terminal nub
    const int bx = x + 6;
    const int by = y + 6;
    canvas.drawRect(bx, by, 20, 10, brd);
    canvas.fillRect(bx + 20, by + 3, 2, 4, brd);

    int litBars = constrain(((int)st.battPct + 12) / 25, 0, 4);
    if (charging) {
      const int baseBars = constrain((int)st.battPct / 25, 0, 3);
      const int span = 5 - baseBars;
      litBars = baseBars + (int)((nowMs / 450UL) % (uint32_t)span);
    } else if (usbFull) {
      litBars = 4;
    }
    for (int s = 0; s < litBars && s < 4; s++) {
      canvas.fillRect(bx + 2 + s * 4, by + 2, 3, 6, barCol);
    }

    if (charging) {
      const int lx = bx + 24;
      const int ly = y + 6;
      const uint16_t boltCol = hudCol(COLOR_YELLOW, ng);
      canvas.fillTriangle(lx + 4, ly, lx, ly + 5, lx + 3, ly + 5, boltCol);
      canvas.fillTriangle(lx + 2, ly + 4, lx + 6, ly + 4, lx + 1, ly + 10,
                          boltCol);
    }

    hudDrawAaText(canvas, FONT_UI_SUB, pctTxt, x + 6 + iconW + boltW + 4,
                  y + (22 - FONT_UI_SUB.capHeight) / 2, fg, bg, 0);
    rx -= (w + 4);
  }

  // 2. Always-Visible Satellite Pill (locked/in-view) or pulsing "GNSS ERR"
  // Hold to open Satellites Debug Menu.
  {
    const bool gnssHwFail =
        (!st.ubloxOnline && st.gnssBootProbeDone && !st.demoSimOn);
    if (gnssHwFail) {
      const bool pulseHi = ((nowMs / 650UL) % 2UL) == 0;
      const uint16_t gpsBg = hudCol(pulseHi ? COLOR_RED : COLOR_RED_BG, ng);
      const uint16_t gpsBrd = hudCol(pulseHi ? COLOR_WHITE : COLOR_RED, ng);
      const uint16_t gpsFg = hudCol(pulseHi ? COLOR_WHITE : COLOR_RED, ng);
      const char *gpsTxt = "GNSS ERR";
      const int gpsTw = hudTextWidth(FONT_UI_SUB, gpsTxt);
      const int gw = 22 + gpsTw + 8;
      const int gx = rx - gw;
      canvas.fillRoundRect(gx, y, gw, 22, 4, gpsBg);
      canvas.drawRoundRect(gx, y, gw, 22, 4, gpsBrd);
      drawHwWarnTriangle(canvas, gx + 11, y + 11, 5, gpsFg, gpsBg);
      hudDrawAaText(canvas, FONT_UI_SUB, gpsTxt, gx + 21,
                    y + (22 - FONT_UI_SUB.capHeight) / 2, gpsFg, gpsBg, 0);
      setSatBadgeHitRect((int16_t)gx, (int16_t)y, (int16_t)gw, 22);
      rx -= (gw + 4);
    } else {
      const uint8_t satsLocked =
          st.demoSimOn
              ? (st.satsUsed > 0 ? st.satsUsed : (st.sats > 0 ? st.sats : 14))
              : st.satsUsed;
      const uint8_t satsInView =
          st.demoSimOn
              ? max<uint8_t>(satsLocked,
                             (st.satsTracked > 0 ? st.satsTracked : 18))
              : max<uint8_t>(st.satsTracked, st.satsUsed);
      char satTxt[16];
      if (!st.gpsFixOk && !st.demoSimOn && st.drActive) {
        snprintf(satTxt, sizeof(satTxt), "DR %u/%u", (unsigned)satsLocked,
                 (unsigned)satsInView);
      } else {
        snprintf(satTxt, sizeof(satTxt), "%u/%u", (unsigned)satsLocked,
                 (unsigned)satsInView);
      }
      uint16_t satBgRaw = COLOR_AMBER_BG;
      uint16_t satBrdRaw = COLOR_AMBER;
      uint16_t satFgRaw = COLOR_AMBER;
      if (st.gpsFixOk || st.demoSimOn) {
        if (satsLocked >= 8) {
          satBgRaw = COLOR_EMERALD_BG;
          satBrdRaw = COLOR_EMERALD;
          satFgRaw = COLOR_EMERALD_BRIGHT;
        } else if (satsLocked >= 4) {
          satBgRaw = COLOR_CYAN_BG;
          satBrdRaw = COLOR_CYAN;
          satFgRaw = COLOR_CYAN;
        }
      }
      const uint16_t gpsBg = hudCol(satBgRaw, ng);
      const uint16_t gpsBrd = hudCol(satBrdRaw, ng);
      const uint16_t gpsFg = hudCol(satFgRaw, ng);
      const int txtW = hudTextWidth(FONT_UI_SUB, satTxt);
      const int gw = max(54, 20 + txtW + 7);
      const int gx = rx - gw;
      canvas.fillRoundRect(gx, y, gw, 22, 4, gpsBg);
      canvas.drawRoundRect(gx, y, gw, 22, 4, gpsBrd);

      const int cx = gx + 10;
      const int cy = y + 11;
      canvas.drawCircle(cx, cy, 4, gpsFg);
      canvas.fillCircle(cx, cy, 1, gpsFg);
      if (!st.gpsFixOk && !st.demoSimOn && !st.drActive) {
        // Searching / no fix yet: crossed reticle
        canvas.drawLine(cx - 5, cy + 5, cx + 5, cy - 5, gpsFg);
        canvas.drawLine(cx - 4, cy + 5, cx + 6, cy - 5, gpsFg);
      } else {
        // Locked / DR: 4 cardinal satellite crosshair ticks
        canvas.drawFastHLine(cx - 6, cy, 2, gpsFg);
        canvas.drawFastHLine(cx + 5, cy, 2, gpsFg);
        canvas.drawFastVLine(cx, cy - 6, 2, gpsFg);
        canvas.drawFastVLine(cx, cy + 5, 2, gpsFg);
      }

      hudDrawAaText(canvas, FONT_UI_SUB, satTxt, gx + 19,
                    y + (22 - FONT_UI_SUB.capHeight) / 2, gpsFg, gpsBg, 0);
      setSatBadgeHitRect((int16_t)gx, (int16_t)y, (int16_t)gw, 22);
      rx -= (gw + 4);
    }
  }

  if (st.cam.recording) {
    bool blink = ((millis() / 350) % 2) == 0;
    const char *rTxt = blink ? "* REC" : "REC";
    int rw = max(50, hudTextWidth(FONT_UI_SUB, rTxt) + 14);
    if (canFitPill(rw)) {
      drawStatusPill(rx, y, rTxt, COLOR_RED, COLOR_WHITE, COLOR_WHITE, rw,
                     st.nightStageOn);
      rx -= (rw + 4);
    }
  } else if (st.cam.state == CAM_LINKED) {
    int cw = max(44, hudTextWidth(FONT_UI_SUB, "CAM") + 14);
    if (canFitPill(cw)) {
      drawStatusPill(rx, y, "CAM", COLOR_PANEL, COLOR_YELLOW, COLOR_YELLOW, cw,
                     st.nightStageOn);
      rx -= (cw + 4);
    }
  }
  if (st.phone.state == PHN_LINKED) {
    const char *pTxt =
        (st.phone.routeMode == PHONE_HFP_CALL) ? "PHN-H" : "PHN-D";
    int pw = max(50, hudTextWidth(FONT_UI_SUB, pTxt) + 14);
    if (canFitPill(pw)) {
      drawStatusPill(rx, y, pTxt, COLOR_PURPLE_BG, COLOR_PURPLE, COLOR_WHITE,
                     pw, st.nightStageOn);
      rx -= (pw + 4);
    }
  }
  if (st.evMode) {
    bool canSrc = (st.evTelemetrySource == EV_SRC_OBD_HV_CAN);
    const char *evTxt = canSrc ? "EV CAN" : "EV UNV";
    int ew = max(54, hudTextWidth(FONT_UI_SUB, evTxt) + 14);
    if (canFitPill(ew)) {
      drawStatusPill(rx, y, evTxt, canSrc ? COLOR_CYAN_BG : COLOR_EMERALD_BG,
                     canSrc ? COLOR_SKY : COLOR_EMERALD, COLOR_WHITE, ew,
                     st.nightStageOn);
      rx -= (ew + 4);
    }
  }
  if (st.tcActive && (((nowMs / 95UL) % 2UL) == 0)) {
    int tw = max(32, hudTextWidth(FONT_UI_SUB, "TC") + 12);
    if (canFitPill(tw)) {
      drawStatusPill(rx, y, "TC", COLOR_BLUE, COLOR_WHITE, COLOR_BG, tw,
                     st.nightStageOn);
      rx -= (tw + 4);
    }
  }
  if (st.escActive && (((nowMs / 115UL) % 2UL) == 0)) {
    int sw = max(38, hudTextWidth(FONT_UI_SUB, "ESC") + 12);
    if (canFitPill(sw)) {
      drawStatusPill(rx, y, "ESC", COLOR_YELLOW, COLOR_WHITE, COLOR_BG, sw,
                     st.nightStageOn);
      rx -= (sw + 4);
    }
  }
  if (st.absActive) {
    bool even = ((nowMs / 85UL) % 2UL) == 0;
    int aw = max(38, hudTextWidth(FONT_UI_SUB, "ABS") + 12);
    if (canFitPill(aw)) {
      drawStatusPill(rx, y, "ABS", even ? COLOR_RED : COLOR_WHITE, COLOR_WHITE,
                     even ? COLOR_WHITE : COLOR_BG, aw, st.nightStageOn);
      rx -= (aw + 4);
    }
  }
  if (!HUD_TESTING_DISABLE_ERRORS && st.storageFullWarn) {
    int fw = max(44, hudTextWidth(FONT_UI_SUB, "FULL") + 12);
    if (canFitPill(fw)) {
      drawStatusPill(rx, y, "FULL", COLOR_RED_BG, COLOR_RED, COLOR_RED, fw, ng);
      rx -= (fw + 4);
    }
  }
  return rx;
}

[[maybe_unused]] static int drawHdopPill(int rightX, int y,
                                         const HUDState &st) {
  const bool ng = st.nightStageOn;
  char hTxt[16];
  if (st.hdop > 0.05f && st.hdop < 9.9f) {
    snprintf(hTxt, sizeof(hTxt), "HDOP %.1f", (double)st.hdop);
  } else {
    snprintf(hTxt, sizeof(hTxt), "HDOP --");
  }
  uint16_t bg = COLOR_RED_BG, brd = COLOR_RED, fg = COLOR_RED;
  if (st.gpsFixOk || st.demoSimOn) {
    const uint8_t tier = hud_pure::GnssJitterTracker::hdopQualityTier(st.hdop);
    if (tier == 0) {
      bg = COLOR_EMERALD_BG;
      brd = COLOR_EMERALD;
      fg = COLOR_EMERALD_BRIGHT;
    } else if (tier == 1) {
      bg = COLOR_CYAN_BG;
      brd = COLOR_CYAN;
      fg = COLOR_CYAN;
    } else if (tier == 2) {
      bg = COLOR_AMBER_BG;
      brd = COLOR_AMBER;
      fg = COLOR_AMBER;
    }
  }
  const int w = max(62, hudTextWidth(FONT_UI_SUB, hTxt) + 12);
  drawStatusPill(rightX, y, hTxt, bg, brd, fg, w, ng);
  return rightX - (w + 4);
}

void drawFrictionCircle(const HUDState &st) {
  const int cx = 173, cy = 236;
  const bool ng = st.nightStageOn;

  const float gMax = constrain(st.gMeterRangeG, 1.0f, 3.0f);
  const float pxPerG = 138.0f / gMax;
  char gLbl1[10], gLbl2[10], gLbl3[12];
  snprintf(gLbl1, sizeof(gLbl1), "%.1f", (double)(gMax / 3.0f));
  snprintf(gLbl2, sizeof(gLbl2), "%.1f", (double)((2.0f * gMax) / 3.0f));
  snprintf(gLbl3, sizeof(gLbl3), "%.1fG", (double)gMax);

  static LGFX_Sprite s_gCircleBg;
  static bool s_gCircleInit = false;
  static bool s_gCircleReady = false;
  static int8_t s_gCircleTheme = -1;
  static float s_gCircleRange = -1.0f;
  if (!s_gCircleInit) {
    s_gCircleInit = true;
    s_gCircleBg.setPsram(true);
    s_gCircleBg.setColorDepth(16);
    s_gCircleReady = (s_gCircleBg.createSprite(288, 288) != nullptr &&
                      s_gCircleBg.getBuffer() != nullptr);
  }
  const int8_t curTheme = ng ? 1 : 0;
  if (s_gCircleReady) {
    if (s_gCircleTheme != curTheme || fabsf(s_gCircleRange - gMax) > 0.01f) {
      s_gCircleTheme = curTheme;
      s_gCircleRange = gMax;
      const int sc = 144;
      s_gCircleBg.fillScreen(COLOR_BG);
      s_gCircleBg.fillSmoothCircle(sc, sc, 138, hudCol(COLOR_PANEL, ng));
      s_gCircleBg.drawCircle(sc, sc, 138, hudCol(COLOR_BORDER, ng));
      s_gCircleBg.drawCircle(sc, sc, 92, hudCol(COLOR_BORDER, ng));
      s_gCircleBg.drawCircle(sc, sc, 46, hudCol(COLOR_BORDER, ng));
      s_gCircleBg.drawFastHLine(sc - 142, sc, 284, hudCol(COLOR_BORDER, ng));
      s_gCircleBg.drawFastVLine(sc, sc - 142, 284, hudCol(COLOR_BORDER, ng));
      hudDrawAaText(s_gCircleBg, FONT_UI_SUB, gLbl1, sc + 4, sc - 42,
                    hudCol(COLOR_MUTED, ng), COLOR_PANEL, 0);
      hudDrawAaText(s_gCircleBg, FONT_UI_SUB, gLbl2, sc + 4, sc - 88,
                    hudCol(COLOR_MUTED, ng), COLOR_PANEL, 0);
      hudDrawAaText(s_gCircleBg, FONT_UI_SUB, gLbl3, sc + 4, sc - 134,
                    hudCol(COLOR_MUTED, ng), COLOR_PANEL, 0);
    }
    s_gCircleBg.pushSprite(&canvas, cx - 144, cy - 144);
  } else {
    canvas.fillSmoothCircle(cx, cy, 138, hudCol(COLOR_PANEL, ng));
    canvas.drawCircle(cx, cy, 138, hudCol(COLOR_BORDER, ng));
    canvas.drawCircle(cx, cy, 92, hudCol(COLOR_BORDER, ng));
    canvas.drawCircle(cx, cy, 46, hudCol(COLOR_BORDER, ng));
    canvas.drawFastHLine(cx - 142, cy, 284, hudCol(COLOR_BORDER, ng));
    canvas.drawFastVLine(cx, cy - 142, 284, hudCol(COLOR_BORDER, ng));

    hudDrawAaText(canvas, FONT_UI_SUB, gLbl1, cx + 4, cy - 42,
                  hudCol(COLOR_MUTED, ng), COLOR_PANEL, 0);
    hudDrawAaText(canvas, FONT_UI_SUB, gLbl2, cx + 4, cy - 88,
                  hudCol(COLOR_MUTED, ng), COLOR_PANEL, 0);
    hudDrawAaText(canvas, FONT_UI_SUB, gLbl3, cx + 4, cy - 134,
                  hudCol(COLOR_MUTED, ng), COLOR_PANEL, 0);
  }

  for (int i = 6; i >= 0; i--) {
    const float dispTrailLat = hud_pure::inertialLatG(st.trailLat[i]);
    int tx = cx + (int)(constrain(dispTrailLat, -gMax, gMax) * pxPerG);
    int ty = cy - (int)(constrain(st.trailLong[i], -gMax, gMax) * pxPerG);
    uint8_t tr, tg, tb;
    getCombinedGToneRgbEx(st.trailLong[i], st.trailLat[i], st.evMode,
                          st.evRegenKw, (float)st.evMaxRegenKw, st.evFricG, tr,
                          tg, tb);
    canvas.fillSmoothCircle(tx, ty, 3 + (6 - i),
                            hudCol(rgb888To565(tr, tg, tb), ng));
  }

  if (st.peakG > 0.08f) {
    const float dispPeakLat = hud_pure::inertialLatG(st.peakLatG);
    int px = cx + (int)(constrain(dispPeakLat, -gMax, gMax) * pxPerG);
    int py = cy - (int)(constrain(st.peakLongG, -gMax, gMax) * pxPerG);
    canvas.drawCircle(px, py, 7, hudCol(COLOR_AMBER, ng));
    canvas.fillSmoothCircle(px, py, 2, hudCol(COLOR_AMBER, ng));
  }

  uint8_t lr, lg, lb;
  getCombinedGToneRgbEx(st.longG, st.latG, st.evMode, st.evRegenKw,
                        (float)st.evMaxRegenKw, st.evFricG, lr, lg, lb);
  uint16_t liveCol = hudCol(rgb888To565(lr, lg, lb), ng);
  const float dispLiveLat = hud_pure::inertialLatG(st.latG);
  int lx = cx + (int)(constrain(dispLiveLat, -gMax, gMax) * pxPerG);
  int ly = cy - (int)(constrain(st.longG, -gMax, gMax) * pxPerG);
  canvas.fillSmoothCircle(lx, ly, 10, liveCol);
  canvas.drawCircle(lx, ly, 11, hudCol(COLOR_WHITE, ng));
}

void drawHudStatusStrip(const HUDState &hs, int y, int h,
                               uint16_t bgCol) {
  const bool ng = hs.nightStageOn;
  uint8_t usedPct = 0;
  uint32_t freeKb = 0, totKb = 0;
  bool fsValid = false;
  hudGetCachedFsUsage(usedPct, freeKb, totKb, fsValid);
  const uint8_t freePct = (usedPct <= 100U) ? (uint8_t)(100U - usedPct) : 0U;

  char stripBuf[56];
  if (fsValid) {
    snprintf(stripBuf, sizeof(stripBuf), "FS %u%% | BAT %u%% | %s",
             (unsigned)usedPct, (unsigned)hs.battPct, BUILD_TAG);
  } else {
    snprintf(stripBuf, sizeof(stripBuf), "FS --%% | BAT %u%% | %s",
             (unsigned)hs.battPct, BUILD_TAG);
  }
  uint16_t txtCol = hudCol(PAL_MUTED, ng);
  if (fsValid && (freePct < 5U || freeKb < 128UL)) {
    txtCol = hudCol(COLOR_RED, ng);
  } else if (fsValid && (freePct < 20U || freeKb < 512UL)) {
    txtCol = hudCol(COLOR_AMBER, ng);
  }
  canvas.fillRect(0, y, SCREEN_WIDTH, h, bgCol);
  const HudAaFont &sf = hudPickFitFont(FONT_UI_SM, stripBuf, SCREEN_WIDTH - 20);
  hudDrawAaText(canvas, sf, stripBuf, SCREEN_WIDTH / 2,
                y + max(0, (h - (int)sf.capHeight) / 2), txtCol, bgCol, 1);
}

HudDisplayNote resolveActiveHudNote(const StageDef &st,
                                           const HUDState &hs) {
  HudDisplayNote out = {};
  RecceNote rn = {};
  RecceNote nxt = {};
  bool hasNext = false;
  if (st.type == TYPE_RALLY && RecceEngine::instance().copyNotePair(
                                   hs.activePacenoteIdx, rn, hasNext, nxt)) {
    auto fmtRecceGrade = [](const RecceNote &note, char *dst, size_t dstSz) {
      const bool isSqr = (strstr(note.mods, "SQUARE") != nullptr);
      if (strcmp(note.dir, "HP_L") == 0)
        strncpy(dst, "HP L", dstSz - 1);
      else if (strcmp(note.dir, "HP_R") == 0)
        strncpy(dst, "HP R", dstSz - 1);
      else if (strcmp(note.dir, "CHICANE") == 0)
        strncpy(dst, "CHIC", dstSz - 1);
      else if (strcmp(note.dir, "FEAT") == 0)
        strncpy(dst, "NOTE", dstSz - 1);
      else if (isSqr && strcmp(note.dir, "L") == 0)
        strncpy(dst, "SQR L", dstSz - 1);
      else if (isSqr && strcmp(note.dir, "R") == 0)
        strncpy(dst, "SQR R", dstSz - 1);
      else
        snprintf(dst, dstSz, "%u%s", note.grade, note.dir);
      dst[dstSz - 1] = '\0';
    };
    fmtRecceGrade(rn, out.grade, sizeof(out.grade));
    const bool rnIsSqr = (strstr(rn.mods, "SQUARE") != nullptr);
    const char *arrowDir =
        (strcmp(rn.dir, "FEAT") == 0)
            ? "CREST"
            : ((rnIsSqr && strcmp(rn.dir, "L") == 0)
                   ? "SQR_L"
                   : ((rnIsSqr && strcmp(rn.dir, "R") == 0) ? "SQR_R"
                                                            : rn.dir));
    strncpy(out.dir, arrowDir, sizeof(out.dir) - 1);
    strncpy(out.sev, rn.sev[0] ? rn.sev : "AMBER", sizeof(out.sev) - 1);
    strncpy(out.mod, rn.mods[0] ? rn.mods : out.dir, sizeof(out.mod) - 1);
    for (size_t k = 0; out.mod[k]; k++) {
      if (out.mod[k] == '|')
        out.mod[k] = ' ';
    }
    out.hasRecceNotes = true;
    if (hasNext) {
      char nxtGrade[12] = "";
      fmtRecceGrade(nxt, nxtGrade, sizeof(nxtGrade));
      const char *lnk = hudRecceLinkToken(rn.mods);
      if (lnk && nxt.mods[0]) {
        snprintf(out.nextText, sizeof(out.nextText), "%s %.9s %.18s", lnk,
                 nxtGrade, nxt.mods);
      } else if (lnk) {
        snprintf(out.nextText, sizeof(out.nextText), "%s %.28s", lnk, nxtGrade);
      } else if (nxt.mods[0]) {
        snprintf(out.nextText, sizeof(out.nextText), "%.11s %.23s", nxtGrade,
                 nxt.mods);
      } else {
        snprintf(out.nextText, sizeof(out.nextText), "%.35s", nxtGrade);
      }
      for (size_t k = 0; out.nextText[k]; k++) {
        if (out.nextText[k] == '|')
          out.nextText[k] = ' ';
      }
    } else {
      strncpy(out.nextText, "FINISH", sizeof(out.nextText) - 1);
      out.nextText[sizeof(out.nextText) - 1] = '\0';
    }
    out.isUrgent = (strcmp(rn.sev, "RED") == 0 || strcmp(rn.dir, "HP_L") == 0 ||
                    strcmp(rn.dir, "HP_R") == 0 ||
                    hudRecceHasModToken(rn.mods, "CAUTION") ||
                    hudRecceHasModToken(rn.mods, "DANGER") ||
                    hudRecceHasModToken(rn.mods, "SQUARE") ||
                    hudRecceHasModToken(rn.mods, "BRAKE"));
    uint32_t nextD = hasNext ? nxt.distM : (uint32_t)(st.lengthKm * 1000.0f);
    if (hs.runState == STATE_RUNNING) {
      out.distToNext = max(0.0f, (float)rn.distM - hs.distMeters);
    } else {
      out.distToNext =
          (float)max((int32_t)0, (int32_t)nextD - (int32_t)rn.distM);
    }
    return out;
  }
  if (st.id == 0 && !hs.demoSimOn) {
    const UiLang lang = hs.uiLang;
    strncpy(out.grade, hudTr(STR_FREE, lang), sizeof(out.grade) - 1);
    out.grade[sizeof(out.grade) - 1] = '\0';
    strncpy(out.dir, "CREST", sizeof(out.dir) - 1);
    strncpy(out.sev, "GREEN", sizeof(out.sev) - 1);
    const bool hasSt = hs.customGateValid[0];
    const bool hasFn = hs.customFinValid[0];
    if (hasSt && (hs.gpsFixOk || hs.demoSimOn) && hs.runState == STATE_IDLE) {
      float dSt = hudGpsDistMeters(hs.gpsLat, hs.gpsLon, hs.customLat[0],
                                   hs.customLon[0]);
      if (dSt <= 25.0f) {
        snprintf(out.mod, sizeof(out.mod), "%s",
                 hudTr(STR_AT_STARTLINE_READY, lang));
      } else {
        snprintf(out.mod, sizeof(out.mod), "%s (%.0fm)",
                 hudTr(STR_GO_TO_START, lang), dSt);
      }
      out.distToNext = dSt;
    } else if (hs.runState == STATE_RUNNING && hs.freeGateSeparated && hasFn &&
               (hs.gpsFixOk || hs.demoSimOn)) {
      float dFn = hudGpsDistMeters(hs.gpsLat, hs.gpsLon, hs.customFinLat[0],
                                   hs.customFinLon[0]);
      snprintf(out.mod, sizeof(out.mod), "%s", hudTr(STR_TO_FINISH_FLAG, lang));
      out.distToNext = dFn;
    } else if (hasSt && !hs.freeGateSeparated) {
      snprintf(out.mod, sizeof(out.mod), "%s", hudTr(STR_FREE_SF_LOOP, lang));
      out.distToNext = 0.0f;
    } else {
      snprintf(
          out.mod, sizeof(out.mod), "%s",
          hudTr(hs.freeGateSeparated ? STR_FREE_RALLY_FLAGS : STR_FREE_RALLY,
                lang));
      out.distToNext = 0.0f;
    }
    return out;
  }
  uint8_t safeIdx =
      (uint8_t)constrain((int)hs.activePacenoteIdx, 0, PACENOTE_COUNT - 1);
  const Pacenote &pn = PACENOTES[safeIdx];
  strncpy(out.grade, pn.grade, sizeof(out.grade) - 1);
  strncpy(out.dir, pn.dir, sizeof(out.dir) - 1);
  strncpy(out.sev, pn.sev, sizeof(out.sev) - 1);
  strncpy(out.mod, pn.mod, sizeof(out.mod) - 1);
  out.distToNext = pn.distToNext;
  return out;
}

static void resolveHoldPreview(const HUDState &hs, const char *&outTitle,
                               uint16_t &outAccent) {
  outTitle = nullptr;
  outAccent = COLOR_CYAN;
  const UiLang lang = hs.uiLang;
  if (hs.activeHoldBtn < 0 || hs.activeHoldBtn > 3)
    return;
  if (hs.activeHoldBtn == 3) {
    outTitle =
        (lang == LANG_ES) ? "DEBUG SATELITES GNSS" : "GNSS SATELLITES DEBUG";
    outAccent = COLOR_CYAN;
    return;
  }
  if (hs.ignSleepActive) {
    outTitle = hudTr(STR_HOLD_CANCEL_SLEEP, lang);
    outAccent = COLOR_CYAN;
    return;
  }
  if (!hs.faultBannerDismissed) {
    outTitle = hudTr(STR_HOLD_DISMISS_RST, lang);
    outAccent = COLOR_CYAN;
    return;
  }
  if (hs.recce.active) {
    if (hs.activeHoldBtn == 0) {
      outTitle = hudTr(STR_HOLD_RECCE_TAB, lang);
      outAccent = COLOR_CYAN;
    } else if (hs.activeHoldBtn == 1) {
      outTitle =
          hudTr(hs.recce.activeTab == RECCE_TAB_TOOLS ? STR_HOLD_APPLY_SET
                                                      : STR_HOLD_RECCE_UNDO,
                lang);
      outAccent = COLOR_AMBER;
    } else {
      outTitle = hudTr(STR_HOLD_EXIT_RECCE, lang);
      outAccent = COLOR_RED;
    }
    return;
  }
  if (hs.pitOverlayOpen) {
    if (hs.activeHoldBtn == 0) {
      outTitle = hudTr(STR_HOLD_PREV_ITEM, lang);
      outAccent = COLOR_EMERALD;
    } else if (hs.activeHoldBtn == 1) {
      outTitle = hudTr(STR_HOLD_APPLY_SET, lang);
      outAccent = COLOR_AMBER;
    } else {
      outTitle = hudTr(STR_HOLD_EXIT_OVERLAY, lang);
      outAccent = COLOR_CYAN;
    }
    return;
  }
  if (hs.bleOverlayOpen) {
    if (hs.activeHoldBtn == 0) {
      outTitle = hudTr(STR_HOLD_PREV_ITEM, lang);
      outAccent = COLOR_CYAN;
    } else if (hs.activeHoldBtn == 1) {
      outTitle = hudTr(STR_HOLD_BLE_SCAN, lang);
      outAccent = COLOR_EMERALD;
    } else {
      outTitle = hudTr(STR_HOLD_DEEP_SLEEP, lang);
      outAccent = COLOR_RED;
    }
    return;
  }
  if (hs.timeslipOpen) {
    outTitle = hudTr(STR_HOLD_EXIT_TIMESLIP, lang);
    outAccent = COLOR_RED;
    return;
  }
  if (hs.menuOpen) {
    if (hs.activeHoldBtn == 0) {
      outTitle = hudTr(STR_HOLD_PREV_ITEM, lang);
      outAccent = COLOR_EMERALD;
    } else if (hs.activeHoldBtn == 1) {
      if (hs.menuTab == TAB_STAGES && hs.menuFocusIdx < STAGE_COUNT) {
        outTitle = hudTr(STR_HOLD_LOAD_STAGE, lang);
        outAccent = COLOR_AMBER;
      } else if (hs.menuTab == TAB_SYSTEM && hs.menuFocusIdx == SYS_IDX_SLEEP) {
        outTitle = hudTr(STR_HOLD_POWER_OFF, lang);
        outAccent = COLOR_RED;
      } else if (hs.menuTab == TAB_HUD && hs.menuFocusIdx == HUD_IDX_VOLUME) {
        outTitle = hudTr(STR_HOLD_CYCLE_VOL, lang);
        outAccent = COLOR_CYAN;
      } else if (hs.menuTab == TAB_STAGES || hs.menuTab == TAB_VEHICLE ||
                 hs.menuTab == TAB_HUD) {
        outTitle = hudTr(STR_HOLD_APPLY_SET, lang);
        outAccent = COLOR_AMBER;
      } else {
        outTitle = hudTr(STR_HOLD_RUN_DBG, lang);
        outAccent = COLOR_AMBER;
      }
    } else {
      outTitle = hudTr(STR_HOLD_CLOSE_MENU, lang);
      outAccent = COLOR_CYAN;
    }
    return;
  }
  const StageDef st = hudResolveStage(hs);
  if (hs.activeHoldBtn == 0) {
    if (st.type != TYPE_RALLY || isHillClimbActive(hs, st)) {
      outTitle = hudTr(STR_HOLD_RECCE_NA, lang);
      outAccent = COLOR_AMBER;
    } else {
      outTitle = hudTr(STR_HOLD_OPEN_RECCE, lang);
      outAccent = COLOR_EMERALD;
    }
  } else if (hs.activeHoldBtn == 1) {
    if (st.type == TYPE_DASH) {
      outTitle = hudTr(STR_HOLD_DASH_NO_CD, lang);
      outAccent = COLOR_SKY;
    } else if (hs.runState == STATE_RUNNING) {
      outTitle = hudTr(STR_HOLD_STOP_RUN, lang);
      outAccent = COLOR_RED;
    } else if (st.type == TYPE_DRAG) {
      outTitle = hudTr(hs.drag.treeType == TREE_PRO ? STR_HOLD_ARM_PRO
                                                    : STR_HOLD_ARM_SPT,
                       lang);
      outAccent = COLOR_AMBER;
    } else if (st.type == TYPE_TRACK) {
      outTitle = hudTr(STR_HOLD_ARM_F1, lang);
      outAccent = COLOR_AMBER;
    } else {
      outTitle = hudTr(STR_HOLD_ARM_WRC, lang);
      outAccent = COLOR_AMBER;
    }
  } else {
    outTitle = hudTr(STR_HOLD_DEEP_SLEEP, lang);
    outAccent = COLOR_RED;
  }
}

void drawHoldPreviewOverlay(const HUDState &hs) {
  if (hs.activeHoldBtn < 0 || hs.activeHoldBtn > 3)
    return;
  const char *title = nullptr;
  uint16_t accent = COLOR_CYAN;
  resolveHoldPreview(hs, title, accent);
  if (!title || !title[0])
    return;

  const bool ng = hs.nightStageOn;
  const uint16_t brdCol = hudCol(accent, ng);
  const int boxX = 48;
  const int boxW = SCREEN_WIDTH - 96;
  const int boxH = 56;
  const int boxY = SCREEN_HEIGHT - 18 - boxH;

  canvas.fillRoundRect(boxX, boxY, boxW, boxH, 9, hudCol(COLOR_PANEL, ng));
  canvas.drawRoundRect(boxX, boxY, boxW, boxH, 9, brdCol);
  canvas.drawRoundRect(boxX + 1, boxY + 1, boxW - 2, boxH - 2, 8, brdCol);

  const HudAaFont &hFont = (strlen(title) <= 22) ? FONT_UI_MD : FONT_UI_SM;
  hudDrawAaText(canvas, hFont, title, SCREEN_WIDTH / 2, boxY + 13,
                hudCol(COLOR_WHITE, ng), hudCol(COLOR_PANEL, ng), 1);

  const int barX = boxX + 14;
  const int barY = boxY + boxH - 10;
  const int barW = boxW - 28;
  const int barH = 4;
  canvas.fillRoundRect(barX, barY, barW, barH, 2, hudCol(COLOR_DARK_GRAY, ng));
  const float pct = (hs.activeHoldTargetMs > 0)
                        ? constrain((float)hs.activeHoldElapsedMs /
                                        (float)hs.activeHoldTargetMs,
                                    0.0f, 1.0f)
                        : 0.0f;
  const int fillW = (int)roundf((float)barW * pct);
  if (fillW >= 3) {
    canvas.fillRoundRect(barX, barY, fillW, barH, 2, brdCol);
  }
}

void drawLedTestOverlay(const HUDState &hs) {
  if (hs.ledTestTimerSec <= 0.0f)
    return;
  const bool isEs = (hs.uiLang == LANG_ES);
  const HudLedTestInfo info = hudGetLedTestInfo(hs.ledTestTimerSec, isEs);
  const bool ng = hs.nightStageOn;
  const uint16_t bgCol = hudCol(COLOR_PANEL, ng);
  const uint16_t brdCol = hudCol(info.color, ng);

  const int boxX = 32;
  const int boxW = SCREEN_WIDTH - 64;
  const int boxH = 148;
  const int boxY = (SCREEN_HEIGHT - boxH) / 2;

  canvas.fillRoundRect(boxX, boxY, boxW, boxH, 12, bgCol);
  canvas.drawRoundRect(boxX, boxY, boxW, boxH, 12, brdCol);
  canvas.drawRoundRect(boxX + 1, boxY + 1, boxW - 2, boxH - 2, 11, brdCol);

  char hdr[32];
  snprintf(hdr, sizeof(hdr),
           isEs ? "TEST LEDS  %d / 12" : "LED DEBUG TEST  %d / 12",
           info.stage + 1);
  hudDrawAaText(canvas, FONT_UI_SM, hdr, SCREEN_WIDTH / 2, boxY + 18,
                hudCol(COLOR_CYAN, ng), bgCol, 1);

  hudDrawAaText(canvas, FONT_UI_MD, info.title, SCREEN_WIDTH / 2, boxY + 52,
                brdCol, bgCol, 1);

  hudDrawAaText(canvas, FONT_UI_SM, info.desc, SCREEN_WIDTH / 2, boxY + 90,
                hudCol(COLOR_WHITE, ng), bgCol, 1);

  const int barX = boxX + 20;
  const int barY = boxY + boxH - 20;
  const int barW = boxW - 40;
  const int barH = 6;
  canvas.fillRoundRect(barX, barY, barW, barH, 3, hudCol(COLOR_DARK_GRAY, ng));
  const int fillW =
      (int)roundf((float)barW * constrain(info.totalPct, 0.0f, 1.0f));
  if (fillW >= 3) {
    canvas.fillRoundRect(barX, barY, fillW, barH, 3, brdCol);
  }
}

void renderView4CarVitals(const HUDState &hs,
                                 const VehicleSensorAlert *alerts,
                                 uint8_t alertCount) {
  const bool ng = hs.nightStageOn;
  const bool imp = hs.unitsImperial;
  const char *tu = tempUnitStr(imp);
  const bool simOrPreset = hs.demoSimOn || (hs.vehSimPreset != VEH_SIM_NORM);
  const bool obdLive = isObdActiveState(hs) || simOrPreset;

  const UiLang lang = hs.uiLang;
  const bool isEs = (lang == LANG_ES);
  canvas.fillScreen(COLOR_BG);

  // Header Bar (y=0..44) matching HTML #dView-4
  canvas.fillRect(0, 0, SCREEN_WIDTH, 44, hudCol(COLOR_PANEL, ng));
  canvas.drawFastHLine(0, 44, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));
  const char *v4Hdr =
      hudTr(hs.evMode ? STR_EV_POWERTRAIN_HDR : STR_CAR_SENSORS_HDR, lang);

  int hdrRx = 588;
  hdrRx = drawHudStatusBadges(hdrRx, 11, hs, 240);
  const int v4StatusLeft = hdrRx - 118;

  if (alertCount > 0) {
    const VehicleSensorAlert &top = alerts[0];
    uint16_t hBg = (top.level == ALERT_CRIT)
                       ? COLOR_RED
                       : ((top.level == ALERT_WARN) ? COLOR_AMBER : COLOR_CYAN);
    uint16_t hFg = (top.level == ALERT_CRIT) ? COLOR_WHITE : COLOR_BG;
    char hTxt[32];
    if (alertCount > 1)
      snprintf(hTxt, sizeof(hTxt), "! %s +%u", top.shortTxt,
               (unsigned)(alertCount - 1));
    else
      snprintf(hTxt, sizeof(hTxt), "! %s", top.shortTxt);
    drawStatusPill(hdrRx, 11, hTxt, hBg, COLOR_WHITE, hFg, 118, ng);
  } else if (obdLive) {
    drawStatusPill(hdrRx, 11, hudTr(STR_NOMINAL_OK, lang), COLOR_EMERALD_BG,
                   COLOR_EMERALD, COLOR_EMERALD, 118, ng);
  } else {
    drawStatusPill(
        hdrRx, 11,
        hudTr(HUD_TESTING_DISABLE_ERRORS ? STR_BENCH_READY : STR_NO_ECU_LINK,
              lang),
        HUD_TESTING_DISABLE_ERRORS ? COLOR_EMERALD_BG : COLOR_PANEL,
        HUD_TESTING_DISABLE_ERRORS ? COLOR_EMERALD : COLOR_BORDER,
        HUD_TESTING_DISABLE_ERRORS ? COLOR_EMERALD : COLOR_GRAY, 118, ng);
  }

  {
    const int v4HdrMaxW = max(60, v4StatusLeft - 22);
    static const HudAaFont *const v4Fonts[] = {&FONT_UI_LG, &FONT_UI_MD,
                                               &FONT_UI_SUB};
    const HudAaFont &v4f = hudPickFitFont(v4Hdr, v4HdrMaxW, v4Fonts, 3);
    canvas.setClipRect(12, 4, v4HdrMaxW + 4, 36);
    hudDrawAaText(canvas, v4f, v4Hdr, 14, 22 - v4f.capHeight / 2,
                  hudCol(hs.evMode ? COLOR_SKY : COLOR_CYAN, ng),
                  hudCol(COLOR_PANEL, ng), 0);
    canvas.clearClipRect();
  }

  char buf[64], valBuf[28];

  // Helper lambda to draw sleek HTML-style bordered card
  auto drawV4Card = [&](int x, int y, int w, int h, const char *lbl,
                        uint16_t lblCol, const char *tag, uint16_t tagBg,
                        uint16_t tagBrd, uint16_t tagFg) {
    uint16_t bg = hudCol(COLOR_PANEL, ng);
    canvas.fillRoundRect(x, y, w, h, 8, bg);
    canvas.drawRoundRect(x, y, w, h, 8, hudCol(COLOR_BORDER, ng));
    hudDrawAaText(canvas, FONT_UI_SUB, lbl, x + 12, y + 10, hudCol(lblCol, ng),
                  bg, 0);
    if (tag && tag[0]) {
      drawStatusPill(x + w - 10, y + 7, tag, tagBg, tagBrd, tagFg, 56, ng);
    }
  };

  const uint16_t cardBg = hudCol(COLOR_PANEL, ng);
  const int cardW = 285, cardH = 152;
  const int col1X = 10, col2X = 305;
  const int row1Y = 52, row2Y = 212;

  static const HudAaFont *const v4BigFonts[] = {&FONT_NUM_MD, &FONT_NUM_SM};
  auto drawV4Big = [&](int x, int y, const char *txt, uint16_t col) {
    const HudAaFont &bf = hudPickFitFont(txt, cardW - 24, v4BigFonts, 2);
    hudDrawAaText(canvas, bf, txt, x + 12, y + 32 + (58 - bf.capHeight) / 2,
                  hudCol(col, ng), cardBg, 0);
  };

  // ------------------------------------------------------------------------
  // CARD TL: EV POWERTRAIN / ENGINE VITALS
  // ------------------------------------------------------------------------
  drawV4Card(col1X, row1Y, cardW, cardH,
             hudTr(hs.evMode ? STR_EV_POWERTRAIN : STR_ENGINE_VITALS, lang),
             hs.evMode ? COLOR_SKY : COLOR_CYAN,
             hs.evMode ? ((hs.evTelemetrySource == EV_SRC_OBD_HV_CAN && obdLive)
                              ? "HV CAN"
                              : "UNIV")
                       : hudTr(obdLive ? STR_LIVE : STR_WAIT, lang),
             COLOR_PANEL_ALT, COLOR_BORDER, COLOR_GRAY);

  auto drawKvRow = [&](int x, int y, const char *k, const char *v,
                       uint16_t vCol) {
    const HudAaFont &kf =
        (hudTextWidth(FONT_UI_SUB, k) <= 122) ? FONT_UI_SUB : FONT_UI_SM;
    hudDrawAaText(canvas, kf, k, x + 12, y, hudCol(COLOR_GRAY, ng), cardBg, 0);
    int kEndX = x + 12 + hudTextWidth(kf, k) + 8;
    int maxVW = (x + cardW - 12) - kEndX;
    static const HudAaFont *const vFonts[] = {&FONT_UI_MD, &FONT_UI_SUB,
                                              &FONT_UI_SM};
    const HudAaFont &vf = hudPickFitFont(v, max(40, maxVW), vFonts, 3);
    canvas.setClipRect(kEndX, y - 4, max(1, (x + cardW - 10) - kEndX), 26);
    hudDrawAaText(canvas, vf, v, x + cardW - 12, y - 2, hudCol(vCol, ng),
                  cardBg, 2);
    canvas.clearClipRect();
  };

  if (hs.evMode) {
    const bool hasFullBms = (hs.evTelemetrySource == EV_SRC_OBD_HV_CAN) &&
                            obdLive &&
                            ((hs.sensorValidMask & VALID_EV_BMS) != 0);
    const bool hasSoc =
        (hs.evTelemetrySource == EV_SRC_OBD_HV_CAN) && obdLive &&
        ((hs.sensorValidMask & (VALID_EV_BMS | VALID_EV_SOC)) != 0);
    if (hasSoc) {
      int socR = (int)lroundf(hs.evSocPct);
      uint16_t col = (socR <= 10) ? COLOR_RED
                                  : ((socR <= 18 || socR > 88) ? COLOR_AMBER
                                                               : COLOR_EMERALD);
      snprintf(valBuf, sizeof(valBuf), "%d%%", socR);
      drawV4Big(col1X, row1Y, valBuf, col);
      if (hasFullBms) {
        snprintf(valBuf, sizeof(valBuf), "%d/%d%s",
                 fmtTempVal(hs.evInvTempC, imp), fmtTempVal(hs.evMotTempC, imp),
                 tu);
        drawKvRow(col1X, row1Y + 95, "INV / MOT", valBuf,
                  (hs.evInvTempC >= 110 || hs.evMotTempC >= 118) ? COLOR_RED
                                                                 : COLOR_WHITE);
        snprintf(valBuf, sizeof(valBuf), "%d%s %umV",
                 fmtTempVal(hs.evCellTempC, imp), tu,
                 (unsigned)hs.evCellDeltaMv);
        drawKvRow(col1X, row1Y + 123, "PACK / dV", valBuf,
                  (hs.evCellTempC >= 52 || hs.evCellDeltaMv >= 120)
                      ? COLOR_RED
                      : COLOR_WHITE);
      } else {
        drawKvRow(col1X, row1Y + 95, "INV / MOT", "-- / --", COLOR_GRAY);
        drawKvRow(col1X, row1Y + 123, "PACK / dV", "SOC ONLY", COLOR_CYAN);
      }
    } else {
      drawV4Big(col1X, row1Y, "--%", COLOR_GRAY);
      snprintf(valBuf, sizeof(valBuf), "+%u/-%u kW", (unsigned)hs.evMaxDriveKw,
               (unsigned)hs.evMaxRegenKw);
      drawKvRow(col1X, row1Y + 95, "EV PEAK", valBuf, COLOR_SKY);
      drawKvRow(col1X, row1Y + 123, "TELEMETRY",
                hs.evTelemetrySource == EV_SRC_IMU_FUSION ? "UNIV IMU"
                                                          : "WAIT CAN",
                COLOR_CYAN);
    }
  } else {
    if (obdLive && (hs.sensorValidMask & (VALID_OIL_TEMP | VALID_OIL_PRESS))) {
      char tPart[12] = "--", pPart[14] = "--";
      if (hs.sensorValidMask & VALID_OIL_TEMP)
        snprintf(tPart, sizeof(tPart), "%d%s", fmtTempVal(hs.oilTempC, imp),
                 tu);
      if (hs.sensorValidMask & VALID_OIL_PRESS)
        formatPressStr(pPart, sizeof(pPart), hs.oilPressBar, imp, true);
      bool crit =
          ((hs.sensorValidMask & VALID_OIL_TEMP) && hs.oilTempC >= 132) ||
          ((hs.sensorValidMask & VALID_OIL_PRESS) && hs.rpm > 1100 &&
           hs.oilPressBar < 1.2f);
      bool warn =
          ((hs.sensorValidMask & VALID_OIL_TEMP) && hs.oilTempC >= 118) ||
          ((hs.sensorValidMask & VALID_OIL_PRESS) &&
           ((hs.rpm > 1100 && hs.oilPressBar < 1.8f) || hs.oilPressBar > 6.8f));
      snprintf(valBuf, sizeof(valBuf), "%s %s", pPart, tPart);
      drawV4Big(col1X, row1Y, valBuf,
                crit ? COLOR_RED : (warn ? COLOR_AMBER : COLOR_EMERALD));
    } else {
      drawV4Big(col1X, row1Y, "-- BAR", COLOR_WHITE);
    }
    if (obdLive && (hs.sensorValidMask & VALID_ECT)) {
      snprintf(valBuf, sizeof(valBuf), "%d %s", fmtTempVal(hs.ectC, imp), tu);
      drawKvRow(col1X, row1Y + 95, hudTr(STR_COOLANT_ECT, lang), valBuf,
                (hs.ectC >= 108)
                    ? COLOR_RED
                    : ((hs.ectC >= 100) ? COLOR_AMBER : COLOR_WHITE));
    } else {
      drawKvRow(col1X, row1Y + 95, hudTr(STR_COOLANT_ECT, lang), "--",
                COLOR_GRAY);
    }
    if (obdLive && (hs.sensorValidMask & VALID_BOOST)) {
      snprintf(valBuf, sizeof(valBuf), "%+.2f%s %.1fV",
               fmtPressVal(hs.boostBar, imp), pressShortUnitStr(imp),
               hs.car12vV);
      drawKvRow(col1X, row1Y + 123, hudTr(STR_BOOST_12V, lang), valBuf,
                COLOR_CYAN);
    } else {
      drawKvRow(col1X, row1Y + 123, hudTr(STR_BOOST_12V, lang), "--",
                COLOR_GRAY);
    }
  }

  // ------------------------------------------------------------------------
  // CARD TR: CHASSIS · TPMS / BRAKES / DTCS
  // ------------------------------------------------------------------------
  const char *dtcTag = (hs.dtcCount > 0)
                           ? (isEs ? "AVISO DTC" : "DTC WARN")
                           : (obdLive ? "DTC:0" : (isEs ? "LISTO" : "READY"));
  drawV4Card(col2X, row1Y, cardW, cardH, hudTr(STR_CHASSIS_TIRES, lang),
             COLOR_AMBER, dtcTag,
             hs.dtcCount > 0 ? COLOR_RED_BG : COLOR_PANEL_ALT,
             hs.dtcCount > 0 ? COLOR_RED : COLOR_BORDER,
             hs.dtcCount > 0 ? COLOR_RED : COLOR_EMERALD);

  if ((obdLive || simOrPreset) && (hs.sensorValidMask & VALID_TPMS)) {
    uint16_t col =
        (hs.tpmsMinBar < 1.45f)
            ? COLOR_RED
            : ((hs.tpmsMinBar < 1.8f || hs.tpmsMinBar > 3.1f) ? COLOR_AMBER
                                                              : COLOR_EMERALD);
    formatPressStr(valBuf, sizeof(valBuf), hs.tpmsMinBar, imp, false);
    drawV4Big(col2X, row1Y, valBuf, col);
  } else {
    drawV4Big(col2X, row1Y, "-- BAR", COLOR_WHITE);
  }
  if ((obdLive || simOrPreset) && (hs.sensorValidMask & VALID_BRK_TEMP)) {
    snprintf(valBuf, sizeof(valBuf), "%d %s", fmtTempVal(hs.brkTempC, imp), tu);
    drawKvRow(col2X, row1Y + 95, hudTr(STR_ROTOR_BRK, lang), valBuf,
              (hs.brkTempC >= 700)
                  ? COLOR_RED
                  : ((hs.brkTempC >= 560) ? COLOR_AMBER : COLOR_WHITE));
  } else {
    drawKvRow(col2X, row1Y + 95, hudTr(STR_ROTOR_BRK, lang), "--", COLOR_GRAY);
  }
  if (hs.absActive || hs.escActive || hs.tcActive) {
    snprintf(valBuf, sizeof(valBuf), "%s%s%s", hs.absActive ? "ABS " : "",
             hs.escActive ? "ESC " : "", hs.tcActive ? "TC" : "");
    drawKvRow(col2X, row1Y + 123, hudTr(STR_CHASSIS_AIDS, lang), valBuf,
              hs.absActive ? COLOR_RED : COLOR_YELLOW);
  } else {
    drawKvRow(col2X, row1Y + 123, hudTr(STR_CHASSIS_AIDS, lang),
              hudTr(STR_ARMED_OK, lang), COLOR_EMERALD);
  }

  // ------------------------------------------------------------------------
  // CARD BL: MAX-M10S GNSS + POWERTRAIN SUMMARY
  // ------------------------------------------------------------------------
  const bool gnssOffline =
      (!hs.demoSimOn && !hs.ubloxOnline && hs.gnssBootProbeDone);
  const bool v4Es = (hs.uiLang == LANG_ES);
  const char *gnssTag =
      hs.demoSimOn
          ? "SIM"
          : (gnssOffline ? (v4Es ? "FALLO" : "FAIL")
                         : hudTr(hs.gpsFixOk ? STR_FIX_3D : STR_WAIT, lang));
  const uint16_t gnssHdrCol =
      gnssOffline ? COLOR_RED : (hs.gpsFixOk ? COLOR_EMERALD : COLOR_AMBER);
  drawV4Card(col1X, row2Y, cardW, cardH, "MAX-M10S GNSS",
             gnssOffline ? COLOR_RED : COLOR_EMERALD, gnssTag,
             gnssOffline ? COLOR_RED_BG : COLOR_PANEL_ALT, gnssHdrCol,
             gnssHdrCol);
  if (gnssOffline) {
    drawV4Big(col1X, row2Y, v4Es ? "SIN MODULO" : "NO MODULE", COLOR_RED);
    drawKvRow(col1X, row2Y + 95, "UART1 ERR",
              v4Es ? "REVISAR CABLE/5V" : "CHECK WIRING/5V", COLOR_RED);
  } else {
    const uint8_t v4Used =
        hs.demoSimOn
            ? (hs.satsUsed > 0 ? hs.satsUsed : (hs.sats > 0 ? hs.sats : 14))
            : hs.satsUsed;
    const uint8_t v4View =
        hs.demoSimOn
            ? max<uint8_t>(v4Used, (hs.satsTracked > 0 ? hs.satsTracked : 18))
            : max<uint8_t>(hs.satsTracked, hs.satsUsed);
    snprintf(buf, sizeof(buf), "%u/%u", (unsigned)v4Used, (unsigned)v4View);
    const uint16_t v4SatCol =
        (hs.gpsFixOk || hs.demoSimOn)
            ? (v4Used >= 8 ? COLOR_EMERALD
                           : (v4Used >= 4 ? COLOR_CYAN : COLOR_AMBER))
            : COLOR_AMBER;
    const HudAaFont &sbf = hudPickFitFont(buf, 135, v4BigFonts, 2);
    hudDrawAaText(canvas, sbf, buf, col1X + 12,
                  row2Y + 32 + (54 - (int)sbf.capHeight) / 2,
                  hudCol(v4SatCol, ng), cardBg, 0);
    const int capX = col1X + 12 + hudTextWidth(sbf, buf) + 10;
    const int capW = (col1X + cardW - 10) - capX;
    if (capW >= 48) {
      const char *cap1 = v4Es ? "FIJ / VISTA" : "LOCK / VIEW";
      const char *cap2 = v4Es ? "MANTEN: DEBUG" : "HOLD: SAT DBG";
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, cap1, capW), cap1, capX,
                    row2Y + 38, hudCol(COLOR_GRAY, ng), cardBg, 0);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, cap2, capW), cap2, capX,
                    row2Y + 58, hudCol(COLOR_CYAN, ng), cardBg, 0);
    }
    snprintf(valBuf, sizeof(valBuf), "HDOP %.1f %.0f %s", hs.hdop,
             fmtSpeed(hs.speedKph, imp), speedUnitStr(imp));
    const char *gnssModeLbl =
        hs.demoSimOn ? hudTr(STR_25HZ_FIX, lang)
                     : (hs.gnssDriveMode ? "18Hz DRV" : "10Hz ACQ");
    drawKvRow(col1X, row2Y + 95, gnssModeLbl, valBuf, COLOR_CYAN);
  }
  if (hs.evMode)
    snprintf(valBuf, sizeof(valBuf), "%+.0fkW %.2fG", hs.evPowerKw,
             hs.evRegenG);
  else
    snprintf(valBuf, sizeof(valBuf), "%u RPM G%u", hs.rpm, hs.gear);
  drawKvRow(col1X, row2Y + 123,
            hudTr(hs.evMode ? STR_EV_DRIVE : STR_ENGINE_GEAR, lang), valBuf,
            COLOR_WHITE);

  // ------------------------------------------------------------------------
  // CARD BR: BATTERY / SY6970 PMU / THERMAL
  // ------------------------------------------------------------------------
  const char *pmuTag =
      hs.chargeDisabled
          ? (isEs ? "CARGA OFF" : "CHG OFF")
          : (hs.maxChgOverride
                 ? (isEs ? "¡2.5A FORZADO!" : "WARN 2.5A MAX!")
                 : ((hs.vbusPresent && !hs.battPresent)
                        ? hudTr(STR_NO_BATT, lang)
                        : (hs.thermalPaused
                               ? hudTr(STR_PAUSED, lang)
                               : (hs.thermalFoldback
                                      ? "FOLDBACK"
                                      : (hs.vbusPresent
                                             ? hudTr(hs.chgStatus == 3
                                                         ? STR_USB_FULL
                                                         : STR_CHARGING,
                                                     lang)
                                             : "BAT")))));
  uint16_t pmuTagCol =
      hs.chargeDisabled
          ? COLOR_AMBER
          : (hs.maxChgOverride
                 ? COLOR_RED
                 : ((hs.vbusPresent && !hs.battPresent)
                        ? COLOR_AMBER
                        : (hs.thermalPaused
                               ? COLOR_RED
                               : (hs.thermalFoldback
                                      ? COLOR_AMBER
                                      : (hs.isCharging ? COLOR_EMERALD
                                                       : COLOR_CYAN)))));
  drawV4Card(col2X, row2Y, cardW, cardH, hudTr(STR_BATT_PMU, lang), COLOR_CYAN,
             pmuTag, COLOR_PANEL_ALT, pmuTagCol, pmuTagCol);
  if (hs.vbusPresent && !hs.battPresent) {
    drawV4Big(col2X, row2Y, "USB PWR", COLOR_CYAN);
  } else {
    snprintf(buf, sizeof(buf), "%.2fV %u%%", hs.battV, hs.battPct);
    uint16_t bigCol =
        hs.maxChgOverride
            ? COLOR_RED
            : (hs.chargeDisabled
                   ? COLOR_AMBER
                   : (hs.isCharging
                          ? COLOR_EMERALD
                          : (hs.battPct <= 10 ? COLOR_RED : COLOR_WHITE)));
    hudDrawAaText(canvas, FONT_NUM_SM, buf, col2X + 12, row2Y + 28,
                  hudCol(bigCol, ng), cardBg, 0);
  }
  if (hs.battPresent && hs.vbusPresent && hs.isCharging) {
    const int barX = col2X + 12;
    const int barY = row2Y + 67;
    const int barW = cardW - 24;
    const int innerW = barW - 2;
    const int socW = constrain((innerW * (int)hs.battPct) / 100, 2, innerW);
    const uint32_t step = (millis() / 450UL) % 5UL;
    const int animEndW =
        socW + (int)(((innerW - socW) * (int)(step + 1UL)) / 5);
    canvas.fillRoundRect(barX, barY, barW, 5, 2, hudCol(COLOR_PANEL_ALT, ng));
    canvas.fillRect(barX + 1, barY + 1, animEndW, 3, hudCol(COLOR_EMERALD, ng));
    canvas.fillRect(barX + 1, barY + 1, socW, 3,
                    hudCol(COLOR_EMERALD_FILL, ng));
  }

  if (hs.vbusPresent && !hs.battPresent) {
    drawKvRow(col2X, row2Y + 78, isEs ? "V EST / REAL" : "EST / REAL V",
              "-- / --", COLOR_GRAY);
  } else {
    snprintf(valBuf, sizeof(valBuf), "%.2fV / %.2fV", hs.battV, hs.battRawPinV);
    drawKvRow(col2X, row2Y + 78, isEs ? "V EST / REAL" : "EST / REAL V", valBuf,
              (hs.battRawPinV > 4.22f) ? COLOR_AMBER : COLOR_EMERALD);
  }

  char rtBuf[36];
  if (hs.chargeDisabled) {
    snprintf(rtBuf, sizeof(rtBuf),
             isEs ? "CARGA DESACT. (GUARD.)" : "CHG DISABLED (SAVED)");
  } else if (hs.vbusPresent && !hs.battPresent) {
    snprintf(rtBuf, sizeof(rtBuf),
             isEs ? "CARGA OFF (SIN BAT)" : "CHG OFF (NO BAT)");
  } else if (hs.vbusPresent) {
    if (hs.maxChgOverride)
      snprintf(rtBuf, sizeof(rtBuf), "+%u/2496mA %s", hs.actualChgMa,
               isEs ? "FORZ!" : "MAX!");
    else if (hs.chgStatus == 3)
      snprintf(rtBuf, sizeof(rtBuf), "MAX %umA %s", hs.chargeLimitMa,
               isEs ? "LLENA" : "FULL");
    else if (hs.thermalPaused)
      snprintf(rtBuf, sizeof(rtBuf), "0/%umA %s", hs.chargeLimitMa,
               isEs ? "PAUSA" : "PAUSED");
    else
      snprintf(rtBuf, sizeof(rtBuf), "+%u/%umA %um", hs.actualChgMa,
               hs.chargeLimitMa, hs.battTtcMin);
  } else {
    uint16_t eteH = hs.battEteMin / 60U, eteM = hs.battEteMin % 60U;
    if (eteH > 0)
      snprintf(rtBuf, sizeof(rtBuf), "%.0fmA %uh%02u", hs.battCurrMa, eteH,
               eteM);
    else
      snprintf(rtBuf, sizeof(rtBuf), "%.0fmA %um", hs.battCurrMa, eteM);
  }
  drawKvRow(col2X, row2Y + 103, hudTr(STR_CURRENT, lang), rtBuf,
            hs.maxChgOverride ? COLOR_RED : COLOR_CYAN);

  if (hs.tmp117Present)
    snprintf(valBuf, sizeof(valBuf), "%.1fC / %.0fC", hs.battTempC,
             hs.amoledTempC);
  else
    snprintf(valBuf, sizeof(valBuf), "PCB %.0fC COR %.0fC", hs.pcbTempC,
             hs.amoledTempC);
  drawKvRow(col2X, row2Y + 128, hudTr(STR_THERMAL, lang), valBuf,
            hs.thermalFoldback ? COLOR_AMBER : COLOR_GRAY);

  // ------------------------------------------------------------------------
  // BOTTOM BAR (y=372..442): GNSS 25HZ | MIC + INTERNAL FLASH + PMU
  // ------------------------------------------------------------------------
  static const HudAaFont *const botFonts[] = {&FONT_UI_MD, &FONT_UI_SUB,
                                              &FONT_UI_SM};
  canvas.fillRoundRect(10, 372, 224, 70, 8, cardBg);
  canvas.drawRoundRect(10, 372, 224, 70, 8, hudCol(COLOR_BORDER, ng));
  hudDrawAaText(canvas, FONT_UI_SUB, hudTr(STR_TELEM_RATE, lang), 22, 382,
                hudCol(COLOR_GRAY, ng), cardBg, 0);
  const char *rateTxt = hs.demoSimOn
                            ? (isEs ? "SIMULACIÓN · 60HZ" : "SIMULATION · 60HZ")
                            : "25HZ GPS · 200HZ IMU";
  const HudAaFont &rf = hudPickFitFont(rateTxt, 200, botFonts, 3);
  hudDrawAaText(canvas, rf, rateTxt, 22, 410, hudCol(COLOR_EMERALD, ng), cardBg,
                0);

  uint16_t micBrd =
      hs.clapFlashActive
          ? COLOR_PURPLE
          : ((hs.audioProbeDone && !hs.audioOk) ? COLOR_RED : COLOR_BORDER);
  canvas.fillRoundRect(242, 372, 348, 70, 8, cardBg);
  canvas.drawRoundRect(242, 372, 348, 70, 8, hudCol(micBrd, ng));
  uint32_t totFaults = (uint32_t)hs.wdtResetCount + hs.brownoutCount +
                       hs.panicResetCount + hs.pmicFaultCount;
  hudDrawAaText(canvas, FONT_UI_SUB, "MIC", 254, 378, hudCol(COLOR_GRAY, ng),
                cardBg, 0);

  const uint16_t badgeBg = hudCol(
      !hs.audioProbeDone ? COLOR_CYAN_BG
                         : (hs.audioOk ? COLOR_EMERALD_BG : COLOR_RED_BG),
      ng);
  const uint16_t badgeFg = hudCol(
      !hs.audioProbeDone ? COLOR_CYAN
                         : (hs.audioOk ? COLOR_EMERALD_BRIGHT : COLOR_RED),
      ng);
  const char *badgeTxt =
      !hs.audioProbeDone
          ? "WAIT"
          : (hs.audioOk ? "MIC OK" : (isEs ? "SIN MIC" : "NO MIC"));
  canvas.fillRoundRect(294, 375, 78, 20, 4, badgeBg);
  canvas.drawRoundRect(294, 375, 78, 20, 4, badgeFg);
  const HudAaFont &mbf = hudPickFitFont(FONT_UI_SM, badgeTxt, 72);
  hudDrawAaText(canvas, mbf, badgeTxt, 333, 375 + (20 - mbf.capHeight) / 2,
                badgeFg, badgeBg, 1);

  char dbBuf[24];
  uint16_t dbCol = COLOR_WHITE;
  if (!hs.audioOk && hs.audioProbeDone) {
    snprintf(dbBuf, sizeof(dbBuf), "%s", isEs ? "DESCON." : "OFFLINE");
    dbCol = COLOR_RED;
  } else if (hs.clapFlashActive) {
    snprintf(dbBuf, sizeof(dbBuf), "CLAP! %.0fdB", (double)hs.micDbFs);
    dbCol = COLOR_PURPLE;
  } else {
    snprintf(dbBuf, sizeof(dbBuf), "%.0f dBFS", (double)hs.micDbFs);
    dbCol = (hs.micDbFs > -45.0f) ? COLOR_EMERALD_BRIGHT : COLOR_WHITE;
  }
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, dbBuf, 196), dbBuf, 578,
                378, hudCol(dbCol, ng), cardBg, 2);

  // Live 20-segment Mic VU Meter Bar (x=254, y=400, w=324, h=15)
  canvas.fillRoundRect(254, 400, 324, 15, 3, hudCol(COLOR_BG, ng));
  canvas.drawRoundRect(
      254, 400, 324, 15, 3,
      hudCol((hs.audioProbeDone && !hs.audioOk) ? COLOR_RED : COLOR_BORDER,
             ng));
  const float micNorm =
      hs.audioOk ? constrain((hs.micDbFs + 60.0f) / 56.0f, 0.0f, 1.0f) : 0.0f;
  const int litSegs = (int)lroundf(micNorm * 20.0f);
  for (int seg = 0; seg < 20; seg++) {
    uint16_t sc = COLOR_DARK_GRAY;
    if (seg < litSegs) {
      if (seg >= 16)
        sc = hs.clapFlashActive ? COLOR_PURPLE : COLOR_RED;
      else if (seg >= 12)
        sc = COLOR_AMBER;
      else
        sc = COLOR_EMERALD_BRIGHT;
    }
    canvas.fillRect(258 + seg * 16, 403, 13, 9, hudCol(sc, ng));
  }

  snprintf(buf, sizeof(buf), "SYN:%u · FL:%lu · FLT:%lu", hs.syncCount,
           (unsigned long)hs.sdLogRows, (unsigned long)totFaults);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, buf, 324), buf, 254, 421,
                hudCol(COLOR_GRAY, ng), cardBg, 0);
}

void renderDebugHudOverlay(const HUDState &hs) {
  if (!hs.debugHud || hs.alarmPopupVisible)
    return;
  const bool ng = hs.nightStageOn;
  const StageDef st = hudResolveStage(hs);
  canvas.fillRoundRect(8, 384, 584, 58, 6, COLOR_BG);
  canvas.drawRoundRect(8, 384, 584, 58, 6, hudCol(COLOR_CYAN, ng));

  const uint8_t sIdx = min((int)hs.stageIdx, (int)STAGE_COUNT - 1);
  float dSt = (hs.customGateValid[sIdx] && (hs.gpsFixOk || hs.demoSimOn))
                  ? hudGpsDistMeters(hs.gpsLat, hs.gpsLon, hs.customLat[sIdx],
                                     hs.customLon[sIdx])
                  : -1.0f;
  char l1[96], l2[96], l3[96];
  snprintf(l1, sizeof(l1), "GNSS %s %uSV HD%.1f | IMU %.2f/%.2fG | %.0fFPS%s",
           hs.gpsFixOk ? "3D" : (hs.ubloxOnline ? "NOFIX" : "OFF"),
           (unsigned)hs.sats, (double)hs.hdop, (double)hs.longG,
           (double)hs.latG, (double)hs.hudFps, hs.demoSimOn ? " [SIM]" : "");

  char gateTxt[28];
  if (dSt >= 0.0f && hs.runState == STATE_IDLE)
    snprintf(gateTxt, sizeof(gateTxt), "ST:%.0fm", dSt);
  else if (sIdx == 0)
    snprintf(gateTxt, sizeof(gateTxt), "%s",
             hs.freeGateSeparated ? "SEP" : "S/F");
  else
    snprintf(gateTxt, sizeof(gateTxt), "S%u", (unsigned)sIdx);

  if (hs.evMode) {
    snprintf(l2, sizeof(l2), "EV %.0fkW REG%.2fG %u%% | %s %s %s",
             (double)hs.evPowerKw, (double)hs.evRegenG, (unsigned)hs.evSocPct,
             st.name, gateTxt, hs.cam.recording ? "REC" : "CAM");
  } else {
    snprintf(l2, sizeof(l2), "OBD:%s %uRPM G%u %.0f%s | %s (%s)",
             isObdActiveState(hs) ? "OK" : "NO", (unsigned)hs.rpm,
             (unsigned)hs.gear, (double)fmtSpeed(hs.speedKph, hs.unitsImperial),
             speedUnitStr(hs.unitsImperial), st.name, gateTxt);
  }

  const char *pmuSt =
      (hs.vbusPresent && !hs.battPresent)
          ? "NOBAT"
          : (hs.isCharging ? "CHG" : (hs.vbusPresent ? "USB" : "BAT"));
  snprintf(
      l3, sizeof(l3), "PMU:%s %.2fV %umA C%.0fC | MIC %.0fdB FL:%d Q:%u FLT:%u",
      pmuSt, (double)hs.battV, (unsigned)hs.actualChgMa, (double)hs.amoledTempC,
      (double)hs.micDbFs, hs.littleFsOk ? 1 : 0, (unsigned)hs.pendingSyncLaps,
      (unsigned)(hs.wdtResetCount + hs.brownoutCount + hs.pmicFaultCount));

  canvas.setClipRect(14, 386, 572, 54);
  hudDrawAaText(canvas, FONT_UI_SM, l1, 16, 389, hudCol(COLOR_CYAN, ng),
                COLOR_BG, 0);
  hudDrawAaText(canvas, FONT_UI_SM, l2, 16, 407, hudCol(COLOR_WHITE, ng),
                COLOR_BG, 0);
  hudDrawAaText(canvas, FONT_UI_SM, l3, 16, 425, hudCol(COLOR_EMERALD, ng),
                COLOR_BG, 0);
  canvas.clearClipRect();
}

void renderGpsDebugOverlay(const HUDState &hs) {
  const bool ng = hs.nightStageOn;
  const bool isEs = (hs.uiLang == LANG_ES);
  const GnssRawDebugState &rg = hs.gnssRaw;

  canvas.fillScreen(COLOR_BG);

  // Header bar (y=0..42)
  hudDrawAaText(canvas, FONT_UI_MD, "RAW GNSS", 12, 13, hudCol(COLOR_AMBER, ng),
                COLOR_BG, 0);

  const uint16_t tab0Bg =
      hudCol((hs.gpsDebugTab == 0) ? COLOR_CYAN_BG : COLOR_PANEL, ng);
  const uint16_t tab0Brd =
      hudCol((hs.gpsDebugTab == 0) ? COLOR_CYAN : COLOR_BORDER, ng);
  const uint16_t tab0Fg =
      hudCol((hs.gpsDebugTab == 0) ? COLOR_CYAN : COLOR_GRAY, ng);
  canvas.fillRoundRect(124, 6, 94, 30, 5, tab0Bg);
  canvas.drawRoundRect(124, 6, 94, 30, 5, tab0Brd);
  hudDrawAaText(canvas, FONT_UI_SM, "SATS", 171, 15, tab0Fg, tab0Bg, 1);

  const uint16_t tab1Bg =
      hudCol((hs.gpsDebugTab == 1) ? COLOR_CYAN_BG : COLOR_PANEL, ng);
  const uint16_t tab1Brd =
      hudCol((hs.gpsDebugTab == 1) ? COLOR_CYAN : COLOR_BORDER, ng);
  const uint16_t tab1Fg =
      hudCol((hs.gpsDebugTab == 1) ? COLOR_CYAN : COLOR_GRAY, ng);
  canvas.fillRoundRect(224, 6, 118, 30, 5, tab1Bg);
  canvas.drawRoundRect(224, 6, 118, 30, 5, tab1Brd);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, "HDOP / JIT", 110),
                "HDOP / JIT", 283, 15, tab1Fg, tab1Bg, 1);

  const bool dbgGnssOff = !hs.ubloxOnline;
  const char *modeShort =
      rg.drag25Mode
          ? "DRAG25"
          : (rg.acq1HzMode
                 ? "ACQ1"
                 : ((hs.gnssRateMode == GNSS_RATE_10HZ)
                        ? "M10"
                        : ((hs.gnssRateMode == GNSS_RATE_18HZ) ? "M18"
                                                               : "AUTO")));
  char rateModeTxt[28];
  if (dbgGnssOff) {
    snprintf(rateModeTxt, sizeof(rateModeTxt), "%s",
             isEs ? "SIN GNSS" : "OFFLINE");
  } else {
    snprintf(rateModeTxt, sizeof(rateModeTxt), "%.1fHz · %s", (double)rg.pvtHz,
             modeShort);
  }
  uint16_t modeBg = hudCol(
      dbgGnssOff
          ? COLOR_RED_BG
          : (rg.drag25Mode
                 ? COLOR_PURPLE_BG
                 : (hs.gnssRateMode == GNSS_RATE_10HZ
                        ? COLOR_CYAN_BG
                        : (hs.gnssRateMode == GNSS_RATE_18HZ
                               ? COLOR_AMBER_BG
                               : (hs.gnssDriveMode ? COLOR_AMBER_BG
                                                   : COLOR_EMERALD_BG)))),
      ng);
  uint16_t modeBrd = hudCol(
      dbgGnssOff ? COLOR_RED
                 : (rg.drag25Mode
                        ? COLOR_PURPLE
                        : (hs.gnssRateMode == GNSS_RATE_10HZ
                               ? COLOR_CYAN
                               : (hs.gnssRateMode == GNSS_RATE_18HZ
                                      ? COLOR_AMBER
                                      : (hs.gnssDriveMode ? COLOR_AMBER
                                                          : COLOR_EMERALD)))),
      ng);
  canvas.fillRoundRect(348, 6, 144, 30, 5, modeBg);
  canvas.drawRoundRect(348, 6, 144, 30, 5, modeBrd);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, rateModeTxt, 136),
                rateModeTxt, 420, 15,
                hudCol(dbgGnssOff ? COLOR_RED : COLOR_WHITE, ng), modeBg, 1);

  uint16_t clsBg = hudCol(COLOR_RED_BG, ng);
  canvas.fillRoundRect(498, 6, 92, 30, 5, clsBg);
  canvas.drawRoundRect(498, 6, 92, 30, 5, hudCol(COLOR_RED, ng));
  hudDrawAaText(canvas, FONT_UI_SM, isEs ? "CERRAR" : "CLOSE", 544, 15,
                hudCol(COLOR_WHITE, ng), clsBg, 1);

  // Top-Left Card (x=10, y=44, w=286, h=92): Position & NED Velocity
  canvas.fillRoundRect(10, 44, 286, 92, 6, COLOR_PANEL);
  canvas.drawRoundRect(10, 44, 286, 92, 6,
                       hudCol(dbgGnssOff ? COLOR_RED : COLOR_BORDER, ng));
  char l1[48], l2[48], l3[48], l4[48];
  if (dbgGnssOff) {
    snprintf(l1, sizeof(l1), "MAX-M10S OFFLINE");
  } else if (hs.gpsLat != 0.0 || hs.gpsLon != 0.0) {
    snprintf(l1, sizeof(l1), "%.6f  %.6f", hs.gpsLat, hs.gpsLon);
  } else {
    snprintf(l1, sizeof(l1), "LAT/LON: ACQUIRING...");
  }
  snprintf(l2, sizeof(l2), "ALT %.1fm  SPD %.1fkph  HDG %.0f",
           (double)hs.gpsAltM, (double)hs.speedKph, (double)hs.gpsHeadingDeg);
  snprintf(l3, sizeof(l3), "NED N:%+.2f E:%+.2f D:%+.2f", (double)rg.velN,
           (double)rg.velE, (double)rg.velD);
  if (dbgGnssOff) {
    snprintf(l4, sizeof(l4), "UART1 NO RX · RETRY 5S");
  } else if (hs.utcValid) {
    snprintf(l4, sizeof(l4), "UTC %04u-%02u-%02u %02u:%02u:%02u",
             (unsigned)hs.utcYear, (unsigned)hs.utcMonth, (unsigned)hs.utcDay,
             (unsigned)hs.utcHour, (unsigned)hs.utcMin, (unsigned)hs.utcSec);
  } else {
    snprintf(l4, sizeof(l4), "UTC: WAIT | %s %s",
             rg.drag25Mode ? "DRAG25" : (hs.gnssDriveMode ? "DRV18" : "ACQ10"),
             rg.rawFixOk ? "PVT_OK" : "NO_PVT_FIX");
  }
  canvas.setClipRect(14, 46, 278, 88);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, l1, 270), l1, 18, 52,
                hudCol(dbgGnssOff ? COLOR_RED : COLOR_WHITE, ng), COLOR_PANEL,
                0);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, l2, 270), l2, 18, 72,
                hudCol(COLOR_CYAN, ng), COLOR_PANEL, 0);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, l3, 270), l3, 18, 92,
                hudCol(COLOR_GRAY, ng), COLOR_PANEL, 0);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, l4, 270), l4, 18, 112,
                hudCol(dbgGnssOff ? COLOR_RED : COLOR_AMBER, ng), COLOR_PANEL,
                0);
  canvas.clearClipRect();

  // Top-Right Card (x=304, y=44, w=286, h=92): Fix, Accuracy, DOP & Packet
  // Counts
  canvas.fillRoundRect(304, 44, 286, 92, 6, COLOR_PANEL);
  canvas.drawRoundRect(304, 44, 286, 92, 6,
                       hudCol(dbgGnssOff ? COLOR_RED : COLOR_BORDER, ng));
  const char *fixName =
      (rg.fixType == 3)
          ? "3D"
          : ((rg.fixType == 2) ? "2D" : ((rg.fixType == 4) ? "DR" : "NO"));
  if (dbgGnssOff) {
    snprintf(l1, sizeof(l1), "HW FAULT · NO UBX RX");
  } else {
    snprintf(l1, sizeof(l1), "FIX:%s(%s) PVT:%lu SAT:%lu", fixName,
             hs.gpsFixOk ? "OK" : "--", (unsigned long)hs.gnssPvtCount,
             (unsigned long)rg.navSatCount);
  }
  snprintf(l2, sizeof(l2), "hAcc:%.2fm vAcc:%.2fm s:%.2f", (double)rg.hAccM,
           (double)rg.vAccM, (double)rg.sAccKph);
  snprintf(l3, sizeof(l3), "H:%.2f P:%.2f V:%.2f G:%.2f", (double)hs.hdop,
           (double)rg.pdop, (double)rg.vdop, (double)rg.gdop);
  uint16_t l4Col = hudCol(COLOR_GRAY, ng);
  if (rg.monRfValid) {
    snprintf(l4, sizeof(l4), "CN0 %u/%u | J:%u N:%u A:%u", (unsigned)rg.cnoMax,
             (unsigned)rg.cnoAvg, (unsigned)rg.rfJamInd,
             (unsigned)rg.rfNoisePerMS, (unsigned)rg.rfAgcCnt);
    if (rg.rfJamState >= 3U || rg.rfJamInd >= 120U) {
      l4Col = hudCol(COLOR_RED, ng);
    } else if (rg.rfJamState >= 2U || rg.rfJamInd >= 60U) {
      l4Col = hudCol(COLOR_AMBER, ng);
    } else {
      l4Col = hudCol(COLOR_EMERALD, ng);
    }
  } else {
    snprintf(l4, sizeof(l4), "CN0 max:%u avg:%u | dynG:%.2f",
             (unsigned)rg.cnoMax, (unsigned)rg.cnoAvg, (double)rg.imuDynG);
  }
  canvas.setClipRect(308, 46, 278, 88);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, l1, 270), l1, 312, 52,
                hudCol(dbgGnssOff ? COLOR_RED
                                  : (hs.gpsFixOk ? COLOR_EMERALD : COLOR_AMBER),
                       ng),
                COLOR_PANEL, 0);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, l2, 270), l2, 312, 72,
                hudCol(COLOR_WHITE, ng), COLOR_PANEL, 0);
  const uint8_t hTier = hud_pure::GnssJitterTracker::hdopQualityTier(hs.hdop);
  const uint16_t hTierCol = hudCol(
      (hTier <= 1) ? COLOR_EMERALD
                   : ((hTier == 2) ? COLOR_CYAN
                                   : ((hTier == 3) ? COLOR_AMBER : COLOR_RED)),
      ng);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, l3, 270), l3, 312, 92,
                hTierCol, COLOR_PANEL, 0);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, l4, 270), l4, 312, 112,
                l4Col, COLOR_PANEL, 0);
  canvas.clearClipRect();

  // Constellation Summary Strip (x=10, y=141, w=580, h=32)
  canvas.fillRoundRect(10, 141, 580, 32, 6, COLOR_PANEL);
  canvas.drawRoundRect(10, 141, 580, 32, 6, hudCol(COLOR_BORDER, ng));
  char cBuf[24];
  snprintf(cBuf, sizeof(cBuf), "GPS %u/%u", (unsigned)rg.gpsUsed,
           (unsigned)rg.gpsTrk);
  hudDrawAaText(canvas, FONT_UI_SM, cBuf, 22, 151, hudCol(COLOR_EMERALD, ng),
                COLOR_PANEL, 0);
  snprintf(cBuf, sizeof(cBuf), "GAL %u/%u", (unsigned)rg.galUsed,
           (unsigned)rg.galTrk);
  hudDrawAaText(canvas, FONT_UI_SM, cBuf, 134, 151, hudCol(COLOR_CYAN, ng),
                COLOR_PANEL, 0);
  snprintf(cBuf, sizeof(cBuf), "BDS %u/%u", (unsigned)rg.bdsUsed,
           (unsigned)rg.bdsTrk);
  hudDrawAaText(canvas, FONT_UI_SM, cBuf, 246, 151, hudCol(COLOR_AMBER, ng),
                COLOR_PANEL, 0);
  snprintf(cBuf, sizeof(cBuf), "GLO %u/%u", (unsigned)rg.gloUsed,
           (unsigned)rg.gloTrk);
  hudDrawAaText(canvas, FONT_UI_SM, cBuf, 358, 151, hudCol(COLOR_PURPLE, ng),
                COLOR_PANEL, 0);
  snprintf(cBuf, sizeof(cBuf), "USED %u · TRK %u", (unsigned)hs.satsUsed,
           (unsigned)hs.satsTracked);
  hudDrawAaText(canvas, FONT_UI_SM, cBuf, 578, 151, hudCol(COLOR_WHITE, ng),
                COLOR_PANEL, 2);

  if (hs.gpsDebugTab == 0) {
    // Live C/N0 Bar Chart (x=10, y=178, w=580, h=212)
    canvas.fillRoundRect(10, 178, 580, 212, 6, COLOR_PANEL);
    canvas.drawRoundRect(10, 178, 580, 212, 6, hudCol(COLOR_BORDER, ng));
    const int baseY = 344;
    const int maxBarH = 140;
    for (int db = 20; db <= 40; db += 10) {
      int gy = baseY - (db * maxBarH) / 50;
      canvas.drawFastHLine(34, gy, 548, hudCol(COLOR_BORDER, ng));
      char dbLbl[6];
      snprintf(dbLbl, sizeof(dbLbl), "%d", db);
      hudDrawAaText(canvas, FONT_UI_SUB, dbLbl, 14, gy - 5,
                    hudCol(COLOR_GRAY, ng), COLOR_PANEL, 0);
    }
    canvas.drawFastHLine(34, baseY, 548, hudCol(COLOR_GRAY, ng));

    if (rg.barCount == 0) {
      const char *emptyMsg =
          dbgGnssOff ? (isEs ? "MAX-M10S DESCONECTADO · REVISAR CABLE"
                             : "MAX-M10S OFFLINE · CHECK WIRING/5V")
                     : (isEs ? "ESPERANDO UBX-NAV-SAT..."
                             : "WAITING FOR UBX-NAV-SAT...");
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, emptyMsg, 540), emptyMsg,
                    300, 268, hudCol(dbgGnssOff ? COLOR_RED : COLOR_AMBER, ng),
                    COLOR_PANEL, 1);
    } else {
      const uint8_t nBars =
          min<uint8_t>(rg.barCount, GnssRawDebugState::MAX_BARS);
      for (uint8_t i = 0; i < nBars; i++) {
        const GnssSatBar &b = rg.bars[i];
        int bx = 38 + (int)i * 27;
        int bw = 19;
        int bh = constrain(((int)b.cno * maxBarH) / 50, 3, maxBarH);
        int by = baseY - bh;
        uint16_t bCol =
            (b.gnssId == 0)
                ? COLOR_EMERALD
                : ((b.gnssId == 2)
                       ? COLOR_CYAN
                       : ((b.gnssId == 3)
                              ? COLOR_AMBER
                              : ((b.gnssId == 6) ? COLOR_PURPLE : COLOR_GRAY)));
        uint16_t col = hudCol(bCol, ng);
        if (b.used) {
          canvas.fillRect(bx, by, bw, bh, col);
        } else {
          canvas.fillRect(bx, by, bw, bh, hudCol(COLOR_BG, ng));
          canvas.drawRect(bx, by, bw, bh, col);
        }
        char numBuf[8];
        snprintf(numBuf, sizeof(numBuf), "%u", (unsigned)b.cno);
        hudDrawAaText(canvas, FONT_UI_SUB, numBuf, bx + bw / 2,
                      max(182, by - 13), hudCol(COLOR_WHITE, ng), COLOR_PANEL,
                      1);
        char gCh =
            (b.gnssId == 0)
                ? 'G'
                : ((b.gnssId == 2)
                       ? 'E'
                       : ((b.gnssId == 3) ? 'B'
                                          : ((b.gnssId == 6) ? 'R' : '?')));
        snprintf(numBuf, sizeof(numBuf), "%c%u", gCh, (unsigned)b.svId);
        hudDrawAaText(canvas, FONT_UI_SUB, numBuf, bx + bw / 2, baseY + 5, col,
                      COLOR_PANEL, 1);
        snprintf(numBuf, sizeof(numBuf), "%d", (int)b.elev);
        hudDrawAaText(canvas, FONT_UI_SUB, numBuf, bx + bw / 2, baseY + 21,
                      hudCol(COLOR_GRAY, ng), COLOR_PANEL, 1);
      }
    }
  } else {
    // Tab 1: HDOP Visualization + 2D Position Jitter Visualizer
    static hud_pure::GnssJitterTracker s_jitSnap;
    if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(5)) == pdTRUE) {
      s_jitSnap = s_gnssJitter;
      xSemaphoreGive(xDataMutex);
    }

    // Left Card (x=10, y=178, w=292, h=212): 2D Position Jitter Radar
    canvas.fillRoundRect(10, 178, 292, 212, 6, COLOR_PANEL);
    canvas.drawRoundRect(10, 178, 292, 212, 6, hudCol(COLOR_BORDER, ng));
    const int cx = 106, cy = 284, R = 80;
    const float needM =
        max(max(s_jitSnap.maxRadM * 1.15f, rg.hAccM * 1.15f), 0.8f);
    static const float kScales[5] = {1.0f, 2.0f, 5.0f, 10.0f, 25.0f};
    float rangeM = kScales[4];
    for (int s = 0; s < 5; s++) {
      if (needM <= kScales[s]) {
        rangeM = kScales[s];
        break;
      }
    }
    canvas.fillCircle(cx, cy, R, hudCol(COLOR_BG, ng));
    canvas.drawCircle(cx, cy, R, hudCol(COLOR_BORDER, ng));
    canvas.drawCircle(cx, cy, (R * 2) / 3, hudCol(COLOR_BORDER, ng));
    canvas.drawCircle(cx, cy, R / 3, hudCol(COLOR_BORDER, ng));
    canvas.drawFastHLine(cx - R, cy, R * 2, hudCol(COLOR_BORDER, ng));
    canvas.drawFastVLine(cx, cy - R, R * 2, hudCol(COLOR_BORDER, ng));
    hudDrawAaText(canvas, FONT_UI_SUB, "N", cx, cy - R + 3,
                  hudCol(COLOR_GRAY, ng), COLOR_BG, 1);
    char scBuf[16];
    snprintf(scBuf, sizeof(scBuf), rangeM >= 10.0f ? "%.0fm" : "%.1fm",
             (double)rangeM);
    hudDrawAaText(canvas, FONT_UI_SUB, scBuf, cx - R + 2, cy + R - 10,
                  hudCol(COLOR_MUTED, ng), COLOR_PANEL, 0);

    if (rg.hAccM > 0.05f && (hs.gpsFixOk || rg.rawFixOk)) {
      int rAccPx =
          constrain((int)lroundf((rg.hAccM / rangeM) * (float)R), 2, R);
      canvas.drawCircle(cx, cy, rAccPx, hudCol(COLOR_CYAN, ng));
    }

    if (s_jitSnap.ptCount == 0) {
      hudDrawAaText(canvas, FONT_UI_SM,
                    isEs ? "ESPERANDO FIX..." : "WAITING 3D FIX...", cx, cy - 6,
                    hudCol(COLOR_AMBER, ng), COLOR_BG, 1);
    } else {
      const uint8_t cnt = s_jitSnap.ptCount;
      for (uint8_t i = 0; i < cnt; i++) {
        uint8_t idx =
            (uint8_t)((s_jitSnap.ptHead + hud_pure::GnssJitterTracker::MAX_PTS -
                       cnt + i) %
                      hud_pure::GnssJitterTracker::MAX_PTS);
        float de = (float)s_jitSnap.dEastCm[idx] * 0.01f - s_jitSnap.meanEastM;
        float dn =
            (float)s_jitSnap.dNorthCm[idx] * 0.01f - s_jitSnap.meanNorthM;
        float fx = (de / rangeM) * (float)R;
        float fy = -(dn / rangeM) * (float)R;
        float dPx = hypotf(fx, fy);
        if (dPx > (float)(R - 2)) {
          float s = (float)(R - 2) / dPx;
          fx *= s;
          fy *= s;
        }
        int px = cx + (int)lroundf(fx);
        int py = cy + (int)lroundf(fy);
        if (i + 1 == cnt) {
          canvas.fillCircle(px, py, 3, hudCol(COLOR_WHITE, ng));
          canvas.drawCircle(px, py, 4, hudCol(COLOR_AMBER, ng));
        } else {
          uint16_t dCol =
              (i * 3 < cnt) ? COLOR_GRAY
                            : ((i * 3 < cnt * 2) ? COLOR_CYAN : COLOR_EMERALD);
          canvas.fillCircle(px, py, 2, hudCol(dCol, ng));
        }
      }
      canvas.drawFastHLine(cx - 4, cy, 9, hudCol(COLOR_AMBER, ng));
      canvas.drawFastVLine(cx, cy - 4, 9, hudCol(COLOR_AMBER, ng));
    }

    // Jitter Stats + Reset button (x=198..296)
    char jBuf[24];
    hudDrawAaText(canvas, FONT_UI_SM, "JITTER", 200, 188,
                  hudCol(COLOR_CYAN, ng), COLOR_PANEL, 0);
    snprintf(jBuf, sizeof(jBuf), "CEP50 %.2fm", (double)s_jitSnap.cep50M);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, jBuf, 94), jBuf, 200, 212,
                  hudCol(COLOR_EMERALD, ng), COLOR_PANEL, 0);
    snprintf(jBuf, sizeof(jBuf), "R95   %.2fm", (double)s_jitSnap.r95M);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, jBuf, 94), jBuf, 200, 234,
                  hudCol(COLOR_CYAN, ng), COLOR_PANEL, 0);
    snprintf(jBuf, sizeof(jBuf), "RMS   %.2fm", (double)s_jitSnap.rmsM);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, jBuf, 94), jBuf, 200, 256,
                  hudCol(COLOR_WHITE, ng), COLOR_PANEL, 0);
    snprintf(jBuf, sizeof(jBuf), "MAX   %.2fm", (double)s_jitSnap.maxRadM);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, jBuf, 94), jBuf, 200, 278,
                  hudCol(COLOR_AMBER, ng), COLOR_PANEL, 0);
    snprintf(jBuf, sizeof(jBuf), "PTS   %u", (unsigned)s_jitSnap.ptCount);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, jBuf, 94), jBuf, 200, 300,
                  hudCol(COLOR_GRAY, ng), COLOR_PANEL, 0);
    if (rg.monRfValid) {
      const uint16_t rfCol = hudCol(
          (rg.rfJamState >= 3U || rg.rfJamInd >= 120U)
              ? COLOR_RED
              : ((rg.rfJamState >= 2U || rg.rfJamInd >= 60U) ? COLOR_AMBER
                                                             : COLOR_EMERALD),
          ng);
      snprintf(jBuf, sizeof(jBuf), "RF J:%u N:%u", (unsigned)rg.rfJamInd,
               (unsigned)rg.rfNoisePerMS);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, jBuf, 94), jBuf, 200,
                    318, rfCol, COLOR_PANEL, 0);
      snprintf(jBuf, sizeof(jBuf), "AGC %u", (unsigned)rg.rfAgcCnt);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, jBuf, 94), jBuf, 200,
                    335, hudCol(COLOR_CYAN, ng), COLOR_PANEL, 0);
    }
    canvas.fillRoundRect(202, 354, 92, 28, 5, hudCol(COLOR_AMBER_BG, ng));
    canvas.drawRoundRect(202, 354, 92, 28, 5, hudCol(COLOR_AMBER, ng));
    hudDrawAaText(canvas, FONT_UI_SM, "[RST]", 248, 362,
                  hudCol(COLOR_AMBER, ng), hudCol(COLOR_AMBER_BG, ng), 1);

    // Right Card (x=308, y=178, w=282, h=212): HDOP Quality & 60s Trend
    canvas.fillRoundRect(308, 178, 282, 212, 6, COLOR_PANEL);
    canvas.drawRoundRect(308, 178, 282, 212, 6, hudCol(COLOR_BORDER, ng));
    static const char *const kTierNames[5] = {"IDEAL", "EXCEL", "GOOD", "MOD",
                                              "POOR"};
    const char *tierNm = kTierNames[min<uint8_t>(4U, hTier)];
    const uint16_t tierBg = hudCol(
        (hTier <= 1)
            ? COLOR_EMERALD_BG
            : ((hTier == 2) ? COLOR_CYAN_BG
                            : ((hTier == 3) ? COLOR_AMBER_BG : COLOR_RED_BG)),
        ng);
    hudDrawAaText(canvas, FONT_UI_SUB, "HDOP", 318, 190, hudCol(COLOR_GRAY, ng),
                  COLOR_PANEL, 0);
    char hValBuf[16];
    snprintf(hValBuf, sizeof(hValBuf), "%.2f", (double)hs.hdop);
    hudDrawAaText(canvas, FONT_UI_LG, hValBuf, 364, 184, hTierCol, COLOR_PANEL,
                  0);
    canvas.fillRoundRect(494, 184, 86, 22, 4, tierBg);
    canvas.drawRoundRect(494, 184, 86, 22, 4, hTierCol);
    hudDrawAaText(canvas, FONT_UI_SUB, tierNm, 537, 190, hTierCol, tierBg, 1);

    // Segmented HDOP gauge bar (0.5..5.0 across x=318..580, w=262)
    const int gx0 = 318, gw = 262, gy0 = 214;
    const int seg1 = (int)lroundf(((1.5f - 0.5f) / 4.5f) * (float)gw);
    const int seg2 = (int)lroundf(((2.0f - 0.5f) / 4.5f) * (float)gw);
    const int seg3 = (int)lroundf(((3.5f - 0.5f) / 4.5f) * (float)gw);
    canvas.fillRect(gx0, gy0, seg1, 8, hudCol(COLOR_EMERALD, ng));
    canvas.fillRect(gx0 + seg1, gy0, seg2 - seg1, 8, hudCol(COLOR_CYAN, ng));
    canvas.fillRect(gx0 + seg2, gy0, seg3 - seg2, 8, hudCol(COLOR_AMBER, ng));
    canvas.fillRect(gx0 + seg3, gy0, gw - seg3, 8, hudCol(COLOR_RED, ng));
    const float hNorm = constrain((hs.hdop - 0.5f) / 4.5f, 0.0f, 1.0f);
    const int needleX = gx0 + (int)lroundf(hNorm * (float)(gw - 2));
    canvas.fillRect(needleX, gy0 - 3, 3, 14, hudCol(COLOR_WHITE, ng));
    hudDrawAaText(canvas, FONT_UI_SUB, "0.5", gx0, gy0 + 13,
                  hudCol(COLOR_MUTED, ng), COLOR_PANEL, 0);
    hudDrawAaText(canvas, FONT_UI_SUB, "1.5", gx0 + seg1, gy0 + 13,
                  hudCol(COLOR_MUTED, ng), COLOR_PANEL, 1);
    hudDrawAaText(canvas, FONT_UI_SUB, "2.0", gx0 + seg2, gy0 + 13,
                  hudCol(COLOR_MUTED, ng), COLOR_PANEL, 1);
    hudDrawAaText(canvas, FONT_UI_SUB, "3.5", gx0 + seg3, gy0 + 13,
                  hudCol(COLOR_MUTED, ng), COLOR_PANEL, 1);
    hudDrawAaText(canvas, FONT_UI_SUB, "5+", gx0 + gw, gy0 + 13,
                  hudCol(COLOR_MUTED, ng), COLOR_PANEL, 2);

    // 2x2 DOP Component Mini Bars (y=246..296)
    auto drawDopBar = [&](int bx, int by, int bw, const char *tag, float val) {
      uint8_t dtier = hud_pure::GnssJitterTracker::hdopQualityTier(val);
      uint16_t dcol = hudCol(
          (dtier <= 1)
              ? COLOR_EMERALD
              : ((dtier == 2) ? COLOR_CYAN
                              : ((dtier == 3) ? COLOR_AMBER : COLOR_RED)),
          ng);
      char dTxt[18];
      snprintf(dTxt, sizeof(dTxt), "%s %.2f", tag, (double)min(99.9f, val));
      hudDrawAaText(canvas, FONT_UI_SUB, dTxt, bx, by, dcol, COLOR_PANEL, 0);
      canvas.fillRoundRect(bx, by + 13, bw, 7, 2, hudCol(COLOR_BG, ng));
      int fillW = constrain(
          (int)lroundf((min(5.0f, max(0.0f, val)) / 5.0f) * (float)bw), 0, bw);
      if (fillW > 0) {
        canvas.fillRoundRect(bx, by + 13, fillW, 7, 2, dcol);
      }
    };
    drawDopBar(318, 246, 124, "HDOP", hs.hdop);
    drawDopBar(456, 246, 124, "VDOP", rg.vdop);
    drawDopBar(318, 274, 124, "PDOP", rg.pdop);
    drawDopBar(456, 274, 124, "GDOP", rg.gdop);

    // 60s Rolling Sparkline Chart (x=318, y=322, w=262, h=60)
    hudDrawAaText(canvas, FONT_UI_SUB, "60s HDOP / hAcc", 318, 306,
                  hudCol(COLOR_GRAY, ng), COLOR_PANEL, 0);
    char rngBuf[24];
    snprintf(rngBuf, sizeof(rngBuf), "%.2f..%.2f", (double)s_jitSnap.hdopMin,
             (double)s_jitSnap.hdopMax);
    hudDrawAaText(canvas, FONT_UI_SUB, rngBuf, 580, 306, hTierCol, COLOR_PANEL,
                  2);

    const int sx0 = 318, sy0 = 322, sw = 262, sh = 60;
    canvas.fillRect(sx0, sy0, sw, sh, hudCol(COLOR_BG, ng));
    canvas.drawRect(sx0, sy0, sw, sh, hudCol(COLOR_BORDER, ng));
    const int yRef1 = sy0 + sh - (int)lroundf((1.0f / 5.0f) * (float)(sh - 2));
    const int yRef2 = sy0 + sh - (int)lroundf((2.0f / 5.0f) * (float)(sh - 2));
    canvas.drawFastHLine(sx0 + 1, yRef1, sw - 2, hudCol(COLOR_DARK_GRAY, ng));
    canvas.drawFastHLine(sx0 + 1, yRef2, sw - 2, hudCol(COLOR_BORDER, ng));

    if (s_jitSnap.histCount >= 2) {
      const uint8_t hc = s_jitSnap.histCount;
      int prevX = -1, prevYh = -1, prevYa = -1;
      for (uint8_t i = 0; i < hc; i++) {
        uint8_t idx =
            (uint8_t)((s_jitSnap.histHead +
                       hud_pure::GnssJitterTracker::MAX_HIST - hc + i) %
                      hud_pure::GnssJitterTracker::MAX_HIST);
        float hv = (float)s_jitSnap.hdopHistX100[idx] * 0.01f;
        float av = (float)s_jitSnap.hAccHistCm[idx] * 0.01f;
        int px = sx0 + 2 +
                 (int)lroundf(((float)i / (float)(hc - 1)) * (float)(sw - 4));
        int yh =
            sy0 + sh - 2 -
            constrain((int)lroundf((min(5.0f, hv) / 5.0f) * (float)(sh - 4)), 0,
                      sh - 4);
        int ya =
            sy0 + sh - 2 -
            constrain((int)lroundf((min(10.0f, av) / 10.0f) * (float)(sh - 4)),
                      0, sh - 4);
        if (prevX >= 0) {
          canvas.drawLine(prevX, prevYa, px, ya, hudCol(COLOR_CYAN, ng));
          canvas.drawLine(prevX, prevYh, px, yh, hTierCol);
        }
        prevX = px;
        prevYh = yh;
        prevYa = ya;
      }
    }
  }

  // Bottom Control Bar (y=396..444): AUTO | 10Hz ACQ | 18Hz DRV | BACK
  struct RateBtn {
    int x, w;
    const char *lbl;
    bool active;
    uint16_t fg, bg;
  };
  const RateBtn rBtns[4] = {
      {10, 138, "AUTO (10/18)", hs.gnssRateMode == GNSS_RATE_AUTO,
       COLOR_EMERALD, COLOR_EMERALD_BG},
      {156, 138, "MAN 10Hz ACQ", hs.gnssRateMode == GNSS_RATE_10HZ, COLOR_CYAN,
       COLOR_CYAN_BG},
      {302, 138, "MAN 18Hz DRV", hs.gnssRateMode == GNSS_RATE_18HZ, COLOR_AMBER,
       COLOR_AMBER_BG},
      {448, 142, isEs ? "VOLVER" : "BACK", false, COLOR_WHITE, COLOR_PANEL}};
  for (int i = 0; i < 4; i++) {
    uint16_t fg = hudCol(rBtns[i].fg, ng);
    uint16_t bg = hudCol(rBtns[i].active ? rBtns[i].bg : COLOR_PANEL, ng);
    uint16_t brd = hudCol(rBtns[i].active ? rBtns[i].fg : COLOR_BORDER, ng);
    canvas.fillRoundRect(rBtns[i].x, 396, rBtns[i].w, 46, 6, bg);
    canvas.drawRoundRect(rBtns[i].x, 396, rBtns[i].w, 46, 6, brd);
    hudDrawAaText(canvas,
                  hudPickFitFont(FONT_UI_SM, rBtns[i].lbl, rBtns[i].w - 10),
                  rBtns[i].lbl, rBtns[i].x + rBtns[i].w / 2, 413, fg, bg, 1);
  }
}

void renderBootPostScreen(const HUDState &hs, bool earlyInit) {
  if (!s_canvasReady)
    return;
  const bool ng = hs.nightStageOn;
  const uint32_t nowMs = millis();

  struct BootPostTile {
    HwDeviceIconId icon;
    const char *label;
    uint8_t state; // 0=OK, 1=PROBING, 2=WARN, 3=FAULT
    bool faultStyle;
    char sub[18];
  };

  const char *sysLbl = "SYS";
  char sysSub[24] = "";
  uint8_t sysSt = 0;
  bool sysFault = false;
  if (earlyInit) {
    sysSt = 1;
  } else if (!HUD_TESTING_DISABLE_ERRORS && !hs.faultBannerDismissed) {
    sysSt = 2;
    sysFault = true;
    sysLbl = (hs.lastResetReason == ESP_RST_BROWNOUT)
                 ? "BRN"
                 : ((hs.lastResetReason == ESP_RST_PANIC) ? "PNC" : "WDT");
    snprintf(sysSub, sizeof(sysSub), "W%u B%u P%u", (unsigned)hs.wdtResetCount,
             (unsigned)hs.brownoutCount, (unsigned)hs.panicResetCount);
  }

  BootPostTile tiles[6] = {
      {HW_ICON_IMU, "IMU", (uint8_t)(earlyInit ? 1 : (hs.imuOnline ? 0 : 3)),
       false, ""},
      {HW_ICON_GNSS, "GNSS",
       (uint8_t)(earlyInit
                     ? 1
                     : (hs.ubloxOnline ? 0 : (hs.gnssBootProbeDone ? 3 : 1))),
       (!earlyInit && hs.gnssBootProbeDone && !hs.ubloxOnline), ""},
      {HW_ICON_FLASH, (!earlyInit && hs.storageFullWarn) ? "FULL" : "FLASH",
       (uint8_t)(earlyInit
                     ? 1
                     : (!hs.littleFsOk ? 3 : (hs.storageFullWarn ? 2 : 0))),
       false, ""},
      {HW_ICON_AUDIO, "AUDIO",
       (uint8_t)((earlyInit || !hs.audioProbeDone) ? 1 : (hs.audioOk ? 0 : 3)),
       false, ""},
      {HW_ICON_PMU,
       (!earlyInit && hs.pmicNtcFault && !hs.pmicLiveFault) ? "NTC" : "PMU",
       (uint8_t)(earlyInit ? 1
                           : ((hs.pmicLiveFault || hs.pmicNtcFault) ? 3 : 0)),
       false, ""},
      {HW_ICON_SYS, sysLbl, sysSt, sysFault, ""},
  };
  if (!earlyInit && hs.ubloxOnline) {
    strlcpy(tiles[1].sub, "OK", sizeof(tiles[1].sub));
  } else if (!earlyInit && hs.gnssBootProbeDone && !hs.ubloxOnline) {
    strlcpy(tiles[1].sub, "FAIL", sizeof(tiles[1].sub));
  } else {
    strlcpy(tiles[1].sub, "...", sizeof(tiles[1].sub));
  }
  strlcpy(tiles[5].sub, sysSub, sizeof(tiles[5].sub));

  bool hasAnyFault = false;
  bool anyProbing = earlyInit;
  for (int i = 0; i < 6; i++) {
    if (tiles[i].state >= 2 && !HUD_TESTING_DISABLE_ERRORS)
      hasAnyFault = true;
    if (tiles[i].state == 1)
      anyProbing = true;
  }

  canvas.fillScreen(COLOR_BG);

  // Header Symbol + Brand Title (y=14..136)
  const int cx = SCREEN_WIDTH / 2;
  const int icy = 54;
  {
    const uint16_t cEm =
        hudCol(anyProbing ? COLOR_CYAN : COLOR_EMERALD_BRIGHT, ng);
    canvas.fillSmoothCircle(cx, icy, 32, cEm);
    canvas.fillSmoothCircle(cx, icy, 24, COLOR_BG);
    canvas.fillRect(cx - 11, icy - 35, 22, 22, COLOR_BG);
    canvas.fillRoundRect(cx - 4, icy - 38, 8, 28, 4, cEm);
  }
  hudDrawAaText(canvas, FONT_UI_XL, "RECCE HUD", cx, 102,
                hudCol(COLOR_WHITE, ng), COLOR_BG, 1);

  // 3x2 Peripheral Diagnostic Icon Grid (y=152..330)
  for (int i = 0; i < 6; i++) {
    const int col = i % 3;
    const int row = i / 3;
    const int bx = 17 + col * 192;
    const int by = 152 + row * 90;
    const int bw = 182;
    const int bh = 80;
    const BootPostTile &t = tiles[i];

    uint16_t tileBg = hudCol(COLOR_PANEL, ng);
    uint16_t tileBrd = hudCol(COLOR_BORDER, ng);
    uint16_t iconCol = hudCol(COLOR_EMERALD, ng);
    if (t.state == 0) {
      tileBg = hudCol(COLOR_EMERALD_BG, ng);
      tileBrd = hudCol(COLOR_EMERALD, ng);
      iconCol = hudCol(COLOR_EMERALD_BRIGHT, ng);
    } else if (t.state == 1) {
      tileBg = hudCol(COLOR_CYAN_BG, ng);
      tileBrd = hudCol(COLOR_CYAN, ng);
      iconCol = hudCol(COLOR_CYAN, ng);
    } else if (t.state == 2) {
      tileBg = hudCol(COLOR_AMBER_BG, ng);
      tileBrd = hudCol(COLOR_AMBER, ng);
      iconCol = hudCol(COLOR_AMBER, ng);
    } else {
      tileBg = hudCol(COLOR_RED_BG, ng);
      const bool pBrd = ((nowMs / 320UL) % 2UL) == 0;
      tileBrd = hudCol(pBrd ? COLOR_RED : COLOR_AMBER, ng);
      iconCol = hudCol(COLOR_RED, ng);
    }

    canvas.fillRoundRect(bx, by, bw, bh, 10, tileBg);
    canvas.drawRoundRect(bx, by, bw, bh, 10, tileBrd);
    if (t.state >= 3) {
      canvas.drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 9, tileBrd);
    }

    drawHwDeviceIcon(canvas, t.icon, bx + 44, by + 40, 20, iconCol, tileBg,
                     t.faultStyle);
    const int lblY = t.sub[0] ? (by + 20) : (by + 30);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, t.label, 88), t.label,
                  bx + 82, lblY, hudCol(COLOR_WHITE, ng), tileBg, 0);
    if (t.sub[0]) {
      hudDrawAaText(canvas, FONT_UI_SUB, t.sub, bx + 82, by + 49, iconCol,
                    tileBg, 0);
    }
  }

  // Bottom Progress Bar (y=372..386) — holds final green/red result squares
  // 0.5s
  {
    const bool probesReady = (hs.gnssBootProbeDone && hs.audioProbeDone);
    const float prog =
        earlyInit
            ? 0.28f
            : (probesReady ? 1.0f
                           : constrain(hs.bootPhaseSec / 0.65f, 0.28f, 0.92f));
    const int barX = 110, barY = 372, barW = 380, barH = 14;
    canvas.fillRoundRect(barX, barY, barW, barH, 7, hudCol(COLOR_PANEL, ng));
    canvas.drawRoundRect(barX, barY, barW, barH, 7,
                         hudCol(hasAnyFault ? COLOR_RED : COLOR_BORDER, ng));
    const int fillW = max(14, (int)lroundf((float)(barW - 4) * prog));
    const uint16_t fillCol =
        hudCol(hasAnyFault ? COLOR_RED
                           : (anyProbing ? COLOR_CYAN : COLOR_EMERALD_BRIGHT),
               ng);
    canvas.fillRoundRect(barX + 2, barY + 2, fillW, barH - 4, 5, fillCol);
  }

  // Bottom Status Strip (y=412..436): FS % | BAT % | BUILD_TAG
  drawHudStatusStrip(hs, 412, 24, COLOR_BG);
}

void pushSimpleBootIconSplash() {
  if (!s_canvasReady)
    return;
  renderBootPostScreen(S, true);

  uint8_t oledPct = constrain(S.scrBrightPct, (uint8_t)5, (uint8_t)100);
  s_pendingAmoledBrt = (uint8_t)constrain(
      (int)lroundf((float)oledPct * 255.0f / 100.0f), 13, 255);
  s_canvasHasLiveFrame = true;
  pushCanvasToAmoled();
}

void stepBootPowerPhaseLocked(float dt) {
  static float s_bootPostDoneSec = 0.0f;
  if (S.powerPhase == PHASE_BOOT) {
    S.bootPhaseSec += dt;
    const bool probesDone =
        (S.gnssBootProbeDone && S.audioProbeDone) || (S.bootPhaseSec >= 4.50f);
    if (probesDone) {
      s_bootPostDoneSec += dt;
    } else {
      s_bootPostDoneSec = 0.0f;
    }
    const bool hasBootHwFault =
        (!HUD_TESTING_DISABLE_ERRORS && hudCalcHwWarnMask(S) != 0);
    const float postHoldSec = hasBootHwFault ? 2.00f : 1.10f;
    const float postMaxSec = hasBootHwFault ? 6.00f : 5.20f;
    if ((probesDone && s_bootPostDoneSec >= postHoldSec) ||
        S.bootPhaseSec >= postMaxSec) {
      s_bootPostDoneSec = 0.0f;
      S.powerPhase = PHASE_RUN;
      S.faultBannerDismissed = true;
    }
  } else {
    s_bootPostDoneSec = 0.0f;
    if (!S.faultBannerDismissed) {
      S.faultBannerDismissed = true;
    }
    if (S.powerPhase == PHASE_GNSS_ACQ) {
      S.powerPhase = PHASE_RUN;
    } else if (S.powerPhase == PHASE_LOCK_FLASH) {
      S.lockFlashSec += dt;
      if (S.lockFlashSec >= 0.50f) {
        S.powerPhase = PHASE_RUN;
      }
    }
  }
}

bool noteUserActivityResetTimeoutLocked() {
  hud_pure::ChargePopupState chgSt = hudGetChargePopupSnap();
  const bool swallowed =
      hud_pure::onChargeUserActivity(chgSt, S.screenTimedOut, S.screenIdleSec);
  hudSetChargePopupSnap(chgSt);
  return swallowed;
}

void stepScreenTimeoutLocked(float dt, bool fingerDragging) {
  const uint32_t nowMs = millis();
  const float tmoSec =
      (float)constrain((int)g_granularCfg.screenTimeoutSec, 30, 300);
  hud_pure::ChargePopupState chgSt = hudGetChargePopupSnap();
  const bool handledChg = hud_pure::stepChargePopupExpiry(
      chgSt, nowMs, S.screenTimedOut, S.screenIdleSec);
  hudSetChargePopupSnap(chgSt);
  if (handledChg) {
    return;
  }
  if (hudIsTransferUiActive(nowMs)) {
    S.screenIdleSec = 0.0f;
    S.screenTimedOut = false;
    return;
  }
  if (S.screenSleepMode == SCR_SLEEP_OFF) {
    S.screenIdleSec = 0.0f;
    S.screenTimedOut = false;
    return;
  }
  const bool keepAwake =
      (S.powerPhase != PHASE_RUN) || (S.runState == STATE_RUNNING) ||
      (S.runState == STATE_STAGING_COUNTDOWN) ||
      ((S.screenSleepMode == SCR_SLEEP_DRIVE_5K) && (S.speedKph > 5.0f)) ||
      S.isLogging || S.recce.active || S.gpsDebugOpen || (s_imuCalStep > 0) ||
      S.ignSleepActive || S.alarmPopupVisible || (S.resultsTimerSec > 0.0f) ||
      (S.shiftTestTimerSec > 0.0f) || (S.ledTestTimerSec > 0.0f) ||
      (S.thermalStressSec > 0.0f) || (S.ledPreviewTimerSec > 0.0f) ||
      (s_touchCalStep > 0) || fingerDragging;

  if (keepAwake) {
    S.screenIdleSec = 0.0f;
    S.screenTimedOut = false;
    return;
  }
  S.screenIdleSec = min(tmoSec, S.screenIdleSec + dt);
  if (S.screenIdleSec >= tmoSec) {
    S.screenTimedOut = true;
  }
}

// ============================================================================
// FIRMWARE UPDATING / USB BOOTLOADER SCREEN (LATCHED INTO AMOLED GRAM)
// ============================================================================
static void renderFirmwareUpdatingScreen(bool isEs) {
  if (!s_canvasReady)
    return;
  const uint16_t bg = PAL_BG;
  const uint16_t surf = PAL_SURFACE;
  const uint16_t cyn = COLOR_CYAN;
  const uint16_t amb = PAL_AMBER;
  const uint16_t wht = PAL_PRIMARY;
  const uint16_t mut = PAL_MUTED;

  canvas.fillScreen(bg);
  canvas.drawRoundRect(12, 12, SCREEN_WIDTH - 24, SCREEN_HEIGHT - 24, 14, cyn);
  canvas.drawRoundRect(13, 13, SCREEN_WIDTH - 26, SCREEN_HEIGHT - 26, 13, cyn);

  // Centered Download / Firmware Flash Icon (cx=300, cy=108)
  const int cx = SCREEN_WIDTH / 2;
  const int icy = 104;
  canvas.fillSmoothCircle(cx, icy, 48, COLOR_CYAN_BG);
  canvas.drawCircle(cx, icy, 48, cyn);
  canvas.drawCircle(cx, icy, 47, cyn);
  // Downward arrow shaft + head
  canvas.fillRoundRect(cx - 8, icy - 26, 16, 30, 3, cyn);
  canvas.fillTriangle(cx, icy + 22, cx - 22, icy, cx + 22, icy, cyn);
  // Bottom tray bar
  canvas.fillRoundRect(cx - 26, icy + 26, 52, 7, 3, wht);

  // Main Titles
  const char *ttl = isEs ? "ACTUALIZANDO" : "UPDATING";
  const char *sub =
      isEs ? "FIRMWARE · BOOTLOADER USB" : "FIRMWARE · USB BOOTLOADER";
  hudDrawAaText(canvas, FONT_NUM_SM, ttl, cx, 174, wht, bg, 1);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_XL, sub, 540), sub, cx, 234, cyn,
                bg, 1);

  // Visual Flash Progress Bar (y=292..314)
  canvas.fillRoundRect(70, 292, 460, 22, 8, surf);
  canvas.drawRoundRect(70, 292, 460, 22, 8, cyn);
  for (int sx = 76; sx < 516; sx += 28) {
    canvas.fillRoundRect(sx, 296, 18, 14, 4, cyn);
  }

  // Warning Pill (y=346..406)
  canvas.fillRoundRect(56, 346, 488, 58, 10, COLOR_AMBER_BG);
  canvas.drawRoundRect(56, 346, 488, 58, 10, amb);
  const char *warn1 =
      isEs ? "NO DESCONECTAR CABLE USB" : "DO NOT UNPLUG USB CABLE";
  const char *warn2 = isEs ? "REINICIO AUTOMÁTICO AL FINALIZAR"
                           : "AUTO REBOOT WHEN FLASH COMPLETES";
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_LG, warn1, 468), warn1, cx, 355,
                amb, COLOR_AMBER_BG, 1);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, warn2, 468), warn2, cx, 384,
                mut, COLOR_AMBER_BG, 1);
}

void enterFirmwareUpdateBootloader() {
  static bool s_entering = false;
  if (s_entering)
    return;
  s_entering = true;

  bool isEs = false;
  bool wasTimedOut = false;
  if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
    isEs = (S.uiLang == LANG_ES);
    wasTimedOut = S.screenTimedOut;
    S.screenTimedOut = false;
    S.powerPhase = PHASE_SLEEP;
    xSemaphoreGive(xDataMutex);
  } else {
    S.powerPhase = PHASE_SLEEP;
  }

  // Park Core 0 Sensor200Hz cleanly before flushing LittleFS & restarting into
  // ROM bootloader so flash writes can never be interrupted mid-erase.
  s_sleepPhaseFlag.store(true, std::memory_order_release);
  if (hCore1FsBgTask) {
    xTaskNotifyGive(hCore1FsBgTask);
  }
  AudioEngine::instance().stopAll();
  const uint32_t parkT0 = millis();
  while ((millis() - parkT0) < 400UL) {
    const bool sensorDone =
        !hSensorTask || s_sensorParked.load(std::memory_order_acquire);
    const bool fsBgDone =
        !hCore1FsBgTask || s_fsBgParked.load(std::memory_order_acquire);
    if (sensorDone && fsBgDone)
      break;
    esp_task_wdt_reset();
    vTaskDelay(pdMS_TO_TICKS(10));
  }

  TelemetryLogger::instance().closeFile();
  TrackSessionManager::instance().flushSyncBeforeSleep();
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
  if (s_saveSettingsReq.exchange(false, std::memory_order_acq_rel)) {
    saveSettingsNvs();
  }
  if (s_backupCfgFsReq.exchange(false, std::memory_order_release)) {
    (void)saveCalibrationBackupToLittleFs(false);
  }

  // Wake panel if dimmed/asleep and latch the Updating screen into RM690B0 GRAM
  if (wasTimedOut) {
    DisplayFastEngine::instance().waitIdle();
    amoled.disp_wakeup();
    delay(120);
  }
  s_pendingAmoledBrt = 220;
  DisplayFastEngine::instance().waitIdle();
  DisplayFastEngine::instance().invalidateBrightness();
  DisplayFastEngine::instance().requestFullRefresh();
  renderFirmwareUpdatingScreen(isEs);
  pushCanvasToAmoled();
  DisplayFastEngine::instance().waitIdle();

  // Steady cyan perimeter LEDs so update mode is visible from across the car
  ledBus.setBrightness(96);
  for (int i = 0; i < TOTAL_LEDS; i++) {
    leds[i] = HudRgb(0, 180, 255);
  }
  ledBus.show();

  Serial.println("[USB] Updating screen latched -> entering ROM bootloader...");
  Serial.flush();
  delay(80);
#if !ARDUINO_USB_MODE && ARDUINO_USB_CDC_ON_BOOT
  usb_persist_restart(RESTART_BOOTLOADER);
#else
  esp_restart();
#endif
}

void renderHudToast(const HUDState &hs) {
  if (!hs.toastText[0] || millis() >= hs.toastExpireMs)
    return;
  const bool ng = hs.nightStageOn;
  const uint16_t tBg = hudCol(hs.toastColor, ng);
  const HudAaFont &tf = hudPickFitFont(FONT_UI_MD, hs.toastText, 412);
  const int tw = constrain(hudTextWidth(tf, hs.toastText) + 32, 136, 444);
  const int tx = (SCREEN_WIDTH - tw) / 2;
  const int ty = 408, th = 32;
  canvas.fillRoundRect(tx, ty, tw, th, 8, tBg);
  canvas.drawRoundRect(tx, ty, tw, th, 8, hudCol(PAL_PRIMARY, ng));
  hudDrawAaText(canvas, tf, hs.toastText, SCREEN_WIDTH / 2,
                ty + (th - (int)tf.capHeight) / 2, COLOR_BG, tBg, 1);
}

void renderSevereAlertOverlay(const HUDState &hs,
                                     const HudSevereAlertState &al,
                                     uint32_t nowMs) {
  const bool ng = hs.nightStageOn;
  const bool isEs = (hs.uiLang == LANG_ES);
  const bool strobeHi = ((nowMs / 160UL) % 2UL) == 0;

  const uint16_t accent = hudCol(al.accentCol, ng);
  const uint16_t bgFill =
      hudCol((al.accentCol == COLOR_AMBER) ? COLOR_AMBER_BG : COLOR_RED_BG, ng);
  const uint16_t borderCol = strobeHi ? hudCol(COLOR_WHITE, ng) : accent;

  canvas.fillScreen(bgFill);

  // Thick pulsing full-screen frame (10 px)
  for (int t = 0; t < 10; t++) {
    canvas.drawRect(t, t, SCREEN_WIDTH - 2 * t, SCREEN_HEIGHT - 2 * t,
                    borderCol);
  }

  // Top header ribbon
  canvas.fillRect(10, 10, SCREEN_WIDTH - 20, 48, accent);
  char hdrBuf[40];
  if (s_alarmDemoLoopOn) {
    snprintf(hdrBuf, sizeof(hdrBuf),
             isEs ? "! DEMO ALERTA %u/%u !" : "! ALARM DEMO %u/%u !",
             (unsigned)(s_alarmDemoStep + 1U), (unsigned)ALARM_DEMO_STEP_COUNT);
  } else {
    snprintf(hdrBuf, sizeof(hdrBuf), "%s",
             isEs ? "! ALERTA CRÍTICA !" : "! SEVERE WARNING !");
  }
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_LG, hdrBuf, 540), hdrBuf,
                SCREEN_WIDTH / 2, 10 + (48 - (int)FONT_UI_LG.capHeight) / 2,
                hudCol(COLOR_WHITE, ng), accent, 1);

  // Large centered vector icon
  const int icx = SCREEN_WIDTH / 2;
  const int icy = 148;
  const uint16_t icFg = hudCol(COLOR_WHITE, ng);
  if (al.iconKind == SEVERE_ICON_GNSS) {
    drawHwDeviceIcon(canvas, HW_ICON_GNSS, icx, icy, 38, icFg, bgFill, true);
    canvas.drawLine(icx - 42, icy + 36, icx + 42, icy - 36, accent);
    canvas.drawLine(icx - 41, icy + 36, icx + 43, icy - 36, accent);
    canvas.drawLine(icx - 40, icy + 36, icx + 44, icy - 36, accent);
  } else if (al.iconKind == SEVERE_ICON_FLASH) {
    drawHwDeviceIcon(canvas, HW_ICON_FLASH, icx, icy, 38, icFg, bgFill, true);
  } else if (al.iconKind == SEVERE_ICON_BATT) {
    drawHwDeviceIcon(canvas, HW_ICON_PMU, icx, icy, 38, icFg, bgFill, true);
  } else if (al.iconKind == SEVERE_ICON_TRACK) {
    drawHwWarnTriangle(canvas, icx, icy, 40, accent, bgFill);
    canvas.drawCircle(icx, icy + 2, 48, borderCol);
    canvas.drawCircle(icx, icy + 2, 49, borderCol);
  } else {
    drawHwWarnTriangle(canvas, icx, icy, 40, accent, bgFill);
  }

  // Main title + subtitle
  static const HudAaFont *const titleFonts[] = {&FONT_UI_XL, &FONT_UI_LG,
                                                &FONT_UI_MD};
  const HudAaFont &tf = hudPickFitFont(al.title, 540, titleFonts, 3);
  hudDrawAaText(canvas, tf, al.title, SCREEN_WIDTH / 2, 224,
                hudCol(COLOR_WHITE, ng), bgFill, 1);

  if (al.subtitle[0]) {
    static const HudAaFont *const subFonts[] = {&FONT_UI_LG, &FONT_UI_MD,
                                                &FONT_UI_SM};
    const HudAaFont &sf = hudPickFitFont(al.subtitle, 540, subFonts, 3);
    hudDrawAaText(canvas, sf, al.subtitle, SCREEN_WIDTH / 2, 286,
                  hudCol(COLOR_AMBER, ng), bgFill, 1);
  }

  // Smooth 2.0 s remaining progress bar
  const uint32_t totalMs = max<uint32_t>(1UL, al.expireMs - al.startMs);
  const uint32_t remMs =
      ((int32_t)(al.expireMs - nowMs) > 0) ? (al.expireMs - nowMs) : 0UL;
  const int barX = 60, barY = 352, barW = 480, barH = 14;
  const int fillW = (int)(((uint64_t)(barW - 4) * remMs) / totalMs);
  canvas.fillRoundRect(barX, barY, barW, barH, 5, hudCol(COLOR_BG, ng));
  canvas.drawRoundRect(barX, barY, barW, barH, 5, borderCol);
  if (fillW > 2) {
    canvas.fillRoundRect(barX + 2, barY + 2, fillW, barH - 4, 3, accent);
  }

  const char *hintTxt =
      s_alarmDemoLoopOn ? (isEs ? "TOCA PARA PARAR DEMO" : "TAP TO STOP DEMO")
                        : (isEs ? "TOCA PARA CERRAR" : "TAP TO DISMISS");
  hudDrawAaText(canvas, FONT_UI_SM, hintTxt, SCREEN_WIDTH / 2, 390,
                hudCol(COLOR_WHITE, ng), bgFill, 1);
}

void renderLapSyncMarkerOverlay(const HUDState &hs, uint32_t nowMs) {
  if (hs.menuOpen || hs.powerPhase != PHASE_RUN)
    return;
  char code[20] = "";
  if (!hudGetLapSyncMarkerSnapshot(nowMs, code, sizeof(code)))
    return;
  portENTER_CRITICAL(&hudFastMux());
  if (s_lapSyncShownFrames < 250U)
    s_lapSyncShownFrames++;
  portEXIT_CRITICAL(&hudFastMux());
  // High-contrast optical slate pill centered at top for camera frame sync
  const HudAaFont &f = FONT_UI_MD;
  const int pw = constrain(hudTextWidth(f, code) + 28, 148, 224);
  const int ph = 32;
  const int px = (SCREEN_WIDTH - pw) / 2;
  const int py = 6;
  canvas.fillRoundRect(px - 2, py - 2, pw + 4, ph + 4, 7, COLOR_CYAN);
  canvas.fillRoundRect(px, py, pw, ph, 5, COLOR_WHITE);
  canvas.drawRoundRect(px, py, pw, ph, 5, COLOR_BG);
  canvas.drawRoundRect(px + 1, py + 1, pw - 2, ph - 2, 4, COLOR_BG);
  hudDrawAaText(canvas, f, code, px + pw / 2,
                py + (ph - (int)f.capHeight) / 2, COLOR_BG, COLOR_WHITE, 1);
}

void drawTransferOverlayCard(const HUDState &hs, const HudXferUiSnap &xf,
                                    uint32_t nowMs) {
  const bool ng = hs.nightStageOn;
  const bool isEs = (hs.uiLang == LANG_ES);
  const bool isUsb =
      (xf.kind == XFER_UI_USB_RX || xf.kind == XFER_UI_USB_TX);
  const bool isRx =
      (xf.kind == XFER_UI_USB_RX || xf.kind == XFER_UI_BLE_RX);

  uint16_t accent = hudCol(COLOR_CYAN, ng);
  if (xf.doneOk)
    accent = hudCol(COLOR_EMERALD_BRIGHT, ng);
  else if (xf.doneErr)
    accent = hudCol(COLOR_RED, ng);
  else if (xf.saving)
    accent = hudCol(COLOR_AMBER, ng);

  const uint16_t cardBg = hudCol(COLOR_PANEL, ng);
  const int cx = 42, cy = 86, cw = 516, ch = 276;
  canvas.fillRoundRect(cx, cy, cw, ch, 16, cardBg);
  canvas.drawRoundRect(cx, cy, cw, ch, 16, accent);
  canvas.drawRoundRect(cx + 1, cy + 1, cw - 2, ch - 2, 15, accent);

  // Top transport pill
  const char *busTag = isUsb ? "USB SERIAL" : "BLE SYNC";
  canvas.fillRoundRect(SCREEN_WIDTH / 2 - 68, cy + 16, 136, 26, 13, COLOR_BG);
  canvas.drawRoundRect(SCREEN_WIDTH / 2 - 68, cy + 16, 136, 26, 13, accent);
  hudDrawAaText(canvas, FONT_UI_SUB, busTag, SCREEN_WIDTH / 2, cy + 23, accent,
                COLOR_BG, 1);

  // Main state title
  const char *title = nullptr;
  if (xf.doneOk) {
    title = isEs ? "DESCARGA COMPLETA" : "TRANSFER COMPLETE";
  } else if (xf.doneErr) {
    title = isEs ? "ERROR TRANSFERENCIA" : "TRANSFER ERROR";
  } else if (xf.saving) {
    title = isEs ? "GUARDANDO EN FLASH..." : "SAVING TO FLASH...";
  } else if (isRx) {
    title = isEs ? "DESCARGANDO PISTA..." : "DOWNLOADING TRACK...";
  } else {
    title = isEs ? "ENVIANDO DATOS..." : "SENDING DATA...";
  }
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_XL, title, cw - 40), title,
                SCREEN_WIDTH / 2, cy + 58, hudCol(COLOR_WHITE, ng), cardBg, 1);

  // File name
  const char *fn = xf.fileName[0] ? xf.fileName : "track.json";
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, fn, cw - 48), fn,
                SCREEN_WIDTH / 2, cy + 114, accent, cardBg, 1);

  // Progress bar
  const int bx = cx + 34, by = cy + 156, bw = cw - 68, bh = 24;
  canvas.fillRoundRect(bx, by, bw, bh, 12, COLOR_BG);
  canvas.drawRoundRect(bx, by, bw, bh, 12, hudCol(COLOR_BORDER, ng));
  if (xf.bytesTotal > 0 || xf.doneOk) {
    const float frac =
        xf.doneOk
            ? 1.0f
            : constrain((float)xf.bytesDone / (float)max<uint32_t>(1U, xf.bytesTotal),
                        0.0f, 1.0f);
    const int fw = max(14, (int)lroundf((float)(bw - 4) * frac));
    canvas.fillRoundRect(bx + 2, by + 2, fw, bh - 4, 10, accent);
  } else {
    // Animated indeterminate progress sweep for streaming BLE PUT
    const int segW = 110;
    const int span = max(1, bw - 4 - segW);
    const int pos = (int)((nowMs / 8UL) % (uint32_t)(span * 2));
    const int ox = (pos <= span) ? pos : (span * 2 - pos);
    canvas.fillRoundRect(bx + 2 + ox, by + 2, segW, bh - 4, 10, accent);
  }

  // Percentage + KB readout
  char statsBuf[48];
  if (xf.bytesTotal > 0) {
    const int pct =
        xf.doneOk ? 100
                  : constrain((int)lroundf((float)xf.bytesDone * 100.0f /
                                           (float)xf.bytesTotal),
                              0, 100);
    snprintf(statsBuf, sizeof(statsBuf), "%d%% · %.1f / %.1f KB", pct,
             (double)xf.bytesDone / 1024.0, (double)xf.bytesTotal / 1024.0);
  } else if (xf.bytesDone > 0) {
    snprintf(statsBuf, sizeof(statsBuf), "%.1f KB",
             (double)xf.bytesDone / 1024.0);
  } else {
    snprintf(statsBuf, sizeof(statsBuf), "%s",
             isEs ? "CONECTANDO..." : "CONNECTING...");
  }
  hudDrawAaText(canvas, FONT_UI_MD, statsBuf, SCREEN_WIDTH / 2, cy + 196,
                hudCol(COLOR_WHITE, ng), cardBg, 1);

  // Detail footer
  const char *det =
      xf.detail[0] ? xf.detail
                   : (isEs ? "No desconectes el HUD" : "Do not disconnect HUD");
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, det, cw - 48), det,
                SCREEN_WIDTH / 2, cy + 236, hudCol(COLOR_MUTED, ng), cardBg, 1);
}

void hudRenderTransferOverlayImmediate() {
  if (!s_canvasReady)
    return;
  HudXferUiSnap xf;
  const uint32_t nowMs = millis();
  if (!hudGetTransferUiSnap(nowMs, xf))
    return;
  if (S.screenTimedOut) {
    DisplayFastEngine::instance().waitIdle();
    amoled.disp_wakeup();
    delay(40);
    S.screenTimedOut = false;
    S.screenIdleSec = 0.0f;
  }
  uint8_t oledPct = constrain(S.scrBrightPct, (uint8_t)15, (uint8_t)100);
  s_pendingAmoledBrt = (uint8_t)constrain(
      (int)lroundf((float)oledPct * 255.0f / 100.0f), 38, 255);
  canvas.fillScreen(COLOR_BG);
  drawTransferOverlayCard(S, xf, nowMs);
  s_vpCache.valid = false;
  s_canvasHasLiveFrame = false;
  pushCanvasToAmoled();
  DisplayFastEngine::instance().waitIdle();
}

void drawOnChargeBannerOverlay(const HUDState &hs, uint32_t nowMs) {
  const hud_pure::ChargePopupState chgSt = hudGetChargePopupSnap();
  if (chgSt.ledOnly || !hud_pure::isChargePopupActive(chgSt, nowMs))
    return;
  const bool ng = hs.nightStageOn;
  const bool isEs = (hs.uiLang == LANG_ES);
  const bool isFull = (hs.chgStatus == 3 && hs.vbusPresent);
  // Compact top-center charging banner when plugged in while HUD is active
  const uint16_t accent =
      hudCol(isFull ? COLOR_CYAN
                    : (hs.battPct <= 20 ? COLOR_AMBER : COLOR_EMERALD_BRIGHT),
             ng);
  const int bw = 340, bh = 56;
  const int bx = (SCREEN_WIDTH - bw) / 2;
  const int by = 52;
  canvas.fillRoundRect(bx, by, bw, bh, 12, COLOR_BG);
  canvas.drawRoundRect(bx, by, bw, bh, 12, accent);
  canvas.drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 11, accent);

  // Small battery icon on left of banner
  const int ix = bx + 16, iy = by + 15, iw = 40, ih = 24;
  canvas.drawRoundRect(ix, iy, iw, ih, 4, hudCol(COLOR_WHITE, ng));
  canvas.fillRect(ix + iw, iy + 7, 4, 10, hudCol(COLOR_WHITE, ng));
  const int fw = constrain(((iw - 6) * (int)hs.battPct) / 100, 3, iw - 6);
  canvas.fillRoundRect(ix + 3, iy + 3, fw, ih - 6, 2, accent);

  char msg[40];
  snprintf(msg, sizeof(msg), "%s · %u%%",
           isFull ? (isEs ? "CARGA COMPLETA" : "BATTERY FULL")
                  : (isEs ? "CARGANDO" : "CHARGING"),
           (unsigned)hs.battPct);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, msg, bw - 82), msg,
                ix + iw + 16, by + 18, accent, COLOR_BG, 0);
}
