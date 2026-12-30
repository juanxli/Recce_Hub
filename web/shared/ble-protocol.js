/* RECCE-HUD Shared BLE GATT Protocol Constants (Service 0xFF10)
 * Consumes generated window.RecceSpec (from shared/spec/protocol.json).
 */
(function (global) {
  'use strict';

  const spec = global.RecceSpec;
  if (!spec) {
    throw new Error('RecceSpec must be loaded before ble-protocol.js');
  }

  const UUID_SVC = spec.BLE.UUID_SVC;
  const UUID_CUE = spec.BLE.UUID_CUE;
  const UUID_TEL = spec.BLE.UUID_TEL;
  const UUID_CMD = spec.BLE.UUID_CMD;
  const UUID_DATA_CTRL = spec.BLE.UUID_DATA_CTRL;
  const UUID_DATA_STREAM = spec.BLE.UUID_DATA_STREAM;

  const CUE_NAMES = spec.PACENOTE_TOKENS;
  const STAGES = spec.STAGES;
  const STAGE_TYPES = spec.STAGE_TYPES;
  const RUN_STATES = spec.RUN_STATES;
  const REMOTE_OPCODES = spec.REMOTE_OPCODES;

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
    UUID_DATA_CTRL,
    UUID_DATA_STREAM,
    CUE_NAMES,
    STAGES,
    STAGE_TYPES,
    RUN_STATES,
    REMOTE_OPCODES,
    cueName,
    buildRequestDeviceOptions
  });
})(typeof window !== 'undefined' ? window : globalThis);
