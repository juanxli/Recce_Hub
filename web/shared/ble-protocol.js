/* RECCE-HUD Shared BLE GATT Protocol Constants (Service 0xFF10)
 * Single source of truth for Web Bluetooth tools, aligned with
 * firmware/src/comms/ble_phone_cam.h and Android BleBridgeService.
 */
(function (global) {
  'use strict';

  const UUID_SVC = 0xFF10;
  const UUID_CUE = 0xFF11; // Notify: co-driver cue IDs
  const UUID_TEL = 0xFF12; // Notify: telemetry / drag / lap frame
  const UUID_CMD = 0xFF13; // Write: remote command / control opcodes

  const CUE_NAMES = [
    'R1','R2','R3','R4','R5','R6','L1','L2','L3','L4','L5','L6',
    'HP_R','HP_L','SQR_R','SQR_L','CHICANE','FLAT','INTO','AND',
    'IMMEDIATE','IMMEDIATELY','THEN','ONTO','KEEP_IN','KEEP_OUT',
    'KEEP_L','KEEP_R','STAY_L','STAY_R','TIGHTENS','OPENS',
    'LONG','HALF_LONG','NARROWS','OVER_CREST','OVER_JUMP','CREST',
    'JUMP','BUMP','DIP','CAUTION','DANGER','DONT_CUT','CUT',
    'BAD_CAMB','GOOD_CAMB','SLIPPERY','WATER','SURF_CHG',
    'D_30','D_40','D_50','D_60','D_70','D_80','D_90','D_100',
    'D_120','D_150','D_200','C_5','C_4','C_3','C_2','C_1',
    'GO','FLYING_FINISH','FINISH'
  ];

  const STAGES = ['FREE STAGE', '1/4 DRAG', '1/2 DRAG'];
  const STAGE_TYPES = ['RALLY', 'TRACK', 'DRAG', 'DASH'];
  const RUN_STATES = ['IDLE', 'COUNTDOWN', 'RUNNING', 'FINISHED'];

  function cueName(id) {
    return CUE_NAMES[id] || ('CUE_' + id);
  }

  function buildRequestDeviceOptions() {
    return {
      filters: [{ services: [UUID_SVC] }],
      optionalServices: [UUID_SVC]
    };
  }

  global.RecceBleProtocol = Object.freeze({
    UUID_SVC,
    UUID_CUE,
    UUID_TEL,
    UUID_CMD,
    CUE_NAMES,
    STAGES,
    STAGE_TYPES,
    RUN_STATES,
    cueName,
    buildRequestDeviceOptions
  });
})(typeof window !== 'undefined' ? window : globalThis);
