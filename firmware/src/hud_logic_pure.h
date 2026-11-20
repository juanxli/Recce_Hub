#pragma once

#include <algorithm>
#include <ctype.h>
#include <math.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

namespace hud_pure {

inline bool hexByte(const char* p, uint8_t& val) {
    if (!p || !p[0] || !p[1]) return false;
    auto h = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        return -1;
    };
    int hi = h(p[0]), lo = h(p[1]);
    if (hi < 0 || lo < 0) return false;
    val = (uint8_t)((hi << 4) | lo);
    return true;
}

inline bool isHexLine(const char* s, size_t len) {
    if (!s || len == 0) return false;
    for (size_t i = 0; i < len; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) return false;
    }
    return true;
}

inline size_t reassembleIsoTpPayload(const char* raw, uint8_t* outBytes, size_t maxBytes) {
    if (!raw || !outBytes || maxBytes == 0) return 0;
    char hexBuf[512];
    size_t hexLen = 0;
    bool hasMultiFrame = (strchr(raw, ':') != nullptr);

    size_t pos = 0;
    size_t rawLen = strlen(raw);
    while (pos < rawLen) {
        while (pos < rawLen && (raw[pos] == '\r' || raw[pos] == '\n')) pos++;
        size_t lineStart = pos;
        while (pos < rawLen && raw[pos] != '\r' && raw[pos] != '\n') pos++;

        char cleanLine[160];
        size_t cl = 0;
        for (size_t i = lineStart; i < pos && cl < sizeof(cleanLine) - 1; i++) {
            char c = raw[i];
            if (c == ' ' || c == '\t') continue;
            cleanLine[cl++] = (char)toupper((unsigned char)c);
        }
        cleanLine[cl] = '\0';
        if (cl < 2) continue;

        const char* colon = strchr(cleanLine, ':');
        const char* hexPart = colon ? (colon + 1) : cleanLine;
        size_t hLen = strlen(hexPart);
        if (!colon && hasMultiFrame && hLen <= 3 && isHexLine(hexPart, hLen)) {
            continue;
        }
        if (!isHexLine(hexPart, hLen)) continue;

        for (size_t i = 0; i < hLen && hexLen < sizeof(hexBuf) - 1; i++) {
            hexBuf[hexLen++] = hexPart[i];
        }
    }
    hexBuf[hexLen] = '\0';

    size_t count = 0;
    for (size_t i = 0; i + 1 < hexLen && count < maxBytes; i += 2) {
        uint8_t b = 0;
        if (!hexByte(&hexBuf[i], b)) break;
        outBytes[count++] = b;
    }
    return count;
}

inline bool isPidSupportedInMap(uint8_t pid, uint32_t m01, uint32_t m21, uint32_t m41) {
    if (pid >= 0x01 && pid <= 0x20) return (m01 & (uint32_t(1U) << (32U - pid))) != 0;
    if (pid >= 0x21 && pid <= 0x40) return (m21 & (uint32_t(1U) << (32U - (pid - 0x20U)))) != 0;
    if (pid >= 0x41 && pid <= 0x60) return (m41 & (uint32_t(1U) << (32U - (pid - 0x40U)))) != 0;
    return false;
}

inline void decodeDtcCodesFromBytes(const uint8_t* bytes, size_t len, uint8_t serviceResp,
                                    char outCodes[][8], size_t maxCodes, size_t& outCount,
                                    bool& sawResp, bool isIsoTpCan = false) {
    if (!bytes || !outCodes || maxCodes == 0 || len < 2) return;
    size_t startIdx = 0;
    size_t effLen = len;
    if (bytes[0] <= 0x07 && len >= (size_t)(1 + bytes[0]) && bytes[1] == serviceResp) {
        startIdx = 1;
        effLen = std::min(len, (size_t)(1 + bytes[0]));
    } else if (bytes[0] != serviceResp) {
        return;
    }
    sawResp = true;
    if (startIdx + 1 >= effLen) return;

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

    static const char SYS_CH[4] = { 'P', 'C', 'B', 'U' };
    for (size_t k = 0; k < numPairs && (dtcBytesOffset + k * 2 + 1) < effLen && outCount < maxCodes; k++) {
        uint8_t hi = bytes[dtcBytesOffset + k * 2];
        uint8_t lo = bytes[dtcBytesOffset + k * 2 + 1];
        if (hi == 0x00 && lo == 0x00) continue;

        char code[8];
        snprintf(code, sizeof(code), "%c%u%X%02X",
                 SYS_CH[(hi >> 6) & 0x03],
                 (unsigned)((hi >> 4) & 0x03),
                 (unsigned)(hi & 0x0F),
                 (unsigned)lo);
        bool dup = false;
        for (size_t e = 0; e < outCount; e++) {
            if (strcmp(outCodes[e], code) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) continue;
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

inline bool decodeHyundai220101(const uint8_t* b, size_t n, HyundaiEvMetrics& out) {
    if (!b || n < 33 || b[0] != 0x62 || b[1] != 0x01 || b[2] != 0x01) return false;
    const uint8_t* d = b + 3;
    float socBms = d[4] * 0.5f;
    int16_t currDeciA = (int16_t)(((uint16_t)d[10] << 8) | d[11]);
    uint16_t hvDeciV = (uint16_t)(((uint16_t)d[12] << 8) | d[13]);
    float hvV = hvDeciV * 0.1f;
    float currA = currDeciA * 0.1f;
    int16_t maxCellC = (int8_t)d[14];
    uint16_t maxCvMv = (uint16_t)d[23] * 20U;
    uint16_t minCvMv = (uint16_t)d[25] * 20U;
    uint16_t deltaMv = (maxCvMv >= minCvMv && minCvMv > 1500) ? (uint16_t)(maxCvMv - minCvMv) : 0;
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

inline bool decodeVwMeb22028C(const uint8_t* b, size_t n, float& outSocPct) {
    if (!b || n < 5 || b[0] != 0x62 || b[1] != 0x02 || b[2] != 0x8C) return false;
    float soc = b[3] * 0.4f;
    if (soc < 0.0f || soc > 100.0f) return false;
    outSocPct = soc;
    return true;
}

inline bool computeMengerCurvature(float x1, float y1, float x2, float y2,
                                   float x3, float y3, float& outSignedK) {
    float dx12 = x2 - x1, dy12 = y2 - y1;
    float dx23 = x3 - x2, dy23 = y3 - y2;
    float dx13 = x3 - x1, dy13 = y3 - y1;

    float a = hypotf(dx12, dy12);
    float b = hypotf(dx23, dy23);
    float c = hypotf(dx13, dy13);
    if (a < 2.0f || b < 2.0f || c < 4.0f) return false;

    float twiceArea = dx12 * dy13 - dy12 * dx13;
    outSignedK = (2.0f * twiceArea) / (a * b * c);
    return true;
}

inline float interpLinearClamped(float prevVal, float currVal, float prevX, float currX,
                                 float targetX, float minSpan = 0.001f) {
    float span = currX - prevX;
    if (span < minSpan) span = minSpan;
    float frac = (targetX - prevX) / span;
    if (frac < 0.0f) frac = 0.0f;
    else if (frac > 1.0f) frac = 1.0f;
    return prevVal + frac * (currVal - prevVal);
}

inline uint32_t bleBackoffMs(uint8_t failCount) {
    static const uint32_t kBackoffMs[4] = { 4000UL, 8000UL, 15000UL, 30000UL };
    uint8_t idx = (failCount == 0U) ? 0U : ((failCount - 1U < 4U) ? (uint8_t)(failCount - 1U) : 3U);
    return kBackoffMs[idx];
}

} // namespace hud_pure
