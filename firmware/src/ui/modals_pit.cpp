#include "../core/hud_runtime.h"


static void drawBleLogPanel(const char lines[6][64], uint8_t count, bool ng) {
  canvas.drawRect(304, 70, 286, 296, hudCol(COLOR_BORDER, ng));
  canvas.setClipRect(308, 74, 278, 288);
  for (int i = 0; i < count && i < 6; i++) {
    bool isErr = (strstr(lines[i], "ERR") || strstr(lines[i], "FAIL") ||
                  strstr(lines[i], "DROP"));
    uint16_t lc = hudCol(isErr ? COLOR_RED : COLOR_EMERALD, ng);
    const HudAaFont *lf = (hudTextWidth(FONT_UI_SUB, lines[i]) <= 270)
                              ? &FONT_UI_SUB
                              : &FONT_UI_SM;
    hudDrawAaText(canvas, *lf, lines[i], 312, 84 + i * 46, lc, COLOR_BG, 0);
  }
  canvas.clearClipRect();
}

static void drawBleActionCard(int y, int h, bool selected, uint16_t accent,
                              const char *title, const char *sub, bool ng) {
  uint16_t ac = hudCol(accent, ng);
  uint16_t cardFill = selected ? hudCol(COLOR_PANEL, ng) : hudCol(COLOR_BG, ng);
  canvas.fillRoundRect(16, y, 274, h, 5, cardFill);
  canvas.drawRoundRect(16, y, 274, h, 5,
                       selected ? ac : hudCol(COLOR_BORDER, ng));
  static const HudAaFont *const tFonts[] = {&FONT_UI_LG, &FONT_UI_MD,
                                            &FONT_UI_SUB};
  const HudAaFont &tf = hudPickFitFont(title, 256, tFonts, 3);
  canvas.setClipRect(20, y + 4, 266, h - 8);
  hudDrawAaText(canvas, tf, title, 24, y + 9, ac, cardFill, 0);
  if (sub && sub[0]) {
    const HudAaFont &sf =
        (hudTextWidth(FONT_UI_SUB, sub) <= 256) ? FONT_UI_SUB : FONT_UI_SM;
    hudDrawAaText(canvas, sf, sub, 24, y + h - sf.capHeight - 7,
                  hudCol(COLOR_GRAY, ng), cardFill, 0);
  }
  canvas.clearClipRect();
}

static void drawBleFooterBtns(const char *b0, uint16_t c0, const char *b1,
                              uint16_t c1, const char *b2, uint16_t c2,
                              bool ng) {
  const char *lbls[3] = {b0, b1, b2};
  const uint16_t cols[3] = {c0, c1, c2};
  const int xs[3] = {10, 205, 400};
  const int ws[3] = {185, 185, 190};
  for (int i = 0; i < 3; i++) {
    uint16_t fc = hudCol(cols[i], ng);
    canvas.fillRoundRect(xs[i], 374, ws[i], 48, 6, fc);
    uint16_t tc = (i == 2) ? hudCol(COLOR_WHITE, ng) : COLOR_BG;
    static const HudAaFont *const bFonts[] = {&FONT_UI_LG, &FONT_UI_MD};
    const HudAaFont &bf = hudPickFitFont(lbls[i], ws[i] - 14, bFonts, 2);
    hudDrawAaText(canvas, bf, lbls[i], xs[i] + ws[i] / 2,
                  374 + (48 - bf.capHeight) / 2, tc, fc, 1);
  }
}

void renderBleOverlay(const HUDState &st) {
  canvas.fillScreen(COLOR_BG);
  bool ng = st.nightStageOn;
  const UiLang lang = st.uiLang;
  const bool isEs = (lang == LANG_ES);

  // 3-Tab Header (0..38)
  const char *tabNames[3] = {hudTr(STR_BLE_TAB_1, lang),
                             hudTr(STR_BLE_TAB_2, lang),
                             hudTr(STR_BLE_TAB_3, lang)};
  const uint16_t tabCols[3] = {COLOR_CYAN, COLOR_PURPLE, COLOR_YELLOW};
  const MenuIconId tabIcons[3] = {MICON_BLE, MICON_PHONE, MICON_CAM};
  for (int t = 0; t < 3; t++) {
    bool act = ((int)st.bleTab == t);
    int tx = t * 166;
    uint16_t tBg = act ? hudCol(tabCols[t], ng) : hudCol(COLOR_PANEL, ng);
    uint16_t tFg = act ? COLOR_BG : hudCol(COLOR_GRAY, ng);
    canvas.fillRect(tx, 0, 164, 38, tBg);
    drawMenuIcon(canvas, tabIcons[t], tx + 16, 19, 7, tFg, tBg);
    const HudAaFont &tf = hudPickFitFont(FONT_UI_LG, tabNames[t], 128);
    hudDrawAaText(canvas, tf, tabNames[t], tx + 94, (38 - tf.capHeight) / 2,
                  tFg, tBg, 1);
  }
  uint16_t clBg = hudCol(COLOR_RED, ng);
  const char *closeLbl = hudTr(STR_CLOSE, lang);
  canvas.fillRoundRect(504, 4, 90, 30, 5, clBg);
  uint16_t clFg = hudCol(COLOR_WHITE, ng);
  canvas.drawLine(512, 14, 521, 23, clFg);
  canvas.drawLine(513, 14, 522, 23, clFg);
  canvas.drawLine(512, 23, 521, 14, clFg);
  canvas.drawLine(513, 23, 522, 14, clFg);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, closeLbl, 62), closeLbl, 557,
                4 + (30 - FONT_UI_MD.capHeight) / 2, clFg, clBg, 1);
  canvas.drawFastHLine(0, 39, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));

  const char *failBanner = nullptr;

  if (st.bleTab == BLE_TAB_OBD) {
    const char *stNamesEn[] = {"UNPAIRED",      "SCANNING...", "SELECT OBD",
                               "CONNECTING...", "AT INIT",     "LINKED!",
                               "LOST/RETRY",    "FAILED"};
    const char *stNamesEs[] = {"SIN VINCULAR",  "BUSCANDO...", "ELIGE OBD",
                               "CONECTANDO...", "INIT AT",     "¡CONECTADO!",
                               "REINTENTANDO",  "FALLO"};
    const int bleStIdx = ((int)st.bleState < 7) ? (int)st.bleState : 7;
    const char *curStName = (isEs ? stNamesEs : stNamesEn)[bleStIdx];
    hudDrawAaText(
        canvas, FONT_UI_LG, curStName, 12, 43,
        hudCol(st.bleState == BLE_LINKED ? COLOR_EMERALD : COLOR_AMBER, ng),
        COLOR_BG, 0);
    if (st.bleBondedName[0]) {
      hudDrawAaText(canvas, FONT_UI_MD, st.bleBondedName, 588, 46,
                    hudCol(COLOR_GRAY, ng), COLOR_BG, 2);
    }

    canvas.drawRect(10, 70, 286, 296, hudCol(COLOR_BORDER, ng));
    if (st.bleState == BLE_LINKED && st.bleCandidateCount == 0) {
      char vbuf[48];
      snprintf(vbuf, sizeof(vbuf), "%u RPM", st.rpm);
      drawBleActionCard(78, 64, true, COLOR_CYAN, vbuf, "ELM327 25Hz PID 010C",
                        ng);
      snprintf(vbuf, sizeof(vbuf), "%s %u · %.0f %s", isEs ? "MAR." : "GEAR",
               st.gear, fmtSpeed(st.speedKph, st.unitsImperial),
               speedUnitStr(st.unitsImperial));
      drawBleActionCard(148, 64, false, COLOR_EMERALD, vbuf, "PID 010D VSS",
                        ng);
      if (st.unitsImperial) {
        if (st.boostBar < 0.0f) {
          snprintf(vbuf, sizeof(vbuf), "ECT %dF · %.0f INHG",
                   fmtTempVal((float)st.ectC, true), st.boostBar * 29.53f);
        } else {
          snprintf(vbuf, sizeof(vbuf), "ECT %dF · %+.1f PSI",
                   fmtTempVal((float)st.ectC, true),
                   fmtPressVal(st.boostBar, true));
        }
      } else {
        snprintf(vbuf, sizeof(vbuf), "ECT %dC · %+.2f BAR", st.ectC,
                 st.boostBar);
      }
      drawBleActionCard(
          218, 64, false, COLOR_AMBER, vbuf,
          isEs ? "REFRIG. Y PRESIÓN TURBO" : "COOLANT & BOOST MAP", ng);
      drawBleActionCard(288, 68, true, COLOR_EMERALD, "25Hz OBD+GPS SYNC",
                        st.bleBondedMac, ng);
    } else {
      for (int i = 0; i < min((int)st.bleCandidateCount, 6); i++) {
        int y = 76 + i * 46;
        bool focus = (i == st.bleFocusIdx);
        uint16_t rBg = hudCol(focus ? COLOR_CYAN_BG : COLOR_PANEL, ng);
        canvas.fillRoundRect(16, y, 274, 40, 4, rBg);
        canvas.drawRoundRect(16, y, 274, 40, 4,
                             hudCol(focus ? COLOR_CYAN : COLOR_BORDER, ng));
        char row[32];
        snprintf(row, sizeof(row), "%.15s %d", st.bleCandidates[i].name,
                 st.bleCandidates[i].rssi);
        uint16_t fg = hudCol(
            st.bleCandidates[i].isLikelyObd ? COLOR_WHITE : COLOR_GRAY, ng);
        const HudAaFont &rf =
            (hudTextWidth(FONT_UI_MD, row) <= 258) ? FONT_UI_MD : FONT_UI_SUB;
        hudDrawAaText(canvas, rf, row, 24, y + (40 - rf.capHeight) / 2, fg, rBg,
                      0);
      }
    }
    drawBleLogPanel(st.bleLogLines, st.bleLogCount, ng);
    drawBleFooterBtns(
        isEs ? "BUSCAR OBD" : "SCAN OBD", COLOR_CYAN,
        st.bleState == BLE_LINKED ? (isEs ? "DESCONECT." : "DROP LINK")
                                  : (isEs ? "CONECTAR" : "CONNECT"),
        COLOR_EMERALD, isEs ? "OLVIDAR" : "FORGET", COLOR_RED, ng);
    if (st.bleFailMsg[0])
      failBanner = st.bleFailMsg;
  } else if (st.bleTab == BLE_TAB_PHONE) {
    const char *pNamesEn[] = {
        "UNPAIRED",      "SCANNING...", "SELECT PHONE", "ADV 0xFF10 WAIT",
        "CONNECTING...", "LINKED!",     "LOST/RETRY",   "FAILED"};
    const char *pNamesEs[] = {"SIN VINCULAR", "BUSCANDO...",   "ELIGE MÓVIL",
                              "ESP. 0xFF10",  "CONECTANDO...", "¡CONECTADO!",
                              "REINTENTANDO", "FALLO"};
    const int phnStIdx = ((int)st.phone.state < 7) ? (int)st.phone.state : 7;
    const char *curPName = (isEs ? pNamesEs : pNamesEn)[phnStIdx];
    hudDrawAaText(
        canvas, FONT_UI_LG, curPName, 12, 43,
        hudCol(st.phone.state == PHN_LINKED ? COLOR_PURPLE : COLOR_CYAN, ng),
        COLOR_BG, 0);
    hudDrawAaText(canvas, FONT_UI_MD,
                  st.phone.bondedName[0]
                      ? st.phone.bondedName
                      : (isEs ? "SIN MÓVIL VINC." : "NO PHONE BONDED"),
                  588, 46, hudCol(COLOR_GRAY, ng), COLOR_BG, 2);

    canvas.drawRect(10, 70, 286, 296, hudCol(COLOR_BORDER, ng));
    if (st.phone.state == PHN_LINKED) {
      drawBleActionCard(
          78, 66, true,
          st.copilotAudioOut == OUT_PHONE_BRIDGE ? COLOR_PURPLE : COLOR_EMERALD,
          st.copilotAudioOut == OUT_PHONE_BRIDGE
              ? (isEs ? "SALIDA: PUENTE MÓVIL" : "OUT: PHONE BRIDGE")
              : (isEs ? "SALIDA: ALTAVOZ HUD" : "OUT: HUD MAX98357A"),
          isEs ? "TOCA CAMBIAR ALTAVOZ/COCHE" : "TAP TO SWITCH SPEAKER/CAR",
          ng);
      drawBleActionCard(
          150, 66, false, COLOR_CYAN,
          st.phone.routeMode == PHONE_HFP_CALL
              ? (isEs ? "MODO: LLAMADA HFP" : "MODE: HFP CALL")
              : (isEs ? "MODO: ATENUAR NAV" : "MODE: NAV DUCK"),
          st.phone.routeMode == PHONE_HFP_CALL
              ? (isEs ? "CORTE RADIO FM COCHE" : "CAR STEREO FM CUT-IN")
              : "ANDROID AUTO / MUSIC DUCK",
          ng);
      drawBleActionCard(
          222, 66, false, COLOR_AMBER,
          isEs ? "PROBAR VOZ NOTA" : "TEST VOICE CUE",
          isEs ? "ENVIAR NOTA TEST 0xFF11" : "SEND 0xFF11 PACENOTE TEST", ng);
      char sub[40], ttl[40];
      if (st.phone.batteryPct >= 0) {
        snprintf(ttl, sizeof(ttl), "%s · BAT %d%%", isEs ? "CONECT." : "LINKED",
                 (int)st.phone.batteryPct);
      } else {
        snprintf(ttl, sizeof(ttl), "%s",
                 st.phone.clientLink
                     ? (isEs ? "BLE CLIENTE OK" : "CLIENT BLE LINKED")
                     : (isEs ? "PUENTE 0xFF10 OK" : "0xFF10 BRIDGE LINKED"));
      }
      snprintf(sub, sizeof(sub), "CUE:%lu TEL:%lu RX:0x%02X",
               (unsigned long)st.phone.txCuePkts,
               (unsigned long)st.phone.txTelemPkts, st.phone.lastRxOpcode);
      drawBleActionCard(294, 64, false, COLOR_GRAY, ttl, sub, ng);
    } else if (st.phone.candidateCount > 0) {
      for (int i = 0; i < min((int)st.phone.candidateCount, 6); i++) {
        int y = 76 + i * 46;
        bool focus = (i == st.phone.focusIdx);
        uint16_t rBg = hudCol(focus ? COLOR_PURPLE_BG : COLOR_PANEL, ng);
        canvas.fillRoundRect(16, y, 274, 40, 4, rBg);
        canvas.drawRoundRect(16, y, 274, 40, 4,
                             hudCol(focus ? COLOR_PURPLE : COLOR_BORDER, ng));
        const char *pt =
            (st.phone.candidates[i].devKind == 3)
                ? "FF10"
                : ((st.phone.candidates[i].devKind == 2)
                       ? "IOS"
                       : ((st.phone.candidates[i].devKind == 1) ? "PHN"
                                                                : "BLE"));
        char row[40];
        snprintf(row, sizeof(row), "%s %.13s %d", pt,
                 st.phone.candidates[i].name, st.phone.candidates[i].rssi);
        uint16_t fg = hudCol(
            st.phone.candidates[i].isCompat ? COLOR_WHITE : COLOR_GRAY, ng);
        const HudAaFont &rf =
            (hudTextWidth(FONT_UI_MD, row) <= 258) ? FONT_UI_MD : FONT_UI_SUB;
        hudDrawAaText(canvas, rf, row, 24, y + (40 - rf.capHeight) / 2, fg, rBg,
                      0);
      }
    } else if (st.phone.state == PHN_ADV_WAIT) {
      drawBleActionCard(78, 86, true, COLOR_PURPLE, "ADV: T4S3_HUD 0xFF10",
                        isEs ? "VINCULA DESDE BT DEL MÓVIL"
                             : "PAIR FROM ANY PHONE BT MENU",
                        ng);
      drawBleActionCard(
          172, 86, false, COLOR_CYAN,
          isEs ? "O TOCA BUSCAR MÓVIL" : "OR TAP SCAN PHONE",
          isEs ? "ELIGE Y CONECTA MÓVIL" : "SELECT & CONNECT ANY PHONE", ng);
      drawBleActionCard(266, 90, false, COLOR_GRAY,
                        st.phone.routeMode == PHONE_HFP_CALL
                            ? (isEs ? "MODO: LLAMADA HFP" : "MODE: HFP CALL")
                            : (isEs ? "MODO: ATENUAR NAV" : "MODE: NAV DUCK"),
                        isEs ? "TOCA PARA CAMBIAR RUTA AUDIO"
                             : "TAP HERE TO TOGGLE AUDIO ROUTE",
                        ng);
    } else {
      drawBleActionCard(
          78, 86, false, COLOR_PURPLE,
          st.phone.state == PHN_SCANNING
              ? (isEs ? "BUSCANDO MÓVILES..." : "SCANNING PHONES...")
              : "ANY ANDROID / IPHONE / BLE",
          st.phone.state == PHN_SCANNING
              ? (isEs ? "EXPLORANDO DISPOSITIVOS"
                      : "DISCOVERING NEARBY DEVICES")
              : (isEs ? "TOCA BUSCAR PARA LISTAR"
                      : "TAP SCAN PHONE FOR DEVICES LIST"),
          ng);
      drawBleActionCard(
          172, 86, false, COLOR_CYAN,
          isEs ? "ENLACE DIRECTO O 0xFF10" : "DIRECT PAIR OR 0xFF10",
          isEs ? "ENLACE BT + PUENTE DE VOZ" : "AUTO OS PAIRING + VOICE BRIDGE",
          ng);
      drawBleActionCard(266, 90, false, COLOR_GRAY,
                        st.phone.routeMode == PHONE_HFP_CALL
                            ? (isEs ? "MODO: LLAMADA HFP" : "MODE: HFP CALL")
                            : (isEs ? "MODO: ATENUAR NAV" : "MODE: NAV DUCK"),
                        isEs ? "TOCA PARA CAMBIAR RUTA"
                             : "TAP HERE TO TOGGLE AUDIO ROUTE",
                        ng);
    }
    drawBleLogPanel(st.phone.logLines, st.phone.logCount, ng);
    const char *midPhn = (st.phone.state == PHN_LINKED)
                             ? (isEs ? "CAMB. SALIDA" : "TOGGLE OUT")
                             : ((st.phone.state == PHN_CONNECTING)
                                    ? (isEs ? "CONECTANDO" : "CONNECTING")
                                    : ((st.phone.candidateCount > 0)
                                           ? (isEs ? "CONECTAR" : "CONNECT")
                                           : "ADV 0xFF10"));
    drawBleFooterBtns(isEs ? "BUSC. MÓVIL" : "SCAN PHONE", COLOR_CYAN, midPhn,
                      COLOR_PURPLE, isEs ? "OLVIDAR" : "FORGET", COLOR_RED, ng);
    if (st.phone.failMsg[0])
      failBanner = st.phone.failMsg;
  } else {
    const char *pTag =
        (st.cam.bondedProto == CAM_INSTA360)
            ? "INSTA360 (0xCE80)"
            : ((st.cam.bondedProto == CAM_DJI_OSMO)
                   ? "DJI OSMO (0xFFF0)"
                   : ((st.cam.bondedProto == CAM_OPEN_GOPRO)
                          ? "GOPRO (0xFEA6)"
                          : (isEs ? "SIN CÁMARA" : "NO CAM BONDED")));
    const char *cNamesEn[] = {"UNPAIRED",   "SCANNING...",   "SELECT CAM",
                              "ADV REMOTE", "CONNECTING...", "LINKED!",
                              "LOST/RETRY", "FAILED"};
    const char *cNamesEs[] = {"SIN VINC.", "BUSCANDO...",   "ELIGE CÁM.",
                              "MANDO ADV", "CONECTANDO...", "¡CONECTADA!",
                              "REINTENTO", "FALLO"};
    const int camStIdx = ((int)st.cam.state < 7) ? (int)st.cam.state : 7;
    hudDrawAaText(
        canvas, FONT_UI_LG, (isEs ? cNamesEs : cNamesEn)[camStIdx], 12, 43,
        hudCol(st.cam.state == CAM_LINKED ? COLOR_YELLOW : COLOR_AMBER, ng),
        COLOR_BG, 0);
    hudDrawAaText(canvas, FONT_UI_MD, pTag, 588, 46, hudCol(COLOR_GRAY, ng),
                  COLOR_BG, 2);

    canvas.drawRect(10, 70, 286, 296, hudCol(COLOR_BORDER, ng));
    if (st.cam.state == CAM_LINKED) {
      uint32_t rm = (uint32_t)st.cam.recElapsedSec / 60;
      uint32_t rs = (uint32_t)st.cam.recElapsedSec % 60;
      char rTitle[32], rSub[36], hTitle[32];
      snprintf(rTitle, sizeof(rTitle),
               st.cam.recording
                   ? (isEs ? "PARAR %02lu:%02lu" : "STOP REC %02lu:%02lu")
                   : (isEs ? "GRABAR REC" : "START REC"),
               (unsigned long)rm, (unsigned long)rs);
      snprintf(rSub, sizeof(rSub), "%s",
               st.cam.bondedName[0] ? st.cam.bondedName : pTag);
      drawBleActionCard(78, 64, true,
                        st.cam.recording ? COLOR_RED : COLOR_EMERALD, rTitle,
                        rSub, ng);

      snprintf(hTitle, sizeof(hTitle), "%s (%u)",
               isEs ? "MARCA HILIGHT" : "HILIGHT TAG", st.cam.hilightCount);
      drawBleActionCard(
          148, 64, false, COLOR_AMBER, hTitle,
          isEs ? "MARCAR FOTOGRAMA EN CÁMARA" : "STAMP KEYFRAME ON CAMERA", ng);
      drawBleActionCard(218, 64, false, COLOR_CYAN,
                        st.cam.autoRecOnLaunch
                            ? (isEs ? "AUTO SALIDA: ON" : "AUTO LAUNCH: ON")
                            : (isEs ? "AUTO SALIDA: OFF" : "AUTO LAUNCH: OFF"),
                        isEs ? "GRABAR AUTO AL SALIR/META"
                             : "AUTO REC ON LAUNCH / FINISH",
                        ng);

      uint16_t camBoxBg = hudCol(COLOR_PANEL, ng);
      canvas.fillRoundRect(16, 288, 134, 70, 5, camBoxBg);
      canvas.drawRoundRect(
          16, 288, 134, 70, 5,
          hudCol(st.cam.gpsPushOn ? COLOR_EMERALD : COLOR_BORDER, ng));
      const char *clapLbl = st.cam.hilightOnSync
                                ? (isEs ? "PALM/VTA:ON" : "CLAP/LAP: ON")
                                : (isEs ? "PALM/VTA:OFF" : "CLAP/LAP: OFF");
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, clapLbl, 122), clapLbl,
                    22, 298,
                    hudCol(st.cam.hilightOnSync ? COLOR_CYAN : COLOR_GRAY, ng),
                    camBoxBg, 0);
      char gpsS[24];
      snprintf(gpsS, sizeof(gpsS), "10Hz GPS:%lu",
               (unsigned long)st.cam.gpsPushPkts);
      hudDrawAaText(canvas, FONT_UI_SM, gpsS, 22, 326,
                    hudCol(st.cam.gpsPushOn ? COLOR_EMERALD : COLOR_GRAY, ng),
                    camBoxBg, 0);

      canvas.fillRoundRect(156, 288, 134, 70, 5, camBoxBg);
      canvas.drawRoundRect(156, 288, 134, 70, 5, hudCol(COLOR_BORDER, ng));
      hudDrawAaText(
          canvas, hudPickFitFont(FONT_UI_SM, st.cam.lastCmdLabel, 118),
          st.cam.lastCmdLabel, 164, 298, hudCol(COLOR_YELLOW, ng), camBoxBg, 0);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, st.cam.lastCmdHex, 118),
                    st.cam.lastCmdHex, 164, 326, hudCol(COLOR_GRAY, ng),
                    camBoxBg, 0);
    } else if (st.cam.state == CAM_ADV_INSTA) {
      drawBleActionCard(90, 82, true, COLOR_YELLOW,
                        isEs ? "MANDO: INSTA360 REMOTE"
                             : "ADV: INSTA360 REMOTE",
                        isEs ? "EMITIENDO PERIFÉRICO 0xCE80"
                             : "BROADCASTING 0xCE80 PERIPHERAL",
                        ng);
      drawBleActionCard(182, 82, false, COLOR_CYAN,
                        isEs ? "EN CÁM.: MANDO BT" : "ON CAM: BT REMOTE",
                        isEs ? "ELIGE 'Insta360 GPS Remote'"
                             : "PICK 'Insta360 GPS Remote'",
                        ng);
      drawBleActionCard(274, 82, false, COLOR_GRAY,
                        isEs ? "O TOCA BUSCAR CÁMARA" : "OR TAP SCAN CAM",
                        "DIRECT-LINK ACE PRO (0xBE80)", ng);
    } else if (st.cam.candidateCount > 0) {
      for (int i = 0; i < min((int)st.cam.candidateCount, 6); i++) {
        int y = 76 + i * 46;
        bool focus = (i == st.cam.focusIdx);
        uint16_t rBg = hudCol(focus ? COLOR_AMBER_BG : COLOR_PANEL, ng);
        canvas.fillRoundRect(16, y, 274, 40, 4, rBg);
        canvas.drawRoundRect(16, y, 274, 40, 4,
                             hudCol(focus ? COLOR_YELLOW : COLOR_BORDER, ng));
        const char *pf =
            (st.cam.candidates[i].proto == CAM_INSTA360)
                ? "I360"
                : ((st.cam.candidates[i].proto == CAM_DJI_OSMO)
                       ? "DJI"
                       : ((st.cam.candidates[i].proto == CAM_OPEN_GOPRO)
                              ? "GPRO"
                              : "BLE"));
        char row[40];
        snprintf(row, sizeof(row), "%s %.13s %d", pf, st.cam.candidates[i].name,
                 st.cam.candidates[i].rssi);
        uint16_t fg = hudCol(
            st.cam.candidates[i].isCompat ? COLOR_WHITE : COLOR_GRAY, ng);
        const HudAaFont &rf =
            (hudTextWidth(FONT_UI_MD, row) <= 258) ? FONT_UI_MD : FONT_UI_SUB;
        hudDrawAaText(canvas, rf, row, 24, y + (40 - rf.capHeight) / 2, fg, rBg,
                      0);
      }
    } else {
      drawBleActionCard(90, 74, false, COLOR_YELLOW, "INSTA360 / DJI / GOPRO",
                        isEs ? "TOCA BUSCAR O ACTIVAR MANDO"
                             : "TAP SCAN CAM OR ARM REMOTE",
                        ng);
      drawBleActionCard(176, 74, false, COLOR_CYAN, "0xCE80 / 0xFFF0 / 0xFEA6",
                        isEs ? "AUTO GRAB + PALM/VTA + GPS 10Hz"
                             : "AUTO REC + CLAP/LAP + 10Hz GPS",
                        ng);
    }
    drawBleLogPanel(st.cam.logLines, st.cam.logCount, ng);
    const char *midCam =
        (st.cam.state == CAM_LINKED)
            ? (st.cam.recording ? (isEs ? "PARAR REC" : "STOP REC")
                                : (isEs ? "GRABAR REC" : "START REC"))
            : ((st.cam.state == CAM_CONNECTING)
                   ? (isEs ? "CONECTANDO" : "CONNECTING")
                   : ((st.cam.state == CAM_ADV_INSTA &&
                       st.cam.candidateCount == 0)
                          ? (isEs ? "RE-ACTIVAR" : "RE-ARM ADV")
                          : ((st.cam.candidateCount > 0)
                                 ? (isEs ? "CONECTAR" : "CONNECT CAM")
                                 : (isEs ? "MANDO I360" : "ARM INSTA360"))));
    drawBleFooterBtns(isEs ? "BUSCAR CÁM." : "SCAN CAM", COLOR_CYAN, midCam,
                      COLOR_YELLOW, isEs ? "OLVIDAR" : "FORGET", COLOR_RED, ng);
    if (st.cam.failMsg[0])
      failBanner = st.cam.failMsg;
  }

  if (failBanner && failBanner[0]) {
    static const HudAaFont *const fFonts[] = {&FONT_UI_SUB, &FONT_UI_SM};
    const HudAaFont &ff =
        hudPickFitFont(failBanner, SCREEN_WIDTH - 24, fFonts, 2);
    canvas.setClipRect(12, 424, SCREEN_WIDTH - 24, 24);
    hudDrawAaText(canvas, ff, failBanner, SCREEN_WIDTH / 2,
                  425 + (23 - (int)ff.capHeight) / 2, hudCol(COLOR_RED, ng),
                  COLOR_BG, 1);
    canvas.clearClipRect();
  }
}

static inline char pitKbCharForIndex(uint8_t idx) {
  static constexpr const char kKbChars[37] =
      "1234567890QWERTYUIOPASDFGHJKLZXCVBNM";
  return (idx < 36) ? kKbChars[idx] : '\0';
}

void executePitKbKeyActionLocked(uint8_t idx) {
  TrackSessionManager &tm = TrackSessionManager::instance();
  S.kbFocusIdx = idx % 41;
  if (idx < 36) {
    if (tm.kbAppendCharLocked(S, pitKbCharForIndex(idx))) {
      AudioEngine::instance().enqueueTone(1550, 14, 0.16f, 1, 0, false);
    } else {
      AudioEngine::instance().enqueueTone(520, 22, 0.14f, 1, 0, false);
    }
  } else if (idx == 36) {
    if (tm.kbBackspaceLocked(S)) {
      AudioEngine::instance().enqueueTone(1100, 16, 0.16f, 1, 0, false);
    }
  } else if (idx == 37) {
    S.driverTagEditOpen = false;
    S.trackNameEditOpen = false;
    AudioEngine::instance().enqueueTone(900, 20, 0.16f, 1, 0, false);
  } else if (idx == 38) {
    tm.kbClearFieldLocked(S);
    AudioEngine::instance().enqueueTone(950, 18, 0.16f, 1, 0, false);
  } else if (idx == 39) {
    if (tm.kbAppendCharLocked(S, ' ')) {
      AudioEngine::instance().enqueueTone(1450, 14, 0.14f, 1, 0, false);
    } else {
      AudioEngine::instance().enqueueTone(520, 20, 0.12f, 1, 0, false);
    }
  } else if (idx == 40) {
    if (S.trackNameEditOpen) {
      if (tm.commitTrackNameKeyboardLocked(S)) {
        TrackProEngine::instance().resetSessionForStage(0);
        AudioEngine::instance().enqueueTone(2050, 28, 0.24f, 1, 0, false);
        showHudToast(S.uiLang == LANG_ES ? "TRAZADO GUARDADO" : "CUSTOM SAVED",
                     COLOR_EMERALD, 1200);
      } else {
        S.trackNameEditOpen = false;
        showHudToast(hudTr(STR_TOAST_NO_GPS_FIX, S.uiLang), COLOR_RED, 1200);
      }
    } else {
      tm.commitDriverKeyboardLocked(S);
      tm.requestSaveDriversAndNvs();
      AudioEngine::instance().enqueueTone(2050, 28, 0.24f, 1, 0, false);
      showHudToast(hudTr(STR_PROFILE_SAVED, S.uiLang), COLOR_EMERALD, 1100);
    }
  }
}

static void hudFormatShortTrackName(const char *rawName, uint8_t seriesMask,
                                    bool isCustom, char *out, size_t outSz) {
  if (!out || outSz == 0)
    return;
  if (!rawName || !rawName[0]) {
    out[0] = '\0';
    return;
  }
  if (isCustom || (seriesMask & TRACK_CAT_CUSTOM) ||
      strcasecmp(rawName, "FREE TRACK") == 0 ||
      strcasecmp(rawName, "CUSTOM S/F") == 0) {
    strlcpy(out, rawName, outSz);
    return;
  }

  // Normalize to uppercase ASCII (folding common Latin-1 UTF-8 accents)
  char up[48];
  size_t uLen = 0;
  for (size_t i = 0; rawName[i] && uLen + 1 < sizeof(up); i++) {
    uint8_t c = (uint8_t)rawName[i];
    if (c == 0xC3U && rawName[i + 1]) {
      uint8_t n = (uint8_t)rawName[++i];
      char fold = ' ';
      if (n == 0x80 || n == 0x81 || n == 0x82 || n == 0x83 || n == 0x84 ||
          n == 0xA0 || n == 0xA1 || n == 0xA2 || n == 0xA3 || n == 0xA4)
        fold = 'A';
      else if (n == 0x88 || n == 0x89 || n == 0x8A || n == 0x8B || n == 0xA8 ||
               n == 0xA9 || n == 0xAA || n == 0xAB)
        fold = 'E';
      else if (n == 0x8C || n == 0x8D || n == 0x8E || n == 0x8F || n == 0xAC ||
               n == 0xAD || n == 0xAE || n == 0xAF)
        fold = 'I';
      else if (n == 0x92 || n == 0x93 || n == 0x94 || n == 0x95 || n == 0x96 ||
               n == 0xB2 || n == 0xB3 || n == 0xB4 || n == 0xB5 || n == 0xB6)
        fold = 'O';
      else if (n == 0x99 || n == 0x9A || n == 0x9B || n == 0x9C || n == 0xB9 ||
               n == 0xBA || n == 0xBB || n == 0xBC)
        fold = 'U';
      else if (n == 0x91 || n == 0xB1)
        fold = 'N';
      else if (n == 0x87 || n == 0xA7)
        fold = 'C';
      up[uLen++] = fold;
    } else {
      up[uLen++] = (char)toupper(c);
    }
  }
  up[uLen] = '\0';

  struct ShortTrackAlias {
    const char *needle;
    const char *shortName;
  };
  static const ShortTrackAlias kAliases[] = {
      {"ASCARI", "ASCARI"},
      {"BAKU", "BAKU F1"},
      {"MONACO", "MONACO F1"},
      {"JEDDAH", "JEDDAH F1"},
      {"LAS VEGAS", "LAS VEGAS F1"},
      {"MIAMI", "MIAMI F1"},
      {"MARINA BAY", "SINGAPORE F1"},
      {"SINGAPORE", "SINGAPORE F1"},
      {"ALBERT PARK", "MELBOURNE F1"},
      {"MELBOURNE", "MELBOURNE F1"},
      {"GILLES VILLENEUVE", "MONTREAL F1"},
      {"MONTREAL", "MONTREAL F1"},
      {"HERMANOS RODRIGUEZ", "MEXICO F1"},
      {"MEXICO", "MEXICO F1"},
      {"YAS MARINA", "YAS MARINA F1"},
      {"ABU DHABI", "YAS MARINA F1"},
      {"MADRING", "MADRID F1"},
      {"SPA-FRANCOR", "SPA"},
      {"SPA FRANCOR", "SPA"},
      {"MONZA", "MONZA"},
      {"IMOLA", "IMOLA"},
      {"ENZO E DINO", "IMOLA"},
      {"SILVERSTONE", "SILVERSTONE"},
      {"SUZUKA", "SUZUKA"},
      {"ZANDVOORT", "ZANDVOORT"},
      {"RED BULL", "RED BULL RING"},
      {"HUNGARORING", "HUNGARORING"},
      {"INTERLAGOS", "INTERLAGOS"},
      {"JOSE CARLOS PACE", "INTERLAGOS"},
      {"AMERICAS", "COTA"},
      {"COTA", "COTA"},
      {"LUSAIL", "LOSAIL"},
      {"LOSAIL", "LOSAIL"},
      {"QATAR", "LOSAIL"},
      {"BAHRAIN", "BAHRAIN"},
      {"SAKHIR", "BAHRAIN"},
      {"SHANGHAI", "SHANGHAI"},
      {"PAUL RICARD", "PAUL RICARD"},
      {"HOCKENHEIM", "HOCKENHEIM"},
      {"NORDSCHLEIFE", "NORDSCHLEIFE"},
      {"NURBURGRING", "NURBURGRING"},
      {"PORTIMAO", "PORTIMAO"},
      {"ALGARVE", "PORTIMAO"},
      {"MUGELLO", "MUGELLO"},
      {"MISANO", "MISANO"},
      {"ESTORIL", "ESTORIL"},
      {"BRANDS HATCH", "BRANDS HATCH"},
      {"DONINGTON", "DONINGTON"},
      {"LE MANS", "LE MANS"},
      {"SARTHE", "LE MANS"},
      {"FUJI", "FUJI"},
      {"SEBRING", "SEBRING"},
      {"DAYTONA", "DAYTONA"},
      {"WATKINS GLEN", "WATKINS GLEN"},
      {"ROAD AMERICA", "ROAD AMERICA"},
      {"ROAD ATLANTA", "ROAD ATLANTA"},
      {"LAGUNA SECA", "LAGUNA SECA"},
      {"WEATHERTECH", "LAGUNA SECA"},
      {"LONG BEACH", "LONG BEACH"},
      {"VIRGINIA", "VIR"},
      {"MOSPORT", "MOSPORT"},
      {"CANADIAN TIRE", "MOSPORT"},
      {"DETROIT", "DETROIT"},
      {"MID-OHIO", "MID-OHIO"},
      {"MID OHIO", "MID-OHIO"},
      {"LIME ROCK", "LIME ROCK"},
      {"INDIANAPOLIS", "INDY"},
      {"CATALUNYA", "CATALUNYA"},
      {"BARCELONA", "CATALUNYA"},
      {"MONTMELO", "CATALUNYA"},
      {"JARAMA", "JARAMA"},
      {"JEREZ", "JEREZ"},
      {"RICARDO TORMO", "VALENCIA"},
      {"CHESTE", "VALENCIA"},
      {"VALENCIA", "VALENCIA"},
      {"MOTORLAND", "ARAGON"},
      {"ARAGON", "ARAGON"},
      {"ALCANIZ", "ARAGON"},
      {"NAVARRA", "NAVARRA"},
      {"LOS ARCOS", "NAVARRA"},
      {"KOTARR", "KOTARR"},
      {"TUBILLA", "KOTARR"},
      {"ALBACETE", "ALBACETE"},
      {"ALMERIA", "ALMERIA"},
      {"ANDALUCIA", "ANDALUCIA"},
      {"CALAFAT", "CALAFAT"},
      {"CARTAGENA", "CARTAGENA"},
      {"CASTELLOLI", "CASTELLOLI"},
      {"PARCMOTOR", "CASTELLOLI"},
      {"GUADIX", "GUADIX"},
      {"MONTEBLANCO", "MONTEBLANCO"},
      {"ALCARRAS", "ALCARRAS"},
      {"MIRAVALLES", "MIRAVALLES"},
      {"CHIVA", "CHIVA"},
      {"LUCAS GUERRERO", "CHIVA"},
      {"CAMPILLOS", "CAMPILLOS"},
      {"ZUERA", "ZUERA"},
      {"VENDRELL", "VENDRELL"},
  };
  for (size_t k = 0; k < sizeof(kAliases) / sizeof(kAliases[0]); k++) {
    if (strstr(up, kAliases[k].needle) != nullptr) {
      strlcpy(out, kAliases[k].shortName, outSz);
      return;
    }
  }

  // Generic prefix & suffix stripping for any unlisted circuit JSON
  const char *p = up;
  while (*p == ' ')
    p++;
  static const char *const kPrefixes[] = {"CIRCUITO DE LA ",
                                          "CIRCUITO DEL ",
                                          "CIRCUITO DE ",
                                          "CIRCUITO ",
                                          "CIRCUIT DE LA ",
                                          "CIRCUIT DES ",
                                          "CIRCUIT DU ",
                                          "CIRCUIT DE ",
                                          "CIRCUIT OF THE ",
                                          "CIRCUIT OF ",
                                          "CIRCUIT ",
                                          "AUTODROMO NAZIONALE ",
                                          "AUTODROMO INTERNACIONAL ",
                                          "AUTODROMO DO ",
                                          "AUTODROMO DE ",
                                          "AUTODROMO ",
                                          "PARCMOTOR ",
                                          "MOTORLAND ",
                                          "KARTING "};
  for (size_t k = 0; k < sizeof(kPrefixes) / sizeof(kPrefixes[0]); k++) {
    size_t pl = strlen(kPrefixes[k]);
    if (strncmp(p, kPrefixes[k], pl) == 0 && p[pl] != '\0') {
      p += pl;
      break;
    }
  }

  char work[48];
  strlcpy(work, p, sizeof(work));
  bool wasStreetOrCity = false;
  static const char *const kSuffixes[] = {" INTERNATIONAL STREET CIRCUIT",
                                          " INTERNATIONAL RACING CIRCUIT",
                                          " INTERNATIONAL RACEWAY",
                                          " INTERNATIONAL CIRCUIT",
                                          " INTERNATIONAL SPEEDWAY",
                                          " INTERNATIONAL AUTODROME",
                                          " GRAND PRIX CIRCUIT",
                                          " CITY CIRCUIT",
                                          " STREET CIRCUIT",
                                          " RACE RESORT",
                                          " RACING CIRCUIT",
                                          " MOTOR SPEEDWAY",
                                          " RACEWAY PARK",
                                          " RACEWAY",
                                          " SPEEDWAY",
                                          " AUTODROME",
                                          " AUTODROMO",
                                          " CIRCUIT",
                                          " CIRCUITO",
                                          " RESORT",
                                          " PARK"};
  bool trimmed = true;
  while (trimmed) {
    trimmed = false;
    size_t wl = strlen(work);
    while (wl > 0 && (work[wl - 1] == ' ' || work[wl - 1] == '-' ||
                      work[wl - 1] == ',' || work[wl - 1] == '.')) {
      work[--wl] = '\0';
    }
    for (size_t k = 0; k < sizeof(kSuffixes) / sizeof(kSuffixes[0]); k++) {
      size_t sl = strlen(kSuffixes[k]);
      if (wl > sl && strcmp(work + wl - sl, kSuffixes[k]) == 0) {
        if (strstr(kSuffixes[k], "CITY") != nullptr ||
            strstr(kSuffixes[k], "STREET") != nullptr) {
          wasStreetOrCity = true;
        }
        work[wl - sl] = '\0';
        trimmed = true;
        break;
      }
    }
  }

  size_t wl = strlen(work);
  while (wl > 0 && (work[wl - 1] == ' ' || work[wl - 1] == '-' ||
                    work[wl - 1] == ',' || work[wl - 1] == '.')) {
    work[--wl] = '\0';
  }
  if (wl == 0) {
    strlcpy(out, rawName, outSz);
    return;
  }
  if (wasStreetOrCity && (seriesMask & TRACK_CAT_FIA) &&
      (wl < 3 || strcmp(work + wl - 3, " F1") != 0)) {
    strlcat(work, " F1", sizeof(work));
  }
  strlcpy(out, work, outSz);
}

uint8_t hudStageBrowserCount() {
  TrackSessionManager &tm = TrackSessionManager::instance();
  RecceEngine &re = RecceEngine::instance();
  uint8_t total = tm.filteredStageCount();
  const uint8_t sc = re.savedCount();
  for (uint8_t i = 0; i < sc; i++) {
    const RecceFileEntry e = re.savedEntry(i);
    if (!tm.hasStageById(e.stageId) && !tm.hasStageByName(e.displayName)) {
      total++;
    }
  }
  return total;
}

bool hudStageBrowserResolve(uint8_t pos, bool &outIsStageTrack,
                                   int16_t &outIndex) {
  TrackSessionManager &tm = TrackSessionManager::instance();
  RecceEngine &re = RecceEngine::instance();
  const uint8_t stgCnt = tm.filteredStageCount();
  if (pos < stgCnt) {
    outIsStageTrack = true;
    outIndex = tm.filteredStageIndex(pos);
    return (outIndex >= 0);
  }
  uint8_t rem = (uint8_t)(pos - stgCnt);
  const uint8_t sc = re.savedCount();
  for (uint8_t i = 0; i < sc; i++) {
    const RecceFileEntry e = re.savedEntry(i);
    if (!tm.hasStageById(e.stageId) && !tm.hasStageByName(e.displayName)) {
      if (rem == 0) {
        outIsStageTrack = false;
        outIndex = (int16_t)i;
        return true;
      }
      rem--;
    }
  }
  outIsStageTrack = false;
  outIndex = -1;
  return false;
}

static void renderPitStintLapsTable(const HUDState &st) {
  const bool ng = st.nightStageOn;
  const bool isEs = (st.uiLang == LANG_ES);
  const uint16_t bg = hudCol(PAL_BG, ng);
  const uint16_t surf = hudCol(PAL_SURFACE, ng);
  const uint16_t brd = hudCol(PAL_BORDER, ng);
  const uint16_t wht = hudCol(PAL_PRIMARY, ng);
  const uint16_t mut = hudCol(PAL_MUTED, ng);
  const uint16_t grn = hudCol(PAL_GREEN, ng);
  const uint16_t purp = hudCol(PAL_PURPLE, ng);
  const uint16_t amb = hudCol(PAL_AMBER, ng);
  const uint16_t red = hudCol(PAL_RED, ng);
  const uint16_t cyn = hudCol(COLOR_CYAN, ng);

  // Atomic snapshot of stint lap history & visible 6 rows under s_stintLapMux
  constexpr uint8_t VISIBLE_ROWS = STINT_LAP_VISIBLE_ROWS;
  StintLapTableSnapshot snap;
  snapshotStintLapTable(snap);
  const float bestSec = snap.bestSec;
  const uint8_t validCnt = snap.validCnt;
  const char *bestTag = snap.bestTag;
  const uint8_t snapCount = snap.snapCount;
  const uint8_t snapScroll = snap.snapScroll;
  const uint8_t snapMaxScroll = snap.snapMaxScroll;
  const uint8_t visRowCnt = snap.visRowCnt;
  const StintLapRecord *visRows = snap.visRows;

  // Summary strip (y=44..72)
  canvas.fillRoundRect(10, 44, 580, 28, 6, surf);
  canvas.drawRoundRect(10, 44, 580, 28, 6, brd);
  char sumBuf[72];
  if (bestSec > 0.0f) {
    char bStr[16];
    hud_pure::formatLapTimeMs(bestSec, bStr, sizeof(bStr));
    snprintf(sumBuf, sizeof(sumBuf),
             isEs ? "VTAS %u (%u OK) · MEJ %s [%s] · TOCA=CAMBIAR PILOTO"
                  : "LAPS %u (%u OK) · BEST %s [%s] · TAP ROW=REASSIGN",
             (unsigned)snapCount, (unsigned)validCnt, bStr, bestTag);
  } else {
    snprintf(sumBuf, sizeof(sumBuf),
             isEs ? "VTAS %u · ESPERANDO VUELTAS COMPLETADAS"
                  : "LAPS %u · COMPLETE A LAP TO POPULATE TABLE",
             (unsigned)snapCount);
  }
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, sumBuf, 562), sumBuf, 300,
                44 + (28 - (int)FONT_UI_SM.capHeight) / 2,
                bestSec > 0.0f ? cyn : mut, surf, 1);

  // Column headers (y=75..96)
  canvas.fillRect(10, 75, 580, 21, bg);
  canvas.drawFastHLine(10, 96, 580, brd);
  hudDrawAaText(canvas, FONT_UI_SUB, isEs ? "VTA" : "LAP", 16, 79, mut, bg, 0);
  hudDrawAaText(canvas, FONT_UI_SUB, isEs ? "PIL" : "DRV", 60, 79, mut, bg, 0);
  hudDrawAaText(canvas, FONT_UI_SUB, isEs ? "TIEMPO" : "TIME", 112, 79, mut, bg,
                0);
  hudDrawAaText(canvas, FONT_UI_SUB, "DELTA", 214, 79, mut, bg, 0);
  hudDrawAaText(canvas, FONT_UI_SUB, "S1 / S2 / S3", 296, 79, mut, bg, 0);
  hudDrawAaText(canvas, FONT_UI_SUB, isEs ? "MÁX" : "TOP", 514, 79, mut, bg, 2);
  hudDrawAaText(canvas, FONT_UI_SUB, "ST", 562, 79, mut, bg, 1);

  // 6 Scrollable Rows (y=98..374, 45px per row, newest lap at top)
  const uint8_t maxScroll = snapMaxScroll;
  if (visRowCnt == 0) {
    const char *emptyMsg = isEs ? "SIN VUELTAS EN ESTA TANDA TODAVÍA"
                                : "NO COMPLETED LAPS THIS SESSION YET";
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_LG, emptyMsg, 560), emptyMsg,
                  300, 210, mut, bg, 1);
  } else {
    for (uint8_t row = 0; row < visRowCnt; row++) {
      const StintLapRecord &r = visRows[row];
      const int ry = 99 + (int)row * 46;
      const uint16_t rowBg = ((row & 1U) == 0U) ? surf : bg;
      canvas.fillRoundRect(10, ry, 580, 42, 5, rowBg);

      const bool isBest = (r.flag == LAP_VALID && bestSec > 0.0f &&
                           fabsf(r.lapSec - bestSec) < 0.005f);
      const float dSec =
          (r.flag == LAP_VALID && bestSec > 0.0f) ? (r.lapSec - bestSec) : 0.0f;
      const uint16_t timeCol =
          (r.flag == LAP_INVALID)
              ? red
              : ((r.flag != LAP_VALID)
                     ? amb
                     : (isBest ? purp : ((dSec <= 0.50f) ? grn : wht)));

      char lNum[10], tStr[16], dStr[14], sStr[36], spdStr[12];
      snprintf(lNum, sizeof(lNum), "L%02u", (unsigned)r.lapNum);
      hud_pure::formatLapTimeMs(r.lapSec, tStr, sizeof(tStr));
      if (r.flag != LAP_VALID) {
        snprintf(dStr, sizeof(dStr), "--");
      } else if (isBest) {
        snprintf(dStr, sizeof(dStr), "BEST");
      } else {
        snprintf(dStr, sizeof(dStr), "+%.2f", (double)dSec);
      }
      if (r.sec[0] > 0.05f || r.sec[1] > 0.05f || r.sec[2] > 0.05f) {
        char s1[10], s2[10], s3[10];
        if (r.sec[0] > 0.05f)
          snprintf(s1, sizeof(s1), "%.1f", (double)r.sec[0]);
        else
          snprintf(s1, sizeof(s1), "--");
        if (r.sec[1] > 0.05f)
          snprintf(s2, sizeof(s2), "%.1f", (double)r.sec[1]);
        else
          snprintf(s2, sizeof(s2), "--");
        if (r.sec[2] > 0.05f)
          snprintf(s3, sizeof(s3), "%.1f", (double)r.sec[2]);
        else
          snprintf(s3, sizeof(s3), "--");
        snprintf(sStr, sizeof(sStr), "%s / %s / %s", s1, s2, s3);
      } else {
        snprintf(sStr, sizeof(sStr), "-- / -- / --");
      }
      snprintf(spdStr, sizeof(spdStr), "%.0f",
               (double)fmtSpeed(r.topSpeedKph, st.unitsImperial));

      const int tyMid = ry + (42 - (int)FONT_UI_MD.capHeight) / 2;
      hudDrawAaText(canvas, FONT_UI_MD, lNum, 16, tyMid, cyn, rowBg, 0);
      const uint16_t drvSigCol =
          hudCol(hud_pure::driverSignatureColor565(r.driverIdx), ng);
      const uint16_t drvTxtCol = hud_pure::driverSignatureText565(r.driverIdx);
      canvas.fillRoundRect(56, ry + 8, 48, 26, 4, drvSigCol);
      hudDrawAaText(canvas, FONT_UI_SUB, r.driverTag, 80,
                    ry + 8 + (26 - (int)FONT_UI_SUB.capHeight) / 2, drvTxtCol,
                    drvSigCol, 1);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, tStr, 96), tStr, 112,
                    tyMid, timeCol, rowBg, 0);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, dStr, 76), dStr, 214,
                    ry + (42 - (int)FONT_UI_SM.capHeight) / 2,
                    isBest ? purp : (r.flag == LAP_VALID ? amb : mut), rowBg,
                    0);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, sStr, 174), sStr, 296,
                    ry + (42 - (int)FONT_UI_SM.capHeight) / 2, wht, rowBg, 0);
      hudDrawAaText(canvas, FONT_UI_MD, spdStr, 518, tyMid, mut, rowBg, 2);

      // Status Pill (x=532..584)
      const char *flTxt = (r.flag == LAP_INVALID)
                              ? "INV"
                              : ((r.flag == LAP_OUTLAP)
                                     ? "OUT"
                                     : ((r.flag == LAP_INLAP) ? "IN" : "OK"));
      const uint16_t flBg =
          (r.flag == LAP_INVALID)
              ? hudCol(COLOR_RED_BG, ng)
              : ((r.flag != LAP_VALID) ? hudCol(COLOR_AMBER_BG, ng)
                                       : hudCol(COLOR_EMERALD_BG, ng));
      const uint16_t flFg =
          (r.flag == LAP_INVALID) ? red : ((r.flag != LAP_VALID) ? amb : grn);
      canvas.fillRoundRect(532, ry + 8, 52, 26, 4, flBg);
      canvas.drawRoundRect(532, ry + 8, 52, 26, 4, flFg);
      hudDrawAaText(canvas, FONT_UI_SUB, flTxt, 558,
                    ry + 8 + (26 - (int)FONT_UI_SUB.capHeight) / 2, flFg, flBg,
                    1);
    }
  }

  // Bottom Scroll & Clear Controls (y=384..440)
  const bool canUp = (snapScroll > 0);
  const bool canDn = (snapScroll < maxScroll);
  const uint16_t upBg = hudCol(canUp ? COLOR_CYAN_BG : COLOR_PANEL, ng);
  const uint16_t upCol = canUp ? cyn : mut;
  canvas.fillRoundRect(10, 384, 142, 54, 8, upBg);
  canvas.drawRoundRect(10, 384, 142, 54, 8, canUp ? cyn : brd);
  hudDrawAaText(canvas, FONT_UI_MD, isEs ? "< SUBIR" : "< UP", 81,
                384 + (54 - (int)FONT_UI_MD.capHeight) / 2, upCol, upBg, 1);

  char pgInfo[28];
  if (snapCount == 0) {
    snprintf(pgInfo, sizeof(pgInfo), "0 / 0");
  } else {
    uint8_t firstR = snapScroll + 1U;
    uint8_t lastR = min<uint8_t>(snapCount, snapScroll + VISIBLE_ROWS);
    snprintf(pgInfo, sizeof(pgInfo), "%u-%u / %u", (unsigned)firstR,
             (unsigned)lastR, (unsigned)snapCount);
  }
  canvas.fillRoundRect(160, 384, 140, 54, 8, surf);
  canvas.drawRoundRect(160, 384, 140, 54, 8, brd);
  hudDrawAaText(canvas, FONT_UI_MD, pgInfo, 230,
                384 + (54 - (int)FONT_UI_MD.capHeight) / 2, wht, surf, 1);

  const uint16_t dnBg = hudCol(canDn ? COLOR_CYAN_BG : COLOR_PANEL, ng);
  const uint16_t dnCol = canDn ? cyn : mut;
  canvas.fillRoundRect(308, 384, 142, 54, 8, dnBg);
  canvas.drawRoundRect(308, 384, 142, 54, 8, canDn ? cyn : brd);
  hudDrawAaText(canvas, FONT_UI_MD, isEs ? "BAJAR >" : "DOWN >", 379,
                384 + (54 - (int)FONT_UI_MD.capHeight) / 2, dnCol, dnBg, 1);

  if (st.friendsModeLocked) {
    const uint16_t bBg = hudCol(COLOR_AMBER_BG, ng);
    canvas.fillRoundRect(458, 384, 132, 54, 8, bBg);
    canvas.drawRoundRect(458, 384, 132, 54, 8, amb);
    const char *bkTxt = isEs ? "PILOTOS" : "DRIVERS";
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, bkTxt, 118), bkTxt, 524,
                  384 + (54 - (int)FONT_UI_MD.capHeight) / 2, amb, bBg, 1);
  } else {
    const bool clearArmed =
        (s_pitLapsClearConfirmUntilMs != 0 &&
         (int32_t)(millis() - s_pitLapsClearConfirmUntilMs) < 0);
    const uint16_t clBg = hudCol(clearArmed ? COLOR_RED : COLOR_RED_BG, ng);
    const uint16_t clBrd = clearArmed ? hudCol(COLOR_WHITE, ng) : red;
    const uint16_t clFg = clearArmed ? hudCol(COLOR_WHITE, ng) : red;
    canvas.fillRoundRect(458, 384, 132, 54, 8, clBg);
    canvas.drawRoundRect(458, 384, 132, 54, 8, clBrd);
    const char *clTxt = clearArmed ? (isEs ? "CONFIRMAR" : "CONFIRM")
                                   : (isEs ? "BORRAR" : "CLEAR");
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, clTxt, 118), clTxt, 524,
                  384 + (54 - (int)FONT_UI_MD.capHeight) / 2, clFg, clBg, 1);
  }
}

void renderPitOverlay(const HUDState &st) {
  canvas.fillScreen(COLOR_BG);
  const bool ng = st.nightStageOn;
  const UiLang lang = st.uiLang;
  const bool isEs = (lang == LANG_ES);

  // 4-Tab Header (DRIVERS / TRACKS / LAPS / SYNC) or Friends 3-Tab Header
  if (st.friendsModeLocked) {
    const char *fTabs[3] = {isEs ? "PILOTOS" : "DRIVERS",
                            isEs ? "CLASIF." : "STANDINGS",
                            isEs ? "VUELTAS" : "LAPS"};
    const uint16_t fTabCols[3] = {COLOR_AMBER, COLOR_PURPLE, COLOR_CYAN};
    const MenuIconId fIcons[3] = {MICON_DRIVERS, MICON_TRACK, MICON_FLAG};
    for (int ft = 0; ft < 3; ft++) {
      const bool fAct = (st.friendsOverlayTab == ft);
      const int fx = 6 + ft * 164;
      const uint16_t fBg =
          fAct ? hudCol(fTabCols[ft], ng) : hudCol(COLOR_PANEL, ng);
      const uint16_t fFg = fAct ? COLOR_BG : hudCol(fTabCols[ft], ng);
      canvas.fillRoundRect(fx, 4, 158, 30, 5, fBg);
      canvas.drawRoundRect(fx, 4, 158, 30, 5, hudCol(fTabCols[ft], ng));
      drawMenuIcon(canvas, fIcons[ft], fx + 15, 19, 7, fFg, fBg);
      const HudAaFont &ff = hudPickFitFont(FONT_UI_MD, fTabs[ft], 120);
      hudDrawAaText(canvas, ff, fTabs[ft], fx + 88, 4 + (30 - ff.capHeight) / 2,
                    fFg, fBg, 1);
    }
  } else {
    const char *tabs[4] = {
        hudTr(STR_PIT_TAB_DRIVERS, lang), hudTr(STR_PIT_TAB_TRACKS, lang),
        isEs ? "VUELTAS" : "LAPS", hudTr(STR_PIT_TAB_SYNC, lang)};
    const uint16_t tabCols[4] = {COLOR_EMERALD, COLOR_CYAN, COLOR_PURPLE,
                                 COLOR_AMBER};
    const MenuIconId pitTabIcons[4] = {MICON_DRIVERS, MICON_TRACK, MICON_FLAG,
                                       MICON_CLOUD};
    for (int t = 0; t < 4; t++) {
      const bool act = (t == 2) ? s_pitLapsViewOpen
                                : (!s_pitLapsViewOpen &&
                                   ((t < 2 && (int)st.pitTab == t) ||
                                    (t == 3 && st.pitTab == PIT_TAB_SYNC)));
      const int tx = t * 125;
      uint16_t tBg = act ? hudCol(tabCols[t], ng) : hudCol(COLOR_PANEL, ng);
      uint16_t tFg = act ? COLOR_BG : hudCol(COLOR_GRAY, ng);
      canvas.fillRect(tx, 0, 123, 38, tBg);
      drawMenuIcon(canvas, pitTabIcons[t], tx + 14, 19, 6, tFg, tBg);
      const HudAaFont &tf = hudPickFitFont(FONT_UI_MD, tabs[t], 90);
      hudDrawAaText(canvas, tf, tabs[t], tx + 72, (38 - tf.capHeight) / 2, tFg,
                    tBg, 1);
    }
  }
  uint16_t clBg = hudCol(COLOR_RED, ng);
  const char *clsTxt = hudTr(STR_CLOSE, lang);
  canvas.fillRoundRect(504, 4, 90, 30, 5, clBg);
  uint16_t clFg = hudCol(COLOR_WHITE, ng);
  canvas.drawLine(512, 14, 521, 23, clFg);
  canvas.drawLine(513, 14, 522, 23, clFg);
  canvas.drawLine(512, 23, 521, 14, clFg);
  canvas.drawLine(513, 23, 522, 14, clFg);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, clsTxt, 62), clsTxt, 557,
                4 + (30 - FONT_UI_MD.capHeight) / 2, clFg, clBg, 1);
  canvas.drawFastHLine(0, 39, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));

  const DriverProfile &actDrv =
      st.drivers[st.activeDriverIdx % MAX_DRIVER_PROFILES];

  if (st.driverTagEditOpen || st.trackNameEditOpen) {
    const bool trkKb = st.trackNameEditOpen;
    const bool nameAct = trkKb ? true : (st.driverEditField == 0);
    const uint16_t nBg = hudCol(nameAct ? COLOR_CYAN_BG : COLOR_PANEL, ng);
    const uint16_t nBrd = hudCol(nameAct ? COLOR_CYAN : COLOR_BORDER, ng);
    canvas.fillRoundRect(8, 44, 402, 50, 7, nBg);
    canvas.drawRoundRect(8, 44, 402, 50, 7, nBrd);
    char nHdr[28], nVal[24];
    if (trkKb) {
      snprintf(nHdr, sizeof(nHdr), "%s (%u/18)",
               isEs ? "NOMBRE TRAZADO" : "CUSTOM NAME",
               (unsigned)strlen(st.editTrackNameBuf));
      snprintf(nVal, sizeof(nVal), "%s_", st.editTrackNameBuf);
    } else {
      snprintf(nHdr, sizeof(nHdr), "%s (%u/15)", isEs ? "NOMBRE" : "NAME",
               (unsigned)strlen(st.editNameBuf));
      snprintf(nVal, sizeof(nVal), "%s%s", st.editNameBuf, nameAct ? "_" : "");
    }
    hudDrawAaText(canvas, FONT_UI_SM, nHdr, 16, 48,
                  hudCol(nameAct ? COLOR_CYAN : COLOR_GRAY, ng), nBg, 0);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, nVal, 386),
                  nVal[0] ? nVal : "_", 16, 68, hudCol(COLOR_WHITE, ng), nBg,
                  0);

    const uint16_t tBg =
        hudCol(trkKb ? (st.editTrackIsStage ? COLOR_AMBER_BG : COLOR_EMERALD_BG)
                     : (!nameAct ? COLOR_CYAN_BG : COLOR_PANEL),
               ng);
    const uint16_t tBrd =
        hudCol(trkKb ? (st.editTrackIsStage ? COLOR_AMBER : COLOR_EMERALD)
                     : (!nameAct ? COLOR_CYAN : COLOR_BORDER),
               ng);
    canvas.fillRoundRect(418, 44, 174, 50, 7, tBg);
    canvas.drawRoundRect(418, 44, 174, 50, 7, tBrd);
    if (trkKb) {
      hudDrawAaText(canvas, FONT_UI_SM, isEs ? "TIPO (TOCA)" : "TYPE (TAP)",
                    426, 48, hudCol(COLOR_GRAY, ng), tBg, 0);
      hudDrawAaText(
          canvas, FONT_UI_LG,
          st.editTrackIsStage ? (isEs ? "TRAMO" : "STAGE")
                              : (isEs ? "CIRCUITO" : "TRACK"),
          505, 67,
          hudCol(st.editTrackIsStage ? COLOR_AMBER : COLOR_EMERALD, ng), tBg,
          1);
    } else {
      char tHdr[20], tVal[8];
      snprintf(tHdr, sizeof(tHdr), "%s (%u/3)", isEs ? "SIGLA" : "TAG",
               (unsigned)strlen(st.editTagBuf));
      snprintf(tVal, sizeof(tVal), "%s%s", st.editTagBuf, !nameAct ? "_" : "");
      hudDrawAaText(canvas, FONT_UI_SM, tHdr, 426, 48,
                    hudCol(!nameAct ? COLOR_CYAN : COLOR_GRAY, ng), tBg, 0);
      hudDrawAaText(canvas, FONT_UI_LG, tVal[0] ? tVal : "_", 505, 67,
                    hudCol(COLOR_AMBER, ng), tBg, 1);
    }

    auto drawKbKey = [&](uint8_t kIdx, int16_t kx, int16_t ky, int16_t kw,
                         int16_t kh, const char *lbl, uint16_t fillC,
                         uint16_t txtC, uint16_t brdC) {
      bool foc = (st.kbFocusIdx == kIdx);
      uint16_t kBg = hudCol(foc ? COLOR_CYAN_BG : fillC, ng);
      uint16_t kBrd = hudCol(foc ? COLOR_CYAN : brdC, ng);
      canvas.fillRoundRect(kx, ky, kw, kh, 6, kBg);
      canvas.drawRoundRect(kx, ky, kw, kh, 6, kBrd);
      const HudAaFont &kf = hudPickFitFont(FONT_UI_MD, lbl, kw - 6);
      hudDrawAaText(canvas, kf, lbl, kx + kw / 2, ky + (kh - kf.capHeight) / 2,
                    hudCol(txtC, ng), kBg, 1);
    };

    // Row 0: 1..0 (indices 0..9)
    for (int c = 0; c < 10; c++) {
      char ch[2] = {pitKbCharForIndex((uint8_t)c), '\0'};
      drawKbKey((uint8_t)c, 12 + c * 58, 100, 54, 50, ch, COLOR_DARK_GRAY,
                COLOR_WHITE, COLOR_BORDER);
    }
    // Row 1: Q..P (indices 10..19)
    for (int c = 0; c < 10; c++) {
      char ch[2] = {pitKbCharForIndex((uint8_t)(10 + c)), '\0'};
      drawKbKey((uint8_t)(10 + c), 12 + c * 58, 156, 54, 52, ch, COLOR_PANEL,
                COLOR_WHITE, COLOR_BORDER);
    }
    // Row 2: A..L (indices 20..28)
    for (int c = 0; c < 9; c++) {
      char ch[2] = {pitKbCharForIndex((uint8_t)(20 + c)), '\0'};
      drawKbKey((uint8_t)(20 + c), 14 + c * 64, 214, 60, 52, ch, COLOR_PANEL,
                COLOR_WHITE, COLOR_BORDER);
    }
    // Row 3: Z..M (indices 29..35) + DEL (36)
    for (int c = 0; c < 7; c++) {
      char ch[2] = {pitKbCharForIndex((uint8_t)(29 + c)), '\0'};
      drawKbKey((uint8_t)(29 + c), 12 + c * 62, 272, 58, 52, ch, COLOR_PANEL,
                COLOR_WHITE, COLOR_BORDER);
    }
    drawKbKey(36, 446, 272, 142, 52, isEs ? "< BORR" : "< DEL", COLOR_RED_BG,
              COLOR_RED, COLOR_RED);

    // Row 4 Action Row: CANCEL (37) | CLR (38) | SPACE (39) | SAVE (40)
    drawKbKey(37, 12, 332, 114, 60, hudTr(STR_CANCEL, lang), COLOR_DARK_GRAY,
              COLOR_AMBER, COLOR_BORDER);
    drawKbKey(38, 132, 332, 96, 60, isEs ? "VACÍO" : "CLR", COLOR_DARK_GRAY,
              COLOR_RED, COLOR_BORDER);
    drawKbKey(39, 234, 332, 190, 60, isEs ? "ESPACIO" : "SPACE", COLOR_PANEL,
              nameAct ? COLOR_WHITE : COLOR_GRAY,
              nameAct ? COLOR_BORDER : COLOR_DARK_GRAY);
    drawKbKey(40, 430, 332, 158, 60, isEs ? "GUARDAR" : "SAVE",
              COLOR_EMERALD_FILL, COLOR_WHITE, COLOR_EMERALD_BRIGHT);

    const char *hintTxt =
        isEs ? "BTN1: SIG  ·  BTN2: TECLA  ·  BTN3: CAMPO/OK"
             : "BTN1: NEXT  ·  BTN2: TYPE  ·  BTN3: FIELD/SAVE";
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, hintTxt, 576), hintTxt,
                  SCREEN_WIDTH / 2, 412, hudCol(COLOR_GRAY, ng), COLOR_BG, 1);
  } else if ((!st.friendsModeLocked && s_pitLapsViewOpen) ||
             (st.friendsModeLocked && st.friendsOverlayTab == 2)) {
    renderPitStintLapsTable(st);
  } else if (st.pitTab == PIT_TAB_DRIVERS) {
    if (st.friendsModeLocked && st.friendsOverlayTab == 1) {
      // TRACK DAY STANDINGS & POST-STINT DEBRIEF (Friends Mode Tab 1)
      const uint8_t sumIdx =
          (st.friendsSummaryReady ? st.friendsLastSummaryDriverIdx
                                  : st.activeDriverIdx) %
          MAX_DRIVER_PROFILES;
      const DriverProfile &sumDrv = st.drivers[sumIdx];
      uint16_t cardBg =
          hudCol(st.friendsSummaryReady ? COLOR_PURPLE_BG : COLOR_PANEL, ng);
      uint16_t cardBrd =
          hudCol(st.friendsSummaryReady ? COLOR_PURPLE : COLOR_BORDER, ng);
      canvas.fillRoundRect(10, 44, 580, 62, 8, cardBg);
      canvas.drawRoundRect(10, 44, 580, 62, 8, cardBrd);

      char sumTitle[48], bBuf[16], theoBuf[16], sumSub[84];
      const float showBest =
          (st.friendsSummaryReady && st.friendsStintBestSec > 0.1f)
              ? st.friendsStintBestSec
              : sumDrv.bestLapSec;
      hud_pure::formatLapTimeMs(showBest, bBuf, sizeof(bBuf));
      snprintf(
          sumTitle, sizeof(sumTitle),
          st.friendsSummaryReady
              ? (isEs ? "RESUMEN TANDA · [%s] %s" : "STINT DEBRIEF · [%s] %s")
              : (isEs ? "PILOTO ACTIVO · [%s] %s" : "ACTIVE DRIVER · [%s] %s"),
          sumDrv.tag, sumDrv.name);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, sumTitle, 380), sumTitle,
                    20, 50, hudCol(COLOR_WHITE, ng), cardBg, 0);
      hudDrawAaText(canvas, FONT_UI_MD, bBuf, 578, 50,
                    hudCol(showBest > 0.1f ? COLOR_EMERALD : COLOR_GRAY, ng),
                    cardBg, 2);

      const float theoSec =
          (sumDrv.bestSec[0] > 0.05f && sumDrv.bestSec[1] > 0.05f &&
           sumDrv.bestSec[2] > 0.05f)
              ? (sumDrv.bestSec[0] + sumDrv.bestSec[1] + sumDrv.bestSec[2])
              : 0.0f;
      if (theoSec > 0.1f) {
        hud_pure::formatLapTimeMs(theoSec, theoBuf, sizeof(theoBuf));
      } else {
        snprintf(theoBuf, sizeof(theoBuf), "--:--.--");
      }
      if (st.friendsSummaryReady) {
        snprintf(sumSub, sizeof(sumSub), "%u %s · %.0f %s · %.2fG · THEO %s",
                 (unsigned)st.friendsStintLaps, isEs ? "VTAS" : "LAPS",
                 (double)(st.unitsImperial
                              ? st.friendsStintTopSpeedKph * 0.621371f
                              : st.friendsStintTopSpeedKph),
                 st.unitsImperial ? "MPH" : "KPH", (double)st.friendsStintMaxG,
                 theoBuf);
      } else {
        snprintf(sumSub, sizeof(sumSub), "%u %s · S%u · %s %s",
                 (unsigned)sumDrv.validLaps,
                 isEs ? "VTAS VÁLIDAS" : "VALID LAPS",
                 (unsigned)(sumDrv.stintCount > 0 ? sumDrv.stintCount : 1),
                 isEs ? "TEÓR" : "THEO", theoBuf);
      }
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, sumSub, 560), sumSub, 20,
                    82, hudCol(COLOR_CYAN, ng), cardBg, 0);

      // Ranked Track Day Leaderboard (top 6 drivers with valid laps)
      float bestLaps[MAX_DRIVER_PROFILES];
      for (int i = 0; i < MAX_DRIVER_PROFILES; i++) {
        bestLaps[i] = st.drivers[i].bestLapSec;
      }
      uint8_t rankedIdx[6] = {};
      const uint8_t nRanked = hud_pure::buildFriendsLeaderboard(
          bestLaps, MAX_DRIVER_PROFILES, rankedIdx, 6);
      if (nRanked == 0) {
        const char *noLapsTxt =
            isEs ? "SIN VUELTAS AÚN · CONDUCE >22 KM/H PARA INICIAR"
                 : "NO LAPS YET · DRIVE >22 KM/H TO AUTO-START";
        hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, noLapsTxt, 560),
                      noLapsTxt, SCREEN_WIDTH / 2, 224, hudCol(COLOR_GRAY, ng),
                      COLOR_BG, 1);
      } else {
        const float p1Sec = st.drivers[rankedIdx[0]].bestLapSec;
        for (uint8_t r = 0; r < nRanked; r++) {
          const uint8_t dIdx = rankedIdx[r];
          const DriverProfile &rd = st.drivers[dIdx];
          const int ry = 114 + (int)r * 42;
          const bool isAct = (dIdx == st.activeDriverIdx);
          const bool isP1 = (r == 0);
          uint16_t rBg = hudCol(isP1 ? COLOR_PURPLE_BG
                                     : (isAct ? COLOR_EMERALD_BG : COLOR_PANEL),
                                ng);
          uint16_t rBrd =
              hudCol(isP1 ? COLOR_PURPLE
                          : (isAct ? COLOR_EMERALD_BRIGHT : COLOR_BORDER),
                     ng);
          canvas.fillRoundRect(12, ry, 576, 38, 6, rBg);
          canvas.drawRoundRect(12, ry, 576, 38, 6, rBrd);

          char posTxt[6];
          snprintf(posTxt, sizeof(posTxt), "P%u", (unsigned)(r + 1));
          uint16_t pBg = hudCol(isP1 ? COLOR_PURPLE : COLOR_DARK_GRAY, ng);
          canvas.fillRoundRect(18, ry + 6, 38, 26, 4, pBg);
          hudDrawAaText(canvas, FONT_UI_SM, posTxt, 37, ry + 12, COLOR_WHITE,
                        pBg, 1);

          char drvLbl[28];
          snprintf(drvLbl, sizeof(drvLbl), "%s", rd.name);
          const uint16_t dSigCol =
              hudCol(hud_pure::driverSignatureColor565(dIdx), ng);
          const uint16_t dSigTxt = hud_pure::driverSignatureText565(dIdx);
          canvas.fillRoundRect(62, ry + 6, 48, 26, 4, dSigCol);
          hudDrawAaText(canvas, FONT_UI_SUB, rd.tag, 86,
                        ry + 6 + (26 - (int)FONT_UI_SUB.capHeight) / 2,
                        dSigTxt, dSigCol, 1);
          hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, drvLbl, 168), drvLbl,
                        118, ry + 10, hudCol(COLOR_WHITE, ng), rBg, 0);

          char lapCntTxt[16], tStr[16], gapStr[36];
          snprintf(lapCntTxt, sizeof(lapCntTxt), "%u%s", (unsigned)rd.validLaps,
                   isEs ? "V" : "L");
          hudDrawAaText(canvas, FONT_UI_SM, lapCntTxt, 316, ry + 12,
                        hudCol(COLOR_GRAY, ng), rBg, 1);

          hud_pure::formatLapTimeMs(rd.bestLapSec, tStr, sizeof(tStr));
          if (isP1) {
            snprintf(gapStr, sizeof(gapStr), "%s", tStr);
          } else {
            const float diffS = min(999.99f, max(0.0f, rd.bestLapSec - p1Sec));
            snprintf(gapStr, sizeof(gapStr), "%.12s (+%.2fs)", tStr,
                     (double)diffS);
          }
          hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, gapStr, 232), gapStr,
                        578, ry + 10,
                        hudCol(isP1 ? COLOR_EMERALD : COLOR_AMBER, ng), rBg, 2);
        }
      }

      // Split Footer (y=382..440): 3-Way DELTA TARGET toggle (left) + NEXT
      // DRIVER (right)
      const uint8_t dtMode1 = st.deltaTargetMode;
      uint16_t dBg = hudCol(
          dtMode1 == (uint8_t)hud_pure::DELTA_TGT_LEADER
              ? COLOR_PURPLE_BG
              : (dtMode1 == (uint8_t)hud_pure::DELTA_TGT_AUTO_RIVAL
                     ? COLOR_CYAN_BG
                     : COLOR_EMERALD_BG),
          ng);
      uint16_t dBrd = hudCol(
          dtMode1 == (uint8_t)hud_pure::DELTA_TGT_LEADER
              ? COLOR_PURPLE
              : (dtMode1 == (uint8_t)hud_pure::DELTA_TGT_AUTO_RIVAL
                     ? COLOR_CYAN
                     : COLOR_EMERALD),
          ng);
      canvas.fillRoundRect(12, 382, 282, 54, 8, dBg);
      canvas.drawRoundRect(12, 382, 282, 54, 8, dBrd);
      char dBtnTxt[36];
      if (dtMode1 == (uint8_t)hud_pure::DELTA_TGT_LEADER) {
        snprintf(dBtnTxt, sizeof(dBtnTxt),
                 isEs ? "DELTA: VS P1 [%s]" : "DELTA: VS P1 [%s]",
                 st.track.overallBestTag);
      } else if (dtMode1 == (uint8_t)hud_pure::DELTA_TGT_AUTO_RIVAL) {
        snprintf(dBtnTxt, sizeof(dBtnTxt),
                 isEs ? "DELTA: RIVAL [%s]" : "DELTA: RIVAL [%s]",
                 st.track.activeRivalTag);
      } else {
        snprintf(dBtnTxt, sizeof(dBtnTxt),
                 isEs ? "DELTA: SU MEJOR" : "DELTA: OWN PB");
      }
      const HudAaFont &df = hudPickFitFont(FONT_UI_MD, dBtnTxt, 264);
      hudDrawAaText(canvas, df, dBtnTxt, 153, 382 + (54 - df.capHeight) / 2,
                    dBrd, dBg, 1);

      uint16_t nBg = hudCol(COLOR_EMERALD_FILL, ng);
      canvas.fillRoundRect(306, 382, 282, 54, 8, nBg);
      canvas.drawRoundRect(306, 382, 282, 54, 8,
                           hudCol(COLOR_EMERALD_BRIGHT, ng));
      const char *nxtTxt = isEs ? "SIG. PILOTO >" : "NEXT DRIVER >";
      const HudAaFont &nf = hudPickFitFont(FONT_UI_MD, nxtTxt, 264);
      hudDrawAaText(canvas, nf, nxtTxt, 447, 382 + (54 - nf.capHeight) / 2,
                    COLOR_WHITE, nBg, 1);
    } else if (st.friendsModeLocked) {
      uint8_t created[MAX_DRIVER_PROFILES] = {};
      const uint8_t createdCnt = hudBuildFriendsCreatedDrivers(st, created);
      uint8_t curPos = 0;
      uint8_t actIdx = created[0];
      for (uint8_t c = 0; c < createdCnt; c++) {
        if (created[c] == st.activeDriverIdx) {
          curPos = c;
          actIdx = created[c];
          break;
        }
      }
      const DriverProfile &curDrv = st.drivers[actIdx % MAX_DRIVER_PROFILES];
      const uint8_t nextIdx =
          hud_pure::stepCreatedDriver(created, createdCnt, actIdx, +1);
      const DriverProfile &nextDrv = st.drivers[nextIdx % MAX_DRIVER_PROFILES];

      // Full-screen tappable active driver card (y=46..374) with signature
      // color border + tag badge so everyone immediately knows who's driving!
      const uint16_t sigCol =
          hudCol(hud_pure::driverSignatureColor565(actIdx), ng);
      const uint16_t sigTxt = hud_pure::driverSignatureText565(actIdx);
      const uint16_t cardBg = hudCol(COLOR_PANEL, ng);
      canvas.fillRoundRect(10, 46, 580, 328, 12, cardBg);
      canvas.drawRoundRect(10, 46, 580, 328, 12, sigCol);
      canvas.drawRoundRect(11, 47, 578, 326, 11, sigCol);

      // Top metadata strip: [TAG] pill + 1/N index (left), active best/laps
      // (right)
      canvas.fillRoundRect(24, 58, 72, 30, 6, sigCol);
      hudDrawAaText(canvas, FONT_UI_MD, curDrv.tag, 60,
                    58 + (30 - (int)FONT_UI_MD.capHeight) / 2, sigTxt, sigCol,
                    1);

      char idxBuf[28];
      snprintf(idxBuf, sizeof(idxBuf), "%s %u/%u", isEs ? "PILOTO" : "DRIVER",
               (unsigned)(curPos + 1U), (unsigned)createdCnt);
      hudDrawAaText(canvas, FONT_UI_MD, idxBuf, 108,
                    58 + (30 - (int)FONT_UI_MD.capHeight) / 2, sigCol, cardBg,
                    0);

      char rStatBuf[36], bStr[16];
      if (curDrv.bestLapSec > 0.1f) {
        hud_pure::formatLapTimeMs(curDrv.bestLapSec, bStr, sizeof(bStr));
        snprintf(rStatBuf, sizeof(rStatBuf), "%s · %u%s", bStr,
                 (unsigned)curDrv.validLaps, isEs ? "V" : "L");
      } else {
        snprintf(rStatBuf, sizeof(rStatBuf), "%s",
                 isEs ? "LISTO · TOCA CAMBIAR" : "READY · TAP SWITCH");
      }
      hudDrawAaText(
          canvas, hudPickFitFont(FONT_UI_MD, rStatBuf, 270), rStatBuf, 574,
          58 + (30 - (int)FONT_UI_MD.capHeight) / 2,
          hudCol(curDrv.bestLapSec > 0.1f ? COLOR_WHITE : COLOR_GRAY, ng),
          cardBg, 2);

      // Giant full-width active driver name occupying main card center
      const int32_t baseNameW =
          max<int32_t>(1, hudTextWidth(FONT_UI_XL, curDrv.name));
      float nameScale = 536.0f / (float)baseNameW;
      nameScale = constrain(nameScale, 1.0f, 3.1f);
      const float maxHScale =
          152.0f / (float)max<uint8_t>(1, FONT_UI_XL.capHeight);
      if (nameScale > maxHScale)
        nameScale = maxHScale;
      if (nameScale >= 1.08f) {
        const int32_t scaledH =
            (int32_t)lroundf((float)FONT_UI_XL.capHeight * nameScale);
        const int32_t nameY = 194 - scaledH / 2;
        hudDrawAaTextScaled(canvas, FONT_UI_XL, curDrv.name, SCREEN_WIDTH / 2,
                            nameY, hudCol(COLOR_WHITE, ng), cardBg, 1,
                            nameScale);
      } else {
        const HudAaFont &nf = hudPickFitFont(FONT_UI_XL, curDrv.name, 536);
        hudDrawAaText(canvas, nf, curDrv.name, SCREEN_WIDTH / 2,
                      194 - (int)nf.capHeight / 2, hudCol(COLOR_WHITE, ng),
                      cardBg, 1);
      }

      // Small "NEXT DRIVER" preview bar at bottom of card (y=302..358)
      const uint16_t nxtBg = hudCol(COLOR_PANEL, ng);
      const uint16_t nxtBrd =
          hudCol(createdCnt > 1 ? COLOR_CYAN : COLOR_BORDER, ng);
      canvas.fillRoundRect(24, 302, 552, 56, 8, nxtBg);
      canvas.drawRoundRect(24, 302, 552, 56, 8, nxtBrd);
      if (createdCnt > 1) {
        char nxtLbl[44];
        snprintf(nxtLbl, sizeof(nxtLbl), "%s: [%s] %s",
                 isEs ? "SIGUIENTE" : "NEXT", nextDrv.tag, nextDrv.name);
        const HudAaFont &nxf = hudPickFitFont(FONT_UI_MD, nxtLbl, 360);
        hudDrawAaText(canvas, nxf, nxtLbl, 40,
                      302 + (56 - (int)nxf.capHeight) / 2,
                      hudCol(COLOR_WHITE, ng), nxtBg, 0);
        const char *tapHint = isEs ? "TOCA PANTALLA >" : "TAP SCREEN >";
        hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, tapHint, 165), tapHint,
                      560, 302 + (56 - (int)FONT_UI_SM.capHeight) / 2,
                      hudCol(COLOR_CYAN, ng), nxtBg, 2);
      } else {
        const char *onlyTxt =
            isEs ? "1 PILOTO CREADO · TOCA CERRAR PARA CONDUCIR"
                 : "1 CREATED DRIVER · TAP CLOSE TO DRIVE";
        const HudAaFont &olf = hudPickFitFont(FONT_UI_SM, onlyTxt, 524);
        hudDrawAaText(canvas, olf, onlyTxt, SCREEN_WIDTH / 2,
                      302 + (56 - (int)olf.capHeight) / 2,
                      hudCol(COLOR_GRAY, ng), nxtBg, 1);
      }

      // Footer bar (y=382..436): 3-Way DELTA TARGET (left) + STANDINGS &
      // UNLOCK HINT (right)
      const uint8_t dtMode0 = st.deltaTargetMode;
      uint16_t dBg = hudCol(
          dtMode0 == (uint8_t)hud_pure::DELTA_TGT_LEADER
              ? COLOR_PURPLE_BG
              : (dtMode0 == (uint8_t)hud_pure::DELTA_TGT_AUTO_RIVAL
                     ? COLOR_CYAN_BG
                     : COLOR_EMERALD_BG),
          ng);
      uint16_t dBrd = hudCol(
          dtMode0 == (uint8_t)hud_pure::DELTA_TGT_LEADER
              ? COLOR_PURPLE
              : (dtMode0 == (uint8_t)hud_pure::DELTA_TGT_AUTO_RIVAL
                     ? COLOR_CYAN
                     : COLOR_EMERALD),
          ng);
      canvas.fillRoundRect(12, 382, 282, 54, 8, dBg);
      canvas.drawRoundRect(12, 382, 282, 54, 8, dBrd);
      char dBtnTxt[36];
      if (dtMode0 == (uint8_t)hud_pure::DELTA_TGT_LEADER) {
        snprintf(dBtnTxt, sizeof(dBtnTxt),
                 isEs ? "DELTA: VS P1 [%s]" : "DELTA: VS P1 [%s]",
                 st.track.overallBestTag);
      } else if (dtMode0 == (uint8_t)hud_pure::DELTA_TGT_AUTO_RIVAL) {
        snprintf(dBtnTxt, sizeof(dBtnTxt),
                 isEs ? "DELTA: RIVAL [%s]" : "DELTA: RIVAL [%s]",
                 st.track.activeRivalTag);
      } else {
        snprintf(dBtnTxt, sizeof(dBtnTxt),
                 isEs ? "DELTA: SU MEJOR" : "DELTA: OWN PB");
      }
      const HudAaFont &df = hudPickFitFont(FONT_UI_MD, dBtnTxt, 264);
      hudDrawAaText(canvas, df, dBtnTxt, 153, 382 + (54 - df.capHeight) / 2,
                    dBrd, dBg, 1);

      uint16_t lbBg = hudCol(COLOR_PANEL, ng);
      canvas.fillRoundRect(306, 382, 282, 54, 8, lbBg);
      canvas.drawRoundRect(306, 382, 282, 54, 8, hudCol(COLOR_AMBER, ng));
      const char *lbTxt = isEs ? "CLASIF. >" : "STANDINGS >";
      const HudAaFont &lf = hudPickFitFont(FONT_UI_MD, lbTxt, 260);
      hudDrawAaText(canvas, lf, lbTxt, 447, 392, hudCol(COLOR_AMBER, ng), lbBg,
                    1);
      const char *subTxt =
          isEs ? "MANTÉN PANTALLA 10s DESBLOQ." : "HOLD SCREEN 10s UNLOCK";
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, subTxt, 264), subTxt,
                    447, 417, hudCol(COLOR_GRAY, ng), lbBg, 1);
    } else {
      const int totalDrvPages = max(1, (int)((MAX_DRIVER_PROFILES + 7) / 8));
      const int drvPage =
          constrain((int)st.pitFocusIdx / 8, 0, totalDrvPages - 1);
      const int startDrv = drvPage * 8;
      // Full-width summary strip (y=44..72)
      char drvBestStr[16], ovBestStr[16], sumLine[80];
      hud_pure::formatLapTimeMs(actDrv.bestLapSec, drvBestStr,
                                sizeof(drvBestStr));
      hud_pure::formatLapTimeMs(st.track.overallBestLapSec, ovBestStr,
                                sizeof(ovBestStr));
      snprintf(
          sumLine, sizeof(sumLine), "%s: [%s] S%u L%u · %s %s · %s %s (%s)",
          hudTr(STR_DRIVER_LBL, lang), actDrv.tag,
          (unsigned)(st.activeStintNum > 0 ? st.activeStintNum : 1),
          (unsigned)(st.lapNum > 0 ? st.lapNum : 1), hudTr(STR_DRV_BEST, lang),
          drvBestStr, hudTr(STR_OVERALL_BEST, lang), ovBestStr,
          st.track.overallBestTag);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, sumLine, 576), sumLine,
                    12, 52, hudCol(COLOR_CYAN, ng), COLOR_BG, 0);

      // 2x4 Driver Profile Grid (8 drivers per page, y=82..308, matching Tracks
      // height/stride)
      for (int slot = 0; slot < 8; slot++) {
        int i = startDrv + slot;
        if (i >= MAX_DRIVER_PROFILES)
          break;
        int col = slot % 2;
        int row = slot / 2;
        int bx = 10 + col * 294;
        int by = 82 + row * 58;
        bool isAct = (i == (int)st.activeDriverIdx);
        bool isFoc = (i == st.pitFocusIdx);
        const DriverProfile &d = st.drivers[i];
        const uint16_t drvSig =
            hudCol(hud_pure::driverSignatureColor565((uint8_t)i), ng);
        const uint16_t drvTxt =
            hud_pure::driverSignatureText565((uint8_t)i);
        uint16_t dBg = hudCol(isAct ? COLOR_PANEL_ALT
                                    : (isFoc ? COLOR_CYAN_BG : COLOR_PANEL),
                              ng);
        canvas.fillRoundRect(bx, by, 286, 52, 7, dBg);
        canvas.drawRoundRect(bx, by, 286, 52, 7,
                             isAct ? drvSig
                                   : hudCol(isFoc ? COLOR_CYAN : COLOR_BORDER,
                                            ng));

        canvas.fillRoundRect(bx + 8, by + 6, 54, 22, 5, drvSig);
        hudDrawAaText(canvas, FONT_UI_SM, d.tag, bx + 35, by + 11, drvTxt,
                      drvSig, 1);

        hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, d.name, 206), d.name,
                      bx + 70, by + 8, hudCol(COLOR_WHITE, ng), dBg, 0);

        char bStr[16], meta[52];
        hud_pure::formatLapTimeMs(d.bestLapSec, bStr, sizeof(bStr));
        uint16_t dLap = isAct
                            ? (uint16_t)(st.lapNum > 0 ? st.lapNum : 1)
                            : (uint16_t)(d.stintLapNum > 0 ? d.stintLapNum : 1);
        snprintf(meta, sizeof(meta), "S%u L%u · %u %s · %s",
                 (unsigned)(d.stintCount > 0 ? d.stintCount : 1),
                 (unsigned)dLap, (unsigned)d.validLaps, isEs ? "VTA" : "LAP",
                 bStr);
        hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, meta, 266), meta,
                      bx + 10, by + 34, hudCol(COLOR_GRAY, ng), dBg, 0);
      }

      // Bottom Pagination Strip (y=320..366, matching PIT_TAB_TRACKS)
      uint16_t navBg = hudCol(COLOR_PANEL, ng);
      canvas.fillRoundRect(12, 320, 118, 46, 7, navBg);
      canvas.drawRoundRect(
          12, 320, 118, 46, 7,
          hudCol(totalDrvPages > 1 ? COLOR_CYAN : COLOR_BORDER, ng));
      hudDrawAaText(canvas, FONT_UI_MD, isEs ? "< ANT" : "< PREV", 71, 335,
                    hudCol(totalDrvPages > 1 ? COLOR_CYAN : COLOR_GRAY, ng),
                    navBg, 1);

      char pgTxt[36], actLbl[48];
      snprintf(pgTxt, sizeof(pgTxt), "%s %d/%d (%u)", isEs ? "PAG" : "PG",
               drvPage + 1, totalDrvPages, (unsigned)MAX_DRIVER_PROFILES);
      hudDrawAaText(canvas, FONT_UI_SM, pgTxt, SCREEN_WIDTH / 2, 325,
                    hudCol(COLOR_WHITE, ng), COLOR_BG, 1);
      snprintf(actLbl, sizeof(actLbl), "[%s] %s", actDrv.tag, actDrv.name);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, actLbl, 320), actLbl,
                    SCREEN_WIDTH / 2, 347, hudCol(COLOR_EMERALD, ng), COLOR_BG,
                    1);

      canvas.fillRoundRect(470, 320, 118, 46, 7, navBg);
      canvas.drawRoundRect(
          470, 320, 118, 46, 7,
          hudCol(totalDrvPages > 1 ? COLOR_CYAN : COLOR_BORDER, ng));
      hudDrawAaText(canvas, FONT_UI_MD, isEs ? "SIG >" : "NEXT >", 529, 335,
                    hudCol(totalDrvPages > 1 ? COLOR_CYAN : COLOR_GRAY, ng),
                    navBg, 1);

      // Footer bar (y=382..440) - EDIT PROFILE only outside Friends Mode
      const char *b0 = hudTr(STR_NEW_STINT, lang);
      const char *b1 = hudTr(STR_EDIT_TAG, lang);
      const char *b2 = (st.track.curLapFlag == LAP_INLAP)
                           ? hudTr(STR_INLAP_ON, lang)
                           : hudTr(STR_MARK_INLAP, lang);
      drawBleFooterBtns(b0, COLOR_CYAN, b1, COLOR_AMBER, b2,
                        st.track.curLapFlag == LAP_INLAP ? COLOR_PURPLE
                                                         : COLOR_EMERALD_FILL,
                        ng);
    }
  } else if (st.pitTab == PIT_TAB_TRACKS) {
    TrackSessionManager &tm = TrackSessionManager::instance();
    RecceEngine &re = RecceEngine::instance();
    const uint8_t flt = (st.pitTrackFilter <= 6) ? st.pitTrackFilter : 0;
    const bool isRecceSub = (flt == 6);
    const bool inTrackGroup = (!isRecceSub && s_pitOpenTrackGroup[0] != '\0');
    const uint8_t nFlt =
        isRecceSub ? hudStageBrowserCount()
                   : (inTrackGroup
                          ? tm.groupLayoutCount(flt, s_pitOpenTrackGroup)
                          : tm.groupedBrowserCount(flt));
    const int totalPages = max(1, (int)((nFlt + 5) / 6));
    const int curPage =
        (nFlt > 0) ? constrain((int)st.pitFocusIdx / 6, 0, totalPages - 1) : 0;

    // 2-Row Large Category Filter Buttons (y=44..130):
    // Row 1 (y=44..84, 138x40): ALL | ESP | FIA | IMSA  (Closed Loops)
    // Row 2 (y=90..130, 186x40): WEC | CUSTOM | STAGES  (or Group Back Banner)
    const char *fLbls[7] = {hudTr(STR_PIT_FLT_ALL, lang),
                            hudTr(STR_PIT_FLT_SPAIN, lang),
                            "FIA",
                            "IMSA",
                            "WEC",
                            isEs ? "PERS." : "CUSTOM",
                            isEs ? "TRAMOS" : "STAGES"};
    static const int16_t fRectX[7] = {12, 158, 304, 450, 12, 206, 402};
    static const int16_t fRectY[7] = {44, 44, 44, 44, 90, 90, 90};
    static const int16_t fRectW[7] = {138, 138, 138, 138, 186, 188, 186};
    const int fEnd = inTrackGroup ? 4 : 7;
    for (int f = 0; f < fEnd; f++) {
      const int fx = fRectX[f];
      const int fy = fRectY[f];
      const int fw = fRectW[f];
      const int fh = 40;
      bool on = (flt == f);
      uint8_t fCnt =
          (f == 6) ? hudStageBrowserCount() : tm.groupedBrowserCount((uint8_t)f);
      char pillTxt[24];
      snprintf(pillTxt, sizeof(pillTxt), "%s (%u)", fLbls[f], (unsigned)fCnt);
      uint16_t fBg = hudCol(
          on ? (f == 6 ? COLOR_PURPLE : (f == 5 ? COLOR_AMBER : COLOR_CYAN))
             : COLOR_PANEL,
          ng);
      uint16_t fBrd = hudCol(
          on ? COLOR_WHITE
             : (f == 6 ? COLOR_PURPLE : (f == 5 ? COLOR_AMBER : COLOR_BORDER)),
          ng);
      canvas.fillRoundRect(fx, fy, fw, fh, 7, fBg);
      canvas.drawRoundRect(fx, fy, fw, fh, 7, fBrd);
      if (on) {
        canvas.drawRoundRect(fx + 1, fy + 1, fw - 2, fh - 2, 6, fBrd);
      }
      const HudAaFont &pf = hudPickFitFont(FONT_UI_MD, pillTxt, fw - 12);
      hudDrawAaText(canvas, pf, pillTxt, fx + fw / 2,
                    fy + (fh - (int)pf.capHeight) / 2,
                    on ? (f == 6 ? COLOR_WHITE : COLOR_BG)
                       : hudCol(f == 6 ? COLOR_PURPLE
                                       : (f == 5 ? COLOR_AMBER : COLOR_WHITE),
                                ng),
                    fBg, 1);
    }
    if (inTrackGroup) {
      // Group navigation header bar (y=90..130): [< BACK] + Group Title
      uint16_t bkBg = hudCol(COLOR_CYAN_BG, ng);
      uint16_t bkBrd = hudCol(COLOR_CYAN, ng);
      canvas.fillRoundRect(12, 90, 126, 40, 7, bkBg);
      canvas.drawRoundRect(12, 90, 126, 40, 7, bkBrd);
      hudDrawAaText(canvas, FONT_UI_MD, isEs ? "< VOLVER" : "< BACK", 75, 102,
                    hudCol(COLOR_CYAN, ng), bkBg, 1);
      uint16_t ghBg = hudCol(COLOR_PANEL, ng);
      canvas.fillRoundRect(146, 90, 442, 40, 7, ghBg);
      canvas.drawRoundRect(146, 90, 442, 40, 7, hudCol(COLOR_EMERALD, ng));
      char ghTxt[44];
      snprintf(ghTxt, sizeof(ghTxt), "%s · %u %s", s_pitOpenTrackGroup,
               (unsigned)nFlt, isEs ? "TRAZADOS" : "LAYOUTS");
      const HudAaFont &ghf = hudPickFitFont(FONT_UI_MD, ghTxt, 424);
      hudDrawAaText(canvas, ghf, ghTxt, 367,
                    90 + (40 - (int)ghf.capHeight) / 2,
                    hudCol(COLOR_WHITE, ng), ghBg, 1);
    }

    // Track or Open-Loop Stage + Recce Cards: 3 rows x 2 columns (6 cards/page,
    // y=136..322)
    if (nFlt == 0) {
      hudDrawAaText(canvas, FONT_UI_MD,
                    isRecceSub
                        ? (isEs ? "SIN TRAMOS NI RECCES · SUBE O CREA ABAJO"
                                : "NO STAGES OR RECCES · UPLOAD OR TAP NEW")
                        : (isEs ? "SIN CIRCUITOS EN ESTE FILTRO"
                                : "NO TRACKS IN THIS FILTER"),
                    SCREEN_WIDTH / 2, 222, hudCol(COLOR_GRAY, ng), COLOR_BG, 1);
    } else {
      const int startPos = curPage * 6;
      const int showN = min(6, (int)nFlt - startPos);
      const int focClamped =
          (nFlt > 0) ? constrain((int)st.pitFocusIdx, 0, (int)nFlt - 1) : 0;
      for (int idx = 0; idx < showN; idx++) {
        const int pos = startPos + idx;
        const int row = idx / 2;
        const int col = idx % 2;
        const int bx = 12 + col * 292;
        const int by = 136 + row * 64;
        const int bw = 284;
        const int bh = 58;
        const bool isFoc = (pos == focClamped);
        if (isRecceSub) {
          bool itemIsStage = false;
          int16_t itemIdx = -1;
          if (!hudStageBrowserResolve((uint8_t)pos, itemIsStage, itemIdx))
            continue;
          if (itemIsStage) {
            const TrackListEntry &e = tm.trackEntry((uint8_t)itemIdx);
            bool isAct = (strcmp(e.id, st.activeTrackId) == 0);
            uint16_t lnkNotes = 0;
            uint8_t lnkPass = 0, lnkCnt = 0;
            bool hasLnk = re.findLinkedRecceSummary(e.id, e.name, lnkNotes,
                                                    lnkPass, lnkCnt);
            uint16_t tBg =
                hudCol(isAct ? COLOR_EMERALD_BG
                             : (isFoc ? COLOR_AMBER_BG : COLOR_PANEL),
                       ng);
            uint16_t tBrd = hudCol(isAct ? COLOR_EMERALD
                                         : (isFoc ? COLOR_AMBER : COLOR_BORDER),
                                   ng);
            canvas.fillRoundRect(bx, by, bw, bh, 7, tBg);
            canvas.drawRoundRect(bx, by, bw, bh, 7, tBrd);
            if (isAct || isFoc) {
              canvas.drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 6, tBrd);
            }
            char shortName[28];
            hudFormatShortTrackName(e.name, e.seriesMask, e.isCustom, shortName,
                                    sizeof(shortName));
            static const HudAaFont *const stgNameFonts[] = {&FONT_UI_MD,
                                                            &FONT_UI_SM};
            const HudAaFont &snf =
                hudPickFitFont(shortName, bw - 20, stgNameFonts, 2);
            hudDrawAaText(canvas, snf, shortName, bx + 10, by + 8,
                          hudCol(COLOR_WHITE, ng), tBg, 0);

            char stgMeta[32];
            snprintf(stgMeta, sizeof(stgMeta), "%.2fKM · ST+FN",
                     (double)e.lengthKm);
            hudDrawAaText(canvas, FONT_UI_SM, stgMeta, bx + 10, by + 35,
                          hudCol(isAct ? COLOR_EMERALD : COLOR_GRAY, ng), tBg,
                          0);
            char recTag[24];
            if (hasLnk) {
              snprintf(recTag, sizeof(recTag), "%uN P%u", (unsigned)lnkNotes,
                       (unsigned)lnkPass);
            } else {
              snprintf(recTag, sizeof(recTag), "AUTO");
            }
            hudDrawAaText(canvas, FONT_UI_SM, recTag, bx + bw - 10, by + 35,
                          hudCol(hasLnk ? COLOR_PURPLE : COLOR_AMBER, ng), tBg,
                          2);
          } else {
            const RecceFileEntry &reEnt = re.savedEntry((uint8_t)itemIdx);
            bool isAct = (st.activeRecceFile[0] &&
                          strcmp(reEnt.filename, st.activeRecceFile) == 0);
            uint16_t tBg =
                hudCol(isAct ? COLOR_EMERALD_BG
                             : (isFoc ? COLOR_PURPLE_BG : COLOR_PANEL),
                       ng);
            uint16_t tBrd = hudCol(
                isAct ? COLOR_EMERALD : (isFoc ? COLOR_PURPLE : COLOR_BORDER),
                ng);
            canvas.fillRoundRect(bx, by, bw, bh, 7, tBg);
            canvas.drawRoundRect(bx, by, bw, bh, 7, tBrd);
            if (isAct || isFoc) {
              canvas.drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 6, tBrd);
            }
            char titleBuf[36];
            snprintf(titleBuf, sizeof(titleBuf), "%s · P%u", reEnt.displayName,
                     (unsigned)reEnt.passNum);
            static const HudAaFont *const recTitleFonts[] = {&FONT_UI_MD,
                                                             &FONT_UI_SM};
            const HudAaFont &rtf =
                hudPickFitFont(titleBuf, bw - 20, recTitleFonts, 2);
            hudDrawAaText(canvas, rtf, titleBuf, bx + 10, by + 8,
                          hudCol(COLOR_WHITE, ng), tBg, 0);

            char recMeta[28];
            snprintf(recMeta, sizeof(recMeta), "%.2fKM · %uN",
                     (double)reEnt.lengthKm, (unsigned)reEnt.noteCount);
            hudDrawAaText(canvas, FONT_UI_SM, recMeta, bx + 10, by + 35,
                          hudCol(isAct ? COLOR_EMERALD : COLOR_GRAY, ng), tBg,
                          0);
            const char *gTag =
                reEnt.hasStGate ? (reEnt.hasFnGate ? "ST+FN" : "S/F") : "RECCE";
            hudDrawAaText(canvas, FONT_UI_SM, gTag, bx + bw - 10, by + 35,
                          hudCol(COLOR_PURPLE, ng), tBg, 2);
          }
        } else if (inTrackGroup) {
          int16_t realIdx =
              tm.groupLayoutTrackIndex(flt, s_pitOpenTrackGroup, (uint8_t)pos);
          if (realIdx < 0)
            continue;
          const TrackListEntry &e = tm.trackEntry((uint8_t)realIdx);
          bool isAct = (strcmp(e.id, st.activeTrackId) == 0);
          uint16_t tBg = hudCol(isAct ? COLOR_EMERALD_BG
                                      : (isFoc ? COLOR_CYAN_BG : COLOR_PANEL),
                                ng);
          uint16_t tBrd = hudCol(
              isAct ? COLOR_EMERALD : (isFoc ? COLOR_CYAN : COLOR_BORDER), ng);
          canvas.fillRoundRect(bx, by, bw, bh, 7, tBg);
          canvas.drawRoundRect(bx, by, bw, bh, 7, tBrd);
          if (isAct || isFoc) {
            canvas.drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 6, tBrd);
          }
          const char *dispTitle = e.layout[0] ? e.layout : e.name;
          static const HudAaFont *const layFonts[] = {&FONT_UI_MD, &FONT_UI_SM};
          const HudAaFont &lnf = hudPickFitFont(dispTitle, bw - 20, layFonts, 2);
          hudDrawAaText(canvas, lnf, dispTitle, bx + 10, by + 8,
                        hudCol(COLOR_WHITE, ng), tBg, 0);
          char trkMeta[28];
          snprintf(trkMeta, sizeof(trkMeta), "%.2fKM · S%u", (double)e.lengthKm,
                   (unsigned)e.sectorCount);
          hudDrawAaText(canvas, FONT_UI_SM, trkMeta, bx + 10, by + 35,
                        hudCol(isAct ? COLOR_EMERALD : COLOR_GRAY, ng), tBg, 0);
          const char *dirTag =
              (strstr(dispTitle, "REV") != nullptr) ? "CCW" : "CW";
          hudDrawAaText(canvas, FONT_UI_SM,
                        isAct ? (isEs ? "ACTIVO" : "ACTIVE") : dirTag,
                        bx + bw - 10, by + 35,
                        hudCol(isAct ? COLOR_EMERALD : COLOR_CYAN, ng), tBg, 2);
        } else {
          TrackBrowserItem item = {};
          if (!tm.groupedBrowserItem(flt, (uint8_t)pos, st.activeTrackId, item))
            continue;
          if (item.isGroup) {
            bool isAct = item.hasActiveTrack;
            uint16_t tBg = hudCol(isAct ? COLOR_EMERALD_BG
                                        : (isFoc ? COLOR_CYAN_BG : COLOR_PANEL),
                                  ng);
            uint16_t tBrd = hudCol(
                isAct ? COLOR_EMERALD : (isFoc ? COLOR_CYAN : COLOR_AMBER), ng);
            canvas.fillRoundRect(bx, by, bw, bh, 7, tBg);
            canvas.drawRoundRect(bx, by, bw, bh, 7, tBrd);
            if (isAct || isFoc) {
              canvas.drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 6, tBrd);
            }
            static const HudAaFont *const grpFonts[] = {&FONT_UI_MD,
                                                        &FONT_UI_SM};
            const HudAaFont &gnf =
                hudPickFitFont(item.groupName, bw - 20, grpFonts, 2);
            hudDrawAaText(canvas, gnf, item.groupName, bx + 10, by + 8,
                          hudCol(COLOR_WHITE, ng), tBg, 0);
            char lenMeta[28];
            if (fabsf(item.maxLenKm - item.minLenKm) >= 0.02f) {
              snprintf(lenMeta, sizeof(lenMeta), "%.2f-%.2fKM",
                       (double)item.minLenKm, (double)item.maxLenKm);
            } else {
              snprintf(lenMeta, sizeof(lenMeta), "%.2fKM",
                       (double)item.maxLenKm);
            }
            hudDrawAaText(canvas, FONT_UI_SM, lenMeta, bx + 10, by + 35,
                          hudCol(isAct ? COLOR_EMERALD : COLOR_GRAY, ng), tBg,
                          0);
            char cntTag[24];
            snprintf(cntTag, sizeof(cntTag), "%u %s >",
                     (unsigned)item.layoutCount, isEs ? "TRAZ." : "LAYOUTS");
            hudDrawAaText(canvas, FONT_UI_SM, cntTag, bx + bw - 10, by + 35,
                          hudCol(COLOR_AMBER, ng), tBg, 2);
          } else {
            const TrackListEntry &e = tm.trackEntry((uint8_t)item.trackIdx);
            bool isAct = (strcmp(e.id, st.activeTrackId) == 0);
            uint16_t tBg = hudCol(isAct ? COLOR_EMERALD_BG
                                        : (isFoc ? COLOR_CYAN_BG : COLOR_PANEL),
                                  ng);
            uint16_t tBrd = hudCol(
                isAct ? COLOR_EMERALD : (isFoc ? COLOR_CYAN : COLOR_BORDER), ng);
            canvas.fillRoundRect(bx, by, bw, bh, 7, tBg);
            canvas.drawRoundRect(bx, by, bw, bh, 7, tBrd);
            if (isAct || isFoc) {
              canvas.drawRoundRect(bx + 1, by + 1, bw - 2, bh - 2, 6, tBrd);
            }
            char shortName[28];
            hudFormatShortTrackName(e.name, e.seriesMask, e.isCustom, shortName,
                                    sizeof(shortName));
            static const HudAaFont *const trkNameFonts[] = {&FONT_UI_MD,
                                                            &FONT_UI_SM};
            const HudAaFont &tnf =
                hudPickFitFont(shortName, bw - 20, trkNameFonts, 2);
            hudDrawAaText(canvas, tnf, shortName, bx + 10, by + 8,
                          hudCol(COLOR_WHITE, ng), tBg, 0);

            char tagLine[24] = "";
            if (e.isCustom || (e.seriesMask & TRACK_CAT_CUSTOM))
              strncat(tagLine, e.isStage ? "STG " : "CUST ",
                      sizeof(tagLine) - strlen(tagLine) - 1);
            if (e.seriesMask & TRACK_CAT_SPAIN)
              strncat(tagLine, "ESP ", sizeof(tagLine) - strlen(tagLine) - 1);
            if (e.seriesMask & TRACK_CAT_FIA)
              strncat(tagLine, "FIA ", sizeof(tagLine) - strlen(tagLine) - 1);
            if (e.seriesMask & TRACK_CAT_IMSA)
              strncat(tagLine, "IMSA ", sizeof(tagLine) - strlen(tagLine) - 1);
            if (e.seriesMask & TRACK_CAT_WEC)
              strncat(tagLine, "WEC ", sizeof(tagLine) - strlen(tagLine) - 1);
            size_t tl = strlen(tagLine);
            if (tl > 0 && tagLine[tl - 1] == ' ')
              tagLine[tl - 1] = '\0';

            char trkMeta[28];
            snprintf(trkMeta, sizeof(trkMeta), "%.2fKM · S%u",
                     (double)e.lengthKm, (unsigned)e.sectorCount);
            hudDrawAaText(canvas, FONT_UI_SM, trkMeta, bx + 10, by + 35,
                          hudCol(isAct ? COLOR_EMERALD : COLOR_GRAY, ng), tBg,
                          0);
            if (tagLine[0]) {
              hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, tagLine, 126),
                            tagLine, bx + bw - 10, by + 35,
                            hudCol(e.isCustom ? COLOR_AMBER : COLOR_CYAN, ng),
                            tBg, 2);
            }
          }
        }
      }
    }

    // Pagination & Direction Strip (y=330..374)
    uint16_t navBg = hudCol(COLOR_PANEL, ng);
    canvas.fillRoundRect(12, 330, 118, 44, 7, navBg);
    canvas.drawRoundRect(
        12, 330, 118, 44, 7,
        hudCol(totalPages > 1 ? COLOR_CYAN : COLOR_BORDER, ng));
    hudDrawAaText(canvas, FONT_UI_MD, isEs ? "< ANT" : "< PREV", 71, 344,
                  hudCol(totalPages > 1 ? COLOR_CYAN : COLOR_GRAY, ng), navBg,
                  1);

    char pgTxt[40];
    snprintf(pgTxt, sizeof(pgTxt), "%s %d/%d (%u)", isEs ? "PAG" : "PG",
             curPage + 1, totalPages, (unsigned)nFlt);
    hudDrawAaText(canvas, FONT_UI_SM, pgTxt, 232, 334, hudCol(COLOR_WHITE, ng),
                  COLOR_BG, 1);
    char activeShortName[28] = "";
    const char *subName = nullptr;
    if (isRecceSub) {
      const TrackGateSpec actStg = tm.getActiveTrack();
      subName = (actStg.isStage && st.activeTrackName[0])
                    ? st.activeTrackName
                    : (st.activeRecceName[0]
                           ? st.activeRecceName
                           : (isEs ? "SIN TRAMO ACTIVO" : "NONE LOADED"));
    } else {
      const TrackGateSpec actSpec = tm.getActiveTrack();
      hudFormatShortTrackName(st.activeTrackName, actSpec.seriesMask,
                              actSpec.isCustom, activeShortName,
                              sizeof(activeShortName));
      subName = activeShortName;
    }
    hudDrawAaText(
        canvas, hudPickFitFont(FONT_UI_SM, subName, 188), subName, 232, 355,
        hudCol(isRecceSub ? COLOR_PURPLE : COLOR_EMERALD, ng), COLOR_BG, 1);

    // Direction Toggle Pill (x=334..464, y=330..374): FWD vs REV 180 deg
    const bool revOn = isRecceSub ? st.activeRecceReversed : st.trackReverseDir;
    uint16_t dirBg = hudCol(revOn ? COLOR_PURPLE_BG : COLOR_EMERALD_BG, ng);
    uint16_t dirBrd = hudCol(revOn ? COLOR_PURPLE : COLOR_EMERALD, ng);
    canvas.fillRoundRect(334, 330, 130, 44, 7, dirBg);
    canvas.drawRoundRect(334, 330, 130, 44, 7, dirBrd);
    const char *dirLbl =
        revOn ? (isEs ? "INV 180" : "REV 180") : (isEs ? "DIR NOR" : "DIR FWD");
    const HudAaFont &df = hudPickFitFont(FONT_UI_MD, dirLbl, 120);
    hudDrawAaText(canvas, df, dirLbl, 399, 330 + (44 - (int)df.capHeight) / 2,
                  dirBrd, dirBg, 1);

    canvas.fillRoundRect(470, 330, 118, 44, 7, navBg);
    canvas.drawRoundRect(
        470, 330, 118, 44, 7,
        hudCol(totalPages > 1 ? COLOR_CYAN : COLOR_BORDER, ng));
    hudDrawAaText(canvas, FONT_UI_MD, isEs ? "SIG >" : "NEXT >", 529, 344,
                  hudCol(totalPages > 1 ? COLOR_CYAN : COLOR_GRAY, ng), navBg,
                  1);

    // Footer buttons (y=382..438)
    if (isRecceSub) {
      uint16_t opBg = hudCol(COLOR_EMERALD_FILL, ng);
      canvas.fillRoundRect(12, 382, 186, 56, 8, opBg);
      canvas.drawRoundRect(12, 382, 186, 56, 8,
                           hudCol(COLOR_EMERALD_BRIGHT, ng));
      const char *opLbl = isEs ? "ABRIR RECCE" : "OPEN RECCE";
      const HudAaFont &opf = hudPickFitFont(FONT_UI_MD, opLbl, 174);
      hudDrawAaText(canvas, opf, opLbl, 105,
                    382 + (56 - (int)opf.capHeight) / 2, COLOR_WHITE, opBg, 1);

      const bool recceDelArmed =
          (s_delRecceConfirmUntilMs != 0 &&
           (int32_t)(millis() - s_delRecceConfirmUntilMs) < 0);
      uint16_t dlBg = hudCol(recceDelArmed ? COLOR_RED : COLOR_RED_BG, ng);
      uint16_t dlBrd = hudCol(recceDelArmed ? COLOR_WHITE : COLOR_RED, ng);
      uint16_t dlFg = recceDelArmed ? COLOR_WHITE : hudCol(COLOR_RED, ng);
      canvas.fillRoundRect(206, 382, 186, 56, 8, dlBg);
      canvas.drawRoundRect(206, 382, 186, 56, 8, dlBrd);
      const char *dlLbl = recceDelArmed ? (isEs ? "CONFIRMAR" : "CONFIRM DEL")
                                        : (isEs ? "BORRAR" : "DELETE");
      const HudAaFont &dlf = hudPickFitFont(FONT_UI_MD, dlLbl, 174);
      hudDrawAaText(canvas, dlf, dlLbl, 299,
                    382 + (56 - (int)dlf.capHeight) / 2, dlFg, dlBg, 1);

      uint16_t nwBg = hudCol(COLOR_PURPLE_BG, ng);
      canvas.fillRoundRect(400, 382, 188, 56, 8, nwBg);
      canvas.drawRoundRect(400, 382, 188, 56, 8, hudCol(COLOR_PURPLE, ng));
      const char *nwLbl = isEs ? "NUEVO RECCE" : "NEW RECCE";
      const HudAaFont &nwf = hudPickFitFont(FONT_UI_MD, nwLbl, 176);
      hudDrawAaText(canvas, nwf, nwLbl, 494,
                    382 + (56 - (int)nwf.capHeight) / 2,
                    hudCol(COLOR_PURPLE, ng), nwBg, 1);
    } else {
      uint16_t sfBg = hudCol(COLOR_EMERALD_FILL, ng);
      canvas.fillRoundRect(12, 382, 282, 56, 8, sfBg);
      canvas.drawRoundRect(12, 382, 282, 56, 8,
                           hudCol(COLOR_EMERALD_BRIGHT, ng));
      const char *sfLbl = isEs ? "GUARDAR AQUÍ" : "NAME & SAVE";
      const HudAaFont &sff = hudPickFitFont(FONT_UI_MD, sfLbl, 266);
      hudDrawAaText(canvas, sff, sfLbl, 153,
                    382 + (56 - (int)sff.capHeight) / 2, COLOR_WHITE, sfBg, 1);

      const TrackGateSpec actDelSpec = tm.getActiveTrack();
      const bool isCustActive =
          actDelSpec.isCustom ||
          ((actDelSpec.seriesMask & TRACK_CAT_CUSTOM) != 0) ||
          (strncmp(st.activeTrackId, "CUST", 4) == 0);
      const bool trkActArmed =
          (s_trackActionConfirmUntilMs != 0 &&
           (int32_t)(millis() - s_trackActionConfirmUntilMs) < 0);
      uint16_t rbBg = hudCol(
          trkActArmed ? COLOR_RED : (isCustActive ? COLOR_RED_BG : COLOR_PANEL),
          ng);
      uint16_t rbBrd = hudCol(trkActArmed ? COLOR_WHITE : COLOR_RED, ng);
      uint16_t rbFg = trkActArmed ? COLOR_WHITE : hudCol(COLOR_RED, ng);
      canvas.fillRoundRect(306, 382, 282, 56, 8, rbBg);
      canvas.drawRoundRect(306, 382, 282, 56, 8, rbBrd);
      const char *rbLbl =
          trkActArmed
              ? (isCustActive ? (isEs ? "CONFIRMAR BORRAR" : "CONFIRM DEL")
                              : (isEs ? "CONFIRMAR RESET" : "CONFIRM RESET"))
              : (isCustActive ? (isEs ? "BORRAR CUST" : "DEL CUSTOM")
                              : hudTr(STR_RESET_BESTS, lang));
      const HudAaFont &rbf = hudPickFitFont(FONT_UI_MD, rbLbl, 266);
      hudDrawAaText(canvas, rbf, rbLbl, 447,
                    382 + (56 - (int)rbf.capHeight) / 2, rbFg, rbBg, 1);
    }
  } else {
    // PIT_TAB_SYNC: Saved Laps, Internal Flash stats, Log Rate & USB Drive
    // Export
    uint16_t pBg = hudCol(COLOR_PANEL, ng);
    canvas.fillRoundRect(12, 50, 576, 134, 8, pBg);
    canvas.drawRoundRect(12, 50, 576, 134, 8, hudCol(COLOR_BORDER, ng));

    char qLine[56];
    snprintf(qLine, sizeof(qLine),
             isEs ? "VUELTAS GUARDADAS: %u  ·  USB Y BLE LISTO"
                  : "SAVED LAPS: %u  ·  USB & BLE READY",
             (unsigned)st.pendingSyncLaps);
    hudDrawAaText(
        canvas, hudPickFitFont(FONT_UI_MD, qLine, 550), qLine, 24, 64,
        hudCol(st.pendingSyncLaps > 0 ? COLOR_CYAN : COLOR_EMERALD, ng), pBg,
        0);

    // Segmented Internal Flash indicator: Grey = OS/Audio/Tracks, Blue =
    // Lap/Telemetry/Recce Data
    const uint32_t lapKb = min(st.fsDataKb, st.fsUsedKb);
    const uint32_t osKb = (st.fsUsedKb > lapKb) ? (st.fsUsedKb - lapKb) : 0UL;
    auto fmtFlashKb = [](uint32_t kb, char *out, size_t n) {
      if (kb >= 1024UL) {
        snprintf(out, n, "%.1fM", (double)kb / 1024.0);
      } else {
        snprintf(out, n, "%luK", (unsigned long)kb);
      }
    };
    char osSz[12], lapSz[12], totSz[12], osLbl[24], lapLbl[28], totLbl[16];
    fmtFlashKb(osKb, osSz, sizeof(osSz));
    fmtFlashKb(lapKb, lapSz, sizeof(lapSz));
    fmtFlashKb(st.fsTotalKb, totSz, sizeof(totSz));
    snprintf(osLbl, sizeof(osLbl), "OS %s", osSz);
    snprintf(lapLbl, sizeof(lapLbl), isEs ? "VUELTAS %s" : "LAPS %s", lapSz);
    snprintf(totLbl, sizeof(totLbl), "/ %s", totSz);

    const uint16_t osCol = hudCol(COLOR_GRAY, ng);
    const uint16_t lapCol = hudCol(COLOR_BLUE, ng);
    canvas.fillRoundRect(24, 99, 8, 8, 2, osCol);
    hudDrawAaText(canvas, FONT_UI_SM, osLbl, 36, 96, osCol, pBg, 0);
    const int lapLegendX = 128;
    canvas.fillRoundRect(lapLegendX, 99, 8, 8, 2, lapCol);
    hudDrawAaText(canvas, FONT_UI_SM, lapLbl, lapLegendX + 12, 96, lapCol, pBg,
                  0);
    hudDrawAaText(canvas, FONT_UI_SM, totLbl, 404, 96, hudCol(COLOR_MUTED, ng),
                  pBg, 2);

    canvas.fillRoundRect(24, 120, 380, 12, 4, COLOR_BG);
    canvas.drawRoundRect(24, 120, 380, 12, 4, hudCol(COLOR_BORDER, ng));
    constexpr int barX = 25;
    constexpr int barY = 121;
    constexpr int barW = 378;
    constexpr int barH = 10;
    int osW = (st.fsTotalKb > 0)
                  ? (int)roundf(constrain((float)osKb / (float)st.fsTotalKb,
                                          0.0f, 1.0f) *
                                (float)barW)
                  : 0;
    int lapW = (st.fsTotalKb > 0)
                   ? (int)roundf(constrain((float)lapKb / (float)st.fsTotalKb,
                                           0.0f, 1.0f) *
                                 (float)barW)
                   : 0;
    if (osKb > 0 && osW < 4)
      osW = 4;
    if (lapKb > 0 && lapW < 6)
      lapW = 6;
    if (osW + lapW > barW) {
      if (lapKb > 0) {
        lapW = max(4, min(lapW, barW - 4));
        osW = max(0, barW - lapW);
      } else {
        osW = barW;
        lapW = 0;
      }
    }
    if (osW > 0) {
      canvas.fillRoundRect(barX, barY, osW, barH, 3, osCol);
      if (lapW > 0 && osW > 3) {
        canvas.fillRect(barX + osW - 3, barY, 3, barH, osCol);
      }
    }
    if (lapW > 0) {
      const int sep = (osW > 0 && osW + lapW < barW) ? 1 : 0;
      const int lx = barX + osW + sep;
      const int lw = max(2, min(lapW, (barX + barW) - lx));
      canvas.fillRoundRect(lx, barY, lw, barH, 3, lapCol);
      if (osW > 0 && lw > 3) {
        canvas.fillRect(lx, barY, 3, barH, lapCol);
      }
    }

    // EMPTY DATA button next to storage indicator (2-tap confirm, x=416..576,
    // y=84..136)
    const bool emptyArmed =
        (s_emptyDataConfirmUntilMs != 0 &&
         (int32_t)(millis() - s_emptyDataConfirmUntilMs) < 0);
    uint16_t emBg = hudCol(emptyArmed ? COLOR_RED : COLOR_RED_BG, ng);
    uint16_t emBrd = hudCol(emptyArmed ? COLOR_WHITE : COLOR_RED, ng);
    uint16_t emFg = emptyArmed ? COLOR_WHITE : hudCol(COLOR_RED, ng);
    canvas.fillRoundRect(416, 84, 160, 52, 7, emBg);
    canvas.drawRoundRect(416, 84, 160, 52, 7, emBrd);
    drawMenuIcon(canvas, MICON_TRASH, 434, 110, 8, emFg, emBg);
    const char *emLbl = emptyArmed ? (isEs ? "¿CONFIRMAR?" : "CONFIRM?")
                                   : (isEs ? "VACIAR DATOS" : "EMPTY DATA");
    const HudAaFont &emf = hudPickFitFont(FONT_UI_MD, emLbl, 120);
    hudDrawAaText(canvas, emf, emLbl, 506, 84 + (52 - (int)emf.capHeight) / 2,
                  emFg, emBg, 1);

    const char *stMsg =
        st.storageFullWarn
            ? (isEs ? "MEMORIA LLENA · NO GRABA · DESCARGA POR USB"
                    : "FLASH FULL · NOT RECORDING · DOWNLOAD VIA USB")
            : (isEs ? "CONECTA USB-C O APP MÓVIL PARA EXPORTAR DATOS"
                    : "CONNECT USB-C OR PHONE APP TO EXPORT DATA");
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, stMsg, 550), stMsg, 24,
                  148, hudCol(st.storageFullWarn ? COLOR_RED : COLOR_WHITE, ng),
                  pBg, 0);

    // Middle full-width control card (y=198..280): LOG RATE (TIMING 25Hz)
    const uint8_t rm = min((uint8_t)3, st.logRateMode);
    const char *rmVal =
        (rm == 0)
            ? "10Hz BIN"
            : ((rm == 1) ? "25Hz BIN"
                         : ((rm == 2) ? "5Hz BIN"
                                      : (isEs ? "SOLO VUELTAS" : "LAPS ONLY")));
    uint16_t lrBg = hudCol(rm == 3 ? COLOR_AMBER_BG : COLOR_EMERALD_BG, ng);
    uint16_t lrBrd = hudCol(rm == 3 ? COLOR_AMBER : COLOR_EMERALD_BRIGHT, ng);
    canvas.fillRoundRect(12, 198, 576, 82, 8, lrBg);
    canvas.drawRoundRect(12, 198, 576, 82, 8, lrBrd);
    drawMenuIcon(canvas, MICON_FLASH, 300, 212, 9, lrBrd, lrBg);
    hudDrawAaText(canvas, FONT_UI_SUB,
                  isEs ? "FRECUENCIA DE GRABACIÓN (CRONO/DELTA SIEMPRE 25Hz)"
                       : "TELEMETRY LOG RATE (TIMING & DELTA ALWAYS 25Hz)",
                  300, 227, hudCol(COLOR_GRAY, ng), lrBg, 1);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_LG, rmVal, 540), rmVal, 300,
                  247, lrBrd, lrBg, 1);

    // Bottom full-width hero button: USB DRIVE EXPORT (RECCE_HUD) (y=298..432)
    uint16_t usbBg = hudCol(COLOR_CYAN_BG, ng);
    uint16_t usbCol = hudCol(COLOR_CYAN, ng);
    canvas.fillRoundRect(12, 298, 576, 134, 10, usbBg);
    canvas.drawRoundRect(12, 298, 576, 134, 10, usbCol);
    drawMenuIcon(canvas, MICON_USB, 300, 327, 22, usbCol, usbBg);
    const char *usbLbl = isEs ? "EXPORTAR UNIDAD USB" : "USB DRIVE EXPORT";
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_LG, usbLbl, 540), usbLbl, 300,
                  358, COLOR_WHITE, usbBg, 1);
    char subUsb[64];
    snprintf(subUsb, sizeof(subUsb), "RECCE_HUD (%u %s · %lu KB)",
             (unsigned)HudUsbDrive::instance().exportedFileCount(),
             isEs ? "archivos" : "files",
             (unsigned long)(HudUsbDrive::instance().exportedBytes() / 1024UL));
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, subUsb, 540), subUsb, 300,
                  396, usbCol, usbBg, 1);
  }
}

// ============================================================================
// BUILT-IN 1-PAGE QUICK LEGEND MODAL (CLEAN SLATE PALETTE + CLIPPED CARDS)
// ============================================================================
void renderQuickLegendOverlay(const HUDState &hs) {
  const bool ng = hs.nightStageOn;
  const bool isEs = (hs.uiLang == LANG_ES);
  canvas.fillScreen(hudCol(PAL_BG, ng));

  const uint16_t surf = hudCol(PAL_SURFACE, ng);
  const uint16_t brd = hudCol(PAL_BORDER, ng);
  const uint16_t wht = hudCol(PAL_PRIMARY, ng);
  const uint16_t mut = hudCol(PAL_MUTED, ng);

  // Header
  canvas.fillRect(0, 0, SCREEN_WIDTH, 46, surf);
  canvas.drawFastHLine(0, 46, SCREEN_WIDTH, brd);
  const char *hdr = isEs ? "GUÍA RÁPIDA DEL HUD" : "HUD QUICK LEGEND";
  const HudAaFont &hf = hudPickFitFont(FONT_UI_LG, hdr, 460);
  hudDrawAaText(canvas, hf, hdr, 16, (46 - (int)hf.capHeight) / 2, wht, surf,
                0);
  const uint16_t clBg = hudCol(PAL_RED, ng);
  canvas.fillRoundRect(494, 7, 94, 32, 6, clBg);
  const char *clTxt = isEs ? "CERRAR" : "CLOSE";
  const HudAaFont &cf = hudPickFitFont(FONT_UI_MD, clTxt, 84);
  hudDrawAaText(canvas, cf, clTxt, 541, 7 + (32 - (int)cf.capHeight) / 2, wht,
                clBg, 1);

  // Left Card: Color Key (x=12..294, y=58..374)
  canvas.fillRoundRect(12, 58, 282, 316, 10, surf);
  canvas.drawRoundRect(12, 58, 282, 316, 10, brd);
  canvas.setClipRect(16, 62, 274, 308);
  hudDrawAaText(canvas, FONT_UI_MD, isEs ? "CLAVE DE COLORES" : "COLOR KEY", 26,
                70, mut, surf, 0);

  struct LegRow {
    uint16_t col;
    const char *title;
    const char *desc;
  };
  const LegRow rows[4] = {
      {PAL_PURPLE, isEs ? "MORADO" : "PURPLE",
       isEs ? "Mejor absoluto del coche" : "Overall / Car Fastest"},
      {PAL_GREEN, isEs ? "VERDE" : "GREEN",
       isEs ? "Más rápido / Tu mejor (PB)" : "Faster / Your Personal Best"},
      {PAL_RED, isEs ? "ROJO" : "RED",
       isEs ? "Más lento / Sin GPS" : "Slower / No GPS Lock"},
      {PAL_AMBER, isEs ? "ÁMBAR" : "AMBER",
       isEs ? "Outlap / Buscando GPS" : "Outlap / Acquiring GPS"},
  };
  for (int i = 0; i < 4; i++) {
    const int ry = 104 + i * 65;
    const uint16_t rc = hudCol(rows[i].col, ng);
    canvas.fillRoundRect(26, ry, 16, 48, 4, rc);
    hudDrawAaText(canvas, FONT_UI_MD, rows[i].title, 54, ry + 2, rc, surf, 0);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, rows[i].desc, 228),
                  rows[i].desc, 54, ry + 28, wht, surf, 0);
  }
  canvas.clearClipRect();

  // Right Card: Controls & Safety (x=306..588, y=58..374)
  canvas.fillRoundRect(306, 58, 282, 316, 10, surf);
  canvas.drawRoundRect(306, 58, 282, 316, 10, brd);
  canvas.setClipRect(310, 62, 274, 308);
  hudDrawAaText(canvas, FONT_UI_MD, isEs ? "CONTROLES" : "CONTROLS", 320, 70,
                mut, surf, 0);

  struct CtrlRow {
    const char *act;
    const char *res;
  };
  const CtrlRow ctrls[4] = {
      {isEs ? "TOQUE / DESLIZAR I-D" : "TAP / SWIPE L-R",
       isEs ? "Cambiar Delta <-> Crono" : "Switch Delta <-> Crono"},
      {isEs ? "TOCAR PILOTO (VERDE)" : "TAP DRIVER PILL",
       isEs ? "Cambiar piloto en boxes" : "Switch Driver in Pits"},
      {isEs ? "DESLIZAR ABAJO" : "PULL DOWN TOP",
       isEs ? "Abrir Menú (detenido)" : "Open Menu (stopped)"},
      {isEs ? "SEGURIDAD >10 KM/H" : "SPEED LOCK >10 KM/H",
       isEs ? "Menús bloqueados en pista" : "Menus locked while driving"},
  };
  for (int i = 0; i < 4; i++) {
    const int ry = 104 + i * 65;
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, ctrls[i].act, 254),
                  ctrls[i].act, 320, ry + 2, hudCol(COLOR_CYAN, ng), surf, 0);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, ctrls[i].res, 254),
                  ctrls[i].res, 320, ry + 28, wht, surf, 0);
  }
  canvas.clearClipRect();

  // Bottom Dismiss Button
  const uint16_t okBg = hudCol(PAL_GREEN, ng);
  canvas.fillRoundRect(12, 388, 576, 50, 8, okBg);
  const char *okTxt =
      isEs ? "ENTENDIDO · VOLVER AL HUD" : "GOT IT · BACK TO HUD";
  const HudAaFont &okf = hudPickFitFont(FONT_UI_LG, okTxt, 540);
  hudDrawAaText(canvas, okf, okTxt, SCREEN_WIDTH / 2,
                388 + (50 - (int)okf.capHeight) / 2, PAL_BG, okBg, 1);
}

// ============================================================================
// "PASS THE HUD" STINT CARD & HANDOVER OVERLAY (ZERO OVERLAPS)
// ============================================================================
void renderPitStintRecapOverlay(const HUDState &hs) {
  const bool ng = hs.nightStageOn;
  const bool isEs = (hs.uiLang == LANG_ES);
  const uint16_t surf = hudCol(PAL_SURFACE, ng);
  const uint16_t brd = hudCol(PAL_BORDER, ng);
  const uint16_t wht = hudCol(PAL_PRIMARY, ng);
  const uint16_t mut = hudCol(PAL_MUTED, ng);
  const uint16_t cardBg = hudCol(PAL_BG, ng);

  const uint8_t dIdx = s_pitRecapDrvIdx % MAX_DRIVER_PROFILES;
  const bool isCarBest = (s_pitRecapBestSec > 0.0f &&
                          (s_pitRecapOverallSec <= 0.0f ||
                           s_pitRecapBestSec <= s_pitRecapOverallSec + 0.005f));
  const uint16_t accent = hudCol(isCarBest ? PAL_PURPLE : PAL_GREEN, ng);

  // Compute current rank after this stint for the Rank Movement badge
  float allBests[MAX_DRIVER_PROFILES];
  for (uint8_t i = 0; i < MAX_DRIVER_PROFILES; i++) {
    allBests[i] = hs.drivers[i].bestLapSec;
  }
  const hud_pure::ProjectedRankResult rk =
      hud_pure::computeProjectedRank(allBests, MAX_DRIVER_PROFILES, dIdx, 0.0f);
  const uint8_t endPos = rk.currentPos;

  // Modal Container (x=22..578, y=24..426, w=556, h=402)
  canvas.fillRoundRect(22, 24, 556, 402, 14, surf);
  canvas.drawRoundRect(22, 24, 556, 402, 14, accent);
  canvas.drawRoundRect(23, 25, 554, 400, 13, accent);

  // Header Row (y=38..84): Signature Driver Pill + Title + Rank Move Pill
  const uint16_t dBg = hudCol(hud_pure::driverSignatureColor565(dIdx), ng);
  const uint16_t dFg = hud_pure::driverSignatureText565(dIdx);
  canvas.fillRoundRect(38, 38, 86, 44, 8, dBg);
  const HudAaFont &df = hudPickFitFont(FONT_UI_XL, s_pitRecapDrvTag, 76);
  hudDrawAaText(canvas, df, s_pitRecapDrvTag, 81,
                38 + (44 - (int)df.capHeight) / 2, dFg, dBg, 1);

  const char *rTitle = isEs ? "PASA EL HUD" : "PASS THE HUD";
  const HudAaFont &rtf = hudPickFitFont(FONT_UI_LG, rTitle, 250);
  hudDrawAaText(canvas, rtf, rTitle, 136, 40, wht, surf, 0);
  const char *rTrk = hs.activeTrackName[0] ? hs.activeTrackName : "TRACK";
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, rTrk, 250), rTrk, 136, 67,
                mut, surf, 0);

  // Rank Movement Pill (top-right x=414..562, y=40..80)
  char rankPill[20];
  uint16_t rpBg = hudCol(COLOR_DARK_GRAY, ng);
  uint16_t rpFg = wht;
  if (isCarBest || endPos == 1) {
    snprintf(rankPill, sizeof(rankPill),
             (s_pitRecapStartRank > 1) ? "P%u -> P1!" : "P1!",
             (unsigned)s_pitRecapStartRank);
    rpBg = hudCol(PAL_PURPLE, ng);
    rpFg = wht;
  } else if (endPos > 0 && s_pitRecapStartRank > endPos) {
    snprintf(rankPill, sizeof(rankPill), "P%u -> P%u ^",
             (unsigned)s_pitRecapStartRank, (unsigned)endPos);
    rpBg = hudCol(PAL_GREEN, ng);
    rpFg = PAL_BG;
  } else if (endPos > 0) {
    snprintf(rankPill, sizeof(rankPill), "P%u / %u", (unsigned)endPos,
             (unsigned)max<uint8_t>(endPos, rk.totalRanked));
    rpBg = cardBg;
    rpFg = hudCol(COLOR_CYAN, ng);
  } else {
    snprintf(rankPill, sizeof(rankPill), "%u %s", (unsigned)s_pitRecapLaps,
             isEs ? "VTAS" : "LAPS");
    rpBg = cardBg;
    rpFg = mut;
  }
  canvas.fillRoundRect(412, 40, 150, 40, 8, rpBg);
  if (rpBg == cardBg) {
    canvas.drawRoundRect(412, 40, 150, 40, 8, brd);
  }
  const HudAaFont &rpf = hudPickFitFont(FONT_UI_MD, rankPill, 138);
  hudDrawAaText(canvas, rpf, rankPill, 487, 40 + (40 - (int)rpf.capHeight) / 2,
                rpFg, rpBg, 1);
  canvas.drawFastHLine(38, 92, 524, brd);

  // Hero Best Lap Zone (y=98..206)
  char bestStr[20] = "--:--.--";
  if (s_pitRecapBestSec > 0.0f) {
    hud_pure::formatLapTimeMs(s_pitRecapBestSec, bestStr, sizeof(bestStr));
  }
  const char *hiBadge = s_pitRecapTookP1
                            ? (isEs ? "MEJOR VUELTA · ¡NUEVO P1!"
                                    : "STINT BEST · NEW P1!")
                            : (s_pitRecapNewPb
                                   ? (isEs ? "MEJOR VUELTA · ¡NUEVO PB!"
                                           : "STINT BEST · NEW PB!")
                                   : (isEs ? "MEJOR VUELTA TANDA"
                                           : "STINT BEST LAP"));
  hudDrawAaText(canvas, FONT_UI_SM, hiBadge, SCREEN_WIDTH / 2, 100,
                (s_pitRecapTookP1 || s_pitRecapNewPb) ? accent : mut, surf, 1);
  static const HudAaFont *const recapHeroFonts[] = {&FONT_NUM_XL, &FONT_NUM_LG,
                                                    &FONT_NUM_MD, &FONT_UI_XL};
  const HudAaFont &bf = pickTabularNumFont(bestStr, 512, 78, recapHeroFonts, 4);
  const int bY = 122 + (82 - (int)bf.capHeight) / 2;
  drawTabularNumText(canvas, bf, bestStr, SCREEN_WIDTH / 2, bY, accent, surf,
                     38, 120, 524, 86);

  // 3 Compact Stat Cards (y=210..286, h=76): LAPS | GAP TO P1 | HIGHLIGHT
  canvas.fillRoundRect(38, 210, 146, 76, 8, cardBg);
  canvas.drawRoundRect(38, 210, 146, 76, 8, brd);
  canvas.fillRoundRect(194, 210, 182, 76, 8, cardBg);
  canvas.drawRoundRect(194, 210, 182, 76, 8, brd);
  canvas.fillRoundRect(386, 210, 176, 76, 8, cardBg);
  canvas.drawRoundRect(386, 210, 176, 76, 8, brd);

  char lapsBuf[16];
  snprintf(lapsBuf, sizeof(lapsBuf), "%u", (unsigned)s_pitRecapLaps);
  hudDrawAaText(canvas, FONT_UI_SUB, isEs ? "VUELTAS" : "LAPS", 111, 217, mut,
                cardBg, 1);
  const HudAaFont &lf = hudPickFitFont(FONT_UI_XL, lapsBuf, 130);
  hudDrawAaText(canvas, lf, lapsBuf, 111, 238 + (42 - (int)lf.capHeight) / 2,
                wht, cardBg, 1);

  char gapBuf[24];
  uint16_t gapCol = accent;
  if (isCarBest) {
    snprintf(gapBuf, sizeof(gapBuf), isEs ? "¡LÍDER P1!" : "P1 LEADER");
    gapCol = hudCol(PAL_PURPLE, ng);
  } else {
    const float gap = max(0.0f, s_pitRecapBestSec - s_pitRecapOverallSec);
    snprintf(gapBuf, sizeof(gapBuf), "+%.2fs", (double)gap);
    gapCol = hudCol(PAL_AMBER, ng);
  }
  hudDrawAaText(canvas, FONT_UI_SUB, isEs ? "VS P1" : "GAP TO P1", 285, 217,
                mut, cardBg, 1);
  const HudAaFont &gf = hudPickFitFont(FONT_UI_XL, gapBuf, 168);
  hudDrawAaText(canvas, gf, gapBuf, 285, 238 + (42 - (int)gf.capHeight) / 2,
                gapCol, cardBg, 1);

  char topSpdBuf[24];
  snprintf(topSpdBuf, sizeof(topSpdBuf), "%.0f %s",
           (double)fmtSpeed(s_pitRecapTopSpeedKph, hs.unitsImperial),
           speedUnitStr(hs.unitsImperial));
  hudDrawAaText(canvas, FONT_UI_SUB,
                isEs ? "VEL. MÁX" : "TOP SPEED", 474, 217, mut, cardBg, 1);
  const HudAaFont &sf = hudPickFitFont(FONT_UI_LG, topSpdBuf, 162);
  hudDrawAaText(canvas, sf, topSpdBuf, 474, 238 + (42 - (int)sf.capHeight) / 2,
                hudCol(COLOR_CYAN, ng), cardBg, 1);

  // Theoretical Best + Peak G Bar (y=294..332, x=38..562)
  const DriverProfile &recDrv = hs.drivers[dIdx];
  const float bestForTheo =
      (recDrv.bestLapSec > 0.0f) ? recDrv.bestLapSec : s_pitRecapBestSec;
  const hud_pure::TheoreticalBestResult theo =
      hud_pure::computeTheoreticalBestLap(recDrv.bestSec, 3, bestForTheo);
  char theoBuf[56];
  if (theo.valid) {
    char theoTime[16] = "";
    hud_pure::formatLapTimeCs(theo.theoreticalBestSec, theoTime,
                              sizeof(theoTime));
    snprintf(theoBuf, sizeof(theoBuf), "THEO %s (-%.2fs) · %.2fG", theoTime,
             (double)theo.potentialGainSec, (double)s_pitRecapPeakG);
  } else {
    snprintf(theoBuf, sizeof(theoBuf), "%s %.2fG · %s",
             isEs ? "PICO" : "PEAK", (double)s_pitRecapPeakG,
             isEs ? "AUTO-CIERRA AL MOVERSE" : "AUTO-CLOSES ON ROLLOUT");
  }
  canvas.fillRoundRect(38, 294, 524, 38, 7, cardBg);
  canvas.drawRoundRect(38, 294, 524, 38, 7,
                       theo.valid ? hudCol(COLOR_CYAN, ng) : brd);
  const HudAaFont &tf = hudPickFitFont(FONT_UI_MD, theoBuf, 504);
  hudDrawAaText(canvas, tf, theoBuf, SCREEN_WIDTH / 2,
                294 + (38 - (int)tf.capHeight) / 2,
                theo.valid ? hudCol(COLOR_CYAN, ng) : mut, cardBg, 1);

  // 3 Big Action Buttons (y=344..410, h=66):
  // Left: NEXT FRIEND > (x=38..244) | Mid: WRONG DRIVER? (x=254..440) | Right:
  // CLOSE (x=450..562)
  const uint16_t nxtBg = hudCol(COLOR_EMERALD_FILL, ng);
  canvas.fillRoundRect(38, 344, 206, 66, 8, nxtBg);
  canvas.drawRoundRect(38, 344, 206, 66, 8, hudCol(COLOR_EMERALD_BRIGHT, ng));
  const char *nxtLbl = isEs ? "SIG. AMIGO >" : "NEXT FRIEND >";
  const HudAaFont &nxf = hudPickFitFont(FONT_UI_MD, nxtLbl, 192);
  hudDrawAaText(canvas, nxf, nxtLbl, 141, 344 + (66 - (int)nxf.capHeight) / 2,
                COLOR_WHITE, nxtBg, 1);

  const uint16_t wrgBg = hudCol(COLOR_AMBER_BG, ng);
  const uint16_t wrgBrd = hudCol(PAL_AMBER, ng);
  canvas.fillRoundRect(254, 344, 186, 66, 8, wrgBg);
  canvas.drawRoundRect(254, 344, 186, 66, 8, wrgBrd);
  const char *wrgLbl = isEs ? "¿OTRO PILOTO?" : "WRONG DRIVER?";
  const HudAaFont &wrf = hudPickFitFont(FONT_UI_MD, wrgLbl, 174);
  hudDrawAaText(canvas, wrf, wrgLbl, 347, 344 + (66 - (int)wrf.capHeight) / 2,
                wrgBrd, wrgBg, 1);

  canvas.fillRoundRect(450, 344, 112, 66, 8, cardBg);
  canvas.drawRoundRect(450, 344, 112, 66, 8, brd);
  const char *clLbl = isEs ? "CERRAR" : "CLOSE";
  const HudAaFont &clf = hudPickFitFont(FONT_UI_MD, clLbl, 100);
  hudDrawAaText(canvas, clf, clLbl, 506, 344 + (66 - (int)clf.capHeight) / 2,
                wht, cardBg, 1);
}

// ============================================================================
// REASSIGN LAP / STINT TO ANOTHER FRIEND PICKER MODAL
// ============================================================================
void renderReassignDriverOverlay(const HUDState &hs) {
  const bool ng = hs.nightStageOn;
  const bool isEs = (hs.uiLang == LANG_ES);
  const uint16_t bg = hudCol(PAL_BG, ng);
  const uint16_t surf = hudCol(PAL_SURFACE, ng);
  const uint16_t brd = hudCol(PAL_BORDER, ng);
  const uint16_t wht = hudCol(PAL_PRIMARY, ng);
  const uint16_t mut = hudCol(PAL_MUTED, ng);
  const uint16_t amb = hudCol(PAL_AMBER, ng);

  canvas.fillScreen(bg);

  // Header (y=0..48)
  canvas.fillRect(0, 0, SCREEN_WIDTH, 48, surf);
  canvas.drawFastHLine(0, 48, SCREEN_WIDTH, brd);
  char hdr[52];
  const DriverProfile &fromDrv =
      hs.drivers[s_reassignFromDrvIdx % MAX_DRIVER_PROFILES];
  if (s_reassignLapHistIdx >= 0) {
    uint16_t lNum = 0;
    portENTER_CRITICAL(&s_stintLapMux);
    if (s_stintLapHist && s_reassignLapHistIdx < (int16_t)s_stintLapCount) {
      lNum = s_stintLapHist[s_reassignLapHistIdx].lapNum;
    }
    portEXIT_CRITICAL(&s_stintLapMux);
    snprintf(hdr, sizeof(hdr),
             isEs ? "MOVER VTA L%02u ([%s]) A:" : "REASSIGN L%02u ([%s]) TO:",
             (unsigned)lNum, fromDrv.tag[0] ? fromDrv.tag : "DRV");
  } else {
    snprintf(hdr, sizeof(hdr),
             isEs ? "MOVER TANDA DE [%s] A:" : "REASSIGN [%s] STINT TO:",
             fromDrv.tag[0] ? fromDrv.tag : "DRV");
  }
  const HudAaFont &hf = hudPickFitFont(FONT_UI_LG, hdr, 466);
  hudDrawAaText(canvas, hf, hdr, 14, (48 - (int)hf.capHeight) / 2, amb, surf,
                0);

  const uint16_t clBg = hudCol(COLOR_RED_BG, ng);
  canvas.fillRoundRect(488, 8, 100, 32, 6, clBg);
  canvas.drawRoundRect(488, 8, 100, 32, 6, hudCol(PAL_RED, ng));
  const char *clTxt = isEs ? "CANCELAR" : "CANCEL";
  const HudAaFont &cf = hudPickFitFont(FONT_UI_SM, clTxt, 90);
  hudDrawAaText(canvas, cf, clTxt, 538, 8 + (32 - (int)cf.capHeight) / 2, wht,
                clBg, 1);

  // Build up to 8 candidate friends (prefer created drivers; show first 8 slots)
  uint8_t cand[8] = {};
  uint8_t candCnt = 0;
  uint8_t created[MAX_DRIVER_PROFILES] = {};
  const uint8_t createdCnt = hudBuildFriendsCreatedDrivers(hs, created);
  for (uint8_t i = 0; i < createdCnt && candCnt < 8; i++) {
    cand[candCnt++] = created[i];
  }
  for (uint8_t i = 0; i < MAX_DRIVER_PROFILES && candCnt < 8; i++) {
    bool dup = false;
    for (uint8_t j = 0; j < candCnt; j++) {
      if (cand[j] == i) {
        dup = true;
        break;
      }
    }
    if (!dup)
      cand[candCnt++] = i;
  }

  // 2x4 Grid of Drivers (y=60..372, each tile 284x70)
  for (uint8_t slot = 0; slot < candCnt; slot++) {
    const uint8_t dIdx = cand[slot];
    const DriverProfile &d = hs.drivers[dIdx];
    const int col = slot % 2;
    const int row = slot / 2;
    const int bx = 12 + col * 292;
    const int by = 60 + row * 78;
    const bool isSame = (dIdx == (s_reassignFromDrvIdx % MAX_DRIVER_PROFILES));
    const uint16_t sigCol = hudCol(hud_pure::driverSignatureColor565(dIdx), ng);
    const uint16_t sigTxt = hud_pure::driverSignatureText565(dIdx);
    const uint16_t tileBg = isSame ? bg : surf;
    canvas.fillRoundRect(bx, by, 284, 70, 8, tileBg);
    canvas.drawRoundRect(bx, by, 284, 70, 8, isSame ? brd : sigCol);

    canvas.fillRoundRect(bx + 10, by + 15, 62, 40, 6, sigCol);
    const HudAaFont &tf = hudPickFitFont(FONT_UI_LG, d.tag, 54);
    hudDrawAaText(canvas, tf, d.tag, bx + 41,
                  by + 15 + (40 - (int)tf.capHeight) / 2, sigTxt, sigCol, 1);

    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_LG, d.name, 194), d.name,
                  bx + 82, by + 12, isSame ? mut : wht, tileBg, 0);
    char sub[32];
    if (isSame) {
      snprintf(sub, sizeof(sub), "%s",
               isEs ? "PILOTO ACTUAL" : "CURRENT OWNER");
    } else if (d.bestLapSec > 0.1f) {
      char bs[16];
      hud_pure::formatLapTimeMs(d.bestLapSec, bs, sizeof(bs));
      snprintf(sub, sizeof(sub), "PB %s · %u%s", bs, (unsigned)d.validLaps,
               isEs ? "V" : "L");
    } else {
      snprintf(sub, sizeof(sub), "%s",
               isEs ? "TOCA PARA MOVER AQUÍ" : "TAP TO MOVE HERE");
    }
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, sub, 194), sub, bx + 82,
                  by + 44, isSame ? mut : hudCol(COLOR_CYAN, ng), tileBg, 0);
  }

  const char *foot =
      isEs ? "ACTUALIZA TABLA, MEJORES VUELTAS Y ARCHIVO USB/SHEETS"
           : "UPDATES LEADERBOARD, PBs & USB/SHEETS LOG AUTOMATICALLY";
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, foot, 576), foot,
                SCREEN_WIDTH / 2, 400, mut, bg, 1);
}

void handleReassignDriverTapLocked(int16_t tx, int16_t ty) {
  if (ty <= 52 || ty >= 384) {
    s_reassignPickerOpen = false;
    AudioEngine::instance().enqueueTone(1400, 18, 0.18f, 1, 0, false);
    return;
  }
  uint8_t cand[8] = {};
  uint8_t candCnt = 0;
  uint8_t created[MAX_DRIVER_PROFILES] = {};
  const uint8_t createdCnt = hudBuildFriendsCreatedDrivers(S, created);
  for (uint8_t i = 0; i < createdCnt && candCnt < 8; i++) {
    cand[candCnt++] = created[i];
  }
  for (uint8_t i = 0; i < MAX_DRIVER_PROFILES && candCnt < 8; i++) {
    bool dup = false;
    for (uint8_t j = 0; j < candCnt; j++) {
      if (cand[j] == i) {
        dup = true;
        break;
      }
    }
    if (!dup)
      cand[candCnt++] = i;
  }
  const int col = (tx >= 300) ? 1 : 0;
  const int row = (ty - 60) / 78;
  const int slot = row * 2 + col;
  if (row >= 0 && row < 4 && slot >= 0 && slot < (int)candCnt) {
    const uint8_t targetIdx = cand[slot];
    if (targetIdx != (s_reassignFromDrvIdx % MAX_DRIVER_PROFILES)) {
      reassignLapsToDriverLocked(s_reassignFromDrvIdx, targetIdx,
                                 s_reassignLapHistIdx);
    }
    s_reassignPickerOpen = false;
  }
}
// ============================================================================
// INTERACTIVE CAR MOUNT POSITION PICKER (OFF-TRACK & LEVER-ARM OFFSET)
// ============================================================================
void renderCarMountPickerOverlay(const HUDState &hs) {
  const bool ng = hs.nightStageOn;
  const bool isEs = (hs.uiLang == LANG_ES);
  const uint16_t bg = hudCol(PAL_BG, ng);
  const uint16_t surf = hudCol(PAL_SURFACE, ng);
  const uint16_t brd = hudCol(PAL_BORDER, ng);
  const uint16_t wht = hudCol(PAL_PRIMARY, ng);
  const uint16_t mut = hudCol(PAL_MUTED, ng);
  const uint16_t grn = hudCol(PAL_GREEN, ng);
  const uint16_t cyn = hudCol(COLOR_CYAN, ng);
  const uint16_t amb = hudCol(PAL_AMBER, ng);

  float mntR = 0.0f, mntF = 0.0f;
  getCarMountOffsetsAtomic(mntR, mntF);
  const uint8_t curPreset = s_carMountPreset;
  const bool isCust = isCarMountCustom(curPreset, mntR, mntF);
  const bool hasOff = (fabsf(mntR) >= 0.01f || fabsf(mntF) >= 0.01f);

  canvas.fillScreen(bg);

  // Header Bar (y=0..46)
  canvas.fillRect(0, 0, SCREEN_WIDTH, 46, surf);
  canvas.drawFastHLine(0, 46, SCREEN_WIDTH, brd);
  const char *hdr = isEs ? "POSICIÓN EN EL COCHE" : "CAR MOUNT POSITION";
  const HudAaFont &hf = hudPickFitFont(FONT_UI_LG, hdr, 460);
  hudDrawAaText(canvas, hf, hdr, 16, (46 - (int)hf.capHeight) / 2, wht, surf,
                0);
  const uint16_t clBg = hudCol(PAL_RED, ng);
  canvas.fillRoundRect(494, 7, 94, 32, 6, clBg);
  const char *clTxt = isEs ? "CERRAR" : "CLOSE";
  const HudAaFont &cf = hudPickFitFont(FONT_UI_MD, clTxt, 84);
  hudDrawAaText(canvas, cf, clTxt, 541, 7 + (32 - (int)cf.capHeight) / 2, wht,
                clBg, 1);

  // Left Panel: Top-Down Car Cockpit Diagram (x=12..266, y=56..376)
  canvas.fillRoundRect(12, 56, 254, 320, 10, surf);
  canvas.drawRoundRect(12, 56, 254, 320, 10, brd);

  // FRONT arrow & L / R labels
  const char *frLbl = isEs ? "FRENTE" : "FRONT";
  hudDrawAaText(canvas, FONT_UI_SUB, frLbl, 139, 63, mut, surf, 1);
  canvas.fillTriangle(139, 77, 132, 85, 146, 85, mut);
  hudDrawAaText(canvas, FONT_UI_MD, isEs ? "I" : "L", 28, 208, mut, surf, 1);
  hudDrawAaText(canvas, FONT_UI_MD, isEs ? "D" : "R", 250, 208, mut, surf, 1);

  // Wheels (4 dark tires protruding slightly)
  const uint16_t tireCol = hudCol(COLOR_DARK_GRAY, ng);
  canvas.fillRoundRect(56, 114, 16, 44, 5, tireCol);
  canvas.fillRoundRect(206, 114, 16, 44, 5, tireCol);
  canvas.fillRoundRect(56, 282, 16, 44, 5, tireCol);
  canvas.fillRoundRect(206, 282, 16, 44, 5, tireCol);

  // Car Body Shell (x=66..212, y=92..354, w=146, h=262)
  canvas.fillRoundRect(66, 92, 146, 262, 26, bg);
  canvas.drawRoundRect(66, 92, 146, 262, 26, wht);
  canvas.drawRoundRect(67, 93, 144, 260, 25, brd);

  // Windshield & Rear Glass
  canvas.fillRoundRect(78, 138, 122, 34, 8, hudCol(COLOR_CYAN_BG, ng));
  canvas.drawRoundRect(78, 138, 122, 34, 8, brd);
  canvas.fillRoundRect(82, 294, 114, 30, 8, hudCol(COLOR_CYAN_BG, ng));
  canvas.drawRoundRect(82, 294, 114, 30, 8, brd);

  // Subtle car centerline crosshair at CG (139, 218)
  canvas.drawFastHLine(76, 218, 126, brd);
  canvas.drawFastVLine(139, 102, 242, brd);
  canvas.drawCircle(139, 218, 5, cyn);

  // Draw all 8 tappable mount presets inside car diagram
  for (uint8_t i = 0; i < CAR_MOUNT_PRESET_COUNT; i++) {
    const int px = kCarMountPresets[i].carX;
    const int py = kCarMountPresets[i].carY;
    const bool sel = (!isCust && i == curPreset);
    canvas.fillCircle(px, py, sel ? 10 : 6, sel ? grn : surf);
    canvas.drawCircle(px, py, sel ? 11 : 7, sel ? wht : mut);
  }

  // Live dot showing exact (mntR, mntF) position + vector line to Car Center CG
  const int liveX = constrain(139 + (int)lroundf(mntR * 86.0f), 74, 204);
  const int liveY = constrain(218 - (int)lroundf(mntF * 96.0f), 104, 342);
  if (hasOff) {
    canvas.drawLine(liveX, liveY, 139, 218, amb);
  }
  canvas.fillCircle(liveX, liveY, 9, grn);
  canvas.drawCircle(liveX, liveY, 11, wht);
  canvas.fillCircle(liveX, liveY, 3, bg);

  // Right Panel: Active Preset Card + X/Y Fine Steppers (x=276..588, y=56..376)
  canvas.fillRoundRect(276, 56, 312, 74, 10, surf);
  canvas.drawRoundRect(276, 56, 312, 74, 10, hasOff ? grn : brd);
  const char *pTitle =
      isCust ? (isEs ? "POSICIÓN PERSONALIZADA" : "CUSTOM MOUNT OFFSET")
             : (isEs ? kCarMountPresets[curPreset].nameEs
                     : kCarMountPresets[curPreset].nameEn);
  const HudAaFont &ptf = hudPickFitFont(FONT_UI_LG, pTitle, 292);
  hudDrawAaText(canvas, ptf, pTitle, 432, 68, hasOff ? grn : cyn, surf, 1);
  const char *pSub = isEs ? "Compensa fuera de pista, S/M e IMU"
                          : "Offsets off-track, S/F line & IMU";
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, pSub, 294), pSub, 432, 102,
                mut, surf, 1);

  // Helper to draw a stepper card
  auto drawAxisStepper = [&](int sy, const char *lbl, const char *valStr,
                             uint16_t valCol) {
    canvas.fillRoundRect(276, sy, 312, 80, 10, surf);
    canvas.drawRoundRect(276, sy, 312, 80, 10, brd);
    hudDrawAaText(canvas, FONT_UI_SUB, lbl, 432, sy + 8, mut, surf, 1);

    // [-] button (x=286..344, y=sy+26..sy+72)
    canvas.fillRoundRect(286, sy + 26, 58, 46, 7, bg);
    canvas.drawRoundRect(286, sy + 26, 58, 46, 7, cyn);
    hudDrawAaText(canvas, FONT_UI_XL, "-", 315,
                  sy + 26 + (46 - (int)FONT_UI_XL.capHeight) / 2 - 2, wht, bg,
                  1);

    // Center value
    const HudAaFont &vf = hudPickFitFont(FONT_UI_LG, valStr, 162);
    hudDrawAaText(canvas, vf, valStr, 432,
                  sy + 26 + (46 - (int)vf.capHeight) / 2, valCol, surf, 1);

    // [+] button (x=520..578, y=sy+26..sy+72)
    canvas.fillRoundRect(520, sy + 26, 58, 46, 7, bg);
    canvas.drawRoundRect(520, sy + 26, 58, 46, 7, cyn);
    hudDrawAaText(canvas, FONT_UI_XL, "+", 549,
                  sy + 26 + (46 - (int)FONT_UI_XL.capHeight) / 2, wht, bg, 1);
  };

  char xVal[28], yVal[28];
  if (fabsf(mntR) < 0.005f) {
    snprintf(xVal, sizeof(xVal), isEs ? "0.00m (CTR)" : "0.00m (CTR)");
  } else if (mntR < 0.0f) {
    snprintf(xVal, sizeof(xVal), "%+.2fm (%s)", (double)mntR,
             isEs ? "IZQ" : "LEFT");
  } else {
    snprintf(xVal, sizeof(xVal), "%+.2fm (%s)", (double)mntR,
             isEs ? "DER" : "RIGHT");
  }
  drawAxisStepper(140,
                  isEs ? "LATERAL X  (IZQ -  /  DER +)"
                       : "LATERAL X  (LEFT -  /  RIGHT +)",
                  xVal, fabsf(mntR) >= 0.01f ? grn : wht);

  if (fabsf(mntF) < 0.005f) {
    snprintf(yVal, sizeof(yVal), isEs ? "0.00m (CG)" : "0.00m (CG)");
  } else if (mntF > 0.0f) {
    snprintf(yVal, sizeof(yVal), "%+.2fm (%s)", (double)mntF,
             isEs ? "DEL" : "FRONT");
  } else {
    snprintf(yVal, sizeof(yVal), "%+.2fm (%s)", (double)mntF,
             isEs ? "TRAS" : "REAR");
  }
  drawAxisStepper(230,
                  isEs ? "LONGITUD. Y  (TRAS -  /  DEL +)"
                       : "FORE / AFT Y  (REAR -  /  FRONT +)",
                  yVal, fabsf(mntF) >= 0.01f ? cyn : wht);

  // Bottom-right quick utility row: Preset Cycle | Reset Zero (y=320..376)
  canvas.fillRoundRect(276, 320, 174, 56, 8, surf);
  canvas.drawRoundRect(276, 320, 174, 56, 8, cyn);
  const char *nxtLbl = isEs ? "SIG. POSICIÓN >" : "NEXT PRESET >";
  const HudAaFont &nf = hudPickFitFont(FONT_UI_MD, nxtLbl, 160);
  hudDrawAaText(canvas, nf, nxtLbl, 363, 320 + (56 - (int)nf.capHeight) / 2,
                cyn, surf, 1);

  canvas.fillRoundRect(458, 320, 130, 56, 8, surf);
  canvas.drawRoundRect(458, 320, 130, 56, 8, amb);
  const char *zLbl = isEs ? "CERO (CG)" : "ZERO (CG)";
  const HudAaFont &zf = hudPickFitFont(FONT_UI_MD, zLbl, 118);
  hudDrawAaText(canvas, zf, zLbl, 523, 320 + (56 - (int)zf.capHeight) / 2, amb,
                surf, 1);

  // Bottom Save & Apply Button (x=12..588, y=388..438)
  canvas.fillRoundRect(12, 388, 576, 50, 8, grn);
  const char *okTxt = isEs ? "GUARDAR Y APLICAR OFFSET" : "SAVE & APPLY OFFSET";
  const HudAaFont &okf = hudPickFitFont(FONT_UI_LG, okTxt, 540);
  hudDrawAaText(canvas, okf, okTxt, SCREEN_WIDTH / 2,
                388 + (50 - (int)okf.capHeight) / 2, PAL_BG, grn, 1);
}

void handleCarMountPickerTapLocked(int16_t tx, int16_t ty) {
  const bool isEs = (S.uiLang == LANG_ES);
  // Header CLOSE or Bottom SAVE & APPLY
  if ((ty <= 46 && tx >= 488) || ty >= 384) {
    s_mountPickerOpen = false;
    s_saveSettingsReq = true;
    AudioEngine::instance().enqueueTone(1650, 20, 0.22f, 1, 0, false);
    float mntR = 0.0f, mntF = 0.0f;
    getCarMountOffsetsAtomic(mntR, mntF);
    char msg[40];
    snprintf(msg, sizeof(msg),
             isEs ? "COCHE X:%+.2f Y:%+.2fm" : "MOUNT X:%+.2f Y:%+.2fm",
             (double)mntR, (double)mntF);
    showHudToast(msg, COLOR_EMERALD, 1000);
    return;
  }

  // Left Car Diagram: snap to nearest of the 8 mount presets
  if (tx <= 268 && ty >= 56 && ty <= 378) {
    uint8_t bestIdx = s_carMountPreset;
    int32_t bestD2 = 1000000;
    for (uint8_t i = 0; i < CAR_MOUNT_PRESET_COUNT; i++) {
      const int32_t dx = (int32_t)tx - (int32_t)kCarMountPresets[i].carX;
      const int32_t dy = (int32_t)ty - (int32_t)kCarMountPresets[i].carY;
      const int32_t d2 = dx * dx + dy * dy;
      if (d2 < bestD2) {
        bestD2 = d2;
        bestIdx = i;
      }
    }
    applyCarMountPresetLocked(bestIdx);
    AudioEngine::instance().enqueueTone(1620, 18, 0.20f, 1, 0, false);
    return;
  }

  // Right Lateral X Stepper (y=140..220)
  if (tx >= 276 && ty >= 140 && ty <= 222) {
    float mntR = 0.0f, mntF = 0.0f;
    getCarMountOffsetsAtomic(mntR, mntF);
    if (tx < 365) {
      mntR = roundf((mntR - 0.05f) * 20.0f) / 20.0f;
    } else if (tx > 500) {
      mntR = roundf((mntR + 0.05f) * 20.0f) / 20.0f;
    } else {
      mntR = 0.0f; // Tap center number to zero X
    }
    setCarMountOffsetsAtomic(mntR, mntF, s_carMountPreset);
    s_saveSettingsReq = true;
    AudioEngine::instance().enqueueTone(1520, 16, 0.18f, 1, 0, false);
    return;
  }

  // Right Longitudinal Y Stepper (y=230..312)
  if (tx >= 276 && ty >= 230 && ty <= 312) {
    float mntR = 0.0f, mntF = 0.0f;
    getCarMountOffsetsAtomic(mntR, mntF);
    if (tx < 365) {
      mntF = roundf((mntF - 0.05f) * 20.0f) / 20.0f;
    } else if (tx > 500) {
      mntF = roundf((mntF + 0.05f) * 20.0f) / 20.0f;
    } else {
      mntF = 0.0f; // Tap center number to zero Y
    }
    setCarMountOffsetsAtomic(mntR, mntF, s_carMountPreset);
    s_saveSettingsReq = true;
    AudioEngine::instance().enqueueTone(1520, 16, 0.18f, 1, 0, false);
    return;
  }

  // Right Quick Row (y=320..376): Next Preset | Zero (CG)
  if (tx >= 276 && ty >= 316 && ty <= 380) {
    if (tx < 454) {
      applyCarMountPresetLocked(
          (uint8_t)((s_carMountPreset + 1U) % CAR_MOUNT_PRESET_COUNT));
      AudioEngine::instance().enqueueTone(1580, 18, 0.20f, 1, 0, false);
    } else {
      applyCarMountPresetLocked(5); // CENTER / CG (0.00m, 0.00m)
      AudioEngine::instance().enqueueTone(1420, 18, 0.20f, 1, 0, false);
    }
    return;
  }
}
