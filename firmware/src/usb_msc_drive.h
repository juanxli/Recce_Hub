#pragma once

#include <Arduino.h>
#include <FS.h>
#include <LittleFS.h>
#include <esp_task_wdt.h>
#include <atomic>
#include "hud_types.h"
#include "modes/recce_engine.h"
#include "modes/track_session.h"

#if !ARDUINO_USB_MODE
#include <USB.h>
#include <USBMSC.h>
#include "esp32-hal-tinyusb.h"
#endif

// ============================================================================
// HUD USB MASS STORAGE DRIVE ("RECCE_HUD")
// Exposes internal LittleFS saved data (laps, telemetry logs, recce notes,
// roadbook HTML/TXT/CSV, driver profiles, config) as a plug-and-play FAT16
// USB flash drive when connected to any PC / Mac / phone via USB-C.
//
// Architecture:
// - 1:1 backed 2.50 MB FAT16 volume (5,120 sectors x 512 B, 1 sector/cluster =
//   5,047 data clusters >= 4085 so Windows fastfat.sys / macOS / Linux mount
//   it strictly as 16-bit FAT16 without ever overflowing the PSRAM backing).
// - TinyUSB SCSI READ10/WRITE10 callbacks execute in <3 us via pure memcpy
//   without ever touching LittleFS or blocking the priority-24 usbd task.
// ============================================================================

class HudUsbDrive {
public:
    static constexpr uint32_t PSRAM_SECTORS       = 5120;  // 2.50 MB physical PSRAM backing window
    static constexpr uint32_t TOTAL_SECTORS       = PSRAM_SECTORS; // 2.50 MB logical FAT16 volume (1:1 backed)
    static constexpr uint16_t SECTOR_SIZE         = 512;
    static constexpr uint8_t  SECTORS_PER_CLUSTER = 1;     // 512 B / cluster (5,047 data clusters -> valid FAT16)
    static constexpr uint16_t CLUSTER_BYTES       = SECTOR_SIZE * SECTORS_PER_CLUSTER;
    static constexpr uint16_t RESERVED_SECTORS    = 1;     // LBA 0 = Boot Sector
    static constexpr uint8_t  NUM_FATS            = 2;
    static constexpr uint16_t SECTORS_PER_FAT     = 20;    // 20 sectors/FAT = 5,120 FAT16 entries (>= 5,049 needed)
    static constexpr uint16_t ROOT_DIR_ENTRIES    = 512;   // 32 sectors (LBA 41..72)
    static constexpr uint16_t ROOT_DIR_SECTORS    = (ROOT_DIR_ENTRIES * 32) / SECTOR_SIZE;
    static constexpr uint16_t FAT1_LBA            = RESERVED_SECTORS;                     // LBA 1
    static constexpr uint16_t FAT2_LBA            = FAT1_LBA + SECTORS_PER_FAT;           // LBA 21
    static constexpr uint16_t ROOT_DIR_LBA        = FAT2_LBA + SECTORS_PER_FAT;           // LBA 41
    static constexpr uint16_t FIRST_DATA_LBA      = ROOT_DIR_LBA + ROOT_DIR_SECTORS;      // LBA 73
    static constexpr uint32_t PSRAM_BYTES         = PSRAM_SECTORS * SECTOR_SIZE;
    static constexpr uint16_t MAX_PSRAM_CLUSTERS  = (uint16_t)((PSRAM_SECTORS - FIRST_DATA_LBA) / SECTORS_PER_CLUSTER); // 5047

    static_assert(TOTAL_SECTORS == PSRAM_SECTORS, "Logical FAT16 volume must match PSRAM backing");
    static_assert(MAX_PSRAM_CLUSTERS >= 4085 && MAX_PSRAM_CLUSTERS < 65525, "FAT16 requires 4085..65524 clusters");
    static_assert((uint32_t)SECTORS_PER_FAT * (SECTOR_SIZE / 2U) >= (uint32_t)MAX_PSRAM_CLUSTERS + 2U, "FAT16 table too small");

    static HudUsbDrive& instance() {
        static HudUsbDrive inst;
        return inst;
    }

    // Pre-registers TinyUSB MSC LUN descriptor before app_main() calls USB.begin()
    void preInitRegisterUsb() {
#if !ARDUINO_USB_MODE
        if (preInitDone_) return;
        preInitDone_ = true;
        msc_.vendorID("RECCE");
        msc_.productID("HUD DATA DRIVE");
        msc_.productRevision("1.0");
        msc_.onStartStop(&HudUsbDrive::onStartStopCb);
        msc_.onRead(&HudUsbDrive::onReadCb);
        msc_.onWrite(&HudUsbDrive::onWriteCb);
        msc_.mediaPresent(false);
        msc_.begin(TOTAL_SECTORS, SECTOR_SIZE);
#endif
    }

    void begin() {
        preInitRegisterUsb();
        if (!diskBuf_) {
            diskBuf_ = (uint8_t*)ps_malloc(PSRAM_BYTES);
        }
        if (!diskBuf_) {
            Serial.println("[USB-MSC] PSRAM allocation for USB drive failed!");
            return;
        }
        requestRefresh(false);
        Serial.println("[USB-MSC] RECCE_HUD FAT16 USB drive queued for background build");
    }

    void requestRefresh(bool remountPulse = false, uint32_t delayMs = 0) {
        if (remountPulse) {
            pendingRemountPulse_ = true;
        }
        refreshReqMs_ = millis();
        refreshDelayMs_ = delayMs;
        pendingRefresh_ = true;
    }

    static bool isBusyDriving() {
        return (S.runState == STATE_RUNNING ||
                S.runState == STATE_STAGING_COUNTDOWN ||
                S.speedKph > 10.0f);
    }

    void processPending() {
        if (!diskBuf_) return;
        if (pendingRefresh_) {
            if (isBusyDriving()) return;
            if (refreshDelayMs_ > 0 && (millis() - refreshReqMs_) < refreshDelayMs_) {
                return;
            }
            bool pulse = pendingRemountPulse_;
            pendingRefresh_ = false;
            pendingRemountPulse_ = false;
            refreshDelayMs_ = 0;
            rebuildFromLittleFs(pulse);
            return;
        }
        if (hostWriteDirty_ && !isBusyDriving() && (millis() - lastHostWriteMs_) >= 1500UL) {
            hostWriteDirty_ = false;
            scanHostWrittenTracks();
        }
    }

    uint16_t exportedFileCount() const { return exportedFileCount_; }
    uint32_t exportedBytes() const { return usedBytes_; }
    uint8_t rebuildStage() const { return rebuildStage_; }
    bool hasPendingRefresh() const { return pendingRefresh_; }

    void rebuildFromLittleFs(bool remountPulse) {
        (void)remountPulse;
        if (!diskBuf_ || S.powerPhase == PHASE_SLEEP) return;
        if (isBusyDriving()) {
            requestRefresh(true);
            return;
        }
        rebuildStage_ = 1;

        // Flush any buffered telemetry records in RAM to LittleFS before
        // snapshotting /logs/* into the FAT16 virtual USB drive.
        if (S.littleFsOk) {
            TelemetryLogger::instance().flushPending();
            if (RecceEngine::instance().getNoteCount() > 0 &&
                RecceEngine::instance().isUnsavedDirty()) {
                RecceEngine::instance().exportAllFormatsToSd();
            }
        }

        rebuildStage_ = 2;
        mediaAllowed_.store(false, std::memory_order_release);
#if !ARDUINO_USB_MODE
        // Always pulse MSC media offline on rebuild so Windows/macOS observe
        // NOT_READY and invalidate cached FAT1/directory/cluster state on remount.
        msc_.mediaPresent(false);
#endif
        // Wait briefly for any in-flight TinyUSB prio-24 SCSI read/write callback to finish
        for (int w = 0; w < 25 && mscIoInFlight_.load(std::memory_order_acquire) > 0; w++) {
            vTaskDelay(pdMS_TO_TICKS(2));
        }
        // Hold NOT_READY across at least one Windows 1 Hz TEST_UNIT_READY poll
        // so fastfat.sys drops its cached directory/FAT tables cleanly.
        for (int w = 0; w < 12 && S.powerPhase != PHASE_SLEEP; w++) {
            feedWdtSafe();
            vTaskDelay(pdMS_TO_TICKS(100));
        }
        if (S.powerPhase == PHASE_SLEEP) {
            rebuildStage_ = 0;
            return;
        }

        // Process any pending host-written tracks BEFORE acquiring xSdMutex or
        // formatting FAT16 (scanHostWrittenTracks acquires non-recursive xSdMutex
        // via importCustomTrackJson / importNotesFromTrackJson).
        if (formatted_ && hostWriteDirty_ && S.powerPhase != PHASE_SLEEP) {
            hostWriteDirty_ = false;
            scanHostWrittenTracks();
        }
        if (S.powerPhase == PHASE_SLEEP) {
            rebuildStage_ = 0;
            return;
        }

        rebuildStage_ = 3;
        const bool lockOk = (!xSdMutex) || (xSemaphoreTake(xSdMutex, pdMS_TO_TICKS(500)) == pdTRUE);
        if (!lockOk) {
            pendingRefresh_ = true;
            if (formatted_) {
                mediaAllowed_.store(true, std::memory_order_release);
#if !ARDUINO_USB_MODE
                msc_.mediaPresent(true);
                mscMounted_ = true;
#endif
            }
            rebuildStage_ = 0;
            return;
        }

        rebuildStage_ = 4;
        formatEmptyFat16();
        formatted_ = true;
        feedWdtSafe();

        // 1. README.TXT — quick guide to all exported files
        writeReadmeTxt();

        // 2. BESTS.CSV — Driver profiles & Stage best times from live HUDState
        writeBestsCsv();
        feedWdtSafe();

        if (S.littleFsOk && S.powerPhase != PHASE_SLEEP) {
            // 3. LAPS.CSV (spreadsheet-ready CSV converted from /queue/pending_laps.jsonl)
            //    + LAPS_RAW.JNL (raw JSONL queue backup)
            //    + STAGES.CSV / STAGES.JNL (completed Rally Stage runs)
            rebuildStage_ = 5;
            writeLapsCsvFromJsonl("/queue/pending_laps.jsonl", "LAPS    ", "CSV");
            copyLittleFsFileToFat("/queue/pending_laps.jsonl", "LAPS_RAW", "JNL");
            writeStagesCsvFromJsonl("/queue/stage_runs.jsonl", "STAGES  ", "CSV");
            copyLittleFsFileToFat("/queue/stage_runs.jsonl", "STAGES  ", "JNL");
            feedWdtSafe();
            vTaskDelay(1);

            // 4. Driver profiles, config & custom start/finish tracks/stages
            if (S.powerPhase != PHASE_SLEEP) {
                rebuildStage_ = 6;
                copyLittleFsFileToFat("/drivers.json",          "DRIVERS ", "JSN");
                copyLittleFsFileToFat("/config.json",           "CONFIG  ", "JSN");
                copyLittleFsFileToFat("/tracks/custom_sf.json", "CUSTOMSF", "JSN");
                copyCustomTracksDir();
                feedWdtSafe();
                vTaskDelay(1);
            }

            // 5. Recce notes & FIA roadbook exports (newest T4S3_*_PN.csv /
            //    _PN.txt with legacy path fallback)
            if (S.powerPhase != PHASE_SLEEP) {
                rebuildStage_ = 7;
                char latestPnCsv[64] = "";
                char latestPnTxt[64] = "";
                if (LittleFS.exists("/recce")) {
                    File rdir = LittleFS.open("/recce");
                    if (rdir && rdir.isDirectory()) {
                        File rf = rdir.openNextFile();
                        while (rf && S.powerPhase != PHASE_SLEEP) {
                            feedWdtSafe();
                            if (!rf.isDirectory()) {
                                const char* rnm = rf.name();
                                const char* rbase = rnm ? strrchr(rnm, '/') : nullptr;
                                rbase = rbase ? (rbase + 1) : rnm;
                                if (rbase && strncasecmp(rbase, "T4S3_", 5) == 0) {
                                    char fullP[64];
                                    if (rnm[0] == '/')
                                        snprintf(fullP, sizeof(fullP), "%s", rnm);
                                    else
                                        snprintf(fullP, sizeof(fullP), "/recce/%s", rbase);
                                    if (strstr(rbase, "_PN.csv") &&
                                        (!latestPnCsv[0] || strcmp(fullP, latestPnCsv) > 0)) {
                                        snprintf(latestPnCsv, sizeof(latestPnCsv), "%s", fullP);
                                    } else if (strstr(rbase, "_PN.txt") &&
                                               (!latestPnTxt[0] || strcmp(fullP, latestPnTxt) > 0)) {
                                        snprintf(latestPnTxt, sizeof(latestPnTxt), "%s", fullP);
                                    }
                                }
                            }
                            rf.close();
                            rf = rdir.openNextFile();
                        }
                        if (rf) rf.close();
                        rdir.close();
                    }
                }
                if (latestPnCsv[0]) {
                    copyLittleFsFileToFat(latestPnCsv, "RECCE   ", "CSV");
                } else {
                    copyLittleFsFileToFat("/recce/recce_latest.csv", "RECCE   ", "CSV");
                }
                if (latestPnTxt[0]) {
                    copyLittleFsFileToFat(latestPnTxt, "ROADBOOK", "TXT");
                } else {
                    copyLittleFsFileToFat("/recce/recce_roadbook.txt", "ROADBOOK", "TXT");
                }
                copyLittleFsFileToFat("/recce/recce_roadbook.html", "ROADBOOK", "HTM");
                copyLittleFsFileToFat("/recce_notes.json",          "RECCE   ", "JSN");
                feedWdtSafe();
                vTaskDelay(1);
            }

            // 6. All 25Hz telemetry CSV logs from /logs/*.csv
            if (S.powerPhase != PHASE_SLEEP) {
                rebuildStage_ = 8;
                copyTelemetryLogsDir();
                feedWdtSafe();
            }
        }

        rebuildStage_ = 9;
        exportedRootEnd_ = nextRootEntry_;
        hostWriteDirty_ = false;
        if (xSdMutex) {
            xSemaphoreGive(xSdMutex);
        }

        if (S.powerPhase != PHASE_SLEEP) {
            mediaAllowed_.store(true, std::memory_order_release);
#if !ARDUINO_USB_MODE
            msc_.mediaPresent(true);
            mscMounted_ = true;
#endif
        }
        rebuildStage_ = 0;
    }

private:
    HudUsbDrive() = default;

    static inline void feedWdtSafe() {
        if (esp_task_wdt_status(nullptr) == ESP_OK) {
            esp_task_wdt_reset();
        }
    }

    uint8_t* diskBuf_ = nullptr;
    uint16_t nextFreeCluster_ = 2;
    uint16_t nextRootEntry_ = 1; // Entry 0 is Volume Label "RECCE_HUD  "
    uint16_t exportedFileCount_ = 0;
    uint32_t usedBytes_ = 0;
    volatile bool pendingRefresh_ = false;
    volatile uint32_t refreshReqMs_ = 0;
    volatile uint32_t refreshDelayMs_ = 0;
    volatile bool hostWriteDirty_ = false;
    volatile uint32_t lastHostWriteMs_ = 0;
    bool formatted_ = false;
    bool mscMounted_ = false;
    std::atomic<bool> mediaAllowed_{false};
    std::atomic<int32_t> mscIoInFlight_{0};
    std::atomic<uint32_t> hostWriteGen_{0};
    uint16_t exportedRootEnd_ = 1;
    struct ImportedHostTrack {
        char name8[8];
        char ext3[3];
        uint16_t firstCluster;
        uint32_t fileSize;
    };
    ImportedHostTrack importedTracks_[16] = {};
    uint8_t importedTrackCount_ = 0;

    static inline uint16_t getLe16(const uint8_t* p) {
        return (uint16_t)((uint16_t)p[0] | ((uint16_t)p[1] << 8));
    }

    static inline uint32_t getLe32(const uint8_t* p) {
        return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
               ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
    }

    uint16_t getFat16Entry(uint16_t cluster) const {
        if (cluster >= (SECTORS_PER_FAT * SECTOR_SIZE) / 2) return 0xFFFFU;
        uint32_t off1 = (uint32_t)FAT1_LBA * SECTOR_SIZE + (uint32_t)cluster * 2U;
        return getLe16(diskBuf_ + off1);
    }

    bool wasHostEntryImported(const uint8_t* name8, const uint8_t* ext3,
                              uint16_t fc, uint32_t sz) const {
        for (uint8_t i = 0; i < importedTrackCount_; i++) {
            if (memcmp(importedTracks_[i].name8, name8, 8) == 0 &&
                memcmp(importedTracks_[i].ext3, ext3, 3) == 0 &&
                importedTracks_[i].firstCluster == fc &&
                importedTracks_[i].fileSize == sz) {
                return true;
            }
        }
        return false;
    }

    void recordHostEntryImported(const uint8_t* name8, const uint8_t* ext3,
                                 uint16_t fc, uint32_t sz) {
        for (uint8_t i = 0; i < importedTrackCount_; i++) {
            if (memcmp(importedTracks_[i].name8, name8, 8) == 0 &&
                memcmp(importedTracks_[i].ext3, ext3, 3) == 0) {
                importedTracks_[i].firstCluster = fc;
                importedTracks_[i].fileSize = sz;
                return;
            }
        }
        uint8_t dst = (importedTrackCount_ < 16) ? importedTrackCount_++ : 15;
        memcpy(importedTracks_[dst].name8, name8, 8);
        memcpy(importedTracks_[dst].ext3, ext3, 3);
        importedTracks_[dst].firstCluster = fc;
        importedTracks_[dst].fileSize = sz;
    }

    void scanHostWrittenTracks() {
        if (!diskBuf_ || !S.littleFsOk) return;
        const uint8_t* rootBase = diskBuf_ + (uint32_t)ROOT_DIR_LBA * SECTOR_SIZE;
        bool importedAny = false;
        for (uint16_t idx = exportedRootEnd_; idx < ROOT_DIR_ENTRIES; idx++) {
            feedWdtSafe();
            const uint8_t* ent = rootBase + (uint32_t)idx * 32U;
            if (ent[0] == 0x00) break;
            if (ent[0] == 0xE5 || ent[11] == 0x0F || (ent[11] & 0x18U) != 0) continue;
            if (memcmp(ent + 8, "JSO", 3) != 0 && memcmp(ent + 8, "JSN", 3) != 0) continue;
            uint16_t fc = getLe16(ent + 26);
            uint32_t fSize = getLe32(ent + 28);
            if (fc < 2 || fSize < 24 || fSize > 49152U) continue;
            if (wasHostEntryImported(ent + 0, ent + 8, fc, fSize)) continue;

            const uint32_t genBefore = hostWriteGen_.load(std::memory_order_acquire);
            char* buf = (char*)ps_malloc(fSize + 1U);
            if (!buf) buf = (char*)malloc(fSize + 1U);
            if (!buf) continue;

            uint32_t copied = 0;
            uint16_t curClus = fc;
            uint16_t hops = 0;
            while (curClus >= 2 && curClus < 0xFFF0U && copied < fSize && hops++ <= MAX_PSRAM_CLUSTERS) {
                const uint8_t* cp = clusterPtr(curClus);
                if (!cp) break;
                uint32_t n = min((uint32_t)CLUSTER_BYTES, fSize - copied);
                memcpy(buf + copied, cp, n);
                copied += n;
                curClus = getFat16Entry(curClus);
            }
            buf[copied] = '\0';
            if (hostWriteGen_.load(std::memory_order_acquire) != genBefore) {
                free(buf);
                hostWriteDirty_ = true;
                return;
            }
            recordHostEntryImported(ent + 0, ent + 8, fc, fSize);
            if (copied == fSize && hud_pure::isValidTrackUploadJson(buf, copied)) {
                char fSlug[16] = "usb_trk";
                size_t si = 0;
                for (int k = 0; k < 8 && si + 1 < sizeof(fSlug); k++) {
                    char c = (char)ent[k];
                    if (c == ' ' || c == '~') break;
                    if (isalnum((unsigned char)c) || c == '_' || c == '-') fSlug[si++] = c;
                }
                if (si > 0) fSlug[si] = '\0';
                if (TrackSessionManager::instance().importCustomTrackJson(fSlug, buf, copied)) {
                    importedAny = true;
                    TrackGateSpec upTrk = TrackSessionManager::instance().getActiveTrack();
                    if (upTrk.isStage) {
                        uint16_t impN = RecceEngine::instance().importNotesFromTrackJson(
                            upTrk, buf, copied, true);
                        if (impN > 0) {
                            Serial.printf("[USB-MSC] Imported %u recce notes from %s\n",
                                          (unsigned)impN, fSlug);
                        }
                    }
                    Serial.printf("[USB-MSC] Auto-imported track %s (%lu B)\n", fSlug, (unsigned long)copied);
                }
            }
            free(buf);
        }
        if (importedAny) {
            showHudToast(S.uiLang == LANG_ES ? "PISTA IMPORTADA USB" : "USB TRACK IMPORTED", COLOR_EMERALD, 1500);
        }
    }
    volatile bool pendingRemountPulse_ = false;
    volatile uint8_t rebuildStage_ = 0;
    bool preInitDone_ = false;
    char* mscLineBuf_ = nullptr;
    char* mscCsvRow_ = nullptr;

    bool ensureMscTextScratch() {
        if (!mscLineBuf_) {
            mscLineBuf_ = (char*)ps_malloc(512);
            if (!mscLineBuf_) mscLineBuf_ = (char*)malloc(512);
        }
        if (!mscCsvRow_) {
            mscCsvRow_ = (char*)ps_malloc(384);
            if (!mscCsvRow_) mscCsvRow_ = (char*)malloc(384);
        }
        return (mscLineBuf_ != nullptr && mscCsvRow_ != nullptr);
    }

#if !ARDUINO_USB_MODE
    USBMSC msc_;
#endif

    static int32_t onReadCb(uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
        HudUsbDrive& self = instance();
        uint8_t* out = (uint8_t*)buffer;
        self.mscIoInFlight_.fetch_add(1, std::memory_order_acq_rel);
        if (!self.diskBuf_ || !self.mediaAllowed_.load(std::memory_order_acquire)) {
            self.mscIoInFlight_.fetch_sub(1, std::memory_order_release);
#if !ARDUINO_USB_MODE
            // Fail cleanly with NOT_READY / BECOMING_READY instead of returning
            // zeroed bytes (which poisons OS page cache) or returning 0 (which
            // spins TinyUSB prio-24 usbd task).
            tud_msc_set_sense(0, SCSI_SENSE_NOT_READY, 0x04, 0x01);
            return -1;
#else
            memset(out, 0, bufsize);
            return (int32_t)bufsize;
#endif
        }
#if !ARDUINO_USB_MODE
        // In-flight READ10 completes safely while mediaAllowed_ is true.
#endif
        uint64_t byteStart = (uint64_t)lba * SECTOR_SIZE + offset;
        uint32_t rem = bufsize;
        uint32_t pos = 0;
        while (rem > 0) {
            uint64_t curByte = byteStart + pos;
            if (curByte < PSRAM_BYTES) {
                uint32_t avail = (uint32_t)min((uint64_t)rem, (uint64_t)PSRAM_BYTES - curByte);
                memcpy(out + pos, self.diskBuf_ + curByte, avail);
                pos += avail;
                rem -= avail;
            } else {
                memset(out + pos, 0, rem);
                pos += rem;
                rem = 0;
            }
        }
        self.mscIoInFlight_.fetch_sub(1, std::memory_order_release);
        return (int32_t)bufsize;
    }

    static int32_t onWriteCb(uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
        HudUsbDrive& self = instance();
        self.mscIoInFlight_.fetch_add(1, std::memory_order_acq_rel);
        if (!self.diskBuf_ || !self.mediaAllowed_.load(std::memory_order_acquire)) {
            self.mscIoInFlight_.fetch_sub(1, std::memory_order_release);
#if !ARDUINO_USB_MODE
            tud_msc_set_sense(0, SCSI_SENSE_NOT_READY, 0x04, 0x01);
            return -1;
#else
            return (int32_t)bufsize;
#endif
        }
        uint64_t byteStart = (uint64_t)lba * SECTOR_SIZE + offset;
        if (byteStart < PSRAM_BYTES) {
            uint32_t avail = (uint32_t)min((uint64_t)bufsize, (uint64_t)PSRAM_BYTES - byteStart);
            memcpy(self.diskBuf_ + byteStart, buffer, avail);
            if (lba >= FAT1_LBA) {
                self.hostWriteGen_.fetch_add(1, std::memory_order_release);
                self.lastHostWriteMs_ = millis();
                self.hostWriteDirty_ = true;
            }
        }
        self.mscIoInFlight_.fetch_sub(1, std::memory_order_release);
        return (int32_t)bufsize;
    }

    static bool onStartStopCb(uint8_t /*power_condition*/, bool /*start*/, bool /*load_eject*/) {
        return true;
    }

    static inline void putLe16(uint8_t* p, uint16_t v) {
        p[0] = (uint8_t)(v & 0xFFU);
        p[1] = (uint8_t)((v >> 8) & 0xFFU);
    }

    static inline void putLe32(uint8_t* p, uint32_t v) {
        p[0] = (uint8_t)(v & 0xFFU);
        p[1] = (uint8_t)((v >> 8) & 0xFFU);
        p[2] = (uint8_t)((v >> 16) & 0xFFU);
        p[3] = (uint8_t)((v >> 24) & 0xFFU);
    }

    void setFat16Entry(uint16_t cluster, uint16_t value) {
        if (cluster >= (SECTORS_PER_FAT * SECTOR_SIZE) / 2) return;
        uint32_t off1 = (uint32_t)FAT1_LBA * SECTOR_SIZE + (uint32_t)cluster * 2U;
        uint32_t off2 = (uint32_t)FAT2_LBA * SECTOR_SIZE + (uint32_t)cluster * 2U;
        putLe16(diskBuf_ + off1, value);
        putLe16(diskBuf_ + off2, value);
    }

    uint8_t* clusterPtr(uint16_t cluster) {
        if (cluster < 2) return nullptr;
        uint32_t lba = FIRST_DATA_LBA + (uint32_t)(cluster - 2U) * SECTORS_PER_CLUSTER;
        if (lba + SECTORS_PER_CLUSTER > PSRAM_SECTORS) return nullptr;
        return diskBuf_ + lba * SECTOR_SIZE;
    }

    static void getFatDateTime(uint16_t& outDate, uint16_t& outTime) {
        uint16_t yr = (S.utcValid && S.utcYear >= 2024) ? S.utcYear : 2026;
        uint8_t  mo = (S.utcValid && S.utcMonth >= 1 && S.utcMonth <= 12) ? S.utcMonth : 11;
        uint8_t  dy = (S.utcValid && S.utcDay >= 1 && S.utcDay <= 31) ? S.utcDay : 23;
        uint8_t  hr = (S.utcValid && S.utcHour <= 23) ? S.utcHour : 12;
        uint8_t  mn = (S.utcValid && S.utcMin <= 59) ? S.utcMin : 0;
        uint8_t  sc = (S.utcValid && S.utcSec <= 59) ? S.utcSec : 0;
        outDate = (uint16_t)(((yr - 1980U) << 9) | ((uint16_t)mo << 5) | dy);
        outTime = (uint16_t)(((uint16_t)hr << 11) | ((uint16_t)mn << 5) | (sc / 2U));
    }

    void formatEmptyFat16() {
        memset(diskBuf_, 0, PSRAM_BYTES);
        nextFreeCluster_ = 2;
        nextRootEntry_ = 1;
        exportedFileCount_ = 0;
        usedBytes_ = 0;

        // 1. FAT16 Boot Sector (BPB at LBA 0)
        uint8_t* bpb = diskBuf_;
        bpb[0] = 0xEB; bpb[1] = 0x3C; bpb[2] = 0x90;
        memcpy(bpb + 3, "MSDOS5.0", 8);
        putLe16(bpb + 11, SECTOR_SIZE);          // BytsPerSec = 512
        bpb[13] = SECTORS_PER_CLUSTER;           // SecPerClus = 1 (512 B)
        putLe16(bpb + 14, RESERVED_SECTORS);     // RsvdSecCnt = 1
        bpb[16] = NUM_FATS;                      // NumFATs = 2
        putLe16(bpb + 17, ROOT_DIR_ENTRIES);     // RootEntCnt = 512
        putLe16(bpb + 19, (uint16_t)TOTAL_SECTORS); // TotSec16 = 5120 (2.50 MB)
        bpb[21] = 0xF8;                          // Media = Fixed/Removable Disk
        putLe16(bpb + 22, SECTORS_PER_FAT);      // FATSz16 = 20
        putLe16(bpb + 24, 32);                   // SecPerTrk
        putLe16(bpb + 26, 64);                   // NumHeads
        putLe32(bpb + 28, 0);                    // HiddSec
        putLe32(bpb + 32, 0);                    // TotSec32
        bpb[36] = 0x80;                          // DrvNum
        bpb[38] = 0x29;                          // BootSig
        putLe32(bpb + 39, 0x54345333UL);         // VolID ("T4S3")
        memcpy(bpb + 43, "RECCE_HUD  ", 11);     // VolLab
        memcpy(bpb + 54, "FAT16   ", 8);         // FilSysType
        bpb[510] = 0x55;
        bpb[511] = 0xAA;

        // 2. FAT1 & FAT2 Reserved Cluster 0 & 1 markers
        setFat16Entry(0, 0xFFF8U);
        setFat16Entry(1, 0xFFFFU);

        // 3. Root Directory Entry 0: Volume Label "RECCE_HUD  "
        uint8_t* root0 = diskBuf_ + (uint32_t)ROOT_DIR_LBA * SECTOR_SIZE;
        memcpy(root0, "RECCE_HUD  ", 11);
        root0[11] = 0x08; // ATTR_VOLUME_ID
        uint16_t fDate = 0, fTime = 0;
        getFatDateTime(fDate, fTime);
        putLe16(root0 + 22, fTime);
        putLe16(root0 + 24, fDate);
    }

    void commitRootEntry(const char name8[8], const char ext3[3], uint16_t firstCluster, uint32_t fileSize) {
        if (nextRootEntry_ >= ROOT_DIR_ENTRIES) return;
        uint8_t* ent = diskBuf_ + (uint32_t)ROOT_DIR_LBA * SECTOR_SIZE + (uint32_t)nextRootEntry_ * 32U;
        memset(ent, 0, 32);
        memcpy(ent + 0, name8, 8);
        memcpy(ent + 8, ext3, 3);
        ent[11] = 0x20; // ATTR_ARCHIVE
        uint16_t fDate = 0, fTime = 0;
        getFatDateTime(fDate, fTime);
        putLe16(ent + 14, fTime);
        putLe16(ent + 16, fDate);
        putLe16(ent + 18, fDate);
        putLe16(ent + 22, fTime);
        putLe16(ent + 24, fDate);
        putLe16(ent + 26, (fileSize > 0) ? firstCluster : 0);
        putLe32(ent + 28, fileSize);
        nextRootEntry_++;
        exportedFileCount_++;
        usedBytes_ += fileSize;
    }

    bool addFileFromBuffer(const char name8[8], const char ext3[3], const uint8_t* data, uint32_t len) {
        if (nextRootEntry_ >= ROOT_DIR_ENTRIES) return false;
        uint32_t clustersNeeded = (len + CLUSTER_BYTES - 1U) / CLUSTER_BYTES;
        if (len == 0) {
            commitRootEntry(name8, ext3, 0, 0);
            return true;
        }
        if (nextFreeCluster_ + clustersNeeded > 2U + MAX_PSRAM_CLUSTERS) {
            return false;
        }
        uint16_t firstCluster = nextFreeCluster_;
        uint16_t prevCluster = 0;
        uint32_t rem = len;
        uint32_t off = 0;
        while (rem > 0) {
            uint16_t c = nextFreeCluster_++;
            uint8_t* dst = clusterPtr(c);
            if (!dst) return false;
            uint32_t chunk = min((uint32_t)CLUSTER_BYTES, rem);
            memcpy(dst, data + off, chunk);
            if (chunk < CLUSTER_BYTES) {
                memset(dst + chunk, 0, CLUSTER_BYTES - chunk);
            }
            if (prevCluster != 0) {
                setFat16Entry(prevCluster, c);
            }
            prevCluster = c;
            off += chunk;
            rem -= chunk;
        }
        setFat16Entry(prevCluster, 0xFFFFU);
        commitRootEntry(name8, ext3, firstCluster, len);
        return true;
    }

    bool copyLittleFsFileToFat(const char* fsPath, const char name8[8], const char ext3[3]) {
        if (!LittleFS.exists(fsPath) || nextRootEntry_ >= ROOT_DIR_ENTRIES) return false;
        File f = LittleFS.open(fsPath, "r");
        if (!f || f.isDirectory()) return false;
        uint32_t fSize = (uint32_t)f.size();
        if (fSize == 0) {
            f.close();
            return false;
        }
        uint32_t clustersNeeded = (fSize + CLUSTER_BYTES - 1U) / CLUSTER_BYTES;
        if (nextFreeCluster_ + clustersNeeded > 2U + MAX_PSRAM_CLUSTERS) {
            f.close();
            return false;
        }
        uint16_t firstCluster = nextFreeCluster_;
        uint16_t prevCluster = 0;
        uint32_t totalRead = 0;
        uint32_t clusIter = 0;
        while (totalRead < fSize && S.powerPhase != PHASE_SLEEP) {
            if ((++clusIter & 31U) == 0U) {
                feedWdtSafe();
                vTaskDelay(1);
            }
            uint16_t c = nextFreeCluster_++;
            uint8_t* dst = clusterPtr(c);
            if (!dst) break;
            uint32_t toRead = min((uint32_t)CLUSTER_BYTES, fSize - totalRead);
            size_t got = f.read(dst, toRead);
            if (got == 0) break;
            if (got < CLUSTER_BYTES) {
                memset(dst + got, 0, CLUSTER_BYTES - got);
            }
            if (prevCluster != 0) {
                setFat16Entry(prevCluster, c);
            }
            prevCluster = c;
            totalRead += (uint32_t)got;
        }
        f.close();
        if (totalRead == 0) return false;
        setFat16Entry(prevCluster, 0xFFFFU);
        commitRootEntry(name8, ext3, firstCluster, totalRead);
        return true;
    }

    // Stream-append helper for generated CSV files directly into FAT16 clusters
    struct StreamFileWriter {
        HudUsbDrive* drv = nullptr;
        uint16_t firstCluster = 0;
        uint16_t curCluster = 0;
        uint16_t inClusterOff = 0;
        uint32_t totalLen = 0;
        bool full = false;

        explicit StreamFileWriter(HudUsbDrive* d) : drv(d) {}

        bool append(const char* s, size_t n) {
            if (full || !s || n == 0) return !full;
            size_t pos = 0;
            while (pos < n) {
                if (curCluster == 0 || inClusterOff >= CLUSTER_BYTES) {
                    if (drv->nextFreeCluster_ >= 2U + MAX_PSRAM_CLUSTERS) {
                        full = true;
                        return false;
                    }
                    uint16_t c = drv->nextFreeCluster_++;
                    if (firstCluster == 0) {
                        firstCluster = c;
                    } else {
                        drv->setFat16Entry(curCluster, c);
                    }
                    curCluster = c;
                    inClusterOff = 0;
                    uint8_t* ptr = drv->clusterPtr(curCluster);
                    if (ptr) memset(ptr, 0, CLUSTER_BYTES);
                }
                uint8_t* dst = drv->clusterPtr(curCluster);
                if (!dst) {
                    full = true;
                    return false;
                }
                size_t avail = CLUSTER_BYTES - inClusterOff;
                size_t chunk = min(avail, n - pos);
                memcpy(dst + inClusterOff, s + pos, chunk);
                inClusterOff = (uint16_t)(inClusterOff + chunk);
                totalLen += (uint32_t)chunk;
                pos += chunk;
            }
            return true;
        }

        void finish(const char name8[8], const char ext3[3]) {
            if (totalLen == 0 || firstCluster == 0) return;
            drv->setFat16Entry(curCluster, 0xFFFFU);
            drv->commitRootEntry(name8, ext3, firstCluster, totalLen);
        }
    };

    void writeReadmeTxt() {
        static const char kReadmeTxt[] =
            "======================================================================\r\n"
            "  LILYGO T4-S3 MOTORSPORT RALLY & TRACK HUD — USB DATA EXPORT DRIVE\r\n"
            "======================================================================\r\n"
            "\r\n"
            "FILES ON THIS USB DRIVE (RECCE_HUD):\r\n"
            "  - LAPS.CSV     : All recorded Track/Circuit laps (Excel CSV)\r\n"
            "  - BESTS.CSV    : Driver profile personal bests & Stage best times\r\n"
            "  - TLOGxxxx.GZ  : Compressed binary (.TLB.GZ) 25Hz GPS + IMU + OBD2 logs\r\n"
            "  - RECCE.CSV    : Rally Recce pacenotes & GPS coordinates (CSV)\r\n"
            "  - ROADBOOK.HTM : Printable FIA Rally Roadbook with Tulip diagrams\r\n"
            "  - ROADBOOK.TXT : Plain-text Rally Roadbook summary\r\n"
            "  - RECCE.JSN    : Raw Recce session JSON backup\r\n"
            "  - DRIVERS.JSN  : Multi-driver profiles & sector personal bests\r\n"
            "  - CUSTOMSF.JSN : Custom GPS Start/Finish gate coordinates\r\n"
            "  - LAPS_RAW.JNL : Raw JSONL lap archive\r\n"
            "\r\n"
            "TIP: Tap [PIT / HUB] -> [3. USB/DATA] -> [USB DRIVE EXPORT] on the HUD\r\n"
            "screen anytime to refresh this drive with newly recorded laps or notes.\r\n";
        addFileFromBuffer("README  ", "TXT", (const uint8_t*)kReadmeTxt, (uint32_t)(sizeof(kReadmeTxt) - 1U));
    }

    void writeBestsCsv() {
        StreamFileWriter w{this};
        const char* hdr1 =
            "section,slot,name,tag,stints,valid_laps,best_lap_sec,best_lap_fmt,best_s1_sec,best_s2_sec,best_s3_sec\r\n";
        w.append(hdr1, strlen(hdr1));

        char line[192];
        for (uint8_t i = 0; i < MAX_DRIVER_PROFILES; i++) {
            const DriverProfile& d = S.drivers[i];
            char fmtBuf[20] = "--:--.---";
            if (isfinite(d.bestLapSec) && d.bestLapSec > 0.0f) {
                hud_pure::formatLapTimeMs(d.bestLapSec, fmtBuf, sizeof(fmtBuf));
            }
            int ln = snprintf(line, sizeof(line),
                              "DRIVER,%u,\"%s\",\"%s\",%u,%u,%.3f,\"%s\",%.3f,%.3f,%.3f\r\n",
                              (unsigned)(i + 1), d.name, d.tag,
                              (unsigned)d.stintCount, (unsigned)d.validLaps,
                              isfinite(d.bestLapSec) ? d.bestLapSec : 0.0f, fmtBuf,
                              isfinite(d.bestSec[0]) ? d.bestSec[0] : 0.0f,
                              isfinite(d.bestSec[1]) ? d.bestSec[1] : 0.0f,
                              isfinite(d.bestSec[2]) ? d.bestSec[2] : 0.0f);
            if (ln > 0) w.append(line, min((size_t)ln, sizeof(line) - 1U));
        }

        for (uint8_t s = 0; s < STAGE_COUNT; s++) {
            char fmtBuf[20] = "--:--.---";
            if (isfinite(S.bestTimeSec[s]) && S.bestTimeSec[s] > 0.0f) {
                hud_pure::formatLapTimeMs(S.bestTimeSec[s], fmtBuf, sizeof(fmtBuf));
            }
            int ln = snprintf(line, sizeof(line),
                              "STAGE,%u,\"%s\",\"STG\",1,0,%.3f,\"%s\",0.000,0.000,0.000\r\n",
                              (unsigned)s, STAGES[s].name,
                              isfinite(S.bestTimeSec[s]) ? S.bestTimeSec[s] : 0.0f, fmtBuf);
            if (ln > 0) w.append(line, min((size_t)ln, sizeof(line) - 1U));
        }
        w.finish("BESTS   ", "CSV");
    }

    static void extractJsonStrField(const char* json, const char* key, char* out, size_t outSz, const char* defVal = "") {
        if (!out || outSz == 0) return;
        strncpy(out, defVal ? defVal : "", outSz - 1);
        out[outSz - 1] = '\0';
        if (!json || !key) return;
        char pat[40];
        snprintf(pat, sizeof(pat), "\"%s\"", key);
        const char* p = strstr(json, pat);
        if (!p) return;
        p += strlen(pat);
        while (*p == ' ' || *p == '\t' || *p == ':') p++;
        if (*p != '"') return;
        p++;
        size_t i = 0;
        while (*p && *p != '"' && i + 1 < outSz) {
            if (*p == '\\' && *(p + 1) != '\0') p++;
            out[i++] = *p++;
        }
        out[i] = '\0';
    }

    static float extractJsonFloatField(const char* json, const char* key, float defVal = 0.0f) {
        if (!json || !key) return defVal;
        char pat[40];
        snprintf(pat, sizeof(pat), "\"%s\"", key);
        const char* p = strstr(json, pat);
        if (!p) return defVal;
        p += strlen(pat);
        while (*p == ' ' || *p == '\t' || *p == ':' || *p == '"') p++;
        if (*p == '\0') return defVal;
        float v = (float)atof(p);
        return isfinite(v) ? v : defVal;
    }

    void writeLapsCsvFromJsonl(const char* jsonlPath, const char name8[8], const char ext3[3]) {
        if (!LittleFS.exists(jsonlPath)) return;
        File f = LittleFS.open(jsonlPath, "r");
        if (!f || f.isDirectory() || f.size() == 0) {
            if (f) f.close();
            return;
        }

        if (!ensureMscTextScratch()) {
            f.close();
            return;
        }
        StreamFileWriter w{this};
        const char* hdr =
            "timestamp,date,track,session_id,driver,driver_tag,stint,lap,lap_sec,lap_formatted,"
            "s1_sec,s2_sec,s3_sec,top_speed_kph,min_apex_kph,max_rpm,max_lat_g,max_lon_g,status,hdop\r\n";
        w.append(hdr, strlen(hdr));

        char* lineBuf = mscLineBuf_;
        char* csvRow = mscCsvRow_;
        uint16_t lineIter = 0;
        while (f.available() && S.powerPhase != PHASE_SLEEP) {
            if ((++lineIter & 31U) == 0U) {
                feedWdtSafe();
                vTaskDelay(1);
            }
            size_t len = f.readBytesUntil('\n', lineBuf, 511);
            lineBuf[len] = '\0';
            if (len < 10 || !strchr(lineBuf, '{')) continue;

            char ts[28], dt[16], trk[28], sid[28], drv[20], tag[8], lfmt[20], val[16];
            extractJsonStrField(lineBuf, "timestamp",     ts,   sizeof(ts),   "");
            extractJsonStrField(lineBuf, "date",          dt,   sizeof(dt),   "");
            extractJsonStrField(lineBuf, "track",         trk,  sizeof(trk),  "FREE TRACK");
            extractJsonStrField(lineBuf, "session_id",    sid,  sizeof(sid),  "S0001");
            extractJsonStrField(lineBuf, "driver",        drv,  sizeof(drv),  "DRIVER");
            extractJsonStrField(lineBuf, "driver_tag",    tag,  sizeof(tag),  "DRV");
            extractJsonStrField(lineBuf, "lap_formatted", lfmt, sizeof(lfmt), "");
            extractJsonStrField(lineBuf, "valid",         val,  sizeof(val),  "VALID");

            unsigned stint  = (unsigned)constrain(extractJsonFloatField(lineBuf, "stint", 1.0f), 1.0f, 65535.0f);
            unsigned lap    = (unsigned)constrain(extractJsonFloatField(lineBuf, "lap", 1.0f), 1.0f, 65535.0f);
            float lapSec    = extractJsonFloatField(lineBuf, "lap_sec", 0.0f);
            float s1        = extractJsonFloatField(lineBuf, "s1", 0.0f);
            float s2        = extractJsonFloatField(lineBuf, "s2", 0.0f);
            float s3        = extractJsonFloatField(lineBuf, "s3", 0.0f);
            float topSpd    = extractJsonFloatField(lineBuf, "top_speed", 0.0f);
            float minApex   = extractJsonFloatField(lineBuf, "min_apex", 0.0f);
            unsigned maxRpm = (unsigned)constrain(extractJsonFloatField(lineBuf, "max_rpm", 0.0f), 0.0f, 65535.0f);
            float maxLatG   = extractJsonFloatField(lineBuf, "max_lat_g", 0.0f);
            float maxLonG   = extractJsonFloatField(lineBuf, "max_lon_g", 0.0f);
            float hdop      = extractJsonFloatField(lineBuf, "hdop", 0.0f);

            int ln = snprintf(
                csvRow, 384,
                "\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",%u,%u,%.3f,\"%s\","
                "%.3f,%.3f,%.3f,%.1f,%.1f,%u,%.2f,%.2f,\"%s\",%.2f\r\n",
                ts, dt, trk, sid, drv, tag,
                stint, lap, lapSec, lfmt,
                s1, s2, s3, topSpd, minApex, maxRpm, maxLatG, maxLonG, val, hdop);
            if (ln > 0 && !w.append(csvRow, min((size_t)ln, (size_t)383U))) {
                break;
            }
        }
        f.close();
        w.finish(name8, ext3);
    }

    void writeStagesCsvFromJsonl(const char* jsonlPath, const char name8[8], const char ext3[3]) {
        if (!LittleFS.exists(jsonlPath)) return;
        File f = LittleFS.open(jsonlPath, "r");
        if (!f || f.isDirectory() || f.size() == 0) {
            if (f) f.close();
            return;
        }
        if (!ensureMscTextScratch()) {
            f.close();
            return;
        }

        StreamFileWriter w{this};
        const char* hdr =
            "timestamp,date,stage,mode,driver,driver_tag,length_km,run_sec,target_sec,delta_sec,"
            "s1_sec,s2_sec,s3_sec,s4_sec,avg_speed_kph,top_speed_kph,max_lat_g,max_lon_g,hdop\r\n";
        w.append(hdr, strlen(hdr));

        char* lineBuf = mscLineBuf_;
        char* csvRow = mscCsvRow_;
        uint16_t lineIter = 0;
        while (f.available() && S.powerPhase != PHASE_SLEEP) {
            if ((++lineIter & 31U) == 0U) {
                feedWdtSafe();
                vTaskDelay(1);
            }
            size_t len = f.readBytesUntil('\n', lineBuf, 511);
            lineBuf[len] = '\0';
            if (len < 10 || !strchr(lineBuf, '{')) continue;

            char ts[28], dt[16], stg[28], md[12], drv[20], tag[8];
            extractJsonStrField(lineBuf, "timestamp",  ts,  sizeof(ts),  "");
            extractJsonStrField(lineBuf, "date",       dt,  sizeof(dt),  "");
            extractJsonStrField(lineBuf, "stage",      stg, sizeof(stg), "FREE STAGE");
            extractJsonStrField(lineBuf, "mode",       md,  sizeof(md),  "RALLY");
            extractJsonStrField(lineBuf, "driver",     drv, sizeof(drv), "DRIVER");
            extractJsonStrField(lineBuf, "driver_tag", tag, sizeof(tag), "DRV");

            float lenKm    = extractJsonFloatField(lineBuf, "length_km", 0.0f);
            float runSec   = extractJsonFloatField(lineBuf, "run_sec", 0.0f);
            float tgtSec   = extractJsonFloatField(lineBuf, "target_sec", 0.0f);
            float dltSec   = extractJsonFloatField(lineBuf, "delta_sec", 0.0f);
            float s1       = extractJsonFloatField(lineBuf, "s1", 0.0f);
            float s2       = extractJsonFloatField(lineBuf, "s2", 0.0f);
            float s3       = extractJsonFloatField(lineBuf, "s3", 0.0f);
            float s4       = extractJsonFloatField(lineBuf, "s4", 0.0f);
            float avgSpd   = extractJsonFloatField(lineBuf, "avg_speed", 0.0f);
            float topSpd   = extractJsonFloatField(lineBuf, "top_speed", 0.0f);
            float maxLatG  = extractJsonFloatField(lineBuf, "max_lat_g", 0.0f);
            float maxLonG  = extractJsonFloatField(lineBuf, "max_lon_g", 0.0f);
            float hdop     = extractJsonFloatField(lineBuf, "hdop", 0.0f);

            int ln = snprintf(
                csvRow, 384,
                "\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",\"%s\",%.3f,%.3f,%.3f,%.3f,"
                "%.3f,%.3f,%.3f,%.3f,%.1f,%.1f,%.2f,%.2f,%.2f\r\n",
                ts, dt, stg, md, drv, tag,
                lenKm, runSec, tgtSec, dltSec,
                s1, s2, s3, s4, avgSpd, topSpd, maxLatG, maxLonG, hdop);
            if (ln > 0 && !w.append(csvRow, min((size_t)ln, (size_t)383U))) {
                break;
            }
        }
        f.close();
        w.finish(name8, ext3);
    }

    void copyCustomTracksDir() {
        if (!LittleFS.exists("/tracks")) return;
        uint16_t custIdx = 1;
        const uint8_t tc = TrackSessionManager::instance().trackCount();
        for (uint8_t i = 0; i < tc && custIdx <= 32 && S.powerPhase != PHASE_SLEEP; i++) {
            feedWdtSafe();
            vTaskDelay(1);
            TrackListEntry e = TrackSessionManager::instance().trackEntry(i);
            const bool isCust = e.isCustom || ((e.seriesMask & TRACK_CAT_CUSTOM) != 0);
            if (!isCust || !e.path[0] || strcasecmp(e.path, "/tracks/custom_sf.json") == 0) {
                continue;
            }
            if (!LittleFS.exists(e.path)) continue;
            File f = LittleFS.open(e.path, "r");
            if (!f) continue;
            uint32_t fSize = (uint32_t)f.size();
            uint32_t clustersNeeded = (fSize + CLUSTER_BYTES - 1U) / CLUSTER_BYTES;
            if (fSize > 0 &&
                nextRootEntry_ < ROOT_DIR_ENTRIES &&
                nextFreeCluster_ + clustersNeeded <= 2U + MAX_PSRAM_CLUSTERS) {
                char name8[8], ext3[3] = {'J', 'S', 'N'};
                char tmp[12];
                snprintf(tmp, sizeof(tmp), "CUST%02u", (unsigned)custIdx++);
                memset(name8, ' ', 8);
                memcpy(name8, tmp, min((size_t)8, strlen(tmp)));
                uint16_t firstCluster = nextFreeCluster_;
                uint16_t prevCluster = 0;
                uint32_t totalRead = 0;
                while (totalRead < fSize) {
                    uint16_t c = nextFreeCluster_++;
                    uint8_t* dst = clusterPtr(c);
                    if (!dst) break;
                    uint32_t toRead = min((uint32_t)CLUSTER_BYTES, fSize - totalRead);
                    size_t got = f.read(dst, toRead);
                    if (got == 0) break;
                    if (got < CLUSTER_BYTES) memset(dst + got, 0, CLUSTER_BYTES - got);
                    if (prevCluster != 0) setFat16Entry(prevCluster, c);
                    prevCluster = c;
                    totalRead += (uint32_t)got;
                }
                if (totalRead > 0) {
                    setFat16Entry(prevCluster, 0xFFFFU);
                    commitRootEntry(name8, ext3, firstCluster, totalRead);
                }
            }
            f.close();
        }
    }

    static void make83NameFromLogPath(const char* path, uint16_t seqIdx, char outName8[8], char outExt3[3]) {
        const char* dot = strrchr(path, '.');
        if (dot && (strcasecmp(dot, ".gz") == 0)) {
            memcpy(outExt3, "GZ ", 3);
        } else if (dot && (strcasecmp(dot, ".tlb") == 0)) {
            memcpy(outExt3, "TLB", 3);
        } else {
            memcpy(outExt3, "CSV", 3);
        }
        const char* base = strrchr(path, '/');
        base = base ? (base + 1) : path;

        // Use unique sequence index so multiple logs from the same date never collide on FAT16 8.3 names
        char tmp[12];
        snprintf(tmp, sizeof(tmp), "TLOG%04u", (unsigned)seqIdx);
        memset(outName8, ' ', 8);
        size_t tl = min((size_t)8, strlen(tmp));
        memcpy(outName8, tmp, tl);
    }

    void copyTelemetryLogsDir() {
        if (!LittleFS.exists("/logs")) return;
        File dir = LittleFS.open("/logs");
        if (!dir || !dir.isDirectory()) return;

        uint16_t logIdx = 1;
        File f = dir.openNextFile();
        while (f && S.powerPhase != PHASE_SLEEP) {
            feedWdtSafe();
            vTaskDelay(1);
            if (!f.isDirectory()) {
                uint32_t fSize = (uint32_t)f.size();
                uint32_t clustersNeeded = (fSize + CLUSTER_BYTES - 1U) / CLUSTER_BYTES;
                if (fSize > 0 &&
                    nextRootEntry_ < ROOT_DIR_ENTRIES &&
                    nextFreeCluster_ + clustersNeeded <= 2U + MAX_PSRAM_CLUSTERS) {
                    char name8[8], ext3[3];
                    make83NameFromLogPath(f.name(), logIdx++, name8, ext3);

                    uint16_t firstCluster = nextFreeCluster_;
                    uint16_t prevCluster = 0;
                    uint32_t totalRead = 0;
                    uint32_t clusCount = 0;
                    while (totalRead < fSize && S.powerPhase != PHASE_SLEEP) {
                        if ((++clusCount & 31U) == 0U) {
                            feedWdtSafe();
                            vTaskDelay(1);
                        }
                        uint16_t c = nextFreeCluster_++;
                        uint8_t* dst = clusterPtr(c);
                        if (!dst) break;
                        uint32_t toRead = min((uint32_t)CLUSTER_BYTES, fSize - totalRead);
                        size_t got = f.read(dst, toRead);
                        if (got == 0) break;
                        if (got < CLUSTER_BYTES) {
                            memset(dst + got, 0, CLUSTER_BYTES - got);
                        }
                        if (prevCluster != 0) {
                            setFat16Entry(prevCluster, c);
                        }
                        prevCluster = c;
                        totalRead += (uint32_t)got;
                    }
                    if (totalRead > 0) {
                        setFat16Entry(prevCluster, 0xFFFFU);
                        commitRootEntry(name8, ext3, firstCluster, totalRead);
                    }
                }
            }
            f.close();
            f = dir.openNextFile();
        }
        dir.close();
    }
};

#ifdef USB_MSC_DRIVE_IMPLEMENTATION
// Global pre-init hook: runs during C++ static initialization before app_main() calls USB.begin()
struct HudUsbDrivePreInitializer {
    HudUsbDrivePreInitializer() {
        HudUsbDrive::instance().preInitRegisterUsb();
    }
};
static HudUsbDrivePreInitializer s_hudUsbDrivePreInit;

#if !ARDUINO_USB_MODE
// Linker wrappers fixing Arduino-ESP32 USBMSC.cpp bug where tud_msc_read10_cb()
// and tud_msc_write10_cb() return 0 instead of -1 when media_present == false.
// Returning 0 tells TinyUSB "async I/O pending - retry without yielding", which
// locks Core 0 prio-24 `usbd` at 100% CPU until task_wdt_isr resets the MCU.
extern "C" {
    int32_t __real_tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize);
    int32_t __real_tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize);

    int32_t __wrap_tud_msc_read10_cb(uint8_t lun, uint32_t lba, uint32_t offset, void* buffer, uint32_t bufsize) {
        const int32_t ret = __real_tud_msc_read10_cb(lun, lba, offset, buffer, bufsize);
        if (ret == 0) {
            tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00);
            return -1;
        }
        return ret;
    }

    int32_t __wrap_tud_msc_write10_cb(uint8_t lun, uint32_t lba, uint32_t offset, uint8_t* buffer, uint32_t bufsize) {
        const int32_t ret = __real_tud_msc_write10_cb(lun, lba, offset, buffer, bufsize);
        if (ret == 0) {
            tud_msc_set_sense(lun, SCSI_SENSE_NOT_READY, 0x3A, 0x00);
            return -1;
        }
        return ret;
    }

    // Linker wrappers fixing Arduino-ESP32 USBCDC.cpp infinite busy-loop when
    // TinyUSB TX FIFO is full (!space) while DTR remains latched high.
    bool __real_tud_cdc_n_connected(uint8_t itf);
    uint32_t __real_tud_cdc_n_write_flush(uint8_t itf);

    static uint32_t s_cdcStallStartMs[2] = {0, 0};
    static bool s_cdcAbortOnce[2] = {false, false};

    bool __wrap_tud_cdc_n_connected(uint8_t itf) {
        if (itf < 2U && s_cdcAbortOnce[itf]) {
            s_cdcAbortOnce[itf] = false;
            s_cdcStallStartMs[itf] = 0;
            return false;
        }
        return __real_tud_cdc_n_connected(itf);
    }

    uint32_t __wrap_tud_cdc_n_write_flush(uint8_t itf) {
        const uint32_t res = __real_tud_cdc_n_write_flush(itf);
        if (itf < 2U) {
            if (tud_cdc_n_write_available(itf) == 0U) {
                if (!xPortInIsrContext()) {
                    vTaskDelay(1);
                }
                if (tud_cdc_n_write_available(itf) > 0U) {
                    s_cdcStallStartMs[itf] = 0;
                } else {
                    const uint32_t nowMs = millis() | 1UL;
                    if (s_cdcStallStartMs[itf] == 0U) {
                        s_cdcStallStartMs[itf] = nowMs;
                    } else if ((uint32_t)(nowMs - s_cdcStallStartMs[itf]) >= 80UL) {
                        s_cdcAbortOnce[itf] = true;
                        s_cdcStallStartMs[itf] = 0;
                    }
                }
            } else {
                s_cdcStallStartMs[itf] = 0;
            }
        }
        return res;
    }
}
#endif
#endif

