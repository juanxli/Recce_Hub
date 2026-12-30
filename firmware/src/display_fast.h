#pragma once

#include <Arduino.h>
#include <LilyGo_AMOLED.h>
#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <esp_heap_caps.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <freertos/task.h>
#include <soc/gpio_reg.h>
#include <string.h>

// Forward declaration for non-member IRAM ISR (avoids Xtensa GCC 8.4 inline
// COMDAT l32r bug)
void IRAM_ATTR displayFastTeIsr(void *arg);

// ============================================================================
// HIGH-FPS TE-SYNCHRONIZED ASYNC QSPI PING-PONG DMA ENGINE (600x450)
// - Eliminates 50ms+ PSRAM polling transfers in LilyGo_AMOLED::pushColors()
// - Diffs 10-row strips against last TX frame and coalesces contiguous runs
//   into ONE setAddrWindow() + continuous CS-LOW ping-pong QSPI DMA stream
// - Syncs multi-strip pushes to RM690B0 hardware TE (GPIO 18) to stop tearing
//   and staircase/sawtooth artifacts during live finger slides
// - Dynamic Low-EMI GNSS QSPI:
//     * 16 MHz (80/5; harmonics at 1568 / 1584 MHz, clear of GPS L1, GAL E1,
//       and BDS B1I) for partial HUD updates (<= 12 dirty strips)
//     * 40 MHz (80/2; ~27ms full frame) for swipes, drawers, and full redraws
//     * GPIO_DRIVE_CAP_0 on all 6 QSPI pins
// ============================================================================
class DisplayFastEngine {
public:
  static constexpr uint16_t W = 600;
  static constexpr uint16_t H = 450;
  static constexpr uint16_t STRIP_H =
      10; // Even divisor of 450 (45 strips) -> RM690B0 safe, saves 19.2KB
          // internal DMA RAM
  static constexpr uint8_t STRIP_COUNT = H / STRIP_H; // 45 strips
  static constexpr uint8_t LO_EMI_MAX_STRIPS =
      8; // <=8 strips (~12ms @ 16MHz) fits 60Hz TE window
  static constexpr uint64_t ALL_STRIPS_MASK =
      (STRIP_COUNT >= 64) ? ~0ULL : ((1ULL << STRIP_COUNT) - 1ULL);
  static constexpr uint32_t STRIP_PIXELS =
      (uint32_t)W * STRIP_H; // 6000 px <= 16384
  static constexpr size_t STRIP_BYTES =
      (size_t)STRIP_PIXELS * sizeof(uint16_t); // 12000 B
  static constexpr size_t FRAME_BYTES =
      (size_t)W * H * sizeof(uint16_t); // 540000 B

  static DisplayFastEngine &instance() {
    static DisplayFastEngine inst;
    return inst;
  }

  bool begin(LilyGo_AMOLED *amoledPtr, int csPin, int tePin = 18) {
    if (ready_)
      return true;
    amoled_ = amoledPtr;
    csPin_ = csPin;
    tePin_ = tePin;

    if (!txBuf_)
      txBuf_ = (uint16_t *)ps_malloc(FRAME_BYTES);
    if (!snapA_)
      snapA_ = (uint16_t *)ps_malloc(FRAME_BYTES);
    if (!snapB_)
      snapB_ = (uint16_t *)ps_malloc(FRAME_BYTES);
    if (!dmaBuf_[0])
      dmaBuf_[0] = (uint16_t *)heap_caps_malloc(
          STRIP_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);
    if (!dmaBuf_[1])
      dmaBuf_[1] = (uint16_t *)heap_caps_malloc(
          STRIP_BYTES, MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL);

    if (!txBuf_ || !dmaBuf_[0]) {
      releaseResources();
      return false;
    }

    memset(txBuf_, 0, FRAME_BYTES);

    // Register two write-only half-duplex QSPI handles on SPI3_HOST:
    //  - fastSpi_   (40 MHz, 80/2) for full-frame swipes & animations
    //  - fastSpiLo_ (16 MHz, 80/5) for partial HUD strips (cleanest GNSS EMI)
    spiMhz_ = 0;
    {
      spi_device_interface_config_t devcfg = {};
      devcfg.command_bits = 8;
      devcfg.address_bits = 24;
      devcfg.mode = SPI_MODE0;
      devcfg.clock_speed_hz = 40000000;
      devcfg.spics_io_num = -1;
      devcfg.flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_NO_DUMMY;
      devcfg.queue_size = 4;
      if (fastSpi_ ||
          spi_bus_add_device(SPI3_HOST, &devcfg, &fastSpi_) == ESP_OK) {
        spiMhz_ = 40;
      }

      devcfg.clock_speed_hz = 16000000;
      if ((fastSpiLo_ ||
           spi_bus_add_device(SPI3_HOST, &devcfg, &fastSpiLo_) == ESP_OK) &&
          spiMhz_ == 0) {
        spiMhz_ = 16;
      }
    }

    // Soften QSPI edge slew rate on all 6 T4-S3 RM690B0 pins to curb GHz EMI
    // without sacrificing FPS (bump to GPIO_DRIVE_CAP_1 if any pixel sparkle
    // appears at 40 MHz).
    static constexpr gpio_num_t kQspiDataClkPins[] = {
        GPIO_NUM_15, // SCK
        GPIO_NUM_14, // D0
        GPIO_NUM_10, // D1
        GPIO_NUM_16, // D2
        GPIO_NUM_12  // D3
    };
    for (gpio_num_t p : kQspiDataClkPins) {
      gpio_set_drive_capability(p, GPIO_DRIVE_CAP_0);
    }
    if (csPin_ >= 0) {
      gpio_set_drive_capability((gpio_num_t)csPin_, GPIO_DRIVE_CAP_0);
    }

    if (!txStartSem_)
      txStartSem_ = xSemaphoreCreateBinary();
    if (!txDoneSem_) {
      txDoneSem_ = xSemaphoreCreateBinary();
      if (txDoneSem_)
        xSemaphoreGive(txDoneSem_);
    }

    if (!txTaskHandle_ && txStartSem_ && txDoneSem_) {
      // Pin DMA dispatcher to Core 1 at prio 4 so it wakes promptly on TE ISR.
      xTaskCreatePinnedToCore(txTaskEntry, "DispQspiTx", 4096, this, 4,
                              &txTaskHandle_, 1);
    }

    if (!txTaskHandle_) {
      releaseResources();
      return false;
    }

    if (tePin_ >= 0 && !teIsrAttached_) {
      pinMode(tePin_, INPUT);
      attachInterruptArg(digitalPinToInterrupt(tePin_), displayFastTeIsr, this,
                         CHANGE);
      teIsrAttached_ = true;
    }

    forceFullNext_ = true;
    curBrt_ = 0xFFFFU;
    ready_ = true;
    Serial.printf(
        "[DISP] FastEngine QSPI=%uMHz dyn16=%d pingpong=%d tePin=%d\n",
        (unsigned)spiMhz_, (fastSpiLo_ != nullptr) ? 1 : 0,
        (dmaBuf_[1] != nullptr) ? 1 : 0, tePin_);
    return ready_;
  }

  bool isReady() const { return ready_; }
  uint16_t *snapA() { return snapA_; }
  uint16_t *snapB() { return snapB_; }
  const uint16_t *txBuf() const { return txBuf_; }

  void requestFullRefresh() { forceFullNext_ = true; }
  void invalidateBrightness() { curBrt_ = 0xFFFFU; }

  bool waitIdle(uint32_t timeoutMs = 500) {
    if (!ready_ || !txDoneSem_)
      return true;
    if (xSemaphoreTake(txDoneSem_, pdMS_TO_TICKS(timeoutMs)) == pdTRUE) {
      xSemaphoreGive(txDoneSem_);
      return true;
    }
    return false;
  }

  bool suspendForSleep(uint32_t timeoutMs = 500) {
    if (teIsrAttached_ && tePin_ >= 0) {
      detachInterrupt(digitalPinToInterrupt(tePin_));
      teIsrAttached_ = false;
    }
    const bool idle = waitIdle(timeoutMs);
    ready_ = false;
    return idle;
  }

  // Wait for previous async QSPI push, diff 10-row strips vs last pushed frame,
  // copy changed strips to txBuf_, and start asynchronous DMA TX.
  void submitFrame(const uint16_t *srcBuf, uint8_t targetBrightness) {
    if (!srcBuf || !amoled_)
      return;
    if (!ready_) {
      if ((uint16_t)targetBrightness != curBrt_) {
        curBrt_ = (uint16_t)targetBrightness;
        amoled_->setBrightness(targetBrightness);
      }
      amoled_->pushColors(0, 0, W, H, const_cast<uint16_t *>(srcBuf));
      return;
    }

    uint32_t tWait0 = micros();
    if (xSemaphoreTake(txDoneSem_, pdMS_TO_TICKS(250)) != pdTRUE) {
      forceFullNext_ = true;
      return;
    }
    lastWaitUs_ = micros() - tWait0;

    uint32_t tCmp0 = micros();
    uint64_t dirty = 0ULL;
    const bool forceFull = forceFullNext_;
    forceFullNext_ = false;
    for (uint8_t s = 0; s < STRIP_COUNT; s++) {
      const size_t pxOff = (size_t)s * STRIP_PIXELS;
      const uint16_t *src = srcBuf + pxOff;
      uint16_t *dst = txBuf_ + pxOff;
      bool changed = forceFull || (memcmp(src, dst, STRIP_BYTES) != 0);
      if (changed) {
        memcpy(dst, src, STRIP_BYTES);
        dirty |= (1ULL << s);
      }
    }
    lastCmpUs_ = micros() - tCmp0;

    if (dirty == 0ULL && (uint16_t)targetBrightness == curBrt_) {
      lastDirtyStrips_ = 0;
      xSemaphoreGive(txDoneSem_);
      return;
    }

    pendingDirtyMask_ = dirty;
    pendingBrt_ = targetBrightness;
    lastDirtyStrips_ = (uint8_t)__builtin_popcountll(dirty);
    xSemaphoreGive(txStartSem_);
  }

  // Zero-copy direct composite entry into txBuf_ (skips canvas + 45-strip
  // memcmp)
  uint16_t *beginDirectTxBuf() {
    if (!ready_ || !amoled_ || !txBuf_ || forceFullNext_)
      return nullptr;
    uint32_t tWait0 = micros();
    if (xSemaphoreTake(txDoneSem_, pdMS_TO_TICKS(250)) != pdTRUE)
      return nullptr;
    lastWaitUs_ = micros() - tWait0;
    return txBuf_;
  }

  void commitDirectTxBuf(uint64_t dirtyMask, uint8_t targetBrightness) {
    if (!ready_ || !amoled_) {
      if (txDoneSem_)
        xSemaphoreGive(txDoneSem_);
      return;
    }
    const uint64_t dirty =
        forceFullNext_ ? ALL_STRIPS_MASK : (dirtyMask & ALL_STRIPS_MASK);
    forceFullNext_ = false;
    lastCmpUs_ = 0;
    if (dirty == 0ULL && (uint16_t)targetBrightness == curBrt_) {
      lastDirtyStrips_ = 0;
      xSemaphoreGive(txDoneSem_);
      return;
    }
    pendingDirtyMask_ = dirty;
    pendingBrt_ = targetBrightness;
    lastDirtyStrips_ = (uint8_t)__builtin_popcountll(dirty);
    xSemaphoreGive(txStartSem_);
  }

  // Fast PSRAM snapshot copy helpers (for 1:1 finger-follow compositing)
  void copyToSnapA(const uint16_t *src) {
    if (snapA_ && src)
      memcpy(snapA_, src, FRAME_BYTES);
  }
  void copyToSnapB(const uint16_t *src) {
    if (snapB_ && src)
      memcpy(snapB_, src, FRAME_BYTES);
  }

  // Horizontal carousel composite: offsetPx in [-600, +600]
  // < 0: snapA slides left offscreen, snapB enters from right
  // > 0: snapA slides right offscreen, snapB enters from left
  static void compositeHoriz(uint16_t *dst, const uint16_t *snapA,
                             const uint16_t *snapB, int16_t offsetPx,
                             uint16_t seamColorSwap16) {
    if (!dst || !snapA || !snapB)
      return;
    int16_t off = constrain(offsetPx, -(int16_t)W, (int16_t)W);
    if (off == 0) {
      memcpy(dst, snapA, FRAME_BYTES);
      return;
    }
    if (off <= -(int16_t)W || off >= (int16_t)W) {
      memcpy(dst, snapB, FRAME_BYTES);
      return;
    }
    if (off < 0) {
      const int16_t shift = -off; // 1..599
      const int16_t wA = (int16_t)W - shift;
      const int16_t wB = shift;
      const size_t bA = (size_t)wA * sizeof(uint16_t);
      const size_t bB = (size_t)wB * sizeof(uint16_t);
      for (uint16_t y = 0; y < H; y++) {
        const size_t r = (size_t)y * W;
        uint16_t *d = dst + r;
        memcpy(d, snapA + r + shift, bA);
        memcpy(d + wA, snapB + r, bB);
        if (wA >= 2) {
          d[wA - 1] = seamColorSwap16;
          d[wA] = seamColorSwap16;
        }
      }
    } else {
      const int16_t wB = off;
      const int16_t wA = (int16_t)W - off;
      const size_t bA = (size_t)wA * sizeof(uint16_t);
      const size_t bB = (size_t)wB * sizeof(uint16_t);
      for (uint16_t y = 0; y < H; y++) {
        const size_t r = (size_t)y * W;
        uint16_t *d = dst + r;
        memcpy(d, snapB + r + wA, bB);
        memcpy(d + wB, snapA + r, bA);
        if (wB >= 2) {
          d[wB - 1] = seamColorSwap16;
          d[wB] = seamColorSwap16;
        }
      }
    }
  }

  // Vertical drawer composite:
  // modeTopDown == true: drawer slides down from top (y=0..offsetY-1 shows
  // bottom of drawer) modeTopDown == false: drawer slides up from bottom
  // (y=450-offsetY..449 shows top of drawer)
  static void compositeVertDrawer(uint16_t *dst, const uint16_t *baseHud,
                                  const uint16_t *drawer, int16_t visibleH,
                                  bool fromTop, uint16_t handleColSwap16) {
    if (!dst || !baseHud || !drawer)
      return;
    int16_t vis = constrain(visibleH, (int16_t)0, (int16_t)H);
    if (vis <= 0) {
      memcpy(dst, baseHud, FRAME_BYTES);
      return;
    }
    if (vis >= (int16_t)H) {
      memcpy(dst, drawer, FRAME_BYTES);
      return;
    }
    if (fromTop) {
      const int16_t srcStart = (int16_t)H - vis;
      memcpy(dst, drawer + (size_t)srcStart * W,
             (size_t)vis * W * sizeof(uint16_t));
      memcpy(dst + (size_t)vis * W, baseHud + (size_t)vis * W,
             (size_t)(H - vis) * W * sizeof(uint16_t));
      for (int16_t dy = -3; dy <= 0; dy++) {
        int16_t row = vis + dy;
        if (row >= 0 && row < (int16_t)H) {
          uint16_t *r = dst + (size_t)row * W;
          uint16_t barCol = (dy >= -1) ? handleColSwap16 : 0;
          for (uint16_t x = 0; x < W; x++)
            r[x] = barCol;
        }
      }
    } else {
      const int16_t topH = (int16_t)H - vis;
      memcpy(dst, baseHud, (size_t)topH * W * sizeof(uint16_t));
      memcpy(dst + (size_t)topH * W, drawer,
             (size_t)vis * W * sizeof(uint16_t));
      for (int16_t dy = 0; dy < 4; dy++) {
        int16_t row = topH + dy;
        if (row >= 0 && row < (int16_t)H) {
          uint16_t *r = dst + (size_t)row * W;
          uint16_t barCol = (dy <= 1) ? handleColSwap16 : 0;
          for (uint16_t x = 0; x < W; x++)
            r[x] = barCol;
        }
      }
    }
  }

  // Differential vertical drawer composite directly into txBuf_.
  // When prevVisibleH >= 0, stationary baseHud rows stay untouched and
  // outDirtyMask marks only the strips intersecting moved/restored rows.
  static void compositeVertDrawerFast(uint16_t *dst, const uint16_t *baseHud,
                                      const uint16_t *drawer, int16_t visibleH,
                                      int16_t prevVisibleH, bool fromTop,
                                      uint16_t handleColSwap16,
                                      uint64_t &outDirtyMask) {
    if (!dst || !baseHud || !drawer) {
      outDirtyMask = 0ULL;
      return;
    }
    if (prevVisibleH < 0) {
      compositeVertDrawer(dst, baseHud, drawer, visibleH, fromTop,
                          handleColSwap16);
      outDirtyMask = ALL_STRIPS_MASK;
      return;
    }
    int16_t vis = constrain(visibleH, (int16_t)0, (int16_t)H);
    int16_t prevVis = constrain(prevVisibleH, (int16_t)0, (int16_t)H);
    if (vis == prevVis) {
      outDirtyMask = 0ULL;
      return;
    }
    int16_t rowMin = 0;
    int16_t rowMax = (int16_t)H - 1;

    if (fromTop) {
      rowMin = 0;
      rowMax = min((int16_t)(H - 1), (int16_t)max(vis, prevVis));
      if (vis <= 0) {
        memcpy(dst, baseHud, (size_t)(rowMax + 1) * W * sizeof(uint16_t));
      } else if (vis >= (int16_t)H) {
        memcpy(dst, drawer, FRAME_BYTES);
        rowMax = (int16_t)H - 1;
      } else {
        const int16_t srcStart = (int16_t)H - vis;
        memcpy(dst, drawer + (size_t)srcStart * W,
               (size_t)vis * W * sizeof(uint16_t));
        if (rowMax >= vis) {
          memcpy(dst + (size_t)vis * W, baseHud + (size_t)vis * W,
                 (size_t)(rowMax - vis + 1) * W * sizeof(uint16_t));
        }
        for (int16_t dy = -3; dy <= 0; dy++) {
          int16_t row = vis + dy;
          if (row >= 0 && row < (int16_t)H) {
            uint16_t *r = dst + (size_t)row * W;
            uint16_t barCol = (dy >= -1) ? handleColSwap16 : 0;
            for (uint16_t x = 0; x < W; x++)
              r[x] = barCol;
          }
        }
      }
    } else {
      const int16_t topH = (int16_t)H - vis;
      rowMin = max((int16_t)0, (int16_t)((int16_t)H - max(vis, prevVis) - 1));
      rowMax = (int16_t)H - 1;
      if (vis <= 0) {
        memcpy(dst + (size_t)rowMin * W, baseHud + (size_t)rowMin * W,
               (size_t)(H - rowMin) * W * sizeof(uint16_t));
      } else if (vis >= (int16_t)H) {
        memcpy(dst, drawer, FRAME_BYTES);
        rowMin = 0;
      } else {
        if (topH > rowMin) {
          memcpy(dst + (size_t)rowMin * W, baseHud + (size_t)rowMin * W,
                 (size_t)(topH - rowMin) * W * sizeof(uint16_t));
        }
        memcpy(dst + (size_t)topH * W, drawer,
               (size_t)vis * W * sizeof(uint16_t));
        for (int16_t dy = 0; dy < 4; dy++) {
          int16_t row = topH + dy;
          if (row >= 0 && row < (int16_t)H) {
            uint16_t *r = dst + (size_t)row * W;
            uint16_t barCol = (dy <= 1) ? handleColSwap16 : 0;
            for (uint16_t x = 0; x < W; x++)
              r[x] = barCol;
          }
        }
      }
    }

    const uint8_t s0 =
        (uint8_t)constrain((int)rowMin / STRIP_H, 0, (int)STRIP_COUNT - 1);
    const uint8_t s1 =
        (uint8_t)constrain((int)rowMax / STRIP_H, 0, (int)STRIP_COUNT - 1);
    uint64_t mask = 0ULL;
    for (uint8_t s = s0; s <= s1; s++)
      mask |= (1ULL << s);
    outDirtyMask = mask;
  }

  uint32_t lastTxUs() const { return lastTxUs_; }
  uint32_t lastCmpUs() const { return lastCmpUs_; }
  uint32_t lastWaitUs() const { return lastWaitUs_; }
  uint32_t lastTeWaitUs() const { return lastTeWaitUs_; }
  uint8_t lastDirtyStrips() const { return lastDirtyStrips_; }
  uint8_t spiClockMhz() const { return spiMhz_; }
  uint32_t teBlankCount() const { return teBlankCount_; }
  float teHz() const {
    uint32_t p = tePeriodUs_;
    return (p >= 10000U && p <= 25000U) ? (1000000.0f / (float)p) : 0.0f;
  }

private:
  friend void displayFastTeIsr(void *arg);
  DisplayFastEngine() = default;

  void releaseResources() {
    if (fastSpi_) {
      spi_bus_remove_device(fastSpi_);
      fastSpi_ = nullptr;
    }
    if (fastSpiLo_) {
      spi_bus_remove_device(fastSpiLo_);
      fastSpiLo_ = nullptr;
    }
    if (txStartSem_) {
      vSemaphoreDelete(txStartSem_);
      txStartSem_ = nullptr;
    }
    if (txDoneSem_) {
      vSemaphoreDelete(txDoneSem_);
      txDoneSem_ = nullptr;
    }
    if (txBuf_) {
      free(txBuf_);
      txBuf_ = nullptr;
    }
    if (snapA_) {
      free(snapA_);
      snapA_ = nullptr;
    }
    if (snapB_) {
      free(snapB_);
      snapB_ = nullptr;
    }
    if (dmaBuf_[0]) {
      free(dmaBuf_[0]);
      dmaBuf_[0] = nullptr;
    }
    if (dmaBuf_[1]) {
      free(dmaBuf_[1]);
      dmaBuf_[1] = nullptr;
    }
  }

  static void txTaskEntry(void *arg) {
    static_cast<DisplayFastEngine *>(arg)->txLoop();
  }

  void pushRunDma(uint8_t s0, uint8_t s1, bool firstPreloaded) {
    if (!firstPreloaded) {
      memcpy(dmaBuf_[0], txBuf_ + (size_t)s0 * STRIP_PIXELS, STRIP_BYTES);
    }
    if (!fastSpi_ && !fastSpiLo_) {
      for (uint8_t s = s0; s <= s1; s++) {
        const uint16_t y0 = (uint16_t)s * STRIP_H;
        const uint16_t y1 = y0 + STRIP_H - 1U;
        if (s > s0)
          memcpy(dmaBuf_[0], txBuf_ + (size_t)s * STRIP_PIXELS, STRIP_BYTES);
        amoled_->setAddrWindow(0, y0, W - 1, y1);
        amoled_->pushColorsDMA(dmaBuf_[0], STRIP_PIXELS);
      }
      return;
    }

    spi_device_handle_t spi =
        (fastSpiLo_ != nullptr &&
         (lastDirtyStrips_ <= LO_EMI_MAX_STRIPS || !fastSpi_))
            ? fastSpiLo_
            : fastSpi_;

    const uint16_t y0 = (uint16_t)s0 * STRIP_H;
    const uint16_t y1 = (uint16_t)(s1 + 1U) * STRIP_H - 1U;
    amoled_->setAddrWindow(0, y0, W - 1, y1);

    memset(trans_, 0, sizeof(trans_));
    uint8_t inFlight = 0;
    uint8_t slot = 0;
    const TickType_t kSpiWait = pdMS_TO_TICKS(100);

    digitalWrite(csPin_, LOW);
    trans_[0].base.flags = SPI_TRANS_MODE_QIO;
    trans_[0].base.cmd = 0x32;
    trans_[0].base.addr = 0x002C00;
    trans_[0].base.tx_buffer = dmaBuf_[0];
    trans_[0].base.length = (size_t)STRIP_PIXELS * 16U;
    if (spi_device_queue_trans(spi, &trans_[0].base, kSpiWait) == ESP_OK) {
      inFlight = 1;
    } else {
      digitalWrite(csPin_, HIGH);
      return;
    }

    for (uint8_t s = s0 + 1U; s <= s1; s++) {
      if (dmaBuf_[1] != nullptr) {
        slot ^= 1U;
        if (inFlight >= 2U) {
          spi_transaction_t *doneT = nullptr;
          if (spi_device_get_trans_result(spi, &doneT, kSpiWait) != ESP_OK)
            break;
          inFlight--;
        }
      } else {
        bool drainOk = true;
        while (inFlight > 0U) {
          spi_transaction_t *doneT = nullptr;
          if (spi_device_get_trans_result(spi, &doneT, kSpiWait) != ESP_OK) {
            drainOk = false;
            break;
          }
          inFlight--;
        }
        if (!drainOk)
          break;
        slot = 0U;
      }

      memcpy(dmaBuf_[slot], txBuf_ + (size_t)s * STRIP_PIXELS, STRIP_BYTES);
      memset(&trans_[slot], 0, sizeof(spi_transaction_ext_t));
      trans_[slot].base.flags = SPI_TRANS_MODE_QIO | SPI_TRANS_VARIABLE_CMD |
                                SPI_TRANS_VARIABLE_ADDR |
                                SPI_TRANS_VARIABLE_DUMMY;
      trans_[slot].command_bits = 0;
      trans_[slot].address_bits = 0;
      trans_[slot].dummy_bits = 0;
      trans_[slot].base.tx_buffer = dmaBuf_[slot];
      trans_[slot].base.length = (size_t)STRIP_PIXELS * 16U;
      if (spi_device_queue_trans(spi, &trans_[slot].base, kSpiWait) == ESP_OK) {
        inFlight++;
      } else {
        break;
      }
    }

    // Drain every queued DMA transaction before releasing CS or reusing
    // dmaBuf_/trans_ so SPI3 ISR can never touch freed/overwritten memory.
    while (inFlight > 0U) {
      spi_transaction_t *doneT = nullptr;
      esp_err_t err = spi_device_get_trans_result(spi, &doneT, portMAX_DELAY);
      if (err == ESP_OK) {
        inFlight--;
      } else if (err != ESP_ERR_TIMEOUT) {
        break;
      }
    }
    digitalWrite(csPin_, HIGH);
  }

  void txLoop() {
    for (;;) {
      xSemaphoreTake(txStartSem_, portMAX_DELAY);
      const uint8_t brt = pendingBrt_;
      const uint64_t dirty = pendingDirtyMask_;
      const bool deferBrtUntilAfterTx =
          ((curBrt_ == 0xFFFFU || curBrt_ == 0U) && dirty != 0ULL);
      if (!deferBrtUntilAfterTx && (uint16_t)brt != curBrt_) {
        curBrt_ = (uint16_t)brt;
        amoled_->setBrightness(brt);
      }
      if (dirty != 0ULL) {
        const uint8_t firstStrip = (uint8_t)__builtin_ctzll(dirty);
        // Pre-copy first dirty strip to internal DMA SRAM before TE edge wakes
        // us.
        memcpy(dmaBuf_[0], txBuf_ + (size_t)firstStrip * STRIP_PIXELS,
               STRIP_BYTES);

        const uint32_t nowUs = (uint32_t)micros();
        const uint32_t lastBlankSnap = teLastBlankUs_;
        const int32_t sinceSigned = (int32_t)(nowUs - lastBlankSnap);
        const uint32_t sinceBlank =
            (sinceSigned >= 0) ? (uint32_t)sinceSigned : 0U;
        const bool teAlive =
            (tePin_ >= 0 && teBlankCount_ >= 4U && sinceBlank < 80000UL);
        // Only wait for hardware TE VSync on large/full-screen updates and live
        // finger slides (>=24 strips) so normal partial HUD updates never stall
        // 16.7ms waiting for the next blanking edge.
        if (teAlive && lastDirtyStrips_ >= 24U) {
          if (sinceBlank > 1200U && sinceBlank < 22000U) {
            const uint32_t tTe0 = (uint32_t)micros();
            ulTaskNotifyTake(pdTRUE, 0);
            const uint32_t now2 = (uint32_t)micros();
            const uint32_t lastBlank2 = teLastBlankUs_;
            const int32_t since2 = (int32_t)(now2 - lastBlank2);
            if (since2 > 1200) {
              ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(19));
            }
            lastTeWaitUs_ = (uint32_t)micros() - tTe0;
          } else {
            lastTeWaitUs_ = 0;
          }
        } else {
          lastTeWaitUs_ = 0;
        }

        const uint32_t t0 = (uint32_t)micros();
        bool usedPreload = false;
        uint8_t s = firstStrip;
        while (s < STRIP_COUNT) {
          if ((dirty & (1ULL << s)) == 0ULL) {
            s++;
            continue;
          }
          uint8_t s1 = s;
          while ((uint8_t)(s1 + 1U) < STRIP_COUNT &&
                 (dirty & (1ULL << (s1 + 1U))) != 0ULL) {
            s1++;
          }
          const bool usePre = (!usedPreload && s == firstStrip);
          pushRunDma(s, s1, usePre);
          usedPreload = true;
          s = (uint8_t)(s1 + 1U);
        }
        lastTxUs_ = (uint32_t)micros() - t0;
      } else {
        lastTeWaitUs_ = 0;
        lastTxUs_ = 0;
      }
      if (deferBrtUntilAfterTx && (uint16_t)brt != curBrt_) {
        curBrt_ = (uint16_t)brt;
        amoled_->setBrightness(brt);
      }
      xSemaphoreGive(txDoneSem_);
    }
  }

  LilyGo_AMOLED *amoled_ = nullptr;
  int csPin_ = 11;
  int tePin_ = 18;
  bool teIsrAttached_ = false;
  uint8_t spiMhz_ = 0;
  spi_device_handle_t fastSpi_ = nullptr;   // 40 MHz (swipes / full frames)
  spi_device_handle_t fastSpiLo_ = nullptr; // 16 MHz (low-EMI partial strips)
  spi_transaction_ext_t trans_[2] = {};
  uint16_t *txBuf_ = nullptr;
  uint16_t *snapA_ = nullptr;
  uint16_t *snapB_ = nullptr;
  uint16_t *dmaBuf_[2] = {nullptr, nullptr};
  SemaphoreHandle_t txStartSem_ = nullptr;
  SemaphoreHandle_t txDoneSem_ = nullptr;
  TaskHandle_t txTaskHandle_ = nullptr;
  volatile uint64_t pendingDirtyMask_ = 0ULL;
  volatile uint8_t pendingBrt_ = 255;
  volatile uint16_t curBrt_ = 0xFFFFU;
  volatile uint32_t lastTxUs_ = 0;
  volatile uint32_t lastCmpUs_ = 0;
  volatile uint32_t lastWaitUs_ = 0;
  volatile uint32_t lastTeWaitUs_ = 0;
  volatile uint8_t lastDirtyStrips_ = 0;
  volatile uint32_t teLastRiseUs_ = 0;
  volatile uint32_t teLastFallUs_ = 0;
  volatile uint32_t teLastBlankUs_ = 0;
  volatile uint32_t teHighUs_ = 0;
  volatile uint32_t teLowUs_ = 16000U;
  volatile uint32_t tePeriodUs_ = 16667U;
  volatile uint32_t teBlankCount_ = 0;
  bool forceFullNext_ = true;
  bool ready_ = false;
};

#ifdef DISPLAY_FAST_IMPLEMENTATION
void IRAM_ATTR displayFastTeIsr(void *arg) {
  DisplayFastEngine *self = static_cast<DisplayFastEngine *>(arg);
  const uint32_t nowUs = (uint32_t)esp_timer_get_time();
  const int pin = self->tePin_;
  const int level =
      (pin >= 0 && pin < 32)
          ? (int)((REG_READ(GPIO_IN_REG) >> pin) & 1U)
          : ((pin >= 32 && pin < 54)
                 ? (int)((REG_READ(GPIO_IN1_REG) >> (pin - 32)) & 1U)
                 : 0);
  bool blankEnter = false;
  if (level != 0) {
    if (self->teLastFallUs_ != 0U) {
      const uint32_t lowDur = nowUs - self->teLastFallUs_;
      if (lowDur < 50000U)
        self->teLowUs_ = lowDur;
    }
    self->teLastRiseUs_ = nowUs;
    blankEnter = (self->teHighUs_ == 0U || self->teHighUs_ <= self->teLowUs_);
  } else {
    if (self->teLastRiseUs_ != 0U) {
      const uint32_t highDur = nowUs - self->teLastRiseUs_;
      if (highDur < 50000U)
        self->teHighUs_ = highDur;
    }
    self->teLastFallUs_ = nowUs;
    blankEnter = (self->teLowUs_ < self->teHighUs_);
  }
  if (blankEnter) {
    const uint32_t prevBlank = self->teLastBlankUs_;
    self->teLastBlankUs_ = nowUs;
    if (prevBlank != 0U) {
      const uint32_t p = nowUs - prevBlank;
      if (p >= 10000U && p <= 25000U)
        self->tePeriodUs_ = p;
    }
    self->teBlankCount_++;
    if (self->txTaskHandle_) {
      BaseType_t hpw = pdFALSE;
      vTaskNotifyGiveFromISR(self->txTaskHandle_, &hpw);
      if (hpw == pdTRUE)
        portYIELD_FROM_ISR();
    }
  }
}
#endif
