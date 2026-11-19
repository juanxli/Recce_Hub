#pragma once

#include <Arduino.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <ctype.h>
#include "hud_types.h"
#include "ble_radio.h"

class BleObdEngine {
public:
    static BleObdEngine& instance() {
        static BleObdEngine eng;
        return eng;
    }

    static void onScanDevice(NimBLEAdvertisedDevice* dev) {
        instance().handleScanResult(dev);
    }

    static void onScanComplete() {
        auto& eng = instance();
        if (BleRadioCoordinator::instance().isScanningOwner(SCAN_OBD)) return;
        portENTER_CRITICAL(&hudFastMux());
        uint8_t candCount = S.bleCandidateCount;
        portEXIT_CRITICAL(&hudFastMux());
        if (!eng.connectReq_) {
            withDataLock([&]() {
                if (S.bleState == BLE_SCANNING) {
                    S.bleState = (candCount > 0) ? BLE_LIST : BLE_UNPAIRED;
                }
            });
            pushLog(candCount ? "[GAP] Scan complete" : "[GAP] No OBD adapters found");
        }
    }

    void begin() {
        if (initialized_) return;
        rxMutex_ = xSemaphoreCreateMutex();
        cmdMutex_ = xSemaphoreCreateMutex();
        charMutex_ = xSemaphoreCreateMutex();

        Preferences p;
        if (p.begin("ble_obd", true)) {
            String mac = p.getString("mac", "");
            String name = p.getString("name", "");
            uint8_t aType = p.getUChar("atype", 0);
            p.end();
            if (mac.length() >= 11) {
                strncpy(S.bleBondedMac, mac.c_str(), sizeof(S.bleBondedMac) - 1);
                strncpy(S.bleBondedName, name.length() ? name.c_str() : mac.c_str(), sizeof(S.bleBondedName) - 1);
                bondedAddrType_ = aType;
                hasBonded_ = true;
                strncpy(targetMac_, S.bleBondedMac, sizeof(targetMac_) - 1);
                targetAddrType_ = bondedAddrType_;
            }
        }

        BleRadioCoordinator::instance().begin();

        initialized_ = true;
        pushLog("[BLE] NimBLE OBD Client Ready (FFF0/FFE0)");

        if (hasBonded_ && S.dataSource == SRC_OBD_GPS) {
            connectReq_ = true;
            S.bleState = BLE_LOST;
        }

        xTaskCreatePinnedToCore(taskEntry, "BleObdTask", 6144, this, 1, &taskHandle_, 0);
    }

    void startScan(uint32_t durationSec = 4) {
        if (!initialized_) return;
        disconnectClient();
        BleRadioCoordinator::instance().cancelScan();
        if (xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
            connectReq_ = false;
            manualDial_ = false;
            xSemaphoreGive(cmdMutex_);
        }
        portENTER_CRITICAL(&hudFastMux());
        S.bleCandidateCount = 0;
        portEXIT_CRITICAL(&hudFastMux());
        withDataLock([&]() {
            S.bleFocusIdx = 0;
            S.bleFailMsg[0] = '\0';
            S.bleState = BLE_SCANNING;
        });
        BleRadioCoordinator::instance().requestScan(SCAN_OBD, durationSec);
        pushLog("[GAP] Scanning BLE 4.2/5.0 OBD adapters...");
    }

    void stopScan() {
        BleRadioCoordinator::instance().cancelScan();
        portENTER_CRITICAL(&hudFastMux());
        uint8_t candCount = S.bleCandidateCount;
        portEXIT_CRITICAL(&hudFastMux());
        withDataLock([&]() {
            if (S.bleState == BLE_SCANNING) {
                S.bleState = (candCount > 0) ? BLE_LIST : BLE_UNPAIRED;
            }
        });
    }

    void connectCandidate(int idx) {
        if (!initialized_) return;
        BleDeviceCandidate cand = {};
        bool valid = false;
        portENTER_CRITICAL(&hudFastMux());
        if (idx >= 0 && idx < (int)S.bleCandidateCount) {
            cand = S.bleCandidates[idx];
            valid = true;
        }
        portEXIT_CRITICAL(&hudFastMux());
        if (!valid) return;

        BleRadioCoordinator::instance().cancelScan();
        bool armed = false;
        if (xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
            strncpy(targetMac_, cand.mac, sizeof(targetMac_) - 1);
            targetMac_[sizeof(targetMac_) - 1] = '\0';
            strncpy(targetName_, cand.name, sizeof(targetName_) - 1);
            targetName_[sizeof(targetName_) - 1] = '\0';
            targetAddrType_ = cand.addrType;
            reconnectFails_ = 0;
            manualDial_ = true;
            connectReq_ = true;
            BleRadioCoordinator::instance().setManualDialPending(DIAL_OWNER_OBD, true);
            armed = true;
            xSemaphoreGive(cmdMutex_);
        }
        if (!armed) return;
        withDataLock([&]() {
            S.bleFailMsg[0] = '\0';
            S.bleState = BLE_CONNECTING;
        });
        pushLog("[GAP] Connecting target OBD...");
    }

    void connectBonded() {
        if (!initialized_ || !hasBonded_) {
            startScan(4);
            return;
        }
        char macBuf[20] = "";
        char nameBuf[36] = "";
        withDataLock([&]() {
            strncpy(macBuf, S.bleBondedMac, sizeof(macBuf) - 1);
            macBuf[sizeof(macBuf) - 1] = '\0';
            strncpy(nameBuf, S.bleBondedName, sizeof(nameBuf) - 1);
            nameBuf[sizeof(nameBuf) - 1] = '\0';
        });
        if (!macBuf[0]) {
            startScan(4);
            return;
        }
        bool armed = false;
        if (xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(20)) == pdTRUE) {
            strncpy(targetMac_, macBuf, sizeof(targetMac_) - 1);
            targetMac_[sizeof(targetMac_) - 1] = '\0';
            strncpy(targetName_, nameBuf[0] ? nameBuf : macBuf, sizeof(targetName_) - 1);
            targetName_[sizeof(targetName_) - 1] = '\0';
            targetAddrType_ = bondedAddrType_;
            reconnectFails_ = 0;
            manualDial_ = true;
            connectReq_ = true;
            BleRadioCoordinator::instance().setManualDialPending(DIAL_OWNER_OBD, true);
            armed = true;
            xSemaphoreGive(cmdMutex_);
        }
        if (!armed) return;
        withDataLock([&]() { S.bleState = BLE_CONNECTING; });
    }

    void forgetBond() {
        char macBuf[20] = "";
        uint8_t aType = bondedAddrType_;
        bool hasPeerId = false;
        NimBLEAddress peerIdAddr(std::string(""));
        if (pClient_ && pClient_->isConnected()) {
            NimBLEConnInfo ci = pClient_->getConnInfo();
            peerIdAddr = ci.getIdAddress();
            hasPeerId = true;
        }
        withDataLock([&]() {
            strncpy(macBuf, S.bleBondedMac, sizeof(macBuf) - 1);
            macBuf[sizeof(macBuf) - 1] = '\0';
        });
        disconnectClient();
        if (hasPeerId) NimBLEDevice::deleteBond(peerIdAddr);
        BleRadioCoordinator::deleteBondForMac(macBuf, aType);
        Preferences p;
        if (p.begin("ble_obd", false)) {
            p.clear();
            p.end();
        }
        hasBonded_ = false;
        bondedAddrType_ = 0;
        reconnectFails_ = 0;
        withDataLock([&]() {
            S.bleBondedMac[0] = '\0';
            S.bleBondedName[0] = '\0';
            S.bleState = BLE_UNPAIRED;
            S.obdOk = false;
        });
        pushLog("[NVS] Forgot bonded OBD adapter");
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
        BleRadioCoordinator::instance().setManualDialPending(DIAL_OWNER_OBD, false);
        BleRadioCoordinator::instance().setObdAutoDialPending(false);
        if (pClient_ && pClient_->isConnected()) {
            pClient_->disconnect();
        }
        if (charMutex_ && xSemaphoreTake(charMutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
            pWriteChar_ = nullptr;
            pNotifyChar_ = nullptr;
            xSemaphoreGive(charMutex_);
        } else {
            pWriteChar_ = nullptr;
            pNotifyChar_ = nullptr;
        }
        confirmedDtcCount_ = 0;
        pendingDtcCount_ = 0;
        udsMissCount_ = 0;
        withDataLock([&]() {
            S.obdOk = false;
            S.rpm = 0;
            S.obdSpeedKph = 0.0f;
            if (!S.gpsFixOk && !S.demoSimOn) S.speedKph = 0.0f;
            S.gear = 0;
            S.boostBar = 0.0f;
            S.ectC = 0;
            S.sensorValidMask = 0;
            S.obdPidMapLoaded = false;
            S.obdSupported01_20 = 0;
            S.obdSupported21_40 = 0;
            S.obdSupported41_60 = 0;
            S.evCanPowerRxMs = 0;
            S.evPowerKw = 0.0f;
            S.evRegenKw = 0.0f;
            S.dtcCount = 0;
        });
    }

    static bool isLikelyObdName(const char* name) {
        if (!name || !name[0]) return false;
        char up[40];
        size_t n = min(sizeof(up) - 1, strlen(name));
        for (size_t i = 0; i < n; i++) up[i] = (char)toupper((unsigned char)name[i]);
        up[n] = '\0';
        return strstr(up, "OBD") || strstr(up, "ELM") || strstr(up, "VLINKER") ||
               strstr(up, "VEEPEAK") || strstr(up, "VGATE") || strstr(up, "CARISTA") ||
               strstr(up, "IOS-VLINK") || strstr(up, "KONNWEI") || strstr(up, "SCAN");
    }

private:
    BleObdEngine() = default;

    bool initialized_ = false;
    TaskHandle_t taskHandle_ = nullptr;
    SemaphoreHandle_t rxMutex_ = nullptr;
    SemaphoreHandle_t cmdMutex_ = nullptr;
    SemaphoreHandle_t charMutex_ = nullptr;

    NimBLEClient* pClient_ = nullptr;
    NimBLERemoteCharacteristic* pWriteChar_ = nullptr;
    NimBLERemoteCharacteristic* pNotifyChar_ = nullptr;

    volatile bool connectReq_ = false;
    volatile bool manualDial_ = false;
    volatile bool promptReady_ = false;
    volatile bool dropPending_ = false;

    char targetMac_[20] = "";
    char targetName_[36] = "ELM327 OBD";
    uint8_t targetAddrType_ = 0;
    bool hasBonded_ = false;
    uint8_t bondedAddrType_ = 0;

    char rxBuf_[512] = "";
    size_t rxLen_ = 0;
    char lastLine_[512] = "";
    uint32_t nextReconnectMs_ = 0;
    uint8_t reconnectFails_ = 0;
    uint8_t pidCycle_ = 0;
    uint8_t slowDivider_ = 0;
    uint32_t lastDtcPollMs_ = 0;
    uint32_t lastUdsPollMs_ = 0;
    uint8_t dtcModeToggle_ = 0;
    uint8_t udsMissCount_ = 0;
    ObdEvProfileId lastUdsReqProfile_ = EV_PROF_AUTO_UDS;
    VehicleDtc confirmedDtcs_[MAX_ACTIVE_DTCS] = {};
    uint8_t confirmedDtcCount_ = 0;
    VehicleDtc pendingDtcs_[MAX_ACTIVE_DTCS] = {};
    uint8_t pendingDtcCount_ = 0;

    static void pushLog(const char* line) {
        appendLogRing(S.bleLogLines, S.bleLogCount, line);
    }

    template <typename Fn>
    static void withDataLock(Fn&& fn) {
        if (!xDataMutex || xSemaphoreGetMutexHolder(xDataMutex) == xTaskGetCurrentTaskHandle()) {
            fn();
            return;
        }
        if (xSemaphoreTake(xDataMutex, pdMS_TO_TICKS(50)) == pdTRUE) {
            fn();
            xSemaphoreGive(xDataMutex);
        }
    }

    void publishMergedDtcsLocked() {
        uint8_t outCnt = 0;
        for (uint8_t i = 0; i < confirmedDtcCount_ && outCnt < MAX_ACTIVE_DTCS; i++) {
            S.dtcs[outCnt++] = confirmedDtcs_[i];
        }
        for (uint8_t i = 0; i < pendingDtcCount_ && outCnt < MAX_ACTIVE_DTCS; i++) {
            bool dup = false;
            for (uint8_t j = 0; j < outCnt; j++) {
                if (strcmp(S.dtcs[j].code, pendingDtcs_[i].code) == 0) { dup = true; break; }
            }
            if (!dup) S.dtcs[outCnt++] = pendingDtcs_[i];
        }
        S.dtcCount = outCnt;
    }

    class ClientCallbacks : public NimBLEClientCallbacks {
        void onConnect(NimBLEClient* /*c*/) override {}
        void onDisconnect(NimBLEClient* /*c*/) override {
            BleObdEngine::instance().onNimbleDisconnect();
        }
    };

    ClientCallbacks clientCb_;

    void onNimbleDisconnect() {
        // NimBLE host task callback: never block on xDataMutex or GATT I/O.
        if (charMutex_ && xSemaphoreTake(charMutex_, 0) == pdTRUE) {
            pWriteChar_ = nullptr;
            pNotifyChar_ = nullptr;
            xSemaphoreGive(charMutex_);
        }
        dropPending_ = true;
    }

    void handleDisconnect() {
        if (charMutex_ && xSemaphoreTake(charMutex_, pdMS_TO_TICKS(30)) == pdTRUE) {
            pWriteChar_ = nullptr;
            pNotifyChar_ = nullptr;
            xSemaphoreGive(charMutex_);
        } else {
            pWriteChar_ = nullptr;
            pNotifyChar_ = nullptr;
        }
        confirmedDtcCount_ = 0;
        pendingDtcCount_ = 0;
        udsMissCount_ = 0;
        withDataLock([&]() {
            S.obdOk = false;
            S.rpm = 0;
            S.obdSpeedKph = 0.0f;
            if (!S.gpsFixOk && !S.demoSimOn) S.speedKph = 0.0f;
            S.gear = 0;
            S.boostBar = 0.0f;
            S.ectC = 0;
            S.sensorValidMask = 0;
            S.obdPidMapLoaded = false;
            S.obdSupported01_20 = 0;
            S.obdSupported21_40 = 0;
            S.obdSupported41_60 = 0;
            S.evCanPowerRxMs = 0;
            S.evPowerKw = 0.0f;
            S.evRegenKw = 0.0f;
            S.dtcCount = 0;
            if (S.bleState == BLE_LINKED || S.bleState == BLE_AT_INIT) {
                S.bleState = BLE_LOST;
                reconnectFails_ = 1;
                nextReconnectMs_ = millis() + BleRadioCoordinator::backoffMsForAttempt(1);
            }
        });
        pushLog("[GAP] OBD Disconnected - Watchdog Armed");
    }

    void handleScanResult(NimBLEAdvertisedDevice* dev) {
        if (!dev) return;
        std::string macStr = dev->getAddress().toString();
        std::string nameStr = dev->getName();
        bool svcMatch = dev->isAdvertisingService(NimBLEUUID((uint16_t)0xFFF0)) ||
                        dev->isAdvertisingService(NimBLEUUID((uint16_t)0xFFE0));
        bool likely = svcMatch || isLikelyObdName(nameStr.c_str());

        if (nameStr.empty() && !svcMatch) return;

        // Spinlock protects candidate list without risking deadlock with xDataMutex
        portENTER_CRITICAL(&hudFastMux());
        for (uint8_t i = 0; i < S.bleCandidateCount; i++) {
            if (strcasecmp(S.bleCandidates[i].mac, macStr.c_str()) == 0) {
                S.bleCandidates[i].rssi = (int8_t)dev->getRSSI();
                portEXIT_CRITICAL(&hudFastMux());
                return;
            }
        }

        if (S.bleCandidateCount < 10) {
            BleDeviceCandidate& c = S.bleCandidates[S.bleCandidateCount++];
            strncpy(c.name, nameStr.length() ? nameStr.c_str() : "BLE-OBD", sizeof(c.name) - 1);
            c.name[sizeof(c.name) - 1] = '\0';
            strncpy(c.mac, macStr.c_str(), sizeof(c.mac) - 1);
            c.mac[sizeof(c.mac) - 1] = '\0';
            c.addrType = dev->getAddressType();
            c.rssi = (int8_t)dev->getRSSI();
            c.isLikelyObd = likely;

            // Insertion sort: likely OBD first, then stronger RSSI
            for (int i = (int)S.bleCandidateCount - 1; i > 0; i--) {
                bool swapNeeded = false;
                if (S.bleCandidates[i].isLikelyObd && !S.bleCandidates[i - 1].isLikelyObd) {
                    swapNeeded = true;
                } else if (S.bleCandidates[i].isLikelyObd == S.bleCandidates[i - 1].isLikelyObd &&
                           S.bleCandidates[i].rssi > S.bleCandidates[i - 1].rssi) {
                    swapNeeded = true;
                }
                if (swapNeeded) {
                    BleDeviceCandidate tmp = S.bleCandidates[i - 1];
                    S.bleCandidates[i - 1] = S.bleCandidates[i];
                    S.bleCandidates[i] = tmp;
                } else {
                    break;
                }
            }
        }
        portEXIT_CRITICAL(&hudFastMux());
    }

    void onNotifyData(const uint8_t* data, size_t len) {
        if (!data || len == 0 || !rxMutex_) return;
        if (xSemaphoreTake(rxMutex_, pdMS_TO_TICKS(10)) == pdTRUE) {
            for (size_t i = 0; i < len; i++) {
                char c = (char)data[i];
                if (c == '>') {
                    rxBuf_[rxLen_] = '\0';
                    strncpy(lastLine_, rxBuf_, sizeof(lastLine_) - 1);
                    lastLine_[sizeof(lastLine_) - 1] = '\0';
                    rxLen_ = 0;
                    promptReady_ = true;
                } else if (c != '\0') {
                    if (rxLen_ < sizeof(rxBuf_) - 1) {
                        rxBuf_[rxLen_++] = c;
                    }
                }
            }
            xSemaphoreGive(rxMutex_);
        }
    }

    static uint8_t estimateGear(float speedKph, uint16_t rpm) {
        if (speedKph < 5.0f || rpm < 900) return 1;
        float ratio = (float)rpm / speedKph;
        if (ratio > 115.0f) return 1;
        if (ratio > 76.0f)  return 2;
        if (ratio > 54.0f)  return 3;
        if (ratio > 41.0f)  return 4;
        if (ratio > 32.0f)  return 5;
        return 6;
    }

    static bool hexByte(const char* p, uint8_t& val) {
        auto h = [](char c) -> int {
            if (c >= '0' && c <= '9') return c - '0';
            if (c >= 'A' && c <= 'F') return 10 + (c - 'A');
            if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
            return -1;
        };
        int hi = h(p[0]), lo = h(p[1]);
        if (hi < 0 || lo < 0) return false;
        val = (uint8_t)((hi << 4) | lo);
        return true;
    }

    static bool isHexLine(const char* s, size_t len) {
        if (len == 0) return false;
        for (size_t i = 0; i < len; i++) {
            char c = s[i];
            if (!((c >= '0' && c <= '9') || (c >= 'A' && c <= 'F'))) return false;
        }
        return true;
    }

    // Reassembles single-frame OBD or ISO-TP multi-frame (0: / 1: / 2:) ELM327 replies into bytes
    static size_t reassembleIsoTpPayload(const char* raw, uint8_t* outBytes, size_t maxBytes) {
        if (!raw || !outBytes || maxBytes == 0) return 0;
        char hexBuf[512];
        size_t hexLen = 0;
        bool hasMultiFrame = (strchr(raw, ':') != nullptr);

        size_t pos = 0;
        size_t rawLen = strlen(raw);
        while (pos < rawLen) {
            while (pos < rawLen && (raw[pos] == '\r' || raw[pos] == '\n')) pos++;
            size_t lineStart = pos;
            while (pos < rawLen && raw[pos] != '\r' && raw[pos] != '\n') pos++;

            char cleanLine[160];
            size_t cl = 0;
            for (size_t i = lineStart; i < pos && cl < sizeof(cleanLine) - 1; i++) {
                char c = raw[i];
                if (c == ' ' || c == '\t') continue;
                cleanLine[cl++] = (char)toupper((unsigned char)c);
            }
            cleanLine[cl] = '\0';
            if (cl < 2) continue;

            const char* colon = strchr(cleanLine, ':');
            const char* hexPart = colon ? (colon + 1) : cleanLine;
            size_t hLen = strlen(hexPart);
            if (!colon && hasMultiFrame && hLen <= 3 && isHexLine(hexPart, hLen)) {
                continue; // Skip ISO-TP total-length prefix line (e.g. "03D")
            }
            if (!isHexLine(hexPart, hLen)) continue;

            for (size_t i = 0; i < hLen && hexLen < sizeof(hexBuf) - 1; i++) {
                hexBuf[hexLen++] = hexPart[i];
            }
        }
        hexBuf[hexLen] = '\0';

        size_t count = 0;
        for (size_t i = 0; i + 1 < hexLen && count < maxBytes; i += 2) {
            uint8_t b = 0;
            if (!hexByte(&hexBuf[i], b)) break;
            outBytes[count++] = b;
        }
        return count;
    }

    static bool isPidSupportedInMap(uint8_t pid, uint32_t m01, uint32_t m21, uint32_t m41) {
        if (pid >= 0x01 && pid <= 0x20) return (m01 & (1UL << (32 - pid))) != 0;
        if (pid >= 0x21 && pid <= 0x40) return (m21 & (1UL << (32 - (pid - 0x20)))) != 0;
        if (pid >= 0x41 && pid <= 0x60) return (m41 & (1UL << (32 - (pid - 0x40)))) != 0;
        return false;
    }

    static void lookupDtcMeta(const char* code, SensorAlertLevel& lvl, char* title, size_t tLen, char* act, size_t aLen) {
        struct DtcDesc { const char* code; SensorAlertLevel lvl; const char* title; const char* act; };
        static const DtcDesc TBL[] = {
            { "P0524", ALERT_CRIT, "OIL PRESS TOO LOW",     "KILL ENGINE / PULL OFF NOW" },
            { "P0521", ALERT_WARN, "OIL PRESS SENSOR RANGE",  "CHECK OIL PRESS / SENDER" },
            { "P0217", ALERT_CRIT, "COOLANT OVERTEMP",        "COOL DOWN LAP / HEATER MAX" },
            { "P0234", ALERT_CRIT, "TURBO OVERBOOST",         "LIFT THROTTLE / WASTEGATE" },
            { "P0300", ALERT_CRIT, "RANDOM MISFIRE DETECTED", "REDUCE LOAD / CHECK IGN" },
            { "P0562", ALERT_CRIT, "SYSTEM VOLTAGE LOW",      "ALTERNATOR / 12V FAULT" },
            { "P0A80", ALERT_CRIT, "HV PACK CELL IMBALANCE",  "THERMAL DERATE / BOX NOW" },
            { "P0AA6", ALERT_CRIT, "HV ISOLATION FAULT",      "STOP CAR / DO NOT CHARGE" },
            { "P0A7F", ALERT_WARN, "HV PACK DETERIORATION",   "POWER DERATE / CHECK BMS" },
            { "P0118", ALERT_WARN, "ECT SENSOR HIGH",         "CHECK COOLANT / SENDER" },
            { "P0113", ALERT_WARN, "IAT SENSOR HIGH",         "CHECK INTAKE / MAF" },
            { "P0420", ALERT_WARN, "CATALYST EFFICIENCY LOW", "CHECK EXHAUST / O2" }
        };
        for (size_t i = 0; i < sizeof(TBL) / sizeof(TBL[0]); i++) {
            if (strcmp(code, TBL[i].code) == 0) {
                lvl = TBL[i].lvl;
                strncpy(title, TBL[i].title, tLen - 1); title[tLen - 1] = '\0';
                strncpy(act, TBL[i].act, aLen - 1); act[aLen - 1] = '\0';
                return;
            }
        }
        lvl = (code[0] == 'P' && (code[2] == 'A' || code[1] == '0')) ? ALERT_CRIT : ALERT_WARN;
        snprintf(title, tLen, "ECU FAULT %s", code);
        snprintf(act, aLen, "SCAN ECU / CHECK VEHICLE");
    }

    static void appendDtcPairsFromBytes(const uint8_t* bytes, size_t len, uint8_t serviceResp,
                                        VehicleDtc* parsed, uint8_t& found, bool& sawResp,
                                        bool isIsoTpCan = false) {
        if (!bytes || len < 2) return;
        size_t startIdx = 0;
        size_t effLen = len;
        if (bytes[0] <= 0x07 && len >= (size_t)(1 + bytes[0]) && bytes[1] == serviceResp) {
            startIdx = 1;
            effLen = min(len, (size_t)(1 + bytes[0]));
        } else if (bytes[0] != serviceResp) {
            return;
        }
        sawResp = true;
        if (startIdx + 1 >= effLen) return;

        size_t offset = startIdx + 1;
        size_t rem = effLen - offset;
        size_t dtcBytesOffset = offset;
        size_t numPairs = 0;

        // ISO 15765 CAN Mode 03/07 inserts a 1-byte DTC count before the 2-byte pairs
        if (bytes[offset] == 0x00 && (rem <= 2 || bytes[offset + 1] == 0x00)) {
            numPairs = 0;
        } else if (bytes[offset] <= 16 && rem >= (size_t)(1 + bytes[offset] * 2) &&
                   (isIsoTpCan || ((rem - 1) % 2 == 0))) {
            numPairs = bytes[offset];
            dtcBytesOffset = offset + 1;
        } else {
            numPairs = rem / 2;
        }

        static const char SYS_CH[4] = { 'P', 'C', 'B', 'U' };
        for (size_t k = 0; k < numPairs && (dtcBytesOffset + k * 2 + 1) < effLen && found < MAX_ACTIVE_DTCS; k++) {
            uint8_t hi = bytes[dtcBytesOffset + k * 2];
            uint8_t lo = bytes[dtcBytesOffset + k * 2 + 1];
            if (hi == 0x00 && lo == 0x00) continue;

            VehicleDtc d = {};
            snprintf(d.code, sizeof(d.code), "%c%u%X%02X",
                     SYS_CH[(hi >> 6) & 0x03],
                     (unsigned)((hi >> 4) & 0x03),
                     (unsigned)(hi & 0x0F),
                     (unsigned)lo);
            bool dup = false;
            for (uint8_t e = 0; e < found; e++) {
                if (strcmp(parsed[e].code, d.code) == 0) { dup = true; break; }
            }
            if (dup) continue;
            lookupDtcMeta(d.code, d.level, d.title, sizeof(d.title), d.action, sizeof(d.action));
            parsed[found++] = d;
        }
    }

    bool decodeMultiEcuObdDtcs(const char* raw, uint8_t serviceResp) {
        if (!raw) return false;
        VehicleDtc parsed[MAX_ACTIVE_DTCS] = {};
        uint8_t found = 0;
        bool sawResp = false;

        char blockHex[512];
        size_t blockHexLen = 0;
        size_t pendingIsoTpLen = 0;
        size_t blockExpectedBytes = 0;
        bool blockIsIsoTpCan = false;
        auto flushBlock = [&]() {
            if (blockHexLen < 4) {
                blockHexLen = 0;
                blockExpectedBytes = 0;
                blockIsIsoTpCan = false;
                return;
            }
            uint8_t bytes[128];
            size_t count = 0;
            for (size_t i = 0; i + 1 < blockHexLen && count < sizeof(bytes); i += 2) {
                uint8_t b = 0;
                if (!hexByte(&blockHex[i], b)) break;
                bytes[count++] = b;
            }
            if (blockExpectedBytes > 0 && count > blockExpectedBytes) {
                count = blockExpectedBytes;
            }
            appendDtcPairsFromBytes(bytes, count, serviceResp, parsed, found, sawResp, blockIsIsoTpCan);
            blockHexLen = 0;
            blockExpectedBytes = 0;
            blockIsIsoTpCan = false;
        };

        size_t pos = 0;
        size_t rawLen = strlen(raw);
        while (pos < rawLen) {
            while (pos < rawLen && (raw[pos] == '\r' || raw[pos] == '\n')) pos++;
            size_t lineStart = pos;
            while (pos < rawLen && raw[pos] != '\r' && raw[pos] != '\n') pos++;

            char cleanLine[160];
            size_t cl = 0;
            for (size_t i = lineStart; i < pos && cl < sizeof(cleanLine) - 1; i++) {
                char c = raw[i];
                if (c == ' ' || c == '\t') continue;
                cleanLine[cl++] = (char)toupper((unsigned char)c);
            }
            cleanLine[cl] = '\0';
            if (cl < 2) continue;

            const char* colon = strchr(cleanLine, ':');
            if (colon) {
                const char* hexPart = colon + 1;
                size_t hLen = strlen(hexPart);
                if (!isHexLine(hexPart, hLen)) continue;
                if (colon == cleanLine + 1 && cleanLine[0] == '0') {
                    flushBlock();
                    blockExpectedBytes = pendingIsoTpLen;
                    pendingIsoTpLen = 0;
                }
                blockIsIsoTpCan = true;
                for (size_t i = 0; i < hLen && blockHexLen < sizeof(blockHex) - 1; i++) {
                    blockHex[blockHexLen++] = hexPart[i];
                }
            } else {
                if (!isHexLine(cleanLine, cl)) continue;
                if (cl <= 3) {
                    flushBlock();
                    size_t parsedLen = 0;
                    for (size_t i = 0; i < cl; i++) {
                        char ch = cleanLine[i];
                        parsedLen = (parsedLen << 4) | (size_t)(ch >= 'A' ? (10 + ch - 'A') : (ch - '0'));
                    }
                    pendingIsoTpLen = parsedLen;
                    continue; // ISO-TP total-length prefix line (e.g. "00E")
                }
                pendingIsoTpLen = 0;
                flushBlock();
                const char* hexPart = cleanLine;
                size_t hLen = cl;
                if ((hLen & 1U) != 0 && hLen >= 7) {
                    hexPart += 3; // Strip 11-bit CAN ID header (e.g. "7E8")
                    hLen -= 3;
                }
                for (size_t i = 0; i < hLen && blockHexLen < sizeof(blockHex) - 1; i++) {
                    blockHex[blockHexLen++] = hexPart[i];
                }
                flushBlock();
            }
        }
        flushBlock();

        if (!sawResp) return false;

        withDataLock([&]() {
            S.obdLastRxMs = millis();
            if (serviceResp == 0x43) {
                confirmedDtcCount_ = found;
                for (uint8_t i = 0; i < found; i++) confirmedDtcs_[i] = parsed[i];
            } else {
                pendingDtcCount_ = found;
                for (uint8_t i = 0; i < found; i++) pendingDtcs_[i] = parsed[i];
            }
            publishMergedDtcsLocked();
        });
        return true;
    }

    void parseObdReply(const char* raw, int expectedPid = -1) {
        if (expectedPid < 0 && (decodeMultiEcuObdDtcs(raw, 0x43) || decodeMultiEcuObdDtcs(raw, 0x47))) {
            return;
        }
        uint8_t bytes[128];
        size_t len = reassembleIsoTpPayload(raw, bytes, sizeof(bytes));
        if (len < 3) return;

        // Locate Service 01 response byte 0x41 at frame start (or after 1-byte ISO-TP single-frame length)
        size_t idx41 = 0;
        if (bytes[0] == 0x41) {
            idx41 = 0;
        } else if (len >= 4 && bytes[0] <= 0x07 && bytes[1] == 0x41) {
            idx41 = 1;
        } else {
            return;
        }

        uint8_t pid = bytes[idx41 + 1];
        if (expectedPid >= 0 && pid != (uint8_t)expectedPid) return;
        uint8_t a = bytes[idx41 + 2];
        uint8_t b = (idx41 + 3 < len) ? bytes[idx41 + 3] : 0;
        uint8_t c = (idx41 + 4 < len) ? bytes[idx41 + 4] : 0;
        uint8_t d = (idx41 + 5 < len) ? bytes[idx41 + 5] : 0;

        if ((pid == 0x00 || pid == 0x20 || pid == 0x40) && idx41 + 5 < len) {
            uint32_t mask = ((uint32_t)a << 24) | ((uint32_t)b << 16) | ((uint32_t)c << 8) | d;
            withDataLock([&]() {
                if (pid == 0x00) { S.obdSupported01_20 = mask; S.obdPidMapLoaded = true; }
                else if (pid == 0x20) S.obdSupported21_40 = mask;
                else if (pid == 0x40) S.obdSupported41_60 = mask;
                S.obdLastRxMs = millis();
            });
        } else if (pid == 0x0C && idx41 + 3 < len) {
            uint16_t rpmVal = (uint16_t)((((uint32_t)a << 8) | b) / 4U);
            withDataLock([&]() {
                S.rpm = rpmVal;
                S.obdLastRxMs = millis();
                S.gear = estimateGear(S.speedKph, rpmVal);
            });
        } else if (pid == 0x0D) {
            float spd = (float)a;
            withDataLock([&]() {
                S.obdSpeedKph = spd;
                if (S.dataSource == SRC_OBD_GPS) {
                    S.speedKph = spd;
                    if (spd > S.topSpeedKph) S.topSpeedKph = spd;
                }
                S.obdLastRxMs = millis();
                S.gear = estimateGear(S.speedKph, S.rpm);
            });
        } else if (pid == 0x05) {
            int16_t ect = (int16_t)a - 40;
            withDataLock([&]() {
                S.ectC = ect;
                S.sensorValidMask |= VALID_ECT;
                S.obdLastRxMs = millis();
            });
        } else if (pid == 0x0B) {
            float boost = ((float)a - 101.325f) * 0.01f;
            withDataLock([&]() {
                S.boostBar = boost;
                if (boost > S.peakBoostBar) S.peakBoostBar = boost;
                S.sensorValidMask |= VALID_BOOST;
                S.obdLastRxMs = millis();
            });
        } else if (pid == 0x0F) {
            int16_t iat = (int16_t)a - 40;
            withDataLock([&]() {
                S.iatTempC = iat;
                S.sensorValidMask |= VALID_IAT;
                S.obdLastRxMs = millis();
            });
        } else if (pid == 0x42 && idx41 + 3 < len) {
            float volts = ((float)(((uint16_t)a << 8) | b)) * 0.001f;
            if (volts >= 6.0f && volts <= 18.0f) {
                withDataLock([&]() {
                    S.car12vV = volts;
                    S.evAux12vV = volts;
                    S.sensorValidMask |= VALID_CAR_12V;
                    S.obdLastRxMs = millis();
                });
            }
        } else if (pid == 0x5C) {
            int16_t oilt = (int16_t)a - 40;
            withDataLock([&]() {
                S.oilTempC = oilt;
                S.sensorValidMask |= VALID_OIL_TEMP;
                S.obdLastRxMs = millis();
            });
        }
    }

    // Extensible OEM UDS Mode 22 EV BMS Poller (resets ATSH7DF / ATCRA when complete)
    bool pollEvUdsBmsProfile(ObdEvProfileId reqProfile) {
        char rsp[384] = "";
        bool parsedOk = false;
        auto sendAtRefresh = [&](const char* cmd, uint32_t timeoutMs) -> bool {
            if (!sendAtWait(cmd, timeoutMs, rsp, sizeof(rsp))) return false;
            if (strstr(rsp, "OK") && !strstr(rsp, "ERROR") && !strchr(rsp, '?')) {
                withDataLock([&]() { S.obdLastRxMs = millis(); });
            }
            return true;
        };

        auto probeHyundai = [&]() {
            sendAtRefresh("ATSH7E4", 250);
            sendAtRefresh("ATCRA7EC", 200);
            if (sendAtWait("220101", 450, rsp, sizeof(rsp)) && !strstr(rsp, "NO DATA") && !strstr(rsp, "7F22")) {
                uint8_t b[96];
                size_t n = reassembleIsoTpPayload(rsp, b, sizeof(b));
                if (n >= 33 && b[0] == 0x62 && b[1] == 0x01 && b[2] == 0x01) {
                    const uint8_t* d = b + 3; // UDS payload after 62 01 01
                    float socBms = d[4] * 0.5f;
                    int16_t currDeciA = (int16_t)(((uint16_t)d[10] << 8) | d[11]);
                    uint16_t hvDeciV = ((uint16_t)d[12] << 8) | d[13];
                    float hvV = hvDeciV * 0.1f;
                    float currA = currDeciA * 0.1f;
                    int16_t maxCellC = (int8_t)d[14];
                    uint16_t maxCvMv = (uint16_t)d[23] * 20U;
                    uint16_t minCvMv = (uint16_t)d[25] * 20U;
                    uint16_t deltaMv = (maxCvMv >= minCvMv && minCvMv > 1500) ? (maxCvMv - minCvMv) : 0;
                    float aux12 = d[29] * 0.1f;

                    if (hvV >= 180.0f && hvV <= 950.0f && socBms >= 0.0f && socBms <= 100.0f &&
                        maxCellC >= -35 && maxCellC <= 95) {
                        float packKw = (hvV * currA) / 1000.0f;
                        withDataLock([&]() {
                            S.evSocPct = socBms;
                            S.evHvPackV = (int16_t)lroundf(hvV);
                            S.evCellTempC = maxCellC;
                            if (deltaMv < 1000) S.evCellDeltaMv = deltaMv;
                            if (aux12 >= 8.0f && aux12 <= 16.5f) {
                                S.evAux12vV = aux12;
                                S.car12vV = aux12;
                                S.sensorValidMask |= VALID_CAR_12V;
                            }
                            S.evPowerKw = packKw;
                            S.evRegenKw = (packKw < 0.0f) ? (-packKw) : 0.0f;
                            S.evInvTempC = (S.sensorValidMask & VALID_ECT) ? S.ectC : (maxCellC + 6);
                            S.evMotTempC = (S.sensorValidMask & VALID_ECT) ? (S.ectC + 6) : (maxCellC + 12);
                            S.evCanPowerRxMs = millis();
                            S.obdLastRxMs = millis();
                            S.sensorValidMask |= (VALID_EV_BMS | VALID_EV_SOC);
                            S.detectedEvProfile = EV_PROF_HYUNDAI_EGMP;
                        });
                        parsedOk = true;
                    }
                }
            }
        };

        auto probeVwMeb = [&]() {
            sendAtRefresh("ATSH7E5", 250);
            sendAtRefresh("ATCRA7ED", 200);
            if (sendAtWait("22028C", 400, rsp, sizeof(rsp)) && !strstr(rsp, "NO DATA") && !strstr(rsp, "7F22")) {
                uint8_t b[48];
                size_t n = reassembleIsoTpPayload(rsp, b, sizeof(b));
                if (n >= 5 && b[0] == 0x62 && b[1] == 0x02 && b[2] == 0x8C) {
                    float soc = b[3] * 0.4f;
                    if (soc >= 0.0f && soc <= 100.0f) {
                        withDataLock([&]() {
                            S.evSocPct = soc;
                            S.obdLastRxMs = millis();
                            S.sensorValidMask |= VALID_EV_SOC;
                            S.detectedEvProfile = EV_PROF_VW_MEB;
                        });
                        parsedOk = true;
                    }
                }
            }
        };

        ObdEvProfileId prevDetected = EV_PROF_AUTO_UDS;
        withDataLock([&]() { prevDetected = S.detectedEvProfile; });

        if (reqProfile == EV_PROF_HYUNDAI_EGMP) {
            probeHyundai();
        } else if (reqProfile == EV_PROF_VW_MEB) {
            probeVwMeb();
        } else if (prevDetected == EV_PROF_VW_MEB) {
            probeVwMeb();
            if (!parsedOk) probeHyundai();
        } else {
            probeHyundai();
            if (!parsedOk) probeVwMeb();
        }

        // Always restore standard OBD broadcast header + clear RX filter
        sendAtRefresh("ATCRA", 180);
        sendAtRefresh("ATSH7DF", 180);
        return parsedOk;
    }

    bool sendAtWait(const char* cmd, uint32_t timeoutMs, char* outBuf = nullptr, size_t outCap = 0) {
        if (outBuf && outCap > 0) outBuf[0] = '\0';
        if (dropPending_ || !pClient_ || !pClient_->isConnected()) return false;
        if (!rxMutex_ || xSemaphoreTake(rxMutex_, pdMS_TO_TICKS(50)) != pdTRUE) return false;
        rxLen_ = 0;
        lastLine_[0] = '\0';
        promptReady_ = false;
        xSemaphoreGive(rxMutex_);

        char tx[40];
        snprintf(tx, sizeof(tx), "%s\r", cmd);
        bool ok = false;
        if (charMutex_ && xSemaphoreTake(charMutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
            NimBLERemoteCharacteristic* wc = pWriteChar_;
            if (wc && pClient_ && pClient_->isConnected() && !dropPending_) {
                bool preferNoRsp = wc->canWriteNoResponse() && !wc->canWrite();
                ok = wc->writeValue((const uint8_t*)tx, strlen(tx), !preferNoRsp);
                if (!ok) {
                    ok = wc->writeValue((const uint8_t*)tx, strlen(tx), preferNoRsp);
                }
            }
            xSemaphoreGive(charMutex_);
        }
        if (!ok) return false;

        uint32_t startMs = millis();
        while ((millis() - startMs) < timeoutMs) {
            if (dropPending_ || !pClient_ || !pClient_->isConnected() || S.bleState == BLE_SCANNING) return false;
            if (promptReady_) {
                if (outBuf && outCap > 0 && rxMutex_ && xSemaphoreTake(rxMutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
                    strncpy(outBuf, lastLine_, outCap - 1);
                    outBuf[outCap - 1] = '\0';
                    xSemaphoreGive(rxMutex_);
                }
                return true;
            }
            vTaskDelay(pdMS_TO_TICKS(5));
        }
        return false;
    }

    bool performConnectAndHandshake(bool isManual, bool& outRadioBusy) {
        outRadioBusy = false;
        auto& coord = BleRadioCoordinator::instance();
        if (!isManual && coord.isManualDialPending()) {
            outRadioBusy = true;
            return false;
        }
        if (!coord.takeDialLock(isManual ? 8000 : 2500)) {
            if (isManual) {
                coord.setManualDialPending(DIAL_OWNER_OBD, false);
                withDataLock([&]() {
                    strncpy(S.bleFailMsg, "BLE RADIO BUSY", sizeof(S.bleFailMsg) - 1);
                    S.bleFailMsg[sizeof(S.bleFailMsg) - 1] = '\0';
                });
                pushLog("[ERR] OBD Dial Busy");
            } else {
                outRadioBusy = true;
            }
            return false;
        }
        bool dialHeld = true;
        auto releaseDial = [&]() {
            if (dialHeld) {
                dialHeld = false;
                if (isManual) coord.setManualDialPending(DIAL_OWNER_OBD, false);
                coord.giveDialLock();
            }
        };

        auto clearChars = [&]() {
            if (charMutex_ && xSemaphoreTake(charMutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
                pWriteChar_ = nullptr;
                pNotifyChar_ = nullptr;
                xSemaphoreGive(charMutex_);
            } else {
                pWriteChar_ = nullptr;
                pNotifyChar_ = nullptr;
            }
        };

        char dialMac[20] = "";
        char dialName[36] = "ELM327 OBD";
        uint8_t dialAddrType = 0;
        if (!cmdMutex_ || xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(30)) == pdTRUE) {
            strncpy(dialMac, targetMac_, sizeof(dialMac) - 1);
            dialMac[sizeof(dialMac) - 1] = '\0';
            strncpy(dialName, targetName_, sizeof(dialName) - 1);
            dialName[sizeof(dialName) - 1] = '\0';
            dialAddrType = targetAddrType_;
            if (cmdMutex_) xSemaphoreGive(cmdMutex_);
        }
        if (!dialMac[0] || S.powerPhase == PHASE_SLEEP) {
            releaseDial();
            return false;
        }

        clearChars();
        confirmedDtcCount_ = 0;
        pendingDtcCount_ = 0;
        udsMissCount_ = 0;
        withDataLock([&]() {
            S.bleState = BLE_CONNECTING;
            S.obdPidMapLoaded = false;
            S.obdSupported01_20 = 0;
            S.obdSupported21_40 = 0;
            S.obdSupported41_60 = 0;
            S.dtcCount = 0;
        });
        if (!pClient_) {
            pClient_ = NimBLEDevice::createClient();
            if (!pClient_) {
                withDataLock([&]() {
                    strncpy(S.bleFailMsg, "BLE CLIENT ALLOC FAIL", sizeof(S.bleFailMsg) - 1);
                    S.bleFailMsg[sizeof(S.bleFailMsg) - 1] = '\0';
                });
                pushLog("[ERR] NimBLE createClient() failed");
                releaseDial();
                return false;
            }
            pClient_->setClientCallbacks(&clientCb_, false);
            pClient_->setConnectionParams(12, 12, 0, 400);
            pClient_->setConnectTimeout(6);
        }
        if (pClient_->isConnected()) pClient_->disconnect();

        NimBLEAddress addr(std::string(dialMac), dialAddrType);
        if (!pClient_->connect(addr, true)) {
            withDataLock([&]() {
                strncpy(S.bleFailMsg, "GATT CONNECT TIMEOUT", sizeof(S.bleFailMsg) - 1);
                S.bleFailMsg[sizeof(S.bleFailMsg) - 1] = '\0';
            });
            pushLog("[ERR] Connect failed / adapter busy");
            releaseDial();
            return false;
        }
        pushLog("[GATT] Connected · Discovering 0xFFF0/0xFFE0");

        NimBLERemoteCharacteristic* nc = nullptr;
        NimBLERemoteCharacteristic* wc = nullptr;
        NimBLERemoteService* svc = pClient_->getService(NimBLEUUID((uint16_t)0xFFF0));
        if (svc) {
            nc = svc->getCharacteristic(NimBLEUUID((uint16_t)0xFFF1));
            wc = svc->getCharacteristic(NimBLEUUID((uint16_t)0xFFF2));
            if (!wc) wc = nc;
        } else {
            svc = pClient_->getService(NimBLEUUID((uint16_t)0xFFE0));
            if (svc) {
                nc = svc->getCharacteristic(NimBLEUUID((uint16_t)0xFFE1));
                wc = nc;
            }
        }

        if (!nc || !wc || (!nc->canNotify() && !nc->canIndicate())) {
            clearChars();
            withDataLock([&]() {
                strncpy(S.bleFailMsg, "NO OBD SERVICE 0xFFF0/0xFFE0", sizeof(S.bleFailMsg) - 1);
                S.bleFailMsg[sizeof(S.bleFailMsg) - 1] = '\0';
            });
            pushLog("[ERR] Missing ELM327 GATT chars");
            pClient_->disconnect();
            releaseDial();
            return false;
        }

        auto cb = [](NimBLERemoteCharacteristic* /*c*/, uint8_t* d, size_t l, bool /*n*/) {
            BleObdEngine::instance().onNotifyData(d, l);
        };
        if (!nc->subscribe(true, cb, true)) {
            if (!nc->subscribe(true, cb, false)) {
                clearChars();
                withDataLock([&]() {
                    strncpy(S.bleFailMsg, "CCCD NOTIFY SUBSCRIBE FAIL", sizeof(S.bleFailMsg) - 1);
                    S.bleFailMsg[sizeof(S.bleFailMsg) - 1] = '\0';
                });
                pushLog("[ERR] Subscribe CCCD failed");
                pClient_->disconnect();
                releaseDial();
                return false;
            }
        }

        // GAP connect + GATT discovery + CCCD subscribe complete: release shared dial lock before ELM327 AT init
        releaseDial();

        if (charMutex_ && xSemaphoreTake(charMutex_, pdMS_TO_TICKS(50)) == pdTRUE) {
            pNotifyChar_ = nc;
            pWriteChar_ = wc;
            xSemaphoreGive(charMutex_);
        } else {
            pNotifyChar_ = nc;
            pWriteChar_ = wc;
        }

        withDataLock([&]() { S.bleState = BLE_AT_INIT; });
        char rsp[512] = "";

        pushLog("[AT] TX > ATZ");
        if (!sendAtWait("ATZ", 1800, rsp, sizeof(rsp))) {
            clearChars();
            withDataLock([&]() {
                strncpy(S.bleFailMsg, "ATZ RESET TIMEOUT", sizeof(S.bleFailMsg) - 1);
                S.bleFailMsg[sizeof(S.bleFailMsg) - 1] = '\0';
            });
            pClient_->disconnect();
            return false;
        }
        pushLog("[AT] RX < ELM327 READY");

        const char* setupCmds[] = {"ATE0", "ATL0", "ATS0", "ATSP0"};
        for (int i = 0; i < 4; i++) {
            sendAtWait(setupCmds[i], 900, rsp, sizeof(rsp));
        }
        pushLog("[AT] ATE0 ATL0 ATS0 ATSP0 OK");

        pushLog("[ECU] TX > 0100 (Supported PIDs)");
        bool stdObdOk = false;
        if (sendAtWait("0100", 3000, rsp, sizeof(rsp)) &&
            !strstr(rsp, "NO DATA") && !strstr(rsp, "UNABLE") && !strstr(rsp, "ERROR")) {
            parseObdReply(rsp, 0x00);
            uint32_t m01 = 0;
            withDataLock([&]() {
                stdObdOk = S.obdPidMapLoaded;
                m01 = S.obdSupported01_20;
            });
            if (stdObdOk && (m01 & 0x00000001UL)) {
                if (sendAtWait("0120", 1200, rsp, sizeof(rsp))) parseObdReply(rsp, 0x20);
                uint32_t m21 = 0;
                withDataLock([&]() { m21 = S.obdSupported21_40; });
                if (m21 & 0x00000001UL) {
                    if (sendAtWait("0140", 1200, rsp, sizeof(rsp))) parseObdReply(rsp, 0x40);
                }
            }
        }
        if (!stdObdOk) {
            // Pure BEVs may reject Mode 01 on 7DF while responding to UDS BMS (7E4/7E5)
            ObdEvProfileId prof = EV_PROF_AUTO_UDS;
            bool evUdsTry = false;
            withDataLock([&]() { evUdsTry = S.evMode; prof = S.obdEvProfile; });
            if (evUdsTry) {
                pollEvUdsBmsProfile(prof);
                bool gotEv = false;
                withDataLock([&]() { gotEv = (S.sensorValidMask & (VALID_EV_BMS | VALID_EV_SOC)) != 0; });
                stdObdOk = gotEv;
            }
        }

        if (!stdObdOk) {
            clearChars();
            withDataLock([&]() {
                strncpy(S.bleFailMsg, "0100 NO ECU DATA (CHECK IGN)", sizeof(S.bleFailMsg) - 1);
                S.bleFailMsg[sizeof(S.bleFailMsg) - 1] = '\0';
            });
            pushLog("[ERR] ECU not responding (Ign OFF?)");
            pClient_->disconnect();
            return false;
        }

        // Initial DTC scan on link-up (Mode 03 Confirmed)
        if (sendAtWait("03", 1200, rsp, sizeof(rsp))) {
            decodeMultiEcuObdDtcs(rsp, 0x43);
        }

        // Persist bonded adapter in NVS
        Preferences p;
        if (p.begin("ble_obd", false)) {
            p.putString("mac", dialMac);
            p.putString("name", dialName);
            p.putUChar("atype", dialAddrType);
            p.end();
        }
        withDataLock([&]() {
            strncpy(S.bleBondedMac, dialMac, sizeof(S.bleBondedMac) - 1);
            S.bleBondedMac[sizeof(S.bleBondedMac) - 1] = '\0';
            strncpy(S.bleBondedName, dialName, sizeof(S.bleBondedName) - 1);
            S.bleBondedName[sizeof(S.bleBondedName) - 1] = '\0';
            bondedAddrType_ = dialAddrType;
            hasBonded_ = true;

            S.bleFailMsg[0] = '\0';
            S.bleState = BLE_LINKED;
            S.obdOk = true;
            S.obdLastRxMs = millis();
        });
        reconnectFails_ = 0;
        pushLog("[NVS] OBD LINKED · FAST PID STREAM");
        showHudToast("BLE OBD-II LINKED", COLOR_EMERALD, 1400);
        return true;
    }

    static void taskEntry(void* arg) {
        static_cast<BleObdEngine*>(arg)->taskLoop();
    }

    void taskLoop() {
        for (;;) {
            PowerPhase pPhase = PHASE_RUN;
            DataSource dataSrc = SRC_OBD_GPS;
            bool demoOn = false;
            BleObdState bst = BLE_UNPAIRED;
            uint32_t lastRxMs = 0;
            withDataLock([&]() {
                pPhase = S.powerPhase;
                dataSrc = S.dataSource;
                demoOn = S.demoSimOn;
                bst = S.bleState;
                lastRxMs = S.obdLastRxMs;
            });

            if (pPhase == PHASE_SLEEP) {
                vTaskDelay(pdMS_TO_TICKS(100));
                continue;
            }

            if (dropPending_) {
                dropPending_ = false;
                handleDisconnect();
            }

            auto& coord = BleRadioCoordinator::instance();

            // 1. Handle explicit connect request (manual dial has top priority; boot auto-connect defers to manual dial)
            bool startDial = false;
            bool isManual = false;
            if (!coord.isScanning() && (!cmdMutex_ || xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(15)) == pdTRUE)) {
                if (connectReq_ && (manualDial_ || !coord.isManualDialPending())) {
                    startDial = true;
                    isManual = manualDial_;
                    connectReq_ = false;
                    manualDial_ = false;
                }
                if (cmdMutex_) xSemaphoreGive(cmdMutex_);
            }
            if (startDial) {
                dropPending_ = false;
                if (!isManual) coord.setObdAutoDialPending(true);
                bool radioBusy = false;
                bool ok = performConnectAndHandshake(isManual, radioBusy);
                if (!isManual) coord.setObdAutoDialPending(false);
                if (!ok) {
                    if (radioBusy && !isManual) {
                        withDataLock([&]() {
                            S.obdOk = false;
                            if (hasBonded_) S.bleState = BLE_LOST;
                        });
                        nextReconnectMs_ = millis() + 1000UL;
                    } else {
                        if (reconnectFails_ < 4U) reconnectFails_++;
                        withDataLock([&]() {
                            S.obdOk = false;
                            S.bleState = hasBonded_ ? BLE_LOST : BLE_FAILED;
                        });
                        nextReconnectMs_ = millis() + BleRadioCoordinator::backoffMsForAttempt(reconnectFails_);
                    }
                }
            }

            withDataLock([&]() {
                dataSrc = S.dataSource;
                demoOn = S.demoSimOn;
                bst = S.bleState;
                lastRxMs = S.obdLastRxMs;
            });

            if ((bst == BLE_LOST) && hasBonded_ && dataSrc == SRC_OBD_GPS &&
                !demoOn && !coord.isScanning() && !coord.isManualDialPending() &&
                (int32_t)(millis() - nextReconnectMs_) >= 0) {
                dropPending_ = false;
                char bMac[20] = "";
                char bName[36] = "";
                withDataLock([&]() {
                    strncpy(bMac, S.bleBondedMac, sizeof(bMac) - 1);
                    bMac[sizeof(bMac) - 1] = '\0';
                    strncpy(bName, S.bleBondedName, sizeof(bName) - 1);
                    bName[sizeof(bName) - 1] = '\0';
                });
                if (bMac[0]) {
                    bool restored = false;
                    if (!cmdMutex_ || xSemaphoreTake(cmdMutex_, pdMS_TO_TICKS(30)) == pdTRUE) {
                        if (!connectReq_) {
                            strncpy(targetMac_, bMac, sizeof(targetMac_) - 1);
                            targetMac_[sizeof(targetMac_) - 1] = '\0';
                            strncpy(targetName_, bName[0] ? bName : bMac, sizeof(targetName_) - 1);
                            targetName_[sizeof(targetName_) - 1] = '\0';
                            targetAddrType_ = bondedAddrType_;
                            restored = true;
                        }
                        if (cmdMutex_) xSemaphoreGive(cmdMutex_);
                    }
                    if (restored) {
                        coord.setObdAutoDialPending(true);
                        pushLog("[GAP] Auto-reconnect OBD watchdog...");
                        bool radioBusy = false;
                        bool ok = performConnectAndHandshake(false, radioBusy);
                        coord.setObdAutoDialPending(false);
                        if (!ok) {
                            withDataLock([&]() { S.bleState = BLE_LOST; });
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

            withDataLock([&]() {
                dataSrc = S.dataSource;
                demoOn = S.demoSimOn;
                bst = S.bleState;
                lastRxMs = S.obdLastRxMs;
            });

            // 3. Fast PID Polling Loop (010C RPM, 010D Speed, 010B MAP Boost, 0105 ECT)
            if (bst == BLE_LINKED) {
                if (!pClient_ || !pClient_->isConnected() || (millis() - lastRxMs > 3500)) {
                    if (pClient_ && pClient_->isConnected()) {
                        pClient_->disconnect();
                    }
                    dropPending_ = false;
                    handleDisconnect();
                    continue;
                }

                if (dataSrc == SRC_OBD_GPS && !demoOn) {
                    bool clearDtcReq = false, evOn = false;
                    EvTelemetrySource evSrc = EV_SRC_IMU_FUSION;
                    ObdEvProfileId evProf = EV_PROF_AUTO_UDS;
                    uint32_t m01 = 0, m21 = 0, m41 = 0;
                    bool pidMap = false;
                    withDataLock([&]() {
                        clearDtcReq = S.dtcClearRequested;
                        if (clearDtcReq) S.dtcClearRequested = false;
                        evOn = S.evMode;
                        evSrc = S.evTelemetrySource;
                        evProf = S.obdEvProfile;
                        pidMap = S.obdPidMapLoaded;
                        m01 = S.obdSupported01_20;
                        m21 = S.obdSupported21_40;
                        m41 = S.obdSupported41_60;
                    });

                    char rsp[512] = "";
                    if (clearDtcReq) {
                        if (sendAtWait("04", 1200, rsp, sizeof(rsp))) {
                            confirmedDtcCount_ = 0;
                            pendingDtcCount_ = 0;
                            withDataLock([&]() {
                                S.dtcCount = 0;
                                S.obdLastRxMs = millis();
                            });
                            pushLog("[ECU] TX > 04 (DTCs Cleared)");
                            showHudToast("ECU DTCs CLEARED", COLOR_EMERALD, 1100);
                        }
                    }

                    if (!evOn || pidMap) {
                        // Fast PID cycle: Speed (always), RPM + MAP in ICE (or Speed + Vitals in EV)
                        const char* pidCmd = nullptr;
                        int expectedPid = -1;
                        if (pidCycle_ == 0) {
                            if (!evOn && (!pidMap || isPidSupportedInMap(0x0C, m01, m21, m41))) { pidCmd = "010C"; expectedPid = 0x0C; }
                            else { pidCmd = "010D"; expectedPid = 0x0D; }
                        } else if (pidCycle_ == 1) {
                            pidCmd = "010D"; expectedPid = 0x0D;
                        } else if (pidCycle_ == 2) {
                            if (!evOn && (!pidMap || isPidSupportedInMap(0x0B, m01, m21, m41))) { pidCmd = "010B"; expectedPid = 0x0B; }
                            else { pidCmd = "010D"; expectedPid = 0x0D; }
                        } else {
                            slowDivider_++;
                            uint8_t slot = slowDivider_ % 6;
                            if (slot == 0 && (!pidMap || isPidSupportedInMap(0x05, m01, m21, m41)))      { pidCmd = "0105"; expectedPid = 0x05; } // ECT
                            else if (slot == 2 && (!pidMap || isPidSupportedInMap(0x5C, m01, m21, m41))) { pidCmd = "015C"; expectedPid = 0x5C; } // Oil Temp
                            else if (slot == 4 && (!pidMap || isPidSupportedInMap(0x0F, m01, m21, m41))) { pidCmd = "010F"; expectedPid = 0x0F; } // IAT
                            else if (slot == 5 && (!pidMap || isPidSupportedInMap(0x42, m01, m21, m41))) { pidCmd = "0142"; expectedPid = 0x42; } // 12V ECU Volt
                            else if (!evOn && (!pidMap || isPidSupportedInMap(0x0C, m01, m21, m41)))     { pidCmd = "010C"; expectedPid = 0x0C; }
                            else { pidCmd = "010D"; expectedPid = 0x0D; }
                        }
                        pidCycle_ = (pidCycle_ + 1) & 0x03;

                        if (pidCmd && sendAtWait(pidCmd, 280, rsp, sizeof(rsp))) {
                            parseObdReply(rsp, expectedPid);
                        }
                    }

                    uint32_t now = millis();
                    if (evProf != lastUdsReqProfile_) {
                        lastUdsReqProfile_ = evProf;
                        udsMissCount_ = 0;
                    }
                    uint32_t udsPeriodMs = !pidMap ? 750UL : 900UL;
                    if (pidMap) {
                        if (udsMissCount_ == 1) udsPeriodMs = 10000UL;
                        else if (udsMissCount_ == 2) udsPeriodMs = 20000UL;
                        else if (udsMissCount_ >= 3) udsPeriodMs = 30000UL;
                    } else {
                        // Pure BEV without Mode 01: allow one retry inside the 3.5s link watchdog
                        if (udsMissCount_ == 1) udsPeriodMs = 1500UL;
                        else if (udsMissCount_ == 2) udsPeriodMs = 10000UL;
                        else if (udsMissCount_ >= 3) udsPeriodMs = 30000UL;
                    }
                    if (evOn && (evSrc == EV_SRC_OBD_HV_CAN || !pidMap) && (now - lastUdsPollMs_) >= udsPeriodMs) {
                        lastUdsPollMs_ = now;
                        if (pollEvUdsBmsProfile(evProf)) {
                            udsMissCount_ = 0;
                        } else if (udsMissCount_ < 3) {
                            udsMissCount_++;
                        }
                    }
                    if ((now - lastDtcPollMs_) >= 8000UL && (!evOn || pidMap)) {
                        lastDtcPollMs_ = now;
                        bool pollPending = (dtcModeToggle_++ & 1) != 0;
                        const char* dtcCmd = pollPending ? "07" : "03";
                        if (sendAtWait(dtcCmd, 500, rsp, sizeof(rsp))) {
                            decodeMultiEcuObdDtcs(rsp, pollPending ? 0x47 : 0x43);
                        }
                    }
                    vTaskDelay(pdMS_TO_TICKS(8));
                } else {
                    // Demo mode or GPS-only selected: keep connection alive without polluting simulated RPM
                    withDataLock([&]() { S.obdLastRxMs = millis(); });
                    vTaskDelay(pdMS_TO_TICKS(80));
                }
            } else {
                vTaskDelay(pdMS_TO_TICKS(30));
            }
        }
    }
};

