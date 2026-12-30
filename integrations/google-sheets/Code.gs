/**
 * RALLY HUD 1.0 (LILYGO T4-S3) — Google Apps Script Webhook & Telemetry Workbook
 *
 * Maintains four synchronized sheets from offline-first HTTP POST batches:
 *   1. Raw_Laps            : Master telemetry log of every completed lap
 *   2. Driver_Standings    : Formula-driven summary per driver & track
 *   3. Overall_Leaderboard : Ranked valid times across all drivers/sessions, highlighting track records
 *   4. Stint_Breakdown     : Stint-by-stint consistency (StdDev) & pace progression per driver
 *
 * Security / Access model:
 *   Deploy as Web App -> Execute as: "Me" -> Who has access: "Anyone".
 *   Optional shared secret ("secret" in /config.json on device & SCRIPT_PROPERTIES.WEBHOOK_SECRET).
 */

const SHEET_RAW = 'Raw_Laps';
const SHEET_STANDINGS = 'Driver_Standings';
const SHEET_LEADERBOARD = 'Overall_Leaderboard';
const SHEET_STINTS = 'Stint_Breakdown';

const RAW_HEADERS = [
  'Timestamp',
  'Date',
  'Track',
  'Session_ID',
  'Driver',
  'Stint',
  'Lap',
  'Lap_Sec',
  'Lap_Formatted',
  'S1',
  'S2',
  'S3',
  'Top_Speed',
  'Max_RPM',
  'Max_Lat_G',
  'Max_Lon_G',
  'Valid',
  'HDOP',
  'Driver_Tag',
  'Min_Apex'
];

const STANDINGS_HEADERS = [
  'Driver',
  'Driver_Tag',
  'Track',
  'Best Valid Lap (s)',
  'Best Valid Lap',
  'Best S1 (s)',
  'Best S2 (s)',
  'Best S3 (s)',
  'Theoretical Best (s)',
  'Theoretical Best',
  'Gap to Overall Best',
  'Top-3 Lap Avg (s)',
  'Valid Laps',
  'Top Speed (km/h)'
];

const LEADERBOARD_HEADERS = [
  'Rank',
  'Record',
  'Track',
  'Driver',
  'Driver_Tag',
  'Session_ID',
  'Date',
  'Stint',
  'Lap',
  'Lap_Sec',
  'Lap_Formatted',
  'Gap to Track Record',
  'Top_Speed'
];

const STINT_HEADERS = [
  'Date',
  'Track',
  'Session_ID',
  'Driver',
  'Driver_Tag',
  'Stint',
  'Total Laps',
  'Valid Laps',
  'Best Lap (s)',
  'Best Lap',
  'Avg Valid Lap (s)',
  'StdDev Consistency (s)',
  'Pace Delta First->Best (s)',
  'Top Speed (km/h)',
  'Max RPM'
];

function onOpen() {
  SpreadsheetApp.getUi()
    .createMenu('Rally HUD')
    .addItem('Initialize / Repair Tabs & Formulas', 'setupWorkbook')
    .addItem('Refresh Derived Summary Rows', 'refreshDerivedViews')
    .addToUi();
}

function setupWorkbook() {
  const ss = SpreadsheetApp.getActiveSpreadsheet();
  ensureRawSheet_(ss);
  ensureStandingsSheet_(ss);
  ensureLeaderboardSheet_(ss);
  ensureStintSheet_(ss);
  refreshDerivedViews_();
}

function refreshDerivedViews() {
  const lock = LockService.getScriptLock();
  lock.waitLock(15000);
  try {
    setupWorkbook();
  } finally {
    lock.releaseLock();
  }
}

function doGet(e) {
  const ss = SpreadsheetApp.getActiveSpreadsheet();
  const raw = ss.getSheetByName(SHEET_RAW);
  const count = raw ? Math.max(0, raw.getLastRow() - 1) : 0;
  return jsonResponse_({
    ok: true,
    service: 'rally-hud-sheets-sync',
    raw_laps: count,
    action: (e && e.parameter && e.parameter.ping) ? 'pong' : 'status'
  });
}

function doPost(e) {
  const lock = LockService.getScriptLock();
  try {
    lock.waitLock(25000);
  } catch (err) {
    return jsonResponse_({ ok: false, error: 'lock_timeout', message: String(err) });
  }

  try {
    const rawBody = (e && e.postData && e.postData.contents) ? e.postData.contents : '';
    if (!rawBody) {
      return jsonResponse_({ ok: false, error: 'empty_body' });
    }

    const payload = JSON.parse(rawBody);
    const expectedSecret = PropertiesService.getScriptProperties().getProperty('WEBHOOK_SECRET') || '';
    if (expectedSecret && payload.secret !== expectedSecret) {
      return jsonResponse_({ ok: false, error: 'unauthorized' });
    }

    const laps = Array.isArray(payload.laps)
      ? payload.laps
      : (payload.lap !== undefined ? [payload] : []);

    if (laps.length === 0) {
      return jsonResponse_({ ok: true, inserted: 0, duplicates_skipped: 0 });
    }

    const ss = SpreadsheetApp.getActiveSpreadsheet();
    const rawSheet = ensureRawSheet_(ss);
    ensureStandingsSheet_(ss);
    ensureLeaderboardSheet_(ss);
    ensureStintSheet_(ss);

    // Build deduplication set on (Session_ID | Driver_TagOrDriver | Stint | Lap)
    const existingKeys = new Set();
    const lastRow = rawSheet.getLastRow();
    if (lastRow > 1) {
      const existingData = rawSheet.getRange(2, 1, lastRow - 1, RAW_HEADERS.length).getValues();
      for (let i = 0; i < existingData.length; i++) {
        const r = existingData[i];
        const key = buildDedupKey_(r[3], r[18] || r[4], r[5], r[6]);
        existingKeys.add(key);
      }
    }

    const rowsToAppend = [];
    let duplicatesSkipped = 0;

    for (let i = 0; i < laps.length; i++) {
      const item = laps[i] || {};
      const sessionId = String(item.session_id || 'S0000').trim();
      const driver = String(item.driver || 'DRIVER').trim();
      const driverTag = String(item.driver_tag || driver.slice(0, 3)).trim().toUpperCase();
      const stint = toInt_(item.stint, 1);
      const lap = toInt_(item.lap, 0);
      const dedupKey = buildDedupKey_(sessionId, driverTag || driver, stint, lap);

      if (existingKeys.has(dedupKey)) {
        duplicatesSkipped++;
        continue;
      }
      existingKeys.add(dedupKey);

      const lapSec = toNum_(item.lap_sec, 0);
      const lapFormatted = String(item.lap_formatted || formatLapSec_(lapSec));
      const ts = String(item.timestamp || new Date().toISOString());
      const dateStr = String(item.date || ts.slice(0, 10));
      const track = String(item.track || payload.track || 'TRACK').trim();
      const validStr = String(item.valid || 'VALID').trim().toUpperCase();

      rowsToAppend.push([
        ts,
        dateStr,
        track,
        sessionId,
        driver,
        stint,
        lap,
        round3_(lapSec),
        lapFormatted,
        round3_(toNum_(item.s1, 0)),
        round3_(toNum_(item.s2, 0)),
        round3_(toNum_(item.s3, 0)),
        round1_(toNum_(item.top_speed, 0)),
        toInt_(item.max_rpm, 0),
        round2_(toNum_(item.max_lat_g, 0)),
        round2_(toNum_(item.max_lon_g, 0)),
        validStr,
        round2_(toNum_(item.hdop, 0)),
        driverTag,
        round1_(toNum_(item.min_apex, 0))
      ]);
    }

    if (rowsToAppend.length > 0) {
      const startRow = rawSheet.getLastRow() + 1;
      rawSheet.getRange(startRow, 1, rowsToAppend.length, RAW_HEADERS.length).setValues(rowsToAppend);
      formatRawRows_(rawSheet, startRow, rowsToAppend.length);
      refreshDerivedViews_();
    }

    return jsonResponse_({
      ok: true,
      inserted: rowsToAppend.length,
      duplicates_skipped: duplicatesSkipped
    });
  } catch (err) {
    return jsonResponse_({
      ok: false,
      error: 'exception',
      message: String(err && err.stack ? err.stack : err)
    });
  } finally {
    lock.releaseLock();
  }
}

function buildDedupKey_(sessionId, driverKey, stint, lap) {
  return [
    String(sessionId || '').trim().toUpperCase(),
    String(driverKey || '').trim().toUpperCase(),
    String(toInt_(stint, 0)),
    String(toInt_(lap, 0))
  ].join('|');
}

function ensureRawSheet_(ss) {
  let sheet = ss.getSheetByName(SHEET_RAW);
  if (!sheet) {
    sheet = ss.insertSheet(SHEET_RAW, 0);
  }
  applyHeaderRow_(sheet, RAW_HEADERS, '#111827', '#F9FAFB');
  sheet.setFrozenRows(1);
  return sheet;
}

function ensureStandingsSheet_(ss) {
  let sheet = ss.getSheetByName(SHEET_STANDINGS);
  if (!sheet) {
    sheet = ss.insertSheet(SHEET_STANDINGS);
  }
  applyHeaderRow_(sheet, STANDINGS_HEADERS, '#0F172A', '#38BDF8');
  sheet.setFrozenRows(1);
  return sheet;
}

function ensureLeaderboardSheet_(ss) {
  let sheet = ss.getSheetByName(SHEET_LEADERBOARD);
  if (!sheet) {
    sheet = ss.insertSheet(SHEET_LEADERBOARD);
  }
  applyHeaderRow_(sheet, LEADERBOARD_HEADERS, '#0F172A', '#FACC15');
  sheet.setFrozenRows(1);
  return sheet;
}

function ensureStintSheet_(ss) {
  let sheet = ss.getSheetByName(SHEET_STINTS);
  if (!sheet) {
    sheet = ss.insertSheet(SHEET_STINTS);
  }
  applyHeaderRow_(sheet, STINT_HEADERS, '#0F172A', '#34D399');
  sheet.setFrozenRows(1);
  return sheet;
}

function applyHeaderRow_(sheet, headers, bgHex, fgHex) {
  const existing = sheet.getRange(1, 1, 1, headers.length).getValues()[0];
  let mismatch = false;
  for (let i = 0; i < headers.length; i++) {
    if (existing[i] !== headers[i]) {
      mismatch = true;
      break;
    }
  }
  if (mismatch || sheet.getLastRow() === 0) {
    const hdrRange = sheet.getRange(1, 1, 1, headers.length);
    hdrRange.setValues([headers]);
    hdrRange.setBackground(bgHex);
    hdrRange.setFontColor(fgHex);
    hdrRange.setFontWeight('bold');
    hdrRange.setHorizontalAlignment('center');
  }
}

function formatRawRows_(sheet, startRow, numRows) {
  sheet.getRange(startRow, 6, numRows, 2).setNumberFormat('0');       // Stint, Lap
  sheet.getRange(startRow, 8, numRows, 1).setNumberFormat('0.000');   // Lap_Sec
  sheet.getRange(startRow, 10, numRows, 3).setNumberFormat('0.000');  // S1..S3
  sheet.getRange(startRow, 13, numRows, 1).setNumberFormat('0.0');    // Top_Speed
  sheet.getRange(startRow, 14, numRows, 1).setNumberFormat('#,##0');  // Max_RPM
  sheet.getRange(startRow, 15, numRows, 2).setNumberFormat('0.00');   // Max_Lat_G, Max_Lon_G
  sheet.getRange(startRow, 18, numRows, 1).setNumberFormat('0.00');   // HDOP
  sheet.getRange(startRow, 20, numRows, 1).setNumberFormat('0.0');    // Min_Apex
}

function refreshDerivedViews_() {
  const ss = SpreadsheetApp.getActiveSpreadsheet();
  const raw = ss.getSheetByName(SHEET_RAW);
  const standings = ss.getSheetByName(SHEET_STANDINGS);
  const leaderboard = ss.getSheetByName(SHEET_LEADERBOARD);
  const stints = ss.getSheetByName(SHEET_STINTS);

  if (!raw || !standings || !leaderboard || !stints) return;

  const lastRow = raw.getLastRow();
  clearBodyRows_(standings, STANDINGS_HEADERS.length);
  clearBodyRows_(leaderboard, LEADERBOARD_HEADERS.length);
  clearBodyRows_(stints, STINT_HEADERS.length);

  if (lastRow <= 1) return;

  const data = raw.getRange(2, 1, lastRow - 1, RAW_HEADERS.length).getValues();

  // Discover unique (Driver, Track) and (Date, Track, Session_ID, Driver, Stint) tuples
  const driverTrackMap = new Map();
  const stintMap = new Map();
  let validLapCount = 0;

  for (let i = 0; i < data.length; i++) {
    const r = data[i];
    const dateStr = String(r[1] || '');
    const track = String(r[2] || '').trim();
    const sessionId = String(r[3] || '').trim();
    const driver = String(r[4] || '').trim();
    const stint = toInt_(r[5], 1);
    const lapSec = toNum_(r[7], 0);
    const valid = String(r[16] || '').trim().toUpperCase();
    const driverTag = String(r[18] || driver.slice(0, 3)).trim().toUpperCase();

    if (!track || !driver) continue;

    if (valid === 'VALID' && lapSec > 0) {
      validLapCount++;
    }

    const dtKey = driver + '||' + track;
    if (!driverTrackMap.has(dtKey)) {
      driverTrackMap.set(dtKey, { driver: driver, tag: driverTag, track: track });
    }

    const stKey = [dateStr, track, sessionId, driver, stint].join('||');
    if (!stintMap.has(stKey)) {
      stintMap.set(stKey, {
        date: dateStr,
        track: track,
        sessionId: sessionId,
        driver: driver,
        tag: driverTag,
        stint: stint
      });
    }
  }

  // 2. Driver_Standings (formula-driven per unique Driver + Track)
  const standingsKeys = Array.from(driverTrackMap.values());
  if (standingsKeys.length > 0) {
    const rows = [];
    for (let i = 0; i < standingsKeys.length; i++) {
      const rowNum = i + 2;
      const k = standingsKeys[i];
      rows.push([
        k.driver,
        k.tag,
        k.track,
        '=IFERROR(MINIFS(Raw_Laps!$H$2:$H, Raw_Laps!$E$2:$E, $A' + rowNum + ', Raw_Laps!$C$2:$C, $C' + rowNum + ', Raw_Laps!$Q$2:$Q, "VALID", Raw_Laps!$H$2:$H, ">0"), "")',
        '=IF(ISNUMBER($D' + rowNum + '), INT($D' + rowNum + '/60)&":"&TEXT(MOD($D' + rowNum + ',60),"00.000"), "-")',
        '=IFERROR(MINIFS(Raw_Laps!$J$2:$J, Raw_Laps!$E$2:$E, $A' + rowNum + ', Raw_Laps!$C$2:$C, $C' + rowNum + ', Raw_Laps!$Q$2:$Q, "VALID", Raw_Laps!$J$2:$J, ">0"), "")',
        '=IFERROR(MINIFS(Raw_Laps!$K$2:$K, Raw_Laps!$E$2:$E, $A' + rowNum + ', Raw_Laps!$C$2:$C, $C' + rowNum + ', Raw_Laps!$Q$2:$Q, "VALID", Raw_Laps!$K$2:$K, ">0"), "")',
        '=IFERROR(MINIFS(Raw_Laps!$L$2:$L, Raw_Laps!$E$2:$E, $A' + rowNum + ', Raw_Laps!$C$2:$C, $C' + rowNum + ', Raw_Laps!$Q$2:$Q, "VALID", Raw_Laps!$L$2:$L, ">0"), "")',
        '=IF(AND(ISNUMBER($F' + rowNum + '),ISNUMBER($G' + rowNum + '),ISNUMBER($H' + rowNum + ')), $F' + rowNum + '+$G' + rowNum + '+$H' + rowNum + ', $D' + rowNum + ')',
        '=IF(ISNUMBER($I' + rowNum + '), INT($I' + rowNum + '/60)&":"&TEXT(MOD($I' + rowNum + ',60),"00.000"), "-")',
        '=IF(ISNUMBER($D' + rowNum + '), IF($D' + rowNum + '=MINIFS($D$2:$D,$C$2:$C,$C' + rowNum + '), "OVERALL BEST", "+"&TEXT($D' + rowNum + '-MINIFS($D$2:$D,$C$2:$C,$C' + rowNum + '), "0.000")&"s"), "-")',
        '=IFERROR(AVERAGE(QUERY(FILTER(Raw_Laps!$H$2:$H, Raw_Laps!$E$2:$E=$A' + rowNum + ', Raw_Laps!$C$2:$C=$C' + rowNum + ', Raw_Laps!$Q$2:$Q="VALID", Raw_Laps!$H$2:$H>0), "SELECT Col1 ORDER BY Col1 ASC LIMIT 3")), "")',
        '=COUNTIFS(Raw_Laps!$E$2:$E, $A' + rowNum + ', Raw_Laps!$C$2:$C, $C' + rowNum + ', Raw_Laps!$Q$2:$Q, "VALID")',
        '=IFERROR(MAXIFS(Raw_Laps!$M$2:$M, Raw_Laps!$E$2:$E, $A' + rowNum + ', Raw_Laps!$C$2:$C, $C' + rowNum + '), "")'
      ]);
    }
    standings.getRange(2, 1, rows.length, STANDINGS_HEADERS.length).setValues(rows);
    standings.getRange(2, 4, rows.length, 1).setNumberFormat('0.000');
    standings.getRange(2, 6, rows.length, 4).setNumberFormat('0.000');
    standings.getRange(2, 12, rows.length, 1).setNumberFormat('0.000');
    standings.getRange(2, 13, rows.length, 1).setNumberFormat('0');
    standings.getRange(2, 14, rows.length, 1).setNumberFormat('0.0');
  }

  // 3. Overall_Leaderboard (live-sorted dynamic array across all valid laps + record highlight)
  if (validLapCount > 0) {
    // Dynamic spill array populates columns C..K + M sorted ascending by Lap_Sec (col H)
    leaderboard.getRange('C2').setFormula(
      '=IFERROR(SORT(FILTER({Raw_Laps!C2:C, Raw_Laps!E2:E, Raw_Laps!S2:S, Raw_Laps!D2:D, Raw_Laps!B2:B, Raw_Laps!F2:F, Raw_Laps!G2:G, Raw_Laps!H2:H, Raw_Laps!I2:I}, Raw_Laps!Q2:Q="VALID", Raw_Laps!H2:H>0), 8, TRUE), "")'
    );
    const lbRows = [];
    for (let i = 0; i < validLapCount; i++) {
      const rNum = i + 2;
      lbRows.push([
        '=IF($J' + rNum + '="","",ROW()-1)',
        '=IF($J' + rNum + '="","",IF($J' + rNum + '=MIN($J$2:$J),"ALL-TIME RECORD",IF($J' + rNum + '=MINIFS($J$2:$J,$C$2:$C,$C' + rNum + '),"TRACK RECORD","")))'
      ]);
    }
    leaderboard.getRange(2, 1, validLapCount, 2).setValues(lbRows);

    const lbRight = [];
    for (let i = 0; i < validLapCount; i++) {
      const rNum = i + 2;
      lbRight.push([
        '=IF($J' + rNum + '="","",IF($J' + rNum + '=MINIFS($J$2:$J,$C$2:$C,$C' + rNum + '),"0.000","+"&TEXT($J' + rNum + '-MINIFS($J$2:$J,$C$2:$C,$C' + rNum + '),"0.000")&"s"))',
        '=IFERROR(INDEX(FILTER(Raw_Laps!$M$2:$M, Raw_Laps!$D$2:$D=$F' + rNum + ', Raw_Laps!$E$2:$E=$D' + rNum + ', Raw_Laps!$F$2:$F=$H' + rNum + ', Raw_Laps!$G$2:$G=$I' + rNum + '), 1), "")'
      ]);
    }
    leaderboard.getRange(2, 12, validLapCount, 2).setValues(lbRight);
    leaderboard.getRange(2, 10, validLapCount, 1).setNumberFormat('0.000');
    leaderboard.getRange(2, 13, validLapCount, 1).setNumberFormat('0.0');

    // Highlight ALL-TIME RECORD and TRACK RECORD rows
    const cfRules = [
      SpreadsheetApp.newConditionalFormatRule()
        .whenTextEqualTo('ALL-TIME RECORD')
        .setBackground('#FEF08A')
        .setFontColor('#713F12')
        .setBold(true)
        .setRanges([leaderboard.getRange(2, 2, validLapCount, 1)])
        .build(),
      SpreadsheetApp.newConditionalFormatRule()
        .whenTextEqualTo('TRACK RECORD')
        .setBackground('#BBF7D0')
        .setFontColor('#14532D')
        .setBold(true)
        .setRanges([leaderboard.getRange(2, 2, validLapCount, 1)])
        .build()
    ];
    leaderboard.setConditionalFormatRules(cfRules);
  }

  // 4. Stint_Breakdown (formula-driven per unique Date + Track + Session + Driver + Stint)
  const stintKeys = Array.from(stintMap.values());
  if (stintKeys.length > 0) {
    const sRows = [];
    for (let i = 0; i < stintKeys.length; i++) {
      const rNum = i + 2;
      const k = stintKeys[i];
      const condBase =
        'Raw_Laps!$D$2:$D, $C' + rNum +
        ', Raw_Laps!$E$2:$E, $D' + rNum +
        ', Raw_Laps!$F$2:$F, $F' + rNum;
      const filterValid =
        'FILTER(Raw_Laps!$H$2:$H, Raw_Laps!$D$2:$D=$C' + rNum +
        ', Raw_Laps!$E$2:$E=$D' + rNum +
        ', Raw_Laps!$F$2:$F=$F' + rNum +
        ', Raw_Laps!$Q$2:$Q="VALID", Raw_Laps!$H$2:$H>0)';

      sRows.push([
        k.date,
        k.track,
        k.sessionId,
        k.driver,
        k.tag,
        k.stint,
        '=COUNTIFS(' + condBase + ')',
        '=COUNTIFS(' + condBase + ', Raw_Laps!$Q$2:$Q, "VALID")',
        '=IFERROR(MINIFS(Raw_Laps!$H$2:$H, ' + condBase + ', Raw_Laps!$Q$2:$Q, "VALID", Raw_Laps!$H$2:$H, ">0"), "")',
        '=IF(ISNUMBER($I' + rNum + '), INT($I' + rNum + '/60)&":"&TEXT(MOD($I' + rNum + ',60),"00.000"), "-")',
        '=IFERROR(AVERAGEIFS(Raw_Laps!$H$2:$H, ' + condBase + ', Raw_Laps!$Q$2:$Q, "VALID", Raw_Laps!$H$2:$H, ">0"), "")',
        '=IFERROR(STDEV.S(' + filterValid + '), 0)',
        '=IFERROR(INDEX(' + filterValid + ', 1) - $I' + rNum + ', 0)',
        '=IFERROR(MAXIFS(Raw_Laps!$M$2:$M, ' + condBase + '), "")',
        '=IFERROR(MAXIFS(Raw_Laps!$N$2:$N, ' + condBase + '), "")'
      ]);
    }
    stints.getRange(2, 1, sRows.length, STINT_HEADERS.length).setValues(sRows);
    stints.getRange(2, 7, sRows.length, 2).setNumberFormat('0');
    stints.getRange(2, 9, sRows.length, 1).setNumberFormat('0.000');
    stints.getRange(2, 11, sRows.length, 3).setNumberFormat('0.000');
    stints.getRange(2, 14, sRows.length, 1).setNumberFormat('0.0');
    stints.getRange(2, 15, sRows.length, 1).setNumberFormat('#,##0');
  }
}

function clearBodyRows_(sheet, colCount) {
  const maxRows = sheet.getLastRow();
  if (maxRows > 1) {
    sheet.getRange(2, 1, maxRows - 1, colCount).clearContent();
  }
}

function jsonResponse_(obj) {
  return ContentService
    .createTextOutput(JSON.stringify(obj))
    .setMimeType(ContentService.MimeType.JSON);
}

function toNum_(v, fallback) {
  const n = Number(v);
  return isFinite(n) ? n : fallback;
}

function toInt_(v, fallback) {
  const n = parseInt(v, 10);
  return isFinite(n) ? n : fallback;
}

function round1_(n) { return Math.round(n * 10) / 10; }
function round2_(n) { return Math.round(n * 100) / 100; }
function round3_(n) { return Math.round(n * 1000) / 1000; }

function formatLapSec_(sec) {
  if (!isFinite(sec) || sec <= 0) return '--:--.---';
  const totalMs = Math.round(sec * 1000);
  const mins = Math.floor(totalMs / 60000);
  const remSec = Math.floor((totalMs % 60000) / 1000);
  const ms = totalMs % 1000;
  return mins + ':' + String(remSec).padStart(2, '0') + '.' + String(ms).padStart(3, '0');
}
