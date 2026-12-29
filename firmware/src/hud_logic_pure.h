#pragma once

#include <algorithm>
#include <cmath>
#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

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

namespace hud_pure {

// Converts right-handed vehicle kinematic lateral specific force (+Y = right
// turn centripetal accel) to inertial/weight-transfer lateral G (+ = right
// load on left turn, - = left load on right turn), matching HUD longitudinal
// G (+longG = forward load under braking, -longG = rearward load under accel).
static inline float inertialLatG(float kinematicLatG) {
  if (!std::isfinite(kinematicLatG) || fabsf(kinematicLatG) < 1e-6f)
    return 0.0f;
  return -kinematicLatG;
}

inline bool hexByte(const char *p, uint8_t &val) {
  if (!p || !p[0] || !p[1])
    return false;
  auto h = [](char c) -> int {
    if (c >= '0' && c <= '9')
      return c - '0';
    if (c >= 'A' && c <= 'F')
      return 10 + (c - 'A');
    if (c >= 'a' && c <= 'f')
      return 10 + (c - 'a');
    return -1;
  };
  int hi = h(p[0]), lo = h(p[1]);
  if (hi < 0 || lo < 0)
    return false;
  val = (uint8_t)((hi << 4) | lo);
  return true;
}

inline bool isHexLine(const char *s, size_t len) {
  if (!s || len == 0)
    return false;
  for (size_t i = 0; i < len; i++) {
    char c = s[i];
    if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F')))
      return false;
  }
  return true;
}

inline size_t reassembleIsoTpPayload(const char *raw, uint8_t *outBytes,
                                     size_t maxBytes) {
  if (!raw || !outBytes || maxBytes == 0)
    return 0;
  bool hasMultiFrame = (strchr(raw, ':') != nullptr);

  size_t pos = 0;
  size_t rawLen = strlen(raw);
  size_t count = 0;
  char pendingHi = 0;
  bool hasPendingHi = false;
  while (pos < rawLen && count < maxBytes) {
    while (pos < rawLen && (raw[pos] == '\r' || raw[pos] == '\n'))
      pos++;
    size_t lineStart = pos;
    while (pos < rawLen && raw[pos] != '\r' && raw[pos] != '\n')
      pos++;

    char cleanLine[160];
    size_t cl = 0;
    for (size_t i = lineStart; i < pos && cl < sizeof(cleanLine) - 1; i++) {
      char c = raw[i];
      if (c == ' ' || c == '\t')
        continue;
      cleanLine[cl++] = (char)toupper((unsigned char)c);
    }
    cleanLine[cl] = '\0';
    if (cl < 2)
      continue;

    const char *colon = strchr(cleanLine, ':');
    const char *hexPart = colon ? (colon + 1) : cleanLine;
    size_t hLen = strlen(hexPart);
    if (!colon && hasMultiFrame && hLen <= 3 && isHexLine(hexPart, hLen)) {
      continue;
    }
    if (!isHexLine(hexPart, hLen))
      continue;

    for (size_t i = 0; i < hLen && count < maxBytes; i++) {
      if (!hasPendingHi) {
        pendingHi = hexPart[i];
        hasPendingHi = true;
      } else {
        char pair[2] = {pendingHi, hexPart[i]};
        uint8_t b = 0;
        hasPendingHi = false;
        if (!hexByte(pair, b)) {
          return count;
        }
        outBytes[count++] = b;
      }
    }
  }
  return count;
}

inline bool isPidSupportedInMap(uint8_t pid, uint32_t m01, uint32_t m21,
                                uint32_t m41) {
  if (pid >= 0x01 && pid <= 0x20)
    return (m01 & (uint32_t(1U) << (32U - pid))) != 0;
  if (pid >= 0x21 && pid <= 0x40)
    return (m21 & (uint32_t(1U) << (32U - (pid - 0x20U)))) != 0;
  if (pid >= 0x41 && pid <= 0x60)
    return (m41 & (uint32_t(1U) << (32U - (pid - 0x40U)))) != 0;
  return false;
}

inline void decodeDtcCodesFromBytes(const uint8_t *bytes, size_t len,
                                    uint8_t serviceResp, char outCodes[][8],
                                    size_t maxCodes, size_t &outCount,
                                    bool &sawResp, bool isIsoTpCan = false) {
  if (!bytes || !outCodes || maxCodes == 0 || len < 2)
    return;
  size_t startIdx = 0;
  size_t effLen = len;
  if (bytes[0] <= 0x07 && len >= (size_t)(1 + bytes[0]) &&
      bytes[1] == serviceResp) {
    startIdx = 1;
    effLen = std::min(len, (size_t)(1 + bytes[0]));
  } else if (bytes[0] != serviceResp) {
    return;
  }
  sawResp = true;
  if (startIdx + 1 >= effLen)
    return;

  size_t offset = startIdx + 1;
  size_t rem = effLen - offset;
  size_t dtcBytesOffset = offset;
  size_t numPairs = 0;

  if (bytes[offset] == 0x00 && (rem <= 2 || bytes[offset + 1] == 0x00)) {
    numPairs = 0;
  } else if (bytes[offset] <= 16 && rem >= (size_t)(1 + bytes[offset] * 2) &&
             (isIsoTpCan || ((rem - 1) % 2 == 0))) {
    numPairs = bytes[offset];
    dtcBytesOffset = offset + 1;
  } else {
    numPairs = rem / 2;
  }

  static const char SYS_CH[4] = {'P', 'C', 'B', 'U'};
  for (size_t k = 0; k < numPairs && (dtcBytesOffset + k * 2 + 1) < effLen &&
                     outCount < maxCodes;
       k++) {
    uint8_t hi = bytes[dtcBytesOffset + k * 2];
    uint8_t lo = bytes[dtcBytesOffset + k * 2 + 1];
    if (hi == 0x00 && lo == 0x00)
      continue;

    char code[8];
    snprintf(code, sizeof(code), "%c%u%X%02X", SYS_CH[(hi >> 6) & 0x03],
             (unsigned)((hi >> 4) & 0x03), (unsigned)(hi & 0x0F), (unsigned)lo);
    bool dup = false;
    for (size_t e = 0; e < outCount; e++) {
      if (strcmp(outCodes[e], code) == 0) {
        dup = true;
        break;
      }
    }
    if (dup)
      continue;
    memcpy(outCodes[outCount], code, sizeof(code));
    outCount++;
  }
}

struct HyundaiEvMetrics {
  float socPct;
  float hvV;
  float currA;
  float packKw;
  int16_t maxCellC;
  uint16_t deltaMv;
  float aux12v;
  bool aux12Valid;
};

inline bool decodeHyundai220101(const uint8_t *b, size_t n,
                                HyundaiEvMetrics &out) {
  if (!b || n < 33 || b[0] != 0x62 || b[1] != 0x01 || b[2] != 0x01)
    return false;
  const uint8_t *d = b + 3;
  float socBms = d[4] * 0.5f;
  int16_t currDeciA = (int16_t)(((uint16_t)d[10] << 8) | d[11]);
  uint16_t hvDeciV = (uint16_t)(((uint16_t)d[12] << 8) | d[13]);
  float hvV = hvDeciV * 0.1f;
  float currA = currDeciA * 0.1f;
  int16_t maxCellC = (int8_t)d[14];
  uint16_t maxCvMv = (uint16_t)d[23] * 20U;
  uint16_t minCvMv = (uint16_t)d[25] * 20U;
  uint16_t deltaMv = (maxCvMv >= minCvMv && minCvMv > 1500)
                         ? (uint16_t)(maxCvMv - minCvMv)
                         : 0;
  float aux12 = d[29] * 0.1f;

  if (!(hvV >= 180.0f && hvV <= 950.0f && socBms >= 0.0f && socBms <= 100.0f &&
        maxCellC >= -35 && maxCellC <= 95)) {
    return false;
  }

  out.socPct = socBms;
  out.hvV = hvV;
  out.currA = currA;
  out.packKw = (hvV * currA) / 1000.0f;
  out.maxCellC = maxCellC;
  out.deltaMv = deltaMv;
  out.aux12v = aux12;
  out.aux12Valid = (aux12 >= 8.0f && aux12 <= 16.5f);
  return true;
}

inline bool decodeVwMeb22028C(const uint8_t *b, size_t n, float &outSocPct) {
  if (!b || n < 5 || b[0] != 0x62 || b[1] != 0x02 || b[2] != 0x8C)
    return false;
  float soc = b[3] * 0.4f;
  if (soc < 0.0f || soc > 100.0f)
    return false;
  outSocPct = soc;
  return true;
}

inline bool computeMengerCurvature(float x1, float y1, float x2, float y2,
                                   float x3, float y3, float &outSignedK) {
  if (!std::isfinite(x1) || !std::isfinite(y1) || !std::isfinite(x2) ||
      !std::isfinite(y2) || !std::isfinite(x3) || !std::isfinite(y3))
    return false;
  float dx12 = x2 - x1, dy12 = y2 - y1;
  float dx23 = x3 - x2, dy23 = y3 - y2;
  float dx13 = x3 - x1, dy13 = y3 - y1;

  float a = hypotf(dx12, dy12);
  float b = hypotf(dx23, dy23);
  float c = hypotf(dx13, dy13);
  if (!std::isfinite(a) || !std::isfinite(b) || !std::isfinite(c) || a < 2.0f ||
      b < 2.0f || c < 4.0f)
    return false;

  float twiceArea = dx12 * dy13 - dy12 * dx13;
  float denom = a * b * c;
  if (!std::isfinite(denom) || denom <= 1e-6f)
    return false;
  float k = (2.0f * twiceArea) / denom;
  if (!std::isfinite(k))
    return false;
  outSignedK = k;
  return true;
}

inline float interpLinearClamped(float prevVal, float currVal, float prevX,
                                 float currX, float targetX,
                                 float minSpan = 0.001f) {
  float span = currX - prevX;
  if (span < minSpan)
    span = minSpan;
  float frac = (targetX - prevX) / span;
  if (frac < 0.0f)
    frac = 0.0f;
  else if (frac > 1.0f)
    frac = 1.0f;
  return prevVal + frac * (currVal - prevVal);
}

inline uint32_t bleBackoffMs(uint8_t failCount) {
  static const uint32_t kBackoffMs[4] = {4000UL, 8000UL, 15000UL, 30000UL};
  uint8_t idx = (failCount == 0U)
                    ? 0U
                    : ((failCount - 1U < 4U) ? (uint8_t)(failCount - 1U) : 3U);
  return kBackoffMs[idx];
}

// ============================================================================
// UTF-8 SPANISH / SYMBOL FONT DECODER (codes 32..144)
// 127=deg, 128=dot, 129=¡, 130=¿, 131..137=ÁÉÍÑÓÚÜ, 138..144=áéíñóúü
// ============================================================================
inline uint8_t decodeUtf8FontCode(const char *&p) {
  if (!p || !*p)
    return 0;
  uint8_t b0 = (uint8_t)(*p++);
  if (b0 == 0xC2U && *p) {
    uint8_t b1 = (uint8_t)(*p++);
    if (b1 == 0xB0U)
      return 127; // '°'
    if (b1 == 0xB7U)
      return 128; // '·'
    if (b1 == 0xA1U)
      return 129; // '¡'
    if (b1 == 0xBFU)
      return 130; // '¿'
    return ' ';
  }
  if (b0 == 0xC3U && *p) {
    uint8_t b1 = (uint8_t)(*p++);
    switch (b1) {
    case 0x80U:
    case 0x81U:
    case 0x82U:
    case 0x84U:
      return 131; // 'Á'
    case 0x88U:
    case 0x89U:
    case 0x8AU:
    case 0x8BU:
      return 132; // 'É'
    case 0x8CU:
    case 0x8DU:
    case 0x8EU:
    case 0x8FU:
      return 133; // 'Í'
    case 0x91U:
      return 134; // 'Ñ'
    case 0x92U:
    case 0x93U:
    case 0x94U:
    case 0x96U:
      return 135; // 'Ó'
    case 0x99U:
    case 0x9AU:
    case 0x9BU:
      return 136; // 'Ú'
    case 0x9CU:
      return 137; // 'Ü'
    case 0xA0U:
    case 0xA1U:
    case 0xA2U:
    case 0xA4U:
      return 138; // 'á'
    case 0xA8U:
    case 0xA9U:
    case 0xAAU:
    case 0xABU:
      return 139; // 'é'
    case 0xACU:
    case 0xADU:
    case 0xAEU:
    case 0xAFU:
      return 140; // 'í'
    case 0xB1U:
      return 141; // 'ñ'
    case 0xB2U:
    case 0xB3U:
    case 0xB4U:
    case 0xB6U:
      return 142; // 'ó'
    case 0xB9U:
    case 0xBAU:
    case 0xBBU:
      return 143; // 'ú'
    case 0xBCU:
      return 144; // 'ü'
    default:
      return ' ';
    }
  }
  if (b0 >= 0xC0U) {
    if (b0 == 0xE2U && (uint8_t)(*p) != 0) {
      uint8_t b1 = (uint8_t)(*p);
      uint8_t b2 = (uint8_t)(p[1]);
      if (b1 == 0x80U && (b2 == 0x93U || b2 == 0x94U)) {
        p += 2;
        return '-';
      }
      if (b1 == 0x86U && b2 == 0x92U) {
        p += 2;
        return '>';
      }
    }
    while (((uint8_t)(*p) & 0xC0U) == 0x80U)
      p++;
    return ' ';
  }
  if (b0 < 32U || b0 > 126U)
    return ' ';
  return b0;
}

// ============================================================================
// 2D GPS GATE LINE INTERSECTION & TIMESTAMP INTERPOLATION
// ============================================================================
struct GateLine2D {
  double latA = 0.0;
  double lonA = 0.0;
  double latB = 0.0;
  double lonB = 0.0;
  float headingDeg = 0.0f;
  bool hasHeading = false;
  bool valid = false;
};

inline GateLine2D makePerpGateFromPoint(double lat, double lon,
                                        float headingDeg,
                                        float halfWidthM = 14.0f) {
  GateLine2D g = {};
  constexpr double kDegToRad = 0.017453292519943295;
  double rad = (double)headingDeg * kDegToRad;
  double cosLat = cos(lat * kDegToRad);
  double lonScale = 111320.0 * (cosLat > 0.05 ? cosLat : 0.05);
  double latScale = 110540.0;
  double px = cos(rad);
  double py = -sin(rad);
  double hw = (double)(halfWidthM > 1.0f ? halfWidthM : 14.0f);
  g.latA = lat + (py * hw) / latScale;
  g.lonA = lon + (px * hw) / lonScale;
  g.latB = lat - (py * hw) / latScale;
  g.lonB = lon - (px * hw) / lonScale;
  g.headingDeg = headingDeg;
  g.hasHeading = true;
  g.valid = true;
  return g;
}

inline bool checkGateCrossing2D(double prevLat, double prevLon, float prevT,
                                double curLat, double curLon, float curT,
                                const GateLine2D &gate, float &outCrossT,
                                float &outFrac, float extraHalfWidthM = 0.0f) {
  if (!gate.valid || !std::isfinite(prevLat) || !std::isfinite(prevLon) ||
      !std::isfinite(curLat) || !std::isfinite(curLon) ||
      !std::isfinite(prevT) || !std::isfinite(curT) ||
      !std::isfinite(gate.latA) || !std::isfinite(gate.lonA) ||
      !std::isfinite(gate.latB) || !std::isfinite(gate.lonB))
    return false;
  constexpr double kDegToRad = 0.017453292519943295;
  double midLat = 0.5 * (gate.latA + gate.latB);
  double midLon = 0.5 * (gate.lonA + gate.lonB);
  double cosLat = cos(midLat * kDegToRad);
  double lonScale = 111320.0 * (cosLat > 0.05 ? cosLat : 0.05);
  constexpr double latScale = 110540.0;

  float ax = (float)((gate.lonA - midLon) * lonScale);
  float ay = (float)((gate.latA - midLat) * latScale);
  float bx = (float)((gate.lonB - midLon) * lonScale);
  float by = (float)((gate.latB - midLat) * latScale);

  float p0x = (float)((prevLon - midLon) * lonScale);
  float p0y = (float)((prevLat - midLat) * latScale);
  float p1x = (float)((curLon - midLon) * lonScale);
  float p1y = (float)((curLat - midLat) * latScale);

  float rx = p1x - p0x;
  float ry = p1y - p0y;
  float rlen = hypotf(rx, ry);
  // Reject stationary jitter (<5 cm) AND multipath/EKF teleport snaps (>18 m).
  // Even at 300 km/h (83.3 m/s) @ 10 Hz, a genuine step is only 8.3 m.
  if (!std::isfinite(rlen) || rlen < 0.05f || rlen > 18.0f)
    return false;

  float sx = bx - ax;
  float sy = by - ay;
  float rxs = rx * sy - ry * sx;
  if (!std::isfinite(rxs) || fabsf(rxs) < 1e-4f)
    return false;

  float qpx = ax - p0x;
  float qpy = ay - p0y;
  float u = (qpx * sy - qpy * sx) / rxs;
  float v = (qpx * ry - qpy * rx) / rxs;

  const float slen = hypotf(sx, sy);
  const float extraFrac =
      (std::isfinite(extraHalfWidthM) && extraHalfWidthM > 0.0f && slen > 0.5f)
          ? fminf(0.25f, extraHalfWidthM / slen)
          : 0.0f;
  const float vPad = 0.02f + extraFrac;

  if (!std::isfinite(u) || !std::isfinite(v) || u < -1e-4f || u > 1.0001f ||
      v < -vPad || v > (1.0f + vPad))
    return false;

  if (gate.hasHeading) {
    if (!std::isfinite(gate.headingDeg))
      return false;
    double hRad = (double)gate.headingDeg * kDegToRad;
    float hx = (float)sin(hRad);
    float hy = (float)cos(hRad);
    float dot = (rx * hx + ry * hy) / rlen;
    // Strict forward crossing cone: within +/-60 deg of gate heading
    // (cos(60 deg) = 0.50). Rejects backwards and perpendicular paddock
    // crossings.
    if (!std::isfinite(dot) || dot < 0.50f)
      return false;
  }

  float uClamp = (u < 0.0f) ? 0.0f : ((u > 1.0f) ? 1.0f : u);
  float crossT = prevT + uClamp * (curT - prevT);
  if (!std::isfinite(crossT))
    return false;
  outFrac = uClamp;
  outCrossT = crossT;
  return true;
}
inline bool isNullIslandCoord(double lat, double lon);
// Minimum perpendicular distance (meters) from (curLat, curLon) to a track
// centerline polyline. Returns -1.0f if invalid or <2 points.
template <typename PtT>

inline float minDistToPolylineMeters(double curLat, double curLon,
                                     const PtT *pts, size_t count,
                                     bool closedLoop = true) {
  if (!pts || count < 2 || isNullIslandCoord(curLat, curLon))
    return -1.0f;
  constexpr double kDegToRad = 0.01745329251994329577;
  const double cosLat = std::max(0.05, cos(curLat * kDegToRad));
  const double lonScale = 111320.0 * cosLat;
  constexpr double latScale = 110540.0;

  const size_t segCount = closedLoop ? count : (count - 1U);
  float minDistSq = 1e18f;

  for (size_t i = 0; i < segCount; i++) {
    const size_t j = (i + 1U < count) ? (i + 1U) : 0U;
    const float ax = (float)(((double)pts[i].lon - curLon) * lonScale);
    const float ay = (float)(((double)pts[i].lat - curLat) * latScale);
    const float bx = (float)(((double)pts[j].lon - curLon) * lonScale);
    const float by = (float)(((double)pts[j].lat - curLat) * latScale);

    const float dx = bx - ax;
    const float dy = by - ay;
    const float lenSq = dx * dx + dy * dy;
    float dSq;
    if (lenSq < 1e-4f) {
      dSq = ax * ax + ay * ay;
    } else {
      float t = -(ax * dx + ay * dy) / lenSq;
      if (t < 0.0f)
        t = 0.0f;
      else if (t > 1.0f)
        t = 1.0f;
      const float px = ax + t * dx;
      const float py = ay + t * dy;
      dSq = px * px + py * py;
    }
    if (dSq < minDistSq)
      minDistSq = dSq;
  }
  return (minDistSq < 1e17f) ? sqrtf(minDistSq) : -1.0f;
}

struct RoadEdgeEval {
  bool valid = false;
  float distCenterM = 0.0f;
  float signedLatM = 0.0f; // <0 = left of forward tangent, >0 = right
  float halfLeftM = 6.5f;
  float halfRightM = 6.5f;
  float excessM = -6.5f; // >0 means outside road edge by excessM meters
};

inline float trackLimitHAccMarginM(float hAccM) {
  if (!std::isfinite(hAccM) || hAccM <= 0.7f)
    return 0.0f;
  const float m = (hAccM - 0.7f) * 0.55f;
  return (m > 1.75f) ? 1.75f : m;
}

inline bool isHeadingAlignedDeg(float carHeadingDeg, float gateHeadingDeg,
                                float minCos = 0.342f) {
  if (!std::isfinite(carHeadingDeg) || !std::isfinite(gateHeadingDeg))
    return true;
  constexpr float kDegToRad = 0.01745329251994329577f;
  float diff = fmodf(carHeadingDeg - gateHeadingDeg + 540.0f, 360.0f) - 180.0f;
  if (!std::isfinite(diff))
    return true;
  return cosf(diff * kDegToRad) >= minCos;
}

struct TrackSurfaceClass {
  bool hasShape = false;
  bool hasPitPath = false;
  float mainCenterDistM = 999.0f;
  float mainExcessM = 999.0f;
  float pitDistM = 999.0f;
  float pitHalfWidthM = 6.0f;
  bool inPitCorridor = false;
  bool onMainTrack = false;
  bool farOffTrack = false;
};

inline TrackSurfaceClass
classifyTrackSurface(bool hasShape, float mainCenterDistM, float mainExcessM,
                     bool hasPitPath, float pitDistM, float pitWidthM,
                     bool pitDetectEnabled, bool wasInPit = false) {
  TrackSurfaceClass r = {};
  r.hasShape = hasShape;
  r.hasPitPath = hasPitPath;
  r.mainCenterDistM = mainCenterDistM;
  r.mainExcessM = mainExcessM;
  r.pitDistM = pitDistM;
  r.pitHalfWidthM = fmaxf(3.0f, pitWidthM * 0.5f + 1.0f);
  if (pitDetectEnabled && hasPitPath && std::isfinite(pitDistM) &&
      pitDistM >= 0.0f && pitDistM <= r.pitHalfWidthM) {
    // When on track (!wasInPit), require being past the main track edge AND
    // closer to the pit centerline so jitter or overlapping pit exits cannot
    // steal classification from a flying lap.
    const bool offMainForPit =
        !hasShape || (mainExcessM > (wasInPit ? 0.2f : 1.2f));
    const bool closerToPit =
        !hasShape || (pitDistM + (wasInPit ? 0.5f : 1.5f) < mainCenterDistM);
    if (offMainForPit && closerToPit) {
      r.inPitCorridor = true;
    }
  }
  if (hasShape) {
    r.onMainTrack = !r.inPitCorridor && (mainExcessM <= 4.5f);
    r.farOffTrack =
        !r.inPitCorridor && (mainCenterDistM > 25.0f) && (mainExcessM > 14.0f);
  } else {
    r.onMainTrack = !r.inPitCorridor;
    r.farOffTrack = false;
  }
  return r;
}

enum SfCrossingDecision : uint8_t {
  SF_REJECT = 0, // Ignore crossing (backwards, off-track, pit-only, too slow)
  SF_START_OR_FINISH =
      1, // Normal main-track S/F crossing (OUTLAP->VALID or lap end)
  SF_PIT_INLAP_FINISH =
      2, // Crossed S/F inside pit lane at end of a driven INLAP
  SF_SHORTCUT_INVALID =
      3 // Crossed S/F forward on-track after shortcutting circuit
};

inline SfCrossingDecision evaluateStartFinishCrossing(
    bool inPitLane, const TrackSurfaceClass &surf, float speedKph,
    bool hasHeading, float carHeadingDeg, float gateHeadingDeg,
    bool isHotStartFromIdle, bool isOutlap, bool isInlap, float onTrackDistM,
    float onTrackSec, float lapDistM, float lapElapsedSec, float trackLenM,
    bool hasValidSectors, int8_t lastCrossedSectorIdx,
    bool recentPitExit = false, float posUncertM = 0.0f) {
  // 1. Speed floor: prevent parked/pushing/GPS-wander triggers
  const float minSpd = isHotStartFromIdle ? 15.0f : 12.0f;
  if (!std::isfinite(speedKph) || speedKph < minSpd)
    return SF_REJECT;

  // 2. Vehicle heading must agree with forward gate direction (+/-70 deg)
  if (hasHeading && speedKph >= 15.0f &&
      !isHeadingAlignedDeg(carHeadingDeg, gateHeadingDeg, 0.342f)) {
    return SF_REJECT;
  }

  const float safeLenM =
      (std::isfinite(trackLenM) && trackLenM > 100.0f) ? trackLenM : 1500.0f;
  const float minTimedDistM = fmaxf(120.0f, 0.55f * safeLenM);
  const float minTimedSec = fmaxf(8.0f, safeLenM / 95.0f);

  // 3. Pit lane handling: NEVER start a timed lap inside pit lane!
  const bool inPitNow = inPitLane || surf.inPitCorridor;
  if (inPitNow) {
    if (isHotStartFromIdle || isOutlap) {
      return SF_REJECT;
    }
    // Entering pits on a driven lap and crossing pit-lane S/F logs INLAP
    if ((isInlap || lapDistM >= 0.45f * safeLenM) &&
        lapDistM >= fmaxf(100.0f, 0.45f * safeLenM) && lapElapsedSec >= 8.0f) {
      return SF_PIT_INLAP_FINISH;
    }
    return SF_REJECT;
  }

  // 4. Main-track surface & continuous approach guard (blocks paddock/off-track
  //    cuts directly onto S/F and prevents wide S/F gates triggering from
  //    adjacent service roads, while allowing pit-exit merges located just
  //    upstream of S/F to start Timed Lap 1 immediately).
  if (surf.hasShape) {
    const float uncertPad = (std::isfinite(posUncertM) && posUncertM > 0.0f)
                                ? fminf(2.5f, posUncertM * 0.6f)
                                : 0.0f;
    const float maxExcessM = (recentPitExit ? 6.5f : 5.0f) + uncertPad;
    if (surf.mainExcessM > maxExcessM) {
      return SF_REJECT;
    }
    const bool hadApproach =
        recentPitExit || (onTrackDistM >= 30.0f) || (onTrackSec >= 1.2f);
    if (!hadApproach) {
      return SF_REJECT;
    }
  }

  // 5. Hot-lap auto-start from IDLE or finishing an OUTLAP -> start Timed Lap 1
  if (isHotStartFromIdle || isOutlap) {
    return SF_START_OR_FINISH;
  }

  // 6. Completing a timed / active lap: anti-shortcut & physical minimum check
  if (lapDistM < minTimedDistM || lapElapsedSec < minTimedSec) {
    // Immediate bounce / spin near S/F -> ignore completely
    if (lapElapsedSec < 12.0f || lapDistM < 120.0f) {
      return SF_REJECT;
    }
    // Driven shortcut back onto S/F -> invalidate aborted lap, never record PB
    return SF_SHORTCUT_INVALID;
  }
  if (hasValidSectors && lastCrossedSectorIdx < 0 &&
      lapDistM < 0.72f * safeLenM) {
    return SF_SHORTCUT_INVALID;
  }
  return SF_START_OR_FINISH;
}

inline void trackLimitMarginAndGrace(uint8_t strictness, float &outMarginM,
                                     float &outGraceSec, bool &outEnabled) {
  switch (strictness) {
  case 0: // TRK_LIM_STRICT
    outMarginM = 0.0f;
    outGraceSec = 0.35f;
    outEnabled = true;
    return;
  case 2: // TRK_LIM_RELAXED
    outMarginM = 3.5f;
    outGraceSec = 0.70f;
    outEnabled = true;
    return;
  case 3: // TRK_LIM_OFF
    outMarginM = 999.0f;
    outGraceSec = 999.0f;
    outEnabled = false;
    return;
  case 1: // TRK_LIM_STD (default)
  default:
    outMarginM = 1.5f;
    outGraceSec = 0.50f;
    outEnabled = true;
    return;
  }
}

template <typename PtT>
inline RoadEdgeEval evalRoadEdgeOffsetMeters(double curLat, double curLon,
                                             const PtT *pts, size_t count,
                                             float defaultHalfWidthM,
                                             bool closedLoop = true) {
  RoadEdgeEval res = {};
  if (!pts || count < 2 || isNullIslandCoord(curLat, curLon))
    return res;
  const float defHw = (defaultHalfWidthM >= 3.0f && defaultHalfWidthM <= 25.0f)
                          ? defaultHalfWidthM
                          : 6.5f;
  constexpr double kDegToRad = 0.01745329251994329577;
  const double cosLat = std::max(0.05, cos(curLat * kDegToRad));
  const double lonScale = 111320.0 * cosLat;
  constexpr double latScale = 110540.0;

  const size_t segCount = closedLoop ? count : (count - 1U);
  float minDistSq = 1e18f;
  size_t bestI = 0, bestJ = 1;
  float bestT = 0.0f, bestPx = 0.0f, bestPy = 0.0f;
  float bestDx = 0.0f, bestDy = 0.0f, bestLenSq = 0.0f;

  for (size_t i = 0; i < segCount; i++) {
    const size_t j = (i + 1U < count) ? (i + 1U) : 0U;
    const float ax = (float)(((double)pts[i].lon - curLon) * lonScale);
    const float ay = (float)(((double)pts[i].lat - curLat) * latScale);
    const float bx = (float)(((double)pts[j].lon - curLon) * lonScale);
    const float by = (float)(((double)pts[j].lat - curLat) * latScale);

    const float dx = bx - ax;
    const float dy = by - ay;
    const float lenSq = dx * dx + dy * dy;
    float t = 0.0f;
    float px = ax, py = ay;
    if (lenSq >= 1e-4f) {
      t = -(ax * dx + ay * dy) / lenSq;
      if (t < 0.0f)
        t = 0.0f;
      else if (t > 1.0f)
        t = 1.0f;
      px = ax + t * dx;
      py = ay + t * dy;
    }
    const float dSq = px * px + py * py;
    if (dSq < minDistSq) {
      minDistSq = dSq;
      bestI = i;
      bestJ = j;
      bestT = t;
      bestPx = px;
      bestPy = py;
      bestDx = dx;
      bestDy = dy;
      bestLenSq = lenSq;
    }
  }
  if (minDistSq >= 1e17f)
    return res;

  res.valid = true;
  res.distCenterM = sqrtf(minDistSq);
  const float wl0 = (pts[bestI].halfLeftDm > 0)
                        ? ((float)pts[bestI].halfLeftDm * 0.1f)
                        : defHw;
  const float wl1 = (pts[bestJ].halfLeftDm > 0)
                        ? ((float)pts[bestJ].halfLeftDm * 0.1f)
                        : defHw;
  const float wr0 = (pts[bestI].halfRightDm > 0)
                        ? ((float)pts[bestI].halfRightDm * 0.1f)
                        : defHw;
  const float wr1 = (pts[bestJ].halfRightDm > 0)
                        ? ((float)pts[bestJ].halfRightDm * 0.1f)
                        : defHw;
  res.halfLeftM = wl0 + bestT * (wl1 - wl0);
  res.halfRightM = wr0 + bestT * (wr1 - wr0);

  if (bestLenSq >= 1e-3f) {
    const float segLen = sqrtf(bestLenSq);
    res.signedLatM = (bestPy * bestDx - bestPx * bestDy) / segLen;
    const float edgeLimit =
        (res.signedLatM < 0.0f) ? res.halfLeftM : res.halfRightM;
    res.excessM = fabsf(res.signedLatM) - edgeLimit;
  } else {
    res.signedLatM = res.distCenterM;
    res.excessM = res.distCenterM - std::min(res.halfLeftM, res.halfRightM);
  }
  return res;
}
// Projects (curLat, curLon) onto the nearest reference-lap segment within a
// local forward window around ioHintIdx, returning interpolated ref time,
// speed, and distance. Returns false on synthetic (null-island) traces.
template <typename PtT>
inline bool matchSpatialRefTrace(double curLat, double curLon, const PtT *tr,
                                 size_t n, size_t &ioHintIdx, float hintDistM,
                                 float maxMatchDistM, float &outRefTimeSec,
                                 float &outRefSpeedKph, float &outRefDistM) {
  if (!tr || n < 2 || isNullIslandCoord(curLat, curLon))
    return false;
  if (isNullIslandCoord((double)tr[0].lat, (double)tr[0].lon) &&
      isNullIslandCoord((double)tr[n - 1U].lat, (double)tr[n - 1U].lon))
    return false;

  constexpr double kDegToRad = 0.01745329251994329577;
  const double cosLat = std::max(0.05, cos(curLat * kDegToRad));
  const double lonScale = 111320.0 * cosLat;
  constexpr double latScale = 110540.0;

  auto scanRange = [&](size_t iStart, size_t iEnd, bool useDistGate,
                       size_t &bestIdx, float &bestT,
                       float &bestDistSq) -> bool {
    bool found = false;
    bestDistSq = 1e18f;
    for (size_t i = iStart; i <= iEnd && (i + 1U) < n; i++) {
      const double lat0 = (double)tr[i].lat;
      const double lon0 = (double)tr[i].lon;
      const double lat1 = (double)tr[i + 1U].lat;
      const double lon1 = (double)tr[i + 1U].lon;
      if (isNullIslandCoord(lat0, lon0) || isNullIslandCoord(lat1, lon1))
        continue;
      if (useDistGate && hintDistM >= 0.0f &&
          fabsf(tr[i].distM - hintDistM) > 350.0f)
        continue;
      const float ax = (float)((lon0 - curLon) * lonScale);
      const float ay = (float)((lat0 - curLat) * latScale);
      const float bx = (float)((lon1 - curLon) * lonScale);
      const float by = (float)((lat1 - curLat) * latScale);
      const float dx = bx - ax;
      const float dy = by - ay;
      const float lenSq = dx * dx + dy * dy;
      float t = 0.0f;
      float dSq;
      if (lenSq < 1e-4f) {
        dSq = ax * ax + ay * ay;
      } else {
        t = -(ax * dx + ay * dy) / lenSq;
        if (t < 0.0f)
          t = 0.0f;
        else if (t > 1.0f)
          t = 1.0f;
        const float px = ax + t * dx;
        const float py = ay + t * dy;
        dSq = px * px + py * py;
      }
      if (dSq < bestDistSq) {
        bestDistSq = dSq;
        bestIdx = i;
        bestT = t;
        found = true;
      }
    }
    return found;
  };

  const size_t lastSeg = n - 2U;
  const size_t hint = (ioHintIdx <= lastSeg) ? ioHintIdx : 0U;
  const size_t winLo = (hint > 8U) ? (hint - 8U) : 0U;
  const size_t winHi = std::min(lastSeg, hint + 40U);

  size_t bestIdx = hint;
  float bestT = 0.0f;
  float bestDistSq = 1e18f;
  bool ok = scanRange(winLo, winHi, false, bestIdx, bestT, bestDistSq);

  // Full-lap recovery scan if car jumped ahead of local window (e.g. GPS drop)
  if (!ok || bestDistSq > 18.0f * 18.0f) {
    size_t fbIdx = 0;
    float fbT = 0.0f;
    float fbDistSq = 1e18f;
    bool fbOk = scanRange(0, lastSeg, true, fbIdx, fbT, fbDistSq);
    if (!fbOk || fbDistSq > maxMatchDistM * maxMatchDistM) {
      fbOk = scanRange(0, lastSeg, false, fbIdx, fbT, fbDistSq);
    }
    if (fbOk && fbDistSq < bestDistSq) {
      bestIdx = fbIdx;
      bestT = fbT;
      bestDistSq = fbDistSq;
      ok = true;
    }
  }

  if (!ok || bestDistSq > maxMatchDistM * maxMatchDistM)
    return false;

  ioHintIdx = bestIdx;
  const PtT &p0 = tr[bestIdx];
  const PtT &p1 = tr[bestIdx + 1U];
  outRefTimeSec = p0.timeSec + bestT * (p1.timeSec - p0.timeSec);
  outRefSpeedKph = p0.speedKph + bestT * (p1.speedKph - p0.speedKph);
  outRefDistM = p0.distM + bestT * (p1.distM - p0.distM);
  return true;
}
// ============================================================================
// MINIMAL ALLOCATION-FREE JSON UTILITIES & TRACK-DAY HELPERS
// ============================================================================
namespace json_detail {
inline void skipWs(const char *s, size_t len, size_t &pos) {
  while (pos < len) {
    char c = s[pos];
    if (c == ' ' || c == '\t' || c == '\r' || c == '\n')
      pos++;
    else
      break;
  }
}

inline size_t skipString(const char *s, size_t len, size_t pos) {
  if (pos >= len || s[pos] != '"')
    return pos;
  pos++;
  while (pos < len) {
    char c = s[pos++];
    if (c == '\\' && pos < len) {
      pos++;
      continue;
    }
    if (c == '"')
      break;
  }
  return pos;
}

inline size_t skipValue(const char *s, size_t len, size_t pos) {
  skipWs(s, len, pos);
  if (pos >= len)
    return pos;
  char c = s[pos];
  if (c == '"')
    return skipString(s, len, pos);
  if (c == '{' || c == '[') {
    char openCh = c;
    char closeCh = (c == '{') ? '}' : ']';
    int depth = 1;
    pos++;
    while (pos < len && depth > 0) {
      char cur = s[pos];
      if (cur == '"') {
        pos = skipString(s, len, pos);
        continue;
      }
      if (cur == openCh)
        depth++;
      else if (cur == closeCh)
        depth--;
      pos++;
    }
    return pos;
  }
  while (pos < len && s[pos] != ',' && s[pos] != '}' && s[pos] != ']' &&
         s[pos] != ' ' && s[pos] != '\t' && s[pos] != '\r' && s[pos] != '\n') {
    pos++;
  }
  return pos;
}

inline const char *findKeyValInSpan(const char *s, size_t len, const char *key,
                                    size_t &outRemLen) {
  outRemLen = 0;
  if (!s || !key || !key[0] || len < 2)
    return nullptr;
  size_t pos = 0;
  skipWs(s, len, pos);
  if (pos >= len || s[pos] != '{')
    return nullptr;
  pos++;
  size_t keyLen = strlen(key);
  while (pos < len) {
    skipWs(s, len, pos);
    if (pos >= len || s[pos] == '}')
      break;
    if (s[pos] == ',') {
      pos++;
      continue;
    }
    if (s[pos] != '"') {
      size_t nextPos = skipValue(s, len, pos);
      pos = (nextPos > pos) ? nextPos : (pos + 1);
      continue;
    }
    size_t ks = pos + 1;
    size_t ke = skipString(s, len, pos);
    size_t actualLen = (ke > ks) ? (ke - 1 - ks) : 0;
    bool match = (actualLen == keyLen && memcmp(s + ks, key, keyLen) == 0);
    pos = ke;
    skipWs(s, len, pos);
    if (pos >= len || s[pos] != ':')
      continue;
    pos++;
    skipWs(s, len, pos);
    if (match && pos < len) {
      outRemLen = len - pos;
      return s + pos;
    }
    pos = skipValue(s, len, pos);
  }
  return nullptr;
}
} // namespace json_detail

inline bool jsonExtractObjectForKey(const char *json, const char *key,
                                    const char *&outStart, size_t &outLen) {
  outStart = nullptr;
  outLen = 0;
  if (!json || !key)
    return false;
  size_t rem = 0;
  const char *val = json_detail::findKeyValInSpan(json, strlen(json), key, rem);
  if (!val || rem == 0 || val[0] != '{')
    return false;
  size_t endPos = json_detail::skipValue(val, rem, 0);
  if (endPos < 2 || val[endPos - 1] != '}')
    return false;
  outStart = val;
  outLen = endPos;
  return true;
}

inline bool jsonGetStringSpan(const char *json, size_t jsonLen, const char *key,
                              char *out, size_t outSz) {
  if (!out || outSz == 0)
    return false;
  out[0] = '\0';
  size_t rem = 0;
  const char *val = json_detail::findKeyValInSpan(json, jsonLen, key, rem);
  if (!val || rem < 2 || val[0] != '"')
    return false;
  size_t p = 1;
  size_t oi = 0;
  while (p < rem) {
    char c = val[p++];
    if (c == '\\' && p < rem) {
      char esc = val[p++];
      char decoded = esc;
      if (esc == 'n')
        decoded = '\n';
      else if (esc == 'r')
        decoded = '\r';
      else if (esc == 't')
        decoded = '\t';
      if (oi + 1 < outSz)
        out[oi++] = decoded;
      continue;
    }
    if (c == '"')
      break;
    if (oi + 1 < outSz)
      out[oi++] = c;
  }
  out[oi] = '\0';
  return true;
}

inline bool jsonGetString(const char *json, const char *key, char *out,
                          size_t outSz) {
  if (!json)
    return false;
  return jsonGetStringSpan(json, strlen(json), key, out, outSz);
}

inline bool jsonGetDoubleSpan(const char *json, size_t jsonLen, const char *key,
                              double &outVal) {
  size_t rem = 0;
  const char *val = json_detail::findKeyValInSpan(json, jsonLen, key, rem);
  if (!val || rem == 0)
    return false;
  if (val[0] == '"')
    return false;
  char buf[40];
  size_t n = std::min(rem, sizeof(buf) - 1);
  memcpy(buf, val, n);
  buf[n] = '\0';
  char *endPtr = nullptr;
  double parsed = strtod(buf, &endPtr);
  if (!endPtr || endPtr == buf || !std::isfinite(parsed))
    return false;
  outVal = parsed;
  return true;
}

inline bool jsonGetDouble(const char *json, const char *key, double &outVal) {
  if (!json)
    return false;
  return jsonGetDoubleSpan(json, strlen(json), key, outVal);
}

inline bool jsonGetBoolSpan(const char *json, size_t jsonLen, const char *key,
                            bool &outVal) {
  size_t rem = 0;
  const char *val = json_detail::findKeyValInSpan(json, jsonLen, key, rem);
  if (!val || rem < 4)
    return false;
  if (rem >= 4 && memcmp(val, "true", 4) == 0) {
    outVal = true;
    return true;
  }
  if (rem >= 5 && memcmp(val, "false", 5) == 0) {
    outVal = false;
    return true;
  }
  return false;
}

inline bool jsonGetBool(const char *json, const char *key, bool &outVal) {
  if (!json)
    return false;
  return jsonGetBoolSpan(json, strlen(json), key, outVal);
}

inline void jsonEscapeCopy(const char *src, char *dst, size_t dstSz) {
  if (!dst || dstSz == 0)
    return;
  dst[0] = '\0';
  if (!src)
    return;
  size_t di = 0;
  for (size_t si = 0; src[si] != '\0' && di + 1 < dstSz; si++) {
    uint8_t ch = (uint8_t)src[si];
    if (ch == '"' || ch == '\\') {
      if (di + 2 >= dstSz)
        break;
      dst[di++] = '\\';
      dst[di++] = (char)ch;
    } else if (ch == '\r' || ch == '\n' || ch == '\t') {
      dst[di++] = ' ';
    } else if (ch < 0x20U) {
      continue;
    } else {
      dst[di++] = (char)ch;
    }
  }
  dst[di] = '\0';
}

inline void formatLapTimeMs(float sec, char *out, size_t outSz) {
  if (!out || outSz == 0)
    return;
  if (!(sec > 0.0f) || !isfinite(sec)) {
    snprintf(out, outSz, "--:--.---");
    return;
  }
  unsigned long totalMs = (unsigned long)lroundf(sec * 1000.0f);
  unsigned long mins = totalMs / 60000UL;
  unsigned long remMs = totalMs % 60000UL;
  unsigned long secs = remMs / 1000UL;
  unsigned long ms = remMs % 1000UL;
  if (mins > 0) {
    snprintf(out, outSz, "%lu:%02lu.%03lu", mins, secs, ms);
  } else {
    snprintf(out, outSz, "%lu.%03lu", secs, ms);
  }
}

inline void evaluateDriverAndOverallBest(float lapSec, bool isValid,
                                         float &drvBest, float &overallBest,
                                         bool &outNewDrvBest,
                                         bool &outNewOverallBest) {
  outNewDrvBest = false;
  outNewOverallBest = false;
  if (!isValid || !(lapSec > 0.0f) || !isfinite(lapSec))
    return;
  if (drvBest <= 0.0f || lapSec < drvBest) {
    drvBest = lapSec;
    outNewDrvBest = true;
  }
  if (overallBest <= 0.0f || lapSec < overallBest) {
    overallBest = lapSec;
    outNewOverallBest = true;
  }
}

inline void sanitizeFileSlug(const char *in, char *out, size_t outSz,
                             size_t maxChars = 16) {
  if (!out || outSz == 0)
    return;
  out[0] = '\0';
  if (!in)
    return;
  size_t limit = std::min(outSz - 1, maxChars);
  size_t oi = 0;
  bool prevUnderscore = true;
  for (size_t i = 0; in[i] != '\0' && oi < limit; i++) {
    unsigned char c = (unsigned char)in[i];
    if (isalnum(c)) {
      out[oi++] = (char)toupper(c);
      prevUnderscore = false;
    } else if (!prevUnderscore) {
      if (oi + 1 < limit) {
        out[oi++] = '_';
        prevUnderscore = true;
      } else {
        break;
      }
    }
  }
  while (oi > 0 && out[oi - 1] == '_')
    oi--;
  out[oi] = '\0';
}

inline bool isNullIslandCoord(double lat, double lon) {
  return !isfinite(lat) || !isfinite(lon) ||
         (fabs(lat) < 1e-4 && fabs(lon) < 1e-4);
}

// Mode-filtered driving view cycling:
// stageType: 0=RALLY [0,1,2,3,4], 1=TRACK [0,1,3,4], 2=DRAG [0,1,2,3,4],
// 3=DASH [0,3,4]
inline uint8_t nextDrivingView(uint8_t curView, uint8_t stageType, int8_t dir) {
  static const uint8_t kDashViews[3] = {0, 3, 4};
  static const uint8_t kTrackViews[4] = {0, 1, 3, 4};
  static const uint8_t kAllViews[5] = {0, 1, 2, 3, 4};
  const uint8_t *list = kAllViews;
  int count = 5;
  if (stageType == 3) {
    list = kDashViews;
    count = 3;
  } else if (stageType == 1) {
    list = kTrackViews;
    count = 4;
  }
  int pos = -1;
  for (int i = 0; i < count; i++) {
    if (list[i] == curView) {
      pos = i;
      break;
    }
  }
  if (pos < 0)
    return list[0];
  int step = (dir >= 0) ? 1 : -1;
  return list[(pos + count + step) % count];
}

// Per-microsector Track scoring (matches recce-module.html
// finalizeF1Microsectors): Returns 4=Cyan (Lap 1 baseline), 2=Purple (session
// best), 1=Green (matched/PB), 3=Amber (slower)
inline uint8_t scoreMicroSector(float segSec, bool hasPrevLapRef, bool &hasBest,
                                float &bestSec, float purpleThreshSec) {
  float clampedSeg = (segSec > 0.05f) ? segSec : 0.05f;
  if (!hasPrevLapRef || !hasBest || bestSec <= 0.0f) {
    bestSec = clampedSeg;
    hasBest = true;
    return 4;
  }
  float diff = clampedSeg - bestSec;
  if (diff <= -purpleThreshSec) {
    bestSec = clampedSeg;
    return 2;
  }
  if (diff <= 0.02f) {
    if (clampedSeg < bestSec)
      bestSec = clampedSeg;
    return 1;
  }
  return 3;
}

inline void sanitizeDriverName(const char *src, char *dst, size_t dstSz,
                               uint8_t fallbackIdx = 0) {
  if (!dst || dstSz == 0)
    return;
  dst[0] = '\0';
  size_t maxLen = (dstSz > 1) ? (dstSz - 1) : 0;
  size_t oi = 0;
  if (src) {
    for (size_t i = 0; src[i] != '\0' && oi < maxLen; i++) {
      unsigned char c = (unsigned char)src[i];
      if (c < 0x20U || c >= 0x7FU || c == '"' || c == '\\')
        continue;
      if (c == ' ') {
        if (oi == 0 || dst[oi - 1] == ' ')
          continue;
        dst[oi++] = ' ';
      } else if (isalnum(c) || c == '-' || c == '_' || c == '.') {
        dst[oi++] = (char)toupper(c);
      }
    }
  }
  while (oi > 0 && dst[oi - 1] == ' ')
    oi--;
  dst[oi] = '\0';
  if (dst[0] == '\0') {
    snprintf(dst, dstSz, "DRIVER %u", (unsigned)(fallbackIdx + 1U));
  }
}

inline void sanitizeDriverTag(const char *src, const char *fallbackName,
                              char *dst, size_t dstSz) {
  if (!dst || dstSz < 4) {
    if (dst && dstSz > 0)
      dst[0] = '\0';
    return;
  }
  size_t ti = 0;
  if (src) {
    for (size_t i = 0; src[i] != '\0' && ti < 3; i++) {
      unsigned char c = (unsigned char)src[i];
      if (c < 0x20U || c >= 0x7FU || c == '"' || c == '\\')
        continue;
      if (isalnum(c))
        dst[ti++] = (char)toupper(c);
    }
  }
  if (ti == 0 && fallbackName) {
    for (size_t i = 0; fallbackName[i] != '\0' && ti < 3; i++) {
      unsigned char c = (unsigned char)fallbackName[i];
      if (isalnum(c))
        dst[ti++] = (char)toupper(c);
    }
  }
  while (ti < 3)
    dst[ti++] = 'X';
  dst[3] = '\0';
}

inline bool eqAsciiIgnoreCase(const char *a, const char *b) {
  if (!a || !b)
    return false;
  while (*a && *b) {
    if (tolower((unsigned char)*a) != tolower((unsigned char)*b))
      return false;
    a++;
    b++;
  }
  return (*a == '\0' && *b == '\0');
}

inline bool isDriverSlotCreated(uint8_t idx, const char *name, const char *tag,
                                uint16_t validLaps, float bestLapSec) {
  if (idx == 0 && name && name[0] != '\0')
    return true;
  if (validLaps > 0 || bestLapSec > 0.1f)
    return true;
  char defName[16];
  snprintf(defName, sizeof(defName), "DRIVER %u", (unsigned)(idx + 1U));
  char defTag[4];
  if (idx < 9) {
    snprintf(defTag, sizeof(defTag), "DR%u", (unsigned)((idx + 1U) % 10U));
  } else {
    snprintf(defTag, sizeof(defTag), "D%02u", (unsigned)((idx + 1U) % 100U));
  }
  if (name && name[0] != '\0' && !eqAsciiIgnoreCase(name, defName) &&
      !eqAsciiIgnoreCase(name, "DRIVER")) {
    return true;
  }
  if (tag && tag[0] != '\0' && !eqAsciiIgnoreCase(tag, defTag) &&
      !eqAsciiIgnoreCase(tag, "DRV") && !eqAsciiIgnoreCase(tag, "DRI")) {
    return true;
  }
  return false;
}

inline uint8_t buildCreatedDriverList(const bool *createdFlags,
                                      uint8_t totalCount, uint8_t *outIndices,
                                      uint8_t maxOut) {
  if (!outIndices || maxOut == 0)
    return 0;
  uint8_t cnt = 0;
  if (createdFlags) {
    for (uint8_t i = 0; i < totalCount && cnt < maxOut; i++) {
      if (createdFlags[i])
        outIndices[cnt++] = i;
    }
  }
  if (cnt == 0 && totalCount > 0) {
    outIndices[cnt++] = 0;
  }
  return cnt;
}

inline uint8_t stepCreatedDriver(const uint8_t *createdIndices,
                                 uint8_t createdCount, uint8_t curIdx,
                                 int8_t step = 1) {
  if (!createdIndices || createdCount == 0)
    return 0;
  int pos = -1;
  for (uint8_t i = 0; i < createdCount; i++) {
    if (createdIndices[i] == curIdx) {
      pos = (int)i;
      break;
    }
  }
  if (pos < 0)
    return createdIndices[0];
  int next =
      (pos + (int)createdCount + (step >= 0 ? 1 : -1)) % (int)createdCount;
  return createdIndices[next];
}

inline bool sanitizeTrackUploadSlug(const char *fname, char *outSlug,
                                    size_t outSz) {
  if (!outSlug || outSz < 2)
    return false;
  outSlug[0] = '\0';
  if (!fname)
    return false;
  while (*fname == ' ' || *fname == '\t' || *fname == '\r' || *fname == '\n')
    fname++;
  size_t len = strlen(fname);
  while (len > 0 && (fname[len - 1] == ' ' || fname[len - 1] == '\t' ||
                     fname[len - 1] == '\r' || fname[len - 1] == '\n')) {
    len--;
  }
  // Strip path prefix if any
  for (size_t i = len; i > 0; i--) {
    if (fname[i - 1] == '/' || fname[i - 1] == '\\') {
      fname += i;
      len -= i;
      break;
    }
  }
  // Strip trailing .json case-insensitively BEFORE sanitizing/truncating
  if (len >= 5) {
    const char *tail = fname + len - 5;
    if (tail[0] == '.' && tolower((unsigned char)tail[1]) == 'j' &&
        tolower((unsigned char)tail[2]) == 's' &&
        tolower((unsigned char)tail[3]) == 'o' &&
        tolower((unsigned char)tail[4]) == 'n') {
      len -= 5;
    }
  }
  size_t oi = 0;
  size_t cap = std::min(outSz - 1, (size_t)24);
  for (size_t i = 0; i < len && oi < cap; i++) {
    unsigned char c = (unsigned char)fname[i];
    if (isalnum(c) || c == '_' || c == '-') {
      outSlug[oi++] = (char)tolower(c);
    }
  }
  outSlug[oi] = '\0';
  return oi >= 1;
}

inline bool isValidTrackUploadJson(const char *json, size_t len) {
  if (!json || len == 0)
    return false;
  size_t start = 0;
  while (start < len && (json[start] == ' ' || json[start] == '\t' ||
                         json[start] == '\r' || json[start] == '\n')) {
    start++;
  }
  size_t end = len;
  while (end > start && (json[end - 1] == ' ' || json[end - 1] == '\t' ||
                         json[end - 1] == '\r' || json[end - 1] == '\n')) {
    end--;
  }
  size_t trimmedLen = end - start;
  if (trimmedLen <= 10 || trimmedLen > 49152)
    return false;
  if (json[start] != '{' || json[end - 1] != '}')
    return false;
  char nameBuf[32] = "";
  return jsonGetStringSpan(json + start, trimmedLen, "name", nameBuf,
                           sizeof(nameBuf)) &&
         nameBuf[0] != '\0';
}

inline bool isAllowedPortalDownloadPath(const char *path) {
  if (!path || path[0] != '/')
    return false;
  if (strstr(path, "..") != nullptr)
    return false;
  for (const char *p = path; *p; p++) {
    unsigned char c = (unsigned char)*p;
    if (c < 0x20U || c == 0x7FU || c == '\\')
      return false;
  }
  if (strcmp(path, "/queue/pending_laps.jsonl") == 0)
    return true;
  if (strncmp(path, "/logs/", 6) == 0 && path[6] != '\0')
    return true;
  if (strncmp(path, "/recce/", 7) == 0 && path[7] != '\0')
    return true;
  if (strncmp(path, "/tracks/", 8) == 0 && path[8] != '\0')
    return true;
  return false;
}

// ============================================================================
// 6-AXIS BMI088 GRAVITY REMOVAL & LEVEL-FRAME PROJECTION FILTER
// ============================================================================
struct ImuGravityFilter {
  static constexpr float kRadToDeg = 57.2957795f;

  bool initialized = false;
  float gx = 0.0f, gy = 0.0f,
        gz = 1.0f;   // Unit gravity reaction ("up") vector in sensor frame
  float gMag = 1.0f; // Calibrated resting |g| scale [0.92..1.08]
  float gyroBiasX = 0.0f, gyroBiasY = 0.0f, gyroBiasZ = 0.0f; // rad/s
  float zSign = 1.0f; // +1 upright, -1 inverted
  float settleSec = 0.0f;
  float stillSec = 0.0f;

  // Gravity-removed body accelerations (g)
  float linX = 0.0f, linY = 0.0f, linZ = 0.0f;
  // Projected horizontal / vertical driving dynamics (g) & true vertical yaw
  // rate (deg/s)
  float longG = 0.0f, latG = 0.0f, vertG = 0.0f;
  float yawRateDps = 0.0f;
  float tiltDeg = 0.0f;

  static inline float clampf(float v, float lo, float hi) {
    return (v < lo) ? lo : ((v > hi) ? hi : v);
  }

  static inline float hypot3(float x, float y, float z) {
    return sqrtf(x * x + y * y + z * z);
  }

  void updateLevelProjection(float wx, float wy, float wz) {
    linX = 0.0f;
    linY = 0.0f;
    linZ = 0.0f;
    longG = 0.0f;
    latG = 0.0f;
    vertG = 0.0f;
    float wzVert = zSign * (wx * gx + wy * gy + wz * gz);
    yawRateDps = wzVert * kRadToDeg;
    tiltDeg = acosf(clampf(fabsf(gz), 0.0f, 1.0f)) * kRadToDeg;
  }

  void resetFromRestingSample(float axG, float ayG, float azG,
                              float wxRads = 0.0f, float wyRads = 0.0f,
                              float wzRads = 0.0f,
                              bool captureGyroBias = true) {
    float norm = hypot3(axG, ayG, azG);
    if (norm > 0.50f && norm < 1.50f && isfinite(norm)) {
      float inv = 1.0f / norm;
      gx = axG * inv;
      gy = ayG * inv;
      gz = azG * inv;
      gMag = clampf(norm, 0.92f, 1.08f);
    } else {
      gx = 0.0f;
      gy = 0.0f;
      gz = 1.0f;
      gMag = 1.0f;
    }
    if (fabsf(gz) > 0.25f) {
      zSign = (gz >= 0.0f) ? 1.0f : -1.0f;
    }
    if (captureGyroBias && hypot3(wxRads, wyRads, wzRads) < 0.25f) {
      gyroBiasX = clampf(wxRads, -0.25f, 0.25f);
      gyroBiasY = clampf(wyRads, -0.25f, 0.25f);
      gyroBiasZ = clampf(wzRads, -0.25f, 0.25f);
    }
    initialized = true;
    settleSec = 1.5f;
    stillSec = 0.0f;
    updateLevelProjection(wxRads - gyroBiasX, wyRads - gyroBiasY,
                          wzRads - gyroBiasZ);
  }

  void step(float axG, float ayG, float azG, float wxRads, float wyRads,
            float wzRads, float dtSec, float speedKph) {
    if (!isfinite(axG) || !isfinite(ayG) || !isfinite(azG) ||
        !isfinite(wxRads) || !isfinite(wyRads) || !isfinite(wzRads)) {
      return;
    }
    if (!initialized) {
      resetFromRestingSample(axG, ayG, azG, wxRads, wyRads, wzRads, true);
      return;
    }
    float dt = clampf(dtSec, 0.001f, 0.05f);
    if (settleSec > 0.0f) {
      settleSec = std::max(0.0f, settleSec - dt);
    }

    // 1. Bias-corrected angular rate & exact Rodrigues rotation of gHat by (-w
    // * dt)
    float wx = wxRads - gyroBiasX;
    float wy = wyRads - gyroBiasY;
    float wz = wzRads - gyroBiasZ;
    float wNorm = hypot3(wx, wy, wz);
    float theta = wNorm * dt;
    if (theta > 1e-6f) {
      float invW = 1.0f / wNorm;
      float ux = wx * invW;
      float uy = wy * invW;
      float uz = wz * invW;
      float c = cosf(theta);
      float s = sinf(theta);
      float uDotG = ux * gx + uy * gy + uz * gz;
      float cx = uy * gz - uz * gy;
      float cy = uz * gx - ux * gz;
      float cz = ux * gy - uy * gx;
      float k = uDotG * (1.0f - c);
      gx = gx * c - cx * s + ux * k;
      gy = gy * c - cy * s + uy * k;
      gz = gz * c - cz * s + uz * k;
    } else {
      float cx = wy * gz - wz * gy;
      float cy = wz * gx - wx * gz;
      float cz = wx * gy - wy * gx;
      gx -= cx * dt;
      gy -= cy * dt;
      gz -= cz * dt;
    }
    float gLen = hypot3(gx, gy, gz);
    if (gLen > 1e-5f) {
      float invG = 1.0f / gLen;
      gx *= invG;
      gy *= invG;
      gz *= invG;
    } else {
      gx = 0.0f;
      gy = 0.0f;
      gz = 1.0f;
    }

    // 2. Online stationary gyro bias + 1g magnitude trim when parked/resting
    float aNorm = hypot3(axG, ayG, azG);
    float magErr = fabsf(aNorm - gMag);
    if (speedKph < 2.5f && magErr < 0.045f && wNorm < 0.05f) {
      stillSec = std::min(10.0f, stillSec + dt);
      if (stillSec > 0.6f) {
        float aBias = 1.0f - expf(-dt / 2.5f);
        gyroBiasX =
            clampf(gyroBiasX + (wxRads - gyroBiasX) * aBias, -0.25f, 0.25f);
        gyroBiasY =
            clampf(gyroBiasY + (wyRads - gyroBiasY) * aBias, -0.25f, 0.25f);
        gyroBiasZ =
            clampf(gyroBiasZ + (wzRads - gyroBiasZ) * aBias, -0.25f, 0.25f);
        wx = wxRads - gyroBiasX;
        wy = wyRads - gyroBiasY;
        wz = wzRads - gyroBiasZ;
        wNorm = hypot3(wx, wy, wz);
        float aMag = 1.0f - expf(-dt / 4.0f);
        gMag = clampf(gMag + (aNorm - gMag) * aMag, 0.92f, 1.08f);
        magErr = fabsf(aNorm - gMag);
      }
    } else {
      stillSec = 0.0f;
    }

    // 3. Adaptive accel fusion (reject cornering/braking/launch g-loads)
    float aCrossG = 0.0f;
    if (aNorm > 1e-5f) {
      float invA0 = 1.0f / aNorm;
      float axu = axG * invA0, ayu = ayG * invA0, azu = azG * invA0;
      aCrossG =
          hypot3(ayu * gz - azu * gy, azu * gx - axu * gz, axu * gy - ayu * gx);
    }
    float tau = 0.0f;
    if (aNorm >= 0.50f && aNorm <= 1.80f) {
      if (settleSec > 0.0f && magErr < 0.25f) {
        tau = 0.15f;
      } else if (speedKph < 3.0f) {
        if (wNorm < 0.15f && magErr < 0.08f && aCrossG < 0.18f) {
          tau = 0.35f;
        } else if (wNorm < 0.20f && magErr < 0.14f) {
          tau = 0.90f;
        }
      } else {
        float yawRads = fabsf(wx * gx + wy * gy + wz * gz);
        if (aCrossG <= 0.10f && magErr <= 0.08f && yawRads <= 0.06f &&
            wNorm <= 0.20f) {
          tau = (magErr < 0.05f && yawRads < 0.04f && aCrossG < 0.06f) ? 5.0f
                                                                       : 9.0f;
        }
      }
    }
    if (tau > 0.0f && aNorm > 1e-5f) {
      float invA = 1.0f / aNorm;
      float axUnit = axG * invA;
      float ayUnit = ayG * invA;
      float azUnit = azG * invA;
      float alpha = 1.0f - expf(-dt / tau);
      gx += (axUnit - gx) * alpha;
      gy += (ayUnit - gy) * alpha;
      gz += (azUnit - gz) * alpha;
      float n = hypot3(gx, gy, gz);
      if (n > 1e-5f) {
        float invN = 1.0f / n;
        gx *= invN;
        gy *= invN;
        gz *= invN;
      }
    }

    // 4. Subtract estimated gravity vector from measured specific force
    linX = axG - gMag * gx;
    linY = ayG - gMag * gy;
    linZ = azG - gMag * gz;

    // 5. Project linear acceleration onto horizontal vehicle axes orthogonal to
    // gHat
    float ex = 0.0f, ey = 1.0f,
          ez = 0.0f; // Lateral axis (+Y projected horizontal)
    float fx = 1.0f, fy = 0.0f, fz = 0.0f; // Longitudinal axis
    if (fabsf(gy) < 0.85f) {
      // Project body +Y orthogonal to gHat
      float lx = -gy * gx;
      float ly = 1.0f - gy * gy;
      float lz = -gy * gz;
      float lLen = hypot3(lx, ly, lz);
      if (lLen > 1e-5f) {
        float invL = 1.0f / lLen;
        ex = lx * invL;
        ey = ly * invL;
        ez = lz * invL;
      }
      // eLong = normalize(eLat x gHat) * zSign (continuous through vertical
      // windshield pitch)
      float cx = (ey * gz - ez * gy) * zSign;
      float cy = (ez * gx - ex * gz) * zSign;
      float cz = (ex * gy - ey * gx) * zSign;
      float cLen = hypot3(cx, cy, cz);
      if (cLen > 1e-5f) {
        float invC = 1.0f / cLen;
        fx = cx * invC;
        fy = cy * invC;
        fz = cz * invC;
      }
    } else {
      // Sideways roll fallback: project body +X orthogonal to gHat
      float kx = 1.0f - gx * gx;
      float ky = -gx * gy;
      float kz = -gx * gz;
      float kLen = hypot3(kx, ky, kz);
      if (kLen > 1e-5f) {
        float invK = 1.0f / kLen;
        fx = kx * invK;
        fy = ky * invK;
        fz = kz * invK;
      }
      // eLat = normalize(gHat x eLong) * zSign
      float cx = (gy * fz - gz * fy) * zSign;
      float cy = (gz * fx - gx * fz) * zSign;
      float cz = (gx * fy - gy * fx) * zSign;
      float cLen = hypot3(cx, cy, cz);
      if (cLen > 1e-5f) {
        float invC = 1.0f / cLen;
        ex = cx * invC;
        ey = cy * invC;
        ez = cz * invC;
      }
    }

    longG = linX * fx + linY * fy + linZ * fz;
    latG = linX * ex + linY * ey + linZ * ez;
    vertG = linX * gx + linY * gy + linZ * gz;
    yawRateDps = zSign * (wx * gx + wy * gy + wz * gz) * kRadToDeg;
    tiltDeg = acosf(clampf(fabsf(gz), 0.0f, 1.0f)) * kRadToDeg;
  }
};

enum ImuOrientErr : uint8_t {
  IMU_CAL_OK = 0,
  IMU_CAL_BAD_NORM = 1,
  IMU_CAL_TOO_CLOSE = 2,
  IMU_CAL_WRONG_HAND = 3
};

static inline void setIdentityImuRotMat(float r[9]) {
  if (!r)
    return;
  r[0] = 1.0f;
  r[1] = 0.0f;
  r[2] = 0.0f;
  r[3] = 0.0f;
  r[4] = 1.0f;
  r[5] = 0.0f;
  r[6] = 0.0f;
  r[7] = 0.0f;
  r[8] = 1.0f;
}

static inline void applyImuRotMat(const float r[9], float ix, float iy,
                                  float iz, float &ox, float &oy, float &oz) {
  if (!r) {
    ox = ix;
    oy = iy;
    oz = iz;
    return;
  }
  ox = r[0] * ix + r[1] * iy + r[2] * iz;
  oy = r[3] * ix + r[4] * iy + r[5] * iz;
  oz = r[6] * ix + r[7] * iy + r[8] * iz;
}

static inline bool isValidImuRotMat(const float r[9]) {
  if (!r)
    return false;
  for (int i = 0; i < 9; i++) {
    if (!isfinite(r[i]))
      return false;
  }
  for (int row = 0; row < 3; row++) {
    const float *a = &r[row * 3];
    float n = sqrtf(a[0] * a[0] + a[1] * a[1] + a[2] * a[2]);
    if (n < 0.95f || n > 1.05f)
      return false;
  }
  auto dotRow = [&](int i, int j) {
    return r[i * 3] * r[j * 3] + r[i * 3 + 1] * r[j * 3 + 1] +
           r[i * 3 + 2] * r[j * 3 + 2];
  };
  if (fabsf(dotRow(0, 1)) > 0.08f || fabsf(dotRow(0, 2)) > 0.08f ||
      fabsf(dotRow(1, 2)) > 0.08f)
    return false;
  float det = r[0] * (r[4] * r[8] - r[5] * r[7]) -
              r[1] * (r[3] * r[8] - r[5] * r[6]) +
              r[2] * (r[3] * r[7] - r[4] * r[6]);
  return (det > 0.90f);
}

static inline ImuOrientErr
solveImuOrientation3Pose(const float aUp[3], const float aScreenUp[3],
                         const float aRightUp[3], float outR[9],
                         float *outOrthoErrDeg = nullptr) {
  if (!aUp || !aScreenUp || !aRightUp || !outR)
    return IMU_CAL_BAD_NORM;
  auto norm3 = [](const float v[3], float u[3]) -> bool {
    for (int i = 0; i < 3; i++) {
      if (!isfinite(v[i]))
        return false;
    }
    float n = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (n < 0.65f || n > 1.35f)
      return false;
    float inv = 1.0f / n;
    u[0] = v[0] * inv;
    u[1] = v[1] * inv;
    u[2] = v[2] * inv;
    return true;
  };
  auto dot3 = [](const float a[3], const float b[3]) -> float {
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
  };
  auto cross3 = [](const float a[3], const float b[3], float c[3]) {
    c[0] = a[1] * b[2] - a[2] * b[1];
    c[1] = a[2] * b[0] - a[0] * b[2];
    c[2] = a[0] * b[1] - a[1] * b[0];
  };
  auto unitize = [](float v[3]) -> bool {
    float n = sqrtf(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
    if (n < 1e-4f || !isfinite(n))
      return false;
    float inv = 1.0f / n;
    v[0] *= inv;
    v[1] *= inv;
    v[2] *= inv;
    return true;
  };

  float z[3], x0[3], y0[3];
  if (!norm3(aUp, z) || !norm3(aScreenUp, x0) || !norm3(aRightUp, y0))
    return IMU_CAL_BAD_NORM;

  const float dxz = dot3(x0, z);
  const float dyz = dot3(y0, z);
  if (fabsf(dxz) >= 0.70f || fabsf(dyz) >= 0.70f)
    return IMU_CAL_TOO_CLOSE;

  float x1[3] = {x0[0] - dxz * z[0], x0[1] - dxz * z[1], x0[2] - dxz * z[2]};
  if (!unitize(x1))
    return IMU_CAL_TOO_CLOSE;

  float yRh[3];
  cross3(z, x1, yRh);
  if (!unitize(yRh))
    return IMU_CAL_TOO_CLOSE;
  if (dot3(y0, yRh) < 0.50f)
    return IMU_CAL_WRONG_HAND;

  float y1[3] = {y0[0] - dyz * z[0], y0[1] - dyz * z[1], y0[2] - dyz * z[2]};
  if (!unitize(y1))
    return IMU_CAL_TOO_CLOSE;

  float xFromY[3];
  cross3(y1, z, xFromY);
  if (!unitize(xFromY))
    return IMU_CAL_TOO_CLOSE;

  float xFinal[3] = {x1[0] + xFromY[0], x1[1] + xFromY[1], x1[2] + xFromY[2]};
  if (!unitize(xFinal))
    return IMU_CAL_TOO_CLOSE;

  float yFinal[3];
  cross3(z, xFinal, yFinal);
  if (!unitize(yFinal))
    return IMU_CAL_TOO_CLOSE;

  outR[0] = xFinal[0];
  outR[1] = xFinal[1];
  outR[2] = xFinal[2];
  outR[3] = yFinal[0];
  outR[4] = yFinal[1];
  outR[5] = yFinal[2];
  outR[6] = z[0];
  outR[7] = z[1];
  outR[8] = z[2];

  if (outOrthoErrDeg) {
    auto clampDot = [](float v) {
      return (v < -1.0f) ? -1.0f : ((v > 1.0f) ? 1.0f : v);
    };
    const float kR2D = 57.2957795f;
    float e1 = fabsf(acosf(clampDot(dxz)) * kR2D - 90.0f);
    float e2 = fabsf(acosf(clampDot(dyz)) * kR2D - 90.0f);
    float e3 = fabsf(acosf(clampDot(dot3(x0, y0))) * kR2D - 90.0f);
    *outOrthoErrDeg = std::max(e1, std::max(e2, e3));
  }
  return IMU_CAL_OK;
}

static inline void formatImuAxisMap(const float r[9], char *buf,
                                    size_t bufLen) {
  if (!buf || bufLen == 0)
    return;
  if (!isValidImuRotMat(r)) {
    snprintf(buf, bufLen, "IDENTITY");
    return;
  }
  static const char kAxes[3] = {'X', 'Y', 'Z'};
  char signCh[3] = {};
  char colCh[3] = {};
  for (int row = 0; row < 3; row++) {
    int bestCol = 0;
    float bestAbs = -1.0f;
    for (int col = 0; col < 3; col++) {
      float a = fabsf(r[row * 3 + col]);
      if (a > bestAbs) {
        bestAbs = a;
        bestCol = col;
      }
    }
    if (bestAbs < 0.965f) {
      snprintf(buf, bufLen, "3D MATRIX CAL");
      return;
    }
    signCh[row] = (r[row * 3 + bestCol] >= 0.0f) ? '+' : '-';
    colCh[row] = kAxes[bestCol];
  }
  snprintf(buf, bufLen, "X=%c%c Y=%c%c Z=%c%c", signCh[0], colCh[0], signCh[1],
           colCh[1], signCh[2], colCh[2]);
}

// ============================================================================
// GNSS POSITION JITTER SCATTER & ROLLING 60S HDOP TRACKER
// ============================================================================
struct GnssJitterTracker {
  static constexpr uint8_t MAX_PTS = 120;
  static constexpr uint8_t MAX_HIST = 60;
  static constexpr double kDegToRad = 0.01745329251994329577;

  int16_t dEastCm[MAX_PTS] = {};
  int16_t dNorthCm[MAX_PTS] = {};
  uint8_t ptHead = 0;
  uint8_t ptCount = 0;
  uint32_t ptSeq = 0;

  bool anchorValid = false;
  double anchorLat = 0.0;
  double anchorLon = 0.0;
  float curEastM = 0.0f, curNorthM = 0.0f;
  float meanEastM = 0.0f, meanNorthM = 0.0f;
  float cep50M = 0.0f, r95M = 0.0f, rmsM = 0.0f, maxRadM = 0.0f;

  uint16_t hdopHistX100[MAX_HIST] = {};
  uint16_t hAccHistCm[MAX_HIST] = {};
  uint8_t histHead = 0;
  uint8_t histCount = 0;
  float hdopMin = 9.99f, hdopMax = 0.0f, hdopAvg = 9.99f;

  void resetAnchor() {
    anchorValid = false;
    anchorLat = 0.0;
    anchorLon = 0.0;
    ptHead = 0;
    ptCount = 0;
    ptSeq++;
    curEastM = curNorthM = meanEastM = meanNorthM = 0.0f;
    cep50M = r95M = rmsM = maxRadM = 0.0f;
  }

  void pushPositionFix(double lat, double lon) {
    if (isNullIslandCoord(lat, lon))
      return;
    double eastM = 0.0;
    double northM = 0.0;
    if (!anchorValid) {
      anchorValid = true;
      anchorLat = lat;
      anchorLon = lon;
    } else {
      double cosLat = std::max(0.05, cos(anchorLat * kDegToRad));
      eastM = (lon - anchorLon) * 111320.0 * cosLat;
      northM = (lat - anchorLat) * 111320.0;
      if (hypot(eastM, northM) > 25.0) {
        anchorLat = lat;
        anchorLon = lon;
        ptHead = 0;
        ptCount = 0;
        eastM = 0.0;
        northM = 0.0;
      }
    }

    curEastM = (float)eastM;
    curNorthM = (float)northM;
    int cmE = (int)lround(eastM * 100.0);
    int cmN = (int)lround(northM * 100.0);
    cmE = std::max(-30000, std::min(30000, cmE));
    cmN = std::max(-30000, std::min(30000, cmN));

    dEastCm[ptHead] = (int16_t)cmE;
    dNorthCm[ptHead] = (int16_t)cmN;
    ptHead = (uint8_t)((ptHead + 1U) % MAX_PTS);
    if (ptCount < MAX_PTS)
      ptCount++;
    ptSeq++;

    if (ptCount == 0)
      return;
    double sumE = 0.0, sumN = 0.0;
    for (uint8_t i = 0; i < ptCount; i++) {
      uint8_t idx = (uint8_t)((ptHead + MAX_PTS - ptCount + i) % MAX_PTS);
      sumE += (double)dEastCm[idx] * 0.01;
      sumN += (double)dNorthCm[idx] * 0.01;
    }
    meanEastM = (float)(sumE / (double)ptCount);
    meanNorthM = (float)(sumN / (double)ptCount);

    float rads[MAX_PTS];
    double sqSum = 0.0;
    float mx = 0.0f;
    for (uint8_t i = 0; i < ptCount; i++) {
      uint8_t idx = (uint8_t)((ptHead + MAX_PTS - ptCount + i) % MAX_PTS);
      float de = (float)dEastCm[idx] * 0.01f - meanEastM;
      float dn = (float)dNorthCm[idx] * 0.01f - meanNorthM;
      float r = hypotf(de, dn);
      rads[i] = r;
      sqSum += (double)r * (double)r;
      if (r > mx)
        mx = r;
    }
    std::sort(rads, rads + ptCount);
    rmsM = sqrtf((float)(sqSum / (double)ptCount));
    maxRadM = mx;
    size_t i50 = (size_t)((ptCount - 1U) / 2U);
    size_t i95 = std::min<size_t>(
        (size_t)ptCount - 1U, (size_t)lroundf(0.95f * (float)(ptCount - 1U)));
    cep50M = rads[i50];
    r95M = rads[i95];
  }

  void pushHdopSample1Hz(float hdop, float hAccM) {
    float cHdop =
        isfinite(hdop) ? std::max(0.0f, std::min(9.99f, hdop)) : 9.99f;
    float cHAcc =
        isfinite(hAccM) ? std::max(0.0f, std::min(99.99f, hAccM)) : 99.99f;
    hdopHistX100[histHead] = (uint16_t)lroundf(cHdop * 100.0f);
    hAccHistCm[histHead] = (uint16_t)lroundf(cHAcc * 100.0f);
    histHead = (uint8_t)((histHead + 1U) % MAX_HIST);
    if (histCount < MAX_HIST)
      histCount++;

    float mn = 9.99f, mx = 0.0f, sum = 0.0f;
    uint8_t validCnt = 0;
    for (uint8_t i = 0; i < histCount; i++) {
      uint8_t idx = (uint8_t)((histHead + MAX_HIST - histCount + i) % MAX_HIST);
      float v = (float)hdopHistX100[idx] * 0.01f;
      if (hdopHistX100[idx] < 995U) {
        if (v < mn)
          mn = v;
        if (v > mx)
          mx = v;
        sum += v;
        validCnt++;
      }
    }
    if (validCnt > 0) {
      hdopMin = mn;
      hdopMax = mx;
      hdopAvg = sum / (float)validCnt;
    } else {
      hdopMin = 9.99f;
      hdopMax = 9.99f;
      hdopAvg = 9.99f;
    }
  }

  static inline uint8_t hdopQualityTier(float hdop) {
    if (!isfinite(hdop) || hdop <= 0.0f)
      return 4;
    if (hdop <= 1.0f)
      return 0; // IDEAL
    if (hdop <= 1.5f)
      return 1; // EXCELLENT
    if (hdop <= 2.0f)
      return 2; // GOOD
    if (hdop <= 3.5f)
      return 3; // MODERATE
    return 4;   // POOR
  }
};

static inline bool evaluateGnssFixHysteresis(bool prevFixOk, bool rawFixOk,
                                             uint8_t fixType, uint8_t numSv,
                                             float hdop, float hAccM) {
  if (!rawFixOk || fixType < 3U || numSv < 4U)
    return false;
  if (!isfinite(hdop) || hdop <= 0.0f || !isfinite(hAccM) || hAccM < 0.0f)
    return false;
  if (prevFixOk) {
    return (hdop <= 5.0f) && (hAccM <= 20.0f);
  }
  return (hdop <= 3.8f) && (hAccM <= 12.0f);
}

struct GnssAdequacyState {
  float progress;
  bool adequate;
  uint8_t litLeds;
};

static inline GnssAdequacyState
evalGnssAdequacyProgress(bool ubloxOnline, bool gpsFixOk, uint8_t satsTracked,
                         uint8_t satsUsed, float hdop, float hAccM,
                         bool prevAdequate, uint8_t maxLeds = 9U) {
  auto clampf = [](float v, float lo, float hi) -> float {
    if (v < lo)
      return lo;
    if (v > hi)
      return hi;
    return v;
  };
  if (!ubloxOnline || maxLeds == 0U)
    return {0.0f, false, 0U};

  const bool hdopValid = std::isfinite(hdop) && hdop > 0.0f;
  const bool hAccValid = std::isfinite(hAccM) && hAccM > 0.0f;
  const bool adequate = prevAdequate
                            ? (gpsFixOk && satsUsed >= 5U && hdopValid &&
                               hdop <= 2.6f && hAccValid && hAccM <= 5.0f)
                            : (gpsFixOk && satsUsed >= 6U && hdopValid &&
                               hdop <= 2.2f && hAccValid && hAccM <= 4.0f);
  if (adequate)
    return {1.0f, true, maxLeds};

  float progress = 0.0f;
  if (!gpsFixOk || satsUsed < 4U) {
    const float trkFrac = clampf((float)satsTracked / 10.0f, 0.0f, 1.0f);
    const float usedFrac = clampf((float)satsUsed / 4.0f, 0.0f, 1.0f);
    progress = clampf(0.08f + 0.20f * trkFrac + 0.17f * usedFrac, 0.08f, 0.45f);
  } else {
    const float satScore = clampf(((float)satsUsed - 3.0f) / 5.0f, 0.0f, 1.0f);
    const float safeHdop = hdopValid ? hdop : 9.9f;
    const float safeHAcc = hAccValid ? hAccM : 20.0f;
    const float hdopScore = clampf((4.5f - safeHdop) / 2.5f, 0.0f, 1.0f);
    const float accScore = clampf((10.0f - safeHAcc) / 6.5f, 0.0f, 1.0f);
    progress = clampf(0.45f + 0.50f * (0.40f * satScore + 0.35f * hdopScore +
                                       0.25f * accScore),
                      0.45f, 0.95f);
  }

  const uint8_t litLeds = (uint8_t)clampf(
      floorf(progress * (float)maxLeds + 0.5f), 1.0f, (float)maxLeds);
  return {progress, false, litLeds};
}

// ============================================================================
// DRAGY-STYLE VALIDATION, 1-FOOT ROLLOUT, IMU LAUNCH & INSTA360 DIRECT-LINK
// ============================================================================
static inline bool evalDragSlopeValidity(float startAltM, float endAltM,
                                         float distM, bool liveGnss,
                                         bool falseStart, float vAccM,
                                         float &outSlopePct,
                                         float &outElevDeltaM) {
  outElevDeltaM = endAltM - startAltM;
  outSlopePct =
      (distM >= 10.0f && isfinite(outElevDeltaM))
          ? std::max(-15.0f, std::min(15.0f, (outElevDeltaM / distM) * 100.0f))
          : 0.0f;
  return !falseStart && liveGnss && distM >= 10.0f && isfinite(outSlopePct) &&
         outSlopePct >= -1.0f && isfinite(vAccM) && vAccM > 0.0f &&
         vAccM <= 5.0f;
}

static inline float applyOneFootRollout(float rawTimeSec, float rolloutSec,
                                        bool rolloutEnabled) {
  if (!rolloutEnabled || !isfinite(rawTimeSec) || !isfinite(rolloutSec) ||
      rolloutSec <= 0.0f || rawTimeSec <= rolloutSec) {
    return rawTimeSec;
  }
  return rawTimeSec - rolloutSec;
}

static inline float estimateImuLaunchLeadSec(int64_t imuLaunchUs,
                                             int64_t gnssLaunchUs) {
  if (imuLaunchUs <= 0 || gnssLaunchUs <= imuLaunchUs)
    return 0.0f;
  float leadSec = (float)(gnssLaunchUs - imuLaunchUs) * 1e-6f;
  if (!isfinite(leadSec) || leadSec <= 0.0f)
    return 0.0f;
  return std::min(0.080f, leadSec);
}

// Howard Hinnant civil-from-days algorithm (days since 1970-01-01 UTC)
static inline int64_t daysFromCivil(int y, unsigned m, unsigned d) {
  y -= (m <= 2U);
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = (unsigned)(y - era * 400);
  const unsigned doy =
      (153U * (m + (m > 2U ? (unsigned)-3 : 9U)) + 2U) / 5U + d - 1U;
  const unsigned doe = yoe * 365U + yoe / 4U - yoe / 100U + doy;
  return (int64_t)era * 146097LL + (int64_t)doe - 719468LL;
}

static inline int64_t utcToEpochMs(uint16_t year, uint8_t month, uint8_t day,
                                   uint8_t hour, uint8_t minute, uint8_t second,
                                   int32_t nano) {
  if (year < 2020 || month < 1 || month > 12 || day < 1 || day > 31)
    return 0;
  const int64_t days = daysFromCivil((int)year, (unsigned)month, (unsigned)day);
  const int64_t secOfDay =
      (int64_t)hour * 3600LL + (int64_t)minute * 60LL + (int64_t)second;
  const int64_t subMs = (int64_t)std::max<int32_t>(
                            -500000000L, std::min<int32_t>(999999999L, nano)) /
                        1000000LL;
  return (days * 86400LL + secOfDay) * 1000LL + subMs;
}

// Week-rollover-safe UBX-NAV-PVT (iTOW [ms] + nano [ns]) delta helpers.
// In UBX-NAV-PVT, iTOW is rounded integer ms while nano (-1e9..+1e9) is the
// full UTC fraction of second. Subtracting (iTOW % 1000)*1e6 avoids
// double-counting milliseconds across 10 Hz / 18 Hz / 25 Hz epochs and 1 Hz wraps.
static constexpr int64_t kGpsWeekMs = 604800000LL;
static constexpr int64_t kGpsHalfWeekMs = 302400000LL;

static inline int64_t ubxSubMsResidualNs(uint32_t iTowMs, int32_t nano) {
  if (nano < -1000000000L || nano > 1000000000L)
    return 0;
  const int64_t itowSubSecNs = (int64_t)(iTowMs % 1000U) * 1000000LL;
  int64_t diffNs = (int64_t)nano - itowSubSecNs;
  if (diffNs > 500000000LL)
    diffNs -= 1000000000LL;
  else if (diffNs < -500000000LL)
    diffNs += 1000000000LL;
  if (diffNs >= -1000000LL && diffNs <= 1000000LL)
    return diffNs;
  if (nano >= -500000L && nano <= 500000L)
    return (int64_t)nano;
  return 0;
}

static inline int64_t ubxITowNanoDeltaNs(uint32_t prevITowMs, int32_t prevNano,
                                         uint32_t curITowMs, int32_t curNano) {
  int64_t dMs = (int64_t)curITowMs - (int64_t)prevITowMs;
  if (dMs < -kGpsHalfWeekMs)
    dMs += kGpsWeekMs;
  else if (dMs > kGpsHalfWeekMs)
    dMs -= kGpsWeekMs;
  const int64_t prevRemNs = ubxSubMsResidualNs(prevITowMs, prevNano);
  const int64_t curRemNs = ubxSubMsResidualNs(curITowMs, curNano);
  return dMs * 1000000LL + (curRemNs - prevRemNs);
}

static inline double ubxITowNanoDeltaSec(uint32_t prevITowMs, int32_t prevNano,
                                         uint32_t curITowMs, int32_t curNano) {
  return (double)ubxITowNanoDeltaNs(prevITowMs, prevNano, curITowMs, curNano) *
         1e-9;
}

static inline double interpEpochTimeDouble(double prevEpochSec,
                                           double curEpochSec, float frac) {
  if (!std::isfinite(prevEpochSec))
    return std::isfinite(curEpochSec) ? curEpochSec : 0.0;
  if (!std::isfinite(curEpochSec))
    return prevEpochSec;
  const float f = std::isfinite(frac)
                      ? ((frac < 0.0f) ? 0.0f : ((frac > 1.0f) ? 1.0f : frac))
                      : 0.0f;
  return prevEpochSec + (double)f * (curEpochSec - prevEpochSec);
}

struct UbxMonotonicClock {
  bool initialized = false;
  uint32_t lastITowMs = 0;
  int32_t lastNano = 0;
  int64_t monoNs = 0;

  void reset() {
    initialized = false;
    lastITowMs = 0;
    lastNano = 0;
    monoNs = 0;
  }

  double stepEpoch(uint32_t iTowMs, int32_t nano, double &outMonoSec) {
    if (!initialized) {
      initialized = true;
      lastITowMs = iTowMs;
      lastNano = nano;
      monoNs = 0;
      outMonoSec = 0.0;
      return 0.0;
    }
    const int64_t dNs = ubxITowNanoDeltaNs(lastITowMs, lastNano, iTowMs, nano);
    lastITowMs = iTowMs;
    lastNano = nano;
    if (dNs > 0 && dNs <= 3600000000000LL) {
      monoNs += dNs;
      outMonoSec = (double)monoNs * 1e-9;
      return (double)dNs * 1e-9;
    }
    outMonoSec = (double)monoNs * 1e-9;
    return 0.0;
  }

  double monoSec() const { return (double)monoNs * 1e-9; }
  int64_t monoUs() const { return monoNs / 1000LL; }
};

static inline bool pbWriteVarint(uint8_t *buf, size_t cap, size_t &pos,
                                 uint64_t val) {
  if (!buf)
    return false;
  do {
    if (pos >= cap)
      return false;
    uint8_t b = (uint8_t)(val & 0x7FULL);
    val >>= 7;
    if (val != 0ULL)
      b |= 0x80U;
    buf[pos++] = b;
  } while (val != 0ULL);
  return true;
}

static inline bool pbWriteFieldDouble(uint8_t *buf, size_t cap, size_t &pos,
                                      uint8_t fieldNum, double val) {
  if (!buf || pos + 9U > cap)
    return false;
  buf[pos++] = (uint8_t)((fieldNum << 3) | 1U); // wire type 1 (64-bit)
  uint64_t raw = 0;
  memcpy(&raw, &val, sizeof(raw));
  for (int i = 0; i < 8; i++) {
    buf[pos++] = (uint8_t)((raw >> (i * 8)) & 0xFFU);
  }
  return true;
}

static inline void writeLe16(uint8_t *p, uint16_t v) {
  p[0] = (uint8_t)(v & 0xFFU);
  p[1] = (uint8_t)((v >> 8) & 0xFFU);
}

static inline void writeLe32(uint8_t *p, uint32_t v) {
  p[0] = (uint8_t)(v & 0xFFU);
  p[1] = (uint8_t)((v >> 8) & 0xFFU);
  p[2] = (uint8_t)((v >> 16) & 0xFFU);
  p[3] = (uint8_t)((v >> 24) & 0xFFU);
}

static inline void writeLe64(uint8_t *p, uint64_t v) {
  for (int i = 0; i < 8; i++) {
    p[i] = (uint8_t)((v >> (i * 8)) & 0xFFU);
  }
}

static inline void buildInstaBe81Header(uint8_t *out, uint32_t totalLen,
                                        uint16_t cmdId, uint32_t seq) {
  writeLe32(out + 0, totalLen);
  out[4] = 0x04;
  out[5] = 0x00;
  out[6] = 0x00;
  writeLe16(out + 7, cmdId);
  out[9] = 0x02;
  out[10] = (uint8_t)(seq & 0xFFU);
  out[11] = (uint8_t)((seq >> 8) & 0xFFU);
  out[12] = (uint8_t)((seq >> 16) & 0xFFU);
  out[13] = 0x80;
  out[14] = 0x00;
  out[15] = 0x00;
}

// Builds a 71-byte 0xBE81 Direct-Link UPLOAD_GPS (0x0035 / 53) frame:
// 16B header + 2B protobuf bytes tag (0x0A, 0x35) + 53B LE GPS sample struct.
static inline size_t buildInstaGpsPacket(uint8_t *out, size_t cap, uint32_t seq,
                                         int64_t utcEpochMs, bool fixValid,
                                         double latDeg, double lonDeg,
                                         double speedMs, double trackDeg,
                                         double altM) {
  static constexpr size_t kSampleBytes = 53U;
  static constexpr size_t kTotalBytes = 16U + 2U + kSampleBytes;
  if (!out || cap < kTotalBytes)
    return 0U;

  buildInstaBe81Header(out, (uint32_t)kTotalBytes, 0x0035U, seq);
  out[16] = 0x0A; // Protobuf field 1 (bytes), wire type 2
  out[17] = (uint8_t)kSampleBytes;

  uint8_t *s = out + 18;
  const int64_t safeMs = (utcEpochMs > 0) ? utcEpochMs : 0LL;
  const int64_t sec = safeMs / 1000LL;
  const uint16_t remMs = (uint16_t)(safeMs % 1000LL);
  const double absLat = isfinite(latDeg) ? fabs(latDeg) : 0.0;
  const double absLon = isfinite(lonDeg) ? fabs(lonDeg) : 0.0;
  const double spd = (isfinite(speedMs) && speedMs >= 0.0) ? speedMs : 0.0;
  double brg = isfinite(trackDeg) ? fmod(trackDeg, 360.0) : 0.0;
  if (brg < 0.0)
    brg += 360.0;
  const double alt = isfinite(altM) ? altM : 0.0;

  uint64_t rawLat = 0, rawLon = 0, rawSpd = 0, rawBrg = 0, rawAlt = 0;
  memcpy(&rawLat, &absLat, sizeof(rawLat));
  memcpy(&rawLon, &absLon, sizeof(rawLon));
  memcpy(&rawSpd, &spd, sizeof(rawSpd));
  memcpy(&rawBrg, &brg, sizeof(rawBrg));
  memcpy(&rawAlt, &alt, sizeof(rawAlt));

  writeLe64(s + 0, (uint64_t)sec);
  writeLe16(s + 8, remMs);
  s[10] = (uint8_t)(fixValid ? 'A' : 'V');
  writeLe64(s + 11, rawLat);
  s[19] = (uint8_t)((!isfinite(latDeg) || latDeg >= 0.0) ? 'N' : 'S');
  writeLe64(s + 20, rawLon);
  s[28] = (uint8_t)((!isfinite(lonDeg) || lonDeg >= 0.0) ? 'E' : 'W');
  writeLe64(s + 29, rawSpd);
  writeLe64(s + 37, rawBrg);
  writeLe64(s + 45, rawAlt);
  return kTotalBytes;
}

// Builds a 0xBE81 Direct-Link SET_KEY_TIME_POINT (0x0056) highlight packet.
static inline size_t buildInstaHighlightPacket(uint8_t *out, size_t cap,
                                               uint32_t seq,
                                               int64_t timestampMs) {
  static const char kDetail[] = "com.insta360.keyTime.highlight";
  static constexpr size_t kDetailLen = sizeof(kDetail) - 1U;
  if (!out || cap < 32U)
    return 0U;

  size_t pos = 16U;
  // Field 1: timestamp (varint, wire type 0)
  if (pos >= cap)
    return 0U;
  out[pos++] = (1U << 3) | 0U;
  if (!pbWriteVarint(out, cap, pos,
                     (uint64_t)std::max<int64_t>(0LL, timestampMs))) {
    return 0U;
  }
  // Field 2: type = 0 (INSTANT)
  if (pos + 2U > cap)
    return 0U;
  out[pos++] = (2U << 3) | 0U;
  out[pos++] = 0x00U;
  // Field 3: type_detail (string, wire type 2)
  if (pos + 2U + kDetailLen > cap)
    return 0U;
  out[pos++] = (3U << 3) | 2U;
  out[pos++] = (uint8_t)kDetailLen;
  memcpy(out + pos, kDetail, kDetailLen);
  pos += kDetailLen;

  buildInstaBe81Header(out, (uint32_t)pos, 0x0056U, seq);
  return pos;
}

// ============================================================================
// LIGHTWEIGHT SENSOR FUSION PACK
// 1. 200Hz 2-state Kalman GNSS+IMU Velocity Filter ([vMps, biasMps2])
// 2. Auto Mounting-Yaw Estimator (+/-45 deg alignment from straight accel)
// 3. Short-Outage Dead-Reckoner (<= 4.5s Rally/Track bridge, NEVER Drag)
// ============================================================================
static inline float clampf(float v, float lo, float hi) {
  if (!std::isfinite(v))
    return lo;
  return (v < lo) ? lo : ((v > hi) ? hi : v);
}

struct VelocityFusionFilter {
  float vMps = 0.0f;
  float biasMps2 = 0.0f;
  float p00 = 1.0f;
  float p01 = 0.0f;
  float p11 = 0.25f;
  bool initialized = false;
  uint8_t consecutiveRejects = 0;
  float stationarySec = 0.0f;

  void reset(float initVelMps = 0.0f) {
    vMps = fmaxf(0.0f, initVelMps);
    biasMps2 = 0.0f;
    p00 = 1.0f;
    p01 = 0.0f;
    p11 = 0.25f;
    initialized = (initVelMps > 0.0f);
    consecutiveRejects = 0;
    stationarySec = 0.0f;
  }

  void updateStationaryZupt(float gnssSpdKph, float imuDynG, float yawRateDps,
                            float dtSec, float longG = 0.0f) {
    const bool wasLatched = (stationarySec >= 0.40f);
    if (!std::isfinite(longG) || fabsf(longG) >= 0.08f) {
      stationarySec = 0.0f;
      if (wasLatched) {
        p00 = fmaxf(p00, 1.0f);
        consecutiveRejects = 0;
      }
      return;
    }
    const float dt = clampf(dtSec, 0.0005f, 0.05f);
    if (gnssSpdKph < 1.0f && imuDynG < 0.08f && fabsf(yawRateDps) < 4.0f) {
      stationarySec = fminf(10.0f, stationarySec + dt);
      if (stationarySec >= 0.40f) {
        vMps = 0.0f;
        p00 = fminf(p00, 0.05f);
      }
    } else {
      stationarySec = 0.0f;
      if (wasLatched) {
        p00 = fmaxf(p00, 1.0f);
        consecutiveRejects = 0;
      }
    }
  }

  // Forward vehicle acceleration is negative longG (S.longG < 0 on accel, > 0
  // on brake).
  void predict(float longG, float dtSec, bool allowZeroClamp = true) {
    if (!std::isfinite(longG) || !std::isfinite(dtSec))
      return;
    if (!std::isfinite(vMps) || !std::isfinite(biasMps2) ||
        !std::isfinite(p00) || !std::isfinite(p01) || !std::isfinite(p11)) {
      reset(0.0f);
    }
    const float dt = clampf(dtSec, 0.0005f, 0.05f);
    const float aFwd = -longG * 9.80665f - biasMps2;
    vMps = fmaxf(0.0f, vMps + aFwd * dt);
    if (allowZeroClamp && vMps < 0.30f && fabsf(longG) < 0.035f) {
      vMps *= expf(-dt * 6.0f);
      if (vMps < 0.05f)
        vMps = 0.0f;
    }
    static constexpr float kQAccel = 0.45f * 0.45f;
    static constexpr float kQBias = 0.06f * 0.06f;
    const float np00 =
        p00 - 2.0f * dt * p01 + dt * dt * p11 + kQAccel * dt * dt;
    const float np01 = p01 - dt * p11;
    const float np11 = p11 + kQBias * dt;
    p00 = clampf(np00, 1e-4f, 25.0f);
    p01 = clampf(np01, -4.0f, 4.0f);
    p11 = clampf(np11, 1e-5f, 4.0f);
  }

  bool updateGnss(float gnssVelMps, float sAccMps) {
    if (!std::isfinite(gnssVelMps) || !std::isfinite(sAccMps))
      return false;
    if (!std::isfinite(vMps) || !std::isfinite(biasMps2) ||
        !std::isfinite(p00) || !std::isfinite(p01) || !std::isfinite(p11)) {
      reset(0.0f);
    }
    gnssVelMps = fmaxf(0.0f, gnssVelMps);
    if (!initialized) {
      vMps = gnssVelMps;
      biasMps2 = 0.0f;
      p00 = 0.5f;
      p01 = 0.0f;
      p11 = 0.25f;
      initialized = true;
      consecutiveRejects = 0;
      return true;
    }
    const float sigma = clampf(sAccMps, 0.12f, 5.0f);
    const float r = sigma * sigma;
    const float y = gnssVelMps - vMps;
    const float s = p00 + r;
    if (!std::isfinite(s) || s <= 1e-6f) {
      reset(gnssVelMps);
      return true;
    }
    const float gate = fmaxf(4.5f, 5.0f * sqrtf(s));
    if (fabsf(y) > gate && consecutiveRejects < 3U) {
      consecutiveRejects++;
      return false;
    }
    consecutiveRejects = 0;
    const float k0 = p00 / s;
    const float k1 = p01 / s;
    vMps = fmaxf(0.0f, vMps + k0 * y);
    biasMps2 = clampf(biasMps2 + k1 * y, -1.2f, 1.2f);
    if (gnssVelMps <= 0.10f && vMps < 0.45f) {
      vMps = 0.0f;
    } else if (gnssVelMps <= 0.15f && vMps < 1.2f && sAccMps >= 1.0f) {
      vMps *= 0.5f;
      if (vMps < 0.15f)
        vMps = 0.0f;
    }
    const float oldP01 = p01;
    p00 = clampf((1.0f - k0) * p00, 1e-4f, 25.0f);
    p01 = clampf((1.0f - k0) * oldP01, -4.0f, 4.0f);
    p11 = clampf(p11 - k1 * oldP01, 1e-5f, 4.0f);
    return true;
  }

  float speedKph() const { return vMps * 3.6f; }
};

struct ImuMountYawEstimator {
  static constexpr float MAX_YAW_RAD = 0.78539816f; // +/-45 deg
  float yawRad = 0.0f;
  float cosY = 1.0f;
  float sinY = 0.0f;
  float sumLong = 0.0f;
  float sumLat = 0.0f;
  float accumSec = 0.0f;
  bool locked = false;

  void setYawRad(float rad) {
    yawRad = clampf(rad, -MAX_YAW_RAD, MAX_YAW_RAD);
    cosY = cosf(yawRad);
    sinY = sinf(yawRad);
  }

  void reset() {
    yawRad = 0.0f;
    cosY = 1.0f;
    sinY = 0.0f;
    sumLong = 0.0f;
    sumLat = 0.0f;
    accumSec = 0.0f;
    locked = false;
  }

  void applyYaw(float inLongG, float inLatG, float &outLongG,
                float &outLatG) const {
    outLongG = inLongG * cosY + inLatG * sinY;
    outLatG = -inLongG * sinY + inLatG * cosY;
  }

  bool observeStraightAccel(float rawLongG, float rawLatG, float gnssAccelG,
                            float speedKph, float yawRateDps, float dtSec) {
    if (!std::isfinite(rawLongG) || !std::isfinite(rawLatG) ||
        !std::isfinite(gnssAccelG) || !std::isfinite(speedKph) ||
        !std::isfinite(yawRateDps) || !std::isfinite(dtSec)) {
      return false;
    }
    if (speedKph < 25.0f || fabsf(yawRateDps) > 4.0f ||
        fabsf(gnssAccelG) < 0.18f || dtSec <= 0.005f || dtSec > 0.5f) {
      return false;
    }
    const float imuMag = hypotf(rawLongG, rawLatG);
    if (!std::isfinite(imuMag) || imuMag < 0.15f || imuMag > 2.5f)
      return false;
    // Forward acceleration (gnssAccelG > 0) produces negative longG
    const float sgn = (gnssAccelG > 0.0f) ? -1.0f : 1.0f;
    const float vL = sgn * rawLongG;
    const float vLat = sgn * rawLatG;
    if (vL <= 0.08f)
      return false;

    if (!std::isfinite(sumLong) || !std::isfinite(sumLat) ||
        !std::isfinite(accumSec)) {
      reset();
    }
    const float w = dtSec * fabsf(gnssAccelG);
    const float decay = expf(-dtSec / 45.0f);
    sumLong = sumLong * decay + vL * w;
    sumLat = sumLat * decay + vLat * w;
    accumSec = fminf(15.0f, accumSec + dtSec);
    setYawRad(atan2f(sumLat, sumLong));
    if (accumSec >= 1.5f) {
      locked = true;
      return true;
    }
    return false;
  }

  float yawDeg() const { return yawRad * 57.2957795f; }
};

struct ShortDeadReckoner {
  static constexpr float MAX_OUTAGE_SEC = 4.5f;
  static constexpr double kDegToRad = 0.01745329251994329577;
  bool active = false;
  bool anchorValid = false;
  float outageSec = 0.0f;
  double drLat = 0.0;
  double drLon = 0.0;
  float drHeadingDeg = 0.0f;

  void reset() {
    active = false;
    anchorValid = false;
    outageSec = 0.0f;
  }

  void syncFromGnss(double lat, double lon, float headingDeg) {
    if (isNullIslandCoord(lat, lon))
      return;
    drLat = lat;
    drLon = lon;
    drHeadingDeg = headingDeg;
    anchorValid = true;
    active = false;
    outageSec = 0.0f;
  }

  bool stepOutage(float speedMps, float yawRateDps, float dtSec, double &ioLat,
                  double &ioLon, float &ioHeadingDeg) {
    if (!anchorValid || !std::isfinite(speedMps) ||
        !std::isfinite(yawRateDps) || !std::isfinite(dtSec) ||
        !std::isfinite(drHeadingDeg) || !std::isfinite(drLat) ||
        !std::isfinite(drLon) || dtSec <= 0.0f || dtSec > 0.25f) {
      active = false;
      return false;
    }
    outageSec += dtSec;
    if (outageSec > MAX_OUTAGE_SEC) {
      active = false;
      return false;
    }
    active = true;
    const float dH = yawRateDps * dtSec;
    const float midHeadingDeg = fmodf(drHeadingDeg + 0.5f * dH, 360.0f);
    drHeadingDeg = fmodf(drHeadingDeg + dH, 360.0f);
    if (!std::isfinite(drHeadingDeg)) {
      active = false;
      return false;
    }
    if (drHeadingDeg < 0.0f)
      drHeadingDeg += 360.0f;
    const double ds = (double)fmaxf(0.0f, speedMps) * (double)dtSec;
    const double hRad = (double)midHeadingDeg * kDegToRad;
    double cosLat = cos(drLat * kDegToRad);
    if (fabs(cosLat) < 0.05)
      cosLat = 0.05;
    drLat += (ds * cos(hRad)) / 111320.0;
    drLon += (ds * sin(hRad)) / (111320.0 * cosLat);
    ioLat = drLat;
    ioLon = drLon;
    ioHeadingDeg = drHeadingDeg;
    return true;
  }
};

// ============================================================================
// CONTINUOUS 200 Hz GNSS + IMU 2D POSE & HEADING FUSION (LATENCY-COMPENSATED)
// Eliminates 100-220ms GNSS cornering tangent overshoot & staircase lag by
// propagating fused 2D position & heading on a curved arc at 200 Hz via gyro
// yaw rate + fused speed, and applying latency-aligned GNSS corrections.
// ============================================================================
struct TrackPoseFusion2D {
  static constexpr uint8_t HIST_CAP = 64; // 320 ms @ 200 Hz
  static constexpr float MAX_COAST_SEC = 5.0f;
  static constexpr double kDegToRad = 0.01745329251994329577;
  static constexpr double kLatM = 111132.0;

  struct HistEntry {
    float tSec = 0.0f;
    float posE = 0.0f;
    float posN = 0.0f;
    float headingDeg = 0.0f;
    float turnDps = 0.0f;
    float latG = 0.0f;
  };

  bool initialized = false;
  double originLat = 0.0;
  double originLon = 0.0;
  double cosOriginLat = 1.0;
  float posE = 0.0f;
  float posN = 0.0f;
  float headingDeg = 0.0f;
  double fusedLat = 0.0;
  double fusedLon = 0.0;

  // Standard right-handed IMU (+Z up): +wz is CCW (left turn, heading
  // decreases), so compass turn rate = yawSign * (yawRateDps - gyroBiasDps)
  // with yawSign=-1. Automatically verified/locked across multi-epoch turns
  // and centripetal latG.
  float yawSign = -1.0f;
  float yawSignScore = 0.0f;
  bool yawSignLocked = false;
  float gyroBiasDps = 0.0f;
  float posVarM2 = 2.25f;
  float headVarDeg2 = 25.0f;
  float coastingSec = 0.0f;
  float hdopSpikeCooldownSec = 0.0f;
  float lastCompassTurnDps = 0.0f;
  float lastKinematicLatG = 0.0f;

  // Multi-epoch yaw-sign calibration window (survives 10-25 Hz epoch
  // boundaries)
  float calStartHeadDeg = 0.0f;
  bool hasCalStartHead = false;
  float calAccumRawYawDeg = 0.0f;
  float calWinSec = 0.0f;

  float prevGnssHeadDeg = 0.0f;
  bool hasPrevGnssHead = false;
  float accumRawYawDeg = 0.0f;
  float clockSec = 0.0f;
  float lastInnovationM = 0.0f;
  uint8_t consecutiveRejects = 0;

  HistEntry hist[HIST_CAP] = {};
  uint8_t histHead = 0;
  uint8_t histCount = 0;

  static inline float wrap360(float deg) {
    if (!std::isfinite(deg))
      return 0.0f;
    float r = fmodf(deg, 360.0f);
    if (r < 0.0f)
      r += 360.0f;
    return r;
  }

  static inline float wrap180(float deg) {
    if (!std::isfinite(deg))
      return 0.0f;
    float r = fmodf(deg + 180.0f, 360.0f);
    if (r < 0.0f)
      r += 360.0f;
    return r - 180.0f;
  }

  void reset() {
    initialized = false;
    originLat = originLon = 0.0;
    cosOriginLat = 1.0;
    posE = posN = 0.0f;
    headingDeg = 0.0f;
    fusedLat = fusedLon = 0.0;
    gyroBiasDps = 0.0f;
    posVarM2 = 2.25f;
    headVarDeg2 = 25.0f;
    coastingSec = 0.0f;
    hdopSpikeCooldownSec = 0.0f;
    lastCompassTurnDps = 0.0f;
    lastKinematicLatG = 0.0f;
    calStartHeadDeg = 0.0f;
    hasCalStartHead = false;
    calAccumRawYawDeg = 0.0f;
    calWinSec = 0.0f;
    prevGnssHeadDeg = 0.0f;
    hasPrevGnssHead = false;
    accumRawYawDeg = 0.0f;
    clockSec = 0.0f;
    lastInnovationM = 0.0f;
    consecutiveRejects = 0;
    histHead = 0;
    histCount = 0;
  }

  void resetYawSignCal(float defaultSign = -1.0f) {
    yawSign = (defaultSign >= 0.0f) ? 1.0f : -1.0f;
    yawSignScore = 0.0f;
    yawSignLocked = false;
    gyroBiasDps = 0.0f;
    calStartHeadDeg = 0.0f;
    hasCalStartHead = false;
    calAccumRawYawDeg = 0.0f;
    calWinSec = 0.0f;
    hasPrevGnssHead = false;
    accumRawYawDeg = 0.0f;
  }

  void setLockedYawSign(float lockedSign) {
    yawSign = (lockedSign >= 0.0f) ? 1.0f : -1.0f;
    yawSignScore = (yawSign > 0.0f) ? 6.0f : -6.0f;
    yawSignLocked = true;
  }

  float compassTurnRateDps(float rawYawRateDps) const {
    if (!std::isfinite(rawYawRateDps))
      return 0.0f;
    return yawSign * (rawYawRateDps - gyroBiasDps);
  }

  float posStdM() const { return sqrtf(fmaxf(0.04f, posVarM2)); }

  bool isCoastValid() const {
    return initialized && coastingSec <= MAX_COAST_SEC;
  }

  bool isTrackLimitSettled() const {
    return initialized && coastingSec <= 0.25f && hdopSpikeCooldownSec <= 0.0f;
  }

  void noteDegradedGnss(float hdop, float hAccM) {
    if ((std::isfinite(hdop) && hdop > 2.4f) ||
        (std::isfinite(hAccM) && hAccM > 3.5f)) {
      hdopSpikeCooldownSec = fmaxf(hdopSpikeCooldownSec, 1.5f);
    }
  }

  void updateLatLonFromLocal() {
    const double lonScale = 111320.0 * cosOriginLat;
    fusedLat = originLat + ((double)posN / kLatM);
    fusedLon = originLon + ((double)posE / lonScale);
  }

  void pushHist() {
    HistEntry &e = hist[histHead];
    e.tSec = clockSec;
    e.posE = posE;
    e.posN = posN;
    e.headingDeg = headingDeg;
    e.turnDps = lastCompassTurnDps;
    e.latG = lastKinematicLatG;
    histHead = (uint8_t)((histHead + 1U) % HIST_CAP);
    if (histCount < HIST_CAP)
      histCount++;
  }

  void reanchorOriginIfFar() {
    if (fabsf(posE) <= 8000.0f && fabsf(posN) <= 8000.0f)
      return;
    const float shiftE = posE;
    const float shiftN = posN;
    updateLatLonFromLocal();
    originLat = fusedLat;
    originLon = fusedLon;
    cosOriginLat = std::max(0.05, cos(originLat * kDegToRad));
    posE = 0.0f;
    posN = 0.0f;
    for (uint8_t i = 0; i < histCount; i++) {
      hist[i].posE -= shiftE;
      hist[i].posN -= shiftN;
    }
  }

  // Called at 200 Hz (every sensor tick) to propagate 2D position, heading,
  // and covariance smoothly along the curved corner arc between GNSS epochs
  // and continuously across HDOP spikes / short GNSS dropouts.
  void predict(float speedMps, float rawYawRateDps, float dtSec,
               bool imuOnline = true, float kinematicLatG = 0.0f) {
    if (!initialized || !std::isfinite(speedMps) || !std::isfinite(dtSec) ||
        dtSec <= 0.0f)
      return;
    if (!std::isfinite(posE) || !std::isfinite(posN) ||
        !std::isfinite(headingDeg) || !std::isfinite(gyroBiasDps) ||
        !std::isfinite(posVarM2) || !std::isfinite(headVarDeg2)) {
      posVarM2 = 2.25f;
      headVarDeg2 = 25.0f;
      gyroBiasDps = 0.0f;
    }
    const float dt = clampf(dtSec, 0.0005f, 0.05f);
    clockSec += dt;
    coastingSec = fminf(60.0f, coastingSec + dt);
    if (hdopSpikeCooldownSec > 0.0f) {
      hdopSpikeCooldownSec = fmaxf(0.0f, hdopSpikeCooldownSec - dt);
    }
    lastKinematicLatG = std::isfinite(kinematicLatG) ? kinematicLatG : 0.0f;

    float turnDps = 0.0f;
    if (imuOnline && std::isfinite(rawYawRateDps)) {
      // Stationary zero-rate gyro bias trim
      if (speedMps < 0.25f && fabsf(rawYawRateDps) < 2.2f &&
          fabsf(lastKinematicLatG) < 0.06f) {
        const float aZro = 1.0f - expf(-dt / 1.8f);
        gyroBiasDps = clampf(gyroBiasDps + (rawYawRateDps - gyroBiasDps) * aZro,
                             -3.0f, 3.0f);
      }

      // 200 Hz centripetal latG vs yaw-rate polarity cross-check:
      // Right turn (CW, compass heading increasing) produces kinematicLatG > 0.
      if (speedMps >= 7.0f && fabsf(lastKinematicLatG) >= 0.22f &&
          fabsf(rawYawRateDps) >= 10.0f) {
        const float expLatG =
            (speedMps * fabsf(rawYawRateDps) * (float)kDegToRad) / 9.80665f;
        if (fabsf(lastKinematicLatG) >= 0.45f * expLatG &&
            fabsf(lastKinematicLatG) <= 2.20f * expLatG) {
          const float obsSign =
              (lastKinematicLatG * rawYawRateDps > 0.0f) ? 1.0f : -1.0f;
          yawSignScore =
              clampf(yawSignScore + obsSign * dt * 3.5f, -10.0f, 10.0f);
          if (yawSignScore >= 1.8f) {
            yawSign = 1.0f;
            if (yawSignScore >= 2.5f)
              yawSignLocked = true;
          } else if (yawSignScore <= -1.8f) {
            yawSign = -1.0f;
            if (yawSignScore <= -2.5f)
              yawSignLocked = true;
          }
        }
      }

      turnDps = yawSign * (rawYawRateDps - gyroBiasDps);
      accumRawYawDeg =
          clampf(accumRawYawDeg + rawYawRateDps * dt, -180.0f, 180.0f);
      calAccumRawYawDeg =
          clampf(calAccumRawYawDeg + rawYawRateDps * dt, -360.0f, 360.0f);
      calWinSec += dt;
    } else {
      hasCalStartHead = false;
      calAccumRawYawDeg = 0.0f;
      calWinSec = 0.0f;
    }
    lastCompassTurnDps = turnDps;

    const float spd = (speedMps > 0.25f) ? speedMps : 0.0f;
    if (spd > 0.0f) {
      const float dH = turnDps * dt;
      const float midH = wrap360(headingDeg + 0.5f * dH);
      const float midRad = (float)((double)midH * kDegToRad);
      const float ds = spd * dt;
      posE += ds * sinf(midRad);
      posN += ds * cosf(midRad);
      headingDeg = wrap360(headingDeg + dH);

      const float qHeadDps = imuOnline ? 1.8f : 35.0f;
      headVarDeg2 =
          clampf(headVarDeg2 + (qHeadDps * qHeadDps) * dt, 0.5f, 32400.0f);
      const float headStdRad = sqrtf(headVarDeg2) * (float)kDegToRad;
      const float qSpdMps =
          imuOnline ? (0.35f + 0.03f * spd) : (1.5f + 0.12f * spd);
      const float stepCrossErr = ds * fminf(1.0f, headStdRad);
      posVarM2 = clampf(posVarM2 + (qSpdMps * qSpdMps) * dt +
                            stepCrossErr * stepCrossErr,
                        0.16f, 400.0f);
    } else {
      if (fabsf(turnDps) > 2.5f) {
        headingDeg = wrap360(headingDeg + turnDps * dt);
      }
      posVarM2 = clampf(posVarM2 + 0.02f * dt, 0.16f, 400.0f);
    }
    pushHist();
    updateLatLonFromLocal();
  }

  void lookupPoseAtLag(float lagSec, float &outE, float &outN,
                       float &outHeadDeg, float *outTurnDps = nullptr,
                       float *outLatG = nullptr) const {
    outE = posE;
    outN = posN;
    outHeadDeg = headingDeg;
    if (outTurnDps)
      *outTurnDps = lastCompassTurnDps;
    if (outLatG)
      *outLatG = lastKinematicLatG;
    if (histCount == 0 || lagSec <= 0.001f)
      return;
    const float targetT = clockSec - lagSec;
    // Walk backward from newest to oldest in ring buffer
    const uint8_t newestIdx = (uint8_t)((histHead + HIST_CAP - 1U) % HIST_CAP);
    uint8_t newerIdx = newestIdx;
    for (uint8_t step = 1; step < histCount; step++) {
      const uint8_t olderIdx =
          (uint8_t)((newestIdx + HIST_CAP - step) % HIST_CAP);
      if (hist[olderIdx].tSec <= targetT) {
        const float span = hist[newerIdx].tSec - hist[olderIdx].tSec;
        const float frac =
            (span > 1e-4f)
                ? clampf((targetT - hist[olderIdx].tSec) / span, 0.0f, 1.0f)
                : 1.0f;
        outE = hist[olderIdx].posE +
               frac * (hist[newerIdx].posE - hist[olderIdx].posE);
        outN = hist[olderIdx].posN +
               frac * (hist[newerIdx].posN - hist[olderIdx].posN);
        const float dH =
            wrap180(hist[newerIdx].headingDeg - hist[olderIdx].headingDeg);
        outHeadDeg = wrap360(hist[olderIdx].headingDeg + frac * dH);
        if (outTurnDps)
          *outTurnDps =
              hist[olderIdx].turnDps +
              frac * (hist[newerIdx].turnDps - hist[olderIdx].turnDps);
        if (outLatG)
          *outLatG = hist[olderIdx].latG +
                     frac * (hist[newerIdx].latG - hist[olderIdx].latG);
        return;
      }
      newerIdx = olderIdx;
    }
    // Older than buffer: use oldest entry
    const uint8_t oldestIdx =
        (uint8_t)((newestIdx + HIST_CAP - (histCount - 1U)) % HIST_CAP);
    outE = hist[oldestIdx].posE;
    outN = hist[oldestIdx].posN;
    outHeadDeg = hist[oldestIdx].headingDeg;
    if (outTurnDps)
      *outTurnDps = hist[oldestIdx].turnDps;
    if (outLatG)
      *outLatG = hist[oldestIdx].latG;
  }

  // Called on every valid 10-25 Hz GNSS PVT epoch with latency compensation,
  // anisotropic along/cross-track Kalman gain (suppresses outward corner
  // tangent lag while locking tightly onto GPS on straights), and sustained
  // HDOP-spike coasting rejection.
  bool updateGnss(double measLat, double measLon, float measHeadDeg,
                  float measSpeedMps, float hAccM, float gnssLagSec = 0.090f,
                  float hdop = 1.0f) {
    if (isNullIslandCoord(measLat, measLon) || !std::isfinite(measSpeedMps))
      return false;
    const float safeHAcc =
        (std::isfinite(hAccM) && hAccM > 0.05f) ? hAccM : 2.0f;
    const float safeHdop = (std::isfinite(hdop) && hdop > 0.1f) ? hdop : 1.5f;
    const float cleanHead =
        std::isfinite(measHeadDeg) ? wrap360(measHeadDeg) : headingDeg;

    noteDegradedGnss(safeHdop, safeHAcc);

    if (!initialized) {
      originLat = measLat;
      originLon = measLon;
      cosOriginLat = std::max(0.05, cos(originLat * kDegToRad));
      posE = 0.0f;
      posN = 0.0f;
      headingDeg = cleanHead;
      posVarM2 = clampf(safeHAcc * safeHAcc, 0.36f, 25.0f);
      headVarDeg2 = (measSpeedMps >= 3.5f) ? 16.0f : 180.0f;
      coastingSec = 0.0f;
      clockSec = 0.0f;
      histHead = 0;
      histCount = 0;
      pushHist();
      updateLatLonFromLocal();
      initialized = true;
      if (measSpeedMps >= 3.5f) {
        prevGnssHeadDeg = cleanHead;
        hasPrevGnssHead = true;
        calStartHeadDeg = cleanHead;
        hasCalStartHead = true;
      }
      calAccumRawYawDeg = 0.0f;
      calWinSec = 0.0f;
      accumRawYawDeg = 0.0f;
      lastInnovationM = 0.0f;
      consecutiveRejects = 0;
      return true;
    }

    reanchorOriginIfFar();
    const double lonScale = 111320.0 * cosOriginLat;
    const float measE = (float)((measLon - originLon) * lonScale);
    const float measN = (float)((measLat - originLat) * kLatM);

    // Multi-epoch gyro yaw-sign verification (accumulates cleanly across
    // 10-25 Hz epochs so moderate 12-30 dps corners lock reliably).
    if (measSpeedMps >= 4.5f && safeHAcc <= 4.8f && safeHdop <= 2.5f) {
      if (!hasCalStartHead || calWinSec > 1.8f) {
        calStartHeadDeg = cleanHead;
        hasCalStartHead = true;
        calAccumRawYawDeg = 0.0f;
        calWinSec = 0.0f;
      } else {
        const float dWinH = wrap180(cleanHead - calStartHeadDeg);
        if (fabsf(dWinH) >= 4.5f && fabsf(dWinH) <= 135.0f &&
            fabsf(calAccumRawYawDeg) >= 4.5f) {
          const float obsSign =
              (dWinH * calAccumRawYawDeg > 0.0f) ? 1.0f : -1.0f;
          const float prevSign = yawSign;
          const float w = clampf(fabsf(dWinH) / 6.0f, 0.5f, 2.5f);
          yawSignScore = clampf(yawSignScore + obsSign * w, -10.0f, 10.0f);
          if (yawSignScore >= 1.8f) {
            yawSign = 1.0f;
            if (yawSignScore >= 2.5f)
              yawSignLocked = true;
          } else if (yawSignScore <= -1.8f) {
            yawSign = -1.0f;
            if (yawSignScore <= -2.5f)
              yawSignLocked = true;
          }
          if (yawSign != prevSign) {
            // Immediately realign heading if initial yawSign guess was flipped
            const float fixH = wrap180(cleanHead - headingDeg);
            headingDeg = wrap360(headingDeg + fixH);
            lastCompassTurnDps = -lastCompassTurnDps;
            for (uint8_t i = 0; i < histCount; i++) {
              hist[i].headingDeg = wrap360(hist[i].headingDeg + fixH);
              hist[i].turnDps = -hist[i].turnDps;
            }
          }
          calStartHeadDeg = cleanHead;
          calAccumRawYawDeg = 0.0f;
          calWinSec = 0.0f;
        } else if (fabsf(calAccumRawYawDeg) > 45.0f && fabsf(dWinH) < 2.0f) {
          calStartHeadDeg = cleanHead;
          calAccumRawYawDeg = 0.0f;
          calWinSec = 0.0f;
        }
      }
      prevGnssHeadDeg = cleanHead;
      hasPrevGnssHead = true;
    } else if (safeHdop > 2.8f || measSpeedMps < 3.0f) {
      hasCalStartHead = false;
      calAccumRawYawDeg = 0.0f;
      calWinSec = 0.0f;
    }
    accumRawYawDeg = 0.0f;

    const float effLag =
        (measSpeedMps >= 2.5f) ? clampf(gnssLagSec, 0.0f, 0.25f) : 0.0f;
    float predE = posE, predN = posN, predH = headingDeg;
    float predTurnDps = lastCompassTurnDps;
    float predLatG = lastKinematicLatG;
    lookupPoseAtLag(effLag, predE, predN, predH, &predTurnDps, &predLatG);

    const float errE = measE - predE;
    const float errN = measN - predN;
    const float errDist = hypotf(errE, errN);
    lastInnovationM = errDist;

    // Decompose residual into forward tangent t and rightward normal n at predH
    const float predRad = (float)((double)predH * kDegToRad);
    const float tE = sinf(predRad);
    const float tN = cosf(predRad);
    const float nE = cosf(predRad);
    const float nN = -sinf(predRad);
    const float eAlong = errE * tE + errN * tN;
    const float eCross = errE * nE + errN * nN;

    const float absTurn = fabsf(predTurnDps);
    const bool isTurning = (absTurn >= 7.0f) || (fabsf(predLatG) >= 0.22f);
    // Outward tangent drift: right turn (+turnDps) drifts left (-eCross),
    // left turn (-turnDps) drifts right (+eCross) => turnDps * eCross < 0.
    const bool isOutwardDrift =
        (absTurn >= 8.0f) && ((predTurnDps * eCross) < 0.0f);
    const float errH = wrap180(cleanHead - predH);
    const bool gnssHeadLagging =
        (absTurn >= 8.0f) && ((predTurnDps * errH) < -3.5f);

    const bool degradedGnss = (safeHdop > 2.4f || safeHAcc > 3.5f);
    const uint8_t maxRejects = degradedGnss ? 45U : 3U;

    // Coast purely on 200 Hz IMU + fused speed across severe HDOP spikes
    // (HDOP >= 3.8 or hAcc >= 6.0m) for up to MAX_COAST_SEC so early corner
    // tangent drift never leaks in before errDist grows large.
    if (measSpeedMps >= 1.5f && (safeHdop >= 3.8f || safeHAcc >= 6.0f) &&
        consecutiveRejects < maxRejects && coastingSec < MAX_COAST_SEC) {
      consecutiveRejects++;
      return false;
    }

    if (!std::isfinite(errDist) || errDist > 25.0f) {
      // Reject transient wild multipath teleports (e.g. multi-second HDOP 3-7
      // bursts) for up to MAX_COAST_SEC while IMU+speed coasts cleanly; hard
      // re-anchor if geometry is clean and shift persists.
      if (std::isfinite(errDist) && degradedGnss &&
          consecutiveRejects < maxRejects && coastingSec < MAX_COAST_SEC) {
        consecutiveRejects++;
        return false;
      }
      consecutiveRejects = 0;
      coastingSec = 0.0f;
      posE += errE;
      posN += errN;
      for (uint8_t i = 0; i < histCount; i++) {
        hist[i].posE += errE;
        hist[i].posN += errN;
      }
      posVarM2 = clampf(safeHAcc * safeHAcc, 0.45f, 25.0f);
      if (measSpeedMps >= 3.0f && safeHdop <= 3.0f) {
        headingDeg = wrap360(headingDeg + errH);
        for (uint8_t i = 0; i < histCount; i++) {
          hist[i].headingDeg = wrap360(hist[i].headingDeg + errH);
        }
        headVarDeg2 = 25.0f;
      }
      updateLatLonFromLocal();
      return true;
    }

    // Multipath & corner-tangent overshoot spike gate:
    // - Under clean GNSS (HDOP <= 2.4), rejects 1-3 epoch glitches (>4.2m) and
    //   accepts sustained real step shifts on epoch 4.
    // - Under degraded HDOP (> 2.4, e.g. HDOP 4-7 bursts under cabin roof /
    //   trees), tightened gate rejects multipath excursions up to 4.5s (45
    //   epochs) while 200 Hz IMU+speed carries the car accurately.
    const float spikeGateM = degradedGnss ? fmaxf(2.4f, 1.35f * safeHAcc)
                                          : fmaxf(4.2f, 2.2f * safeHAcc);
    if (measSpeedMps >= 2.0f && errDist > spikeGateM &&
        (degradedGnss || safeHdop > 2.3f || safeHAcc > 2.5f ||
         errDist > 6.5f) &&
        consecutiveRejects < maxRejects && coastingSec < MAX_COAST_SEC) {
      consecutiveRejects++;
      return false;
    }
    // Reject sudden outward corner-tangent jumps during sharp turns when GNSS
    // heading lags behind the 200 Hz gyro arc.
    if (measSpeedMps >= 4.0f && isOutwardDrift &&
        (gnssHeadLagging || safeHdop > 1.85f) &&
        fabsf(eCross) > fmaxf(2.6f, 1.45f * safeHAcc) &&
        consecutiveRejects < (degradedGnss ? 45U : 5U) &&
        coastingSec < MAX_COAST_SEC) {
      consecutiveRejects++;
      return false;
    }
    consecutiveRejects = 0;
    coastingSec = 0.0f;

    // Anisotropic Measurement Noise (Straight = tight GPS lock; Corner = trust
    // 200 Hz IMU arc & suppress outward tangent overshoot):
    const float hdopExcess = fmaxf(0.0f, safeHdop - 1.10f);
    const float baseSigmaM =
        fmaxf(0.65f, 0.82f * safeHAcc) *
        (1.0f + 0.65f * hdopExcess * hdopExcess + 0.30f * hdopExcess);

    float sigAlong = baseSigmaM;
    float sigCross = baseSigmaM * 0.85f;
    if (isTurning) {
      sigAlong = baseSigmaM * (1.0f + 0.022f * fmaxf(0.0f, absTurn - 7.0f));
      if (isOutwardDrift &&
          (gnssHeadLagging || safeHdop > 1.55f || absTurn >= 18.0f)) {
        const float lagMult = gnssHeadLagging ? 2.1f : 1.0f;
        sigCross = baseSigmaM * (1.75f + 0.065f * absTurn) * lagMult;
      } else {
        sigCross = baseSigmaM * (1.0f + 0.014f * fmaxf(0.0f, absTurn - 10.0f));
      }
    }

    const float effP = fmaxf(posVarM2, isTurning ? 0.36f : 0.60f);
    const float kAlong =
        clampf(effP / (effP + sigAlong * sigAlong), 0.015f, 0.65f);
    const float kCross =
        clampf(effP / (effP + sigCross * sigCross), 0.012f, 0.68f);

    const float corrAlong = kAlong * eAlong;
    const float corrCross = kCross * eCross;
    const float dE = corrAlong * tE + corrCross * nE;
    const float dN = corrAlong * tN + corrCross * nN;
    posE += dE;
    posN += dN;
    for (uint8_t i = 0; i < histCount; i++) {
      hist[i].posE += dE;
      hist[i].posN += dN;
    }
    posVarM2 = clampf((1.0f - 0.5f * (kAlong + kCross)) * effP, 0.18f, 400.0f);

    if (measSpeedMps >= 3.5f && safeHAcc <= 4.5f && safeHdop <= 2.8f) {
      float kHead = 0.0f;
      if (!isTurning) {
        kHead = clampf(0.38f / (1.0f + 0.45f * fmaxf(0.0f, safeHdop - 1.0f)),
                       0.12f, 0.42f);
        if (fabsf(errH) > 40.0f && safeHdop <= 2.2f) {
          kHead = 0.65f;
        } else if (yawSignLocked && safeHdop <= 1.8f && safeHAcc <= 2.5f &&
                   fabsf(errH) < 15.0f && absTurn < 4.5f) {
          // Continuously trim vertical gyro bias during clean straight runs
          // (overdamped ~3s convergence) so corner entry heading is drift-free.
          gyroBiasDps =
              clampf(gyroBiasDps - yawSign * errH * 0.16f, -3.0f, 3.0f);
        }
      } else if (gnssHeadLagging) {
        // Prevent lagging u-blox headMot from bending fused heading back toward
        // the entry straight during a corner!
        kHead = 0.015f;
      } else {
        kHead = clampf(0.075f / (1.0f + 0.50f * fmaxf(0.0f, safeHdop - 1.1f)),
                       0.02f, 0.08f);
      }
      const float dH = kHead * errH;
      headingDeg = wrap360(headingDeg + dH);
      for (uint8_t i = 0; i < histCount; i++) {
        hist[i].headingDeg = wrap360(hist[i].headingDeg + dH);
      }
      headVarDeg2 = clampf((1.0f - kHead) * headVarDeg2, 0.5f, 32400.0f);
    }

    updateLatLonFromLocal();
    return true;
  }
};

// ============================================================================
// COCKPIT UX & GNSS ASSIST HELPERS
// ============================================================================
static inline float stabilizeDisplaySpeed(float rawSpeed, float prevShown,
                                          float hyst = 0.30f) {
  if (rawSpeed < 0.5f)
    return rawSpeed;
  if (fabsf(rawSpeed - prevShown) >= hyst)
    return rawSpeed;
  return prevShown;
}

static inline uint16_t gearAdaptiveShiftStartRpm(uint16_t baseStartRpm,
                                                 uint16_t redlineRpm,
                                                 uint8_t gear) {
  if (redlineRpm == 0)
    return baseStartRpm;
  int32_t lead = 0;
  if (gear == 1)
    lead = (int32_t)lroundf((float)redlineRpm * 0.06f);
  else if (gear == 2)
    lead = (int32_t)lroundf((float)redlineRpm * 0.03f);
  else
    return baseStartRpm;
  const int32_t floorRpm = (int32_t)lroundf((float)redlineRpm * 0.55f);
  int32_t out = (int32_t)baseStartRpm - lead;
  if (out < floorRpm)
    out = floorRpm;
  if (out > (int32_t)baseStartRpm)
    out = (int32_t)baseStartRpm;
  return (uint16_t)out;
}

struct OptimalLapSummary {
  float optimalLapSec = 0.0f;
  float potentialGainSec = 0.0f;
  int8_t topOppSecIdx = -1;
  float topOppSecGain = 0.0f;
};

static inline OptimalLapSummary computeOptimalLapSummary(const float bestSec[3],
                                                         const float curSec[3],
                                                         float bestLapSec) {
  OptimalLapSummary out;
  if (!bestSec || bestSec[0] <= 0.0f || bestSec[1] <= 0.0f ||
      bestSec[2] <= 0.0f) {
    return out;
  }
  out.optimalLapSec = bestSec[0] + bestSec[1] + bestSec[2];
  if (bestLapSec > out.optimalLapSec) {
    out.potentialGainSec = bestLapSec - out.optimalLapSec;
  }
  if (curSec) {
    float maxGap = 0.0499f;
    for (int8_t i = 0; i < 3; i++) {
      if (curSec[i] > bestSec[i]) {
        float gap = curSec[i] - bestSec[i];
        if (gap > maxGap) {
          maxGap = gap;
          out.topOppSecIdx = i;
          out.topOppSecGain = gap;
        }
      }
    }
  }
  return out;
}

// Encodes u-blox UBX-MGA-INI-POS_LLH (class 0x13, id 0x40, 20-byte payload)
static inline size_t buildUbxMgaIniPosLlh(double latDeg, double lonDeg,
                                          float altM, uint32_t posAccCm,
                                          uint8_t out[20]) {
  if (!out)
    return 0;
  auto putI32 = [](uint8_t *p, int32_t v) {
    uint32_t u = (uint32_t)v;
    p[0] = (uint8_t)(u & 0xFFU);
    p[1] = (uint8_t)((u >> 8) & 0xFFU);
    p[2] = (uint8_t)((u >> 16) & 0xFFU);
    p[3] = (uint8_t)((u >> 24) & 0xFFU);
  };
  out[0] = 0x01; // UBX-MGA-INI-POS_LLH type
  out[1] = 0x00;
  out[2] = 0x00;
  out[3] = 0x00;
  const int32_t lat1e7 = (int32_t)llround(latDeg * 1e7);
  const int32_t lon1e7 = (int32_t)llround(lonDeg * 1e7);
  const int32_t altCm = (int32_t)lroundf(altM * 100.0f);
  putI32(out + 4, lat1e7);
  putI32(out + 8, lon1e7);
  putI32(out + 12, altCm);
  putI32(out + 16, (int32_t)posAccCm);
  return 20;
}

// Encodes u-blox UBX-MGA-INI-TIME_UTC (class 0x13, id 0x40, 24-byte payload)
static inline size_t buildUbxMgaIniTimeUtc(uint16_t year, uint8_t month,
                                           uint8_t day, uint8_t hour,
                                           uint8_t minute, uint8_t second,
                                           uint16_t tAccSec, uint8_t out[24]) {
  if (!out || year < 2020U || month < 1U || month > 12U || day < 1U ||
      day > 31U || hour > 23U || minute > 59U || second > 59U)
    return 0;
  memset(out, 0, 24);
  out[0] = 0x10; // UBX-MGA-INI-TIME_UTC type
  out[1] = 0x00; // version
  out[2] = 0x00; // ref: none
  out[3] = 0x80; // leapSecs = -128 (unknown)
  out[4] = (uint8_t)(year & 0xFFU);
  out[5] = (uint8_t)((year >> 8) & 0xFFU);
  out[6] = month;
  out[7] = day;
  out[8] = hour;
  out[9] = minute;
  out[10] = second;
  out[16] = (uint8_t)(tAccSec & 0xFFU);
  out[17] = (uint8_t)((tAccSec >> 8) & 0xFFU);
  return 24;
}

// ============================================================================
// RALLY / STAGE CO-DRIVER, GPS-ANCHORED NOTE SYNC, GHOST & REVERSE HELPERS
// ============================================================================
static constexpr float STAGE_GHOST_STEP_M = 25.0f;
static constexpr uint16_t MAX_STAGE_GHOST_BINS = 800; // 20 km @ 25 m resolution

static inline float codriverLeadMetersSec(float speedMps, float leadSec) {
  const float v = (speedMps > 8.0f) ? speedMps : 8.0f;
  const float s = clampf(leadSec, 1.5f, 4.5f);
  float m = v * s;
  if (m < 55.0f)
    m = 55.0f;
  if (m > 280.0f)
    m = 280.0f;
  return m;
}

static inline float codriverLeadMeters(float speedMps, uint8_t timingMode) {
  float leadSec = 2.8f; // NORMAL
  if (timingMode == 0)
    leadSec = 3.5f; // EARLY
  else if (timingMode >= 2)
    leadSec = 2.1f; // LATE
  return codriverLeadMetersSec(speedMps, leadSec);
}

static inline bool syncStageDistToGpsNote(float curDistM, double curLat,
                                          double curLon, const float *noteDistM,
                                          const double *noteLat,
                                          const double *noteLon, uint16_t count,
                                          uint16_t startIdx, float &outDistM) {
  outDistM = std::isfinite(curDistM) ? curDistM : 0.0f;
  if (!noteDistM || !noteLat || !noteLon || count == 0 ||
      !std::isfinite(curDistM) || !std::isfinite(curLat) ||
      !std::isfinite(curLon) || isNullIslandCoord(curLat, curLon)) {
    return false;
  }
  const double cosLat = cos(curLat * 0.01745329251994329577);
  const uint16_t endIdx =
      (uint16_t)((startIdx + 4U < count) ? (startIdx + 4U) : count);
  float bestGpsDist = 9999.0f;
  float bestNoteDist = curDistM;
  bool found = false;

  for (uint16_t i = startIdx; i < endIdx; i++) {
    if (!std::isfinite(noteDistM[i]) || !std::isfinite(noteLat[i]) ||
        !std::isfinite(noteLon[i]) || isNullIslandCoord(noteLat[i], noteLon[i]))
      continue;
    const float dGate = noteDistM[i] - curDistM;
    if (dGate < -120.0f || dGate > 180.0f)
      continue;
    const double dLatM = (curLat - noteLat[i]) * 111320.0;
    const double dLonM = (curLon - noteLon[i]) * 111320.0 * cosLat;
    const float gpsM = (float)sqrt(dLatM * dLatM + dLonM * dLonM);
    if (std::isfinite(gpsM) && gpsM <= 32.0f && gpsM < bestGpsDist) {
      bestGpsDist = gpsM;
      bestNoteDist = noteDistM[i];
      found = true;
    }
  }
  if (!found)
    return false;
  const float err = bestNoteDist - curDistM;
  if (!std::isfinite(err) || fabsf(err) <= 4.0f)
    return false;

  float corr = err;
  if (bestGpsDist <= 14.0f) {
    if (corr < -35.0f)
      corr = -35.0f;
    if (corr > 35.0f)
      corr = 35.0f;
    outDistM = curDistM + corr * 0.65f;
  } else {
    if (corr < -25.0f)
      corr = -25.0f;
    if (corr > 25.0f)
      corr = 25.0f;
    outDistM = curDistM + corr * 0.35f;
  }
  if (!std::isfinite(outDistM) || outDistM < 0.0f)
    outDistM = 0.0f;
  return true;
}

static inline bool evalStageGhostDelta(float distM, float elapsedSec,
                                       const float *refBins, uint16_t refCount,
                                       float stepM, float &outDeltaSec) {
  outDeltaSec = 0.0f;
  if (!refBins || refCount < 2 || !std::isfinite(distM) ||
      !std::isfinite(elapsedSec) || !std::isfinite(stepM) || distM < 0.0f ||
      stepM <= 0.5f)
    return false;
  const float fIdx = distM / stepM;
  if (!std::isfinite(fIdx) || fIdx < 0.0f || fIdx >= (float)(refCount - 1U))
    return false;
  const uint16_t i0 = (uint16_t)floorf(fIdx);
  if (i0 + 1U >= refCount)
    return false;
  const float t0 = refBins[i0];
  const float t1 = refBins[i0 + 1U];
  if (!std::isfinite(t0) || !std::isfinite(t1) || t1 <= 0.0f ||
      (i0 > 0 && t0 <= 0.0f))
    return false;
  const float frac = fIdx - (float)i0;
  const float refSec = t0 + (t1 - t0) * frac;
  const float d = elapsedSec - refSec;
  if (!std::isfinite(d))
    return false;
  outDeltaSec = d;
  return true;
}

static inline void flipRecceDir(const char *inDir, char *outDir, size_t outSz) {
  if (!outDir || outSz == 0)
    return;
  if (!inDir) {
    outDir[0] = '\0';
    return;
  }
  if (strcmp(inDir, "L") == 0)
    snprintf(outDir, outSz, "R");
  else if (strcmp(inDir, "R") == 0)
    snprintf(outDir, outSz, "L");
  else if (strcmp(inDir, "HP_L") == 0)
    snprintf(outDir, outSz, "HP_R");
  else if (strcmp(inDir, "HP_R") == 0)
    snprintf(outDir, outSz, "HP_L");
  else
    snprintf(outDir, outSz, "%s", inDir);
}

static inline void flipRecceMods(const char *inMods, char *outMods,
                                 size_t outSz) {
  if (!outMods || outSz == 0)
    return;
  outMods[0] = '\0';
  if (!inMods || !inMods[0])
    return;
  const char *p = inMods;
  while (*p) {
    const char *sep = strchr(p, '|');
    size_t len = sep ? (size_t)(sep - p) : strlen(p);
    if (len > 0) {
      char tok[32];
      size_t cp = (len < sizeof(tok) - 1) ? len : (sizeof(tok) - 1);
      memcpy(tok, p, cp);
      tok[cp] = '\0';
      const char *mapped = tok;
      if (strcmp(tok, "TIGHTENS") == 0)
        mapped = "OPENS";
      else if (strcmp(tok, "OPENS") == 0)
        mapped = "TIGHTENS";
      else if (strcmp(tok, "KEEP IN") == 0)
        mapped = "KEEP OUT";
      else if (strcmp(tok, "KEEP OUT") == 0)
        mapped = "KEEP IN";
      if (outMods[0])
        strncat(outMods, "|", outSz - strlen(outMods) - 1);
      strncat(outMods, mapped, outSz - strlen(outMods) - 1);
    }
    if (!sep)
      break;
    p = sep + 1;
  }
}

// Friends Mode auto-start / auto-stop state machine:
//  - Auto-starts (+1) when moving >= 22.0 km/h continuously for >= 2.5 s
//    (resets debounce below 14.0 km/h to ignore paddock walks/crawls).
//  - Auto-stops (-1) when stopped < 2.5 km/h continuously for >= 30 s
//    (triggers driver swap menu), resetting once speed >= 5.0 km/h.
inline float friendsAutoStopTimeoutSec(bool /*hasCompletedLap*/) {
  return 30.0f;
}

inline int8_t stepFriendsAutoRun(bool friendsLocked, bool isRunning,
                                 bool canAutoStage, float speedKph, float dtSec,
                                 float &moveSec, float &stopSec,
                                 bool hasCompletedLap = false) {
  if (!friendsLocked || !canAutoStage || dtSec <= 0.0f) {
    moveSec = 0.0f;
    stopSec = 0.0f;
    return 0;
  }
  if (!isRunning) {
    stopSec = 0.0f;
    if (speedKph >= 22.0f) {
      moveSec += dtSec;
      if (moveSec >= 2.5f) {
        moveSec = 0.0f;
        return +1;
      }
    } else if (speedKph < 14.0f) {
      moveSec = 0.0f;
    }
  } else {
    moveSec = 0.0f;
    const float timeoutSec = friendsAutoStopTimeoutSec(hasCompletedLap);
    if (speedKph < 2.5f) {
      stopSec += dtSec;
      if (stopSec >= timeoutSec) {
        stopSec = 0.0f;
        return -1;
      }
    } else if (speedKph >= 5.0f) {
      stopSec = 0.0f;
    }
  }
  return 0;
}

inline bool shouldDiscardFriendsRun(uint16_t stintValidLaps, float stintDistM,
                                    float elapsedSec) {
  return (stintValidLaps == 0 && stintDistM < 300.0f && elapsedSec < 90.0f);
}

inline uint8_t buildFriendsLeaderboard(const float *bestLapSecs, uint8_t count,
                                       uint8_t *outIndices, uint8_t maxOut) {
  if (!bestLapSecs || !outIndices || count == 0 || maxOut == 0)
    return 0;
  uint8_t validIdx[32];
  uint8_t nValid = 0;
  const uint8_t limit = (count < 32) ? count : 32;
  for (uint8_t i = 0; i < limit; i++) {
    const float t = bestLapSecs[i];
    if (std::isfinite(t) && t > 0.1f) {
      validIdx[nValid++] = i;
    }
  }
  for (uint8_t i = 1; i < nValid; i++) {
    const uint8_t key = validIdx[i];
    const float keyT = bestLapSecs[key];
    int j = (int)i - 1;
    while (j >= 0 && bestLapSecs[validIdx[j]] > keyT) {
      validIdx[j + 1] = validIdx[j];
      j--;
    }
    validIdx[j + 1] = key;
  }
  const uint8_t outN = (nValid < maxOut) ? nValid : maxOut;
  for (uint8_t i = 0; i < outN; i++) {
    outIndices[i] = validIdx[i];
  }
  return outN;
}

// ============================================================================
// PERSISTED PER-TRACK REFERENCE LAP TRACE CODEC (TRF1 COMPACT BINARY + CRC32)
// Bounded <= 6,424 bytes/track (24B header + <=320 * 20B points) for atomic
// off-real-time LittleFS persistence so Lap 1 has live delta immediately.
// ============================================================================
static constexpr uint16_t MAX_PERSISTED_REF_PTS = 320U;

#pragma pack(push, 1)
struct PersistedTrackRefHdr {
  char magic[4];      // "TRF1"
  uint8_t version;    // 1
  uint8_t reverseDir; // 0 = forward, 1 = reverse
  uint16_t count;     // 2..MAX_PERSISTED_REF_PTS
  float lapLenM;      // > 10m
  float lapTimeSec;   // > 2s
  uint32_t crc32;     // CRC32 over bytes [0..15] + payload records
  uint32_t reserved;  // 0
};

struct PersistedTrackRefRec {
  float distM;
  float timeSec;
  float speedKph;
  int32_t latE7;
  int32_t lonE7;
};
#pragma pack(pop)
static_assert(sizeof(PersistedTrackRefHdr) == 24U,
              "PersistedTrackRefHdr must be 24 bytes");
static_assert(sizeof(PersistedTrackRefRec) == 20U,
              "PersistedTrackRefRec must be 20 bytes");

static constexpr size_t MAX_PERSISTED_REF_BYTES =
    sizeof(PersistedTrackRefHdr) +
    (size_t)MAX_PERSISTED_REF_PTS * sizeof(PersistedTrackRefRec);

inline uint32_t crc32UpdateBytes(uint32_t crc, const uint8_t *data,
                                 size_t len) {
  for (size_t i = 0; i < len; ++i) {
    crc ^= (uint32_t)data[i];
    for (int b = 0; b < 8; ++b) {
      crc = (crc & 1U) ? ((crc >> 1) ^ 0xEDB88320UL) : (crc >> 1);
    }
  }
  return crc;
}

inline size_t downsampleRefTrace(const RefTracePt *src, size_t srcCount,
                                 RefTracePt *dst, size_t dstCap) {
  if (!src || !dst || srcCount < 2U || dstCap < 2U)
    return 0U;
  const size_t cap =
      (dstCap > MAX_PERSISTED_REF_PTS) ? (size_t)MAX_PERSISTED_REF_PTS : dstCap;
  if (srcCount <= cap) {
    size_t outN = 0U;
    for (size_t i = 0; i < srcCount; ++i) {
      if (!std::isfinite(src[i].distM) || !std::isfinite(src[i].timeSec))
        continue;
      if (outN > 0U && src[i].distM <= dst[outN - 1U].distM + 0.01f)
        continue;
      dst[outN++] = src[i];
    }
    if (outN >= 2U) {
      dst[outN - 1U] = src[srcCount - 1U];
      return outN;
    }
    return 0U;
  }

  const float dStart = src[0].distM;
  const float dEnd = src[srcCount - 1U].distM;
  if (!std::isfinite(dStart) || !std::isfinite(dEnd) || dEnd <= dStart + 1.0f) {
    return 0U;
  }

  dst[0] = src[0];
  size_t outN = 1U;
  size_t cursor = 0U;
  const float span = dEnd - dStart;
  for (size_t k = 1U; k + 1U < cap; ++k) {
    const float targetD = dStart + (span * (float)k) / (float)(cap - 1U);
    while (cursor + 1U < srcCount && src[cursor + 1U].distM < targetD) {
      cursor++;
    }
    size_t pick = cursor;
    if (cursor + 1U < srcCount) {
      const float d0 = fabsf(src[cursor].distM - targetD);
      const float d1 = fabsf(src[cursor + 1U].distM - targetD);
      if (d1 < d0)
        pick = cursor + 1U;
    }
    if (pick == 0U || pick >= srcCount - 1U)
      continue;
    if (!std::isfinite(src[pick].distM) || !std::isfinite(src[pick].timeSec))
      continue;
    if (src[pick].distM <= dst[outN - 1U].distM + 0.05f)
      continue;
    dst[outN++] = src[pick];
  }
  if (src[srcCount - 1U].distM > dst[outN - 1U].distM + 0.05f) {
    dst[outN++] = src[srcCount - 1U];
  } else {
    dst[outN - 1U] = src[srcCount - 1U];
  }
  return (outN >= 2U) ? outN : 0U;
}

inline size_t encodePersistedTrackRef(const RefTracePt *pts, size_t count,
                                      float lapLenM, float lapTimeSec,
                                      bool reverseDir, uint8_t *outBuf,
                                      size_t outCap) {
  if (!pts || !outBuf || count < 2U || !std::isfinite(lapLenM) ||
      !std::isfinite(lapTimeSec) || lapLenM < 10.0f || lapTimeSec < 2.0f) {
    return 0U;
  }
  const size_t maxRecs = (outCap > sizeof(PersistedTrackRefHdr))
                             ? ((outCap - sizeof(PersistedTrackRefHdr)) /
                                sizeof(PersistedTrackRefRec))
                             : 0U;
  const size_t cap = (maxRecs > MAX_PERSISTED_REF_PTS)
                         ? (size_t)MAX_PERSISTED_REF_PTS
                         : maxRecs;
  if (cap < 2U)
    return 0U;

  uint8_t *recBase = outBuf + sizeof(PersistedTrackRefHdr);
  auto writeRecAt = [&](size_t slot, const RefTracePt &pt) {
    PersistedTrackRefRec r = {};
    r.distM = pt.distM;
    r.timeSec = pt.timeSec;
    r.speedKph = std::isfinite(pt.speedKph) ? pt.speedKph : 0.0f;
    const bool okCoord = std::isfinite(pt.lat) && std::isfinite(pt.lon) &&
                         fabs(pt.lat) <= 90.0 && fabs(pt.lon) <= 180.0 &&
                         !isNullIslandCoord(pt.lat, pt.lon);
    r.latE7 = okCoord ? (int32_t)llround(pt.lat * 1e7) : 0;
    r.lonE7 = okCoord ? (int32_t)llround(pt.lon * 1e7) : 0;
    memcpy(recBase + slot * sizeof(PersistedTrackRefRec), &r, sizeof(r));
  };

  size_t n = 0U;
  float lastWrittenDist = -1.0f;
  if (count <= cap) {
    for (size_t i = 0; i < count; ++i) {
      if (!std::isfinite(pts[i].distM) || !std::isfinite(pts[i].timeSec) ||
          pts[i].distM < 0.0f || pts[i].timeSec < 0.0f)
        continue;
      if (n > 0U && pts[i].distM <= lastWrittenDist + 0.01f)
        continue;
      writeRecAt(n++, pts[i]);
      lastWrittenDist = pts[i].distM;
    }
    if (n >= 2U && std::isfinite(pts[count - 1U].distM) &&
        pts[count - 1U].distM > lastWrittenDist + 0.01f && n < cap) {
      writeRecAt(n++, pts[count - 1U]);
    }
  } else {
    const float dStart = pts[0].distM;
    const float dEnd = pts[count - 1U].distM;
    if (!std::isfinite(dStart) || !std::isfinite(dEnd) ||
        !std::isfinite(pts[0].timeSec) ||
        !std::isfinite(pts[count - 1U].timeSec) || dStart < 0.0f ||
        dEnd <= dStart + 1.0f) {
      return 0U;
    }
    writeRecAt(0U, pts[0]);
    n = 1U;
    lastWrittenDist = dStart;
    size_t cursor = 0U;
    const float span = dEnd - dStart;
    for (size_t k = 1U; k + 1U < cap; ++k) {
      const float targetD = dStart + (span * (float)k) / (float)(cap - 1U);
      while (cursor + 1U < count && pts[cursor + 1U].distM < targetD) {
        cursor++;
      }
      size_t pick = cursor;
      if (cursor + 1U < count) {
        const float d0 = fabsf(pts[cursor].distM - targetD);
        const float d1 = fabsf(pts[cursor + 1U].distM - targetD);
        if (d1 < d0)
          pick = cursor + 1U;
      }
      if (pick == 0U || pick >= count - 1U)
        continue;
      if (!std::isfinite(pts[pick].distM) ||
          !std::isfinite(pts[pick].timeSec) || pts[pick].timeSec < 0.0f)
        continue;
      if (pts[pick].distM <= lastWrittenDist + 0.05f)
        continue;
      writeRecAt(n++, pts[pick]);
      lastWrittenDist = pts[pick].distM;
    }
    if (dEnd > lastWrittenDist + 0.05f) {
      writeRecAt(n++, pts[count - 1U]);
    } else {
      writeRecAt(n - 1U, pts[count - 1U]);
    }
  }
  if (n < 2U)
    return 0U;

  PersistedTrackRefHdr hdr = {};
  hdr.magic[0] = 'T';
  hdr.magic[1] = 'R';
  hdr.magic[2] = 'F';
  hdr.magic[3] = '1';
  hdr.version = 1U;
  hdr.reverseDir = reverseDir ? 1U : 0U;
  hdr.count = (uint16_t)n;
  hdr.lapLenM = lapLenM;
  hdr.lapTimeSec = lapTimeSec;
  hdr.crc32 = 0U;
  hdr.reserved = 0U;

  uint32_t crc = 0xFFFFFFFFUL;
  crc = crc32UpdateBytes(crc, reinterpret_cast<const uint8_t *>(&hdr), 16U);
  crc = crc32UpdateBytes(crc, recBase, n * sizeof(PersistedTrackRefRec));
  hdr.crc32 = crc ^ 0xFFFFFFFFUL;
  memcpy(outBuf, &hdr, sizeof(hdr));
  return sizeof(PersistedTrackRefHdr) + n * sizeof(PersistedTrackRefRec);
}

inline bool decodePersistedTrackRef(const uint8_t *buf, size_t len,
                                    bool expectedReverseDir, RefTracePt *outPts,
                                    size_t maxPts, size_t &outCount,
                                    float &outLapLenM, float &outLapTimeSec) {
  outCount = 0U;
  outLapLenM = 0.0f;
  outLapTimeSec = 0.0f;
  if (!buf || !outPts ||
      len < sizeof(PersistedTrackRefHdr) + 2U * sizeof(PersistedTrackRefRec) ||
      maxPts < 2U) {
    return false;
  }
  PersistedTrackRefHdr hdr = {};
  memcpy(&hdr, buf, sizeof(hdr));
  if (hdr.magic[0] != 'T' || hdr.magic[1] != 'R' || hdr.magic[2] != 'F' ||
      hdr.magic[3] != '1' || hdr.version != 1U) {
    return false;
  }
  if ((hdr.reverseDir != 0U) != expectedReverseDir)
    return false;
  if (hdr.count < 2U || hdr.count > MAX_PERSISTED_REF_PTS ||
      (size_t)hdr.count > maxPts) {
    return false;
  }
  const size_t expectedLen = sizeof(PersistedTrackRefHdr) +
                             (size_t)hdr.count * sizeof(PersistedTrackRefRec);
  if (len != expectedLen)
    return false;
  if (!std::isfinite(hdr.lapLenM) || !std::isfinite(hdr.lapTimeSec) ||
      hdr.lapLenM < 10.0f || hdr.lapLenM > 100000.0f || hdr.lapTimeSec < 2.0f ||
      hdr.lapTimeSec > 7200.0f) {
    return false;
  }

  const uint8_t *recBase = buf + sizeof(PersistedTrackRefHdr);
  uint32_t crc = 0xFFFFFFFFUL;
  crc = crc32UpdateBytes(crc, buf, 16U);
  crc = crc32UpdateBytes(crc, recBase,
                         (size_t)hdr.count * sizeof(PersistedTrackRefRec));
  if ((crc ^ 0xFFFFFFFFUL) != hdr.crc32)
    return false;

  float prevDist = -1.0f;
  for (uint16_t i = 0; i < hdr.count; ++i) {
    PersistedTrackRefRec r = {};
    memcpy(&r, recBase + (size_t)i * sizeof(PersistedTrackRefRec), sizeof(r));
    if (!std::isfinite(r.distM) || !std::isfinite(r.timeSec) ||
        !std::isfinite(r.speedKph) || r.distM < 0.0f || r.timeSec < 0.0f ||
        (i > 0U && r.distM <= prevDist)) {
      outCount = 0U;
      return false;
    }
    prevDist = r.distM;
    outPts[i].distM = r.distM;
    outPts[i].timeSec = r.timeSec;
    outPts[i].speedKph = r.speedKph;
    outPts[i].lat =
        (r.latE7 != 0 || r.lonE7 != 0) ? ((double)r.latE7 * 1e-7) : 0.0;
    outPts[i].lon =
        (r.latE7 != 0 || r.lonE7 != 0) ? ((double)r.lonE7 * 1e-7) : 0.0;
  }
  outCount = (size_t)hdr.count;
  outLapLenM = hdr.lapLenM;
  outLapTimeSec = hdr.lapTimeSec;
  return true;
}

// ============================================================================
// THEORETICAL BEST LAP & VIDEO-SYNC LAP MARKER HELPERS
// ============================================================================
struct TheoreticalBestResult {
  bool valid = false;
  float theoreticalBestSec = 0.0f;
  float potentialGainSec = 0.0f;
};

inline TheoreticalBestResult
computeTheoreticalBestLap(const float *bestSectorSec, size_t sectorCount,
                          float bestValidLapSec) {
  TheoreticalBestResult r = {};
  if (!bestSectorSec || sectorCount == 0U || !std::isfinite(bestValidLapSec) ||
      bestValidLapSec <= 0.0f) {
    return r;
  }
  float sum = 0.0f;
  for (size_t i = 0; i < sectorCount; ++i) {
    const float s = bestSectorSec[i];
    if (!std::isfinite(s) || s <= 0.0f) {
      return r;
    }
    sum += s;
  }
  if (!std::isfinite(sum) || sum <= 0.0f) {
    return r;
  }
  r.valid = true;
  r.theoreticalBestSec = sum;
  const float diff = bestValidLapSec - sum;
  r.potentialGainSec = (diff > 0.0f) ? diff : 0.0f;
  return r;
}

inline void formatLapTimeCs(float sec, char *outBuf, size_t outCap) {
  if (!outBuf || outCap == 0U)
    return;
  if (!std::isfinite(sec) || sec <= 0.0f || sec > 35999.99f) {
    snprintf(outBuf, outCap, "--:--.--");
    return;
  }
  const uint32_t totalCs = (uint32_t)llround((double)sec * 100.0);
  const uint32_t mins = totalCs / 6000UL;
  const uint32_t secs = (totalCs / 100UL) % 60UL;
  const uint32_t cs = totalCs % 100UL;
  snprintf(outBuf, outCap, "%lu:%02lu.%02lu", (unsigned long)mins,
           (unsigned long)secs, (unsigned long)cs);
}

inline uint8_t lapSyncTagByte(uint32_t crossMs) {
  uint32_t h = crossMs ^ 0xA5C39175UL;
  h ^= (h >> 16);
  h *= 0x45D9F3BUL;
  h ^= (h >> 16);
  return (uint8_t)(h & 0xFFU);
}

inline void formatLapSyncCode(uint16_t lapNum, uint32_t crossMs, char *outBuf,
                              size_t outCap) {
  if (!outBuf || outCap == 0U)
    return;
  const unsigned lapClamp =
      (lapNum > 0U && lapNum <= 999U) ? (unsigned)lapNum : 1U;
  snprintf(outBuf, outCap, "L%02u #%02X", lapClamp,
           (unsigned)lapSyncTagByte(crossMs));
}

inline void formatStintLapSyncCode(uint16_t stintNum, uint16_t lapNum,
                                   uint32_t crossMs, char *outBuf,
                                   size_t outCap) {
  if (!outBuf || outCap == 0U)
    return;
  const unsigned stintClamp =
      (stintNum > 0U && stintNum <= 99U) ? (unsigned)stintNum : 1U;
  const unsigned lapClamp =
      (lapNum > 0U && lapNum <= 999U) ? (unsigned)lapNum : 1U;
  snprintf(outBuf, outCap, "S%02u L%02u #%02X", stintClamp, lapClamp,
           (unsigned)lapSyncTagByte(crossMs));
}

// ============================================================================
// CASUAL FRIENDS TRACK-BATTLE PURE HELPERS
// (Projected Position, Auto-Rival Selection, Overtake Detection, Driver Colors)
// ============================================================================
enum DeltaTargetMode : uint8_t {
  DELTA_TGT_OWN = 0,
  DELTA_TGT_AUTO_RIVAL = 1,
  DELTA_TGT_LEADER = 2
};

struct ProjectedRankResult {
  bool valid = false;
  uint8_t projPos = 0;       // 1-based projected position (1..count)
  uint8_t currentPos = 0;    // 1-based current rank (0 if unranked)
  uint8_t totalRanked = 0;   // total drivers ranked (including projected self)
  int8_t posDelta = 0;       // >0 means climbing (e.g. +2 for P4->P2)
  uint8_t aheadDriverIdx = 255; // Friend 1 spot ahead (or slowest if unranked)
  float aheadGapSec = 0.0f;  // Gap to aheadDriverIdx (>0 behind, <=0 ahead)
};

inline ProjectedRankResult computeProjectedRank(const float *bestLapSecs,
                                                uint8_t count,
                                                uint8_t activeIdx,
                                                float predLapSec) {
  ProjectedRankResult r = {};
  if (!bestLapSecs || count == 0 || activeIdx >= count)
    return r;

  uint8_t ranked[32] = {};
  const uint8_t nRanked = buildFriendsLeaderboard(bestLapSecs, count, ranked, 32);
  for (uint8_t i = 0; i < nRanked; ++i) {
    if (ranked[i] == activeIdx) {
      r.currentPos = (uint8_t)(i + 1U);
      break;
    }
  }

  // Determine the friend 1 spot ahead on the current leaderboard
  if (r.currentPos > 1U) {
    r.aheadDriverIdx = ranked[r.currentPos - 2U];
  } else if (r.currentPos == 0U && nRanked > 0U) {
    // Unranked driver chases the closest (slowest ranked) friend first
    r.aheadDriverIdx = ranked[nRanked - 1U];
  } else if (r.currentPos == 1U) {
    r.aheadDriverIdx = activeIdx;
  }

  // Count how many *other* ranked drivers are faster than predLapSec
  if (!std::isfinite(predLapSec) || predLapSec <= 0.1f) {
    r.totalRanked = nRanked;
    return r;
  }

  uint8_t fasterOthers = 0U;
  uint8_t otherRanked = 0U;
  for (uint8_t i = 0; i < nRanked; ++i) {
    const uint8_t d = ranked[i];
    if (d == activeIdx)
      continue;
    otherRanked++;
    if (bestLapSecs[d] < predLapSec - 0.005f) {
      fasterOthers++;
    }
  }

  r.valid = true;
  r.projPos = (uint8_t)(fasterOthers + 1U);
  r.totalRanked = (uint8_t)(otherRanked + 1U);
  if (r.currentPos > 0U) {
    r.posDelta = (int8_t)((int)r.currentPos - (int)r.projPos);
  } else if (otherRanked > 0U) {
    // First-time lap entering above the back of the grid counts as climbing
    r.posDelta = (int8_t)((int)(otherRanked + 1U) - (int)r.projPos);
  }
  if (r.aheadDriverIdx < count && std::isfinite(bestLapSecs[r.aheadDriverIdx]) &&
      bestLapSecs[r.aheadDriverIdx] > 0.1f) {
    r.aheadGapSec = predLapSec - bestLapSecs[r.aheadDriverIdx];
  }
  return r;
}

inline uint8_t selectAutoRivalDriver(uint8_t targetMode,
                                     const float *bestLapSecs, uint8_t count,
                                     uint8_t activeIdx,
                                     uint32_t traceAvailMask) {
  if (!bestLapSecs || count == 0 || activeIdx >= count)
    return activeIdx;
  if (targetMode == DELTA_TGT_OWN)
    return activeIdx;

  uint8_t ranked[32] = {};
  const uint8_t nRanked = buildFriendsLeaderboard(bestLapSecs, count, ranked, 32);
  if (nRanked == 0U)
    return activeIdx;

  auto hasTrace = [&](uint8_t idx) -> bool {
    if (traceAvailMask == 0U)
      return true;
    return (idx < 32U) && ((traceAvailMask & (1UL << idx)) != 0U);
  };

  if (targetMode == DELTA_TGT_LEADER) {
    const uint8_t p1 = ranked[0];
    return hasTrace(p1) ? p1 : activeIdx;
  }

  // DELTA_TGT_AUTO_RIVAL: find current position of activeIdx
  int curRankIdx = -1;
  for (uint8_t i = 0; i < nRanked; ++i) {
    if (ranked[i] == activeIdx) {
      curRankIdx = (int)i;
      break;
    }
  }

  // Already P1 -> chase own PB (or P1)
  if (curRankIdx == 0) {
    return activeIdx;
  }

  // Start from 1 spot ahead (or slowest ranked friend if unranked) and walk up
  // toward P1 until we find a friend with a cached spatial trace.
  const int startIdx = (curRankIdx > 0) ? (curRankIdx - 1) : ((int)nRanked - 1);
  for (int i = startIdx; i >= 0; --i) {
    const uint8_t cand = ranked[i];
    if (cand != activeIdx && hasTrace(cand)) {
      return cand;
    }
  }
  return activeIdx;
}

struct OvertakeResult {
  bool climbed = false;
  bool tookP1 = false;
  uint8_t oldPos = 0;
  uint8_t newPos = 0;
  uint8_t posGain = 0;
  uint8_t beatenDriverIdx = 255;
  float marginSec = 0.0f;
};

inline OvertakeResult detectOvertakeOnLap(const float *prevBestLaps,
                                          const float *newBestLaps,
                                          uint8_t count, uint8_t activeIdx) {
  OvertakeResult res = {};
  if (!prevBestLaps || !newBestLaps || count == 0 || activeIdx >= count)
    return res;

  uint8_t oldRank[32] = {};
  uint8_t newRank[32] = {};
  const uint8_t nOld = buildFriendsLeaderboard(prevBestLaps, count, oldRank, 32);
  const uint8_t nNew = buildFriendsLeaderboard(newBestLaps, count, newRank, 32);

  for (uint8_t i = 0; i < nOld; ++i) {
    if (oldRank[i] == activeIdx) {
      res.oldPos = (uint8_t)(i + 1U);
      break;
    }
  }
  for (uint8_t i = 0; i < nNew; ++i) {
    if (newRank[i] == activeIdx) {
      res.newPos = (uint8_t)(i + 1U);
      break;
    }
  }

  if (res.newPos == 0U || nNew < 2U)
    return res;

  // Climbed over at least one other friend (either improved existing rank or
  // debuted ahead of someone already on the board).
  const bool beatSomeone = (res.newPos < nNew);
  if (beatSomeone && (res.oldPos == 0U || res.newPos < res.oldPos)) {
    res.climbed = true;
    res.tookP1 = (res.newPos == 1U);
    res.posGain = (res.oldPos > 0U)
                      ? (uint8_t)(res.oldPos - res.newPos)
                      : (uint8_t)(nNew - res.newPos);
    res.beatenDriverIdx = newRank[res.newPos]; // Immediately behind newPos (1-based)
    const float myT = newBestLaps[activeIdx];
    const float oppT = newBestLaps[res.beatenDriverIdx];
    if (std::isfinite(myT) && std::isfinite(oppT) && oppT > myT) {
      res.marginSec = oppT - myT;
    }
  }
  return res;
}

inline uint16_t driverSignatureColor565(uint8_t driverIdx) {
  static constexpr uint16_t kPalette[8] = {
      0x072EU, // 0: Motorsport Emerald (#00E676)
      0x269DU, // 1: Electric Cyan      (#22D3EE)
      0xFD80U, // 2: Vivid Amber        (#FFB300)
      0xFA6DU, // 3: Coral Rose         (#FF4D6D)
      0xDA3DU, // 4: Neon Fuchsia       (#D946EF)
      0x3DFFU, // 5: Sky Blue           (#38BDF8)
      0xFC87U, // 6: Motorsport Orange  (#FB923C)
      0xA726U  // 7: Acid Lime          (#A3E635)
  };
  return kPalette[driverIdx & 7U];
}

inline uint16_t driverSignatureText565(uint8_t driverIdx) {
  // White text on Rose/Fuchsia, crisp pure black on bright high-luma pills
  const uint8_t slot = driverIdx & 7U;
  return (slot == 3U || slot == 4U) ? 0xFFFFU : 0x0000U;
}

// Live SY6970 VBUS detection safe even when ADC & AUTO_DPDM_EN are disabled:
// Checks REG0B (PG_STAT bit 2, BUS_STAT bits 7:5 in 1..6, CHRG_STAT bits 4:3)
// AND REG11[7] (BUS_GD real-time hardware VBUS attached comparator).
// Explicitly excludes OTG boost mode (BUS_STAT == 7).
inline bool sy6970VbusPresentFromRegs(bool r0bOk, uint8_t r0b, bool r11Ok,
                                      uint8_t r11) {
  if (r0bOk) {
    const uint8_t busStat = (uint8_t)((r0b >> 5) & 0x07U);
    if (busStat == 7U) {
      return false; // OTG boost output, not external USB input
    }
    const bool pg = (r0b & 0x04U) != 0U;
    const uint8_t chgStat = (uint8_t)((r0b >> 3) & 0x03U);
    if (pg || (busStat >= 1U && busStat <= 6U) || chgStat != 0U) {
      return true;
    }
  }
  return r11Ok && ((r11 & 0x80U) != 0U);
}

struct ChargePopupState {
  uint32_t startMs = 0;
  uint32_t untilMs = 0;
  bool ledOnly = false;
};

inline bool isChargePopupActive(const ChargePopupState &st, uint32_t nowMs) {
  return (st.untilMs != 0U) && ((int32_t)(st.untilMs - nowMs) > 0);
}

inline void onChargeVbusEdge(ChargePopupState &st, bool vbusReconnected,
                             bool vbusDropped, bool chargingAllowed,
                             uint32_t nowMs, uint32_t durMs,
                             bool screenTimedOut) {
  if (vbusReconnected && chargingAllowed) {
    st.startMs = nowMs;
    st.untilMs = nowMs + durMs;
    // When screen is off (timed out), play LED-only charging animation and
    // keep the AMOLED panel asleep.
    st.ledOnly = screenTimedOut;
  } else if (vbusDropped) {
    st.startMs = 0;
    st.untilMs = 0;
    st.ledOnly = false;
  }
}

// Returns true if the touch/button event should be swallowed (waking from
// screen-off timeout).
inline bool onChargeUserActivity(ChargePopupState &st, bool &screenTimedOut,
                                 float &screenIdleSec) {
  screenIdleSec = 0.0f;
  if (screenTimedOut) {
    screenTimedOut = false;
    st.ledOnly = false;
    st.startMs = 0;
    st.untilMs = 0;
    return true;
  }
  return false;
}

// Steps charging popup expiry; returns true if an on-screen (non-LED-only)
// charging banner is currently active and should keep the screen awake.
inline bool stepChargePopupExpiry(ChargePopupState &st, uint32_t nowMs,
                                  bool &screenTimedOut, float &screenIdleSec) {
  const bool active = isChargePopupActive(st, nowMs);
  if (st.untilMs != 0U && !active) {
    st.untilMs = 0;
    st.startMs = 0;
    st.ledOnly = false;
  }
  if (active && !st.ledOnly) {
    screenIdleSec = 0.0f;
    screenTimedOut = false;
    return true;
  }
  return false;
}

} // namespace hud_pure
