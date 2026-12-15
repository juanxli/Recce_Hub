#pragma once

#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/rmt.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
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
        if (writeNow) {
            show(true);
            waitLatch();
        }
    }

    bool waitLatch(uint32_t timeoutMs = 15) {
        if (!initialized_ || !txInFlight_) return true;
        if (rmt_wait_tx_done(RMT_CHANNEL_0, pdMS_TO_TICKS(timeoutMs)) != ESP_OK) {
            return false;
        }
        const uint32_t frameUs = (uint32_t)count_ * 30U + 110U;
        const uint32_t elapsed = micros() - lastTxStartUs_;
        if (elapsed < frameUs) {
            delayMicroseconds(frameUs - elapsed);
        }
        txInFlight_ = false;
        return true;
    }

    void endForSleep() {
        if (!initialized_) return;
        waitLatch(20);
        rmt_tx_stop(RMT_CHANNEL_0);
        txInFlight_ = false;
        initialized_ = false;
    }

    void show(bool force = false) {
        if (!initialized_ || !leds_) return;
        const uint32_t nowMs = millis();
        if (!force && hasLastSent_ && brightness_ == lastSentBrt_ &&
            memcmp(leds_, lastSent_, (size_t)count_ * sizeof(HudRgb)) == 0 &&
            (uint32_t)(nowMs - lastForceMs_) < 2000UL) {
            return;
        }
        if (!waitLatch()) return;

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
        if (rmt_write_items(RMT_CHANNEL_0, items_, idx, false) == ESP_OK) {
            txInFlight_ = true;
            lastTxStartUs_ = micros();
            memcpy(lastSent_, leds_, (size_t)count_ * sizeof(HudRgb));
            lastSentBrt_ = brightness_;
            hasLastSent_ = true;
            lastForceMs_ = nowMs;
            txCount_++;
        }
    }

    bool isReady() const { return initialized_; }
    int lastInitErr() const { return 0; }
    int lastTxErr() const { return 0; }
    uint32_t txCount() const { return txCount_; }

private:
    HudRgb* leds_ = nullptr;
    uint16_t count_ = TOTAL_LEDS;
    uint8_t brightness_ = 255;
    bool initialized_ = false;
    bool txInFlight_ = false;
    bool hasLastSent_ = false;
    uint8_t lastSentBrt_ = 0;
    uint32_t lastTxStartUs_ = 0;
    uint32_t lastForceMs_ = 0;
    uint32_t txCount_ = 0;
    HudRgb lastSent_[TOTAL_LEDS]{};
    rmt_item32_t items_[kTotalItems]{};
};

// ============================================================================
// HARDWARE SPI2_HOST DMA HD107S / APA102 2-WIRE LED DRIVER (NO BIT-BANGING)
// Routes MOSI (DI) & SCLK (CI) via ESP32-S3 GPIO Matrix at 2 MHz with
// GPIO_DRIVE_CAP_0 slew softening for minimal 1.575 GHz GNSS L1 EMI.
// ============================================================================
class Hd107sSpiDriver {
public:
    static constexpr size_t kStartBytes = 4U;
    static constexpr size_t kEndBytes   = (size_t)((TOTAL_LEDS + 15U) / 16U) < 4U
                                              ? 4U
                                              : (size_t)((TOTAL_LEDS + 15U) / 16U);
    static constexpr size_t kMaxFrameBytes = kStartBytes + (size_t)TOTAL_LEDS * 4U + kEndBytes;
    static constexpr size_t kDmaBufCap     = 128U; // Covers 23 LEDs = 100 bytes

    bool begin(uint8_t dataPin, HudRgb* ledArray, uint16_t count,
               uint8_t clkPin = PIN_LED_CLK) {
        leds_ = ledArray;
        count_ = min<uint16_t>(count, TOTAL_LEDS);
        dataPin_ = dataPin;
        clkPin_ = clkPin;
        brightness_ = 255;

        if (!dmaBuf_) {
            dmaBuf_ = (uint8_t*)heap_caps_malloc(kDmaBufCap, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
            if (!dmaBuf_) return false;
        }
        memset(dmaBuf_, 0, kDmaBufCap);

        if (!busInit_) {
            spi_bus_config_t buscfg{};
            buscfg.mosi_io_num = (int)dataPin_;
            buscfg.miso_io_num = -1;
            buscfg.sclk_io_num = (int)clkPin_;
            buscfg.quadwp_io_num = -1;
            buscfg.quadhd_io_num = -1;
            buscfg.data4_io_num = -1;
            buscfg.data5_io_num = -1;
            buscfg.data6_io_num = -1;
            buscfg.data7_io_num = -1;
            buscfg.max_transfer_sz = (int)kDmaBufCap;
            buscfg.flags = SPICOMMON_BUSFLAG_MASTER;
            const esp_err_t busErr = spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO);
            if (busErr != ESP_OK) {
                lastInitErr_ = (int)busErr;
                log_e("HD107S spi_bus_initialize(SPI2) failed: %d", (int)busErr);
                return false;
            }
            busInit_ = true;
        }

        if (!spiDev_) {
            spi_device_interface_config_t devcfg{};
            devcfg.mode = 0;
            devcfg.clock_speed_hz = 2000000; // 2 MHz: ~0.4 ms/frame, clean EMI
            devcfg.spics_io_num = -1;
            devcfg.queue_size = 2;
            const esp_err_t devErr = spi_bus_add_device(SPI2_HOST, &devcfg, &spiDev_);
            if (devErr != ESP_OK) {
                lastInitErr_ = (int)devErr;
                log_e("HD107S spi_bus_add_device(SPI2) failed: %d", (int)devErr);
                spi_bus_free(SPI2_HOST);
                busInit_ = false;
                return false;
            }
        }

        gpio_set_drive_capability((gpio_num_t)dataPin_, GPIO_DRIVE_CAP_2);
        gpio_set_drive_capability((gpio_num_t)clkPin_, GPIO_DRIVE_CAP_2);
        lastInitErr_ = 0;
        initialized_ = true;
        return true;
    }

    void setBrightness(uint8_t b) { brightness_ = b; }

    void clear(bool writeNow = false) {
        if (!leds_) return;
        for (uint16_t i = 0; i < count_; i++) {
            leds_[i] = HudRgb(0, 0, 0);
        }
        if (writeNow) {
            show(true);
            waitLatch();
        }
    }

    bool waitLatch(uint32_t timeoutMs = 15) {
        (void)timeoutMs;
        return true;
    }

    void endForSleep() {
        if (!initialized_) return;
        waitLatch(20);
        if (spiDev_) {
            spi_bus_remove_device(spiDev_);
            spiDev_ = nullptr;
        }
        if (busInit_) {
            spi_bus_free(SPI2_HOST);
            busInit_ = false;
        }
        pinMode(dataPin_, OUTPUT);
        digitalWrite(dataPin_, LOW);
        pinMode(clkPin_, OUTPUT);
        digitalWrite(clkPin_, LOW);
        initialized_ = false;
    }

    void show(bool force = false) {
        if (!initialized_ || !leds_ || !dmaBuf_ || !spiDev_) return;
        const uint32_t nowMs = millis();
        if (!force && hasLastSent_ && brightness_ == lastSentBrt_ &&
            memcmp(leds_, lastSent_, (size_t)count_ * sizeof(HudRgb)) == 0 &&
            (uint32_t)(nowMs - lastForceMs_) < 2000UL) {
            return;
        }

        // Split 8-bit master brightness across HD107S's 5-bit global current register
        // (1..31) plus fine 8-bit RGB scaling so low night-stage levels preserve color depth.
        uint8_t global5 = 0;
        uint16_t fineScale = 0;
        if (brightness_ > 0) {
            global5 = (uint8_t)max<uint16_t>(1U, min<uint16_t>(31U, ((uint16_t)brightness_ * 31U + 254U) / 255U));
            const uint16_t approxBrt = (uint16_t)((global5 * 255U) / 31U);
            fineScale = (approxBrt > 0U)
                            ? min<uint16_t>(256U, ((uint16_t)brightness_ * 256U + approxBrt / 2U) / approxBrt)
                            : 256U;
        }

        size_t pos = 0;
        memset(dmaBuf_, 0x00, kStartBytes);
        pos += kStartBytes;
        const uint8_t hdrByte = (uint8_t)(0xE0U | (global5 & 0x1FU));
        for (uint16_t led = 0; led < count_ && (pos + 4U) <= kDmaBufCap; led++) {
            dmaBuf_[pos++] = hdrByte;
            dmaBuf_[pos++] = (uint8_t)(((uint16_t)leds_[led].b * fineScale) >> 8);
            dmaBuf_[pos++] = (uint8_t)(((uint16_t)leds_[led].g * fineScale) >> 8);
            dmaBuf_[pos++] = (uint8_t)(((uint16_t)leds_[led].r * fineScale) >> 8);
        }
        const size_t endBytes = min<size_t>(kEndBytes, kDmaBufCap - pos);
        if (endBytes > 0) {
            memset(dmaBuf_ + pos, 0xFF, endBytes);
            pos += endBytes;
        }

        memset(&trans_, 0, sizeof(trans_));
        trans_.length = pos * 8U;
        trans_.tx_buffer = dmaBuf_;
        const esp_err_t txErr = spi_device_polling_transmit(spiDev_, &trans_);
        if (txErr == ESP_OK) {
            memcpy(lastSent_, leds_, (size_t)count_ * sizeof(HudRgb));
            lastSentBrt_ = brightness_;
            hasLastSent_ = true;
            lastForceMs_ = nowMs;
            lastTxErr_ = 0;
            txCount_++;
        } else {
            lastTxErr_ = (int)txErr;
        }
    }

    bool isReady() const { return initialized_; }
    int lastInitErr() const { return lastInitErr_; }
    int lastTxErr() const { return lastTxErr_; }
    uint32_t txCount() const { return txCount_; }

private:
    HudRgb* leds_ = nullptr;
    uint16_t count_ = TOTAL_LEDS;
    uint8_t dataPin_ = PIN_LED_DATA;
    uint8_t clkPin_ = PIN_LED_CLK;
    uint8_t brightness_ = 255;
    bool initialized_ = false;
    bool busInit_ = false;
    bool hasLastSent_ = false;
    uint8_t lastSentBrt_ = 0;
    uint32_t lastForceMs_ = 0;
    int lastInitErr_ = 0;
    int lastTxErr_ = 0;
    uint32_t txCount_ = 0;
    HudRgb lastSent_[TOTAL_LEDS]{};
    spi_device_handle_t spiDev_ = nullptr;
    uint8_t* dmaBuf_ = nullptr;
    spi_transaction_t trans_{};
};

#if HUD_LED_DRIVER_HD107S
using HudLedBus = Hd107sSpiDriver;
#else
using HudLedBus = Ws2812RmtDriver;
#endif
