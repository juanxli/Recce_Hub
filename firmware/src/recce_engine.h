#pragma once

// clang-format off
#include <Arduino.h>
#include <FS.h>
#include <LittleFS.h>
#include <LovyanGFX.hpp>
#include <Preferences.h>
#include <esp_heap_caps.h>
#include <esp_task_wdt.h>
#include <rom/miniz.h>
#include <algorithm>
#include <atomic>
#include <ctype.h>
#include <math.h>
#include "hud_types.h"
#include "hud_logic_pure.h"
#include "hud_i18n.h"
#include "hud_fonts.h"
#include "audio_engine.h"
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

extern SemaphoreHandle_t xSdMutex;
void stopActiveStageRunLocked(const char *toastMsg, bool discardLog);

static inline void recceFeedWdt() {
  if (esp_task_wdt_status(nullptr) == ESP_OK) {
    esp_task_wdt_reset();
  }
}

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

struct RecceFileEntry {
  char filename[48];
  char basePath[48];
  char displayName[28];
  char stageId[20];
  uint8_t passNum;
  uint16_t noteCount;
  float lengthKm;
  bool hasStGate;
  bool hasFnGate;
  bool sepGates;
  double stLat;
  double stLon;
  double fnLat;
  double fnLon;
};

class RecceEngine {
public:
  static constexpr uint8_t MAX_SAVED_RECCES = 32;

  static RecceEngine &instance() {
    static RecceEngine re;
    return re;
  }

  void begin() {
    if (!notesMutex_) {
      notesMutex_ = xSemaphoreCreateMutex();
    }
    if (!ghostMux_) {
      ghostMux_ = xSemaphoreCreateMutex();
    }
    if (!savedList_) {
      savedList_ =
          (RecceFileEntry *)ps_calloc(MAX_SAVED_RECCES, sizeof(RecceFileEntry));
      if (!savedList_) {
        savedList_ =
            (RecceFileEntry *)calloc(MAX_SAVED_RECCES, sizeof(RecceFileEntry));
      }
    }
    if (!ghostRefBins_) {
      ghostRefBins_ =
          (float *)ps_calloc(hud_pure::MAX_STAGE_GHOST_BINS, sizeof(float));
      if (!ghostRefBins_) {
        ghostRefBins_ =
            (float *)calloc(hud_pure::MAX_STAGE_GHOST_BINS, sizeof(float));
      }
    }
    if (!ghostCurBins_) {
      ghostCurBins_ =
          (float *)ps_calloc(hud_pure::MAX_STAGE_GHOST_BINS, sizeof(float));
      if (!ghostCurBins_) {
        ghostCurBins_ =
            (float *)calloc(hud_pure::MAX_STAGE_GHOST_BINS, sizeof(float));
      }
    }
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

  void clearSession(bool acquireDataLock = false) {
    if (lockNotes()) {
      crumbCount_.store(0, std::memory_order_relaxed);
      noteCount_.store(0, std::memory_order_relaxed);
      unlockNotes();
    }
    inCorner_ = false;
    assistReady_ = false;
    cornerSampleCount_ = 0;
    originSet_ = false;
    lastCrumbDist_ = -5.0f;
    unsavedDirty_.store(false, std::memory_order_relaxed);
    disarmNoteDel();
    auto resetStateFields = [&]() {
      S.recce.noteCount = 0;
      S.recce.trackPtCount = 0;
      S.recce.selectedNoteIdx = 0;
      S.recce.editingNoteIdx = -1;
      S.recce.appendLastMode = false;
      S.recce.draftMods[0] = '\0';
      S.recce.selectedModsMask = 0;
      S.activeRecceFile[0] = '\0';
      S.activeRecceName[0] = '\0';
      S.activeRecceReversed = false;
      S.recce.notesRevision++;
    };
    if (acquireDataLock) {
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        resetStateFields();
        xSemaphoreGive(xDataMutex);
      }
    } else {
      resetStateFields();
    }
    ghostClearRef(acquireDataLock);
  }

  void enterRecce() {
    if (hudResolveStage(S).type != TYPE_RALLY)
      return;
    if (S.runState == STATE_RUNNING ||
        S.runState == STATE_STAGING_COUNTDOWN) {
      stopActiveStageRunLocked(nullptr, false);
    }
    clearArmed_.store(false, std::memory_order_relaxed);
    stageDelArmed_.store(false, std::memory_order_relaxed);
    disarmNoteDel();
    S.recce.active = true;
    S.recce.activeTab = RECCE_TAB_LIVE;
    S.recce.editingNoteIdx = -1;
    S.recce.appendLastMode = false;
    S.recce.toolFocusIdx = 0;
    S.recce.recState = 1; // REC
    S.menuOpen = false;
    S.recce.verifyMode = false;
    requestRefreshSavedList();
    if (crumbCount_.load(std::memory_order_acquire) == 0 &&
        noteCount_.load(std::memory_order_acquire) == 0) {
      clearSession();
    }
    if (lockNotes()) {
      crumbCount_.store(0, std::memory_order_relaxed);
      unlockNotes();
    }
    S.recce.trackPtCount = 0;
    originSet_ = false;
    cornerSampleCount_ = 0;
    lastCrumbDist_ = -5.0f;
    inCorner_ = false;
    assistReady_ = false;
    S.elapsedSec = 0.0f;
    S.distMeters = 0.0f;
    S.recce.passNum = max((uint8_t)1, S.recce.passNum);
    hudStartTelemetryLog();
    showHudToast(S.uiLang == LANG_ES ? "RECCE ACTIVO · CURVATURA"
                                     : "RECCE ACTIVE · MENGER CURV",
                 COLOR_EMERALD, 1300);
  }

  void exitRecce() {
    if (inCorner_)
      finalizeCorner(S.distMeters);
    S.recce.active = false;
    S.recce.recState = 0;
    S.recce.editingNoteIdx = -1;
    S.recce.appendLastMode = false;
    clearArmed_.store(false, std::memory_order_relaxed);
    stageDelArmed_.store(false, std::memory_order_relaxed);
    disarmNoteDel();
    hudStopTelemetryLog();
    showHudToast(S.uiLang == LANG_ES ? "RECCE GUARDADO EN PSRAM"
                                     : "RECCE SAVED IN PSRAM",
                 COLOR_CYAN, 1100);
  }

  void saveAndDrive() {
    if (inCorner_)
      finalizeCorner(S.distMeters);
    if (noteCount_.load(std::memory_order_acquire) > 0 &&
        unsavedDirty_.load(std::memory_order_acquire)) {
      requestExport();
    }
    exitRecce();
    S.recce.verifyMode = false;
    resetSpokenFlags();
    S.activeView = 0;
    showHudToast(S.uiLang == LANG_ES ? "NOTAS GUARDADAS · LISTO"
                                     : "NOTES SAVED · READY TO DRIVE",
                 COLOR_EMERALD, 1300);
  }

  void startNewPass() {
    if (inCorner_)
      finalizeCorner(S.distMeters);
    clearArmed_.store(false, std::memory_order_relaxed);
    if (lockNotes()) {
      crumbCount_.store(0, std::memory_order_relaxed);
      unlockNotes();
    }
    S.recce.trackPtCount = 0;
    originSet_ = false;
    inCorner_ = false;
    cornerSampleCount_ = 0;
    assistReady_ = false;
    if (S.recce.passNum < 99)
      S.recce.passNum++;
    S.distMeters = 0.0f;
    S.elapsedSec = 0.0f;
    lastCrumbDist_ = -5.0f;
    S.recce.editingNoteIdx = -1;
    resetSpokenFlags();
    S.recce.notesRevision++;
    char msg[40];
    snprintf(msg, sizeof(msg), "%s P%u", hudTr(STR_RECCE_NEW_PASS, S.uiLang),
             (unsigned)S.recce.passNum);
    showHudToast(msg, COLOR_CYAN, 1100);
    AudioEngine::instance().enqueueTone(1320, 40, 0.30f, 2, 40, false);
  }

  void toggleVerifyMode() {
    S.recce.verifyMode = !S.recce.verifyMode;
    if (S.recce.verifyMode) {
      resetSpokenFlags();
      S.distMeters = 0.0f;
      S.elapsedSec = 0.0f;
    }
    showHudToast(S.recce.verifyMode
                     ? (S.uiLang == LANG_ES ? "VOZ VERIFICACIÓN ON"
                                            : "VERIFY VOICE PLAYBACK ON")
                     : (S.uiLang == LANG_ES ? "MODO CAPTURA RECCE"
                                            : "RECCE CAPTURE MODE"),
                 COLOR_CYAN, 1100);
  }

  void cycleAutoMode() {
    S.recce.autoMode = (uint8_t)((S.recce.autoMode + 1) % 3);
    const char *mLbl =
        (S.recce.autoMode == 2)
            ? (S.uiLang == LANG_ES ? "RECCE AUTO: CURVATURA"
                                   : "RECCE AUTO: MENGER")
            : ((S.recce.autoMode == 1)
                   ? (S.uiLang == LANG_ES ? "RECCE AUTO: ASISTIDO"
                                          : "RECCE AUTO: ASSIST")
                   : "RECCE AUTO: MANUAL");
    showHudToast(mLbl, COLOR_CYAN, 950);
  }

  void requestExport() {
    pendingExport_.store(true, std::memory_order_release);
  }

  void triggerClearStep() {
    uint16_t nc = noteCount_.load(std::memory_order_acquire);
    if (nc == 0 || clearArmed_.load(std::memory_order_acquire)) {
      clearArmed_.store(false, std::memory_order_relaxed);
      clearSession();
      showHudToast(S.uiLang == LANG_ES ? "SESIÓN RECCE BORRADA"
                                       : "RECCE SESSION CLEARED",
                   COLOR_AMBER, 950);
    } else {
      clearArmed_.store(true, std::memory_order_relaxed);
      showHudToast(S.uiLang == LANG_ES ? "TOCA CONFIRMAR PARA BORRAR"
                                       : "TAP CONFIRM TO CLEAR ALL",
                   COLOR_RED, 1400);
    }
  }

  void executeToolAction(uint8_t toolIdx) {
    S.recce.toolFocusIdx = toolIdx % 8;
    stageDelArmed_.store(false, std::memory_order_relaxed);
    if ((toolIdx % 8) != 7) {
      clearArmed_.store(false, std::memory_order_relaxed);
    }
    switch (toolIdx % 8) {
    case 0:
      startNewPass();
      break;
    case 1:
      cycleAutoMode();
      break;
    case 2:
      requestExport();
      break;
    case 3:
      reverseStageNotes();
      break;
    case 4:
      hudToggleStageFlagFromRecce(false);
      break;
    case 5:
      hudToggleStageFlagFromRecce(true);
      break;
    case 6:
      hudCycleCodriverTimingLocked();
      break;
    case 7:
      triggerClearStep();
      break;
    default:
      break;
    }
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

  static bool isNoGradeDir(const char *dir) {
    if (!dir)
      return false;
    return (strcmp(dir, "FEAT") == 0 || strcmp(dir, "HP_L") == 0 ||
            strcmp(dir, "HP_R") == 0 || strcmp(dir, "HP L") == 0 ||
            strcmp(dir, "HP R") == 0);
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
    assistReady_ = false;
    AudioEngine::instance().enqueueTone(1650, 20, 0.25f, 1, 0, false);
  }

  void toggleAppendLastMode() {
    S.recce.appendLastMode = !S.recce.appendLastMode;
    AudioEngine::instance().enqueueTone(1580, 20, 0.22f, 1, 0, false);
    showHudToast(S.recce.appendLastMode
                     ? (S.uiLang == LANG_ES ? "CHIPS -> ÚLTIMA NOTA"
                                            : "CHIPS -> APPEND TO LAST NOTE")
                     : (S.uiLang == LANG_ES ? "CHIPS -> BORRADOR NUEVO"
                                            : "CHIPS -> NEW DRAFT NOTE"),
                 COLOR_CYAN, 950);
  }

  void appendModToLastNote(uint8_t chipIdx) {
    if (chipIdx >= 8)
      return;
    const char *tok = RECCE_MOD_GRID[S.recce.modPage & 0x03][chipIdx];
    if (!tok)
      return;
    bool updated = false;
    bool added = false;
    RecceNote copy = {};
    if (lockNotes()) {
      uint16_t nc = noteCount_.load(std::memory_order_relaxed);
      if (notes_ && nc > 0) {
        RecceNote &n = notes_[nc - 1];
        char nextBuf[sizeof(n.mods)] = "";
        char tmp[sizeof(n.mods)];
        strncpy(tmp, n.mods, sizeof(tmp) - 1);
        tmp[sizeof(tmp) - 1] = '\0';
        bool found = false;
        char *ctx = nullptr;
        char *p = strtok_r(tmp, "|", &ctx);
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
          added = true;
        }
        strncpy(n.mods, nextBuf, sizeof(n.mods) - 1);
        n.mods[sizeof(n.mods) - 1] = '\0';
        computeSeverity(n);
        copy = n;
        updated = true;
      }
      unlockNotes();
    }
    if (!updated) {
      toggleModChip(chipIdx);
      return;
    }
    unsavedDirty_.store(true, std::memory_order_relaxed);
    S.recce.notesRevision++;
    AudioEngine::instance().enqueueTone(added ? 1760 : 1240, 22, 0.25f, 1, 0,
                                        false);
    char msg[40];
    snprintf(msg, sizeof(msg), "%s %s", added ? "+LAST:" : "-LAST:", tok);
    showHudToast(msg, COLOR_AMBER, 850);
  }

  bool resnapSelectedNoteToGps() {
    uint32_t newDist = (uint32_t)lroundf(max(0.0f, S.distMeters));
    bool snapped = false;
    if (lockNotes()) {
      uint16_t nc = noteCount_.load(std::memory_order_relaxed);
      if (notes_ && nc > 0) {
        int16_t idx = (int16_t)std::min<uint16_t>(S.recce.selectedNoteIdx,
                                                  (uint16_t)(nc - 1));
        notes_[idx].distM = newDist;
        notes_[idx].spoken = false;
        if (S.gpsLat != 0.0 || S.gpsLon != 0.0) {
          notes_[idx].lat = S.gpsLat;
          notes_[idx].lon = S.gpsLon;
        }
        sortNotesByDistLocked(&idx, &S.recce.editingNoteIdx);
        S.recce.selectedNoteIdx = (uint8_t)constrain((int)idx, 0, 255);
        snapped = true;
      }
      unlockNotes();
    }
    if (!snapped)
      return false;
    unsavedDirty_.store(true, std::memory_order_relaxed);
    S.recce.notesRevision++;
    AudioEngine::instance().enqueueTone(1680, 26, 0.26f, 1, 0, false);
    char msg[36];
    snprintf(msg, sizeof(msg), "GPS SNAP -> %lum", (unsigned long)newDist);
    showHudToast(msg, COLOR_CYAN, 900);
    return true;
  }

  void selectStageDelta(int16_t delta) {
    stageDelArmed_.store(false, std::memory_order_relaxed);
    uint8_t sc = savedCount_.load(std::memory_order_acquire);
    if (sc == 0) {
      S.recce.selectedStageIdx = 0;
      return;
    }
    int next = ((int)S.recce.selectedStageIdx + (int)delta) % (int)sc;
    if (next < 0)
      next += (int)sc;
    S.recce.selectedStageIdx = (uint8_t)next;
    AudioEngine::instance().enqueueTone(1420, 16, 0.18f, 1, 0, false);
  }

  void triggerSelectedStageDeleteStep() {
    uint8_t sc = savedCount_.load(std::memory_order_acquire);
    if (sc == 0 || S.recce.selectedStageIdx >= sc) {
      stageDelArmed_.store(false, std::memory_order_relaxed);
      return;
    }
    if (stageDelArmed_.load(std::memory_order_acquire)) {
      stageDelArmed_.store(false, std::memory_order_relaxed);
      requestDeleteSavedRecce(S.recce.selectedStageIdx);
      if (S.recce.selectedStageIdx > 0 && S.recce.selectedStageIdx >= sc - 1U) {
        S.recce.selectedStageIdx--;
      }
      AudioEngine::instance().enqueueTone(620, 45, 0.28f, 1, 0, false);
    } else {
      stageDelArmed_.store(true, std::memory_order_relaxed);
      showHudToast(S.uiLang == LANG_ES ? "TOCA CONFIRMAR PARA BORRAR"
                                       : "TAP CONFIRM TO DELETE",
                   COLOR_RED, 1300);
      AudioEngine::instance().enqueueTone(920, 25, 0.24f, 1, 0, false);
    }
  }

  void commitManualNote() {
    if (!notes_)
      return;
    RecceNote spokenCopy = {};
    bool wasEdit = false;
    bool committed = false;

    const uint8_t stIdx = (S.stageIdx < STAGE_COUNT) ? S.stageIdx : 0;
    const double fallbackLat =
        (S.gpsLat != 0.0) ? S.gpsLat : STAGES[stIdx].lat0;
    const double fallbackLon =
        (S.gpsLon != 0.0) ? S.gpsLon : STAGES[stIdx].lon0;

    if (lockNotes()) {
      uint16_t nc = noteCount_.load(std::memory_order_relaxed);
      if (S.recce.editingNoteIdx >= 0 && S.recce.editingNoteIdx < (int16_t)nc) {
        RecceNote &n = notes_[S.recce.editingNoteIdx];
        strncpy(n.dir, S.recce.draftDir, sizeof(n.dir) - 1);
        n.dir[sizeof(n.dir) - 1] = '\0';
        n.grade = isNoGradeDir(n.dir) ? 0 : S.recce.draftGrade;
        strncpy(n.mods, S.recce.draftMods, sizeof(n.mods) - 1);
        n.mods[sizeof(n.mods) - 1] = '\0';
        computeSeverity(n);
        n.isAuto = false;
        n.spoken = false;
        spokenCopy = n;
        S.recce.selectedNoteIdx =
            (uint8_t)min((int)S.recce.editingNoteIdx, 255);
        wasEdit = true;
        committed = true;
      } else if (nc < noteCap_) {
        RecceNote &n = notes_[nc];
        n.distM = assistReady_
                      ? (uint32_t)roundf(max(0.0f, cornerStartM_ - 10.0f))
                      : (uint32_t)roundf(max(0.0f, S.distMeters));
        strncpy(n.dir, S.recce.draftDir, sizeof(n.dir) - 1);
        n.dir[sizeof(n.dir) - 1] = '\0';
        n.grade = isNoGradeDir(n.dir) ? 0 : S.recce.draftGrade;
        strncpy(n.mods, S.recce.draftMods, sizeof(n.mods) - 1);
        n.mods[sizeof(n.mods) - 1] = '\0';
        computeSeverity(n);
        n.lat = (assistReady_ && cornerStartLat_ != 0.0) ? cornerStartLat_
                                                         : fallbackLat;
        n.lon = (assistReady_ && cornerStartLon_ != 0.0) ? cornerStartLon_
                                                         : fallbackLon;
        n.isAuto = false;
        n.spoken = false;
        spokenCopy = n;
        int16_t insertedIdx = (int16_t)nc;
        nc++;
        noteCount_.store(nc, std::memory_order_relaxed);
        sortNotesByDistLocked(&insertedIdx);
        S.recce.noteCount = nc;
        S.recce.selectedNoteIdx = (uint8_t)constrain((int)insertedIdx, 0, 255);
        committed = true;
      }
      unlockNotes();
    }

    if (!committed)
      return;

    unsavedDirty_.store(true, std::memory_order_relaxed);
    assistReady_ = false;
    S.recce.editingNoteIdx = -1;
    S.recce.draftMods[0] = '\0';
    S.recce.notesRevision++;
    AudioEngine::instance().enqueuePacenote(
        0, spokenCopy.dir, spokenCopy.grade, spokenCopy.mods, false,
        strcmp(spokenCopy.sev, "RED") == 0, true);
    if (wasEdit) {
      showHudToast(hudTr(STR_RECCE_NOTE_UPDATED, S.uiLang), COLOR_CYAN, 950);
    } else {
      showHudToast(S.uiLang == LANG_ES ? "¡NOTA MARCADA!" : "PACENOTE MARKED!",
                   COLOR_EMERALD, 900);
    }
  }

  void undoLastNote() {
    bool removed = false;
    if (lockNotes()) {
      uint16_t nc = noteCount_.load(std::memory_order_relaxed);
      if (nc > 0) {
        nc--;
        noteCount_.store(nc, std::memory_order_relaxed);
        S.recce.noteCount = nc;
        if (nc == 0) {
          S.recce.selectedNoteIdx = 0;
          S.recce.editingNoteIdx = -1;
        } else {
          if (S.recce.selectedNoteIdx >= nc)
            S.recce.selectedNoteIdx = (uint8_t)(nc - 1);
          if (S.recce.editingNoteIdx >= (int16_t)nc)
            S.recce.editingNoteIdx = -1;
        }
        removed = true;
      }
      unlockNotes();
    }
    if (removed) {
      unsavedDirty_.store(true, std::memory_order_relaxed);
      S.recce.notesRevision++;
      showHudToast(S.uiLang == LANG_ES ? "DESHACER NOTA" : "UNDO LAST NOTE",
                   COLOR_AMBER, 800);
    }
  }

  bool deleteSelectedNote() {
    disarmNoteDel();
    bool deleted = false;
    if (lockNotes()) {
      uint16_t nc = noteCount_.load(std::memory_order_relaxed);
      if (notes_ && nc > 0) {
        uint16_t idx =
            std::min<uint16_t>(S.recce.selectedNoteIdx, (uint16_t)(nc - 1));
        if (idx + 1 < nc) {
          memmove(&notes_[idx], &notes_[idx + 1],
                  (nc - 1 - idx) * sizeof(RecceNote));
        }
        nc--;
        noteCount_.store(nc, std::memory_order_relaxed);
        S.recce.noteCount = nc;
        if (nc == 0) {
          S.recce.selectedNoteIdx = 0;
          S.recce.editingNoteIdx = -1;
        } else {
          if (S.recce.selectedNoteIdx >= nc)
            S.recce.selectedNoteIdx = (uint8_t)(nc - 1);
          if (S.recce.editingNoteIdx == (int16_t)idx)
            S.recce.editingNoteIdx = -1;
          else if (S.recce.editingNoteIdx > (int16_t)idx)
            S.recce.editingNoteIdx--;
        }
        deleted = true;
      }
      unlockNotes();
    }
    if (!deleted)
      return false;
    unsavedDirty_.store(true, std::memory_order_relaxed);
    S.recce.notesRevision++;
    AudioEngine::instance().enqueueTone(620, 45, 0.30f, 1, 0, false);
    showHudToast(hudTr(STR_RECCE_NOTE_DELETED, S.uiLang), COLOR_AMBER, 950);
    return true;
  }

  bool triggerSelectedNoteDeleteStep() {
    const uint16_t nc = noteCount_.load(std::memory_order_acquire);
    if (nc == 0) {
      disarmNoteDel();
      return false;
    }
    const int16_t selIdx =
        (int16_t)std::min<uint16_t>(S.recce.selectedNoteIdx, (uint16_t)(nc - 1));
    const uint32_t nowMs = millis();
    if (isNoteDelArmed(nowMs) &&
        noteDelConfirmIdx_.load(std::memory_order_acquire) == selIdx) {
      disarmNoteDel();
      return deleteSelectedNote();
    }
    noteDelConfirmIdx_.store(selIdx, std::memory_order_relaxed);
    noteDelConfirmUntilMs_.store(nowMs + 3800UL, std::memory_order_release);
    AudioEngine::instance().enqueueTone(920, 36, 0.30f, 2, 24, false);
    showHudToast(S.uiLang == LANG_ES ? "TOCA OTRA VEZ PARA BORRAR NOTA"
                                     : "TAP AGAIN TO DELETE NOTE",
                 COLOR_RED, 2000);
    return false;
  }

  bool nudgeSelectedNote(int32_t deltaM) {
    uint32_t updatedDist = 0;
    bool nudged = false;
    if (lockNotes()) {
      uint16_t nc = noteCount_.load(std::memory_order_relaxed);
      if (notes_ && nc > 0) {
        int16_t idx = (int16_t)std::min<uint16_t>(S.recce.selectedNoteIdx,
                                                  (uint16_t)(nc - 1));
        int32_t nextDist = (int32_t)notes_[idx].distM + deltaM;
        if (nextDist < 0)
          nextDist = 0;
        notes_[idx].distM = (uint32_t)nextDist;
        notes_[idx].spoken = false;
        updatedDist = (uint32_t)nextDist;
        double interpLat = 0.0, interpLon = 0.0;
        if (interpolateCoordForDistLocked((float)nextDist, interpLat,
                                          interpLon)) {
          notes_[idx].lat = interpLat;
          notes_[idx].lon = interpLon;
        }
        sortNotesByDistLocked(&idx, &S.recce.editingNoteIdx);
        S.recce.selectedNoteIdx = (uint8_t)constrain((int)idx, 0, 255);
        nudged = true;
      }
      unlockNotes();
    }
    if (!nudged)
      return false;
    unsavedDirty_.store(true, std::memory_order_relaxed);
    S.recce.notesRevision++;
    AudioEngine::instance().enqueueTone(deltaM > 0 ? 1520 : 1180, 25, 0.25f, 1,
                                        0, false);
    char msg[36];
    snprintf(msg, sizeof(msg), "%+ldm -> %lum", (long)deltaM,
             (unsigned long)updatedDist);
    showHudToast(msg, COLOR_CYAN, 750);
    return true;
  }

  bool beginEditSelectedNote() {
    RecceNote copy = {};
    int16_t idx = -1;
    if (lockNotes()) {
      uint16_t nc = noteCount_.load(std::memory_order_relaxed);
      if (notes_ && nc > 0) {
        idx = (int16_t)std::min<uint16_t>(S.recce.selectedNoteIdx,
                                          (uint16_t)(nc - 1));
        copy = notes_[idx];
      }
      unlockNotes();
    }
    if (idx < 0)
      return false;
    strncpy(S.recce.draftDir, copy.dir, sizeof(S.recce.draftDir) - 1);
    S.recce.draftDir[sizeof(S.recce.draftDir) - 1] = '\0';
    S.recce.draftGrade =
        isNoGradeDir(copy.dir) ? 0 : max((uint8_t)1, copy.grade);
    strncpy(S.recce.draftMods, copy.mods, sizeof(S.recce.draftMods) - 1);
    S.recce.draftMods[sizeof(S.recce.draftMods) - 1] = '\0';
    S.recce.editingNoteIdx = idx;
    S.recce.activeTab = RECCE_TAB_LIVE;
    assistReady_ = false;
    AudioEngine::instance().enqueueTone(1440, 30, 0.25f, 1, 0, false);
    return true;
  }

  void cancelEditNote() {
    S.recce.editingNoteIdx = -1;
    S.recce.draftMods[0] = '\0';
    assistReady_ = false;
  }

  bool playSelectedNote() {
    RecceNote copy = {};
    bool ok = false;
    if (lockNotes()) {
      uint16_t nc = noteCount_.load(std::memory_order_relaxed);
      if (notes_ && nc > 0) {
        uint16_t idx =
            std::min<uint16_t>(S.recce.selectedNoteIdx, (uint16_t)(nc - 1));
        copy = notes_[idx];
        ok = true;
      }
      unlockNotes();
    }
    if (!ok)
      return false;
    AudioEngine::instance().enqueuePacenote(0, copy.dir, copy.grade, copy.mods,
                                            false, strcmp(copy.sev, "RED") == 0,
                                            false);
    return true;
  }

  void selectNoteDelta(int16_t delta) {
    disarmNoteDel();
    uint16_t nc = noteCount_.load(std::memory_order_acquire);
    if (nc == 0) {
      S.recce.selectedNoteIdx = 0;
      return;
    }
    int next = ((int)S.recce.selectedNoteIdx + (int)delta) % (int)nc;
    if (next < 0)
      next += (int)nc;
    S.recce.selectedNoteIdx = (uint8_t)next;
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
      RecceNote triggerNote = {};
      int trigPrevGap = 0;
      int trigGapNext = 100;
      bool trigNearFin = false;
      bool fireTrig = false;

      if (lockNotes(15)) {
        uint16_t nc = noteCount_.load(std::memory_order_relaxed);
        if (speedKph >= 3.0f && nc > 0) {
          uint16_t activeIdx = nc - 1U;
          for (uint16_t i = 0; i < nc; i++) {
            if ((float)notes_[i].distM + 15.0f >= distM) {
              activeIdx = i;
              break;
            }
          }
          S.recce.selectedNoteIdx = (uint8_t)min<uint16_t>(activeIdx, 255U);
        }
        for (uint16_t i = 0; i < nc; i++) {
          RecceNote &n = notes_[i];
          if (!n.spoken && distM >= (float)n.distM - leadM &&
              (float)n.distM - distM >= -12.0f) {
            n.spoken = true;
            trigPrevGap =
                (i > 0) ? max(0, (int)n.distM - (int)notes_[i - 1].distM - 35)
                        : (int)n.distM;
            if (trigPrevGap < (int)RALLY_LAYOUT_INTO_GAP_M)
              trigPrevGap = 0;
            trigGapNext =
                (i + 1 < nc)
                    ? max(0, (int)notes_[i + 1].distM - (int)n.distM - 35)
                    : 100;
            trigNearFin =
                ((float)n.distM >= stageLenM - 350.0f) || (i + 1 == nc);
            triggerNote = n;
            fireTrig = true;
            break;
          }
        }
        unlockNotes();
      }

      if (fireTrig) {
        AudioEngine::instance().enqueuePacenote(
            trigPrevGap, triggerNote.dir, triggerNote.grade, triggerNote.mods,
            trigGapNext <= (int)RALLY_LAYOUT_INTO_GAP_M,
            strcmp(triggerNote.sev, "RED") == 0, trigNearFin);
      }
      return;
    }

    if (S.recce.recState != 1)
      return;

    if (assistReady_ && (S.distMeters - cornerStartM_ > 80.0f ||
                         S.distMeters < cornerStartM_ - 5.0f)) {
      assistReady_ = false;
    }

    // Defer ENU origin and track recording until valid GNSS fix (or Demo Sim)
    // with non-zero coordinates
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

    if (crumbs_ && crumbCap_ > 0 && lockNotes(15)) {
      uint16_t cc = crumbCount_.load(std::memory_order_relaxed);
      if (cc == 0 || fabsf(distM - crumbs_[cc - 1].distM) >= 2.0f) {
        if (cc >= crumbCap_ && crumbCap_ >= 64) {
          const uint16_t keepTail = 32;
          uint16_t oldCount = cc - keepTail;
          uint16_t decOld = oldCount / 2;
          for (uint16_t i = 0; i < decOld; i++) {
            crumbs_[i] = crumbs_[i * 2];
          }
          memmove(&crumbs_[decOld], &crumbs_[oldCount],
                  keepTail * sizeof(RecceGpsPt));
          cc = decOld + keepTail;
        } else if (cc >= crumbCap_ && crumbCap_ >= 4) {
          uint16_t keep = crumbCap_ / 2;
          for (uint16_t i = 0; i < keep; i++) {
            crumbs_[i] = crumbs_[i * 2];
          }
          cc = keep;
        }
        if (cc < crumbCap_) {
          crumbs_[cc++] = {
              lat,  lon,   xM,  yM, distM, S.elapsedSec, speedKph / 3.6f,
              latG, longG, gear};
          crumbCount_.store(cc, std::memory_order_relaxed);
          S.recce.trackPtCount = cc;
        }
      }
      unlockNotes();
    }

    if (S.recce.autoMode == 0 || (distM - lastCrumbDist_) < 1.5f)
      return;
    lastCrumbDist_ = distM;

    // Menger Curvature on ~12m chord triplets (P1 @ -24m, P2 @ -12m, P3 @ 0m)
    float signedK = 0.0f;
    if (findMengerCurvature(signedK)) {
      const float kScale =
          hud_granular::recceCornerCurvatureScale(g_granularCfg.recceCornerSens);
      float radiusM =
          (fabsf(signedK) > 1e-5f) ? (1.0f / fabsf(signedK)) : 9999.0f;
      bool cornerActive = (radiusM < (280.0f / kScale));
      int8_t dirSign =
          (signedK >= 0.0f)
              ? 1
              : -1; // + = Left turn (CCW in ENU), - = Right turn (CW)
      const uint8_t stIdx = (S.stageIdx < STAGE_COUNT) ? S.stageIdx : 0;
      double cLat = (lat != 0.0) ? lat : STAGES[stIdx].lat0;
      double cLon = (lon != 0.0) ? lon : STAGES[stIdx].lon0;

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

        bool signFlip =
            (dirSign != cornerSign_ && radiusM < (200.0f / kScale));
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

  // Export all 4 Recce Formats to Internal LittleFS (/recce/*) using PSRAM
  // snapshot
  bool exportAllFormatsToSd(const std::atomic<bool> *abortFlag = nullptr) {
    auto shouldAbort = [&]() -> bool {
      return abortFlag && abortFlag->load(std::memory_order_acquire);
    };
    if (shouldAbort())
      return false;
    if (!S.littleFsOk || !xSdMutex) {
      showHudToast(hudTr(STR_TOAST_FLASH_ERR, S.uiLang), COLOR_RED, 1300);
      return false;
    }

    RecceNote *snapNotes =
        (RecceNote *)ps_malloc(MAX_NOTES * sizeof(RecceNote));
    if (!snapNotes) {
      snapNotes = (RecceNote *)malloc(MAX_NOTES * sizeof(RecceNote));
    }
    if (!snapNotes) {
      showHudToast(hudTr(STR_TOAST_FLASH_ERR, S.uiLang), COLOR_RED, 1300);
      return false;
    }

    uint16_t count = 0;
    uint8_t stIdx = 0;
    uint8_t passNum = 1;
    float stageLenM = 2000.0f;
    char stageNameSnap[48] = "";
    char stageIdSnap[20] = "";
    UiLang toastLang = LANG_EN;
    bool gateSepSnap = true;
    bool stGateOk = false, fnGateOk = false;
    double stLatSnap = 0.0, stLonSnap = 0.0, fnLatSnap = 0.0, fnLonSnap = 0.0;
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
        free(snapNotes);
        if (S.powerPhase != PHASE_SLEEP) {
          pendingExport_.store(true, std::memory_order_release);
          showHudToast(S.uiLang == LANG_ES ? "OCUPADO · REINTENTANDO"
                                           : "EXPORT BUSY - RETRY",
                       COLOR_AMBER, 1000);
        }
        return false;
      }
    }
    if (lockNotes()) {
      uint16_t nc = noteCount_.load(std::memory_order_relaxed);
      if (notes_ && nc > 0) {
        count = std::min<uint16_t>(nc, (uint16_t)MAX_NOTES);
        memcpy(snapNotes, notes_, count * sizeof(RecceNote));
      }
      unlockNotes();
    }
    stIdx = (S.stageIdx < STAGE_COUNT) ? S.stageIdx : 0;
    passNum = max((uint8_t)1, S.recce.passNum);
    const StageDef resolvedSt = hudResolveStage(S, stIdx);
    stageLenM = resolvedSt.lengthKm * 1000.0f;
    const char *nameSrc =
        (stIdx == 0 && S.activeTrackName[0] &&
         strcmp(S.activeTrackName, "FREE TRACK") != 0)
            ? S.activeTrackName
            : ((resolvedSt.type == TYPE_TRACK && S.activeTrackName[0])
                   ? S.activeTrackName
                   : resolvedSt.name);
    snprintf(stageNameSnap, sizeof(stageNameSnap), "%s", nameSrc);
    if (S.activeTrackId[0] && strcmp(S.activeTrackId, "FREE") != 0) {
      strlcpy(stageIdSnap, S.activeTrackId, sizeof(stageIdSnap));
    }
    gateSepSnap =
        (stIdx == 0) ? S.freeGateSeparated : (resolvedSt.type != TYPE_TRACK);
    stGateOk = S.customGateValid[stIdx];
    stLatSnap = S.customLat[stIdx];
    stLonSnap = S.customLon[stIdx];
    fnGateOk = S.customFinValid[stIdx];
    fnLatSnap = S.customFinLat[stIdx];
    fnLonSnap = S.customFinLon[stIdx];
    toastLang = S.uiLang;
    if (takenData)
      xSemaphoreGive(xDataMutex);

    if (count == 0) {
      free(snapNotes);
      showHudToast(toastLang == LANG_ES ? "¡SIN NOTAS RECCE!"
                                        : "NO RECCE NOTES!",
                   COLOR_RED, 1300);
      return false;
    }
    if (shouldAbort()) {
      free(snapNotes);
      return false;
    }
    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(500)) != pdTRUE) {
      free(snapNotes);
      return false;
    }

    if (!LittleFS.exists("/recce"))
      LittleFS.mkdir("/recce");

    char stageSlug[16];
    hud_pure::sanitizeFileSlug(stageNameSnap, stageSlug, sizeof(stageSlug), 12);
    if (!stageSlug[0])
      snprintf(stageSlug, sizeof(stageSlug), "STAGE");

    // Auto-increment passNum by scanning /recce/ so exports after reboot never
    // overwrite prior passes
    {
      char prefix[32];
      snprintf(prefix, sizeof(prefix), "T4S3_%s_P", stageSlug);
      const size_t prefixLen = strlen(prefix);
      uint16_t maxFoundPass = 0;
      File dir = LittleFS.open("/recce");
      if (dir && dir.isDirectory()) {
        uint16_t scanIdx = 0;
        File entry = dir.openNextFile();
        while (entry) {
          if ((++scanIdx & 7U) == 0U) {
            recceFeedWdt();
            vTaskDelay(1);
          }
          const char *en = entry.name();
          if (en) {
            const char *slash = strrchr(en, '/');
            const char *fn = slash ? (slash + 1) : en;
            if (strncasecmp(fn, prefix, prefixLen) == 0) {
              const char *pNum = fn + prefixLen;
              if (isdigit((unsigned char)*pNum)) {
                char *endPtr = nullptr;
                unsigned long v = strtoul(pNum, &endPtr, 10);
                if (endPtr > pNum && *endPtr == '_' && v > maxFoundPass &&
                    v <= 255UL) {
                  maxFoundPass = (uint16_t)v;
                }
              }
            }
          }
          entry.close();
          entry = dir.openNextFile();
        }
        dir.close();
      } else if (dir) {
        dir.close();
      }
      if (maxFoundPass >= passNum) {
        passNum = (maxFoundPass < 255U) ? (uint8_t)(maxFoundPass + 1U) : 255U;
      }
    }

    char base[44];
    snprintf(base, sizeof(base), "/recce/T4S3_%s_P%u", stageSlug,
             (unsigned)passNum);
    uint8_t filesOk = 0;

    // 1. Standard Full CSV (chunk-buffered writes to avoid 1-byte Flash writes)
    auto writeCString = [](File &out, const char *s) {
      char buf[128];
      size_t n = 0;
      auto flushBuf = [&]() {
        if (n > 0) {
          out.write((const uint8_t *)buf, n);
          n = 0;
        }
      };
      auto pushCh = [&](char ch) {
        if (n >= sizeof(buf))
          flushBuf();
        buf[n++] = ch;
      };
      pushCh('"');
      if (s) {
        for (; *s; ++s) {
          if (*s == '"' || *s == '\\') {
            pushCh('\\');
            pushCh(*s);
          } else if (*s == '\r' || *s == '\n') {
            pushCh(' ');
          } else {
            pushCh(*s);
          }
        }
      }
      pushCh('"');
      flushBuf();
    };

    bool abortedMidExport = false;
    auto abortIfSleep = [&]() -> bool {
      if (shouldAbort()) {
        abortedMidExport = true;
        return true;
      }
      return false;
    };

    if (!abortIfSleep()) {
      char path[64];
      snprintf(path, sizeof(path), "%s_PN.csv", base);
      if (hudLittleFsWriteAtomicLocked(
              path,
              [&](File &f) -> bool {
                f.println("idx,distance_m,gap_to_next_m,direction,grade,"
                          "modifiers,severity,lat,lon,auto");
                for (uint16_t i = 0; i < count; i++) {
                  if ((i & 15U) == 15U) {
                    recceFeedWdt();
                    vTaskDelay(1);
                    if (abortIfSleep())
                      return false;
                  }
                  const RecceNote &n = snapNotes[i];
                  uint32_t nextD = (i + 1 < count)
                                       ? snapNotes[i + 1].distM
                                       : (uint32_t)max(0.0f, stageLenM);
                  int32_t gap =
                      max((int32_t)0, (int32_t)nextD - (int32_t)n.distM);
                  f.printf("%u,%lu,%ld,", i + 1, (unsigned long)n.distM,
                           (long)gap);
                  writeCsvField(f, n.dir);
                  f.printf(",%u,", n.grade);
                  writeCsvField(f, n.mods);
                  f.printf(",%s,%.6f,%.6f,%u\n", n.sev, n.lat, n.lon,
                           n.isAuto ? 1 : 0);
                  if (f.getWriteError())
                    return false;
                }
                return !f.getWriteError();
              },
              16U)) {
        filesOk++;
      }
    }

    // 2. Co-Driver Text Pace Sheet
    if (!abortedMidExport && !abortIfSleep()) {
      char path[64];
      snprintf(path, sizeof(path), "%s_PN.txt", base);
      if (hudLittleFsWriteAtomicLocked(
              path,
              [&](File &f) -> bool {
                f.printf("T4S3 PACENOTES - %s - PASS %u (%u NOTES)\n",
                         stageNameSnap, passNum, count);
                f.println("---------------------------------------------------"
                          "---------");
                for (uint16_t i = 0; i < count; i++) {
                  if ((i & 15U) == 15U) {
                    recceFeedWdt();
                    vTaskDelay(1);
                    if (abortIfSleep())
                      return false;
                  }
                  const RecceNote &n = snapNotes[i];
                  if (n.grade > 0 && !isNoGradeDir(n.dir)) {
                    f.printf("%02u  %5lum  %-7s G%u  [%s]\n", i + 1,
                             (unsigned long)n.distM, n.dir, n.grade, n.mods);
                  } else {
                    f.printf("%02u  %5lum  %-7s     [%s]\n", i + 1,
                             (unsigned long)n.distM, n.dir, n.mods);
                  }
                  if (f.getWriteError())
                    return false;
                }
                return !f.getWriteError();
              },
              16U)) {
        filesOk++;
      }
    }

    // 3. Jemba-Compatible CSV
    if (!abortedMidExport && !abortIfSleep()) {
      char path[64];
      snprintf(path, sizeof(path), "%s_JM.csv", base);
      if (hudLittleFsWriteAtomicLocked(
              path,
              [&](File &f) -> bool {
                f.println("DIST_M,CALL,GRADE,MODIFIERS,NOTES");
                for (uint16_t i = 0; i < count; i++) {
                  if ((i & 15U) == 15U) {
                    recceFeedWdt();
                    vTaskDelay(1);
                    if (abortIfSleep())
                      return false;
                  }
                  const RecceNote &n = snapNotes[i];
                  f.printf("%lu,", (unsigned long)n.distM);
                  writeCsvField(f, n.dir);
                  f.printf(",%u,",
                           (unsigned)(isNoGradeDir(n.dir) ? 0 : n.grade));
                  writeCsvField(f, n.mods);
                  f.print(',');
                  char notesComb[96];
                  if (n.grade > 0 && !isNoGradeDir(n.dir)) {
                    snprintf(notesComb, sizeof(notesComb), "%s G%u %s", n.dir,
                             n.grade, n.mods);
                  } else {
                    snprintf(notesComb, sizeof(notesComb), "%s %s", n.dir,
                             n.mods);
                  }
                  writeCsvField(f, notesComb);
                  f.print('\n');
                  if (f.getWriteError())
                    return false;
                }
                return !f.getWriteError();
              },
              16U)) {
        filesOk++;
      }
    }

    // 4. ESP32-S3 C++ Header Table
    if (!abortedMidExport && !abortIfSleep()) {
      char path[64];
      snprintf(path, sizeof(path), "%s_C.h", base);
      if (hudLittleFsWriteAtomicLocked(
              path,
              [&](File &f) -> bool {
                f.println("#pragma once\n#include <stdint.h>\n");
                f.println(
                    "struct ExportedPacenoteEntry { uint32_t dist_m; char "
                    "dir[8]; uint8_t grade; const char* mods; double lat; "
                    "double lon; };\n");
                f.println(
                    "static const ExportedPacenoteEntry STAGE_PACENOTES[] = {");
                for (uint16_t i = 0; i < count; i++) {
                  if ((i & 15U) == 15U) {
                    recceFeedWdt();
                    vTaskDelay(1);
                    if (abortIfSleep())
                      return false;
                  }
                  const RecceNote &n = snapNotes[i];
                  f.printf("  { %lu, ", (unsigned long)n.distM);
                  writeCString(f, n.dir);
                  f.printf(", %u, ", n.grade);
                  writeCString(f, n.mods);
                  f.printf(", %.6f, %.6f }%s\n", n.lat, n.lon,
                           (i + 1 < count) ? "," : "");
                  if (f.getWriteError())
                    return false;
                }
                f.println("};\n");
                f.printf("static const size_t STAGE_PACENOTES_COUNT = %u;\n",
                         count);
                return !f.getWriteError();
              },
              16U)) {
        filesOk++;
      }
    }

    // 5. Companion Metadata INI (Stage Name, Pass, Driven Length, Start/Finish
    // GPS Gates)
    if (!abortedMidExport && !abortIfSleep()) {
      float exportLenM = stageLenM;
      if (count > 0 &&
          (float)snapNotes[count - 1].distM + 100.0f > exportLenM) {
        exportLenM = (float)snapNotes[count - 1].distM + 100.0f;
      }
      char mPath[64];
      snprintf(mPath, sizeof(mPath), "%s_META.ini", base);
      (void)hudLittleFsWriteAtomicLocked(
          mPath,
          [&](File &mf) -> bool {
            mf.printf("name=%s\nstage_id=%s\npass=%u\nlen_m=%.1f\nsep=%u\n"
                      "st_ok=%u\nst_lat=%.7f\nst_lon=%.7f\n"
                      "fn_ok=%u\nfn_lat=%.7f\nfn_lon=%.7f\n",
                      stageNameSnap, stageIdSnap, (unsigned)passNum,
                      (double)exportLenM, gateSepSnap ? 1U : 0U,
                      stGateOk ? 1U : 0U, stLatSnap, stLonSnap,
                      fnGateOk ? 1U : 0U, fnLatSnap, fnLonSnap);
            return !mf.getWriteError();
          },
          16U);
    }
    if (abortedMidExport) {
      xSemaphoreGive(xSdMutex);
      free(snapNotes);
      return false;
    }
    if (filesOk == 4) {
      unsavedDirty_.store(false, std::memory_order_relaxed);
    }
    scanSavedListLocked();

    xSemaphoreGive(xSdMutex);
    free(snapNotes);
    if (filesOk == 4) {
      uint8_t nextPass = (passNum < 255U) ? (uint8_t)(passNum + 1U) : 255U;
      char savedFn[48];
      snprintf(savedFn, sizeof(savedFn), "T4S3_%s_P%u_PN.csv", stageSlug,
               (unsigned)passNum);
      auto applySavedMeta = [&]() {
        S.recce.passNum = nextPass;
        snprintf(S.activeRecceFile, sizeof(S.activeRecceFile), "%s", savedFn);
        snprintf(S.activeRecceName, sizeof(S.activeRecceName), "%s",
                 stageNameSnap);
      };
      if (!xDataMutex) {
        applySavedMeta();
      } else if (xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        applySavedMeta();
        xSemaphoreGive(xDataMutex);
      }
      AudioEngine::instance().enqueueTone(1760, 80, 0.35f, 2, 50, false);
      showHudToast(toastLang == LANG_ES ? "4 FORMATOS EN MEMORIA"
                                        : "4 FORMATS SAVED (FLASH)",
                   COLOR_EMERALD, 1500);
      return true;
    }
    showHudToast(
        toastLang == LANG_ES
            ? (filesOk > 0 ? "ERROR PARCIAL FLASH" : "ERROR AL GUARDAR")
            : (filesOk > 0 ? "PARTIAL FLASH ERR" : "FLASH EXPORT FAILED!"),
        COLOR_RED, 1600);
    return false;
  }

  void drawVerifyTurnIcon(LGFX_Sprite &c, int cx, int cy, const char *dir,
                          uint16_t col) {
    if (!dir)
      dir = "L";
    if (strcmp(dir, "FEAT") == 0) {
      c.drawCircle(cx, cy, 24, col);
      c.drawCircle(cx, cy, 23, col);
      c.fillCircle(cx, cy, 7, col);
      c.fillTriangle(cx, cy - 30, cx - 8, cy - 16, cx + 8, cy - 16, col);
      return;
    }
    if (strcmp(dir, "CHICANE") == 0) {
      for (int o = -1; o <= 1; o++) {
        c.drawLine(cx - 16 + o, cy + 24, cx - 16 + o, cy + 6, col);
        c.drawLine(cx - 16 + o, cy + 6, cx + 16 + o, cy - 12, col);
        c.drawLine(cx + 16 + o, cy - 12, cx + 16 + o, cy - 24, col);
      }
      c.fillTriangle(cx + 16, cy - 32, cx + 6, cy - 18, cx + 26, cy - 18, col);
      return;
    }
    const bool isLeft = (strcmp(dir, "L") == 0 || strcmp(dir, "HP_L") == 0 ||
                         strcmp(dir, "HP L") == 0);
    const bool isHp = (strcmp(dir, "HP_L") == 0 || strcmp(dir, "HP_R") == 0 ||
                       strcmp(dir, "HP L") == 0 || strcmp(dir, "HP R") == 0);
    const int s = isLeft ? -1 : 1;
    if (isHp) {
      c.drawCircle(cx, cy - 6, 18, col);
      c.drawCircle(cx, cy - 6, 17, col);
      c.fillRect(cx - 22, cy - 2, 44, 24, COLOR_PANEL);
      for (int o = -1; o <= 1; o++) {
        c.drawLine(cx - s * 18 + o, cy + 28, cx - s * 18 + o, cy - 6, col);
        c.drawLine(cx + s * 18 + o, cy - 6, cx + s * 18 + o, cy + 16, col);
      }
      c.fillTriangle(cx + s * 18, cy + 28, cx + s * 18 - 10, cy + 12,
                     cx + s * 18 + 10, cy + 12, col);
    } else {
      for (int o = -1; o <= 1; o++) {
        c.drawLine(cx - s * 12 + o, cy + 26, cx - s * 12 + o, cy - 4, col);
        c.drawLine(cx - s * 12 + o, cy - 4, cx + s * 16 + o, cy - 22, col);
      }
      c.fillTriangle(cx + s * 26, cy - 26, cx + s * 10, cy - 26, cx + s * 18,
                     cy - 10, col);
    }
  }

  void drawLiveMiniMap(LGFX_Sprite &c, int mx, int my, int mw, int mh,
                       const HUDState &st, int16_t focusNoteIdx) {
    c.fillRoundRect(mx, my, mw, mh, 7, COLOR_BG);
    c.drawRoundRect(mx, my, mw, mh, 7, COLOR_BORDER);

    struct MiniPt {
      float x, y;
    };
    struct MiniNote {
      float x, y;
      uint8_t sevCode;
      bool isFocus;
    };
    static MiniPt pts[96];
    uint16_t ptCnt = 0;
    static MiniNote mNotes[48];
    uint16_t mnCnt = 0;

    double refLat = lat0_;
    double refLon = lon0_;
    bool haveOrigin = originSet_;
    float curX = 0.0f, curY = 0.0f;
    bool haveCur = false;
    float cosLat = cosf((float)refLat * DEG_TO_RAD);

    if (lockNotes(20)) {
      uint16_t cc = crumbCount_.load(std::memory_order_relaxed);
      uint16_t nc = noteCount_.load(std::memory_order_relaxed);
      if (!haveOrigin) {
        if (cc > 0 && (crumbs_[0].lat != 0.0 || crumbs_[0].lon != 0.0)) {
          refLat = crumbs_[0].lat;
          refLon = crumbs_[0].lon;
          haveOrigin = true;
        } else if (nc > 0 && (notes_[0].lat != 0.0 || notes_[0].lon != 0.0)) {
          refLat = notes_[0].lat;
          refLon = notes_[0].lon;
          haveOrigin = true;
        }
      }
      cosLat = cosf((float)refLat * DEG_TO_RAD);
      if (crumbs_ && cc > 0) {
        uint16_t step = (cc > 96) ? (uint16_t)((cc + 95) / 96) : 1;
        for (uint16_t i = 0; i < cc && ptCnt < 96; i += step) {
          pts[ptCnt++] = {crumbs_[i].xM, crumbs_[i].yM};
        }
        if (ptCnt > 0 && ((cc - 1) % step) != 0 && ptCnt < 96) {
          pts[ptCnt++] = {crumbs_[cc - 1].xM, crumbs_[cc - 1].yM};
        }
        curX = crumbs_[cc - 1].xM;
        curY = crumbs_[cc - 1].yM;
        haveCur = true;
      }
      if (notes_ && nc > 0 && haveOrigin) {
        uint16_t nStep = (nc > 48) ? (uint16_t)((nc + 47) / 48) : 1;
        for (uint16_t i = 0; i < nc && mnCnt < 48; i += nStep) {
          if (notes_[i].lat == 0.0 && notes_[i].lon == 0.0)
            continue;
          if (!isfinite(notes_[i].lat) || !isfinite(notes_[i].lon))
            continue;
          float nx = (float)((notes_[i].lon - refLon) * 111319.9 * cosLat);
          float ny = (float)((notes_[i].lat - refLat) * 110540.0);
          uint8_t sc = (notes_[i].sev[0] == 'R')
                           ? 2
                           : ((notes_[i].sev[0] == 'A') ? 1 : 0);
          mNotes[mnCnt++] = {nx, ny, sc, ((int16_t)i == focusNoteIdx)};
        }
      }
      unlockNotes();
    }

    if (!haveCur && haveOrigin && (st.gpsLat != 0.0 || st.gpsLon != 0.0)) {
      curX = (float)((st.gpsLon - refLon) * 111319.9 * cosLat);
      curY = (float)((st.gpsLat - refLat) * 110540.0);
      haveCur = true;
    }

    if (ptCnt < 2 && mnCnt < 2) {
      hudDrawAaText(c, FONT_UI_SM,
                    st.uiLang == LANG_ES ? "TRAZA GPS AL CONDUCIR"
                                         : "DRIVE TO TRACE STAGE",
                    mx + mw / 2, my + mh / 2 - 8, COLOR_MUTED, COLOR_BG, 1);
      return;
    }

    float minX = 1e9f, maxX = -1e9f, minY = 1e9f, maxY = -1e9f;
    auto expBox = [&](float x, float y) {
      if (x < minX)
        minX = x;
      if (x > maxX)
        maxX = x;
      if (y < minY)
        minY = y;
      if (y > maxY)
        maxY = y;
    };
    for (uint16_t i = 0; i < ptCnt; i++)
      expBox(pts[i].x, pts[i].y);
    for (uint16_t i = 0; i < mnCnt; i++)
      expBox(mNotes[i].x, mNotes[i].y);
    if (haveCur)
      expBox(curX, curY);

    if ((maxX - minX) < 60.0f) {
      float mid = 0.5f * (minX + maxX);
      minX = mid - 30.0f;
      maxX = mid + 30.0f;
    }
    if ((maxY - minY) < 60.0f) {
      float mid = 0.5f * (minY + maxY);
      minY = mid - 30.0f;
      maxY = mid + 30.0f;
    }
    const float pad = 16.0f;
    const float scale = min(((float)mw - 2.0f * pad) / max(1.0f, maxX - minX),
                            ((float)mh - 2.0f * pad) / max(1.0f, maxY - minY));
    const float midX = 0.5f * (minX + maxX);
    const float midY = 0.5f * (minY + maxY);
    auto sx = [&](float x) -> int {
      return (int)lroundf((float)mx + (float)mw * 0.5f + (x - midX) * scale);
    };
    auto sy = [&](float y) -> int {
      return (int)lroundf((float)my + (float)mh * 0.5f - (y - midY) * scale);
    };

    if (ptCnt >= 2) {
      for (uint16_t i = 0; i + 1 < ptCnt; i++) {
        int x0 = sx(pts[i].x), y0 = sy(pts[i].y);
        int x1 = sx(pts[i + 1].x), y1 = sy(pts[i + 1].y);
        c.drawLine(x0, y0, x1, y1, COLOR_CYAN);
        c.drawLine(x0 + 1, y0, x1 + 1, y1, COLOR_CYAN);
      }
    } else if (mnCnt >= 2) {
      for (uint16_t i = 0; i + 1 < mnCnt; i++) {
        c.drawLine(sx(mNotes[i].x), sy(mNotes[i].y), sx(mNotes[i + 1].x),
                   sy(mNotes[i + 1].y), COLOR_SKY);
      }
    }

    for (uint16_t i = 0; i < mnCnt; i++) {
      uint16_t col =
          (mNotes[i].sevCode == 2)
              ? COLOR_RED
              : ((mNotes[i].sevCode == 1) ? COLOR_AMBER : COLOR_EMERALD_BRIGHT);
      int px = sx(mNotes[i].x), py = sy(mNotes[i].y);
      c.fillCircle(px, py, mNotes[i].isFocus ? 5 : 3, col);
      if (mNotes[i].isFocus) {
        c.drawCircle(px, py, 7, COLOR_WHITE);
      }
    }

    if (haveCur) {
      int cx = sx(curX), cy = sy(curY);
      c.fillCircle(cx, cy, 5, COLOR_YELLOW);
      c.drawCircle(cx, cy, 7, COLOR_WHITE);
    }
    hudDrawAaText(c, FONT_UI_SUB,
                  st.uiLang == LANG_ES ? "MAPA VIVO" : "LIVE MAP", mx + 8,
                  my + 6, COLOR_GRAY, COLOR_BG, 0);
  }

  // 4-Tab (LIVE / NOTES / STAGES / TOOLS) Recce Builder Overlay on 600x450
  // AMOLED Note token palette stays strictly locked to the 69-clip audio
  // soundbank.
  void renderOverlay(LGFX_Sprite &c, const HUDState &st = S) {
    c.fillScreen(COLOR_BG);

    const UiLang lang = st.uiLang;
    const bool isEs = (lang == LANG_ES);
    const bool clearArmed = clearArmed_.load(std::memory_order_acquire);
    const bool stageDelArmed = stageDelArmed_.load(std::memory_order_acquire);
    const uint16_t liveNoteCnt = noteCount_.load(std::memory_order_acquire);
    const uint16_t liveCrumbCnt = crumbCount_.load(std::memory_order_acquire);
    const uint8_t liveSavedCnt = savedCount_.load(std::memory_order_acquire);

    // 1. Unified Header Bar (y=0..40) with Live GNSS Health + Verify Toggle +
    // Exit
    const uint16_t hdrBg =
        st.recce.verifyMode ? COLOR_PURPLE_FILL : COLOR_EMERALD_FILL;
    const uint16_t hdrLine =
        st.recce.verifyMode ? COLOR_PURPLE : COLOR_EMERALD_BRIGHT;
    c.fillRect(0, 0, SCREEN_WIDTH, 40, hdrBg);
    c.drawFastHLine(0, 40, SCREEN_WIDTH, hdrLine);

    char hdr[52];
    snprintf(hdr, sizeof(hdr), "%s P%u · %uN · %.2fkm",
             st.recce.verifyMode ? (isEs ? "VERIF" : "VERIFY") : "RECCE",
             (unsigned)st.recce.passNum, (unsigned)liveNoteCnt,
             (double)(st.distMeters / 1000.0f));
    hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, hdr, 286), hdr, 10, 11,
                  COLOR_WHITE, hdrBg, 0);

    // Live GNSS Pill (x=300..446)
    char gpsPill[28];
    uint16_t gBg = COLOR_RED_BG, gBrd = COLOR_RED, gFg = COLOR_RED;
    if (st.demoSimOn) {
      snprintf(gpsPill, sizeof(gpsPill), "SIM · %.2fkm",
               (double)(st.distMeters / 1000.0f));
      gBg = COLOR_CYAN_BG;
      gBrd = COLOR_CYAN;
      gFg = COLOR_CYAN;
    } else if (st.gpsFixOk) {
      snprintf(gpsPill, sizeof(gpsPill), "GPS %uSV ±%.1fm", (unsigned)st.sats,
               (double)st.gnssRaw.hAccM);
      gBg = COLOR_DARK_GRAY;
      gBrd = COLOR_EMERALD_BRIGHT;
      gFg = COLOR_EMERALD_BRIGHT;
    } else if (st.ubloxOnline) {
      snprintf(gpsPill, sizeof(gpsPill), "GPS %uSV WAIT", (unsigned)st.sats);
      gBg = COLOR_AMBER_BG;
      gBrd = COLOR_AMBER;
      gFg = COLOR_AMBER;
    } else {
      snprintf(gpsPill, sizeof(gpsPill), isEs ? "GPS OFF" : "GPS OFFLINE");
    }
    c.fillRoundRect(300, 5, 146, 30, 5, gBg);
    c.drawRoundRect(300, 5, 146, 30, 5, gBrd);
    hudDrawAaText(c, hudPickFitFont(FONT_UI_SUB, gpsPill, 138), gpsPill, 373,
                  14, gFg, gBg, 1);

    // Verify/Recce Mode Pill (x=452..526)
    const uint16_t vPillBg = st.recce.verifyMode ? COLOR_PURPLE : COLOR_PANEL;
    const char *vPillLbl = st.recce.verifyMode ? (isEs ? "VOZ ON" : "VERIFY")
                                               : (isEs ? "VERIF." : "VERIFY");
    c.fillRoundRect(452, 5, 74, 30, 5, vPillBg);
    c.drawRoundRect(452, 5, 74, 30, 5,
                    st.recce.verifyMode ? COLOR_WHITE : COLOR_CYAN);
    hudDrawAaText(c, hudPickFitFont(FONT_UI_SUB, vPillLbl, 68), vPillLbl, 489,
                  14, st.recce.verifyMode ? COLOR_BG : COLOR_CYAN, vPillBg, 1);

    // Safe Exit Pill (x=532..594)
    c.fillRoundRect(532, 5, 62, 30, 5, COLOR_RED_FILL);
    c.drawRoundRect(532, 5, 62, 30, 5, COLOR_RED);
    hudDrawAaText(c, hudPickFitFont(FONT_UI_SUB, hudTr(STR_EXIT, lang), 54),
                  hudTr(STR_EXIT, lang), 563, 14, COLOR_WHITE, COLOR_RED_FILL,
                  1);

    const RecceTab tab = st.recce.activeTab;

    if (tab == RECCE_TAB_LIVE) {
      if (st.recce.verifyMode) {
        // ==================================================================
        // VERIFY / CO-DRIVER PLAYBACK DASHBOARD (Left Call Card + Mini-Map)
        // ==================================================================
        RecceNote previewN = {};
        RecceNote nextN = {};
        bool hasCur = false, hasNxt = false;
        int16_t previewIdx = -1;
        uint16_t totalN = 0;

        if (lockNotes(20)) {
          totalN = noteCount_.load(std::memory_order_relaxed);
          if (notes_ && totalN > 0) {
            if (st.speedKph >= 3.0f && st.recce.recState == 1) {
              for (uint16_t i = 0; i < totalN; i++) {
                if ((float)notes_[i].distM + 15.0f >= st.distMeters) {
                  previewIdx = (int16_t)i;
                  break;
                }
              }
            }
            if (previewIdx < 0) {
              previewIdx = (int16_t)min<uint16_t>(st.recce.selectedNoteIdx,
                                                  (uint16_t)(totalN - 1U));
            }
            previewN = notes_[previewIdx];
            hasCur = true;
            if ((uint16_t)(previewIdx + 1) < totalN) {
              nextN = notes_[previewIdx + 1];
              hasNxt = true;
            }
          }
          unlockNotes();
        }

        // Left Co-Driver Card (x=8..344, y=46..334)
        c.fillRoundRect(8, 46, 336, 288, 8, COLOR_PANEL);
        c.drawRoundRect(8, 46, 336, 288, 8, COLOR_PURPLE);
        if (!hasCur) {
          hudDrawAaText(c, FONT_UI_LG, hudTr(STR_RECCE_NO_NOTES, lang), 176,
                        152, COLOR_GRAY, COLOR_PANEL, 1);
          hudDrawAaText(c, FONT_UI_SM,
                        isEs ? "CARGA UNA ETAPA O MARCA NOTAS"
                             : "LOAD A STAGE OR MARK NOTES",
                        176, 192, COLOR_CYAN, COLOR_PANEL, 1);
        } else {
          uint16_t sCol =
              (previewN.sev[0] == 'R')
                  ? COLOR_RED
                  : ((previewN.sev[0] == 'A') ? COLOR_AMBER
                                              : COLOR_EMERALD_BRIGHT);
          c.fillRect(10, 52, 7, 276, sCol);

          int32_t dRemain =
              (int32_t)previewN.distM - (int32_t)lroundf(st.distMeters);
          char topDist[44];
          if (dRemain >= 0) {
            snprintf(topDist, sizeof(topDist), "#%d/%u · %s %ldm",
                     (int)previewIdx + 1, (unsigned)totalN, isEs ? "EN" : "IN",
                     (long)dRemain);
          } else {
            snprintf(topDist, sizeof(topDist), "#%d/%u · @ %lum",
                     (int)previewIdx + 1, (unsigned)totalN,
                     (unsigned long)previewN.distM);
          }
          hudDrawAaText(c, FONT_UI_MD, topDist, 28, 58, COLOR_CYAN, COLOR_PANEL,
                        0);

          drawVerifyTurnIcon(c, 72, 148, previewN.dir, sCol);

          char bigCall[20];
          if (previewN.grade > 0 && !isNoGradeDir(previewN.dir)) {
            snprintf(bigCall, sizeof(bigCall), "%s %u", previewN.dir,
                     (unsigned)previewN.grade);
          } else {
            snprintf(bigCall, sizeof(bigCall), "%s", previewN.dir);
          }
          hudDrawAaText(c, hudPickFitFont(FONT_NUM_LG, bigCall, 200), bigCall,
                        136, 118, sCol, COLOR_PANEL, 0);

          const char *mStr =
              previewN.mods[0] ? previewN.mods : (isEs ? "LIMPIO" : "CLEAN");
          hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, mStr, 304), mStr, 28, 214,
                        COLOR_WHITE, COLOR_PANEL, 0);

          c.fillRoundRect(22, 266, 310, 56, 6, COLOR_BG);
          c.drawRoundRect(22, 266, 310, 56, 6, COLOR_BORDER);
          char nxtBuf[112];
          if (hasNxt) {
            int32_t gap =
                max((int32_t)0, (int32_t)nextN.distM - (int32_t)previewN.distM);
            if (nextN.grade > 0 && !isNoGradeDir(nextN.dir)) {
              snprintf(nxtBuf, sizeof(nxtBuf), "%s +%ldm -> %s %u %s",
                       isEs ? "SIG:" : "NEXT:", (long)gap, nextN.dir,
                       (unsigned)nextN.grade, nextN.mods);
            } else {
              snprintf(nxtBuf, sizeof(nxtBuf), "%s +%ldm -> %s %s",
                       isEs ? "SIG:" : "NEXT:", (long)gap, nextN.dir,
                       nextN.mods);
            }
          } else {
            snprintf(nxtBuf, sizeof(nxtBuf), "%s",
                     isEs ? "FIN DE NOTAS DE ETAPA" : "END OF STAGE NOTES");
          }
          hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, nxtBuf, 294), nxtBuf, 32,
                        286, COLOR_AMBER, COLOR_BG, 0);
        }

        // Right Mini-Map Card (x=352..592, y=46..334)
        drawLiveMiniMap(c, 352, 46, 240, 288, st, previewIdx);

        // Verify Bottom Strip (y=340..396): -10m | +10m | PLAY | NEXT | +MARK
        struct VBtn {
          int x, w;
          const char *lbl;
          uint16_t bg, brd, fg;
        };
        VBtn vbs[5] = {{8, 104, "-10m", COLOR_PANEL, COLOR_CYAN, COLOR_CYAN},
                       {118, 104, "+10m", COLOR_PANEL, COLOR_CYAN, COLOR_CYAN},
                       {228, 126, hudTr(STR_RECCE_PLAY, lang),
                        COLOR_EMERALD_FILL, COLOR_EMERALD_BRIGHT, COLOR_WHITE},
                       {360, 114, isEs ? "SIG >" : "NEXT >", COLOR_PANEL,
                        COLOR_AMBER, COLOR_AMBER},
                       {480, 112, isEs ? "+NOTA" : "+MARK", COLOR_EMERALD,
                        COLOR_WHITE, COLOR_BG}};
        for (int i = 0; i < 5; i++) {
          c.fillRoundRect(vbs[i].x, 340, vbs[i].w, 56, 7, vbs[i].bg);
          c.drawRoundRect(vbs[i].x, 340, vbs[i].w, 56, 7, vbs[i].brd);
          hudDrawAaText(c,
                        hudPickFitFont(FONT_UI_MD, vbs[i].lbl, vbs[i].w - 10),
                        vbs[i].lbl, vbs[i].x + vbs[i].w / 2, 360, vbs[i].fg,
                        vbs[i].bg, 1);
        }
      } else {
        // ==================================================================
        // CAPTURE MODE: GLOVE-FRIENDLY 2-ROW KEYPAD + MODIFIERS + PROGRESS
        // ==================================================================
        // Row 1 (y=44..94): 6 Big Direction Tiles (94x50)
        const char *dirsEn[6] = {"L", "R", "HP L", "HP R", "CHIC", "FEAT"};
        const char *dirsEs[6] = {"I", "D", "HP I", "HP D", "CHIC", "PTO"};
        const char *dirVals[6] = {"L", "R", "HP_L", "HP_R", "CHICANE", "FEAT"};
        for (int i = 0; i < 6; i++) {
          int bx = 8 + i * 98;
          bool sel = (strcmp(st.recce.draftDir, dirVals[i]) == 0);
          uint16_t dBg = sel ? COLOR_AMBER : COLOR_PANEL;
          c.fillRoundRect(bx, 44, 94, 50, 7, dBg);
          c.drawRoundRect(bx, 44, 94, 50, 7, sel ? COLOR_WHITE : COLOR_BORDER);
          hudDrawAaText(c, FONT_UI_MD, isEs ? dirsEs[i] : dirsEn[i], bx + 47,
                        60, sel ? COLOR_BG : COLOR_WHITE, dBg, 1);
        }

        // Row 2 (y=99..149): 6 Large Severity-Colored Grade Pads (94x50)
        const bool noGrade = isNoGradeDir(st.recce.draftDir);
        for (int g = 1; g <= 6; g++) {
          int gx = 8 + (g - 1) * 98;
          bool sel = (!noGrade && st.recce.draftGrade == g);
          uint16_t sevFill =
              (g <= 2) ? COLOR_RED
                       : ((g <= 4) ? COLOR_AMBER : COLOR_EMERALD_BRIGHT);
          uint16_t sevDark =
              (g <= 2) ? COLOR_RED_BG
                       : ((g <= 4) ? COLOR_AMBER_BG : COLOR_EMERALD_BG);
          uint16_t gBg = noGrade ? COLOR_DARK_GRAY : (sel ? sevFill : sevDark);
          uint16_t gBrd =
              noGrade ? COLOR_BORDER : (sel ? COLOR_WHITE : sevFill);
          c.fillRoundRect(gx, 99, 94, 50, 7, gBg);
          c.drawRoundRect(gx, 99, 94, 50, 7, gBrd);
          char gs[6];
          snprintf(gs, sizeof(gs), "%d", g);
          hudDrawAaText(c, FONT_UI_LG, gs, gx + 47, 113,
                        noGrade ? COLOR_MUTED : (sel ? COLOR_BG : sevFill), gBg,
                        1);
        }

        // Row 3 (y=154..186): Draft / Edit / +Last Preview Banner + Toggle
        const bool isEditing = (st.recce.editingNoteIdx >= 0 &&
                                st.recce.editingNoteIdx < (int16_t)liveNoteCnt);
        const bool appendLast =
            (!isEditing && st.recce.appendLastMode && liveNoteCnt > 0);
        uint16_t banBg = isEditing ? COLOR_AMBER_BG
                                   : (appendLast ? COLOR_CYAN_BG : COLOR_PANEL);
        c.fillRoundRect(8, 154, 460, 32, 5, banBg);
        c.drawRoundRect(8, 154, 460, 32, 5,
                        isEditing ? COLOR_AMBER
                                  : (appendLast ? COLOR_CYAN : COLOR_BORDER));
        char draftLine[144];
        uint8_t dispGrade = noGrade ? 0 : st.recce.draftGrade;
        char lastModsSnap[64] = "";
        char lastDirSnap[8] = "";
        uint8_t lastGradeSnap = 0;
        uint32_t lastOrEditDist = (uint32_t)lroundf(max(0.0f, st.distMeters));
        if ((isEditing || appendLast) && lockNotes(20)) {
          uint16_t nc = noteCount_.load(std::memory_order_relaxed);
          int16_t tidx =
              isEditing ? st.recce.editingNoteIdx : (int16_t)(nc - 1);
          if (notes_ && tidx >= 0 && tidx < (int16_t)nc) {
            lastOrEditDist = notes_[tidx].distM;
            snprintf(lastDirSnap, sizeof(lastDirSnap), "%s", notes_[tidx].dir);
            lastGradeSnap = notes_[tidx].grade;
            snprintf(lastModsSnap, sizeof(lastModsSnap), "%s",
                     notes_[tidx].mods);
          }
          unlockNotes();
        }
        const char *modsDisp =
            appendLast
                ? (lastModsSnap[0] ? lastModsSnap
                                   : (isEs ? "(SIN MODS)" : "(NO MODS)"))
                : (st.recce.draftMods[0] ? st.recce.draftMods
                                         : (isEs ? "(SIN MODS)" : "(NO MODS)"));
        if (isEditing) {
          if (dispGrade > 0) {
            snprintf(draftLine, sizeof(draftLine), "%s #%d @ %lum: %s %u %s",
                     hudTr(STR_RECCE_EDIT, lang),
                     (int)st.recce.editingNoteIdx + 1,
                     (unsigned long)lastOrEditDist, st.recce.draftDir,
                     dispGrade, modsDisp);
          } else {
            snprintf(
                draftLine, sizeof(draftLine), "%s #%d @ %lum: %s %s",
                hudTr(STR_RECCE_EDIT, lang), (int)st.recce.editingNoteIdx + 1,
                (unsigned long)lastOrEditDist, st.recce.draftDir, modsDisp);
          }
          hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, draftLine, 444),
                        draftLine, 16, 163, COLOR_YELLOW, banBg, 0);
        } else if (appendLast) {
          if (lastGradeSnap > 0 && !isNoGradeDir(lastDirSnap)) {
            snprintf(draftLine, sizeof(draftLine), "+LAST #%u @ %lum: %s %u %s",
                     (unsigned)liveNoteCnt, (unsigned long)lastOrEditDist,
                     lastDirSnap, (unsigned)lastGradeSnap, modsDisp);
          } else {
            snprintf(draftLine, sizeof(draftLine), "+LAST #%u @ %lum: %s %s",
                     (unsigned)liveNoteCnt, (unsigned long)lastOrEditDist,
                     lastDirSnap, modsDisp);
          }
          hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, draftLine, 444),
                        draftLine, 16, 163, COLOR_CYAN, banBg, 0);
        } else {
          if (dispGrade > 0) {
            snprintf(draftLine, sizeof(draftLine), "%s @ %lum: %s %u %s",
                     isEs ? "BORR." : "DRAFT", (unsigned long)lastOrEditDist,
                     st.recce.draftDir, dispGrade, modsDisp);
          } else {
            snprintf(draftLine, sizeof(draftLine), "%s @ %lum: %s %s",
                     isEs ? "BORR." : "DRAFT", (unsigned long)lastOrEditDist,
                     st.recce.draftDir, modsDisp);
          }
          hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, draftLine, 355),
                        draftLine, 16, 163, COLOR_AMBER, banBg, 0);
          char spdPts[24];
          snprintf(spdPts, sizeof(spdPts), "%.0f%s",
                   st.unitsImperial ? (st.speedKph * 0.621371f) : st.speedKph,
                   st.unitsImperial ? "MPH" : "KM/H");
          hudDrawAaText(c, FONT_UI_SM, spdPts, 460, 163, COLOR_GRAY, banBg, 2);
        }

        // Right pill (x=474..592): CANCEL edit or +LAST toggle
        if (isEditing) {
          c.fillRoundRect(474, 154, 118, 32, 5, COLOR_RED_FILL);
          c.drawRoundRect(474, 154, 118, 32, 5, COLOR_RED);
          const char *cxlLbl = hudTr(STR_CANCEL, lang);
          hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, cxlLbl, 108), cxlLbl, 533,
                        163, COLOR_WHITE, COLOR_RED_FILL, 1);
        } else {
          const bool alOn = st.recce.appendLastMode;
          uint16_t alBg = alOn ? COLOR_CYAN : COLOR_DARK_GRAY;
          const char *alLbl = isEs ? "+ÚLTIMA" : "+LAST";
          c.fillRoundRect(474, 154, 118, 32, 5, alBg);
          c.drawRoundRect(474, 154, 118, 32, 5,
                          alOn ? COLOR_WHITE : COLOR_BORDER);
          hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, alLbl, 108), alLbl, 533,
                        163, alOn ? COLOR_BG : COLOR_CYAN, alBg, 1);
        }

        // Row 4 (y=191..221): 4 Modifier Page Tabs
        for (int p = 0; p < 4; p++) {
          int px = 8 + p * 147;
          bool active = ((st.recce.modPage & 0x03) == p);
          uint16_t pBg = active ? COLOR_CYAN : COLOR_DARK_GRAY;
          const char *pgLbl = hudTr((StrId)(STR_RECCE_PG_0 + p), lang);
          c.fillRoundRect(px, 191, 142, 30, 5, pBg);
          hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, pgLbl, 134), pgLbl,
                        px + 71, 200, active ? COLOR_BG : COLOR_GRAY, pBg, 1);
        }

        // Row 5 (y=226..334): 2x4 Touch Modifier Grid (142x50)
        uint8_t pg = st.recce.modPage & 0x03;
        const char *chipSource = appendLast ? lastModsSnap : st.recce.draftMods;
        for (int idx = 0; idx < 8; idx++) {
          int row = idx / 4;
          int col = idx % 4;
          int bx = 8 + col * 147;
          int by = 226 + row * 56;
          const char *tok = RECCE_MOD_GRID[pg][idx];
          const char *lbl = hudRecceModLabel(pg, (uint8_t)idx, lang);
          bool active = hasModToken(chipSource, tok);
          uint16_t mBg =
              active ? (appendLast ? COLOR_CYAN : COLOR_AMBER) : COLOR_PANEL;
          c.fillRoundRect(bx, by, 142, 50, 6, mBg);
          c.drawRoundRect(bx, by, 142, 50, 6,
                          active ? COLOR_WHITE : COLOR_BORDER);
          hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, lbl, 132), lbl, bx + 71,
                        by + 18, active ? COLOR_BG : COLOR_WHITE, mBg, 1);
        }

        // Row 6 (y=340..396): Big MARK/SAVE | UNDO | Auto+Progress Card
        const char *markLbl =
            hudTr(isEditing ? STR_RECCE_SAVE_NOTE : STR_RECCE_MARK_NOTE, lang);
        uint16_t mkBg = isEditing ? COLOR_CYAN : COLOR_EMERALD;
        c.fillRoundRect(8, 340, 244, 56, 7, mkBg);
        c.drawRoundRect(8, 340, 244, 56, 7, COLOR_WHITE);
        hudDrawAaText(c, hudPickFitFont(FONT_UI_LG, markLbl, 230), markLbl, 130,
                      357, COLOR_BG, mkBg, 1);

        const char *undoLbl = hudTr(STR_RECCE_UNDO, lang);
        c.fillRoundRect(260, 340, 114, 56, 7, COLOR_PANEL);
        c.drawRoundRect(260, 340, 114, 56, 7, COLOR_BORDER);
        hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, undoLbl, 102), undoLbl, 317,
                      359, COLOR_WHITE, COLOR_PANEL, 1);

        // Live Progress + Auto Indicator Card (x=382..592, tap opens NOTES)
        c.fillRoundRect(382, 340, 210, 56, 7, COLOR_PANEL);
        c.drawRoundRect(382, 340, 210, 56, 7, COLOR_BORDER);
        float stageLenM = max(500.0f, hudResolveStage(st).lengthKm * 1000.0f);
        float maxBarM = max(stageLenM, st.distMeters + 100.0f);

        struct TickSnap {
          uint32_t distM;
          uint8_t sevCode;
        };
        TickSnap ticks[40];
        uint16_t tickCnt = 0;
        if (lockNotes(20)) {
          uint16_t nc = noteCount_.load(std::memory_order_relaxed);
          if (notes_ && nc > 0) {
            if ((float)notes_[nc - 1].distM + 100.0f > maxBarM) {
              maxBarM = (float)notes_[nc - 1].distM + 100.0f;
            }
            uint16_t step = (nc > 40) ? (uint16_t)((nc + 39) / 40) : 1;
            for (uint16_t i = 0; i < nc && tickCnt < 40; i += step) {
              uint8_t sc = (notes_[i].sev[0] == 'R')
                               ? 2
                               : ((notes_[i].sev[0] == 'A') ? 1 : 0);
              ticks[tickCnt++] = {notes_[i].distM, sc};
            }
          }
          unlockNotes();
        }

        const char *autoShort =
            (st.recce.autoMode == 2)
                ? (isEs ? "AUTO:CURV" : "AUTO:MENGER")
                : ((st.recce.autoMode == 1)
                       ? (isEs ? "AUTO:ASIST" : "AUTO:ASSIST")
                       : "MANUAL");
        hudDrawAaText(c, FONT_UI_SUB, autoShort, 392, 348,
                      (st.recce.autoMode == 0) ? COLOR_GRAY : COLOR_CYAN,
                      COLOR_PANEL, 0);
        char dShort[24];
        snprintf(dShort, sizeof(dShort), "%uPT %.1fkm", (unsigned)liveCrumbCnt,
                 (double)(maxBarM / 1000.0f));
        hudDrawAaText(c, FONT_UI_SUB, dShort, 584, 348, COLOR_GRAY, COLOR_PANEL,
                      2);

        const int barX = 392, barW = 190, barY = 372, barH = 14;
        c.fillRoundRect(barX, barY, barW, barH, 3, COLOR_DARK_GRAY);
        int curFill = constrain(
            (int)lroundf((st.distMeters / maxBarM) * (float)barW), 0, barW);
        if (curFill > 0) {
          c.fillRoundRect(barX, barY, curFill, barH, 3, COLOR_EMERALD_FILL);
        }
        for (uint16_t t = 0; t < tickCnt; t++) {
          int txp =
              barX + constrain((int)lroundf(((float)ticks[t].distM / maxBarM) *
                                            (float)(barW - 3)),
                               0, barW - 3);
          uint16_t tCol =
              (ticks[t].sevCode == 2)
                  ? COLOR_RED
                  : ((ticks[t].sevCode == 1) ? COLOR_AMBER
                                             : COLOR_EMERALD_BRIGHT);
          c.fillRect(txp, barY + 1, 3, barH - 2, tCol);
        }
        c.fillRect(barX + constrain(curFill, 0, barW - 2), barY - 1, 2,
                   barH + 2, COLOR_WHITE);
      }

    } else if (tab == RECCE_TAB_NOTES) {
      // ====================================================================
      // NOTES TAB (y=44..398): Rally Intervals (+delta), GPS Snap, ±25/10m
      // ====================================================================
      static RecceNote pageNotes[5];
      uint32_t prevDistForPage[5] = {0};
      uint16_t totalNotes = 0;
      uint16_t selIdx = 0;
      uint16_t pageStart = 0;
      uint16_t pageCount = 0;

      if (lockNotes(20)) {
        totalNotes = noteCount_.load(std::memory_order_relaxed);
        if (notes_ && totalNotes > 0) {
          selIdx = std::min<uint16_t>(st.recce.selectedNoteIdx,
                                      (uint16_t)(totalNotes - 1));
          pageStart = (uint16_t)((selIdx / 5U) * 5U);
          for (uint16_t i = 0; i < 5 && (pageStart + i) < totalNotes; i++) {
            uint16_t absI = pageStart + i;
            pageNotes[i] = notes_[absI];
            prevDistForPage[i] = (absI > 0) ? notes_[absI - 1].distM : 0U;
            pageCount++;
          }
        }
        unlockNotes();
      }

      uint16_t curPage = (totalNotes > 0) ? (uint16_t)(selIdx / 5U + 1U) : 1U;
      uint16_t totPages =
          (totalNotes > 0) ? (uint16_t)((totalNotes + 4U) / 5U) : 1U;
      bool hasNotes = (totalNotes > 0);

      // Top bar (y=44..74): < PREV | Info | GPS SNAP | DEL | NEXT >
      c.fillRoundRect(8, 44, 84, 30, 5, COLOR_PANEL);
      c.drawRoundRect(8, 44, 84, 30, 5,
                      totalNotes > 1 ? COLOR_CYAN : COLOR_BORDER);
      hudDrawAaText(c, FONT_UI_SM, "<", 50, 52,
                    totalNotes > 1 ? COLOR_WHITE : COLOR_MUTED, COLOR_PANEL, 1);

      char pgInfo[44];
      if (hasNotes) {
        snprintf(pgInfo, sizeof(pgInfo), "%s %u/%u · %u/%u",
                 isEs ? "NOTA" : "NOTE", (unsigned)(selIdx + 1),
                 (unsigned)totalNotes, (unsigned)curPage, (unsigned)totPages);
      } else {
        snprintf(pgInfo, sizeof(pgInfo), "%s", hudTr(STR_RECCE_NO_NOTES, lang));
      }
      c.fillRoundRect(98, 44, 244, 30, 5, COLOR_DARK_GRAY);
      c.drawRoundRect(98, 44, 244, 30, 5, COLOR_BORDER);
      hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, pgInfo, 230), pgInfo, 220, 53,
                    COLOR_CYAN, COLOR_DARK_GRAY, 1);

      c.fillRoundRect(348, 44, 70, 30, 5, COLOR_PANEL);
      c.drawRoundRect(348, 44, 70, 30, 5, hasNotes ? COLOR_CYAN : COLOR_BORDER);
      hudDrawAaText(c, FONT_UI_SUB, "GPS", 383, 53,
                    hasNotes ? COLOR_CYAN : COLOR_MUTED, COLOR_PANEL, 1);

      const bool noteDelArmed =
          hasNotes && isNoteDelArmed(millis()) &&
          (noteDelConfirmIdx_.load(std::memory_order_acquire) == (int16_t)selIdx);
      uint16_t delBg = !hasNotes ? COLOR_PANEL
                                 : (noteDelArmed ? COLOR_RED : COLOR_RED_FILL);
      c.fillRoundRect(424, 44, 72, 30, 5, delBg);
      c.drawRoundRect(424, 44, 72, 30, 5,
                      !hasNotes ? COLOR_BORDER
                                : (noteDelArmed ? COLOR_WHITE : COLOR_RED));
      const char *delLbl = noteDelArmed ? (isEs ? "CONF?" : "SURE?")
                                        : (isEs ? "BORR." : "DEL");
      hudDrawAaText(c, hudPickFitFont(FONT_UI_SUB, delLbl, 66), delLbl, 460, 53,
                    hasNotes ? COLOR_WHITE : COLOR_MUTED, delBg, 1);

      c.fillRoundRect(502, 44, 90, 30, 5, COLOR_PANEL);
      c.drawRoundRect(502, 44, 90, 30, 5,
                      totalNotes > 1 ? COLOR_CYAN : COLOR_BORDER);
      hudDrawAaText(c, FONT_UI_SM, ">", 547, 52,
                    totalNotes > 1 ? COLOR_WHITE : COLOR_MUTED, COLOR_PANEL, 1);

      if (!hasNotes) {
        c.fillRoundRect(8, 84, 584, 242, 8, COLOR_PANEL);
        c.drawRoundRect(8, 84, 584, 242, 8, COLOR_BORDER);
        hudDrawAaText(c, FONT_UI_LG, hudTr(STR_RECCE_NO_NOTES, lang), 300, 174,
                      COLOR_GRAY, COLOR_PANEL, 1);
        const char *hint =
            isEs ? "TOCA VIVO -> MARCAR NOTA" : "TAP LIVE -> MARK NOTE";
        hudDrawAaText(c, FONT_UI_MD, hint, 300, 214, COLOR_CYAN, COLOR_PANEL,
                      1);
      } else {
        for (uint16_t r = 0; r < 5; r++) {
          int ry = 80 + (int)r * 50;
          if (r >= pageCount) {
            c.fillRoundRect(8, ry, 584, 45, 6, COLOR_BG);
            c.drawRoundRect(8, ry, 584, 45, 6, COLOR_DARK_GRAY);
            continue;
          }
          uint16_t absIdx = pageStart + r;
          const RecceNote &n = pageNotes[r];
          bool isSel = (absIdx == selIdx);
          uint16_t rowBg = isSel ? COLOR_DARK_GRAY : COLOR_PANEL;
          uint16_t sevCol =
              (n.sev[0] == 'R')
                  ? COLOR_RED
                  : ((n.sev[0] == 'A') ? COLOR_AMBER : COLOR_EMERALD_BRIGHT);
          c.fillRoundRect(8, ry, 584, 45, 6, rowBg);
          c.drawRoundRect(8, ry, 584, 45, 6, isSel ? COLOR_CYAN : COLOR_BORDER);
          if (isSel) {
            c.drawRoundRect(9, ry + 1, 582, 43, 5, COLOR_CYAN);
          }
          c.fillRect(10, ry + 4, 6, 37, sevCol);

          uint32_t gapM = (n.distM >= prevDistForPage[r])
                              ? (n.distM - prevDistForPage[r])
                              : 0U;
          char intStr[28];
          snprintf(intStr, sizeof(intStr), "#%02u +%lum",
                   (unsigned)(absIdx + 1), (unsigned long)gapM);
          hudDrawAaText(c, FONT_UI_SM, intStr, 24, ry + 7,
                        isSel ? COLOR_CYAN : COLOR_WHITE, rowBg, 0);
          char absStr[20];
          snprintf(absStr, sizeof(absStr), "@%lum", (unsigned long)n.distM);
          hudDrawAaText(c, FONT_UI_SUB, absStr, 24, ry + 27, COLOR_GRAY, rowBg,
                        0);

          char callStr[20];
          if (isNoGradeDir(n.dir) || n.grade == 0) {
            snprintf(callStr, sizeof(callStr), "%s", n.dir);
          } else {
            snprintf(callStr, sizeof(callStr), "%s %u", n.dir,
                     (unsigned)n.grade);
          }
          hudDrawAaText(c, FONT_UI_MD, callStr, 152, ry + 14, sevCol, rowBg, 0);

          const char *modsTxt = n.mods[0] ? n.mods : "---";
          hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, modsTxt, 286), modsTxt,
                        246, ry + 15, COLOR_WHITE, rowBg, 0);

          const char *srcTag = n.isAuto ? "AUTO" : "MAN";
          uint16_t tagCol = n.isAuto ? COLOR_AMBER : COLOR_EMERALD_BRIGHT;
          hudDrawAaText(c, FONT_UI_SUB, srcTag, 582, ry + 16, tagCol, rowBg, 2);
        }
      }

      // Bottom 6-Button Strip (y=340..396): -25m | -10m | +10m | +25m | EDIT |
      // PLAY
      struct NBtn {
        int x, w;
        const char *lbl;
        uint16_t bg, brd, fg;
      };
      NBtn nbs[6] = {
          {8, 90, "-25m", COLOR_PANEL,
           static_cast<uint16_t>(hasNotes ? COLOR_CYAN : COLOR_BORDER),
           static_cast<uint16_t>(hasNotes ? COLOR_CYAN : COLOR_MUTED)},
          {104, 90, "-10m", COLOR_PANEL,
           static_cast<uint16_t>(hasNotes ? COLOR_CYAN : COLOR_BORDER),
           static_cast<uint16_t>(hasNotes ? COLOR_CYAN : COLOR_MUTED)},
          {200, 90, "+10m", COLOR_PANEL,
           static_cast<uint16_t>(hasNotes ? COLOR_CYAN : COLOR_BORDER),
           static_cast<uint16_t>(hasNotes ? COLOR_CYAN : COLOR_MUTED)},
          {296, 90, "+25m", COLOR_PANEL,
           static_cast<uint16_t>(hasNotes ? COLOR_CYAN : COLOR_BORDER),
           static_cast<uint16_t>(hasNotes ? COLOR_CYAN : COLOR_MUTED)},
          {392, 96, hudTr(STR_RECCE_EDIT, lang), COLOR_PANEL,
           static_cast<uint16_t>(hasNotes ? COLOR_AMBER : COLOR_BORDER),
           static_cast<uint16_t>(hasNotes ? COLOR_AMBER : COLOR_MUTED)},
          {494, 98, hudTr(STR_RECCE_PLAY, lang),
           static_cast<uint16_t>(hasNotes ? COLOR_EMERALD_FILL : COLOR_PANEL),
           static_cast<uint16_t>(hasNotes ? COLOR_EMERALD_BRIGHT
                                          : COLOR_BORDER),
           static_cast<uint16_t>(hasNotes ? COLOR_WHITE : COLOR_MUTED)}};
      for (int i = 0; i < 6; i++) {
        c.fillRoundRect(nbs[i].x, 340, nbs[i].w, 56, 7, nbs[i].bg);
        c.drawRoundRect(nbs[i].x, 340, nbs[i].w, 56, 7, nbs[i].brd);
        hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, nbs[i].lbl, nbs[i].w - 8),
                      nbs[i].lbl, nbs[i].x + nbs[i].w / 2, 360, nbs[i].fg,
                      nbs[i].bg, 1);
      }

    } else if (tab == RECCE_TAB_STAGES) {
      // ====================================================================
      // SAVED STAGES TAB (y=44..398): Browse / Load / Verify / Delete
      // ====================================================================
      uint8_t selS = (liveSavedCnt > 0)
                         ? min<uint8_t>(st.recce.selectedStageIdx,
                                        (uint8_t)(liveSavedCnt - 1U))
                         : 0U;
      uint16_t pageStart = (uint16_t)((selS / 5U) * 5U);
      uint16_t curPage = (liveSavedCnt > 0) ? (uint16_t)(selS / 5U + 1U) : 1U;
      uint16_t totPages =
          (liveSavedCnt > 0) ? (uint16_t)((liveSavedCnt + 4U) / 5U) : 1U;

      // Top bar (y=44..74): < | SAVED STAGES (N) · PG X/Y | REFRESH | >
      c.fillRoundRect(8, 44, 80, 30, 5, COLOR_PANEL);
      c.drawRoundRect(8, 44, 80, 30, 5,
                      liveSavedCnt > 1 ? COLOR_CYAN : COLOR_BORDER);
      hudDrawAaText(c, FONT_UI_SM, "<", 48, 52,
                    liveSavedCnt > 1 ? COLOR_WHITE : COLOR_MUTED, COLOR_PANEL,
                    1);

      char sHdr[48];
      snprintf(sHdr, sizeof(sHdr), "%s (%u) · %u/%u",
               isEs ? "ETAPAS GUARDADAS" : "SAVED STAGES",
               (unsigned)liveSavedCnt, (unsigned)curPage, (unsigned)totPages);
      c.fillRoundRect(94, 44, 304, 30, 5, COLOR_DARK_GRAY);
      c.drawRoundRect(94, 44, 304, 30, 5, COLOR_BORDER);
      hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, sHdr, 290), sHdr, 246, 53,
                    COLOR_CYAN, COLOR_DARK_GRAY, 1);

      c.fillRoundRect(404, 44, 102, 30, 5, COLOR_PANEL);
      c.drawRoundRect(404, 44, 102, 30, 5, COLOR_CYAN);
      hudDrawAaText(c, FONT_UI_SUB, isEs ? "ACT." : "REFRESH", 455, 53,
                    COLOR_CYAN, COLOR_PANEL, 1);

      c.fillRoundRect(512, 44, 80, 30, 5, COLOR_PANEL);
      c.drawRoundRect(512, 44, 80, 30, 5,
                      liveSavedCnt > 1 ? COLOR_CYAN : COLOR_BORDER);
      hudDrawAaText(c, FONT_UI_SM, ">", 552, 52,
                    liveSavedCnt > 1 ? COLOR_WHITE : COLOR_MUTED, COLOR_PANEL,
                    1);

      if (liveSavedCnt == 0) {
        c.fillRoundRect(8, 84, 584, 242, 8, COLOR_PANEL);
        c.drawRoundRect(8, 84, 584, 242, 8, COLOR_BORDER);
        hudDrawAaText(c, FONT_UI_LG,
                      isEs ? "SIN ETAPAS GUARDADAS" : "NO SAVED STAGES", 300,
                      172, COLOR_GRAY, COLOR_PANEL, 1);
        hudDrawAaText(c, FONT_UI_MD,
                      isEs ? "USA HERRAMIENTAS -> EXPORTAR"
                           : "USE TOOLS -> EXPORT OR DRIVE >",
                      300, 212, COLOR_CYAN, COLOR_PANEL, 1);
      } else {
        for (uint16_t r = 0; r < 5; r++) {
          int ry = 80 + (int)r * 50;
          uint16_t absI = pageStart + r;
          if (absI >= liveSavedCnt) {
            c.fillRoundRect(8, ry, 584, 45, 6, COLOR_BG);
            c.drawRoundRect(8, ry, 584, 45, 6, COLOR_DARK_GRAY);
            continue;
          }
          const RecceFileEntry &e = savedEntry((uint8_t)absI);
          bool isSel = (absI == selS);
          bool isCurActive = (st.activeRecceFile[0] &&
                              strcmp(st.activeRecceFile, e.filename) == 0);
          uint16_t rowBg = isSel ? COLOR_DARK_GRAY : COLOR_PANEL;
          uint16_t rowBrd =
              isSel ? COLOR_CYAN
                    : (isCurActive ? COLOR_EMERALD_BRIGHT : COLOR_BORDER);
          c.fillRoundRect(8, ry, 584, 45, 6, rowBg);
          c.drawRoundRect(8, ry, 584, 45, 6, rowBrd);
          if (isSel) {
            c.drawRoundRect(9, ry + 1, 582, 43, 5, COLOR_CYAN);
          }
          c.fillRect(10, ry + 4, 6, 37,
                     isCurActive ? COLOR_EMERALD_BRIGHT : COLOR_CYAN);

          hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, e.displayName, 260),
                        e.displayName, 26, ry + 14,
                        isSel ? COLOR_WHITE : COLOR_GRAY, rowBg, 0);

          char meta[40];
          snprintf(meta, sizeof(meta), "P%u · %uN · %.1fkm",
                   (unsigned)e.passNum, (unsigned)e.noteCount,
                   (double)e.lengthKm);
          hudDrawAaText(c, FONT_UI_SM, meta, 304, ry + 15, COLOR_CYAN, rowBg,
                        0);

          const char *gTag =
              e.hasStGate ? (e.hasFnGate ? "ST+FN" : "S/F") : "NO-GATE";
          uint16_t gCol = e.hasStGate ? COLOR_EMERALD_BRIGHT : COLOR_MUTED;
          hudDrawAaText(c, FONT_UI_SUB, gTag, 582, ry + 16, gCol, rowBg, 2);
        }
      }

      // Bottom 3-Button Strip (y=340..396): LOAD | LOAD + VERIFY | DELETE
      bool hasStg = (liveSavedCnt > 0);
      uint16_t ldBg = hasStg ? COLOR_EMERALD_FILL : COLOR_PANEL;
      c.fillRoundRect(8, 340, 196, 56, 7, ldBg);
      c.drawRoundRect(8, 340, 196, 56, 7,
                      hasStg ? COLOR_EMERALD_BRIGHT : COLOR_BORDER);
      hudDrawAaText(c, FONT_UI_MD, isEs ? "CARGAR" : "LOAD", 106, 359,
                    hasStg ? COLOR_WHITE : COLOR_MUTED, ldBg, 1);

      uint16_t lvBg = hasStg ? COLOR_PURPLE_FILL : COLOR_PANEL;
      c.fillRoundRect(212, 340, 212, 56, 7, lvBg);
      c.drawRoundRect(212, 340, 212, 56, 7,
                      hasStg ? COLOR_PURPLE : COLOR_BORDER);
      hudDrawAaText(c, FONT_UI_MD, isEs ? "CARGAR + VERIF." : "LOAD + VERIFY",
                    318, 359, hasStg ? COLOR_WHITE : COLOR_MUTED, lvBg, 1);

      uint16_t sdBg =
          !hasStg ? COLOR_PANEL : (stageDelArmed ? COLOR_RED : COLOR_RED_FILL);
      c.fillRoundRect(432, 340, 160, 56, 7, sdBg);
      c.drawRoundRect(432, 340, 160, 56, 7,
                      !hasStg ? COLOR_BORDER
                              : (stageDelArmed ? COLOR_WHITE : COLOR_RED));
      const char *sdLbl = stageDelArmed ? hudTr(STR_CONFIRM, lang)
                                        : hudTr(STR_RECCE_DELETE, lang);
      hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, sdLbl, 148), sdLbl, 512, 359,
                    hasStg ? COLOR_WHITE : COLOR_MUTED, sdBg, 1);

    } else {
      // ====================================================================
      // TOOLS TAB (RECCE_TAB_TOOLS, y=44..398): Clean 2x4 Grid (No Dupes!)
      // ====================================================================
      const StageDef stDef = hudResolveStage(st);
      const uint8_t stIdx = (st.stageIdx < STAGE_COUNT) ? st.stageIdx : 0;
      const bool unifiedSf =
          (stIdx == 0) ? !st.freeGateSeparated : (stDef.type == TYPE_TRACK);
      bool hasSt = st.customGateValid[stIdx];
      bool hasFn = st.customFinValid[stIdx];

      char sub0[36], sub1[36], sub3[36], sub4[36], sub5[36], sub6[36], sub7[36];
      snprintf(
          sub0, sizeof(sub0), "PASS P%u -> P%u · 0m",
          (unsigned)st.recce.passNum,
          (unsigned)std::min<uint8_t>(99U, (uint8_t)(st.recce.passNum + 1U)));
      snprintf(sub1, sizeof(sub1), "%s",
               (st.recce.autoMode == 2)
                   ? (isEs ? "CURVATURA MENGER" : "MENGER CURVATURE")
                   : ((st.recce.autoMode == 1)
                          ? (isEs ? "ASISTIDO POR GPS" : "GPS CORNER ASSIST")
                          : (isEs ? "SOLO MANUAL" : "MANUAL ONLY")));
      snprintf(sub3, sizeof(sub3), "%s",
               st.activeRecceReversed
                   ? (isEs ? "SENTIDO: INVERSO (180°)" : "DIR: REVERSED (180°)")
                   : (isEs ? "INVERTIR I/D + METAS" : "FLIP L/R + GATES"));
      snprintf(sub4, sizeof(sub4), "%s",
               unifiedSf
                   ? (hasSt ? (isEs ? "META S/M FIJADA" : "S/F FLAG LOCKED")
                            : (isEs ? "FIJAR S/M AQUÍ" : "SET S/F AT GPS"))
                   : (hasSt
                          ? (isEs ? "SALIDA FIJADA" : "START FLAG LOCKED")
                          : (isEs ? "FIJAR SALIDA AQUÍ" : "SET START AT GPS")));
      snprintf(sub5, sizeof(sub5), "%s",
               unifiedSf
                   ? (isEs ? "MODO S/M ÚNICO" : "UNIFIED S/F LOOP")
                   : (hasFn
                          ? (isEs ? "META FIJADA" : "FINISH FLAG LOCKED")
                          : (isEs ? "FIJAR META AQUÍ" : "SET FINISH AT GPS")));
      const float cdSec =
          (float)constrain((int)g_granularCfg.codriverLookaheadTenths, 15, 45) *
          0.1f;
      const char *cdTag =
          (st.codriverTiming == 0)
              ? (isEs ? "TEMP." : "EARLY")
              : ((st.codriverTiming >= 2) ? (isEs ? "TARDE" : "LATE")
                                          : "NORM");
      snprintf(sub6, sizeof(sub6), "%.1fs (%s)", (double)cdSec, cdTag);
      snprintf(
          sub7, sizeof(sub7), "%s",
          clearArmed
              ? (isEs ? "PULSA OTRO TOQUE -> BORRA" : "TAP AGAIN TO WIPE ALL")
              : (isEs ? "BORRAR NOTAS ACTUALES" : "WIPE CURRENT NOTES"));

      const char *titles[8] = {
          hudTr(STR_RECCE_NEW_PASS, lang),
          isEs ? "DETECCIÓN AUTO" : "AUTO DETECT",
          hudTr(STR_RECCE_EXPORT, lang),
          isEs ? "INVERTIR 180°" : "REVERSE 180°",
          unifiedSf ? (isEs ? "BALIZA S/M" : "S/F FLAG")
                    : (isEs ? "BALIZA SALIDA" : "START FLAG"),
          isEs ? "BALIZA META" : "FINISH FLAG",
          isEs ? "RITMO COPILOTO" : "CO-DRV TIMING",
          clearArmed ? (isEs ? "CONFIRMAR BORRADO" : "CONFIRM CLEAR")
                     : (isEs ? "LIMPIAR SESIÓN" : "CLEAR STAGE")};
      const char *subs[8] = {
          sub0, sub1, "CSV + TXT + JEMBA + C.H", sub3, sub4, sub5, sub6, sub7};
      uint16_t bgs[8] = {
          COLOR_PANEL,
          COLOR_PANEL,
          COLOR_AMBER_BG,
          static_cast<uint16_t>(st.activeRecceReversed ? COLOR_PURPLE_FILL
                                                       : COLOR_PANEL),
          static_cast<uint16_t>(hasSt ? COLOR_EMERALD_FILL : COLOR_PANEL),
          static_cast<uint16_t>((!unifiedSf && hasFn) ? COLOR_AMBER_BG
                                                      : COLOR_PANEL),
          COLOR_PANEL,
          static_cast<uint16_t>(clearArmed ? COLOR_RED : COLOR_RED_BG)};
      uint16_t brds[8] = {
          COLOR_CYAN,
          static_cast<uint16_t>((st.recce.autoMode == 2) ? COLOR_CYAN
                                                         : COLOR_AMBER),
          COLOR_AMBER,
          static_cast<uint16_t>(st.activeRecceReversed ? COLOR_PURPLE
                                                       : COLOR_EMERALD),
          static_cast<uint16_t>(hasSt ? COLOR_EMERALD_BRIGHT : COLOR_AMBER),
          static_cast<uint16_t>(
              unifiedSf ? COLOR_BORDER : (hasFn ? COLOR_YELLOW : COLOR_CYAN)),
          COLOR_SKY,
          static_cast<uint16_t>(clearArmed ? COLOR_WHITE : COLOR_RED)};

      for (int idx = 0; idx < 8; idx++) {
        int r = idx / 2;
        int col = idx % 2;
        int bx = 8 + col * 298;
        int by = 48 + r * 86;
        bool foc = ((st.recce.toolFocusIdx % 8) == idx);
        c.fillRoundRect(bx, by, 286, 78, 7, bgs[idx]);
        c.drawRoundRect(bx, by, 286, 78, 7, foc ? COLOR_WHITE : brds[idx]);
        if (foc) {
          c.drawRoundRect(bx + 1, by + 1, 284, 76, 6, COLOR_WHITE);
        }
        hudDrawAaText(c, hudPickFitFont(FONT_UI_MD, titles[idx], 266),
                      titles[idx], bx + 143, by + 18, COLOR_WHITE, bgs[idx], 1);
        hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, subs[idx], 266), subs[idx],
                      bx + 143, by + 48,
                      (idx == 7 && clearArmed) ? COLOR_WHITE : COLOR_GRAY,
                      bgs[idx], 1);
      }
    }

    // 5. Shared 5-Slot Footer Bar (y=404..450): LIVE | NOTES | STAGES | TOOLS |
    // DRIVE >
    c.fillRect(0, 404, SCREEN_WIDTH, 46, COLOR_PANEL);
    c.drawFastHLine(0, 404, SCREEN_WIDTH, COLOR_BORDER);

    // Tab 0: LIVE (x=8..104)
    bool liveAct = (tab == RECCE_TAB_LIVE);
    uint16_t t0Bg = liveAct ? COLOR_EMERALD_FILL : COLOR_DARK_GRAY;
    c.fillRoundRect(8, 408, 96, 36, 6, t0Bg);
    c.drawRoundRect(8, 408, 96, 36, 6,
                    liveAct ? COLOR_EMERALD_BRIGHT : COLOR_BORDER);
    const char *t0Lbl = hudTr(STR_RECCE_TAB_LIVE, lang);
    hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, t0Lbl, 88), t0Lbl, 56, 420,
                  liveAct ? COLOR_WHITE : COLOR_GRAY, t0Bg, 1);

    // Tab 1: NOTES (N) (x=110..236)
    bool notesAct = (tab == RECCE_TAB_NOTES);
    uint16_t t1Bg = notesAct ? COLOR_CYAN : COLOR_DARK_GRAY;
    char t1Lbl[24];
    snprintf(t1Lbl, sizeof(t1Lbl), "%s (%u)", hudTr(STR_RECCE_TAB_NOTES, lang),
             (unsigned)liveNoteCnt);
    c.fillRoundRect(110, 408, 126, 36, 6, t1Bg);
    c.drawRoundRect(110, 408, 126, 36, 6,
                    notesAct ? COLOR_WHITE : COLOR_BORDER);
    hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, t1Lbl, 118), t1Lbl, 173, 420,
                  notesAct ? COLOR_BG : COLOR_WHITE, t1Bg, 1);

    // Tab 2: STAGES (M) (x=242..352)
    bool stgAct = (tab == RECCE_TAB_STAGES);
    uint16_t t2Bg = stgAct ? COLOR_PURPLE : COLOR_DARK_GRAY;
    char t2Lbl[24];
    snprintf(t2Lbl, sizeof(t2Lbl), "%s (%u)", isEs ? "ETAPAS" : "STAGES",
             (unsigned)liveSavedCnt);
    c.fillRoundRect(242, 408, 110, 36, 6, t2Bg);
    c.drawRoundRect(242, 408, 110, 36, 6, stgAct ? COLOR_WHITE : COLOR_BORDER);
    hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, t2Lbl, 102), t2Lbl, 297, 420,
                  stgAct ? COLOR_BG : COLOR_WHITE, t2Bg, 1);

    // Tab 3: TOOLS (x=358..458)
    bool toolsAct = (tab == RECCE_TAB_TOOLS);
    uint16_t t3Bg = toolsAct ? COLOR_AMBER : COLOR_DARK_GRAY;
    c.fillRoundRect(358, 408, 100, 36, 6, t3Bg);
    c.drawRoundRect(358, 408, 100, 36, 6,
                    toolsAct ? COLOR_WHITE : COLOR_BORDER);
    const char *t3Lbl = hudTr(STR_RECCE_TAB_TOOLS, lang);
    hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, t3Lbl, 92), t3Lbl, 408, 420,
                  toolsAct ? COLOR_BG : COLOR_GRAY, t3Bg, 1);

    // DRIVE > pill (x=466..592)
    const char *sdLbl = hudTr(STR_RECCE_SAVE_DRIVE, lang);
    c.fillRoundRect(466, 408, 126, 36, 6, COLOR_EMERALD_FILL);
    c.drawRoundRect(466, 408, 126, 36, 6, COLOR_EMERALD_BRIGHT);
    hudDrawAaText(c, hudPickFitFont(FONT_UI_SM, sdLbl, 118), sdLbl, 529, 420,
                  COLOR_WHITE, COLOR_EMERALD_FILL, 1);
  }

  bool handleTouch(int16_t tx, int16_t ty) {
    if (!S.recce.active)
      return false;

    // Header (y < 42): GNSS status (no-op) | VERIFY (450..529) | EXIT
    // (530..600)
    if (ty < 42) {
      clearArmed_.store(false, std::memory_order_relaxed);
      stageDelArmed_.store(false, std::memory_order_relaxed);
      disarmNoteDel();
      if (tx >= 530) {
        exitRecce();
        return true;
      }
      if (tx >= 450) {
        toggleVerifyMode();
        S.recce.activeTab = RECCE_TAB_LIVE;
        S.recce.editingNoteIdx = -1;
        return true;
      }
      return false;
    }

    // Shared Footer Bar (y >= 402): LIVE | NOTES | STAGES | TOOLS | DRIVE >
    if (ty >= 402) {
      clearArmed_.store(false, std::memory_order_relaxed);
      stageDelArmed_.store(false, std::memory_order_relaxed);
      disarmNoteDel();
      if (tx < 107) {
        S.recce.activeTab = RECCE_TAB_LIVE;
        return true;
      }
      if (tx < 239) {
        S.recce.activeTab = RECCE_TAB_NOTES;
        S.recce.editingNoteIdx = -1;
        return true;
      }
      if (tx < 355) {
        S.recce.activeTab = RECCE_TAB_STAGES;
        S.recce.editingNoteIdx = -1;
        requestRefreshSavedList();
        return true;
      }
      if (tx < 462) {
        S.recce.activeTab = RECCE_TAB_TOOLS;
        S.recce.editingNoteIdx = -1;
        return true;
      }
      saveAndDrive();
      return true;
    }

    if (S.recce.activeTab == RECCE_TAB_TOOLS) {
      stageDelArmed_.store(false, std::memory_order_relaxed);
      if (ty >= 46 && ty <= 394) {
        int r = constrain((ty - 48) / 86, 0, 3);
        int col = (tx >= 300) ? 1 : 0;
        executeToolAction((uint8_t)(r * 2 + col));
        return true;
      }
      return false;
    }

    clearArmed_.store(false, std::memory_order_relaxed);

    if (S.recce.activeTab == RECCE_TAB_STAGES) {
      uint8_t sc = savedCount_.load(std::memory_order_acquire);
      // Top bar (y=42..76): < | header | REFRESH | >
      if (ty >= 42 && ty <= 76) {
        stageDelArmed_.store(false, std::memory_order_relaxed);
        if (tx < 91) {
          selectStageDelta(-5);
        } else if (tx >= 509) {
          selectStageDelta(5);
        } else if (tx >= 400) {
          requestRefreshSavedList();
          showHudToast(S.uiLang == LANG_ES ? "ACTUALIZANDO ETAPAS"
                                           : "REFRESHING STAGES",
                       COLOR_CYAN, 750);
        }
        return true;
      }
      // 5 Saved stage rows (y=78..332)
      if (ty >= 78 && ty <= 332) {
        stageDelArmed_.store(false, std::memory_order_relaxed);
        if (sc > 0) {
          uint8_t selS =
              min<uint8_t>(S.recce.selectedStageIdx, (uint8_t)(sc - 1U));
          uint8_t pageStart = (uint8_t)((selS / 5U) * 5U);
          int r = constrain((ty - 80) / 50, 0, 4);
          uint8_t targetIdx = pageStart + (uint8_t)r;
          if (targetIdx < sc) {
            S.recce.selectedStageIdx = targetIdx;
            AudioEngine::instance().enqueueTone(1380, 18, 0.20f, 1, 0, false);
          }
        }
        return true;
      }
      // Bottom strip (y=334..398): LOAD | LOAD + VERIFY | DELETE
      if (ty >= 334 && ty <= 398) {
        if (sc == 0)
          return false;
        uint8_t selS =
            min<uint8_t>(S.recce.selectedStageIdx, (uint8_t)(sc - 1U));
        if (tx < 208) {
          stageDelArmed_.store(false, std::memory_order_relaxed);
          S.recce.verifyMode = false;
          S.recce.activeTab = RECCE_TAB_NOTES;
          requestLoadSavedRecce(selS);
        } else if (tx < 428) {
          stageDelArmed_.store(false, std::memory_order_relaxed);
          S.recce.verifyMode = true;
          S.recce.activeTab = RECCE_TAB_LIVE;
          S.distMeters = 0.0f;
          S.elapsedSec = 0.0f;
          requestLoadSavedRecce(selS);
        } else {
          triggerSelectedStageDeleteStep();
        }
        return true;
      }
      return false;
    }

    stageDelArmed_.store(false, std::memory_order_relaxed);

    if (S.recce.activeTab == RECCE_TAB_NOTES) {
      uint16_t nc = noteCount_.load(std::memory_order_acquire);
      // Top bar (y=42..76): < | info | GPS (346..421) | DEL (422..499) | >
      if (ty >= 42 && ty <= 76) {
        if (tx < 95) {
          selectNoteDelta(-5);
          return true;
        }
        if (tx >= 500) {
          selectNoteDelta(5);
          return true;
        }
        if (tx >= 422) {
          triggerSelectedNoteDeleteStep();
          return true;
        }
        if (tx >= 346) {
          disarmNoteDel();
          resnapSelectedNoteToGps();
          return true;
        }
        return true;
      }
      // 5 Note rows (y=78..332)
      if (ty >= 78 && ty <= 332) {
        disarmNoteDel();
        if (nc > 0) {
          uint16_t selIdx =
              std::min<uint16_t>(S.recce.selectedNoteIdx, (uint16_t)(nc - 1));
          uint16_t pageStart = (uint16_t)((selIdx / 5U) * 5U);
          int r = constrain((ty - 80) / 50, 0, 4);
          uint16_t targetIdx = pageStart + (uint16_t)r;
          if (targetIdx < nc) {
            S.recce.selectedNoteIdx = (uint8_t)targetIdx;
            AudioEngine::instance().enqueueTone(1380, 18, 0.20f, 1, 0, false);
          }
        }
        return true;
      }
      // Bottom 6-button strip (y=334..398): -25m | -10m | +10m | +25m | EDIT |
      // PLAY
      if (ty >= 334 && ty <= 398) {
        disarmNoteDel();
        if (tx < 101) {
          nudgeSelectedNote(-25);
        } else if (tx < 197) {
          nudgeSelectedNote(-10);
        } else if (tx < 293) {
          nudgeSelectedNote(10);
        } else if (tx < 389) {
          nudgeSelectedNote(25);
        } else if (tx < 491) {
          beginEditSelectedNote();
        } else {
          playSelectedNote();
        }
        return true;
      }
      return false;
    }

    // RECCE_TAB_LIVE
    if (S.recce.verifyMode) {
      // Bottom Strip (y=336..398): -10m | +10m | PLAY | NEXT | +MARK
      if (ty >= 336 && ty <= 398) {
        if (tx < 115) {
          nudgeSelectedNote(-10);
        } else if (tx < 225) {
          nudgeSelectedNote(10);
        } else if (tx < 357) {
          playSelectedNote();
        } else if (tx < 477) {
          selectNoteDelta(1);
          playSelectedNote();
        } else {
          commitManualNote();
        }
        return true;
      }
      // Tap Left Call Card -> PLAY active note
      if (ty >= 44 && ty < 336 && tx < 348) {
        playSelectedNote();
        return true;
      }
      return false;
    }

    // Capture Mode Touch Hitboxes:
    // Row 1 (y=42..96): 6 Big Direction Tiles (8 + i*98, w=94)
    if (ty >= 42 && ty <= 96) {
      const char *dirVals[6] = {"L", "R", "HP_L", "HP_R", "CHICANE", "FEAT"};
      int idx = constrain((tx - 8) / 98, 0, 5);
      strncpy(S.recce.draftDir, dirVals[idx], sizeof(S.recce.draftDir) - 1);
      S.recce.draftDir[sizeof(S.recce.draftDir) - 1] = '\0';
      if (isNoGradeDir(dirVals[idx])) {
        S.recce.draftGrade = 0;
      } else if (S.recce.draftGrade == 0) {
        S.recce.draftGrade = 4;
      }
      assistReady_ = false;
      AudioEngine::instance().enqueueTone(1520, 16, 0.20f, 1, 0, false);
      return true;
    }
    // Row 2 (y=97..151): 6 Big Grade Pads (8 + (g-1)*98, w=94)
    if (ty >= 97 && ty <= 151) {
      int g = constrain(1 + (tx - 8) / 98, 1, 6);
      if (strcmp(S.recce.draftDir, "FEAT") == 0) {
        strncpy(S.recce.draftDir, "L", sizeof(S.recce.draftDir) - 1);
      }
      if (!isNoGradeDir(S.recce.draftDir)) {
        S.recce.draftGrade = (uint8_t)g;
        assistReady_ = false;
        AudioEngine::instance().enqueueTone(1200 + g * 95, 16, 0.22f, 1, 0,
                                            false);
      }
      return true;
    }
    // Row 3 (y=152..188): Draft / +Last pill (x >= 470)
    if (ty >= 152 && ty <= 188) {
      if (tx >= 470) {
        if (S.recce.editingNoteIdx >= 0) {
          cancelEditNote();
        } else {
          toggleAppendLastMode();
        }
        return true;
      }
      return false;
    }
    // Row 4 (y=189..223): 4 Modifier Page Tabs
    if (ty >= 189 && ty <= 223) {
      S.recce.modPage = (uint8_t)constrain((tx - 8) / 147, 0, 3);
      return true;
    }
    // Row 5 (y=224..336): 2x4 Touch Modifier Grid
    if (ty >= 224 && ty <= 336) {
      int row = (ty >= 280) ? 1 : 0;
      int col = constrain((tx - 8) / 147, 0, 3);
      uint8_t chipIdx = (uint8_t)(row * 4 + col);
      const bool useAppendLast =
          (S.recce.editingNoteIdx < 0 && S.recce.appendLastMode &&
           noteCount_.load(std::memory_order_acquire) > 0);
      if (useAppendLast) {
        appendModToLastNote(chipIdx);
      } else {
        toggleModChip(chipIdx);
      }
      return true;
    }
    // Row 6 (y=338..398): MARK NOTE (x<256) | UNDO (256..378) | NOTES/Progress
    // (x>=378)
    if (ty >= 338 && ty <= 398) {
      if (tx < 256) {
        commitManualNote();
      } else if (tx < 378) {
        undoLastNote();
      } else {
        S.recce.activeTab = RECCE_TAB_NOTES;
        S.recce.editingNoteIdx = -1;
      }
      return true;
    }
    return false;
  }

  bool consumePendingExport() {
    return pendingExport_.exchange(false, std::memory_order_acq_rel);
  }

  void requestRefreshSavedList() {
    pendingRefreshList_.store(true, std::memory_order_release);
  }

  void requestLoadSavedRecce(uint8_t idx) {
    pendingLoadIdx_.store((int16_t)idx, std::memory_order_release);
  }

  void requestDeleteSavedRecce(uint8_t idx) {
    pendingDeleteIdx_.store((int16_t)idx, std::memory_order_release);
  }

  void requestLoadGhostForStage(const char *stageName) {
    if (!stageName || !stageName[0])
      return;
    char slug[16] = "";
    hud_pure::sanitizeFileSlug(stageName, slug, sizeof(slug), 12);
    if (!slug[0])
      snprintf(slug, sizeof(slug), "STAGE");
    if (ghostMux_ && xSemaphoreTake(ghostMux_, pdMS_TO_TICKS(15)) == pdTRUE) {
      snprintf(pendingGhostSlug_, sizeof(pendingGhostSlug_), "%s", slug);
      xSemaphoreGive(ghostMux_);
      pendingGhostLoad_.store(true, std::memory_order_release);
    }
  }

  uint8_t savedCount() const {
    return savedCount_.load(std::memory_order_acquire);
  }

  RecceFileEntry savedEntry(uint8_t idx) const {
    RecceFileEntry out = {};
    if (!savedList_ || idx >= MAX_SAVED_RECCES) {
      return out;
    }
    if (lockNotes(20)) {
      if (idx < savedCount_.load(std::memory_order_acquire)) {
        out = savedList_[idx];
      }
      unlockNotes();
    }
    return out;
  }

  static bool recceMatchesStage(const RecceFileEntry &e, const char *stageId,
                                const char *stageName) {
    if (stageId && stageId[0] && e.stageId[0] &&
        strcasecmp(e.stageId, stageId) == 0) {
      return true;
    }
    if (stageName && stageName[0] && e.displayName[0]) {
      char s1[16] = "", s2[16] = "";
      hud_pure::sanitizeFileSlug(stageName, s1, sizeof(s1), 12);
      hud_pure::sanitizeFileSlug(e.displayName, s2, sizeof(s2), 12);
      if (s1[0] && s2[0] && strcasecmp(s1, s2) == 0)
        return true;
    }
    return false;
  }

  bool findLinkedRecceSummary(const char *stageId, const char *stageName,
                              uint16_t &outNotes, uint8_t &outPass,
                              uint8_t &outCount) const {
    outNotes = 0;
    outPass = 0;
    outCount = 0;
    if (!savedList_)
      return false;
    bool found = false;
    if (lockNotes(15)) {
      const uint8_t sc = savedCount_.load(std::memory_order_acquire);
      for (uint8_t i = 0; i < sc && i < MAX_SAVED_RECCES; i++) {
        if (recceMatchesStage(savedList_[i], stageId, stageName)) {
          outCount++;
          if (!found || savedList_[i].passNum >= outPass) {
            outPass = savedList_[i].passNum;
            outNotes = savedList_[i].noteCount;
            found = true;
          }
        }
      }
      unlockNotes();
    }
    return found;
  }

  bool consumePendingLinkedStageId(char *outId, size_t cap) {
    if (!pendingLinkedStageReady_.exchange(false, std::memory_order_acq_rel))
      return false;
    if (!outId || cap == 0)
      return false;
    outId[0] = '\0';
    if (lockNotes(20)) {
      strlcpy(outId, pendingLinkedStageId_, cap);
      pendingLinkedStageId_[0] = '\0';
      unlockNotes();
    }
    return outId[0] != '\0';
  }

  bool reverseStageNotes() {
    if (!notes_)
      return false;
    const StageDef stDef = hudResolveStage(S);
    bool flipped = false;
    if (lockNotes(50)) {
      uint16_t nc = noteCount_.load(std::memory_order_relaxed);
      if (nc > 0) {
        uint32_t totalM =
            (uint32_t)lroundf(max(0.0f, stDef.lengthKm * 1000.0f));
        if (notes_[nc - 1].distM + 60U > totalM) {
          totalM = notes_[nc - 1].distM + 60U;
        }
        for (uint16_t i = 0; i < nc / 2U; i++) {
          RecceNote tmp = notes_[i];
          notes_[i] = notes_[nc - 1U - i];
          notes_[nc - 1U - i] = tmp;
        }
        for (uint16_t i = 0; i < nc; i++) {
          char dOut[8], mOut[64];
          notes_[i].distM =
              (totalM > notes_[i].distM) ? (totalM - notes_[i].distM) : 0U;
          hud_pure::flipRecceDir(notes_[i].dir, dOut, sizeof(dOut));
          snprintf(notes_[i].dir, sizeof(notes_[i].dir), "%s", dOut);
          hud_pure::flipRecceMods(notes_[i].mods, mOut, sizeof(mOut));
          snprintf(notes_[i].mods, sizeof(notes_[i].mods), "%s", mOut);
          notes_[i].spoken = false;
        }
        sortNotesByDistLocked();
        flipped = true;
      }
      unlockNotes();
    }
    if (!flipped) {
      showHudToast(S.uiLang == LANG_ES ? "SIN NOTAS PARA INVERTIR"
                                       : "NO NOTES TO REVERSE",
                   COLOR_AMBER, 1000);
      return false;
    }
    const uint8_t stIdx = (S.stageIdx < STAGE_COUNT) ? S.stageIdx : 0;
    if (stIdx == 0 && S.freeGateSeparated && S.customGateValid[0] &&
        S.customFinValid[0]) {
      const double tLat = S.customLat[0], tLon = S.customLon[0];
      S.customLat[0] = S.customFinLat[0];
      S.customLon[0] = S.customFinLon[0];
      S.customFinLat[0] = tLat;
      S.customFinLon[0] = tLon;
    }
    S.activeRecceReversed = !S.activeRecceReversed;
    ghostClearRef(false);
    S.activePacenoteIdx = 0;
    S.lastSpokenNoteIdx = 255;
    S.recce.selectedNoteIdx = 0;
    S.recce.editingNoteIdx = -1;
    unsavedDirty_.store(true, std::memory_order_relaxed);
    S.recce.notesRevision++;
    AudioEngine::instance().enqueueTone(1480, 35, 0.28f, 2, 30, false);
    showHudToast(S.uiLang == LANG_ES ? "TRAMO INVERTIDO (180°)"
                                     : "STAGE REVERSED (180°)",
                 COLOR_PURPLE, 1200);
    return true;
  }

  void ghostClearRef(bool acquireDataLock = false) {
    pendingGhostLoad_.store(false, std::memory_order_release);
    pendingGhostSave_.store(false, std::memory_order_release);
    ghostRefValid_.store(false, std::memory_order_release);
    if (ghostMux_ && xSemaphoreTake(ghostMux_, pdMS_TO_TICKS(15)) == pdTRUE) {
      if (ghostRefBins_) {
        memset(ghostRefBins_, 0, hud_pure::MAX_STAGE_GHOST_BINS * sizeof(float));
      }
      ghostRefCount_ = 0;
      ghostRefTotalSec_ = 0.0f;
      pendingGhostSlug_[0] = '\0';
      xSemaphoreGive(ghostMux_);
    }
    auto clearHudFields = [&]() {
      S.rallyGhostLoaded = false;
      S.rallyGhostTotalSec = 0.0f;
    };
    if (acquireDataLock) {
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(40)) == pdTRUE) {
        clearHudFields();
        xSemaphoreGive(xDataMutex);
      }
    } else {
      clearHudFields();
    }
  }

  void ghostResetRun() {
    if (!ghostCurBins_)
      return;
    if (ghostMux_ && xSemaphoreTake(ghostMux_, pdMS_TO_TICKS(10)) == pdTRUE) {
      memset(ghostCurBins_, 0, hud_pure::MAX_STAGE_GHOST_BINS * sizeof(float));
      ghostCurCount_ = 0;
      ghostCurLastBin_ = 0;
      ghostCurLastT_ = 0.0f;
      xSemaphoreGive(ghostMux_);
    }
  }

  void ghostRecordSample(float distM, float elapsedSec) {
    if (!ghostCurBins_ || !isfinite(distM) || !isfinite(elapsedSec) ||
        distM < 0.0f || elapsedSec < 0.0f)
      return;
    const float rawBin = distM / hud_pure::STAGE_GHOST_STEP_M;
    uint16_t bin = (rawBin >= (float)(hud_pure::MAX_STAGE_GHOST_BINS - 1U))
                       ? (uint16_t)(hud_pure::MAX_STAGE_GHOST_BINS - 1U)
                       : (uint16_t)rawBin;
    if (ghostMux_ && xSemaphoreTake(ghostMux_, pdMS_TO_TICKS(4)) == pdTRUE) {
      if (bin == 0) {
        ghostCurBins_[0] = 0.0f;
        if (ghostCurCount_ == 0)
          ghostCurCount_ = 1;
      } else if (bin > ghostCurLastBin_) {
        const uint16_t span = bin - ghostCurLastBin_;
        for (uint16_t b = ghostCurLastBin_ + 1U; b <= bin; b++) {
          float f = (float)(b - ghostCurLastBin_) / (float)span;
          ghostCurBins_[b] = ghostCurLastT_ + (elapsedSec - ghostCurLastT_) * f;
        }
        ghostCurLastBin_ = bin;
        ghostCurLastT_ = elapsedSec;
        if (bin + 1U > ghostCurCount_)
          ghostCurCount_ = bin + 1U;
      }
      xSemaphoreGive(ghostMux_);
    }
  }

  bool ghostEvalDelta(float distM, float elapsedSec, float &outDeltaSec) const {
    if (!ghostRefBins_ || !ghostRefValid_.load(std::memory_order_acquire))
      return false;
    bool ok = false;
    if (ghostMux_ && xSemaphoreTake(ghostMux_, pdMS_TO_TICKS(4)) == pdTRUE) {
      ok = hud_pure::evalStageGhostDelta(
          distM, elapsedSec, ghostRefBins_, ghostRefCount_,
          hud_pure::STAGE_GHOST_STEP_M, outDeltaSec);
      xSemaphoreGive(ghostMux_);
    }
    return ok;
  }

  bool ghostGetTimeAtDist(float distM, float &outSec) const {
    if (!ghostRefBins_ || !ghostRefValid_.load(std::memory_order_acquire))
      return false;
    float dummyDelta = 0.0f;
    bool ok = false;
    if (ghostMux_ && xSemaphoreTake(ghostMux_, pdMS_TO_TICKS(4)) == pdTRUE) {
      if (hud_pure::evalStageGhostDelta(
              distM, 0.0f, ghostRefBins_, ghostRefCount_,
              hud_pure::STAGE_GHOST_STEP_M, dummyDelta)) {
        outSec = -dummyDelta;
        ok = (outSec > 0.0f);
      }
      xSemaphoreGive(ghostMux_);
    }
    return ok;
  }

  void ghostFinishRun(const char *stageName, float totalSec, float totalDistM) {
    if (!ghostCurBins_ || !ghostRefBins_ || totalSec <= 2.0f ||
        totalDistM < 150.0f)
      return;
    ghostRecordSample(totalDistM, totalSec);
    if (ghostMux_ && xSemaphoreTake(ghostMux_, pdMS_TO_TICKS(20)) == pdTRUE) {
      if (ghostCurCount_ >= 4 &&
          (!ghostRefValid_.load(std::memory_order_relaxed) ||
           totalSec < ghostRefTotalSec_)) {
        memcpy(ghostRefBins_, ghostCurBins_, ghostCurCount_ * sizeof(float));
        ghostRefCount_ = ghostCurCount_;
        ghostRefTotalSec_ = totalSec;
        ghostRefValid_.store(true, std::memory_order_release);
        S.rallyGhostLoaded = true;
        S.rallyGhostTotalSec = totalSec;
        char slug[16] = "";
        hud_pure::sanitizeFileSlug(stageName ? stageName : "STAGE", slug,
                                   sizeof(slug), 12);
        if (!slug[0])
          snprintf(slug, sizeof(slug), "STAGE");
        snprintf(pendingGhostSlug_, sizeof(pendingGhostSlug_), "%s", slug);
        pendingGhostSaveTotalSec_ = totalSec;
        pendingGhostSave_.store(true, std::memory_order_release);
      }
      xSemaphoreGive(ghostMux_);
    }
  }

  bool hasGhostRef() const {
    return ghostRefValid_.load(std::memory_order_acquire);
  }

  float ghostRefTotalSec() const { return ghostRefTotalSec_; }

  void processPendingFsOps(const std::atomic<bool> *abortFlag = nullptr) {
    auto shouldAbort = [&]() -> bool {
      return abortFlag && abortFlag->load(std::memory_order_acquire);
    };
    if (!S.littleFsOk || !xSdMutex || shouldAbort())
      return;
    const bool doRefresh =
        pendingRefreshList_.exchange(false, std::memory_order_acq_rel);
    const int16_t delIdx =
        pendingDeleteIdx_.exchange(-1, std::memory_order_acq_rel);
    const int16_t loadIdx =
        pendingLoadIdx_.exchange(-1, std::memory_order_acq_rel);
    const bool doGhostLoad =
        pendingGhostLoad_.exchange(false, std::memory_order_acq_rel);
    const bool doGhostSave =
        pendingGhostSave_.exchange(false, std::memory_order_acq_rel);
    if (!doRefresh && delIdx < 0 && loadIdx < 0 && !doGhostLoad && !doGhostSave)
      return;
    auto rearmAll = [&](bool r, int16_t d, int16_t l, bool gl, bool gs) {
      if (r)
        pendingRefreshList_.store(true, std::memory_order_release);
      if (d >= 0)
        pendingDeleteIdx_.store(d, std::memory_order_release);
      if (l >= 0)
        pendingLoadIdx_.store(l, std::memory_order_release);
      if (gl)
        pendingGhostLoad_.store(true, std::memory_order_release);
      if (gs)
        pendingGhostSave_.store(true, std::memory_order_release);
    };
    if (shouldAbort() ||
        xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(200)) != pdTRUE) {
      rearmAll(doRefresh, delIdx, loadIdx, doGhostLoad, doGhostSave);
      return;
    }
    if (!LittleFS.exists("/recce"))
      LittleFS.mkdir("/recce");

    if (shouldAbort()) {
      xSemaphoreGive(xSdMutex);
      rearmAll(doRefresh, delIdx, loadIdx, doGhostLoad, doGhostSave);
      return;
    }
    if (doRefresh) {
      scanSavedListLocked();
    }
    if (shouldAbort()) {
      xSemaphoreGive(xSdMutex);
      rearmAll(false, delIdx, loadIdx, doGhostLoad, doGhostSave);
      return;
    }
    char deletedRecceFile[48] = "";
    if (delIdx >= 0) {
      deleteSavedRecceLocked((uint8_t)delIdx, deletedRecceFile,
                             sizeof(deletedRecceFile));
    }
    if (shouldAbort()) {
      xSemaphoreGive(xSdMutex);
      rearmAll(false, -1, loadIdx, doGhostLoad, doGhostSave);
      return;
    }
    LoadedRecceApply loadedApply = {};
    if (loadIdx >= 0) {
      loadSavedRecceLocked((uint8_t)loadIdx, loadedApply);
    }
    if (shouldAbort()) {
      xSemaphoreGive(xSdMutex);
      rearmAll(false, -1, -1, doGhostLoad, doGhostSave);
      return;
    }
    bool ghostApplyValid = false;
    bool ghostLoadedVal = false;
    float ghostTotalSecVal = 0.0f;
    if (doGhostLoad || doGhostSave) {
      char gSlug[16] = "";
      bool gotSlug = false;
      if (ghostMux_ && xSemaphoreTake(ghostMux_, pdMS_TO_TICKS(15)) == pdTRUE) {
        snprintf(gSlug, sizeof(gSlug), "%s", pendingGhostSlug_);
        xSemaphoreGive(ghostMux_);
        gotSlug = true;
      }
      if (!gotSlug) {
        if (doGhostLoad)
          pendingGhostLoad_.store(true, std::memory_order_release);
        if (doGhostSave)
          pendingGhostSave_.store(true, std::memory_order_release);
      } else if (gSlug[0]) {
        if (doGhostSave) {
          saveGhostForSlugLocked(gSlug);
        } else {
          loadGhostForSlugLocked(gSlug, ghostLoadedVal, ghostTotalSecVal);
          ghostApplyValid = true;
        }
      }
    }
    xSemaphoreGive(xSdMutex);

    // Apply all HUDState mutations under xDataMutex ONLY AFTER releasing
    // xSdMutex (prevents xSdMutex -> xDataMutex lock-order inversion)
    if (deletedRecceFile[0]) {
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(40)) == pdTRUE) {
        if (strcmp(S.activeRecceFile, deletedRecceFile) == 0) {
          S.activeRecceFile[0] = '\0';
          S.activeRecceName[0] = '\0';
          ghostClearRef(false);
        }
        xSemaphoreGive(xDataMutex);
      }
      showHudToast(S.uiLang == LANG_ES ? "RECCE BORRADO" : "RECCE DELETED",
                   COLOR_AMBER, 1100);
    }
    if (loadedApply.ok) {
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(60)) == pdTRUE) {
        if (S.runState == STATE_RUNNING ||
            S.runState == STATE_STAGING_COUNTDOWN) {
          stopActiveStageRunLocked(nullptr, false);
        }
        S.rallyGhostLoaded = loadedApply.ghostLoaded;
        S.rallyGhostTotalSec = loadedApply.ghostTotalSec;
        S.stageIdx = 0;
        S.freeStageType = TYPE_RALLY;
        S.recce.noteCount = loadedApply.loadedCnt;
        S.recce.passNum = loadedApply.entry.passNum;
        S.recce.selectedNoteIdx = 0;
        S.recce.editingNoteIdx = -1;
        S.recce.notesRevision++;
        S.activePacenoteIdx = 0;
        S.lastSpokenNoteIdx = 255;
        snprintf(S.activeTrackName, sizeof(S.activeTrackName), "%.*s",
                 (int)(sizeof(S.activeTrackName) - 1),
                 loadedApply.entry.displayName);
        snprintf(S.activeRecceFile, sizeof(S.activeRecceFile), "%s",
                 loadedApply.entry.filename);
        snprintf(S.activeRecceName, sizeof(S.activeRecceName), "%s",
                 loadedApply.entry.displayName);
        S.activeRecceReversed = false;
        S.activeTrackLenKm =
            (loadedApply.entry.lengthKm > 0.05f)
                ? loadedApply.entry.lengthKm
                : ((float)(loadedApply.lastDistM + 100U) / 1000.0f);
        if (loadedApply.entry.hasStGate &&
            !hud_pure::isNullIslandCoord(loadedApply.entry.stLat,
                                         loadedApply.entry.stLon)) {
          S.customGateValid[0] = true;
          S.customLat[0] = loadedApply.entry.stLat;
          S.customLon[0] = loadedApply.entry.stLon;
          S.freeGateSeparated = loadedApply.entry.sepGates;
          if (loadedApply.entry.hasFnGate &&
              !hud_pure::isNullIslandCoord(loadedApply.entry.fnLat,
                                           loadedApply.entry.fnLon)) {
            S.customFinValid[0] = true;
            S.customFinLat[0] = loadedApply.entry.fnLat;
            S.customFinLon[0] = loadedApply.entry.fnLon;
          } else {
            S.customFinValid[0] = false;
          }
        }
        xSemaphoreGive(xDataMutex);
      }
      char msg[44];
      snprintf(msg, sizeof(msg), "%s · %uN", loadedApply.entry.displayName,
               (unsigned)loadedApply.loadedCnt);
      showHudToast(msg, COLOR_EMERALD, 1400);
      AudioEngine::instance().enqueueTone(1680, 45, 0.28f, 2, 30, false);
    }
    if (ghostApplyValid) {
      if (xDataMutex &&
          xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(30)) == pdTRUE) {
        S.rallyGhostLoaded = ghostLoadedVal;
        S.rallyGhostTotalSec = ghostTotalSecVal;
        xSemaphoreGive(xDataMutex);
      }
    }
  }

  void resetSpokenFlags() {
    if (!notes_)
      return;
    if (lockNotes(30)) {
      uint16_t nc = noteCount_.load(std::memory_order_relaxed);
      for (uint16_t i = 0; i < nc; i++) {
        notes_[i].spoken = false;
      }
      unlockNotes();
    }
  }

  void markNoteSpoken(uint16_t idx) {
    if (lockNotes(20)) {
      uint16_t nc = noteCount_.load(std::memory_order_relaxed);
      if (notes_ && idx < nc)
        notes_[idx].spoken = true;
      unlockNotes();
    }
  }

  uint16_t copyNotesSnapshot(RecceNote *dst, uint16_t maxCnt) const {
    if (!notes_ || !dst || maxCnt == 0)
      return 0;
    uint16_t copied = 0;
    if (lockNotes(20)) {
      uint16_t nc = noteCount_.load(std::memory_order_acquire);
      copied = (nc < maxCnt) ? nc : maxCnt;
      if (copied > 0) {
        memcpy(dst, notes_, (size_t)copied * sizeof(RecceNote));
      }
      unlockNotes();
    }
    return copied;
  }

  bool copyNoteAt(uint16_t idx, RecceNote &out) const {
    if (!notes_)
      return false;
    bool ok = false;
    if (lockNotes(20)) {
      uint16_t nc = noteCount_.load(std::memory_order_acquire);
      if (idx < nc) {
        out = notes_[idx];
        ok = true;
      }
      unlockNotes();
    }
    return ok;
  }

  bool copyNotePair(uint16_t idx, RecceNote &outCur, bool &outHasNext,
                    RecceNote &outNext, uint16_t *outCount = nullptr) const {
    outHasNext = false;
    if (outCount)
      *outCount = 0;
    if (!notes_)
      return false;
    bool ok = false;
    if (lockNotes(10)) {
      const uint16_t nc = noteCount_.load(std::memory_order_acquire);
      if (outCount)
        *outCount = nc;
      if (nc > 0) {
        const uint16_t safeIdx = (idx < nc) ? idx : (uint16_t)(nc - 1U);
        outCur = notes_[safeIdx];
        if ((uint16_t)(safeIdx + 1U) < nc) {
          outNext = notes_[safeIdx + 1U];
          outHasNext = true;
        }
        ok = true;
      }
      unlockNotes();
    }
    return ok;
  }

  uint16_t getNoteCount() const {
    return noteCount_.load(std::memory_order_acquire);
  }
  uint16_t getCrumbCount() const {
    return crumbCount_.load(std::memory_order_acquire);
  }
  const RecceNote *getNotes() const { return notes_; }
  bool isClearArmed() const {
    return clearArmed_.load(std::memory_order_acquire);
  }
  bool isStageDelArmed() const {
    return stageDelArmed_.load(std::memory_order_acquire);
  }
  bool isNoteDelArmed(uint32_t nowMs = millis()) const {
    const uint32_t untilMs =
        noteDelConfirmUntilMs_.load(std::memory_order_acquire);
    return (untilMs != 0UL) && ((int32_t)(nowMs - untilMs) < 0);
  }
  void disarmNoteDel() {
    noteDelConfirmUntilMs_.store(0UL, std::memory_order_relaxed);
    noteDelConfirmIdx_.store(-1, std::memory_order_relaxed);
  }
  bool isUnsavedDirty() const {
    return unsavedDirty_.load(std::memory_order_acquire);
  }

  // Auto-populate Recce Auto-Pilot pacenotes directly from an open-loop custom
  // stage polyline using Centripetal Catmull-Rom spline smoothing + Gaussian-
  // filtered heading-rate curvature + hysteresis + integrated turn-angle
  // grading. Optionally saves /recce/T4S3_<SLUG>_P1_PN.csv & _META.ini.
  uint16_t autoPopulateFromStagePath(const TrackGateSpec &spec,
                                     const TrackShapePt *pts, uint16_t count,
                                     bool saveToFlash = false) {
    if (!notes_ || !pts || count < 4)
      return 0;

    const double lat0 = (double)pts[0].lat;
    const double lon0 = (double)pts[0].lon;
    const float cosLat = fmaxf(0.15f, cosf((float)(lat0 * DEG_TO_RAD)));

    struct XY {
      float x;
      float y;
    };
    struct ResampPt {
      double lat;
      double lon;
      float xM;
      float yM;
      float distM;
    };
    struct Seg {
      uint16_t s;
      uint16_t e;
      int8_t sign;
    };

    static constexpr size_t MAX_RESAMP = 4096;
    static constexpr size_t MAX_DENSE = 8192;
    auto allocBuf = [](size_t bytes) -> void * {
      void *p = ps_malloc(bytes);
      return p ? p : malloc(bytes);
    };
    auto allocPsramOnly = [](size_t bytes) -> void * {
      return ps_malloc(bytes);
    };
    auto callocBuf = [](size_t n, size_t sz) -> void * {
      void *p = ps_calloc(n, sz);
      return p ? p : calloc(n, sz);
    };

    XY *clean = (XY *)allocBuf((size_t)count * sizeof(XY));
    XY *dense = (XY *)allocPsramOnly(MAX_DENSE * sizeof(XY));
    float *denseCum = (float *)allocPsramOnly(MAX_DENSE * sizeof(float));
    ResampPt *rs = (ResampPt *)allocPsramOnly(MAX_RESAMP * sizeof(ResampPt));
    float *hdg = (float *)allocPsramOnly(MAX_RESAMP * sizeof(float));
    float *rawK = (float *)allocPsramOnly(MAX_RESAMP * sizeof(float));
    float *smK = (float *)allocPsramOnly(MAX_RESAMP * sizeof(float));
    RecceNote *tmpNotes = (RecceNote *)callocBuf(MAX_NOTES, sizeof(RecceNote));
    if (!clean || !dense || !denseCum || !rs || !hdg || !rawK || !smK ||
        !tmpNotes) {
      free(clean);
      free(dense);
      free(denseCum);
      free(rs);
      free(hdg);
      free(rawK);
      free(smK);
      free(tmpNotes);
      return 0;
    }

    // 1. Project to local ENU (meters) and drop near-duplicate points
    size_t n = 0;
    for (uint16_t i = 0; i < count; i++) {
      const float x = (float)(((double)pts[i].lon - lon0) * 111319.9 * cosLat);
      const float y = (float)(((double)pts[i].lat - lat0) * 110540.0);
      if (n == 0 || hypotf(x - clean[n - 1].x, y - clean[n - 1].y) >= 0.5f) {
        clean[n++] = {x, y};
      }
    }
    if (n < 3) {
      free(clean);
      free(dense);
      free(denseCum);
      free(rs);
      free(hdg);
      free(rawK);
      free(smK);
      free(tmpNotes);
      return 0;
    }

    float polyLen = 0.0f;
    for (size_t i = 1; i < n; i++) {
      polyLen +=
          hypotf(clean[i].x - clean[i - 1].x, clean[i].y - clean[i - 1].y);
    }
    const float stepM = fmaxf(2.0f, polyLen / 3800.0f);

    // 2. Centripetal Catmull-Rom spline (alpha=0.5) removes polygonal RDP kinks
    size_t dCnt = 0;
    dense[dCnt++] = clean[0];
    for (size_t i = 0; i + 1 < n && dCnt < MAX_DENSE; i++) {
      if ((i & 31U) == 0)
        recceFeedWdt();
      const XY p0 = (i > 0) ? clean[i - 1]
                            : XY{2.0f * clean[0].x - clean[1].x,
                                 2.0f * clean[0].y - clean[1].y};
      const XY p1 = clean[i];
      const XY p2 = clean[i + 1];
      const XY p3 = (i + 2 < n) ? clean[i + 2]
                                : XY{2.0f * clean[n - 1].x - clean[n - 2].x,
                                     2.0f * clean[n - 1].y - clean[n - 2].y};
      const float t0 = 0.0f;
      const float t1 =
          t0 + fmaxf(1e-3f, sqrtf(hypotf(p1.x - p0.x, p1.y - p0.y)));
      const float t2 =
          t1 + fmaxf(1e-3f, sqrtf(hypotf(p2.x - p1.x, p2.y - p1.y)));
      const float t3 =
          t2 + fmaxf(1e-3f, sqrtf(hypotf(p3.x - p2.x, p3.y - p2.y)));
      const float segLen = hypotf(p2.x - p1.x, p2.y - p1.y);
      const int sub = constrain((int)ceilf(segLen / stepM), 2, 48);
      for (int s = 1; s <= sub && dCnt < MAX_DENSE; s++) {
        const float u = t1 + (t2 - t1) * ((float)s / (float)sub);
        const float w01 = (u - t0) / fmaxf(1e-6f, t1 - t0);
        const float w12 = (u - t1) / fmaxf(1e-6f, t2 - t1);
        const float w23 = (u - t2) / fmaxf(1e-6f, t3 - t2);
        const float a1x = p0.x + (p1.x - p0.x) * w01;
        const float a1y = p0.y + (p1.y - p0.y) * w01;
        const float a2x = p1.x + (p2.x - p1.x) * w12;
        const float a2y = p1.y + (p2.y - p1.y) * w12;
        const float a3x = p2.x + (p3.x - p2.x) * w23;
        const float a3y = p2.y + (p3.y - p2.y) * w23;
        const float w02 = (u - t0) / fmaxf(1e-6f, t2 - t0);
        const float w13 = (u - t1) / fmaxf(1e-6f, t3 - t1);
        const float b1x = a1x + (a2x - a1x) * w02;
        const float b1y = a1y + (a2y - a1y) * w02;
        const float b2x = a2x + (a3x - a2x) * w13;
        const float b2y = a2y + (a3y - a2y) * w13;
        dense[dCnt++] = {b1x + (b2x - b1x) * w12, b1y + (b2y - b1y) * w12};
      }
    }

    // 3. Uniform arc-length resampling
    denseCum[0] = 0.0f;
    for (size_t i = 1; i < dCnt; i++) {
      if ((i & 255U) == 0)
        recceFeedWdt();
      denseCum[i] = denseCum[i - 1] + hypotf(dense[i].x - dense[i - 1].x,
                                             dense[i].y - dense[i - 1].y);
    }
    const float totalLenM =
        (dCnt > 0) ? denseCum[dCnt - 1] : (spec.lengthKm * 1000.0f);

    size_t rCnt = 0;
    size_t dj = 0;
    for (float s = 0.0f; s <= totalLenM + 1e-4f && rCnt < MAX_RESAMP;
         s += stepM) {
      if ((rCnt & 255U) == 0)
        recceFeedWdt();
      while (dj + 2 < dCnt && denseCum[dj + 1] < s)
        dj++;
      const size_t djNext = (dj + 1 < dCnt) ? (dj + 1) : dj;
      const float seg = fmaxf(1e-6f, denseCum[djNext] - denseCum[dj]);
      const float f = constrain((s - denseCum[dj]) / seg, 0.0f, 1.0f);
      const float x = dense[dj].x + (dense[djNext].x - dense[dj].x) * f;
      const float y = dense[dj].y + (dense[djNext].y - dense[dj].y) * f;
      rs[rCnt++] = {lat0 + (double)y / 110540.0,
                    lon0 + (double)x / (111319.9 * (double)cosLat), x, y, s};
    }

    free(clean);
    free(dense);
    free(denseCum);

    if (rCnt < 10) {
      free(rs);
      free(hdg);
      free(rawK);
      free(smK);
      free(tmpNotes);
      return 0;
    }

    auto wrapPi = [](float a) -> float {
      while (a > (float)M_PI)
        a -= (float)(2.0 * M_PI);
      while (a < -(float)M_PI)
        a += (float)(2.0 * M_PI);
      return a;
    };

    // 4. Centered tangent heading + symmetric curvature (±8 m) + Gaussian
    // smooth
    for (size_t i = 0; i < rCnt; i++) {
      if ((i & 255U) == 0)
        recceFeedWdt();
      const size_t i0 = (i > 0) ? (i - 1) : 0;
      const size_t i1 = (i + 1 < rCnt) ? (i + 1) : (rCnt - 1);
      hdg[i] = atan2f(rs[i1].yM - rs[i0].yM, rs[i1].xM - rs[i0].xM);
    }
    const int hIdx = max(1, (int)lroundf(8.0f / stepM));
    for (size_t i = 0; i < rCnt; i++) {
      if ((i & 255U) == 0)
        recceFeedWdt();
      const size_t ia = ((int)i > hIdx) ? (size_t)((int)i - hIdx) : 0;
      const size_t ib =
          (i + (size_t)hIdx < rCnt) ? (i + (size_t)hIdx) : (rCnt - 1);
      const float ds = rs[ib].distM - rs[ia].distM;
      rawK[i] = (ds > 2.0f) ? (wrapPi(hdg[ib] - hdg[ia]) / ds) : 0.0f;
    }

    const float sigmaIdx = fmaxf(1.5f, 8.0f / stepM);
    const int rad = min(16, (int)ceilf(2.5f * sigmaIdx));
    float weights[33];
    for (int k = -rad; k <= rad; k++) {
      const float z = (float)k / sigmaIdx;
      weights[k + rad] = expf(-0.5f * z * z);
    }
    for (size_t i = 0; i < rCnt; i++) {
      if ((i & 127U) == 0)
        recceFeedWdt();
      float num = 0.0f, den = 0.0f;
      for (int d = -rad; d <= rad; d++) {
        const int j = (int)i + d;
        if (j >= 0 && j < (int)rCnt) {
          const float w = weights[d + rad];
          num += rawK[j] * w;
          den += w;
        }
      }
      smK[i] = (den > 0.0f) ? (num / den) : 0.0f;
    }

    // 5. Hysteresis segmentation + merge consecutive same-sign bends (< 22 m
    // gap)
    const float kSensScale =
        hud_granular::recceCornerCurvatureScale(g_granularCfg.recceCornerSens);
    const float K_ENTER = (1.0f / 280.0f) * kSensScale;
    const float K_EXIT = (1.0f / 420.0f) * kSensScale;
    const float K_FLIP = (1.0f / 240.0f) * kSensScale;
    static constexpr size_t MAX_SEGS = 512;
    Seg *segs = (Seg *)allocBuf(MAX_SEGS * sizeof(Seg));
    if (!segs) {
      free(rs);
      free(hdg);
      free(rawK);
      free(smK);
      free(tmpNotes);
      return 0;
    }

    size_t segCnt = 0;
    bool inC = false;
    uint16_t sI = 0;
    int8_t cSign = 0;
    for (size_t i = 0; i < rCnt; i++) {
      const float k = smK[i];
      const float ak = fabsf(k);
      const int8_t sg = (k >= 0.0f) ? 1 : -1;
      if (!inC) {
        if (ak >= K_ENTER) {
          inC = true;
          sI = (uint16_t)i;
          cSign = sg;
        }
      } else {
        const bool flip = (sg != cSign && ak >= K_FLIP);
        if (ak < K_EXIT || flip) {
          if (segCnt < MAX_SEGS)
            segs[segCnt++] = {sI, (uint16_t)i, cSign};
          inC = false;
          if (flip) {
            inC = true;
            sI = (uint16_t)i;
            cSign = sg;
          }
        }
      }
    }
    if (inC && segCnt < MAX_SEGS) {
      segs[segCnt++] = {sI, (uint16_t)(rCnt - 1), cSign};
    }

    // Merge consecutive same-sign segments separated by < 22 m
    size_t mCnt = 0;
    for (size_t i = 0; i < segCnt; i++) {
      if (mCnt > 0 && segs[mCnt - 1].sign == segs[i].sign &&
          (rs[segs[i].s].distM - rs[segs[mCnt - 1].e].distM) < 22.0f) {
        segs[mCnt - 1].e = segs[i].e;
      } else {
        segs[mCnt++] = segs[i];
      }
    }

    // 6. Smart Rally Grading (entry/exit thirds, SQUARE, SHORT/HALF LONG/LONG,
    //    TIGHTENS/OPENS, CHICANE collapse, exit-to-entry INTO/AND, braking-trap
    //    CAUTION)
    struct GenCorner {
      float startDistM;
      float endDistM;
      float coreLen;
      float turnDeg;
      float effR;
      int8_t sign;
      uint8_t grade;
      bool isHp;
      bool isSquare;
      bool isChicane;
      bool tightens;
      bool opens;
      bool bigTighten;
      double lat;
      double lon;
    };
    GenCorner *gc = (GenCorner *)callocBuf(MAX_NOTES, sizeof(GenCorner));
    size_t gcCnt = 0;

    auto radiusToGrade = [](float r) -> uint8_t {
      if (r < 22.0f)
        return 1;
      if (r < 42.0f)
        return 2;
      if (r < 72.0f)
        return 3;
      if (r < 120.0f)
        return 4;
      if (r < 185.0f)
        return 5;
      return 6;
    };
    auto p85RadiusInSpan = [&](uint16_t a, uint16_t b) -> float {
      if (b < a)
        return 9999.0f;
      size_t kL = (size_t)(b - a + 1);
      for (size_t j = 0; j < kL; j++)
        rawK[j] = fabsf(smK[a + j]);
      std::sort(rawK, rawK + kL);
      float pk = rawK[min(kL - 1, (size_t)(0.85f * (float)kL))];
      return (pk > 1e-5f) ? (1.0f / pk) : 9999.0f;
    };
    auto appendMod = [](char *dst, size_t dstSz, const char *tok) {
      if (!tok || !tok[0] || hasModToken(dst, tok))
        return;
      if (dst[0])
        strlcat(dst, "|", dstSz);
      strlcat(dst, tok, dstSz);
    };

    if (gc) {
      for (size_t si = 0; si < mCnt && gcCnt < MAX_NOTES; si++) {
        if ((si & 15U) == 0)
          recceFeedWdt();
        const uint16_t segS = segs[si].s;
        const uint16_t segE = segs[si].e;
        const int8_t sg = segs[si].sign;
        uint16_t tsI = segS, teI = segE;
        while (tsI < teI && fabsf(smK[tsI]) < K_ENTER)
          tsI++;
        while (teI > tsI && fabsf(smK[teI]) < K_ENTER)
          teI--;
        if (rs[teI].distM - rs[tsI].distM < 10.0f)
          continue;

        float turnRad = 0.0f;
        for (uint16_t i = (uint16_t)(segS + 1); i <= segE; i++) {
          turnRad += wrapPi(hdg[i] - hdg[i - 1]);
        }
        const float turnDeg = fabsf(turnRad * (float)(180.0 / M_PI));
        if (turnDeg < 22.0f)
          continue;

        const float effR = p85RadiusInSpan(tsI, teI);
        const float p85K = (effR < 9000.0f) ? (1.0f / effR) : 0.0f;
        const float coreThr = fmaxf(K_ENTER, 0.40f * p85K);
        uint16_t cS = tsI, cE = teI;
        while (cS < teI && fabsf(smK[cS]) < coreThr)
          cS++;
        while (cE > cS && fabsf(smK[cE]) < coreThr)
          cE--;
        const float coreLen = rs[cE].distM - rs[cS].distM;

        const bool isHp = (turnDeg >= 125.0f && effR < 34.0f) ||
                          (turnDeg >= 145.0f && effR < 48.0f);
        const bool isSquare = (!isHp && turnDeg >= 78.0f && turnDeg <= 112.0f &&
                               effR < 20.0f && coreLen < 34.0f);

        uint8_t grade = radiusToGrade(effR);
        if (!isHp && !isSquare) {
          if (turnDeg < 30.0f && grade < 5)
            grade = 5;
          else if (turnDeg < 45.0f && grade < 4)
            grade = 4;
          else if (turnDeg < 62.0f && grade < 3)
            grade = 3;
        }

        // Thirds analysis (entry third vs exit third) for TIGHTENS / OPENS
        bool tightens = false, opens = false, bigTighten = false;
        if (!isHp && !isSquare && coreLen >= 28.0f && (cE - cS) >= 5) {
          const uint16_t span = (uint16_t)(cE - cS);
          const uint16_t eEnd = (uint16_t)(cS + max<uint16_t>(1, span / 3));
          const uint16_t xBeg = (uint16_t)(cE - max<uint16_t>(1, span / 3));
          const float rEntry = p85RadiusInSpan(cS, eEnd);
          const float rExit = p85RadiusInSpan(xBeg, cE);
          const uint8_t gEntry = radiusToGrade(rEntry);
          const uint8_t gExit = radiusToGrade(rExit);
          if ((rExit < rEntry * 0.72f) ||
              (coreLen >= 34.0f && gExit + 1 <= gEntry)) {
            tightens = true;
            // Call the entry grade when tightening so "4 L TIGHTENS" reads
            // naturally
            if (gEntry > grade && gEntry <= 6)
              grade = (uint8_t)min<int>(6, (int)grade + 1);
            if (gExit + 2 <= gEntry)
              bigTighten = true;
          } else if ((rExit > rEntry * 1.38f) ||
                     (coreLen >= 34.0f && gExit >= gEntry + 1)) {
            opens = true;
          }
        }

        GenCorner &c = gc[gcCnt++];
        c = {};
        c.startDistM = rs[cS].distM;
        c.endDistM = rs[cE].distM;
        c.coreLen = coreLen;
        c.turnDeg = turnDeg;
        c.effR = effR;
        c.sign = sg;
        c.grade = isHp ? 0 : grade;
        c.isHp = isHp;
        c.isSquare = isSquare;
        c.isChicane = false;
        c.tightens = tightens;
        c.opens = opens;
        c.bigTighten = bigTighten;
        c.lat = rs[cS].lat;
        c.lon = rs[cS].lon;
      }

      // Post-pass A: Collapse rapid alternating tight bends into CHICANE
      size_t outGc = 0;
      for (size_t i = 0; i < gcCnt; i++) {
        if (i + 1 < gcCnt && !gc[i].isHp && !gc[i + 1].isHp &&
            !gc[i].isSquare && !gc[i + 1].isSquare &&
            gc[i].sign != gc[i + 1].sign && gc[i].grade <= 4 &&
            gc[i + 1].grade <= 4 && gc[i].coreLen < 52.0f &&
            gc[i + 1].coreLen < 52.0f) {
          const float gap01 = gc[i + 1].startDistM - gc[i].endDistM;
          if (gap01 >= -4.0f && gap01 < 28.0f) {
            GenCorner ch = gc[i];
            ch.isChicane = true;
            ch.grade = 0;
            ch.tightens = false;
            ch.opens = false;
            ch.bigTighten = false;
            ch.endDistM = gc[i + 1].endDistM;
            // Absorb optional 3rd alternating flick inside 72m total span
            if (i + 2 < gcCnt && !gc[i + 2].isHp && gc[i + 2].grade <= 4 &&
                gc[i + 2].sign != gc[i + 1].sign &&
                (gc[i + 2].startDistM - gc[i + 1].endDistM) < 26.0f &&
                (gc[i + 2].endDistM - ch.startDistM) < 72.0f) {
              ch.endDistM = gc[i + 2].endDistM;
              i += 2;
            } else {
              i += 1;
            }
            gc[outGc++] = ch;
            continue;
          }
        }
        gc[outGc++] = gc[i];
      }
      gcCnt = outGc;
    }

    // Post-pass B: Emit final RecceNotes with length, exit-to-entry links &
    // traps
    uint16_t genCnt = 0;
    for (size_t i = 0; i < gcCnt && genCnt < noteCap_ && genCnt < MAX_NOTES;
         i++) {
      const GenCorner &c = gc[i];
      RecceNote &note = tmpNotes[genCnt++];
      note = {};
      note.distM = (uint32_t)fmaxf(0.0f, roundf(c.startDistM));
      if (c.isChicane) {
        strlcpy(note.dir, "CHICANE", sizeof(note.dir));
        note.grade = 0;
      } else if (c.isHp) {
        strlcpy(note.dir, (c.sign < 0) ? "HP_R" : "HP_L", sizeof(note.dir));
        note.grade = 0;
      } else {
        strlcpy(note.dir, (c.sign < 0) ? "R" : "L", sizeof(note.dir));
        note.grade = c.grade;
      }

      if (c.isSquare) {
        appendMod(note.mods, sizeof(note.mods), "SQUARE");
      } else if (!c.isHp && !c.isChicane) {
        // Grade-aware length modifier: LONG / HALF LONG / SHORT
        const bool isLong =
            (c.turnDeg >= 95.0f || c.coreLen >= 115.0f ||
             (c.grade <= 2 && c.turnDeg >= 80.0f && c.coreLen >= 42.0f));
        const bool isHalfLong =
            (!isLong && (c.turnDeg >= 68.0f || c.coreLen >= 70.0f));
        const bool isShort =
            (!isLong && !isHalfLong && c.turnDeg < 32.0f && c.coreLen < 30.0f);
        if (isLong)
          appendMod(note.mods, sizeof(note.mods), "LONG");
        else if (isHalfLong)
          appendMod(note.mods, sizeof(note.mods), "HALF LONG");
        else if (isShort)
          appendMod(note.mods, sizeof(note.mods), "SHORT");

        if (c.tightens)
          appendMod(note.mods, sizeof(note.mods), "TIGHTENS");
        else if (c.opens)
          appendMod(note.mods, sizeof(note.mods), "OPENS");
      }

      // Braking-trap CAUTION: fast straight (>180m) or fast sweeper into tight
      // corner
      const float prevGapM =
          (i > 0) ? (c.startDistM - gc[i - 1].endDistM) : c.startDistM;
      const bool prevFast = (prevGapM >= 180.0f) ||
                            (i > 0 && !gc[i - 1].isHp && !gc[i - 1].isChicane &&
                             gc[i - 1].grade >= 5 && prevGapM >= 95.0f);
      const bool curTight = c.isHp || c.isSquare || c.bigTighten ||
                            (!c.isChicane && c.grade > 0 && c.grade <= 2);
      if ((prevFast && curTight) || c.bigTighten) {
        appendMod(note.mods, sizeof(note.mods), "CAUTION");
      }

      // Exit-to-entry connector into next corner
      if (i + 1 < gcCnt) {
        const float nextGapM = gc[i + 1].startDistM - c.endDistM;
        if (nextGapM < 20.0f)
          appendMod(note.mods, sizeof(note.mods), "INTO");
        else if (nextGapM < 45.0f)
          appendMod(note.mods, sizeof(note.mods), "AND");
      }

      computeSeverity(note);
      note.lat = c.lat;
      note.lon = c.lon;
      note.isAuto = true;
      note.spoken = false;
    }

    free(gc);
    free(segs);
    free(rs);
    free(hdg);
    free(rawK);
    free(smK);

    if (genCnt == 0) {
      free(tmpNotes);
      return 0;
    }

    if (lockNotes(60)) {
      memcpy(notes_, tmpNotes, (size_t)genCnt * sizeof(RecceNote));
      noteCount_.store(genCnt, std::memory_order_release);
      crumbCount_.store(0, std::memory_order_relaxed);
      unlockNotes();
    }

    char stageSlug[16] = "";
    hud_pure::sanitizeFileSlug(spec.name, stageSlug, sizeof(stageSlug), 12);
    if (!stageSlug[0])
      strlcpy(stageSlug, "STAGE", sizeof(stageSlug));
    char savedFn[48] = "";
    snprintf(savedFn, sizeof(savedFn), "T4S3_%s_P1_PN.csv", stageSlug);

    if (saveToFlash && S.littleFsOk && xSdMutex &&
        xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
      if (!LittleFS.exists("/recce"))
        LittleFS.mkdir("/recce");
      char base[48];
      snprintf(base, sizeof(base), "/recce/T4S3_%s_P1", stageSlug);
      char csvPath[64];
      snprintf(csvPath, sizeof(csvPath), "%s_PN.csv", base);
      (void)hudLittleFsWriteAtomicLocked(
          csvPath,
          [&](File &f) -> bool {
            f.println("idx,distance_m,gap_to_next_m,direction,grade,modifiers,"
                      "severity,lat,lon,auto");
            for (uint16_t i = 0; i < genCnt; i++) {
              if ((i & 15U) == 15U) {
                recceFeedWdt();
                vTaskDelay(1);
              }
              const RecceNote &n = tmpNotes[i];
              const uint32_t nextD = (i + 1 < genCnt)
                                         ? tmpNotes[i + 1].distM
                                         : (uint32_t)fmaxf(0.0f, totalLenM);
              const int32_t gap =
                  max((int32_t)0, (int32_t)nextD - (int32_t)n.distM);
              f.printf("%u,%lu,%ld,", (unsigned)(i + 1), (unsigned long)n.distM,
                       (long)gap);
              writeCsvField(f, n.dir);
              f.printf(",%u,", (unsigned)n.grade);
              writeCsvField(f, n.mods);
              f.printf(",%s,%.6f,%.6f,1\n", n.sev, n.lat, n.lon);
              if (f.getWriteError())
                return false;
            }
            return !f.getWriteError();
          },
          16U);
      char mPath[64];
      snprintf(mPath, sizeof(mPath), "%s_META.ini", base);
      (void)hudLittleFsWriteAtomicLocked(
          mPath,
          [&](File &mf) -> bool {
            const double stLat = spec.sf.valid
                                     ? 0.5 * (spec.sf.latA + spec.sf.latB)
                                     : (double)pts[0].lat;
            const double stLon = spec.sf.valid
                                     ? 0.5 * (spec.sf.lonA + spec.sf.lonB)
                                     : (double)pts[0].lon;
            const double fnLat = spec.fin.valid
                                     ? 0.5 * (spec.fin.latA + spec.fin.latB)
                                     : (double)pts[count - 1].lat;
            const double fnLon = spec.fin.valid
                                     ? 0.5 * (spec.fin.lonA + spec.fin.lonB)
                                     : (double)pts[count - 1].lon;
            mf.printf("name=%s\nstage_id=%s\npass=1\nlen_m=%.1f\nsep=1\n"
                      "st_ok=1\nst_lat=%.7f\nst_lon=%.7f\n"
                      "fn_ok=1\nfn_lat=%.7f\nfn_lon=%.7f\n",
                      spec.name, spec.id, (double)totalLenM, stLat, stLon,
                      fnLat, fnLon);
            return !mf.getWriteError();
          },
          16U);
      scanSavedListLocked();
      xSemaphoreGive(xSdMutex);
    }

    free(tmpNotes);
    unsavedDirty_.store(false, std::memory_order_relaxed);

    if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(60)) == pdTRUE) {
      S.recce.autoMode = 2; // Auto-Pilot armed
      S.recce.noteCount = genCnt;
      S.recce.passNum = 1;
      S.recce.selectedNoteIdx = 0;
      S.recce.editingNoteIdx = -1;
      S.recce.notesRevision++;
      S.activePacenoteIdx = 0;
      S.lastSpokenNoteIdx = 255;
      strlcpy(S.activeRecceFile, savedFn, sizeof(S.activeRecceFile));
      strlcpy(S.activeRecceName, spec.name, sizeof(S.activeRecceName));
      S.activeRecceReversed = false;
      xSemaphoreGive(xDataMutex);
    }
    return genCnt;
  }

  // Import compact "recce_notes": [[distM,"L",3,"LONG",lat,lon], ...] embedded
  // inside an uploaded stage JSON so PC-adjusted corner numbers load 1:1.
  uint16_t importNotesFromTrackJson(const TrackGateSpec &spec, const char *json,
                                    size_t len, bool saveToFlash = true) {
    if (!notes_ || !json || len < 16)
      return 0;
    const char *end = json + len;
    const char *key = nullptr;
    static constexpr const char *kTag = "\"recce_notes\"";
    static constexpr size_t kTagLen = 13;
    for (const char *scan = json; scan + kTagLen <= end; scan++) {
      if (memcmp(scan, kTag, kTagLen) == 0) {
        key = scan + kTagLen;
        break;
      }
    }
    if (!key)
      return 0;
    const char *p = key;
    while (p < end && *p != '[')
      p++;
    if (p >= end)
      return 0;
    p++; // enter outer array

    RecceNote *tmp = (RecceNote *)ps_calloc(MAX_NOTES, sizeof(RecceNote));
    if (!tmp)
      tmp = (RecceNote *)calloc(MAX_NOTES, sizeof(RecceNote));
    if (!tmp)
      return 0;

    auto skipWsComma = [&](const char *&q) {
      while (q < end &&
             (*q == ' ' || *q == '\t' || *q == '\r' || *q == '\n' || *q == ','))
        q++;
    };
    auto readJsonStr = [&](const char *&q, char *dst, size_t dstSz) {
      skipWsComma(q);
      dst[0] = '\0';
      if (q < end && *q == '"') {
        q++;
        size_t k = 0;
        while (q < end && *q != '"') {
          if (*q == '\\' && q + 1 < end)
            q++;
          if (k + 1 < dstSz)
            dst[k++] = *q;
          q++;
        }
        dst[k] = '\0';
        if (q < end && *q == '"')
          q++;
      }
    };

    uint16_t cnt = 0;
    while (p < end && cnt < noteCap_ && cnt < MAX_NOTES) {
      if ((cnt & 15U) == 0)
        recceFeedWdt();
      skipWsComma(p);
      if (p >= end || *p == ']')
        break;
      if (*p != '[') {
        p++;
        continue;
      }
      p++; // enter note tuple

      auto readBoundedLong = [&](const char *&q) -> long {
        skipWsComma(q);
        if (q >= end)
          return 0L;
        char tok[32];
        size_t tn = min<size_t>(sizeof(tok) - 1, (size_t)(end - q));
        memcpy(tok, q, tn);
        tok[tn] = '\0';
        char *ep = nullptr;
        long v = strtol(tok, &ep, 10);
        if (ep && ep > tok)
          q += (size_t)(ep - tok);
        return v;
      };
      auto readBoundedDouble = [&](const char *&q) -> double {
        skipWsComma(q);
        if (q >= end)
          return 0.0;
        char tok[32];
        size_t tn = min<size_t>(sizeof(tok) - 1, (size_t)(end - q));
        memcpy(tok, q, tn);
        tok[tn] = '\0';
        char *ep = nullptr;
        double v = strtod(tok, &ep);
        if (ep && ep > tok)
          q += (size_t)(ep - tok);
        return v;
      };

      long distM = readBoundedLong(p);

      char dirBuf[8] = "";
      readJsonStr(p, dirBuf, sizeof(dirBuf));

      long grade = readBoundedLong(p);

      char modsBuf[64] = "";
      readJsonStr(p, modsBuf, sizeof(modsBuf));

      double lat = readBoundedDouble(p);
      double lon = readBoundedDouble(p);

      while (p < end && *p != ']')
        p++;
      if (p < end && *p == ']')
        p++;

      if (dirBuf[0]) {
        RecceNote &n = tmp[cnt++];
        n = {};
        n.distM = (uint32_t)max(0L, distM);
        strlcpy(n.dir, dirBuf, sizeof(n.dir));
        n.grade = (uint8_t)constrain((int)grade, 0, 6);
        strlcpy(n.mods, modsBuf, sizeof(n.mods));
        computeSeverity(n);
        n.lat = (isfinite(lat) && fabs(lat) <= 90.0) ? lat : 0.0;
        n.lon = (isfinite(lon) && fabs(lon) <= 180.0) ? lon : 0.0;
        n.isAuto = false;
        n.spoken = false;
      }
    }

    if (cnt == 0) {
      free(tmp);
      return 0;
    }

    // Ensure notes are ordered by distance along stage
    for (uint16_t i = 1; i < cnt; i++) {
      RecceNote cur = tmp[i];
      int j = (int)i - 1;
      while (j >= 0 && tmp[j].distM > cur.distM) {
        tmp[j + 1] = tmp[j];
        j--;
      }
      tmp[j + 1] = cur;
    }

    if (lockNotes(60)) {
      memcpy(notes_, tmp, (size_t)cnt * sizeof(RecceNote));
      noteCount_.store(cnt, std::memory_order_release);
      crumbCount_.store(0, std::memory_order_relaxed);
      unlockNotes();
    }

    char stageSlug[16] = "";
    hud_pure::sanitizeFileSlug(spec.name, stageSlug, sizeof(stageSlug), 12);
    if (!stageSlug[0])
      strlcpy(stageSlug, "STAGE", sizeof(stageSlug));
    char savedFn[48] = "";
    snprintf(savedFn, sizeof(savedFn), "T4S3_%s_P1_PN.csv", stageSlug);
    const float totalLenM =
        fmaxf(spec.lengthKm * 1000.0f, (float)(tmp[cnt - 1].distM + 50U));

    if (saveToFlash && S.littleFsOk && xSdMutex &&
        xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(500)) == pdTRUE) {
      if (!LittleFS.exists("/recce"))
        LittleFS.mkdir("/recce");
      char base[48], csvPath[64], mPath[64];
      snprintf(base, sizeof(base), "/recce/T4S3_%s_P1", stageSlug);
      snprintf(csvPath, sizeof(csvPath), "%s_PN.csv", base);
      (void)hudLittleFsWriteAtomicLocked(
          csvPath,
          [&](File &f) -> bool {
            f.println("idx,distance_m,gap_to_next_m,direction,grade,modifiers,"
                      "severity,lat,lon,auto");
            for (uint16_t i = 0; i < cnt; i++) {
              if ((i & 15U) == 15U) {
                recceFeedWdt();
                vTaskDelay(1);
              }
              const RecceNote &n = tmp[i];
              const uint32_t nextD =
                  (i + 1 < cnt) ? tmp[i + 1].distM : (uint32_t)totalLenM;
              const int32_t gap =
                  max((int32_t)0, (int32_t)nextD - (int32_t)n.distM);
              f.printf("%u,%lu,%ld,", (unsigned)(i + 1), (unsigned long)n.distM,
                       (long)gap);
              writeCsvField(f, n.dir);
              f.printf(",%u,", (unsigned)n.grade);
              writeCsvField(f, n.mods);
              f.printf(",%s,%.6f,%.6f,0\n", n.sev, n.lat, n.lon);
              if (f.getWriteError())
                return false;
            }
            return !f.getWriteError();
          },
          16U);
      snprintf(mPath, sizeof(mPath), "%s_META.ini", base);
      (void)hudLittleFsWriteAtomicLocked(
          mPath,
          [&](File &mf) -> bool {
            const double stLat = spec.sf.valid
                                     ? 0.5 * (spec.sf.latA + spec.sf.latB)
                                     : tmp[0].lat;
            const double stLon = spec.sf.valid
                                     ? 0.5 * (spec.sf.lonA + spec.sf.lonB)
                                     : tmp[0].lon;
            const double fnLat = spec.fin.valid
                                     ? 0.5 * (spec.fin.latA + spec.fin.latB)
                                     : tmp[cnt - 1].lat;
            const double fnLon = spec.fin.valid
                                     ? 0.5 * (spec.fin.lonA + spec.fin.lonB)
                                     : tmp[cnt - 1].lon;
            mf.printf("name=%s\nstage_id=%s\npass=1\nlen_m=%.1f\nsep=1\n"
                      "st_ok=1\nst_lat=%.7f\nst_lon=%.7f\n"
                      "fn_ok=1\nfn_lat=%.7f\nfn_lon=%.7f\n",
                      spec.name, spec.id, (double)totalLenM, stLat, stLon,
                      fnLat, fnLon);
            return !mf.getWriteError();
          },
          16U);
      scanSavedListLocked();
      xSemaphoreGive(xSdMutex);
    }

    free(tmp);
    unsavedDirty_.store(false, std::memory_order_relaxed);

    if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(60)) == pdTRUE) {
      S.recce.autoMode = 2; // Auto-Pilot armed
      S.recce.noteCount = cnt;
      S.recce.passNum = 1;
      S.recce.selectedNoteIdx = 0;
      S.recce.editingNoteIdx = -1;
      S.recce.notesRevision++;
      S.activePacenoteIdx = 0;
      S.lastSpokenNoteIdx = 255;
      strlcpy(S.activeRecceFile, savedFn, sizeof(S.activeRecceFile));
      strlcpy(S.activeRecceName, spec.name, sizeof(S.activeRecceName));
      S.activeRecceReversed = false;
      xSemaphoreGive(xDataMutex);
    }
    return cnt;
  }

  // Load the newest linked saved/adjusted recce pass for an open-loop stage
  // (matching stage_id in _META.ini or stage name slug), without altering
  // active track selection; returns 0 if no linked recce exists on flash.
  uint16_t loadSavedNotesForStage(const TrackGateSpec &spec) {
    if (!notes_ || !S.littleFsOk || !xSdMutex)
      return 0;
    char stageSlug[16] = "";
    hud_pure::sanitizeFileSlug(spec.name, stageSlug, sizeof(stageSlug), 12);
    if (!stageSlug[0])
      strlcpy(stageSlug, "STAGE", sizeof(stageSlug));

    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(400)) != pdTRUE)
      return 0;

    if (savedCount_.load(std::memory_order_acquire) == 0) {
      scanSavedListLocked();
    }

    char csvPath[64] = "";
    char savedFn[48] = "";
    uint8_t bestPass = 0;
    if (savedList_ && lockNotes(30)) {
      const uint8_t sc = savedCount_.load(std::memory_order_acquire);
      for (uint8_t i = 0; i < sc && i < MAX_SAVED_RECCES; i++) {
        if (recceMatchesStage(savedList_[i], spec.id, spec.name) &&
            savedList_[i].passNum >= bestPass) {
          bestPass = savedList_[i].passNum;
          snprintf(csvPath, sizeof(csvPath), "%s_PN.csv",
                   savedList_[i].basePath);
          strlcpy(savedFn, savedList_[i].filename, sizeof(savedFn));
        }
      }
      unlockNotes();
    }
    if (!csvPath[0]) {
      snprintf(csvPath, sizeof(csvPath), "/recce/T4S3_%s_P1_PN.csv", stageSlug);
      snprintf(savedFn, sizeof(savedFn), "T4S3_%s_P1_PN.csv", stageSlug);
      bestPass = 1;
    }

    File f = hudLittleFsOpenReadWithTmpFallbackLocked(csvPath);
    if (!f) {
      xSemaphoreGive(xSdMutex);
      return 0;
    }

    RecceNote *tmpNotes = (RecceNote *)ps_calloc(MAX_NOTES, sizeof(RecceNote));
    if (!tmpNotes)
      tmpNotes = (RecceNote *)calloc(MAX_NOTES, sizeof(RecceNote));
    if (!tmpNotes) {
      f.close();
      xSemaphoreGive(xSdMutex);
      return 0;
    }

    struct StageLoadScratch {
      char line[220];
      char cIdx[12], cDist[16], cGap[16], cDir[16], cGrd[12], cMods[72],
          cSev[16], cLat[24], cLon[24], cAuto[8];
    };
    static StageLoadScratch s_sl; // guarded by caller holding xSdMutex
    uint16_t loadedCnt = 0;
    bool firstLine = true;
    uint16_t lineIter = 0;
    while (f.available() && loadedCnt < noteCap_ && loadedCnt < MAX_NOTES) {
      if ((++lineIter & 0x0FU) == 0) {
        recceFeedWdt();
        vTaskDelay(1);
      }
      size_t rd = f.readBytesUntil('\n', s_sl.line, sizeof(s_sl.line) - 1);
      s_sl.line[rd] = '\0';
      if (rd == sizeof(s_sl.line) - 1)
        drainLineTail(f, 2048);
      while (rd > 0 && (s_sl.line[rd - 1] == '\r' || s_sl.line[rd - 1] == ' '))
        s_sl.line[--rd] = '\0';
      if (firstLine) {
        firstLine = false;
        if (strncasecmp(s_sl.line, "idx,", 4) == 0)
          continue;
      }
      if (rd < 5)
        continue;
      const char *lp = s_sl.line;
      nextCsvField(lp, s_sl.cIdx, sizeof(s_sl.cIdx));
      nextCsvField(lp, s_sl.cDist, sizeof(s_sl.cDist));
      nextCsvField(lp, s_sl.cGap, sizeof(s_sl.cGap));
      nextCsvField(lp, s_sl.cDir, sizeof(s_sl.cDir));
      nextCsvField(lp, s_sl.cGrd, sizeof(s_sl.cGrd));
      nextCsvField(lp, s_sl.cMods, sizeof(s_sl.cMods));
      nextCsvField(lp, s_sl.cSev, sizeof(s_sl.cSev));
      nextCsvField(lp, s_sl.cLat, sizeof(s_sl.cLat));
      nextCsvField(lp, s_sl.cLon, sizeof(s_sl.cLon));
      nextCsvField(lp, s_sl.cAuto, sizeof(s_sl.cAuto));
      if (!s_sl.cDir[0])
        continue;
      RecceNote &n = tmpNotes[loadedCnt++];
      n = {};
      n.distM = (uint32_t)strtoul(s_sl.cDist, nullptr, 10);
      strlcpy(n.dir, s_sl.cDir, sizeof(n.dir));
      n.grade = (uint8_t)constrain(atoi(s_sl.cGrd), 0, 6);
      strlcpy(n.mods, s_sl.cMods, sizeof(n.mods));
      if (s_sl.cSev[0])
        strlcpy(n.sev, s_sl.cSev, sizeof(n.sev));
      else
        computeSeverity(n);
      double pLat = s_sl.cLat[0] ? atof(s_sl.cLat) : 0.0;
      double pLon = s_sl.cLon[0] ? atof(s_sl.cLon) : 0.0;
      n.lat = (isfinite(pLat) && fabs(pLat) <= 90.0) ? pLat : 0.0;
      n.lon = (isfinite(pLon) && fabs(pLon) <= 180.0) ? pLon : 0.0;
      n.isAuto = (atoi(s_sl.cAuto) != 0);
      n.spoken = false;
    }
    f.close();
    xSemaphoreGive(xSdMutex);

    if (loadedCnt == 0) {
      free(tmpNotes);
      return 0;
    }
    for (uint16_t i = 1; i < loadedCnt; i++) {
      RecceNote cur = tmpNotes[i];
      int j = (int)i - 1;
      while (j >= 0 && tmpNotes[j].distM > cur.distM) {
        tmpNotes[j + 1] = tmpNotes[j];
        j--;
      }
      tmpNotes[j + 1] = cur;
    }
    if (lockNotes(60)) {
      memcpy(notes_, tmpNotes, (size_t)loadedCnt * sizeof(RecceNote));
      noteCount_.store(loadedCnt, std::memory_order_release);
      crumbCount_.store(0, std::memory_order_relaxed);
      unlockNotes();
    }
    free(tmpNotes);
    unsavedDirty_.store(false, std::memory_order_relaxed);
    if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(60)) == pdTRUE) {
      S.recce.autoMode = 2;
      S.recce.noteCount = loadedCnt;
      S.recce.passNum = (bestPass > 0) ? bestPass : 1;
      S.recce.selectedNoteIdx = 0;
      S.recce.editingNoteIdx = -1;
      S.recce.notesRevision++;
      S.activePacenoteIdx = 0;
      S.lastSpokenNoteIdx = 255;
      strlcpy(S.activeRecceFile, savedFn, sizeof(S.activeRecceFile));
      strlcpy(S.activeRecceName, spec.name, sizeof(S.activeRecceName));
      S.activeRecceReversed = false;
      xSemaphoreGive(xDataMutex);
    }
    return loadedCnt;
  }

private:
  RecceEngine() = default;
  static constexpr size_t MAX_CRUMBS = 4096;
  static constexpr size_t MAX_NOTES = 256;
  static constexpr size_t MAX_CORNER_K = 128;

  mutable SemaphoreHandle_t notesMutex_ = nullptr;
  bool lockNotes(uint32_t waitMs = 50) const {
    if (!notesMutex_)
      return true;
    return xSemaphoreTake(notesMutex_, pdMS_TO_TICKS(waitMs)) == pdTRUE;
  }
  void unlockNotes() const {
    if (notesMutex_)
      xSemaphoreGive(notesMutex_);
  }
  RecceGpsPt *crumbs_ = nullptr;
  RecceNote *notes_ = nullptr;
  RecceFileEntry *savedList_ = nullptr;
  size_t crumbCap_ = 0;
  size_t noteCap_ = 0;
  std::atomic<uint16_t> crumbCount_{0};
  std::atomic<uint16_t> noteCount_{0};
  std::atomic<uint8_t> savedCount_{0};

  bool originSet_ = false;
  double lat0_ = 0.0, lon0_ = 0.0;
  float lastCrumbDist_ = -5.0f;
  std::atomic<bool> pendingExport_{false};
  std::atomic<bool> pendingRefreshList_{false};
  std::atomic<int16_t> pendingLoadIdx_{-1};
  std::atomic<int16_t> pendingDeleteIdx_{-1};
  std::atomic<bool> pendingGhostLoad_{false};
  std::atomic<bool> pendingGhostSave_{false};
  std::atomic<bool> clearArmed_{false};
  std::atomic<bool> stageDelArmed_{false};
  std::atomic<uint32_t> noteDelConfirmUntilMs_{0};
  std::atomic<int16_t> noteDelConfirmIdx_{-1};
  std::atomic<bool> unsavedDirty_{false};
  std::atomic<bool> pendingLinkedStageReady_{false};
  char pendingLinkedStageId_[20] = "";

  SemaphoreHandle_t ghostMux_ = nullptr;
  float *ghostRefBins_ = nullptr;
  float *ghostCurBins_ = nullptr;
  uint16_t ghostRefCount_ = 0;
  uint16_t ghostCurCount_ = 0;
  uint16_t ghostCurLastBin_ = 0;
  float ghostCurLastT_ = 0.0f;
  float ghostRefTotalSec_ = 0.0f;
  float pendingGhostSaveTotalSec_ = 0.0f;
  std::atomic<bool> ghostRefValid_{false};
  char pendingGhostSlug_[16] = "";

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

  static void writeCsvField(File &out, const char *s) {
    char buf[128];
    size_t n = 0;
    auto flushBuf = [&]() {
      if (n > 0) {
        out.write((const uint8_t *)buf, n);
        n = 0;
      }
    };
    auto pushCh = [&](char ch) {
      if (n >= sizeof(buf))
        flushBuf();
      buf[n++] = ch;
    };
    pushCh('"');
    if (s) {
      for (; *s; ++s) {
        if (*s == '"') {
          pushCh('"');
          pushCh('"');
        } else if (*s == '\r' || *s == '\n') {
          pushCh(' ');
        } else {
          pushCh(*s);
        }
      }
    }
    pushCh('"');
    flushBuf();
  }

  static void nextCsvField(const char *&p, char *out, size_t outSz) {
    if (!out || outSz == 0)
      return;
    out[0] = '\0';
    if (!p || !*p)
      return;
    size_t k = 0;
    if (*p == '"') {
      ++p;
      while (*p) {
        if (*p == '"') {
          if (p[1] == '"') {
            if (k + 1 < outSz)
              out[k++] = '"';
            p += 2;
          } else {
            ++p;
            break;
          }
        } else {
          if (k + 1 < outSz)
            out[k++] = *p;
          ++p;
        }
      }
      while (*p && *p != ',')
        ++p;
      if (*p == ',')
        ++p;
    } else {
      while (*p && *p != ',' && *p != '\r' && *p != '\n') {
        if (k + 1 < outSz)
          out[k++] = *p;
        ++p;
      }
      if (*p == ',')
        ++p;
    }
    out[k] = '\0';
  }

  static void drainLineTail(File &f, size_t maxBytes = 2048) {
    size_t drained = 0;
    while (f.available() && drained < maxBytes) {
      int ch = f.read();
      if (ch < 0 || ch == '\n')
        break;
      drained++;
    }
  }

  static void parseMetaIniLocked(const char *metaPath, RecceFileEntry &e) {
    File mf = hudLittleFsOpenReadWithTmpFallbackLocked(metaPath);
    if (!mf)
      return;
    char line[96];
    while (mf.available()) {
      size_t n = mf.readBytesUntil('\n', line, sizeof(line) - 1);
      line[n] = '\0';
      if (n == sizeof(line) - 1) {
        drainLineTail(mf, 2048);
      }
      while (n > 0 && (line[n - 1] == '\r' || line[n - 1] == ' '))
        line[--n] = '\0';
      if (strncmp(line, "name=", 5) == 0 && line[5]) {
        snprintf(e.displayName, sizeof(e.displayName), "%s", line + 5);
      } else if (strncmp(line, "stage_id=", 9) == 0 && line[9]) {
        strlcpy(e.stageId, line + 9, sizeof(e.stageId));
      } else if (strncmp(line, "pass=", 5) == 0) {
        e.passNum = (uint8_t)constrain(atoi(line + 5), 1, 255);
      } else if (strncmp(line, "len_m=", 6) == 0) {
        float lm = (float)atof(line + 6);
        if (isfinite(lm) && lm > 10.0f && lm < 500000.0f)
          e.lengthKm = lm / 1000.0f;
      } else if (strncmp(line, "sep=", 4) == 0) {
        e.sepGates = (atoi(line + 4) != 0);
      } else if (strncmp(line, "st_ok=", 6) == 0) {
        e.hasStGate = (atoi(line + 6) != 0);
      } else if (strncmp(line, "st_lat=", 7) == 0) {
        double v = atof(line + 7);
        if (isfinite(v) && fabs(v) <= 90.0)
          e.stLat = v;
      } else if (strncmp(line, "st_lon=", 7) == 0) {
        double v = atof(line + 7);
        if (isfinite(v) && fabs(v) <= 180.0)
          e.stLon = v;
      } else if (strncmp(line, "fn_ok=", 6) == 0) {
        e.hasFnGate = (atoi(line + 6) != 0);
      } else if (strncmp(line, "fn_lat=", 7) == 0) {
        double v = atof(line + 7);
        if (isfinite(v) && fabs(v) <= 90.0)
          e.fnLat = v;
      } else if (strncmp(line, "fn_lon=", 7) == 0) {
        double v = atof(line + 7);
        if (isfinite(v) && fabs(v) <= 180.0)
          e.fnLon = v;
      }
    }
    mf.close();
  }

  void scanSavedListLocked() {
    if (!savedList_)
      return;
    RecceFileEntry *staged =
        (RecceFileEntry *)ps_calloc(MAX_SAVED_RECCES, sizeof(RecceFileEntry));
    if (!staged)
      staged =
          (RecceFileEntry *)calloc(MAX_SAVED_RECCES, sizeof(RecceFileEntry));
    if (!staged)
      return;

    uint8_t cnt = 0;
    hudLittleFsRecoverDirTmpSuffixLocked("/recce", "_PN.csv");
    hudLittleFsRecoverDirTmpSuffixLocked("/recce", "_META.ini");
    File dir = LittleFS.open("/recce");
    if (dir && dir.isDirectory()) {
      File entry = dir.openNextFile();
      while (entry && cnt < MAX_SAVED_RECCES) {
        recceFeedWdt();
        const char *en = entry.name();
        if (en) {
          const char *slash = strrchr(en, '/');
          const char *fn = slash ? (slash + 1) : en;
          size_t fnLen = strlen(fn);
          if (fnLen > 7 && strcasecmp(fn + fnLen - 7, "_PN.csv") == 0) {
            RecceFileEntry &e = staged[cnt];
            e = {};
            e.passNum = 1;
            e.sepGates = true;
            snprintf(e.filename, sizeof(e.filename), "%s", fn);
            char stem[40] = "";
            size_t stemLen = std::min<size_t>(fnLen - 7U, sizeof(stem) - 1U);
            memcpy(stem, fn, stemLen);
            stem[stemLen] = '\0';
            snprintf(e.basePath, sizeof(e.basePath), "/recce/%s", stem);

            // Default display name + pass from filename T4S3_<SLUG>_P<N>
            const char *dispStart =
                (strncasecmp(stem, "T4S3_", 5) == 0) ? (stem + 5) : stem;
            snprintf(e.displayName, sizeof(e.displayName), "%s", dispStart);
            char *pTag = strrchr(e.displayName, '_');
            if (pTag && (pTag[1] == 'P' || pTag[1] == 'p') &&
                isdigit((unsigned char)pTag[2])) {
              e.passNum = (uint8_t)constrain(atoi(pTag + 2), 1, 255);
              *pTag = '\0';
            }

            // Inspect CSV for note count & fallback last distance
            uint16_t rowCnt = 0;
            uint32_t maxDistM = 0;
            static char s_scanLine[192];
            bool firstLine = true;
            uint16_t lineIter = 0;
            while (entry.available()) {
              if ((++lineIter & 0x1FU) == 0) {
                recceFeedWdt();
                vTaskDelay(1);
              }
              size_t rd = entry.readBytesUntil('\n', s_scanLine,
                                               sizeof(s_scanLine) - 1);
              s_scanLine[rd] = '\0';
              if (rd == sizeof(s_scanLine) - 1) {
                drainLineTail(entry, 2048);
              }
              if (firstLine) {
                firstLine = false;
                if (strncasecmp(s_scanLine, "idx,", 4) == 0)
                  continue;
              }
              if (rd < 5)
                continue;
              const char *lp = s_scanLine;
              char col0[16], col1[16];
              nextCsvField(lp, col0, sizeof(col0));
              nextCsvField(lp, col1, sizeof(col1));
              if (col1[0]) {
                uint32_t dm = (uint32_t)strtoul(col1, nullptr, 10);
                if (dm > maxDistM)
                  maxDistM = dm;
                rowCnt++;
              }
            }
            e.noteCount = rowCnt;
            e.lengthKm =
                (maxDistM > 0) ? ((float)(maxDistM + 100U) / 1000.0f) : 0.0f;
            char metaPath[64];
            snprintf(metaPath, sizeof(metaPath), "%s_META.ini", e.basePath);
            if (LittleFS.exists(metaPath)) {
              parseMetaIniLocked(metaPath, e);
            }
            cnt++;
          }
        }
        entry.close();
        vTaskDelay(1);
        entry = dir.openNextFile();
      }
      dir.close();
    } else if (dir) {
      dir.close();
    }
    if (lockNotes(50)) {
      if (cnt > 0) {
        memcpy(savedList_, staged, (size_t)cnt * sizeof(RecceFileEntry));
      }
      savedCount_.store(cnt, std::memory_order_release);
      unlockNotes();
    }
    free(staged);
  }

  struct LoadedRecceApply {
    bool ok = false;
    RecceFileEntry entry = {};
    uint16_t loadedCnt = 0;
    uint32_t lastDistM = 0;
    bool ghostLoaded = false;
    float ghostTotalSec = 0.0f;
  };

  void loadGhostForSlugLocked(const char *slug, bool &outLoaded,
                              float &outTotalSec) {
    outLoaded = false;
    outTotalSec = 0.0f;
    if (!ghostRefBins_ || !slug || !slug[0])
      return;
    char gPath[48];
    snprintf(gPath, sizeof(gPath), "/recce/GHOST_%s.bin", slug);
    bool loaded = false;
    float totalSec = 0.0f;
    uint16_t cnt = 0;
    File gf = hudLittleFsOpenReadWithTmpFallbackLocked(gPath);
    if (gf && gf.size() >= 12) {
      uint32_t magic = 0;
      float tot = 0.0f;
      uint16_t n = 0;
      uint16_t res = 0;
      if (gf.read((uint8_t *)&magic, 4) == 4 &&
          gf.read((uint8_t *)&tot, 4) == 4 && gf.read((uint8_t *)&n, 2) == 2 &&
          gf.read((uint8_t *)&res, 2) == 2 && magic == 0x52474831UL && n >= 2 &&
          n <= hud_pure::MAX_STAGE_GHOST_BINS && isfinite(tot) && tot > 1.0f) {
        const size_t bytes = (size_t)n * sizeof(float);
        float *tmpBins = (float *)ps_malloc(bytes);
        if (!tmpBins)
          tmpBins = (float *)malloc(bytes);
        if (tmpBins) {
          bool ok = (gf.read((uint8_t *)tmpBins, bytes) == bytes);
          if (ok) {
            for (uint16_t i = 0; i < n; i++) {
              if (!isfinite(tmpBins[i]) || tmpBins[i] < 0.0f) {
                ok = false;
                break;
              }
            }
          }
          if (ok && ghostMux_ &&
              xSemaphoreTake(ghostMux_, pdMS_TO_TICKS(30)) == pdTRUE) {
            memcpy(ghostRefBins_, tmpBins, bytes);
            ghostRefCount_ = n;
            ghostRefTotalSec_ = tot;
            ghostRefValid_.store(true, std::memory_order_release);
            loaded = true;
            totalSec = tot;
            cnt = n;
            xSemaphoreGive(ghostMux_);
          }
          free(tmpBins);
        }
      }
    }
    if (gf)
      gf.close();
    if (!loaded && ghostMux_ &&
        xSemaphoreTake(ghostMux_, pdMS_TO_TICKS(20)) == pdTRUE) {
      ghostRefCount_ = 0;
      ghostRefTotalSec_ = 0.0f;
      ghostRefValid_.store(false, std::memory_order_release);
      xSemaphoreGive(ghostMux_);
    }
    (void)cnt;
    outLoaded = loaded;
    outTotalSec = totalSec;
  }

  void saveGhostForSlugLocked(const char *slug) {
    if (!ghostRefBins_ || !slug || !slug[0])
      return;
    char gPath[48];
    snprintf(gPath, sizeof(gPath), "/recce/GHOST_%s.bin", slug);
    float *snap =
        (float *)ps_malloc(hud_pure::MAX_STAGE_GHOST_BINS * sizeof(float));
    if (!snap)
      snap = (float *)malloc(hud_pure::MAX_STAGE_GHOST_BINS * sizeof(float));
    if (!snap)
      return;
    uint16_t cnt = 0;
    float tot = 0.0f;
    if (ghostMux_ && xSemaphoreTake(ghostMux_, pdMS_TO_TICKS(25)) == pdTRUE) {
      cnt = ghostRefCount_;
      tot = ghostRefTotalSec_;
      if (cnt > 0 && cnt <= hud_pure::MAX_STAGE_GHOST_BINS) {
        memcpy(snap, ghostRefBins_, (size_t)cnt * sizeof(float));
      }
      xSemaphoreGive(ghostMux_);
    }
    if (cnt >= 4 && tot > 1.0f) {
      const size_t bytes = (size_t)cnt * sizeof(float);
      const size_t totalBytes = 12U + bytes;
      (void)hudLittleFsWriteAtomicLocked(
          gPath,
          [&](File &gf) -> bool {
            uint32_t magic = 0x52474831UL;
            uint16_t res = 1;
            const size_t w1 = gf.write((const uint8_t *)&magic, 4);
            const size_t w2 = gf.write((const uint8_t *)&tot, 4);
            const size_t w3 = gf.write((const uint8_t *)&cnt, 2);
            const size_t w4 = gf.write((const uint8_t *)&res, 2);
            const size_t w5 = gf.write((const uint8_t *)snap, bytes);
            return (w1 == 4U && w2 == 4U && w3 == 2U && w4 == 2U &&
                    w5 == bytes);
          },
          totalBytes, totalBytes);
    }
    free(snap);
  }

  bool loadSavedRecceLocked(uint8_t idx, LoadedRecceApply &outApply) {
    outApply = {};
    if (!savedList_ || !notes_)
      return false;
    RecceFileEntry entry = {};
    bool validEntry = false;
    if (lockNotes(30)) {
      uint8_t sc = savedCount_.load(std::memory_order_acquire);
      if (idx < sc && idx < MAX_SAVED_RECCES) {
        entry = savedList_[idx];
        validEntry = true;
      }
      unlockNotes();
    }
    if (!validEntry)
      return false;
    char csvPath[64];
    snprintf(csvPath, sizeof(csvPath), "%s_PN.csv", entry.basePath);
    File f = hudLittleFsOpenReadWithTmpFallbackLocked(csvPath);
    if (!f)
      return false;

    RecceNote *tmpNotes = (RecceNote *)ps_calloc(MAX_NOTES, sizeof(RecceNote));
    if (!tmpNotes)
      tmpNotes = (RecceNote *)calloc(MAX_NOTES, sizeof(RecceNote));
    if (!tmpNotes) {
      f.close();
      return false;
    }

    struct LoadScratch {
      char line[220];
      char cIdx[12], cDist[16], cGap[16], cDir[16], cGrd[12], cMods[72],
          cSev[16], cLat[24], cLon[24], cAuto[8];
    };
    static LoadScratch s_ld; // guarded by caller holding xSdMutex
    uint16_t loadedCnt = 0;
    bool firstLine = true;
    uint16_t lineIter = 0;
    while (f.available() && loadedCnt < noteCap_) {
      if ((++lineIter & 0x0FU) == 0) {
        recceFeedWdt();
        vTaskDelay(1);
      }
      size_t rd = f.readBytesUntil('\n', s_ld.line, sizeof(s_ld.line) - 1);
      s_ld.line[rd] = '\0';
      if (rd == sizeof(s_ld.line) - 1) {
        drainLineTail(f, 2048);
      }
      while (rd > 0 && (s_ld.line[rd - 1] == '\r' || s_ld.line[rd - 1] == ' '))
        s_ld.line[--rd] = '\0';
      if (firstLine) {
        firstLine = false;
        if (strncasecmp(s_ld.line, "idx,", 4) == 0)
          continue;
      }
      if (rd < 5)
        continue;
      const char *lp = s_ld.line;
      nextCsvField(lp, s_ld.cIdx, sizeof(s_ld.cIdx));
      nextCsvField(lp, s_ld.cDist, sizeof(s_ld.cDist));
      nextCsvField(lp, s_ld.cGap, sizeof(s_ld.cGap));
      nextCsvField(lp, s_ld.cDir, sizeof(s_ld.cDir));
      nextCsvField(lp, s_ld.cGrd, sizeof(s_ld.cGrd));
      nextCsvField(lp, s_ld.cMods, sizeof(s_ld.cMods));
      nextCsvField(lp, s_ld.cSev, sizeof(s_ld.cSev));
      nextCsvField(lp, s_ld.cLat, sizeof(s_ld.cLat));
      nextCsvField(lp, s_ld.cLon, sizeof(s_ld.cLon));
      nextCsvField(lp, s_ld.cAuto, sizeof(s_ld.cAuto));
      if (!s_ld.cDir[0])
        continue;
      RecceNote &n = tmpNotes[loadedCnt];
      n = {};
      n.distM = (uint32_t)strtoul(s_ld.cDist, nullptr, 10);
      strlcpy(n.dir, s_ld.cDir, sizeof(n.dir));
      n.grade = (uint8_t)constrain(atoi(s_ld.cGrd), 0, 6);
      strlcpy(n.mods, s_ld.cMods, sizeof(n.mods));
      if (s_ld.cSev[0])
        strlcpy(n.sev, s_ld.cSev, sizeof(n.sev));
      else
        computeSeverity(n);
      double parsedLat = s_ld.cLat[0] ? atof(s_ld.cLat) : 0.0;
      double parsedLon = s_ld.cLon[0] ? atof(s_ld.cLon) : 0.0;
      n.lat =
          (isfinite(parsedLat) && fabs(parsedLat) <= 90.0) ? parsedLat : 0.0;
      n.lon =
          (isfinite(parsedLon) && fabs(parsedLon) <= 180.0) ? parsedLon : 0.0;
      n.isAuto = (atoi(s_ld.cAuto) != 0);
      n.spoken = false;
      loadedCnt++;
    }
    f.close();

    if (loadedCnt == 0) {
      free(tmpNotes);
      showHudToast(S.uiLang == LANG_ES ? "RECCE VACÍO" : "EMPTY RECCE FILE",
                   COLOR_AMBER, 1100);
      return false;
    }

    // Sort off-lock before copying into shared notes_ array
    for (uint16_t i = 1; i < loadedCnt; i++) {
      RecceNote key = tmpNotes[i];
      int j = (int)i - 1;
      while (j >= 0 && tmpNotes[j].distM > key.distM) {
        tmpNotes[j + 1] = tmpNotes[j];
        j--;
      }
      tmpNotes[j + 1] = key;
    }
    const uint32_t lastDistM = tmpNotes[loadedCnt - 1].distM;

    if (lockNotes(50)) {
      memcpy(notes_, tmpNotes, (size_t)loadedCnt * sizeof(RecceNote));
      noteCount_.store(loadedCnt, std::memory_order_release);
      unlockNotes();
    }
    free(tmpNotes);

    unsavedDirty_.store(false, std::memory_order_relaxed);
    if (entry.stageId[0] && lockNotes(25)) {
      strlcpy(pendingLinkedStageId_, entry.stageId,
              sizeof(pendingLinkedStageId_));
      unlockNotes();
      pendingLinkedStageReady_.store(true, std::memory_order_release);
    }
    char gSlug[16] = "";
    hud_pure::sanitizeFileSlug(entry.displayName, gSlug, sizeof(gSlug), 12);
    if (!gSlug[0])
      snprintf(gSlug, sizeof(gSlug), "STAGE");
    bool gLoaded = false;
    float gTotalSec = 0.0f;
    loadGhostForSlugLocked(gSlug, gLoaded, gTotalSec);

    outApply.ok = true;
    outApply.entry = entry;
    outApply.loadedCnt = loadedCnt;
    outApply.lastDistM = lastDistM;
    outApply.ghostLoaded = gLoaded;
    outApply.ghostTotalSec = gTotalSec;
    return true;
  }

  void deleteSavedRecceLocked(uint8_t idx, char *outDeletedFile,
                              size_t outDeletedCap) {
    if (outDeletedFile && outDeletedCap > 0)
      outDeletedFile[0] = '\0';
    if (!savedList_)
      return;
    RecceFileEntry entry = {};
    bool validEntry = false;
    if (lockNotes(30)) {
      uint8_t sc = savedCount_.load(std::memory_order_acquire);
      if (idx < sc && idx < MAX_SAVED_RECCES) {
        entry = savedList_[idx];
        validEntry = true;
      }
      unlockNotes();
    }
    if (!validEntry)
      return;
    static const char *const kExts[5] = {"_PN.csv", "_PN.txt", "_JM.csv",
                                         "_C.h", "_META.ini"};
    for (int i = 0; i < 5; i++) {
      char p[64];
      snprintf(p, sizeof(p), "%s%s", entry.basePath, kExts[i]);
      if (LittleFS.exists(p))
        LittleFS.remove(p);
    }
    if (outDeletedFile && outDeletedCap > 0) {
      strlcpy(outDeletedFile, entry.filename, outDeletedCap);
    }
    scanSavedListLocked();
  }

  void sortNotesByDistLocked(int16_t *trackIdx = nullptr,
                             int16_t *trackIdx2 = nullptr) {
    uint16_t nc = noteCount_.load(std::memory_order_relaxed);
    if (!notes_ || nc < 2)
      return;
    int16_t tracked1 = trackIdx ? *trackIdx : -1;
    int16_t tracked2 = trackIdx2 ? *trackIdx2 : -1;
    for (uint16_t i = 1; i < nc; i++) {
      RecceNote key = notes_[i];
      bool isTracked1 = (tracked1 == (int16_t)i);
      bool isTracked2 = (tracked2 == (int16_t)i);
      int j = (int)i - 1;
      while (j >= 0 && notes_[j].distM > key.distM) {
        notes_[j + 1] = notes_[j];
        if (tracked1 == (int16_t)j)
          tracked1 = (int16_t)(j + 1);
        if (tracked2 == (int16_t)j)
          tracked2 = (int16_t)(j + 1);
        j--;
      }
      notes_[j + 1] = key;
      if (isTracked1)
        tracked1 = (int16_t)(j + 1);
      if (isTracked2)
        tracked2 = (int16_t)(j + 1);
    }
    if (trackIdx)
      *trackIdx = tracked1;
    if (trackIdx2)
      *trackIdx2 = tracked2;
  }

  bool interpolateCoordForDistLocked(float distM, double &outLat,
                                     double &outLon) const {
    uint16_t cc = crumbCount_.load(std::memory_order_relaxed);
    if (!crumbs_ || cc == 0)
      return false;
    if (cc == 1 || distM <= crumbs_[0].distM) {
      outLat = crumbs_[0].lat;
      outLon = crumbs_[0].lon;
      return true;
    }
    if (distM >= crumbs_[cc - 1].distM) {
      outLat = crumbs_[cc - 1].lat;
      outLon = crumbs_[cc - 1].lon;
      return true;
    }
    for (uint16_t i = 0; i + 1 < cc; i++) {
      if (distM >= crumbs_[i].distM && distM <= crumbs_[i + 1].distM) {
        float span = crumbs_[i + 1].distM - crumbs_[i].distM;
        float t = (span > 0.01f) ? ((distM - crumbs_[i].distM) / span) : 0.0f;
        outLat = crumbs_[i].lat + (crumbs_[i + 1].lat - crumbs_[i].lat) * t;
        outLon = crumbs_[i].lon + (crumbs_[i + 1].lon - crumbs_[i].lon) * t;
        return true;
      }
    }
    return false;
  }

  void pushCornerK(float d, float absK) {
    if (cornerSampleCount_ < MAX_CORNER_K) {
      cornerDistBuf_[cornerSampleCount_] = d;
      cornerKBuf_[cornerSampleCount_] = absK;
      cornerSampleCount_++;
    }
  }

  bool findMengerCurvature(float &outSignedK) const {
    if (!crumbs_ || !lockNotes(10))
      return false;
    uint16_t cc = crumbCount_.load(std::memory_order_acquire);
    if (cc < 4) {
      unlockNotes();
      return false;
    }
    const RecceGpsPt p3 = crumbs_[cc - 1];
    int idx2 = -1, idx1 = -1;
    for (int i = (int)cc - 2; i >= 0; i--) {
      float ds = p3.distM - crumbs_[i].distM;
      if (idx2 < 0 && ds >= 10.0f)
        idx2 = i;
      if (ds >= 20.0f) {
        idx1 = i;
        break;
      }
    }
    if (idx1 < 0 || idx2 < 0) {
      unlockNotes();
      return false;
    }

    const RecceGpsPt p1 = crumbs_[idx1];
    const RecceGpsPt p2 = crumbs_[idx2];
    unlockNotes();

    return hud_pure::computeMengerCurvature(p1.xM, p1.yM, p2.xM, p2.yM, p3.xM,
                                            p3.yM, outSignedK);
  }

  void computeSeverity(RecceNote &n) {
    if (strstr(n.mods, "DANGER") || strstr(n.mods, "SQUARE") ||
        strstr(n.dir, "HP") || (n.grade > 0 && n.grade <= 2)) {
      strcpy(n.sev, "RED");
    } else if ((n.grade > 0 && n.grade <= 4) || strstr(n.mods, "CAUTION") ||
               strstr(n.mods, "WATER") || strcmp(n.dir, "CHICANE") == 0) {
      strcpy(n.sev, "AMBER");
    } else {
      strcpy(n.sev, "GREEN");
    }
  }

  void finalizeCorner(float dEndM) {
    inCorner_ = false;
    float arcLen = dEndM - cornerStartM_;
    if (arcLen < 12.0f ||
        noteCount_.load(std::memory_order_acquire) >= noteCap_)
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

    // Compare entry third vs exit third curvature + total arc length
    const float t1M = cornerStartM_ + arcLen * 0.33f;
    const float t2M = cornerStartM_ + arcLen * 0.67f;
    float sum1 = 0, sum3 = 0, sumK = 0;
    int c1 = 0, c3 = 0;
    for (uint16_t i = 0; i < cornerSampleCount_; i++) {
      sumK += cornerKBuf_[i];
      if (cornerDistBuf_[i] <= t1M) {
        sum1 += cornerKBuf_[i];
        c1++;
      } else if (cornerDistBuf_[i] >= t2M) {
        sum3 += cornerKBuf_[i];
        c3++;
      }
    }
    const float m1 = c1 ? (sum1 / (float)c1) : 0.0f;
    const float m3 = c3 ? (sum3 / (float)c3) : 0.0f;
    const float meanK =
        cornerSampleCount_ ? (sumK / (float)cornerSampleCount_) : cornerPeakK_;
    const float estTurnDeg = meanK * arcLen * (float)(180.0 / M_PI);
    const bool isSquare =
        (!isHp && estTurnDeg >= 78.0f && estTurnDeg <= 112.0f &&
         peakR < 22.0f && arcLen < 36.0f);

    char mods[64] = "";
    auto addLiveMod = [&](const char *tok) {
      if (!tok || !tok[0])
        return;
      if (mods[0])
        strlcat(mods, "|", sizeof(mods));
      strlcat(mods, tok, sizeof(mods));
    };
    if (isSquare) {
      addLiveMod("SQUARE");
    } else if (!isHp) {
      if (estTurnDeg >= 95.0f || arcLen >= 115.0f ||
          (grade <= 2 && estTurnDeg >= 80.0f && arcLen >= 42.0f))
        addLiveMod("LONG");
      else if (estTurnDeg >= 68.0f || arcLen >= 70.0f)
        addLiveMod("HALF LONG");
      else if (estTurnDeg < 32.0f && arcLen < 30.0f)
        addLiveMod("SHORT");

      if (arcLen >= 28.0f && m1 > 0.0f && m3 > m1 * 1.35f)
        addLiveMod("TIGHTENS");
      else if (arcLen >= 28.0f && m1 > 0.0f && m3 < m1 * 0.72f)
        addLiveMod("OPENS");
    }

    if (S.recce.autoMode == 2) {
      const uint8_t stIdx = (S.stageIdx < STAGE_COUNT) ? S.stageIdx : 0;
      bool added = false;
      if (lockNotes(30)) {
        uint16_t nc = noteCount_.load(std::memory_order_relaxed);
        if (notes_ && nc < noteCap_) {
          RecceNote &n = notes_[nc];
          n.distM = (uint32_t)max(0.0f, cornerStartM_ - 10.0f);
          strncpy(n.dir, dirStr, sizeof(n.dir) - 1);
          n.dir[sizeof(n.dir) - 1] = '\0';
          n.grade = isHp ? 0 : grade;
          strncpy(n.mods, mods, sizeof(n.mods) - 1);
          n.mods[sizeof(n.mods) - 1] = '\0';
          computeSeverity(n);
          n.lat = (cornerStartLat_ != 0.0)
                      ? cornerStartLat_
                      : ((S.gpsLat != 0.0) ? S.gpsLat : STAGES[stIdx].lat0);
          n.lon = (cornerStartLon_ != 0.0)
                      ? cornerStartLon_
                      : ((S.gpsLon != 0.0) ? S.gpsLon : STAGES[stIdx].lon0);
          n.isAuto = true;
          n.spoken = false;
          nc++;
          noteCount_.store(nc, std::memory_order_relaxed);
          int16_t selTrack = (nc > 1) ? (int16_t)S.recce.selectedNoteIdx : 0;
          sortNotesByDistLocked(&selTrack, &S.recce.editingNoteIdx);
          S.recce.selectedNoteIdx = (uint8_t)constrain((int)selTrack, 0, 255);
          S.recce.noteCount = nc;
          added = true;
        }
        unlockNotes();
      }
      if (added) {
        unsavedDirty_.store(true, std::memory_order_relaxed);
        S.recce.notesRevision++;
      }
    } else {
      strncpy(S.recce.draftDir, dirStr, sizeof(S.recce.draftDir) - 1);
      S.recce.draftDir[sizeof(S.recce.draftDir) - 1] = '\0';
      S.recce.draftGrade = isHp ? 0 : grade;
      strncpy(S.recce.draftMods, mods, sizeof(S.recce.draftMods) - 1);
      S.recce.draftMods[sizeof(S.recce.draftMods) - 1] = '\0';
      assistReady_ = true;
      showHudToast(S.uiLang == LANG_ES ? "CURVA DETECTADA -> MARCAR"
                                       : "CORNER DETECTED -> PRESS MARK",
                   COLOR_CYAN, 1100);
    }
  }
};

// ============================================================================
// 25Hz INTERNAL FLASH (LittleFS) TELEMETRY LOGGER (16KB PSRAM WRITE BUFFER)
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
  bool obdActive;
};

// Packed binary telemetry format (.TLB v1): 16-byte header + 28-byte fixed
// records (~4x smaller than ASCII CSV)
struct __attribute__((packed)) TlbHeader {
  char magic[4];      // "TLB1"
  uint8_t version;    // 1
  uint8_t recordSize; // 28
  uint8_t nominalHz;  // 25, 10, or 5
  uint8_t flags;      // bit0 = evMode
  uint32_t startMs;   // millis() at file open
  uint32_t reserved;  // 0
};
static_assert(sizeof(TlbHeader) == 16, "TlbHeader must be 16 bytes");

struct __attribute__((packed)) TlbRecord {
  uint32_t elapsedMs;    // elapsed ms since run start
  int32_t latE7;         // latitude * 1e7
  int32_t lonE7;         // longitude * 1e7
  uint16_t speedCmS;     // speed in 0.01 m/s
  int16_t latGmG;        // lateral G * 1000
  int16_t lonGmG;        // -longG * 1000 (positive = accel, negative = brake)
  uint16_t rpm;          // engine RPM (0 if no OBD)
  int16_t boostOrEvKw10; // ICE: boostBar * 100 | EV: evPowerKw * 10
  int8_t tempOrSoc;      // ICE: ectC (-40..127) | EV: evSocPct (0..100)
  int8_t micDbFs;        // -120..0 dBFS
  uint8_t gearSats; // low nibble = gear (0..15), high nibble = min(15, sats)
  uint8_t hdopX10;  // hdop * 10 (0..255)
  uint8_t syncCode; // 0=none, 1=LAUNCH_SYNC, 2=CLAP_SYNC, 3=LAP_SYNC,
                    // 4=SPLIT_SYNC, 5=STOP_SYNC
  uint8_t flags;    // bit0=obdActive, bit1=evMode, bit2=evBmsValid,
                    // bit3=stationaryHeartbeat
};
static_assert(sizeof(TlbRecord) == 28, "TlbRecord must be 28 bytes");

class TelemetryLogger {
public:
  static constexpr size_t MIN_FREE_FLASH_BYTES =
      384UL * 1024UL; // Halt logging & warn user instead of deleting old data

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

  void requestDiscardFile() {
    pendingCmd_.store(LOG_CMD_DISCARD, std::memory_order_release);
  }

  void requestFlush() {
    uint8_t expected = LOG_CMD_NONE;
    pendingCmd_.compare_exchange_strong(expected, LOG_CMD_FLUSH,
                                        std::memory_order_release,
                                        std::memory_order_relaxed);
  }

  bool isOpen() const { return fileOpen_.load(std::memory_order_acquire); }

  uint32_t loggedRows() const {
    return loggedRows_.load(std::memory_order_relaxed);
  }

  uint8_t lastOpenErr() const {
    return lastOpenErr_.load(std::memory_order_relaxed);
  }

  void processPending() {
    uint8_t cmd = pendingCmd_.exchange(LOG_CMD_NONE, std::memory_order_acq_rel);
    bool lockBusy = false;
    if (cmd == LOG_CMD_START) {
      startNewFile(pendingStageIdx_.load(std::memory_order_acquire), &lockBusy);
    } else if (cmd == LOG_CMD_CLOSE) {
      closeFile(&lockBusy);
    } else if (cmd == LOG_CMD_DISCARD) {
      discardFile(&lockBusy);
    } else if (cmd == LOG_CMD_FLUSH) {
      flushPending(&lockBusy);
    }
    if (lockBusy && cmd != LOG_CMD_NONE) {
      uint8_t expected = LOG_CMD_NONE;
      pendingCmd_.compare_exchange_strong(
          expected, cmd, std::memory_order_release, std::memory_order_relaxed);
    }
  }

  bool startNewFile(uint8_t stageIdx = 255, bool *outLockBusy = nullptr) {
    if (outLockBusy)
      *outLockBusy = false;
    if (!S.littleFsOk || !xSdMutex) {
      lastOpenErr_.store(1, std::memory_order_relaxed);
      return false;
    }

    if (!csvBuf_) {
      csvBuf_ = (char *)ps_malloc(CSV_BUF_CAP);
      if (!csvBuf_)
        csvBuf_ = (char *)malloc(CSV_BUF_CAP);
    }
    if (!gzComp_) {
      gzComp_ = (tdefl_compressor *)ps_malloc(sizeof(tdefl_compressor));
    }
    if (!gzOutBuf_) {
      gzOutBuf_ = (uint8_t *)ps_malloc(GZ_OUT_CAP);
    }
    const bool nextUseGzip =
        (csvBuf_ != nullptr && gzComp_ != nullptr && gzOutBuf_ != nullptr);

    char dateStr[8] = "700101";
    char trkSlug[8] = "FREE";
    char drvSlug[5] = "DRV";
    uint16_t stintNum = 1;
    UiLang toastLang = LANG_EN;
    uint8_t rateMode = 0;
    bool evModeSnap = false;
    bool utcOk = false;
    if (xDataMutex && xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(25)) == pdTRUE) {
      utcOk = (S.utcValid && S.utcYear >= 2020);
      if (utcOk) {
        snprintf(dateStr, sizeof(dateStr), "%02u%02u%02u",
                 (unsigned)(S.utcYear % 100U), (unsigned)(S.utcMonth % 100U),
                 (unsigned)(S.utcDay % 100U));
      }
      const uint8_t effIdx = (stageIdx < STAGE_COUNT)
                                 ? stageIdx
                                 : (S.stageIdx < STAGE_COUNT ? S.stageIdx : 0);
      const StageDef logSt = hudResolveStage(S, effIdx);
      const char *trkSrc = (logSt.type == TYPE_TRACK && S.activeTrackName[0])
                               ? S.activeTrackName
                               : logSt.name;
      // PlatformIO mklittlefs superblock sets name_max=32 per path component.
      // Keep date(6)+trk(<=5)+drv(<=3)+stint(3)+seq(3)+ext(6)+seps <= 31 chars.
      hud_pure::sanitizeFileSlug(trkSrc, trkSlug, sizeof(trkSlug), 5);
      if (!trkSlug[0])
        snprintf(trkSlug, sizeof(trkSlug), "TRK");
      const DriverProfile &drv =
          S.drivers[S.activeDriverIdx % MAX_DRIVER_PROFILES];
      hud_pure::sanitizeFileSlug(drv.tag[0] ? drv.tag : drv.name, drvSlug,
                                 sizeof(drvSlug), 3);
      if (!drvSlug[0])
        snprintf(drvSlug, sizeof(drvSlug), "DRV");
      stintNum = (S.activeStintNum > 0) ? S.activeStintNum : 1;
      toastLang = S.uiLang;
      rateMode = S.logRateMode;
      evModeSnap = S.evMode;
      xSemaphoreGive(xDataMutex);
    }

    // Mode 3 = LAPS ONLY (timing & delta still run at full 25Hz; skip telemetry
    // file writes)
    if (rateMode == 3) {
      lastOpenErr_.store(2, std::memory_order_relaxed);
      closeFile();
      return false;
    }

    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(120)) != pdTRUE) {
      lastOpenErr_.store(3, std::memory_order_relaxed);
      if (outLockBusy)
        *outLockBusy = true;
      return false;
    }

    if (logFile_) {
      flushBufferLocked();
      recceFeedWdt();
      logFile_.flush();
      logFile_.close();
      recceFeedWdt();
      fileOpen_.store(false, std::memory_order_release);
    }
    useGzip_ = nextUseGzip;
    curLogPath_[0] = '\0';
    csvUsed_ = 0;

    if (!LittleFS.exists("/logs"))
      LittleFS.mkdir("/logs");

    // NO auto-deletion / NO ring-buffer: if flash is full, halt logging & warn
    // user to download via USB (reuse cached FS stats when available to avoid
    // a full LittleFS block-tree walk freeze on every launch)
    size_t totB = (size_t)S.fsTotalKb * 1024UL;
    size_t usedB = (size_t)S.fsUsedKb * 1024UL;
    if (totB == 0 || usedB > totB ||
        (totB - usedB) < (MIN_FREE_FLASH_BYTES * 2UL)) {
      recceFeedWdt();
      totB = LittleFS.totalBytes();
      usedB = LittleFS.usedBytes();
      recceFeedWdt();
      vTaskDelay(1);
    }
    size_t freeB = (totB > usedB) ? (totB - usedB) : 0;
    if (freeB < MIN_FREE_FLASH_BYTES) {
      lastOpenErr_.store(4, std::memory_order_relaxed);
      xSemaphoreGive(xSdMutex);
      updateSharedLogState(true, false, false, false, true, true);
      AudioEngine::instance().enqueueTone(620, 90, 0.40f, 3, 45, true);
      showHudSevereAlert(toastLang == LANG_ES ? "MEMORIA LLENA" : "FLASH FULL",
                         toastLang == LANG_ES ? "NO GRABA · DESCARGA USB"
                                              : "NOT RECORDING · DOWNLOAD USB",
                         COLOR_RED, 2000UL, SEVERE_ICON_FLASH);
      return false;
    }

    uint32_t seq = nextLogSeq();
    char name[80];
    const char *ext = useGzip_ ? "tlb.gz" : "tlb";
    snprintf(name, sizeof(name), "/logs/%s_%s_%s_S%02u_%03lu.%s", dateStr,
             trkSlug, drvSlug, (unsigned)(stintNum % 100U),
             (unsigned long)(seq % 1000UL), ext);
    if (LittleFS.exists(name)) {
      snprintf(name, sizeof(name), "/logs/L%06lu.%s",
               (unsigned long)(seq % 1000000UL), ext);
    }

    logFile_ = LittleFS.open(name, "w");
    if (!logFile_) {
      snprintf(name, sizeof(name), "/logs/L%06lu.%s",
               (unsigned long)(seq % 1000000UL), ext);
      logFile_ = LittleFS.open(name, "w");
    }
    if (logFile_) {
      snprintf(curLogPath_, sizeof(curLogPath_), "%s", name);
      TlbHeader hdr = {};
      hdr.magic[0] = 'T';
      hdr.magic[1] = 'L';
      hdr.magic[2] = 'B';
      hdr.magic[3] = '1';
      hdr.version = 1;
      hdr.recordSize = (uint8_t)sizeof(TlbRecord);
      hdr.nominalHz = (rateMode == 1) ? 25 : ((rateMode == 2) ? 5 : 10);
      hdr.flags = evModeSnap ? 0x01U : 0x00U;
      hdr.startMs = millis();
      hdr.reserved = 0;
      bool hdrOk = false;
      if (useGzip_) {
        hdrOk = writeGzipMemberLocked((const uint8_t *)&hdr, sizeof(hdr));
      } else {
        size_t hdrBytes = logFile_.write((const uint8_t *)&hdr, sizeof(hdr));
        hdrOk = (hdrBytes == sizeof(hdr));
      }
      if (hdrOk) {
        logFile_.flush();
      }
      if (!hdrOk || logFile_.getWriteError()) {
        lastOpenErr_.store(6, std::memory_order_relaxed);
        Serial.printf("[TLOG] hdr_fail path=%s gz=%d\n", name,
                      useGzip_ ? 1 : 0);
        logFile_.close();
        if (name[0] && LittleFS.exists(name)) {
          LittleFS.remove(name);
        }
        curLogPath_[0] = '\0';
        fileOpen_.store(false, std::memory_order_release);
        xSemaphoreGive(xSdMutex);
        updateSharedLogState(true, false, false, false, true, true);
        AudioEngine::instance().enqueueTone(620, 90, 0.40f, 3, 45, true);
        showHudSevereAlert(
            toastLang == LANG_ES ? "MEMORIA LLENA" : "FLASH FULL",
            toastLang == LANG_ES ? "NO GRABA · DESCARGA USB"
                                 : "NOT RECORDING · DOWNLOAD USB",
            COLOR_RED, 2000UL, SEVERE_ICON_FLASH);
        return false;
      }
      flushCounter_ = 0;
      errStreak_ = 0;
      lastWriteMs_ = 0;
      lastFlushMs_ = millis();
      activeRateMode_ = rateMode;
    } else {
      lastOpenErr_.store(5, std::memory_order_relaxed);
      Serial.printf("[TLOG] open_fail path=%s\n", name);
      if (hudLittleFsFreeBytesLocked() < MIN_FREE_FLASH_BYTES) {
        hudLittleFsRaiseStorageFullWarn();
      }
    }
    bool opened = (bool)logFile_;
    if (opened) {
      loggedRows_.store(0, std::memory_order_relaxed);
      lastOpenErr_.store(0, std::memory_order_relaxed);
    }
    fileOpen_.store(opened, std::memory_order_release);
    xSemaphoreGive(xSdMutex);
    updateSharedLogState(true, opened, opened, false, true, false);
    return opened;
  }

  void flushPending(bool *outLockBusy = nullptr) {
    if (outLockBusy)
      *outLockBusy = false;
    if (!xSdMutex || !fileOpen_.load(std::memory_order_acquire))
      return;
    bool gotLock = false;
    const int attempts = outLockBusy ? 1 : 5;
    for (int a = 0; a < attempts; a++) {
      if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(100)) == pdTRUE) {
        gotLock = true;
        break;
      }
      recceFeedWdt();
    }
    if (gotLock) {
      if (logFile_) {
        flushBufferLocked();
        logFile_.flush();
      }
      xSemaphoreGive(xSdMutex);
    } else if (outLockBusy) {
      *outLockBusy = true;
    }
  }

  void closeFile(bool *outLockBusy = nullptr) {
    if (outLockBusy)
      *outLockBusy = false;
    if (!xSdMutex)
      return;
    bool gotLock = false;
    const int attempts = outLockBusy ? 1 : 15;
    for (int a = 0; a < attempts; a++) {
      if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(outLockBusy ? 150 : 100)) ==
          pdTRUE) {
        gotLock = true;
        break;
      }
      recceFeedWdt();
    }
    if (gotLock) {
      if (logFile_) {
        flushBufferLocked();
        recceFeedWdt();
        logFile_.flush();
        logFile_.close();
        recceFeedWdt();
      }
      csvUsed_ = 0;
      curLogPath_[0] = '\0';
      fileOpen_.store(false, std::memory_order_release);
      if (!outLockBusy) {
        pendingCmd_.store(LOG_CMD_NONE, std::memory_order_release);
      }
      xSemaphoreGive(xSdMutex);
      updateSharedLogState(true, false, false, false, false, false);
    } else if (outLockBusy) {
      *outLockBusy = true;
    }
  }

  void discardFile(bool *outLockBusy = nullptr) {
    if (outLockBusy)
      *outLockBusy = false;
    if (!xSdMutex)
      return;
    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(150)) == pdTRUE) {
      char pathToDel[80] = "";
      if (curLogPath_[0]) {
        snprintf(pathToDel, sizeof(pathToDel), "%s", curLogPath_);
      }
      if (logFile_) {
        logFile_.close();
      }
      csvUsed_ = 0;
      curLogPath_[0] = '\0';
      fileOpen_.store(false, std::memory_order_release);
      if (pathToDel[0] && S.littleFsOk && LittleFS.exists(pathToDel)) {
        LittleFS.remove(pathToDel);
      }
      if (!outLockBusy) {
        pendingCmd_.store(LOG_CMD_NONE, std::memory_order_release);
      }
      xSemaphoreGive(xSdMutex);
      updateSharedLogState(true, false, true, false, false, false);
    } else if (outLockBusy) {
      *outLockBusy = true;
    }
  }

  static uint8_t encodeSyncTag(const char *tag) {
    if (!tag || !tag[0])
      return 0;
    if (strstr(tag, "LAUNCH"))
      return 1;
    if (strstr(tag, "CLAP"))
      return 2;
    if (strstr(tag, "LAP"))
      return 3;
    if (strstr(tag, "SPLIT"))
      return 4;
    if (strstr(tag, "STOP"))
      return 5;
    return 1;
  }

  void logRow25Hz(const TelemetryLogSample &smp) {
    if (!S.littleFsOk || !fileOpen_.load(std::memory_order_acquire) ||
        !xSdMutex)
      return;
    if (activeRateMode_ == 3)
      return;

    // Peek pending sync tag before taking xSdMutex so transient mutex
    // contention never drops a CLAP/LAUNCH/LAP sync tag.
    bool hasPendingTag = false;
    portENTER_CRITICAL(&hudFastMux());
    hasPendingTag = (S.pendingSyncTag[0] != '\0');
    portEXIT_CRITICAL(&hudFastMux());

    // Rate decimation (timing & live delta ALWAYS stay 25Hz; only flash logging
    // decimates)
    const uint32_t dtMs = (lastWriteMs_ > 0 && smp.ms >= lastWriteMs_)
                              ? (smp.ms - lastWriteMs_)
                              : 9999UL;
    const uint32_t minIntervalMs =
        (activeRateMode_ == 1) ? 0UL : ((activeRateMode_ == 2) ? 195UL : 95UL);
    const bool stationary = (smp.speedKph < 3.0f);
    const bool periodicFlushDue =
        (csvUsed_ > 0 && (uint32_t)(smp.ms - lastFlushMs_) >= FLUSH_INTERVAL_MS);
    bool wantWriteRow = true;
    if (!hasPendingTag) {
      // Auto-pause while stationary (< 3 km/h): write only 1 heartbeat every 2
      // seconds
      if (stationary && dtMs < 2000UL)
        wantWriteRow = false;
      if (!stationary && dtMs < minIntervalMs)
        wantWriteRow = false;
    }
    if (!wantWriteRow && !periodicFlushDue)
      return;

    if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(8)) != pdTRUE)
      return;

    if (!logFile_) {
      fileOpen_.store(false, std::memory_order_release);
      xSemaphoreGive(xSdMutex);
      return;
    }

    if (!wantWriteRow) {
      bool flushOk = flushBufferLocked();
      bool halted = false;
      if (!flushOk) {
        errStreak_++;
        if (errStreak_ >= 2) {
          logFile_.close();
          curLogPath_[0] = '\0';
          csvUsed_ = 0;
          fileOpen_.store(false, std::memory_order_release);
          halted = true;
        }
      } else {
        errStreak_ = 0;
      }
      xSemaphoreGive(xSdMutex);
      if (halted) {
        updateSharedLogState(true, false, false, false, true, true);
        UiLang l = HudI18n::instance().lang();
        AudioEngine::instance().enqueueTone(620, 90, 0.40f, 3, 45, true);
        showHudSevereAlert(l == LANG_ES ? "MEMORIA LLENA" : "FLASH FULL",
                           l == LANG_ES ? "NO GRABA · DESCARGA USB"
                                        : "NOT RECORDING · DOWNLOAD USB",
                           COLOR_RED, 2000UL, SEVERE_ICON_FLASH);
      }
      return;
    }

    char syncTag[24];
    hudTakeSyncTag(syncTag, sizeof(syncTag));
    const uint8_t syncCode = encodeSyncTag(syncTag);
    lastWriteMs_ = smp.ms;

    TlbRecord rec = {};
    const float safeElapsed =
        (isfinite(smp.elapsedSec) && smp.elapsedSec > 0.0f) ? smp.elapsedSec
                                                            : 0.0f;
    const double safeLat =
        (isfinite(smp.gpsLat) && fabs(smp.gpsLat) <= 90.0) ? smp.gpsLat : 0.0;
    const double safeLon =
        (isfinite(smp.gpsLon) && fabs(smp.gpsLon) <= 180.0) ? smp.gpsLon : 0.0;
    const float safeSpd =
        (isfinite(smp.speedKph) && smp.speedKph > 0.0f) ? smp.speedKph : 0.0f;
    const float safeLatG = isfinite(smp.latG) ? smp.latG : 0.0f;
    const float safeLongG = isfinite(smp.longG) ? smp.longG : 0.0f;
    const float safeEvKw = isfinite(smp.evPowerKw) ? smp.evPowerKw : 0.0f;
    const float safeEvSoc = isfinite(smp.evSocPct) ? smp.evSocPct : 0.0f;
    const float safeBoost = isfinite(smp.boostBar) ? smp.boostBar : 0.0f;
    const float safeMic = isfinite(smp.micDbFs) ? smp.micDbFs : -120.0f;
    const float safeHdop =
        (isfinite(smp.hdop) && smp.hdop >= 0.0f) ? smp.hdop : 25.5f;

    rec.elapsedMs =
        (uint32_t)min(4294967000.0, round((double)safeElapsed * 1000.0));
    rec.latE7 = (int32_t)llround(safeLat * 1e7);
    rec.lonE7 = (int32_t)llround(safeLon * 1e7);
    float spdCmS = max(0.0f, (safeSpd / 3.6f) * 100.0f);
    rec.speedCmS = (uint16_t)min(65535.0f, roundf(spdCmS));
    rec.latGmG =
        (int16_t)constrain((int)lroundf(safeLatG * 1000.0f), -32000, 32000);
    rec.lonGmG =
        (int16_t)constrain((int)lroundf(-safeLongG * 1000.0f), -32000, 32000);
    rec.rpm = smp.obdActive ? smp.rpm : 0U;
    if (smp.evMode) {
      rec.boostOrEvKw10 =
          (int16_t)constrain((int)lroundf(safeEvKw * 10.0f), -32000, 32000);
      rec.tempOrSoc = (int8_t)constrain((int)lroundf(safeEvSoc), 0, 100);
    } else if (smp.obdActive) {
      rec.boostOrEvKw10 =
          (int16_t)constrain((int)lroundf(safeBoost * 100.0f), -32000, 32000);
      rec.tempOrSoc = (int8_t)constrain((int)smp.ectC, -40, 127);
    } else {
      rec.boostOrEvKw10 = 0;
      rec.tempOrSoc = 0;
    }
    rec.micDbFs = (int8_t)constrain((int)lroundf(safeMic), -120, 0);
    const uint8_t gearNib =
        (smp.obdActive ? (uint8_t)min((unsigned)smp.gear, 15U) : 0U) & 0x0FU;
    const uint8_t satNib = ((uint8_t)min((unsigned)smp.sats, 15U)) & 0x0FU;
    rec.gearSats = (uint8_t)((satNib << 4) | gearNib);
    rec.hdopX10 = (uint8_t)constrain((int)lroundf(safeHdop * 10.0f), 0, 255);
    rec.syncCode = syncCode;
    rec.flags =
        (uint8_t)((smp.obdActive ? 0x01U : 0U) | (smp.evMode ? 0x02U : 0U) |
                  (smp.evBmsValid ? 0x04U : 0U) | (stationary ? 0x08U : 0U));

    bool writeOk = true;
    if (csvBuf_) {
      if (csvUsed_ + sizeof(rec) >= CSV_BUF_CAP) {
        writeOk = flushBufferLocked();
      }
      if (writeOk && csvUsed_ + sizeof(rec) < CSV_BUF_CAP) {
        memcpy(csvBuf_ + csvUsed_, &rec, sizeof(rec));
        csvUsed_ += sizeof(rec);
        if (csvUsed_ >= CSV_FLUSH_THRESHOLD ||
            (uint32_t)(smp.ms - lastFlushMs_) >= FLUSH_INTERVAL_MS) {
          writeOk = flushBufferLocked();
        }
      }
    } else {
      size_t n = logFile_.write((const uint8_t *)&rec, sizeof(rec));
      writeOk = (n == sizeof(rec)) && !logFile_.getWriteError();
      if (writeOk && ++flushCounter_ >= 50) {
        logFile_.flush();
        if (logFile_.getWriteError())
          writeOk = false;
        flushCounter_ = 0;
        lastFlushMs_ = smp.ms;
      }
    }

    bool halted = false;
    if (!writeOk) {
      errStreak_++;
      if (errStreak_ >= 2) {
        logFile_.close();
        curLogPath_[0] = '\0';
        csvUsed_ = 0;
        fileOpen_.store(false, std::memory_order_release);
        halted = true;
      }
    } else {
      errStreak_ = 0;
    }
    xSemaphoreGive(xSdMutex);
    if (writeOk) {
      loggedRows_.fetch_add(1U, std::memory_order_relaxed);
    }
    if (halted) {
      updateSharedLogState(true, false, false, false, true, true);
      UiLang l = HudI18n::instance().lang();
      AudioEngine::instance().enqueueTone(620, 90, 0.40f, 3, 45, true);
      showHudSevereAlert(l == LANG_ES ? "MEMORIA LLENA" : "FLASH FULL",
                         l == LANG_ES ? "NO GRABA · DESCARGA USB"
                                      : "NOT RECORDING · DOWNLOAD USB",
                         COLOR_RED, 2000UL, SEVERE_ICON_FLASH);
    }
  }

  static bool compressGzipMember(tdefl_compressor *comp, uint8_t *outBuf,
                                 size_t outCap, const uint8_t *src, size_t len,
                                 size_t &outTotalLen) {
    outTotalLen = 0;
    if (!comp || !outBuf || !src || len == 0 || outCap < 24)
      return false;

    static const uint8_t kGzHdr[10] = {0x1F, 0x8B, 0x08, 0x00, 0x00,
                                       0x00, 0x00, 0x00, 0x00, 0xFF};
    memcpy(outBuf, kGzHdr, 10);

    struct OutCtx {
      uint8_t *buf;
      size_t pos;
      size_t limit;
    } ctx = {outBuf, 10, outCap - 8};

    auto putCb = [](const void *pBuf, int nBytes, void *pUser) -> mz_bool {
      if (nBytes < 0)
        return MZ_FALSE;
      OutCtx *c = static_cast<OutCtx *>(pUser);
      if (c->pos + (size_t)nBytes > c->limit)
        return MZ_FALSE;
      if (nBytes > 0) {
        memcpy(c->buf + c->pos, pBuf, (size_t)nBytes);
        c->pos += (size_t)nBytes;
      }
      return MZ_TRUE;
    };

    if (tdefl_init(comp, putCb, &ctx, TDEFL_GREEDY_PARSING_FLAG | 8) !=
        TDEFL_STATUS_OKAY) {
      return false;
    }
    if (tdefl_compress_buffer(comp, src, len, TDEFL_FINISH) !=
        TDEFL_STATUS_DONE) {
      return false;
    }

    const uint32_t crc = (uint32_t)mz_crc32(MZ_CRC32_INIT, src, len);
    const uint32_t isize = (uint32_t)len;
    size_t p = ctx.pos;
    outBuf[p++] = (uint8_t)(crc & 0xFFU);
    outBuf[p++] = (uint8_t)((crc >> 8) & 0xFFU);
    outBuf[p++] = (uint8_t)((crc >> 16) & 0xFFU);
    outBuf[p++] = (uint8_t)((crc >> 24) & 0xFFU);
    outBuf[p++] = (uint8_t)(isize & 0xFFU);
    outBuf[p++] = (uint8_t)((isize >> 8) & 0xFFU);
    outBuf[p++] = (uint8_t)((isize >> 16) & 0xFFU);
    outBuf[p++] = (uint8_t)((isize >> 24) & 0xFFU);
    outTotalLen = p;
    return true;
  }

  static bool runGzipSelfTest(size_t &outRaw, size_t &outGz) {
    outRaw = 0;
    outGz = 0;
    static constexpr size_t NREC = 64;
    const size_t recBytes = NREC * sizeof(TlbRecord);
    tdefl_compressor *comp =
        (tdefl_compressor *)ps_malloc(sizeof(tdefl_compressor));
    tinfl_decompressor *inf =
        (tinfl_decompressor *)ps_malloc(sizeof(tinfl_decompressor));
    uint8_t *rawBuf = (uint8_t *)ps_malloc(sizeof(TlbHeader) + recBytes);
    uint8_t *gzBuf = (uint8_t *)ps_malloc(4096);
    uint8_t *decBuf = (uint8_t *)ps_malloc(sizeof(TlbHeader) + recBytes);
    if (!comp || !inf || !rawBuf || !gzBuf || !decBuf) {
      if (comp)
        free(comp);
      if (inf)
        free(inf);
      if (rawBuf)
        free(rawBuf);
      if (gzBuf)
        free(gzBuf);
      if (decBuf)
        free(decBuf);
      return false;
    }

    TlbHeader hdr = {};
    hdr.magic[0] = 'T';
    hdr.magic[1] = 'L';
    hdr.magic[2] = 'B';
    hdr.magic[3] = '1';
    hdr.version = 1;
    hdr.recordSize = (uint8_t)sizeof(TlbRecord);
    hdr.nominalHz = 25;
    hdr.startMs = 123456UL;
    memcpy(rawBuf, &hdr, sizeof(TlbHeader));

    TlbRecord *recs = reinterpret_cast<TlbRecord *>(rawBuf + sizeof(TlbHeader));
    for (size_t i = 0; i < NREC; i++) {
      TlbRecord &r = recs[i];
      r = {};
      r.elapsedMs = (uint32_t)(i * 40U);
      r.latE7 = 434796880 + (int32_t)(i * 18);
      r.lonE7 = -37946710 - (int32_t)(i * 12);
      r.speedCmS = (uint16_t)(2200 + (i % 10) * 15);
      r.latGmG = (int16_t)((int)i * 4 - 120);
      r.lonGmG = 180;
      r.rpm = (uint16_t)(4200 + i * 25);
      r.boostOrEvKw10 = 95;
      r.tempOrSoc = 88;
      r.micDbFs = -34;
      r.gearSats = (uint8_t)((12U << 4) | 3U);
      r.hdopX10 = 7;
      r.syncCode = (i == 0) ? 1 : 0;
      r.flags = 0x01U;
    }

    size_t lenHdr = 0, lenRecs = 0;
    bool ok = compressGzipMember(comp, gzBuf, 4096, rawBuf, sizeof(TlbHeader),
                                 lenHdr);
    if (ok) {
      ok = compressGzipMember(comp, gzBuf + lenHdr, 4096 - lenHdr,
                              rawBuf + sizeof(TlbHeader), recBytes, lenRecs);
    }
    if (ok) {
      outRaw = sizeof(TlbHeader) + recBytes;
      outGz = lenHdr + lenRecs;
      auto readLe32 = [](const uint8_t *p) -> uint32_t {
        return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
               ((uint32_t)p[3] << 24);
      };
      const uint32_t crcStd = (uint32_t)mz_crc32(
          MZ_CRC32_INIT, (const unsigned char *)"123456789", 9);
      const uint32_t expCrc1 =
          (uint32_t)mz_crc32(MZ_CRC32_INIT, rawBuf, sizeof(TlbHeader));
      const uint32_t expCrc2 = (uint32_t)mz_crc32(
          MZ_CRC32_INIT, rawBuf + sizeof(TlbHeader), recBytes);
      ok = (outGz < outRaw / 2) && (lenHdr > 18) && (lenRecs > 18) &&
           (gzBuf[0] == 0x1F && gzBuf[1] == 0x8B) &&
           (gzBuf[lenHdr] == 0x1F && gzBuf[lenHdr + 1] == 0x8B) &&
           (crcStd == 0xCBF43926UL) &&
           (readLe32(gzBuf + lenHdr - 8) == expCrc1) &&
           (readLe32(gzBuf + lenHdr - 4) == (uint32_t)sizeof(TlbHeader)) &&
           (readLe32(gzBuf + lenHdr + lenRecs - 8) == expCrc2) &&
           (readLe32(gzBuf + lenHdr + lenRecs - 4) == (uint32_t)recBytes);
    }
    if (ok) {
      size_t in1 = lenHdr - 18, out1 = sizeof(TlbHeader);
      tinfl_init(inf);
      tinfl_status st1 =
          tinfl_decompress(inf, gzBuf + 10, &in1, decBuf, decBuf, &out1,
                           TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
      size_t in2 = lenRecs - 18, out2 = recBytes;
      tinfl_init(inf);
      tinfl_status st2 = tinfl_decompress(
          inf, gzBuf + lenHdr + 10, &in2, decBuf + sizeof(TlbHeader),
          decBuf + sizeof(TlbHeader), &out2,
          TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
      ok = (st1 == TINFL_STATUS_DONE) && (out1 == sizeof(TlbHeader)) &&
           (st2 == TINFL_STATUS_DONE) && (out2 == recBytes) &&
           (memcmp(decBuf, rawBuf, sizeof(TlbHeader) + recBytes) == 0);
    }

    free(comp);
    free(inf);
    free(rawBuf);
    free(gzBuf);
    free(decBuf);
    return ok;
  }

private:
  TelemetryLogger() = default;
  static constexpr size_t CSV_BUF_CAP = 32768;
  static constexpr size_t CSV_FLUSH_THRESHOLD =
      8192; // Flush every ~8KB (~292 records) or every 5s (whichever comes first)
  static constexpr uint32_t FLUSH_INTERVAL_MS = 5000UL;
  static constexpr size_t GZ_OUT_CAP = 36864;
  enum PendingLogCmd : uint8_t {
    LOG_CMD_NONE = 0,
    LOG_CMD_START = 1,
    LOG_CMD_CLOSE = 2,
    LOG_CMD_FLUSH = 3,
    LOG_CMD_DISCARD = 4
  };
  File logFile_;
  char *csvBuf_ = nullptr;
  tdefl_compressor *gzComp_ = nullptr;
  uint8_t *gzOutBuf_ = nullptr;
  bool useGzip_ = false;
  size_t csvUsed_ = 0;
  char curLogPath_[80] = "";
  std::atomic<bool> fileOpen_{false};
  std::atomic<uint8_t> pendingCmd_{LOG_CMD_NONE};
  std::atomic<uint8_t> pendingStageIdx_{0};
  std::atomic<uint32_t> loggedRows_{0};
  std::atomic<uint8_t> lastOpenErr_{0};
  uint8_t flushCounter_ = 0;
  uint8_t errStreak_ = 0;
  uint8_t activeRateMode_ = 0;
  uint32_t lastWriteMs_ = 0;
  uint32_t lastFlushMs_ = 0;
  uint32_t fallbackSeq_ = 0;

  bool writeGzipMemberLocked(const uint8_t *src, size_t len) {
    if (!logFile_ || !gzComp_ || !gzOutBuf_ || !src || len == 0)
      return false;
    size_t total = 0;
    recceFeedWdt();
    if (!compressGzipMember(gzComp_, gzOutBuf_, GZ_OUT_CAP, src, len, total))
      return false;
    recceFeedWdt();
    size_t written = logFile_.write(gzOutBuf_, total);
    recceFeedWdt();
    return (written == total) && !logFile_.getWriteError();
  }

  bool flushBufferLocked() {
    if (!logFile_ || !csvBuf_ || csvUsed_ == 0)
      return true;
    recceFeedWdt();
    bool ok = false;
    if (useGzip_) {
      ok = writeGzipMemberLocked((const uint8_t *)csvBuf_, csvUsed_);
    } else {
      size_t written = logFile_.write((const uint8_t *)csvBuf_, csvUsed_);
      ok = (written == csvUsed_) && !logFile_.getWriteError();
    }
    if (ok) {
      logFile_.flush();
      ok = !logFile_.getWriteError();
    }
    if (ok) {
      csvUsed_ = 0;
      lastFlushMs_ = millis();
    }
    recceFeedWdt();
    vTaskDelay(1);
    return ok;
  }

  void updateSharedLogState(bool setLogging, bool loggingVal, bool resetRows,
                            bool incRows, bool setFullWarn = false,
                            bool fullWarnVal = false) {
    auto apply = [&]() {
      if (setLogging)
        S.isLogging = loggingVal;
      if (resetRows)
        S.sdLogRows = 0;
      if (incRows)
        S.sdLogRows++;
      if (setFullWarn)
        S.storageFullWarn = fullWarnVal;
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

inline void hudDiscardTelemetryLog() {
  TelemetryLogger::instance().requestDiscardFile();
}
