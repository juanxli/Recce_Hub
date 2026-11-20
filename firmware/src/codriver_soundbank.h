// Auto-generated ESP32 Co-Driver 16kHz Mono 16-bit PCM WAV Manifest (/audio/*.wav)
#ifndef CODRIVER_SOUNDBANK_H
#define CODRIVER_SOUNDBANK_H

#ifdef ARDUINO
#include <Arduino.h>
#include <strings.h>
#else
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#ifdef _WIN32
#include <string.h>
#ifndef strcasecmp
#define strcasecmp _stricmp
#endif
#ifndef strncasecmp
#define strncasecmp _strnicmp
#endif
#ifndef strtok_r
#define strtok_r strtok_s
#endif
#else
#include <strings.h>
#endif
#endif
#include <ctype.h>
#include <string.h>

enum RallyCueId : uint8_t {
  CUE_R1 = 0,
  CUE_R2,
  CUE_R3,
  CUE_R4,
  CUE_R5,
  CUE_R6,
  CUE_L1,
  CUE_L2,
  CUE_L3,
  CUE_L4,
  CUE_L5,
  CUE_L6,
  CUE_HP_R,
  CUE_HP_L,
  CUE_SQR_R,
  CUE_SQR_L,
  CUE_CHICANE,
  CUE_FLAT,
  CUE_INTO,
  CUE_AND,
  CUE_IMMEDIATE,
  CUE_IMMEDIATELY,
  CUE_THEN,
  CUE_ONTO,
  CUE_KEEP_IN,
  CUE_KEEP_OUT,
  CUE_KEEP_L,
  CUE_KEEP_R,
  CUE_STAY_L,
  CUE_STAY_R,
  CUE_TIGHTENS,
  CUE_OPENS,
  CUE_LONG,
  CUE_HALF_LONG,
  CUE_NARROWS,
  CUE_OVER_CREST,
  CUE_OVER_JUMP,
  CUE_CREST,
  CUE_JUMP,
  CUE_BUMP,
  CUE_DIP,
  CUE_CAUTION,
  CUE_DANGER,
  CUE_DONT_CUT,
  CUE_CUT,
  CUE_BAD_CAMB,
  CUE_GOOD_CAMB,
  CUE_SLIPPERY,
  CUE_WATER,
  CUE_SURF_CHG,
  CUE_D_30,
  CUE_D_40,
  CUE_D_50,
  CUE_D_60,
  CUE_D_70,
  CUE_D_80,
  CUE_D_90,
  CUE_D_100,
  CUE_D_120,
  CUE_D_150,
  CUE_D_200,
  CUE_C_5,
  CUE_C_4,
  CUE_C_3,
  CUE_C_2,
  CUE_C_1,
  CUE_GO,
  CUE_FLYING_FINISH,
  CUE_FINISH,
  CUE_COUNT
};

static const char* const RALLY_CUE_FILES[CUE_COUNT] = {
  "/audio/R1.wav",
  "/audio/R2.wav",
  "/audio/R3.wav",
  "/audio/R4.wav",
  "/audio/R5.wav",
  "/audio/R6.wav",
  "/audio/L1.wav",
  "/audio/L2.wav",
  "/audio/L3.wav",
  "/audio/L4.wav",
  "/audio/L5.wav",
  "/audio/L6.wav",
  "/audio/HP_R.wav",
  "/audio/HP_L.wav",
  "/audio/SQR_R.wav",
  "/audio/SQR_L.wav",
  "/audio/CHICANE.wav",
  "/audio/FLAT.wav",
  "/audio/INTO.wav",
  "/audio/AND.wav",
  "/audio/IMMEDIATE.wav",
  "/audio/IMMEDIATELY.wav",
  "/audio/THEN.wav",
  "/audio/ONTO.wav",
  "/audio/KEEP_IN.wav",
  "/audio/KEEP_OUT.wav",
  "/audio/KEEP_L.wav",
  "/audio/KEEP_R.wav",
  "/audio/STAY_L.wav",
  "/audio/STAY_R.wav",
  "/audio/TIGHTENS.wav",
  "/audio/OPENS.wav",
  "/audio/LONG.wav",
  "/audio/HALF_LONG.wav",
  "/audio/NARROWS.wav",
  "/audio/OVER_CREST.wav",
  "/audio/OVER_JUMP.wav",
  "/audio/CREST.wav",
  "/audio/JUMP.wav",
  "/audio/BUMP.wav",
  "/audio/DIP.wav",
  "/audio/CAUTION.wav",
  "/audio/DANGER.wav",
  "/audio/DONT_CUT.wav",
  "/audio/CUT.wav",
  "/audio/BAD_CAMB.wav",
  "/audio/GOOD_CAMB.wav",
  "/audio/SLIPPERY.wav",
  "/audio/WATER.wav",
  "/audio/SURF_CHG.wav",
  "/audio/D_30.wav",
  "/audio/D_40.wav",
  "/audio/D_50.wav",
  "/audio/D_60.wav",
  "/audio/D_70.wav",
  "/audio/D_80.wav",
  "/audio/D_90.wav",
  "/audio/D_100.wav",
  "/audio/D_120.wav",
  "/audio/D_150.wav",
  "/audio/D_200.wav",
  "/audio/C_5.wav",
  "/audio/C_4.wav",
  "/audio/C_3.wav",
  "/audio/C_2.wav",
  "/audio/C_1.wav",
  "/audio/GO.wav",
  "/audio/FLYING_FINISH.wav",
  "/audio/FINISH.wav"
};

inline bool cueFromDistanceMeters(int distM, RallyCueId& outCue) {
  if (distM >= 175)      { outCue = CUE_D_200; return true; }
  else if (distM >= 135) { outCue = CUE_D_150; return true; }
  else if (distM >= 110) { outCue = CUE_D_120; return true; }
  else if (distM >= 95)  { outCue = CUE_D_100; return true; }
  else if (distM >= 85)  { outCue = CUE_D_90;  return true; }
  else if (distM >= 75)  { outCue = CUE_D_80;  return true; }
  else if (distM >= 65)  { outCue = CUE_D_70;  return true; }
  else if (distM >= 55)  { outCue = CUE_D_60;  return true; }
  else if (distM >= 45)  { outCue = CUE_D_50;  return true; }
  else if (distM >= 35)  { outCue = CUE_D_40;  return true; }
  else if (distM >= 25)  { outCue = CUE_D_30;  return true; }
  return false;
}

inline uint8_t parsePacenoteGrade(const char* gradeStr, uint8_t fallback = 4) {
  if (!gradeStr || !gradeStr[0]) return fallback;
  for (const char* p = gradeStr; *p; p++) {
    if (*p >= '1' && *p <= '6') return (uint8_t)(*p - '0');
  }
  if (strstr(gradeStr, "HP") != nullptr || strstr(gradeStr, "hp") != nullptr) return 1;
  return fallback;
}

inline bool cueFromGradeAndDir(const char* dir, uint8_t grade, RallyCueId& outCue) {
  if (!dir || !dir[0] || strcasecmp(dir, "FEAT") == 0) return false;
  if (strcasecmp(dir, "HP_R") == 0 || strcasecmp(dir, "HP R") == 0)   { outCue = CUE_HP_R;    return true; }
  if (strcasecmp(dir, "HP_L") == 0 || strcasecmp(dir, "HP L") == 0)   { outCue = CUE_HP_L;    return true; }
  if (strcasecmp(dir, "SQR_R") == 0 || strcasecmp(dir, "SQR R") == 0) { outCue = CUE_SQR_R;   return true; }
  if (strcasecmp(dir, "SQR_L") == 0 || strcasecmp(dir, "SQR L") == 0) { outCue = CUE_SQR_L;   return true; }
  if (strcasecmp(dir, "CHICANE") == 0) { outCue = CUE_CHICANE; return true; }
  if (strcasecmp(dir, "CREST") == 0)   { outCue = CUE_CREST;   return true; }
  if (strcasecmp(dir, "FLAT") == 0 || strcasecmp(dir, "STRAIGHT") == 0) { outCue = CUE_FLAT; return true; }
  if (strcasecmp(dir, "R") == 0 && grade >= 1 && grade <= 6) {
    outCue = (RallyCueId)(CUE_R1 + (grade - 1));
    return true;
  }
  if (strcasecmp(dir, "L") == 0 && grade >= 1 && grade <= 6) {
    outCue = (RallyCueId)(CUE_L1 + (grade - 1));
    return true;
  }
  return false;
}

inline bool cueFromModifierToken(const char* tok, RallyCueId& outCue, bool allowFinish = true) {
  if (!tok || !tok[0]) return false;
  if (strcasecmp(tok, "CAUTION") == 0)       { outCue = CUE_CAUTION;     return true; }
  if (strcasecmp(tok, "DANGER") == 0)        { outCue = CUE_DANGER;      return true; }
  if (strcasecmp(tok, "FLAT") == 0 || strcasecmp(tok, "FLAT OUT") == 0) { outCue = CUE_FLAT; return true; }
  if (strcasecmp(tok, "INTO") == 0)          { outCue = CUE_INTO;        return true; }
  if (strcasecmp(tok, "AND") == 0)           { outCue = CUE_AND;         return true; }
  if (strcasecmp(tok, "IMMEDIATE") == 0)     { outCue = CUE_IMMEDIATE;   return true; }
  if (strcasecmp(tok, "IMMEDIATELY") == 0)   { outCue = CUE_IMMEDIATELY; return true; }
  if (strcasecmp(tok, "THEN") == 0)          { outCue = CUE_THEN;        return true; }
  if (strcasecmp(tok, "ONTO") == 0)          { outCue = CUE_ONTO;        return true; }
  if (strcasecmp(tok, "GO") == 0)            { outCue = CUE_GO;          return true; }
  if (strcasecmp(tok, "KEEP IN") == 0 || strcasecmp(tok, "KEEP_IN") == 0)     { outCue = CUE_KEEP_IN;  return true; }
  if (strcasecmp(tok, "KEEP OUT") == 0 || strcasecmp(tok, "KEEP_OUT") == 0)   { outCue = CUE_KEEP_OUT; return true; }
  if (strcasecmp(tok, "KEEP LEFT") == 0 || strcasecmp(tok, "KEEP L") == 0 || strcasecmp(tok, "KEEP_L") == 0)   { outCue = CUE_KEEP_L; return true; }
  if (strcasecmp(tok, "KEEP RIGHT") == 0 || strcasecmp(tok, "KEEP R") == 0 || strcasecmp(tok, "KEEP_R") == 0) { outCue = CUE_KEEP_R; return true; }
  if (strcasecmp(tok, "STAY LEFT") == 0 || strcasecmp(tok, "STAY L") == 0 || strcasecmp(tok, "STAY_L") == 0)   { outCue = CUE_STAY_L; return true; }
  if (strcasecmp(tok, "STAY RIGHT") == 0 || strcasecmp(tok, "STAY R") == 0 || strcasecmp(tok, "STAY_R") == 0) { outCue = CUE_STAY_R; return true; }
  if (strcasecmp(tok, "TIGHTENS") == 0)      { outCue = CUE_TIGHTENS;    return true; }
  if (strcasecmp(tok, "OPENS") == 0 || strcasecmp(tok, "WIDE") == 0) { outCue = CUE_OPENS; return true; }
  if (strcasecmp(tok, "LONG") == 0)          { outCue = CUE_LONG;        return true; }
  if (strcasecmp(tok, "HALF LONG") == 0 || strcasecmp(tok, "HALF_LONG") == 0 || strcasecmp(tok, "SHORT") == 0) { outCue = CUE_HALF_LONG; return true; }
  if (strcasecmp(tok, "NARROWS") == 0)       { outCue = CUE_NARROWS;     return true; }
  if (strcasecmp(tok, "OVER CREST") == 0 || strcasecmp(tok, "OVER_CREST") == 0) { outCue = CUE_OVER_CREST; return true; }
  if (strcasecmp(tok, "OVER JUMP") == 0 || strcasecmp(tok, "OVER_JUMP") == 0)   { outCue = CUE_OVER_JUMP;  return true; }
  if (strcasecmp(tok, "CREST") == 0)         { outCue = CUE_CREST;       return true; }
  if (strcasecmp(tok, "JUMP") == 0 || strcasecmp(tok, "JUMP!") == 0) { outCue = CUE_JUMP; return true; }
  if (strcasecmp(tok, "BUMP") == 0)          { outCue = CUE_BUMP;        return true; }
  if (strcasecmp(tok, "DIP") == 0)           { outCue = CUE_DIP;         return true; }
  if (strcasecmp(tok, "DON'T CUT") == 0 || strcasecmp(tok, "DONT CUT") == 0 || strcasecmp(tok, "DONT_CUT") == 0) { outCue = CUE_DONT_CUT; return true; }
  if (strcasecmp(tok, "CUT") == 0)           { outCue = CUE_CUT;         return true; }
  if (strcasecmp(tok, "BAD CAMB") == 0 || strcasecmp(tok, "BAD CAMBER") == 0 || strcasecmp(tok, "BAD_CAMB") == 0)   { outCue = CUE_BAD_CAMB; return true; }
  if (strcasecmp(tok, "GOOD CAMB") == 0 || strcasecmp(tok, "GOOD CAMBER") == 0 || strcasecmp(tok, "GOOD_CAMB") == 0) { outCue = CUE_GOOD_CAMB; return true; }
  if (strcasecmp(tok, "SLIPPERY") == 0)      { outCue = CUE_SLIPPERY;    return true; }
  if (strcasecmp(tok, "WATER") == 0)         { outCue = CUE_WATER;       return true; }
  if (strcasecmp(tok, "SURF CHG") == 0 || strcasecmp(tok, "SURFACE CHANGE") == 0 || strcasecmp(tok, "SURF_CHG") == 0 || strcasecmp(tok, "GRAVEL") == 0 || strcasecmp(tok, "TARMAC") == 0 || strcasecmp(tok, "DIRTY") == 0) { outCue = CUE_SURF_CHG; return true; }
  if (allowFinish && (strcasecmp(tok, "FLYING FINISH") == 0 || strcasecmp(tok, "FLYING_FINISH") == 0)) { outCue = CUE_FLYING_FINISH; return true; }
  if (allowFinish && strcasecmp(tok, "FINISH") == 0)        { outCue = CUE_FINISH;      return true; }

  // Corner & hairpin links inside modifiers (e.g. "OPENS INTO 2R", "AND 4L", "INTO 3R")
  if (strcasecmp(tok, "HP R") == 0 || strcasecmp(tok, "HP_R") == 0 || strcasecmp(tok, "HAIRPIN RIGHT") == 0) { outCue = CUE_HP_R; return true; }
  if (strcasecmp(tok, "HP L") == 0 || strcasecmp(tok, "HP_L") == 0 || strcasecmp(tok, "HAIRPIN LEFT") == 0)  { outCue = CUE_HP_L; return true; }
  if (strcasecmp(tok, "SQR R") == 0 || strcasecmp(tok, "SQR_R") == 0 || strcasecmp(tok, "SQUARE RIGHT") == 0) { outCue = CUE_SQR_R; return true; }
  if (strcasecmp(tok, "SQR L") == 0 || strcasecmp(tok, "SQR_L") == 0 || strcasecmp(tok, "SQUARE LEFT") == 0)  { outCue = CUE_SQR_L; return true; }
  if (strcasecmp(tok, "CHICANE") == 0) { outCue = CUE_CHICANE; return true; }

  // 1R..6R / R1..R6 / RIGHT 1..6 and 1L..6L / L1..L6 / LEFT 1..6
  if (strlen(tok) == 2) {
    char c0 = (char)toupper((unsigned char)tok[0]);
    char c1 = (char)toupper((unsigned char)tok[1]);
    if (c0 >= '1' && c0 <= '6' && c1 == 'R') { outCue = (RallyCueId)(CUE_R1 + (c0 - '1')); return true; }
    if (c0 >= '1' && c0 <= '6' && c1 == 'L') { outCue = (RallyCueId)(CUE_L1 + (c0 - '1')); return true; }
    if (c0 == 'R' && c1 >= '1' && c1 <= '6') { outCue = (RallyCueId)(CUE_R1 + (c1 - '1')); return true; }
    if (c0 == 'L' && c1 >= '1' && c1 <= '6') { outCue = (RallyCueId)(CUE_L1 + (c1 - '1')); return true; }
  }
  if (strncasecmp(tok, "RIGHT ", 6) == 0 && tok[6] >= '1' && tok[6] <= '6' && tok[7] == '\0') {
    outCue = (RallyCueId)(CUE_R1 + (tok[6] - '1'));
    return true;
  }
  if (strncasecmp(tok, "LEFT ", 5) == 0 && tok[5] >= '1' && tok[5] <= '6' && tok[6] == '\0') {
    outCue = (RallyCueId)(CUE_L1 + (tok[5] - '1'));
    return true;
  }

  // Distance tokens (30..200m, or numeric meter string >=25)
  if (strcasecmp(tok, "30m") == 0 || strcasecmp(tok, "30") == 0)   { outCue = CUE_D_30;  return true; }
  if (strcasecmp(tok, "40m") == 0 || strcasecmp(tok, "40") == 0)   { outCue = CUE_D_40;  return true; }
  if (strcasecmp(tok, "50m") == 0 || strcasecmp(tok, "50") == 0)   { outCue = CUE_D_50;  return true; }
  if (strcasecmp(tok, "60m") == 0 || strcasecmp(tok, "60") == 0)   { outCue = CUE_D_60;  return true; }
  if (strcasecmp(tok, "70m") == 0 || strcasecmp(tok, "70") == 0)   { outCue = CUE_D_70;  return true; }
  if (strcasecmp(tok, "80m") == 0 || strcasecmp(tok, "80") == 0)   { outCue = CUE_D_80;  return true; }
  if (strcasecmp(tok, "90m") == 0 || strcasecmp(tok, "90") == 0)   { outCue = CUE_D_90;  return true; }
  if (strcasecmp(tok, "100m") == 0 || strcasecmp(tok, "100") == 0) { outCue = CUE_D_100; return true; }
  if (strcasecmp(tok, "120m") == 0 || strcasecmp(tok, "120") == 0) { outCue = CUE_D_120; return true; }
  if (strcasecmp(tok, "150m") == 0 || strcasecmp(tok, "150") == 0) { outCue = CUE_D_150; return true; }
  if (strcasecmp(tok, "200m") == 0 || strcasecmp(tok, "200") == 0 || strcasecmp(tok, "200 TO FINISH") == 0) {
    outCue = CUE_D_200;
    return true;
  }
  if (isdigit((unsigned char)tok[0])) {
    char* endp = nullptr;
    long v = strtol(tok, &endp, 10);
    if (endp && (*endp == '\0' || strcasecmp(endp, "m") == 0) && v >= 25 && v <= 500) {
      return cueFromDistanceMeters((int)v, outCue);
    }
  }
  return false;
}

// Normalizes "|-,/·" separators and performs greedy 3-word / 2-word / 1-word cue extraction
inline void parsePacenoteModifierText(const char* modsStr, RallyCueId* outCues, size_t maxCues,
                                      size_t& outCount, bool& outHasDanger, bool& outHasCaution, bool& outHasSquare,
                                      bool allowFinish = true) {
  outCount = 0;
  outHasDanger = false;
  outHasCaution = false;
  outHasSquare = false;
  if (!modsStr || !modsStr[0] || !outCues || maxCues == 0) return;

  char norm[112];
  size_t ni = 0;
  for (size_t i = 0; modsStr[i] && ni < sizeof(norm) - 1; i++) {
    uint8_t b = (uint8_t)modsStr[i];
    if (b == 0xC2 && (uint8_t)modsStr[i + 1] == 0xB7) {
      norm[ni++] = ' ';
      i++;
      continue;
    }
    char c = (char)b;
    if (c == '|' || c == ',' || c == '-' || c == ';' || c == '/' || c == '+' || c == '!') {
      norm[ni++] = ' ';
    } else {
      norm[ni++] = c;
    }
  }
  norm[ni] = '\0';

  const char* words[20];
  size_t wc = 0;
  char* ctx = nullptr;
  char* p = strtok_r(norm, " \t\r\n", &ctx);
  while (p && wc < 20) {
    words[wc++] = p;
    p = strtok_r(nullptr, " \t\r\n", &ctx);
  }

  auto pushCue = [&](RallyCueId cid) {
    if (cid == CUE_DANGER) outHasDanger = true;
    if (cid == CUE_CAUTION) outHasCaution = true;
    if (outCount < maxCues && (outCount == 0 || outCues[outCount - 1] != cid)) {
      outCues[outCount++] = cid;
    }
  };

  size_t i = 0;
  while (i < wc && outCount < maxCues) {
    if (i + 2 < wc && strcasecmp(words[i], "FLAT") == 0 && strcasecmp(words[i + 1], "OVER") == 0) {
      if (strcasecmp(words[i + 2], "JUMP") == 0)       { pushCue(CUE_FLAT); pushCue(CUE_OVER_JUMP);  i += 3; continue; }
      if (strcasecmp(words[i + 2], "CREST") == 0)      { pushCue(CUE_FLAT); pushCue(CUE_OVER_CREST); i += 3; continue; }
    }
    if (i + 2 < wc && strcmp(words[i], "200") == 0 && strcasecmp(words[i + 1], "TO") == 0 && strcasecmp(words[i + 2], "FINISH") == 0) {
      pushCue(CUE_D_200);
      if (allowFinish) pushCue(CUE_FLYING_FINISH);
      i += 3;
      continue;
    }
    if (i + 1 < wc) {
      char two[40];
      snprintf(two, sizeof(two), "%s %s", words[i], words[i + 1]);
      RallyCueId cid2;
      if (cueFromModifierToken(two, cid2, allowFinish)) {
        pushCue(cid2);
        i += 2;
        continue;
      }
    }
    if (strcasecmp(words[i], "SQUARE") == 0) {
      outHasSquare = true;
    } else {
      RallyCueId cid1;
      if (cueFromModifierToken(words[i], cid1, allowFinish)) {
        pushCue(cid1);
      }
    }
    i++;
  }
}

#endif // CODRIVER_SOUNDBANK_H
