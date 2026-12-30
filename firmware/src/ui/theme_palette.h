#pragma once

#include <stdint.h>

// ============================================================================
// TRACKSIDE AMOLED PALETTE & UX STATE (EXACT RGB565 SPEC)
// ============================================================================
static constexpr uint16_t PAL_BG = 0x0000U; // #000000 True-black AMOLED canvas
static constexpr uint16_t PAL_SURFACE =
    0x18E4U; // #1A1D24 Inactive delta track, modal cards
static constexpr uint16_t PAL_BORDER =
    0x2966U; // #2B2F36 Subtle neutral slate borders/dividers
static constexpr uint16_t PAL_DRIVER_BG =
    0x072EU; // #00E676 Bright motorsport green (#000000 bold text)
static constexpr uint16_t PAL_PURPLE =
    0xD01FU; // #D500F9 Car fastest lap / purple delta
static constexpr uint16_t PAL_GREEN =
    0x072EU; // #00E676 Driver PB / negative delta
static constexpr uint16_t PAL_RED =
    0xF8A8U; // #FF1744 Positive delta / NO GPS pill
static constexpr uint16_t PAL_AMBER =
    0xFD80U; // #FFB300 OUTLAP / acquiring GPS / handover border
static constexpr uint16_t PAL_PRIMARY = 0xFFFFU; // #FFFFFF Hero numbers
static constexpr uint16_t PAL_MUTED =
    0x6BB0U; // #6E7681 Slate gray (fixed from 0x6BA0 olive)
