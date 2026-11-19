#pragma once

#include <Arduino.h>
#include <driver/rmt.h>
#include "hud_types.h"

// ============================================================================
// CRASH-PROOF ESP-IDF RMT WS2812B DRIVER (NO IRAM-FLAGGED FLASH ISRs)
// Replaces FastLED 3.10.9 whose RMT4 async ISR accessed XIP Flash while
// Core 0 NVS/LittleFS operations disabled SPI Flash cache.
// ============================================================================
struct HudRgb {
    uint8_t r;
    uint8_t g;
    uint8_t b;

    constexpr HudRgb() : r(0), g(0), b(0) {}
    constexpr HudRgb(uint8_t r_, uint8_t g_, uint8_t b_) : r(r_), g(g_), b(b_) {}
};

class Ws2812RmtDriver {
public:
    static constexpr uint32_t kItemsPerLed = 24;
    static constexpr uint32_t kTotalItems  = TOTAL_LEDS * kItemsPerLed;
    // 80MHz APB / clk_div(2) = 40MHz -> 25ns per tick (1250ns per WS2812B bit = 50 ticks)
    static constexpr uint16_t kT0H = 14; // 350ns
    static constexpr uint16_t kT0L = 36; // 900ns
    static constexpr uint16_t kT1H = 32; // 800ns
    static constexpr uint16_t kT1L = 18; // 450ns

    bool begin(uint8_t gpioPin, HudRgb* ledArray, uint16_t count) {
        leds_ = ledArray;
        count_ = min<uint16_t>(count, TOTAL_LEDS);
        brightness_ = 255;

        rmt_config_t cfg{};
        cfg.rmt_mode = RMT_MODE_TX;
        cfg.channel = RMT_CHANNEL_0;
        cfg.gpio_num = (gpio_num_t)gpioPin;
        cfg.clk_div = 2;
        cfg.mem_block_num = 1;
        cfg.flags = 0;
        cfg.tx_config.loop_en = false;
        cfg.tx_config.carrier_en = false;
        cfg.tx_config.idle_output_en = true;
        cfg.tx_config.idle_level = RMT_IDLE_LEVEL_LOW;

        if (rmt_config(&cfg) != ESP_OK) return false;
        // CRITICAL: intr_alloc_flags = 0 (NOT ESP_INTR_FLAG_IRAM), so SPI flash cache disable never panics!
        if (rmt_driver_install(RMT_CHANNEL_0, 0, 0) != ESP_OK) return false;
        initialized_ = true;
        return true;
    }

    void setBrightness(uint8_t b) { brightness_ = b; }

    void clear(bool writeNow = false) {
        if (!leds_) return;
        for (uint16_t i = 0; i < count_; i++) {
            leds_[i] = HudRgb(0, 0, 0);
        }
        if (writeNow) show();
    }

    void show() {
        if (!initialized_ || !leds_) return;
        rmt_wait_tx_done(RMT_CHANNEL_0, pdMS_TO_TICKS(10));

        const uint16_t scale = (brightness_ == 255) ? 256U : ((uint16_t)brightness_ + 1U);
        uint32_t idx = 0;
        for (uint16_t led = 0; led < count_; led++) {
            const uint8_t grb[3] = {
                (uint8_t)(((uint16_t)leds_[led].g * scale) >> 8),
                (uint8_t)(((uint16_t)leds_[led].r * scale) >> 8),
                (uint8_t)(((uint16_t)leds_[led].b * scale) >> 8)
            };
            for (int c = 0; c < 3; c++) {
                uint8_t v = grb[c];
                for (int bit = 7; bit >= 0; bit--) {
                    rmt_item32_t item{};
                    if (v & (1U << bit)) {
                        item.level0 = 1;
                        item.duration0 = kT1H;
                        item.level1 = 0;
                        item.duration1 = kT1L;
                    } else {
                        item.level0 = 1;
                        item.duration0 = kT0H;
                        item.level1 = 0;
                        item.duration1 = kT0L;
                    }
                    items_[idx++] = item;
                }
            }
        }
        rmt_write_items(RMT_CHANNEL_0, items_, idx, true);
        delayMicroseconds(60); // >50us WS2812B latch reset
    }

private:
    HudRgb* leds_ = nullptr;
    uint16_t count_ = TOTAL_LEDS;
    uint8_t brightness_ = 255;
    bool initialized_ = false;
    rmt_item32_t items_[kTotalItems]{};
};
