#pragma once

#include "hud_logic_pure.h"
#include "hud_types.h"
#include <Arduino.h>
#include <NimBLEDevice.h>
#if !defined(CONFIG_NIMBLE_CPP_IDF)
#include "nimble/nimble/host/include/host/ble_gap.h"
#include "nimble/nimble/host/include/host/ble_hs.h"
#else
#include "host/ble_gap.h"
#include "host/ble_hs.h"
#endif
#include <vector>

// ============================================================================
// SHARED NIMBLE HOST, GATT SERVER (0xFF10 PHONE + 0xCE80 INSTA360) & SCANNER
// ============================================================================

enum BleScanOwner : uint8_t { SCAN_NONE = 0, SCAN_OBD, SCAN_PHONE, SCAN_CAM };

enum BleDialOwner : uint8_t {
  DIAL_OWNER_NONE = 0,
  DIAL_OWNER_OBD = 1U << 0,
  DIAL_OWNER_PHONE = 1U << 1,
  DIAL_OWNER_CAM = 1U << 2
};

struct PhoneCmdMsg {
  uint8_t opcode;
  uint8_t arg;
};

class BleRadioCoordinator {
public:
  static BleRadioCoordinator &instance() {
    static BleRadioCoordinator inst;
    return inst;
  }

  using ScanDevCallback = void (*)(NimBLEAdvertisedDevice *dev);
  using ScanDoneCallback = void (*)(BleScanOwner owner);
  using ServerConnCallback = void (*)(uint16_t connHandle, const char *mac,
                                      bool connected);
  using ServerSubCallback = void (*)(uint16_t uuid16, uint16_t connHandle,
                                     const char *mac, uint16_t subVal);
  using ServerWriteCallback = void (*)(uint16_t uuid16, uint16_t connHandle,
                                       const char *mac, const uint8_t *data,
                                       size_t len);

  void registerCallbacks(ScanDevCallback onObdScan, ScanDevCallback onPhoneScan,
                         ScanDevCallback onCamScan, ScanDoneCallback onScanDone,
                         ServerConnCallback onSrvConn,
                         ServerSubCallback onSrvSub,
                         ServerWriteCallback onSrvWrite) {
    onObdScan_ = onObdScan;
    onPhoneScan_ = onPhoneScan;
    onCamScan_ = onCamScan;
    onScanDone_ = onScanDone;
    onSrvConn_ = onSrvConn;
    onSrvSub_ = onSrvSub;
    onSrvWrite_ = onSrvWrite;
  }

  void begin() {
    if (initialized_)
      return;
    notifyMutex_ = xSemaphoreCreateMutex();
    advMutex_ = xSemaphoreCreateMutex();
    dialMutex_ = xSemaphoreCreateMutex();

    NimBLEDevice::init("T4S3_HUD");
    NimBLEDevice::setMTU(247);
    // 0 dBm BLE TX power (-9 dB vs P9) to minimize 2.4 GHz coupling into the
    // adjacent MAX-M10S GNSS patch while keeping 3-8 m cockpit range.
    NimBLEDevice::setPower(ESP_PWR_LVL_N0);
    NimBLEDevice::setSecurityAuth(true, false, true);
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);

    pServer_ = NimBLEDevice::createServer();
    pServer_->setCallbacks(&serverCb_, false);
    pServer_->advertiseOnDisconnect(false);

    // 1. Service 0xFF10: Pixel / Phone BLE Bridge (Android Auto & Car BT
    // Passthrough)
    NimBLEService *phoneSvc =
        pServer_->createService(NimBLEUUID((uint16_t)0xFF10));
    pPhoneCueChar_ = phoneSvc->createCharacteristic(
        NimBLEUUID((uint16_t)0xFF11),
        NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
    pPhoneCueChar_->setCallbacks(&charCb_);
    uint8_t initCue[4] = {0, 0, 0, 0};
    pPhoneCueChar_->setValue(initCue, sizeof(initCue));

    pPhoneTelemChar_ = phoneSvc->createCharacteristic(
        NimBLEUUID((uint16_t)0xFF12),
        NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
    pPhoneTelemChar_->setCallbacks(&charCb_);
    uint8_t initTelem[20] = {'T', '5', 0};
    pPhoneTelemChar_->setValue(initTelem, sizeof(initTelem));

    pPhoneCmdChar_ = phoneSvc->createCharacteristic(
        NimBLEUUID((uint16_t)0xFF13),
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
    pPhoneCmdChar_->setCallbacks(&charCb_);

    pPhoneDataCtrlChar_ = phoneSvc->createCharacteristic(
        NimBLEUUID((uint16_t)0xFF14),
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
    pPhoneDataCtrlChar_->setCallbacks(&charCb_);

    pPhoneDataStreamChar_ = phoneSvc->createCharacteristic(
        NimBLEUUID((uint16_t)0xFF15),
        NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
    pPhoneDataStreamChar_->setCallbacks(&charCb_);
    uint8_t initData[4] = {0x02, 0, 0, 0};
    pPhoneDataStreamChar_->setValue(initData, sizeof(initData));
    phoneSvc->start();

    // 2. Service 0xCE80 + 0xD0FF: Insta360 GPS Remote Peripheral Emulation
    NimBLEService *instaSvc =
        pServer_->createService(NimBLEUUID((uint16_t)0xCE80));
    pInstaWriteChar_ = instaSvc->createCharacteristic(
        NimBLEUUID((uint16_t)0xCE81), NIMBLE_PROPERTY::READ |
                                          NIMBLE_PROPERTY::WRITE |
                                          NIMBLE_PROPERTY::WRITE_NR);
    pInstaWriteChar_->setCallbacks(&charCb_);

    pInstaNotifyChar_ = instaSvc->createCharacteristic(
        NimBLEUUID((uint16_t)0xCE82), NIMBLE_PROPERTY::READ |
                                          NIMBLE_PROPERTY::NOTIFY |
                                          NIMBLE_PROPERTY::INDICATE);
    pInstaNotifyChar_->setCallbacks(&charCb_);
    uint8_t initZero = 0;
    pInstaNotifyChar_->setValue(&initZero, 1);

    NimBLECharacteristic *pInstaInfoChar = instaSvc->createCharacteristic(
        NimBLEUUID((uint16_t)0xCE83),
        NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
    pInstaInfoChar->setCallbacks(&charCb_);
    pInstaInfoChar->setValue(&initZero, 1);
    instaSvc->start();

    NimBLEService *instaD0Svc =
        pServer_->createService(NimBLEUUID((uint16_t)0xD0FF));
    pInstaMarkerChar_ = instaD0Svc->createCharacteristic(
        NimBLEUUID((uint16_t)0xD001),
        NIMBLE_PROPERTY::READ | NIMBLE_PROPERTY::NOTIFY);
    pInstaMarkerChar_->setCallbacks(&charCb_);
    pInstaMarkerChar_->setValue(&initZero, 1);
    instaD0Svc->start();

    pServer_->start();

    NimBLEScan *pScan = NimBLEDevice::getScan();
    pScan->setAdvertisedDeviceCallbacks(&scanCb_, false);
    pScan->setActiveScan(true);
    pScan->setInterval(45);
    pScan->setWindow(30);

    initialized_ = true;
    refreshAdvertising();
    xTaskCreatePinnedToCore(scanTaskEntry, "BleScanTask", 5120, this, 1,
                            &scanTaskHandle_, 0);
  }

  void requestScan(BleScanOwner owner, uint32_t durationSec = 4) {
    if (!initialized_)
      return;
    if (S.powerPhase == PHASE_SLEEP) {
      return;
    }
    bool needStop = false;
    BleScanOwner droppedOwner = SCAN_NONE;
    portENTER_CRITICAL(&scanStateMux_);
    if (scanStartReq_ && pendingScanOwner_ != SCAN_NONE) {
      droppedOwner = pendingScanOwner_;
    }
    if (activeScanOwner_ != SCAN_NONE) {
      needStop = true;
    }
    scanCancelGen_ = scanGen_;
    scanGen_++;
    pendingScanOwner_ = owner;
    pendingScanSec_ = durationSec;
    scanStartReq_ = true;
    portEXIT_CRITICAL(&scanStateMux_);
    if (droppedOwner != SCAN_NONE && droppedOwner != owner && onScanDone_) {
      onScanDone_(droppedOwner);
    }
    if (needStop) {
      NimBLEDevice::getScan()->stop();
    }
  }

  void cancelScan() {
    if (!initialized_)
      return;
    bool needStop = false;
    BleScanOwner droppedOwner = SCAN_NONE;
    portENTER_CRITICAL(&scanStateMux_);
    scanCancelGen_ = scanGen_;
    if (scanStartReq_) {
      scanStartReq_ = false;
      droppedOwner = pendingScanOwner_;
      pendingScanOwner_ = SCAN_NONE;
    }
    needStop = (activeScanOwner_ != SCAN_NONE);
    portEXIT_CRITICAL(&scanStateMux_);
    if (needStop) {
      NimBLEDevice::getScan()->stop();
    }
    if (droppedOwner != SCAN_NONE && onScanDone_) {
      onScanDone_(droppedOwner);
    }
  }

  bool isScanning() const {
    portENTER_CRITICAL(&scanStateMux_);
    bool busy = (activeScanOwner_ != SCAN_NONE) || scanStartReq_;
    portEXIT_CRITICAL(&scanStateMux_);
    return busy;
  }

  bool isScanningOwner(BleScanOwner owner) const {
    portENTER_CRITICAL(&scanStateMux_);
    bool busy = (activeScanOwner_ == owner) ||
                (scanStartReq_ && pendingScanOwner_ == owner);
    portEXIT_CRITICAL(&scanStateMux_);
    return busy;
  }

  bool takeDialLock(uint32_t timeoutMs = 7000) {
    if (!dialMutex_)
      return true;
    return xSemaphoreTake(dialMutex_, pdMS_TO_TICKS(timeoutMs)) == pdTRUE;
  }

  void giveDialLock() {
    if (dialMutex_)
      xSemaphoreGive(dialMutex_);
  }

  bool isDialBusy() const {
    if (ble_gap_conn_active())
      return true;
    if (dialMutex_ && xSemaphoreGetMutexHolder(dialMutex_) != nullptr)
      return true;
    return false;
  }

  void setManualDialPending(BleDialOwner owner, bool pending) {
    portENTER_CRITICAL(&scanStateMux_);
    if (pending)
      manualDialMask_ |= (uint8_t)owner;
    else
      manualDialMask_ &= (uint8_t)(~(uint8_t)owner);
    portEXIT_CRITICAL(&scanStateMux_);
  }

  bool isManualDialPending() const {
    portENTER_CRITICAL(&scanStateMux_);
    bool v = (manualDialMask_ != 0);
    portEXIT_CRITICAL(&scanStateMux_);
    return v;
  }

  bool isOtherManualDialPending(BleDialOwner self) const {
    portENTER_CRITICAL(&scanStateMux_);
    bool v = (manualDialMask_ & (uint8_t)(~(uint8_t)self)) != 0;
    portEXIT_CRITICAL(&scanStateMux_);
    return v;
  }

  void setObdAutoDialPending(bool v) {
    portENTER_CRITICAL(&scanStateMux_);
    obdAutoDialPending_ = v;
    portEXIT_CRITICAL(&scanStateMux_);
  }

  bool isObdAutoDialPending() const {
    portENTER_CRITICAL(&scanStateMux_);
    bool v = obdAutoDialPending_;
    portEXIT_CRITICAL(&scanStateMux_);
    return v;
  }

  static uint32_t backoffMsForAttempt(uint8_t failCount) {
    return hud_pure::bleBackoffMs(failCount);
  }

  static void waitGapConnIdle(uint32_t maxWaitMs = 600) {
    const uint32_t t0 = millis();
    while (ble_gap_conn_active() && (millis() - t0) < maxWaitMs) {
      vTaskDelay(pdMS_TO_TICKS(15));
    }
  }

  void refreshAdvertising() {
    if (!initialized_ || !pServer_)
      return;
    if (advMutex_ && xSemaphoreTake(advMutex_, pdMS_TO_TICKS(200)) != pdTRUE)
      return;
    NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
    if (S.powerPhase == PHASE_SLEEP) {
      adv->stop();
      if (advMutex_)
        xSemaphoreGive(advMutex_);
      return;
    }

    // Prioritize "Insta360 GPS Remote" primary payload ONLY when explicitly in
    // CAM_ADV_INSTA mode; Phone 0xFF10 service UUID remains advertised in Scan
    // Response concurrently!
    bool instaAdvMode = (S.cam.state == CAM_ADV_INSTA);

    adv->stop();
    NimBLEDevice::setDeviceName(instaAdvMode ? "Insta360 GPS Remote"
                                             : "T4S3_HUD");
    NimBLEAdvertisementData advData;
    NimBLEAdvertisementData scanRsp;
    advData.setFlags(BLE_HS_ADV_F_DISC_GEN | BLE_HS_ADV_F_BREDR_UNSUP);

    if (instaAdvMode) {
      advData.setCompleteServices16({NimBLEUUID((uint16_t)0xCE80)});
      advData.setName("Insta360 GPS Remote");

      std::vector<NimBLEUUID> rspSvcs = {NimBLEUUID((uint16_t)0xD0FF),
                                         NimBLEUUID((uint16_t)0xFF10)};
      scanRsp.setPartialServices16(rspSvcs);
      scanRsp.addTxPower();
    } else {
      advData.setCompleteServices16({NimBLEUUID((uint16_t)0xFF10)});
      advData.setName("T4S3_HUD");

      std::vector<NimBLEUUID> secSvcs = {NimBLEUUID((uint16_t)0xCE80),
                                         NimBLEUUID((uint16_t)0xD0FF)};
      scanRsp.setPartialServices16(secSvcs);
      scanRsp.addTxPower();
    }

    adv->setAdvertisementData(advData);
    adv->setScanResponseData(scanRsp);
    adv->setMinInterval(instaAdvMode ? 48 : 80); // 30ms..50ms
    adv->setMaxInterval(instaAdvMode ? 96 : 160);
    adv->setScanResponse(true);
    adv->start();
    if (advMutex_)
      xSemaphoreGive(advMutex_);
  }

  void requestFastConnParams(uint16_t connHandle) {
  if (!initialized_ || !pServer_ || connHandle == 0xFFFF)
    return;
  // 15..30ms interval, latency 0, 2.5s supervision timeout (250 * 10ms)
  pServer_->updateConnParams(connHandle, 12, 24, 0, 250);
}

void ensureAdvertisingAlive() {
  if (!initialized_ || !pServer_ || S.powerPhase == PHASE_SLEEP ||
      isScanning()) {
    return;
  }
  NimBLEAdvertising *adv = NimBLEDevice::getAdvertising();
  if (adv && !adv->isAdvertising()) {
    refreshAdvertising();
  }
}

bool isSleepParked() const {
  return !initialized_ || sleepParked_.load(std::memory_order_acquire);
}

void stopAllForSleep() {
  if (!initialized_)
    return;
  cancelScan();
  if (!advMutex_ || xSemaphoreTake(advMutex_, pdMS_TO_TICKS(250)) == pdTRUE) {
    NimBLEDevice::getAdvertising()->stop();
    if (advMutex_)
      xSemaphoreGive(advMutex_);
  }
  if (pServer_) {
    std::vector<uint16_t> peers = pServer_->getPeerDevices();
    for (uint16_t h : peers) {
      pServer_->disconnect(h);
    }
  }
}

bool notifyPhoneCue(const uint8_t *data, size_t len) {
  return notifyCharChecked(pPhoneCueChar_, data, len);
}

bool notifyPhoneTelem(const uint8_t *data, size_t len) {
  return notifyCharChecked(pPhoneTelemChar_, data, len);
}

bool notifyPhoneData(const uint8_t *data, size_t len) {
  return notifyCharChecked(pPhoneDataStreamChar_, data, len);
}

bool notifyInsta(const uint8_t *data, size_t len,
                 bool allowDuringSleep = false) {
  return notifyCharChecked(pInstaNotifyChar_, data, len, allowDuringSleep);
}

bool notifyInstaMarker(const uint8_t *data, size_t len) {
  return notifyCharChecked(pInstaMarkerChar_, data, len);
}

size_t getPhoneSubCount() const {
  size_t c1 = pPhoneCueChar_ ? pPhoneCueChar_->getSubscribedCount() : 0;
  size_t c2 = pPhoneTelemChar_ ? pPhoneTelemChar_->getSubscribedCount() : 0;
  size_t c3 =
      pPhoneDataStreamChar_ ? pPhoneDataStreamChar_->getSubscribedCount() : 0;
  return c1 + c2 + c3;
}
bool hasPhoneCueSub() const {
  return pServer_ && pServer_->getConnectedCount() > 0 && pPhoneCueChar_ &&
         pPhoneCueChar_->getSubscribedCount() > 0;
}
bool hasPhoneDataSub() const {
  return pServer_ && pServer_->getConnectedCount() > 0 &&
         pPhoneDataStreamChar_ &&
         pPhoneDataStreamChar_->getSubscribedCount() > 0;
}
uint16_t getPhonePeerMtu(uint16_t connHandle) const {
  if (!pServer_ || connHandle == 0xFFFF)
    return 23;
  uint16_t m = pServer_->getPeerMTU(connHandle);
  return (m >= 23) ? m : 23;
}
size_t getInstaSubCount() const {
  size_t c1 = pInstaNotifyChar_ ? pInstaNotifyChar_->getSubscribedCount() : 0;
  size_t c2 = pInstaMarkerChar_ ? pInstaMarkerChar_->getSubscribedCount() : 0;
  return c1 + c2;
}

void pushPhoneRemoteCmd(uint8_t opcode, uint8_t arg) {
  portENTER_CRITICAL(&cmdQueueMux_);
  if (cmdCount_ < 8) {
    cmdQueue_[cmdTail_] = {opcode, arg};
    cmdTail_ = (cmdTail_ + 1) % 8;
    cmdCount_++;
  }
  portEXIT_CRITICAL(&cmdQueueMux_);
}

bool popPhoneRemoteCmd(PhoneCmdMsg &out) {
  bool ok = false;
  portENTER_CRITICAL(&cmdQueueMux_);
  if (cmdCount_ > 0) {
    out = cmdQueue_[cmdHead_];
    cmdHead_ = (cmdHead_ + 1) % 8;
    cmdCount_--;
    ok = true;
  }
  portEXIT_CRITICAL(&cmdQueueMux_);
  return ok;
}

NimBLEServer *getServer() { return pServer_; }

static void deleteBondForMac(const char *mac, uint8_t addrType) {
  if (!mac || strlen(mac) != 17)
    return;
  std::string s(mac);
  if (!NimBLEDevice::deleteBond(NimBLEAddress(s, addrType))) {
    uint8_t altType =
        (addrType == BLE_ADDR_PUBLIC) ? BLE_ADDR_RANDOM : BLE_ADDR_PUBLIC;
    NimBLEDevice::deleteBond(NimBLEAddress(s, altType));
  }
}

private:
BleRadioCoordinator() = default;

bool initialized_ = false;
std::atomic<bool> sleepParked_{false};
SemaphoreHandle_t notifyMutex_ = nullptr;
SemaphoreHandle_t advMutex_ = nullptr;
SemaphoreHandle_t dialMutex_ = nullptr;
mutable portMUX_TYPE scanStateMux_ = portMUX_INITIALIZER_UNLOCKED;
mutable portMUX_TYPE cmdQueueMux_ = portMUX_INITIALIZER_UNLOCKED;
mutable portMUX_TYPE subMux_ = portMUX_INITIALIZER_UNLOCKED;
TaskHandle_t scanTaskHandle_ = nullptr;

static constexpr size_t MAX_CHAR_SUBS = 16;
struct CharSubEntry {
  NimBLECharacteristic *chr;
  uint16_t connHandle;
  uint16_t subVal;
};
CharSubEntry charSubs_[MAX_CHAR_SUBS] = {};

void updateCharSub(NimBLECharacteristic *c, uint16_t connHandle,
                   uint16_t subVal) {
  if (!c || connHandle == 0xFFFF)
    return;
  portENTER_CRITICAL(&subMux_);
  int matchIdx = -1;
  int freeIdx = -1;
  for (size_t i = 0; i < MAX_CHAR_SUBS; i++) {
    if (charSubs_[i].chr == c && charSubs_[i].connHandle == connHandle) {
      matchIdx = (int)i;
      break;
    }
    if (freeIdx < 0 && charSubs_[i].chr == nullptr) {
      freeIdx = (int)i;
    }
  }
  if (subVal > 0) {
    int slot = (matchIdx >= 0) ? matchIdx : freeIdx;
    if (slot >= 0) {
      charSubs_[slot].chr = c;
      charSubs_[slot].connHandle = connHandle;
      charSubs_[slot].subVal = subVal;
    }
  } else if (matchIdx >= 0) {
    charSubs_[matchIdx].chr = nullptr;
    charSubs_[matchIdx].connHandle = 0xFFFF;
    charSubs_[matchIdx].subVal = 0;
  }
  portEXIT_CRITICAL(&subMux_);
}

void clearConnSubs(uint16_t connHandle) {
  portENTER_CRITICAL(&subMux_);
  for (size_t i = 0; i < MAX_CHAR_SUBS; i++) {
    if (charSubs_[i].chr != nullptr && charSubs_[i].connHandle == connHandle) {
      charSubs_[i].chr = nullptr;
      charSubs_[i].connHandle = 0xFFFF;
      charSubs_[i].subVal = 0;
    }
  }
  portEXIT_CRITICAL(&subMux_);
}

NimBLEServer *pServer_ = nullptr;
NimBLECharacteristic *pPhoneCueChar_ = nullptr;
NimBLECharacteristic *pPhoneTelemChar_ = nullptr;
NimBLECharacteristic *pPhoneCmdChar_ = nullptr;
NimBLECharacteristic *pPhoneDataCtrlChar_ = nullptr;
NimBLECharacteristic *pPhoneDataStreamChar_ = nullptr;
NimBLECharacteristic *pInstaWriteChar_ = nullptr;
NimBLECharacteristic *pInstaNotifyChar_ = nullptr;
NimBLECharacteristic *pInstaMarkerChar_ = nullptr;

volatile bool scanStartReq_ = false;
uint8_t manualDialMask_ = 0;
bool obdAutoDialPending_ = false;
volatile BleScanOwner pendingScanOwner_ = SCAN_NONE;
volatile BleScanOwner activeScanOwner_ = SCAN_NONE;
volatile uint32_t scanGen_ = 0;
volatile uint32_t scanCancelGen_ = 0;
uint32_t pendingScanSec_ = 4;

PhoneCmdMsg cmdQueue_[8] = {};
uint8_t cmdHead_ = 0;
uint8_t cmdTail_ = 0;
uint8_t cmdCount_ = 0;

ScanDevCallback onObdScan_ = nullptr;
ScanDevCallback onPhoneScan_ = nullptr;
ScanDevCallback onCamScan_ = nullptr;
ScanDoneCallback onScanDone_ = nullptr;
ServerConnCallback onSrvConn_ = nullptr;
ServerSubCallback onSrvSub_ = nullptr;
ServerWriteCallback onSrvWrite_ = nullptr;

static uint16_t uuid16Of(NimBLECharacteristic *c) {
  if (!c)
    return 0;
  const ble_uuid_any_t *u = c->getUUID().getNative();
  if (u && u->u.type == BLE_UUID_TYPE_16)
    return u->u16.value;
  return 0;
}

class SharedScanCb : public NimBLEAdvertisedDeviceCallbacks {
  void onResult(NimBLEAdvertisedDevice *dev) override {
    BleRadioCoordinator::instance().dispatchScanResult(dev);
  }
};

class SharedServerCb : public NimBLEServerCallbacks {
  void onConnect(NimBLEServer * /*srv*/, ble_gap_conn_desc *desc) override {
    if (!desc)
      return;
    std::string mac = NimBLEAddress(desc->peer_ota_addr).toString();
    auto &self = BleRadioCoordinator::instance();
    if (self.onSrvConn_)
      self.onSrvConn_(desc->conn_handle, mac.c_str(), true);
  }
  void onDisconnect(NimBLEServer * /*srv*/, ble_gap_conn_desc *desc) override {
    if (!desc)
      return;
    std::string mac = NimBLEAddress(desc->peer_ota_addr).toString();
    auto &self = BleRadioCoordinator::instance();
    self.clearConnSubs(desc->conn_handle);
    if (self.onSrvConn_)
      self.onSrvConn_(desc->conn_handle, mac.c_str(), false);
  }
};

class SharedCharCb : public NimBLECharacteristicCallbacks {
  void onWrite(NimBLECharacteristic *c, ble_gap_conn_desc *desc) override {
    std::string val = c->getValue();
    uint16_t ch = desc ? desc->conn_handle : 0xFFFF;
    std::string mac = desc ? NimBLEAddress(desc->peer_ota_addr).toString() : "";
    uint16_t u16 = uuid16Of(c);
    auto &self = BleRadioCoordinator::instance();
    if (self.onSrvWrite_)
      self.onSrvWrite_(u16, ch, mac.c_str(), (const uint8_t *)val.data(),
                       val.size());
  }
  void onSubscribe(NimBLECharacteristic *c, ble_gap_conn_desc *desc,
                   uint16_t subValue) override {
    uint16_t ch = desc ? desc->conn_handle : 0xFFFF;
    std::string mac = desc ? NimBLEAddress(desc->peer_ota_addr).toString() : "";
    uint16_t u16 = uuid16Of(c);
    auto &self = BleRadioCoordinator::instance();
    if (desc)
      self.updateCharSub(c, ch, subValue);
    if (self.onSrvSub_)
      self.onSrvSub_(u16, ch, mac.c_str(), subValue);
  }
};

SharedScanCb scanCb_;
SharedServerCb serverCb_;
SharedCharCb charCb_;

bool notifyCharChecked(NimBLECharacteristic *c, const uint8_t *data, size_t len,
                       bool allowDuringSleep = false) {
  if (!c || !data || !len || !pServer_ || !notifyMutex_)
    return false;
  if (S.powerPhase == PHASE_SLEEP && !allowDuringSleep)
    return false;
  if (xSemaphoreTake(notifyMutex_, pdMS_TO_TICKS(15)) != pdTRUE)
    return false;
  bool anySent = false;
  bool allOk = true;
  if (pServer_->getConnectedCount() > 0 && c->getSubscribedCount() > 0) {
    CharSubEntry targets[MAX_CHAR_SUBS] = {};
    size_t targetCount = 0;
    portENTER_CRITICAL(&subMux_);
    for (size_t i = 0; i < MAX_CHAR_SUBS; i++) {
      if (charSubs_[i].chr == c && charSubs_[i].subVal > 0) {
        targets[targetCount++] = charSubs_[i];
      }
    }
    portEXIT_CRITICAL(&subMux_);

    const uint16_t valHandle = c->getHandle();
    if (valHandle == 0 || targetCount == 0) {
      allOk = false;
    } else {
      c->setValue(data, len);
      for (size_t i = 0; i < targetCount; i++) {
        const uint16_t connH = targets[i].connHandle;
        const uint16_t subV = targets[i].subVal;
        const uint16_t peerMtu = pServer_->getPeerMTU(connH);
        if (peerMtu <= 3U) {
          allOk = false;
          continue;
        }
        const size_t sendLen = min(len, (size_t)(peerMtu - 3U));
        // Standard GATT CCCD bits: 0x0001 = Notify, 0x0002 = Indicate.
        if ((subV & 0x0002U) && !(subV & 0x0001U) &&
            (c->getProperties() & NIMBLE_PROPERTY::INDICATE)) {
          c->indicate(data, sendLen);
          anySent = true;
        } else {
          struct os_mbuf *om = ble_hs_mbuf_att_pkt();
          if (!om) {
            allOk = false;
            continue;
          }
          if (os_mbuf_append(om, data, (uint16_t)sendLen) != 0) {
            os_mbuf_free_chain(om);
            allOk = false;
            continue;
          }
          // Verified in NimBLE ble_gatt.h:462, ble_gattc.c:4193,
          // ble_att_clt.c:887: ble_gatts_notify_custom() ALWAYS consumes/frees
          // `om` on both success and error.
          const int rc = ble_gatts_notify_custom(connH, valHandle, om);
          if (rc == 0) {
            anySent = true;
          } else {
            allOk = false;
          }
        }
      }
    }
  } else {
    allOk = false;
  }
  xSemaphoreGive(notifyMutex_);
  return anySent && allOk;
}

void dispatchScanResult(NimBLEAdvertisedDevice *dev) {
  if (!dev)
    return;
  portENTER_CRITICAL(&scanStateMux_);
  BleScanOwner owner = activeScanOwner_;
  portEXIT_CRITICAL(&scanStateMux_);
  if (owner == SCAN_OBD && onObdScan_)
    onObdScan_(dev);
  else if (owner == SCAN_PHONE && onPhoneScan_)
    onPhoneScan_(dev);
  else if (owner == SCAN_CAM && onCamScan_)
    onCamScan_(dev);
}

static void scanTaskEntry(void *arg) {
  static_cast<BleRadioCoordinator *>(arg)->scanLoop();
}

void scanLoop() {
  for (;;) {
    if (S.powerPhase == PHASE_SLEEP) {
      sleepParked_.store(true, std::memory_order_release);
      vTaskDelay(pdMS_TO_TICKS(100));
      continue;
    }
    bool doScan = false;
    BleScanOwner owner = SCAN_NONE;
    uint32_t dur = 4;
    uint32_t gen = 0;

    portENTER_CRITICAL(&scanStateMux_);
    if (scanStartReq_) {
      scanStartReq_ = false;
      owner = pendingScanOwner_;
      pendingScanOwner_ = SCAN_NONE;
      dur = pendingScanSec_ ? pendingScanSec_ : 4;
      gen = scanGen_;
      doScan = (owner != SCAN_NONE) && (scanCancelGen_ < gen);
    }
    portEXIT_CRITICAL(&scanStateMux_);

    if (doScan) {
      portENTER_CRITICAL(&scanStateMux_);
      bool cancelledBeforeStart =
          (scanCancelGen_ >= gen) || (S.powerPhase == PHASE_SLEEP);
      if (!cancelledBeforeStart) {
        activeScanOwner_ = owner;
      }
      portEXIT_CRITICAL(&scanStateMux_);

      if (!cancelledBeforeStart) {
        bool dialLocked = false;
        const uint32_t waitStartMs = millis();
        while ((millis() - waitStartMs) < 6000UL) {
          portENTER_CRITICAL(&scanStateMux_);
          cancelledBeforeStart =
              (scanCancelGen_ >= gen) || (S.powerPhase == PHASE_SLEEP);
          portEXIT_CRITICAL(&scanStateMux_);
          if (cancelledBeforeStart)
            break;
          if (takeDialLock(50)) {
            dialLocked = true;
            break;
          }
        }

        if (dialLocked) {
          waitGapConnIdle(600);
          portENTER_CRITICAL(&scanStateMux_);
          cancelledBeforeStart =
              (scanCancelGen_ >= gen) || (S.powerPhase == PHASE_SLEEP);
          portEXIT_CRITICAL(&scanStateMux_);

          if (!cancelledBeforeStart && !ble_gap_conn_active()) {
            NimBLEScan *pScan = NimBLEDevice::getScan();
            pScan->clearResults();
            pScan->start(dur, false);
            pScan->clearResults();
          }
          // Release dialMutex_ BEFORE clearing activeScanOwner_ or invoking
          // onScanDone_ so callbacks never execute under dialMutex_.
          giveDialLock();
        }

        portENTER_CRITICAL(&scanStateMux_);
        activeScanOwner_ = SCAN_NONE;
        portEXIT_CRITICAL(&scanStateMux_);
      }
      if (S.powerPhase != PHASE_SLEEP && onScanDone_)
        onScanDone_(owner);
    } else {
      vTaskDelay(pdMS_TO_TICKS(35));
    }
  }
}
}
;
