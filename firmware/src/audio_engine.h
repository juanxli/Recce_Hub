#pragma once

#include "codriver_soundbank.h"
#include "hud_types.h"
#include <Arduino.h>
#include <FS.h>
#include <LittleFS.h>
#include <SD.h>
#include <atomic>
#include <driver/gpio.h>
#include <driver/i2s.h>
#include <esp_heap_caps.h>
#include <math.h>

extern SemaphoreHandle_t xSdMutex;

enum AudioItemKind : uint8_t { AUDIO_ITEM_WAV = 0, AUDIO_ITEM_TONE = 1 };

struct AudioQueueItem {
  AudioItemKind kind;
  RallyCueId cueId;
  uint16_t freqHz;
  uint16_t durMs;
  uint8_t repeats;
  uint16_t gapMs;
  float vol;
  bool urgent;
  bool preemptPhone;
};

class AudioEngine {
public:
  static AudioEngine &instance() {
    static AudioEngine eng;
    return eng;
  }

  bool begin() {
    if (initialized_)
      return true;

    for (int i = 0; i <= 100; i++) {
      float p = (float)i * 0.01f;
      masterVolLut_[i] =
          (i == 0) ? 0
                   : (i == 100 ? 32768
                               : (int32_t)(powf(p, 1.25f) * 32768.0f + 0.5f));
    }

    qMutex_ = xSemaphoreCreateMutex();
    initSem_ = xSemaphoreCreateBinary();
    fileBuf_ = (uint8_t *)heap_caps_malloc(FILE_READ_BUF, MALLOC_CAP_INTERNAL |
                                                              MALLOC_CAP_8BIT);
    if (!fileBuf_)
      fileBuf_ = (uint8_t *)malloc(FILE_READ_BUF);
    rxBuf_ = (int32_t *)heap_caps_malloc(RX_FRAME_SAMPLES * 2 * sizeof(int32_t),
                                         MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA |
                                             MALLOC_CAP_8BIT);
    if (!rxBuf_)
      rxBuf_ =
          (int32_t *)heap_caps_malloc(RX_FRAME_SAMPLES * 2 * sizeof(int32_t),
                                      MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!rxBuf_)
      rxBuf_ = (int32_t *)malloc(RX_FRAME_SAMPLES * 2 * sizeof(int32_t));
    txChunk_ = (int32_t *)heap_caps_malloc(
        TX_CHUNK_SAMPLES * 2 * sizeof(int32_t),
        MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA | MALLOC_CAP_8BIT);
    if (!txChunk_)
      txChunk_ =
          (int32_t *)heap_caps_malloc(TX_CHUNK_SAMPLES * 2 * sizeof(int32_t),
                                      MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (!txChunk_)
      txChunk_ = (int32_t *)malloc(TX_CHUNK_SAMPLES * 2 * sizeof(int32_t));

    if (!qMutex_ || !initSem_ || !fileBuf_ || !rxBuf_ || !txChunk_) {
      releaseDriverResources();
      return false;
    }

    initOk_ = false;
    abortInit_.store(false, std::memory_order_release);
    initialized_ = true;
    BaseType_t taskOk = xTaskCreatePinnedToCore(taskEntry, "AudioPcmTask", 8192,
                                                this, 4, &taskHandle_, 0);
    if (taskOk != pdPASS) {
      initialized_ = false;
      taskHandle_ = nullptr;
      releaseDriverResources();
      return false;
    }
    const bool gotSem = (xSemaphoreTake(initSem_, pdMS_TO_TICKS(3000)) == pdTRUE);
    if (!gotSem) {
      // Do NOT free buffers/semaphores if AudioPcmTask is still starting up (avoids UAF)
      abortInit_.store(true, std::memory_order_release);
      initialized_ = false;
      return false;
    }
    vSemaphoreDelete(initSem_);
    initSem_ = nullptr;
    if (!initOk_) {
      initialized_ = false;
      taskHandle_ = nullptr;
      releaseDriverResources();
      return false;
    }
    return true;
  }

  bool isMutedOrSleeping() const {
    return (S.powerPhase == PHASE_SLEEP || S.audioMode == AUDIO_MUTED ||
            S.audioVolumePct == 0);
  }

  bool isPhoneBridgeRouted() const {
    return (S.copilotAudioOut == OUT_PHONE_BRIDGE &&
            S.phone.state == PHN_LINKED);
  }

  static uint8_t buildBridgeFlags(bool urgent, bool intoLink) {
    uint8_t f = 0;
    if (urgent)
      f |= 0x01;
    if (S.phone.routeMode == PHONE_HFP_CALL)
      f |= 0x02;
    if (intoLink)
      f |= 0x04;
    return f;
  }

  void stopAll() {
    stopReq_ = true;
    if (qMutex_ && xSemaphoreTake(qMutex_, pdMS_TO_TICKS(25)) == pdTRUE) {
      qHead_ = 0;
      qTail_ = 0;
      qCount_ = 0;
      S.audioQueueDepth = 0;
      xSemaphoreGive(qMutex_);
    }
    if (S.powerPhase != PHASE_SLEEP && isPhoneBridgeRouted()) {
      phoneStopFlags_.store(0, std::memory_order_relaxed);
      phoneStopPending_.store(true, std::memory_order_release);
    }
  }

  bool enqueueCue(RallyCueId cue, bool urgent = false) {
    if (!initialized_ || isMutedOrSleeping() || cue >= CUE_COUNT)
      return false;
    if (S.audioMode == AUDIO_BEEP_ONLY && !urgent)
      return false;

    AudioQueueItem item = {};
    item.kind = AUDIO_ITEM_WAV;
    item.cueId = cue;
    item.urgent = urgent;
    item.preemptPhone = urgent;
    item.vol = urgent ? 1.15f : 1.00f;
    return pushItem(item, urgent);
  }

  void enqueueCueChain(const RallyCueId *cues, size_t count,
                       bool urgent = false) {
    enqueueCueChainInternal(cues, count, urgent, true);
  }

  void enqueuePacenote(int distBeforeM, const char *dir, uint8_t grade,
                       const char *modsStr, bool isIntoLink = false,
                       bool isRedSev = false, bool allowFinish = true) {
    if (!initialized_ || isMutedOrSleeping())
      return;

    RallyCueId modCues[8];
    size_t modCount = 0;
    bool hasDanger = false;
    bool hasCaution = false;
    bool hasSquare = false;
    parsePacenoteModifierText(modsStr, modCues, 8, modCount, hasDanger,
                              hasCaution, hasSquare, allowFinish);

    if (S.audioMode == AUDIO_BEEP_ONLY) {
      if (hasDanger) {
        AudioQueueItem t = {AUDIO_ITEM_TONE, CUE_DANGER, 1480, 90, 2, 45,
                            0.55f,           true,       false};
        pushItem(t, true);
      }
      return;
    }

    static constexpr size_t MAX_CHAIN = 12;
    RallyCueId chain[MAX_CHAIN] = {};
    size_t n = 0;
    auto pushChain = [&](RallyCueId cid) {
      if (n < MAX_CHAIN && (n == 0 || chain[n - 1] != cid)) {
        chain[n++] = cid;
      }
    };

    // 1. Optional leading hazard (DANGER takes priority over CAUTION / RED
    // severity; speaks full note after warning)
    bool preemptedTone = false;
    if (hasDanger) {
      hudTriggerHazardFlash(true);
      if (S.audioMode != AUDIO_VOICE_ONLY) {
        AudioQueueItem t = {AUDIO_ITEM_TONE, CUE_DANGER, 1480, 90, 2, 45,
                            0.55f,           true,       false};
        preemptedTone = pushItem(t, true);
      }
      pushChain(CUE_DANGER);
    } else if (hasCaution || isRedSev) {
      hudTriggerHazardFlash(false);
      pushChain(CUE_CAUTION);
    }

    // 2. Leading distance callout (>= 30m, e.g. D_80) unless modifier already
    // starts with that distance
    RallyCueId distCue;
    if (distBeforeM >= 30 && cueFromDistanceMeters(distBeforeM, distCue)) {
      if (modCount == 0 || modCues[0] != distCue) {
        pushChain(distCue);
      }
    }

    // 3. Corner direction & grade (upgrading L/R -> SQR_L/SQR_R if SQUARE
    // tagged, skipping duplicate bare CREST)
    RallyCueId dirCue;
    if (cueFromGradeAndDir(dir, grade, dirCue)) {
      if (hasSquare) {
        if (dirCue <= CUE_R6)
          dirCue = CUE_SQR_R;
        else if (dirCue >= CUE_L1 && dirCue <= CUE_L6)
          dirCue = CUE_SQR_L;
      }
      bool skipCrest = false;
      if (dirCue == CUE_CREST) {
        for (size_t i = 0; i < modCount; i++) {
          if (modCues[i] == CUE_CREST || modCues[i] == CUE_OVER_CREST ||
              modCues[i] == CUE_OVER_JUMP) {
            skipCrest = true;
            break;
          }
        }
      }
      if (!skipCrest)
        pushChain(dirCue);
    }

    // 4. Remaining modifiers (excluding DANGER / CAUTION already spoken at
    // lead)
    for (size_t i = 0; i < modCount && n < MAX_CHAIN; i++) {
      if (modCues[i] != CUE_CAUTION && modCues[i] != CUE_DANGER) {
        pushChain(modCues[i]);
      }
    }

    // 5. Trailing INTO connector (avoid doubling INTO or tagging after an
    // explicit finish/inline corner call)
    if (isIntoLink && n > 0 && n < MAX_CHAIN) {
      RallyCueId tail = chain[n - 1];
      bool tailAlreadyEndsLink =
          (tail == CUE_INTO || tail == CUE_FINISH || tail == CUE_FLYING_FINISH);
      bool modEndedWithTurn = (modCount >= 2 &&
                               (modCues[modCount - 2] == CUE_INTO ||
                                modCues[modCount - 2] == CUE_AND) &&
                               tail <= CUE_CHICANE);
      if (!tailAlreadyEndsLink && !modEndedWithTurn) {
        pushChain(CUE_INTO);
      }
    }

    if (n > 0) {
      enqueueCueChainInternal(chain, n, hasDanger, !preemptedTone);
    }
  }

  void enqueueTone(uint16_t freqHz, uint16_t durMs, float vol = 0.45f,
                   uint8_t repeats = 1, uint16_t gapMs = 45,
                   bool urgent = false) {
    if (!initialized_ || isMutedOrSleeping() || freqHz == 0 || durMs == 0)
      return;
    if (S.audioMode == AUDIO_VOICE_ONLY && !urgent)
      return;

    AudioQueueItem item = {};
    item.kind = AUDIO_ITEM_TONE;
    item.freqHz = freqHz;
    item.durMs = durMs;
    item.repeats = repeats ? repeats : 1;
    item.gapMs = gapMs;
    item.vol = vol;
    item.urgent = urgent;
    pushItem(item, urgent);
  }

  void playCarHfpChime() {
    if (!initialized_ || isMutedOrSleeping() || S.audioMode == AUDIO_VOICE_ONLY)
      return;
    enqueueTone(660, 78, 0.42f, 1, 0, false);
    enqueueTone(880, 82, 0.45f, 1, 0, false);
  }

  void playCamShutterBeep(bool isStart) {
    if (!initialized_ || isMutedOrSleeping() || S.audioMode == AUDIO_VOICE_ONLY)
      return;
    enqueueTone(isStart ? 1046 : 880, 52, 0.42f, 1, 0, false);
    enqueueTone(isStart ? 1318 : 660, 58, 0.45f, 1, 0, false);
  }

  void playVolumePreviewBeep() {
    if (!initialized_ || isMutedOrSleeping() || S.audioMode == AUDIO_VOICE_ONLY)
      return;
    uint16_t freq =
        (uint16_t)(660 +
                   (uint16_t)constrain((int)S.audioVolumePct, 0, 100) * 6);
    enqueueTone(freq, 55, 0.42f, 1, 0, true);
  }

  // Immediate non-critical interrupt routines
  void triggerUrgentDanger() {
    hudTriggerHazardFlash(true);
    if (!initialized_ || isMutedOrSleeping())
      return;
    bool routed = isPhoneBridgeRouted();
    bool preemptedTone = false;
    if (S.audioMode != AUDIO_VOICE_ONLY) {
      AudioQueueItem t = {AUDIO_ITEM_TONE, CUE_DANGER, 1480, 90, 2, 45,
                          0.55f,           true,       false};
      preemptedTone = pushItem(t, true);
    }
    if (S.audioMode != AUDIO_BEEP_ONLY) {
      if (routed) {
        phoneStopFlags_.store(0x01, std::memory_order_relaxed);
        phoneStopPending_.store(true, std::memory_order_release);
      }
      AudioQueueItem v = {AUDIO_ITEM_WAV, CUE_DANGER, 0,   0, 1, 0,
                          1.15f,          true,       true};
      pushItem(v, !preemptedTone);
    }
  }

  void triggerUrgentRedlineBeats() {
    if (!initialized_ || isMutedOrSleeping() || S.audioMode == AUDIO_VOICE_ONLY)
      return;
    AudioQueueItem t = {AUDIO_ITEM_TONE, CUE_COUNT, 2750, 55, 3, 40,
                        0.55f,           true,      false};
    pushItem(t, true);
  }

  void triggerUrgentFalseStart() {
    if (!initialized_ || isMutedOrSleeping())
      return;
    bool routed = isPhoneBridgeRouted();
    bool preemptedTone = false;
    if (S.audioMode != AUDIO_VOICE_ONLY) {
      AudioQueueItem t = {AUDIO_ITEM_TONE, CUE_COUNT, 220,  420, 1, 0,
                          0.62f,           true,      false};
      preemptedTone = pushItem(t, true);
    }
    if (S.audioMode != AUDIO_BEEP_ONLY) {
      if (routed) {
        phoneStopFlags_.store(0x01, std::memory_order_relaxed);
        phoneStopPending_.store(true, std::memory_order_release);
      }
      AudioQueueItem v = {AUDIO_ITEM_WAV, CUE_DANGER, 0,   0, 1, 0,
                          1.15f,          true,       true};
      pushItem(v, !preemptedTone);
    }
  }

  bool isPlaying() const { return activePlaying_; }
  bool isInitialized() const { return initialized_; }
  bool isSleepParked() const {
    return sleepParked_.load(std::memory_order_acquire);
  }
  bool isAudioProbeDone() const {
    return audioProbeDone_.load(std::memory_order_acquire);
  }
  bool isMicHardwareOnline() const {
    return micOnline_.load(std::memory_order_acquire);
  }

private:
  struct WavHeaderInfo {
    uint16_t audioFormat;
    uint16_t numChannels;
    uint32_t sampleRate;
    uint16_t bitsPerSample;
    uint32_t dataOffset;
    uint32_t dataSize;
  };

  AudioEngine() = default;
  static constexpr size_t QUEUE_CAP = 40;
  static constexpr size_t FILE_READ_BUF = 1024;
  static constexpr size_t RX_FRAME_SAMPLES = 240;
  static constexpr size_t TX_CHUNK_SAMPLES = 240;

  bool initialized_ = false;
  volatile bool initOk_ = false;
  TaskHandle_t taskHandle_ = nullptr;
  SemaphoreHandle_t qMutex_ = nullptr;
  SemaphoreHandle_t initSem_ = nullptr;

  AudioQueueItem queue_[QUEUE_CAP] = {};
  size_t qHead_ = 0;
  size_t qTail_ = 0;
  size_t qCount_ = 0;

  volatile bool stopReq_ = false;
  volatile bool preemptReq_ = false;
  volatile bool activePlaying_ = false;
  volatile bool currentUrgent_ = false;
  std::atomic<bool> abortInit_{false};
  std::atomic<bool> sleepParked_{false};
  std::atomic<bool> phoneStopPending_{false};
  std::atomic<uint8_t> phoneStopFlags_{0};
  std::atomic<bool> micOnline_{false};
  std::atomic<bool> audioProbeDone_{false};
  uint32_t i2sStartMs_ = 0;
  uint8_t rxValidFrames_ = 0;
  uint8_t rxDeadFrames_ = 0;

  uint8_t *fileBuf_ = nullptr;
  int32_t *rxBuf_ = nullptr;
  int32_t *txChunk_ = nullptr;
  int16_t monoChunk_[TX_CHUNK_SAMPLES] = {};

  // Optional OPI PSRAM soundbank slab (~1.32 MB for all 69 16 kHz mono WAVs =
  // zero flash I/O while driving)
  bool psramAttempted_ = false;
  int16_t *psramSlab_ = nullptr;
  uint32_t psramOffSamples_[CUE_COUNT] = {};
  uint32_t psramSampleCount_[CUE_COUNT] = {};

  float spHpPrevX_ = 0.0f;
  float spHpPrevY_ = 0.0f;
  float micHpPrevX_ = 0.0f;
  float micHpPrevY_ = 0.0f;
  uint32_t micLastCooldownMs_ = 0;
  uint16_t micQuietFrames_ = 0;
  uint32_t txChunkCounter_ = 0;
  int32_t masterVolLut_[101] = {};

  bool installI2sOnCore0() {
    i2s_config_t i2s_cfg = {};
    i2s_cfg.mode = (i2s_mode_t)(I2S_MODE_MASTER | I2S_MODE_TX | I2S_MODE_RX);
    i2s_cfg.sample_rate = I2S_SHARED_SAMPLE_RATE; // 16000 Hz shared BCLK/LRCK
    i2s_cfg.bits_per_sample =
        I2S_BITS_PER_SAMPLE_32BIT; // 64*fs BCLK for INMP441 + MAX98357A
    i2s_cfg.channel_format = I2S_CHANNEL_FMT_RIGHT_LEFT;
    i2s_cfg.communication_format = I2S_COMM_FORMAT_STAND_I2S;
    i2s_cfg.intr_alloc_flags = ESP_INTR_FLAG_LEVEL2;
    i2s_cfg.dma_buf_count = 6;
    i2s_cfg.dma_buf_len = 240;
    i2s_cfg.use_apll = false; // ESP32-S3 has no APLL
    i2s_cfg.tx_desc_auto_clear = true;
    i2s_cfg.fixed_mclk = 0;

    i2s_pin_config_t pin_cfg = {};
    pin_cfg.mck_io_num = I2S_PIN_NO_CHANGE;
    pin_cfg.bck_io_num = PIN_I2S_BCLK;
    pin_cfg.ws_io_num = PIN_I2S_WS;
    pin_cfg.data_out_num = PIN_I2S_DOUT;
    pin_cfg.data_in_num = PIN_I2S_DIN;

    if (i2s_driver_install(I2S_NUM_0, &i2s_cfg, 0, nullptr) != ESP_OK) {
      return false;
    }
    if (i2s_set_pin(I2S_NUM_0, &pin_cfg) != ESP_OK) {
      i2s_driver_uninstall(I2S_NUM_0);
      return false;
    }
    gpio_set_pull_mode((gpio_num_t)PIN_I2S_DIN, GPIO_PULLDOWN_ONLY);
    i2s_zero_dma_buffer(I2S_NUM_0);
    i2sStartMs_ = millis();
    rxValidFrames_ = 0;
    rxDeadFrames_ = 0;
    micOnline_.store(false, std::memory_order_release);
    audioProbeDone_.store(false, std::memory_order_release);
    return true;
  }

  void releaseDriverResources() {
    if (fileBuf_) {
      free(fileBuf_);
      fileBuf_ = nullptr;
    }
    if (rxBuf_) {
      free(rxBuf_);
      rxBuf_ = nullptr;
    }
    if (txChunk_) {
      free(txChunk_);
      txChunk_ = nullptr;
    }
    if (initSem_) {
      vSemaphoreDelete(initSem_);
      initSem_ = nullptr;
    }
    if (qMutex_) {
      vSemaphoreDelete(qMutex_);
      qMutex_ = nullptr;
    }
  }

  uint16_t getQueueDepthLocked() {
    if (!qMutex_)
      return 0;
    uint16_t cnt = 0;
    if (xSemaphoreTake(qMutex_, pdMS_TO_TICKS(5)) == pdTRUE) {
      cnt = (uint16_t)qCount_;
      xSemaphoreGive(qMutex_);
    }
    return cnt;
  }

  bool shouldZeroDmaLocked() {
    if (!qMutex_)
      return true;
    bool zero = false;
    if (xSemaphoreTake(qMutex_, pdMS_TO_TICKS(5)) == pdTRUE) {
      zero = (qCount_ == 0 && !preemptReq_);
      xSemaphoreGive(qMutex_);
    }
    return zero;
  }

  void enqueueCueChainInternal(const RallyCueId *cues, size_t count,
                               bool urgent, bool preemptLocal) {
    if (!initialized_ || isMutedOrSleeping() || !cues || count == 0 ||
        S.audioMode == AUDIO_BEEP_ONLY)
      return;

    // Queue Phone Bridge packets via AudioPcmTask so Sensor200Hz/xDataMutex
    // stays non-blocking and BLE TX is paced
    if (!qMutex_ || xSemaphoreTake(qMutex_, pdMS_TO_TICKS(20)) != pdTRUE)
      return;
    bool cleared = false;
    if (urgent && preemptLocal) {
      qHead_ = 0;
      qTail_ = 0;
      qCount_ = 0;
      cleared = true;
    }
    size_t pushed = 0;
    for (size_t i = 0; i < count; i++) {
      if (cues[i] < CUE_COUNT && qCount_ < QUEUE_CAP) {
        AudioQueueItem item = {};
        item.kind = AUDIO_ITEM_WAV;
        item.cueId = cues[i];
        item.urgent = urgent;
        item.preemptPhone = (urgent && pushed == 0);
        item.vol = urgent ? 1.15f : 1.00f;
        queue_[qTail_] = item;
        qTail_ = (qTail_ + 1) % QUEUE_CAP;
        qCount_++;
        pushed++;
      }
    }
    if (cleared && pushed > 0) {
      currentUrgent_ = false;
      preemptReq_ = true;
    }
    S.audioQueueDepth = (uint16_t)qCount_;
    xSemaphoreGive(qMutex_);
  }

  bool pushItem(const AudioQueueItem &item, bool urgentPreempt) {
    if (!qMutex_)
      return false;
    if (xSemaphoreTake(qMutex_, pdMS_TO_TICKS(20)) != pdTRUE)
      return false;
    if (urgentPreempt) {
      qHead_ = 0;
      qTail_ = 0;
      qCount_ = 0;
      currentUrgent_ = false;
      preemptReq_ = true;
    }
    if (qCount_ >= QUEUE_CAP) {
      xSemaphoreGive(qMutex_);
      return false;
    }
    queue_[qTail_] = item;
    qTail_ = (qTail_ + 1) % QUEUE_CAP;
    qCount_++;
    S.audioQueueDepth = (uint16_t)qCount_;
    xSemaphoreGive(qMutex_);
    return true;
  }

  bool popItem(AudioQueueItem &out) {
    if (!qMutex_)
      return false;
    if (xSemaphoreTake(qMutex_, pdMS_TO_TICKS(10)) != pdTRUE)
      return false;
    if (qCount_ == 0) {
      S.audioQueueDepth = 0;
      xSemaphoreGive(qMutex_);
      return false;
    }
    out = queue_[qHead_];
    qHead_ = (qHead_ + 1) % QUEUE_CAP;
    qCount_--;
    S.audioQueueDepth = (uint16_t)qCount_;
    xSemaphoreGive(qMutex_);
    return true;
  }

  static uint16_t readLe16(const uint8_t *p) {
    return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
  }

  static uint32_t readLe32(const uint8_t *p) {
    return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) |
           ((uint32_t)p[3] << 24);
  }

  static int32_t volToQ15(float vol) {
    if (vol <= 0.0f)
      return 0;
    if (vol >= 1.5f)
      vol = 1.5f;
    return (int32_t)(vol * 32768.0f + 0.5f);
  }

  int32_t masterVolToQ15(uint8_t pct) const {
    if (pct == 0)
      return 0;
    if (pct >= 100)
      return 32768;
    return masterVolLut_[pct];
  }

  bool takeSdLockRetry() {
    if (!xSdMutex)
      return false;
    for (int attempt = 0; attempt < 3; attempt++) {
      if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(35)) == pdTRUE)
        return true;
      vTaskDelay(1);
    }
    return false;
  }

  bool openCueFile(RallyCueId cueId, File &f, bool &fromSd) {
    if (cueId >= CUE_COUNT)
      return false;
    const char *path = RALLY_CUE_FILES[cueId];
    fromSd = false;
    if (xSdMutex && !takeSdLockRetry())
      return false;
    if (S.littleFsOk && LittleFS.exists(path)) {
      f = LittleFS.open(path, "r");
    }
    if (!f && S.sdOk && SD.exists(path)) {
      f = SD.open(path, "r");
      fromSd = (bool)f;
    }
    if (xSdMutex)
      xSemaphoreGive(xSdMutex);
    return (bool)f;
  }

  void closeCueFile(File &f, bool /*fromSd*/) {
    if (!f)
      return;
    if (xSdMutex) {
      bool locked = false;
      for (int attempt = 0; attempt < 25; attempt++) {
        if (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
          locked = true;
          break;
        }
        if (S.powerPhase == PHASE_SLEEP && attempt >= 4)
          break;
        vTaskDelay(1);
      }
      if (locked) {
        f.close();
        xSemaphoreGive(xSdMutex);
        return;
      }
      // Fallback: close anyway if mutex stayed wedged during shutdown
      f.close();
      return;
    }
    f.close();
  }

  bool seekCueFile(File &f, bool /*fromSd*/, size_t pos) {
    if (!f)
      return false;
    if (xSdMutex && !takeSdLockRetry())
      return false;
    bool ok = f.seek(pos);
    if (xSdMutex)
      xSemaphoreGive(xSdMutex);
    return ok;
  }

  size_t sizeCueFile(File &f, bool /*fromSd*/) {
    if (!f)
      return 0;
    if (xSdMutex && !takeSdLockRetry())
      return 0;
    size_t sz = f.size();
    if (xSdMutex)
      xSemaphoreGive(xSdMutex);
    return sz;
  }

  int readCueFile(File &f, bool /*fromSd*/, uint8_t *dst, size_t len) {
    if (!f || !dst || len == 0)
      return 0;
    if (xSdMutex && !takeSdLockRetry())
      return 0;
    int n = f.available() ? (int)f.read(dst, len) : 0;
    if (xSdMutex)
      xSemaphoreGive(xSdMutex);
    return n;
  }

  int readCueFileExact(File &f, bool fromSd, uint8_t *dst, size_t len) {
    size_t total = 0;
    while (total < len) {
      int n = readCueFile(f, fromSd, dst + total, len - total);
      if (n <= 0)
        break;
      total += (size_t)n;
    }
    return (int)total;
  }

  bool parseWavHeader(File &f, bool fromSd, WavHeaderInfo &out) {
    out = {};
    if (!seekCueFile(f, fromSd, 0))
      return false;

    uint8_t riff[12];
    if (readCueFileExact(f, fromSd, riff, 12) != 12)
      return false;
    if (memcmp(riff, "RIFF", 4) != 0 || memcmp(riff + 8, "WAVE", 4) != 0)
      return false;

    size_t fileSize = sizeCueFile(f, fromSd);
    size_t pos = 12;
    bool foundFmt = false;
    bool foundData = false;

    for (int chunkIter = 0; chunkIter < 64 && pos + 8 <= fileSize;
         chunkIter++) {
      if (!seekCueFile(f, fromSd, pos))
        break;
      uint8_t chdr[8];
      if (readCueFileExact(f, fromSd, chdr, 8) != 8)
        break;
      uint32_t csize = readLe32(chdr + 4);
      size_t dataPos = pos + 8;

      if (memcmp(chdr, "fmt ", 4) == 0 && csize >= 16) {
        uint8_t fmtBuf[40] = {};
        size_t toRead = min((size_t)40, (size_t)csize);
        int fmtGot = readCueFileExact(f, fromSd, fmtBuf, toRead);
        if (fmtGot < 16)
          return false;
        uint16_t fmt = readLe16(fmtBuf + 0);
        out.numChannels = readLe16(fmtBuf + 2);
        out.sampleRate = readLe32(fmtBuf + 4);
        out.bitsPerSample = readLe16(fmtBuf + 14);
        if (fmt == 0xFFFE && fmtGot >= 26) {
          // WAVE_FORMAT_EXTENSIBLE -> resolve subFormat tag 1 (PCM)
          uint16_t subFmt = readLe16(fmtBuf + 24);
          fmt = (subFmt == 1) ? 1 : 0;
        }
        out.audioFormat = fmt;
        foundFmt = true;
      }
      size_t avail = (fileSize > dataPos) ? (fileSize - dataPos) : 0;
      if (memcmp(chdr, "data", 4) == 0) {
        out.dataOffset = (uint32_t)dataPos;
        out.dataSize = (uint32_t)min((size_t)csize, avail);
        foundData = true;
        if (foundFmt)
          break;
      }

      size_t clamped = min((size_t)csize, avail);
      size_t padded = clamped + (clamped & 1U);
      if (dataPos + padded <= pos || dataPos + padded > fileSize)
        break;
      pos = dataPos + padded;
    }

    if (!foundFmt || !foundData)
      return false;
    if (out.audioFormat != 1 || out.bitsPerSample != 16)
      return false;
    if (out.numChannels < 1 || out.numChannels > 2 || out.sampleRate < 8000 ||
        out.sampleRate > 96000 || out.dataSize < 2)
      return false;
    return seekCueFile(f, fromSd, out.dataOffset);
  }

  void preloadSoundbankToPsram() {
    if (psramAttempted_ || S.powerPhase == PHASE_SLEEP)
      return;
    psramAttempted_ = true;
    if (!psramFound())
      return;

    const size_t reservePsram = 512 * 1024;
    const size_t freePs = ESP.getFreePsram();
    if (freePs <= reservePsram + (64 * 1024)) {
      Serial.printf("[AudioEngine] PSRAM bank skipped (free %lu B)\n",
                    (unsigned long)freePs);
      return;
    }
    const size_t maxSlabBytes =
        min((size_t)(2 * 1024 * 1024), freePs - reservePsram);

    psramSlab_ = (int16_t *)ps_malloc(maxSlabBytes);
    if (!psramSlab_)
      return;

    // Drop priority temporarily during bulk flash preload so Core 0 IDLE/BLE/Sensor
    // tasks are never starved while reading ~1.3 MB of WAVs.
    const UBaseType_t origPrio = uxTaskPriorityGet(nullptr);
    vTaskPrioritySet(nullptr, 1);

    uint32_t sampleCursor = 0;
    uint8_t *slabBytes = reinterpret_cast<uint8_t *>(psramSlab_);
    size_t cachedCues = 0;

    for (size_t i = 0; i < CUE_COUNT; i++) {
      if (S.powerPhase == PHASE_SLEEP) {
        if (cachedCues == 0) {
          free(psramSlab_);
          psramSlab_ = nullptr;
        }
        vTaskPrioritySet(nullptr, origPrio);
        return;
      }
      vTaskDelay(1);
      File f;
      bool fromSd = false;
      if (!openCueFile((RallyCueId)i, f, fromSd))
        continue;
      WavHeaderInfo hdr;
      if (parseWavHeader(f, fromSd, hdr) && hdr.numChannels == 1 &&
          hdr.sampleRate == I2S_SHARED_SAMPLE_RATE && hdr.bitsPerSample == 16) {
        uint32_t bytesWant = hdr.dataSize & ~1U;
        size_t usedBytes = (size_t)sampleCursor * sizeof(int16_t);
        if (bytesWant >= 2 && usedBytes <= maxSlabBytes &&
            bytesWant <= (maxSlabBytes - usedBytes)) {
          uint32_t gotTotal = 0;
          while (gotTotal < bytesWant && S.powerPhase != PHASE_SLEEP) {
            size_t chunk = min<size_t>(4096U, bytesWant - gotTotal);
            int gotChunk = readCueFile(f, fromSd, slabBytes + usedBytes + gotTotal, chunk);
            if (gotChunk <= 0)
              break;
            gotTotal += (uint32_t)gotChunk;
            if (gotTotal < bytesWant)
              vTaskDelay(1);
          }
          uint32_t got = gotTotal & ~1U;
          if (got >= 2) {
            psramOffSamples_[i] = sampleCursor;
            psramSampleCount_[i] = got / sizeof(int16_t);
            sampleCursor += psramSampleCount_[i];
            cachedCues++;
          }
        }
      }
      closeCueFile(f, fromSd);
    }

    vTaskPrioritySet(nullptr, origPrio);

    if (cachedCues == 0 || sampleCursor == 0) {
      free(psramSlab_);
      psramSlab_ = nullptr;
      return;
    }

    size_t finalBytes = (size_t)sampleCursor * sizeof(int16_t);
    if (finalBytes < maxSlabBytes) {
      int16_t *shrunk = (int16_t *)heap_caps_realloc(
          psramSlab_, finalBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT);
      if (shrunk) {
        psramSlab_ = shrunk;
      }
    }

    Serial.printf("[AudioEngine] PSRAM WAV bank cached %u/%u clips (%lu KB, "
                  "free PSRAM %lu KB)\n",
                  (unsigned)cachedCues, (unsigned)CUE_COUNT,
                  (unsigned long)(finalBytes / 1024),
                  (unsigned long)(ESP.getFreePsram() / 1024));
  }

  void writeAllI2s(const int32_t *buf, size_t byteCount) {
    if (!buf || byteCount == 0)
      return;
    const uint8_t *p = reinterpret_cast<const uint8_t *>(buf);
    size_t rem = byteCount;
    uint8_t zeroStreak = 0;
    while (rem > 0 && !stopReq_ && !isMutedOrSleeping()) {
      size_t written = 0;
      esp_err_t err = i2s_write(I2S_NUM_0, p, rem, &written, pdMS_TO_TICKS(80));
      if (err != ESP_OK)
        break;
      if (written > 0) {
        p += written;
        rem -= written;
        zeroStreak = 0;
      } else {
        if (++zeroStreak >= 8)
          break;
        vTaskDelay(1);
      }
    }
  }

  void flushTrailingSilence() {
    if (!txChunk_)
      return;
    memset(txChunk_, 0, TX_CHUNK_SAMPLES * 2 * sizeof(int32_t));
    for (int b = 0; b < 6; b++) {
      writeAllI2s(txChunk_, TX_CHUNK_SAMPLES * 2 * sizeof(int32_t));
      if ((b & 3) == 3) {
        pollMicRx();
      }
    }
  }

  void writeStereoBlockQ15(const int16_t *mono, size_t count, int32_t gainQ15,
                           bool fadeIn = false, bool fadeOut = false,
                           bool isSpeech = false) {
    static constexpr size_t FADE_SAMPLES =
        48; // 3ms linear ramp @ 16kHz prevents edge pops
    if (fadeIn) {
      spHpPrevX_ = 0.0f;
      spHpPrevY_ = 0.0f;
    }
    const size_t inLen = (fadeIn && count > 0) ? min(FADE_SAMPLES, count) : 0;
    const size_t outLen = (fadeOut && count > 0) ? min(FADE_SAMPLES, count) : 0;
    size_t idx = 0;
    while (idx < count && !stopReq_ && !isMutedOrSleeping() &&
           !(preemptReq_ && !currentUrgent_)) {
      size_t n = min((size_t)TX_CHUNK_SAMPLES, count - idx);
      const int32_t masterQ15 = masterVolToQ15(S.audioVolumePct);
      const int32_t effGainQ15 =
          (int32_t)(((int64_t)gainQ15 * masterQ15) >> 15);
      if (effGainQ15 <= 0) {
        memset(txChunk_, 0, n * 2 * sizeof(int32_t));
      } else {
        for (size_t i = 0; i < n; i++) {
          size_t pos = idx + i;
          int32_t sampIn = (int32_t)mono[pos];
          if (isSpeech) {
            // 1st-order ~380Hz HPF @ 16kHz strips sub-bass excursion + 2.50x
            // speech loudness gain
            float x = (float)sampIn;
            float y = 0.860f * (spHpPrevY_ + x - spHpPrevX_);
            spHpPrevX_ = x;
            spHpPrevY_ = y;
            sampIn = (int32_t)lrintf(y * 2.50f);
          }
          int32_t scaled = (int32_t)(((int64_t)sampIn * effGainQ15) >> 15);
          if (inLen > 0 && pos < inLen) {
            scaled = (scaled * (int32_t)(pos + 1)) / (int32_t)inLen;
          }
          if (outLen > 0 && pos >= count - outLen) {
            scaled = (scaled * (int32_t)(count - pos)) / (int32_t)outLen;
          }
          // Smooth soft-knee limiter above 20000 prevents hard-clipping & 5V
          // brownout crackle
          int32_t mag = (scaled < 0) ? -scaled : scaled;
          if (mag > 20000) {
            int32_t ex = mag - 20000;
            int32_t comp =
                20000 + (int32_t)(((int64_t)9500 * ex) / (ex + 9500));
            scaled = (scaled < 0) ? -comp : comp;
          }
          if (scaled > 32767)
            scaled = 32767;
          else if (scaled < -32768)
            scaled = -32768;
          int32_t s32 = scaled << 16;
          txChunk_[2 * i] = s32;
          txChunk_[2 * i + 1] = s32;
        }
      }
      writeAllI2s(txChunk_, n * 2 * sizeof(int32_t));
      idx += n;
      if ((++txChunkCounter_ & 7U) == 0U) {
        pollMicRx();
      }
    }
  }

  void playToneItem(const AudioQueueItem &item) {
    size_t totalSamples = ((size_t)I2S_SHARED_SAMPLE_RATE * item.durMs) / 1000;
    size_t gapSamples = ((size_t)I2S_SHARED_SAMPLE_RATE * item.gapMs) / 1000;
    float phaseStep = (2.0f * (float)M_PI * (float)item.freqHz) /
                      (float)I2S_SHARED_SAMPLE_RATE;

    // 10ms attack / 12ms release @ 16kHz, clamped for short beeps
    const size_t attackSamples = min((size_t)160, totalSamples / 3);
    const size_t releaseSamples = min((size_t)192, totalSamples / 3);
    // Higher pure-tone headroom while relying on raised-cosine envelope +
    // soft-knee limiter
    const float toneScale = (item.freqHz < 400) ? 22000.0f : 26000.0f;

    for (uint8_t rep = 0;
         rep < item.repeats && !stopReq_ && !isMutedOrSleeping(); rep++) {
      float phase = 0.0f;
      size_t done = 0;
      while (done < totalSamples && !stopReq_ && !isMutedOrSleeping() &&
             !(preemptReq_ && !currentUrgent_)) {
        size_t n = min((size_t)TX_CHUNK_SAMPLES, totalSamples - done);
        for (size_t i = 0; i < n; i++) {
          size_t idx = done + i;
          float env = 1.0f;
          if (attackSamples > 0 && idx < attackSamples) {
            env =
                0.5f *
                (1.0f - cosf((float)M_PI * (float)idx / (float)attackSamples));
          } else if (releaseSamples > 0 &&
                     idx >= totalSamples - releaseSamples) {
            env = 0.5f *
                  (1.0f - cosf((float)M_PI * (float)(totalSamples - 1 - idx) /
                               (float)releaseSamples));
          }
          float wave = sinf(phase);
          // Add mild 3rd harmonic punch for foul buzzer (<400Hz)
          if (item.freqHz < 400) {
            wave = wave * 0.78f + sinf(phase * 3.0f) * 0.22f;
          }
          monoChunk_[i] = (int16_t)constrain(
              (int32_t)lrintf(wave * toneScale * item.vol * env),
              (int32_t)-32768, (int32_t)32767);
          phase += phaseStep;
          if (phase >= 2.0f * (float)M_PI)
            phase -= 2.0f * (float)M_PI;
        }
        writeStereoBlockQ15(monoChunk_, n, 32768);
        done += n;
      }
      if (rep + 1 < item.repeats && gapSamples > 0 && !stopReq_ &&
          !isMutedOrSleeping() && !(preemptReq_ && !currentUrgent_)) {
        static const int16_t kZeroChunk[TX_CHUNK_SAMPLES] = {0};
        size_t rem = gapSamples;
        while (rem > 0 && !stopReq_ && !isMutedOrSleeping() &&
               !(preemptReq_ && !currentUrgent_)) {
          size_t n = min((size_t)TX_CHUNK_SAMPLES, rem);
          writeStereoBlockQ15(kZeroChunk, n, 32768);
          rem -= n;
        }
      }
    }
  }

  void playWavStream(const AudioQueueItem &item) {
    if (item.cueId >= CUE_COUNT || !fileBuf_)
      return;
    File f;
    bool fromSd = false;
    if (!openCueFile(item.cueId, f, fromSd))
      return;

    WavHeaderInfo hdr;
    if (!parseWavHeader(f, fromSd, hdr)) {
      closeCueFile(f, fromSd);
      return;
    }

    const int32_t gainQ15 = volToQ15(item.vol);
    uint32_t remBytes = hdr.dataSize;
    const size_t frameBytes = (size_t)hdr.numChannels * 2;
    remBytes -= (remBytes % frameBytes);

    // Stateful resampler fields only used for non-16kHz / stereo external WAV
    // overrides
    uint8_t carry = 0;
    size_t monoOut = 0;
    uint8_t dec48Phase = 0;
    int16_t dec48Prev2 = 0, dec48Prev1 = 0;
    bool resHasPrev = false;
    int16_t resPrevS = 0;
    uint32_t resPhaseQ16 = 0;
    const uint32_t resStepQ16 =
        (uint32_t)(((uint64_t)hdr.sampleRate << 16) / I2S_SHARED_SAMPLE_RATE);
    if (resStepQ16 == 0) {
      closeCueFile(f, fromSd);
      return;
    }
    bool firstOut = true;

    while (remBytes > 0) {
      if (stopReq_ || isMutedOrSleeping() || (preemptReq_ && !currentUrgent_))
        break;

      size_t want = min(FILE_READ_BUF - carry, (size_t)remBytes);
      if (want == 0)
        break;
      int n = readCueFile(f, fromSd, fileBuf_ + carry, want);
      if (n <= 0)
        break;
      remBytes -= (uint32_t)n;
      bool isLastRead = (remBytes == 0);

      size_t avail = carry + (size_t)n;
      size_t frameCount = avail / frameBytes;
      size_t consumedBytes = frameCount * frameBytes;

      if (hdr.sampleRate == I2S_SHARED_SAMPLE_RATE && hdr.numChannels == 1) {
        // Native zero-CPU path: copy safe TX chunks and stream straight to I2S
        size_t sampleIdx = 0;
        while (sampleIdx < frameCount && !stopReq_ && !isMutedOrSleeping() &&
               !(preemptReq_ && !currentUrgent_)) {
          size_t batch = min((size_t)TX_CHUNK_SAMPLES, frameCount - sampleIdx);
          bool isLastBatch = isLastRead && (sampleIdx + batch >= frameCount);
          memcpy(monoChunk_, fileBuf_ + (sampleIdx * 2),
                 batch * sizeof(int16_t));
          writeStereoBlockQ15(monoChunk_, batch, gainQ15, firstOut, isLastBatch,
                              true);
          firstOut = false;
          sampleIdx += batch;
        }
      } else {
        for (size_t fi = 0;
             fi < frameCount && !stopReq_ && !isMutedOrSleeping() &&
             !(preemptReq_ && !currentUrgent_);
             fi++) {
          size_t boff = fi * frameBytes;
          int16_t m;
          if (hdr.numChannels == 2) {
            int16_t l = (int16_t)readLe16(fileBuf_ + boff);
            int16_t r = (int16_t)readLe16(fileBuf_ + boff + 2);
            m = (int16_t)(((int32_t)l + (int32_t)r) >> 1);
          } else {
            m = (int16_t)readLe16(fileBuf_ + boff);
          }

          if (hdr.sampleRate == I2S_SHARED_SAMPLE_RATE) {
            monoChunk_[monoOut++] = m;
            if (monoOut == TX_CHUNK_SAMPLES) {
              writeStereoBlockQ15(monoChunk_, monoOut, gainQ15, firstOut, false,
                                  true);
              firstOut = false;
              monoOut = 0;
            }
          } else if (hdr.sampleRate == 48000) {
            if (dec48Phase == 1) {
              int32_t acc = ((int32_t)dec48Prev2 + 2 * (int32_t)dec48Prev1 +
                             (int32_t)m) >>
                            2;
              monoChunk_[monoOut++] = (int16_t)acc;
              if (monoOut == TX_CHUNK_SAMPLES) {
                writeStereoBlockQ15(monoChunk_, monoOut, gainQ15, firstOut,
                                    false, true);
                firstOut = false;
                monoOut = 0;
              }
            }
            dec48Prev2 = dec48Prev1;
            dec48Prev1 = m;
            dec48Phase = (uint8_t)((dec48Phase + 1) % 3);
          } else {
            if (!resHasPrev) {
              resPrevS = m;
              resHasPrev = true;
            } else {
              while (resPhaseQ16 < 65536U && !stopReq_ &&
                     !isMutedOrSleeping() &&
                     !(preemptReq_ && !currentUrgent_)) {
                int32_t interp =
                    (int32_t)resPrevS +
                    (((int32_t)(m - resPrevS) * (int32_t)resPhaseQ16) >> 16);
                monoChunk_[monoOut++] = (int16_t)interp;
                if (monoOut == TX_CHUNK_SAMPLES) {
                  writeStereoBlockQ15(monoChunk_, monoOut, gainQ15, firstOut,
                                      false, true);
                  firstOut = false;
                  monoOut = 0;
                }
                resPhaseQ16 += resStepQ16;
              }
              resPhaseQ16 = (resPhaseQ16 >= 65536U) ? (resPhaseQ16 - 65536U) : 0U;
              resPrevS = m;
            }
          }
        }
      }

      carry = (uint8_t)(avail - consumedBytes);
      if (carry > 0) {
        memmove(fileBuf_, fileBuf_ + consumedBytes, carry);
      }
    }

    if (monoOut > 0 && !stopReq_ && !isMutedOrSleeping() &&
        !(preemptReq_ && !currentUrgent_)) {
      writeStereoBlockQ15(monoChunk_, monoOut, gainQ15, firstOut, true, true);
    }

    closeCueFile(f, fromSd);
  }

  void playWavItem(const AudioQueueItem &item) {
    if (item.cueId >= CUE_COUNT)
      return;
    if (psramSlab_ && psramSampleCount_[item.cueId] > 0) {
      writeStereoBlockQ15(psramSlab_ + psramOffSamples_[item.cueId],
                          psramSampleCount_[item.cueId], volToQ15(item.vol),
                          true, true, true);
      return;
    }
    playWavStream(item);
  }

  void pollMicRx() {
    if (!rxBuf_)
      return;
    size_t bytesRead = 0;
    for (int rxIter = 0;
         rxIter < 4 &&
         i2s_read(I2S_NUM_0, rxBuf_, RX_FRAME_SAMPLES * 2 * sizeof(int32_t),
                  &bytesRead, 0) == ESP_OK &&
         bytesRead > 0;
         rxIter++) {
      size_t frames = bytesRead / (2 * sizeof(int32_t));
      int32_t peak = 0;
      size_t railCount = 0;
      size_t active24 = 0;
      int32_t minRaw24 = 0x7FFFFF;
      int32_t maxRaw24 = -0x800000;
      for (size_t i = 0; i < frames; i++) {
        const int32_t raw24L = rxBuf_[2 * i] >> 8;
        const int32_t raw24R = rxBuf_[2 * i + 1] >> 8;
        const bool ok24L = (raw24L != 0 && raw24L != -1 && raw24L != 0x7FFFFF &&
                            raw24L != -0x800000);
        const bool ok24R = (raw24R != 0 && raw24R != -1 && raw24R != 0x7FFFFF &&
                            raw24R != -0x800000);
        if (ok24L || ok24R) {
          active24++;
          const int32_t v = ok24L ? raw24L : raw24R;
          if (v < minRaw24)
            minRaw24 = v;
          if (v > maxRaw24)
            maxRaw24 = v;
        }
        // INMP441 outputs 24-bit left-justified in 32-bit slot; shift top 16
        // bits
        int32_t l = rxBuf_[2 * i] >> 16;
        int32_t r = rxBuf_[2 * i + 1] >> 16;
        int32_t raw = (abs(l) >= abs(r)) ? l : r;
        if (raw == -1 || raw == 0 || raw == 32767 || raw == -32768)
          railCount++;
        float x = (float)raw;
        // 1st-order DC block filter (~25Hz HPF @ 16kHz)
        float y = x - micHpPrevX_ + 0.990f * micHpPrevY_;
        micHpPrevX_ = x;
        micHpPrevY_ = y;
        int32_t ay = (int32_t)fabsf(y);
        if (ay > peak)
          peak = ay;
      }
      const bool hasVariation = (active24 > 0 && minRaw24 != maxRaw24);
      if (active24 * 2 >= frames && hasVariation) {
        if (rxValidFrames_ < 8)
          rxValidFrames_++;
        rxDeadFrames_ = 0;
        if (rxValidFrames_ >= 2) {
          micOnline_.store(true, std::memory_order_release);
          audioProbeDone_.store(true, std::memory_order_release);
        }
      } else {
        if (rxDeadFrames_ < 20)
          rxDeadFrames_++;
        if (rxDeadFrames_ >= 6) {
          rxValidFrames_ = 0;
          micOnline_.store(false, std::memory_order_release);
        }
      }
      if (!audioProbeDone_.load(std::memory_order_relaxed) &&
          (millis() - i2sStartMs_) >= 300UL) {
        audioProbeDone_.store(true, std::memory_order_release);
      }
      bool floatingOrUnplugged = (railCount * 2 >= frames);
      float db = (peak > 32 && !floatingOrUnplugged)
                     ? (20.0f * log10f((float)peak / 32768.0f))
                     : -60.0f;
      if (db < -60.0f)
        db = -60.0f;
      if (db > 0.0f)
        db = 0.0f;
      portENTER_CRITICAL(&hudFastMux());
      S.micDbFs = db;
      portEXIT_CRITICAL(&hudFastMux());

      const int8_t clapCfgDb = g_granularCfg.micClapDbfs;
      const bool clapEn = (clapCfgDb < 0);
      const float clapThreshDb =
          clapEn ? (float)clapCfgDb : INMP441_CLAP_THRESH_DBFS;
      if (db < -22.0f) {
        if (micQuietFrames_ < 1000)
          micQuietFrames_++;
      } else if (clapEn && db < clapThreshDb) {
        if (micQuietFrames_ > 0)
          micQuietFrames_--;
      }

      uint32_t now = millis();
      if (clapEn && !floatingOrUnplugged && S.powerPhase != PHASE_SLEEP &&
          micQuietFrames_ >= 10 && db >= clapThreshDb &&
          (now - micLastCooldownMs_) >= 650) {
        micQuietFrames_ = 0;
        micLastCooldownMs_ = now;
        hudRecordClapSync(now);
        showHudToast("INMP441 CLAP SYNC!", COLOR_PURPLE, 900);
        hudNotifyCamEvent(CAM_EVT_CLAP);
      }
    }
  }

  static void taskEntry(void *arg) {
    static_cast<AudioEngine *>(arg)->taskLoop();
  }

  void flushPendingPhoneStop() {
    if (phoneStopPending_.exchange(false, std::memory_order_acq_rel)) {
      uint8_t fl = phoneStopFlags_.load(std::memory_order_relaxed);
      if (S.powerPhase != PHASE_SLEEP) {
        hudNotifyPhoneCue(3, CUE_COUNT, fl, 0);
      }
    }
  }

  void taskLoop() {
    initOk_ = installI2sOnCore0();
    if (initSem_)
      xSemaphoreGive(initSem_);
    if (!initOk_ || abortInit_.load(std::memory_order_acquire)) {
      if (initOk_) {
        i2s_stop(I2S_NUM_0);
        i2s_driver_uninstall(I2S_NUM_0);
      }
      taskHandle_ = nullptr;
      vTaskDelete(nullptr);
      return;
    }
    // Yield briefly on boot and probe I2S RX hardware presence before
    // preloading LittleFS/SD audio.
    for (int i = 0; i < 18 && S.powerPhase != PHASE_SLEEP; i++) {
      pollMicRx();
      if (i >= 9 && audioProbeDone_.load(std::memory_order_acquire))
        break;
      vTaskDelay(pdMS_TO_TICKS(20));
    }
    if ((millis() - i2sStartMs_) >= 300UL) {
      audioProbeDone_.store(true, std::memory_order_release);
    }
    preloadSoundbankToPsram();
    for (;;) {
      if (S.powerPhase == PHASE_SLEEP) {
        if (activePlaying_ || getQueueDepthLocked() > 0) {
          stopAll();
          activePlaying_ = false;
          currentUrgent_ = false;
        }
        i2s_zero_dma_buffer(I2S_NUM_0);
        i2s_stop(I2S_NUM_0);
        phoneStopPending_.store(false, std::memory_order_relaxed);
        sleepParked_.store(true, std::memory_order_release);
        for (;;) {
          vTaskDelay(pdMS_TO_TICKS(100));
        }
      }
      pollMicRx();
      flushPendingPhoneStop();

      if (S.audioMode == AUDIO_MUTED || S.audioVolumePct == 0) {
        if (activePlaying_ || getQueueDepthLocked() > 0) {
          stopAll();
          i2s_zero_dma_buffer(I2S_NUM_0);
          activePlaying_ = false;
          currentUrgent_ = false;
        }
        flushPendingPhoneStop();
        vTaskDelay(pdMS_TO_TICKS(25));
        continue;
      }

      if (stopReq_) {
        i2s_zero_dma_buffer(I2S_NUM_0);
        stopReq_ = false;
        if (qMutex_ && xSemaphoreTake(qMutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
          preemptReq_ = false;
          xSemaphoreGive(qMutex_);
        } else {
          preemptReq_ = false;
        }
        activePlaying_ = false;
        currentUrgent_ = false;
      }

      AudioQueueItem item;
      if (popItem(item)) {
        bool wasPreempt = false;
        if (qMutex_ && xSemaphoreTake(qMutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
          wasPreempt = preemptReq_;
          if (item.urgent && preemptReq_)
            preemptReq_ = false;
          xSemaphoreGive(qMutex_);
        } else if (item.urgent && preemptReq_) {
          preemptReq_ = false;
          wasPreempt = true;
        }
        if (isMutedOrSleeping() || (wasPreempt && !item.urgent)) {
          // Discard stale normal item raced during preempt or mute/sleep
          continue;
        }
        if (wasPreempt && item.urgent && !activePlaying_) {
          i2s_zero_dma_buffer(I2S_NUM_0);
        }
        if (item.kind == AUDIO_ITEM_WAV && isPhoneBridgeRouted()) {
          bool isInto = (item.cueId == CUE_INTO);
          hudNotifyPhoneCue(1, (uint8_t)item.cueId,
                            buildBridgeFlags(item.preemptPhone, isInto), 0);
          vTaskDelay(pdMS_TO_TICKS(28)); // Pace BLE GATT notifications
          continue;
        }
        activePlaying_ = true;
        currentUrgent_ = item.urgent;

        if (item.kind == AUDIO_ITEM_TONE) {
          playToneItem(item);
        } else {
          playWavItem(item);
        }

        // Drain trailing DMA buffers with silence instead of wiping active
        // audio mid-waveform
        if (shouldZeroDmaLocked()) {
          flushTrailingSilence();
          activePlaying_ = false;
          currentUrgent_ = false;
        }
      } else {
        vTaskDelay(pdMS_TO_TICKS(6));
      }
    }
  }
};