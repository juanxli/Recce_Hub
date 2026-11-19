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
#include <string.h>

// Forward declaration for non-member IRAM ISR (avoids Xtensa GCC 8.4 inline COMDAT l32r bug)
void IRAM_ATTR displayFastTeIsr(void *arg);

// ============================================================================
// HIGH-FPS TE-SYNCHRONIZED ASYNC QSPI PING-PONG DMA ENGINE (600x450)
// - Eliminates 50ms+ PSRAM polling transfers in LilyGo_AMOLED::pushColors()
// - Diffs 18-row strips against last TX frame and coalesces contiguous runs
//   into ONE setAddrWindow() + continuous CS-LOW ping-pong QSPI DMA stream
// - Syncs multi-strip pushes to RM690B0 hardware TE (GPIO 18) to stop tearing
//   and 18px staircase/sawtooth artifacts during live finger slides
// ============================================================================
class DisplayFastEngine {
public:
  static constexpr uint16_t W = 600;
  static constexpr uint16_t H = 450;
  static constexpr uint16_t STRIP_H = 18; // Even divisor of 450 -> RM690B0 safe
  static constexpr uint8_t STRIP_COUNT = H / STRIP_H; // 25 strips
  static constexpr uint32_t STRIP_PIXELS = (uint32_t)W * STRIP_H; // 10800 px <= 16384
  static constexpr size_t STRIP_BYTES = (size_t)STRIP_PIXELS * sizeof(uint16_t); // 21600 B
  static constexpr size_t FRAME_BYTES = (size_t)W * H * sizeof(uint16_t); // 540000 B

  static DisplayFastEngine &instance() {
    static DisplayFastEngine inst;
    return inst;
  }

  bool begin(LilyGo_AMOLED *amoledPtr, int csPin, int tePin = 18) {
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

    if (!txBuf_ || !dmaBuf_[0])
      return false;

    memset(txBuf_, 0, FRAME_BYTES);

    // Prefer 80MHz write-only half-duplex QSPI (~13.5ms full 600x450 frame < 16.6ms VSync),
    // falling back cleanly to 40MHz if host clock/driver rejects 80MHz.
    fastSpi_ = nullptr;
    spiMhz_ = 0;
    {
      spi_device_interface_config_t devcfg = {};
      devcfg.command_bits = 8;
      devcfg.address_bits = 24;
      devcfg.mode = SPI_MODE0;
      devcfg.clock_speed_hz = 80000000;
      devcfg.spics_io_num = -1;
      devcfg.flags = SPI_DEVICE_HALFDUPLEX | SPI_DEVICE_NO_DUMMY;
      devcfg.queue_size = 4;
      if (spi_bus_add_device(SPI3_HOST, &devcfg, &fastSpi_) == ESP_OK) {
        spiMhz_ = 80;
      } else {
        devcfg.clock_speed_hz = 40000000;
        devcfg.flags = SPI_DEVICE_HALFDUPLEX;
        if (spi_bus_add_device(SPI3_HOST, &devcfg, &fastSpi_) == ESP_OK) {
          spiMhz_ = 40;
        } else {
          fastSpi_ = nullptr;
        }
      }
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

    if (tePin_ >= 0 && !teIsrAttached_) {
      pinMode(tePin_, INPUT);
      attachInterruptArg(digitalPinToInterrupt(tePin_), displayFastTeIsr, this,
                         CHANGE);
      teIsrAttached_ = true;
    }

    forceFullNext_ = true;
    ready_ = (txTaskHandle_ != nullptr);
    Serial.printf("[DISP] FastEngine QSPI=%uMHz pingpong=%d tePin=%d\n",
                  (unsigned)spiMhz_, (dmaBuf_[1] != nullptr) ? 1 : 0, tePin_);
    return ready_;
  }

  bool isReady() const { return ready_; }
  uint16_t *snapA() { return snapA_; }
  uint16_t *snapB() { return snapB_; }

  void requestFullRefresh() { forceFullNext_ = true; }

  void waitIdle() {
    if (!ready_ || !txDoneSem_)
      return;
    if (xSemaphoreTake(txDoneSem_, pdMS_TO_TICKS(500)) == pdTRUE) {
      xSemaphoreGive(txDoneSem_);
    }
  }

  // Wait for previous async QSPI push, diff 18-row strips vs last pushed frame,
  // copy changed strips to txBuf_, and start asynchronous DMA TX.
  void submitFrame(const uint16_t *srcBuf, uint8_t targetBrightness) {
    if (!srcBuf || !amoled_)
      return;
    if (!ready_) {
      if (targetBrightness != curBrt_) {
        curBrt_ = targetBrightness;
        amoled_->setBrightness(targetBrightness);
      }
      amoled_->pushColors(0, 0, W, H, const_cast<uint16_t *>(srcBuf));
      return;
    }

    uint32_t tWait0 = micros();
    xSemaphoreTake(txDoneSem_, portMAX_DELAY);
    lastWaitUs_ = micros() - tWait0;

    uint32_t tCmp0 = micros();
    uint32_t dirty = 0;
    const bool forceFull = forceFullNext_;
    forceFullNext_ = false;
    for (uint8_t s = 0; s < STRIP_COUNT; s++) {
      const size_t pxOff = (size_t)s * STRIP_PIXELS;
      const uint16_t *src = srcBuf + pxOff;
      uint16_t *dst = txBuf_ + pxOff;
      bool changed = forceFull || (memcmp(src, dst, STRIP_BYTES) != 0);
      if (changed) {
        memcpy(dst, src, STRIP_BYTES);
        dirty |= (1UL << s);
      }
    }
    lastCmpUs_ = micros() - tCmp0;

    pendingDirtyMask_ = dirty;
    pendingBrt_ = targetBrightness;
    lastDirtyStrips_ = __builtin_popcount(dirty);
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
  // modeTopDown == true: drawer slides down from top (y=0..offsetY-1 shows bottom of drawer)
  // modeTopDown == false: drawer slides up from bottom (y=450-offsetY..449 shows top of drawer)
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
      memcpy(dst, drawer + (size_t)srcStart * W, (size_t)vis * W * sizeof(uint16_t));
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

  static void txTaskEntry(void *arg) {
    static_cast<DisplayFastEngine *>(arg)->txLoop();
  }

  void pushRunDma(uint8_t s0, uint8_t s1, bool firstPreloaded) {
    if (!firstPreloaded) {
      memcpy(dmaBuf_[0], txBuf_ + (size_t)s0 * STRIP_PIXELS, STRIP_BYTES);
    }
    if (!fastSpi_) {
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

    const uint16_t y0 = (uint16_t)s0 * STRIP_H;
    const uint16_t y1 = (uint16_t)(s1 + 1U) * STRIP_H - 1U;
    amoled_->setAddrWindow(0, y0, W - 1, y1);

    spi_transaction_ext_t trans[2] = {};
    uint8_t inFlight = 0;
    uint8_t slot = 0;

    digitalWrite(csPin_, LOW);
    trans[0].base.flags = SPI_TRANS_MODE_QIO;
    trans[0].base.cmd = 0x32;
    trans[0].base.addr = 0x002C00;
    trans[0].base.tx_buffer = dmaBuf_[0];
    trans[0].base.length = (size_t)STRIP_PIXELS * 16U;
    if (spi_device_queue_trans(fastSpi_, &trans[0].base, portMAX_DELAY) ==
        ESP_OK) {
      inFlight = 1;
    }

    for (uint8_t s = s0 + 1U; s <= s1; s++) {
      if (dmaBuf_[1] != nullptr) {
        slot ^= 1U;
        if (inFlight >= 2U) {
          spi_transaction_t *doneT = nullptr;
          spi_device_get_trans_result(fastSpi_, &doneT, portMAX_DELAY);
          inFlight--;
        }
      } else {
        while (inFlight > 0U) {
          spi_transaction_t *doneT = nullptr;
          spi_device_get_trans_result(fastSpi_, &doneT, portMAX_DELAY);
          inFlight--;
        }
        slot = 0U;
      }

      memcpy(dmaBuf_[slot], txBuf_ + (size_t)s * STRIP_PIXELS, STRIP_BYTES);
      memset(&trans[slot], 0, sizeof(spi_transaction_ext_t));
      trans[slot].base.flags = SPI_TRANS_MODE_QIO | SPI_TRANS_VARIABLE_CMD |
                               SPI_TRANS_VARIABLE_ADDR |
                               SPI_TRANS_VARIABLE_DUMMY;
      trans[slot].command_bits = 0;
      trans[slot].address_bits = 0;
      trans[slot].dummy_bits = 0;
      trans[slot].base.tx_buffer = dmaBuf_[slot];
      trans[slot].base.length = (size_t)STRIP_PIXELS * 16U;
      if (spi_device_queue_trans(fastSpi_, &trans[slot].base, portMAX_DELAY) ==
          ESP_OK) {
        inFlight++;
      }
    }

    while (inFlight > 0U) {
      spi_transaction_t *doneT = nullptr;
      spi_device_get_trans_result(fastSpi_, &doneT, portMAX_DELAY);
      inFlight--;
    }
    digitalWrite(csPin_, HIGH);
  }

  void txLoop() {
    for (;;) {
      xSemaphoreTake(txStartSem_, portMAX_DELAY);
      const uint8_t brt = pendingBrt_;
      if (brt != curBrt_) {
        curBrt_ = brt;
        amoled_->setBrightness(brt);
      }
      const uint32_t dirty = pendingDirtyMask_;
      if (dirty != 0U) {
        const uint8_t firstStrip = (uint8_t)__builtin_ctz(dirty);
        // Pre-copy first dirty strip to internal DMA SRAM before TE edge wakes us.
        memcpy(dmaBuf_[0], txBuf_ + (size_t)firstStrip * STRIP_PIXELS,
               STRIP_BYTES);

        const uint32_t nowUs = (uint32_t)micros();
        const bool teAlive =
            (tePin_ >= 0 && teBlankCount_ >= 4U &&
             (uint32_t)(nowUs - teLastBlankUs_) < 80000UL);
        if (teAlive && lastDirtyStrips_ >= 2U) {
          const uint32_t sinceBlank = nowUs - teLastBlankUs_;
          if (sinceBlank > 1200U && sinceBlank < 22000U) {
            const uint32_t tTe0 = (uint32_t)micros();
            ulTaskNotifyTake(pdTRUE, 0);
            if ((uint32_t)(micros() - teLastBlankUs_) > 1200U) {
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
          if ((dirty & (1UL << s)) == 0U) {
            s++;
            continue;
          }
          uint8_t s1 = s;
          while ((uint8_t)(s1 + 1U) < STRIP_COUNT &&
                 (dirty & (1UL << (s1 + 1U))) != 0U) {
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
      xSemaphoreGive(txDoneSem_);
    }
  }

  LilyGo_AMOLED *amoled_ = nullptr;
  int csPin_ = 11;
  int tePin_ = 18;
  bool teIsrAttached_ = false;
  uint8_t spiMhz_ = 0;
  spi_device_handle_t fastSpi_ = nullptr;
  uint16_t *txBuf_ = nullptr;
  uint16_t *snapA_ = nullptr;
  uint16_t *snapB_ = nullptr;
  uint16_t *dmaBuf_[2] = {nullptr, nullptr};
  SemaphoreHandle_t txStartSem_ = nullptr;
  SemaphoreHandle_t txDoneSem_ = nullptr;
  TaskHandle_t txTaskHandle_ = nullptr;
  volatile uint32_t pendingDirtyMask_ = 0;
  volatile uint8_t pendingBrt_ = 255;
  volatile uint8_t curBrt_ = 255;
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

void IRAM_ATTR displayFastTeIsr(void *arg) {
  DisplayFastEngine *self = static_cast<DisplayFastEngine *>(arg);
  const uint32_t nowUs = (uint32_t)esp_timer_get_time();
  const int level = gpio_get_level((gpio_num_t)self->tePin_);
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
