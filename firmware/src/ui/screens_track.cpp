#include "../core/hud_runtime.h"


static inline uint32_t vpFnvMix(uint32_t h, uint32_t v) {
  h ^= v;
  return h * 16777619UL;
}

static inline uint32_t vpFnvStr(uint32_t h, const char *s, size_t maxLen = 96) {
  if (!s)
    return vpFnvMix(h, 0xFEU);
  for (size_t i = 0; i < maxLen && s[i] != '\0'; i++) {
    h = vpFnvMix(h, (uint32_t)(uint8_t)s[i]);
  }
  return vpFnvMix(h, 0xFFU);
}

bool hudUseView2TrackMap(const HUDState &hs, const StageDef &st) {
  if (st.type == TYPE_TRACK)
    return true;
  if (isHillClimbActive(hs, st))
    return true;
  if (st.type == TYPE_RALLY && RecceEngine::instance().getNoteCount() > 0)
    return false;
  return (hs.stageIdx == 0 && st.type == TYPE_RALLY &&
          (TrackSessionManager::instance().activeShapeCount() >= 2 ||
           hs.customGateValid[0]));
}
ViewPartialCache s_vpCache;
void hudInvalidateViewportCache() { s_vpCache.valid = false; }

static uint32_t calcStatusBadgesKey(const HUDState &st) {
  const uint32_t nowMs = millis();
  uint32_t h = 2166136261UL;
  h = vpFnvMix(
      h,
      (uint32_t)st.battPct | (st.vbusPresent ? 0x100U : 0U) |
          (st.battPresent ? 0x200U : 0U) | (st.isCharging ? 0x400U : 0U) |
          (st.thermalPaused ? 0x800U : 0U) | (st.nightStageOn ? 0x1000U : 0U) |
          (st.evMode ? 0x2000U : 0U) | ((uint32_t)st.evTelemetrySource << 14) |
          ((uint32_t)st.chgStatus << 18) | (st.gpsFixOk ? 0x100000U : 0U) |
          (st.demoSimOn ? 0x200000U : 0U) | (st.ubloxOnline ? 0x400000U : 0U) |
          (st.drActive ? 0x800000U : 0U));
  h = vpFnvMix(h, ((uint32_t)st.satsUsed & 0xFFU) |
                      (((uint32_t)st.satsTracked & 0xFFU) << 8) |
                      (((uint32_t)st.sats & 0xFFU) << 16));
  if (!st.gpsFixOk && !st.demoSimOn && !st.ubloxOnline &&
      st.gnssBootProbeDone) {
    h = vpFnvMix(h, (uint32_t)((nowMs / 650UL) & 1UL) | 0x40U);
  }
  if (st.vbusPresent && st.isCharging) {
    h = vpFnvMix(h, (uint32_t)((nowMs / 450UL) % 5UL) | 0x80U);
  }
  h = vpFnvMix(h, (uint32_t)hudCalcHwWarnMask(st) | 0x100U);
  h = vpFnvMix(
      h,
      ((uint32_t)st.cam.state << 4) | (st.cam.recording ? 0x100U : 0U) |
          ((st.cam.recording && ((nowMs / 350UL) % 2UL) == 0) ? 0x200U : 0U) |
          ((uint32_t)st.phone.state << 12) |
          ((uint32_t)st.phone.routeMode << 16));
  h = vpFnvMix(
      h, ((st.tcActive && ((nowMs / 95UL) % 2UL) == 0) ? 1U : 0U) |
             ((st.escActive && ((nowMs / 115UL) % 2UL) == 0) ? 2U : 0U) |
             (st.absActive ? (((nowMs / 85UL) % 2UL) == 0 ? 4U : 8U) : 0U));
  return h;
}

void renderView2TrackMap(const HUDState &hs, const StageDef &st, bool ng,
                                bool inStagesMenu, bool v2AllowPartial,
                                bool *outBottomDirty) {
  const UiLang lang = hs.uiLang;
  const bool isEs = (lang == LANG_ES);
  const uint16_t cardBg = hudCol(COLOR_PANEL, ng);
  const uint16_t borderCol = hudCol(COLOR_BORDER, ng);
  const uint16_t grayCol = hudCol(COLOR_GRAY, ng);
  const uint16_t whiteCol = hudCol(COLOR_WHITE, ng);
  const uint16_t emCol = hudCol(COLOR_EMERALD_BRIGHT, ng);
  const uint16_t cyCol = hudCol(COLOR_CYAN, ng);
  const uint16_t amCol = hudCol(COLOR_AMBER, ng);
  const bool v2Partial = (!inStagesMenu && v2AllowPartial);
  if (!v2Partial && outBottomDirty) {
    *outBottomDirty = true;
  }

  if (!inStagesMenu && !v2Partial) {
    canvas.fillScreen(COLOR_BG);
    // --------------------------------------------------------------------------
    // 1. HEADER BAR (y=0..52): Track Pill | Driver/Stint Pill | Status Badges
    // --------------------------------------------------------------------------
    canvas.drawFastHLine(0, 52, SCREEN_WIDTH, borderCol);
  }

  static TrackGateSpec trk;
  trk = TrackSessionManager::instance().getActiveTrack();
  const uint8_t stIdxSafe = (hs.stageIdx < STAGE_COUNT) ? hs.stageIdx : 0;
  static TrackShapePt *s_shapeSnap = nullptr;
  static PitShapePt *s_pitSnap = nullptr;
  static uint32_t s_lastShapeRev = 0xFFFFFFFFUL;
  static uint16_t s_cachedShapeCnt = 0;
  static uint16_t s_cachedPitCnt = 0;
  static char s_cachedShapeId[20] = "";
  if (!s_shapeSnap) {
    s_shapeSnap = (TrackShapePt *)ps_calloc(
        TrackSessionManager::MAX_TRACK_SHAPE_PTS, sizeof(TrackShapePt));
    if (!s_shapeSnap) {
      s_shapeSnap = (TrackShapePt *)calloc(
          TrackSessionManager::MAX_TRACK_SHAPE_PTS, sizeof(TrackShapePt));
    }
  }
  if (!s_pitSnap) {
    s_pitSnap = (PitShapePt *)ps_calloc(TrackSessionManager::MAX_PIT_SHAPE_PTS,
                                        sizeof(PitShapePt));
    if (!s_pitSnap) {
      s_pitSnap = (PitShapePt *)calloc(TrackSessionManager::MAX_PIT_SHAPE_PTS,
                                       sizeof(PitShapePt));
    }
  }
  const uint32_t curRev = TrackSessionManager::instance().activeShapeRevision();
  if (s_shapeSnap && curRev != s_lastShapeRev) {
    bool lockOk = false;
    const uint16_t nextShapeCnt =
        TrackSessionManager::instance().copyActiveTrackShape(
            s_shapeSnap, TrackSessionManager::MAX_TRACK_SHAPE_PTS,
            s_cachedShapeId, sizeof(s_cachedShapeId), &lockOk);
    bool pitLockOk = true;
    const uint16_t nextPitCnt =
        (lockOk && s_pitSnap)
            ? TrackSessionManager::instance().copyActivePitPath(
                  s_pitSnap, TrackSessionManager::MAX_PIT_SHAPE_PTS, &pitLockOk)
            : 0;
    if (lockOk && pitLockOk) {
      s_cachedShapeCnt = nextShapeCnt;
      s_cachedPitCnt = nextPitCnt;
      s_lastShapeRev = curRev;
    }
  }
  uint16_t shapeCnt = s_shapeSnap ? s_cachedShapeCnt : 0;
  uint16_t pitCnt = s_pitSnap ? s_cachedPitCnt : 0;
  const char *shapeId = s_cachedShapeId;
  const bool hasShape =
      (shapeCnt >= 2) &&
      (shapeId[0] == '\0' || strcmp(shapeId, hs.activeTrackId) == 0);
  const char *rawTrackName =
      hs.activeTrackName[0] ? hs.activeTrackName : st.name;
  const DriverProfile &drv =
      hs.drivers[hs.activeDriverIdx % MAX_DRIVER_PROFILES];
  if (!inStagesMenu) {
    uint32_t curV2HdrKey = calcStatusBadgesKey(hs);
    curV2HdrKey = vpFnvStr(curV2HdrKey, rawTrackName, 24);
    curV2HdrKey = vpFnvStr(curV2HdrKey, drv.tag, 4);
    curV2HdrKey =
        vpFnvMix(curV2HdrKey, ((uint32_t)hs.activeStintNum) |
                                  (hs.trackReverseDir ? 0x10000U : 0U) |
                                  (ng ? 0x20000U : 0U));
    if (!v2Partial || curV2HdrKey != s_vpCache.subHdrKey) {
      if (v2Partial) {
        canvas.fillRect(0, 0, SCREEN_WIDTH, 52, COLOR_BG);
      }
      const int bRx = drawHudStatusBadges(590, 13, hs, 330);
      const int trkMaxW = constrain(bRx - 224, 118, 204);
      canvas.fillRoundRect(10, 10, trkMaxW, 34, 6, cardBg);
      canvas.drawRoundRect(10, 10, trkMaxW, 34, 6, cyCol);
      const HudAaFont &tf =
          hudPickFitFont(FONT_UI_SUB, rawTrackName, trkMaxW - 14);
      canvas.setClipRect(14, 12, trkMaxW - 8, 30);
      hudDrawAaText(canvas, tf, rawTrackName, 10 + trkMaxW / 2,
                    10 + (34 - tf.capHeight) / 2, whiteCol, cardBg, 1);
      canvas.clearClipRect();

      char drvPill[28];
      snprintf(drvPill, sizeof(drvPill), "%s·S%u", drv.tag[0] ? drv.tag : "DRV",
               (unsigned)max<uint16_t>(1, hs.activeStintNum));
      const int drvX = 16 + trkMaxW;
      const int drvW = min(106, bRx - drvX - 6);
      if (drvW >= 58) {
        canvas.fillRoundRect(drvX, 10, drvW, 34, 6, cardBg);
        canvas.drawRoundRect(drvX, 10, drvW, 34, 6, amCol);
        const HudAaFont &df = hudPickFitFont(FONT_UI_SUB, drvPill, drvW - 10);
        hudDrawAaText(canvas, df, drvPill, drvX + drvW / 2,
                      10 + (34 - df.capHeight) / 2, amCol, cardBg, 1);
      }
      const int dirX = drvX + drvW + 6;
      const int dirW = bRx - dirX - 6;
      if (dirW >= 54) {
        const char *dirStr = hs.trackReverseDir ? "REV" : "FWD";
        uint16_t dCol = hs.trackReverseDir ? amCol : emCol;
        canvas.fillRoundRect(dirX, 10, dirW, 34, 6, cardBg);
        canvas.drawRoundRect(dirX, 10, dirW, 34, 6, dCol);
        hudDrawAaText(canvas, FONT_UI_SUB, dirStr, dirX + dirW / 2,
                      10 + (34 - FONT_UI_SUB.capHeight) / 2, dCol, cardBg, 1);
      }
      s_vpCache.subHdrKey = curV2HdrKey;
    }
  }

  // --------------------------------------------------------------------------
  // 2. LEFT CIRCUIT MAP PANEL (x=10..356, y=58..386)
  // --------------------------------------------------------------------------
  const int mapCardX = 10, mapCardY = 58, mapCardW = 346, mapCardH = 328;
  if (!v2Partial) {
    canvas.fillRoundRect(mapCardX, mapCardY, mapCardW, mapCardH, 10, cardBg);
    canvas.drawRoundRect(mapCardX, mapCardY, mapCardW, mapCardH, 10, borderCol);
  }

  // Snapshot live GPS trail ring buffer without holding critical section
  static TrackTrailPt trailSnap[TRACK_TRAIL_CAP];
  uint16_t trailCnt = 0;
  double trailRefLat = 0.0, trailRefLon = 0.0;
  char trailId[20] = "";
  portENTER_CRITICAL(&s_trackTrailMux);
  trailCnt = min<uint16_t>(s_trackTrailCount, TRACK_TRAIL_CAP);
  if (trailCnt > 0) {
    uint16_t startIdx =
        (s_trackTrailHead + TRACK_TRAIL_CAP - trailCnt) % TRACK_TRAIL_CAP;
    for (uint16_t i = 0; i < trailCnt; i++) {
      trailSnap[i] = s_trackTrail[(startIdx + i) % TRACK_TRAIL_CAP];
    }
    trailRefLat = s_trackTrailRefLat;
    trailRefLon = s_trackTrailRefLon;
    strlcpy(trailId, s_trackTrailId, sizeof(trailId));
  }
  portEXIT_CRITICAL(&s_trackTrailMux);

  // Determine map projection reference (S/F midpoint -> custom gate -> live
  // GPS)
  double refLat = 0.0, refLon = 0.0;
  bool hasRef = false;
  if (trk.sf.valid && !hud_pure::isNullIslandCoord(trk.sf.latA, trk.sf.lonA)) {
    refLat = 0.5 * (trk.sf.latA + trk.sf.latB);
    refLon = 0.5 * (trk.sf.lonA + trk.sf.lonB);
    hasRef = true;
  } else if (!hud_pure::isNullIslandCoord(hs.customLat[stIdxSafe],
                                          hs.customLon[stIdxSafe])) {
    refLat = hs.customLat[stIdxSafe];
    refLon = hs.customLon[stIdxSafe];
    hasRef = true;
  } else if (hasShape) {
    refLat = s_shapeSnap[0].lat;
    refLon = s_shapeSnap[0].lon;
    hasRef = true;
  } else if (!hud_pure::isNullIslandCoord(hs.gpsLat, hs.gpsLon)) {
    refLat = hs.gpsLat;
    refLon = hs.gpsLon;
    hasRef = true;
  }

  const int vpX = mapCardX + 16;
  const int vpY = mapCardY + 32;
  const int vpW = mapCardW - 32;
  const int vpH = mapCardH - 64;

  const bool hcMode = isHillClimbActive(hs, st);
  const bool hcElevOnly =
      hcMode && !hasShape && !trk.sf.valid && !hs.customGateValid[stIdxSafe];

  // Map top status ribbon
  char mapHdr[48];
  const bool hasLiveGps = !hud_pure::isNullIslandCoord(hs.gpsLat, hs.gpsLon);
  float distToRefM =
      (hasRef && hasLiveGps)
          ? hudGpsDistMeters(hs.gpsLat, hs.gpsLon, refLat, refLon)
          : -1.0f;
  if (hcElevOnly) {
    snprintf(mapHdr, sizeof(mapHdr), "%s · %+.1f%%",
             isEs ? "PERFIL SUBIDA" : "CLIMB PROFILE", (double)s_hcGradePct);
  } else if (!hasRef) {
    snprintf(mapHdr, sizeof(mapHdr), "%s",
             isEs ? "SIN META GPS · USA PISTAS" : "NO GPS GATES · TAP TRACKS");
  } else if (distToRefM >= 1500.0f) {
    snprintf(mapHdr, sizeof(mapHdr), "%s %.1f km",
             isEs ? "LEJOS DE PISTA" : "OFF SITE", distToRefM / 1000.0f);
  } else if (trk.lengthKm > 0.05f) {
    if (hcMode) {
      snprintf(mapHdr, sizeof(mapHdr), "%.2f km · %s", (double)trk.lengthKm,
               isEs ? "SUBIDA" : "HILL CLIMB");
    } else if (trk.isStage && hasShape) {
      snprintf(mapHdr, sizeof(mapHdr), "%.2f km · %s", (double)trk.lengthKm,
               isEs ? "TRAMO" : "STAGE");
    } else {
      snprintf(mapHdr, sizeof(mapHdr), "%.2f km · %u SEC", (double)trk.lengthKm,
               (unsigned)trk.sectorCount);
    }
  } else {
    snprintf(mapHdr, sizeof(mapHdr), "%s",
             hcMode ? (isEs ? "SUBIDA LIBRE" : "FREE HILL CLIMB")
                    : (isEs ? "CIRCUITO LIBRE S/F" : "FREE CIRCUIT S/F"));
  }
  uint32_t curV2MapPanelKey = vpFnvStr(2166136261UL, mapHdr, 48);
  curV2MapPanelKey = vpFnvMix(
      curV2MapPanelKey,
      curRev ^ ((uint32_t)trailCnt << 8) ^ ((uint32_t)hs.sats << 18) ^
          (hs.gpsFixOk ? 0x04000000U : 0U) ^
          ((uint32_t)lroundf(fmtSpeed(hs.displaySpeedKph, hs.unitsImperial))
           << 1));
  curV2MapPanelKey = vpFnvMix(
      curV2MapPanelKey, ((uint32_t)hs.track.curSecState[0]) |
                            ((uint32_t)hs.track.curSecState[1] << 4) |
                            ((uint32_t)hs.track.curSecState[2] << 8) |
                            (hcMode ? ((uint32_t)s_hcElevCount << 16) : 0U));
  if (hcMode) {
    float hcGainSnap = 0.0f;
    portENTER_CRITICAL(&hudFastMux());
    hcGainSnap = s_hcClimbGainM;
    portEXIT_CRITICAL(&hudFastMux());
    const int32_t altDm =
        isfinite(hs.gpsAltM) ? (int32_t)lroundf(hs.gpsAltM * 2.0f) : 0;
    const int32_t gainDm =
        isfinite(hcGainSnap) ? (int32_t)lroundf(hcGainSnap * 2.0f) : 0;
    curV2MapPanelKey =
        vpFnvMix(curV2MapPanelKey, (uint32_t)altDm ^ ((uint32_t)gainDm << 16));
  }
  const double mapCarLat =
      (hs.poseFusedOk && !hs.demoSimOn &&
       !hud_pure::isNullIslandCoord(hs.fusedLat, hs.fusedLon))
          ? hs.fusedLat
          : hs.gpsLat;
  const double mapCarLon =
      (hs.poseFusedOk && !hs.demoSimOn &&
       !hud_pure::isNullIslandCoord(hs.fusedLat, hs.fusedLon))
          ? hs.fusedLon
          : hs.gpsLon;
  if (hasLiveGps) {
    curV2MapPanelKey = vpFnvMix(
        curV2MapPanelKey, ((uint32_t)llround(mapCarLat * 500000.0)) ^
                              ((uint32_t)llround(mapCarLon * 500000.0) << 1));
  }
  const bool v2MapDirty =
      (!v2Partial || curV2MapPanelKey != s_vpCache.v2MapKey);
  if (v2MapDirty) {
    if (v2Partial) {
      canvas.fillRect(mapCardX + 4, mapCardY + 4, mapCardW - 8, mapCardH - 8,
                      cardBg);
    }
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, mapHdr, mapCardW - 24),
                  mapHdr, mapCardX + 12, mapCardY + 8,
                  (distToRefM >= 1500.0f && !hcElevOnly)
                      ? amCol
                      : (hcMode ? emCol : cyCol),
                  cardBg, 0);

    if (hcElevOnly) {
      // Live Hill Climb Elevation Sparkline Graph (for Free Hill Climb without
      // polyline)
      float elevSnap[HC_ELEV_CAP];
      const uint8_t eCnt = copyHillClimbElevSnapshot(elevSnap);
      const float altScale = hs.unitsImperial ? 3.28084f : 1.0f;
      const char *altUnit = hs.unitsImperial ? "ft" : "m";
      const int gx0 = vpX + 4, gy0 = vpY + 8, gw = vpW - 8, gh = vpH - 42;
      canvas.fillRoundRect(gx0, gy0, gw, gh, 6, COLOR_BG);
      canvas.drawRoundRect(gx0, gy0, gw, gh, 6, borderCol);
      // Subtle horizontal gridlines
      for (int gi = 1; gi < 4; gi++) {
        canvas.drawFastHLine(gx0 + 2, gy0 + (gh * gi) / 4, gw - 4, borderCol);
      }
      if (eCnt >= 2) {
        float mnA = elevSnap[0], mxA = elevSnap[0];
        for (uint8_t i = 1; i < eCnt; i++) {
          if (elevSnap[i] < mnA)
            mnA = elevSnap[i];
          if (elevSnap[i] > mxA)
            mxA = elevSnap[i];
        }
        const float spanA = max(12.0f, mxA - mnA);
        auto eY = [&](float a) -> int {
          float norm = constrain((a - mnA) / spanA, 0.0f, 1.0f);
          return gy0 + gh - 8 - (int)lroundf(norm * (float)(gh - 18));
        };
        for (uint8_t i = 0; i + 1 < eCnt; i++) {
          const int x0 =
              gx0 + 6 + (int)(((int)i * (gw - 12)) / (int)(eCnt - 1));
          const int x1 =
              gx0 + 6 + (int)(((int)(i + 1) * (gw - 12)) / (int)(eCnt - 1));
          const int y0 = eY(elevSnap[i]);
          const int y1 = eY(elevSnap[i + 1]);
          canvas.drawLine(x0, y0, x1, y1, emCol);
          canvas.drawLine(x0, y0 + 1, x1, y1 + 1, emCol);
          canvas.drawFastVLine(x1, y1 + 2, max(0, (gy0 + gh - 3) - (y1 + 2)),
                               hudCol(COLOR_EMERALD_BG, ng));
        }
        const int lx = gx0 + gw - 6;
        const int ly = eY(elevSnap[eCnt - 1]);
        canvas.fillCircle(lx, ly, 5, hudCol(COLOR_YELLOW, ng));
        canvas.drawCircle(lx, ly, 6, whiteCol);
        char hiLbl[16], loLbl[16];
        snprintf(hiLbl, sizeof(hiLbl), "%.0f%s", (double)(mxA * altScale),
                 altUnit);
        snprintf(loLbl, sizeof(loLbl), "%.0f%s", (double)(mnA * altScale),
                 altUnit);
        hudDrawAaText(canvas, FONT_UI_SUB, hiLbl, gx0 + 6, gy0 + 4, cyCol,
                      COLOR_BG, 0);
        hudDrawAaText(canvas, FONT_UI_SUB, loLbl, gx0 + 6, gy0 + gh - 16,
                      grayCol, COLOR_BG, 0);
      } else {
        const char *waitElev =
            isEs ? "INICIA SUBIDA PARA PERFIL" : "START CLIMB FOR ELEV PROFILE";
        hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, waitElev, gw - 16),
                      waitElev, gx0 + gw / 2, gy0 + gh / 2 - 8, grayCol,
                      COLOR_BG, 1);
      }
      // Live Altitude + Net Climb metric row below chart
      char altMeta[48];
      snprintf(altMeta, sizeof(altMeta), "ALT %.0f%s  ·  %+d%s  ·  %+.1f%%",
               (double)(hs.gpsAltM * altScale), altUnit,
               (int)lroundf(s_hcClimbGainM * altScale), altUnit,
               (double)s_hcGradePct);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, altMeta, vpW), altMeta,
                    vpX + vpW / 2, gy0 + gh + 10, whiteCol, cardBg, 1);
    } else if (hasRef) {
      const float cosLat = max(0.15f, cosf((float)(refLat * DEG_TO_RAD)));
      auto projX = [&](double lon) -> float {
        return (float)((lon - refLon) * 111320.0 * cosLat);
      };
      auto projY = [&](double lat) -> float {
        return (float)((lat - refLat) * 111320.0);
      };

      float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
      auto expandBox = [&](float x, float y) {
        if (x < minX)
          minX = x;
        if (x > maxX)
          maxX = x;
        if (y < minY)
          minY = y;
        if (y > maxY)
          maxY = y;
      };

      if (trk.sf.valid) {
        expandBox(projX(trk.sf.lonA), projY(trk.sf.latA));
        expandBox(projX(trk.sf.lonB), projY(trk.sf.latB));
      } else if (!hud_pure::isNullIslandCoord(hs.customLat[stIdxSafe],
                                              hs.customLon[stIdxSafe])) {
        expandBox(projX(hs.customLon[stIdxSafe]),
                  projY(hs.customLat[stIdxSafe]));
      }
      if (trk.fin.valid) {
        expandBox(projX(trk.fin.lonA), projY(trk.fin.latA));
        expandBox(projX(trk.fin.lonB), projY(trk.fin.latB));
      }
      const uint8_t nSec = min<uint8_t>(trk.sectorCount, 3);
      for (uint8_t s = 0; s < nSec; s++) {
        if (trk.sectors[s].valid) {
          expandBox(projX(trk.sectors[s].lonA), projY(trk.sectors[s].latA));
          expandBox(projX(trk.sectors[s].lonB), projY(trk.sectors[s].latB));
        }
      }
      if (hasShape) {
        for (uint16_t i = 0; i < shapeCnt; i++) {
          expandBox(projX(s_shapeSnap[i].lon), projY(s_shapeSnap[i].lat));
        }
      }
      if (hs.pitLaneDetectOn && pitCnt >= 2) {
        for (uint16_t i = 0; i < pitCnt; i++) {
          expandBox(projX(s_pitSnap[i].lon), projY(s_pitSnap[i].lat));
        }
      }

      const bool useTrail =
          (trailCnt >= 2) &&
          (strcmp(trailId, hs.activeTrackId) == 0 || !trk.sf.valid) &&
          !hud_pure::isNullIslandCoord(trailRefLat, trailRefLon);
      const float trOffX = useTrail ? projX(trailRefLon) : 0.0f;
      const float trOffY = useTrail ? projY(trailRefLat) : 0.0f;
      if (useTrail && !hasShape) {
        for (uint16_t i = 0; i < trailCnt; i++) {
          expandBox(trailSnap[i].dLonM + trOffX, trailSnap[i].dLatM + trOffY);
        }
      }

      const bool carOnMap =
          hasLiveGps && (distToRefM >= 0.0f && distToRefM <= 4000.0f);
      if (carOnMap && !hasShape) {
        expandBox(projX(hs.gpsLon), projY(hs.gpsLat));
      }

      if (minX > maxX) {
        minX = -60.0f;
        maxX = 60.0f;
        minY = -60.0f;
        maxY = 60.0f;
      }
      if ((maxX - minX) < 80.0f) {
        float cx = 0.5f * (minX + maxX);
        minX = cx - 40.0f;
        maxX = cx + 40.0f;
      }
      if ((maxY - minY) < 80.0f) {
        float cy = 0.5f * (minY + maxY);
        minY = cy - 40.0f;
        maxY = cy + 40.0f;
      }

      const float pad = 16.0f;
      const float scale =
          min(((float)vpW - 2.0f * pad) / max(1.0f, maxX - minX),
              ((float)vpH - 2.0f * pad) / max(1.0f, maxY - minY));
      const float midX = 0.5f * (minX + maxX);
      const float midY = 0.5f * (minY + maxY);
      auto toScrX = [&](float x) -> int {
        return (int)lroundf((float)vpX + (float)vpW * 0.5f +
                            (x - midX) * scale);
      };
      auto toScrY = [&](float y) -> int {
        return (int)lroundf((float)vpY + (float)vpH * 0.5f -
                            (y - midY) * scale);
      };

      canvas.setClipRect(vpX, vpY, vpW, vpH);

      // Cached Static Track Map Sprite in PSRAM (re-rasterized only on
      // track/bounds/theme change)
      static LGFX_Sprite s_mapBg;
      static bool s_mapBgInit = false;
      static bool s_mapBgReady = false;
      static bool s_mapBgValid = false;
      static uint32_t s_mapBgKey = 0;
      if (!s_mapBgInit) {
        s_mapBgInit = true;
        s_mapBg.setPsram(true);
        s_mapBg.setColorDepth(16);
        s_mapBgReady = (s_mapBg.createSprite(vpW, vpH) != nullptr &&
                        s_mapBg.getBuffer() != nullptr);
      }

      uint32_t curMapKey = vpFnvStr(2166136261UL, hs.activeTrackId, 20);
      curMapKey = vpFnvMix(
          curMapKey,
          curRev ^ ((uint32_t)shapeCnt << 12) ^ (hasShape ? 0x100000U : 0U) ^
              (trk.sf.valid ? 0x200000U : 0U) ^
              (trk.fin.valid ? 0x400000U : 0U) ^ ((uint32_t)nSec << 23) ^
              (trk.isStage ? 0x2000000U : 0U) ^ (ng ? 0x4000000U : 0U));
      curMapKey =
          vpFnvMix(curMapKey, ((uint32_t)(int16_t)lroundf(minX)) |
                                  ((uint32_t)(int16_t)lroundf(maxX) << 16));
      curMapKey =
          vpFnvMix(curMapKey, ((uint32_t)(int16_t)lroundf(minY)) |
                                  ((uint32_t)(int16_t)lroundf(maxY) << 16));
      curMapKey =
          vpFnvMix(curMapKey, (uint32_t)cardBg ^
                                  ((!hasShape && useTrail) ? 0x8000U : 0U) ^
                                  (hs.pitLaneDetectOn ? 0x8000000U : 0U) ^
                                  ((uint32_t)pitCnt << 16));

      auto drawStaticTrackLayer = [&](LGFX_Sprite &dst, int ox, int oy) {
        if (hasShape) {
          const bool closeShapeLoop =
              (!trk.isStage && !trk.fin.valid && shapeCnt >= 3);
          const uint16_t trackCasingCol = borderCol;
          const uint16_t trackRibbonCol =
              trk.isStage ? amCol : hudCol(COLOR_SKY, ng);
          auto drawThickSeg = [&](int x0, int y0, int x1, int y1, uint16_t col,
                                  bool casing) {
            dst.drawLine(x0, y0, x1, y1, col);
            dst.drawLine(x0 + 1, y0, x1 + 1, y1, col);
            dst.drawLine(x0, y0 + 1, x1, y1 + 1, col);
            if (casing) {
              dst.drawLine(x0 - 1, y0, x1 - 1, y1, col);
              dst.drawLine(x0, y0 - 1, x1, y1 - 1, col);
            }
          };
          for (uint16_t i = 0; i + 1 < shapeCnt; i++) {
            int x0 = toScrX(projX(s_shapeSnap[i].lon)) - ox;
            int y0 = toScrY(projY(s_shapeSnap[i].lat)) - oy;
            int x1 = toScrX(projX(s_shapeSnap[i + 1].lon)) - ox;
            int y1 = toScrY(projY(s_shapeSnap[i + 1].lat)) - oy;
            drawThickSeg(x0, y0, x1, y1, trackCasingCol, true);
          }
          if (closeShapeLoop) {
            int x0 = toScrX(projX(s_shapeSnap[shapeCnt - 1].lon)) - ox;
            int y0 = toScrY(projY(s_shapeSnap[shapeCnt - 1].lat)) - oy;
            int x1 = toScrX(projX(s_shapeSnap[0].lon)) - ox;
            int y1 = toScrY(projY(s_shapeSnap[0].lat)) - oy;
            drawThickSeg(x0, y0, x1, y1, trackCasingCol, true);
          }
          for (uint16_t i = 0; i + 1 < shapeCnt; i++) {
            int x0 = toScrX(projX(s_shapeSnap[i].lon)) - ox;
            int y0 = toScrY(projY(s_shapeSnap[i].lat)) - oy;
            int x1 = toScrX(projX(s_shapeSnap[i + 1].lon)) - ox;
            int y1 = toScrY(projY(s_shapeSnap[i + 1].lat)) - oy;
            drawThickSeg(x0, y0, x1, y1, trackRibbonCol, false);
          }
          if (closeShapeLoop) {
            int x0 = toScrX(projX(s_shapeSnap[shapeCnt - 1].lon)) - ox;
            int y0 = toScrY(projY(s_shapeSnap[shapeCnt - 1].lat)) - oy;
            int x1 = toScrX(projX(s_shapeSnap[0].lon)) - ox;
            int y1 = toScrY(projY(s_shapeSnap[0].lat)) - oy;
            drawThickSeg(x0, y0, x1, y1, trackRibbonCol, false);
          }
          if (hs.pitLaneDetectOn && pitCnt >= 2) {
            for (uint16_t i = 0; i + 1 < pitCnt; i++) {
              int x0 = toScrX(projX(s_pitSnap[i].lon)) - ox;
              int y0 = toScrY(projY(s_pitSnap[i].lat)) - oy;
              int x1 = toScrX(projX(s_pitSnap[i + 1].lon)) - ox;
              int y1 = toScrY(projY(s_pitSnap[i + 1].lat)) - oy;
              dst.drawLine(x0, y0, x1, y1, amCol);
              dst.drawLine(x0 + 1, y0, x1 + 1, y1, amCol);
            }
          }
        } else {
          struct GateNode {
            int sx, sy;
          };
          GateNode nodes[5];
          uint8_t nCount = 0;
          if (trk.sf.valid) {
            nodes[nCount++] = {
                toScrX(projX(0.5 * (trk.sf.lonA + trk.sf.lonB))) - ox,
                toScrY(projY(0.5 * (trk.sf.latA + trk.sf.latB))) - oy};
          }
          for (uint8_t s = 0; s < nSec; s++) {
            if (trk.sectors[s].valid) {
              nodes[nCount++] = {toScrX(projX(0.5 * (trk.sectors[s].lonA +
                                                     trk.sectors[s].lonB))) -
                                     ox,
                                 toScrY(projY(0.5 * (trk.sectors[s].latA +
                                                     trk.sectors[s].latB))) -
                                     oy};
            }
          }
          if (trk.fin.valid) {
            nodes[nCount++] = {
                toScrX(projX(0.5 * (trk.fin.lonA + trk.fin.lonB))) - ox,
                toScrY(projY(0.5 * (trk.fin.latA + trk.fin.latB))) - oy};
          }
          if (nCount >= 2) {
            uint16_t spineCol = hudCol(COLOR_BORDER, ng);
            for (uint8_t i = 0; i + 1 < nCount; i++) {
              dst.drawLine(nodes[i].sx, nodes[i].sy, nodes[i + 1].sx,
                           nodes[i + 1].sy, spineCol);
            }
            if (!trk.fin.valid) {
              dst.drawLine(nodes[nCount - 1].sx, nodes[nCount - 1].sy,
                           nodes[0].sx, nodes[0].sy, spineCol);
            }
          } else if (!useTrail) {
            dst.drawRoundRect((vpX + 42) - ox, (vpY + 34) - oy, vpW - 84,
                              vpH - 68, 42, borderCol);
          }
        }
      };

      if (s_mapBgReady) {
        if (!s_mapBgValid || curMapKey != s_mapBgKey) {
          s_mapBg.fillScreen(cardBg);
          drawStaticTrackLayer(s_mapBg, vpX, vpY);
          s_mapBgKey = curMapKey;
          s_mapBgValid = true;
        }
        s_mapBg.pushSprite(&canvas, vpX, vpY);
      } else {
        drawStaticTrackLayer(canvas, 0, 0);
      }

      // Recorded live GPS trajectory trail (colored by speed band)
      if (useTrail) {
        for (uint16_t i = 1; i < trailCnt; i++) {
          int x0 = toScrX(trailSnap[i - 1].dLonM + trOffX);
          int y0 = toScrY(trailSnap[i - 1].dLatM + trOffY);
          int x1 = toScrX(trailSnap[i].dLonM + trOffX);
          int y1 = toScrY(trailSnap[i].dLatM + trOffY);
          uint16_t segCol = (trailSnap[i].spdBand == 2)
                                ? emCol
                                : ((trailSnap[i].spdBand == 1) ? amCol : cyCol);
          canvas.drawLine(x0, y0, x1, y1, segCol);
          canvas.drawLine(x0 + 1, y0, x1 + 1, y1, segCol);
        }
      }

      // Helper to draw perpendicular gate segment + label
      auto drawGate = [&](const hud_pure::GateLine2D &g, uint16_t col,
                          const char *tag) {
        if (!g.valid)
          return;
        int ax = toScrX(projX(g.lonA)), ay = toScrY(projY(g.latA));
        int bx = toScrX(projX(g.lonB)), by = toScrY(projY(g.latB));
        if (abs(ax - bx) + abs(ay - by) < 12) {
          int mx = (ax + bx) / 2, my = (ay + by) / 2;
          float perpRad = (g.headingDeg + 90.0f) * DEG_TO_RAD;
          int dx = (int)lroundf(sinf(perpRad) * 10.0f);
          int dy = (int)lroundf(-cosf(perpRad) * 10.0f);
          ax = mx - dx;
          ay = my - dy;
          bx = mx + dx;
          by = my + dy;
        }
        int dx = abs(bx - ax), dy = abs(by - ay);
        canvas.drawLine(ax, ay, bx, by, col);
        if (dy >= dx) {
          canvas.drawLine(ax + 1, ay, bx + 1, by, col);
        } else {
          canvas.drawLine(ax, ay + 1, bx, by + 1, col);
        }
        int mx = (ax + bx) / 2, my = (ay + by) / 2;
        canvas.fillCircle(mx, my, 4, col);
        hudDrawAaText(canvas, FONT_UI_SUB, tag,
                      constrain(mx + 6, vpX + 2, vpX + vpW - 34),
                      constrain(my - 14, vpY + 2, vpY + vpH - 16), col, cardBg,
                      0);
      };

      if (hs.pitLaneDetectOn) {
        if (trk.pitIn.valid) {
          drawGate(trk.pitIn, amCol, "PI");
        }
        if (trk.pitOut.valid) {
          drawGate(trk.pitOut, emCol, "PO");
        }
      }
      drawGate(trk.sf, emCol, "S/F");
      for (uint8_t s = 0; s < nSec; s++) {
        char sTag[8];
        snprintf(sTag, sizeof(sTag), "S%u", (unsigned)((s + 1U) & 0x0FU));
        uint8_t stSec = hs.track.curSecState[s];
        uint16_t sCol =
            (stSec == 2)
                ? hudCol(COLOR_PURPLE, ng)
                : ((stSec == 1) ? emCol : ((stSec == 3) ? amCol : cyCol));
        drawGate(trk.sectors[s], sCol, sTag);
      }
      if (trk.fin.valid) {
        drawGate(trk.fin, hudCol(COLOR_RED, ng), "FIN");
      } else if (!trk.sf.valid &&
                 !hud_pure::isNullIslandCoord(hs.customLat[stIdxSafe],
                                              hs.customLon[stIdxSafe])) {
        int sx = toScrX(projX(hs.customLon[stIdxSafe]));
        int sy = toScrY(projY(hs.customLat[stIdxSafe]));
        canvas.fillCircle(sx, sy, 6, emCol);
        hudDrawAaText(canvas, FONT_UI_SUB, "S/F",
                      constrain(sx + 8, vpX + 2, vpX + vpW - 34),
                      constrain(sy - 8, vpY + 2, vpY + vpH - 16), emCol, cardBg,
                      0);
      }

      // Live vehicle marker (200Hz fused position for zero cornering lag)
      if (carOnMap) {
        int cx = toScrX(projX(mapCarLon));
        int cy = toScrY(projY(mapCarLat));
        uint16_t ylw = hudCol(COLOR_YELLOW, ng);
        canvas.fillCircle(cx, cy, 6, ylw);
        canvas.drawCircle(cx, cy, 8, whiteCol);
      }
      canvas.clearClipRect();
    }

    // Map bottom legend strip (y=360..380)
    canvas.drawFastHLine(mapCardX + 10, mapCardY + mapCardH - 28, mapCardW - 20,
                         borderCol);
    if (hcMode) {
      char hcLeg[28];
      const float aScl = hs.unitsImperial ? 3.28084f : 1.0f;
      snprintf(hcLeg, sizeof(hcLeg), "ALT %.0f%s · %+.1f%%",
               (double)(hs.gpsAltM * aScl), hs.unitsImperial ? "ft" : "m",
               (double)s_hcGradePct);
      hudDrawAaText(canvas, FONT_UI_SUB, hcLeg, mapCardX + 14,
                    mapCardY + mapCardH - 22, emCol, cardBg, 0);
    } else {
      hudDrawAaText(canvas, FONT_UI_SUB, "S/F", mapCardX + 14,
                    mapCardY + mapCardH - 22, emCol, cardBg, 0);
      hudDrawAaText(canvas, FONT_UI_SUB, "S1-S3", mapCardX + 58,
                    mapCardY + mapCardH - 22, cyCol, cardBg, 0);
    }
    char gpsLegend[32];
    snprintf(gpsLegend, sizeof(gpsLegend), "SAT:%u %.0f %s", (unsigned)hs.sats,
             fmtSpeed(hs.displaySpeedKph, hs.unitsImperial),
             speedUnitStr(hs.unitsImperial));
    hudDrawAaText(canvas, FONT_UI_SUB, gpsLegend, mapCardX + mapCardW - 14,
                  mapCardY + mapCardH - 22, hs.gpsFixOk ? whiteCol : amCol,
                  cardBg, 2);
    s_vpCache.v2MapKey = curV2MapPanelKey;
  }

  // --------------------------------------------------------------------------
  // 3. RIGHT TELEMETRY & SECTORS COLUMN (x=364..590, y=58..386)
  // --------------------------------------------------------------------------
  const int rx = 364, rw = 226;

  // 3A. Live Lap / Chrono + Delta Card (y=58..134)
  char lapHdr[28];
  if (hcMode) {
    snprintf(lapHdr, sizeof(lapHdr), "%s", isEs ? "SUBIDA" : "HILL CLIMB");
  } else {
    snprintf(lapHdr, sizeof(lapHdr), "%s %u", isEs ? "VTA" : "LAP",
             (unsigned)max<uint16_t>(1, hs.lapNum));
  }
  char spdTag[24];
  snprintf(spdTag, sizeof(spdTag), "%.0f %s",
           fmtSpeed(hs.displaySpeedKph, hs.unitsImperial),
           speedUnitStr(hs.unitsImperial));
  char tBuf[24];
  const bool holdOn =
      (!hcMode && hs.track.lapHoldSec > 0.0f && hs.track.lapHoldKind != 0);
  const float dispElapMap =
      s_text10HzValid ? s_latchedElapsedSec : hs.elapsedSec;
  const float showSec =
      (holdOn && hs.lastFinishSec > 0.0f) ? hs.lastFinishSec : dispElapMap;
  hud_pure::formatLapTimeMs(max(0.0f, showSec), tBuf, sizeof(tBuf));
  uint32_t curV2ChronoKey = vpFnvStr(2166136261UL, tBuf, 24);
  curV2ChronoKey = vpFnvStr(curV2ChronoKey, spdTag, 24);
  curV2ChronoKey = vpFnvStr(curV2ChronoKey, lapHdr, 28);
  curV2ChronoKey =
      vpFnvMix(curV2ChronoKey, (hs.runState == STATE_RUNNING ? 1U : 0U) |
                                   (hcMode ? 2U : 0U) | (ng ? 4U : 0U));
  if (!v2Partial || curV2ChronoKey != s_vpCache.v2ChronoKey) {
    canvas.fillRoundRect(rx, 58, rw, 76, 10, cardBg);
    canvas.drawRoundRect(rx, 58, rw, 76, 10, borderCol);
    hudDrawAaText(canvas, FONT_UI_SUB, lapHdr, rx + 12, 66,
                  hcMode ? emCol : grayCol, cardBg, 0);
    hudDrawAaText(canvas, FONT_UI_SUB, spdTag, rx + rw - 12, 66, cyCol, cardBg,
                  2);
    static const HudAaFont *const tMapFonts[] = {&FONT_NUM_MD, &FONT_UI_XL,
                                                 &FONT_UI_LG};
    const HudAaFont &tmf = hudPickFitFont(tBuf, rw - 24, tMapFonts, 3);
    hudDrawAaText(canvas, tmf, tBuf, rx + 12, 86,
                  (hs.runState == STATE_RUNNING) ? whiteCol : grayCol, cardBg,
                  0);
    s_vpCache.v2ChronoKey = curV2ChronoKey;
  }

  // 3B. Sectors / Stage Splits Card (y=142..294)
  uint32_t curV2SecKey = 2166136261UL;
  curV2SecKey = vpFnvMix(
      curV2SecKey, (hcMode ? 1U : 0U) |
                       ((hs.runState == STATE_RUNNING || holdOn) ? 2U : 0U) |
                       (hs.unitsImperial ? 4U : 0U) | (ng ? 8U : 0U));
  if (hs.runState == STATE_RUNNING || holdOn) {
    const float kd = holdOn
                         ? hs.lastFinishDelta
                         : (s_text10HzValid ? s_latchedDeltaSec : hs.deltaSec);
    curV2SecKey =
        vpFnvMix(curV2SecKey, (uint32_t)(int32_t)lroundf(kd * 100.0f));
  }
  for (uint8_t s = 0; s < 3; s++) {
    if (hcMode) {
      curV2SecKey =
          vpFnvMix(curV2SecKey, (uint32_t)lroundf(hs.splitTimes[s] * 100.0f));
    } else {
      curV2SecKey =
          vpFnvMix(curV2SecKey,
                   ((uint32_t)hs.track.curSecState[s] << 24) ^
                       (uint32_t)lroundf(hs.track.curSec[s] * 100.0f) ^
                       ((uint32_t)lroundf(hs.track.bestSec[s] * 100.0f) << 1));
    }
  }
  if (!v2Partial || curV2SecKey != s_vpCache.v2SecKey) {
    canvas.fillRoundRect(rx, 142, rw, 152, 10, cardBg);
    canvas.drawRoundRect(rx, 142, rw, 152, 10, borderCol);
    hudDrawAaText(canvas, FONT_UI_SUB,
                  hcMode ? (isEs ? "PARCIALES" : "STAGE SPLITS")
                         : (isEs ? "SECTORES" : "SECTORS"),
                  rx + 12, 150, grayCol, cardBg, 0);
    if (hs.runState == STATE_RUNNING || holdOn) {
      const float shownDelta =
          holdOn ? hs.lastFinishDelta
                 : (s_text10HzValid ? s_latchedDeltaSec : hs.deltaSec);
      char dStr[20];
      snprintf(dStr, sizeof(dStr), "%+.2fs", shownDelta);
      hudDrawAaText(canvas, FONT_UI_SUB, dStr, rx + rw - 12, 150,
                    shownDelta <= 0.0f ? emCol : hudCol(COLOR_RED, ng), cardBg,
                    2);
    }
    if (hcMode) {
      for (uint8_t s = 0; s < 3; s++) {
        const int sy = 176 + (int)s * 38;
        const float spSec = hs.splitTimes[s];
        const bool crossed = (spSec > 0.01f);
        const uint16_t sCol = crossed ? emCol : cyCol;
        canvas.fillCircle(rx + 18, sy + 11, 5, sCol);
        char sLbl[8];
        snprintf(sLbl, sizeof(sLbl), "S%u", (unsigned)(s + 1));
        hudDrawAaText(canvas, FONT_UI_MD, sLbl, rx + 30, sy + 2, whiteCol,
                      cardBg, 0);
        char sVal[24];
        if (crossed) {
          hud_pure::formatLapTimeMs(spSec, sVal, sizeof(sVal));
        } else if (s < st.splitCount && st.splitsKm[s] > 0.01f) {
          snprintf(sVal, sizeof(sVal), "%.2f %s",
                   (double)(hs.unitsImperial ? (st.splitsKm[s] * 0.621371f)
                                             : st.splitsKm[s]),
                   hs.unitsImperial ? "mi" : "km");
        } else {
          snprintf(sVal, sizeof(sVal), "--.--");
        }
        hudDrawAaText(canvas, FONT_UI_MD, sVal, rx + rw - 12, sy + 2,
                      crossed ? emCol : grayCol, cardBg, 2);
      }
    } else {
      const uint8_t dispSec =
          (trk.sectorCount > 0) ? min<uint8_t>(trk.sectorCount, 3) : 3;
      for (uint8_t s = 0; s < dispSec; s++) {
        int sy = 176 + (int)s * 38;
        uint8_t stSec = hs.track.curSecState[s];
        uint16_t sCol =
            (stSec == 2)
                ? hudCol(COLOR_PURPLE, ng)
                : ((stSec == 1)
                       ? emCol
                       : ((stSec == 3)
                              ? amCol
                              : (trk.sectorCount > s ? cyCol : grayCol)));
        canvas.fillCircle(rx + 18, sy + 11, 5, sCol);
        char sLbl[8];
        snprintf(sLbl, sizeof(sLbl), "S%u", (unsigned)(s + 1));
        hudDrawAaText(canvas, FONT_UI_MD, sLbl, rx + 30, sy + 2, whiteCol,
                      cardBg, 0);
        char sVal[24];
        if (hs.track.curSec[s] > 0.01f) {
          snprintf(sVal, sizeof(sVal), "%.2fs", hs.track.curSec[s]);
        } else if (hs.track.bestSec[s] > 0.01f) {
          snprintf(sVal, sizeof(sVal), "B %.2f", hs.track.bestSec[s]);
        } else if (trk.sectorTargetSec[s] > 0.01f) {
          snprintf(sVal, sizeof(sVal), "T %.1f", trk.sectorTargetSec[s]);
        } else {
          snprintf(sVal, sizeof(sVal), trk.sectorCount > s ? "--.--" : "N/A");
        }
        hudDrawAaText(canvas, FONT_UI_MD, sVal, rx + rw - 12, sy + 2, sCol,
                      cardBg, 2);
      }
    }

    s_vpCache.v2SecKey = curV2SecKey;
  }

  // 3C. Climb & Best Card (Hill Climb) OR Driver / Best Lap / Vmax Card (Track)
  uint32_t curV2BestKey = 2166136261UL;
  curV2BestKey = vpFnvStr(curV2BestKey, drv.name, 16);
  if (hcMode) {
    curV2BestKey = vpFnvMix(
        curV2BestKey,
        ((uint32_t)(int16_t)lroundf(s_hcClimbGainM) & 0xFFFFU) |
            (((uint32_t)(int16_t)lroundf(s_hcGradePct * 10.0f) & 0xFFFFU)
             << 16));
    curV2BestKey = vpFnvMix(
        curV2BestKey,
        (uint32_t)lroundf(hs.distMeters * 0.1f) ^
            ((uint32_t)lroundf(hs.topSpeedKph) << 16) ^
            ((uint32_t)lroundf(hs.bestTimeSec[stIdxSafe] * 100.0f) << 1));
  } else {
    curV2BestKey = vpFnvMix(
        curV2BestKey,
        ((uint32_t)hs.activeStintNum) ^
            ((uint32_t)lroundf(hs.track.overallBestLapSec * 100.0f) << 4) ^
            ((uint32_t)lroundf(hs.track.vminKph) << 16) ^
            ((uint32_t)lroundf(hs.track.vmaxKph) << 24));
  }
  if (!v2Partial || curV2BestKey != s_vpCache.v2BestKey) {
    canvas.fillRoundRect(rx, 302, rw, 84, 10, cardBg);
    canvas.drawRoundRect(rx, 302, rw, 84, 10, borderCol);
    if (hcMode) {
      const float aScl = hs.unitsImperial ? 3.28084f : 1.0f;
      char climbHdr[36];
      snprintf(climbHdr, sizeof(climbHdr), "%s %+d%s · %+.1f%%",
               isEs ? "DESN" : "CLIMB", (int)lroundf(s_hcClimbGainM * aScl),
               hs.unitsImperial ? "ft" : "m", (double)s_hcGradePct);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, climbHdr, rw - 20),
                    climbHdr, rx + 12, 310,
                    s_hcGradePct >= 8.0f ? amCol : emCol, cardBg, 0);
      char bestBuf[28];
      const float bestHc = hs.bestTimeSec[stIdxSafe];
      if (bestHc > 0.05f) {
        char bFmt[16];
        hud_pure::formatLapTimeMs(bestHc, bFmt, sizeof(bFmt));
        snprintf(bestBuf, sizeof(bestBuf), "%s %s", isEs ? "MEJ" : "BEST",
                 bFmt);
      } else {
        snprintf(bestBuf, sizeof(bestBuf), "%s --:--.--",
                 isEs ? "MEJ" : "BEST");
      }
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, bestBuf, rw - 20),
                    bestBuf, rx + 12, 332, cyCol, cardBg, 0);
      char distBuf[36];
      const float dMul = hs.unitsImperial ? 0.621371f : 1.0f;
      snprintf(distBuf, sizeof(distBuf), "%.2f/%.2f%s · %.0f",
               (double)((hs.distMeters / 1000.0f) * dMul),
               (double)(st.lengthKm * dMul), hs.unitsImperial ? "mi" : "km",
               (double)fmtSpeed(hs.topSpeedKph, hs.unitsImperial));
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, distBuf, rw - 20),
                    distBuf, rx + 12, 360, grayCol, cardBg, 0);
    } else {
      char drvInfo[32];
      snprintf(drvInfo, sizeof(drvInfo), "%s · ST %u",
               drv.name[0] ? drv.name : "DRIVER",
               (unsigned)max<uint16_t>(1, hs.activeStintNum));
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, drvInfo, rw - 20),
                    drvInfo, rx + 12, 310, amCol, cardBg, 0);
      char bestBuf[28];
      if (hs.track.overallBestLapSec > 0.05f) {
        char bFmt[16];
        hud_pure::formatLapTimeMs(hs.track.overallBestLapSec, bFmt,
                                  sizeof(bFmt));
        snprintf(bestBuf, sizeof(bestBuf), "%s %s", isEs ? "MEJ" : "BEST",
                 bFmt);
      } else {
        snprintf(bestBuf, sizeof(bestBuf), "%s --:--.--",
                 isEs ? "MEJ" : "BEST");
      }
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, bestBuf, rw - 20),
                    bestBuf, rx + 12, 332, emCol, cardBg, 0);
      char vmBuf[32];
      snprintf(
          vmBuf, sizeof(vmBuf), "VMIN %.0f · VMAX %.0f",
          hs.track.vminKph > 0.0f ? fmtSpeed(hs.track.vminKph, hs.unitsImperial)
                                  : 0.0f,
          hs.track.vmaxKph > 0.0f ? fmtSpeed(hs.track.vmaxKph, hs.unitsImperial)
                                  : 0.0f);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, vmBuf, rw - 20), vmBuf,
                    rx + 12, 360, grayCol, cardBg, 0);
    }

    s_vpCache.v2BestKey = curV2BestKey;
  }

  // --------------------------------------------------------------------------
  // 4. BOTTOM ACTION BAR (y=394..444)
  // --------------------------------------------------------------------------
  const uint32_t curV2FootKey =
      (inStagesMenu ? 1U : 0U) | (hs.trackReverseDir ? 2U : 0U) |
      ((hs.runState == STATE_IDLE || hs.runState == STATE_FINISHED) ? 4U : 0U) |
      ((uint32_t)lang << 4) | (ng ? 0x100U : 0U);
  if (!v2Partial || curV2FootKey != s_vpCache.v2FootKey) {
    if (outBottomDirty)
      *outBottomDirty = true;
    if (inStagesMenu) {
      canvas.fillRoundRect(10, 394, 136, 50, 8, cardBg);
      canvas.drawRoundRect(10, 394, 136, 50, 8, borderCol);
      const char *bkLbl = isEs ? "< TRAMOS" : "< STAGES";
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, bkLbl, 124), bkLbl, 78,
                    410, whiteCol, cardBg, 1);

      canvas.fillRoundRect(154, 394, 136, 50, 8, cardBg);
      canvas.drawRoundRect(154, 394, 136, 50, 8, cyCol);
      const char *trkBtnLbl = isEs ? "PISTAS" : "TRACKS";
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, trkBtnLbl, 124),
                    trkBtnLbl, 222, 410, cyCol, cardBg, 1);

      canvas.fillRoundRect(298, 394, 136, 50, 8, cardBg);
      canvas.drawRoundRect(298, 394, 136, 50, 8, amCol);
      const char *drvBtnLbl = isEs ? "PILOTO" : "DRIVER";
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, drvBtnLbl, 124),
                    drvBtnLbl, 366, 410, amCol, cardBg, 1);

      const uint16_t dirCol =
          hs.trackReverseDir ? hudCol(COLOR_PURPLE, ng) : emCol;
      const uint16_t dirBg =
          hs.trackReverseDir ? hudCol(COLOR_PURPLE_BG, ng) : cardBg;
      canvas.fillRoundRect(442, 394, 148, 50, 8, dirBg);
      canvas.drawRoundRect(442, 394, 148, 50, 8, dirCol);
      const char *dirLbl = hs.trackReverseDir ? (isEs ? "INV. 180" : "REV 180")
                                              : (isEs ? "NORMAL" : "FWD DIR");
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, dirLbl, 136), dirLbl,
                    516, 410, dirCol, dirBg, 1);
    } else {
      canvas.fillRoundRect(10, 394, 186, 50, 8, cardBg);
      canvas.drawRoundRect(10, 394, 186, 50, 8, cyCol);
      const char *trkBtnLbl = isEs ? "PISTAS" : "TRACKS";
      hudDrawAaText(canvas, FONT_UI_MD, trkBtnLbl, 103, 410, cyCol, cardBg, 1);

      canvas.fillRoundRect(204, 394, 186, 50, 8, cardBg);
      canvas.drawRoundRect(204, 394, 186, 50, 8, amCol);
      const char *drvBtnLbl = isEs ? "PILOTO" : "DRIVER";
      hudDrawAaText(canvas, FONT_UI_MD, drvBtnLbl, 297, 410, amCol, cardBg, 1);

      const bool canStart =
          (hs.runState == STATE_IDLE || hs.runState == STATE_FINISHED);
      uint16_t actFill = canStart ? emCol : cardBg;
      uint16_t actTxt = canStart ? COLOR_BG : whiteCol;
      const char *actLbl =
          canStart ? (isEs ? "INICIAR" : "START") : hudTr(STR_VIEW_NEXT, lang);
      canvas.fillRoundRect(398, 394, 192, 50, 8, actFill);
      canvas.drawRoundRect(398, 394, 192, 50, 8,
                           canStart ? whiteCol : borderCol);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, actLbl, 176), actLbl,
                    494, 410, actTxt, actFill, 1);
    }
    s_vpCache.v2FootKey = curV2FootKey;
  }
}

// ============================================================================
// FAST CACHED TABULAR NUMERAL RENDERER — HEIGHT+WIDTH FIT + HARD CLIPPING
// ============================================================================
static void getTabularCellWidths(const HudAaFont &f, int &digitCellW,
                                 int &punctCellW, int &signCellW) {
  static const HudAaFont *s_cachedFont = nullptr;
  static int s_dW = 0, s_pW = 0, s_sW = 0;
  if (s_cachedFont != &f) {
    int maxW = 0;
    for (char d = '0'; d <= '9'; d++) {
      char tmp[2] = {d, '\0'};
      int w = hudTextWidth(f, tmp);
      if (w > maxW)
        maxW = w;
    }
    s_dW = maxW + 1;
    s_pW = max(6, (maxW * 2) / 5);
    s_sW = max(8, (maxW * 3) / 4);
    s_cachedFont = &f;
  }
  digitCellW = s_dW;
  punctCellW = s_pW;
  signCellW = s_sW;
}

static int measureTabularWidth(const HudAaFont &f, const char *str) {
  if (!str || !str[0])
    return 0;
  int dW = 0, pW = 0, sW = 0;
  getTabularCellWidths(f, dW, pW, sW);
  int totalW = 0;
  for (const char *p = str; *p; ++p) {
    const char ch = *p;
    if (ch >= '0' && ch <= '9')
      totalW += dW;
    else if (ch == ':' || ch == '.' || ch == ',')
      totalW += pW;
    else if (ch == '+' || ch == '-' || ch == ' ')
      totalW += sW;
    else {
      char tmp[2] = {ch, '\0'};
      totalW += hudTextWidth(f, tmp) + 1;
    }
  }
  return totalW;
}

const HudAaFont &pickTabularNumFont(const char *str, int maxW, int maxH,
                                           const HudAaFont *const *fonts,
                                           int count) {
  for (int i = 0; i < count; i++) {
    const HudAaFont &f = *fonts[i];
    if ((int)f.capHeight <= maxH && measureTabularWidth(f, str) <= maxW) {
      return f;
    }
  }
  return *fonts[count - 1];
}

void drawTabularNumText(LGFX_Sprite &c, const HudAaFont &f,
                               const char *str, int cx, int y, uint16_t fg,
                               uint16_t bg, int clipX, int clipY,
                               int clipW, int clipH) {
  if (!str || !str[0])
    return;
  int dW = 0, pW = 0, sW = 0;
  getTabularCellWidths(f, dW, pW, sW);
  const int totalW = measureTabularWidth(f, str);
  int curX = cx - totalW / 2;
  const bool useClip = (clipW > 0 && clipH > 0);
  if (useClip) {
    c.setClipRect(clipX, clipY, clipW, clipH);
  }
  for (const char *p = str; *p; ++p) {
    const char ch = *p;
    int cw = dW;
    if (ch >= '0' && ch <= '9')
      cw = dW;
    else if (ch == ':' || ch == '.' || ch == ',')
      cw = pW;
    else if (ch == '+' || ch == '-' || ch == ' ')
      cw = sW;
    else {
      char tmp[2] = {ch, '\0'};
      cw = hudTextWidth(f, tmp) + 1;
    }
    if (ch != ' ') {
      char tmp[2] = {ch, '\0'};
      hudDrawAaText(c, f, tmp, curX + cw / 2, y, fg, bg, 1);
    }
    curX += cw;
  }
  if (useClip) {
    c.clearClipRect();
  }
}

// ============================================================================
// UNIFIED TOP HEADER (SHARED IDENTICAL PIXELS ACROSS VIEW 0 DELTA & VIEW 1
// CRONO)
// ============================================================================
static uint32_t calcUnifiedHeaderKey(const HUDState &hs, const StageDef &st,
                                     const HudDisplayNote &preNote,
                                     bool holdOn) {
  const uint32_t nowMs = millis();
  const DriverProfile &drv =
      hs.drivers[hs.activeDriverIdx % MAX_DRIVER_PROFILES];
  uint32_t h = 2166136261UL;
  h = vpFnvMix(
      h,
      ((uint32_t)st.type) | ((uint32_t)hs.stageIdx << 4) |
          ((uint32_t)hs.uiLang << 8) | (hs.nightStageOn ? (1U << 10) : 0U) |
          (hs.gpsFixOk ? (1U << 11) : 0U) | (hs.demoSimOn ? (1U << 12) : 0U) |
          (hs.ubloxOnline ? (1U << 13) : 0U) |
          (hs.gnssBootProbeDone ? (1U << 14) : 0U) |
          (hs.drActive ? (1U << 15) : 0U) |
          ((uint32_t)hs.track.curLapFlag << 16) |
          (hs.track.pitLimiterOn ? (1U << 20) : 0U) |
          (holdOn ? (1U << 21) : 0U) |
          ((hs.track.beatingOverallBest || hs.track.overallBadgeTimerSec > 0.0f)
               ? (1U << 22)
               : 0U) |
          (hs.cam.recording ? (1U << 23) : 0U) |
          (s_handoverPromptActive ? (1U << 24) : 0U));
  h = vpFnvMix(h, ((uint32_t)hs.satsUsed) | ((uint32_t)hs.satsTracked << 8) |
                      ((uint32_t)hs.lapNum << 16) |
                      ((uint32_t)hs.activeStintNum << 24));
  h = vpFnvMix(h, ((uint32_t)hs.battPct) | (hs.isCharging ? 0x100U : 0U) |
                      (hs.vbusPresent ? 0x200U : 0U) |
                      ((uint32_t)hs.activeDriverIdx << 12) |
                      ((uint32_t)hs.track.projRankPos << 16) |
                      ((uint32_t)(uint8_t)hs.track.projRankDelta << 20) |
                      ((uint32_t)hs.deltaTargetMode << 28));
  h = vpFnvStr(h, hs.track.activeRivalTag, 4);
  if (hs.cam.recording ||
      (!hs.ubloxOnline && hs.gnssBootProbeDone && !hs.demoSimOn)) {
    h = vpFnvMix(h, (uint32_t)((nowMs / 600UL) & 1UL) | 0xA000U);
  }
  h = vpFnvStr(h, drv.tag, 4);
  h = vpFnvStr(h, hs.activeTrackName, 24);
  h = vpFnvStr(h, st.name, 24);
  if (isHillClimbActive(hs, st)) {
    h = vpFnvMix(
        h, 0x48430001UL ^
               ((uint32_t)(int16_t)lroundf(s_hcGradePct * 2.0f) & 0xFFFFU) ^
               ((uint32_t)(int16_t)lroundf(s_hcClimbGainM) << 16));
    h = vpFnvMix(h, (uint32_t)lroundf(hs.distMeters / 10.0f) ^
                        (hs.unitsImperial ? 0x80000000U : 0U));
  } else if (st.type == TYPE_RALLY) {
    h = vpFnvStr(h, preNote.grade, 12);
    h = vpFnvStr(h, preNote.dir, 12);
    h = vpFnvStr(h, preNote.sev, 8);
    h = vpFnvStr(h, preNote.mod, 48);
  }
  return h;
}

static void drawUnifiedDrivingHeader(const HUDState &hs, const StageDef &st,
                                     const HudDisplayNote &preNote,
                                     bool holdOn) {
  const bool ng = hs.nightStageOn;
  const UiLang lang = hs.uiLang;
  const bool isEs = (lang == LANG_ES);
  const uint32_t nowMs = millis();

  // Unified true-black header bar y=18..76 (identical on Delta & Crono)
  canvas.fillRect(0, 18, SCREEN_WIDTH, 58, hudCol(PAL_BG, ng));
  canvas.fillRect(0, 75, SCREEN_WIDTH, 2, hudCol(PAL_BORDER, ng));

  // FAR-RIGHT SLOT 2: GNSS / FIX PILL (Single Source of Truth)
  int rx = 588;
  const int pillY = 30;
  const int pillH = 32;
  {
    const bool gnssHwFail =
        (!hs.ubloxOnline && hs.gnssBootProbeDone && !hs.demoSimOn);
    const uint8_t satsLocked =
        hs.demoSimOn ? (hs.satsUsed > 0 ? hs.satsUsed : 18) : hs.satsUsed;
    const uint8_t satsInView = hs.demoSimOn
                                   ? max<uint8_t>(satsLocked, 18)
                                   : max<uint8_t>(hs.satsTracked, hs.satsUsed);
    const bool fixReady = hs.demoSimOn || (hs.gpsFixOk && satsLocked >= 6);
    const bool acquiring =
        !gnssHwFail && !fixReady && (satsInView > 0 || hs.drActive);

    char satTxt[16];
    uint16_t gBg = hudCol(PAL_SURFACE, ng);
    uint16_t gBrd = hudCol(PAL_BORDER, ng);
    uint16_t gFg = hudCol(PAL_MUTED, ng);
    bool solidErr = false;

    if (gnssHwFail) {
      snprintf(satTxt, sizeof(satTxt), "GNSS ERR");
      gBg = hudCol(PAL_RED, ng);
      gBrd = hudCol(PAL_PRIMARY, ng);
      gFg = hudCol(PAL_PRIMARY, ng);
      solidErr = true;
    } else if (fixReady) {
      snprintf(satTxt, sizeof(satTxt), "%u", (unsigned)satsLocked);
      gBg = hudCol(PAL_SURFACE, ng);
      gBrd = hudCol(PAL_BORDER, ng);
      gFg = hudCol(PAL_MUTED, ng);
    } else if (acquiring) {
      if (hs.drActive) {
        snprintf(satTxt, sizeof(satTxt), "DR");
      } else {
        snprintf(satTxt, sizeof(satTxt), "SAT %u/6", (unsigned)satsLocked);
      }
      gBg = hudCol(PAL_SURFACE, ng);
      gBrd = hudCol(PAL_AMBER, ng);
      gFg = hudCol(PAL_AMBER, ng);
    } else {
      snprintf(satTxt, sizeof(satTxt), isEs ? "SIN GPS" : "NO GPS");
      gBg = hudCol(PAL_RED, ng);
      gBrd = hudCol(PAL_RED, ng);
      gFg = hudCol(PAL_PRIMARY, ng);
      solidErr = true;
    }

    const int iconArea = solidErr ? 10 : 24;
    const int txtW = hudTextWidth(FONT_UI_MD, satTxt);
    const int gw = max(68, iconArea + txtW + 10);
    const int gx = rx - gw;
    canvas.fillRoundRect(gx, pillY, gw, pillH, 6, gBg);
    canvas.drawRoundRect(gx, pillY, gw, pillH, 6, gBrd);
    if (!solidErr) {
      const int sx = gx + 13;
      const int sy = pillY + pillH / 2;
      canvas.drawCircle(sx, sy, 5, gFg);
      canvas.fillCircle(sx, sy, 2, gFg);
      canvas.drawFastHLine(sx - 7, sy, 2, gFg);
      canvas.drawFastHLine(sx + 6, sy, 2, gFg);
      canvas.drawFastVLine(sx, sy - 7, 2, gFg);
      canvas.drawFastVLine(sx, sy + 6, 2, gFg);
      hudDrawAaText(canvas, FONT_UI_MD, satTxt, gx + 25,
                    pillY + (pillH - (int)FONT_UI_MD.capHeight) / 2, gFg, gBg,
                    0);
    } else {
      const HudAaFont &ef = hudPickFitFont(FONT_UI_MD, satTxt, gw - 10);
      hudDrawAaText(canvas, ef, satTxt, gx + gw / 2,
                    pillY + (pillH - (int)ef.capHeight) / 2, gFg, gBg, 1);
    }
    setSatBadgeHitRect((int16_t)gx, (int16_t)pillY, (int16_t)gw,
                       (int16_t)pillH);
    rx = gx - 8;
  }

  // SLOT 1 (CONDITIONAL): SESSION STATE PILL (OUTLAP / INLAP / PIT / INVALID /
  // OVERALL)
  {
    const char *stTxt = nullptr;
    uint16_t stBg = PAL_SURFACE;
    uint16_t stFg = PAL_PRIMARY;
    if (st.type == TYPE_TRACK && hs.track.pitLimiterOn) {
      stTxt = "PIT";
      stBg = PAL_PURPLE;
      stFg = PAL_PRIMARY;
    } else if (st.type == TYPE_TRACK && !holdOn &&
               hs.track.curLapFlag == LAP_OUTLAP) {
      stTxt = "OUTLAP";
      stBg = PAL_AMBER;
      stFg = PAL_BG;
    } else if (st.type == TYPE_TRACK && !holdOn &&
               hs.track.curLapFlag == LAP_INLAP) {
      stTxt = "INLAP";
      stBg = PAL_AMBER;
      stFg = PAL_BG;
    } else if (st.type == TYPE_TRACK && !holdOn &&
               hs.track.curLapFlag == LAP_INVALID) {
      stTxt = isEs ? "INVÁL." : "INVALID";
      stBg = PAL_RED;
      stFg = PAL_PRIMARY;
    } else if (st.type == TYPE_TRACK &&
               (hs.track.beatingOverallBest ||
                hs.track.overallBadgeTimerSec > 0.0f)) {
      stTxt = isEs ? "RÉCORD" : "OVERALL";
      stBg = PAL_PURPLE;
      stFg = PAL_PRIMARY;
    }
    if (stTxt) {
      const int tw = hudTextWidth(FONT_UI_MD, stTxt);
      const int sw = max(68, tw + 18);
      const int sx = rx - sw;
      const uint16_t bgC = hudCol(stBg, ng);
      const uint16_t fgC = hudCol(stFg, ng);
      canvas.fillRoundRect(sx, pillY, sw, pillH, 6, bgC);
      const HudAaFont &sf = hudPickFitFont(FONT_UI_MD, stTxt, sw - 10);
      hudDrawAaText(canvas, sf, stTxt, sx + sw / 2,
                    pillY + (pillH - (int)sf.capHeight) / 2, fgC, bgC, 1);
      rx = sx - 8;
    }
  }

  // Subtle REC or Low-Battery indicator only when active/urgent
  if (hs.cam.recording && rx > 360) {
    const bool blink = ((nowMs / 600UL) % 2UL) == 0;
    const int rw = 46;
    const int rx0 = rx - rw;
    const uint16_t rBg = hudCol(PAL_SURFACE, ng);
    canvas.fillRoundRect(rx0, pillY, rw, pillH, 6, rBg);
    canvas.drawRoundRect(rx0, pillY, rw, pillH, 6, hudCol(PAL_BORDER, ng));
    canvas.fillCircle(rx0 + 11, pillY + pillH / 2, 4,
                      hudCol(blink ? PAL_RED : PAL_MUTED, ng));
    hudDrawAaText(canvas, FONT_UI_SUB, "REC", rx0 + 19,
                  pillY + (pillH - (int)FONT_UI_SUB.capHeight) / 2,
                  hudCol(PAL_PRIMARY, ng), rBg, 0);
    rx = rx0 - 6;
  } else if (!hs.vbusPresent && hs.battPresent && hs.battPct <= 20 &&
             rx > 360) {
    char bTxt[10];
    snprintf(bTxt, sizeof(bTxt), "%u%%", (unsigned)hs.battPct);
    const int bw = 46;
    const int bx0 = rx - bw;
    const uint16_t bCol = hudCol(hs.battPct <= 10 ? PAL_RED : PAL_AMBER, ng);
    canvas.fillRoundRect(bx0, pillY, bw, pillH, 6, bCol);
    hudDrawAaText(canvas, FONT_UI_SUB, bTxt, bx0 + bw / 2,
                  pillY + (pillH - (int)FONT_UI_SUB.capHeight) / 2,
                  hs.battPct <= 10 ? hudCol(PAL_PRIMARY, ng) : PAL_BG, bCol, 1);
    rx = bx0 - 6;
  }

  // LIVE PROJECTED POSITION PILL (Track Mode: P1! / ^P2 / P3 when >=2 ranked)
  if (st.type == TYPE_TRACK && hs.track.projRankPos > 0 &&
      hs.track.totalRankedDrivers >= 2 && rx > 320) {
    char prTxt[12];
    if (hs.track.projRankPos == 1) {
      snprintf(prTxt, sizeof(prTxt), "P1!");
    } else if (hs.track.projRankDelta > 0) {
      snprintf(prTxt, sizeof(prTxt), "^P%u", (unsigned)hs.track.projRankPos);
    } else {
      snprintf(prTxt, sizeof(prTxt), "P%u", (unsigned)hs.track.projRankPos);
    }
    const int pw = constrain(hudTextWidth(FONT_UI_SUB, prTxt) + 18, 44, 68);
    const int px0 = rx - pw;
    const bool isP1 = (hs.track.projRankPos == 1);
    const bool climbing = (hs.track.projRankDelta > 0);
    const uint16_t prBg = hudCol(
        isP1 ? PAL_PURPLE : (climbing ? PAL_GREEN : PAL_SURFACE), ng);
    const uint16_t prFg =
        isP1 ? hudCol(PAL_PRIMARY, ng)
             : (climbing ? PAL_BG : hudCol(PAL_PRIMARY, ng));
    canvas.fillRoundRect(px0, pillY, pw, pillH, 6, prBg);
    if (!isP1 && !climbing) {
      canvas.drawRoundRect(px0, pillY, pw, pillH, 6, hudCol(PAL_BORDER, ng));
    }
    hudDrawAaText(canvas, FONT_UI_SUB, prTxt, px0 + pw / 2,
                  pillY + (pillH - (int)FONT_UI_SUB.capHeight) / 2, prFg, prBg,
                  1);
    rx = px0 - 6;
  }

  // FAR-LEFT SLOT: SIGNATURE-COLORED 3-LETTER DRIVER PILL (TRACK) OR RALLY/DRAG
  int titleStartX = 14;
  if (st.type == TYPE_TRACK) {
    const uint8_t dIdx = hs.activeDriverIdx % MAX_DRIVER_PROFILES;
    const DriverProfile &drv = hs.drivers[dIdx];
    char drvTag[4] = "DRV";
    if (drv.tag[0]) {
      strlcpy(drvTag, drv.tag, sizeof(drvTag));
    }
    const int px = 12, py = 24, pw = 96, ph = 44;
    const uint16_t pBg =
        hudCol(hud_pure::driverSignatureColor565(dIdx), ng);
    const uint16_t pFg = hud_pure::driverSignatureText565(dIdx);
    canvas.fillRoundRect(px, py, pw, ph, 8, pBg);
    if (s_handoverPromptActive && hs.speedKph < 10.0f) {
      const uint16_t hoBrd = hudCol(PAL_AMBER, ng);
      canvas.drawRoundRect(px - 2, py - 2, pw + 4, ph + 4, 10, hoBrd);
      canvas.drawRoundRect(px - 1, py - 1, pw + 2, ph + 2, 9, hoBrd);
    }
    const HudAaFont &df = hudPickFitFont(FONT_UI_XL, drvTag, pw - 16);
    hudDrawAaText(canvas, df, drvTag, px + pw / 2,
                  py + (ph - (int)df.capHeight) / 2, pFg, pBg, 1);
    titleStartX = px + pw + 12;
  } else if (isHillClimbActive(hs, st)) {
    // Live Road Grade % Pill (Green uphill, Amber steep >=8%, Cyan downhill)
    char grdTxt[14];
    snprintf(grdTxt, sizeof(grdTxt), "%+.1f%%", (double)s_hcGradePct);
    const bool isSteep = (s_hcGradePct >= 8.0f);
    const bool isUp = (s_hcGradePct >= 1.5f);
    const bool isDown = (s_hcGradePct <= -1.5f);
    const uint16_t gBgRaw =
        isSteep ? PAL_AMBER
                : (isUp ? PAL_GREEN : (isDown ? COLOR_CYAN : PAL_SURFACE));
    const uint16_t gFgRaw = (isSteep || isUp || isDown) ? PAL_BG : PAL_PRIMARY;
    const uint16_t gFill = hudCol(gBgRaw, ng);
    const int bw = constrain(hudTextWidth(FONT_UI_LG, grdTxt) + 22, 92, 124);
    canvas.fillRoundRect(12, 24, bw, 44, 8, gFill);
    if (!isSteep && !isUp && !isDown) {
      canvas.drawRoundRect(12, 24, bw, 44, 8, hudCol(PAL_BORDER, ng));
    }
    const HudAaFont &gf = hudPickFitFont(FONT_UI_LG, grdTxt, bw - 12);
    hudDrawAaText(canvas, gf, grdTxt, 12 + bw / 2, 46 - (int)gf.capHeight / 2,
                  hudCol(gFgRaw, ng), gFill, 1);
    titleStartX = 12 + bw + 12;
  } else {
    uint16_t sevCol = PAL_AMBER;
    if (st.type == TYPE_DRAG && hs.drag.falseStart)
      sevCol = PAL_RED;
    else if (st.type == TYPE_RALLY) {
      sevCol = (strcmp(preNote.sev, "RED") == 0)
                   ? PAL_RED
                   : ((strcmp(preNote.sev, "GREEN") == 0 ||
                       strcmp(preNote.sev, "EMERALD") == 0)
                          ? PAL_GREEN
                          : PAL_AMBER);
    }
    const char *badgeTxt =
        (st.type == TYPE_DRAG)
            ? (hs.drag.falseStart
                   ? hudTr(STR_FOUL, lang)
                   : (hs.stageIdx == 0 ? hudTr(STR_FREE, lang)
                                       : (st.lengthKm > 0.6f ? "1/2" : "1/4")))
            : preNote.grade;
    const int arrowPad = (st.type == TYPE_RALLY) ? 24 : 0;
    const int bw =
        constrain(hudTextWidth(FONT_UI_XL, badgeTxt) + arrowPad + 22, 76, 146);
    const uint16_t bFill = hudCol(sevCol, ng);
    canvas.fillRoundRect(12, 24, bw, 44, 8, bFill);
    if (st.type == TYPE_RALLY) {
      drawMiniTurnArrow(28, 46, preNote.dir, PAL_BG);
    }
    const HudAaFont &bf =
        hudPickFitFont(FONT_UI_XL, badgeTxt, bw - arrowPad - 8);
    hudDrawAaText(canvas, bf, badgeTxt, 12 + arrowPad + (bw - arrowPad) / 2,
                  46 - (int)bf.capHeight / 2, PAL_BG, bFill, 1);
    titleStartX = 12 + bw + 12;
  }

  // CENTER-LEFT: TRACK / STAGE TITLE + MUTED LAP/STINT (L04 · S2)
  const int titleMaxW = rx - titleStartX - 4;
  if (titleMaxW >= 40) {
    char topTitle[40] = "";
    char subMeta[36] = "";
    if (st.type == TYPE_TRACK) {
      strlcpy(topTitle, hs.activeTrackName[0] ? hs.activeTrackName : st.name,
              sizeof(topTitle));
      const bool showRivalTag =
          (hs.deltaTargetMode != (uint8_t)hud_pure::DELTA_TGT_OWN &&
           hs.track.activeRivalIdx < MAX_DRIVER_PROFILES &&
           hs.track.activeRivalIdx !=
               (hs.activeDriverIdx % MAX_DRIVER_PROFILES) &&
           hs.track.activeRivalTag[0] &&
           strcmp(hs.track.activeRivalTag, "---") != 0);
      if (showRivalTag) {
        snprintf(subMeta, sizeof(subMeta), "L%02u · VS %s",
                 (unsigned)max<uint16_t>(1, hs.lapNum),
                 hs.track.activeRivalTag);
      } else {
        snprintf(subMeta, sizeof(subMeta), "L%02u · S%u",
                 (unsigned)max<uint16_t>(1, hs.lapNum),
                 (unsigned)max<uint16_t>(1, hs.activeStintNum));
      }
    } else if (isHillClimbActive(hs, st)) {
      const bool hasTrkTitle = hs.activeTrackName[0] &&
                               strcmp(hs.activeTrackName, "FREE TRACK") != 0;
      strlcpy(topTitle,
              hasTrkTitle ? hs.activeTrackName
                          : (isEs ? "SUBIDA LIBRE" : "HILL CLIMB"),
              sizeof(topTitle));
      const float aScl = hs.unitsImperial ? 3.28084f : 1.0f;
      const float dScl = hs.unitsImperial ? 0.621371f : 1.0f;
      snprintf(subMeta, sizeof(subMeta), "%+d%s · %.2f/%.2f%s",
               (int)lroundf(s_hcClimbGainM * aScl),
               hs.unitsImperial ? "ft" : "m",
               (double)((hs.distMeters / 1000.0f) * dScl),
               (double)(st.lengthKm * dScl), hs.unitsImperial ? "mi" : "km");
    } else if (st.type == TYPE_RALLY) {
      strlcpy(topTitle,
              (preNote.mod && preNote.mod[0])
                  ? preNote.mod
                  : (hs.activeTrackName[0] ? hs.activeTrackName : st.name),
              sizeof(topTitle));
      if (hs.runState == STATE_RUNNING && preNote.hasRecceNotes) {
        snprintf(subMeta, sizeof(subMeta), "%dm",
                 ((int)roundf(preNote.distToNext / 5.0f)) * 5);
      }
    } else {
      strlcpy(topTitle, st.name, sizeof(topTitle));
    }

    canvas.setClipRect(titleStartX, 22, titleMaxW, 52);
    static const HudAaFont *const tFonts[] = {&FONT_UI_LG, &FONT_UI_MD,
                                              &FONT_UI_SM};
    const HudAaFont &tf = hudPickFitFont(topTitle, titleMaxW, tFonts, 3);
    if (subMeta[0]) {
      hudDrawAaText(canvas, tf, topTitle, titleStartX, 26,
                    hudCol(PAL_PRIMARY, ng), hudCol(PAL_BG, ng), 0);
      hudDrawAaText(canvas, FONT_UI_SUB, subMeta, titleStartX, 54,
                    hudCol(PAL_MUTED, ng), hudCol(PAL_BG, ng), 0);
    } else {
      hudDrawAaText(canvas, tf, topTitle, titleStartX,
                    47 - (int)tf.capHeight / 2, hudCol(PAL_PRIMARY, ng),
                    hudCol(PAL_BG, ng), 0);
    }
    canvas.clearClipRect();
  }
}

// ============================================================================
// PIT-LANE PRE-FLIGHT BAR (SITS IN IDLE HERO FOOTER y=244..284 — ZERO OVERLAP!)
// ============================================================================
bool shouldShowPitPreflight(const HUDState &hs, const StageDef &st) {
  if (hs.activeView > 1 || st.type == TYPE_DASH || hs.runState != STATE_IDLE ||
      hs.friendsModeLocked || hs.alarmPopupVisible || s_pitRecapOpen ||
      s_quickLegendOpen || s_mountPickerOpen || s_lapDebugOpen) {
    return false;
  }
  if (st.type == TYPE_TRACK && hs.track.lapHoldSec > 0.0f) {
    return false;
  }
  return s_preflightVisible;
}

static void drawPitPreflightBar(const HUDState &hs, const StageDef &st,
                                uint16_t clearBg) {
  (void)st;
  const bool ng = hs.nightStageOn;
  const bool isEs = (hs.uiLang == LANG_ES);
  const int y = 244, h = 42;

  canvas.fillRect(4, y - 3, SCREEN_WIDTH - 8, 46, clearBg);

  const uint8_t satsLocked =
      hs.demoSimOn ? (hs.satsUsed > 0 ? hs.satsUsed : 18) : hs.satsUsed;
  const bool gpsReady = hs.demoSimOn || (hs.gpsFixOk && satsLocked >= 6);
  const TrackGateSpec actTrk = TrackSessionManager::instance().getActiveTrack();
  const bool hasTrackGate =
      actTrk.sf.valid ||
      (hs.stageIdx < STAGE_COUNT && hs.customGateValid[hs.stageIdx]);
  const DriverProfile &drv =
      hs.drivers[hs.activeDriverIdx % MAX_DRIVER_PROFILES];

  const uint16_t surf = hudCol(PAL_SURFACE, ng);
  const uint16_t brdNeutral = hudCol(PAL_BORDER, ng);

  // Chip 1: 1-Tap TARE IMU Warning (if mount tilted >4 deg) OR GPS Ready
  char c1[24];
  if (s_imuRemountTiltWarn && hs.imuOnline && !hs.demoSimOn) {
    snprintf(c1, sizeof(c1), isEs ? "TARAR IMU %.0f°" : "TARE IMU %.0f°",
             (double)s_imuRemountTiltDeg);
    const uint16_t tBg = hudCol(COLOR_AMBER_BG, ng);
    const uint16_t tCol = hudCol(PAL_AMBER, ng);
    canvas.fillRoundRect(10, y, 178, h, 7, tBg);
    canvas.drawRoundRect(10, y, 178, h, 7, tCol);
    canvas.drawRoundRect(11, y + 1, 176, h - 2, 6, tCol);
    const HudAaFont &f1 = hudPickFitFont(FONT_UI_MD, c1, 166);
    hudDrawAaText(canvas, f1, c1, 99, y + (h - (int)f1.capHeight) / 2, tCol,
                  tBg, 1);
  } else {
    if (gpsReady) {
      snprintf(c1, sizeof(c1), "GPS OK (%u)", (unsigned)satsLocked);
    } else {
      snprintf(c1, sizeof(c1), "GPS %u/6", (unsigned)satsLocked);
    }
    const uint16_t c1Col = hudCol(gpsReady ? PAL_GREEN : PAL_AMBER, ng);
    canvas.fillRoundRect(10, y, 178, h, 7, surf);
    canvas.drawRoundRect(10, y, 178, h, 7, gpsReady ? brdNeutral : c1Col);
    const HudAaFont &f1 = hudPickFitFont(FONT_UI_MD, c1, 166);
    hudDrawAaText(canvas, f1, c1, 99, y + (h - (int)f1.capHeight) / 2, c1Col,
                  surf, 1);
  }

  // Chip 2: Track Detected or 1-Tap Set Start/Finish (x=196..396, w=200)
  char c2[28];
  uint16_t c2Brd = brdNeutral;
  uint16_t c2Fg = hudCol(PAL_PRIMARY, ng);
  if (hasTrackGate && hs.activeTrackName[0] &&
      strcmp(hs.activeTrackName, "FREE TRACK") != 0) {
    snprintf(c2, sizeof(c2), "%.16s", hs.activeTrackName);
  } else if (hasTrackGate) {
    snprintf(c2, sizeof(c2), isEs ? "META S/M OK" : "S/F READY");
  } else {
    snprintf(c2, sizeof(c2), isEs ? "FIJAR META" : "SET S/F");
    c2Brd = hudCol(PAL_AMBER, ng);
    c2Fg = hudCol(PAL_AMBER, ng);
  }
  canvas.fillRoundRect(196, y, 200, h, 7, surf);
  canvas.drawRoundRect(196, y, 200, h, 7, c2Brd);
  const HudAaFont &f2 = hudPickFitFont(FONT_UI_MD, c2, 188);
  hudDrawAaText(canvas, f2, c2, 296, y + (h - (int)f2.capHeight) / 2, c2Fg,
                surf, 1);

  // Chip 3: Active Driver Selector (signature-colored!) (x=404..590, w=186)
  char c3[20];
  if (s_handoverPromptActive) {
    snprintf(c3, sizeof(c3), "%s", isEs ? "CAMBIAR?" : "SWITCH?");
  } else {
    snprintf(c3, sizeof(c3), "%s: %s", isEs ? "PIL" : "DRV",
             drv.tag[0] ? drv.tag : "DRV");
  }
  const uint8_t pfDrvIdx = hs.activeDriverIdx % MAX_DRIVER_PROFILES;
  const uint16_t dBg =
      hudCol(hud_pure::driverSignatureColor565(pfDrvIdx), ng);
  const uint16_t dFg = hud_pure::driverSignatureText565(pfDrvIdx);
  canvas.fillRoundRect(404, y, 186, h, 7, dBg);
  if (s_handoverPromptActive) {
    canvas.drawRoundRect(404, y, 186, h, 7, hudCol(PAL_AMBER, ng));
    canvas.drawRoundRect(405, y + 1, 184, h - 2, 6, hudCol(PAL_AMBER, ng));
  }
  const HudAaFont &f3 = hudPickFitFont(FONT_UI_LG, c3, 172);
  hudDrawAaText(canvas, f3, c3, 497, y + (h - (int)f3.capHeight) / 2, dFg,
                dBg, 1);
}

static void computeLapTrackEdgeMetrics(const HUDState &hs,
                                       const TrackGateSpec &trk,
                                       LapTrackEdgeMetrics &out,
                                       bool wantPitDist = false) {
  struct LocalEdgePt {
    float xM;
    float yM;
    float hlM;
    float hrM;
  };
  struct LocalPitPt {
    float xM;
    float yM;
  };

  // PSRAM-cached pre-projected float track & pit polylines (rebuilt only on
  // track/revision change; eliminates per-frame software-double math on S3)
  static TrackShapePt *s_dbgShape = nullptr;
  static PitShapePt *s_dbgPit = nullptr;
  static LocalEdgePt *s_dbgLocal = nullptr;
  static LocalPitPt *s_dbgPitLocal = nullptr;
  static uint16_t s_dbgShapeN = 0;
  static uint16_t s_dbgPitN = 0;
  static double s_dbgRefLat = 0.0;
  static double s_dbgRefLon = 0.0;
  static float s_dbgKLonM = 111320.0f;
  static constexpr float s_dbgKLatM = 111132.0f;
  static char s_dbgTrackId[20] = "";
  static uint32_t s_dbgLastRev = 0xFFFFFFFFUL;
  static uint16_t s_dbgLastShapeCnt = 0xFFFFU;
  static uint16_t s_dbgLastPitCnt = 0xFFFFU;
  static int32_t s_dbgLastBestSeg = -1;

  // Lightweight result cache (avoids redundant rescans at 60Hz when car moved
  // <0.12m)
  static bool s_dbgCacheValid = false;
  static uint32_t s_dbgCacheMs = 0;
  static uint32_t s_dbgCacheRev = 0xFFFFFFFFUL;
  static float s_dbgCacheCarX = 0.0f;
  static float s_dbgCacheCarY = 0.0f;
  static uint8_t s_dbgCacheFlags = 0;
  static LapTrackEdgeMetrics s_dbgCacheOut = {};

  TrackSessionManager &tsm = TrackSessionManager::instance();
  const uint32_t liveRev = tsm.activeShapeRevision();
  const uint16_t liveShapeN = tsm.activeShapeCount();
  const uint16_t livePitN = tsm.activePitCount();
  if (!s_dbgShape) {
    s_dbgShape = (TrackShapePt *)ps_calloc(
        TrackSessionManager::MAX_TRACK_SHAPE_PTS, sizeof(TrackShapePt));
    if (!s_dbgShape) {
      s_dbgShape = (TrackShapePt *)calloc(
          TrackSessionManager::MAX_TRACK_SHAPE_PTS, sizeof(TrackShapePt));
    }
  }
  if (!s_dbgLocal) {
    s_dbgLocal = (LocalEdgePt *)ps_calloc(
        TrackSessionManager::MAX_TRACK_SHAPE_PTS, sizeof(LocalEdgePt));
    if (!s_dbgLocal) {
      s_dbgLocal = (LocalEdgePt *)calloc(
          TrackSessionManager::MAX_TRACK_SHAPE_PTS, sizeof(LocalEdgePt));
    }
  }
  if (!s_dbgPit) {
    s_dbgPit = (PitShapePt *)ps_calloc(TrackSessionManager::MAX_PIT_SHAPE_PTS,
                                       sizeof(PitShapePt));
    if (!s_dbgPit) {
      s_dbgPit = (PitShapePt *)calloc(TrackSessionManager::MAX_PIT_SHAPE_PTS,
                                      sizeof(PitShapePt));
    }
  }
  if (!s_dbgPitLocal) {
    s_dbgPitLocal = (LocalPitPt *)ps_calloc(
        TrackSessionManager::MAX_PIT_SHAPE_PTS, sizeof(LocalPitPt));
    if (!s_dbgPitLocal) {
      s_dbgPitLocal = (LocalPitPt *)calloc(
          TrackSessionManager::MAX_PIT_SHAPE_PTS, sizeof(LocalPitPt));
    }
  }

  if (strcmp(s_dbgTrackId, trk.id) != 0 || liveRev != s_dbgLastRev ||
      liveShapeN != s_dbgLastShapeCnt || livePitN != s_dbgLastPitCnt) {
    bool lockOk = true;
    bool pitLockOk = true;
    const uint16_t nextShapeN =
        (s_dbgShape && liveShapeN > 0)
            ? tsm.copyActiveTrackShape(s_dbgShape,
                                       TrackSessionManager::MAX_TRACK_SHAPE_PTS,
                                       nullptr, 0, &lockOk)
            : 0;
    const uint16_t nextPitN =
        (lockOk && s_dbgPit && livePitN > 0)
            ? tsm.copyActivePitPath(
                  s_dbgPit, TrackSessionManager::MAX_PIT_SHAPE_PTS, &pitLockOk)
            : 0;
    if (lockOk && pitLockOk) {
      strlcpy(s_dbgTrackId, trk.id, sizeof(s_dbgTrackId));
      s_dbgLastRev = liveRev;
      s_dbgLastShapeCnt = liveShapeN;
      s_dbgLastPitCnt = livePitN;
      s_dbgLastBestSeg = -1;
      s_dbgCacheValid = false;
      s_dbgShapeN = nextShapeN;
      s_dbgPitN = nextPitN;
      if (s_dbgShapeN >= 1 && s_dbgShape && s_dbgLocal) {
        s_dbgRefLat = (double)s_dbgShape[0].lat;
        s_dbgRefLon = (double)s_dbgShape[0].lon;
        s_dbgKLonM =
            111320.0f * max(0.15f, cosf((float)(s_dbgRefLat * DEG_TO_RAD)));
        const float defHW = max(2.0f, trk.defaultHalfWidthM);
        for (uint16_t i = 0; i < s_dbgShapeN; i++) {
          const TrackShapePt &p = s_dbgShape[i];
          s_dbgLocal[i].xM =
              (float)(((double)p.lon - s_dbgRefLon) * s_dbgKLonM);
          s_dbgLocal[i].yM =
              (float)(((double)p.lat - s_dbgRefLat) * s_dbgKLatM);
          s_dbgLocal[i].hlM =
              (p.halfLeftDm > 0) ? ((float)p.halfLeftDm * 0.1f) : defHW;
          s_dbgLocal[i].hrM =
              (p.halfRightDm > 0) ? ((float)p.halfRightDm * 0.1f) : defHW;
        }
        if (s_dbgPit && s_dbgPitLocal && s_dbgPitN > 0) {
          for (uint16_t i = 0; i < s_dbgPitN; i++) {
            s_dbgPitLocal[i].xM =
                (float)(((double)s_dbgPit[i].lon - s_dbgRefLon) * s_dbgKLonM);
            s_dbgPitLocal[i].yM =
                (float)(((double)s_dbgPit[i].lat - s_dbgRefLat) * s_dbgKLatM);
          }
        }
      }
    }
  }

  const bool useFusedPos =
      hs.poseFusedOk && !hs.demoSimOn &&
      !hud_pure::isNullIslandCoord(hs.fusedLat, hs.fusedLon);
  const double evalLat = useFusedPos ? hs.fusedLat : hs.gpsLat;
  const double evalLon = useFusedPos ? hs.fusedLon : hs.gpsLon;
  const bool validPos = (hs.gpsFixOk || hs.drActive || hs.demoSimOn) &&
                        !hud_pure::isNullIslandCoord(evalLat, evalLon);
  const float carX =
      validPos ? (float)((evalLon - s_dbgRefLon) * (double)s_dbgKLonM) : 0.0f;
  const float carY =
      validPos ? (float)((evalLat - s_dbgRefLat) * (double)s_dbgKLatM) : 0.0f;
  const uint8_t curFlags =
      ((uint8_t)hs.trackLimitStrictness & 0x0FU) |
      (hs.trackReverseDir ? 0x10U : 0U) | (wantPitDist ? 0x20U : 0U) |
      (validPos ? 0x40U : 0U) | (hs.track.inPitLane ? 0x80U : 0U);
  const uint32_t nowMs = millis();
  if (s_dbgCacheValid && s_dbgCacheRev == liveRev &&
      s_dbgCacheFlags == curFlags &&
      (!validPos ||
       (fabsf(carX - s_dbgCacheCarX) < 0.04f &&
        fabsf(carY - s_dbgCacheCarY) < 0.04f) ||
       ((nowMs - s_dbgCacheMs) < 12UL && fabsf(carX - s_dbgCacheCarX) < 0.15f &&
        fabsf(carY - s_dbgCacheCarY) < 0.15f))) {
    out = s_dbgCacheOut;
    return;
  }

  out = {};
  out.halfLeftM = max(3.0f, trk.defaultHalfWidthM);
  out.halfRightM = max(3.0f, trk.defaultHalfWidthM);
  if (hs.trackLimitStrictness == TRK_LIM_STRICT) {
    out.strictMarginM = 0.0f;
  } else if (hs.trackLimitStrictness == TRK_LIM_RELAXED) {
    out.strictMarginM = 3.5f;
  } else if (hs.trackLimitStrictness == TRK_LIM_OFF) {
    out.strictMarginM = 0.0f;
    out.limitsEnabled = false;
  } else {
    out.strictMarginM = 1.5f;
  }

  out.validPos = validPos;
  out.shapeCount = s_dbgShapeN;

  if (validPos && wantPitDist) {
    if (trk.sf.valid) {
      const double sfLat = 0.5 * (trk.sf.latA + trk.sf.latB);
      const double sfLon = 0.5 * (trk.sf.lonA + trk.sf.lonB);
      if (!hud_pure::isNullIslandCoord(sfLat, sfLon)) {
        out.sfDistM = hudGpsDistMeters(hs.gpsLat, hs.gpsLon, sfLat, sfLon);
        out.hasSfDist = true;
      }
    } else if (hs.stageIdx < STAGE_COUNT && hs.customGateValid[hs.stageIdx]) {
      out.sfDistM =
          hudGpsDistMeters(hs.gpsLat, hs.gpsLon, hs.customLat[hs.stageIdx],
                           hs.customLon[hs.stageIdx]);
      out.hasSfDist = true;
    }
  }

  if (!validPos) {
    s_dbgCacheValid = true;
    s_dbgCacheMs = nowMs;
    s_dbgCacheRev = liveRev;
    s_dbgCacheFlags = curFlags;
    s_dbgCacheOut = out;
    return;
  }

  if (s_dbgLocal && s_dbgShapeN >= 2) {
    out.hasTrackShape = true;
    const bool closeLoop = !trk.isStage && !trk.fin.valid && (s_dbgShapeN >= 3);
    const uint16_t segCount =
        closeLoop ? s_dbgShapeN : (uint16_t)(s_dbgShapeN - 1U);
    float bestD2 = 1e18f;
    int32_t bestSeg = 0;
    float bestT = 0.0f;
    float bestCross = 0.0f;

    auto evalSeg = [&](uint16_t i) {
      const LocalEdgePt &a = s_dbgLocal[i];
      const LocalEdgePt &b = s_dbgLocal[(i + 1U) % s_dbgShapeN];
      const float vx = b.xM - a.xM;
      const float vy = b.yM - a.yM;
      const float len2 = vx * vx + vy * vy;
      const float dx = carX - a.xM;
      const float dy = carY - a.yM;
      float t = 0.0f;
      if (len2 > 1e-4f) {
        t = constrain((dx * vx + dy * vy) / len2, 0.0f, 1.0f);
      }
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

    // Fast O(1) local window around last matched segment (33 float segs);
    // full-polyline fallback only on track load or >35m jump.
    if (s_dbgLastBestSeg >= 0 && s_dbgLastBestSeg < (int32_t)segCount &&
        segCount > 40U) {
      for (int32_t off = -16; off <= 16; off++) {
        int32_t idx = s_dbgLastBestSeg + off;
        if (closeLoop) {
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
    s_dbgLastBestSeg = bestSeg;

    const float dist = sqrtf(bestD2);
    const LocalEdgePt &ba = s_dbgLocal[(uint16_t)bestSeg];
    const LocalEdgePt &bb = s_dbgLocal[((uint16_t)bestSeg + 1U) % s_dbgShapeN];
    float signedRight = (bestCross < 0.0f) ? dist : -dist;
    float hl = ba.hlM + bestT * (bb.hlM - ba.hlM);
    float hr = ba.hrM + bestT * (bb.hrM - ba.hrM);
    if (hs.trackReverseDir) {
      signedRight = -signedRight;
      const float tmp = hl;
      hl = hr;
      hr = tmp;
    }
    const float bestHL = max(2.0f, hl);
    const float bestHR = max(2.0f, hr);

    out.centerDistM = dist;
    out.signedOffsetM = signedRight;
    out.halfLeftM = bestHL;
    out.halfRightM = bestHR;
    out.distToLeftEdgeM = bestHL + signedRight;
    out.distToRightEdgeM = bestHR - signedRight;
    if (out.distToLeftEdgeM <= out.distToRightEdgeM) {
      out.distToEdgeM = out.distToLeftEdgeM;
      out.nearSide = 'L';
    } else {
      out.distToEdgeM = out.distToRightEdgeM;
      out.nearSide = 'R';
    }
    const float hAccAllowM =
        hs.demoSimOn ? 0.0f : hud_pure::trackLimitHAccMarginM(hs.gnssRaw.hAccM);
    out.marginToPenaltyM = out.distToEdgeM + out.strictMarginM + hAccAllowM;
    out.isOffTrack = out.limitsEnabled && !hs.track.inPitLane &&
                     (out.marginToPenaltyM < 0.0f);
  }

  if (wantPitDist && s_dbgPitLocal && s_dbgPitN >= 2) {
    float bestPitD2 = 1e18f;
    for (uint16_t i = 0; i + 1U < s_dbgPitN; i++) {
      const float ax = s_dbgPitLocal[i].xM;
      const float ay = s_dbgPitLocal[i].yM;
      const float vx = s_dbgPitLocal[i + 1U].xM - ax;
      const float vy = s_dbgPitLocal[i + 1U].yM - ay;
      const float len2 = vx * vx + vy * vy;
      const float dx = carX - ax;
      const float dy = carY - ay;
      float t = 0.0f;
      if (len2 > 1e-4f) {
        t = constrain((dx * vx + dy * vy) / len2, 0.0f, 1.0f);
      }
      const float rx = dx - t * vx;
      const float ry = dy - t * vy;
      const float d2 = rx * rx + ry * ry;
      if (d2 < bestPitD2)
        bestPitD2 = d2;
    }
    out.pitDistM = sqrtf(bestPitD2);
    out.hasPitDist = true;
  }

  s_dbgCacheValid = true;
  s_dbgCacheMs = nowMs;
  s_dbgCacheRev = liveRev;
  s_dbgCacheCarX = carX;
  s_dbgCacheCarY = carY;
  s_dbgCacheFlags = curFlags;
  s_dbgCacheOut = out;
}

static void drawCompactHudTrackEdgeBar(const HUDState &hs,
                                       const LapTrackEdgeMetrics &edge,
                                       int topY, bool partialFrame, bool ng) {
  uint32_t curEdgeKey = 2166136261UL;
  curEdgeKey =
      vpFnvMix(curEdgeKey, (ng ? 1U : 0U) | (edge.isOffTrack ? 2U : 0U) |
                               (hs.track.inPitLane ? 4U : 0U) |
                               ((uint32_t)(uint8_t)edge.nearSide << 8) |
                               ((uint32_t)hs.trackLimitStrictness << 16));
  curEdgeKey = vpFnvMix(
      curEdgeKey,
      ((uint32_t)(int16_t)lroundf(edge.distToLeftEdgeM * 10.0f) & 0xFFFFU) |
          (((uint32_t)(int16_t)lroundf(edge.distToRightEdgeM * 10.0f) & 0xFFFFU)
           << 16));
  curEdgeKey = vpFnvMix(
      curEdgeKey,
      ((uint32_t)(int16_t)lroundf(edge.signedOffsetM * 10.0f) & 0xFFFFU) |
          (((uint32_t)(int16_t)lroundf(edge.distToEdgeM * 10.0f) & 0xFFFFU)
           << 16));
  curEdgeKey = vpFnvMix(
      curEdgeKey,
      ((uint32_t)(uint16_t)lroundf(edge.halfLeftM * 10.0f) & 0xFFFFU) |
          (((uint32_t)(uint16_t)lroundf(edge.halfRightM * 10.0f) & 0xFFFFU)
           << 16));

  if (partialFrame && curEdgeKey == s_vpCache.edgeKey) {
    return;
  }
  s_vpCache.edgeKey = curEdgeKey;

  const uint16_t bg = hudCol(PAL_BG, ng);
  const uint16_t surf = hudCol(PAL_SURFACE, ng);
  const uint16_t brd = hudCol(PAL_BORDER, ng);
  const uint16_t wht = hudCol(PAL_PRIMARY, ng);
  const uint16_t mut = hudCol(PAL_MUTED, ng);
  const uint16_t grn = hudCol(PAL_GREEN, ng);
  const uint16_t amb = hudCol(PAL_AMBER, ng);
  const uint16_t red = hudCol(PAL_RED, ng);
  const uint16_t purp = hudCol(PAL_PURPLE, ng);
  const uint16_t cyn = hudCol(COLOR_CYAN, ng);

  canvas.fillRect(0, topY, SCREEN_WIDTH, 30, bg);
  canvas.drawFastHLine(0, topY, SCREEN_WIDTH, brd);

  // Left white-line distance (x=10..96)
  char lTxt[20];
  snprintf(lTxt, sizeof(lTxt), "L %.1fm", (double)edge.distToLeftEdgeM);
  const uint16_t lCol = (edge.distToLeftEdgeM < 0.0f)
                            ? red
                            : ((edge.distToLeftEdgeM < 1.0f)
                                   ? amb
                                   : ((edge.nearSide == 'L') ? wht : cyn));
  const HudAaFont &lf = hudPickFitFont(FONT_UI_MD, lTxt, 86);
  hudDrawAaText(canvas, lf, lTxt, 10, topY + 1 + (28 - (int)lf.capHeight) / 2,
                lCol, bg, 0);

  // Center live corridor bar (x=102..386, w=284, h=20)
  const int bx = 102, by = topY + 5, bw = 284, bh = 20;
  const float spanL = edge.halfLeftM + max(3.0f, edge.strictMarginM + 1.5f);
  const float spanR = edge.halfRightM + max(3.0f, edge.strictMarginM + 1.5f);
  const float totalSpan = max(8.0f, spanL + spanR);
  auto offToX = [&](float offM) -> int {
    const float norm = constrain((offM + spanL) / totalSpan, 0.0f, 1.0f);
    return bx + (int)lroundf(norm * (float)bw);
  };
  const int xPenL = offToX(-(edge.halfLeftM + edge.strictMarginM));
  const int xEdgeL = offToX(-edge.halfLeftM);
  const int xCtr = offToX(0.0f);
  const int xEdgeR = offToX(+edge.halfRightM);
  const int xPenR = offToX(+(edge.halfRightM + edge.strictMarginM));

  canvas.fillRoundRect(bx, by, bw, bh, 4, hudCol(COLOR_RED_BG, ng));
  if (xPenR > xPenL) {
    canvas.fillRect(xPenL, by + 1, xPenR - xPenL, bh - 2,
                    hudCol(COLOR_AMBER_BG, ng));
  }
  if (xEdgeR > xEdgeL) {
    canvas.fillRect(xEdgeL, by + 1, xEdgeR - xEdgeL, bh - 2, bg);
  }
  canvas.drawRoundRect(bx, by, bw, bh, 4, brd);
  // Crisp white track edges + dashed center tick
  canvas.fillRect(xEdgeL - 1, by, 2, bh, wht);
  canvas.fillRect(xEdgeR - 1, by, 2, bh, wht);
  for (int dy = by + 3; dy < by + bh - 2; dy += 5) {
    canvas.drawFastVLine(xCtr, dy, 3, mut);
  }

  const uint16_t dotCol =
      hs.track.inPitLane
          ? purp
          : (edge.isOffTrack ? red : ((edge.distToEdgeM < 1.0f) ? amb : grn));
  const int carX = constrain(offToX(edge.signedOffsetM), bx + 8, bx + bw - 8);
  canvas.fillCircle(carX, by + bh / 2, 7, dotCol);
  canvas.drawCircle(carX, by + bh / 2, 8, wht);

  // Right white-line distance (x=392..478)
  char rTxt[20];
  snprintf(rTxt, sizeof(rTxt), "R %.1fm", (double)edge.distToRightEdgeM);
  const uint16_t rCol = (edge.distToRightEdgeM < 0.0f)
                            ? red
                            : ((edge.distToRightEdgeM < 1.0f)
                                   ? amb
                                   : ((edge.nearSide == 'R') ? wht : cyn));
  const HudAaFont &rf = hudPickFitFont(FONT_UI_MD, rTxt, 86);
  hudDrawAaText(canvas, rf, rTxt, 478, topY + 1 + (28 - (int)rf.capHeight) / 2,
                rCol, bg, 2);

  // Far-right nearest-edge peripheral pill (x=484..590, w=106, h=24)
  char pTxt[24];
  uint16_t pBg = surf;
  uint16_t pBrd = grn;
  uint16_t pFg = grn;
  if (hs.track.inPitLane) {
    snprintf(pTxt, sizeof(pTxt), "PIT LANE");
    pBg = purp;
    pBrd = wht;
    pFg = wht;
  } else if (edge.isOffTrack) {
    snprintf(pTxt, sizeof(pTxt), "OFF %.1f", (double)edge.distToEdgeM);
    pBg = red;
    pBrd = wht;
    pFg = wht;
  } else if (edge.distToEdgeM < 0.0f) {
    snprintf(pTxt, sizeof(pTxt), "%.1fm %c", (double)edge.distToEdgeM,
             edge.nearSide);
    pBg = amb;
    pBrd = wht;
    pFg = bg;
  } else if (edge.distToEdgeM < 1.0f) {
    snprintf(pTxt, sizeof(pTxt), "+%.1fm %c", (double)edge.distToEdgeM,
             edge.nearSide);
    pBg = amb;
    pBrd = amb;
    pFg = bg;
  } else {
    snprintf(pTxt, sizeof(pTxt), "+%.1fm %c", (double)edge.distToEdgeM,
             edge.nearSide);
    pBg = surf;
    pBrd = grn;
    pFg = grn;
  }
  canvas.fillRoundRect(484, topY + 3, 106, 24, 5, pBg);
  canvas.drawRoundRect(484, topY + 3, 106, 24, 5, pBrd);
  const HudAaFont &pf = hudPickFitFont(FONT_UI_SM, pTxt, 98);
  hudDrawAaText(canvas, pf, pTxt, 537, topY + 3 + (24 - (int)pf.capHeight) / 2,
                pFg, pBg, 1);
}

static void renderLapDebugOverlay(const HUDState &hs) {
  const bool ng = hs.nightStageOn;
  const bool isEs = (hs.uiLang == LANG_ES);
  const StageDef st = hudResolveStage(hs);
  const TrackGateSpec trk = TrackSessionManager::instance().getActiveTrack();
  const GnssRawDebugState &rg = hs.gnssRaw;
  const uint8_t page = (s_lapDebugPage & 1U);

  const uint16_t bg = hudCol(PAL_BG, ng);
  const uint16_t surf = hudCol(PAL_SURFACE, ng);
  const uint16_t brd = hudCol(PAL_BORDER, ng);
  const uint16_t wht = hudCol(PAL_PRIMARY, ng);
  const uint16_t mut = hudCol(PAL_MUTED, ng);
  const uint16_t grn = hudCol(PAL_GREEN, ng);
  const uint16_t purp = hudCol(PAL_PURPLE, ng);
  const uint16_t red = hudCol(PAL_RED, ng);
  const uint16_t amb = hudCol(PAL_AMBER, ng);
  const uint16_t cyn = hudCol(COLOR_CYAN, ng);

  canvas.fillScreen(bg);

  // --------------------------------------------------------------------------
  // HEADER BAR (y=0..46)
  // --------------------------------------------------------------------------
  canvas.fillRect(0, 0, SCREEN_WIDTH, 46, surf);
  canvas.drawFastHLine(0, 46, SCREEN_WIDTH, brd);

  char hdrBuf[36];
  const char *trkNm = (hs.stageIdx == 0 && hs.activeTrackName[0] &&
                       strcmp(hs.activeTrackName, "FREE TRACK") != 0)
                          ? hs.activeTrackName
                          : st.name;
  snprintf(hdrBuf, sizeof(hdrBuf), "L%u · %.12s", (unsigned)hs.lapNum,
           trkNm ? trkNm : "TRACK");
  const HudAaFont &hf = hudPickFitFont(FONT_UI_LG, hdrBuf, 196);
  hudDrawAaText(canvas, hf, hdrBuf, 10, (46 - (int)hf.capHeight) / 2, amb, surf,
                0);

  // Live Run / Lap Flag Pill (x=210..284)
  const char *stLbl = "IDLE";
  uint16_t stBg = hudCol(COLOR_DARK_GRAY, ng);
  uint16_t stFg = wht;
  if (hs.track.pitLimiterOn || hs.track.inPitLane) {
    stLbl = "PIT";
    stBg = purp;
  } else if (hs.runState == STATE_RUNNING) {
    if (hs.track.curLapFlag == LAP_INVALID) {
      stLbl = "INVAL";
      stBg = red;
    } else if (hs.track.curLapFlag == LAP_OUTLAP) {
      stLbl = "OUT";
      stBg = amb;
      stFg = bg;
    } else if (hs.track.curLapFlag == LAP_INLAP) {
      stLbl = "IN";
      stBg = amb;
      stFg = bg;
    } else {
      stLbl = "LIVE";
      stBg = grn;
      stFg = bg;
    }
  } else if (hs.runState == STATE_FINISHED) {
    stLbl = "FIN";
    stBg = cyn;
    stFg = bg;
  }
  canvas.fillRoundRect(210, 8, 72, 30, 5, stBg);
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, stLbl, 66), stLbl, 246,
                8 + (30 - (int)FONT_UI_SM.capHeight) / 2, stFg, stBg, 1);

  // Page Toggle Pill (x=288..404)
  const uint16_t pgBg = hudCol(page == 0 ? COLOR_AMBER_BG : COLOR_CYAN_BG, ng);
  const uint16_t pgCol = (page == 0) ? amb : cyn;
  canvas.fillRoundRect(288, 8, 116, 30, 5, pgBg);
  canvas.drawRoundRect(288, 8, 116, 30, 5, pgCol);
  const char *pgTxt = (page == 0) ? "P1/2 LAP >" : "< P2/2 GNSS";
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SM, pgTxt, 108), pgTxt, 346,
                8 + (30 - (int)FONT_UI_SM.capHeight) / 2, pgCol, pgBg, 1);

  // RAW GNSS Jump (x=410..492) & CLOSE (x=498..590)
  canvas.fillRoundRect(410, 8, 82, 30, 5, hudCol(COLOR_CYAN_BG, ng));
  canvas.drawRoundRect(410, 8, 82, 30, 5, cyn);
  hudDrawAaText(canvas, FONT_UI_SM, "RAW", 451,
                8 + (30 - (int)FONT_UI_SM.capHeight) / 2, cyn,
                hudCol(COLOR_CYAN_BG, ng), 1);

  canvas.fillRoundRect(498, 8, 92, 30, 5, hudCol(COLOR_RED_BG, ng));
  canvas.drawRoundRect(498, 8, 92, 30, 5, red);
  hudDrawAaText(canvas, FONT_UI_SM, isEs ? "CERRAR" : "CLOSE", 544,
                8 + (30 - (int)FONT_UI_SM.capHeight) / 2, wht,
                hudCol(COLOR_RED_BG, ng), 1);

  static const HudAaFont *const kBigNumFonts[] = {&FONT_NUM_LG, &FONT_NUM_MD,
                                                  &FONT_NUM_SM, &FONT_UI_XL};
  static const HudAaFont *const kMedNumFonts[] = {&FONT_NUM_MD, &FONT_NUM_SM,
                                                  &FONT_UI_XL, &FONT_UI_LG};

  if (page == 0) {
    // ========================================================================
    // PAGE 1: BIG CHRONO + BIG DELTA + BIG TRACK EDGE & CORRIDOR
    // ========================================================================
    LapTrackEdgeMetrics edge = {};
    computeLapTrackEdgeMetrics(hs, trk, edge, true);

    // ROW 1 (y=52..192, h=140): CHRONO (Left) | DELTA (Right)
    canvas.fillRoundRect(10, 52, 286, 140, 8, surf);
    canvas.drawRoundRect(10, 52, 286, 140, 8, brd);

    char chronoStr[20], predStr[20];
    hud_pure::formatLapTimeMs(hs.elapsedSec, chronoStr, sizeof(chronoStr));
    if (hs.track.predLapSec > 1.0f) {
      hud_pure::formatLapTimeMs(hs.track.predLapSec, predStr, sizeof(predStr));
    } else {
      snprintf(predStr, sizeof(predStr), "--:--.--");
    }

    hudDrawAaText(canvas, FONT_UI_MD, "CHRONO", 18, 60, mut, surf, 0);
    const int curSecNum = constrain((int)hs.track.lastCrossedIdx + 2, 1, 3);
    char secDistStr[28];
    snprintf(secDistStr, sizeof(secDistStr), "S%d · %.0fm", curSecNum,
             (double)hs.distMeters);
    hudDrawAaText(canvas, FONT_UI_MD, secDistStr, 288, 60, cyn, surf, 2);

    const HudAaFont &cf = hudPickFitFont(chronoStr, 268, kBigNumFonts, 4);
    hudDrawAaText(canvas, cf, chronoStr, 153, 86 + (64 - (int)cf.capHeight) / 2,
                  wht, surf, 1);

    char cSub[48];
    if (edge.hasSfDist) {
      snprintf(cSub, sizeof(cSub), "PRD %s · SF %.0fm", predStr,
               (double)edge.sfDistM);
    } else {
      snprintf(cSub, sizeof(cSub), "PRD %s · SF --", predStr);
    }
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, cSub, 270), cSub, 153, 162,
                  cyn, surf, 1);

    // Right Card: DELTA
    const float pThresh = hudPurpleDeltaThresholdSec(hs, st.type);
    const bool dPurp = (hs.deltaSec <= -pThresh);
    const bool dGrn = (!dPurp && hs.deltaSec <= 0.0f);
    const uint16_t dCol = (!hs.gpsFixOk && !hs.demoSimOn)
                              ? mut
                              : (dPurp ? purp : (dGrn ? grn : red));
    canvas.fillRoundRect(304, 52, 286, 140, 8, surf);
    canvas.drawRoundRect(304, 52, 286, 140, 8, dCol);

    hudDrawAaText(canvas, FONT_UI_MD, "DELTA", 312, 60, mut, surf, 0);
    char rateStr[24];
    snprintf(rateStr, sizeof(rateStr), "%+.2fs/s", (double)hs.deltaRateSps);
    hudDrawAaText(canvas, FONT_UI_MD, rateStr, 582, 60,
                  hs.deltaRateSps <= 0.0f ? grn : red, surf, 2);

    char deltaStr[20];
    if (hs.gpsFixOk || hs.demoSimOn) {
      snprintf(deltaStr, sizeof(deltaStr), "%+.2fs", (double)hs.deltaSec);
    } else {
      snprintf(deltaStr, sizeof(deltaStr), "--.--s");
    }
    const HudAaFont &df = hudPickFitFont(deltaStr, 268, kBigNumFonts, 4);
    hudDrawAaText(canvas, df, deltaStr, 447, 86 + (64 - (int)df.capHeight) / 2,
                  dCol, surf, 1);

    char dSub[48];
    snprintf(dSub, sizeof(dSub), "SPD %.0f %s · SAT %u · HD %.1f",
             (double)fmtSpeed(hs.speedKph, hs.unitsImperial),
             speedUnitStr(hs.unitsImperial), (unsigned)hs.satsUsed,
             (double)hs.hdop);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, dSub, 270), dSub, 447, 162,
                  wht, surf, 1);

    // ROW 2 (y=200..394, h=194): BIG TRACK EDGE & CORRIDOR BAR
    const uint16_t edgeCardBrd =
        (!edge.hasTrackShape || !edge.validPos)
            ? brd
            : (edge.isOffTrack ? red : ((edge.distToEdgeM < 1.0f) ? amb : grn));
    canvas.fillRoundRect(10, 200, 580, 194, 8, surf);
    canvas.drawRoundRect(10, 200, 580, 194, 8, edgeCardBrd);

    const char *limModeStr =
        (hs.trackLimitStrictness == TRK_LIM_STRICT)
            ? "STRICT +0.0m"
            : ((hs.trackLimitStrictness == TRK_LIM_RELAXED)
                   ? "RELAX +3.5m"
                   : ((hs.trackLimitStrictness == TRK_LIM_OFF) ? "LIMITS OFF"
                                                               : "STD +1.5m"));
    char eHdr[48];
    snprintf(eHdr, sizeof(eHdr), "TRACK EDGE · %s", limModeStr);
    hudDrawAaText(canvas, FONT_UI_MD, eHdr, 18, 208, mut, surf, 0);

    const char *edgeBadge = "NO SHAPE";
    uint16_t eBadgeBg = hudCol(COLOR_DARK_GRAY, ng);
    uint16_t eBadgeFg = wht;
    if (hs.track.inPitLane) {
      edgeBadge = "IN PIT";
      eBadgeBg = purp;
    } else if (!edge.validPos) {
      edgeBadge = "NO GPS";
      eBadgeBg = amb;
      eBadgeFg = bg;
    } else if (edge.hasTrackShape) {
      if (edge.isOffTrack) {
        edgeBadge = "OFF TRACK";
        eBadgeBg = red;
      } else if (edge.distToEdgeM < 0.0f) {
        edgeBadge = "ON KERB";
        eBadgeBg = amb;
        eBadgeFg = bg;
      } else if (edge.distToEdgeM < 1.0f) {
        edgeBadge = "NEAR EDGE";
        eBadgeBg = amb;
        eBadgeFg = bg;
      } else {
        edgeBadge = "ON TRACK";
        eBadgeBg = grn;
        eBadgeFg = bg;
      }
    }
    canvas.fillRoundRect(460, 206, 122, 26, 5, eBadgeBg);
    hudDrawAaText(canvas, FONT_UI_SM, edgeBadge, 521,
                  206 + (26 - (int)FONT_UI_SM.capHeight) / 2, eBadgeFg,
                  eBadgeBg, 1);

    if (edge.hasTrackShape && edge.validPos) {
      char mainEdge[24], ctrTxt[32], limTxt[32];
      snprintf(mainEdge, sizeof(mainEdge), "%+.2fm %c",
               (double)edge.distToEdgeM, edge.nearSide);
      const uint16_t eValCol =
          edge.isOffTrack ? red : ((edge.distToEdgeM < 1.0f) ? amb : grn);
      const HudAaFont &ef = hudPickFitFont(mainEdge, 310, kBigNumFonts, 4);
      hudDrawAaText(canvas, ef, mainEdge, 18,
                    236 + (62 - (int)ef.capHeight) / 2, eValCol, surf, 0);

      snprintf(ctrTxt, sizeof(ctrTxt), "CTR %.2fm %c", (double)edge.centerDistM,
               (edge.signedOffsetM < -0.05f)
                   ? 'L'
                   : ((edge.signedOffsetM > 0.05f) ? 'R' : 'C'));
      snprintf(limTxt, sizeof(limTxt), "LIM %+.2fm",
               (double)edge.marginToPenaltyM);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_XL, ctrTxt, 240), ctrTxt,
                    582, 240, wht, surf, 2);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_XL, limTxt, 240), limTxt,
                    582, 272, edge.isOffTrack ? red : cyn, surf, 2);

      // Thick Visual Cross-Track Corridor Bar (x=18..582, y=306..344)
      const int bx = 18, by = 306, bw = 564, bh = 38;
      const float spanL = edge.halfLeftM + max(3.5f, edge.strictMarginM + 2.0f);
      const float spanR =
          edge.halfRightM + max(3.5f, edge.strictMarginM + 2.0f);
      const float totalSpan = max(8.0f, spanL + spanR);
      auto offToX = [&](float offM) -> int {
        const float norm = constrain((offM + spanL) / totalSpan, 0.0f, 1.0f);
        return bx + (int)lroundf(norm * (float)bw);
      };
      const int xPenL = offToX(-(edge.halfLeftM + edge.strictMarginM));
      const int xEdgeL = offToX(-edge.halfLeftM);
      const int xCtr = offToX(0.0f);
      const int xEdgeR = offToX(+edge.halfRightM);
      const int xPenR = offToX(+(edge.halfRightM + edge.strictMarginM));

      canvas.fillRoundRect(bx, by, bw, bh, 5, hudCol(COLOR_RED_BG, ng));
      if (xPenR > xPenL) {
        canvas.fillRect(xPenL, by + 1, xPenR - xPenL, bh - 2,
                        hudCol(COLOR_AMBER_BG, ng));
      }
      if (xEdgeR > xEdgeL) {
        canvas.fillRect(xEdgeL, by + 1, xEdgeR - xEdgeL, bh - 2, bg);
      }
      canvas.drawRoundRect(bx, by, bw, bh, 5, brd);
      canvas.fillRect(xEdgeL - 1, by, 3, bh, wht);
      canvas.fillRect(xEdgeR - 1, by, 3, bh, wht);
      for (int dy = by + 4; dy < by + bh - 3; dy += 7) {
        canvas.drawFastVLine(xCtr, dy, 4, mut);
      }
      const int carX =
          constrain(offToX(edge.signedOffsetM), bx + 10, bx + bw - 10);
      canvas.fillCircle(carX, by + bh / 2, 11, eValCol);
      canvas.drawCircle(carX, by + bh / 2, 12, wht);

      char fL[24], fC[28], fR[24];
      snprintf(fL, sizeof(fL), "L %+.2fm", (double)edge.distToLeftEdgeM);
      if (edge.hasPitDist) {
        snprintf(fC, sizeof(fC), "PIT %.1fm", (double)edge.pitDistM);
      } else {
        snprintf(fC, sizeof(fC), "W %.1fm",
                 (double)(edge.halfLeftM + edge.halfRightM));
      }
      snprintf(fR, sizeof(fR), "R %+.2fm", (double)edge.distToRightEdgeM);
      hudDrawAaText(canvas, FONT_UI_LG, fL, 18, 356,
                    edge.distToLeftEdgeM < 0.0f ? red : cyn, surf, 0);
      hudDrawAaText(canvas, FONT_UI_LG, fC, 300, 356,
                    hs.track.inPitLane ? purp : mut, surf, 1);
      hudDrawAaText(canvas, FONT_UI_LG, fR, 582, 356,
                    edge.distToRightEdgeM < 0.0f ? red : cyn, surf, 2);
    } else {
      char noShapeMsg[64];
      if (!edge.validPos) {
        snprintf(noShapeMsg, sizeof(noShapeMsg),
                 isEs ? "ESPERANDO FIX GNSS..." : "WAITING FOR GNSS FIX...");
      } else if (edge.hasSfDist) {
        snprintf(noShapeMsg, sizeof(noShapeMsg), "NO TRACK SHAPE · S/F %.1fm",
                 (double)edge.sfDistM);
      } else {
        snprintf(noShapeMsg, sizeof(noShapeMsg),
                 isEs ? "SIN TRAZADO · ELIGE CIRCUITO"
                      : "NO TRACK SHAPE LOADED");
      }
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_XL, noShapeMsg, 556),
                    noShapeMsg, 300, 290, amb, surf, 1);
    }
  } else {
    // ========================================================================
    // PAGE 2: BIG HDOP + BIG SATS + BIG hAcc + CONSTELLATIONS + IMU/POWER
    // ========================================================================
    const char *fixTxt =
        hs.demoSimOn
            ? "SIM"
            : (hs.drActive
                   ? "DR"
                   : ((rg.fixType == 3) ? "3D"
                                        : ((rg.fixType == 2) ? "2D" : "NO")));
    const uint8_t hdTier =
        hud_pure::GnssJitterTracker::hdopQualityTier(hs.hdop);
    const uint16_t hdCol =
        (!hs.gpsFixOk && !hs.demoSimOn)
            ? red
            : ((hdTier == 0)
                   ? grn
                   : ((hdTier == 1) ? cyn : ((hdTier == 2) ? amb : red)));

    // ROW 1 (y=52..188, h=136): 3 Big GNSS KPI Cards (w=188 each)
    // Card 1: HDOP
    canvas.fillRoundRect(10, 52, 188, 136, 8, surf);
    canvas.drawRoundRect(10, 52, 188, 136, 8, hdCol);
    hudDrawAaText(canvas, FONT_UI_MD, "HDOP", 104, 60, mut, surf, 1);
    char hdStr[16], dopSub[32];
    snprintf(hdStr, sizeof(hdStr), "%.2f", (double)hs.hdop);
    const HudAaFont &hdf = hudPickFitFont(hdStr, 174, kBigNumFonts, 4);
    hudDrawAaText(canvas, hdf, hdStr, 104, 86 + (62 - (int)hdf.capHeight) / 2,
                  hdCol, surf, 1);
    snprintf(dopSub, sizeof(dopSub), "PD %.1f · VD %.1f", (double)rg.pdop,
             (double)rg.vdop);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, dopSub, 174), dopSub, 104,
                  158, wht, surf, 1);

    // Card 2: SATS
    const uint16_t satCol = (hs.gpsFixOk || hs.demoSimOn) ? grn : amb;
    canvas.fillRoundRect(206, 52, 188, 136, 8, surf);
    canvas.drawRoundRect(206, 52, 188, 136, 8, satCol);
    char satHdr[24], satVal[20], satSub[32];
    snprintf(satHdr, sizeof(satHdr), "SATS (%s)", fixTxt);
    hudDrawAaText(canvas, FONT_UI_MD, satHdr, 300, 60, mut, surf, 1);
    snprintf(satVal, sizeof(satVal), "%u/%u", (unsigned)hs.satsUsed,
             (unsigned)max<uint8_t>(hs.satsTracked, hs.satsUsed));
    const HudAaFont &svf = hudPickFitFont(satVal, 174, kBigNumFonts, 4);
    hudDrawAaText(canvas, svf, satVal, 300, 86 + (62 - (int)svf.capHeight) / 2,
                  satCol, surf, 1);
    snprintf(satSub, sizeof(satSub), "%.1fHz · CN %u", (double)rg.pvtHz,
             (unsigned)rg.cnoMax);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, satSub, 174), satSub, 300,
                  158, cyn, surf, 1);

    // Card 3: hAcc
    const uint16_t accCol =
        (!hs.gpsFixOk && !hs.demoSimOn)
            ? mut
            : ((rg.hAccM <= 1.5f) ? grn : ((rg.hAccM <= 3.5f) ? amb : red));
    canvas.fillRoundRect(402, 52, 188, 136, 8, surf);
    canvas.drawRoundRect(402, 52, 188, 136, 8, accCol);
    hudDrawAaText(canvas, FONT_UI_MD, "hAcc", 496, 60, mut, surf, 1);
    char accVal[20], accSub[32];
    snprintf(accVal, sizeof(accVal), "%.2fm", (double)rg.hAccM);
    const HudAaFont &avf = hudPickFitFont(accVal, 174, kMedNumFonts, 4);
    hudDrawAaText(canvas, avf, accVal, 496, 86 + (62 - (int)avf.capHeight) / 2,
                  accCol, surf, 1);
    snprintf(accSub, sizeof(accSub), "sAcc %.1fkph", (double)rg.sAccKph);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, accSub, 174), accSub, 496,
                  158, wht, surf, 1);

    // ROW 2 (y=196..292, h=96): CONSTELLATIONS & COORDS
    canvas.fillRoundRect(10, 196, 580, 96, 8, surf);
    canvas.drawRoundRect(10, 196, 580, 96, 8, brd);
    char conStr[64], posStr[72];
    snprintf(conStr, sizeof(conStr),
             "GPS %u/%u  GAL %u/%u  BDS %u/%u  GLO %u/%u", (unsigned)rg.gpsUsed,
             (unsigned)rg.gpsTrk, (unsigned)rg.galUsed, (unsigned)rg.galTrk,
             (unsigned)rg.bdsUsed, (unsigned)rg.bdsTrk, (unsigned)rg.gloUsed,
             (unsigned)rg.gloTrk);
    snprintf(posStr, sizeof(posStr), "%.5f, %.5f · %03.0fdeg · %.0fm · #%lu",
             hs.gpsLat, hs.gpsLon, (double)hs.gpsHeadingDeg, (double)hs.gpsAltM,
             (unsigned long)hs.gnssPvtCount);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_XL, conStr, 560), conStr, 300,
                  210, cyn, surf, 1);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, posStr, 560), posStr, 300,
                  254, wht, surf, 1);

    // ROW 3 (y=300..394, h=94): IMU & MOUNT (Left) | POWER & SYS (Right)
    canvas.fillRoundRect(10, 300, 286, 94, 8, surf);
    canvas.drawRoundRect(10, 300, 286, 94, 8, brd);
    float mntR = 0.0f, mntF = 0.0f;
    getCarMountOffsetsAtomic(mntR, mntF);
    char imuL1[40], imuL2[48];
    snprintf(imuL1, sizeof(imuL1), "LN %+.2fG  LT %+.2fG", (double)hs.longG,
             (double)hs.latG);
    snprintf(imuL2, sizeof(imuL2), "YAW %+.0f · MNT %+.1f/%+.1f",
             (double)hs.yawRateDps, (double)mntR, (double)mntF);
    hudDrawAaText(canvas, FONT_UI_SUB, "IMU & MOUNT", 18, 307, mut, surf, 0);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_LG, imuL1, 270), imuL1, 153,
                  330, wht, surf, 1);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, imuL2, 270), imuL2, 153,
                  364, cyn, surf, 1);

    canvas.fillRoundRect(304, 300, 286, 94, 8, surf);
    canvas.drawRoundRect(304, 300, 286, 94, 8, brd);
    char sysL1[40], sysL2[48];
    if (hs.evMode) {
      snprintf(sysL1, sizeof(sysL1), "EV %+.0fkW · BMP %.0f%%",
               (double)hs.evPowerKw, (double)(s_evImuFilter.bumpEnv * 100.0f));
    } else {
      snprintf(sysL1, sizeof(sysL1), "%u RPM · G%u · %dC", (unsigned)hs.rpm,
               (unsigned)hs.gear, (int)hs.ectC);
    }
    snprintf(sysL2, sizeof(sysL2), "BAT %u%% %.2fV · %.0fFPS",
             (unsigned)hs.battPct, (double)hs.battV, (double)hs.hudFps);
    hudDrawAaText(canvas, FONT_UI_SUB, hs.evMode ? "EV IMU & SYS" : "OBD & SYS",
                  312, 307, mut, surf, 0);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_LG, sysL1, 270), sysL1, 447,
                  330, hs.evMode ? grn : amb, surf, 1);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, sysL2, 270), sysL2, 447,
                  364, mut, surf, 1);
  }

  // --------------------------------------------------------------------------
  // BOTTOM PAGE SWITCH BAR (y=402..444)
  // --------------------------------------------------------------------------
  const uint16_t p0Bg = (page == 0) ? hudCol(COLOR_AMBER_BG, ng) : surf;
  const uint16_t p1Bg = (page == 1) ? hudCol(COLOR_CYAN_BG, ng) : surf;
  canvas.fillRoundRect(10, 402, 286, 42, 7, p0Bg);
  canvas.drawRoundRect(10, 402, 286, 42, 7, (page == 0) ? amb : brd);
  const char *f0Lbl = isEs ? "PÁG 1 · CRONO / BORDE" : "PAGE 1 · LAP / EDGE";
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, f0Lbl, 270), f0Lbl, 153,
                402 + (42 - (int)FONT_UI_MD.capHeight) / 2,
                (page == 0) ? amb : mut, p0Bg, 1);

  canvas.fillRoundRect(304, 402, 286, 42, 7, p1Bg);
  canvas.drawRoundRect(304, 402, 286, 42, 7, (page == 1) ? cyn : brd);
  const char *f1Lbl = isEs ? "PÁG 2 · GNSS / IMU" : "PAGE 2 · GNSS / IMU";
  hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, f1Lbl, 270), f1Lbl, 447,
                402 + (42 - (int)FONT_UI_MD.capHeight) / 2,
                (page == 1) ? cyn : mut, p1Bg, 1);
}

void handleLapDebugTapLocked(int16_t tx, int16_t ty) {
  if (ty <= 48) {
    if (tx >= 496) {
      s_lapDebugOpen = false;
      AudioEngine::instance().enqueueTone(1350, 18, 0.20f, 1, 0, false);
      return;
    }
    if (tx >= 408) {
      s_lapDebugOpen = false;
      S.gpsDebugOpen = true;
      S.gpsDebugTab = 0;
      AudioEngine::instance().enqueueTone(1650, 18, 0.20f, 1, 0, false);
      return;
    }
    if (tx >= 284) {
      s_lapDebugPage = (uint8_t)((s_lapDebugPage + 1U) & 1U);
      AudioEngine::instance().enqueueTone(1550, 18, 0.20f, 1, 0, false);
      return;
    }
  }
  if (ty >= 398) {
    s_lapDebugPage = (tx < 300) ? 0U : 1U;
    AudioEngine::instance().enqueueTone(1550, 18, 0.20f, 1, 0, false);
    return;
  }
  // Tapping anywhere in the body switches pages for effortless mid-lap use
  s_lapDebugPage = (uint8_t)((s_lapDebugPage + 1U) & 1U);
  AudioEngine::instance().enqueueTone(1550, 18, 0.20f, 1, 0, false);
}

static void fillHorizGradient565(LGFX_Sprite &c, int x, int y, int w, int h,
                                 uint16_t c0, uint16_t c1) {
  if (w <= 0 || h <= 0)
    return;
  if (w == 1 || c0 == c1) {
    c.fillRect(x, y, w, h, c0);
    return;
  }
  const int r0 = (c0 >> 11) & 0x1F;
  const int g0 = (c0 >> 5) & 0x3F;
  const int b0 = c0 & 0x1F;
  const int dr = ((c1 >> 11) & 0x1F) - r0;
  const int dg = ((c1 >> 5) & 0x3F) - g0;
  const int db = (c1 & 0x1F) - b0;
  const int denom = w - 1;
  for (int i = 0; i < w; i++) {
    const uint16_t col =
        (uint16_t)(((r0 + (dr * i) / denom) << 11) |
                   ((g0 + (dg * i) / denom) << 5) | (b0 + (db * i) / denom));
    c.drawFastVLine(x + i, y, h, col);
  }
}

void renderDisplayScene(const HUDState &hs,
                               const HudDisplayNote &preNote) {
  if (hs.powerPhase == PHASE_BOOT) {
    clearSatBadgeHitRect();
    s_vpCache.valid = false;
    renderBootPostScreen(hs, false);
    return;
  }
  // High-priority Modal Overlays
  if (hs.recce.active) {
    clearSatBadgeHitRect();
    s_vpCache.valid = false;
    RecceEngine::instance().renderOverlay(canvas, hs);
    return;
  }
  if (hs.bleOverlayOpen) {
    clearSatBadgeHitRect();
    s_vpCache.valid = false;
    renderBleOverlay(hs);
    return;
  }
  if (hs.gpsDebugOpen) {
    clearSatBadgeHitRect();
    s_vpCache.valid = false;
    renderGpsDebugOverlay(hs);
    return;
  }
  if (s_reassignPickerOpen) {
    clearSatBadgeHitRect();
    s_vpCache.valid = false;
    renderReassignDriverOverlay(hs);
    return;
  }
  if (hs.pitOverlayOpen) {
    clearSatBadgeHitRect();
    s_vpCache.valid = false;
    renderPitOverlay(hs);
    if (hs.alarmPopupVisible) {
      static VehicleSensorAlert s_pitAlerts[MAX_SENSOR_ALERTS];
      uint8_t alertCount = 0;
      evaluateVehicleSensorAlerts(hs, s_pitAlerts, alertCount);
      renderSensorAlarmPopup(hs, s_pitAlerts, alertCount);
    }
    return;
  }
  if (hs.timeslipOpen) {
    clearSatBadgeHitRect();
    s_vpCache.valid = false;
    DragTimer::renderTimeslipOverlay(canvas, hs);
    return;
  }
  if (s_lapDebugOpen) {
    clearSatBadgeHitRect();
    s_vpCache.valid = false;
    renderLapDebugOverlay(hs);
    return;
  }
  if (s_mountPickerOpen) {
    clearSatBadgeHitRect();
    s_vpCache.valid = false;
    renderCarMountPickerOverlay(hs);
    return;
  }
  if (s_quickLegendOpen) {
    clearSatBadgeHitRect();
    s_vpCache.valid = false;
    renderQuickLegendOverlay(hs);
    return;
  }
  if (hs.menuOpen) {
    clearSatBadgeHitRect();
    s_vpCache.valid = false;
    renderPaddockMenu(hs);
    return;
  }

  const StageDef st = hudResolveStage(hs);
  const bool ng = hs.nightStageOn;

  // Staging / Countdown Overlays
  const bool dragRedFoulTreeHold =
      (st.type == TYPE_DRAG && hs.runState == STATE_RUNNING &&
       hs.drag.falseStart && hs.drag.redLit &&
       DragTimer::instance().isRedFoulFlashActive(millis()));
  if (hs.runState == STATE_STAGING_COUNTDOWN || dragRedFoulTreeHold) {
    clearSatBadgeHitRect();
    s_vpCache.valid = false;
    canvas.fillScreen(COLOR_BG);
    if (st.type == TYPE_DRAG) {
      DragTimer::renderTreeOverlay(canvas, hs);
      return;
    }
    const UiLang lang = hs.uiLang;
    const bool isEs = (lang == LANG_ES);
    const bool hcCd = isHillClimbActive(hs, st);
    const char *cdTitle =
        (st.type == TYPE_TRACK)
            ? hudTr(STR_F1_TITLE, lang)
            : (hcCd ? (isEs ? "SALIDA SUBIDA 5s" : "HILL CLIMB START")
                    : hudTr(STR_WRC_TITLE, lang));
    const uint16_t cdAccCol = hudCol(
        (st.type == TYPE_TRACK) ? COLOR_RED
                                : (hcCd ? COLOR_EMERALD_BRIGHT : COLOR_AMBER),
        ng);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_XL, cdTitle, 576), cdTitle,
                  SCREEN_WIDTH / 2, 24, cdAccCol, COLOR_BG, 1);

    int podW = 76, podH = 98, podGap = 24;
    int startX = (SCREEN_WIDTH - (5 * podW + 4 * podGap)) / 2;
    int countVal = (int)ceilf(hs.wrcCountdownSec);
    float trackElapsed =
        max(0.0f, hs.track.f1StartDurationSec - hs.wrcCountdownSec);
    int litPods = (st.type == TYPE_TRACK)
                      ? constrain((int)floorf(trackElapsed), 0, 5)
                      : constrain(countVal, 0, 5);
    uint16_t litCol = hudCol(
        (st.type == TYPE_TRACK)
            ? COLOR_RED
            : (hcCd ? (countVal <= 2 ? COLOR_AMBER : COLOR_EMERALD_BRIGHT)
                    : COLOR_AMBER),
        ng);
    for (int p = 0; p < 5; p++) {
      int px = startX + p * (podW + podGap);
      canvas.fillRoundRect(px, 76, podW, podH, 10, hudCol(COLOR_DARK_GRAY, ng));
      canvas.drawRoundRect(px, 76, podW, podH, 10, hudCol(COLOR_BORDER, ng));
      uint16_t bulbCol = (p < litPods) ? litCol : hudCol(COLOR_PANEL, ng);
      canvas.fillCircle(px + podW / 2, 76 + podH / 2, 29, bulbCol);
      canvas.drawCircle(px + podW / 2, 76 + podH / 2, 30,
                        hudCol(COLOR_BORDER, ng));
    }

    char cdTxt[24];
    const char *sub = "";
    if (st.type == TYPE_TRACK) {
      snprintf(cdTxt, sizeof(cdTxt), "%d / 5", litPods);
      sub = (litPods >= 5) ? hudTr(STR_HOLD_LIGHTS_OUT, lang)
                           : hudTr(STR_LIGHTS_ARMING, lang);
      hudDrawAaText(canvas, FONT_NUM_XL, cdTxt, SCREEN_WIDTH / 2, 198,
                    hudCol(COLOR_RED, ng), COLOR_BG, 1);
    } else {
      snprintf(cdTxt, sizeof(cdTxt), "%d", constrain(countVal, 1, 5));
      sub = hcCd ? (isEs ? "ESPERA VERDE · SALIDA PARADA"
                         : "HOLD FOR GREEN · STANDING START")
                 : hudTr(STR_WRC_SUB, lang);
      hudDrawAaText(canvas, FONT_NUM_HERO, cdTxt, SCREEN_WIDTH / 2, 188,
                    cdAccCol, COLOR_BG, 1);
    }
    if (hs.speedKph > 4.0f && !hs.demoSimOn) {
      const char *jsTxt =
          (lang == LANG_ES) ? "¡SALIDA ANTICIPADA!" : "JUMP START!";
      uint16_t jsBg = hudCol(COLOR_RED_BG, ng);
      canvas.fillRoundRect(160, 278, 280, 36, 7, jsBg);
      canvas.drawRoundRect(160, 278, 280, 36, 7, hudCol(COLOR_RED, ng));
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, jsTxt, 260), jsTxt,
                    SCREEN_WIDTH / 2, 288, hudCol(COLOR_RED, ng), jsBg, 1);
    }
    hudDrawAaText(
        canvas, hudPickFitFont(FONT_UI_LG, sub, 576), sub, SCREEN_WIDTH / 2,
        326,
        hudCol(st.type == TYPE_TRACK && litPods >= 5 ? COLOR_RED : COLOR_GRAY,
               ng),
        COLOR_BG, 1);

    // Interactive Touch Launch & Abort Buttons (no physical buttons required)
    const char *launchLbl = hudTr(STR_LAUNCH_NOW, lang);
    const char *abortLbl = hudTr(STR_ABORT_COUNTDOWN, lang);
    uint16_t goBg = hudCol(COLOR_EMERALD_FILL, ng);
    canvas.fillRoundRect(14, 386, 278, 54, 8, goBg);
    canvas.drawRoundRect(14, 386, 278, 54, 8, hudCol(COLOR_EMERALD_BRIGHT, ng));
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, launchLbl, 260), launchLbl,
                  153, 404, COLOR_WHITE, goBg, 1);

    uint16_t abBg = hudCol(COLOR_PANEL, ng);
    canvas.fillRoundRect(308, 386, 278, 54, 8, abBg);
    canvas.drawRoundRect(308, 386, 278, 54, 8, hudCol(COLOR_RED, ng));
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, abortLbl, 260), abortLbl,
                  447, 404, hudCol(COLOR_RED, ng), abBg, 1);
    return;
  }

  static VehicleSensorAlert alerts[MAX_SENSOR_ALERTS];
  uint8_t alertCount = 0;
  evaluateVehicleSensorAlerts(hs, alerts, alertCount);

  const bool showPreflightNow = shouldShowPitPreflight(hs, st);
  const uint32_t ovNowMs = millis();
  const hud_pure::ChargePopupState ovChgSnap = hudGetChargePopupSnap();
  const bool hasOverlayNow =
      hs.alarmPopupVisible || hs.ignSleepActive || s_pitRecapOpen ||
      (hs.runState == STATE_FINISHED) ||
      (!HUD_TESTING_DISABLE_ERRORS && hs.storageFullWarn) ||
      hs.autoDetectTrackReady ||
      (hs.track.overtakeBannerSec > 0.0f) ||
      (hs.farFromTrackWarn && !hs.farFromTrackDismissed) || (alertCount > 0) ||
      (hs.toastText[0] && ovNowMs < hs.toastExpireMs) ||
      hudGetLapSyncMarkerSnapshot(ovNowMs, nullptr, 0) ||
      (!ovChgSnap.ledOnly && hud_pure::isChargePopupActive(ovChgSnap, ovNowMs)) ||
      (hs.activeHoldBtn >= 0) || (hs.friendsUnlockHoldMs >= 1500UL) ||
      (hs.activeView == 1 && st.type == TYPE_TRACK &&
       hs.track.brakeBoardActive);

  // Real-time compact Track-Edge strip state for Views 0 & 1 (when near a
  // circuit with a loaded shape polyline and valid GNSS/DR fix)
  LapTrackEdgeMetrics hudEdge = {};
  bool showHudEdgeStrip = false;
  if (hs.activeView <= 1 && st.type == TYPE_TRACK && !showPreflightNow &&
      TrackSessionManager::instance().activeShapeCount() >= 2) {
    computeLapTrackEdgeMetrics(
        hs, TrackSessionManager::instance().getActiveTrack(), hudEdge);
    showHudEdgeStrip = hudEdge.hasTrackShape && hudEdge.validPos &&
                       (hudEdge.centerDistM <= 250.0f);
  }

  // Compute static shell key for Driving Views 0 (including DASH) & 1 partial
  // redraws
  uint32_t curShellKey = 0;
  bool partialFrame = false;
  if (hs.activeView <= 1) {
    curShellKey = 2166136261UL;
    curShellKey = vpFnvMix(
        curShellKey,
        ((uint32_t)hs.activeView) | ((uint32_t)st.type << 4) |
            ((uint32_t)hs.stageIdx << 8) | (ng ? (1U << 12) : 0U) |
            (hs.colorFillOn ? (1U << 13) : 0U) | (hs.evMode ? (1U << 14) : 0U) |
            (hs.unitsImperial ? (1U << 15) : 0U) | ((uint32_t)hs.uiLang << 16) |
            ((uint32_t)hs.runState << 20) |
            (hs.friendsModeLocked ? (1U << 24) : 0U) |
            (showPreflightNow ? (1U << 29) : 0U) |
            (((uint32_t)(hs.friendsModeLocked && hs.runState == STATE_RUNNING &&
                                 hs.friendsAutoStopSec >= 10.0f
                             ? (1 +
                                (int)ceilf(max(
                                    0.0f, hud_pure::friendsAutoStopTimeoutSec(
                                              hs.friendsStintLaps > 0) -
                                              hs.friendsAutoStopSec)))
                             : 0)
              << 25) ^
             ((hs.friendsChaseLeader ? 0x5A01U : 0U) |
              ((hs.friendsModeLocked && hs.speedKph >= 15.0f) ? 0xA502U
                                                              : 0U))));
    curShellKey = vpFnvMix(curShellKey,
                           (showHudEdgeStrip ? 0xE1D9E001UL : 0xE1D9E000UL) ^
                               (isHillClimbActive(hs, st) ? 0x00484300UL : 0U) ^
                               (hs.debugHud ? 0x00D80000UL : 0U));
    const bool holdOnShell =
        (st.type == TYPE_TRACK && hs.track.lapHoldSec > 0.0f &&
         hs.track.lapHoldKind != 0);
    if (hs.activeView == 0 && st.type == TYPE_DASH) {
      curShellKey = vpFnvMix(curShellKey, 0x44415348UL);
    } else if (hs.activeView == 0) {
      const float pThresh = hudPurpleDeltaThresholdSec(hs, st.type);
      const bool isFoul = (st.type == TYPE_DRAG && hs.drag.falseStart);
      const bool badGpsPosShell =
          (!hs.demoSimOn && !holdOnShell && !isFoul &&
           (st.type == TYPE_TRACK || st.type == TYPE_RALLY ||
            st.type == TYPE_DRAG) &&
           (!hs.gpsFixOk || hs.satsUsed < 6));
      const bool showDistToStart =
          !badGpsPosShell && (st.type == TYPE_TRACK || st.type == TYPE_RALLY) &&
          (hs.runState != STATE_RUNNING) && !holdOnShell &&
          (hs.gpsFixOk || hs.demoSimOn) &&
          (hs.farFromTrackWarn || hs.distToTrackKm >= 0.05f);
      const bool isOutlapShell =
          !badGpsPosShell &&
          (st.type == TYPE_TRACK && !showDistToStart && !holdOnShell &&
           hs.track.curLapFlag == LAP_OUTLAP);
      // Matches View 0 render identically (both IDLE and RUNNING before PB
      // exists)
      const bool isBaselineShell =
          !badGpsPosShell && !showDistToStart && !holdOnShell &&
          !isOutlapShell &&
          (st.type == TYPE_TRACK && hs.track.bestLapSec <= 0.0f);
      const bool isPurple = !isFoul && !badGpsPosShell && !showDistToStart &&
                            !isOutlapShell && !isBaselineShell &&
                            (holdOnShell ? (hs.track.lapHoldKind == 2)
                                         : (hs.deltaSec <= -pThresh));
      const bool isGreen =
          !isFoul && !badGpsPosShell && !showDistToStart && !isOutlapShell &&
          !isBaselineShell && !isPurple &&
          (holdOnShell ? (hs.track.lapHoldKind == 1) : (hs.deltaSec <= 0.0f));
      const bool holdStdShell = (holdOnShell && hs.track.lapHoldKind == 3);
      const uint16_t fillCol =
          (badGpsPosShell || isBaselineShell || showDistToStart ||
           isOutlapShell || holdStdShell)
              ? hudCol(PAL_BG, ng)
              : hudCol(isPurple
                           ? COLOR_PURPLE_FILL
                           : (isGreen ? COLOR_EMERALD_FILL : COLOR_RED_FILL),
                       ng);
      const uint16_t brdCol =
          badGpsPosShell
              ? hudCol(PAL_BORDER, ng)
              : (isBaselineShell
                     ? hudCol(PAL_BORDER, ng)
                     : ((showDistToStart || isOutlapShell || holdStdShell)
                            ? hudCol(PAL_AMBER, ng)
                            : hudCol(isPurple ? PAL_PURPLE
                                              : (isGreen ? PAL_GREEN : PAL_RED),
                                     ng)));
      const uint16_t boxBg =
          (hs.colorFillOn && !badGpsPosShell && !isBaselineShell &&
           !isOutlapShell && !holdStdShell)
              ? fillCol
              : hudCol(PAL_BG, ng);
      const uint16_t boxBrd =
          (holdOnShell || hs.colorFillOn) ? brdCol : hudCol(PAL_BORDER, ng);
      const bool hasTopHeroPill =
          holdOnShell || isOutlapShell || isBaselineShell ||
          (st.type == TYPE_DRAG && hs.runState == STATE_IDLE &&
           hs.drag.autoArmed);
      curShellKey =
          vpFnvMix(curShellKey,
                   (showDistToStart ? 1U : 0U) | (hasTopHeroPill ? 2U : 0U) |
                       (holdOnShell ? 4U : 0U) |
                       ((st.type == TYPE_DRAG && hs.drag.autoArmed) ? 8U : 0U) |
                       ((uint32_t)hs.track.lapHoldNo << 4) |
                       ((uint32_t)hs.track.lapHoldKind << 12) |
                       (hs.track.pitLimiterOn ? (1U << 16) : 0U) |
                       ((hs.track.beatingOverallBest ||
                         hs.track.overallBadgeTimerSec > 0.0f)
                            ? (1U << 17)
                            : 0U) |
                       (isOutlapShell ? (1U << 18) : 0U) |
                       (badGpsPosShell ? (1U << 19) : 0U) |
                       (hs.gpsFixOk ? (1U << 20) : 0U));
      curShellKey =
          vpFnvMix(curShellKey, ((uint32_t)boxBg) | ((uint32_t)boxBrd << 16));
      if (badGpsPosShell) {
        curShellKey =
            vpFnvMix(curShellKey,
                     ((uint32_t)hs.satsUsed) | ((uint32_t)hs.satsTracked << 8));
      }
      if (holdOnShell) {
        curShellKey = vpFnvMix(curShellKey,
                               (uint32_t)lroundf(hs.lastFinishSec * 1000.0f));
      }
    } else {
      const bool hasV1TopPill =
          holdOnShell ||
          (st.type == TYPE_TRACK && (hs.track.beatingOverallBest ||
                                     hs.track.overallBadgeTimerSec > 0.0f ||
                                     hs.track.curLapFlag != LAP_VALID));
      curShellKey = vpFnvMix(
          curShellKey, (hasV1TopPill ? 1U : 0U) | (holdOnShell ? 2U : 0U) |
                           ((uint32_t)hs.track.lapHoldNo << 4) |
                           ((uint32_t)hs.track.lapHoldKind << 12) |
                           ((uint32_t)hs.track.curLapFlag << 16) |
                           ((hs.track.beatingOverallBest ||
                             hs.track.overallBadgeTimerSec > 0.0f)
                                ? (1U << 20)
                                : 0U));
    }
    partialFrame = s_canvasHasLiveFrame && s_vpCache.valid &&
                   s_vpCache.cachedView == hs.activeView &&
                   !s_vpCache.hadTransientOverlay && !hasOverlayNow &&
                   (curShellKey == s_vpCache.shellKey);
  } else if (hs.activeView == 2 && hudUseView2TrackMap(hs, st)) {
    curShellKey = 2166136261UL;
    curShellKey = vpFnvMix(
        curShellKey, 0x56324D50UL ^ ((uint32_t)st.type << 4) ^
                         ((uint32_t)hs.stageIdx << 8) ^ (ng ? (1U << 12) : 0U) ^
                         ((uint32_t)hs.uiLang << 16) ^
                         (hs.debugHud ? (1U << 20) : 0U) ^
                         (hs.friendsModeLocked ? (1U << 21) : 0U) ^
                         (isHillClimbActive(hs, st) ? (1U << 22) : 0U) ^
                         ((hs.runState == STATE_RUNNING) ? (1U << 23) : 0U));
    partialFrame = s_canvasHasLiveFrame && s_vpCache.valid &&
                   s_vpCache.cachedView == 2 &&
                   !s_vpCache.hadTransientOverlay && !hasOverlayNow &&
                   (curShellKey == s_vpCache.shellKey);
  } else if (hs.activeView >= 2) {
    s_vpCache.valid = false;
  }

  bool bottomOverlapDirty = !partialFrame;

  // Clear only when not performing a partial dirty-rect update
  if (!partialFrame) {
    const bool isOverlayState =
        (hs.activeView >= 3) || (hs.activeView == 1) || (hs.activeView == 4);
    if (isOverlayState) {
      canvas.fillScreen(COLOR_BG);
    } else if (hs.activeView == 0 && st.type != TYPE_DASH) {
      canvas.fillRect(0, 290, SCREEN_WIDTH, SCREEN_HEIGHT - 290, COLOR_BG);
    } else if (hs.activeView == 2 && hudUseView2TrackMap(hs, st)) {
      // renderView2TrackMap clears & paints its own full screen when !v2Partial
    } else if (hs.activeView == 2 && st.type != TYPE_DRAG) {
      canvas.fillRect(0, 318, SCREEN_WIDTH, SCREEN_HEIGHT - 318, COLOR_BG);
    } else {
      canvas.fillRect(0, 12, SCREEN_WIDTH, SCREEN_HEIGHT - 12, COLOR_BG);
    }
  }

  // Top RPM / EV Power Bar (View 0 and View 2 non-Map — full 600px, IMU + CAN
  // safe)
  if (hs.activeView == 0 ||
      (hs.activeView == 2 && !hudUseView2TrackMap(hs, st))) {
    const bool evImuSrc = (hs.evTelemetrySource == EV_SRC_IMU_FUSION);
    const bool evBarActive =
        isEvPowerActive(hs) || (evImuSrc && (hs.imuOnline || hs.demoSimOn));
    const float evBarLongG =
        (evImuSrc && !hs.demoSimOn) ? getEvDisplayLongGAtomic() : hs.longG;
    const bool evBrkSide = (hs.evRegenKw >= 0.5f || hs.evPowerKw <= -0.5f ||
                            (hs.speedKph < 12.0f && evBarLongG > 0.04f));

    uint32_t curTopBarKey = 2166136261UL;
    if (hs.evMode) {
      curTopBarKey = vpFnvMix(curTopBarKey,
                              (ng ? 1U : 0U) | (evBarActive ? 2U : 0U) |
                                  (evBrkSide ? 4U : 0U) | (evImuSrc ? 8U : 0U) |
                                  ((uint32_t)hs.evMaxRegenKw << 4) |
                                  ((uint32_t)hs.evMaxDriveKw << 18));
      if (evBarActive) {
        curTopBarKey = vpFnvMix(
            curTopBarKey, (uint32_t)lroundf(hs.evRegenKw * 2.0f) ^
                              ((uint32_t)lroundf(hs.evFricG * 50.0f) << 12) ^
                              ((uint32_t)lroundf(hs.evPowerKw * 2.0f) << 20));
        curTopBarKey = vpFnvMix(
            curTopBarKey,
            ((uint32_t)(int32_t)lroundf(evBarLongG * 100.0f)) ^
                ((uint32_t)lroundf(min(hs.speedKph, 20.0f) * 2.0f) << 16));
      }
    } else {
      const float flashRpm = (float)hs.redlineRpm * 0.965f;
      const float rpmPct =
          constrain((float)hs.rpm / (float)(hs.redlineRpm + 200), 0.0f, 1.0f);
      const int barW = (int)(rpmPct * SCREEN_WIDTH);
      const bool shiftActive =
          hs.shiftLightsOn || (hs.shiftTestTimerSec > 0.0f);
      const uint32_t strobeState =
          (shiftActive && (float)hs.rpm >= flashRpm)
              ? ((((millis() / 160UL) % 2UL) == 0) ? 2U : 1U)
              : 0U;
      const uint32_t rpmTier =
          (rpmPct >= 0.85f) ? 2U : ((rpmPct >= 0.55f) ? 1U : 0U);
      curTopBarKey = vpFnvMix(
          curTopBarKey, (ng ? 1U : 0U) | (strobeState << 1) | (rpmTier << 3) |
                            ((strobeState == 0) ? ((uint32_t)barW << 5) : 0U));
    }
    if (!partialFrame || curTopBarKey != s_vpCache.topBarKey) {
      canvas.fillRect(0, 0, SCREEN_WIDTH, 12, COLOR_BG);
      if (hs.evMode) {
        const int midX = 180;
        const int leftSpan = midX - 2;                   // 178 px regen + brake
        const int rightSpan = SCREEN_WIDTH - (midX + 2); // 418 px drive power
        if (evBarActive) {
          const float spdBlend =
              evImuSrc ? constrain(hs.speedKph / 12.0f, 0.0f, 1.0f) : 1.0f;
          if (evBrkSide) {
            const float kwRegNorm = constrain(
                hs.evRegenKw / max(25.0f, (float)hs.evMaxRegenKw), 0.0f, 1.0f);
            const float kwFricNorm =
                constrain(hs.evFricG / max(0.35f, hs.evMaxRegenG), 0.0f, 1.0f);
            float regNorm = kwRegNorm;
            float fricNorm = kwFricNorm;
            if (evImuSrc && spdBlend < 1.0f) {
              const float brkG = max(0.0f, evBarLongG - 0.03f);
              const float regCap = max(0.10f, hs.evMaxRegenG);
              const float imuRegNorm = constrain(brkG / regCap, 0.0f, 1.0f);
              const float imuFricNorm = constrain(
                  max(0.0f, brkG - regCap) / max(0.35f, regCap), 0.0f, 1.0f);
              regNorm = imuRegNorm * (1.0f - spdBlend) + kwRegNorm * spdBlend;
              fricNorm =
                  imuFricNorm * (1.0f - spdBlend) + kwFricNorm * spdBlend;
            }
            const int regW =
                constrain((int)lroundf(regNorm * (float)leftSpan), 0, leftSpan);
            const int fricAvail = max(0, leftSpan - regW);
            const int fricW = constrain(
                (int)lroundf(fricNorm * (float)fricAvail), 0, fricAvail);
            if (regW > 0) {
              fillHorizGradient565(canvas, midX - 1 - regW, 0, regW, 12,
                                   hudCol(COLOR_CYAN, ng),
                                   hudCol(COLOR_EMERALD, ng));
            }
            if (fricW > 0) {
              const int fx0 = midX - 1 - regW - fricW;
              uint8_t fr, fg, fb;
              getBrakeToneRgb(max(0.45f, hs.evFricG * 1.15f), fr, fg, fb);
              canvas.fillRect(fx0, 0, fricW, 12,
                              hudCol(rgb888To565(fr, fg, fb), ng));
            }
          } else {
            const float kwDrvNorm = constrain(
                hs.evPowerKw / max(40.0f, (float)hs.evMaxDriveKw), 0.0f, 1.0f);
            float pwrNorm = kwDrvNorm;
            if (evImuSrc && spdBlend < 1.0f) {
              const float accG = max(0.0f, -evBarLongG - 0.03f);
              const float imuDrvNorm = constrain(accG / 0.75f, 0.0f, 1.0f);
              pwrNorm = imuDrvNorm * (1.0f - spdBlend) + kwDrvNorm * spdBlend;
            }
            const int drvW = constrain((int)lroundf(pwrNorm * (float)rightSpan),
                                       0, rightSpan);
            if (drvW > 0) {
              uint8_t dr, dg, db;
              getEvDriveToneRgb(pwrNorm, dr, dg, db);
              fillHorizGradient565(canvas, midX + 2, 0, drvW, 12,
                                   hudCol(COLOR_SKY, ng),
                                   hudCol(rgb888To565(dr, dg, db), ng));
            }
          }
        }
        canvas.drawFastVLine(90, 0, 12, hudCol(PAL_BORDER, ng));
        canvas.drawFastVLine(midX + 2 + rightSpan / 2, 0, 12,
                             hudCol(PAL_BORDER, ng));
        canvas.fillRect(midX - 1, 0, 3, 12, hudCol(PAL_PRIMARY, ng));
      } else {
        const float flashRpm = (float)hs.redlineRpm * 0.965f;
        float rpmPct =
            constrain((float)hs.rpm / (float)(hs.redlineRpm + 200), 0.0f, 1.0f);
        int barW = (int)(rpmPct * SCREEN_WIDTH);
        bool shiftActive = hs.shiftLightsOn || (hs.shiftTestTimerSec > 0.0f);
        if (shiftActive && (float)hs.rpm >= flashRpm) {
          bool strobeOn = ((millis() / 160UL) % 2UL) == 0;
          canvas.fillRect(0, 0, SCREEN_WIDTH, 12,
                          hudCol(strobeOn ? COLOR_RED : COLOR_DARK_GRAY, ng));
        } else if (barW > 0) {
          uint16_t endCol =
              (rpmPct >= 0.85f)
                  ? COLOR_AMBER
                  : ((rpmPct >= 0.55f) ? COLOR_YELLOW : COLOR_EMERALD_BRIGHT);
          fillHorizGradient565(canvas, 0, 0, barW, 12,
                               hudCol(COLOR_EMERALD_BRIGHT, ng),
                               hudCol(endCol, ng));
        }
        canvas.drawFastVLine(478, 0, 12, COLOR_BG);
        canvas.drawFastVLine(563, 0, 12, COLOR_BG);
      }
      canvas.drawFastHLine(0, 12, SCREEN_WIDTH, hudCol(PAL_BORDER, ng));
    }
    if (hs.activeView == 0)
      s_vpCache.topBarKey = curTopBarKey;
  }

  // Shared 160px / 132px Tri-Strip Helper (Chrono/Note | Gear/EV | Speed)
  auto drawTriStrip = [&](int topY, int splitColX, int gearColX,
                          const char *leftLbl, const char *leftVal,
                          uint16_t leftLblCol, uint16_t leftValCol,
                          bool leftIsText, bool drawStrobeGear) {
    const int h = SCREEN_HEIGHT - topY;
    const int gearW = gearColX - splitColX;
    const bool triPartial = partialFrame && (hs.activeView <= 1);

    uint32_t lKey = 2166136261UL;
    lKey = vpFnvStr(lKey, leftLbl, 24);
    lKey = vpFnvStr(lKey, leftVal, 24);
    lKey =
        vpFnvMix(lKey, ((uint32_t)leftLblCol) | ((uint32_t)leftValCol << 16));
    lKey = vpFnvMix(lKey, (leftIsText ? 1U : 0U) | (ng ? 2U : 0U));

    char kwBuf[12] = "";
    uint16_t kwCol = COLOR_WHITE;
    char gs[4] = "";
    bool inStrobe = false;
    uint16_t gearCol = COLOR_AMBER;
    if (hs.evMode) {
      formatEvKwCompact(hs, kwBuf, sizeof(kwBuf));
      if (strcmp(kwBuf, "--") == 0)
        kwCol = COLOR_GRAY;
      else if (hs.evPowerKw <= -2.0f) {
        uint8_t rr, rg, rb;
        getEvRegenToneRgb(
            constrain(hs.evRegenKw / max(20.0f, (float)hs.evMaxRegenKw), 0.15f,
                      1.0f),
            rr, rg, rb);
        kwCol = rgb888To565(rr, rg, rb);
      } else if (hs.evPowerKw >= 2.0f) {
        float pNorm = constrain(
            hs.evPowerKw / max(40.0f, (float)hs.evMaxDriveKw), 0.0f, 1.0f);
        kwCol = (pNorm >= 0.85f) ? COLOR_YELLOW : COLOR_SKY;
      }
    } else {
      const uint16_t flashRpm = (uint16_t)(hs.redlineRpm * 0.965f);
      const bool shiftActive =
          (hs.shiftLightsOn || hs.shiftTestTimerSec > 0.0f) &&
          (hs.obdOk || hs.demoSimOn || hs.shiftTestTimerSec > 0.0f);
      inStrobe = drawStrobeGear && shiftActive && (hs.rpm >= flashRpm) &&
                 (((millis() / 160UL) % 2UL) == 0);
      if (hs.gear == 0)
        snprintf(gs, sizeof(gs), "N");
      else
        snprintf(gs, sizeof(gs), "%u", hs.gear);
      const uint16_t effShiftStart = hud_pure::gearAdaptiveShiftStartRpm(
          hs.shiftStartRpm, hs.redlineRpm, hs.gear);
      if (shiftActive && hs.rpm >= effShiftStart) {
        float p =
            constrain((float)(hs.rpm - effShiftStart) /
                          (float)max(1, (int)flashRpm - (int)effShiftStart),
                      0.0f, 1.0f);
        gearCol = (p >= 0.50f) ? COLOR_YELLOW : COLOR_EMERALD;
      }
    }
    uint32_t mKey = 2166136261UL;
    if (hs.evMode) {
      mKey = vpFnvStr(mKey, kwBuf, 12);
      mKey = vpFnvMix(mKey, (uint32_t)kwCol | ((uint32_t)hs.uiLang << 16) |
                                (ng ? 0x100000U : 0U) | 0x200000U);
    } else {
      mKey = vpFnvStr(mKey, gs, 4);
      mKey = vpFnvMix(mKey, (uint32_t)gearCol | (inStrobe ? 0x10000U : 0U) |
                                ((uint32_t)hs.uiLang << 17) |
                                (ng ? 0x100000U : 0U));
    }

    char ss[8];
    snprintf(ss, sizeof(ss), "%u",
             (uint32_t)roundf(fmtSpeed(hs.displaySpeedKph, hs.unitsImperial)));
    uint32_t rKey = 2166136261UL;
    rKey = vpFnvStr(rKey, ss, 8);
    rKey = vpFnvMix(rKey, (hs.unitsImperial ? 1U : 0U) | (ng ? 2U : 0U));

    if (!triPartial) {
      canvas.drawFastHLine(0, topY, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));
      canvas.drawFastVLine(splitColX, topY, h, hudCol(COLOR_BORDER, ng));
      canvas.drawFastVLine(gearColX, topY, h, hudCol(COLOR_BORDER, ng));
    }

    if (!triPartial || lKey != s_vpCache.triLeftKey) {
      bottomOverlapDirty = true;
      if (triPartial) {
        canvas.fillRect(0, topY + 1, splitColX, h - 1, COLOR_BG);
      }
      hudDrawAaText(canvas, FONT_UI_LG, leftLbl, 18, topY + 10,
                    hudCol(leftLblCol, ng), COLOR_BG, 0);
      static const HudAaFont *const lNumFonts[] = {&FONT_NUM_XL, &FONT_NUM_LG,
                                                   &FONT_NUM_MD};
      static const HudAaFont *const lTxtFonts[] = {&FONT_UI_XL, &FONT_UI_LG,
                                                   &FONT_UI_MD};
      const int maxLW = splitColX - 30;
      const HudAaFont &lf = leftIsText
                                ? hudPickFitFont(leftVal, maxLW, lTxtFonts, 3)
                                : hudPickFitFont(leftVal, maxLW, lNumFonts, 3);
      int lvY = leftIsText ? (topY + 42 + (h - 46 - lf.capHeight) / 2)
                           : (topY + h - lf.capHeight - (h >= 150 ? 14 : 10));
      canvas.setClipRect(14, topY + 34, splitColX - 20, h - 38);
      hudDrawAaText(canvas, lf, leftVal, 18, lvY, hudCol(leftValCol, ng),
                    COLOR_BG, 0);
      canvas.clearClipRect();
    }

    const int gearCx = splitColX + gearW / 2;
    if (!triPartial || mKey != s_vpCache.triMidKey) {
      bottomOverlapDirty = true;
      if (triPartial) {
        canvas.fillRect(splitColX + 1, topY + 1, gearW - 1, h - 1, COLOR_BG);
      }
      if (hs.evMode) {
        const char *pwrLbl = hudTr(STR_PWR_KW, hs.uiLang);
        hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, pwrLbl, gearW - 8),
                      pwrLbl, gearCx, topY + 10, hudCol(COLOR_GRAY, ng),
                      COLOR_BG, 1);
        static const HudAaFont *const kwFonts[] = {&FONT_NUM_MD, &FONT_NUM_SM};
        const HudAaFont &kf = hudPickFitFont(kwBuf, gearW - 14, kwFonts, 2);
        hudDrawAaText(canvas, kf, kwBuf, gearCx,
                      topY + 28 + (h - 32 - kf.capHeight) / 2,
                      hudCol(kwCol, ng), COLOR_BG, 1);
      } else {
        const HudAaFont &gearFont = (h >= 150) ? FONT_NUM_HERO : FONT_NUM_XL;
        if (inStrobe) {
          uint16_t sBg = hudCol(COLOR_RED, ng);
          canvas.fillRect(splitColX + 1, topY + 1, gearW - 2, h - 1, sBg);
          const char *shLbl = hudTr(STR_SHIFT_MAIN, hs.uiLang);
          hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, shLbl, gearW - 8),
                        shLbl, gearCx, topY + 8, hudCol(COLOR_WHITE, ng), sBg,
                        1);
          hudDrawAaText(canvas, FONT_NUM_XL, gs, gearCx,
                        topY + 26 + (h - 28 - FONT_NUM_XL.capHeight) / 2,
                        hudCol(COLOR_WHITE, ng), sBg, 1);
        } else {
          hudDrawAaText(canvas, gearFont, gs, gearCx,
                        topY + (h - gearFont.capHeight) / 2,
                        hudCol(gearCol, ng), COLOR_BG, 1);
        }
      }
    }

    if (!triPartial || rKey != s_vpCache.triRightKey) {
      bottomOverlapDirty = true;
      if (triPartial) {
        canvas.fillRect(gearColX + 1, topY + 1, SCREEN_WIDTH - gearColX - 1,
                        h - 1, COLOR_BG);
      }
      hudDrawAaText(canvas, FONT_UI_LG, speedUnitStr(hs.unitsImperial),
                    SCREEN_WIDTH - 18, topY + 10, hudCol(COLOR_GRAY, ng),
                    COLOR_BG, 2);
      static const HudAaFont *const spdFontsHi[] = {&FONT_NUM_XL, &FONT_NUM_LG,
                                                    &FONT_NUM_MD};
      static const HudAaFont *const spdFontsLo[] = {&FONT_NUM_LG, &FONT_NUM_MD};
      const int maxSW = SCREEN_WIDTH - gearColX - 28;
      const HudAaFont &sf = (h >= 150)
                                ? hudPickFitFont(ss, maxSW, spdFontsHi, 3)
                                : hudPickFitFont(ss, maxSW, spdFontsLo, 2);
      hudDrawAaText(canvas, sf, ss, SCREEN_WIDTH - 18,
                    topY + h - sf.capHeight - (h >= 150 ? 12 : 10),
                    hudCol(COLOR_WHITE, ng), COLOR_BG, 2);
    }

    if (hs.activeView <= 1) {
      s_vpCache.triLeftKey = lKey;
      s_vpCache.triMidKey = mKey;
      s_vpCache.triRightKey = rKey;
    }
  };

  // ========================================================================
  // VIEW 0: HERO PACE DELTA + CHRONO + GEAR + SPEED (exact HTML #dView-0)
  // ========================================================================
  const UiLang lang = hs.uiLang;
  const bool isEs = (lang == LANG_ES);
  if (hs.activeView == 0 && st.type == TYPE_DASH) {
    if (!partialFrame) {
      canvas.fillRect(0, 12, SCREEN_WIDTH, SCREEN_HEIGHT - 12, COLOR_BG);
      canvas.drawFastHLine(0, 126, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));
      uint16_t pillBg = hudCol(COLOR_SKY, ng);
      const char *dashBadge = hudTr(STR_FREE_DASH_BADGE, lang);
      canvas.fillRoundRect(14, 20, 134, 32, 5, pillBg);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, dashBadge, 124),
                    dashBadge, 81, 28, COLOR_BG, pillBg, 1);
      canvas.drawFastVLine(248, 126, SCREEN_HEIGHT - 126,
                           hudCol(COLOR_BORDER, ng));
      hudDrawAaText(canvas,
                    hudPickFitFont(FONT_UI_LG, hudTr(STR_SPEED, lang), 170),
                    hudTr(STR_SPEED, lang), 268, 138, hudCol(COLOR_GRAY, ng),
                    COLOR_BG, 0);
    }

    char rpmBuf[24];
    if (hs.evMode) {
      char kwB[12];
      formatEvKwCompact(hs, kwB, sizeof(kwB));
      snprintf(rpmBuf, sizeof(rpmBuf), "%s kW · %u%%", kwB,
               (unsigned)roundf(hs.evSocPct));
    } else if (hs.obdOk || hs.demoSimOn) {
      snprintf(rpmBuf, sizeof(rpmBuf), "%u RPM", (unsigned)hs.rpm);
    } else {
      snprintf(rpmBuf, sizeof(rpmBuf), "-- RPM");
    }
    uint32_t dashHdrKey = vpFnvStr(2166136261UL, rpmBuf, 24);
    dashHdrKey = vpFnvMix(dashHdrKey, calcStatusBadgesKey(hs) ^ (ng ? 1U : 0U));
    if (!partialFrame || dashHdrKey != s_vpCache.subHdrKey) {
      if (partialFrame) {
        canvas.fillRect(156, 16, SCREEN_WIDTH - 156, 44, COLOR_BG);
      }
      const int dashBadgesL = drawHudStatusBadges(586, 22, hs, 240);
      const int dashRpmMaxW = max(60, dashBadgesL - 170);
      static const HudAaFont *const dRpmFonts[] = {&FONT_UI_XL, &FONT_UI_LG,
                                                   &FONT_UI_MD};
      const HudAaFont &drf = hudPickFitFont(rpmBuf, dashRpmMaxW, dRpmFonts, 3);
      canvas.setClipRect(160, 18, dashRpmMaxW + 4, 40);
      hudDrawAaText(canvas, drf, rpmBuf, 162, 33 - drf.capHeight / 2,
                    hudCol(COLOR_WHITE, ng), COLOR_BG, 0);
      canvas.clearClipRect();
      s_vpCache.subHdrKey = dashHdrKey;
    }

    const uint16_t flashRpmDash = (uint16_t)(hs.redlineRpm * 0.965f);
    const bool shiftAct =
        !hs.evMode && (hs.shiftLightsOn || hs.shiftTestTimerSec > 0.0f) &&
        (hs.obdOk || hs.demoSimOn || hs.shiftTestTimerSec > 0.0f);
    const bool inStrobe = shiftAct && (hs.rpm >= flashRpmDash);
    const bool strobeOn = inStrobe && (((millis() / 160UL) % 2UL) == 0);
    const uint16_t minRpmSeg = (uint16_t)(hs.redlineRpm * 0.32f);
    float segRatio =
        hs.evMode ? constrain(fabsf(hs.evPowerKw) /
                                  max(40.0f, (float)hs.evMaxDriveKw),
                              0.0f, 1.0f)
                  : ((hs.obdOk || hs.demoSimOn)
                         ? constrain((float)((int)hs.rpm - (int)minRpmSeg) /
                                         (float)max(1, (int)flashRpmDash -
                                                           (int)minRpmSeg),
                                     0.0f, 1.0f)
                         : 0.0f);
    float prog5Seg = segRatio * 5.0f;
    uint8_t segMask = 0;
    for (int s = 0; s < 5; s++) {
      if (prog5Seg >= (float)s + 0.15f)
        segMask |= (uint8_t)(1U << s);
    }
    uint32_t dashSegKey = (uint32_t)segMask | (inStrobe ? 0x100U : 0U) |
                          (strobeOn ? 0x200U : 0U) | (ng ? 0x400U : 0U);
    if (!partialFrame || dashSegKey != s_vpCache.heroKey) {
      for (int s = 0; s < 9; s++) {
        int sx = 15 + s * 64;
        int dist = abs(s - 4);
        uint16_t sCol = COLOR_PANEL;
        uint16_t sBrd = COLOR_BORDER;
        if (strobeOn) {
          sCol = COLOR_RED;
          sBrd = COLOR_WHITE;
        } else if (!inStrobe && prog5Seg >= (float)dist + 0.15f) {
          sCol = (s >= 3 && s <= 5)
                     ? COLOR_EMERALD
                     : ((s == 0 || s == 8) ? COLOR_RED : COLOR_YELLOW);
          sBrd = sCol;
        }
        canvas.fillRoundRect(sx, 66, 58, 44, 5, hudCol(sCol, ng));
        canvas.drawRoundRect(sx, 66, 58, 44, 5, hudCol(sBrd, ng));
      }
      s_vpCache.heroKey = dashSegKey;
    }

    char gStr[12];
    if (hs.evMode) {
      formatEvKwCompact(hs, gStr, sizeof(gStr));
    } else if (hs.gear == 0) {
      snprintf(gStr, sizeof(gStr), "N");
    } else {
      snprintf(gStr, sizeof(gStr), "%u", (unsigned)hs.gear);
    }
    uint32_t dashLeftKey = vpFnvStr(2166136261UL, gStr, 12);
    dashLeftKey =
        vpFnvMix(dashLeftKey, (inStrobe ? 1U : 0U) | (strobeOn ? 2U : 0U) |
                                  (hs.evMode ? 4U : 0U) | (ng ? 8U : 0U));
    if (!partialFrame || dashLeftKey != s_vpCache.triLeftKey) {
      bottomOverlapDirty = true;
      uint16_t gBg = strobeOn ? hudCol(COLOR_RED, ng) : COLOR_BG;
      canvas.fillRect(0, 127, 248, SCREEN_HEIGHT - 127, gBg);
      const char *gHdr = hudTr(hs.evMode ? STR_PWR_KW : STR_GEAR, lang);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_LG, gHdr, 130), gHdr, 18,
                    138, hudCol(strobeOn ? COLOR_WHITE : COLOR_GRAY, ng), gBg,
                    0);
      if (inStrobe) {
        hudDrawAaText(canvas, FONT_UI_MD, hudTr(STR_SHIFT_BANG, lang), 232, 140,
                      hudCol(COLOR_WHITE, ng), gBg, 2);
      }
      const HudAaFont &gf = hs.evMode ? FONT_NUM_XL : FONT_NUM_HERO;
      uint16_t gCol = strobeOn ? COLOR_WHITE : COLOR_AMBER;
      hudDrawAaText(canvas, gf, gStr, 124, 174 + (236 - gf.capHeight) / 2,
                    hudCol(gCol, ng), gBg, 1);
      s_vpCache.triLeftKey = dashLeftKey;
    }

    char spdStr[12];
    snprintf(spdStr, sizeof(spdStr), "%u",
             (uint32_t)roundf(fmtSpeed(hs.displaySpeedKph, hs.unitsImperial)));
    uint32_t dashRightKey = vpFnvStr(2166136261UL, spdStr, 12);
    dashRightKey = vpFnvMix(dashRightKey, ng ? 1U : 0U);
    if (!partialFrame || dashRightKey != s_vpCache.triRightKey) {
      bottomOverlapDirty = true;
      if (partialFrame) {
        canvas.fillRect(250, 170, SCREEN_WIDTH - 250, SCREEN_HEIGHT - 170,
                        COLOR_BG);
      }
      static const HudAaFont *const dSpdFonts[] = {&FONT_NUM_HERO, &FONT_NUM_XL,
                                                   &FONT_NUM_LG};
      const HudAaFont &sf = hudPickFitFont(spdStr, 314, dSpdFonts, 3);
      hudDrawAaText(canvas, sf, spdStr, 582, 174 + (236 - sf.capHeight) / 2,
                    hudCol(COLOR_WHITE, ng), COLOR_BG, 2);
      s_vpCache.triRightKey = dashRightKey;
    }

    s_vpCache.cachedView = 0;
    s_vpCache.shellKey = curShellKey;
    s_vpCache.hadTransientOverlay = hasOverlayNow;
    s_vpCache.valid = !hasOverlayNow;
  } else if (hs.activeView == 0) {
    const float pThresh = hudPurpleDeltaThresholdSec(hs, st.type);
    const bool isFoul = (st.type == TYPE_DRAG && hs.drag.falseStart);
    const bool holdOn = (st.type == TYPE_TRACK && hs.track.lapHoldSec > 0.0f &&
                         hs.track.lapHoldKind != 0);
    // 10Hz text refresh cap for crisp readable hundredths; raw 25Hz kept for
    // bar
    const float liveDeltaText =
        s_text10HzValid ? s_latchedDeltaSec : hs.deltaSec;
    const float shownDeltaText = holdOn ? hs.lastFinishDelta : liveDeltaText;
    const float shownDeltaBar = holdOn ? hs.lastFinishDelta : hs.deltaSec;

    const bool badGpsPos = (!hs.demoSimOn && !holdOn && !isFoul &&
                            (st.type == TYPE_TRACK || st.type == TYPE_RALLY ||
                             st.type == TYPE_DRAG) &&
                            (!hs.gpsFixOk || hs.satsUsed < 6));
    const bool showDistToStart =
        !badGpsPos && (st.type == TYPE_TRACK || st.type == TYPE_RALLY) &&
        (hs.runState != STATE_RUNNING) && !holdOn &&
        (hs.gpsFixOk || hs.demoSimOn) &&
        (hs.farFromTrackWarn || hs.distToTrackKm >= 0.05f);
    const bool isOutlap =
        !badGpsPos && (st.type == TYPE_TRACK && !showDistToStart && !holdOn &&
                       hs.track.curLapFlag == LAP_OUTLAP);
    const bool isBaselineLap =
        !badGpsPos && !showDistToStart && !holdOn && !isOutlap &&
        (st.type == TYPE_TRACK && hs.track.bestLapSec <= 0.0f);
    const bool isPurple =
        !isFoul && !badGpsPos && !showDistToStart && !isOutlap &&
        !isBaselineLap &&
        (holdOn ? (hs.track.lapHoldKind == 2) : (shownDeltaBar <= -pThresh));
    const bool isGreen =
        !isFoul && !badGpsPos && !showDistToStart && !isOutlap &&
        !isBaselineLap && !isPurple &&
        (holdOn ? (hs.track.lapHoldKind == 1) : (shownDeltaBar <= 0.0f));
    const bool holdStdLap = (holdOn && hs.track.lapHoldKind == 3);

    const uint16_t textCol =
        badGpsPos
            ? hudCol(PAL_MUTED, ng)
            : (isBaselineLap
                   ? hudCol(PAL_MUTED, ng)
                   : ((showDistToStart || isOutlap)
                          ? hudCol(PAL_AMBER, ng)
                          : (holdStdLap ? hudCol(PAL_PRIMARY, ng)
                                        : hudCol(isPurple ? PAL_PURPLE
                                                          : (isGreen ? PAL_GREEN
                                                                     : PAL_RED),
                                                 ng))));
    const uint16_t fillCol =
        (badGpsPos || isBaselineLap || showDistToStart || isOutlap ||
         holdStdLap)
            ? hudCol(PAL_BG, ng)
            : hudCol(isPurple ? COLOR_PURPLE_FILL
                              : (isGreen ? COLOR_EMERALD_FILL : COLOR_RED_FILL),
                     ng);
    const uint16_t brdCol =
        badGpsPos
            ? hudCol(PAL_BORDER, ng)
            : (isBaselineLap
                   ? hudCol(PAL_BORDER, ng)
                   : ((showDistToStart || isOutlap || holdStdLap)
                          ? hudCol(PAL_AMBER, ng)
                          : hudCol(isPurple ? PAL_PURPLE
                                            : (isGreen ? PAL_GREEN : PAL_RED),
                                   ng)));
    const uint16_t boxBg = (hs.colorFillOn && !badGpsPos && !isBaselineLap &&
                            !isOutlap && !holdStdLap)
                               ? fillCol
                               : hudCol(PAL_BG, ng);
    const uint16_t boxBrd =
        (holdOn || hs.colorFillOn) ? brdCol : hudCol(PAL_BORDER, ng);

    // Unified Top Header (identical pixels to View 1 Crono: y=18..76)
    const uint32_t curSubHdrKey = calcUnifiedHeaderKey(hs, st, preNote, holdOn);
    if (!partialFrame || curSubHdrKey != s_vpCache.subHdrKey) {
      canvas.fillRect(0, 13, SCREEN_WIDTH, 5, hudCol(PAL_BG, ng));
      drawUnifiedDrivingHeader(hs, st, preNote, holdOn);
      s_vpCache.subHdrKey = curSubHdrKey;
    }

    // Hero Delta Body Frame (y=77..289)
    if (!partialFrame) {
      canvas.fillRect(0, 77, SCREEN_WIDTH, 213, boxBg);
      if (holdOn || hs.colorFillOn) {
        canvas.drawRect(0, 77, SCREEN_WIDTH, 213, boxBrd);
        canvas.drawRect(1, 78, SCREEN_WIDTH - 2, 211, boxBrd);
        if (holdOn) {
          canvas.drawRect(2, 79, SCREEN_WIDTH - 4, 209, boxBrd);
        }
      }
    }

    // Determine Reference Ghost Tag ("VS BEST" vs "VS PB")
    const bool chasingOverall =
        (st.type == TYPE_TRACK &&
         (hs.friendsChaseLeader ||
          (hs.track.overallBestLapSec > 0.0f &&
           hs.track.bestLapSec > hs.track.overallBestLapSec + 0.005f)));
    const char *refTag =
        chasingOverall ? (isEs ? "VS MEJOR" : "VS BEST") : "VS PB";
    const uint16_t refCol = hudCol(chasingOverall ? PAL_PURPLE : PAL_GREEN, ng);

    static const HudAaFont *const heroDeltaFonts[] = {
        &FONT_NUM_GIGA, &FONT_NUM_MEGA, &FONT_NUM_HERO, &FONT_NUM_XL,
        &FONT_NUM_LG};

    uint32_t curHeroKey = 2166136261UL;
    char dragMain[20] = "", dStrip[64] = "", numStr[16] = "", deltaStr[20] = "";
    const char *unitLbl = "";
    const bool stationaryWait = (badGpsPos && hs.speedKph < 2.0f);

    if (badGpsPos) {
      snprintf(deltaStr, sizeof(deltaStr), "-.--");
      curHeroKey = vpFnvMix(curHeroKey, 0x15U | (stationaryWait ? 0x80U : 0U) |
                                            ((uint32_t)hs.satsUsed << 10));
    } else if (st.type == TYPE_DRAG) {
      if (!hs.drag.falseStart) {
        if (hs.drag.tQuarter > 0.0f)
          snprintf(dragMain, sizeof(dragMain), "%.3fs", hs.drag.tQuarter);
        else if (hs.drag.t0_100kph > 0.0f)
          snprintf(dragMain, sizeof(dragMain), "%.2fs", hs.drag.t0_100kph);
        else
          snprintf(dragMain, sizeof(dragMain), "%.2f",
                   s_text10HzValid ? s_latchedElapsedSec : hs.elapsedSec);
      }
      snprintf(dStrip, sizeof(dStrip),
               "RT %.3f  ·  60ft %.2f  ·  0-100 %.2f  ·  1/8 %.2f",
               hs.drag.reactionTime, hs.drag.t60ft, hs.drag.t0_100kph,
               hs.drag.t1_8th);
      curHeroKey = vpFnvMix(curHeroKey, (hs.drag.falseStart ? 1U : 0U) | 0x10U);
      curHeroKey = vpFnvStr(curHeroKey, dragMain, 20);
      curHeroKey = vpFnvStr(curHeroKey, dStrip, 64);
    } else if (showDistToStart) {
      const float distM = max(0.0f, hs.distToTrackKm * 1000.0f);
      if (hs.unitsImperial) {
        const float distMi = hs.distToTrackKm * 0.621371f;
        snprintf(
            numStr, sizeof(numStr),
            (distMi < 0.25f) ? "%.0f" : ((distMi < 100.0f) ? "%.1f" : "%.0f"),
            (distMi < 0.25f) ? (double)(distM * 3.28084f) : (double)distMi);
        unitLbl = (distMi < 0.25f) ? (isEs ? "FT A SALIDA" : "FT TO START")
                                   : (isEs ? "MI A SALIDA" : "MI TO START");
      } else {
        snprintf(numStr, sizeof(numStr),
                 (distM < 1000.0f)
                     ? "%.0f"
                     : ((hs.distToTrackKm < 100.0f) ? "%.1f" : "%.0f"),
                 (distM < 1000.0f) ? (double)distM : (double)hs.distToTrackKm);
        unitLbl = (distM < 1000.0f) ? (isEs ? "M A SALIDA" : "M TO START")
                                    : (isEs ? "KM A SALIDA" : "KM TO START");
      }
      curHeroKey = vpFnvMix(curHeroKey, 0x20U);
      curHeroKey = vpFnvStr(curHeroKey, numStr, 16);
      curHeroKey = vpFnvStr(curHeroKey, unitLbl, 24);
    } else if (isOutlap || isBaselineLap) {
      snprintf(deltaStr, sizeof(deltaStr), "-.--");
      curHeroKey = vpFnvMix(curHeroKey, isOutlap ? 0x35U : 0x38U);
    } else {
      snprintf(deltaStr, sizeof(deltaStr), "%+.2f", (double)shownDeltaText);
      curHeroKey = vpFnvMix(curHeroKey, 0x30U | (holdOn ? 0x40U : 0U) |
                                            (chasingOverall ? 0x80U : 0U) |
                                            (hs.friendsModeLocked ? 0x100U : 0U));
      curHeroKey = vpFnvStr(curHeroKey, deltaStr, 20);
      if (holdOn) {
        curHeroKey =
            vpFnvMix(curHeroKey, (uint32_t)lroundf(hs.lastFinishSec * 1000.0f));
      }
      if (hs.friendsModeLocked && st.type == TYPE_TRACK) {
        const float fBestRef = (hs.track.overallBestLapSec > 0.1f)
                                   ? hs.track.overallBestLapSec
                                   : hs.track.bestLapSec;
        const float fLastRef =
            holdOn ? hs.track.prevLastLapSec : hs.lastFinishSec;
        const float fCurPred = holdOn ? hs.lastFinishSec : hs.track.predLapSec;
        const int32_t fBestQ =
            (fBestRef > 0.1f && fCurPred > 0.1f)
                ? (int32_t)lroundf((fCurPred - fBestRef) * 100.0f)
                : 999999;
        const int32_t fLastQ =
            (fLastRef > 0.1f && fCurPred > 0.1f)
                ? (int32_t)lroundf((fCurPred - fLastRef) * 100.0f)
                : 999999;
        curHeroKey = vpFnvMix(curHeroKey, (uint32_t)fBestQ);
        curHeroKey = vpFnvMix(curHeroKey, (uint32_t)fLastQ);
      }
    }
    curHeroKey =
        vpFnvMix(curHeroKey, ((uint32_t)textCol) | ((uint32_t)boxBg << 16));
    if (showPreflightNow) {
      const DriverProfile &pfDrv =
          hs.drivers[hs.activeDriverIdx % MAX_DRIVER_PROFILES];
      curHeroKey = vpFnvMix(
          curHeroKey,
          0x51000000U | ((uint32_t)hs.satsUsed) | (hs.gpsFixOk ? 0x100U : 0U) |
              (s_handoverPromptActive ? 0x200U : 0U) |
              (s_imuRemountTiltWarn ? 0x400U : 0U) |
              ((uint32_t)min(90, (int)lroundf(s_imuRemountTiltDeg)) << 12));
      curHeroKey = vpFnvStr(curHeroKey, pfDrv.tag, 4);
      curHeroKey = vpFnvStr(curHeroKey, hs.activeTrackName, 24);
    }

    const bool activeDeltaWithBar =
        (!badGpsPos && st.type != TYPE_DRAG && !showDistToStart && !isOutlap &&
         !isBaselineLap && !showPreflightNow);

    if (!partialFrame || curHeroKey != s_vpCache.heroKey) {
      if (partialFrame) {
        canvas.fillRect(3, 80, SCREEN_WIDTH - 6, activeDeltaWithBar ? 165 : 207,
                        boxBg);
      }

      if (badGpsPos) {
        const int numAreaH = stationaryWait ? 114 : 148;
        const HudAaFont &df =
            pickTabularNumFont(deltaStr, 560, numAreaH - 6, heroDeltaFonts, 5);
        const int dy = 84 + (numAreaH - (int)df.capHeight) / 2;
        drawTabularNumText(canvas, df, deltaStr, SCREEN_WIDTH / 2, dy,
                           hudCol(PAL_MUTED, ng), boxBg, 6, 82, 588, numAreaH);
        if (stationaryWait) {
          char waitBuf[44];
          snprintf(waitBuf, sizeof(waitBuf),
                   isEs ? "Buscando satélites... %u/6"
                        : "Searching for satellites... %u/6",
                   (unsigned)hs.satsUsed);
          const HudAaFont &wf = hudPickFitFont(FONT_UI_LG, waitBuf, 568);
          hudDrawAaText(canvas, wf, waitBuf, SCREEN_WIDTH / 2,
                        200 + (40 - (int)wf.capHeight) / 2,
                        hudCol(PAL_AMBER, ng), boxBg, 1);
        }
        if (showPreflightNow) {
          drawPitPreflightBar(hs, st, boxBg);
        } else {
          canvas.fillRoundRect(20, 250, 560, 18, 5, hudCol(PAL_SURFACE, ng));
          canvas.fillRect(299, 247, 2, 24, hudCol(PAL_MUTED, ng));
        }
      } else if (st.type == TYPE_DRAG) {
        if (hs.drag.falseStart) {
          const char *flTxt = hudTr(STR_RED_LIGHT_FOUL, lang);
          hudDrawAaShadowText(canvas, hudPickFitFont(FONT_UI_XL, flTxt, 560),
                              flTxt, SCREEN_WIDTH / 2, 148, PAL_PRIMARY, boxBg,
                              1, 0x0000);
        } else {
          const HudAaFont &df =
              pickTabularNumFont(dragMain, 560, 136, heroDeltaFonts, 5);
          const int dy = 84 + (146 - (int)df.capHeight) / 2;
          drawTabularNumText(canvas, df, dragMain, SCREEN_WIDTH / 2, dy,
                             hs.colorFillOn ? PAL_PRIMARY
                                            : hudCol(COLOR_CYAN, ng),
                             boxBg, 6, 82, 588, 152);
        }
        if (showPreflightNow) {
          drawPitPreflightBar(hs, st, boxBg);
        } else {
          const HudAaFont &dsf = (hudTextWidth(FONT_UI_MD, dStrip) <= 576)
                                     ? FONT_UI_MD
                                     : FONT_UI_SUB;
          hudDrawAaText(canvas, dsf, dStrip, SCREEN_WIDTH / 2, 256,
                        hs.colorFillOn ? PAL_PRIMARY : hudCol(PAL_MUTED, ng),
                        boxBg, 1);
        }
      } else if (showDistToStart) {
        const HudAaFont &df =
            pickTabularNumFont(numStr, 560, 118, heroDeltaFonts, 5);
        const int dy = 84 + (122 - (int)df.capHeight) / 2;
        drawTabularNumText(canvas, df, numStr, SCREEN_WIDTH / 2, dy,
                           hs.colorFillOn ? PAL_PRIMARY : textCol, boxBg, 6, 82,
                           588, 126);
        hudDrawAaText(canvas, FONT_UI_MD, unitLbl, SCREEN_WIDTH / 2, 212,
                      hs.colorFillOn ? PAL_PRIMARY : hudCol(PAL_MUTED, ng),
                      boxBg, 1);
        if (showPreflightNow) {
          drawPitPreflightBar(hs, st, boxBg);
        }
      } else if (isOutlap || isBaselineLap) {
        const char *stHead =
            isOutlap ? (isEs ? "OUTLAP — PREPARANDO BASE"
                             : "OUTLAP — SETTING BASELINE")
                     : (isEs ? "ESPERANDO VUELTA REF." : "WAITING FOR REF LAP");
        const char *stSub = isOutlap ? (isEs ? "CRONO INICIA AL PASAR META"
                                             : "TIMED LAP STARTS AT S/F")
                                     : (isEs ? "VUELTA 1 · FIJANDO REFERENCIA"
                                             : "LAP 1 · RECORDING BASELINE");
        const uint16_t headCol = hudCol(isOutlap ? PAL_AMBER : PAL_PRIMARY, ng);
        hudDrawAaText(canvas, hudPickFitFont(FONT_UI_XL, stHead, 560), stHead,
                      SCREEN_WIDTH / 2, 124, headCol, boxBg, 1);
        hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, stSub, 560), stSub,
                      SCREEN_WIDTH / 2, 174, hudCol(PAL_MUTED, ng), boxBg, 1);
        if (showPreflightNow) {
          drawPitPreflightBar(hs, st, boxBg);
        } else {
          canvas.fillRoundRect(20, 250, 560, 18, 5, hudCol(PAL_SURFACE, ng));
          canvas.fillRect(299, 247, 2, 24, hudCol(PAL_MUTED, ng));
        }
      } else {
        // Active Delta or 6-Second Finish-Line Freeze (strictly bounded &
        // clipped!)
        if (holdOn) {
          char hBan[64], hTime[16];
          hud_pure::formatLapTimeMs(hs.lastFinishSec, hTime, sizeof(hTime));
          const char *resTag =
              (hs.track.lapHoldKind == 2)
                  ? (hs.friendsModeLocked
                         ? (isEs ? "¡NUEVO P1!" : "NEW P1!")
                         : (isEs ? "MEJOR COCHE" : "CAR BEST"))
                  : ((hs.track.lapHoldKind == 1)
                         ? (isEs ? "TU MEJOR PB" : "PERSONAL BEST")
                         : (isEs ? "VUELTA" : "LAP DONE"));
          snprintf(hBan, sizeof(hBan), "L%02u  %s  ·  %s",
                   (unsigned)hs.track.lapHoldNo, hTime, resTag);
          const uint16_t hBg = hudCol(PAL_SURFACE, ng);
          canvas.fillRoundRect(60, 82, 480, 28, 6, hBg);
          canvas.drawRoundRect(60, 82, 480, 28, 6, brdCol);
          const HudAaFont &hbf = hudPickFitFont(FONT_UI_MD, hBan, 464);
          hudDrawAaText(canvas, hbf, hBan, SCREEN_WIDTH / 2,
                        82 + (28 - (int)hbf.capHeight) / 2, textCol, hBg, 1);
        }

        if (hs.friendsModeLocked && st.type == TYPE_TRACK) {
          // Friends Mode BIG side-by-side dual deltas: VS BEST (left) | VS LAST
          // (right), sized as large as fits in each 288px half.
          const float fBestRef = (hs.track.overallBestLapSec > 0.1f)
                                     ? hs.track.overallBestLapSec
                                     : hs.track.bestLapSec;
          const float fLastRef =
              holdOn ? hs.track.prevLastLapSec : hs.lastFinishSec;
          const float fCurPred =
              holdOn ? hs.lastFinishSec : hs.track.predLapSec;
          const bool hasBestD = (fBestRef > 0.1f && fCurPred > 0.1f);
          const bool hasLastD = (fLastRef > 0.1f && fCurPred > 0.1f);
          const float dBest = hasBestD ? (fCurPred - fBestRef) : 0.0f;
          const float dLast = hasLastD ? (fCurPred - fLastRef) : 0.0f;

          char bestStr[16], lastStr[16];
          if (hasBestD)
            snprintf(bestStr, sizeof(bestStr), "%+.2f", (double)dBest);
          else
            snprintf(bestStr, sizeof(bestStr), "-.--");
          if (hasLastD)
            snprintf(lastStr, sizeof(lastStr), "%+.2f", (double)dLast);
          else
            snprintf(lastStr, sizeof(lastStr), "-.--");

          const uint16_t bCol =
              !hasBestD ? hudCol(PAL_MUTED, ng)
                        : hudCol(dBest <= -pThresh
                                     ? PAL_PURPLE
                                     : (dBest <= 0.0f ? PAL_GREEN : PAL_RED),
                                 ng);
          const uint16_t lCol =
              !hasLastD ? hudCol(PAL_MUTED, ng)
                        : hudCol(dLast <= 0.0f ? PAL_GREEN : PAL_RED, ng);

          const int areaTop = holdOn ? 114 : 82;
          const int areaBot = 242;
          const int lblY = areaTop + 2;
          const int numTop = areaTop + 24;
          const int numSpan = areaBot - numTop;

          // Center divider between BEST and LAST halves
          canvas.drawFastVLine(300, areaTop + 4, areaBot - areaTop - 8,
                               hudCol(PAL_BORDER, ng));

          // Column headers (compact so the numbers get maximum height)
          const char *bLbl = isEs ? "VS MEJOR" : "VS BEST";
          const char *lLbl = isEs ? "VS ÚLTIMA" : "VS LAST";
          hudDrawAaText(canvas, FONT_UI_SM, bLbl, 150, lblY,
                        hs.colorFillOn ? PAL_PRIMARY : hudCol(PAL_MUTED, ng),
                        boxBg, 1);
          hudDrawAaText(canvas, FONT_UI_SM, lLbl, 450, lblY,
                        hs.colorFillOn ? PAL_PRIMARY : hudCol(PAL_MUTED, ng),
                        boxBg, 1);

          // Pick largest tabular font that fits each 286px-wide half
          static const HudAaFont *const dualDeltaFonts[] = {
              &FONT_NUM_HERO, &FONT_NUM_XL, &FONT_NUM_LG, &FONT_NUM_MD,
              &FONT_NUM_SM};
          const HudAaFont &bf =
              pickTabularNumFont(bestStr, 286, numSpan - 2, dualDeltaFonts, 5);
          const int bY = numTop + (numSpan - (int)bf.capHeight) / 2;
          drawTabularNumText(canvas, bf, bestStr, 150, bY, bCol, boxBg, 6,
                             numTop, 288, numSpan);

          const HudAaFont &lf =
              pickTabularNumFont(lastStr, 286, numSpan - 2, dualDeltaFonts, 5);
          const int lY = numTop + (numSpan - (int)lf.capHeight) / 2;
          drawTabularNumText(canvas, lf, lastStr, 450, lY, lCol, boxBg, 306,
                             numTop, 288, numSpan);
        } else {
          const int areaTop = holdOn ? 116 : 84;
          const int areaBot = 240;
          const int areaSpan = areaBot - areaTop;
          const HudAaFont &df = pickTabularNumFont(deltaStr, 568, areaSpan - 6,
                                                   heroDeltaFonts, 5);
          const int deltaY = areaTop + (areaSpan - (int)df.capHeight) / 2;
          drawTabularNumText(canvas, df, deltaStr, SCREEN_WIDTH / 2, deltaY,
                             hs.colorFillOn ? PAL_PRIMARY : textCol, boxBg, 4,
                             areaTop, SCREEN_WIDTH - 8, areaSpan);
        }

        if (showPreflightNow) {
          drawPitPreflightBar(hs, st, boxBg);
        }
      }
      s_vpCache.heroKey = curHeroKey;
    }

    if (activeDeltaWithBar) {
      // Wide 25Hz Center-Zero Horizontal Delta Bar (y=246..278) updated
      // independently from the 10Hz giant hero numeral
      const int refW = 86;
      const int barX = 16;
      const int barW = SCREEN_WIDTH - 16 - refW - 22; // 476 px
      const int barCx = barX + barW / 2;
      const int barY = 250;
      const int barH = 22;
      const float maxScaleSec = hudAutoDeltaScaleSec(hs, st.type);
      const float normD =
          constrain(fabsf(shownDeltaBar) / maxScaleSec, 0.0f, 1.0f);
      const int maxHalfPx = (barW / 2) - 5;
      const int fillPx =
          constrain((int)lroundf(normD * (float)maxHalfPx), 0, maxHalfPx);
      const bool barAhead = (shownDeltaBar <= 0.0f);
      uint32_t curDeltaBarKey = 2166136261UL;
      curDeltaBarKey = vpFnvMix(
          curDeltaBarKey,
          ((uint32_t)fillPx) | (barAhead ? 0x1000U : 0U) |
              (isPurple ? 0x2000U : 0U) | (isGreen ? 0x4000U : 0U) |
              (chasingOverall ? 0x8000U : 0U) | ((uint32_t)boxBg << 16));
      curDeltaBarKey =
          vpFnvMix(curDeltaBarKey, (ng ? 1U : 0U) | ((uint32_t)lang << 2));
      if (!partialFrame || curDeltaBarKey != s_vpCache.deltaBarKey) {
        if (partialFrame) {
          canvas.fillRect(3, 246, SCREEN_WIDTH - 6, 33, boxBg);
        }
        canvas.fillRoundRect(barX, barY, barW, barH, 5,
                             hudCol(PAL_SURFACE, ng));
        canvas.drawRoundRect(barX, barY, barW, barH, 5, hudCol(PAL_BORDER, ng));
        if (fillPx >= 2) {
          if (barAhead) {
            const uint16_t bCol = hudCol(isPurple ? PAL_PURPLE : PAL_GREEN, ng);
            canvas.fillRoundRect(barCx + 2, barY + 2, fillPx, barH - 4, 3,
                                 bCol);
          } else {
            const uint16_t bCol = hudCol(PAL_RED, ng);
            canvas.fillRoundRect(barCx - 2 - fillPx, barY + 2, fillPx, barH - 4,
                                 3, bCol);
          }
        }
        canvas.fillRect(barCx - 1, barY - 2, 3, barH + 4,
                        hudCol(PAL_PRIMARY, ng));

        const int refX = barX + barW + 8;
        const uint16_t refBg = hudCol(PAL_SURFACE, ng);
        canvas.fillRoundRect(refX, barY - 2, refW, barH + 4, 6, refBg);
        canvas.drawRoundRect(refX, barY - 2, refW, barH + 4, 6, refCol);
        const HudAaFont &rf = hudPickFitFont(FONT_UI_SUB, refTag, refW - 8);
        hudDrawAaText(canvas, rf, refTag, refX + refW / 2,
                      (barY - 2) + ((barH + 4) - (int)rf.capHeight) / 2, refCol,
                      refBg, 1);
        s_vpCache.deltaBarKey = curDeltaBarKey;
      }
    }

    // Bottom Tri-Strip (y=290..450): Current Lap | Gear/EV | Speed (NEVER
    // overlapped!)
    char chronoStr[20], chronoLbl[24];
    uint16_t chronoLblCol = PAL_MUTED;
    uint16_t chronoValCol = PAL_PRIMARY;
    const float dispElap =
        s_text10HzValid ? s_latchedElapsedSec : hs.elapsedSec;
    if (holdOn) {
      snprintf(chronoLbl, sizeof(chronoLbl), "%s L%02u", hudTr(STR_LIVE, lang),
               (unsigned)hs.lapNum);
      uint32_t mins = (uint32_t)dispElap / 60;
      float secs = dispElap - (mins * 60);
      snprintf(chronoStr, sizeof(chronoStr), "%u:%04.1f", mins, secs);
      chronoLblCol = PAL_MUTED;
    } else if (badGpsPos && hs.runState == STATE_IDLE) {
      snprintf(chronoLbl, sizeof(chronoLbl), "%s",
               hudTr(st.type == TYPE_TRACK ? STR_LAP_TIME : STR_CHRONO, lang));
      snprintf(chronoStr, sizeof(chronoStr), "--:--.-");
      chronoValCol = PAL_MUTED;
    } else if (st.type == TYPE_TRACK && hs.track.pitLimiterOn) {
      snprintf(chronoLbl, sizeof(chronoLbl), "%s",
               hudTr(STR_PIT_LIMIT_SHORT, lang));
      uint32_t mins = (uint32_t)dispElap / 60;
      float secs = dispElap - (mins * 60);
      snprintf(chronoStr, sizeof(chronoStr), "%u:%04.1f", mins, secs);
      chronoLblCol = chronoValCol = PAL_PURPLE;
    } else if (isOutlap || (st.type == TYPE_TRACK && !holdOn &&
                            hs.track.curLapFlag == LAP_OUTLAP)) {
      snprintf(chronoLbl, sizeof(chronoLbl), "OUTLAP");
      uint32_t mins = (uint32_t)dispElap / 60;
      float secs = dispElap - (mins * 60);
      snprintf(chronoStr, sizeof(chronoStr), "%u:%04.1f", mins, secs);
      chronoLblCol = chronoValCol = PAL_AMBER;
    } else {
      snprintf(chronoLbl, sizeof(chronoLbl), "%s",
               hudTr(st.type == TYPE_TRACK ? STR_LAP_TIME : STR_CHRONO, lang));
      uint32_t mins = (uint32_t)dispElap / 60;
      float secs = dispElap - (mins * 60);
      snprintf(chronoStr, sizeof(chronoStr), "%u:%04.1f", mins, secs);
    }
    if (showHudEdgeStrip) {
      drawCompactHudTrackEdgeBar(hs, hudEdge, 290, partialFrame, ng);
      drawTriStrip(320, 300, 400, chronoLbl, chronoStr, chronoLblCol,
                   chronoValCol, false, true);
    } else {
      drawTriStrip(290, 300, 400, chronoLbl, chronoStr, chronoLblCol,
                   chronoValCol, false, true);
    }

    s_vpCache.cachedView = 0;
    s_vpCache.shellKey = curShellKey;
    s_vpCache.hadTransientOverlay = hasOverlayNow;
    s_vpCache.valid = !hasOverlayNow;
  }

  // ========================================================================
  // VIEW 1: CRONO (SHARED UNIFIED HEADER + HEIGHT-FITTED HERO +
  // FOOTER/PREFLIGHT)
  // ========================================================================
  else if (hs.activeView == 1) {
    // y=0..18 Top Progress / 12 Micro-Sectors Bar
    uint32_t curMicroKey = 2166136261UL;
    int curMicroIdx = 0;
    int pW = 0;
    if (st.type == TYPE_TRACK) {
      const float trackLenM = max(100.0f, st.lengthKm * 1000.0f);
      curMicroIdx =
          constrain((int)floorf((hs.distMeters / trackLenM) * 12.0f), 0, 11);
      const int activeIdx =
          (hs.distMeters > 0.0f && hs.runState == STATE_RUNNING) ? curMicroIdx
                                                                 : -1;
      curMicroKey = vpFnvMix(curMicroKey,
                             (ng ? 1U : 0U) | ((uint32_t)(activeIdx + 2) << 4));
      for (int m = 0; m < 12; m++) {
        curMicroKey = vpFnvMix(curMicroKey, (uint32_t)hs.f1MicroSectors[m]);
      }
    } else {
      float prog = constrain(hs.distMeters / max(100.0f, st.lengthKm * 1000.0f),
                             0.0f, 1.0f);
      pW = (int)roundf(prog * SCREEN_WIDTH);
      curMicroKey = vpFnvMix(curMicroKey, (ng ? 1U : 0U) | ((uint32_t)pW << 4) |
                                              0x80000000U);
    }
    if (!partialFrame || curMicroKey != s_vpCache.topBarKey) {
      canvas.fillRect(0, 0, SCREEN_WIDTH, 18, hudCol(PAL_BG, ng));
      if (st.type == TYPE_TRACK) {
        for (int m = 0; m < 12; m++) {
          uint8_t ms = hs.f1MicroSectors[m];
          uint16_t mc = PAL_SURFACE;
          if (ms == 2)
            mc = PAL_PURPLE;
          else if (ms == 1)
            mc = PAL_GREEN;
          else if (ms == 3)
            mc = PAL_AMBER;
          else if (ms == 4)
            mc = COLOR_CYAN;
          const int bx = 4 + m * 49;
          canvas.fillRoundRect(bx, 3, 45, 12, 3, hudCol(mc, ng));
          if (hs.distMeters > 0.0f && hs.runState == STATE_RUNNING &&
              m == curMicroIdx) {
            canvas.drawRoundRect(bx, 3, 45, 12, 3, hudCol(PAL_PRIMARY, ng));
          }
        }
      } else {
        canvas.fillRect(
            0, 0, pW, 18,
            hudCol(isHillClimbActive(hs, st) ? COLOR_EMERALD_BRIGHT : PAL_AMBER,
                   ng));
      }
      s_vpCache.topBarKey = curMicroKey;
    }

    const bool holdOn = (st.type == TYPE_TRACK && hs.track.lapHoldSec > 0.0f &&
                         hs.lastFinishSec > 0.01f);
    const bool badGps1 =
        (!hs.demoSimOn && !holdOn && hs.runState == STATE_IDLE &&
         (!hs.gpsFixOk || hs.satsUsed < 6));
    const uint16_t holdCol =
        (hs.track.lapHoldKind == 2)
            ? PAL_PURPLE
            : ((hs.track.lapHoldKind == 1) ? PAL_GREEN : PAL_AMBER);

    const uint32_t curSubHdrKey = calcUnifiedHeaderKey(hs, st, preNote, holdOn);
    if (!partialFrame || curSubHdrKey != s_vpCache.subHdrKey) {
      drawUnifiedDrivingHeader(hs, st, preNote, holdOn);
      s_vpCache.subHdrKey = curSubHdrKey;
    }

    char chronoStr[20];
    uint16_t heroCol = PAL_PRIMARY;
    if (holdOn) {
      hud_pure::formatLapTimeMs(hs.lastFinishSec, chronoStr, sizeof(chronoStr));
      heroCol = holdCol;
    } else if (badGps1) {
      snprintf(chronoStr, sizeof(chronoStr), "--:--.--");
      heroCol = PAL_MUTED;
    } else {
      const float dispElap =
          s_text10HzValid ? s_latchedElapsedSec : hs.elapsedSec;
      uint32_t mins = (uint32_t)dispElap / 60;
      float secs = dispElap - (mins * 60);
      snprintf(chronoStr, sizeof(chronoStr), "%u:%05.2f", mins, secs);
    }

    const bool stationaryWait1 = (badGps1 && hs.speedKph < 2.0f);
    const int c1Top = 80;
    const int c1Span = 160; // y=80..240 (leaves y=242..288 strictly for footer
                            // or pre-flight bar)
    uint32_t curHeroKey = 2166136261UL;
    curHeroKey = vpFnvStr(curHeroKey, chronoStr, 20);
    curHeroKey = vpFnvMix(curHeroKey, (uint32_t)heroCol | (ng ? 0x10000U : 0U) |
                                          (holdOn ? 0x20000U : 0U) |
                                          (stationaryWait1 ? 0x40000U : 0U) |
                                          ((uint32_t)hs.satsUsed << 20));
    if (!partialFrame || curHeroKey != s_vpCache.heroKey) {
      canvas.fillRect(0, c1Top, SCREEN_WIDTH, c1Span, hudCol(PAL_BG, ng));
      if (holdOn) {
        const uint16_t hc = hudCol(holdCol, ng);
        canvas.drawRect(4, c1Top + 1, SCREEN_WIDTH - 8, c1Span - 2, hc);
        canvas.drawRect(5, c1Top + 2, SCREEN_WIDTH - 10, c1Span - 4, hc);
        char freezeLbl[36];
        const char *resTag =
            (hs.track.lapHoldKind == 2)
                ? (isEs ? "MEJOR COCHE" : "CAR BEST")
                : ((hs.track.lapHoldKind == 1)
                       ? (isEs ? "TU MEJOR PB" : "PERSONAL BEST")
                       : (isEs ? "COMPLETADA" : "LAP DONE"));
        snprintf(freezeLbl, sizeof(freezeLbl), "L%02u · %s (%+.2f)",
                 (unsigned)hs.track.lapHoldNo, resTag,
                 (double)hs.lastFinishDelta);
        hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, freezeLbl, 540),
                      freezeLbl, SCREEN_WIDTH / 2, c1Top + 8, hc,
                      hudCol(PAL_BG, ng), 1);
      }
      static const HudAaFont *const c1Fonts[] = {&FONT_NUM_MEGA, &FONT_NUM_HERO,
                                                 &FONT_NUM_XL, &FONT_NUM_LG};
      const int numTop = holdOn ? (c1Top + 30) : (c1Top + 4);
      const int numSpan =
          holdOn ? (c1Span - 34)
                 : (stationaryWait1 ? (c1Span - 44) : (c1Span - 8));
      const HudAaFont &cf =
          pickTabularNumFont(chronoStr, 568, numSpan - 4, c1Fonts, 4);
      drawTabularNumText(canvas, cf, chronoStr, SCREEN_WIDTH / 2,
                         numTop + (numSpan - (int)cf.capHeight) / 2,
                         hudCol(heroCol, ng), hudCol(PAL_BG, ng), 6, numTop,
                         SCREEN_WIDTH - 12, numSpan);
      if (stationaryWait1) {
        char waitBuf[44];
        snprintf(waitBuf, sizeof(waitBuf),
                 isEs ? "Buscando satélites... %u/6"
                      : "Searching for satellites... %u/6",
                 (unsigned)hs.satsUsed);
        const HudAaFont &wf = hudPickFitFont(FONT_UI_LG, waitBuf, 568);
        hudDrawAaText(canvas, wf, waitBuf, SCREEN_WIDTH / 2,
                      200 + (40 - (int)wf.capHeight) / 2, hudCol(PAL_AMBER, ng),
                      hudCol(PAL_BG, ng), 1);
      }
      s_vpCache.heroKey = curHeroKey;
    }

    // y=242..288: Pit-Lane Pre-Flight Bar (when stopped & idle) OR Muted Footer
    uint8_t sIdx = min((int)hs.stageIdx, (int)STAGE_COUNT - 1);
    float bestS = (st.type == TYPE_TRACK)
                      ? hs.track.bestLapSec
                      : ((hs.bestTimeSec[sIdx] > 0.0f) ? hs.bestTimeSec[sIdx]
                                                       : st.targetSec);
    char bestBuf[14], lastBuf[14], metaStr[96];
    if (bestS > 0.0f)
      hud_pure::formatLapTimeMs(bestS, bestBuf, sizeof(bestBuf));
    else
      snprintf(bestBuf, sizeof(bestBuf), "--:--.--");
    if (hs.lastFinishSec > 0.01f)
      hud_pure::formatLapTimeMs(hs.lastFinishSec, lastBuf, sizeof(lastBuf));
    else
      snprintf(lastBuf, sizeof(lastBuf), "--:--.--");

    if (st.type == TYPE_TRACK && hs.friendsModeLocked) {
      const float fBestRef = (hs.track.overallBestLapSec > 0.1f)
                                 ? hs.track.overallBestLapSec
                                 : hs.track.bestLapSec;
      const float fLastRef =
          holdOn ? hs.track.prevLastLapSec : hs.lastFinishSec;
      const float fCurPred = holdOn ? hs.lastFinishSec : hs.track.predLapSec;
      char dBestBuf[16] = "--.--", dLastBuf[16] = "--.--";
      if (fBestRef > 0.1f && fCurPred > 0.1f)
        snprintf(dBestBuf, sizeof(dBestBuf), "%+.2f",
                 (double)(fCurPred - fBestRef));
      if (fLastRef > 0.1f && fCurPred > 0.1f)
        snprintf(dLastBuf, sizeof(dLastBuf), "%+.2f",
                 (double)(fCurPred - fLastRef));
      snprintf(metaStr, sizeof(metaStr), "%s %s (%s) · %s %s (%s)",
               isEs ? "MEJ" : "BEST", bestBuf, dBestBuf,
               isEs ? "ÚLT" : "LAST", lastBuf, dLastBuf);
    } else if (st.type == TYPE_TRACK) {
      snprintf(metaStr, sizeof(metaStr), "%s %s  ·  %s %s  ·  L%02u · S%u",
               isEs ? "MEJ" : "BEST", bestBuf, isEs ? "ÚLT" : "LAST", lastBuf,
               (unsigned)max<uint16_t>(1, hs.lapNum),
               (unsigned)max<uint16_t>(1, hs.activeStintNum));
    } else if (isHillClimbActive(hs, st)) {
      const float aScl = hs.unitsImperial ? 3.28084f : 1.0f;
      snprintf(metaStr, sizeof(metaStr), "%s %s · %+d%s · %s %.0f %s",
               isEs ? "MEJ" : "BEST", bestBuf,
               (int)lroundf(s_hcClimbGainM * aScl),
               hs.unitsImperial ? "ft" : "m", isEs ? "MÁX" : "TOP",
               fmtSpeed(hs.topSpeedKph, hs.unitsImperial),
               speedUnitStr(hs.unitsImperial));
    } else {
      snprintf(metaStr, sizeof(metaStr), "%s %s  ·  %s %.0f %s",
               isEs ? "MEJOR" : "BEST", bestBuf, isEs ? "MÁX" : "TOP",
               fmtSpeed(hs.topSpeedKph, hs.unitsImperial),
               speedUnitStr(hs.unitsImperial));
    }
    uint32_t curMetaKey = vpFnvStr(2166136261UL, metaStr, 96);
    curMetaKey = vpFnvMix(
        curMetaKey,
        (ng ? 1U : 0U) | (showPreflightNow ? 2U : 0U) |
            (s_handoverPromptActive ? 4U : 0U) |
            (s_imuRemountTiltWarn ? 8U : 0U) | ((uint32_t)hs.satsUsed << 8) |
            ((uint32_t)min(90, (int)lroundf(s_imuRemountTiltDeg)) << 16));
    if (showPreflightNow) {
      const DriverProfile &pfDrv =
          hs.drivers[hs.activeDriverIdx % MAX_DRIVER_PROFILES];
      curMetaKey = vpFnvStr(curMetaKey, pfDrv.tag, 4);
      curMetaKey = vpFnvStr(curMetaKey, hs.activeTrackName, 24);
    }
    if (!partialFrame || curMetaKey != s_vpCache.metaKey) {
      canvas.fillRect(0, 242, SCREEN_WIDTH, 47, hudCol(PAL_BG, ng));
      if (showPreflightNow) {
        drawPitPreflightBar(hs, st, hudCol(PAL_BG, ng));
      } else {
        static const HudAaFont *const m1Fonts[] = {&FONT_UI_MD, &FONT_UI_SUB,
                                                   &FONT_UI_SM};
        const HudAaFont &mf = hudPickFitFont(metaStr, 580, m1Fonts, 3);
        hudDrawAaText(canvas, mf, metaStr, SCREEN_WIDTH / 2,
                      244 + (42 - (int)mf.capHeight) / 2, hudCol(PAL_MUTED, ng),
                      hudCol(PAL_BG, ng), 1);
      }
      s_vpCache.metaKey = curMetaKey;
    }
    // y=290..450 3-Col Tri-Strip (Live Lap/Sector | Gear/EV | Speed)
    char secLbl[24], secVal[20];
    uint16_t secLblCol = PAL_MUTED;
    uint16_t secValCol = PAL_PRIMARY;
    if (st.type == TYPE_TRACK && holdOn) {
      snprintf(secLbl, sizeof(secLbl), "%s L%02u", hudTr(STR_LIVE, lang),
               (unsigned)hs.lapNum);
      const float dispElap =
          s_text10HzValid ? s_latchedElapsedSec : hs.elapsedSec;
      uint32_t lMins = (uint32_t)dispElap / 60;
      float lSecs = dispElap - (lMins * 60);
      snprintf(secVal, sizeof(secVal), "%u:%04.1f", lMins, lSecs);
      secLblCol = COLOR_CYAN;
      secValCol = PAL_PRIMARY;
    } else if (st.type == TYPE_TRACK) {
      int curS = constrain((int)hs.track.lastCrossedIdx + 1, 0, 2);
      snprintf(secLbl, sizeof(secLbl), "%s %d", hudTr(STR_SECTOR, lang),
               curS + 1);
      float stVal = (hs.track.curSec[curS] > 0.0f) ? hs.track.curSec[curS]
                                                   : hs.track.bestSec[curS];
      if (stVal > 0.0f)
        snprintf(secVal, sizeof(secVal), "%.1f", stVal);
      else
        snprintf(secVal, sizeof(secVal), "--.-");
      if (hs.track.curSecState[curS] == 2)
        secValCol = PAL_PURPLE;
      else if (hs.track.curSecState[curS] == 1)
        secValCol = PAL_GREEN;
      else if (hs.track.curSecState[curS] == 3)
        secValCol = PAL_AMBER;
    } else if (isHillClimbActive(hs, st)) {
      snprintf(secLbl, sizeof(secLbl), "%s", isEs ? "A META" : "TO FIN");
      const float remM = max(0.0f, st.lengthKm * 1000.0f - hs.distMeters);
      if (hs.unitsImperial) {
        const float remMi = remM / 1609.344f;
        if (remMi < 0.25f)
          snprintf(secVal, sizeof(secVal), "%.0fft", (double)(remM * 3.28084f));
        else
          snprintf(secVal, sizeof(secVal), "%.2fmi", (double)remMi);
      } else {
        if (remM < 1000.0f)
          snprintf(secVal, sizeof(secVal), "%.0fm", (double)remM);
        else
          snprintf(secVal, sizeof(secVal), "%.2fkm", (double)(remM / 1000.0f));
      }
      secLblCol = COLOR_CYAN;
      secValCol = PAL_PRIMARY;
    } else {
      snprintf(secLbl, sizeof(secLbl), "%s", hudTr(STR_TO_NEXT, lang));
      snprintf(secVal, sizeof(secVal), "%.0fm", max(0.0f, preNote.distToNext));
      secValCol = PAL_PRIMARY;
    }
    if (showHudEdgeStrip) {
      drawCompactHudTrackEdgeBar(hs, hudEdge, 290, partialFrame, ng);
      drawTriStrip(320, 250, 400, secLbl, secVal, secLblCol, secValCol, false,
                   true);
    } else {
      drawTriStrip(290, 250, 400, secLbl, secVal, secLblCol, secValCol, false,
                   true);
    }

    TrackProEngine::renderBrakeMarkerPopup(canvas, hs);
    s_vpCache.cachedView = 1;
    s_vpCache.shellKey = curShellKey;
    s_vpCache.hadTransientOverlay = hasOverlayNow;
    s_vpCache.valid = !hasOverlayNow;
  }

  // ========================================================================
  // VIEW 2: FULL-SCREEN TURN SPLASH (RALLY/TRACK) OR DRAG HUB (#dView-2)
  // ========================================================================
  else if (hs.activeView == 2) {
    if (st.type == TYPE_DRAG) {
      uint16_t dCol = hudCol(
          hs.drag.falseStart
              ? COLOR_RED
              : (hs.runState == STATE_RUNNING ? COLOR_CYAN : COLOR_EMERALD),
          ng);
      canvas.fillRect(0, 12, SCREEN_WIDTH, SCREEN_HEIGHT - 12, COLOR_BG);

      // Header bar (y=12..62)
      uint16_t pillYlw = hudCol(COLOR_YELLOW, ng);
      canvas.fillRoundRect(14, 20, 148, 34, 6, pillYlw);
      hudDrawAaText(canvas, FONT_UI_MD,
                    hs.stageIdx == 0
                        ? "FREE DRAG"
                        : (st.lengthKm > 0.6f ? "1/2 MI DRAG" : "1/4 MI DRAG"),
                    88, 28, COLOR_BG, pillYlw, 1);

      const bool isPro = (hs.drag.treeType == TREE_PRO);
      canvas.fillRoundRect(178, 20, 114, 34, 6,
                           hudCol(!isPro ? COLOR_CYAN : COLOR_PANEL, ng));
      canvas.drawRoundRect(178, 20, 114, 34, 6,
                           hudCol(!isPro ? COLOR_WHITE : COLOR_BORDER, ng));
      hudDrawAaText(canvas, FONT_UI_SM, "SPT 0.5s", 235, 31,
                    hudCol(!isPro ? COLOR_BG : COLOR_GRAY, ng),
                    hudCol(!isPro ? COLOR_CYAN : COLOR_PANEL, ng), 1);

      canvas.fillRoundRect(300, 20, 114, 34, 6,
                           hudCol(isPro ? COLOR_YELLOW : COLOR_PANEL, ng));
      canvas.drawRoundRect(300, 20, 114, 34, 6,
                           hudCol(isPro ? COLOR_WHITE : COLOR_BORDER, ng));
      hudDrawAaText(canvas, FONT_UI_SM, "PRO 0.4s", 357, 31,
                    hudCol(isPro ? COLOR_BG : COLOR_GRAY, ng),
                    hudCol(isPro ? COLOR_YELLOW : COLOR_PANEL, ng), 1);

      canvas.fillRoundRect(466, 20, 120, 34, 6, hudCol(COLOR_PANEL, ng));
      canvas.drawRoundRect(466, 20, 120, 34, 6, hudCol(COLOR_BORDER, ng));
      hudDrawAaText(canvas, FONT_UI_MD, hudTr(STR_MENU, lang), 526, 28,
                    hudCol(COLOR_WHITE, ng), hudCol(COLOR_PANEL, ng), 1);

      canvas.drawFastHLine(0, 62, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));

      // Twin ET + Trap Cards (y=72..282)
      uint16_t cardBg = hudCol(COLOR_PANEL, ng);
      canvas.fillRoundRect(14, 72, 280, 198, 10, cardBg);
      canvas.drawRoundRect(14, 72, 280, 198, 10, hudCol(COLOR_BORDER, ng));
      canvas.fillRoundRect(306, 72, 280, 198, 10, cardBg);
      canvas.drawRoundRect(306, 72, 280, 198, 10, dCol);

      char buf[96];
      hudDrawAaText(canvas, FONT_UI_SM,
                    hs.unitsImperial ? "0-60 MPH" : "0-100 KPH", 30, 86,
                    hudCol(COLOR_GRAY, ng), cardBg, 0);
      snprintf(buf, sizeof(buf), "%.2fs",
               hs.unitsImperial ? hs.drag.t0_60mph : hs.drag.t0_100kph);
      hudDrawAaText(canvas, FONT_NUM_MD, buf, 30, 112, hudCol(COLOR_WHITE, ng),
                    cardBg, 0);
      hudDrawAaText(canvas, FONT_UI_SM, "60 FT / 100-200", 30, 188,
                    hudCol(COLOR_GRAY, ng), cardBg, 0);
      snprintf(buf, sizeof(buf), "%.2f / %.2f", hs.drag.t60ft,
               hs.drag.t100_200kph);
      hudDrawAaText(canvas, FONT_UI_XL, buf, 30, 214, hudCol(COLOR_CYAN, ng),
                    cardBg, 0);

      hudDrawAaText(
          canvas, FONT_UI_SM,
          hs.stageIdx == 0
              ? hudTr(hs.freeGateSeparated && hs.customFinValid[0]
                          ? STR_FREE_GPS_ET
                          : STR_FREE_14_ET,
                      lang)
              : hudTr(st.lengthKm > 0.6f ? STR_HALF_MI_ET : STR_QTR_MI_ET,
                      lang),
          322, 86, hudCol(COLOR_GRAY, ng), cardBg, 0);
      snprintf(buf, sizeof(buf), "%.3fs", hs.drag.tQuarter);
      hudDrawAaText(canvas, FONT_NUM_MD, buf, 322, 112, dCol, cardBg, 0);
      hudDrawAaText(canvas, FONT_UI_SM, hudTr(STR_MILE_TRAP_LBL, lang), 322,
                    188, hudCol(COLOR_GRAY, ng), cardBg, 0);
      snprintf(buf, sizeof(buf), "%.3fs @%.0f %s", hs.drag.t1_8th,
               fmtSpeed(hs.drag.trapKph, hs.unitsImperial),
               speedUnitStr(hs.unitsImperial));
      hudDrawAaText(canvas, FONT_UI_XL, buf, 322, 214, hudCol(COLOR_AMBER, ng),
                    cardBg, 0);

      // Progress bar & checkpoints strip (y=282..374)
      canvas.fillRoundRect(14, 282, 572, 90, 10, cardBg);
      canvas.drawRoundRect(14, 282, 572, 90, 10, hudCol(COLOR_BORDER, ng));
      const uint8_t dragStIdx = (hs.stageIdx < STAGE_COUNT) ? hs.stageIdx : 0;
      snprintf(buf, sizeof(buf),
               isEs ? "R/T %+.3fs · PEND %+.1f%% · PICO %.2fG · MEJOR %.2fs"
                    : "R/T %+.3fs   ·   SLOPE %+.1f%%   ·   PEAK %.2fG   ·   "
                      "BEST %.2fs",
               hs.drag.hasReaction ? hs.drag.reactionTime : 0.0f,
               hs.drag.slopePct, hs.peakAccelG, hs.bestTimeSec[dragStIdx]);
      hudDrawAaText(canvas, FONT_UI_SM, buf, SCREEN_WIDTH / 2, 298,
                    hudCol(COLOR_GRAY, ng), cardBg, 1);
      float dProg = constrain(
          hs.distMeters / max(100.0f, st.lengthKm * 1000.0f), 0.0f, 1.0f);
      canvas.fillRoundRect(30, 328, 540, 20, 6, COLOR_BG);
      int dPw = (int)roundf(dProg * 540.0f);
      if (dPw > 4)
        fillHorizGradient565(canvas, 30, 328, dPw, 20,
                             hudCol(COLOR_EMERALD_BRIGHT, ng),
                             hudCol(COLOR_CYAN, ng));

      // Interactive Bottom Action Bar
      if (hs.runState != STATE_RUNNING) {
        const char *stTreeLbl = hudTr(STR_STAGE_TREE_BTN, lang);
        uint16_t em = hudCol(COLOR_EMERALD, ng);
        canvas.fillRoundRect(14, 386, 414, 54, 8, em);
        canvas.drawRoundRect(14, 386, 414, 54, 8, hudCol(COLOR_WHITE, ng));
        hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, stTreeLbl, 396),
                      stTreeLbl, 221, 404, COLOR_BG, em, 1);
      } else {
        const char *runLbl = hudTr(STR_PASS_RUNNING, lang);
        canvas.fillRoundRect(14, 386, 414, 54, 8, cardBg);
        canvas.drawRoundRect(14, 386, 414, 54, 8, hudCol(COLOR_CYAN, ng));
        hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, runLbl, 396), runLbl,
                      221, 404, hudCol(COLOR_CYAN, ng), cardBg, 1);
      }
      canvas.fillRoundRect(438, 386, 148, 54, 8, cardBg);
      canvas.drawRoundRect(438, 386, 148, 54, 8, hudCol(COLOR_BORDER, ng));
      hudDrawAaText(canvas, FONT_UI_MD, hudTr(STR_VIEW_NEXT, lang), 512, 404,
                    hudCol(COLOR_WHITE, ng), cardBg, 1);
    } else if (hudUseView2TrackMap(hs, st)) {
      renderView2TrackMap(hs, st, ng, false, partialFrame, &bottomOverlapDirty);
      s_vpCache.cachedView = 2;
      s_vpCache.shellKey = curShellKey;
      s_vpCache.hadTransientOverlay = hasOverlayNow;
      s_vpCache.valid = !hasOverlayNow;
    } else {
      const HudDisplayNote &n = preNote;
      bool isRedSev = (strcmp(n.sev, "RED") == 0);
      bool isAmberSev = (strcmp(n.sev, "AMBER") == 0);
      uint16_t sevCol =
          hudCol(isRedSev ? COLOR_RED
                          : (isAmberSev ? COLOR_AMBER : COLOR_EMERALD_BRIGHT),
                 ng);
      uint16_t sevFill =
          hudCol(isRedSev ? COLOR_RED_FILL
                          : (isAmberSev ? COLOR_AMBER_BG : COLOR_EMERALD_FILL),
                 ng);
      uint16_t leftBg = hs.colorFillOn ? sevFill : COLOR_BG;
      const bool urgPulse =
          (n.isUrgent && hs.runState == STATE_RUNNING &&
           n.distToNext <= 140.0f && ((millis() / 180UL) % 2UL) == 0);

      // Left 6-col (0..300) Severity Tile + Arrow + Grade
      canvas.fillRect(0, 12, 300, 306, leftBg);
      canvas.drawRect(0, 12, 300, 306, urgPulse ? COLOR_WHITE : sevCol);
      if (urgPulse) {
        canvas.drawRect(1, 13, 298, 304, COLOR_WHITE);
        canvas.drawRect(2, 14, 296, 302, COLOR_WHITE);
      }
      drawTurnArrow(150, 114, n.dir, hs.colorFillOn ? COLOR_WHITE : sevCol);
      static const HudAaFont *const grFonts[] = {&FONT_NUM_GRADE, &FONT_NUM_MD,
                                                 &FONT_UI_XL};
      const HudAaFont &gf = hudPickFitFont(n.grade, 272, grFonts, 3);
      int gradeY = 298 - (int)gf.capHeight;
      if (hs.colorFillOn) {
        hudDrawAaShadowText(canvas, gf, n.grade, 150, gradeY, COLOR_WHITE,
                            leftBg, 1, 0x0000);
      } else {
        hudDrawAaText(canvas, gf, n.grade, 150, gradeY, sevCol, leftBg, 1);
      }
      if (hs.runState == STATE_RUNNING && st.type == TYPE_RALLY) {
        hudDrawAaText(
            canvas, FONT_UI_SM, isEs ? "TOCA: REPETIR" : "TAP: REPEAT", 10, 18,
            hs.colorFillOn ? COLOR_WHITE : hudCol(COLOR_GRAY, ng), leftBg, 0);
      }

      // Right 6-col (300..600) Modifier, Badges, Distance & Approach Bar
      canvas.fillRect(300, 12, 300, 306, COLOR_BG);
      canvas.drawFastHLine(300, 12, 300, hudCol(COLOR_BORDER, ng));
      drawHudStatusBadges(588, 20, hs, 306);

      static const HudAaFont *const v2ModFonts[] = {&FONT_UI_XL, &FONT_UI_LG,
                                                    &FONT_UI_MD};
      const HudAaFont &m2f = hudPickFitFont(n.mod, 268, v2ModFonts, 3);
      canvas.setClipRect(316, 48, 272, 62);
      hudDrawAaText(canvas, m2f, n.mod, 318, 78 - (int)m2f.capHeight / 2,
                    hudCol(COLOR_WHITE, ng), COLOR_BG, 0);
      canvas.clearClipRect();

      canvas.drawFastHLine(318, 112, 266, hudCol(COLOR_BORDER, ng));
      hudDrawAaText(canvas, FONT_UI_LG, hudTr(STR_TO_NEXT_CORNER, lang), 318,
                    122, hudCol(COLOR_GRAY, ng), COLOR_BG, 0);

      char distStr[16];
      snprintf(distStr, sizeof(distStr), "%.0fm", n.distToNext);
      static const HudAaFont *const d2Fonts[] = {&FONT_NUM_HERO, &FONT_NUM_XL,
                                                 &FONT_NUM_LG, &FONT_NUM_MD};
      const HudAaFont &d2f = hudPickFitFont(distStr, 266, d2Fonts, 4);
      hudDrawAaText(canvas, d2f, distStr, 584,
                    152 + (120 - (int)d2f.capHeight) / 2,
                    hudCol(COLOR_CYAN, ng), COLOR_BG, 2);

      // Animated approach bar
      float appr = constrain(1.0f - (n.distToNext / 250.0f), 0.08f, 1.0f);
      int barY = (st.type == TYPE_TRACK) ? 276 : 284;
      canvas.fillRoundRect(318, barY, 266, 14, 4, hudCol(COLOR_DARK_GRAY, ng));
      canvas.fillRoundRect(318, barY, (int)roundf(appr * 266.0f), 14, 4,
                           sevCol);
      if (st.type == TYPE_TRACK) {
        char vminBuf[8], vmaxBuf[8], ts[40];
        if (hs.track.vminKph > 0.0f)
          snprintf(vminBuf, sizeof(vminBuf), "%.0f",
                   fmtSpeed(hs.track.vminKph, hs.unitsImperial));
        else
          snprintf(vminBuf, sizeof(vminBuf), "--");
        if (hs.track.vmaxKph > 0.0f)
          snprintf(vmaxBuf, sizeof(vmaxBuf), "%.0f",
                   fmtSpeed(hs.track.vmaxKph, hs.unitsImperial));
        else
          snprintf(vmaxBuf, sizeof(vmaxBuf), "--");
        snprintf(ts, sizeof(ts), "VMIN %s · VMAX %s", vminBuf, vmaxBuf);
        hudDrawAaText(canvas, FONT_UI_SUB, ts, 318, 296,
                      hudCol(COLOR_AMBER, ng), COLOR_BG, 0);
      }

      // Bottom 3-Col Strip (y=318..450)
      char nxtLbl[20];
      snprintf(nxtLbl, sizeof(nxtLbl), "%s", hudTr(STR_NEXT, lang));
      char nxtVal[36] = "CREST";
      if (st.type == TYPE_RALLY) {
        if (n.hasRecceNotes) {
          snprintf(nxtVal, sizeof(nxtVal), "%s", n.nextText);
          drawTriStrip(318, 250, 400, nxtLbl, nxtVal, COLOR_AMBER, COLOR_WHITE,
                       true, true);
        } else if (hs.stageIdx == 0 && !hs.demoSimOn) {
          snprintf(nxtLbl, sizeof(nxtLbl), "%s", hudTr(STR_FREE_MODE, lang));
          if (hs.freeGateSeparated && hs.customFinValid[0] &&
              (hs.gpsFixOk || hs.demoSimOn)) {
            float dFn = hudGpsDistMeters(
                hs.gpsLat, hs.gpsLon, hs.customFinLat[0], hs.customFinLon[0]);
            snprintf(nxtVal, sizeof(nxtVal), "%s %.0fm", isEs ? "MET" : "FIN",
                     dFn);
          } else {
            snprintf(nxtVal, sizeof(nxtVal), "%s",
                     hudTr(hs.freeGateSeparated ? STR_SEP_ST_FIN : STR_SF_LOOP,
                           lang));
          }
          drawTriStrip(318, 250, 400, nxtLbl, nxtVal, COLOR_AMBER, COLOR_WHITE,
                       false, true);
        } else {
          uint8_t nxtIdx = (hs.activePacenoteIdx + 1) % PACENOTE_COUNT;
          snprintf(nxtVal, sizeof(nxtVal), "%s %s", PACENOTES[nxtIdx].grade,
                   PACENOTES[nxtIdx].mod);
          drawTriStrip(318, 250, 400, nxtLbl, nxtVal, COLOR_AMBER, COLOR_WHITE,
                       true, true);
        }
      } else {
        snprintf(nxtLbl, sizeof(nxtLbl), "%s %u", isEs ? "VTA" : "LAP",
                 hs.lapNum);
        snprintf(nxtVal, sizeof(nxtVal), "%.0fm", hs.distMeters);
        drawTriStrip(318, 250, 400, nxtLbl, nxtVal, COLOR_AMBER, COLOR_WHITE,
                     false, true);
      }
    }
  }

  // ========================================================================
  // VIEW 3: MOTORSPORT G-METER & FRICTION CIRCLE (#dView-3)
  // ========================================================================
  else if (hs.activeView == 3) {
    uint8_t cr, cg, cb;
    getCombinedGToneRgbEx(hs.longG, hs.latG, hs.evMode, hs.evRegenKw,
                          (float)hs.evMaxRegenKw, hs.evFricG, cr, cg, cb);
    uint16_t combCol = hudCol(rgb888To565(cr, cg, cb), ng);
    float totG = hypotf(hs.latG, hs.longG);

    // Clean single-line 48px Header Bar
    canvas.fillRect(0, 0, SCREEN_WIDTH, 48, COLOR_BG);
    canvas.drawFastHLine(0, 48, SCREEN_WIDTH, hudCol(COLOR_BORDER, ng));

    int bRx = drawHudStatusBadges(590, 13, hs, 200);
    drawStatusPill(bRx, 13, "RST", COLOR_AMBER_BG, COLOR_AMBER, COLOR_AMBER, 50,
                   ng);
    bRx -= (max(50, hudTextWidth(FONT_UI_SUB, "RST") + 14) + 4);
    char gSpd[24];
    if (hs.gear == 0)
      snprintf(gSpd, sizeof(gSpd), "N · %.0f %s",
               fmtSpeed(hs.displaySpeedKph, hs.unitsImperial),
               speedUnitStr(hs.unitsImperial));
    else
      snprintf(gSpd, sizeof(gSpd), "G%u · %.0f %s", hs.gear,
               fmtSpeed(hs.displaySpeedKph, hs.unitsImperial),
               speedUnitStr(hs.unitsImperial));
    int spdW = hudTextWidth(FONT_UI_SUB, gSpd) + 16;
    drawStatusPill(bRx, 13, gSpd, COLOR_PANEL, COLOR_BORDER, COLOR_CYAN, spdW,
                   ng);
    int gSpdLeft = bRx - spdW - 6;

    int stW = min(max(72, hudTextWidth(FONT_UI_SUB, st.name) + 18),
                  max(72, gSpdLeft - 18));
    canvas.fillRoundRect(10, 10, stW, 28, 6, hudCol(COLOR_PANEL, ng));
    canvas.drawRoundRect(10, 10, stW, 28, 6, hudCol(COLOR_BORDER, ng));
    canvas.setClipRect(14, 10, stW - 8, 28);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, st.name, stW - 10),
                  st.name, 10 + stW / 2, 10 + (28 - FONT_UI_SUB.capHeight) / 2,
                  hudCol(COLOR_WHITE, ng), hudCol(COLOR_PANEL, ng), 1);
    canvas.clearClipRect();

    const int lblX = 10 + stW + 10;
    const int maxLblW = gSpdLeft - lblX - 6;
    if (maxLblW >= 60) {
      const char *gfTitle = hudTr(STR_G_FORCE_HDR, lang);
      const HudAaFont &gft = (hudTextWidth(FONT_UI_MD, gfTitle) <= maxLblW)
                                 ? FONT_UI_MD
                                 : FONT_UI_SUB;
      canvas.setClipRect(lblX, 10, maxLblW, 28);
      hudDrawAaText(canvas, gft, gfTitle, lblX, 24 - gft.capHeight / 2,
                    hudCol(COLOR_GRAY, ng), COLOR_BG, 0);
      canvas.clearClipRect();
    }

    // Left 7-Col (0..346) Friction Circle + 1-Tap TARE IMU or Yaw Rate Footer
    drawFrictionCircle(hs);
    if (s_imuRemountTiltWarn && hs.imuOnline && !hs.demoSimOn) {
      char tBtn[32];
      snprintf(tBtn, sizeof(tBtn),
               isEs ? "TARAR IMU %.0f° · TOCA" : "TARE IMU %.0f° · TAP",
               (double)s_imuRemountTiltDeg);
      const uint16_t tBg = hudCol(COLOR_AMBER_BG, ng);
      const uint16_t tCol = hudCol(PAL_AMBER, ng);
      canvas.fillRoundRect(16, 400, 314, 38, 7, tBg);
      canvas.drawRoundRect(16, 400, 314, 38, 7, tCol);
      canvas.drawRoundRect(17, 401, 312, 36, 6, tCol);
      const HudAaFont &tf = hudPickFitFont(FONT_UI_MD, tBtn, 298);
      hudDrawAaText(canvas, tf, tBtn, 173, 400 + (38 - (int)tf.capHeight) / 2,
                    tCol, tBg, 1);
    } else {
      char yawBuf[36];
      snprintf(yawBuf, sizeof(yawBuf), "%s  %+.1f deg/s",
               hudTr(STR_YAW_RATE, lang), hs.yawRateDps);
      hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, yawBuf, 332), yawBuf,
                    173, 414, hudCol(COLOR_GRAY, ng), COLOR_BG, 1);
    }
    canvas.drawFastVLine(346, 48, SCREEN_HEIGHT - 48, hudCol(COLOR_BORDER, ng));

    // Right 5-Col (356..592): Card 1 (Long G), Card 2 (Lat G), Card 3 (G
    // TOTAL), Card 4 (2x2 Peaks)
    const int rx0 = 356, rw = 236;
    const uint16_t cardBg = hudCol(COLOR_PANEL, ng);
    char buf[32];

    // 1. Longitudinal G Card (y=52..132)
    bool isAcc = (hs.longG < -0.04f), isBrk = (hs.longG > 0.04f);
    float longMag = fabsf(hs.longG);
    uint8_t lr, lg, lb;
    if (isAcc)
      getAccelToneRgb(longMag, lr, lg, lb);
    else
      getBrakeToneRgb(isBrk ? longMag : 0.0f, lr, lg, lb);
    uint16_t longCol =
        hudCol((isAcc || isBrk) ? rgb888To565(lr, lg, lb) : COLOR_GRAY, ng);

    canvas.fillRoundRect(rx0, 52, rw, 80, 8, cardBg);
    canvas.drawRoundRect(rx0, 52, rw, 80, 8, hudCol(COLOR_BORDER, ng));
    const char *longTitle = hudTr(
        hs.evMode ? (hs.evPowerKw >= 2.0f
                         ? STR_DRIVE_G
                         : (hs.evRegenKw >= 0.5f ? STR_EV_BRAKE : STR_COAST_G))
                  : (isAcc ? STR_ACCEL_G : STR_BRAKE_G),
        lang);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_LG, longTitle, 140), longTitle,
                  rx0 + 10, 62, longCol, cardBg, 0);
    snprintf(buf, sizeof(buf), "%.2f", longMag);
    hudDrawAaText(canvas, FONT_NUM_SM, buf, rx0 + rw - 10, 56, longCol, cardBg,
                  2);

    canvas.fillRoundRect(rx0 + 10, 99, rw - 20, 10, 3,
                         hudCol(COLOR_DARK_GRAY, ng));
    int midLongX = rx0 + rw / 2;
    int lFill = (int)roundf(constrain(longMag / 1.5f, 0.0f, 1.0f) *
                            (float)(rw / 2 - 12));
    if (lFill > 0) {
      canvas.fillRect(isAcc ? midLongX : (midLongX - lFill), 99, lFill, 10,
                      longCol);
    }
    canvas.fillRect(midLongX - 1, 97, 2, 14, hudCol(COLOR_WHITE, ng));
    hudDrawAaText(canvas, FONT_UI_SUB, isEs ? "-1.5G FRN" : "-1.5G BRK",
                  rx0 + 10, 113, hudCol(COLOR_MUTED, ng), cardBg, 0);
    hudDrawAaText(canvas, FONT_UI_SUB, "+1.5G ACC", rx0 + rw - 10, 113,
                  hudCol(COLOR_MUTED, ng), cardBg, 2);

    // 2. Lateral G Card (y=138..218) — inertial/weight-transfer polarity
    const float dispLatG = hud_pure::inertialLatG(hs.latG);
    float latMag = fabsf(dispLatG);
    uint8_t ar, ag, ab;
    if (hs.evMode)
      getEvLatToneRgb(latMag, ar, ag, ab);
    else
      getLatToneRgb(latMag, ar, ag, ab);
    uint16_t latCol =
        hudCol((latMag > 0.03f) ? rgb888To565(ar, ag, ab) : COLOR_GRAY, ng);

    canvas.fillRoundRect(rx0, 138, rw, 80, 8, cardBg);
    canvas.drawRoundRect(rx0, 138, rw, 80, 8, hudCol(COLOR_BORDER, ng));
    const char *latLbl = hudTr(
        (dispLatG < -0.04f) ? STR_LEFT_G
                            : ((dispLatG > 0.04f) ? STR_RIGHT_G : STR_LAT_G),
        lang);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_LG, latLbl, 140), latLbl,
                  rx0 + 10, 148, latCol, cardBg, 0);
    snprintf(buf, sizeof(buf), "%.2f", latMag);
    hudDrawAaText(canvas, FONT_NUM_SM, buf, rx0 + rw - 10, 142, latCol, cardBg,
                  2);

    canvas.fillRoundRect(rx0 + 10, 185, rw - 20, 10, 3,
                         hudCol(COLOR_DARK_GRAY, ng));
    int lLat = (int)roundf(constrain(latMag / 1.5f, 0.0f, 1.0f) *
                           (float)(rw / 2 - 12));
    if (lLat > 0) {
      canvas.fillRect(dispLatG >= 0.0f ? midLongX : (midLongX - lLat), 185,
                      lLat, 10, latCol);
    }
    canvas.fillRect(midLongX - 1, 183, 2, 14, hudCol(COLOR_WHITE, ng));
    hudDrawAaText(canvas, FONT_UI_SUB, hudTr(STR_LEFT_15G, lang), rx0 + 10, 199,
                  hudCol(COLOR_MUTED, ng), cardBg, 0);
    hudDrawAaText(canvas, FONT_UI_SUB, hudTr(STR_RIGHT_15G, lang),
                  rx0 + rw - 10, 199, hudCol(COLOR_MUTED, ng), cardBg, 2);

    // 3. G TOTAL Cyan Card directly below LAT G (y=224..288)
    canvas.fillRoundRect(rx0, 224, rw, 64, 8, hudCol(COLOR_CYAN_BG, ng));
    canvas.drawRoundRect(rx0, 224, rw, 64, 8, hudCol(COLOR_CYAN, ng));
    hudDrawAaText(canvas, FONT_UI_LG, "G TOTAL", rx0 + 12, 244,
                  hudCol(COLOR_CYAN, ng), hudCol(COLOR_CYAN_BG, ng), 0);
    snprintf(buf, sizeof(buf), "%.2fG", totG);
    hudDrawAaText(canvas, FONT_NUM_SM, buf, rx0 + rw - 12, 236, combCol,
                  hudCol(COLOR_CYAN_BG, ng), 2);

    // 4. 2x2 Peak Telemetry Grid (y=294..428 — clears bottom handle
    // safely!)
    auto drawPeakCell = [&](int x, int y, const char *lbl, float val,
                            uint16_t col) {
      canvas.fillRoundRect(x, y, 114, 64, 6, cardBg);
      canvas.drawRoundRect(x, y, 114, 64, 6, hudCol(COLOR_BORDER, ng));
      hudDrawAaText(canvas, FONT_UI_SUB, lbl, x + 8, y + 8,
                    hudCol(COLOR_MUTED, ng), cardBg, 0);
      char pv[16];
      snprintf(pv, sizeof(pv), "%.2fG", val);
      hudDrawAaText(canvas, FONT_UI_XL, pv, x + 8, y + 27, hudCol(col, ng),
                    cardBg, 0);
    };
    drawPeakCell(rx0, 294, hudTr(STR_MAX_BRK, lang), hs.peakBrakeG, COLOR_RED);
    drawPeakCell(rx0 + 122, 294, hudTr(STR_MAX_LAT, lang), hs.peakLatMaxG,
                 COLOR_CYAN);
    drawPeakCell(rx0, 364, hudTr(STR_MAX_ACC, lang), hs.peakAccelG,
                 COLOR_EMERALD);
    drawPeakCell(rx0 + 122, 364, hudTr(STR_PEAK_G, lang), hs.peakG,
                 COLOR_AMBER);
  }

  // ========================================================================
  // VIEW 4: CAR SENSORS VITALS + TELEMETRY / GNSS / PMU / SD LOG STATS
  // ========================================================================
  else if (hs.activeView == 4) {
    renderView4CarVitals(hs, alerts, alertCount);
  }

  // STATE_FINISHED Post-Run Summary Card (Views 0..2 when no modal
  // overlay open)
  if (hs.runState == STATE_FINISHED && hs.activeView <= 2) {
    uint16_t cardBg = hudCol(COLOR_PANEL, ng);
    canvas.fillRoundRect(70, 122, 460, 190, 12, cardBg);
    canvas.drawRoundRect(70, 122, 460, 190, 12, hudCol(COLOR_EMERALD, ng));
    hudDrawAaText(canvas, FONT_UI_MD, hudTr(STR_RUN_SUMMARY, lang),
                  SCREEN_WIDTH / 2, 136, hudCol(COLOR_EMERALD, ng), cardBg, 1);

    char fBuf[44];
    uint32_t fMin = (uint32_t)hs.lastFinishSec / 60;
    float fSec = hs.lastFinishSec - (fMin * 60);
    if (fMin > 0)
      snprintf(fBuf, sizeof(fBuf), "%u:%05.2f (%+.2fs)", fMin, fSec,
               hs.lastFinishDelta);
    else
      snprintf(fBuf, sizeof(fBuf), "%.2fs (%+.2fs)", hs.lastFinishSec,
               hs.lastFinishDelta);
    const HudAaFont &finF = hudPickFitFont(FONT_UI_XL, fBuf, 440);
    hudDrawAaText(canvas, finF, fBuf, SCREEN_WIDTH / 2, 170,
                  hudCol(COLOR_WHITE, ng), cardBg, 1);

    if (st.type == TYPE_TRACK) {
      const hud_pure::OptimalLapSummary opt =
          hud_pure::computeOptimalLapSummary(hs.track.bestSec, hs.track.curSec,
                                             hs.track.bestLapSec);
      if (opt.optimalLapSec > 0.0f) {
        snprintf(fBuf, sizeof(fBuf),
                 isEs ? "MÁX %.0f %s  ·  MEJOR %.2fs  ·  OPT %.2fs"
                      : "TOP %.0f %s  ·  BEST %.2fs  ·  OPT %.2fs",
                 fmtSpeed(hs.displaySpeedKph, hs.unitsImperial),
                 speedUnitStr(hs.unitsImperial), hs.track.bestLapSec,
                 (double)opt.optimalLapSec);
      } else {
        snprintf(fBuf, sizeof(fBuf),
                 isEs ? "MÁX %.0f %s  ·  MEJOR %.2fs"
                      : "TOP %.0f %s  ·  BEST %.2fs",
                 fmtSpeed(hs.displaySpeedKph, hs.unitsImperial),
                 speedUnitStr(hs.unitsImperial), hs.track.bestLapSec);
      }
    } else if (isHillClimbActive(hs, st)) {
      const float aScl = hs.unitsImperial ? 3.28084f : 1.0f;
      snprintf(fBuf, sizeof(fBuf),
               isEs ? "MÁX %.0f %s · %+d%s · MEJ %.2fs%s"
                    : "TOP %.0f %s · %+d%s · BEST %.2fs%s",
               fmtSpeed(hs.topSpeedKph, hs.unitsImperial),
               speedUnitStr(hs.unitsImperial),
               (int)lroundf(s_hcClimbGainM * aScl),
               hs.unitsImperial ? "ft" : "m",
               hs.bestTimeSec[min((int)hs.stageIdx, (int)STAGE_COUNT - 1)],
               hs.rallyJumpStart ? " · JUMP" : "");
    } else {
      snprintf(fBuf, sizeof(fBuf),
               isEs ? "MÁX %.0f %s  ·  MEJOR %.2fs%s"
                    : "TOP %.0f %s  ·  BEST %.2fs%s",
               fmtSpeed(hs.topSpeedKph, hs.unitsImperial),
               speedUnitStr(hs.unitsImperial),
               hs.bestTimeSec[min((int)hs.stageIdx, (int)STAGE_COUNT - 1)],
               (st.type == TYPE_RALLY && hs.rallyJumpStart) ? " · JUMP START"
                                                            : "");
    }
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, fBuf, 440), fBuf,
                  SCREEN_WIDTH / 2, 220, hudCol(COLOR_CYAN, ng), cardBg, 1);

    // Split footer buttons: RESTART (left) | USB / DATA (right)
    uint16_t emBg = hudCol(COLOR_EMERALD_BG, ng);
    canvas.fillRoundRect(86, 258, 206, 40, 8, emBg);
    canvas.drawRoundRect(86, 258, 206, 40, 8, hudCol(COLOR_EMERALD, ng));
    const char *rstLbl = hudTr(STR_RESTART, lang);
    const HudAaFont &rstF = hudPickFitFont(FONT_UI_MD, rstLbl, 192);
    hudDrawAaText(canvas, rstF, rstLbl, 189,
                  258 + (40 - (int)rstF.capHeight) / 2,
                  hudCol(COLOR_EMERALD, ng), emBg, 1);

    uint16_t syBg = hudCol(COLOR_CYAN_BG, ng);
    canvas.fillRoundRect(304, 258, 210, 40, 8, syBg);
    canvas.drawRoundRect(304, 258, 210, 40, 8, hudCol(COLOR_CYAN, ng));
    char syBtn[28];
    const char *usbDataLbl = isEs ? "USB / DATOS" : "USB / DATA";
    if (hs.pendingSyncLaps > 0)
      snprintf(syBtn, sizeof(syBtn), "%s (%u)", usbDataLbl,
               (unsigned)hs.pendingSyncLaps);
    else
      snprintf(syBtn, sizeof(syBtn), "%s", usbDataLbl);
    const HudAaFont &syF = hudPickFitFont(FONT_UI_MD, syBtn, 196);
    hudDrawAaText(canvas, syF, syBtn, 409, 258 + (40 - (int)syF.capHeight) / 2,
                  hudCol(COLOR_CYAN, ng), syBg, 1);
  }

#if !HUD_TESTING_DISABLE_ERRORS
  // Persistent Storage-Full Warning Banner (below Unified Header on Views 0..1)
  if (hs.storageFullWarn && !hs.pitOverlayOpen) {
    const int fy = (hs.activeView <= 1) ? 79 : 44;
    const char *fMsg = isEs ? "MEMORIA LLENA · NO GRABA · DESCARGA DATOS USB"
                            : "FLASH FULL · NOT RECORDING · DOWNLOAD DATA USB";
    uint16_t fbBg = hudCol(COLOR_RED_BG, ng);
    canvas.fillRoundRect(20, fy, 560, 38, 8, fbBg);
    canvas.drawRoundRect(20, fy, 560, 38, 8, hudCol(COLOR_RED, ng));
    const HudAaFont &ff = hudPickFitFont(FONT_UI_MD, fMsg, 540);
    hudDrawAaText(canvas, ff, fMsg, SCREEN_WIDTH / 2,
                  fy + (38 - (int)ff.capHeight) / 2, hudCol(COLOR_RED, ng),
                  fbBg, 1);
  }

  // Car-Ignition USB Auto-Sleep 15s Cancelable Countdown Banner
  if (hs.ignSleepActive) {
    canvas.fillRoundRect(46, 152, 508, 140, 12, COLOR_BG);
    canvas.drawRoundRect(46, 152, 508, 140, 12, hudCol(COLOR_AMBER, ng));
    const char *ignMsg = hudTr(STR_USB_IGN_REMOVED, lang);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, ignMsg, 488), ignMsg,
                  SCREEN_WIDTH / 2, 168, hudCol(COLOR_AMBER, ng), COLOR_BG, 1);

    char sBuf[28];
    snprintf(sBuf, sizeof(sBuf), isEs ? "APAGADO EN %dS" : "SLEEP IN %dS",
             max(1, (int)ceilf(hs.ignSleepRemSec)));
    hudDrawAaText(canvas, FONT_NUM_SM, sBuf, SCREEN_WIDTH / 2, 200,
                  hudCol(COLOR_RED, ng), COLOR_BG, 1);
    const char *cnMsg = hudTr(STR_CANCEL_SLEEP_HINT, lang);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_MD, cnMsg, 488), cnMsg,
                  SCREEN_WIDTH / 2, 258, hudCol(COLOR_WHITE, ng), COLOR_BG, 1);
  }
#endif

  // Auto-Detect Nearby Circuit Banner (1-tap load, takes priority over generic
  // Far-From-Track warning when stationary near a known circuit!)
  if (hs.autoDetectTrackReady && hs.autoDetectTrackId[0] && !hs.menuOpen &&
      !hs.bleOverlayOpen && !hs.pitOverlayOpen && !hs.alarmPopupVisible &&
      !hs.timeslipOpen && hs.activeView <= 3) {
    int wy = (hs.activeView <= 1) ? 79 : 44;
    if (!HUD_TESTING_DISABLE_ERRORS && hs.storageFullWarn) {
      wy += 42;
    }
    char adMsg[64];
    snprintf(adMsg, sizeof(adMsg),
             isEs ? "%s (%.1fkm) · TOCA CARGAR" : "%s (%.1fkm) · TAP TO LOAD",
             hs.autoDetectTrackName, (double)hs.autoDetectTrackDistKm);
    const uint16_t adBg = hudCol(COLOR_EMERALD_BG, ng);
    const uint16_t adBrd = hudCol(COLOR_EMERALD_BRIGHT, ng);
    canvas.fillRoundRect(20, wy, 502, 38, 8, adBg);
    canvas.drawRoundRect(20, wy, 502, 38, 8, adBrd);
    const HudAaFont &adf = hudPickFitFont(FONT_UI_MD, adMsg, 486);
    hudDrawAaText(canvas, adf, adMsg, 271,
                  wy + (38 - (int)adf.capHeight) / 2, adBrd, adBg, 1);
    // Dismiss 'X' pill on right (x=528..580)
    const uint16_t xBg = hudCol(PAL_SURFACE, ng);
    canvas.fillRoundRect(528, wy, 52, 38, 8, xBg);
    canvas.drawRoundRect(528, wy, 52, 38, 8, hudCol(PAL_BORDER, ng));
    hudDrawAaText(canvas, FONT_UI_MD, "X", 554,
                  wy + (38 - (int)FONT_UI_MD.capHeight) / 2,
                  hudCol(PAL_MUTED, ng), xBg, 1);
  } else if (hs.farFromTrackWarn && !hs.farFromTrackDismissed && !hs.menuOpen &&
             !hs.bleOverlayOpen && !hs.pitOverlayOpen &&
             !hs.alarmPopupVisible && !hs.timeslipOpen && hs.activeView <= 3) {
    int wy = (hs.activeView <= 1) ? 79 : 44;
    if (!HUD_TESTING_DISABLE_ERRORS && hs.storageFullWarn) {
      wy += 42;
    }
    const char *trkLbl = (hs.stageIdx == 0 && hs.activeTrackName[0])
                             ? hs.activeTrackName
                             : hudResolveStage(hs).name;
    char distBuf[16];
    if (hs.distToTrackKm >= 100.0f) {
      snprintf(distBuf, sizeof(distBuf), "%.0fkm", (double)hs.distToTrackKm);
    } else {
      snprintf(distBuf, sizeof(distBuf), "%.1fkm", (double)hs.distToTrackKm);
    }
    char fftMsg[64];
    snprintf(fftMsg, sizeof(fftMsg),
             isEs ? "LEJOS DE %s · %s · TOCA" : "FAR FROM %s · %s · TAP",
             trkLbl ? trkLbl : "TRACK", distBuf);
    uint16_t fftBg = hudCol(COLOR_AMBER_BG, ng);
    canvas.fillRoundRect(20, wy, 560, 38, 8, fftBg);
    canvas.drawRoundRect(20, wy, 560, 38, 8, hudCol(COLOR_AMBER, ng));
    const HudAaFont &fftf = hudPickFitFont(FONT_UI_MD, fftMsg, 540);
    hudDrawAaText(canvas, fftf, fftMsg, SCREEN_WIDTH / 2,
                  wy + (38 - (int)fftf.capHeight) / 2, hudCol(COLOR_AMBER, ng),
                  fftBg, 1);
  }

  // Celebratory Overtake Banner on S/F Crossing (3.5s)
  if (st.type == TYPE_TRACK && hs.track.overtakeBannerSec > 0.0f &&
      hs.track.overtakeNewPos > 0 && !hs.menuOpen && !hs.pitOverlayOpen &&
      !hs.alarmPopupVisible && !s_pitRecapOpen && hs.activeView <= 1) {
    const bool isP1 = (hs.track.overtakeNewPos == 1);
    const uint16_t ovBg = hudCol(isP1 ? COLOR_PURPLE_BG : COLOR_EMERALD_BG, ng);
    const uint16_t ovBrd = hudCol(isP1 ? PAL_PURPLE : PAL_GREEN, ng);
    char ovTxt[56];
    if (isP1 && hs.track.overtakeBeatenTag[0]) {
      if (!isEs) {
        snprintf(ovTxt, sizeof(ovTxt), "NEW P1! BEAT %s BY %.2fs",
                 hs.track.overtakeBeatenTag,
                 (double)hs.track.overtakeMarginSec);
      } else {
        snprintf(ovTxt, sizeof(ovTxt), "¡NUEVO P1! -%.2fs A %s",
                 (double)hs.track.overtakeMarginSec,
                 hs.track.overtakeBeatenTag);
      }
    } else if (hs.track.overtakeBeatenTag[0]) {
      if (isEs) {
        snprintf(ovTxt, sizeof(ovTxt), "^ P%u! -%.2fs A %s",
                 (unsigned)hs.track.overtakeNewPos,
                 (double)hs.track.overtakeMarginSec,
                 hs.track.overtakeBeatenTag);
      } else {
        snprintf(ovTxt, sizeof(ovTxt), "^ P%u! BEAT %s BY %.2fs",
                 (unsigned)hs.track.overtakeNewPos,
                 hs.track.overtakeBeatenTag,
                 (double)hs.track.overtakeMarginSec);
      }
    } else {
      snprintf(ovTxt, sizeof(ovTxt), isEs ? "¡SUBISTE A P%u!" : "UP TO P%u!",
               (unsigned)hs.track.overtakeNewPos);
    }
    canvas.fillRoundRect(40, 80, 520, 34, 8, ovBg);
    canvas.drawRoundRect(40, 80, 520, 34, 8, ovBrd);
    canvas.drawRoundRect(41, 81, 518, 32, 7, ovBrd);
    const HudAaFont &ovf = hudPickFitFont(FONT_UI_MD, ovTxt, 502);
    hudDrawAaText(canvas, ovf, ovTxt, SCREEN_WIDTH / 2,
                  80 + (34 - (int)ovf.capHeight) / 2, ovBrd, ovBg, 1);
  }

  // Sensor Alert Cue Pill (Views 0..3) & Out-of-Range Popup Modal
  drawSensorCuePill(hs, alerts, alertCount);
  renderSensorAlarmPopup(hs, alerts, alertCount);

  // Subtle Touch Edge Handles & Left Launch/Stop Rail
  if (hs.activeView <= 4 && hs.runState != STATE_STAGING_COUNTDOWN &&
      !hs.alarmPopupVisible) {
    int topHandleY =
        (hs.activeView == 1) ? 19 : ((hs.activeView >= 3) ? 2 : 14);
    canvas.fillRoundRect(272, topHandleY, 56, 3, 2, hudCol(PAL_MUTED, ng));

    if (st.type == TYPE_RALLY && !isHillClimbActive(hs, st)) {
      canvas.fillRoundRect(272, 444, 56, 3, 2,
                           hudCol(COLOR_EMERALD_BRIGHT, ng));
    }

    if (hs.activeView <= 2 && st.type != TYPE_DASH &&
        !(hs.activeView == 2 && st.type == TYPE_DRAG) &&
        hs.runState == STATE_RUNNING) {
      uint16_t stopBg = hudCol(COLOR_RED_BG, ng);
      canvas.fillRoundRect(2, 166, 20, 56, 5, stopBg);
      canvas.drawRoundRect(2, 166, 20, 56, 5, hudCol(COLOR_RED, ng));
      canvas.fillRect(7, 185, 4, 18, hudCol(COLOR_RED, ng));
      canvas.fillRect(13, 185, 4, 18, hudCol(COLOR_RED, ng));
    }
  }

  // Automatic Pit-In Stint Recap Modal (suppressed if STATE_FINISHED card is
  // up)
  if (s_pitRecapOpen && !hs.friendsModeLocked &&
      hs.runState != STATE_FINISHED) {
    renderPitStintRecapOverlay(hs);
  }

  // Debug Overlay Strip (bottom overlay when enabled in HUD menu; 4Hz when
  // bottom strip did not repaint, so partialFrame stays active on Views 0..2)
  if (hs.debugHud && !hs.alarmPopupVisible) {
    const uint32_t curDbgKey =
        ((millis() / 250UL) ^ ((uint32_t)hs.stageIdx << 20) ^
         ((uint32_t)hs.runState << 24) ^ (ng ? 0x80000000U : 0U));
    if (!partialFrame || bottomOverlapDirty || !s_vpCache.hadDebugHud ||
        curDbgKey != s_vpCache.debugHudKey) {
      renderDebugHudOverlay(hs);
      s_vpCache.debugHudKey = curDbgKey;
    }
    s_vpCache.hadDebugHud = true;
  } else {
    s_vpCache.hadDebugHud = false;
  }

  // Friends Mode indicator & 10s long-press unlock progress bar
  if (hs.friendsModeLocked) {
    const float stopLimSec =
        hud_pure::friendsAutoStopTimeoutSec(hs.friendsStintLaps > 0);
    const bool showStopCd =
        (hs.runState == STATE_RUNNING && hs.friendsAutoStopSec >= 10.0f);
    const bool atSpeed = (hs.speedKph >= 15.0f);
    uint16_t fkBg = hudCol((!showStopCd && atSpeed && hs.friendsChaseLeader)
                               ? COLOR_PURPLE_BG
                               : COLOR_AMBER_BG,
                           ng);
    uint16_t fkBrd =
        hudCol((!showStopCd && atSpeed && hs.friendsChaseLeader) ? COLOR_PURPLE
                                                                 : COLOR_AMBER,
               ng);
    canvas.fillRoundRect(424, 420, 168, 24, 5, fkBg);
    canvas.drawRoundRect(424, 420, 168, 24, 5, fkBrd);
    char fkBuf[28];
    if (showStopCd) {
      const int remStop =
          max(0, (int)ceilf(stopLimSec - hs.friendsAutoStopSec));
      snprintf(fkBuf, sizeof(fkBuf), isEs ? "AUTO PAUSA %ds" : "AUTO STOP %ds",
               remStop);
    } else if (atSpeed) {
      snprintf(fkBuf, sizeof(fkBuf), "%s",
               hs.friendsChaseLeader
                   ? (isEs ? "AMIGOS · VS P1" : "FRIENDS · VS P1")
                   : (isEs ? "AMIGOS · PB" : "FRIENDS · PB"));
    } else {
      snprintf(fkBuf, sizeof(fkBuf), "%s",
               isEs ? "PILOTO · TOCA" : "TAP: DRIVER");
    }
    const HudAaFont &ffk = hudPickFitFont(FONT_UI_SM, fkBuf, 156);
    hudDrawAaText(canvas, ffk, fkBuf, 508, 420 + (24 - ffk.capHeight) / 2,
                  fkBrd, fkBg, 1);

    if (hs.friendsUnlockHoldMs >= 1500UL) {
      const float remSec =
          max(0.0f, (10000.0f - (float)hs.friendsUnlockHoldMs) * 0.001f);
      const float pct = constrain(
          ((float)hs.friendsUnlockHoldMs - 1500.0f) / 8500.0f, 0.0f, 1.0f);
      uint16_t uBg = hudCol(COLOR_PANEL, ng);
      canvas.fillRoundRect(90, 184, 420, 82, 10, uBg);
      canvas.drawRoundRect(90, 184, 420, 82, 10, fkBrd);
      canvas.drawRoundRect(91, 185, 418, 80, 9, fkBrd);
      char uHdr[48];
      snprintf(uHdr, sizeof(uHdr),
               isEs ? "DESBLOQUEAR MODO AMIGOS (%.1fs)"
                    : "HOLD TO UNLOCK FRIENDS (%.1fs)",
               (double)remSec);
      const HudAaFont &uf = hudPickFitFont(FONT_UI_MD, uHdr, 396);
      hudDrawAaText(canvas, uf, uHdr, SCREEN_WIDTH / 2, 200,
                    hudCol(COLOR_WHITE, ng), uBg, 1);
      canvas.fillRoundRect(114, 232, 372, 16, 4, hudCol(COLOR_BG, ng));
      int fillW = (int)lroundf(368.0f * pct);
      if (fillW > 2) {
        canvas.fillRoundRect(
            116, 234, fillW, 12, 3,
            hudCol(pct >= 0.85f ? COLOR_EMERALD_BRIGHT : COLOR_AMBER, ng));
      }
    }
  }
}

void renderDisplayFrame(const HUDState &hs, const HudDisplayNote &preNote) {
  if (!s_canvasReady)
    return;
  const uint32_t nowMs = millis();
  HudXferUiSnap xfSnap;
  if (hudGetTransferUiSnap(nowMs, xfSnap)) {
    canvas.fillScreen(COLOR_BG);
    drawTransferOverlayCard(hs, xfSnap, nowMs);
    s_vpCache.valid = false;
    s_canvasHasLiveFrame = false;
    pushCanvasToAmoled();
    return;
  }
  if (s_touchCalStep > 0) {
    renderTouchCalOverlay();
    s_canvasHasLiveFrame = false;
    pushCanvasToAmoled();
    return;
  }
  if (s_imuCalStep > 0) {
    renderImuCalOverlay(hs);
    renderHudToast(hs);
    s_canvasHasLiveFrame = false;
    pushCanvasToAmoled();
    return;
  }
  HudSevereAlertState sevSnap;
  if (getHudSevereAlertSnapshot(nowMs, sevSnap)) {
    renderSevereAlertOverlay(hs, sevSnap, nowMs);
    s_vpCache.valid = false;
    s_canvasHasLiveFrame = false;
    pushCanvasToAmoled();
    return;
  }
  renderDisplayScene(hs, preNote);
  renderHudToast(hs);
  renderLapSyncMarkerOverlay(hs, nowMs);
  drawOnChargeBannerOverlay(hs, nowMs);
  drawHoldPreviewOverlay(hs);
  drawLedTestOverlay(hs);
  if (s_showModeActive) {
    const bool ng = hs.nightStageOn;
    const bool isEs = (hs.uiLang == LANG_ES);
    const uint8_t sc = s_showModeScene % SHOW_MODE_SCENE_COUNT;
    const char *scName = getTrackShowSceneTitle(sc, isEs);
    const uint16_t barBg = hudCol(PAL_BG, ng);
    const uint16_t barBrd = hudCol(COLOR_PURPLE, ng);
    // Compact top-most micro-ribbon (y=0..22) so zero lower UI buttons collide!
    canvas.fillRect(0, 0, SCREEN_WIDTH, 22, barBg);
    canvas.drawFastHLine(0, 21, SCREEN_WIDTH, barBrd);
    const float frac =
        constrain(s_showModeElapsedSec / SHOW_MODE_SCENE_DUR_SEC, 0.0f, 1.0f);
    const int progW = (int)lroundf((float)SCREEN_WIDTH * frac);
    if (progW > 0) {
      canvas.fillRect(0, 19, progW, 3, hudCol(COLOR_EMERALD_BRIGHT, ng));
    }
    char leftLbl[48];
    snprintf(leftLbl, sizeof(leftLbl), "SHOW %u/%u · %s", (unsigned)(sc + 1U),
             (unsigned)SHOW_MODE_SCENE_COUNT, scName);
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, leftLbl, 412), leftLbl,
                  8, 3, hudCol(COLOR_CYAN, ng), barBg, 0);
    const char *rHint =
        s_showModePaused
            ? (isEs ? "PAUSA | TOCA=SIG | X" : "PAUSED | TAP=NEXT | X")
            : (isEs ? "< ANT | SIG > | SALIR" : "< PREV | NEXT > | EXIT");
    hudDrawAaText(canvas, hudPickFitFont(FONT_UI_SUB, rHint, 174), rHint, 592,
                  3, hudCol(COLOR_AMBER, ng), barBg, 2);
  }
  s_canvasHasLiveFrame = true;
  pushCanvasToAmoled();
}

// ============================================================================
// CORE 1 MAIN UI, TOUCH & LED LOOP (~60Hz)
// ============================================================================
uint32_t calcUiVisualKey(const HUDState &s, uint32_t nowMs) {
  uint32_t h = 2166136261UL;
  auto mix = [&](uint32_t v) {
    h ^= v;
    h *= 16777619UL;
  };
  auto mixStr = [&](const char *str, size_t maxLen) {
    if (!str)
      return;
    for (size_t i = 0; i < maxLen && str[i] != '\0'; i++) {
      mix((uint32_t)(uint8_t)str[i]);
    }
    mix(0xFFU);
  };
  mix((uint32_t)s.powerPhase | ((uint32_t)s.runState << 4) |
      ((uint32_t)s.activeView << 8) | ((uint32_t)s.stageIdx << 12) |
      ((uint32_t)s.freeStageType << 16) |
      ((uint32_t)s.freeGateSeparated << 18) | ((uint32_t)s.uiLang << 19) |
      (s.screenTimedOut ? (1U << 21) : 0U) |
      (s.gpsDebugOpen ? (1U << 22) : 0U) |
      (s.pitOverlayOpen ? (1U << 23) : 0U) | ((uint32_t)s.pitTab << 24) |
      (s.driverTagEditOpen ? (1U << 26) : 0U) |
      (s.trackNameEditOpen ? (1U << 27) : 0U));
  mix((s.menuOpen ? 1U : 0U) | ((uint32_t)s.menuTab << 1) |
      ((uint32_t)(uint8_t)s.menuFocusIdx << 4) |
      (s.bleOverlayOpen ? (1U << 12) : 0U) | ((uint32_t)s.bleTab << 13) |
      ((uint32_t)(uint8_t)s.bleFocusIdx << 16) | ((uint32_t)s.bleState << 24) |
      ((uint32_t)s.bleCandidateCount << 28));
  mix(((uint32_t)(uint8_t)s.pitFocusIdx) | ((uint32_t)s.pitTrackFilter << 8) |
      ((uint32_t)s.kbFocusIdx << 12) | ((uint32_t)s.driverEditField << 20) |
      (s.editTrackIsStage ? (1U << 22) : 0U) |
      (s.trackReverseDir ? (1U << 23) : 0U) |
      ((uint32_t)s.activeDriverIdx << 24));
  if (s.driverTagEditOpen) {
    mixStr(s.editNameBuf, sizeof(s.editNameBuf));
    mixStr(s.editTagBuf, sizeof(s.editTagBuf));
  }
  if (s.trackNameEditOpen) {
    mixStr(s.editTrackNameBuf, sizeof(s.editTrackNameBuf));
  }
  if (s.pitOverlayOpen && s_pitOpenTrackGroup[0] != '\0') {
    mixStr(s_pitOpenTrackGroup, sizeof(s_pitOpenTrackGroup));
  }
  mix(((uint32_t)s.phone.state) | ((uint32_t)s.phone.candidateCount << 4) |
      ((uint32_t)(uint8_t)s.phone.focusIdx << 8) |
      ((uint32_t)s.cam.state << 16) | ((uint32_t)s.cam.candidateCount << 20) |
      ((uint32_t)(uint8_t)s.cam.focusIdx << 24));
  mix(((uint32_t)s.copilotAudioOut) | ((uint32_t)s.phone.routeMode << 2) |
      (s.phone.clientLink ? (1U << 4) : 0U) |
      (s.cam.recording ? (1U << 5) : 0U) |
      (s.cam.autoRecOnLaunch ? (1U << 6) : 0U) |
      (s.cam.autoStopOnFinish ? (1U << 7) : 0U) |
      (s.cam.hilightOnSync ? (1U << 8) : 0U) |
      (s.cam.gpsPushOn ? (1U << 9) : 0U) | ((uint32_t)s.cam.bondedProto << 10) |
      ((uint32_t)(uint8_t)s.phone.batteryPct << 16) |
      ((uint32_t)s.cam.camBattPct << 24));
  mix(s.phone.txCuePkts ^ (s.phone.txTelemPkts << 1) ^
      ((uint32_t)s.cam.hilightCount << 16) ^ (s.cam.gpsPushPkts << 3));
  if (s.cam.recording) {
    mix((uint32_t)s.cam.recElapsedSec);
  }
  mix((s.recce.active ? 1U : 0U) | ((uint32_t)s.recce.modPage << 1) |
      ((uint32_t)s.recce.recState << 4) |
      (s.recce.verifyMode ? (1U << 6) : 0U) |
      ((uint32_t)s.recce.autoMode << 7) |
      (RecceEngine::instance().isClearArmed() ? (1U << 9) : 0U) |
      ((uint32_t)s.recce.passNum << 10) | ((uint32_t)s.recce.activeTab << 12) |
      (s.recce.appendLastMode ? (1U << 14) : 0U) |
      (RecceEngine::instance().isStageDelArmed() ? (1U << 15) : 0U) |
      ((uint32_t)s.recce.selectedModsMask << 18) |
      ((uint32_t)(s.recce.draftGrade & 0x3FU) << 26));
  mix((uint32_t)s.recce.noteCount | ((uint32_t)s.recce.selectedNoteIdx << 16));
  mix((uint32_t)s.recce.selectedStageIdx |
      ((uint32_t)s.recce.toolFocusIdx << 8) |
      ((uint32_t)(uint16_t)(s.recce.editingNoteIdx + 1) << 16));
  mix(s.recce.notesRevision);
  mix(s.recce.trackPtCount);
  mixStr(s.recce.draftDir, sizeof(s.recce.draftDir));
  mixStr(s.recce.draftMods, sizeof(s.recce.draftMods));
  if (s.recce.active) {
    mix((uint32_t)lroundf(s.gnssRaw.hAccM * 10.0f));
    mix((uint32_t)lround(s.gpsLat * 100000.0));
    mix((uint32_t)lround(s.gpsLon * 100000.0));
  }
  mix((s.timeslipOpen ? 1U : 0U) | (s.alarmPopupVisible ? 2U : 0U) |
      (s.ignSleepActive ? 4U : 0U) | (!s.faultBannerDismissed ? 8U : 0U) |
      (s.demoSimOn ? 16U : 0U) | (s.evMode ? 32U : 0U) |
      (s.colorFillOn ? 64U : 0U) | (s.nightStageOn ? 128U : 0U) |
      (s.unitsImperial ? 256U : 0U) | ((uint32_t)s.audioMode << 10) |
      ((uint32_t)s.audioVolumePct << 12) | ((uint32_t)s.scrBrightPct << 19) |
      (s.debugHud ? (1U << 26) : 0U) | (s.shiftLightsOn ? (1U << 27) : 0U) |
      ((uint32_t)s.sideLedMode << 28) | ((uint32_t)s.deltaLedMode << 29) |
      (s.deltaLedCenterOut ? (1U << 30) : 0U));
  {
    HudXferUiSnap xf;
    if (hudGetTransferUiSnap(nowMs, xf)) {
      mix(0x58464552UL ^ ((uint32_t)xf.kind << 24) ^
          (xf.saving ? (1U << 20) : 0U) ^ (xf.doneOk ? (1U << 21) : 0U) ^
          (xf.doneErr ? (1U << 22) : 0U) ^ (xf.bytesDone >> 7) ^
          ((nowMs / 100UL) & 0x3FU));
      mixStr(xf.fileName, sizeof(xf.fileName));
    }
    const hud_pure::ChargePopupState chgKeySnap = hudGetChargePopupSnap();
    if (!chgKeySnap.ledOnly && hud_pure::isChargePopupActive(chgKeySnap, nowMs)) {
      mix(0x43484733UL ^ ((uint32_t)s.battPct << 8) ^
          ((uint32_t)s.chgStatus << 16));
    }
  }
  mix((uint32_t)s.ledBrightPct | ((uint32_t)s.gnssRateMode << 8) |
      (s.gnssDriveMode ? (1U << 10) : 0U) |
      (s.gnssRaw.drag25Mode ? (1U << 11) : 0U));
  mix(((uint32_t)s.dataSource) | ((uint32_t)s.vehSimPreset << 4) |
      (s_sleepConfirmArmed ? (1U << 8) : 0U) | (s.manualAbs ? (1U << 9) : 0U) |
      (s.manualEsc ? (1U << 10) : 0U) | (s.manualTc ? (1U << 11) : 0U) |
      (s.chassisAidDemoOn ? (1U << 12) : 0U) | (s.absActive ? (1U << 13) : 0U) |
      (s.escActive ? (1U << 14) : 0U) | (s.tcActive ? (1U << 15) : 0U) |
      (s.alarmForceOpen ? (1U << 16) : 0U) |
      ((s.greenGoFlash && nowMs < s.greenGoExpireMs) ? (1U << 17) : 0U) |
      (s.clapFlashActive ? (1U << 18) : 0U) | (s.isLogging ? (1U << 19) : 0U) |
      (s.sdOk ? (1U << 20) : 0U) | (s.littleFsOk ? (1U << 21) : 0U) |
      (s.imuOnline ? (1U << 22) : 0U) | (s.ubloxOnline ? (1U << 23) : 0U) |
      (DragTimer::instance().isRedFoulFlashActive(nowMs) ? (1U << 24) : 0U));
  mix(s.alarmPopupHash ^ ((uint32_t)s.sensorValidMask << 16));
  mix(((uint32_t)s.evPresetIdx) | ((uint32_t)s.evTelemetrySource << 4) |
      ((uint32_t)s.evSideLedStyle << 8) | ((uint32_t)s.obdEvProfile << 12) |
      ((uint32_t)s.evMassKg << 16));
  mix(((uint32_t)s.evMaxDriveKw) | ((uint32_t)s.evMaxRegenKw << 16));
  mix(((uint32_t)(uint16_t)lroundf(s.evMaxRegenG * 100.0f)) |
      ((uint32_t)(uint16_t)lroundf(s.evSocPct * 2.0f) << 16));
  mix(((uint32_t)s.shiftStartPct) |
      ((uint32_t)(uint16_t)lroundf(s.gMeterRangeG * 100.0f) << 8) |
      ((uint32_t)(uint16_t)lroundf(s.deltaScaleSec * 100.0f) << 20));
  mix(((uint32_t)s.drag.treeType) | ((uint32_t)s.drag.stage << 2) |
      (s.drag.falseStart ? 16U : 0U) | (s.drag.greenLit ? 32U : 0U) |
      (s.drag.redLit ? 64U : 0U) | (s.drag.treeHoldWaiting ? 128U : 0U) |
      (s.drag.preStageLit ? 256U : 0U) | (s.drag.stageLit ? 512U : 0U) |
      (s.drag.amberLit[0] ? 1024U : 0U) | (s.drag.amberLit[1] ? 2048U : 0U) |
      (s.drag.amberLit[2] ? 4096U : 0U) | ((uint32_t)s.track.stint << 13) |
      (s.track.pitLimiterOn ? (1U << 15) : 0U) |
      (s.track.brakeBoardActive ? (1U << 16) : 0U) |
      ((uint32_t)s.track.curLapFlag << 17) | ((uint32_t)s.lapNum << 20) |
      (s.drag.rollout1FtOn ? (1U << 28) : 0U) |
      (s.drag.slopeValid ? (1U << 29) : 0U) |
      (s.drag.autoArmed ? (1U << 30) : 0U));
  mix((uint32_t)lroundf(s.track.predLapSec * 10.0f) ^
      ((uint32_t)lroundf(s.track.bestLapSec * 100.0f) << 16));
  mix((uint32_t)lroundf(s.track.vminKph) ^
      ((uint32_t)lroundf(s.track.vmaxKph) << 16));
  mix((uint32_t)s.logRateMode | (s.storageFullWarn ? 0x100U : 0U) |
      (s.chargeDisabled ? 0x200U : 0U) | (s.maxChgOverride ? 0x400U : 0U) |
      (s.farFromTrackWarn ? 0x800U : 0U) | ((uint32_t)s.codriverTiming << 12) |
      (s.rallyFlyingStart ? (1U << 14) : 0U) |
      (s.rallyJumpStart ? (1U << 15) : 0U) |
      (s.activeRecceReversed ? (1U << 16) : 0U) |
      ((uint32_t)RecceEngine::instance().savedCount() << 17) |
      ((uint32_t)s.screenSleepMode << 24) |
      ((uint32_t)s.trackLimitStrictness << 26) |
      (s.pitLaneDetectOn ? (1U << 29) : 0U) |
      (s.colorFillOn ? (1U << 30) : 0U));
  mix(((uint32_t)g_granularCfg.pitSpeedOverrideKph) |
      ((uint32_t)g_granularCfg.lapHoldDurSec << 8) |
      ((uint32_t)g_granularCfg.purpleDeltaTenths << 16) |
      ((uint32_t)g_granularCfg.codriverLookaheadTenths << 24));
  mix(((uint32_t)g_granularCfg.recceCornerSens) |
      ((uint32_t)g_granularCfg.dragLaunchGHund << 4) |
      (g_granularCfg.dragAutoArmOn ? (1U << 11) : 0U) |
      ((uint32_t)g_granularCfg.chassisAidPreset << 12) |
      ((uint32_t)g_granularCfg.oilWarnC << 16) |
      ((uint32_t)g_granularCfg.ectWarnC << 24));
  mix(((uint32_t)g_granularCfg.boostWarnTenthsBar) |
      ((uint32_t)g_granularCfg.tpmsMinTenthsBar << 8) |
      (g_granularCfg.coldAlertsOn ? (1U << 16) : 0U) |
      (g_granularCfg.nonCritPopupsOn ? (1U << 17) : 0U) |
      (g_granularCfg.shiftBeepOn ? (1U << 18) : 0U) |
      (g_granularCfg.autoPopupsOn ? (1U << 19) : 0U) |
      (g_granularCfg.pmicVreg410 ? (1U << 20) : 0U) |
      (g_granularCfg.gnssSbasOn ? (1U << 21) : 0U) |
      ((uint32_t)g_granularCfg.bootViewIdx << 22) |
      ((uint32_t)(uint8_t)g_granularCfg.micClapDbfs << 25));
  mix(((uint32_t)g_granularCfg.ignSleepDelaySec) |
      ((uint32_t)g_granularCfg.ledHwCapPct << 8) |
      ((uint32_t)g_granularCfg.pmicBatCompMohm << 16) |
      ((uint32_t)g_granularCfg.ekfGnssLagMs << 24));
  mix(((uint32_t)g_granularCfg.screenTimeoutSec) |
      ((uint32_t)g_granularCfg.pmicMaxChgMa << 12) |
      ((uint32_t)g_granularCfg.gnssMinElevDeg << 24) |
      ((uint32_t)g_granularCfg.gnssMinCnoDb << 28));
  mix((g_granularCfg.deltaLedLinear ? (1U << 0) : 0U) |
      (g_granularCfg.ledDeltaOn ? (1U << 1) : 0U) |
      (g_granularCfg.ledSideGOn ? (1U << 2) : 0U) |
      (g_granularCfg.ledChassisAidOn ? (1U << 3) : 0U) |
      (g_granularCfg.ledHazardOn ? (1U << 4) : 0U) |
      (g_granularCfg.ledDeltaSpillOn ? (1U << 5) : 0U));
  mix((uint32_t)lroundf(s.track.overallBestLapSec * 100.0f));
  mixStr(s.activeTrackName, sizeof(s.activeTrackName));
  mixStr(s.drivers[s.activeDriverIdx % MAX_DRIVER_PROFILES].tag, 4);
  const StageType curVisStType = hudResolveStage(s).type;
  if (!s.menuOpen && s.activeView <= 1 && curVisStType == TYPE_TRACK &&
      (s.gpsFixOk || s.drActive || s.demoSimOn) &&
      TrackSessionManager::instance().activeShapeCount() >= 2) {
    const double hLat = (s.poseFusedOk && !s.demoSimOn) ? s.fusedLat : s.gpsLat;
    const double hLon = (s.poseFusedOk && !s.demoSimOn) ? s.fusedLon : s.gpsLon;
    mix(TrackSessionManager::instance().activeShapeRevision() ^
        (s.track.inPitLane ? 0x40000000U : 0U));
    mix((uint32_t)llround(hLat * 1000000.0));
    mix((uint32_t)llround(hLon * 1000000.0));
  }
  if ((s.activeView == 2 && hudUseView2TrackMap(s, hudResolveStage(s))) ||
      (s.menuOpen && s.menuTab == TAB_STAGES &&
       s.menuFocusIdx == STAGE_COUNT)) {
    mixStr(s.activeTrackId, sizeof(s.activeTrackId));
    mix(TrackSessionManager::instance().activeShapeRevision());
    mix(((uint32_t)s_trackTrailCount) | (s.trackReverseDir ? (1U << 16) : 0U) |
        (s.pitLaneDetectOn ? (1U << 17) : 0U));
    mix((uint32_t)llround(s.gpsLat * 100000.0));
    mix((uint32_t)llround(s.gpsLon * 100000.0));
    for (int i = 0; i < 3; i++) {
      mix(((uint32_t)s.track.curSecState[i] << 24) |
          (uint32_t)lroundf(s.track.curSec[i] * 100.0f));
    }
  }
  mix((s.gpsFixOk ? 1U : 0U) | (s.obdOk ? 2U : 0U) | (s.vbusPresent ? 4U : 0U) |
      (s.battPresent ? 8U : 0U) | (s.isCharging ? 16U : 0U) |
      (s.thermalPaused ? 32U : 0U) | (s.thermalFoldback ? 64U : 0U) |
      (s.pmicNtcFault ? 128U : 0U) | (s.drActive ? 0x10000000U : 0U) |
      ((uint32_t)s.lowBattStage << 8) | ((uint32_t)s.sats << 12) |
      ((uint32_t)s.battPct << 20));
  mix(((uint32_t)s.satsUsed) | ((uint32_t)s.satsTracked << 8));
  mix(((uint32_t)s.redlineRpm) | ((uint32_t)s.dtcCount << 16));
  mix((uint32_t)lroundf(s.displaySpeedKph * 2.0f));
  mix((uint32_t)(s.rpm / 25U) | ((uint32_t)s.gear << 16) |
      ((uint32_t)s.activePacenoteIdx << 20));
  {
    float mntR = 0.0f, mntF = 0.0f;
    getCarMountOffsetsAtomic(mntR, mntF);
    mix((s_quickLegendOpen ? 1U : 0U) | (s_pitRecapOpen ? 2U : 0U) |
        (s_handoverPromptActive ? 4U : 0U) | (s_preflightVisible ? 8U : 0U) |
        (s_mountPickerOpen ? 16U : 0U) | (s_lapDebugOpen ? 32U : 0U) |
        (s_imuRemountTiltWarn ? 64U : 0U) | (s_pitLapsViewOpen ? 128U : 0U) |
        (s_reassignPickerOpen ? (1U << 29) : 0U) |
        (s.autoDetectTrackReady ? (1U << 30) : 0U) |
        ((s.track.overtakeBannerSec > 0.0f) ? (1U << 31) : 0U) |
        ((uint32_t)s_carMountPreset << 8) |
        ((uint32_t)s_activeCarProfile << 12) |
        ((uint32_t)s_stintLapCount << 16) | ((uint32_t)s_stintLapScroll << 24));
    mix(((uint32_t)s.deltaTargetMode) | ((uint32_t)s.track.projRankPos << 4) |
        ((uint32_t)s.track.activeRivalIdx << 8) |
        ((uint32_t)s.track.overtakeNewPos << 16) |
        ((uint32_t)(uint8_t)s.track.projRankDelta << 24));
    if (s_showModeActive) {
      mix(0x53480000UL | ((uint32_t)s_showModeScene << 12) |
          (s_showModePaused ? 0x800U : 0U) |
          ((uint32_t)(nowMs / 80UL) & 0x7FFU));
    }
    if (s_imuRemountTiltWarn) {
      mix((uint32_t)lroundf(s_imuRemountTiltDeg * 2.0f) ^ 0x71170001UL);
    }
    if (s_hillClimbMode) {
      mix(0x48430000UL | ((uint32_t)s_hcElevCount << 8) |
          ((uint32_t)(int16_t)lroundf(s_hcGradePct * 2.0f) & 0xFFU));
      mix((uint32_t)(int32_t)lroundf(s_hcClimbGainM) ^
          ((uint32_t)(int32_t)lroundf(s.gpsAltM) << 16));
    }
    if (s_lapDebugOpen) {
      mix(((uint32_t)(nowMs / 100UL) ^ 0x5D17A3UL) ^
          ((uint32_t)s_lapDebugPage << 28) ^ ((uint32_t)s.gnssPvtCount << 8));
    }
    mix((uint32_t)(int32_t)lroundf(mntR * 100.0f) ^
        ((uint32_t)(int32_t)lroundf(mntF * 100.0f) << 16));
  }
  {
    uint32_t syncSeq = 0;
    uint8_t syncFrames = 0;
    const bool syncAct =
        hudGetLapSyncMarkerSnapshot(nowMs, nullptr, 0, &syncSeq, &syncFrames);
    if (syncAct) {
      const uint32_t fTag =
          (syncFrames < LAP_SYNC_MIN_FRAMES) ? (uint32_t)syncFrames : 15U;
      mix(0x594E0000UL ^ ((syncSeq & 0x0FFFU) << 4) ^ fTag);
    } else {
      mix(0x594EFFFFUL);
    }
    if (s.menuOpen || s.powerPhase != PHASE_RUN) {
      uint8_t fsUsed = 0;
      uint32_t fsFree = 0, fsTot = 0;
      bool fsOk = false;
      hudGetCachedFsUsage(fsUsed, fsFree, fsTot, fsOk);
      mix(0x46530000UL | (fsOk ? 0x100U : 0U) | (uint32_t)fsUsed);
      if (s.menuOpen) {
        const uint8_t mTab = (uint8_t)s.menuTab % MENU_TAB_COUNT;
        const int16_t scPx = (int16_t)lroundf(s_menuScroll.y[mTab]);
        mix(0x53430000UL ^ ((uint32_t)(uint16_t)scPx) ^
            (s_menuScroll.dragging ? 0x10000U : 0U) ^
            (s_menuScroll.animTargetActive ? 0x20000U : 0U));
      }
    }
  }
  if (s.runState == STATE_RUNNING && s.activeView <= 2) {
    mix((uint32_t)(s_text10HzBucket & 0xFFFFUL) | 0x4A000000U);
  }
  if (s.activeView <= 2 || s_lapDebugOpen) {
    mix((uint32_t)lroundf(s.deltaSec * 100.0f));
  }
  if (s.runState == STATE_RUNNING && s_lapDebugOpen) {
    mix((uint32_t)(int32_t)lroundf(s.deltaRateSps * 40.0f));
  }
  if (s.activeView == 1 || s.activeView == 2 || s.recce.active || s.debugHud ||
      s_lapDebugOpen || s_hillClimbMode || curVisStType == TYPE_DRAG) {
    mix((uint32_t)lroundf(s.distMeters * 2.0f));
  }
  if (s.activeView >= 3 || s.evMode || s.debugHud || s_lapDebugOpen ||
      s.recce.active) {
    mix((uint32_t)lroundf(s.longG * 50.0f) ^
        ((uint32_t)lroundf(s.latG * 50.0f) << 16));
  }
  if (s.evMode) {
    mix((uint32_t)lroundf(s.evPowerKw) ^
        ((uint32_t)lroundf(s.evRegenKw) << 16));
  }
  if (s.runState == STATE_RUNNING) {
    if (curVisStType == TYPE_DRAG || s_lapDebugOpen || s.recce.active) {
      mix((uint32_t)lroundf(s.elapsedSec * 100.0f));
    }
  } else if (s.runState == STATE_STAGING_COUNTDOWN) {
    mix((uint32_t)lroundf(s.wrcCountdownSec * 20.0f));
  }
  if (s.toastText[0] && nowMs < s.toastExpireMs) {
    mixStr(s.toastText, sizeof(s.toastText));
    mix(((uint32_t)s.toastColor << 16) ^ (uint32_t)s.toastExpireMs);
  }
  if (s_touchCalStep > 0) {
    mix((uint32_t)s_touchCalStep | ((uint32_t)s_touchCalTouchDown << 4) |
        ((uint32_t)s_touchCalWaitRelease << 5) |
        ((uint32_t)s_touchCalAccN << 8) |
        ((uint32_t)(s_touchCalLastErrPx + 2) << 16));
    mix(((uint32_t)(s_lastCalTouchX + 100) << 16) |
        (uint32_t)(s_lastCalTouchY + 100));
  } else if (s_imuCalStep > 0) {
    mix((uint32_t)s_imuCalStep | (s_imuCalCaptureReq ? 16U : 0U) |
        ((nowMs / 65UL) << 8));
    if (s_imuCalErrMsg[0] && nowMs < s_imuCalErrUntilMs) {
      mixStr(s_imuCalErrMsg, sizeof(s_imuCalErrMsg));
    }
  } else if ((s.menuOpen && s.menuTab == TAB_SYSTEM) || s.gpsDebugOpen) {
    mix((uint32_t)(s_lastRawTouchX + 100) |
        ((uint32_t)(s_lastRawTouchY + 100) << 12) |
        (s_touchCal.valid ? (1U << 30) : 0U));
  }
  if (s.stageIdx < STAGE_COUNT &&
      (s.customGateValid[s.stageIdx] || s.customFinValid[s.stageIdx])) {
    mix((s.customGateValid[s.stageIdx] ? 1U : 0U) |
        (s.customFinValid[s.stageIdx] ? 2U : 0U));
  }
  if (s.menuOpen || s.bleOverlayOpen || s.pitOverlayOpen || s.gpsDebugOpen) {
    mix(hudGetLogSeq());
    if (s.gpsDebugOpen) {
      mix(((uint32_t)s.gpsDebugTab << 24) ^ s_gnssJitter.ptSeq);
    }
    mix((uint32_t)s.bleLogCount | ((uint32_t)s.phone.logCount << 8) |
        ((uint32_t)s.cam.logCount << 16) | ((uint32_t)s.obdEvProfile << 24));
    mix((uint32_t)lround(s.gpsLat * 10000.0) ^
        ((uint32_t)lround(s.gpsLon * 10000.0) << 16));
    if (s.bleOverlayOpen) {
      mixStr(s.bleFailMsg, sizeof(s.bleFailMsg));
      mixStr(s.bleBondedName, sizeof(s.bleBondedName));
      mixStr(s.phone.failMsg, sizeof(s.phone.failMsg));
      mixStr(s.phone.bondedName, sizeof(s.phone.bondedName));
      mixStr(s.cam.failMsg, sizeof(s.cam.failMsg));
      mixStr(s.cam.bondedName, sizeof(s.cam.bondedName));
      mixStr(s.cam.lastCmdLabel, sizeof(s.cam.lastCmdLabel));
      mixStr(s.cam.lastCmdHex, sizeof(s.cam.lastCmdHex));
    }
  }
  if (s.activeView == 4 || s.debugHud || s.gpsDebugOpen ||
      (s.menuOpen && (s.menuTab == TAB_HUD || s.menuTab == TAB_SYSTEM) &&
       !s_menuScroll.dragging && fabsf(s_menuScroll.velY) <= 10.0f &&
       !s_menuScroll.animTargetActive)) {
    const uint32_t micKey =
        (s.audioOk ? 1U : 0U) | (s.audioProbeDone ? 2U : 0U) |
        ((uint32_t)(uint8_t)constrain((int)lroundf((s.micDbFs + 60.0f) * 2.0f),
                                      0, 120)
         << 2);
    mix(micKey);
  }
  if (s.activeView == 4 || s.debugHud || s.gpsDebugOpen) {
    mix(((uint32_t)s.satsUsed) | ((uint32_t)s.satsTracked << 8) |
        (s.gpsFixOk ? 0x10000U : 0U) | (s.gnssDriveMode ? 0x20000U : 0U));
    mix((uint32_t)lroundf(s.battV * 20.0f) | ((uint32_t)s.actualChgMa << 10) |
        ((uint32_t)(uint16_t)lroundf(s.amoledTempC) << 22));
    mix((uint32_t)lroundf(s.hdop * 10.0f) | ((uint32_t)(uint16_t)s.ectC << 10) |
        ((uint32_t)lroundf(s.oilPressBar * 10.0f) << 20));
    mix(((uint32_t)(uint16_t)s.oilTempC) |
        ((uint32_t)(uint16_t)s.iatTempC << 16));
    mix(((uint32_t)(uint16_t)lroundf(s.car12vV * 20.0f)) |
        ((uint32_t)(uint16_t)lroundf(s.boostBar * 50.0f) << 16));
    mix(((uint32_t)(uint16_t)lroundf(s.tpmsMinBar * 20.0f)) |
        ((uint32_t)(uint16_t)s.brkTempC << 16));
    mix(((uint32_t)(uint16_t)lroundf(s.battTempC * 2.0f)) |
        ((uint32_t)(uint16_t)lroundf(s.pcbTempC * 2.0f) << 16));
    mix((s.sdLogRows >> 3) ^ ((uint32_t)s.syncCount << 16));
    if (s.evMode) {
      mix(((uint32_t)(uint16_t)s.evHvPackV) |
          ((uint32_t)(uint16_t)s.evCellTempC << 16));
      mix(((uint32_t)(uint16_t)s.evInvTempC) |
          ((uint32_t)(uint16_t)s.evMotTempC << 16));
      mix(((uint32_t)s.evCellDeltaMv) |
          ((uint32_t)(uint16_t)lroundf(s.evAux12vV * 20.0f) << 16));
    }
  }
  if (s.debugHud || s.gpsDebugOpen ||
      (s.bleOverlayOpen &&
       (s.bleState == BLE_SCANNING || s.phone.state == PHN_SCANNING ||
        s.cam.state == CAM_SCANNING))) {
    mix(nowMs / 250UL);
  }
  const bool redlineStrobe = (!s.evMode && s.redlineRpm > 0 &&
                              (float)s.rpm >= (float)s.redlineRpm * 0.965f);
  if (redlineStrobe || s.absActive || s.escActive || s.tcActive ||
      s.cam.recording || s.alarmPopupVisible || s.alarmPopupHash != 0) {
    mix(nowMs / 80UL);
  }
  if (s.shiftTestTimerSec > 0.0f || s.hazardLedTimerSec > 0.0f ||
      s.ledTestTimerSec > 0.0f || (s.runState == STATE_STAGING_COUNTDOWN)) {
    mix(nowMs / 40UL);
  }
  if (s.powerPhase == PHASE_BOOT || s.powerPhase == PHASE_GNSS_ACQ ||
      s.powerPhase == PHASE_LOCK_FLASH) {
    mix((uint32_t)(nowMs / 100UL));
    mix((uint32_t)s.bootPostStage ^ ((uint32_t)lroundf(s.hdop * 100.0f) << 4) ^
        (s.gnssBootProbeDone ? 0x1000U : 0U) ^
        (s.storageFullWarn ? 0x2000U : 0U) ^
        (!s.faultBannerDismissed ? 0x4000U : 0U) ^
        (s.audioProbeDone ? 0x8000U : 0U) ^ (s.audioOk ? 0x10000U : 0U) ^
        (s.ubloxOnline ? 0x20000U : 0U) ^
        ((uint32_t)(s.bootPhaseSec * 5.0f) << 18));
  }
  if (!s.gpsFixOk && !s.demoSimOn && !s.drActive) {
    mix((uint32_t)((nowMs / 650UL) & 1UL) | 0x10U);
  }
  if (s.vbusPresent && s.isCharging) {
    mix((uint32_t)((nowMs / 450UL) % 5UL) | 0x20U);
  }
  mix((uint32_t)hudCalcHwWarnMask(s) | ((uint32_t)s.hwWarnDismissedMask << 8) |
      (s.friendsModeLocked ? (1U << 16) : 0U) |
      ((uint32_t)min(120UL, (unsigned long)(s.friendsUnlockHoldMs / 100UL))
       << 17) |
      (s.friendsChaseLeader ? (1U << 24) : 0U) |
      ((uint32_t)(s.friendsOverlayTab & 0x03U) << 25) |
      (s.friendsSummaryReady ? (1U << 27) : 0U) |
      ((s.friendsModeLocked && s.speedKph >= 15.0f) ? (1U << 28) : 0U) |
      (s_alarmDemoLoopOn ? (1U << 29) : 0U));
  HudSevereAlertState sevKey;
  if (getHudSevereAlertSnapshot(nowMs, sevKey)) {
    mix(0x5E5E0001UL ^ sevKey.seq ^ ((uint32_t)(nowMs / 50UL) << 8));
  }
  const uint32_t holdKey =
      (s.activeHoldBtn >= 0)
          ? (0x484F0000UL | ((uint32_t)(uint8_t)(s.activeHoldBtn + 1) << 24) |
             ((uint32_t)(s.activeHoldElapsedMs / 35UL) & 0xFFFFUL))
          : 0x484F0000UL;
  mix(holdKey);
  const uint32_t uiTimerMask =
      ((s_emptyDataConfirmUntilMs != 0 &&
        (int32_t)(nowMs - s_emptyDataConfirmUntilMs) < 0)
           ? (1U << 0)
           : 0U) |
      ((s_delRecceConfirmUntilMs != 0 &&
        (int32_t)(nowMs - s_delRecceConfirmUntilMs) < 0)
           ? (1U << 1)
           : 0U) |
      ((s_trackActionConfirmUntilMs != 0 &&
        (int32_t)(nowMs - s_trackActionConfirmUntilMs) < 0)
           ? (1U << 2)
           : 0U) |
      ((s_pitLapsClearConfirmUntilMs != 0 &&
        (int32_t)(nowMs - s_pitLapsClearConfirmUntilMs) < 0)
           ? (1U << 3)
           : 0U) |
      (RecceEngine::instance().isNoteDelArmed(nowMs) ? (1U << 4) : 0U) |
      ((s.track.lapHoldSec > 0.0f) ? (1U << 5) : 0U) |
      ((s.track.overallBadgeTimerSec > 0.0f) ? (1U << 6) : 0U) |
      (s.storageFullWarn ? (1U << 7) : 0U) |
      (((uint32_t)s.track.lapHoldKind & 0x07U) << 8) |
      (((uint32_t)s.track.lapHoldNo & 0xFFU) << 11) |
      ((s.ignSleepActive
            ? (uint32_t)constrain((int)ceilf(s.ignSleepRemSec), 0, 63)
            : 0U)
       << 19);
  mix(0xC04F0000UL ^ uiTimerMask);
  return h;
}
