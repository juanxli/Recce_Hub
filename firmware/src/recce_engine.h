#pragma once

// clang-format off
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include <Preferences.h>
#include <SD.h>
#include <atomic>
#include <ctype.h>
#include <math.h>
#include <vector>
#include "hud_types.h"
#include "hud_fonts.h"
#include "audio_engine.h"
// clang-format on

extern SemaphoreHandle_t xSdMutex;

struct RecceGpsPt {
  double lat;
  double lon;
  float xM;
  float yM;
  float distM;
  float tSec;
  float speedMps;
  float latG;
  float longG;
  uint8_t gear;
};

struct RecceNote {
  uint32_t distM;
  char dir[8];   // "L", "R", "HP_L", "HP_R", "CHICANE", "FEAT"
  uint8_t grade; // 1..6 (0 for FEAT)
  char sev[8];   // "GREEN", "AMBER", "RED"
  char mods[64]; // Pipe-delimited modifiers
  double lat;
  double lon;
  bool isAuto;
  bool spoken;
};

static const char *const RECCE_PAGE_NAMES[4] = {"LINE", "SURF", "HAZARD",
                                                "LINKS"};
static const char *const RECCE_MOD_GRID[4][8] = {
    {"TIGHTENS", "OPENS", "LONG", "SHORT", "DON'T CUT", "CUT", "SQUARE",
     "HALF LONG"},
    {"GOOD CAMB", "BAD CAMB", "SURF CHG", "GRAVEL", "TARMAC", "DIRTY", "WATER",
     "SLIPPERY"},
    {"CREST", "JUMP", "BUMP", "DIP", "NARROWS", "WIDE", "CAUTION", "DANGER"},
    {"INTO", "AND", "THEN", "ONTO", "KEEP IN", "KEEP OUT", "OVER CREST",
     "FINISH"}};

class RecceEngine {
public:
  static RecceEngine &instance() {
    static RecceEngine re;
    return re;
  }

  void begin() {
    if (crumbs_)
      return;
    crumbs_ = (RecceGpsPt *)ps_malloc(MAX_CRUMBS * sizeof(RecceGpsPt));
    if (crumbs_) {
      crumbCap_ = MAX_CRUMBS;
    } else {
      crumbs_ = (RecceGpsPt *)malloc(512 * sizeof(RecceGpsPt));
      crumbCap_ = crumbs_ ? 512 : 0;
    }
    notes_ = (RecceNote *)ps_malloc(MAX_NOTES * sizeof(RecceNote));
    if (notes_) {
      noteCap_ = MAX_NOTES;
    } else {
      notes_ = (RecceNote *)malloc(128 * sizeof(RecceNote));
      noteCap_ = notes_ ? 128 : 0;
    }
    S.recce.noteCount = 0;
  }

  void clearSession() {
    crumbCount_ = 0;
    noteCount_ = 0;
    inCorner_ = false;
    assistReady_ = false;
    cornerSampleCount_ = 0;
    originSet_ = false;
    lastCrumbDist_ = -5.0f;
    S.recce.noteCount = 0;
    S.recce.trackPtCount = 0;
    S.recce.selectedNoteIdx = 0;
    S.recce.draftMods[0] = '\0';
    S.recce.selectedModsMask = 0;
  }

  void enterRecce() {
    clearArmed_ = false;
    S.recce.active = true;
    S.recce.recState = 1; // REC
    S.menuOpen = false;
    S.recce.verifyMode = false;
    if (crumbCount_ == 0)
      clearSession();
    lastCrumbDist_ = -5.0f;
    inCorner_ = false;
    assistReady_ = false;
    S.elapsedSec = 0.0f;
    S.distMeters = 0.0f;
    S.recce.passNum = max((uint8_t)1, S.recce.passNum);
    hudStartTelemetryLog();
    showHudToast("RECCE ACTIVE · MENGER CURV", COLOR_EMERALD, 1300);
  }

  void exitRecce() {
    if (inCorner_)
      finalizeCorner(S.distMeters);
    S.recce.active = false;
    S.recce.recState = 0;
    hudStopTelemetryLog();
    showHudToast("RECCE SAVED IN PSRAM", COLOR_CYAN, 1100);
  }

  static bool hasModToken(const char *mods, const char *tok) {
    if (!mods || !tok || !tok[0])
      return false;
    size_t tokLen = strlen(tok);
    const char *p = mods;
    while (*p) {
      const char *sep = strchr(p, '|');
      size_t segLen = sep ? (size_t)(sep - p) : strlen(p);
      if (segLen == tokLen && strncmp(p, tok, tokLen) == 0)
        return true;
      if (!sep)
        break;
      p = sep + 1;
    }
    return false;
  }

  void toggleModChip(uint8_t chipIdx) {
    if (chipIdx >= 8)
      return;
    const char *tok = RECCE_MOD_GRID[S.recce.modPage & 0x03][chipIdx];
    if (!tok)
      return;

    // Check if already in draftMods; toggle off if present, else append
    char nextBuf[sizeof(S.recce.draftMods)] = "";
    bool found = false;
    char copy[sizeof(S.recce.draftMods)];
    strncpy(copy, S.recce.draftMods, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';
    char *ctx = nullptr;
    char *p = strtok_r(copy, "|", &ctx);
    while (p) {
      if (strcmp(p, tok) == 0) {
        found = true;
      } else {
        if (nextBuf[0])
          strncat(nextBuf, "|", sizeof(nextBuf) - strlen(nextBuf) - 1);
        strncat(nextBuf, p, sizeof(nextBuf) - strlen(nextBuf) - 1);
      }
      p = strtok_r(nullptr, "|", &ctx);
    }
    if (!found) {
      if (nextBuf[0])
        strncat(nextBuf, "|", sizeof(nextBuf) - strlen(nextBuf) - 1);
      strncat(nextBuf, tok, sizeof(nextBuf) - strlen(nextBuf) - 1);
    }
    strncpy(S.recce.draftMods, nextBuf, sizeof(S.recce.draftMods) - 1);
    S.recce.draftMods[sizeof(S.recce.draftMods) - 1] = '\0';
    AudioEngine::instance().enqueueTone(1650, 20, 0.25f, 1, 0, false);
  }

  void commitManualNote() {
    if (!notes_ || noteCount_ >= noteCap_)
      return;
    RecceNote &n = notes_[noteCount_++];
    n.distM = assistReady_ ? (uint32_t)roundf(max(0.0f, cornerStartM_ - 10.0f))
                           : (uint32_t)roundf(S.distMeters);
    strncpy(n.dir, S.recce.draftDir, sizeof(n.dir) - 1);
    n.dir[sizeof(n.dir) - 1] = '\0';
    n.grade = (strcmp(n.dir, "FEAT") == 0) ? 0 : S.recce.draftGrade;
    strncpy(n.mods, S.recce.draftMods, sizeof(n.mods) - 1);
    n.mods[sizeof(n.mods) - 1] = '\0';
    computeSeverity(n);
    double fallbackLat = (S.gpsLat != 0.0) ? S.gpsLat : STAGES[S.stageIdx].lat0;
    double fallbackLon = (S.gpsLon != 0.0) ? S.gpsLon : STAGES[S.stageIdx].lon0;
    n.lat = (assistReady_ && cornerStartLat_ != 0.0) ? cornerStartLat_
                                                     : fallbackLat;
    n.lon = (assistReady_ && cornerStartLon_ != 0.0) ? cornerStartLon_
                                                     : fallbackLon;
    assistReady_ = false;
    n.isAuto = false;
    n.spoken = false;
    S.recce.noteCount = noteCount_;
    S.recce.draftMods[0] = '\0';
    AudioEngine::instance().enqueuePacenote(0, n.dir, n.grade, n.mods, false,
                                            strcmp(n.sev, "RED") == 0, true);
    showHudToast("PACENOTE MARKED!", COLOR_EMERALD, 900);
  }

  void undoLastNote() {
    if (noteCount_ > 0) {
      noteCount_--;
      S.recce.noteCount = noteCount_;
      showHudToast("UNDO LAST NOTE", COLOR_AMBER, 800);
    }
  }

  // 25Hz Menger Curvature step (uses real GPS or synthesized course lat/lon)
  void step25Hz(double lat, double lon, float distM, float speedKph, float latG,
                float longG, uint8_t gear) {
    if (!S.recce.active || !crumbs_)
      return;

    // If VERIFY playback mode: trigger queued WAV pacenote chains ahead of car
    if (S.recce.verifyMode && S.recce.recState == 1 && notes_) {
      float speedMps = max(8.0f, speedKph / 3.6f);
      float leadM = constrain(speedMps * 2.8f, 60.0f, 250.0f);
      float stageLenM = hudResolveStage(S).lengthKm * 1000.0f;
      for (uint16_t i = 0; i < noteCount_; i++) {
        RecceNote &n = notes_[i];
        if (!n.spoken && distM >= (float)n.distM - leadM &&
            (float)n.distM - distM >= -12.0f) {
          n.spoken = true;
          int prevGap =
              (i > 0) ? max(0, (int)n.distM - (int)notes_[i - 1].distM - 35)
                      : (int)n.distM;
          if (prevGap < (int)RALLY_LAYOUT_INTO_GAP_M)
            prevGap = 0;
          int gapNext =
              (i + 1 < noteCount_)
                  ? max(0, (int)notes_[i + 1].distM - (int)n.distM - 35)
                  : 100;
          bool nearFinish =
              ((float)n.distM >= stageLenM - 350.0f) || (i + 1 == noteCount_);
          AudioEngine::instance().enqueuePacenote(
              prevGap, n.dir, n.grade, n.mods,
              gapNext <= (int)RALLY_LAYOUT_INTO_GAP_M,
              strcmp(n.sev, "RED") == 0, nearFinish);
          break;
        }
      }
      return;
    }

    if (S.recce.recState != 1)
      return;

    // Defer ENU origin and track recording until valid GNSS fix (or Demo Sim) with non-zero coordinates
    if ((lat == 0.0 && lon == 0.0) || (!S.gpsFixOk && !S.demoSimOn))
      return;

    // Establish ENU origin
    if (!originSet_) {
      lat0_ = lat;
      lon0_ = lon;
      originSet_ = true;
    }

    float cosLat = cosf((float)lat0_ * DEG_TO_RAD);
    float xM = (float)((lon - lon0_) * 111319.9 * cosLat);
    float yM = (float)((lat - lat0_) * 110540.0);

    if (crumbs_ && crumbCap_ > 0 &&
        (crumbCount_ == 0 ||
         fabsf(distM - crumbs_[crumbCount_ - 1].distM) >= 2.0f)) {
      if (crumbCount_ >= crumbCap_ && crumbCap_ >= 64) {
        const uint16_t keepTail = 32;
        uint16_t oldCount = crumbCount_ - keepTail;
        uint16_t decOld = oldCount / 2;
        for (uint16_t i = 0; i < decOld; i++) {
          crumbs_[i] = crumbs_[i * 2];
        }
        memmove(&crumbs_[decOld], &crumbs_[oldCount],
                keepTail * sizeof(RecceGpsPt));
        crumbCount_ = decOld + keepTail;
      } else if (crumbCount_ >= crumbCap_ && crumbCap_ >= 4) {
        uint16_t keep = crumbCap_ / 2;
        for (uint16_t i = 0; i < keep; i++) {
          crumbs_[i] = crumbs_[i * 2];
        }
        crumbCount_ = keep;
      }
      if (crumbCount_ < crumbCap_) {
        crumbs_[crumbCount_++] = {
            lat,  lon,   xM,  yM, distM, S.elapsedSec, speedKph / 3.6f,
            latG, longG, gear};
        S.recce.trackPtCount = crumbCount_;
      }
    }

    if (S.recce.autoMode == 0 || (distM - lastCrumbDist_) < 1.5f)
      return;
    lastCrumbDist_ = distM;

    // Menger Curvature on ~12m chord triplets (P1 @ -24m, P2 @ -12m, P3 @ 0m)
    float signedK = 0.0f;
    if (findMengerCurvature(signedK)) {
      float radiusM =
          (fabsf(signedK) > 1e-5f) ? (1.0f / fabsf(signedK)) : 9999.0f;
      bool cornerActive = (radiusM < 280.0f);
      int8_t dirSign =
          (signedK >= 0.0f)
              ? 1
              : -1; // + = Left turn (CCW in ENU), - = Right turn (CW)
      double cLat = (lat != 0.0) ? lat : STAGES[S.stageIdx].lat0;
      double cLon = (lon != 0.0) ? lon : STAGES[S.stageIdx].lon0;

      if (!inCorner_) {
        if (cornerActive) {
          inCorner_ = true;
          cornerStartM_ = distM;
          cornerStartLat_ = cLat;
          cornerStartLon_ = cLon;
          cornerSign_ = dirSign;
          cornerPeakK_ = fabsf(signedK);
          cornerMinKph_ = speedKph;
          cornerSampleCount_ = 0;
          pushCornerK(distM, fabsf(signedK));
        }
      } else {
        pushCornerK(distM, fabsf(signedK));
        if (fabsf(signedK) > cornerPeakK_)
          cornerPeakK_ = fabsf(signedK);
        if (speedKph < cornerMinKph_)
          cornerMinKph_ = speedKph;

        bool signFlip = (dirSign != cornerSign_ && radiusM < 200.0f);
        if (!cornerActive || signFlip) {
          finalizeCorner(distM);
          if (signFlip) {
            inCorner_ = true;
            cornerStartM_ = distM;
            cornerStartLat_ = cLat;
            cornerStartLon_ = cLon;
            cornerSign_ = dirSign;
            cornerPeakK_ = fabsf(signedK);
            cornerMinKph_ = speedKph;
            cornerSampleCount_ = 0;
            pushCornerK(distM, fabsf(signedK));
          }
        }
      }
    }
  }

  // Export all 4 Recce Formats to MicroSD (/recce/*) using short mutex snapshot
  bool exportAllFormatsToSd() {
    if (!S.sdOk || !xSdMutex) {
      showHudToast("NO MICROSD!", COLOR_RED, 1300);
      return false;
    }

    std::vector<RecceNote> snapNotes;
    uint8_t stIdx = 0;
    uint8_t passNum = 1;
    float stageLenM = 2000.0f;
    bool takenData = false;
    if (xDataMutex) {
      for (int attempt = 0; attempt < 3; attempt++) {
        if (xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
          takenData = true;
          break;
        }
        vTaskDelay(pdMS_TO_TICKS(5));
      }
      if (!takenData) {
        if (S.powerPhase != PHASE_SLEEP) {
          pendingExport_ = true;
          showHudToast("EXPORT BUSY - RETRY", COLOR_AMBER, 1000);
        }
        return false;
      }
    }
    if (notes_ && noteCount_ > 0) {
      snapNotes.assign(notes_, notes_ + noteCount_);
    }
    stIdx = (S.stageIdx < STAGE_COUNT) ? S.stageIdx : 0;
    passNum = max((uint8_t)1, S.recce.passNum);
    stageLenM = hudResolveStage(S, stIdx).lengthKm * 1000.0f;
    if (takenData)
      xSemaphoreGive(xDataMutex);

    if (snapNotes.empty()) {
      showHudToast("NO RECCE NOTES!", COLOR_RED, 1300);
      return false;
    }
    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(500)) != pdTRUE)
      return false;

    if (!SD.exists("/recce"))
      SD.mkdir("/recce");

    const uint16_t count = (uint16_t)snapNotes.size();
    char stageSlug[32];
    const char *src = STAGES[stIdx].name;
    size_t j = 0;
    for (size_t i = 0; src[i] && j < sizeof(stageSlug) - 1; i++) {
      char ch = src[i];
      stageSlug[j++] = (isalnum((unsigned char)ch)) ? ch : '_';
    }
    stageSlug[j] = '\0';

    // Auto-increment passNum by scanning /recce/ so exports after reboot never overwrite prior passes
    {
      char prefix[48];
      snprintf(prefix, sizeof(prefix), "T4S3_%s_P", stageSlug);
      const size_t prefixLen = strlen(prefix);
      uint16_t maxFoundPass = 0;
      File dir = SD.open("/recce");
      if (dir && dir.isDirectory()) {
        File entry = dir.openNextFile();
        while (entry) {
          const char *en = entry.name();
          if (en) {
            const char *slash = strrchr(en, '/');
            const char *fn = slash ? (slash + 1) : en;
            if (strncasecmp(fn, prefix, prefixLen) == 0) {
              const char *pNum = fn + prefixLen;
              if (isdigit((unsigned char)*pNum)) {
                char *endPtr = nullptr;
                unsigned long v = strtoul(pNum, &endPtr, 10);
                if (endPtr > pNum && *endPtr == '_' && v > maxFoundPass && v <= 255UL) {
                  maxFoundPass = (uint16_t)v;
                }
              }
            }
          }
          entry.close();
          entry = dir.openNextFile();
        }
        dir.close();
      }
      if (maxFoundPass >= passNum) {
        passNum = (maxFoundPass < 255U) ? (uint8_t)(maxFoundPass + 1U) : 255U;
      }
    }

    char base[80];
    snprintf(base, sizeof(base), "/recce/T4S3_%s_P%u", stageSlug, (unsigned)passNum);
    uint8_t filesOk = 0;

    // 1. Standard Full CSV
    auto writeCsvField = [](File &out, const char *s) {
      out.print('"');
      if (s) {
        for (; *s; ++s) {
          if (*s == '"')
            out.print("\"\"");
          else if (*s == '\r' || *s == '\n')
            out.print(' ');
          else
            out.print(*s);
        }
      }
      out.print('"');
    };
    auto writeCString = [](File &out, const char *s) {
      out.print('"');
      if (s) {
        for (; *s; ++s) {
          if (*s == '"' || *s == '\\') {
            out.print('\\');
            out.print(*s);
          } else if (*s == '\r' || *s == '\n')
            out.print(' ');
          else
            out.print(*s);
        }
      }
      out.print('"');
    };

    {
      char path[96];
      snprintf(path, sizeof(path), "%s_PACENOTES.csv", base);
      File f = SD.open(path, FILE_WRITE);
      if (f) {
        f.println("idx,distance_m,gap_to_next_m,direction,grade,modifiers,"
                  "severity,lat,lon,auto");
        for (uint16_t i = 0; i < count; i++) {
          const RecceNote &n = snapNotes[i];
          uint32_t nextD = (i + 1 < count)
                               ? snapNotes[i + 1].distM
                               : (uint32_t)max(0.0f, stageLenM);
          int32_t gap = max((int32_t)0, (int32_t)nextD - (int32_t)n.distM);
          f.printf("%u,%lu,%ld,", i + 1, (unsigned long)n.distM, (long)gap);
          writeCsvField(f, n.dir);
          f.printf(",%u,", n.grade);
          writeCsvField(f, n.mods);
          f.printf(",%s,%.6f,%.6f,%u\n", n.sev, n.lat, n.lon, n.isAuto ? 1 : 0);
        }
        if (!f.getWriteError())
          filesOk++;
        f.close();
      }
    }

    // 2. Co-Driver Text Pace Sheet
    {
      char path[96];
      snprintf(path, sizeof(path), "%s_PACENOTES.txt", base);
      File f = SD.open(path, FILE_WRITE);
      if (f) {
        f.printf("T4S3 PACENOTES - %s - PASS %u (%u NOTES)\n",
                 STAGES[stIdx].name, passNum, count);
        f.println(
            "------------------------------------------------------------");
        for (uint16_t i = 0; i < count; i++) {
          const RecceNote &n = snapNotes[i];
          f.printf("%02u  %5lum  %-7s G%u  [%s]\n", i + 1,
                   (unsigned long)n.distM, n.dir, n.grade, n.mods);
        }
        if (!f.getWriteError())
          filesOk++;
        f.close();
      }
    }

    // 3. Jemba-Compatible CSV
    {
      char path[96];
      snprintf(path, sizeof(path), "%s_JEMBA.csv", base);
      File f = SD.open(path, FILE_WRITE);
      if (f) {
        f.println("DIST_M,CALL,GRADE,MODIFIERS,NOTES");
        for (uint16_t i = 0; i < count; i++) {
          const RecceNote &n = snapNotes[i];
          f.printf("%lu,", (unsigned long)n.distM);
          writeCsvField(f, n.dir);
          f.printf(",%u,", n.grade);
          writeCsvField(f, n.mods);
          f.print(',');
          char notesComb[96];
          snprintf(notesComb, sizeof(notesComb), "%s G%u %s", n.dir, n.grade,
                   n.mods);
          writeCsvField(f, notesComb);
          f.print('\n');
        }
        if (!f.getWriteError())
          filesOk++;
        f.close();
      }
    }

    // 4. ESP32-S3 C++ Header Table
    {
      char path[96];
      snprintf(path, sizeof(path), "%s_ESP32.h", base);
      File f = SD.open(path, FILE_WRITE);
      if (f) {
        f.println("#pragma once\n#include <stdint.h>\n");
        f.println(
            "struct ExportedPacenoteEntry { uint32_t dist_m; char dir[8]; "
            "uint8_t grade; const char* mods; double lat; double lon; };\n");
        f.println("static const ExportedPacenoteEntry STAGE_PACENOTES[] = {");
        for (uint16_t i = 0; i < count; i++) {
          const RecceNote &n = snapNotes[i];
          f.printf("  { %lu, ", (unsigned long)n.distM);
          writeCString(f, n.dir);
          f.printf(", %u, ", n.grade);
          writeCString(f, n.mods);
          f.printf(", %.6f, %.6f }%s\n", n.lat, n.lon,
                   (i + 1 < count) ? "," : "");
        }
        f.println("};\n");
        f.printf("static const size_t STAGE_PACENOTES_COUNT = %u;\n", count);
        if (!f.getWriteError())
          filesOk++;
        f.close();
      }
    }

    xSemaphoreGive(xSdMutex);
    if (filesOk == 4) {
      uint8_t nextPass = (passNum < 255U) ? (uint8_t)(passNum + 1U) : 255U;
      if (!xDataMutex) {
        S.recce.passNum = nextPass;
      } else if (xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        S.recce.passNum = nextPass;
        xSemaphoreGive(xDataMutex);
      }
      AudioEngine::instance().enqueueTone(1760, 80, 0.35f, 2, 50, false);
      showHudToast("EXPORTED 4 FORMATS TO SD!", COLOR_EMERALD, 1500);
      return true;
    }
    showHudToast(filesOk > 0 ? "PARTIAL SD EXPORT ERR" : "SD EXPORT FAILED!",
                 COLOR_RED, 1600);
    return false;
  }

  // Compact 4-page Paginated Recce Builder Overlay on 600x450 AMOLED
  void renderOverlay(LGFX_Sprite &c, const HUDState &st = S) {
    c.fillScreen(COLOR_BG);

    // Header bar (0..38)
    c.fillRect(0, 0, SCREEN_WIDTH, 38, COLOR_EMERALD_FILL);
    c.drawFastHLine(0, 38, SCREEN_WIDTH, COLOR_EMERALD_BRIGHT);
    char hdr[48];
    snprintf(hdr, sizeof(hdr), "RECCE P%u · %u NOTES · %s", st.recce.passNum,
             st.recce.noteCount, st.recce.verifyMode ? "VERIFY" : "CAPTURE");
    hudDrawAaText(c, FONT_UI_MD, hdr, 10, 10, COLOR_WHITE, COLOR_EMERALD_FILL, 0);

    // CLEAR & EXIT touch pills at top right
    uint16_t clrBg = clearArmed_ ? COLOR_RED : COLOR_PANEL;
    c.fillRoundRect(422, 4, 78, 30, 5, clrBg);
    c.drawRoundRect(422, 4, 78, 30, 5, clearArmed_ ? COLOR_WHITE : COLOR_AMBER);
    hudDrawAaText(c, FONT_UI_SM, clearArmed_ ? "CONFIRM" : "CLEAR", 461, 13,
                  clearArmed_ ? COLOR_WHITE : COLOR_AMBER, clrBg, 1);

    c.fillRoundRect(508, 4, 84, 30, 5, COLOR_RED_FILL);
    c.drawRoundRect(508, 4, 84, 30, 5, COLOR_RED);
    hudDrawAaText(c, FONT_UI_SM, "EXIT", 550, 13, COLOR_WHITE, COLOR_RED_FILL, 1);

    // Direction & Grade Row (y=46..98): 6 Direction buttons (x=8..376) +
    // Grades 1..6 (x=380..593)
    const char *dirs[6] = {"L", "R", "HP_L", "HP_R", "CHIC", "FEAT"};
    const char *dirVals[6] = {"L", "R", "HP_L", "HP_R", "CHICANE", "FEAT"};
    for (int i = 0; i < 6; i++) {
      int bx = 8 + i * 62;
      bool sel = (strcmp(st.recce.draftDir, dirVals[i]) == 0);
      uint16_t dBg = sel ? COLOR_AMBER : COLOR_PANEL;
      c.fillRoundRect(bx, 46, 58, 44, 6, dBg);
      c.drawRoundRect(bx, 46, 58, 44, 6, sel ? COLOR_WHITE : COLOR_BORDER);
      hudDrawAaText(c, FONT_UI_SM, dirs[i], bx + 29, 62, sel ? COLOR_BG : COLOR_WHITE, dBg, 1);
    }

    // Grade 1..6 pills on right side of top row (y=46..98, x=380..593)
    bool isFeat = (strcmp(st.recce.draftDir, "FEAT") == 0);
    for (int g = 1; g <= 6; g++) {
      int gx = 380 + (g - 1) * 36;
      bool sel = (!isFeat && st.recce.draftGrade == g);
      uint16_t gBg = sel ? COLOR_CYAN : COLOR_PANEL;
      c.fillRoundRect(gx, 46, 33, 44, 5, gBg);
      c.drawRoundRect(gx, 46, 33, 44, 5, COLOR_BORDER);
      char gs[4];
      snprintf(gs, sizeof(gs), "%d", g);
      hudDrawAaText(c, FONT_UI_MD, gs, gx + 16, 59,
                    sel ? COLOR_BG : (isFeat ? COLOR_MUTED : COLOR_WHITE), gBg, 1);
    }

    // Draft Preview Banner (y=98..136)
    c.fillRoundRect(8, 98, 584, 36, 5, COLOR_PANEL);
    c.drawRoundRect(8, 98, 584, 36, 5, COLOR_BORDER);
    char draftLine[112];
    uint8_t dispGrade = isFeat ? 0 : st.recce.draftGrade;
    snprintf(draftLine, sizeof(draftLine), "DRAFT @ %lum: %s %u %s",
             (unsigned long)st.distMeters, st.recce.draftDir, dispGrade,
             st.recce.draftMods[0] ? st.recce.draftMods : "(NO MODS)");
    hudDrawAaText(c, FONT_UI_MD, draftLine, 16, 107, COLOR_AMBER, COLOR_PANEL, 0);
    char spdPts[28];
    snprintf(spdPts, sizeof(spdPts), "%.0fKM/H · %uPT", st.speedKph, crumbCount_);
    hudDrawAaText(c, FONT_UI_SM, spdPts, 584, 111, COLOR_GRAY, COLOR_PANEL, 2);

    // 4-Page Tabs: LINE / SURF / HAZARD / LINKS (y=142..180)
    for (int p = 0; p < 4; p++) {
      int px = 8 + p * 147;
      bool active = ((st.recce.modPage & 0x03) == p);
      uint16_t pBg = active ? COLOR_CYAN : COLOR_DARK_GRAY;
      c.fillRoundRect(px, 142, 142, 36, 6, pBg);
      hudDrawAaText(c, FONT_UI_MD, RECCE_PAGE_NAMES[p], px + 71, 151,
                    active ? COLOR_BG : COLOR_GRAY, pBg, 1);
    }

    // 8 Large Touch Modifier Buttons (2 rows x 4 cols, y=188..332)
    uint8_t pg = st.recce.modPage & 0x03;
    for (int idx = 0; idx < 8; idx++) {
      int row = idx / 4;
      int col = idx % 4;
      int bx = 8 + col * 147;
      int by = 188 + row * 72;
      const char *lbl = RECCE_MOD_GRID[pg][idx];
      bool active = hasModToken(st.recce.draftMods, lbl);
      uint16_t mBg = active ? COLOR_AMBER : COLOR_PANEL;
      c.fillRoundRect(bx, by, 142, 64, 7, mBg);
      c.drawRoundRect(bx, by, 142, 64, 7, active ? COLOR_WHITE : COLOR_BORDER);
      hudDrawAaText(c, FONT_UI_MD, lbl, bx + 71, by + 23,
                    active ? COLOR_BG : COLOR_WHITE, mBg, 1);
    }

    // Action Bar (y=344..392): MARK NOTE, UNDO, VERIFY/RECCE, EXPORT SD
    c.fillRoundRect(8, 344, 176, 48, 7, COLOR_EMERALD);
    hudDrawAaText(c, FONT_UI_MD, "MARK NOTE", 96, 359, COLOR_BG, COLOR_EMERALD, 1);

    c.fillRoundRect(192, 344, 118, 48, 7, COLOR_PANEL);
    c.drawRoundRect(192, 344, 118, 48, 7, COLOR_BORDER);
    hudDrawAaText(c, FONT_UI_MD, "UNDO", 251, 359, COLOR_WHITE, COLOR_PANEL, 1);

    uint16_t vBg = st.recce.verifyMode ? COLOR_PURPLE : COLOR_PANEL;
    c.fillRoundRect(318, 344, 134, 48, 7, vBg);
    c.drawRoundRect(318, 344, 134, 48, 7, COLOR_BORDER);
    hudDrawAaText(c, FONT_UI_MD, st.recce.verifyMode ? "VERIFY:ON" : "RECCE:ON", 385, 359,
                  st.recce.verifyMode ? COLOR_BG : COLOR_CYAN, vBg, 1);

    c.fillRoundRect(460, 344, 132, 48, 7, COLOR_AMBER);
    c.drawRoundRect(460, 344, 132, 48, 7, COLOR_WHITE);
    hudDrawAaText(c, FONT_UI_MD, "EXPORT SD", 526, 359, COLOR_BG, COLOR_AMBER, 1);

    // Interactive Footer Bar (y=402..450): AUTO MODE | START/SF FLAG | FINISH FLAG | SAVE & DRIVE
    c.fillRect(0, 402, SCREEN_WIDTH, 48, COLOR_PANEL);
    c.drawFastHLine(0, 402, SCREEN_WIDTH, COLOR_BORDER);

    const char *autoTxt = (st.recce.autoMode == 2) ? "AUTO: MENGER" : ((st.recce.autoMode == 1) ? "AUTO: ASSIST" : "AUTO: MANUAL");
    uint16_t autoCol = (st.recce.autoMode == 2) ? COLOR_CYAN : ((st.recce.autoMode == 1) ? COLOR_AMBER : COLOR_GRAY);
    c.fillRoundRect(8, 407, 182, 38, 6, COLOR_DARK_GRAY);
    c.drawRoundRect(8, 407, 182, 38, 6, autoCol);
    hudDrawAaText(c, FONT_UI_SM, autoTxt, 99, 420, autoCol, COLOR_DARK_GRAY, 1);

    const StageDef stDef = hudResolveStage(st);
    const bool unifiedSf = (st.stageIdx == 0) ? !st.freeGateSeparated : (stDef.type == TYPE_TRACK);
    bool hasSt = st.customGateValid[st.stageIdx];
    bool hasFn = st.customFinValid[st.stageIdx];
    const char *stLbl = unifiedSf
                            ? (hasSt ? "S/F OK" : "SET S/F")
                            : (hasSt ? "ST OK" : "SET ST");
    uint16_t stBg = hasSt ? COLOR_EMERALD_FILL : COLOR_DARK_GRAY;
    uint16_t stBrd = hasSt ? COLOR_EMERALD_BRIGHT : COLOR_AMBER;
    c.fillRoundRect(196, 407, 102, 38, 6, stBg);
    c.drawRoundRect(196, 407, 102, 38, 6, stBrd);
    hudDrawAaText(c, FONT_UI_SM, stLbl, 247, 420, hasSt ? COLOR_WHITE : COLOR_AMBER, stBg, 1);

    const char *fnLbl = unifiedSf ? "S/F MODE" : (hasFn ? "FIN OK" : "SET FIN");
    uint16_t fnBg = unifiedSf ? COLOR_DARK_GRAY : (hasFn ? COLOR_AMBER_BG : COLOR_DARK_GRAY);
    uint16_t fnBrd = unifiedSf ? COLOR_BORDER : (hasFn ? COLOR_YELLOW : COLOR_CYAN);
    c.fillRoundRect(304, 407, 106, 38, 6, fnBg);
    c.drawRoundRect(304, 407, 106, 38, 6, fnBrd);
    hudDrawAaText(c, FONT_UI_SM, fnLbl, 357, 420, unifiedSf ? COLOR_GRAY : (hasFn ? COLOR_YELLOW : COLOR_CYAN), fnBg, 1);

    c.fillRoundRect(416, 407, 176, 38, 6, COLOR_EMERALD_FILL);
    c.drawRoundRect(416, 407, 176, 38, 6, COLOR_EMERALD_BRIGHT);
    hudDrawAaText(c, FONT_UI_SM, "SAVE & DRIVE >", 504, 420, COLOR_WHITE, COLOR_EMERALD_FILL, 1);
  }

  bool handleTouch(int16_t tx, int16_t ty) {
    if (!S.recce.active)
      return false;

    // Header CLEAR (x=420..500) & EXIT (x=504..600)
    if (ty < 42) {
      if (tx >= 504) {
        clearArmed_ = false;
        exitRecce();
        return true;
      }
      if (tx >= 420) {
        if (noteCount_ == 0 || clearArmed_) {
          clearArmed_ = false;
          clearSession();
          showHudToast("RECCE SESSION CLEARED", COLOR_AMBER, 950);
        } else {
          clearArmed_ = true;
          showHudToast("TAP CONFIRM TO CLEAR ALL", COLOR_RED, 1400);
        }
        return true;
      }
    }
    clearArmed_ = false;

    // Row 1: Directions (L, R, HP_L, HP_R, CHIC, FEAT) & Grades (1..6)
    // (y=44..94)
    if (ty >= 44 && ty <= 94) {
      if (tx < 378) {
        const char *dirVals[6] = {"L", "R", "HP_L", "HP_R", "CHICANE", "FEAT"};
        int idx = constrain((tx - 8) / 62, 0, 5);
        strncpy(S.recce.draftDir, dirVals[idx], sizeof(S.recce.draftDir) - 1);
        S.recce.draftDir[sizeof(S.recce.draftDir) - 1] = '\0';
        if (idx == 5) {
          S.recce.draftGrade = 0;
        } else if (S.recce.draftGrade == 0) {
          S.recce.draftGrade = 4;
        }
      } else {
        int g = constrain(1 + (tx - 380) / 36, 1, 6);
        S.recce.draftGrade = (uint8_t)g;
        if (strcmp(S.recce.draftDir, "FEAT") == 0) {
          strncpy(S.recce.draftDir, "L", sizeof(S.recce.draftDir) - 1);
        }
      }
      return true;
    }
    // Page Tabs (y=140..182)
    if (ty >= 140 && ty <= 182) {
      S.recce.modPage = (uint8_t)constrain((tx - 8) / 147, 0, 3);
      return true;
    }
    // 8 Modifier Grid (y=186..332)
    if (ty >= 186 && ty <= 332) {
      int row = (ty >= 260) ? 1 : 0;
      int col = constrain((tx - 8) / 147, 0, 3);
      toggleModChip((uint8_t)(row * 4 + col));
      return true;
    }
    // Action Bar (y=340..396)
    if (ty >= 340 && ty <= 398) {
      if (tx < 188) {
        commitManualNote();
      } else if (tx < 314) {
        undoLastNote();
      } else if (tx < 456) {
        S.recce.verifyMode = !S.recce.verifyMode;
        if (S.recce.verifyMode) {
          resetSpokenFlags();
          S.distMeters = 0.0f;
          S.elapsedSec = 0.0f;
        }
        showHudToast(S.recce.verifyMode ? "VERIFY VOICE PLAYBACK ON"
                                        : "RECCE CAPTURE MODE",
                     COLOR_CYAN, 1100);
      } else {
        pendingExport_ = true;
      }
      return true;
    }
    // Footer Bar (y >= 402): AUTO MODE cycle | S/F or START flag | FINISH flag | SAVE & DRIVE
    if (ty >= 402) {
      if (tx < 194) {
        S.recce.autoMode = (uint8_t)((S.recce.autoMode + 1) % 3);
        const char *mLbl = (S.recce.autoMode == 2) ? "RECCE AUTO: MENGER" : ((S.recce.autoMode == 1) ? "RECCE AUTO: ASSIST" : "RECCE AUTO: MANUAL");
        showHudToast(mLbl, COLOR_CYAN, 950);
        return true;
      }
      if (tx < 302) {
        hudToggleStageFlagFromRecce(false);
        return true;
      }
      if (tx < 414) {
        hudToggleStageFlagFromRecce(true);
        return true;
      }
      if (tx >= 414) {
        exitRecce();
        S.recce.verifyMode = false;
        resetSpokenFlags();
        S.activeView = 0;
        showHudToast("NOTES SAVED · READY TO DRIVE", COLOR_EMERALD, 1300);
        return true;
      }
    }
    return false;
  }

  bool consumePendingExport() {
    bool p = pendingExport_;
    pendingExport_ = false;
    return p;
  }

  void resetSpokenFlags() {
    if (!notes_)
      return;
    for (uint16_t i = 0; i < noteCount_; i++) {
      notes_[i].spoken = false;
    }
  }

  void markNoteSpoken(uint16_t idx) {
    if (notes_ && idx < noteCount_)
      notes_[idx].spoken = true;
  }

  uint16_t getNoteCount() const { return noteCount_; }
  const RecceNote *getNotes() const { return notes_; }
  bool isClearArmed() const { return clearArmed_; }

private:
  RecceEngine() = default;
  static constexpr size_t MAX_CRUMBS = 4096;
  static constexpr size_t MAX_NOTES = 256;
  static constexpr size_t MAX_CORNER_K = 128;

  RecceGpsPt *crumbs_ = nullptr;
  RecceNote *notes_ = nullptr;
  size_t crumbCap_ = 0;
  size_t noteCap_ = 0;
  uint16_t crumbCount_ = 0;
  uint16_t noteCount_ = 0;

  bool originSet_ = false;
  double lat0_ = 0.0, lon0_ = 0.0;
  float lastCrumbDist_ = -5.0f;
  volatile bool pendingExport_ = false;
  bool clearArmed_ = false;

  bool inCorner_ = false;
  float cornerStartM_ = 0.0f;
  double cornerStartLat_ = 0.0, cornerStartLon_ = 0.0;
  bool assistReady_ = false;
  int8_t cornerSign_ = 1;
  float cornerPeakK_ = 0.0f;
  float cornerMinKph_ = 200.0f;
  float cornerDistBuf_[MAX_CORNER_K] = {0};
  float cornerKBuf_[MAX_CORNER_K] = {0};
  uint16_t cornerSampleCount_ = 0;

  void pushCornerK(float d, float absK) {
    if (cornerSampleCount_ < MAX_CORNER_K) {
      cornerDistBuf_[cornerSampleCount_] = d;
      cornerKBuf_[cornerSampleCount_] = absK;
      cornerSampleCount_++;
    }
  }

  bool findMengerCurvature(float &outSignedK) const {
    if (crumbCount_ < 4)
      return false;
    const RecceGpsPt &p3 = crumbs_[crumbCount_ - 1];
    int idx2 = -1, idx1 = -1;
    for (int i = (int)crumbCount_ - 2; i >= 0; i--) {
      float ds = p3.distM - crumbs_[i].distM;
      if (idx2 < 0 && ds >= 10.0f)
        idx2 = i;
      if (ds >= 20.0f) {
        idx1 = i;
        break;
      }
    }
    if (idx1 < 0 || idx2 < 0)
      return false;

    const RecceGpsPt &p1 = crumbs_[idx1];
    const RecceGpsPt &p2 = crumbs_[idx2];

    float dx12 = p2.xM - p1.xM, dy12 = p2.yM - p1.yM;
    float dx23 = p3.xM - p2.xM, dy23 = p3.yM - p2.yM;
    float dx13 = p3.xM - p1.xM, dy13 = p3.yM - p1.yM;

    float a = hypotf(dx12, dy12);
    float b = hypotf(dx23, dy23);
    float c = hypotf(dx13, dy13);
    if (a < 2.0f || b < 2.0f || c < 4.0f)
      return false;

    float twiceArea = dx12 * dy13 - dy12 * dx13;
    outSignedK = (2.0f * twiceArea) / (a * b * c);
    return true;
  }

  void computeSeverity(RecceNote &n) {
    if (strstr(n.mods, "DANGER") || strstr(n.dir, "HP") ||
        (n.grade > 0 && n.grade <= 2)) {
      strcpy(n.sev, "RED");
    } else if ((n.grade > 0 && n.grade <= 4) || strstr(n.mods, "CAUTION") ||
               strstr(n.mods, "WATER")) {
      strcpy(n.sev, "AMBER");
    } else {
      strcpy(n.sev, "GREEN");
    }
  }

  void finalizeCorner(float dEndM) {
    inCorner_ = false;
    float arcLen = dEndM - cornerStartM_;
    if (arcLen < 12.0f || noteCount_ >= noteCap_)
      return;

    float peakR = (cornerPeakK_ > 1e-5f) ? (1.0f / cornerPeakK_) : 9999.0f;
    uint8_t grade = 6;
    if (peakR < 26.0f)
      grade = 1;
    else if (peakR < 50.0f)
      grade = 2;
    else if (peakR < 85.0f)
      grade = 3;
    else if (peakR < 140.0f)
      grade = 4;
    else if (peakR < 215.0f)
      grade = 5;
    else
      grade = 6;

    bool isHp = (peakR < 19.0f && cornerMinKph_ < 38.0f);
    const char *dirStr = isHp ? ((cornerSign_ < 0) ? "HP_R" : "HP_L")
                              : ((cornerSign_ < 0) ? "R" : "L");

    // Compare 1st half vs 2nd half mean curvature for TIGHTENS / OPENS
    float midM = cornerStartM_ + arcLen * 0.5f;
    float sum1 = 0, sum2 = 0;
    int c1 = 0, c2 = 0;
    for (uint16_t i = 0; i < cornerSampleCount_; i++) {
      if (cornerDistBuf_[i] < midM) {
        sum1 += cornerKBuf_[i];
        c1++;
      } else {
        sum2 += cornerKBuf_[i];
        c2++;
      }
    }
    float m1 = c1 ? (sum1 / c1) : 0.0f;
    float m2 = c2 ? (sum2 / c2) : 0.0f;

    char mods[64] = "";
    if (!isHp) {
      if (m1 > 0.0f && m2 > m1 * 1.30f)
        strncat(mods, "TIGHTENS", sizeof(mods) - strlen(mods) - 1);
      else if (m1 > 0.0f && m2 < m1 * 0.70f)
        strncat(mods, "OPENS", sizeof(mods) - strlen(mods) - 1);
      if (arcLen > 55.0f) {
        if (mods[0])
          strncat(mods, "|", sizeof(mods) - strlen(mods) - 1);
        strncat(mods, "LONG", sizeof(mods) - strlen(mods) - 1);
      }
    }

    if (S.recce.autoMode == 2) {
      RecceNote &n = notes_[noteCount_++];
      n.distM = (uint32_t)max(0.0f, cornerStartM_ - 10.0f);
      strncpy(n.dir, dirStr, sizeof(n.dir) - 1);
      n.dir[sizeof(n.dir) - 1] = '\0';
      n.grade = isHp ? 1 : grade;
      strncpy(n.mods, mods, sizeof(n.mods) - 1);
      n.mods[sizeof(n.mods) - 1] = '\0';
      computeSeverity(n);
      n.lat = (cornerStartLat_ != 0.0)
                  ? cornerStartLat_
                  : ((S.gpsLat != 0.0) ? S.gpsLat : STAGES[S.stageIdx].lat0);
      n.lon = (cornerStartLon_ != 0.0)
                  ? cornerStartLon_
                  : ((S.gpsLon != 0.0) ? S.gpsLon : STAGES[S.stageIdx].lon0);
      n.isAuto = true;
      n.spoken = false;
      S.recce.noteCount = noteCount_;
    } else {
      strncpy(S.recce.draftDir, dirStr, sizeof(S.recce.draftDir) - 1);
      S.recce.draftDir[sizeof(S.recce.draftDir) - 1] = '\0';
      S.recce.draftGrade = isHp ? 1 : grade;
      strncpy(S.recce.draftMods, mods, sizeof(S.recce.draftMods) - 1);
      S.recce.draftMods[sizeof(S.recce.draftMods) - 1] = '\0';
      assistReady_ = true;
      showHudToast("CORNER DETECTED -> PRESS MARK", COLOR_CYAN, 1100);
    }
  }
};

// ============================================================================
// 25Hz SYNCHRONIZED MICROSD TELEMETRY LOGGER (WITH INMP441 SYNC TAGS)
// ============================================================================
struct TelemetryLogSample {
  uint32_t ms;
  float elapsedSec;
  double gpsLat;
  double gpsLon;
  float speedKph;
  uint8_t sats;
  float hdop;
  float latG;
  float longG;
  uint16_t rpm;
  uint8_t gear;
  int16_t ectC;
  float boostBar;
  float micDbFs;
  bool evMode;
  float evPowerKw;
  float evRegenG;
  float evFricG;
  float evSocPct;
  bool evBmsValid;
};

class TelemetryLogger {
public:
  static TelemetryLogger &instance() {
    static TelemetryLogger tl;
    return tl;
  }

  void requestStartNewFile(uint8_t stageIdx) {
    pendingStageIdx_.store((stageIdx < STAGE_COUNT) ? stageIdx : 0,
                           std::memory_order_relaxed);
    pendingCmd_.store(LOG_CMD_START, std::memory_order_release);
  }

  void requestCloseFile() {
    pendingCmd_.store(LOG_CMD_CLOSE, std::memory_order_release);
  }

  void processPending() {
    uint8_t cmd = pendingCmd_.exchange(LOG_CMD_NONE, std::memory_order_acq_rel);
    bool lockBusy = false;
    if (cmd == LOG_CMD_START) {
      startNewFile(pendingStageIdx_.load(std::memory_order_acquire), &lockBusy);
    } else if (cmd == LOG_CMD_CLOSE) {
      closeFile(&lockBusy);
    }
    if (lockBusy && cmd != LOG_CMD_NONE) {
      uint8_t expected = LOG_CMD_NONE;
      pendingCmd_.compare_exchange_strong(expected, cmd,
                                          std::memory_order_release,
                                          std::memory_order_relaxed);
    }
  }

  bool startNewFile(uint8_t stageIdx = 255, bool *outLockBusy = nullptr) {
    if (outLockBusy)
      *outLockBusy = false;
    if (!S.sdOk || !xSdMutex)
      return false;
    uint8_t safeIdx = (stageIdx < STAGE_COUNT)
                          ? stageIdx
                          : ((S.stageIdx < STAGE_COUNT) ? S.stageIdx : 0);
    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(100)) != pdTRUE) {
      if (outLockBusy)
        *outLockBusy = true;
      return false;
    }

    if (logFile_) {
      logFile_.close();
      fileOpen_.store(false, std::memory_order_release);
    }
    if (!SD.exists("/logs"))
      SD.mkdir("/logs");

    uint32_t seq = nextLogSeq();
    char name[64];
    snprintf(name, sizeof(name), "/logs/T4S3_S%u_%04lu.csv", (unsigned)safeIdx,
             (unsigned long)seq);
    logFile_ = SD.open(name, FILE_WRITE);
    if (logFile_) {
      size_t hdrBytes = logFile_.println(
          "timestamp,elapsed_time,latitude,longitude,speed,satellites,hdop,x_"
          "acc,y_acc,rpm,gear,coolant_temp,manifold_pressure,audio_dbfs,sync_"
          "mark,ev_power_kw,ev_regen_g,ev_fric_g,ev_soc_pct");
      if (hdrBytes > 0) {
        logFile_.println("s,s,deg,deg,m/s,,,G,G,rpm,,C,bar,dBFS,,kW,G,G,%");
      }
      if (hdrBytes == 0 || logFile_.getWriteError()) {
        logFile_.close();
        fileOpen_.store(false, std::memory_order_release);
        xSemaphoreGive(xSdMutex);
        updateSharedLogState(true, false, false, false);
        showHudToast("SD LOG OPEN ERROR", COLOR_RED, 1400);
        return false;
      }
      flushCounter_ = 0;
      errStreak_ = 0;
    }
    bool opened = (bool)logFile_;
    fileOpen_.store(opened, std::memory_order_release);
    xSemaphoreGive(xSdMutex);
    updateSharedLogState(true, opened, opened, false);
    return opened;
  }

  void closeFile(bool *outLockBusy = nullptr) {
    if (outLockBusy)
      *outLockBusy = false;
    if (!xSdMutex)
      return;
    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(150)) == pdTRUE) {
      if (logFile_) {
        logFile_.flush();
        logFile_.close();
      }
      fileOpen_.store(false, std::memory_order_release);
      if (!outLockBusy) {
        pendingCmd_.store(LOG_CMD_NONE, std::memory_order_release);
      }
      xSemaphoreGive(xSdMutex);
      updateSharedLogState(true, false, false, false);
    } else if (outLockBusy) {
      *outLockBusy = true;
    }
  }

  void logRow25Hz(const TelemetryLogSample &smp) {
    if (!S.sdOk || !fileOpen_.load(std::memory_order_acquire) || !xSdMutex)
      return;

    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(8)) == pdTRUE) {
      if (!logFile_) {
        fileOpen_.store(false, std::memory_order_release);
        xSemaphoreGive(xSdMutex);
        return;
      }
      char syncTag[24];
      hudTakeSyncTag(syncTag, sizeof(syncTag));

      char evPowStr[12] = "";
      char evRegStr[12] = "";
      char evFrcStr[12] = "";
      char evSocStr[12] = "";
      if (smp.evMode) {
        snprintf(evPowStr, sizeof(evPowStr), "%.0f", smp.evPowerKw);
        snprintf(evRegStr, sizeof(evRegStr), "%.3f", smp.evRegenG);
        snprintf(evFrcStr, sizeof(evFrcStr), "%.3f", smp.evFricG);
        if (smp.evBmsValid) {
          snprintf(evSocStr, sizeof(evSocStr), "%.0f", smp.evSocPct);
        }
      }

      size_t n = logFile_.printf(
          "%.3f,%.3f,%.6f,%.6f,%.2f,%u,%.2f,%.3f,%.3f,%u,%u,%d,%.2f,%.1f,%s,%s,"
          "%s,%s,%s\n",
          (double)smp.ms / 1000.0, smp.elapsedSec, smp.gpsLat, smp.gpsLon,
          smp.speedKph / 3.6f, smp.sats, smp.hdop, smp.latG, -smp.longG,
          smp.rpm, smp.gear, smp.ectC, smp.boostBar, smp.micDbFs, syncTag,
          evPowStr, evRegStr, evFrcStr, evSocStr);
      bool writeOk = (n > 0) && !logFile_.getWriteError();
      if (writeOk) {
        flushCounter_++;
        errStreak_ = 0;
        if (flushCounter_ >= 25) {
          logFile_.flush();
          if (logFile_.getWriteError())
            writeOk = false;
          flushCounter_ = 0;
        }
      }
      bool halted = false;
      if (!writeOk) {
        errStreak_++;
        if (errStreak_ >= 5) {
          logFile_.close();
          fileOpen_.store(false, std::memory_order_release);
          halted = true;
        }
      }
      xSemaphoreGive(xSdMutex);
      if (writeOk || halted) {
        updateSharedLogState(halted, false, false, writeOk);
      }
      if (halted) {
        showHudToast("SD WRITE FAIL - LOG HALTED", COLOR_RED, 1600);
      }
    }
  }

private:
  TelemetryLogger() = default;
  enum PendingLogCmd : uint8_t {
    LOG_CMD_NONE = 0,
    LOG_CMD_START = 1,
    LOG_CMD_CLOSE = 2
  };
  File logFile_;
  std::atomic<bool> fileOpen_{false};
  std::atomic<uint8_t> pendingCmd_{LOG_CMD_NONE};
  std::atomic<uint8_t> pendingStageIdx_{0};
  uint8_t flushCounter_ = 0;
  uint8_t errStreak_ = 0;
  uint32_t fallbackSeq_ = 0;

  void updateSharedLogState(bool setLogging, bool loggingVal, bool resetRows,
                            bool incRows) {
    auto apply = [&]() {
      if (setLogging)
        S.isLogging = loggingVal;
      if (resetRows)
        S.sdLogRows = 0;
      if (incRows)
        S.sdLogRows++;
    };
    if (!xDataMutex ||
        xSemaphoreGetMutexHolder(xDataMutex) == xTaskGetCurrentTaskHandle()) {
      apply();
      return;
    }
    if (xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(25)) == pdTRUE) {
      apply();
      xSemaphoreGive(xDataMutex);
    }
  }

  uint32_t nextLogSeq() {
    uint32_t seq = ++fallbackSeq_;
    Preferences p;
    if (p.begin("t4s3_log", false)) {
      seq = p.getULong("seq", 0) + 1;
      p.putULong("seq", seq);
      p.end();
      fallbackSeq_ = seq;
    }
    return seq;
  }
};

inline void hudStartTelemetryLog() {
  TelemetryLogger::instance().requestStartNewFile(S.stageIdx);
}

inline void hudStopTelemetryLog() {
  TelemetryLogger::instance().requestCloseFile();
}
