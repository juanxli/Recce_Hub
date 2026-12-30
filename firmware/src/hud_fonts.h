#pragma once
#include <Arduino.h>
#include <LovyanGFX.hpp>
#include "hud_logic_pure.h"

static constexpr uint16_t HUD_AA_READ_BG = 0x0001;

struct HudAaGlyph {
    uint8_t code;
    uint8_t w;
    uint8_t h;
    int8_t xOff;
    int16_t yOff;
    uint8_t xAdv;
    uint32_t dataOff;
};

struct HudAaFont {
    uint8_t lineHeight;
    uint8_t capTop;
    uint8_t capHeight;
    uint8_t glyphCount;
    const HudAaGlyph* glyphs;
    const uint8_t* bitmap;
};

extern const HudAaFont FONT_NUM_GIGA;
extern const HudAaFont FONT_NUM_MEGA;
extern const HudAaFont FONT_NUM_HERO;
extern const HudAaFont FONT_NUM_XL;
extern const HudAaFont FONT_NUM_GRADE;
extern const HudAaFont FONT_NUM_LG;
extern const HudAaFont FONT_NUM_MD;
extern const HudAaFont FONT_NUM_SM;
extern const HudAaFont FONT_UI_XL;
extern const HudAaFont FONT_UI_LG;
extern const HudAaFont FONT_UI_MD;
extern const HudAaFont FONT_UI_SUB;
extern const HudAaFont FONT_UI_SM;

inline uint16_t hudBlend565(uint16_t bg, uint16_t fg, uint8_t alpha4) {
    if (alpha4 == 0) return bg;
    if (alpha4 >= 15) return fg;
    uint32_t bg_r = (bg >> 11) & 0x1F;
    uint32_t bg_g = (bg >> 5) & 0x3F;
    uint32_t bg_b = bg & 0x1F;
    uint32_t fg_r = (fg >> 11) & 0x1F;
    uint32_t fg_g = (fg >> 5) & 0x3F;
    uint32_t fg_b = fg & 0x1F;
    uint32_t a = alpha4;
    uint32_t ia = 15U - a;
    uint32_t r = (fg_r * a + bg_r * ia + 7U) / 15U;
    uint32_t g = (fg_g * a + bg_g * ia + 7U) / 15U;
    uint32_t b = (fg_b * a + bg_b * ia + 7U) / 15U;
    return (uint16_t)((r << 11) | (g << 5) | b);
}

inline const HudAaGlyph* hudFindGlyph(const HudAaFont& f, uint8_t ch) {
    int lo = 0, hi = (int)f.glyphCount - 1;
    while (lo <= hi) {
        int mid = (lo + hi) >> 1;
        uint8_t c = f.glyphs[mid].code;
        if (c == ch) return &f.glyphs[mid];
        if (c < ch) lo = mid + 1;
        else hi = mid - 1;
    }
    return nullptr;
}

inline uint8_t hudNextFontCode(const char*& p) {
    return hud_pure::decodeUtf8FontCode(p);
}

inline int32_t hudTextWidth(const HudAaFont& f, const char* txt) {
    if (!txt || !*txt) return 0;
    int32_t w = 0;
    const char* p = txt;
    while (*p) {
        uint8_t ch = hudNextFontCode(p);
        const HudAaGlyph* g = hudFindGlyph(f, ch);
        w += g ? (int32_t)g->xAdv : (int32_t)(f.capHeight / 3);
    }
    return w;
}

// align: 0 = left, 1 = center X, 2 = right
// y is cap-top coordinate (so uppercase text / digits occupy [y .. y + f.capHeight]).
inline void hudDrawAaText(LGFX_Sprite& gfx, const HudAaFont& f, const char* txt,
                          int32_t x, int32_t y, uint16_t fgCol, uint16_t bgCol,
                          uint8_t align = 0) {
    if (!txt || !*txt) return;
    const int32_t totalW = (align != 0) ? hudTextWidth(f, txt) : 0;
    int32_t penX = (align == 1) ? (x - totalW / 2) : ((align == 2) ? (x - totalW) : x);
    const int32_t baseTop = y - (int32_t)f.capTop;

    int32_t clipX = 0, clipY = 0, clipW = gfx.width(), clipH = gfx.height();
    gfx.getClipRect(&clipX, &clipY, &clipW, &clipH);
    const int32_t xMin = max<int32_t>(0, clipX);
    const int32_t yMin = max<int32_t>(0, clipY);
    const int32_t xMax = min<int32_t>(gfx.width(),  clipX + clipW);
    const int32_t yMax = min<int32_t>(gfx.height(), clipY + clipH);
    if (xMin >= xMax || yMin >= yMax) return;

    const bool readUnder = (bgCol == HUD_AA_READ_BG);
    uint16_t* const fb = (gfx.getColorDepth() == lgfx::rgb565_2Byte) ? (uint16_t*)gfx.getBuffer() : nullptr;
    const int32_t fbStride = gfx.width();

    if (fb && !readUnder) {
        uint16_t swapLut[16];
        for (uint8_t a = 1; a < 15; a++) {
            swapLut[a] = lgfx::getSwap16(hudBlend565(bgCol, fgCol, a));
        }
        swapLut[15] = lgfx::getSwap16(fgCol);

        const char* p = txt;
        while (*p) {
            uint8_t ch = hudNextFontCode(p);
            const HudAaGlyph* g = hudFindGlyph(f, ch);
            if (!g) { penX += (int32_t)(f.capHeight / 3); continue; }
            if (g->w > 0 && g->h > 0) {
                const int32_t gx = penX + (int32_t)g->xOff;
                const int32_t gy = baseTop + (int32_t)g->yOff;
                const uint8_t* src = f.bitmap + g->dataOff;
                uint32_t pIdx = 0;
                for (int32_t ry = 0; ry < (int32_t)g->h; ry++) {
                    const int32_t py = gy + ry;
                    if (py < yMin || py >= yMax) { pIdx += g->w; continue; }
                    uint16_t* row = fb + py * fbStride;
                    for (int32_t rx = 0; rx < (int32_t)g->w; rx++) {
                        const uint8_t b = src[pIdx >> 1];
                        const uint8_t a4 = (pIdx & 1U) ? (b & 0x0F) : (b >> 4);
                        pIdx++;
                        if (a4 == 0) continue;
                        const int32_t px = gx + rx;
                        if (px >= xMin && px < xMax) row[px] = swapLut[a4];
                    }
                }
            }
            penX += (int32_t)g->xAdv;
        }
        return;
    }

    if (fb && readUnder) {
        const uint16_t fgSwap = lgfx::getSwap16(fgCol);
        const char* p = txt;
        while (*p) {
            uint8_t ch = hudNextFontCode(p);
            const HudAaGlyph* g = hudFindGlyph(f, ch);
            if (!g) { penX += (int32_t)(f.capHeight / 3); continue; }
            if (g->w > 0 && g->h > 0) {
                const int32_t gx = penX + (int32_t)g->xOff;
                const int32_t gy = baseTop + (int32_t)g->yOff;
                const uint8_t* src = f.bitmap + g->dataOff;
                uint32_t pIdx = 0;
                for (int32_t ry = 0; ry < (int32_t)g->h; ry++) {
                    const int32_t py = gy + ry;
                    if (py < yMin || py >= yMax) { pIdx += g->w; continue; }
                    uint16_t* row = fb + py * fbStride;
                    for (int32_t rx = 0; rx < (int32_t)g->w; rx++) {
                        const uint8_t b = src[pIdx >> 1];
                        const uint8_t a4 = (pIdx & 1U) ? (b & 0x0F) : (b >> 4);
                        pIdx++;
                        if (a4 == 0) continue;
                        const int32_t px = gx + rx;
                        if (px < xMin || px >= xMax) continue;
                        if (a4 == 15) {
                            row[px] = fgSwap;
                        } else {
                            uint16_t under = lgfx::getSwap16(row[px]);
                            row[px] = lgfx::getSwap16(hudBlend565(under, fgCol, a4));
                        }
                    }
                }
            }
            penX += (int32_t)g->xAdv;
        }
        return;
    }

    gfx.startWrite();
    const char* p = txt;
    while (*p) {
        uint8_t ch = hudNextFontCode(p);
        const HudAaGlyph* g = hudFindGlyph(f, ch);
        if (!g) { penX += (int32_t)(f.capHeight / 3); continue; }
        if (g->w > 0 && g->h > 0) {
            const int32_t gx = penX + (int32_t)g->xOff;
            const int32_t gy = baseTop + (int32_t)g->yOff;
            const uint8_t* src = f.bitmap + g->dataOff;
            uint32_t pIdx = 0;
            for (int32_t ry = 0; ry < (int32_t)g->h; ry++) {
                const int32_t py = gy + ry;
                if (py < yMin || py >= yMax) { pIdx += g->w; continue; }
                for (int32_t rx = 0; rx < (int32_t)g->w; rx++) {
                    const uint8_t b = src[pIdx >> 1];
                    const uint8_t a4 = (pIdx & 1U) ? (b & 0x0F) : (b >> 4);
                    pIdx++;
                    if (a4 == 0) continue;
                    const int32_t px = gx + rx;
                    if (px < xMin || px >= xMax) continue;
                    if (a4 == 15) {
                        gfx.writePixel(px, py, fgCol);
                    } else {
                        uint16_t under = readUnder ? gfx.readPixel(px, py) : bgCol;
                        gfx.writePixel(px, py, hudBlend565(under, fgCol, a4));
                    }
                }
            }
        }
        penX += (int32_t)g->xAdv;
    }
    gfx.endWrite();
}

inline void hudDrawAaShadowText(LGFX_Sprite& gfx, const HudAaFont& f, const char* txt,
                                int32_t x, int32_t y, uint16_t fgCol, uint16_t bgCol,
                                uint8_t align = 0, uint16_t shadowCol = 0x0000) {
    hudDrawAaText(gfx, f, txt, x + 2, y + 3, shadowCol, bgCol, align);
    hudDrawAaText(gfx, f, txt, x, y, fgCol, HUD_AA_READ_BG, align);
}

inline const HudAaFont& hudPickFitFont(const char* txt, int32_t maxW,
                                       const HudAaFont* const* fonts, size_t count) {
    for (size_t i = 0; i + 1 < count; i++) {
        if (hudTextWidth(*fonts[i], txt) <= maxW) return *fonts[i];
    }
    return *fonts[count - 1];
}

inline const HudAaFont& hudPickFitFont(const HudAaFont& preferred, const char* txt, int32_t maxW) {
    static const HudAaFont* const kUiChain[] = {
        &FONT_UI_XL, &FONT_UI_LG, &FONT_UI_MD, &FONT_UI_SUB, &FONT_UI_SM
    };
    size_t startIdx = 0;
    for (size_t i = 0; i < 5; i++) {
        if (kUiChain[i] == &preferred) { startIdx = i; break; }
    }
    for (size_t i = startIdx; i < 5; i++) {
        if (hudTextWidth(*kUiChain[i], txt) <= maxW) return *kUiChain[i];
    }
    return FONT_UI_SM;
}

inline int32_t hudTextWidthScaled(const HudAaFont& f, const char* txt, float scale) {
    if (!txt || !*txt) return 0;
    const float sc = (scale < 1.0f) ? 1.0f : ((scale > 3.5f) ? 3.5f : scale);
    return (int32_t)lroundf((float)hudTextWidth(f, txt) * sc);
}

inline void hudDrawAaTextScaled(LGFX_Sprite& gfx, const HudAaFont& f, const char* txt,
                                int32_t x, int32_t y, uint16_t fgCol, uint16_t bgCol,
                                uint8_t align = 0, float scale = 1.0f) {
    if (!txt || !*txt) return;
    const float sc = (scale < 1.0f) ? 1.0f : ((scale > 3.5f) ? 3.5f : scale);
    if (sc <= 1.02f) {
        hudDrawAaText(gfx, f, txt, x, y, fgCol, bgCol, align);
        return;
    }

    const int32_t totalW = (align != 0) ? hudTextWidthScaled(f, txt, sc) : 0;
    float penX = (float)((align == 1) ? (x - totalW / 2) : ((align == 2) ? (x - totalW) : x));
    const float baseTop = (float)y - (float)f.capTop * sc;

    int32_t clipX = 0, clipY = 0, clipW = gfx.width(), clipH = gfx.height();
    gfx.getClipRect(&clipX, &clipY, &clipW, &clipH);
    const int32_t xMin = max<int32_t>(0, clipX);
    const int32_t yMin = max<int32_t>(0, clipY);
    const int32_t xMax = min<int32_t>(gfx.width(), clipX + clipW);
    const int32_t yMax = min<int32_t>(gfx.height(), clipY + clipH);
    if (xMin >= xMax || yMin >= yMax) return;

    const bool readUnder = (bgCol == HUD_AA_READ_BG);
    uint16_t* const fb = (gfx.getColorDepth() == lgfx::rgb565_2Byte) ? (uint16_t*)gfx.getBuffer() : nullptr;
    const int32_t fbStride = gfx.width();

    uint16_t swapLut[16];
    if (fb && !readUnder) {
        for (uint8_t a = 1; a < 15; a++) {
            swapLut[a] = lgfx::getSwap16(hudBlend565(bgCol, fgCol, a));
        }
        swapLut[15] = lgfx::getSwap16(fgCol);
    }
    const uint16_t fgSwap = lgfx::getSwap16(fgCol);
    const float invSc = 1.0f / sc;

    auto sampleGlyphAlpha4 = [&](const HudAaGlyph* g, int32_t sx, int32_t sy) -> int32_t {
        if (sx < 0 || sy < 0 || sx >= (int32_t)g->w || sy >= (int32_t)g->h) return 0;
        uint32_t pIdx = (uint32_t)sy * (uint32_t)g->w + (uint32_t)sx;
        uint8_t b = f.bitmap[g->dataOff + (pIdx >> 1)];
        return (int32_t)((pIdx & 1U) ? (b & 0x0F) : (b >> 4));
    };

    if (!fb) gfx.startWrite();
    const char* p = txt;
    while (*p) {
        uint8_t ch = hudNextFontCode(p);
        const HudAaGlyph* g = hudFindGlyph(f, ch);
        if (!g) { penX += ((float)f.capHeight / 3.0f) * sc; continue; }
        if (g->w > 0 && g->h > 0) {
            const float gx = penX + (float)g->xOff * sc;
            const float gy = baseTop + (float)g->yOff * sc;
            const int32_t dstX0 = max<int32_t>(xMin, (int32_t)floorf(gx));
            const int32_t dstY0 = max<int32_t>(yMin, (int32_t)floorf(gy));
            const int32_t dstX1 = min<int32_t>(xMax, (int32_t)ceilf(gx + (float)g->w * sc));
            const int32_t dstY1 = min<int32_t>(yMax, (int32_t)ceilf(gy + (float)g->h * sc));
            for (int32_t py = dstY0; py < dstY1; py++) {
                const float syF = (((float)py + 0.5f) - gy) * invSc - 0.5f;
                const int32_t sy0 = (int32_t)floorf(syF);
                const int32_t sy1 = sy0 + 1;
                const int32_t fy = (int32_t)lroundf((syF - (float)sy0) * 256.0f);
                const int32_t ify = 256 - fy;
                uint16_t* row = fb ? (fb + py * fbStride) : nullptr;
                for (int32_t px = dstX0; px < dstX1; px++) {
                    const float sxF = (((float)px + 0.5f) - gx) * invSc - 0.5f;
                    const int32_t sx0 = (int32_t)floorf(sxF);
                    const int32_t sx1 = sx0 + 1;
                    const int32_t fx = (int32_t)lroundf((sxF - (float)sx0) * 256.0f);
                    const int32_t ifx = 256 - fx;

                    const int32_t a00 = sampleGlyphAlpha4(g, sx0, sy0);
                    const int32_t a10 = sampleGlyphAlpha4(g, sx1, sy0);
                    const int32_t a01 = sampleGlyphAlpha4(g, sx0, sy1);
                    const int32_t a11 = sampleGlyphAlpha4(g, sx1, sy1);
                    const int32_t top = a00 * ifx + a10 * fx;
                    const int32_t bot = a01 * ifx + a11 * fx;
                    const uint8_t a4 = (uint8_t)constrain((top * ify + bot * fy + 32768) >> 16, 0, 15);
                    if (a4 == 0) continue;

                    if (row) {
                        if (!readUnder) {
                            row[px] = swapLut[a4];
                        } else if (a4 == 15) {
                            row[px] = fgSwap;
                        } else {
                            uint16_t under = lgfx::getSwap16(row[px]);
                            row[px] = lgfx::getSwap16(hudBlend565(under, fgCol, a4));
                        }
                    } else {
                        if (a4 == 15) {
                            gfx.writePixel(px, py, fgCol);
                        } else {
                            uint16_t under = readUnder ? gfx.readPixel(px, py) : bgCol;
                            gfx.writePixel(px, py, hudBlend565(under, fgCol, a4));
                        }
                    }
                }
            }
        }
        penX += (float)g->xAdv * sc;
    }
    if (!fb) gfx.endWrite();
}
