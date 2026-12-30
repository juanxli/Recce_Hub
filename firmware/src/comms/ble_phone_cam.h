#pragma once

#include "../audio_engine.h"
#include "../ble_obd.h"
#include "../ble_radio.h"
#include "../codriver_soundbank.h"
#include "../generated/recce_spec.h"
#include "../hud_logic_pure.h"
static_assert(CUE_COUNT == RecceSpec::PACENOTE_TOKEN_COUNT,
              "RallyCueId count must match shared/spec/protocol.json");
#include "../hud_types.h"
#include <Arduino.h>
#include <NimBLEDevice.h>
#include <Preferences.h>
#include <atomic>
#include <ctype.h>

// Forward hooks implemented after engines below
class PhoneBridgeEngine;
class CamBleEngine;
bool hudImportDriversJsonFromBle(const char *json, size_t len);
bool hudImportCustomTrackJsonFromBle(const char *fileName, const char *json,
                                     size_t len);
bool hudImportStartFinishGateFromBle(const char *json, size_t len);
void hudFlushTelemetryLogNow();

// ============================================================================
// DJI DUML CRC8 / CRC16 CHECKSUM TABLES (OFFICIAL DJI R SDK PROTOCOL)
// ============================================================================
static inline uint8_t djiCalcCrc8(const uint8_t *data, size_t len) {
  static const uint8_t tbl[256] = {
      0x00, 0x5E, 0xBC, 0xE2, 0x61, 0x3F, 0xDD, 0x83, 0xC2, 0x9C, 0x7E, 0x20,
      0xA3, 0xFD, 0x1F, 0x41, 0x9D, 0xC3, 0x21, 0x7F, 0xFC, 0xA2, 0x40, 0x1E,
      0x5F, 0x01, 0xE3, 0xBD, 0x3E, 0x60, 0x82, 0xDC, 0x23, 0x7D, 0x9F, 0xC1,
      0x42, 0x1C, 0xFE, 0xA0, 0xE1, 0xBF, 0x5D, 0x03, 0x80, 0xDE, 0x3C, 0x62,
      0xBE, 0xE0, 0x02, 0x5C, 0xDF, 0x81, 0x63, 0x3D, 0x7C, 0x22, 0xC0, 0x9E,
      0x1D, 0x43, 0xA1, 0xFF, 0x46, 0x18, 0xFA, 0xA4, 0x27, 0x79, 0x9B, 0xC5,
      0x84, 0xDA, 0x38, 0x66, 0xE5, 0xBB, 0x59, 0x07, 0xDB, 0x85, 0x67, 0x39,
      0xBA, 0xE4, 0x06, 0x58, 0x19, 0x47, 0xA5, 0xFB, 0x78, 0x26, 0xC4, 0x9A,
      0x65, 0x3B, 0xD9, 0x87, 0x04, 0x5A, 0xB8, 0xE6, 0xA7, 0xF9, 0x1B, 0x45,
      0xC6, 0x98, 0x7A, 0x24, 0xF8, 0xA6, 0x44, 0x1A, 0x99, 0xC7, 0x25, 0x7B,
      0x3A, 0x64, 0x86, 0xD8, 0x5B, 0x05, 0xE7, 0xB9, 0x8C, 0xD2, 0x30, 0x6E,
      0xED, 0xB3, 0x51, 0x0F, 0x4E, 0x10, 0xF2, 0xAC, 0x2F, 0x71, 0x93, 0xCD,
      0x11, 0x4F, 0xAD, 0xF3, 0x70, 0x2E, 0xCC, 0x92, 0xD3, 0x8D, 0x6F, 0x31,
      0xB2, 0xEC, 0x0E, 0x50, 0xAF, 0xF1, 0x13, 0x4D, 0xCE, 0x90, 0x72, 0x2C,
      0x6D, 0x33, 0xD1, 0x8F, 0x0C, 0x52, 0xB0, 0xEE, 0x32, 0x6C, 0x8E, 0xD0,
      0x53, 0x0D, 0xEF, 0xB1, 0xF0, 0xAE, 0x4C, 0x12, 0x91, 0xCF, 0x2D, 0x73,
      0xCA, 0x94, 0x76, 0x28, 0xAB, 0xF5, 0x17, 0x49, 0x08, 0x56, 0xB4, 0xEA,
      0x69, 0x37, 0xD5, 0x8B, 0x57, 0x09, 0xEB, 0xB5, 0x36, 0x68, 0x8A, 0xD4,
      0x95, 0xCB, 0x29, 0x77, 0xF4, 0xAA, 0x48, 0x16, 0xE9, 0xB7, 0x55, 0x0B,
      0x88, 0xD6, 0x34, 0x6A, 0x2B, 0x75, 0x97, 0xC9, 0x4A, 0x14, 0xF6, 0xA8,
      0x74, 0x2A, 0xC8, 0x96, 0x15, 0x4B, 0xA9, 0xF7, 0xB6, 0xE8, 0x0A, 0x54,
      0xD7, 0x89, 0x6B, 0x35};
  uint8_t crc = 0x77;
  for (size_t i = 0; i < len; i++)
    crc = tbl[crc ^ data[i]];
  return crc;
}

static inline uint16_t djiCalcCrc16(const uint8_t *data, size_t len) {
  static const uint16_t tbl[256] = {
      0x0000, 0x1189, 0x2312, 0x329B, 0x4624, 0x57AD, 0x6536, 0x74BF, 0x8C48,
      0x9DC1, 0xAF5A, 0xBED3, 0xCA6C, 0xDBE5, 0xE97E, 0xF8F7, 0x1081, 0x0108,
      0x3393, 0x221A, 0x56A5, 0x472C, 0x75B7, 0x643E, 0x9CC9, 0x8D40, 0xBFDB,
      0xAE52, 0xDAED, 0xCB64, 0xF9FF, 0xE876, 0x2102, 0x308B, 0x0210, 0x1399,
      0x6726, 0x76AF, 0x4434, 0x55BD, 0xAD4A, 0xBCC3, 0x8E58, 0x9FD1, 0xEB6E,
      0xFAE7, 0xC87C, 0xD9F5, 0x3183, 0x200A, 0x1291, 0x0318, 0x77A7, 0x662E,
      0x54B5, 0x453C, 0xBDCB, 0xAC42, 0x9ED9, 0x8F50, 0xFBEF, 0xEA66, 0xD8FD,
      0xC974, 0x4204, 0x538D, 0x6116, 0x709F, 0x0420, 0x15A9, 0x2732, 0x36BB,
      0xCE4C, 0xDFC5, 0xED5E, 0xFCD7, 0x8868, 0x99E1, 0xAB7A, 0xBAF3, 0x5285,
      0x430C, 0x7197, 0x601E, 0x14A1, 0x0528, 0x37B3, 0x263A, 0xDECD, 0xCF44,
      0xFDDF, 0xEC56, 0x98E9, 0x8960, 0xBBFB, 0xAA72, 0x6306, 0x728F, 0x4014,
      0x519D, 0x2522, 0x34AB, 0x0630, 0x17B9, 0xEF4E, 0xFEC7, 0xCC5C, 0xDDD5,
      0xA96A, 0xB8E3, 0x8A78, 0x9BF1, 0x7387, 0x620E, 0x5095, 0x411C, 0x35A3,
      0x242A, 0x16B1, 0x0738, 0xFFCF, 0xEE46, 0xDCDD, 0xCD54, 0xB9EB, 0xA862,
      0x9AF9, 0x8B70, 0x8408, 0x9581, 0xA71A, 0xB693, 0xC22C, 0xD3A5, 0xE13E,
      0xF0B7, 0x0840, 0x19C9, 0x2B52, 0x3ADB, 0x4E64, 0x5FED, 0x6D76, 0x7CFF,
      0x9489, 0x8500, 0xB79B, 0xA612, 0xD2AD, 0xC324, 0xF1BF, 0xE036, 0x18C1,
      0x0948, 0x3BD3, 0x2A5A, 0x5EE5, 0x4F6C, 0x7DF7, 0x6C7E, 0xA50A, 0xB483,
      0x8618, 0x9791, 0xE32E, 0xF2A7, 0xC03C, 0xD1B5, 0x2942, 0x38CB, 0x0A50,
      0x1BD9, 0x6F66, 0x7EEF, 0x4C74, 0x5DFD, 0xB58B, 0xA402, 0x9699, 0x8710,
      0xF3AF, 0xE226, 0xD0BD, 0xC134, 0x39C3, 0x284A, 0x1AD1, 0x0B58, 0x7FE7,
      0x6E6E, 0x5CF5, 0x4D7C, 0xC60C, 0xD785, 0xE51E, 0xF497, 0x8028, 0x91A1,
      0xA33A, 0xB2B3, 0x4A44, 0x5BCD, 0x6956, 0x78DF, 0x0C60, 0x1DE9, 0x2F72,
      0x3EFB, 0xD68D, 0xC704, 0xF59F, 0xE416, 0x90A9, 0x8120, 0xB3BB, 0xA232,
      0x5AC5, 0x4B4C, 0x79D7, 0x685E, 0x1CE1, 0x0D68, 0x3FF3, 0x2E7A, 0xE70E,
      0xF687, 0xC41C, 0xD595, 0xA12A, 0xB0A3, 0x8238, 0x93B1, 0x6B46, 0x7ACF,
      0x4854, 0x59DD, 0x2D62, 0x3CEB, 0x0E70, 0x1FF9, 0xF78F, 0xE606, 0xD49D,
      0xC514, 0xB1AB, 0xA022, 0x92B9, 0x8330, 0x7BC7, 0x6A4E, 0x58D5, 0x495C,
      0x3DE3, 0x2C6A, 0x1EF1, 0x0F78};
  uint16_t crc = 0x3692;
  for (size_t i = 0; i < len; i++)
    crc = (crc >> 8) ^ tbl[(crc ^ data[i]) & 0xFF];
  return crc;
}

static inline size_t buildDjiDumlFrame(uint8_t cmdSet, uint8_t cmdId,
                                       uint8_t cmdType, const uint8_t *payload,
                                       size_t payLen, uint16_t seq,
                                       uint8_t *out, size_t outCap) {
  size_t totalLen = 13 + payLen;
  if (!out || totalLen > outCap || totalLen > 1023)
    return 0;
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

template <typename Fn> static inline void withPhoneCamDataLock(Fn &&fn) {
  if (!xDataMutex ||
      xSemaphoreGetMutexHolder(xDataMutex) == xTaskGetCurrentTaskHandle()) {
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
  static PhoneBridgeEngine &instance();

  static bool isOwnHudName(const char *name);

  static bool isLikelyPhoneName(const char *name);

  static bool classifyPhoneDevice(NimBLEAdvertisedDevice *dev,
                                  const std::string &nameStr,
                                  std::string &outName, uint8_t &outKind,
                                  bool &outHasRealName);

  static int candidateTier(const PhoneBleDevice &d);

  static void sortCandidatesFast();

  void begin();

  static void savePrefsValues(const char *mac, const char *name, uint8_t atype,
                              bool clientLink, PhoneRouteMode rmode,
                              CopilotAudioOut outMode);

  void savePrefs();

  bool isSleepParked() const;

  void disconnectClient();

  void startScan(uint32_t durSec = 4);

  void connectCandidate(int idx);

  void armAdvertisingWait(bool focusIdxName = false);

  void forgetBond();

  void setDesiredAudioOut(bool usePhoneBridge);

  void toggleRouteProfile();

  void toggleCopilotOut();

  void testVoiceCue();

  void sendCuePacket(uint8_t cmdType, uint8_t cueId, uint8_t flags,
                     uint8_t extra);

  void step10HzTelemetry();

  // Scan / Server Callbacks from BleRadioCoordinator
  void handleScanResult(NimBLEAdvertisedDevice *dev);

  void onScanComplete();

  // Lightweight NimBLE Host callbacks: enqueue onto PhoneBleTask (NEVER lock
  // xDataMutex / advMutex_ / NVS here)
  void handleServerConnect(uint16_t connHandle, const char *mac);

  void handleSubscribe(uint16_t uuid16, uint16_t connHandle, const char *mac,
                       uint16_t subVal);

  void handleDisconnect(uint16_t connHandle);

  void handleRemoteWrite(uint16_t uuid16, uint16_t connHandle, const char *mac,
                         const uint8_t *data, size_t len);

  uint16_t connHandle() const;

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
  struct PhoneDataCmd {
    uint8_t op;
    uint8_t fileId;
    uint32_t offset;
  };
  struct BleFileEntry {
    uint8_t id;
    char fsPath[80];
    char exportName[16];
    uint32_t size;
  };
  static constexpr uint8_t MAX_BLE_FILES = 24;
  static constexpr uint8_t DATA_CMD_CAP = 8;
  static constexpr uint8_t PUT_RING_CAP = 32;
  struct PutPkt {
    uint8_t op;
    uint16_t len;
    uint8_t data[248];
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
  std::atomic<bool> sleepParked_{false};
  std::atomic<bool> disconnectReq_{false};
  std::atomic<bool> forgetBondReq_{false};
  TaskHandle_t taskHandle_ = nullptr;
  SemaphoreHandle_t cmdMutex_ = nullptr;
  SemaphoreHandle_t wakeSem_ = nullptr;
  mutable portMUX_TYPE srvEvtMux_ = portMUX_INITIALIZER_UNLOCKED;
  mutable portMUX_TYPE putRingMux_ = portMUX_INITIALIZER_UNLOCKED;
  NimBLEClient *pPhoneClient_ = nullptr;
  std::atomic<uint16_t> connHandle_{0xFFFF};
  uint16_t lastSavedConnHandle_ = 0xFFFF;
  char lastSavedMac_[20] = "";
  char forgetMac_[20] = "";
  uint8_t forgetAddrType_ = 0;
  uint8_t telemSeq_ = 0;
  uint8_t gnssDbgDiv_ = 0;
  uint8_t targetAddrType_ = 0;
  uint8_t targetKind_ = 0;
  uint8_t autoRetryLeft_ = 0;
  uint8_t reconnectFails_ = 0;
  uint32_t nextReconnectMs_ = 0;
  uint32_t lastTelemPushMs_ = 0;
  uint32_t lastAdvCheckMs_ = 0;
  volatile bool connectReq_ = false;
  volatile bool manualDial_ = false;
  volatile bool dropPending_ = false;
  std::atomic<uint32_t> dialGen_{0};
  char targetMac_[20] = "";
  char targetName_[36] = "Phone";
  char pendingPeerHint_[36] = "";
  PhoneSrvEvt srvEvtQ_[SRV_EVT_CAP] = {};
  uint8_t srvEvtHead_ = 0;
  uint8_t srvEvtTail_ = 0;
  uint8_t srvEvtCount_ = 0;
  PhoneDataCmd dataCmdQ_[DATA_CMD_CAP] = {};
  uint8_t dataCmdHead_ = 0;
  uint8_t dataCmdTail_ = 0;
  uint8_t dataCmdCount_ = 0;
  PutPkt *putRing_ = nullptr;
  uint8_t putRingHead_ = 0;
  uint8_t putRingTail_ = 0;
  uint8_t putRingCount_ = 0;
  std::atomic<bool> putOverflow_{false};
  std::atomic<bool> xferCancelReq_{false};
  std::atomic<bool> xferAckReq_{false};
  volatile bool testCueTxReq_ = false;
  uint8_t *putBuf_ = nullptr;
  size_t putLen_ = 0;
  uint16_t putExpectedLen_ = 0;
  uint8_t putKind_ = 0;
  char putName_[32] = "";
  BleFileEntry bleFiles_[MAX_BLE_FILES] = {};
  uint8_t bleFileCount_ = 0;
  PendingPeer pendingPeers_[6] = {};

  void executeForgetBondOnTask();

  void drainPutRingOnTask();

  void wakeTask();

  void pushDataCmd(const PhoneDataCmd &dc);

  bool popDataCmd(PhoneDataCmd &out);

  static uint16_t crc16CcittStep(uint16_t crc, const uint8_t *data,
                                 size_t len);

  void rebuildBleManifest();

  bool sendDataReliable(const uint8_t *pkt, size_t len);

  void handleDataTransferCmd(const PhoneDataCmd &dc);

  void pushSrvEvt(const PhoneSrvEvt &ev);

  bool popSrvEvt(PhoneSrvEvt &out);

  void trackPendingPeer(uint16_t handle, const char *mac);

  const char *lookupPendingPeerMac(uint16_t handle) const;

  void clearPendingPeer(uint16_t handle);

  void promoteServerPhoneLinked(uint16_t handle, const char *mac,
                                const char *readyLog);

  void drainSrvEvents();

  class PhoneClientCb : public NimBLEClientCallbacks {
    void onConnect(NimBLEClient * /*c*/) override {}
    void onDisconnect(NimBLEClient * /*c*/) override {
      PhoneBridgeEngine::instance().onCentralNimbleDisconnect();
    }
  };
  PhoneClientCb phoneClientCb_;

  void onCentralNimbleDisconnect();

  void onCentralDropHandled();

  bool connectCentralPhone(bool isManual, bool &outRadioBusy);

  static void taskEntry(void *arg);

  void taskLoop();
};

// ============================================================================
// ACTION CAMERA BLE ENGINE (INSTA360 0xCE80 + DJI OSMO 0xFFF0 + GOPRO 0xFEA6)
// ============================================================================
class CamBleEngine {
public:
  static CamBleEngine &instance();

  static CamProtoKind classifyCamera(NimBLEAdvertisedDevice *dev,
                                     const std::string &nameStr);

  void begin();

  static void savePrefsValues(CamProtoKind proto, const char *mac,
                              const char *name, uint8_t atype, bool autoRec,
                              bool hiSync, bool gpsPush,
                              bool be80Client = true);

  void savePrefs();

  void startScan(uint32_t durSec = 4);

  void armInsta360RemoteAdv();

  void connectCandidate(int idx);

  bool isSleepParked() const;

  void forgetBond();

  void disconnectClient();

  void toggleAutoRec();

  void toggleHilightSync();

  void toggleGpsPush();

  bool startRecording(const char *reason = "MANUAL");

  bool stopRecording(const char *reason = "STOP");

  bool isStopPending() const;

  bool triggerHiLight(const char *reason = "MARK");

  static void setVerboseBe82Log(bool on);
  static bool isVerboseBe82Log();

  void pushHudEvent(HudCamEvent evt);

  // Callbacks from BleRadioCoordinator
  static void sortCandidatesFast();

  void handleScanResult(NimBLEAdvertisedDevice *dev);

  void onScanComplete();

  // Lightweight NimBLE Host callbacks: enqueue onto CamBleTask (NEVER lock
  // xDataMutex / advMutex_ / NVS here)
  void handleServerConnect(uint16_t connHandle, const char *mac);

  void handleInstaSubscribe(uint16_t uuid16, uint16_t connHandle,
                            const char *mac, uint16_t subVal);

  void handleInstaWrite(uint16_t uuid16, uint16_t connHandle,
                        const char * /*mac*/, const uint8_t *data, size_t len);

  void handleServerDisconnect(uint16_t connHandle);

private:
  CamBleEngine() = default;
  enum PendingActBits : uint8_t {
    ACT_START_REC = 0x01,
    ACT_STOP_REC = 0x02,
    ACT_HILIGHT = 0x04
  };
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
  SemaphoreHandle_t wakeSem_ = nullptr;
  mutable portMUX_TYPE camActionMux_ = portMUX_INITIALIZER_UNLOCKED;
  mutable portMUX_TYPE srvEvtMux_ = portMUX_INITIALIZER_UNLOCKED;
  std::atomic<bool> stopAckPending_{false};
  std::atomic<bool> sleepParked_{false};
  std::atomic<bool> disconnectReq_{false};
  std::atomic<bool> forgetBondReq_{false};
  char forgetMac_[20] = "";
  uint8_t forgetAddrType_ = 0;
  bool forgetStopRec_ = false;

  NimBLEClient *pCamClient_ = nullptr;
  NimBLERemoteCharacteristic *pWriteChar_ = nullptr;
  NimBLERemoteCharacteristic *pNotifyChar_ = nullptr;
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
  uint32_t lastAdvCheckMs_ = 0;
  std::atomic<bool> bgScanActive_{false};
  uint32_t bgScanStartMs_ = 0;
  uint8_t bgScanCycle_ = 0;
  bool bgFoundReady_ = false;
  uint8_t bgFoundScore_ = 0;
  int8_t bgFoundRssi_ = -127;
  uint8_t bgFoundAddrType_ = 0;
  char bgFoundMac_[20] = "";
  char bgFoundName_[36] = "";
  CamProtoKind bgMatchProto_ = CAM_NONE;
  char bgMatchMac_[20] = "";
  char bgMatchName_[36] = "";
  uint32_t lastGpsPushMs_ = 0;

  static uint32_t camAutoRetryDelayMs(uint8_t fails);

  void clearBgScanState();
  uint32_t lastInstaGpsPushMs_ = 0;
  uint32_t lastKeepAliveMs_ = 0;
  uint32_t lastRecStepMs_ = 0;
  uint16_t djiSeq_ = 1;
  static std::atomic<bool> &verboseBe82Flag();
  static std::atomic<int8_t> &pendingCamRecSyncFlag();
  static std::atomic<uint32_t> &be82AckCountRef();
  static std::atomic<uint32_t> &be82ErrCountRef();
  static std::atomic<bool> &be82SyncAckFlag();
  CamSrvEvt srvEvtQ_[CAM_SRV_EVT_CAP] = {};
  uint8_t srvEvtHead_ = 0;
  uint8_t srvEvtTail_ = 0;
  uint8_t srvEvtCount_ = 0;

  void wakeTask();

  void pushSrvEvt(const CamSrvEvt &ev);

  bool popSrvEvt(CamSrvEvt &out);

  void drainSrvEvents();

  class CamClientCb : public NimBLEClientCallbacks {
    void onConnect(NimBLEClient * /*c*/) override {}
    void onDisconnect(NimBLEClient * /*c*/) override {
      CamBleEngine::instance().onNimbleDisconnect();
    }
  };
  CamClientCb camClientCb_;

  void executeDisconnectOnTask();

  void executeForgetBondOnTask();

  void onNimbleDisconnect();

  void onCentralDisconnect();

  static void onCamNotifyStatic(NimBLERemoteCharacteristic * /*c*/,
                                uint8_t *data, size_t len, bool /*isNotify*/);

  bool writeCamBytes(const uint8_t *data, size_t len);

  bool writeCamBytesChunked(const uint8_t *data, size_t len,
                            bool preferNoRsp = false);

  static bool matchUuid16Or128(NimBLERemoteService *s, uint16_t u16,
                               const char *full128);

  static NimBLERemoteCharacteristic *
  findChar16Or128(NimBLERemoteService *s, uint16_t u16, const char *full128);

  bool connectCentralCamera(bool isManual, bool &outRadioBusy);

  bool connectCentralCameraLocked(bool isManual, bool &outFallbackInstaAdv);

  bool execShutterCmd(bool start, const char *reason,
                      bool allowDuringSleep = false);

  void execHiLightCmd(const char *reason);

  void push10HzGnssToCam();

  void processHudEventMask(uint32_t mask);

  static void taskEntry(void *arg);

  void taskLoop();
};

// ============================================================================
// UNIFIED CALLBACK WIRING & CROSS-ENGINE HOOK IMPLEMENTATIONS
// ============================================================================
inline void registerAllBleCallbacks() {
  BleRadioCoordinator::instance().registerCallbacks(
      BleObdEngine::onScanDevice,
      [](NimBLEAdvertisedDevice *dev) {
        PhoneBridgeEngine::instance().handleScanResult(dev);
      },
      [](NimBLEAdvertisedDevice *dev) {
        CamBleEngine::instance().handleScanResult(dev);
      },
      [](BleScanOwner owner) {
        if (owner == SCAN_OBD)
          BleObdEngine::onScanComplete();
        else if (owner == SCAN_PHONE)
          PhoneBridgeEngine::instance().onScanComplete();
        else if (owner == SCAN_CAM)
          CamBleEngine::instance().onScanComplete();
      },
      [](uint16_t connHandle, const char *mac, bool connected) {
        if (connected) {
          CamBleEngine::instance().handleServerConnect(connHandle, mac);
          PhoneBridgeEngine::instance().handleServerConnect(connHandle, mac);
        } else {
          PhoneBridgeEngine::instance().handleDisconnect(connHandle);
          CamBleEngine::instance().handleServerDisconnect(connHandle);
        }
      },
      [](uint16_t uuid16, uint16_t connHandle, const char *mac,
         uint16_t subVal) {
        PhoneBridgeEngine::instance().handleSubscribe(uuid16, connHandle, mac,
                                                      subVal);
        CamBleEngine::instance().handleInstaSubscribe(uuid16, connHandle, mac,
                                                      subVal);
      },
      [](uint16_t uuid16, uint16_t connHandle, const char *mac,
         const uint8_t *data, size_t len) {
        PhoneBridgeEngine::instance().handleRemoteWrite(uuid16, connHandle, mac,
                                                        data, len);
        CamBleEngine::instance().handleInstaWrite(uuid16, connHandle, mac, data,
                                                  len);
      });
}

inline void hudNotifyPhoneCue(uint8_t cmdType, uint8_t cueId, uint8_t flags,
                              uint8_t extra) {
  PhoneBridgeEngine::instance().sendCuePacket(cmdType, cueId, flags, extra);
}

void hudNotifyCamEvent(HudCamEvent evt);