#pragma once

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <atomic>
#include <ctype.h>
#include "hud_types.h"
#include "codriver_soundbank.h"
#include "audio_engine.h"
#include "ble_radio.h"
#include "ble_obd.h"

// Forward hooks implemented after engines below
class PhoneBridgeEngine;
class CamBleEngine;

// ============================================================================
// DJI DUML CRC8 / CRC16 CHECKSUM TABLES (OFFICIAL DJI R SDK PROTOCOL)
// ============================================================================
static inline uint8_t djiCalcCrc8(const uint8_t* data, size_t len) {
    static const uint8_t tbl[256] = {
        0x00,0x5E,0xBC,0xE2,0x61,0x3F,0xDD,0x83,0xC2,0x9C,0x7E,0x20,0xA3,0xFD,0x1F,0x41,
        0x9D,0xC3,0x21,0x7F,0xFC,0xA2,0x40,0x1E,0x5F,0x01,0xE3,0xBD,0x3E,0x60,0x82,0xDC,
        0x23,0x7D,0x9F,0xC1,0x42,0x1C,0xFE,0xA0,0xE1,0xBF,0x5D,0x03,0x80,0xDE,0x3C,0x62,
        0xBE,0xE0,0x02,0x5C,0xDF,0x81,0x63,0x3D,0x7C,0x22,0xC0,0x9E,0x1D,0x43,0xA1,0xFF,
        0x46,0x18,0xFA,0xA4,0x27,0x79,0x9B,0xC5,0x84,0xDA,0x38,0x66,0xE5,0xBB,0x59,0x07,
        0xDB,0x85,0x67,0x39,0xBA,0xE4,0x06,0x58,0x19,0x47,0xA5,0xFB,0x78,0x26,0xC4,0x9A,
        0x65,0x3B,0xD9,0x87,0x04,0x5A,0xB8,0xE6,0xA7,0xF9,0x1B,0x45,0xC6,0x98,0x7A,0x24,
        0xF8,0xA6,0x44,0x1A,0x99,0xC7,0x25,0x7B,0x3A,0x64,0x86,0xD8,0x5B,0x05,0xE7,0xB9,
        0x8C,0xD2,0x30,0x6E,0xED,0xB3,0x51,0x0F,0x4E,0x10,0xF2,0xAC,0x2F,0x71,0x93,0xCD,
        0x11,0x4F,0xAD,0xF3,0x70,0x2E,0xCC,0x92,0xD3,0x8D,0x6F,0x31,0xB2,0xEC,0x0E,0x50,
        0xAF,0xF1,0x13,0x4D,0xCE,0x90,0x72,0x2C,0x6D,0x33,0xD1,0x8F,0x0C,0x52,0xB0,0xEE,
        0x32,0x6C,0x8E,0xD0,0x53,0x0D,0xEF,0xB1,0xF0,0xAE,0x4C,0x12,0x91,0xCF,0x2D,0x73,
        0xCA,0x94,0x76,0x28,0xAB,0xF5,0x17,0x49,0x08,0x56,0xB4,0xEA,0x69,0x37,0xD5,0x8B,
        0x57,0x09,0xEB,0xB5,0x36,0x68,0x8A,0xD4,0x95,0xCB,0x29,0x77,0xF4,0xAA,0x48,0x16,
        0xE9,0xB7,0x55,0x0B,0x88,0xD6,0x34,0x6A,0x2B,0x75,0x97,0xC9,0x4A,0x14,0xF6,0xA8,
        0x74,0x2A,0xC8,0x96,0x15,0x4B,0xA9,0xF7,0xB6,0xE8,0x0A,0x54,0xD7,0x89,0x6B,0x35
    };
    uint8_t crc = 0x77;
    for (size_t i = 0; i < len; i++) crc = tbl[crc ^ data[i]];
    return crc;
}

static inline uint16_t djiCalcCrc16(const uint8_t* data, size_t len) {
    static const uint16_t tbl[256] = {
        0x0000,0x1189,0x2312,0x329B,0x4624,0x57AD,0x6536,0x74BF,0x8C48,0x9DC1,0xAF5A,0xBED3,0xCA6C,0xDBE5,0xE97E,0xF8F7,
        0x1081,0x0108,0x3393,0x221A,0x56A5,0x472C,0x75B7,0x643E,0x9CC9,0x8D40,0xBFDB,0xAE52,0xDAED,0xCB64,0xF9FF,0xE876,
        0x2102,0x308B,0x0210,0x1399,0x6726,0x76AF,0x4434,0x55BD,0xAD4A,0xBCC3,0x8E58,0x9FD1,0xEB6E,0xFAE7,0xC87C,0xD9F5,
        0x3183,0x200A,0x1291,0x0318,0x77A7,0x662E,0x54B5,0x453C,0xBDCB,0xAC42,0x9ED9,0x8F50,0xFBEF,0xEA66,0xD8FD,0xC974,
        0x4204,0x538D,0x6116,0x709F,0x0420,0x15A9,0x2732,0x36BB,0xCE4C,0xDFC5,0xED5E,0xFCD7,0x8868,0x99E1,0xAB7A,0xBAF3,
        0x5285,0x430C,0x7197,0x601E,0x14A1,0x0528,0x37B3,0x263A,0xDECD,0xCF44,0xFDDF,0xEC56,0x98E9,0x8960,0xBBFB,0xAA72,
        0x6306,0x728F,0x4014,0x519D,0x2522,0x34AB,0x0630,0x17B9,0xEF4E,0xFEC7,0xCC5C,0xDDD5,0xA96A,0xB8E3,0x8A78,0x9BF1,
        0x7387,0x620E,0x5095,0x411C,0x35A3,0x242A,0x16B1,0x0738,0xFFCF,0xEE46,0xDCDD,0xCD54,0xB9EB,0xA862,0x9AF9,0x8B70,
        0x8408,0x9581,0xA71A,0xB693,0xC22C,0xD3A5,0xE13E,0xF0B7,0x0840,0x19C9,0x2B52,0x3ADB,0x4E64,0x5FED,0x6D76,0x7CFF,
        0x9489,0x8500,0xB79B,0xA612,0xD2AD,0xC324,0xF1BF,0xE036,0x18C1,0x0948,0x3BD3,0x2A5A,0x5EE5,0x4F6C,0x7DF7,0x6C7E,
        0xA50A,0xB483,0x8618,0x9791,0xE32E,0xF2A7,0xC03C,0xD1B5,0x2942,0x38CB,0x0A50,0x1BD9,0x6F66,0x7EEF,0x4C74,0x5DFD,
        0xB58B,0xA402,0x9699,0x8710,0xF3AF,0xE226,0xD0BD,0xC134,0x39C3,0x284A,0x1AD1,0x0B58,0x7FE7,0x6E6E,0x5CF5,0x4D7C,
        0xC60C,0xD785,0xE51E,0xF497,0x8028,0x91A1,0xA33A,0xB2B3,0x4A44,0x5BCD,0x6956,0x78DF,0x0C60,0x1DE9,0x2F72,0x3EFB,
        0xD68D,0xC704,0xF59F,0xE416,0x90A9,0x8120,0xB3BB,0xA232,0x5AC5,0x4B4C,0x79D7,0x685E,0x1CE1,0x0D68,0x3FF3,0x2E7A,
        0xE70E,0xF687,0xC41C,0xD595,0xA12A,0xB0A3,0x8238,0x93B1,0x6B46,0x7ACF,0x4854,0x59DD,0x2D62,0x3CEB,0x0E70,0x1FF9,
        0xF78F,0xE606,0xD49D,0xC514,0xB1AB,0xA022,0x92B9,0x8330,0x7BC7,0x6A4E,0x58D5,0x495C,0x3DE3,0x2C6A,0x1EF1,0x0F78
    };
    uint16_t crc = 0x3692;
    for (size_t i = 0; i < len; i++) crc = (crc >> 8) ^ tbl[(crc ^ data[i]) & 0xFF];
    return crc;
}

static inline size_t buildDjiDumlFrame(uint8_t cmdSet, uint8_t cmdId, uint8_t cmdType,
                                       const uint8_t* payload, size_t payLen, uint16_t seq,
                                       uint8_t* out, size_t outCap) {
    size_t totalLen = 13 + payLen;
    if (!out || totalLen > outCap || totalLen > 1023) return 0;
    uint16_t verLen = (uint16_t)((1U << 10) | (totalLen & 0x03FF));
    out[0] = 0xAA;
    out[1] = (uint8_t)(verLen & 0xFF);
    out[2] = (uint8_t)((verLen >> 8) & 0xFF);
    out[3] = djiCalcCrc8(out, 3);
    out[4] = 0x02; // Remote / HUD controller
    out[5] = 0x08; // Osmo Action Camera
    out[6] = (uint8_t)(seq & 0xFF);
    out[7] = (uint8_t)((seq >> 8) & 0xFF);
    out[8] = cmdType;
    out[9] = cmdSet;
    out[10] = cmdId;
    if (payLen > 0 && payload) {
        memcpy(&out[11], payload, payLen);
    }
    uint16_t crc16 = djiCalcCrc16(out, totalLen - 2);
    out[totalLen - 2] = (uint8_t)(crc16 & 0xFF);
    out[totalLen - 1] = (uint8_t)((crc16 >> 8) & 0xFF);
    return totalLen;
}

template <typename Fn>
static inline void withPhoneCamDataLock(Fn&& fn) {
    if (!xDataMutex || xSemaphoreGetMutexHolder(xDataMutex) == xTaskGetCurrentTaskHandle()) {
        fn();
        return;
    }
    if (xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
        fn();
        xSemaphoreGive(xDataMutex);
    }
}

// ============================================================================
// PHONE BLE BRIDGE ENGINE (GATT SERVICE 0xFF10 FOR ANDROID AUTO / CAR BT)
// ============================================================================
class PhoneBridgeEngine {
public:
    static PhoneBridgeEngine& instance() {
        static PhoneBridgeEngine inst;
        return inst;
    }

    static bool isOwnHudName(const char* name) {
        if (!name || !name[0]) return false;
        return strcasecmp(name, "T4S3_HUD") == 0 ||
               strcasecmp(name, "Insta360 GPS Remote") == 0;
    }

    static bool isLikelyPhoneName(const char* name) {
        if (!name || !name[0]) return false;
        char up[44];
        size_t n = min(sizeof(up) - 1, strlen(name));
        for (size_t i = 0; i < n; i++) up[i] = (char)toupper((unsigned char)name[i]);
        up[n] = '\0';
        return strstr(up, "PIXEL") || strstr(up, "IPHONE") || strstr(up, "IPAD") ||
               strstr(up, "GALAXY") || strncmp(up, "SM-", 3) == 0 ||
               strstr(up, "SAMSUNG") || strstr(up, "ANDROID") ||
               strstr(up, "ONEPLUS") || strstr(up, "XIAOMI") ||
               strstr(up, "REDMI") || strstr(up, "POCO") ||
               strstr(up, "NOTHING") || strstr(up, "MOTO") ||
               strstr(up, "HUAWEI") || strstr(up, "HONOR") ||
               strstr(up, "OPPO") || strstr(up, "REALME") ||
               strstr(up, "VIVO") || strstr(up, "XPERIA") ||
               strstr(up, "PHONE");
    }

    static bool classifyPhoneDevice(NimBLEAdvertisedDevice* dev, const std::string& nameStr,
                                    std::string& outName, uint8_t& outKind, bool& outHasRealName) {
        if (!dev) return false;
        if (!nameStr.empty() && isOwnHudName(nameStr.c_str())) return false;

        outHasRealName = !nameStr.empty();
        bool svcBridge = dev->isAdvertisingService(NimBLEUUID((uint16_t)0xFF10));
        bool svcFastPair = dev->isAdvertisingService(NimBLEUUID((uint16_t)0xFE2C)) ||
                           dev->isAdvertisingService(NimBLEUUID((uint16_t)0xFCF1)) ||
                           dev->isAdvertisingService(NimBLEUUID((uint16_t)0xFE9F));
        bool hasPhoneApp = dev->haveAppearance() && ((dev->getAppearance() & 0xFFC0) == 0x0040);

        bool mfgApplePhone = false;
        bool mfgAppleSkipBeacon = false;
        bool mfgAndroid = svcFastPair;
        const char* mfgLabel = svcFastPair ? "Android / Pixel" : nullptr;

        // Android / Google Pixel broadcasts Quick Share, Fast Pair, and Nearby in Service Data (0x16 AD)
        uint8_t sdCnt = dev->getServiceDataCount();
        for (uint8_t s = 0; s < sdCnt; s++) {
            NimBLEUUID sdu = dev->getServiceDataUUID(s);
            if (sdu.equals(NimBLEUUID((uint16_t)0xFF10))) {
                svcBridge = true;
            } else if (sdu.equals(NimBLEUUID((uint16_t)0xFE2C)) ||
                       sdu.equals(NimBLEUUID((uint16_t)0xFCF1)) ||
                       sdu.equals(NimBLEUUID((uint16_t)0xFE9F)) ||
                       sdu.equals(NimBLEUUID((uint16_t)0xFE26)) ||
                       sdu.equals(NimBLEUUID((uint16_t)0xFD2A)) ||
                       sdu.equals(NimBLEUUID((uint16_t)0xFEAA))) {
                mfgAndroid = true;
                if (!mfgLabel) mfgLabel = "Android / Pixel";
            }
        }

        uint8_t mfgCnt = dev->getManufacturerDataCount();
        for (uint8_t m = 0; m < mfgCnt; m++) {
            std::string mfg = dev->getManufacturerData(m);
            if (mfg.size() < 2) continue;
            uint16_t cid = (uint16_t)(uint8_t)mfg[0] | ((uint16_t)(uint8_t)mfg[1] << 8);
            if (cid == 0x004C && mfg.size() >= 3) {
                uint8_t appleType = (uint8_t)mfg[2];
                // Skip non-phone Apple accessories (FindMy/AirTag 0x12, Audio/AirPods 0x07, AirPlay 0x09)
                if (appleType == 0x12 || appleType == 0x07 || appleType == 0x09) {
                    mfgAppleSkipBeacon = true;
                } else if (appleType == 0x10 || appleType == 0x0F || appleType == 0x0C ||
                           appleType == 0x05 || appleType == 0x01 || appleType == 0x0D) {
                    mfgApplePhone = true;
                }
            } else if (cid == 0x00E0) {
                mfgAndroid = true;
                mfgLabel = "Android / Pixel";
            } else if (cid == 0x0075) {
                mfgAndroid = true;
                if (!mfgLabel) mfgLabel = "Samsung Phone";
            } else if (cid == 0x038F) {
                mfgAndroid = true;
                if (!mfgLabel) mfgLabel = "Xiaomi Phone";
            } else if (cid == 0x012D || cid == 0x027D) {
                mfgAndroid = true;
                if (!mfgLabel) mfgLabel = "Android Phone";
            }
        }

        uint8_t advType = dev->getAdvType();
        bool connectableNearby = ((advType == 0 || advType == 1 || advType == 4) && dev->getRSSI() >= -70);

        if (!outHasRealName && !svcBridge && !hasPhoneApp && !mfgAndroid && !mfgApplePhone &&
            (!connectableNearby || mfgAppleSkipBeacon)) {
            return false;
        }
        if (!outHasRealName && mfgAppleSkipBeacon && !mfgApplePhone && !svcBridge) {
            return false;
        }

        char up[44] = "";
        if (outHasRealName) {
            size_t n = min(sizeof(up) - 1, nameStr.length());
            for (size_t i = 0; i < n; i++) up[i] = (char)toupper((unsigned char)nameStr[i]);
            up[n] = '\0';
        }

        if (svcBridge) {
            outKind = 3;
            outName = outHasRealName ? nameStr : "Bridge 0xFF10";
        } else if ((outHasRealName && (strstr(up, "IPHONE") || strstr(up, "IPAD"))) || mfgApplePhone) {
            outKind = 2;
            outName = outHasRealName ? nameStr : "iPhone / Apple";
        } else if ((outHasRealName && isLikelyPhoneName(nameStr.c_str())) || hasPhoneApp || mfgAndroid) {
            outKind = 1;
            outName = outHasRealName ? nameStr : (mfgLabel ? mfgLabel : "Android / Pixel");
        } else {
            // Allow ANY named BLE device or strong connectable nearby BLE device (unnamed Pixel/Android)
            outKind = 0;
            if (outHasRealName) {
                outName = nameStr;
            } else {
                std::string ms = dev->getAddress().toString();
                std::string tail = (ms.length() >= 5) ? ms.substr(ms.length() - 5) : ms;
                outName = "BLE " + tail;
            }
        }
        return true;
    }

    static int candidateTier(const PhoneBleDevice& d) {
        if (d.devKind == 3) return 4;
        if (d.hasRealName && (d.devKind == 1 || d.devKind == 2)) return 3;
        if (d.hasRealName) return 2;
        return 1;
    }

    static void sortCandidatesFast() {
        for (int i = 1; i < (int)S.phone.candidateCount; i++) {
            PhoneBleDevice key = S.phone.candidates[i];
            int keyTier = candidateTier(key);
            int j = i - 1;
            while (j >= 0) {
                int jTier = candidateTier(S.phone.candidates[j]);
                bool swapNeed = (keyTier > jTier) ||
                                (keyTier == jTier && key.rssi > S.phone.candidates[j].rssi);
                if (!swapNeed) break;
                S.phone.candidates[j + 1] = S.phone.candidates[j];
                j--;
            }
            S.phone.candidates[j + 1] = key;
        }
    }

    void begin() {
        if (initialized_) return;
        cmdMutex_ = xSemaphoreCreateMutex();
        Preferences p;
        if (p.begin("phone_ble", true)) {
            String mac = p.isKey("mac") ? p.getString("mac", "") : String("");
            String name = p.isKey("name") ? p.getString("name", "") : String("");
            uint8_t at = p.isKey("atype") ? p.getUChar("atype", 0) : 0;
            bool cli = p.isKey("client") ? p.getBool("client", false) : false;
            S.phone.routeMode = (PhoneRouteMode)min((uint8_t)1, p.isKey("rmode") ? p.getUChar("rmode", PHONE_NAV_DUCK) : (uint8_t)PHONE_NAV_DUCK);
            uint8_t outMode = p.isKey("outmode") ? p.getUChar("outmode", OUT_HUD_SPK) : (uint8_t)OUT_HUD_SPK;
            p.end();
            if (mac.length() >= 11) {
                strncpy(S.phone.bondedMac, mac.c_str(), sizeof(S.phone.bondedMac) - 1);
                S.phone.bondedMac[sizeof(S.phone.bondedMac) - 1] = '\0';
                strncpy(S.phone.bondedName, name.length() ? name.c_str() : mac.c_str(), sizeof(S.phone.bondedName) - 1);
                S.phone.bondedName[sizeof(S.phone.bondedName) - 1] = '\0';
                S.phone.bondedAddrType = at;
                S.phone.clientLink = cli;
                strncpy(targetMac_, S.phone.bondedMac, sizeof(targetMac_) - 1);
                strncpy(targetName_, S.phone.bondedName, sizeof(targetName_) - 1);
                targetAddrType_ = at;
                hasBonded_ = true;
                wantPhoneOut_ = (outMode == OUT_PHONE_BRIDGE);
                S.phone.state = PHN_ADV_WAIT;
            }
        }
        initialized_ = true;
        appendLogRing(S.phone.logLines, S.phone.logCount, "[0xFF10] Phone BLE Hub Ready");
        xTaskCreatePinnedToCore(taskEntry, "PhoneBleTask", 6144, this, 1, &taskHandle_, 0);
    }

    static void savePrefsValues(const char* mac, const char* name, uint8_t atype, bool clientLink,
                                PhoneRouteMode rmode, CopilotAudioOut outMode) {
        Preferences p;
        if (!p.begin("phone_ble", false)) return;
        p.putString("mac", mac ? mac : "");
        p.putString("name", name ? name : "");
        p.putUChar("atype", atype);
        p.putBool("client", clientLink);
        p.putUChar("rmode", (uint8_t)rmode);
        p.putUChar("outmode", (uint8_t)outMode);
        p.end();
    }

    void savePrefs() {
        char macSnap[20] = "", nameSnap[36] = "";
        uint8_t atSnap = 0;
        bool cliSnap = false;
        PhoneRouteMode rmodeSnap = PHONE_NAV_DUCK;
        CopilotAudioOut outSnap = OUT_HUD_SPK;
        withPhoneCamDataLock([&]() {
            strncpy(macSnap, S.phone.bondedMac, sizeof(macSnap) - 1);
            macSnap[sizeof(macSnap) - 1] = '\0';
            strncpy(nameSnap, S.phone.bondedName, sizeof(nameSnap) - 1);
            nameSnap[sizeof(nameSnap) - 1] = '\0';
            atSnap = S.phone.bondedAddrType;
            cliSnap = S.phone.clientLink;
            rmodeSnap = S.phone.routeMode;
            outSnap = wantPhoneOut_ ? OUT_PHONE_BRIDGE : OUT_HUD_SPK;
        });
        savePrefsValues(macSnap, nameSnap, atSnap, cliSnap, rmodeSnap, outSnap);
    }

    void disconnectClient() {
        if (cmdMutex_ && xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
            connectReq_ = false;
            manualDial_ = false;
            xSemaphoreGive(cmdMutex_);
        } else {
            connectReq_ = false;
            manualDial_ = false;
        }
        dropPending_ = false;
        abortPending_ = true;
        BleRadioCoordinator::instance().setManualDialPending(DIAL_OWNER_PHONE, false);
        if (pPhoneClient_ && pPhoneClient_->isConnected()) {
            pPhoneClient_->disconnect();
        }
        if (S.powerPhase == PHASE_SLEEP) {
            uint16_t ch = connHandle_.exchange(0xFFFF, std::memory_order_acq_rel);
            if (ch != 0xFFFF && BleRadioCoordinator::instance().getServer()) {
                BleRadioCoordinator::instance().getServer()->disconnect(ch);
            }
            phoneLinked_.store(false, std::memory_order_release);
        } else if (connHandle_.load(std::memory_order_acquire) == 0xFFFF) {
            phoneLinked_.store(false, std::memory_order_release);
        }
    }

    void startScan(uint32_t durSec = 4) {
        if (!initialized_) return;
        disconnectClient();
        BleRadioCoordinator::instance().cancelScan();
        if (xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
            connectReq_ = false;
            manualDial_ = false;
            abortPending_ = false;
            xSemaphoreGive(cmdMutex_);
        }
        portENTER_CRITICAL(&hudFastMux());
        S.phone.candidateCount = 0;
        portEXIT_CRITICAL(&hudFastMux());
        withPhoneCamDataLock([&]() {
            S.phone.focusIdx = 0;
            S.phone.failMsg[0] = '\0';
            S.phone.state = PHN_SCANNING;
        });
        phoneLinked_.store(false, std::memory_order_release);
        BleRadioCoordinator::instance().refreshAdvertising();
        BleRadioCoordinator::instance().requestScan(SCAN_PHONE, durSec);
        appendLogRing(S.phone.logLines, S.phone.logCount, "[GAP] Scanning Phones & BLE...");
    }

    void connectCandidate(int idx) {
        if (!initialized_) return;
        PhoneBleDevice cand = {};
        bool valid = false;
        portENTER_CRITICAL(&hudFastMux());
        if (idx >= 0 && idx < (int)S.phone.candidateCount) {
            cand = S.phone.candidates[idx];
            valid = true;
        }
        portEXIT_CRITICAL(&hudFastMux());
        if (!valid) return;

        BleRadioCoordinator::instance().cancelScan();
        disconnectClient();
        bool armed = false;
        if (xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(30)) == pdTRUE) {
            strncpy(targetMac_, cand.mac, sizeof(targetMac_) - 1);
            targetMac_[sizeof(targetMac_) - 1] = '\0';
            strncpy(targetName_, cand.name, sizeof(targetName_) - 1);
            targetName_[sizeof(targetName_) - 1] = '\0';
            targetAddrType_ = cand.addrType;
            targetKind_ = cand.devKind;
            strncpy(pendingPeerHint_, cand.name, sizeof(pendingPeerHint_) - 1);
            pendingPeerHint_[sizeof(pendingPeerHint_) - 1] = '\0';
            reconnectFails_ = 0;
            abortPending_ = false;
            manualDial_ = true;
            connectReq_ = true;
            BleRadioCoordinator::instance().setManualDialPending(DIAL_OWNER_PHONE, true);
            armed = true;
            xSemaphoreGive(cmdMutex_);
        }
        if (!armed) return;
        withPhoneCamDataLock([&]() {
            S.phone.failMsg[0] = '\0';
            S.phone.batteryPct = -1;
            S.phone.state = PHN_CONNECTING;
        });
        phoneLinked_.store(false, std::memory_order_release);
        BleRadioCoordinator::instance().refreshAdvertising();
        wakeTask();
        char logLine[64];
        snprintf(logLine, sizeof(logLine), "[GAP] Connecting %.24s...", cand.name);
        appendLogRing(S.phone.logLines, S.phone.logCount, logLine);
        Serial.printf("[PHN_BLE] Connecting target='%s' mac=%s type=%u kind=%u\n",
                      cand.name, cand.mac, (unsigned)cand.addrType, (unsigned)cand.devKind);
    }

    void armAdvertisingWait(bool focusIdxName = false) {
        if (focusIdxName) {
            int8_t fIdx = 0;
            withPhoneCamDataLock([&]() { fIdx = S.phone.focusIdx; });
            portENTER_CRITICAL(&hudFastMux());
            if (fIdx >= 0 && fIdx < (int8_t)S.phone.candidateCount) {
                strncpy(pendingPeerHint_, S.phone.candidates[fIdx].name, sizeof(pendingPeerHint_) - 1);
                pendingPeerHint_[sizeof(pendingPeerHint_) - 1] = '\0';
            }
            portEXIT_CRITICAL(&hudFastMux());
        }
        withPhoneCamDataLock([&]() {
            if (S.phone.state != PHN_LINKED) {
                S.phone.state = PHN_ADV_WAIT;
            }
        });
        BleRadioCoordinator::instance().refreshAdvertising();
        appendLogRing(S.phone.logLines, S.phone.logCount, "[ADV] T4S3_HUD 0xFF10 Open for Phone");
    }

    void forgetBond() {
        char macBuf[20] = "";
        uint8_t aType = 0;
        bool hasClientId = false;
        bool hasSrvId = false;
        NimBLEAddress clientIdAddr(std::string(""));
        NimBLEAddress srvIdAddr(std::string(""));
        if (pPhoneClient_ && pPhoneClient_->isConnected()) {
            clientIdAddr = pPhoneClient_->getConnInfo().getIdAddress();
            hasClientId = true;
        }
        uint16_t curCh = connHandle_.load(std::memory_order_acquire);
        if (curCh != 0xFFFF && BleRadioCoordinator::instance().getServer()) {
            srvIdAddr = BleRadioCoordinator::instance().getServer()->getPeerIDInfo(curCh).getIdAddress();
            hasSrvId = true;
        }
        withPhoneCamDataLock([&]() {
            strncpy(macBuf, S.phone.bondedMac, sizeof(macBuf) - 1);
            macBuf[sizeof(macBuf) - 1] = '\0';
            aType = S.phone.bondedAddrType;
        });
        disconnectClient();
        uint16_t dropCh = connHandle_.exchange(0xFFFF, std::memory_order_acq_rel);
        if (dropCh != 0xFFFF && BleRadioCoordinator::instance().getServer()) {
            BleRadioCoordinator::instance().getServer()->disconnect(dropCh);
        }
        if (hasClientId) NimBLEDevice::deleteBond(clientIdAddr);
        if (hasSrvId) NimBLEDevice::deleteBond(srvIdAddr);
        BleRadioCoordinator::deleteBondForMac(macBuf, aType);
        lastSavedConnHandle_ = 0xFFFF;
        lastSavedMac_[0] = '\0';
        hasBonded_ = false;
        wantPhoneOut_ = false;
        autoRetryLeft_ = 0;
        reconnectFails_ = 0;
        pendingPeerHint_[0] = '\0';
        phoneLinked_.store(false, std::memory_order_release);
        withPhoneCamDataLock([&]() {
            S.phone.bondedMac[0] = '\0';
            S.phone.bondedName[0] = '\0';
            S.phone.bondedAddrType = 0;
            S.phone.clientLink = false;
            S.phone.batteryPct = -1;
            S.phone.failMsg[0] = '\0';
            S.phone.state = PHN_UNPAIRED;
            S.copilotAudioOut = OUT_HUD_SPK;
        });
        Preferences p;
        if (p.begin("phone_ble", false)) {
            p.clear();
            p.end();
        }
        BleRadioCoordinator::instance().refreshAdvertising();
        appendLogRing(S.phone.logLines, S.phone.logCount, "[NVS] Forgot bonded Phone BLE");
    }

    void setDesiredAudioOut(bool usePhoneBridge) {
        char macSnap[20] = "", nameSnap[36] = "";
        uint8_t atSnap = 0;
        bool cliSnap = false;
        PhoneRouteMode rmodeSnap = PHONE_NAV_DUCK;
        withPhoneCamDataLock([&]() {
            wantPhoneOut_ = usePhoneBridge;
            S.copilotAudioOut = (usePhoneBridge && S.phone.state == PHN_LINKED)
                                    ? OUT_PHONE_BRIDGE
                                    : OUT_HUD_SPK;
            strncpy(macSnap, S.phone.bondedMac, sizeof(macSnap) - 1);
            macSnap[sizeof(macSnap) - 1] = '\0';
            strncpy(nameSnap, S.phone.bondedName, sizeof(nameSnap) - 1);
            nameSnap[sizeof(nameSnap) - 1] = '\0';
            atSnap = S.phone.bondedAddrType;
            cliSnap = S.phone.clientLink;
            rmodeSnap = S.phone.routeMode;
        });
        savePrefsValues(macSnap, nameSnap, atSnap, cliSnap, rmodeSnap,
                        usePhoneBridge ? OUT_PHONE_BRIDGE : OUT_HUD_SPK);
    }

    void toggleRouteProfile() {
        PhoneRouteMode nextRoute = PHONE_NAV_DUCK;
        bool linkedNow = false;
        char macSnap[20] = "", nameSnap[36] = "";
        uint8_t atSnap = 0;
        bool cliSnap = false;
        CopilotAudioOut outSnap = OUT_HUD_SPK;
        withPhoneCamDataLock([&]() {
            S.phone.routeMode = (S.phone.routeMode == PHONE_NAV_DUCK) ? PHONE_HFP_CALL : PHONE_NAV_DUCK;
            nextRoute = S.phone.routeMode;
            linkedNow = (S.phone.state == PHN_LINKED);
            strncpy(macSnap, S.phone.bondedMac, sizeof(macSnap) - 1);
            macSnap[sizeof(macSnap) - 1] = '\0';
            strncpy(nameSnap, S.phone.bondedName, sizeof(nameSnap) - 1);
            nameSnap[sizeof(nameSnap) - 1] = '\0';
            atSnap = S.phone.bondedAddrType;
            cliSnap = S.phone.clientLink;
            outSnap = wantPhoneOut_ ? OUT_PHONE_BRIDGE : OUT_HUD_SPK;
        });
        savePrefsValues(macSnap, nameSnap, atSnap, cliSnap, nextRoute, outSnap);
        appendLogRing(S.phone.logLines, S.phone.logCount,
                      nextRoute == PHONE_HFP_CALL ? "[AUDIO] Route: HFP Call (FM Cut-In)" : "[AUDIO] Route: Nav Duck (AA / BT)");
        if (nextRoute == PHONE_HFP_CALL && linkedNow) {
            AudioEngine::instance().playCarHfpChime();
        }
        showHudToast(nextRoute == PHONE_HFP_CALL ? "PHONE MODE: HFP CALL" : "PHONE MODE: NAV DUCK", COLOR_PURPLE, 1100);
    }

    void toggleCopilotOut() {
        bool wasLinked = false;
        CopilotAudioOut nextOut = OUT_HUD_SPK;
        PhoneRouteMode rmodeSnap = PHONE_NAV_DUCK;
        char macSnap[20] = "", nameSnap[36] = "";
        uint8_t atSnap = 0;
        bool cliSnap = false;
        withPhoneCamDataLock([&]() {
            if (S.phone.state == PHN_LINKED) {
                wasLinked = true;
                S.copilotAudioOut = (S.copilotAudioOut == OUT_PHONE_BRIDGE) ? OUT_HUD_SPK : OUT_PHONE_BRIDGE;
                wantPhoneOut_ = (S.copilotAudioOut == OUT_PHONE_BRIDGE);
                nextOut = S.copilotAudioOut;
                rmodeSnap = S.phone.routeMode;
                strncpy(macSnap, S.phone.bondedMac, sizeof(macSnap) - 1);
                macSnap[sizeof(macSnap) - 1] = '\0';
                strncpy(nameSnap, S.phone.bondedName, sizeof(nameSnap) - 1);
                nameSnap[sizeof(nameSnap) - 1] = '\0';
                atSnap = S.phone.bondedAddrType;
                cliSnap = S.phone.clientLink;
            }
        });
        if (wasLinked) {
            savePrefsValues(macSnap, nameSnap, atSnap, cliSnap, rmodeSnap, nextOut);
            if (nextOut == OUT_PHONE_BRIDGE && rmodeSnap == PHONE_HFP_CALL) {
                AudioEngine::instance().playCarHfpChime();
            }
            showHudToast(nextOut == OUT_PHONE_BRIDGE ? "OUT: PHONE BRIDGE" : "OUT: HUD MAX98357A",
                         nextOut == OUT_PHONE_BRIDGE ? COLOR_PURPLE : COLOR_EMERALD, 1200);
        } else {
            armAdvertisingWait(false);
            showHudToast("ADV 0xFF10 FOR PHONE", COLOR_CYAN, 1100);
        }
    }

    void testVoiceCue() {
        if (S.powerPhase == PHASE_SLEEP) return;
        if (S.audioMode == AUDIO_MUTED || S.audioMode == AUDIO_BEEP_ONLY || S.audioVolumePct == 0) {
            showHudToast(S.audioVolumePct == 0 ? "VOLUME IS 0% · RAISE IN SETUP" : "UNMUTE AUDIO FIRST", COLOR_AMBER, 1100);
            return;
        }
        if (S.phone.state == PHN_LINKED && S.copilotAudioOut == OUT_PHONE_BRIDGE) {
            if (S.phone.routeMode == PHONE_HFP_CALL) AudioEngine::instance().playCarHfpChime();
            AudioEngine::instance().enqueuePacenote(100, "R", 3, "CAUTION|CREST", true);
            showHudToast("BRIDGE TEST -> PHONE 0xFF11", COLOR_PURPLE, 1200);
        } else {
            AudioEngine::instance().enqueuePacenote(100, "R", 3, "CAUTION|CREST", true);
            showHudToast("LOCAL SPK TEST (NOT LINKED)", COLOR_AMBER, 1200);
        }
    }

    void sendCuePacket(uint8_t cmdType, uint8_t cueId, uint8_t flags, uint8_t extra) {
        if (!initialized_) return;
        if (!phoneLinked_.load(std::memory_order_acquire)) return;
        uint8_t pkt[4] = { cmdType, cueId, flags, extra };
        if (BleRadioCoordinator::instance().notifyPhoneCue(pkt, sizeof(pkt))) {
            portENTER_CRITICAL(&hudFastMux());
            S.phone.txCuePkts++;
            portEXIT_CRITICAL(&hudFastMux());
        }
    }

    void step10HzTelemetry() {
        if (!initialized_) return;
        if (!phoneLinked_.load(std::memory_order_acquire)) return;
        uint8_t pkt[20];
        bool ready = false;
        withPhoneCamDataLock([&]() {
            if (S.powerPhase == PHASE_SLEEP || S.phone.state != PHN_LINKED) return;
            ready = true;
            uint16_t spd10 = (uint16_t)constrain((int)roundf(S.speedKph * 10.0f), 0, 65000);
            int16_t dCs = (int16_t)constrain((int)roundf(S.deltaSec * 100.0f), -32000, 32000);
            int16_t lat100 = (int16_t)constrain((int)roundf(S.latG * 100.0f), -32000, 32000);
            int16_t lng100 = (int16_t)constrain((int)roundf(S.longG * 100.0f), -32000, 32000);
            float clampedDistM = isfinite(S.distMeters) ? constrain(S.distMeters, 0.0f, 65535.0f) : 0.0f;
            uint16_t distM = (uint16_t)min(65535UL, (unsigned long)lroundf(clampedDistM));
            pkt[0] = 'T';
            pkt[1] = '5';
            pkt[2] = (uint8_t)(spd10 & 0xFF);
            pkt[3] = (uint8_t)(spd10 >> 8);
            pkt[4] = (uint8_t)(S.rpm & 0xFF);
            pkt[5] = (uint8_t)(S.rpm >> 8);
            pkt[6] = S.gear;
            pkt[7] = (uint8_t)((S.stageIdx & 0x0F) | ((S.runState & 0x03) << 4) | (S.gpsFixOk ? 0x40 : 0) | (S.obdOk ? 0x80 : 0));
            pkt[8] = (uint8_t)(dCs & 0xFF);
            pkt[9] = (uint8_t)((uint16_t)dCs >> 8);
            pkt[10] = (uint8_t)(lat100 & 0xFF);
            pkt[11] = (uint8_t)((uint16_t)lat100 >> 8);
            pkt[12] = (uint8_t)(lng100 & 0xFF);
            pkt[13] = (uint8_t)((uint16_t)lng100 >> 8);
            pkt[14] = S.activePacenoteIdx;
            pkt[15] = (uint8_t)((int8_t)constrain((int)S.ectC, -40, 125));
            pkt[16] = (uint8_t)(distM & 0xFF);
            pkt[17] = (uint8_t)(distM >> 8);
            const StageDef activeSt = hudResolveStage(S);
        pkt[18] = (uint8_t)((S.cam.state == CAM_LINKED ? 0x01 : 0) |
                            (S.cam.recording ? 0x02 : 0) |
                            (((uint8_t)S.cam.bondedProto & 0x07) << 2) |
                            (((uint8_t)activeSt.type & 0x03) << 5) |
                            (S.freeGateSeparated ? 0x80 : 0));
            pkt[19] = telemSeq_++;
        });
        if (!ready) return;
        if (BleRadioCoordinator::instance().notifyPhoneTelem(pkt, sizeof(pkt))) {
            portENTER_CRITICAL(&hudFastMux());
            S.phone.txTelemPkts++;
            portEXIT_CRITICAL(&hudFastMux());
        }
    }

    // Scan / Server Callbacks from BleRadioCoordinator
    void handleScanResult(NimBLEAdvertisedDevice* dev) {
        if (!dev) return;
        std::string macStr = dev->getAddress().toString();
        std::string nameStr = dev->getName();
        std::string dispName;
        uint8_t kind = 0;
        bool hasRealName = false;
        if (!classifyPhoneDevice(dev, nameStr, dispName, kind, hasRealName)) return;

        int8_t rssi = (int8_t)dev->getRSSI();
        uint8_t aType = dev->getAddressType();
        int newTier = (kind == 3) ? 4 : ((hasRealName && (kind == 1 || kind == 2)) ? 3 : (hasRealName ? 2 : 1));

        portENTER_CRITICAL(&hudFastMux());
        for (uint8_t i = 0; i < S.phone.candidateCount; i++) {
            if (strcasecmp(S.phone.candidates[i].mac, macStr.c_str()) == 0) {
                PhoneBleDevice& ex = S.phone.candidates[i];
                ex.rssi = rssi;
                ex.addrType = aType;
                if (hasRealName && !ex.hasRealName) {
                    strncpy(ex.name, dispName.c_str(), sizeof(ex.name) - 1);
                    ex.name[sizeof(ex.name) - 1] = '\0';
                    ex.hasRealName = true;
                }
                if (kind > ex.devKind) {
                    ex.devKind = kind;
                }
                ex.isCompat = (ex.devKind >= 1 || ex.hasRealName);
                sortCandidatesFast();
                portEXIT_CRITICAL(&hudFastMux());
                return;
            }
        }
        bool canAdd = (S.phone.candidateCount < 10);
        if (!canAdd) {
            int lastTier = candidateTier(S.phone.candidates[9]);
            if (newTier > lastTier || (newTier == lastTier && rssi > S.phone.candidates[9].rssi)) {
                canAdd = true;
            }
        }
        if (canAdd) {
            uint8_t slot = (S.phone.candidateCount < 10) ? S.phone.candidateCount++ : 9;
            PhoneBleDevice& c = S.phone.candidates[slot];
            strncpy(c.name, dispName.c_str(), sizeof(c.name) - 1);
            c.name[sizeof(c.name) - 1] = '\0';
            strncpy(c.mac, macStr.c_str(), sizeof(c.mac) - 1);
            c.mac[sizeof(c.mac) - 1] = '\0';
            c.addrType = aType;
            c.rssi = rssi;
            c.devKind = kind;
            c.hasRealName = hasRealName;
            c.isCompat = true;
            sortCandidatesFast();
        }
        portEXIT_CRITICAL(&hudFastMux());
    }

    void onScanComplete() {
        if (BleRadioCoordinator::instance().isScanningOwner(SCAN_PHONE)) return;
        portENTER_CRITICAL(&hudFastMux());
        uint8_t candCount = S.phone.candidateCount;
        portEXIT_CRITICAL(&hudFastMux());
        withPhoneCamDataLock([&]() {
            if (S.phone.state == PHN_SCANNING && !connectReq_) {
                S.phone.state = (candCount > 0) ? PHN_LIST : PHN_ADV_WAIT;
                char msg[56];
                if (candCount > 0) {
                    snprintf(msg, sizeof(msg), "[GAP] Found %u BLE/Phone devs", (unsigned)candCount);
                } else {
                    snprintf(msg, sizeof(msg), "[ADV] 0xFF10 Open for Phone");
                }
                appendLogRing(S.phone.logLines, S.phone.logCount, msg);
            }
        });
    }

    // Lightweight NimBLE Host callbacks: enqueue onto PhoneBleTask (NEVER lock xDataMutex / advMutex_ / NVS here)
    void handleServerConnect(uint16_t connHandle, const char* mac) {
        PhoneSrvEvt ev = {};
        ev.kind = PHN_SRV_CONNECT;
        ev.connHandle = connHandle;
        if (mac) {
            strncpy(ev.mac, mac, sizeof(ev.mac) - 1);
            ev.mac[sizeof(ev.mac) - 1] = '\0';
        }
        pushSrvEvt(ev);
    }

    void handleSubscribe(uint16_t uuid16, uint16_t connHandle, const char* mac, uint16_t subVal) {
        if (uuid16 != 0xFF11 && uuid16 != 0xFF12) return;
        PhoneSrvEvt ev = {};
        ev.kind = PHN_SRV_SUBSCRIBE;
        ev.connHandle = connHandle;
        ev.uuid16 = uuid16;
        ev.subVal = subVal;
        if (mac) {
            strncpy(ev.mac, mac, sizeof(ev.mac) - 1);
            ev.mac[sizeof(ev.mac) - 1] = '\0';
        }
        pushSrvEvt(ev);
    }

    void handleDisconnect(uint16_t connHandle) {
        if (connHandle == 0xFFFF) return;
        PhoneSrvEvt ev = {};
        ev.kind = PHN_SRV_DISCONNECT;
        ev.connHandle = connHandle;
        pushSrvEvt(ev);
    }

    void handleRemoteWrite(uint16_t uuid16, uint16_t connHandle, const char* mac, const uint8_t* data, size_t len) {
        if (uuid16 != 0xFF13 || !data || len == 0) return;
        uint8_t op = data[0];
        uint8_t arg = (len > 1) ? data[1] : 0;
        BleRadioCoordinator::instance().pushPhoneRemoteCmd(op, arg);
        PhoneSrvEvt ev = {};
        ev.kind = PHN_SRV_WRITE;
        ev.connHandle = connHandle;
        ev.uuid16 = uuid16;
        ev.opcode = op;
        if (mac) {
            strncpy(ev.mac, mac, sizeof(ev.mac) - 1);
            ev.mac[sizeof(ev.mac) - 1] = '\0';
        }
        pushSrvEvt(ev);
    }

    uint16_t connHandle() const { return connHandle_.load(std::memory_order_acquire); }

private:
    PhoneBridgeEngine() = default;
    enum PhoneSrvEvtKind : uint8_t {
        PHN_SRV_CONNECT = 1,
        PHN_SRV_DISCONNECT = 2,
        PHN_SRV_SUBSCRIBE = 3,
        PHN_SRV_WRITE = 4
    };
    struct PhoneSrvEvt {
        uint8_t kind;
        uint16_t connHandle;
        uint16_t uuid16;
        uint16_t subVal;
        uint8_t opcode;
        char mac[20];
    };
    struct PendingPeer {
        uint16_t handle = 0xFFFF;
        char mac[20] = "";
    };
    static constexpr size_t SRV_EVT_CAP = 16;

    bool initialized_ = false;
    bool hasBonded_ = false;
    bool wantPhoneOut_ = true;
    std::atomic<bool> phoneLinked_{false};
    TaskHandle_t taskHandle_ = nullptr;
    SemaphoreHandle_t cmdMutex_ = nullptr;
    mutable portMUX_TYPE srvEvtMux_ = portMUX_INITIALIZER_UNLOCKED;
    NimBLEClient* pPhoneClient_ = nullptr;
    std::atomic<uint16_t> connHandle_{0xFFFF};
    uint16_t lastSavedConnHandle_ = 0xFFFF;
    char lastSavedMac_[20] = "";
    uint8_t telemSeq_ = 0;
    uint8_t targetAddrType_ = 0;
    uint8_t targetKind_ = 0;
    uint8_t autoRetryLeft_ = 0;
    uint8_t reconnectFails_ = 0;
    uint32_t nextReconnectMs_ = 0;
    uint32_t lastTelemPushMs_ = 0;
    volatile bool connectReq_ = false;
    volatile bool manualDial_ = false;
    volatile bool dropPending_ = false;
    volatile bool abortPending_ = false;
    char targetMac_[20] = "";
    char targetName_[36] = "Phone";
    char pendingPeerHint_[36] = "";
    PhoneSrvEvt srvEvtQ_[SRV_EVT_CAP] = {};
    uint8_t srvEvtHead_ = 0;
    uint8_t srvEvtTail_ = 0;
    uint8_t srvEvtCount_ = 0;
    PendingPeer pendingPeers_[6] = {};

    void wakeTask() {
        if (taskHandle_) xTaskNotifyGive(taskHandle_);
    }

    void pushSrvEvt(const PhoneSrvEvt& ev) {
        // Reserve 4 queue slots for lifecycle events so bursty 0xFF13 writes never drop CONNECT/SUBSCRIBE/DISCONNECT
        const size_t limit = (ev.kind == PHN_SRV_WRITE) ? (SRV_EVT_CAP - 4U) : SRV_EVT_CAP;
        portENTER_CRITICAL(&srvEvtMux_);
        if (srvEvtCount_ < limit) {
            srvEvtQ_[srvEvtTail_] = ev;
            srvEvtTail_ = (uint8_t)((srvEvtTail_ + 1U) % SRV_EVT_CAP);
            srvEvtCount_++;
        }
        portEXIT_CRITICAL(&srvEvtMux_);
        wakeTask();
    }

    bool popSrvEvt(PhoneSrvEvt& out) {
        bool ok = false;
        portENTER_CRITICAL(&srvEvtMux_);
        if (srvEvtCount_ > 0) {
            out = srvEvtQ_[srvEvtHead_];
            srvEvtHead_ = (uint8_t)((srvEvtHead_ + 1U) % SRV_EVT_CAP);
            srvEvtCount_--;
            ok = true;
        }
        portEXIT_CRITICAL(&srvEvtMux_);
        return ok;
    }

    void trackPendingPeer(uint16_t handle, const char* mac) {
        if (handle == 0xFFFF) return;
        for (auto& pp : pendingPeers_) {
            if (pp.handle == handle) {
                if (mac && mac[0]) {
                    strncpy(pp.mac, mac, sizeof(pp.mac) - 1);
                    pp.mac[sizeof(pp.mac) - 1] = '\0';
                }
                return;
            }
        }
        for (auto& pp : pendingPeers_) {
            if (pp.handle == 0xFFFF) {
                pp.handle = handle;
                if (mac && mac[0]) {
                    strncpy(pp.mac, mac, sizeof(pp.mac) - 1);
                    pp.mac[sizeof(pp.mac) - 1] = '\0';
                } else {
                    pp.mac[0] = '\0';
                }
                return;
            }
        }
        pendingPeers_[0].handle = handle;
        strncpy(pendingPeers_[0].mac, mac ? mac : "", sizeof(pendingPeers_[0].mac) - 1);
        pendingPeers_[0].mac[sizeof(pendingPeers_[0].mac) - 1] = '\0';
    }

    const char* lookupPendingPeerMac(uint16_t handle) const {
        for (const auto& pp : pendingPeers_) {
            if (pp.handle == handle && pp.mac[0]) return pp.mac;
        }
        return "";
    }

    void clearPendingPeer(uint16_t handle) {
        for (auto& pp : pendingPeers_) {
            if (pp.handle == handle) {
                pp.handle = 0xFFFF;
                pp.mac[0] = '\0';
            }
        }
    }

    void promoteServerPhoneLinked(uint16_t handle, const char* mac, const char* readyLog) {
        if (handle == 0xFFFF) return;
        const bool alreadyThisHandle = (connHandle_.load(std::memory_order_acquire) == handle &&
                                        phoneLinked_.load(std::memory_order_acquire));
        char macSnap[20] = "", nameSnap[36] = "";
        uint8_t atSnap = 0;
        bool cliSnap = false;
        PhoneRouteMode rmodeSnap = PHONE_NAV_DUCK;
        CopilotAudioOut outSnap = OUT_HUD_SPK;
        withPhoneCamDataLock([&]() {
            connHandle_.store(handle, std::memory_order_release);
            if (mac && mac[0]) {
                strncpy(S.phone.bondedMac, mac, sizeof(S.phone.bondedMac) - 1);
                S.phone.bondedMac[sizeof(S.phone.bondedMac) - 1] = '\0';
            }
            if (pendingPeerHint_[0] || !S.phone.bondedName[0] || strcmp(S.phone.bondedName, "Phone (BT)") == 0) {
                strncpy(S.phone.bondedName, pendingPeerHint_[0] ? pendingPeerHint_ : "Phone Bridge (0xFF10)", sizeof(S.phone.bondedName) - 1);
                S.phone.bondedName[sizeof(S.phone.bondedName) - 1] = '\0';
            }
            hasBonded_ = true;
            S.phone.clientLink = false;
            S.phone.state = PHN_LINKED;
            S.phone.failMsg[0] = '\0';
            S.copilotAudioOut = wantPhoneOut_ ? OUT_PHONE_BRIDGE : OUT_HUD_SPK;
            strncpy(macSnap, S.phone.bondedMac, sizeof(macSnap) - 1);
            macSnap[sizeof(macSnap) - 1] = '\0';
            strncpy(nameSnap, S.phone.bondedName, sizeof(nameSnap) - 1);
            nameSnap[sizeof(nameSnap) - 1] = '\0';
            atSnap = S.phone.bondedAddrType;
            cliSnap = S.phone.clientLink;
            rmodeSnap = S.phone.routeMode;
            outSnap = S.copilotAudioOut;
        });
        phoneLinked_.store(true, std::memory_order_release);
        reconnectFails_ = 0;

        // Deduplicate NVS flash writes when 0xFF11 and 0xFF12 subscribe back-to-back on the same handle
        const bool needSave = macSnap[0] && (lastSavedConnHandle_ != handle || strcasecmp(lastSavedMac_, macSnap) != 0);
        if (needSave) {
            savePrefsValues(macSnap, nameSnap, atSnap, cliSnap, rmodeSnap, outSnap);
            lastSavedConnHandle_ = handle;
            strncpy(lastSavedMac_, macSnap, sizeof(lastSavedMac_) - 1);
            lastSavedMac_[sizeof(lastSavedMac_) - 1] = '\0';
        }
        if (!alreadyThisHandle) {
            appendLogRing(S.phone.logLines, S.phone.logCount, readyLog ? readyLog : "[READY] Phone Bridge Linked");
            showHudToast("PHONE BRIDGE LINKED!", COLOR_PURPLE, 1200);
        }
    }

    void drainSrvEvents() {
        PhoneSrvEvt ev = {};
        bool needAdvRefresh = false;
        while (popSrvEvt(ev)) {
            if (ev.kind == PHN_SRV_CONNECT) {
                // Defer PHN_LINKED & bond update until peer subscribes 0xFF11/0xFF12 or writes 0xFF13
                trackPendingPeer(ev.connHandle, ev.mac);
                needAdvRefresh = true;
            } else if (ev.kind == PHN_SRV_SUBSCRIBE) {
                if (ev.subVal > 0) {
                    const char* useMac = ev.mac[0] ? ev.mac : lookupPendingPeerMac(ev.connHandle);
                    promoteServerPhoneLinked(ev.connHandle, useMac, "[READY] Phone Subscribed 0xFF11/12");
                } else if (ev.connHandle == connHandle_.load(std::memory_order_acquire) &&
                           BleRadioCoordinator::instance().getPhoneSubCount() == 0 &&
                           (!pPhoneClient_ || !pPhoneClient_->isConnected())) {
                    phoneLinked_.store(false, std::memory_order_release);
                    lastSavedConnHandle_ = 0xFFFF;
                    withPhoneCamDataLock([&]() {
                        S.copilotAudioOut = OUT_HUD_SPK;
                        S.phone.state = hasBonded_ ? PHN_LOST : PHN_ADV_WAIT;
                    });
                    appendLogRing(S.phone.logLines, S.phone.logCount, "[CCCD] Phone Unsubscribed -> HUD Spk");
                }
            } else if (ev.kind == PHN_SRV_WRITE) {
                uint16_t curCh = connHandle_.load(std::memory_order_acquire);
                if (curCh != 0xFFFF && ev.connHandle != curCh) continue;
                withPhoneCamDataLock([&]() { S.phone.lastRxOpcode = ev.opcode; });
                if (curCh == 0xFFFF || !phoneLinked_.load(std::memory_order_acquire)) {
                    const char* useMac = ev.mac[0] ? ev.mac : lookupPendingPeerMac(ev.connHandle);
                    promoteServerPhoneLinked(ev.connHandle, useMac, "[READY] Phone 0xFF13 Active");
                }
            } else if (ev.kind == PHN_SRV_DISCONNECT) {
                clearPendingPeer(ev.connHandle);
                uint16_t expectedCh = ev.connHandle;
                if (connHandle_.compare_exchange_strong(expectedCh, 0xFFFF, std::memory_order_acq_rel)) {
                    lastSavedConnHandle_ = 0xFFFF;
                    if (!pPhoneClient_ || !pPhoneClient_->isConnected()) {
                        phoneLinked_.store(false, std::memory_order_release);
                        bool wasLinked = false;
                        withPhoneCamDataLock([&]() {
                            S.copilotAudioOut = OUT_HUD_SPK;
                            if (S.phone.state == PHN_LINKED) {
                                S.phone.state = hasBonded_ ? PHN_LOST : PHN_ADV_WAIT;
                                wasLinked = true;
                            }
                        });
                        if (wasLinked) {
                            appendLogRing(S.phone.logLines, S.phone.logCount, "[GAP] Phone Dropped -> MAX98357A Fallback");
                        }
                    }
                }
                needAdvRefresh = true;
            }
        }
        if (needAdvRefresh && S.powerPhase != PHASE_SLEEP) {
            BleRadioCoordinator::instance().refreshAdvertising();
        }
    }

    class PhoneClientCb : public NimBLEClientCallbacks {
        void onConnect(NimBLEClient* /*c*/) override {}
        void onDisconnect(NimBLEClient* /*c*/) override {
            PhoneBridgeEngine::instance().onCentralNimbleDisconnect();
        }
    };
    PhoneClientCb phoneClientCb_;

    void onCentralNimbleDisconnect() {
        dropPending_ = true;
        wakeTask();
    }

    void onCentralDropHandled() {
        if (abortPending_ || connectReq_) return;
        bool wasLinked = false;
        withPhoneCamDataLock([&]() {
            if (connHandle_.load(std::memory_order_acquire) != 0xFFFF) return;
            if (S.phone.state == PHN_LINKED) {
                wasLinked = true;
                S.copilotAudioOut = OUT_HUD_SPK;
                S.phone.batteryPct = -1;
                S.phone.state = hasBonded_ ? PHN_LOST : PHN_ADV_WAIT;
            }
        });
        if (wasLinked) {
            phoneLinked_.store(false, std::memory_order_release);
            reconnectFails_ = 1;
            nextReconnectMs_ = millis() + BleRadioCoordinator::backoffMsForAttempt(1);
            appendLogRing(S.phone.logLines, S.phone.logCount, "[GAP] Phone Link Dropped");
        }
    }

    bool connectCentralPhone(bool isManual, bool& outRadioBusy) {
        outRadioBusy = false;
        auto& coord = BleRadioCoordinator::instance();
        if (!isManual && (coord.isManualDialPending() || coord.isObdAutoDialPending())) {
            outRadioBusy = true;
            return false;
        }
        bool dialLocked = coord.takeDialLock(isManual ? 8000 : 2500);
        if (!dialLocked) {
            if (isManual) {
                coord.setManualDialPending(DIAL_OWNER_PHONE, false);
                withPhoneCamDataLock([&]() { snprintf(S.phone.failMsg, sizeof(S.phone.failMsg), "BLE RADIO BUSY"); });
                appendLogRing(S.phone.logLines, S.phone.logCount, "[ERR] Phone Dial Busy");
            } else {
                outRadioBusy = true;
            }
            return false;
        }
        bool dialHeld = true;
        auto releaseDial = [&]() {
            if (dialHeld) {
                dialHeld = false;
                if (isManual) coord.setManualDialPending(DIAL_OWNER_PHONE, false);
                coord.giveDialLock();
            }
        };

        char dialMac[20] = "";
        char dialName[36] = "Phone";
        uint8_t usedType = 0;
        if (!cmdMutex_ || xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(30)) == pdTRUE) {
            strncpy(dialMac, targetMac_, sizeof(dialMac) - 1);
            dialMac[sizeof(dialMac) - 1] = '\0';
            strncpy(dialName, targetName_, sizeof(dialName) - 1);
            dialName[sizeof(dialName) - 1] = '\0';
            usedType = targetAddrType_;
            if (cmdMutex_) xSemaphoreGive(cmdMutex_);
        }
        if (!dialMac[0] || abortPending_ || S.powerPhase == PHASE_SLEEP) {
            releaseDial();
            return false;
        }

        if (!pPhoneClient_) {
            pPhoneClient_ = NimBLEDevice::createClient();
            if (!pPhoneClient_) {
                withPhoneCamDataLock([&]() { snprintf(S.phone.failMsg, sizeof(S.phone.failMsg), "BLE CLIENT ALLOC FAIL"); });
                appendLogRing(S.phone.logLines, S.phone.logCount, "[ERR] createClient failed");
                releaseDial();
                return false;
            }
            pPhoneClient_->setClientCallbacks(&phoneClientCb_, false);
            pPhoneClient_->setConnectionParams(12, 24, 0, 450);
            pPhoneClient_->setConnectTimeout(6);
        }

        if (pPhoneClient_->isConnected()) pPhoneClient_->disconnect();

        NimBLEAddress addr1(std::string(dialMac), usedType);
        Serial.printf("[PHN_BLE] Dialing %s (type=%u)...\n", dialMac, (unsigned)usedType);
        bool ok = pPhoneClient_->connect(addr1, true);
        if (!ok && !abortPending_) {
            int err1 = pPhoneClient_->getLastError();
            uint8_t altType = (usedType == 0) ? 1 : 0;
            Serial.printf("[PHN_BLE] Attempt 1 failed rc=%d, trying type=%u...\n", err1, (unsigned)altType);
            vTaskDelay(pdMS_TO_TICKS(140));
            NimBLEAddress addr2(std::string(dialMac), altType);
            ok = pPhoneClient_->connect(addr2, true);
            if (ok) usedType = altType;
        }

        if (!ok || abortPending_ || !pPhoneClient_->isConnected()) {
            int err2 = pPhoneClient_->getLastError();
            if (pPhoneClient_->isConnected()) pPhoneClient_->disconnect();
            releaseDial();
            if (abortPending_) return false;
            Serial.printf("[PHN_BLE] Connect failed rc=%d\n", err2);
            withPhoneCamDataLock([&]() {
                snprintf(S.phone.failMsg, sizeof(S.phone.failMsg), "PHONE CONNECT TIMEOUT (%d)", err2);
            });
            appendLogRing(S.phone.logLines, S.phone.logCount, "[ERR] Phone Connect Timeout");
            return false;
        }

        appendLogRing(S.phone.logLines, S.phone.logCount, "[GAP] Connected · Discovering GATT...");
        std::vector<NimBLERemoteService*>* svcs = pPhoneClient_->getServices(true);
        bool hasBridge = false;
        int8_t batt = -1;

        if (svcs) {
            for (NimBLERemoteService* s : *svcs) {
                if (!s) continue;
                NimBLEUUID u = s->getUUID();
                if (u.equals(NimBLEUUID((uint16_t)0x1800))) {
                    NimBLERemoteCharacteristic* nameCh = s->getCharacteristic(NimBLEUUID((uint16_t)0x2A00));
                    if (nameCh && nameCh->canRead()) {
                        std::string devNm = nameCh->readValue();
                        if (!devNm.empty() && devNm.length() <= 35) {
                            bool printable = true;
                            for (unsigned char ch : devNm) {
                                if (ch < 0x20 || ch > 0x7E) { printable = false; break; }
                            }
                            if (printable) {
                                strncpy(dialName, devNm.c_str(), sizeof(dialName) - 1);
                                dialName[sizeof(dialName) - 1] = '\0';
                            }
                        }
                    }
                } else if (u.equals(NimBLEUUID((uint16_t)0xFF10))) {
                    hasBridge = true;
                } else if (u.equals(NimBLEUUID((uint16_t)0x180F))) {
                    NimBLERemoteCharacteristic* batCh = s->getCharacteristic(NimBLEUUID((uint16_t)0x2A19));
                    if (batCh && batCh->canRead()) {
                        std::string bv = batCh->readValue();
                        if (!bv.empty() && (uint8_t)bv[0] <= 100) {
                            batt = (int8_t)(uint8_t)bv[0];
                        }
                    }
                }
            }
        }

        // Trigger OS Bluetooth pairing prompt when connecting to any phone so RPAs/GATT bond cleanly
        if (!abortPending_ && pPhoneClient_->isConnected() && !pPhoneClient_->getConnInfo().isEncrypted()) {
            appendLogRing(S.phone.logLines, S.phone.logCount, "[GAP] Requesting Phone Pair...");
            bool secOk = pPhoneClient_->secureConnection();
            if (secOk) {
                appendLogRing(S.phone.logLines, S.phone.logCount, "[BOND] Paired & Encrypted OK");
                if (batt < 0 && pPhoneClient_->isConnected()) {
                    NimBLERemoteService* bs = pPhoneClient_->getService(NimBLEUUID((uint16_t)0x180F));
                    if (bs) {
                        NimBLERemoteCharacteristic* batCh = bs->getCharacteristic(NimBLEUUID((uint16_t)0x2A19));
                        if (batCh && batCh->canRead()) {
                            std::string bv = batCh->readValue();
                            if (!bv.empty() && (uint8_t)bv[0] <= 100) batt = (int8_t)(uint8_t)bv[0];
                        }
                    }
                }
            } else if (pPhoneClient_->isConnected()) {
                appendLogRing(S.phone.logLines, S.phone.logCount, "[GAP] Linked (Open GATT)");
            }
        }

        if (abortPending_ || !pPhoneClient_->isConnected()) {
            if (pPhoneClient_->isConnected()) pPhoneClient_->disconnect();
            releaseDial();
            if (abortPending_) return false;
            withPhoneCamDataLock([&]() {
                snprintf(S.phone.failMsg, sizeof(S.phone.failMsg), "PAIRING CANCELLED ON PHONE");
            });
            appendLogRing(S.phone.logLines, S.phone.logCount, "[ERR] Phone Pairing Dropped");
            return false;
        }

        releaseDial();

        if (!cmdMutex_ || xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(30)) == pdTRUE) {
            if (!connectReq_) {
                strncpy(targetName_, dialName, sizeof(targetName_) - 1);
                targetName_[sizeof(targetName_) - 1] = '\0';
                targetAddrType_ = usedType;
            }
            if (cmdMutex_) xSemaphoreGive(cmdMutex_);
        }

        PhoneRouteMode rmSnap = PHONE_NAV_DUCK;
        CopilotAudioOut outSnap = OUT_HUD_SPK;
        withPhoneCamDataLock([&]() {
            strncpy(S.phone.bondedMac, dialMac, sizeof(S.phone.bondedMac) - 1);
            S.phone.bondedMac[sizeof(S.phone.bondedMac) - 1] = '\0';
            strncpy(S.phone.bondedName, dialName, sizeof(S.phone.bondedName) - 1);
            S.phone.bondedName[sizeof(S.phone.bondedName) - 1] = '\0';
            S.phone.bondedAddrType = usedType;
            S.phone.clientLink = true;
            S.phone.batteryPct = batt;
            hasBonded_ = true;
            S.phone.state = PHN_LINKED;
            S.phone.failMsg[0] = '\0';
            if (hasBridge && wantPhoneOut_) S.copilotAudioOut = OUT_PHONE_BRIDGE;
            rmSnap = S.phone.routeMode;
            outSnap = S.copilotAudioOut;
        });
        phoneLinked_.store(true, std::memory_order_release);
        autoRetryLeft_ = 4;
        reconnectFails_ = 0;
        savePrefsValues(dialMac, dialName, usedType, true, rmSnap, outSnap);
        char readyMsg[64];
        snprintf(readyMsg, sizeof(readyMsg), "[READY] Linked %.26s", dialName);
        appendLogRing(S.phone.logLines, S.phone.logCount, readyMsg);
        showHudToast("PHONE BLE LINKED!", COLOR_PURPLE, 1200);
        return true;
    }

    static void taskEntry(void* arg) {
        static_cast<PhoneBridgeEngine*>(arg)->taskLoop();
    }

    void taskLoop() {
        for (;;) {
            if (S.powerPhase == PHASE_SLEEP) {
                vTaskDelay(pdMS_TO_TICKS(100));
                continue;
            }
            drainSrvEvents();
            if (dropPending_) {
                dropPending_ = false;
                onCentralDropHandled();
            }

            auto& coord = BleRadioCoordinator::instance();
            bool startDial = false;
            bool isManual = false;
            if (!coord.isScanning() && (!cmdMutex_ || xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(15)) == pdTRUE)) {
                if (connectReq_ && (manualDial_ || (!coord.isManualDialPending() && !coord.isObdAutoDialPending()))) {
                    startDial = true;
                    isManual = manualDial_;
                    connectReq_ = false;
                    manualDial_ = false;
                }
                if (cmdMutex_) xSemaphoreGive(cmdMutex_);
            }
            if (startDial) {
                dropPending_ = false;
                bool radioBusy = false;
                bool ok = connectCentralPhone(isManual, radioBusy);
                if (!ok) {
                    if (!abortPending_) {
                        withPhoneCamDataLock([&]() {
                            if (S.phone.state == PHN_CONNECTING) {
                                S.phone.state = PHN_FAILED;
                            }
                        });
                    }
                }
            }
            PhoneBleState pst = PHN_UNPAIRED;
            bool cli = false;
            withPhoneCamDataLock([&]() {
                pst = S.phone.state;
                cli = S.phone.clientLink;
            });
            if (pst == PHN_LINKED && cli && (!pPhoneClient_ || !pPhoneClient_->isConnected()) &&
                connHandle_.load(std::memory_order_acquire) == 0xFFFF) {
                dropPending_ = false;
                onCentralDropHandled();
            } else if (pst == PHN_LOST && cli && hasBonded_ && autoRetryLeft_ > 0 &&
                       !coord.isScanning() && !coord.isManualDialPending() &&
                       !coord.isObdAutoDialPending() &&
                       (int32_t)(millis() - nextReconnectMs_) >= 0) {
                char bMac[20] = "";
                char bName[36] = "";
                uint8_t bAddrType = 0;
                withPhoneCamDataLock([&]() {
                    strncpy(bMac, S.phone.bondedMac, sizeof(bMac) - 1);
                    bMac[sizeof(bMac) - 1] = '\0';
                    strncpy(bName, S.phone.bondedName, sizeof(bName) - 1);
                    bName[sizeof(bName) - 1] = '\0';
                    bAddrType = S.phone.bondedAddrType;
                });
                bool restored = false;
                if (bMac[0] && (!cmdMutex_ || xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(30)) == pdTRUE)) {
                    if (!connectReq_) {
                        strncpy(targetMac_, bMac, sizeof(targetMac_) - 1);
                        targetMac_[sizeof(targetMac_) - 1] = '\0';
                        strncpy(targetName_, bName[0] ? bName : bMac, sizeof(targetName_) - 1);
                        targetName_[sizeof(targetName_) - 1] = '\0';
                        targetAddrType_ = bAddrType;
                        abortPending_ = false;
                        restored = true;
                    }
                    if (cmdMutex_) xSemaphoreGive(cmdMutex_);
                }
                if (restored) {
                    bool radioBusy = false;
                    if (!connectCentralPhone(false, radioBusy)) {
                        if (radioBusy) {
                            nextReconnectMs_ = millis() + 1000UL;
                        } else {
                            autoRetryLeft_--;
                            if (reconnectFails_ < 4U) reconnectFails_++;
                            withPhoneCamDataLock([&]() {
                                S.phone.state = (autoRetryLeft_ > 0) ? PHN_LOST : PHN_ADV_WAIT;
                            });
                            nextReconnectMs_ = millis() + BleRadioCoordinator::backoffMsForAttempt(reconnectFails_);
                        }
                    }
                } else {
                    nextReconnectMs_ = millis() + 500UL;
                }
            }

            uint32_t now = millis();
            if ((now - lastTelemPushMs_) >= 100UL) {
                lastTelemPushMs_ = now;
                step10HzTelemetry();
            }

            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(25));
        }
    }
};

// ============================================================================
// ACTION CAMERA BLE ENGINE (INSTA360 0xCE80 + DJI OSMO 0xFFF0 + GOPRO 0xFEA6)
// ============================================================================
class CamBleEngine {
public:
    static CamBleEngine& instance() {
        static CamBleEngine inst;
        return inst;
    }

    static CamProtoKind classifyCamera(NimBLEAdvertisedDevice* dev, const std::string& nameStr) {
        if (!dev) return CAM_NONE;
        if (dev->isAdvertisingService(NimBLEUUID((uint16_t)0xFEA6))) return CAM_OPEN_GOPRO;
        if (dev->isAdvertisingService(NimBLEUUID((uint16_t)0xCE80)) ||
            dev->isAdvertisingService(NimBLEUUID((uint16_t)0xBE80)) ||
            dev->isAdvertisingService(NimBLEUUID((uint16_t)0xD0FF))) return CAM_INSTA360;

        char up[48];
        size_t n = min(sizeof(up) - 1, nameStr.length());
        for (size_t i = 0; i < n; i++) up[i] = (char)toupper((unsigned char)nameStr[i]);
        up[n] = '\0';

        if (strstr(up, "INSTA") || strstr(up, "ACE PRO") || strstr(up, "ACEPRO") ||
            strncmp(up, "ACE ", 4) == 0 || strcmp(up, "ACE") == 0 ||
            strstr(up, "X5") || strstr(up, "X4") || strstr(up, "X3") ||
            strstr(up, "ONE RS") || strstr(up, "ONE X") ||
            strstr(up, "GO 3") || strstr(up, "GO3")) {
            return CAM_INSTA360;
        }
        if (strstr(up, "GOPRO") || strstr(up, "HERO") ||
            (up[0] == 'G' && up[1] == 'P' && isdigit((unsigned char)up[2]))) {
            return CAM_OPEN_GOPRO;
        }
        if (strstr(up, "OSMO") || strstr(up, "DJI") || strstr(up, "OA3") || strstr(up, "OA4") ||
            strstr(up, "OA5") || strstr(up, "ACTION 3") || strstr(up, "ACTION 4") || strstr(up, "ACTION 5")) {
            return CAM_DJI_OSMO;
        }
        if (dev->haveManufacturerData()) {
            std::string mfg = dev->getManufacturerData();
            if (mfg.size() >= 2 && (uint8_t)mfg[0] == 0xAA && (uint8_t)mfg[1] == 0x08) {
                return CAM_DJI_OSMO; // DJI Bluetooth SIG Mfg ID 0x08AA
            }
        }
        return CAM_NONE;
    }

    void begin() {
        if (initialized_) return;
        cmdMutex_ = xSemaphoreCreateMutex();
        charMutex_ = xSemaphoreCreateMutex();
        Preferences p;
        if (p.begin("cam_ble", true)) {
            uint8_t pr = p.getUChar("proto", CAM_NONE);
            String mac = p.getString("mac", "");
            String name = p.getString("name", "");
            uint8_t at = p.getUChar("atype", 0);
            bool be80 = p.getBool("be80", true);
            S.cam.autoRecOnLaunch = p.getBool("autoRec", true);
            S.cam.autoStopOnFinish = S.cam.autoRecOnLaunch;
            S.cam.hilightOnSync = p.getBool("hiSync", true);
            S.cam.gpsPushOn = p.getBool("gpsPush", true);
            p.end();
            if (pr != CAM_NONE && mac.length() >= 11) {
                S.cam.bondedProto = (CamProtoKind)pr;
                strncpy(S.cam.bondedMac, mac.c_str(), sizeof(S.cam.bondedMac) - 1);
                strncpy(S.cam.bondedName, name.length() ? name.c_str() : mac.c_str(), sizeof(S.cam.bondedName) - 1);
                S.cam.bondedAddrType = at;
                hasBonded_ = true;
                if (S.cam.bondedProto == CAM_INSTA360 && !be80) {
                    instaClientMode_ = false;
                    bondedInstaClientMode_ = false;
                    S.cam.state = CAM_ADV_INSTA;
                } else {
                    instaClientMode_ = (S.cam.bondedProto == CAM_INSTA360);
                    bondedInstaClientMode_ = instaClientMode_;
                    targetProto_ = S.cam.bondedProto;
                    strncpy(targetMac_, S.cam.bondedMac, sizeof(targetMac_) - 1);
                    strncpy(targetName_, S.cam.bondedName, sizeof(targetName_) - 1);
                    targetAddrType_ = S.cam.bondedAddrType;
                    S.cam.state = CAM_LOST;
                    connectReq_ = false;
                    nextReconnectMs_ = millis() + 1500UL;
                }
            }
        }
        initialized_ = true;
        BleRadioCoordinator::instance().refreshAdvertising();
        appendLogRing(S.cam.logLines, S.cam.logCount, "[CAM] Insta360/DJI/GoPro BLE Ready");
        xTaskCreatePinnedToCore(taskEntry, "CamBleTask", 5120, this, 1, &taskHandle_, 0);
    }

    static void savePrefsValues(CamProtoKind proto, const char* mac, const char* name, uint8_t atype,
                                bool autoRec, bool hiSync, bool gpsPush, bool be80Client = true) {
        Preferences p;
        if (!p.begin("cam_ble", false)) return;
        p.putUChar("proto", (uint8_t)proto);
        p.putString("mac", mac ? mac : "");
        p.putString("name", name ? name : "");
        p.putUChar("atype", atype);
        p.putBool("autoRec", autoRec);
        p.putBool("hiSync", hiSync);
        p.putBool("gpsPush", gpsPush);
        p.putBool("be80", be80Client);
        p.end();
    }

    void savePrefs() {
        CamProtoKind protoSnap = CAM_NONE;
        char macSnap[20] = "", nameSnap[36] = "";
        uint8_t atSnap = 0;
        bool arSnap = true, hsSnap = true, gpSnap = true;
        withPhoneCamDataLock([&]() {
            protoSnap = S.cam.bondedProto;
            strncpy(macSnap, S.cam.bondedMac, sizeof(macSnap) - 1);
            macSnap[sizeof(macSnap) - 1] = '\0';
            strncpy(nameSnap, S.cam.bondedName, sizeof(nameSnap) - 1);
            nameSnap[sizeof(nameSnap) - 1] = '\0';
            atSnap = S.cam.bondedAddrType;
            arSnap = S.cam.autoRecOnLaunch;
            hsSnap = S.cam.hilightOnSync;
            gpSnap = S.cam.gpsPushOn;
        });
        savePrefsValues(protoSnap, macSnap, nameSnap, atSnap, arSnap, hsSnap, gpSnap, bondedInstaClientMode_);
    }

    void startScan(uint32_t durSec = 4) {
        if (!initialized_) return;
        disconnectClient();
        BleRadioCoordinator::instance().cancelScan();
        if (xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
            connectReq_ = false;
            manualDial_ = false;
            xSemaphoreGive(cmdMutex_);
        }
        portENTER_CRITICAL(&hudFastMux());
        S.cam.candidateCount = 0;
        portEXIT_CRITICAL(&hudFastMux());
        withPhoneCamDataLock([&]() {
            S.cam.focusIdx = 0;
            S.cam.failMsg[0] = '\0';
            S.cam.state = CAM_SCANNING;
        });
        BleRadioCoordinator::instance().refreshAdvertising();
        BleRadioCoordinator::instance().requestScan(SCAN_CAM, durSec);
        Serial.println("[CAM_BLE] GAP Scan started");
        appendLogRing(S.cam.logLines, S.cam.logCount, "[GAP] Scanning Insta360/DJI/GoPro...");
    }

    void armInsta360RemoteAdv() {
        if (!initialized_) return;
        disconnectClient();
        BleRadioCoordinator::instance().cancelScan();
        instaClientMode_ = false;
        bondedInstaClientMode_ = false;
        withPhoneCamDataLock([&]() {
            S.cam.bondedProto = CAM_INSTA360;
            if (!S.cam.bondedName[0]) {
                strncpy(S.cam.bondedName, "Insta360 Camera", sizeof(S.cam.bondedName) - 1);
                S.cam.bondedName[sizeof(S.cam.bondedName) - 1] = '\0';
            }
            S.cam.failMsg[0] = '\0';
            S.cam.state = CAM_ADV_INSTA;
        });
        BleRadioCoordinator::instance().refreshAdvertising();
        Serial.println("[CAM_BLE] Armed 0xCE80 Peripheral Adv: Insta360 GPS Remote");
        appendLogRing(S.cam.logLines, S.cam.logCount, "[ADV] 'Insta360 GPS Remote' (0xCE80)");
        showHudToast("ADV: INSTA360 REMOTE", COLOR_YELLOW, 1200);
    }

    void connectCandidate(int idx) {
        if (!initialized_) return;
        CamBleDevice cand = {};
        bool valid = false;
        portENTER_CRITICAL(&hudFastMux());
        if (idx >= 0 && idx < (int)S.cam.candidateCount) {
            cand = S.cam.candidates[idx];
            valid = true;
        }
        portEXIT_CRITICAL(&hudFastMux());
        if (!valid) return;

        if (!cand.isCompat) {
            withPhoneCamDataLock([&]() {
                snprintf(S.cam.failMsg, sizeof(S.cam.failMsg), "UNSUPPORTED CAM PROTOCOL");
                S.cam.state = CAM_FAILED;
            });
            return;
        }
        BleRadioCoordinator::instance().cancelScan();
        bool armed = false;
        if (xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
            targetProto_ = cand.proto;
            strncpy(targetMac_, cand.mac, sizeof(targetMac_) - 1);
            targetMac_[sizeof(targetMac_) - 1] = '\0';
            strncpy(targetName_, cand.name, sizeof(targetName_) - 1);
            targetName_[sizeof(targetName_) - 1] = '\0';
            targetAddrType_ = cand.addrType;
            instaClientMode_ = (cand.proto == CAM_INSTA360);
            reconnectFails_ = 0;
            manualDial_ = true;
            connectReq_ = true;
            BleRadioCoordinator::instance().setManualDialPending(DIAL_OWNER_CAM, true);
            armed = true;
            xSemaphoreGive(cmdMutex_);
        }
        if (!armed) return;
        withPhoneCamDataLock([&]() {
            S.cam.failMsg[0] = '\0';
            S.cam.state = CAM_CONNECTING;
        });
        BleRadioCoordinator::instance().refreshAdvertising();
        wakeTask();
        Serial.printf("[CAM_BLE] Connecting target='%s' mac=%s type=%u proto=%d\n",
                      cand.name, cand.mac, (unsigned)cand.addrType, (int)cand.proto);
        appendLogRing(S.cam.logLines, S.cam.logCount,
                      cand.proto == CAM_INSTA360 ? "[GAP] Connecting Insta360 (0xBE80)..."
                                                 : "[GAP] Connecting Central Cam...");
    }

    void forgetBond() {
        bool wasLinkedRec = false;
        char macBuf[20] = "";
        uint8_t aType = 0;
        bool hasClientId = false;
        bool hasSrvId = false;
        NimBLEAddress clientIdAddr(std::string(""));
        NimBLEAddress srvIdAddr(std::string(""));
        if (pCamClient_ && pCamClient_->isConnected()) {
            clientIdAddr = pCamClient_->getConnInfo().getIdAddress();
            hasClientId = true;
        }
        uint16_t curIch = instaConnHandle_.load(std::memory_order_acquire);
        if (curIch != 0xFFFF && BleRadioCoordinator::instance().getServer()) {
            srvIdAddr = BleRadioCoordinator::instance().getServer()->getPeerIDInfo(curIch).getIdAddress();
            hasSrvId = true;
        }
        withPhoneCamDataLock([&]() {
            wasLinkedRec = (S.cam.state == CAM_LINKED && S.cam.recording);
            strncpy(macBuf, S.cam.bondedMac, sizeof(macBuf) - 1);
            macBuf[sizeof(macBuf) - 1] = '\0';
            aType = S.cam.bondedAddrType;
        });
        if (wasLinkedRec) {
            execShutterCmd(false, "UNPAIR", true);
        }
        disconnectClient();
        uint16_t dropIch = instaConnHandle_.exchange(0xFFFF, std::memory_order_acq_rel);
        if (dropIch != 0xFFFF && BleRadioCoordinator::instance().getServer()) {
            BleRadioCoordinator::instance().getServer()->disconnect(dropIch);
        }
        if (hasClientId) NimBLEDevice::deleteBond(clientIdAddr);
        if (hasSrvId) NimBLEDevice::deleteBond(srvIdAddr);
        BleRadioCoordinator::deleteBondForMac(macBuf, aType);
        lastSavedInstaHandle_ = 0xFFFF;
        lastSavedInstaMac_[0] = '\0';
        instaClientMode_ = false;
        bondedInstaClientMode_ = false;
        hasBonded_ = false;
        reconnectFails_ = 0;
        withPhoneCamDataLock([&]() {
            S.cam.bondedProto = CAM_NONE;
            S.cam.bondedMac[0] = '\0';
            S.cam.bondedName[0] = '\0';
            S.cam.bondedAddrType = 0;
            S.cam.recording = false;
            S.cam.recElapsedSec = 0.0f;
            S.cam.hilightCount = 0;
            S.cam.gpsPushPkts = 0;
            strncpy(S.cam.lastCmdHex, "--", sizeof(S.cam.lastCmdHex) - 1);
            S.cam.lastCmdHex[sizeof(S.cam.lastCmdHex) - 1] = '\0';
            strncpy(S.cam.lastCmdLabel, "IDLE", sizeof(S.cam.lastCmdLabel) - 1);
            S.cam.lastCmdLabel[sizeof(S.cam.lastCmdLabel) - 1] = '\0';
            S.cam.state = CAM_UNPAIRED;
        });
        Preferences p;
        if (p.begin("cam_ble", false)) {
            p.clear();
            p.end();
        }
        BleRadioCoordinator::instance().refreshAdvertising();
        appendLogRing(S.cam.logLines, S.cam.logCount, "[NVS] Forgot bonded camera");
    }

    void disconnectClient() {
        if (cmdMutex_ && xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
            connectReq_ = false;
            manualDial_ = false;
            xSemaphoreGive(cmdMutex_);
        } else {
            connectReq_ = false;
            manualDial_ = false;
        }
        dropPending_ = false;
        stopAckPending_.store(false, std::memory_order_release);
        BleRadioCoordinator::instance().setManualDialPending(DIAL_OWNER_CAM, false);
        if (pCamClient_ && pCamClient_->isConnected()) {
            pCamClient_->disconnect();
        }
        if (S.powerPhase == PHASE_SLEEP) {
            uint16_t ich = instaConnHandle_.exchange(0xFFFF, std::memory_order_acq_rel);
            if (ich != 0xFFFF && BleRadioCoordinator::instance().getServer()) {
                BleRadioCoordinator::instance().getServer()->disconnect(ich);
            }
        }
        if (charMutex_ && xSemaphoreTake(charMutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
            pWriteChar_ = nullptr;
            pNotifyChar_ = nullptr;
            xSemaphoreGive(charMutex_);
        } else {
            pWriteChar_ = nullptr;
            pNotifyChar_ = nullptr;
        }
        withPhoneCamDataLock([&]() { S.cam.recording = false; });
    }

    void toggleAutoRec() {
        bool nextVal = true;
        withPhoneCamDataLock([&]() {
            S.cam.autoRecOnLaunch = !S.cam.autoRecOnLaunch;
            S.cam.autoStopOnFinish = S.cam.autoRecOnLaunch;
            nextVal = S.cam.autoRecOnLaunch;
        });
        savePrefs();
        showHudToast(nextVal ? "CAM AUTO REC: ON" : "CAM AUTO REC: OFF", COLOR_CYAN, 1000);
    }

    void toggleHilightSync() {
        bool nextVal = true;
        withPhoneCamDataLock([&]() {
            S.cam.hilightOnSync = !S.cam.hilightOnSync;
            nextVal = S.cam.hilightOnSync;
        });
        savePrefs();
        showHudToast(nextVal ? "CLAP/LAP TAG: ON" : "CLAP/LAP TAG: OFF", COLOR_CYAN, 1000);
    }

    void toggleGpsPush() {
        bool nextVal = true;
        withPhoneCamDataLock([&]() {
            S.cam.gpsPushOn = !S.cam.gpsPushOn;
            nextVal = S.cam.gpsPushOn;
        });
        savePrefs();
        showHudToast(nextVal ? "10Hz GPS PUSH: ON" : "10Hz GPS PUSH: OFF", COLOR_EMERALD, 1000);
    }

    bool startRecording(const char* reason = "MANUAL") {
        if (!initialized_ || S.powerPhase == PHASE_SLEEP || S.cam.state != CAM_LINKED || S.cam.recording) return false;
        portENTER_CRITICAL(&camActionMux_);
        pendingAction_ |= ACT_START_REC;
        strncpy(pendingReason_, reason ? reason : "MANUAL", sizeof(pendingReason_) - 1);
        pendingReason_[sizeof(pendingReason_) - 1] = '\0';
        portEXIT_CRITICAL(&camActionMux_);
        wakeTask();
        return true;
    }

    bool stopRecording(const char* reason = "STOP") {
        if (!initialized_ || S.cam.state != CAM_LINKED || !S.cam.recording) return false;
        portENTER_CRITICAL(&camActionMux_);
        pendingAction_ = (uint8_t)((pendingAction_ & (uint8_t)(~ACT_START_REC)) | ACT_STOP_REC);
        strncpy(pendingReason_, reason ? reason : "STOP", sizeof(pendingReason_) - 1);
        pendingReason_[sizeof(pendingReason_) - 1] = '\0';
        stopAckPending_.store(true, std::memory_order_release);
        portEXIT_CRITICAL(&camActionMux_);
        wakeTask();
        return true;
    }

    bool isStopPending() const {
        return stopAckPending_.load(std::memory_order_acquire);
    }

    bool triggerHiLight(const char* reason = "MARK") {
        if (!initialized_ || S.powerPhase == PHASE_SLEEP || S.cam.state != CAM_LINKED || !S.cam.recording) return false;
        portENTER_CRITICAL(&camActionMux_);
        pendingAction_ |= ACT_HILIGHT;
        strncpy(pendingReason_, reason ? reason : "MARK", sizeof(pendingReason_) - 1);
        pendingReason_[sizeof(pendingReason_) - 1] = '\0';
        portEXIT_CRITICAL(&camActionMux_);
        wakeTask();
        return true;
    }

    void pushHudEvent(HudCamEvent evt) {
        if (!initialized_) return;
        portENTER_CRITICAL(&camActionMux_);
        pendingEvtMask_ |= (1U << (uint8_t)evt);
        portEXIT_CRITICAL(&camActionMux_);
        wakeTask();
    }

    // Callbacks from BleRadioCoordinator
    static void sortCandidatesFast() {
        for (int i = 1; i < (int)S.cam.candidateCount; i++) {
            CamBleDevice key = S.cam.candidates[i];
            int j = i - 1;
            while (j >= 0) {
                bool swapNeed = (key.isCompat && !S.cam.candidates[j].isCompat) ||
                                (key.isCompat == S.cam.candidates[j].isCompat && key.rssi > S.cam.candidates[j].rssi);
                if (!swapNeed) break;
                S.cam.candidates[j + 1] = S.cam.candidates[j];
                j--;
            }
            S.cam.candidates[j + 1] = key;
        }
    }

    void handleScanResult(NimBLEAdvertisedDevice* dev) {
        if (!dev) return;
        std::string macStr = dev->getAddress().toString();
        std::string nameStr = dev->getName();
        CamProtoKind pk = classifyCamera(dev, nameStr);
        if (nameStr.empty() && pk == CAM_NONE) return;

        bool isNewCompat = false;
        portENTER_CRITICAL(&hudFastMux());
        for (uint8_t i = 0; i < S.cam.candidateCount; i++) {
            if (strcasecmp(S.cam.candidates[i].mac, macStr.c_str()) == 0) {
                CamBleDevice& existing = S.cam.candidates[i];
                existing.rssi = (int8_t)dev->getRSSI();
                existing.addrType = dev->getAddressType();
                if (!nameStr.empty() && (existing.name[0] == '\0' || strcmp(existing.name, "BLE Camera") == 0)) {
                    strncpy(existing.name, nameStr.c_str(), sizeof(existing.name) - 1);
                    existing.name[sizeof(existing.name) - 1] = '\0';
                }
                if (pk != CAM_NONE) {
                    existing.proto = pk;
                    existing.isCompat = true;
                }
                sortCandidatesFast();
                portEXIT_CRITICAL(&hudFastMux());
                return;
            }
        }
        bool compatNow = (pk == CAM_INSTA360 || pk == CAM_DJI_OSMO || pk == CAM_OPEN_GOPRO);
        if (S.cam.candidateCount < 8 || (compatNow && !S.cam.candidates[7].isCompat)) {
            uint8_t slot = (S.cam.candidateCount < 8) ? S.cam.candidateCount++ : 7;
            CamBleDevice& c = S.cam.candidates[slot];
            strncpy(c.name, nameStr.length() ? nameStr.c_str() : "BLE Camera", sizeof(c.name) - 1);
            c.name[sizeof(c.name) - 1] = '\0';
            strncpy(c.mac, macStr.c_str(), sizeof(c.mac) - 1);
            c.mac[sizeof(c.mac) - 1] = '\0';
            c.addrType = dev->getAddressType();
            c.rssi = (int8_t)dev->getRSSI();
            c.proto = pk;
            c.isCompat = compatNow;
            isNewCompat = compatNow;
            sortCandidatesFast();
        }
        portEXIT_CRITICAL(&hudFastMux());
        if (isNewCompat) {
            Serial.printf("[CAM_BLE] Found compat cam '%s' mac=%s rssi=%d proto=%d\n",
                          nameStr.c_str(), macStr.c_str(), (int)dev->getRSSI(), (int)pk);
        }
    }

    void onScanComplete() {
        if (BleRadioCoordinator::instance().isScanningOwner(SCAN_CAM)) return;
        portENTER_CRITICAL(&hudFastMux());
        uint8_t candCount = S.cam.candidateCount;
        portEXIT_CRITICAL(&hudFastMux());
        withPhoneCamDataLock([&]() {
            if (S.cam.state == CAM_SCANNING && !connectReq_) {
                S.cam.state = (candCount > 0) ? CAM_LIST : CAM_UNPAIRED;
                appendLogRing(S.cam.logLines, S.cam.logCount,
                              candCount ? "[GAP] Camera scan complete" : "[GAP] No BLE cameras found");
            }
        });
        BleRadioCoordinator::instance().refreshAdvertising();
        Serial.printf("[CAM_BLE] Scan complete (%u candidates)\n", (unsigned)candCount);
    }

    // Lightweight NimBLE Host callbacks: enqueue onto CamBleTask (NEVER lock xDataMutex / advMutex_ / NVS here)
    void handleServerConnect(uint16_t connHandle, const char* mac) {
        CamSrvEvt ev = {};
        ev.kind = CAM_SRV_CONNECT;
        ev.connHandle = connHandle;
        if (mac) {
            strncpy(ev.mac, mac, sizeof(ev.mac) - 1);
            ev.mac[sizeof(ev.mac) - 1] = '\0';
        }
        pushSrvEvt(ev);
    }

    void handleInstaSubscribe(uint16_t uuid16, uint16_t connHandle, const char* mac, uint16_t subVal) {
        if (uuid16 != 0xCE82 && uuid16 != 0xCE83 && uuid16 != 0xD001) return;
        CamSrvEvt ev = {};
        ev.kind = CAM_SRV_SUBSCRIBE;
        ev.connHandle = connHandle;
        ev.uuid16 = uuid16;
        ev.subVal = subVal;
        if (mac) {
            strncpy(ev.mac, mac, sizeof(ev.mac) - 1);
            ev.mac[sizeof(ev.mac) - 1] = '\0';
        }
        pushSrvEvt(ev);
    }

    void handleInstaWrite(uint16_t uuid16, uint16_t connHandle, const char* /*mac*/, const uint8_t* data, size_t len) {
        if (uuid16 != 0xCE81) return;
        CamSrvEvt ev = {};
        ev.kind = CAM_SRV_WRITE;
        ev.connHandle = connHandle;
        ev.uuid16 = uuid16;
        ev.dataLen = (uint8_t)min(len, sizeof(ev.data));
        if (data && ev.dataLen > 0) {
            memcpy(ev.data, data, ev.dataLen);
        }
        pushSrvEvt(ev);
    }

    void handleServerDisconnect(uint16_t connHandle) {
        if (connHandle == 0xFFFF) return;
        CamSrvEvt ev = {};
        ev.kind = CAM_SRV_DISCONNECT;
        ev.connHandle = connHandle;
        pushSrvEvt(ev);
    }

private:
    CamBleEngine() = default;
    enum PendingActBits : uint8_t { ACT_START_REC = 0x01, ACT_STOP_REC = 0x02, ACT_HILIGHT = 0x04 };
    enum CamSrvEvtKind : uint8_t {
        CAM_SRV_CONNECT = 1,
        CAM_SRV_DISCONNECT = 2,
        CAM_SRV_SUBSCRIBE = 3,
        CAM_SRV_WRITE = 4
    };
    struct CamSrvEvt {
        uint8_t kind;
        uint16_t connHandle;
        uint16_t uuid16;
        uint16_t subVal;
        char mac[20];
        uint8_t data[24];
        uint8_t dataLen;
    };
    static constexpr size_t CAM_SRV_EVT_CAP = 16;

    bool initialized_ = false;
    bool hasBonded_ = false;
    TaskHandle_t taskHandle_ = nullptr;
    SemaphoreHandle_t cmdMutex_ = nullptr;
    SemaphoreHandle_t charMutex_ = nullptr;
    mutable portMUX_TYPE camActionMux_ = portMUX_INITIALIZER_UNLOCKED;
    mutable portMUX_TYPE srvEvtMux_ = portMUX_INITIALIZER_UNLOCKED;
    std::atomic<bool> stopAckPending_{false};

    NimBLEClient* pCamClient_ = nullptr;
    NimBLERemoteCharacteristic* pWriteChar_ = nullptr;
    NimBLERemoteCharacteristic* pNotifyChar_ = nullptr;
    std::atomic<uint16_t> instaConnHandle_{0xFFFF};
    uint16_t lastSavedInstaHandle_ = 0xFFFF;
    char lastSavedInstaMac_[20] = "";
    bool instaClientMode_ = false;
    bool bondedInstaClientMode_ = false;
    bool instaUsingCe80_ = false;
    uint32_t instaSeq_ = 1;

    volatile bool connectReq_ = false;
    volatile bool manualDial_ = false;
    volatile bool dropPending_ = false;
    volatile uint8_t pendingAction_ = 0;
    volatile uint32_t pendingEvtMask_ = 0;
    char pendingReason_[16] = "MANUAL";

    CamProtoKind targetProto_ = CAM_NONE;
    char targetMac_[20] = "";
    char targetName_[36] = "Camera";
    uint8_t targetAddrType_ = 0;
    uint8_t reconnectFails_ = 0;
    uint32_t nextReconnectMs_ = 0;
    uint32_t lastGpsPushMs_ = 0;
    uint32_t lastKeepAliveMs_ = 0;
    uint32_t lastRecStepMs_ = 0;
    uint16_t djiSeq_ = 1;
    CamSrvEvt srvEvtQ_[CAM_SRV_EVT_CAP] = {};
    uint8_t srvEvtHead_ = 0;
    uint8_t srvEvtTail_ = 0;
    uint8_t srvEvtCount_ = 0;

    void wakeTask() {
        if (taskHandle_) xTaskNotifyGive(taskHandle_);
    }

    void pushSrvEvt(const CamSrvEvt& ev) {
        // Reserve 4 queue slots for lifecycle events so bursty 0xCE81 writes never drop CONNECT/SUBSCRIBE/DISCONNECT
        const size_t limit = (ev.kind == CAM_SRV_WRITE) ? (CAM_SRV_EVT_CAP - 4U) : CAM_SRV_EVT_CAP;
        portENTER_CRITICAL(&srvEvtMux_);
        if (srvEvtCount_ < limit) {
            srvEvtQ_[srvEvtTail_] = ev;
            srvEvtTail_ = (uint8_t)((srvEvtTail_ + 1U) % CAM_SRV_EVT_CAP);
            srvEvtCount_++;
        }
        portEXIT_CRITICAL(&srvEvtMux_);
        wakeTask();
    }

    bool popSrvEvt(CamSrvEvt& out) {
        bool ok = false;
        portENTER_CRITICAL(&srvEvtMux_);
        if (srvEvtCount_ > 0) {
            out = srvEvtQ_[srvEvtHead_];
            srvEvtHead_ = (uint8_t)((srvEvtHead_ + 1U) % CAM_SRV_EVT_CAP);
            srvEvtCount_--;
            ok = true;
        }
        portEXIT_CRITICAL(&srvEvtMux_);
        return ok;
    }

    void drainSrvEvents() {
        CamSrvEvt ev = {};
        bool needAdvRefresh = false;
        while (popSrvEvt(ev)) {
            if (ev.kind == CAM_SRV_CONNECT) {
                bool inAdv = false;
                withPhoneCamDataLock([&]() { inAdv = (S.cam.state == CAM_ADV_INSTA); });
                Serial.printf("[CAM_BLE] GAP Server connect handle=%u mac=%s (inAdv=%d)\n",
                              (unsigned)ev.connHandle, ev.mac, inAdv ? 1 : 0);
                if (inAdv) {
                    char msg[48];
                    snprintf(msg, sizeof(msg), "[SRV] Peer %.17s attached", ev.mac[0] ? ev.mac : "?");
                    appendLogRing(S.cam.logLines, S.cam.logCount, msg);
                }
            } else if (ev.kind == CAM_SRV_SUBSCRIBE) {
                Serial.printf("[CAM_BLE] Insta Server Sub uuid=0x%04X handle=%u mac=%s sub=%u\n",
                              (unsigned)ev.uuid16, (unsigned)ev.connHandle, ev.mac, (unsigned)ev.subVal);
                if (ev.subVal > 0) {
                    bool alreadyLinkedThisHandle = false;
                    char macSnap[20] = "", nameSnap[36] = "";
                    uint8_t atSnap = 0;
                    bool arSnap = true, hsSnap = true, gpSnap = true;
                    withPhoneCamDataLock([&]() {
                        alreadyLinkedThisHandle = (instaConnHandle_.load(std::memory_order_acquire) == ev.connHandle &&
                                                   !instaClientMode_ && S.cam.state == CAM_LINKED);
                        instaConnHandle_.store(ev.connHandle, std::memory_order_release);
                        instaClientMode_ = false;
                        bondedInstaClientMode_ = false;
                        S.cam.bondedProto = CAM_INSTA360;
                        if (ev.mac[0]) {
                            strncpy(S.cam.bondedMac, ev.mac, sizeof(S.cam.bondedMac) - 1);
                            S.cam.bondedMac[sizeof(S.cam.bondedMac) - 1] = '\0';
                        }
                        if (!S.cam.bondedName[0]) {
                            strncpy(S.cam.bondedName, "Insta360 Camera", sizeof(S.cam.bondedName) - 1);
                            S.cam.bondedName[sizeof(S.cam.bondedName) - 1] = '\0';
                        }
                        hasBonded_ = true;
                        S.cam.state = CAM_LINKED;
                        S.cam.failMsg[0] = '\0';
                        strncpy(macSnap, S.cam.bondedMac, sizeof(macSnap) - 1);
                        macSnap[sizeof(macSnap) - 1] = '\0';
                        strncpy(nameSnap, S.cam.bondedName, sizeof(nameSnap) - 1);
                        nameSnap[sizeof(nameSnap) - 1] = '\0';
                        atSnap = S.cam.bondedAddrType;
                        arSnap = S.cam.autoRecOnLaunch;
                        hsSnap = S.cam.hilightOnSync;
                        gpSnap = S.cam.gpsPushOn;
                    });
                    reconnectFails_ = 0;
                    const bool needSave = macSnap[0] &&
                                          (lastSavedInstaHandle_ != ev.connHandle || strcasecmp(lastSavedInstaMac_, macSnap) != 0);
                    if (needSave) {
                        savePrefsValues(CAM_INSTA360, macSnap, nameSnap, atSnap, arSnap, hsSnap, gpSnap, false);
                        lastSavedInstaHandle_ = ev.connHandle;
                        strncpy(lastSavedInstaMac_, macSnap, sizeof(lastSavedInstaMac_) - 1);
                        lastSavedInstaMac_[sizeof(lastSavedInstaMac_) - 1] = '\0';
                    }
                    if (!alreadyLinkedThisHandle) {
                        needAdvRefresh = true;
                        appendLogRing(S.cam.logLines, S.cam.logCount, "[READY] Insta360 Subscribed 0xCE82");
                        showHudToast("INSTA360 BLE LINKED!", COLOR_YELLOW, 1200);
                    }
                } else if (ev.connHandle == instaConnHandle_.load(std::memory_order_acquire) &&
                           BleRadioCoordinator::instance().getInstaSubCount() == 0) {
                    lastSavedInstaHandle_ = 0xFFFF;
                    withPhoneCamDataLock([&]() {
                        S.cam.recording = false;
                        S.cam.state = (S.cam.bondedProto == CAM_INSTA360) ? CAM_ADV_INSTA : CAM_UNPAIRED;
                    });
                    needAdvRefresh = true;
                    appendLogRing(S.cam.logLines, S.cam.logCount, "[GAP] Insta360 Unsubscribed");
                }
            } else if (ev.kind == CAM_SRV_WRITE) {
                instaConnHandle_.store(ev.connHandle, std::memory_order_release);
                Serial.printf("[CAM_BLE] CE81 RX (%uB): ", (unsigned)ev.dataLen);
                for (size_t i = 0; i < (size_t)ev.dataLen; i++) Serial.printf("%02X ", (unsigned)ev.data[i]);
                Serial.println();
                char msg[48];
                snprintf(msg, sizeof(msg), "[CE81] RX %uB from Insta360", (unsigned)ev.dataLen);
                appendLogRing(S.cam.logLines, S.cam.logCount, msg);
            } else if (ev.kind == CAM_SRV_DISCONNECT) {
                uint16_t expectedIch = ev.connHandle;
                if (instaConnHandle_.compare_exchange_strong(expectedIch, 0xFFFF, std::memory_order_acq_rel)) {
                    lastSavedInstaHandle_ = 0xFFFF;
                    bool lostAdv = false;
                    withPhoneCamDataLock([&]() {
                        S.cam.recording = false;
                        if (S.cam.state == CAM_LINKED && S.cam.bondedProto == CAM_INSTA360) {
                            S.cam.state = CAM_ADV_INSTA;
                            lostAdv = true;
                        }
                    });
                    if (lostAdv) {
                        needAdvRefresh = true;
                        appendLogRing(S.cam.logLines, S.cam.logCount, "[GAP] Insta360 Lost - Adv Re-armed");
                    }
                }
            }
        }
        if (needAdvRefresh && S.powerPhase != PHASE_SLEEP) {
            BleRadioCoordinator::instance().refreshAdvertising();
        }
    }

    class CamClientCb : public NimBLEClientCallbacks {
        void onConnect(NimBLEClient* /*c*/) override {}
        void onDisconnect(NimBLEClient* /*c*/) override {
            CamBleEngine::instance().onNimbleDisconnect();
        }
    };
    CamClientCb camClientCb_;

    void onNimbleDisconnect() {
        // NimBLE host task callback: never block on xDataMutex or GATT I/O.
        if (charMutex_ && xSemaphoreTake(charMutex_, 0) == pdTRUE) {
            pWriteChar_ = nullptr;
            pNotifyChar_ = nullptr;
            xSemaphoreGive(charMutex_);
        }
        dropPending_ = true;
        wakeTask();
    }

    void onCentralDisconnect() {
        if (charMutex_ && xSemaphoreTake(charMutex_, pdMS_TO_TICKS(30)) == pdTRUE) {
            pWriteChar_ = nullptr;
            pNotifyChar_ = nullptr;
            xSemaphoreGive(charMutex_);
        } else {
            pWriteChar_ = nullptr;
            pNotifyChar_ = nullptr;
        }
        stopAckPending_.store(false, std::memory_order_release);
        bool wasActive = false;
        withPhoneCamDataLock([&]() {
            S.cam.recording = false;
            if (S.cam.state == CAM_LINKED || S.cam.state == CAM_CONNECTING) {
                S.cam.state = CAM_LOST;
                wasActive = true;
            }
        });
        if (wasActive) {
            reconnectFails_ = 1;
            nextReconnectMs_ = millis() + BleRadioCoordinator::backoffMsForAttempt(1);
            appendLogRing(S.cam.logLines, S.cam.logCount, "[GAP] Camera Link Dropped");
        }
    }

    static void onCamNotifyStatic(NimBLERemoteCharacteristic* c, uint8_t* data, size_t len, bool /*isNotify*/) {
        Serial.printf("[CAM_BLE] RX uuid=%s (%uB): ",
                      c ? c->getUUID().toString().c_str() : "?", (unsigned)len);
        for (size_t i = 0; i < min(len, (size_t)24); i++) Serial.printf("%02X ", data[i]);
        Serial.println();
        if (len >= 17 && data[4] == 0x06 && memcmp(&data[7], "syNceNdinS", 10) == 0) {
            appendLogRing(S.cam.logLines, S.cam.logCount, "[I360] syNceNdinS Ack OK");
        }
    }

    bool writeCamBytes(const uint8_t* data, size_t len) {
        if (dropPending_ || !pCamClient_ || !pCamClient_->isConnected()) return false;
        bool ok = false;
        if (charMutex_ && xSemaphoreTake(charMutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
            NimBLERemoteCharacteristic* wc = pWriteChar_;
            if (wc && pCamClient_ && pCamClient_->isConnected() && !dropPending_) {
                bool noRsp = wc->canWriteNoResponse() && !wc->canWrite();
                ok = wc->writeValue(data, len, !noRsp);
                if (!ok) ok = wc->writeValue(data, len, noRsp);
            }
            xSemaphoreGive(charMutex_);
        }
        return ok;
    }

    static bool matchUuid16Or128(NimBLERemoteService* s, uint16_t u16, const char* full128) {
        if (!s) return false;
        NimBLEUUID su = s->getUUID();
        return su.equals(NimBLEUUID(u16)) || su.equals(NimBLEUUID(full128));
    }

    static NimBLERemoteCharacteristic* findChar16Or128(NimBLERemoteService* s, uint16_t u16, const char* full128) {
        if (!s) return nullptr;
        NimBLERemoteCharacteristic* c = s->getCharacteristic(NimBLEUUID(u16));
        if (!c) c = s->getCharacteristic(NimBLEUUID(full128));
        return c;
    }

    bool connectCentralCamera(bool isManual, bool& outRadioBusy) {
        outRadioBusy = false;
        auto& coord = BleRadioCoordinator::instance();
        if (!isManual && (coord.isManualDialPending() || coord.isObdAutoDialPending())) {
            outRadioBusy = true;
            return false;
        }
        if (!coord.takeDialLock(isManual ? 8000 : 2500)) {
            if (isManual) {
                coord.setManualDialPending(DIAL_OWNER_CAM, false);
                withPhoneCamDataLock([&]() {
                    snprintf(S.cam.failMsg, sizeof(S.cam.failMsg), "BLE RADIO BUSY");
                });
            } else {
                outRadioBusy = true;
            }
            return false;
        }
        bool ok = connectCentralCameraLocked();
        if (isManual) coord.setManualDialPending(DIAL_OWNER_CAM, false);
        coord.giveDialLock();
        return ok;
    }

    bool connectCentralCameraLocked() {
        CamProtoKind dialProto = CAM_NONE;
        char dialMac[20] = "";
        char dialName[36] = "Camera";
        uint8_t dialAddrType = 0;
        if (!cmdMutex_ || xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(30)) == pdTRUE) {
            dialProto = targetProto_;
            strncpy(dialMac, targetMac_, sizeof(dialMac) - 1);
            dialMac[sizeof(dialMac) - 1] = '\0';
            strncpy(dialName, targetName_, sizeof(dialName) - 1);
            dialName[sizeof(dialName) - 1] = '\0';
            dialAddrType = targetAddrType_;
            if (cmdMutex_) xSemaphoreGive(cmdMutex_);
        }
        if (!dialMac[0] || dialProto == CAM_NONE || S.powerPhase == PHASE_SLEEP) return false;

        withPhoneCamDataLock([&]() { S.cam.state = CAM_CONNECTING; });
        if (!pCamClient_) {
            pCamClient_ = NimBLEDevice::createClient();
            if (!pCamClient_) {
                withPhoneCamDataLock([&]() {
                    strncpy(S.cam.failMsg, "BLE CLIENT ALLOC FAIL", sizeof(S.cam.failMsg) - 1);
                    S.cam.failMsg[sizeof(S.cam.failMsg) - 1] = '\0';
                });
                appendLogRing(S.cam.logLines, S.cam.logCount, "[ERR] Cam createClient() failed");
                return false;
            }
            pCamClient_->setClientCallbacks(&camClientCb_, false);
            pCamClient_->setConnectionParams(12, 24, 0, 450);
            pCamClient_->setConnectTimeout(6);
        }
        auto clearCharsLocked = [&]() {
            if (charMutex_ && xSemaphoreTake(charMutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
                pWriteChar_ = nullptr;
                pNotifyChar_ = nullptr;
                xSemaphoreGive(charMutex_);
            } else {
                pWriteChar_ = nullptr;
                pNotifyChar_ = nullptr;
            }
        };
        clearCharsLocked();
        if (pCamClient_->isConnected()) pCamClient_->disconnect();

        NimBLEAddress addr(std::string(dialMac), dialAddrType);
        Serial.printf("[CAM_BLE] Dialing %s (type=%u)...\n", dialMac, (unsigned)dialAddrType);
        if (!pCamClient_->connect(addr, true)) {
            int err1 = pCamClient_->getLastError();
            Serial.printf("[CAM_BLE] Connect attempt 1 failed rc=%d, retrying...\n", err1);
            vTaskDelay(pdMS_TO_TICKS(150));
            if (!pCamClient_->connect(addr, true)) {
                int err2 = pCamClient_->getLastError();
                Serial.printf("[CAM_BLE] Connect timeout rc=%d\n", err2);
                withPhoneCamDataLock([&]() {
                    snprintf(S.cam.failMsg, sizeof(S.cam.failMsg), "CAM CONNECT TIMEOUT (%d)", err2);
                });
                appendLogRing(S.cam.logLines, S.cam.logCount, "[ERR] Cam Connect Timeout");
                return false;
            }
        }
        Serial.printf("[CAM_BLE] Connected MTU=%u enc=%d\n",
                      (unsigned)pCamClient_->getMTU(), pCamClient_->getConnInfo().isEncrypted() ? 1 : 0);

        auto subscribeWithSec = [&](NimBLERemoteCharacteristic* nc) -> bool {
            if (!nc) return false;
            if (!nc->canNotify() && !nc->canIndicate()) return false;
            bool useNotify = nc->canNotify();
            if (nc->subscribe(useNotify, onCamNotifyStatic, true)) return true;
            if (nc->subscribe(useNotify, onCamNotifyStatic, false)) return true;
            Serial.println("[CAM_BLE] Sub failed -> running secureConnection()");
            if (pCamClient_->secureConnection()) {
                return nc->subscribe(useNotify, onCamNotifyStatic, true) ||
                       nc->subscribe(useNotify, onCamNotifyStatic, false);
            }
            return false;
        };

        if (dialProto == CAM_INSTA360) {
            std::vector<NimBLERemoteService*>* svcs = pCamClient_->getServices(true);
            NimBLERemoteService* beSvc = nullptr;
            NimBLERemoteService* ceSvc = nullptr;
            if (svcs) {
                for (NimBLERemoteService* s : *svcs) {
                    if (!s) continue;
                    Serial.printf("[CAM_BLE] Discovered Svc: %s\n", s->getUUID().toString().c_str());
                    if (matchUuid16Or128(s, 0xBE80, "0000be80-0000-1000-8000-00805f9b34fb")) beSvc = s;
                    if (matchUuid16Or128(s, 0xCE80, "0000ce80-0000-1000-8000-00805f9b34fb")) ceSvc = s;
                }
            }

            NimBLERemoteService* useSvc = beSvc ? beSvc : ceSvc;
            NimBLERemoteCharacteristic* wc = nullptr;
            NimBLERemoteCharacteristic* nc = nullptr;
            if (useSvc) {
                instaUsingCe80_ = (useSvc == ceSvc && !beSvc);
                wc = instaUsingCe80_
                         ? findChar16Or128(useSvc, 0xCE81, "0000ce81-0000-1000-8000-00805f9b34fb")
                         : findChar16Or128(useSvc, 0xBE81, "0000be81-0000-1000-8000-00805f9b34fb");
                nc = instaUsingCe80_
                         ? findChar16Or128(useSvc, 0xCE82, "0000ce82-0000-1000-8000-00805f9b34fb")
                         : findChar16Or128(useSvc, 0xBE82, "0000be82-0000-1000-8000-00805f9b34fb");
                auto* chars = useSvc->getCharacteristics(true);
                if (chars) {
                    for (auto* ch : *chars) {
                        if (!ch) continue;
                        Serial.printf("[CAM_BLE]   Char: %s R=%d W=%d WNR=%d N=%d I=%d\n",
                                      ch->getUUID().toString().c_str(),
                                      ch->canRead(), ch->canWrite(), ch->canWriteNoResponse(),
                                      ch->canNotify(), ch->canIndicate());
                        if (!wc && (ch->canWrite() || ch->canWriteNoResponse())) wc = ch;
                        if (!nc && (ch->canNotify() || ch->canIndicate())) nc = ch;
                    }
                }
            }

            if (!useSvc || !wc) {
                Serial.println("[CAM_BLE] No BE80/CE80 server chars -> fallback to 0xCE80 Peripheral Adv");
                pCamClient_->disconnect();
                withPhoneCamDataLock([&]() {
                    strncpy(S.cam.bondedMac, dialMac, sizeof(S.cam.bondedMac) - 1);
                    S.cam.bondedMac[sizeof(S.cam.bondedMac) - 1] = '\0';
                    strncpy(S.cam.bondedName, dialName, sizeof(S.cam.bondedName) - 1);
                    S.cam.bondedName[sizeof(S.cam.bondedName) - 1] = '\0';
                    S.cam.bondedAddrType = dialAddrType;
                });
                appendLogRing(S.cam.logLines, S.cam.logCount, "[I360] No BE80 -> Using 0xCE80 Adv");
                armInsta360RemoteAdv();
                reconnectFails_ = 0;
                return true;
            }

            if (charMutex_ && xSemaphoreTake(charMutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
                pWriteChar_ = wc;
                pNotifyChar_ = nc;
                xSemaphoreGive(charMutex_);
            } else {
                pWriteChar_ = wc;
                pNotifyChar_ = nc;
            }
            if (nc) {
                bool subOk = subscribeWithSec(nc);
                Serial.printf("[CAM_BLE] Insta360 sub=%d\n", subOk ? 1 : 0);
            }
            instaClientMode_ = true;
            instaSeq_ = 1;
            if (!instaUsingCe80_) {
                const uint8_t syncPkt[17] = {
                    0x11, 0x00, 0x00, 0x00, 0x06, 0x00, 0x00,
                    's', 'y', 'N', 'c', 'e', 'N', 'd', 'i', 'n', 'S'
                };
                bool syncTx = writeCamBytes(syncPkt, sizeof(syncPkt));
                vTaskDelay(pdMS_TO_TICKS(60));
                const uint8_t kaPkt[7] = { 0x07, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00 };
                writeCamBytes(kaPkt, sizeof(kaPkt));
                Serial.printf("[CAM_BLE] Sent 0xBE80 syNceNdinS sync=%d\n", syncTx ? 1 : 0);
            }
            appendLogRing(S.cam.logLines, S.cam.logCount,
                          instaUsingCe80_ ? "[I360] Linked 0xCE80 Client" : "[I360] Linked 0xBE80 + Sync OK");
        } else if (dialProto == CAM_OPEN_GOPRO) {
            if (!pCamClient_->getConnInfo().isEncrypted()) {
                pCamClient_->secureConnection();
            }
            NimBLERemoteCharacteristic* wc = nullptr;
            NimBLERemoteCharacteristic* nc = nullptr;
            NimBLERemoteService* svc = pCamClient_->getService(NimBLEUUID((uint16_t)0xFEA6));
            if (svc) {
                wc = svc->getCharacteristic(NimBLEUUID("b5f90072-aa8d-11e3-9046-0002a5d5c51b"));
                nc = svc->getCharacteristic(NimBLEUUID("b5f90073-aa8d-11e3-9046-0002a5d5c51b"));
            }
            if (!wc || !nc) {
                clearCharsLocked();
                withPhoneCamDataLock([&]() {
                    strncpy(S.cam.failMsg, "NO GOPRO 0xFEA6 CHARS", sizeof(S.cam.failMsg) - 1);
                    S.cam.failMsg[sizeof(S.cam.failMsg) - 1] = '\0';
                });
                pCamClient_->disconnect();
                return false;
            }
            if (charMutex_ && xSemaphoreTake(charMutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
                pWriteChar_ = wc;
                pNotifyChar_ = nc;
                xSemaphoreGive(charMutex_);
            } else {
                pWriteChar_ = wc;
                pNotifyChar_ = nc;
            }
            subscribeWithSec(nc);
            const uint8_t keepAlive[4] = { 0x03, 0x5B, 0x01, 0x42 };
            writeCamBytes(keepAlive, sizeof(keepAlive));
            appendLogRing(S.cam.logLines, S.cam.logCount, "[GOPRO] 0xFEA6 Command Ready");
        } else if (dialProto == CAM_DJI_OSMO) {
            NimBLERemoteCharacteristic* wc = nullptr;
            NimBLERemoteCharacteristic* nc = nullptr;
            NimBLERemoteService* svc = pCamClient_->getService(NimBLEUUID((uint16_t)0xFFF0));
            if (svc) {
                wc = svc->getCharacteristic(NimBLEUUID((uint16_t)0xFFF5));
                if (!wc) wc = svc->getCharacteristic(NimBLEUUID((uint16_t)0xFFF2));
                nc = svc->getCharacteristic(NimBLEUUID((uint16_t)0xFFF4));
                if (!nc) nc = svc->getCharacteristic(NimBLEUUID((uint16_t)0xFFF1));
            }
            if (!wc) {
                clearCharsLocked();
                withPhoneCamDataLock([&]() {
                    strncpy(S.cam.failMsg, "NO DJI R SDK 0xFFF0 CHAR", sizeof(S.cam.failMsg) - 1);
                    S.cam.failMsg[sizeof(S.cam.failMsg) - 1] = '\0';
                });
                pCamClient_->disconnect();
                return false;
            }
            if (charMutex_ && xSemaphoreTake(charMutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
                pWriteChar_ = wc;
                pNotifyChar_ = nc;
                xSemaphoreGive(charMutex_);
            } else {
                pWriteChar_ = wc;
                pNotifyChar_ = nc;
            }
            if (nc) subscribeWithSec(nc);
            if (wc != nc && (wc->canNotify() || wc->canIndicate())) subscribeWithSec(wc);
            const uint8_t connPay[2] = { 0x01, 0x00 };
            uint8_t frame[32];
            size_t frameLen = buildDjiDumlFrame(0x00, 0x19, 0x40, connPay, sizeof(connPay), djiSeq_++, frame, sizeof(frame));
            if (frameLen > 0) writeCamBytes(frame, frameLen);
            appendLogRing(S.cam.logLines, S.cam.logCount, "[DJI] R SDK 00:19 Handshake OK");
        } else {
            pCamClient_->disconnect();
            return false;
        }

        bool arSnap = true, hsSnap = true, gpSnap = true;
        withPhoneCamDataLock([&]() {
            S.cam.bondedProto = dialProto;
            strncpy(S.cam.bondedMac, dialMac, sizeof(S.cam.bondedMac) - 1);
            S.cam.bondedMac[sizeof(S.cam.bondedMac) - 1] = '\0';
            strncpy(S.cam.bondedName, dialName, sizeof(S.cam.bondedName) - 1);
            S.cam.bondedName[sizeof(S.cam.bondedName) - 1] = '\0';
            S.cam.bondedAddrType = dialAddrType;
            bondedInstaClientMode_ = (dialProto == CAM_INSTA360) && instaClientMode_;
            hasBonded_ = true;
            S.cam.state = CAM_LINKED;
            S.cam.failMsg[0] = '\0';
            arSnap = S.cam.autoRecOnLaunch;
            hsSnap = S.cam.hilightOnSync;
            gpSnap = S.cam.gpsPushOn;
        });
        savePrefsValues(dialProto, dialMac, dialName, dialAddrType, arSnap, hsSnap, gpSnap, instaClientMode_);
        reconnectFails_ = 0;

        lastKeepAliveMs_ = millis();
        lastGpsPushMs_ = millis();
        showHudToast("CAMERA BLE LINKED!", COLOR_CYAN, 1200);
        return true;
    }

    void execShutterCmd(bool start, const char* reason, bool allowDuringSleep = false) {
        CamProtoKind proto = CAM_NONE;
        bool linked = false;
        withPhoneCamDataLock([&]() {
            linked = (S.cam.state == CAM_LINKED);
            proto = S.cam.bondedProto;
        });
        if (!linked) return;

        bool ok = false;
        const char* cmdHex = nullptr;
        if (proto == CAM_INSTA360) {
            if (instaClientMode_) {
                if (instaUsingCe80_) {
                    const uint8_t pkt[9] = { 0xFC, 0xEF, 0xFE, 0x86, 0x00, 0x03, 0x01, 0x02, 0x00 };
                    ok = writeCamBytes(pkt, sizeof(pkt));
                    cmdHex = "CE81 FC EF FE 86";
                } else {
                    uint32_t seq = instaSeq_++;
                    const uint16_t cmdId = start ? 0x0004 : 0x0005;
                    uint8_t pkt[16] = {
                        0x10, 0x00, 0x00, 0x00,
                        0x04, 0x00, 0x00,
                        (uint8_t)(cmdId & 0xFF), (uint8_t)(cmdId >> 8),
                        0x02,
                        (uint8_t)(seq & 0xFF), (uint8_t)((seq >> 8) & 0xFF), (uint8_t)((seq >> 16) & 0xFF),
                        0x80, 0x00, 0x00
                    };
                    ok = writeCamBytes(pkt, sizeof(pkt));
                    cmdHex = start ? "BE81 04 START" : "BE81 05 STOP";
                }
            } else {
                const uint8_t pkt[9] = { 0xFC, 0xEF, 0xFE, 0x86, 0x00, 0x03, 0x01, 0x02, 0x00 };
                ok = BleRadioCoordinator::instance().notifyInsta(pkt, sizeof(pkt), allowDuringSleep);
                cmdHex = "FC EF FE 86 00 03 01 02 00";
            }
        } else if (proto == CAM_OPEN_GOPRO) {
            const uint8_t cmd[4] = { 0x03, 0x01, 0x01, (uint8_t)(start ? 0x01 : 0x00) };
            ok = writeCamBytes(cmd, sizeof(cmd));
            cmdHex = start ? "03 01 01 01" : "03 01 01 00";
        } else if (proto == CAM_DJI_OSMO) {
            const uint8_t recPay[2] = { 0x00, (uint8_t)(start ? 0x01 : 0x00) };
            uint8_t frame[32];
            size_t frameLen = buildDjiDumlFrame(0x1D, 0x03, 0x40, recPay, sizeof(recPay), djiSeq_++, frame, sizeof(frame));
            if (frameLen > 0) ok = writeCamBytes(frame, frameLen);
            cmdHex = start ? "AA .. 1D 03 [START]" : "AA .. 1D 03 [STOP]";
        }

        if (ok) {
            PowerPhase pPhase = PHASE_RUN;
            char lblBuf[16];
            strncpy(lblBuf, reason ? reason : (start ? "START" : "STOP"), sizeof(lblBuf) - 1);
            lblBuf[sizeof(lblBuf) - 1] = '\0';
            withPhoneCamDataLock([&]() {
                if (cmdHex) {
                    strncpy(S.cam.lastCmdHex, cmdHex, sizeof(S.cam.lastCmdHex) - 1);
                    S.cam.lastCmdHex[sizeof(S.cam.lastCmdHex) - 1] = '\0';
                }
                S.cam.recording = start;
                if (start) {
                    S.cam.recElapsedSec = 0.0f;
                    S.cam.hilightCount = 0;
                    lastRecStepMs_ = millis();
                }
                strncpy(S.cam.lastCmdLabel, lblBuf, sizeof(S.cam.lastCmdLabel) - 1);
                S.cam.lastCmdLabel[sizeof(S.cam.lastCmdLabel) - 1] = '\0';
                pPhase = S.powerPhase;
            });
            if (pPhase != PHASE_SLEEP && strcmp(lblBuf, "SLEEP") != 0) {
                AudioEngine::instance().playCamShutterBeep(start);
                showHudToast(start ? "● CAM REC START" : "■ CAM REC SAVED", start ? COLOR_RED : COLOR_EMERALD, 1100);
            }
            char line[64];
            snprintf(line, sizeof(line), "[TX] %s (%s)", start ? "REC START" : "REC STOP", lblBuf);
            appendLogRing(S.cam.logLines, S.cam.logCount, line);
        }
    }

    void execHiLightCmd(const char* reason) {
        CamProtoKind proto = CAM_NONE;
        bool active = false;
        uint16_t nextHiIdx = 1;
        withPhoneCamDataLock([&]() {
            active = (S.cam.state == CAM_LINKED && S.cam.recording);
            proto = S.cam.bondedProto;
            nextHiIdx = (uint16_t)(S.cam.hilightCount + 1);
        });
        if (!active) return;

        bool ok = false;
        const char* cmdHex = nullptr;
        if (proto == CAM_OPEN_GOPRO) {
            const uint8_t hl[2] = { 0x01, 0x18 };
            ok = writeCamBytes(hl, sizeof(hl));
            cmdHex = "01 18";
        } else if (proto == CAM_DJI_OSMO) {
            const uint8_t tagPay[2] = { 0x02, 0x01 };
            uint8_t frame[32];
            size_t frameLen = buildDjiDumlFrame(0x1D, 0x03, 0x40, tagPay, sizeof(tagPay), djiSeq_++, frame, sizeof(frame));
            if (frameLen > 0) ok = writeCamBytes(frame, frameLen);
            cmdHex = "AA .. TAG";
        } else if (proto == CAM_INSTA360) {
            const uint8_t markPkt[8] = {
                0xFC, 0xEF, 0xFE, 0x88, 0x00, 0x02,
                (uint8_t)nextHiIdx, 0x01
            };
            if (instaClientMode_) {
                if (instaUsingCe80_) {
                    ok = writeCamBytes(markPkt, sizeof(markPkt));
                    cmdHex = "CE81 MARK";
                } else {
                    ok = true;
                    cmdHex = "HUD SYNC TAG";
                }
            } else {
                ok = BleRadioCoordinator::instance().notifyInstaMarker(markPkt, sizeof(markPkt));
                if (!ok) {
                    ok = BleRadioCoordinator::instance().notifyInsta(markPkt, sizeof(markPkt));
                }
                cmdHex = "D001/CE82 MARK";
            }
        }
        if (ok) {
            uint16_t curHi = 0;
            char lblBuf[16];
            strncpy(lblBuf, reason ? reason : "MARK", sizeof(lblBuf) - 1);
            lblBuf[sizeof(lblBuf) - 1] = '\0';
            withPhoneCamDataLock([&]() {
                if (cmdHex) {
                    strncpy(S.cam.lastCmdHex, cmdHex, sizeof(S.cam.lastCmdHex) - 1);
                    S.cam.lastCmdHex[sizeof(S.cam.lastCmdHex) - 1] = '\0';
                }
                S.cam.hilightCount++;
                curHi = S.cam.hilightCount;
                strncpy(S.cam.lastCmdLabel, lblBuf, sizeof(S.cam.lastCmdLabel) - 1);
                S.cam.lastCmdLabel[sizeof(S.cam.lastCmdLabel) - 1] = '\0';
            });
            char line[64];
            snprintf(line, sizeof(line), "[TAG] #%u (%s)", curHi, lblBuf);
            appendLogRing(S.cam.logLines, S.cam.logCount, line);
            if (reason && strcmp(reason, "MANUAL") == 0) {
                showHudToast("CAM SYNC TAG DROP!", COLOR_CYAN, 900);
            }
        }
    }

    void push10HzGnssToCam() {
        bool ready = false;
        CamProtoKind proto = CAM_NONE;
        double lat = 0.0, lon = 0.0;
        float spdKph = 0.0f, altM = 0.0f;
        uint8_t sats = 0;
        withPhoneCamDataLock([&]() {
            if (!S.cam.gpsPushOn || !S.gpsFixOk || S.cam.state != CAM_LINKED) return;
            ready = true;
            proto = S.cam.bondedProto;
            lat = S.gpsLat;
            lon = S.gpsLon;
            spdKph = S.speedKph;
            altM = S.gpsAltM;
            sats = S.sats;
        });
        if (!ready) return;

        int32_t latE7 = (int32_t)llround(lat * 1e7);
        int32_t lonE7 = (int32_t)llround(lon * 1e7);
        int16_t spdCms = (int16_t)constrain((int)roundf((spdKph / 3.6f) * 100.0f), 0, 20000);
        int16_t altDm = (int16_t)constrain((int)roundf(altM * 10.0f), -5000, 30000);

        if (proto == CAM_INSTA360 && !instaClientMode_) {
            uint8_t pkt[20] = { 0xFC, 0xEF, 0xFE, 0x87, 0x00, 0x0E, 0x01 };
            memcpy(&pkt[7], &latE7, 4);
            memcpy(&pkt[11], &lonE7, 4);
            memcpy(&pkt[15], &spdCms, 2);
            memcpy(&pkt[17], &altDm, 2);
            pkt[19] = sats;
            if (BleRadioCoordinator::instance().notifyInsta(pkt, sizeof(pkt))) {
                withPhoneCamDataLock([&]() { S.cam.gpsPushPkts++; });
            }
        } else if (proto == CAM_DJI_OSMO) {
            uint8_t pay[14];
            memcpy(&pay[0], &latE7, 4);
            memcpy(&pay[4], &lonE7, 4);
            memcpy(&pay[8], &altDm, 2);
            memcpy(&pay[10], &spdCms, 2);
            pay[12] = sats;
            pay[13] = 0x03; // 3D Fix
            uint8_t frame[48];
            size_t frameLen = buildDjiDumlFrame(0x00, 0x17, 0x00, pay, sizeof(pay), djiSeq_++, frame, sizeof(frame));
            if (frameLen > 0 && writeCamBytes(frame, frameLen)) {
                withPhoneCamDataLock([&]() { S.cam.gpsPushPkts++; });
            }
        }
    }

    void processHudEventMask(uint32_t mask) {
        if (mask == 0) return;
        bool ready = false, autoRec = false, rec = false, autoStop = false, hiSync = false;
        withPhoneCamDataLock([&]() {
            if (S.powerPhase == PHASE_SLEEP || S.cam.state != CAM_LINKED) return;
            ready = true;
            autoRec = S.cam.autoRecOnLaunch;
            rec = S.cam.recording;
            autoStop = S.cam.autoStopOnFinish;
            hiSync = S.cam.hilightOnSync;
        });
        if (!ready) return;

        const bool abortEvt = (mask & (1U << CAM_EVT_ABORT)) != 0;
        const bool finishEvt = (mask & (1U << CAM_EVT_FINISH)) != 0;

        if (!abortEvt && !finishEvt) {
            if (mask & (1U << CAM_EVT_TREE_ARM)) {
                if (autoRec && !rec) { execShutterCmd(true, "COUNTDOWN"); rec = true; }
            }
            if (mask & ((1U << CAM_EVT_LAUNCH) | (1U << CAM_EVT_FOUL_LAUNCH))) {
                const char* lbl = (mask & (1U << CAM_EVT_FOUL_LAUNCH)) ? "FOUL" : "LAUNCH";
                if (autoRec) {
                    if (!rec) { execShutterCmd(true, lbl); rec = true; }
                    else if (hiSync) execHiLightCmd(lbl);
                }
            }
        }
        if (abortEvt && autoStop && rec) {
            execShutterCmd(false, "ABORT");
            rec = false;
        }
        if (finishEvt && autoStop && rec) {
            execShutterCmd(false, "STAGE_END");
            rec = false;
        }
        if (!abortEvt && !finishEvt &&
            (mask & ((1U << CAM_EVT_BEST_LAP) | (1U << CAM_EVT_LAP_SPLIT) | (1U << CAM_EVT_CLAP)))) {
            const char* lbl = (mask & (1U << CAM_EVT_CLAP)) ? "CLAP" : ((mask & (1U << CAM_EVT_BEST_LAP)) ? "BEST_LAP" : "LAP");
            if (rec && hiSync) execHiLightCmd(lbl);
        }
    }

    static void taskEntry(void* arg) {
        static_cast<CamBleEngine*>(arg)->taskLoop();
    }

    void taskLoop() {
        for (;;) {
            PowerPhase pPhase = PHASE_RUN;
            CamBleState cst = CAM_UNPAIRED;
            CamProtoKind proto = CAM_NONE;
            withPhoneCamDataLock([&]() {
                pPhase = S.powerPhase;
                cst = S.cam.state;
                proto = S.cam.bondedProto;
            });

            if (pPhase == PHASE_SLEEP) {
                stopAckPending_.store(false, std::memory_order_release);
                vTaskDelay(pdMS_TO_TICKS(100));
                continue;
            }

            drainSrvEvents();

            if (dropPending_) {
                dropPending_ = false;
                onCentralDisconnect();
            }

            auto& coord = BleRadioCoordinator::instance();
            bool startDial = false;
            bool isManual = false;
            if (!coord.isScanning() && (!cmdMutex_ || xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(15)) == pdTRUE)) {
                if (connectReq_ && (manualDial_ || (!coord.isManualDialPending() && !coord.isObdAutoDialPending()))) {
                    startDial = true;
                    isManual = manualDial_;
                    connectReq_ = false;
                    manualDial_ = false;
                }
                if (cmdMutex_) xSemaphoreGive(cmdMutex_);
            }
            if (startDial) {
                dropPending_ = false;
                bool radioBusy = false;
                bool ok = connectCentralCamera(isManual, radioBusy);
                if (!ok) {
                    if (radioBusy && !isManual) {
                        if (hasBonded_) {
                            withPhoneCamDataLock([&]() { S.cam.state = CAM_LOST; });
                        }
                        nextReconnectMs_ = millis() + 1000UL;
                    } else {
                        if (reconnectFails_ < 4U) reconnectFails_++;
                        withPhoneCamDataLock([&]() { S.cam.state = hasBonded_ ? CAM_LOST : CAM_FAILED; });
                        nextReconnectMs_ = millis() + BleRadioCoordinator::backoffMsForAttempt(reconnectFails_);
                    }
                }
            }

            withPhoneCamDataLock([&]() {
                cst = S.cam.state;
                proto = S.cam.bondedProto;
            });

            if (cst == CAM_LOST && hasBonded_ && (proto != CAM_INSTA360 || bondedInstaClientMode_) &&
                !coord.isScanning() &&
                !coord.isManualDialPending() &&
                !coord.isObdAutoDialPending() &&
                (int32_t)(millis() - nextReconnectMs_) >= 0) {
                dropPending_ = false;
                CamProtoKind bProto = CAM_NONE;
                char bMac[20] = "";
                char bName[36] = "";
                uint8_t bAddrType = 0;
                withPhoneCamDataLock([&]() {
                    bProto = S.cam.bondedProto;
                    strncpy(bMac, S.cam.bondedMac, sizeof(bMac) - 1);
                    bMac[sizeof(bMac) - 1] = '\0';
                    strncpy(bName, S.cam.bondedName, sizeof(bName) - 1);
                    bName[sizeof(bName) - 1] = '\0';
                    bAddrType = S.cam.bondedAddrType;
                });
                if (bMac[0] && bProto != CAM_NONE) {
                    bool restored = false;
                    if (!cmdMutex_ || xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(30)) == pdTRUE) {
                        if (!connectReq_) {
                            targetProto_ = bProto;
                            strncpy(targetMac_, bMac, sizeof(targetMac_) - 1);
                            targetMac_[sizeof(targetMac_) - 1] = '\0';
                            strncpy(targetName_, bName[0] ? bName : bMac, sizeof(targetName_) - 1);
                            targetName_[sizeof(targetName_) - 1] = '\0';
                            targetAddrType_ = bAddrType;
                            instaClientMode_ = (bProto == CAM_INSTA360) && bondedInstaClientMode_;
                            restored = true;
                        }
                        if (cmdMutex_) xSemaphoreGive(cmdMutex_);
                    }
                    if (restored) {
                        bool radioBusy = false;
                        if (!connectCentralCamera(false, radioBusy)) {
                            withPhoneCamDataLock([&]() { S.cam.state = CAM_LOST; });
                            if (radioBusy) {
                                nextReconnectMs_ = millis() + 1000UL;
                            } else {
                                if (reconnectFails_ < 4U) reconnectFails_++;
                                nextReconnectMs_ = millis() + BleRadioCoordinator::backoffMsForAttempt(reconnectFails_);
                            }
                        }
                    } else {
                        nextReconnectMs_ = millis() + 500UL;
                    }
                } else {
                    if (reconnectFails_ < 4U) reconnectFails_++;
                    nextReconnectMs_ = millis() + BleRadioCoordinator::backoffMsForAttempt(reconnectFails_);
                }
            }

            uint8_t act = 0;
            uint32_t evtMask = 0;
            char reasonBuf[16] = "MANUAL";
            portENTER_CRITICAL(&camActionMux_);
            act = pendingAction_;
            pendingAction_ = 0;
            evtMask = pendingEvtMask_;
            pendingEvtMask_ = 0;
            strncpy(reasonBuf, pendingReason_, sizeof(reasonBuf) - 1);
            reasonBuf[sizeof(reasonBuf) - 1] = '\0';
            portEXIT_CRITICAL(&camActionMux_);

            if (act) {
                if (act & ACT_START_REC) execShutterCmd(true, reasonBuf);
                if (act & ACT_STOP_REC) {
                    execShutterCmd(false, reasonBuf, true);
                    stopAckPending_.store(false, std::memory_order_release);
                }
                if (act & ACT_HILIGHT)   execHiLightCmd(reasonBuf);
            }

            if (evtMask) {
                processHudEventMask(evtMask);
            }

            uint32_t now = millis();
            bool recNow = false;
            withPhoneCamDataLock([&]() {
                cst = S.cam.state;
                proto = S.cam.bondedProto;
                recNow = S.cam.recording;
            });

            if (cst == CAM_LINKED) {
                if ((proto != CAM_INSTA360 || instaClientMode_) && (!pCamClient_ || !pCamClient_->isConnected())) {
                    if (pCamClient_ && pCamClient_->isConnected()) pCamClient_->disconnect();
                    dropPending_ = false;
                    onCentralDisconnect();
                    continue;
                }
                if (recNow) {
                    if (lastRecStepMs_ == 0) lastRecStepMs_ = now;
                    float addSec = (float)(now - lastRecStepMs_) / 1000.0f;
                    lastRecStepMs_ = now;
                    withPhoneCamDataLock([&]() {
                        if (S.cam.recording) S.cam.recElapsedSec += addSec;
                    });
                } else {
                    lastRecStepMs_ = now;
                }
                if ((now - lastGpsPushMs_) >= 100) {
                    lastGpsPushMs_ = now;
                    push10HzGnssToCam();
                }
                if (proto == CAM_OPEN_GOPRO && (now - lastKeepAliveMs_) >= 2500) {
                    lastKeepAliveMs_ = now;
                    const uint8_t keepAlive[4] = { 0x03, 0x5B, 0x01, 0x42 };
                    writeCamBytes(keepAlive, sizeof(keepAlive));
                } else if (proto == CAM_INSTA360 && instaClientMode_ && !instaUsingCe80_ &&
                           (now - lastKeepAliveMs_) >= 1500) {
                    lastKeepAliveMs_ = now;
                    const uint8_t kaPkt[7] = { 0x07, 0x00, 0x00, 0x00, 0x05, 0x00, 0x00 };
                    writeCamBytes(kaPkt, sizeof(kaPkt));
                }
            } else {
                stopAckPending_.store(false, std::memory_order_release);
            }

            ulTaskNotifyTake(pdTRUE, pdMS_TO_TICKS(25));
        }
    }
};

// ============================================================================
// UNIFIED CALLBACK WIRING & CROSS-ENGINE HOOK IMPLEMENTATIONS
// ============================================================================
inline void registerAllBleCallbacks() {
    BleRadioCoordinator::instance().registerCallbacks(
        BleObdEngine::onScanDevice,
        [](NimBLEAdvertisedDevice* dev) { PhoneBridgeEngine::instance().handleScanResult(dev); },
        [](NimBLEAdvertisedDevice* dev) { CamBleEngine::instance().handleScanResult(dev); },
        [](BleScanOwner owner) {
            if (owner == SCAN_OBD) BleObdEngine::onScanComplete();
            else if (owner == SCAN_PHONE) PhoneBridgeEngine::instance().onScanComplete();
            else if (owner == SCAN_CAM) CamBleEngine::instance().onScanComplete();
        },
        [](uint16_t connHandle, const char* mac, bool connected) {
            if (connected) {
                CamBleEngine::instance().handleServerConnect(connHandle, mac);
                PhoneBridgeEngine::instance().handleServerConnect(connHandle, mac);
            } else {
                PhoneBridgeEngine::instance().handleDisconnect(connHandle);
                CamBleEngine::instance().handleServerDisconnect(connHandle);
            }
        },
        [](uint16_t uuid16, uint16_t connHandle, const char* mac, uint16_t subVal) {
            PhoneBridgeEngine::instance().handleSubscribe(uuid16, connHandle, mac, subVal);
            CamBleEngine::instance().handleInstaSubscribe(uuid16, connHandle, mac, subVal);
        },
        [](uint16_t uuid16, uint16_t connHandle, const char* mac, const uint8_t* data, size_t len) {
            PhoneBridgeEngine::instance().handleRemoteWrite(uuid16, connHandle, mac, data, len);
            CamBleEngine::instance().handleInstaWrite(uuid16, connHandle, mac, data, len);
        }
    );
}

inline void hudNotifyPhoneCue(uint8_t cmdType, uint8_t cueId, uint8_t flags, uint8_t extra) {
    PhoneBridgeEngine::instance().sendCuePacket(cmdType, cueId, flags, extra);
}

inline void hudNotifyCamEvent(HudCamEvent evt) {
    CamBleEngine::instance().pushHudEvent(evt);
}

