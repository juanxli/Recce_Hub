/* RECCE-HUD Shared Built-In Track Catalog Helpers
 * Used by Analyzer (usb_data_parser.html) and Track Viewer (track-map-viewer.html).
 */
(function (global) {
  'use strict';

  const FILTER_KEYS = ['ALL', 'SPAIN', 'FIA', 'IMSA', 'WEC'];

  function matchSeriesFilter(track, filterKey) {
    if (!filterKey || filterKey === 'ALL') return true;
    return String((track && track.series) || '').toUpperCase().includes(String(filterKey).toUpperCase());
  }

  function filterTracks(tracks, filterKey, query) {
    const q = String(query || '').trim().toLowerCase();
    return (tracks || []).filter((t) => {
      if (!matchSeriesFilter(t, filterKey)) return false;
      if (!q) return true;
      const name = String(t.name || '').toLowerCase();
      const id = String(t.id || '').toLowerCase();
      return name.includes(q) || id.includes(q);
    });
  }

  function findTrackById(tracks, id) {
    return (tracks || []).find((t) => t && t.id === id) || null;
  }

  function groupBuiltinTracks(tracks) {
    const list = tracks || [];
    const grpCounts = new Map();
    list.forEach((bt) => {
      const gk = String((bt && bt.group) || '').trim().toUpperCase();
      if (gk) grpCounts.set(gk, (grpCounts.get(gk) || 0) + 1);
    });

    const emittedGrps = new Set();
    const groups = [];
    list.forEach((bt) => {
      const gk = String((bt && bt.group) || '').trim().toUpperCase();
      if (gk && (grpCounts.get(gk) || 0) >= 2 && !emittedGrps.has(gk)) {
        emittedGrps.add(gk);
        const members = [];
        list.forEach((m, idx) => {
          if (String((m && m.group) || '').trim().toUpperCase() === gk) {
            members.push({ track: m, idx });
          }
        });
        groups.push({ key: gk, label: bt.group, members });
      }
    });

    const standalone = [];
    list.forEach((bt, idx) => {
      const gk = String((bt && bt.group) || '').trim().toUpperCase();
      if (!gk || (grpCounts.get(gk) || 0) < 2) {
        standalone.push({ track: bt, idx });
      }
    });

    return { groups, standalone };
  }

  function populateBuiltinTrackOptgroups(selectEl, tracks) {
    const { groups, standalone } = groupBuiltinTracks(tracks);
    groups.forEach((grp) => {
      const ogGrp = document.createElement('optgroup');
      ogGrp.label = `Track Group: ${grp.label} (${grp.members.length} layouts)`;
      grp.members.forEach(({ track: m, idx }) => {
        const o = document.createElement('option');
        o.value = `builtin:${idx}`;
        o.textContent = `${m.layout || m.name} · ${Number(m.length_km).toFixed(3)} km${m.pit_path && m.pit_path.length ? ' · PIT' : ''}`;
        ogGrp.appendChild(o);
      });
      selectEl.appendChild(ogGrp);
    });

    const ogStandalone = document.createElement('optgroup');
    ogStandalone.label = `Built-in Circuits — Closed Loop (${standalone.length})`;
    standalone.forEach(({ track: bt, idx }) => {
      const o = document.createElement('option');
      o.value = `builtin:${idx}`;
      o.textContent = `${bt.name} · ${bt.length_km} km${bt.pit_path && bt.pit_path.length ? ' · PIT' : ''}`;
      ogStandalone.appendChild(o);
    });
    selectEl.appendChild(ogStandalone);
  }

  global.RecceTracksLoader = Object.freeze({
    FILTER_KEYS,
    matchSeriesFilter,
    filterTracks,
    findTrackById,
    groupBuiltinTracks,
    populateBuiltinTrackOptgroups
  });
})(typeof window !== 'undefined' ? window : globalThis);
