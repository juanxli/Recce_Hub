#pragma once

#include "hud_types.h"
#include <Arduino.h>
#include <driver/gpio.h>
#include <driver/rmt.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>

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

// Physical daisy-chain order on the LED PCB (inverted-U arch, front view):
//   phys  0..6  -> Right tower bottom-to-top = logical 22, 21, 20, 19, 18, 17,
//   16 phys  7..15 -> Top bar right-to-left     = logical  8,  7,  6,  5,  4,
//   3,  2,  1,  0 phys 16..22 -> Left tower top-to-bottom  = logical  9, 10,
//   11, 12, 13, 14, 15
static constexpr uint8_t kPhysToLogicalLed[TOTAL_LEDS] = {
    22, 21, 20, 19, 18, 17, 16, 8,  7,  6,  5, 4,
    3,  2,  1,  0,  9,  10, 11, 12, 13, 14, 15};

class Ws2812RmtDriver {
public:
  static constexpr uint32_t kItemsPerLed = 24;
  static constexpr uint32_t kTotalItems = TOTAL_LEDS * kItemsPerLed;
  static constexpr uint8_t kMaxHardwareBrightness =
      166U; // Hard 65% thermal cap
  // 80MHz APB / clk_div(2) = 40MHz -> 25ns per tick (1250ns per WS2812B bit =
  // 50 ticks)
  static constexpr uint16_t kT0H = 14; // 350ns
  static constexpr uint16_t kT0L = 36; // 900ns
  static constexpr uint16_t kT1H = 32; // 800ns
  static constexpr uint16_t kT1L = 18; // 450ns

  bool begin(uint8_t gpioPin, HudRgb *ledArray, uint16_t count) {
    leds_ = ledArray;
    count_ = min<uint16_t>(count, TOTAL_LEDS);
    brightness_ = 255;

    if (initialized_)
      return true;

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

    if (rmt_config(&cfg) != ESP_OK)
      return false;
    // CRITICAL: intr_alloc_flags = 0 (NOT ESP_INTR_FLAG_IRAM), so SPI flash
    // cache disable never panics!
    if (rmt_driver_install(RMT_CHANNEL_0, 0, 0) != ESP_OK)
      return false;
    initialized_ = true;
    return true;
  }

  void setBrightness(uint8_t b) { brightness_ = b; }
  void setHardwareCurrentCapPct(uint8_t pct) {
    uint8_t c = (uint8_t)constrain((int)pct, 30, 100);
    if (c != capPct_) {
      capPct_ = c;
      hasLastSent_ = false;
    }
  }
  uint8_t hardwareCurrentCapPct() const { return capPct_; }
  void setUncapped(bool v) {
    if (v != uncapped_) {
      uncapped_ = v;
      hasLastSent_ = false;
    }
  }

  void clear(bool writeNow = false) {
    if (!leds_)
      return;
    for (uint16_t i = 0; i < count_; i++) {
      leds_[i] = HudRgb(0, 0, 0);
    }
    if (writeNow) {
      show(true);
      waitLatch();
    }
  }

  bool waitLatch(uint32_t timeoutMs = 15) {
    if (!initialized_ || !txInFlight_)
      return true;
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
    if (!initialized_)
      return;
    waitLatch(20);
    rmt_tx_stop(RMT_CHANNEL_0);
    rmt_driver_uninstall(RMT_CHANNEL_0);
    hasLastSent_ = false;
    txInFlight_ = false;
    initialized_ = false;
  }

  void show(bool force = false) {
    if (!initialized_ || !leds_)
      return;
    const uint32_t nowMs = millis();
    const bool sameFrame =
        hasLastSent_ && brightness_ == lastSentBrt_ &&
        memcmp(leds_, lastSent_, (size_t)count_ * sizeof(HudRgb)) == 0;
    if (!force && sameFrame && (uint32_t)(nowMs - lastForceMs_) < 15000UL) {
      return;
    }
    if (!force && hasLastSent_ && (uint32_t)(nowMs - lastForceMs_) < 16UL) {
      return;
    }
    if (!waitLatch())
      return;

    const uint8_t hwCap255 =
        (uint8_t)constrain(((int)capPct_ * 255 + 50) / 100, 76, 255);
    const uint8_t effBrt =
        (brightness_ > 0U)
            ? (uint8_t)max<uint16_t>(
                  1U, ((uint16_t)brightness_ * (uint16_t)hwCap255 + 127U) /
                          255U)
            : 0U;
    const uint16_t scale = (effBrt > 0U) ? ((uint16_t)effBrt + 1U) : 0U;
    uint32_t idx = 0;
    for (uint16_t phys = 0; phys < count_; phys++) {
      const uint16_t logIdx =
          (phys < TOTAL_LEDS) ? (uint16_t)kPhysToLogicalLed[phys] : phys;
      const HudRgb &px = (logIdx < count_) ? leds_[logIdx] : leds_[phys];
      const uint8_t grb[3] = {(uint8_t)(((uint16_t)px.g * scale) >> 8),
                              (uint8_t)(((uint16_t)px.r * scale) >> 8),
                              (uint8_t)(((uint16_t)px.b * scale) >> 8)};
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
  HudRgb *leds_ = nullptr;
  uint16_t count_ = TOTAL_LEDS;
  uint8_t brightness_ = 255;
  uint8_t capPct_ = 65;
  bool uncapped_ = false;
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
// Routes MOSI (DI) & SCLK (CI) via ESP32-S3 GPIO Matrix at 1 MHz with
// GPIO_DRIVE_CAP_0 slew softening for minimal wire ringing & GNSS L1 EMI.
// ============================================================================
class Hd107sSpiDriver {
public:
  static constexpr uint8_t kMaxHardwareBrightness =
      166U; // Hard 65% thermal cap (global5 <= 20/31)
  static constexpr uint32_t kMaxFrameMa =
      350U; // 1.75 W @ 5V dynamic thermal ceiling
  static constexpr size_t kStartBytes = 4U;
  static constexpr size_t kEndBytes = (size_t)((TOTAL_LEDS + 15U) / 16U) < 6U
                                          ? 6U
                                          : (size_t)((TOTAL_LEDS + 15U) / 16U);
  static constexpr size_t kMaxFrameBytes =
      kStartBytes + (size_t)TOTAL_LEDS * 4U + kEndBytes;
  static constexpr size_t kDmaBufCap = 128U; // Covers 23 LEDs = 102 bytes

  bool begin(uint8_t dataPin, HudRgb *ledArray, uint16_t count,
             uint8_t clkPin = PIN_LED_CLK) {
    leds_ = ledArray;
    count_ = min<uint16_t>(count, TOTAL_LEDS);
    dataPin_ = dataPin;
    clkPin_ = clkPin;
    brightness_ = 255;

    if (!dmaBuf_) {
      dmaBuf_ = (uint8_t *)heap_caps_malloc(
          kDmaBufCap, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
      if (!dmaBuf_)
        return false;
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
      const esp_err_t busErr =
          spi_bus_initialize(SPI2_HOST, &buscfg, SPI_DMA_CH_AUTO);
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
      devcfg.clock_speed_hz = 250000; // 250 kHz (~3.2 ms/frame): lowest RF
                                      // harmonic density for GNSS L1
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

    gpio_set_drive_capability((gpio_num_t)dataPin_, GPIO_DRIVE_CAP_0);
    gpio_set_drive_capability((gpio_num_t)clkPin_, GPIO_DRIVE_CAP_0);
    lastInitErr_ = 0;
    initialized_ = true;
    return true;
  }

  void setBrightness(uint8_t b) { brightness_ = b; }
  void setHardwareCurrentCapPct(uint8_t pct) {
    uint8_t c = (uint8_t)constrain((int)pct, 30, 100);
    if (c != capPct_) {
      capPct_ = c;
      hasLastSent_ = false;
    }
  }
  uint8_t hardwareCurrentCapPct() const { return capPct_; }
  void setUncapped(bool v) {
    if (v != uncapped_) {
      uncapped_ = v;
      hasLastSent_ = false;
    }
  }

  void clear(bool writeNow = false) {
    if (!leds_)
      return;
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
    if (!initialized_)
      return;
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
    if (!initialized_ || !leds_ || !dmaBuf_ || !spiDev_)
      return;
    const uint32_t nowMs = millis();
    const bool sameFrame =
        hasLastSent_ && brightness_ == lastSentBrt_ &&
        memcmp(leds_, lastSent_, (size_t)count_ * sizeof(HudRgb)) == 0;
    if (!force && sameFrame && (uint32_t)(nowMs - lastForceMs_) < 15000UL) {
      return;
    }
    if (!force && hasLastSent_ && (uint32_t)(nowMs - lastForceMs_) < 16UL) {
      return;
    }

    // Split 8-bit master brightness (capped by configurable capPct_ 30..100%)
    // across HD107S's 5-bit global current register plus fine 8-bit RGB scaling.
    const uint8_t hwCap255 =
        (uint8_t)constrain(((int)capPct_ * 255 + 50) / 100, 76, 255);
    const uint8_t maxGlobal5 =
        (uint8_t)constrain(((int)capPct_ * 31 + 50) / 100, 9, 31);
    const uint32_t maxFrameMa = ((uint32_t)capPct_ * 540U) / 100U;
    uint8_t effBrt =
        (brightness_ > 0U)
            ? (uint8_t)max<uint16_t>(
                  1U, ((uint16_t)brightness_ * (uint16_t)hwCap255 + 127U) /
                          255U)
            : 0U;
    if (effBrt > 0U) {
      uint32_t sumCh = 0;
      for (uint16_t i = 0; i < count_; i++) {
        sumCh +=
            (uint32_t)leds_[i].r + (uint32_t)leds_[i].g + (uint32_t)leds_[i].b;
      }
      if (sumCh > 0U) {
        constexpr uint32_t kQuiescentMa = 18U; // ~0.8 mA/IC * 23 LEDs
        const uint32_t ledMa = (sumCh * (uint32_t)effBrt * 16U) / 65025U;
        if (ledMa + kQuiescentMa > maxFrameMa && ledMa > 0U) {
          const uint32_t budgetMa =
              (maxFrameMa > kQuiescentMa) ? (maxFrameMa - kQuiescentMa) : 100U;
          effBrt =
              (uint8_t)max<uint32_t>(1U, ((uint32_t)effBrt * budgetMa) / ledMa);
        }
      }
    }
    uint8_t global5 = 0;
    uint16_t fineScale = 0;
    if (effBrt > 0U) {
      global5 = (uint8_t)max<uint16_t>(
          1U, min<uint16_t>((uint16_t)maxGlobal5,
                            ((uint16_t)effBrt * 31U + 127U) / 255U));
      if (global5 >= 2U) {
        // Use HD107S analog constant-current DAC (pure DC on 0/255 channels,
        // zero 27 kHz PWM switching spikes on the shared 5V GNSS rail).
        fineScale = 256U;
      } else {
        const uint16_t approxBrt = (uint16_t)((global5 * 255U) / 31U);
        fineScale = (approxBrt > 0U)
                        ? min<uint16_t>(
                              256U, ((uint16_t)effBrt * 256U + approxBrt / 2U) /
                                        approxBrt)
                        : 256U;
      }
    }

    size_t pos = 0;
    memset(dmaBuf_, 0x00, kStartBytes);
    pos += kStartBytes;
    const uint8_t hdrByte = (uint8_t)(0xE0U | (global5 & 0x1FU));
    for (uint16_t phys = 0; phys < count_ && (pos + 4U) <= kDmaBufCap; phys++) {
      const uint16_t logIdx =
          (phys < TOTAL_LEDS) ? (uint16_t)kPhysToLogicalLed[phys] : phys;
      const HudRgb &px = (logIdx < count_) ? leds_[logIdx] : leds_[phys];
      dmaBuf_[pos++] = hdrByte;
      dmaBuf_[pos++] = (uint8_t)(((uint16_t)px.b * fineScale) >> 8);
      dmaBuf_[pos++] = (uint8_t)(((uint16_t)px.g * fineScale) >> 8);
      dmaBuf_[pos++] = (uint8_t)(((uint16_t)px.r * fineScale) >> 8);
    }
    const size_t endBytes = min<size_t>(kEndBytes, kDmaBufCap - pos);
    if (endBytes > 0) {
      // 0x00 end frame clocks data through the chain without injecting
      // full-white (0xFF) frames
      memset(dmaBuf_ + pos, 0x00, endBytes);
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
  uint8_t dataPin() const { return dataPin_; }
  uint8_t clkPin() const { return clkPin_; }

  // Temporarily release SPI2_HOST so bench diagnostics can drive
  // dataPin_/clkPin_ directly
  void releaseBusForDiag() {
    if (spiDev_) {
      spi_bus_remove_device(spiDev_);
      spiDev_ = nullptr;
    }
    if (busInit_) {
      spi_bus_free(SPI2_HOST);
      busInit_ = false;
    }
    initialized_ = false;
    pinMode(dataPin_, OUTPUT);
    pinMode(clkPin_, OUTPUT);
    digitalWrite(dataPin_, LOW);
    digitalWrite(clkPin_, LOW);
    gpio_set_drive_capability((gpio_num_t)dataPin_, GPIO_DRIVE_CAP_0);
    gpio_set_drive_capability((gpio_num_t)clkPin_, GPIO_DRIVE_CAP_0);
  }

  // Ultra-slow (~50 kHz) software bit-bang frame for hardware-only isolation
  // (bypasses SPI2)
  void bitbangSingleRed(int activeIdx, uint8_t rVal = 24, uint8_t global5 = 4) {
    auto sendByte = [&](uint8_t b) {
      for (int bit = 7; bit >= 0; bit--) {
        digitalWrite(dataPin_, (b & (1U << bit)) ? HIGH : LOW);
        delayMicroseconds(8);
        digitalWrite(clkPin_, HIGH);
        delayMicroseconds(10);
        digitalWrite(clkPin_, LOW);
        delayMicroseconds(2);
      }
    };
    const uint8_t safeGlobal = min<uint8_t>(global5, 15U);
    for (int i = 0; i < 4; i++)
      sendByte(0x00);
    const uint8_t hdr = (uint8_t)(0xE0U | (safeGlobal & 0x1FU));
    for (uint16_t i = 0; i < count_; i++) {
      sendByte(hdr);
      sendByte(0);
      sendByte(0);
      sendByte(((int)i == activeIdx) ? rVal : 0);
    }
    for (int i = 0; i < 6; i++)
      sendByte(0x00);
    digitalWrite(dataPin_, LOW);
    digitalWrite(clkPin_, LOW);
  }

  bool reinitAfterDiag() {
    hasLastSent_ = false;
    return begin(dataPin_, leds_, count_, clkPin_);
  }

private:
  HudRgb *leds_ = nullptr;
  uint16_t count_ = TOTAL_LEDS;
  uint8_t dataPin_ = PIN_LED_DATA;
  uint8_t clkPin_ = PIN_LED_CLK;
  uint8_t brightness_ = 255;
  uint8_t capPct_ = 65;
  bool uncapped_ = false;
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
  uint8_t *dmaBuf_ = nullptr;
  spi_transaction_t trans_{};
};

#if HUD_LED_DRIVER_HD107S
using HudLedBus = Hd107sSpiDriver;
#else
using HudLedBus = Ws2812RmtDriver;
#endif