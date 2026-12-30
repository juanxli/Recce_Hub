/* RECCE-HUD Shared .TLOG / .TLB Binary Telemetry Parser & GZIP Decompressor
 * Supports RFC 1952 single-member and multi-member concatenated .TLB.GZ streams
 * and TLB1 binary telemetry logs (16-byte header + 28-byte fixed records).
 */
(function (global) {
  'use strict';

  const specTlog = (global.RecceSpec && global.RecceSpec.TLOG) || null;
  const TLB_MAGIC = specTlog ? specTlog.MAGIC : 'TLB1';
  const TLB_HEADER_SIZE = specTlog ? specTlog.HEADER_SIZE : 16;
  const TLB_DEFAULT_RECORD_SIZE = specTlog ? specTlog.RECORD_SIZE : 28;
  const MPS_TO_KPH = 3.6;
  const SYNC_NAMES = specTlog ? specTlog.SYNC_CODES : ['', 'LAUNCH_SYNC', 'CLAP_SYNC', 'LAP_SYNC', 'SPLIT_SYNC', 'STOP_SYNC'];

  let _crc32Table = null;

  function crc32Bytes(u8) {
    if (!_crc32Table) {
      _crc32Table = new Uint32Array(256);
      for (let n = 0; n < 256; n++) {
        let c = n;
        for (let k = 0; k < 8; k++) {
          c = (c & 1) ? (0xEDB88320 ^ (c >>> 1)) : (c >>> 1);
        }
        _crc32Table[n] = c >>> 0;
      }
    }
    let crc = 0xFFFFFFFF;
    for (let i = 0; i < u8.length; i++) {
      crc = _crc32Table[(crc ^ u8[i]) & 0xFF] ^ (crc >>> 8);
    }
    return (crc ^ 0xFFFFFFFF) >>> 0;
  }

  function haversineM(lat1, lon1, lat2, lon2) {
    const R = 6371000;
    const toRad = Math.PI / 180;
    const dLat = (lat2 - lat1) * toRad;
    const dLon = (lon2 - lon1) * toRad;
    const a =
      Math.sin(dLat * 0.5) * Math.sin(dLat * 0.5) +
      Math.cos(lat1 * toRad) * Math.cos(lat2 * toRad) *
      Math.sin(dLon * 0.5) * Math.sin(dLon * 0.5);
    return 2 * R * Math.atan2(Math.sqrt(a), Math.sqrt(Math.max(0, 1 - a)));
  }

  async function gunzipSingleMember(u8) {
    if (typeof DecompressionStream === 'undefined') {
      throw new Error('GZIP decompression unavailable in this browser');
    }
    if (!u8 || u8.length < 18 || u8[0] !== 0x1F || u8[1] !== 0x8B || u8[2] !== 0x08) {
      throw new Error('Invalid GZIP member header');
    }
    const ds = new DecompressionStream('gzip');
    const ab = await new Response(new Blob([u8]).stream().pipeThrough(ds)).arrayBuffer();
    const dec = new Uint8Array(ab);
    const dv = new DataView(u8.buffer, u8.byteOffset, u8.byteLength);
    const expCrc = dv.getUint32(u8.length - 8, true);
    const expIsize = dv.getUint32(u8.length - 4, true);
    if ((dec.length >>> 0) !== expIsize || crc32Bytes(dec) !== expCrc) {
      throw new Error('GZIP member trailer mismatch (multi-member or truncated)');
    }
    return dec;
  }

  async function maybeGunzipArrayBuffer(buf) {
    if (!buf || buf.byteLength < 2) return buf;
    const u8 = new Uint8Array(buf);
    if (u8[0] !== 0x1F || u8[1] !== 0x8B) return buf;

    // Fast path: single-member RFC 1952 GZIP stream
    try {
      return (await gunzipSingleMember(u8)).buffer;
    } catch {
      /* fall through to multi-member scan */
    }

    // Multi-member GZIP (e.g. RECCE HUD .TLB.GZ flushes concatenated member-by-member)
    const cands = [];
    for (let i = 0; i + 3 < u8.length; i++) {
      if (u8[i] === 0x1F && u8[i + 1] === 0x8B && u8[i + 2] === 0x08 && (u8[i + 3] & 0xE0) === 0) {
        cands.push(i);
      }
    }
    cands.push(u8.length);

    const parts = [];
    let total = 0;
    let pos = 0;
    let ci = 0;
    while (pos < u8.length) {
      while (ci < cands.length && cands[ci] <= pos) ci++;
      let matched = false;
      for (let k = ci; k < cands.length; k++) {
        const end = cands[k];
        if (end - pos < 18) continue;
        try {
          const dec = await gunzipSingleMember(u8.subarray(pos, end));
          parts.push(dec);
          total += dec.length;
          pos = end;
          ci = k;
          matched = true;
          break;
        } catch {
          /* candidate boundary had trailing/corrupt bytes or false 1F 8B 08 inside payload */
        }
      }
      if (!matched) {
        if (total > 0) break; // preserve recovered complete members if tail was truncated
        throw new Error('Invalid or corrupted GZIP telemetry stream');
      }
    }

    const out = new Uint8Array(total);
    let off = 0;
    for (const p of parts) {
      out.set(p, off);
      off += p.length;
    }
    return out.buffer;
  }

  function isTlbBuffer(buf) {
    if (!buf || buf.byteLength < TLB_HEADER_SIZE) return false;
    const dv = new DataView(buf);
    return (
      dv.getUint8(0) === 0x54 && // 'T'
      dv.getUint8(1) === 0x4C && // 'L'
      dv.getUint8(2) === 0x42 && // 'B'
      dv.getUint8(3) === 0x31    // '1'
    );
  }

  function decodeTlbBuffer(buf, opts) {
    if (!buf || buf.byteLength < TLB_HEADER_SIZE) return null;
    const dv = new DataView(buf);
    const magic = String.fromCharCode(dv.getUint8(0), dv.getUint8(1), dv.getUint8(2), dv.getUint8(3));
    if (magic !== TLB_MAGIC) return null;
    const recSize = dv.getUint8(5) || TLB_DEFAULT_RECORD_SIZE;
    const nominalHz = dv.getUint8(6) || 10;
    const startMs = dv.getUint32(8, true);
    if (recSize < TLB_DEFAULT_RECORD_SIZE) return null;

    const distFn = (opts && typeof opts.haversineM === 'function') ? opts.haversineM : haversineM;
    const parsed = [];
    let hasGps = false, hasObd = false, hasEv = false;
    const syncMarks = [];
    let totalDistM = 0;
    let prevValidLat = NaN, prevValidLon = NaN;
    let prevRawMs = -1;
    let offsetMs = 0;

    for (let off = TLB_HEADER_SIZE; off + recSize <= buf.byteLength; off += recSize) {
      const rawElapsedMs = dv.getUint32(off + 0, true);
      let autoLapBreak = false;
      if (prevRawMs >= 0 && rawElapsedMs + 1000 < prevRawMs) {
        offsetMs += prevRawMs;
        autoLapBreak = true;
      }
      prevRawMs = rawElapsedMs;
      const elapsedMs = rawElapsedMs + offsetMs;
      const lat = dv.getInt32(off + 4, true) / 1e7;
      const lon = dv.getInt32(off + 8, true) / 1e7;
      const speedKph = (dv.getUint16(off + 12, true) / 100) * MPS_TO_KPH;
      const latG = dv.getInt16(off + 14, true) / 1000;
      const lonG = dv.getInt16(off + 16, true) / 1000;
      const rawRpm = dv.getUint16(off + 18, true);
      const aux16 = dv.getInt16(off + 20, true);
      const tempOrSoc = dv.getInt8(off + 22);
      const audioDbfs = dv.getInt8(off + 23);
      const gearSats = dv.getUint8(off + 24);
      const hdop = dv.getUint8(off + 25) / 10;
      const syncCode = dv.getUint8(off + 26);
      const flags = dv.getUint8(off + 27);

      const obdActive = (flags & 0x01) !== 0;
      const evMode = (flags & 0x02) !== 0;
      const evBmsValid = (flags & 0x04) !== 0;
      const sats = (gearSats >> 4) & 0x0F;
      const gear = obdActive ? String(gearSats & 0x0F) : '';
      const rpm = obdActive ? rawRpm : NaN;
      const boost = (!evMode && obdActive) ? (aux16 / 100) : NaN;
      const coolant = (!evMode && obdActive) ? tempOrSoc : NaN;
      const evPowerKw = evMode ? (aux16 / 10) : NaN;
      const evSocPct = (evMode && evBmsValid) ? tempOrSoc : NaN;
      const syncMark = SYNC_NAMES[syncCode] || (syncCode ? `MARK_${syncCode}` : (autoLapBreak ? 'LAP_SYNC' : ''));

      const gpsOk = Number.isFinite(lat) && Number.isFinite(lon) && (Math.abs(lat) > 0.0001 || Math.abs(lon) > 0.0001);
      if (gpsOk) {
        hasGps = true;
        if (Number.isFinite(prevValidLat)) {
          const d = distFn(prevValidLat, prevValidLon, lat, lon);
          if (d < 200) totalDistM += d;
        }
        prevValidLat = lat;
        prevValidLon = lon;
      }
      if (obdActive) hasObd = true;
      if (evMode) hasEv = true;

      const t = elapsedMs / 1000;
      const ts = (startMs + elapsedMs) / 1000;
      if (syncMark) syncMarks.push({ idx: parsed.length, t, label: syncMark });

      parsed.push({
        t, ts, lat, lon, gpsOk, speedKph, sats, hdop, latG, lonG,
        rpm, gear, coolant, boost, audioDbfs, syncMark,
        evPowerKw, evRegenG: NaN, evFricG: NaN, evSocPct, distM: 0
      });
    }

    if (parsed.length === 0) return null;
    return { parsed, hasGps, hasObd, hasEv, totalDistM, syncMarks, nominalHz, startMs };
  }

  global.RecceTlogParser = Object.freeze({
    TLB_MAGIC,
    TLB_HEADER_SIZE,
    TLB_DEFAULT_RECORD_SIZE,
    MPS_TO_KPH,
    SYNC_NAMES,
    crc32Bytes,
    haversineM,
    gunzipSingleMember,
    maybeGunzipArrayBuffer,
    isTlbBuffer,
    decodeTlbBuffer
  });
})(typeof window !== 'undefined' ? window : globalThis);
