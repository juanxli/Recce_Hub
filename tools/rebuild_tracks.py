#!/usr/bin/env python3
"""
Rebuild all 64 circuit layouts in firmware/data/tracks/, Android tracks_index.json,
track-map-viewer.html, and recce-module.html with:
  1. High-resolution real-world centerlines (f1-circuits GeoJSON + OpenStreetMap v0.6).
  2. Dynamic curvature-adaptive Ramer-Douglas-Peucker simplification in local meters
     (dense vertices through corners/chicanes, minimal points on straights).
  3. Exact on-track Start/Finish (sf) and Sector 1 / Sector 2 gates aligned with forward
     racing direction and valid non-cumulative target_sec timings.
"""

import glob
import json
import math
import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TRACKS_DIR = os.path.join(ROOT, "shared", "tracks")
FIRMWARE_TRACKS_DIR = os.path.join(ROOT, "firmware", "data", "tracks")
ANDROID_INDEX = os.path.join(ROOT, "android-companion", "app", "src", "main", "assets", "tracks", "tracks_index.json")
VIEWER_HTML = os.path.join(ROOT, "track-map-viewer.html")
SIM_HTML = os.path.join(ROOT, "recce-module.html")
CACHE_DIR = os.environ.get("RECCE_OSM_CACHE_DIR", os.path.join(ROOT, ".cache", "osm_cache"))

MAX_SHAPE_PTS = 440  # Firmware buffer is 512 (PSRAM); keep comfortable headroom
MAX_PIT_PTS = 64     # Firmware pit buffer is 96 (PSRAM)
USB_PARSER_HTML = os.path.join(ROOT, "usb_data_parser.html")
ANDROID_PARSER_HTML = os.path.join(ROOT, "android-companion", "app", "src", "main", "assets", "analyzer", "usb_data_parser.html")

STREET_CIRCUITS = {
    "fia_monaco.json", "fia_baku.json", "fia_lasvegas.json", "fia_miami.json",
    "fia_jeddah.json", "fia_singapore.json", "imsa_longbeach.json", "imsa_detroit.json",
    "fia_melbourne.json", "fia_montreal.json",
}
CLUB_CIRCUITS = {
    "es_kotarr.json", "es_calafat.json", "es_guadix.json", "es_albacete.json",
    "es_cartagena.json", "es_navarra.json", "es_jarama.json", "es_valencia.json",
    "es_castelloli.json", "es_monteblanco.json",
    "es_tordesillas_full.json", "es_tordesillas_full_rev.json",
    "es_tordesillas_rental.json", "es_tordesillas_rental_rev.json",
    "es_tordesillas_club.json", "es_tordesillas_mini.json",
    "es_fk1_full.json", "es_fk1_full_rev.json",
    "es_fk1_gp.json", "es_fk1_gp_rev.json",
    "es_fk1_south.json", "es_fk1_fast.json",
    "es_fk1_short.json", "es_fk1_kart.json",
}

EXPLICIT_RELATIONS = {
    "wec_lemans.json": ("wec_lemans.osm.json", 2126739),
    "fia_nordschleife.json": ("fia_nordschleife.osm.json", 38566),
    "imsa_detroit.json": ("imsa_detroit.rel.osm.json", 17665938),
    "imsa_longbeach.json": ("imsa_longbeach.osm.json", 18052024),
    "es_jarama.json": ("es_jarama.osm.json", 21391190),
    "fia_brandshatch.json": ("fia_brandshatch.osm.json", 7218462),
    "imsa_vir.json": ("imsa_vir.osm.json", 18051869),
    "es_calafat.json": ("es_calafat.osm.json", 14488929),
}

# Corrected Start/Finish pit-straight coordinates & approximate racing headings where legacy data was wrong
SF_OVERRIDES = {
    "wec_lemans.json": {"lat": 47.95005, "lon": 0.20755, "heading": 1.7},
    "es_jarama.json": {"lat": 40.61640, "lon": -3.58380, "heading": 158.0},
    "imsa_roadatlanta.json": {"lat": 34.15010, "lon": -83.81430, "heading": 115.0},
    "imsa_detroit.json": {"lat": 42.330946, "lon": -83.035524, "heading": 60.0},
    "wec_fuji.json": {"lat": 35.37120, "lon": 138.92880, "heading": 39.8},
    "es_guadix.json": {"lat": 37.40080, "lon": -3.07360, "heading": 222.0},
    "es_calafat.json": {"lat": 40.93177, "lon": 0.84210, "heading": 300.0},
    "es_monteblanco.json": {"lat": 37.35960, "lon": -6.56774, "heading": 6.0},
}

# Direction hints where heading was previously ambiguous or inverted
DIRECTION_OVERRIDES = {
    "wec_lemans.json": "CW",
    "es_jarama.json": "CW",
    "imsa_roadatlanta.json": "CW",
    "imsa_detroit.json": "CCW",
    "fia_nordschleife.json": "CW",
    "wec_fuji.json": "CW",
}

# Explicit official/balanced Le Mans sector splits:
# S1 = exit of 1st Mulsanne Chicane (~33% dist, ~72s), S2 = Mulsanne->Indianapolis straight (~67% dist, ~74s)
EXPLICIT_SECTORS = {
    "wec_lemans.json": [
        {"lat": 47.94200, "lon": 0.23470, "target_sec": 72.0},
        {"lat": 47.91750, "lon": 0.22750, "target_sec": 74.0},
    ],
}


def hav(a, b):
    r = 6371000.0
    p1, p2 = math.radians(a[0]), math.radians(b[0])
    dp = math.radians(b[0] - a[0])
    dl = math.radians(b[1] - a[1])
    x = math.sin(dp / 2) ** 2 + math.cos(p1) * math.cos(p2) * math.sin(dl / 2) ** 2
    return 2 * r * math.asin(min(1.0, math.sqrt(x)))


def brng(a, b):
    p1, p2 = math.radians(a[0]), math.radians(b[0])
    dl = math.radians(b[1] - a[1])
    y = math.sin(dl) * math.cos(p2)
    x = math.cos(p1) * math.sin(p2) - math.sin(p1) * math.cos(p2) * math.cos(dl)
    return (math.degrees(math.atan2(y, x)) + 360.0) % 360.0


def ang_diff(a, b):
    return abs((a - b + 180.0) % 360.0 - 180.0)


def poly_len(pts):
    return sum(hav(pts[i], pts[(i + 1) % len(pts)]) for i in range(len(pts)))


def signed_area(pts):
    area = 0.0
    for i in range(len(pts)):
        a, b = pts[i], pts[(i + 1) % len(pts)]
        area += a[1] * b[0] - b[1] * a[0]
    return area


def dedupe_consecutive(pts, min_m=0.5):
    if not pts:
        return pts
    out = [pts[0]]
    for p in pts[1:]:
        if hav(out[-1], p) >= min_m:
            out.append(p)
    if len(out) > 2 and hav(out[-1], out[0]) < min_m:
        out.pop()
    return out


def project_point_on_loop(lat, lon, pts):
    cum = [0.0]
    for i in range(len(pts)):
        cum.append(cum[-1] + hav(pts[i], pts[(i + 1) % len(pts)]))
    tot = cum[-1] or 1.0
    cosl = math.cos(math.radians(lat))
    best = (1e12, 0, 0.0, pts[0][0], pts[0][1], 0.0)
    for i in range(len(pts)):
        a = pts[i]
        b = pts[(i + 1) % len(pts)]
        ax, ay = (a[1] - lon) * 111320.0 * cosl, (a[0] - lat) * 111320.0
        bx, by = (b[1] - lon) * 111320.0 * cosl, (b[0] - lat) * 111320.0
        dx, dy = bx - ax, by - ay
        l2 = dx * dx + dy * dy
        t = 0.0 if l2 < 1e-9 else max(0.0, min(1.0, -(ax * dx + ay * dy) / l2))
        px_m = ax + t * dx
        py_m = ay + t * dy
        d = math.hypot(px_m, py_m)
        if d < best[0]:
            plat = a[0] + t * (b[0] - a[0])
            plon = a[1] + t * (b[1] - a[1])
            s_m = cum[i] + t * (cum[i + 1] - cum[i])
            best = (d, i, t, plat, plon, s_m / tot)
    return best  # (dist_m, seg_idx, t, snap_lat, snap_lon, frac)


def tangent_heading_at_frac(pts, frac, window_m=15.0):
    cum = [0.0]
    for i in range(len(pts)):
        cum.append(cum[-1] + hav(pts[i], pts[(i + 1) % len(pts)]))
    tot = cum[-1] or 1.0

    def sample_at_s(s):
        s = s % tot
        for i in range(len(pts)):
            if cum[i + 1] >= s - 1e-6:
                seg_l = max(1e-6, cum[i + 1] - cum[i])
                t = max(0.0, min(1.0, (s - cum[i]) / seg_l))
                a, b = pts[i], pts[(i + 1) % len(pts)]
                return (a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1]))
        return pts[0]

    s0 = (frac % 1.0) * tot
    p_back = sample_at_s(s0 - window_m)
    p_fwd = sample_at_s(s0 + window_m)
    if hav(p_back, p_fwd) < 1.0:
        return brng(pts[0], pts[1])
    return brng(p_back, p_fwd)


def insert_point_into_loop(pts, lat, lon, tol_m=1.5):
    d, seg_i, t, slat, slon, _ = project_point_on_loop(lat, lon, pts)
    a = pts[seg_i]
    b = pts[(seg_i + 1) % len(pts)]
    if hav(a, (slat, slon)) <= tol_m:
        return seg_i
    if hav(b, (slat, slon)) <= tol_m:
        return (seg_i + 1) % len(pts)
    pts.insert(seg_i + 1, (slat, slon))
    return seg_i + 1


def stitch_way_chains(ways_list, nodes, target_km, split_junctions=False):
    chains = [list(w) for w in ways_list if len(w) >= 2]
    if not chains:
        return []
    if split_junctions:
        nc = {}
        for w in chains:
            for nid in w:
                nc[nid] = nc.get(nid, 0) + 1
        segs = []
        for w in chains:
            cur = [w[0]]
            for nid in w[1:]:
                cur.append(nid)
                if nc.get(nid, 0) > 1 and len(cur) >= 2:
                    segs.append(cur)
                    cur = [nid]
            if len(cur) >= 2:
                segs.append(cur)
        chains = segs

    # First merge obvious degree-2 endpoints
    merged = True
    while merged:
        merged = False
        deg = {}
        for c in chains:
            if c[0] != c[-1]:
                deg[c[0]] = deg.get(c[0], 0) + 1
                deg[c[-1]] = deg.get(c[-1], 0) + 1
        for i in range(len(chains)):
            if chains[i][0] == chains[i][-1]:
                continue
            end = chains[i][-1]
            if deg.get(end, 0) == 2:
                for k in range(len(chains)):
                    if k == i:
                        continue
                    if chains[k][0] == end:
                        chains[i] = chains[i] + chains[k][1:]
                        chains.pop(k)
                        merged = True
                        break
                    if chains[k][-1] == end:
                        chains[i] = chains[i] + list(reversed(chains[k]))[1:]
                        chains.pop(k)
                        merged = True
                        break
            if merged:
                break
            start = chains[i][0]
            if deg.get(start, 0) == 2:
                for k in range(len(chains)):
                    if k == i:
                        continue
                    if chains[k][-1] == start:
                        chains[i] = chains[k][:-1] + chains[i]
                        chains.pop(k)
                        merged = True
                        break
                    if chains[k][0] == start:
                        chains[i] = list(reversed(chains[k]))[:-1] + chains[i]
                        chains.pop(k)
                        merged = True
                        break
            if merged:
                break

    loops = []
    rem = []
    for c in chains:
        if c[0] == c[-1] and len(c) >= 4:
            loops.append([nodes[n] for n in c[:-1] if n in nodes])
        elif hav(nodes[c[0]], nodes[c[-1]]) <= 35.0 and len(c) >= 8:
            loops.append([nodes[n] for n in c if n in nodes])
        else:
            rem.append(c)

    if rem:
        adj = {}
        for idx, c in enumerate(rem):
            adj.setdefault(c[0], []).append((idx, c[-1], c[1:]))
            adj.setdefault(c[-1], []).append((idx, c[0], list(reversed(c))[1:]))

        def dfs(curr, start, used, path_nodes, depth):
            if len(loops) > 120:
                return
            if depth > 0 and curr == start:
                pts = [nodes[n] for n in path_nodes[:-1] if n in nodes]
                if len(pts) >= 4:
                    loops.append(pts)
                return
            if depth >= 48:
                return
            for eidx, nxt, seg in adj.get(curr, []):
                if eidx in used:
                    continue
                if nxt in path_nodes[1:] and nxt != start:
                    continue
                used.add(eidx)
                dfs(nxt, start, used, path_nodes + seg, depth + 1)
                used.remove(eidx)

        for s in list(adj.keys()):
            dfs(s, s, set(), [s], 0)

    # Deduplicate loops by length + count
    uniq = []
    seen = set()
    for lp in loops:
        pts = dedupe_consecutive(lp, 0.5)
        if len(pts) < 8:
            continue
        sig = (len(pts), round(poly_len(pts), 0))
        if sig not in seen:
            seen.add(sig)
            uniq.append(pts)
    uniq.sort(key=lambda pts: abs(poly_len(pts) / 1000.0 - target_km))
    return uniq


def load_f1_circuits():
    path = os.path.join(CACHE_DIR, "f1-circuits.geojson")
    feats = json.load(open(path, encoding="utf-8"))["features"]
    out = []
    for f in feats:
        coords = f["geometry"]["coordinates"]
        if f["geometry"]["type"] == "MultiLineString":
            coords = [c for seg in coords for c in seg]
        pts = dedupe_consecutive([(c[1], c[0]) for c in coords], 0.5)
        clat = sum(p[0] for p in pts) / len(pts)
        clon = sum(p[1] for p in pts) / len(pts)
        out.append((f["properties"].get("Name", ""), clat, clon, pts, poly_len(pts) / 1000.0))
    return out


def source_raw_loop(bn, orig_json, f1_tracks):
    pts_old = orig_json.get("path", [])
    sf = orig_json["sf"]
    clat = sum(p[0] for p in pts_old) / len(pts_old) if pts_old else sf["lat"]
    clon = sum(p[1] for p in pts_old) / len(pts_old) if pts_old else sf["lon"]
    target_km = orig_json["length_km"]

    # 1. Check explicit OSM relations first
    if bn in EXPLICIT_RELATIONS:
        cname, rel_id = EXPLICIT_RELATIONS[bn]
        d = json.load(open(os.path.join(CACHE_DIR, cname), encoding="utf-8"))
        nodes = {e["id"]: (e["lat"], e["lon"]) for e in d["elements"] if e["type"] == "node"}
        ways = {e["id"]: e for e in d["elements"] if e["type"] == "way"}
        rel = [e for e in d["elements"] if e["type"] == "relation" and e["id"] == rel_id][0]
        wlist = [
            ways[m["ref"]]["nodes"]
            for m in rel.get("members", [])
            if m["type"] == "way"
            and m["ref"] in ways
            and m.get("role", "") in ("", "forward", "backward", "main", "track")
        ]
        loops = stitch_way_chains(wlist, nodes, target_km, split_junctions=False)
        if not loops:
            loops = stitch_way_chains(wlist, nodes, target_km, split_junctions=True)
        if loops:
            return loops[0], f"OSM_REL:{rel_id}"

    # 2. Match bacinger/f1-circuits GeoJSON
    for name, fc_lat, fc_lon, fpts, fkm in f1_tracks:
        if hav((clat, clon), (fc_lat, fc_lon)) < 3500.0 and abs(fkm - target_km) / target_km < 0.08:
            return list(fpts), f"F1_GEOJSON:{name}"

    # 3. OSM highway=raceway bbox map cache
    osm_path = os.path.join(CACHE_DIR, bn.replace(".json", ".osm.json"))
    if os.path.exists(osm_path):
        d = json.load(open(osm_path, encoding="utf-8"))
        nodes = {e["id"]: (e["lat"], e["lon"]) for e in d["elements"] if e["type"] == "node"}
        ways = {e["id"]: e for e in d["elements"] if e["type"] == "way"}
        rw_ways = []
        for w in ways.values():
            t = w.get("tags", {})
            if t.get("highway") == "raceway":
                rw = t.get("raceway", "")
                nm = t.get("name", "").lower()
                if rw in ("pit_lane", "service") or "pit" in nm or "kart" in nm or "flat track" in nm:
                    continue
                rw_ways.append(w["nodes"])
        loops = stitch_way_chains(rw_ways, nodes, target_km, split_junctions=False)
        if not loops or abs(poly_len(loops[0]) / 1000.0 - target_km) / target_km > 0.04:
            jloops = stitch_way_chains(rw_ways, nodes, target_km, split_junctions=True)
            if jloops and (not loops or abs(poly_len(jloops[0]) / 1000.0 - target_km) < abs(poly_len(loops[0]) / 1000.0 - target_km)):
                loops = jloops
        if loops:
            best_km = poly_len(loops[0]) / 1000.0
            if abs(best_km - target_km) / target_km < 0.25:
                return loops[0], f"OSM_WAYS"

    # 4. Fallback to cleaned existing path
    return [(p[0], p[1]) for p in pts_old], "EXISTING_PATH"


def perp_dist_m(p, a, b, cosl):
    ax, ay = (a[1] - p[1]) * 111320.0 * cosl, (a[0] - p[0]) * 111320.0
    bx, by = (b[1] - p[1]) * 111320.0 * cosl, (b[0] - p[0]) * 111320.0
    dx, dy = bx - ax, by - ay
    l2 = dx * dx + dy * dy
    if l2 < 1e-6:
        return math.hypot(ax, ay)
    t = max(0.0, min(1.0, -(ax * dx + ay * dy) / l2))
    return math.hypot(ax + t * dx, ay + t * dy)


def rdp_simplify_pinned(pts, eps_m, pinned_indices):
    n = len(pts)
    cosl = math.cos(math.radians(sum(p[0] for p in pts) / n))
    keep = [False] * n
    keep[0] = keep[-1] = True
    for idx in pinned_indices:
        if 0 <= idx < n:
            keep[idx] = True

    def rdp_span(s, e):
        stack = [(s, e)]
        while stack:
            a, b = stack.pop()
            if b <= a + 1:
                continue
            max_d = -1.0
            max_i = a
            for i in range(a + 1, b):
                d = perp_dist_m(pts[i], pts[a], pts[b], cosl)
                if d > max_d:
                    max_d = d
                    max_i = i
            if max_d > eps_m:
                keep[max_i] = True
                stack.append((a, max_i))
                stack.append((max_i, b))

    cuts = sorted(set([0, n - 1] + [i for i in pinned_indices if 0 <= i < n]))
    for i in range(len(cuts) - 1):
        rdp_span(cuts[i], cuts[i + 1])

    return [pts[i] for i, k in enumerate(keep) if k]


def stitch_open_chains(ways_list, nodes):
    chains = [list(w) for w in ways_list if len(w) >= 2]
    if not chains:
        return []
    merged = True
    while merged:
        merged = False
        for i in range(len(chains)):
            if chains[i][0] == chains[i][-1]:
                continue
            end = chains[i][-1]
            start = chains[i][0]
            for k in range(len(chains)):
                if k == i:
                    continue
                if chains[k][0] == end:
                    chains[i] = chains[i] + chains[k][1:]
                    chains.pop(k)
                    merged = True
                    break
                if chains[k][-1] == end:
                    chains[i] = chains[i] + list(reversed(chains[k]))[1:]
                    chains.pop(k)
                    merged = True
                    break
                if chains[k][-1] == start:
                    chains[i] = chains[k][:-1] + chains[i]
                    chains.pop(k)
                    merged = True
                    break
                if chains[k][0] == start:
                    chains[i] = list(reversed(chains[k]))[:-1] + chains[i]
                    chains.pop(k)
                    merged = True
                    break
            if merged:
                break
    out = []
    for c in chains:
        pts = dedupe_consecutive([nodes[n] for n in c if n in nodes], 1.0)
        if len(pts) >= 2:
            out.append(pts)
    return out


def open_poly_len(pts):
    return sum(hav(pts[i], pts[i + 1]) for i in range(len(pts) - 1))


def min_dist_to_loop_m(lat, lon, loop_pts):
    return project_point_on_loop(lat, lon, loop_pts)[0]


def sample_open_at_s(pts, s_m):
    cum = [0.0]
    for i in range(len(pts) - 1):
        cum.append(cum[-1] + hav(pts[i], pts[i + 1]))
    tot = cum[-1] or 1.0
    s = max(0.0, min(tot, s_m))
    for i in range(len(pts) - 1):
        if cum[i + 1] >= s - 1e-6:
            seg = max(1e-6, cum[i + 1] - cum[i])
            t = max(0.0, min(1.0, (s - cum[i]) / seg))
            lat = pts[i][0] + t * (pts[i + 1][0] - pts[i][0])
            lon = pts[i][1] + t * (pts[i + 1][1] - pts[i][1])
            hdg = brng(pts[i], pts[i + 1])
            return lat, lon, hdg
    return pts[-1][0], pts[-1][1], brng(pts[-2], pts[-1])


def extract_pit_lane(bn, ded_path, sf_obj):
    osm_path = os.path.join(CACHE_DIR, bn.replace(".json", ".osm.json"))
    if not os.path.exists(osm_path):
        return None
    d = json.load(open(osm_path, encoding="utf-8"))
    nodes = {e["id"]: (e["lat"], e["lon"]) for e in d.get("elements", []) if e["type"] == "node"}
    ways = [e for e in d.get("elements", []) if e["type"] == "way" and len(e.get("nodes", [])) >= 2]
    track_ll = [(p[0], p[1]) for p in ded_path]
    sf_pt = (sf_obj["lat"], sf_obj["lon"])

    explicit_ways = []
    service_ways = []
    for w in ways:
        t = w.get("tags", {})
        hw = t.get("highway", "")
        rw = t.get("raceway", "")
        svc = t.get("service", "")
        nm = t.get("name", "").lower()
        if "disused" in nm or "old " in nm or "kart" in nm or t.get("area") == "yes":
            continue
        if rw == "pit_lane" or svc == "pit_lane" or ("pit" in nm and hw in ("raceway", "service")):
            explicit_ways.append(w["nodes"])
        elif hw in ("service", "raceway") and not nm:
            # Unlabeled parallel service/raceway near SF
            wpts = [nodes[n] for n in w["nodes"] if n in nodes]
            if wpts and min(hav(p, sf_pt) for p in wpts) <= 180.0:
                service_ways.append(w["nodes"])

    def score_chains(chains, is_explicit=False):
        best = None
        best_score = 1e9
        for pts in chains:
            L = open_poly_len(pts)
            if L < 80.0 or L > 1800.0:
                continue
            d_sf = min(hav(p, sf_pt) for p in pts)
            if not is_explicit and d_sf > 130.0:
                continue
            dists = [min_dist_to_loop_m(p[0], p[1], track_ll) for p in pts]
            med_d = sorted(dists)[len(dists) // 2]
            if med_d < (4.5 if is_explicit else 6.5) or med_d > 110.0:
                continue
            # Compare pit midpoint tangent against nearest track segment tangent
            mid_pt = pts[len(pts) // 2]
            _, seg_i, _, _, _, mid_frac = project_point_on_loop(mid_pt[0], mid_pt[1], track_ll)
            local_trk_hdg = tangent_heading_at_frac(track_ll, mid_frac, 15.0)
            mi = len(pts) // 2
            a = pts[max(0, mi - 1)]
            b = pts[min(len(pts) - 1, mi + 1)]
            h_pit = brng(a, b) if hav(a, b) > 1.0 else brng(pts[0], pts[-1])
            ad_fwd = ang_diff(h_pit, local_trk_hdg)
            ad_rev = ang_diff((h_pit + 180.0) % 360.0, local_trk_hdg)
            if not is_explicit and min(ad_fwd, ad_rev) > 48.0:
                continue
            sc = (d_sf * (0.2 if is_explicit else 1.0)) + med_d * 0.5 + min(ad_fwd, ad_rev) * 0.6
            if sc < best_score:
                best_score = sc
                oriented = list(reversed(pts)) if ad_rev < ad_fwd else list(pts)
                best = oriented
        return best

    chosen = score_chains(stitch_open_chains(explicit_ways, nodes), is_explicit=True)
    src_kind = "OSM_EXPLICIT"
    if chosen is None and service_ways:
        chosen = score_chains(stitch_open_chains(service_ways, nodes), is_explicit=False)
        src_kind = "OSM_SVC"
    if chosen is None:
        return None

    simp = rdp_simplify_pinned(chosen, 1.5, [])
    if len(simp) > MAX_PIT_PTS:
        step = max(2, len(simp) // (MAX_PIT_PTS - 1))
        simp = simp[::step]
        if simp[-1] != chosen[-1]:
            simp.append(chosen[-1])
    pit_path = [[round(p[0], 5), round(p[1], 5)] for p in simp]
    tot_p = open_poly_len(simp)
    if tot_p < 90.0:
        return None

    # Pick pit_in near entry (>=6m clearance from main track if possible) and pit_out near exit
    s_in = 16.0
    while s_in < min(tot_p * 0.35, 110.0):
        lat, lon, _ = sample_open_at_s(simp, s_in)
        if min_dist_to_loop_m(lat, lon, track_ll) >= 6.5:
            break
        s_in += 10.0
    s_out = tot_p - 16.0
    while s_out > max(tot_p * 0.65, tot_p - 110.0):
        lat, lon, _ = sample_open_at_s(simp, s_out)
        if min_dist_to_loop_m(lat, lon, track_ll) >= 6.5:
            break
        s_out -= 10.0
    if s_out - s_in < 55.0:
        return None
    in_lat, in_lon, in_hdg = sample_open_at_s(simp, s_in)
    out_lat, out_lon, out_hdg = sample_open_at_s(simp, s_out)
    return {
        "pit_path": pit_path,
        "pit_in": {"lat": round(in_lat, 6), "lon": round(in_lon, 6), "heading": round(in_hdg, 1), "half_width_m": 10},
        "pit_out": {"lat": round(out_lat, 6), "lon": round(out_lon, 6), "heading": round(out_hdg, 1), "half_width_m": 10},
        "pit_speed_kph": 60,
        "_src": src_kind,
    }


def extract_road_edges(bn, ded_path, orig):
    if bn == "fia_nordschleife.json":
        base_hw = 4.8
    elif bn in STREET_CIRCUITS:
        base_hw = 5.8
    elif bn in CLUB_CIRCUITS:
        base_hw = 5.8
    else:
        base_hw = 6.8

    n = len(ded_path)
    cosl = math.cos(math.radians(ded_path[0][0]))
    wL_arr = [base_hw] * n
    wR_arr = [base_hw] * n

    osm_path = os.path.join(CACHE_DIR, bn.replace(".json", ".osm.json"))
    area_segs = []
    width_ways = []
    if os.path.exists(osm_path):
        d = json.load(open(osm_path, encoding="utf-8"))
        nodes = {e["id"]: (e["lat"], e["lon"]) for e in d.get("elements", []) if e["type"] == "node"}
        for e in d.get("elements", []):
            if e["type"] != "way" or len(e.get("nodes", [])) < 2:
                continue
            t = e.get("tags", {})
            if t.get("area:highway") in ("raceway", "yes") or (t.get("area") == "yes" and t.get("highway") == "raceway"):
                pts = [nodes[nid] for nid in e["nodes"] if nid in nodes]
                for i in range(len(pts) - 1):
                    area_segs.append((pts[i], pts[i + 1]))
            elif t.get("highway") == "raceway":
                w_m = None
                if "width" in t:
                    m = re.match(r"^\s*([0-9]+(?:\.[0-9]+)?)", str(t["width"]))
                    if m:
                        w_m = float(m.group(1))
                elif "lanes" in t and str(t["lanes"]).isdigit():
                    w_m = int(t["lanes"]) * 3.5
                if w_m and 6.0 <= w_m <= 28.0:
                    pts = [nodes[nid] for nid in e["nodes"] if nid in nodes]
                    if len(pts) >= 2:
                        width_ways.append((pts, w_m * 0.5))

    area_hits = 0
    width_hits = 0
    for i in range(n):
        prev_p = ded_path[(i - 1 + n) % n]
        curr_p = ded_path[i]
        next_p = ded_path[(i + 1) % n]
        vx = (next_p[1] - prev_p[1]) * 111320.0 * cosl
        vy = (next_p[0] - prev_p[0]) * 110540.0
        vlen = math.hypot(vx, vy) or 1.0
        rx, ry = vy / vlen, -vx / vlen  # Right unit normal in ENU meters

        wl, wr = base_hw, base_hw
        # Boost slightly along main pit straight (+/-120m from SF at i=0)
        if i <= 3 or i >= n - 2:
            wl = max(wl, min(8.0, base_hw + 0.8))
            wr = max(wr, min(8.0, base_hw + 0.8))

        if width_ways:
            best_wd = 22.0
            best_whw = None
            for wpts, hw in width_ways:
                for wp in wpts:
                    dx = (wp[1] - curr_p[1]) * 111320.0 * cosl
                    dy = (wp[0] - curr_p[0]) * 110540.0
                    dist = math.hypot(dx, dy)
                    if dist < best_wd:
                        best_wd = dist
                        best_whw = hw
            if best_whw is not None:
                wl = wr = best_whw
                width_hits += 1

        if area_segs:
            best_l, best_r = None, None
            for a, b in area_segs:
                # Ray P(s) = curr + s*(rx,ry) vs segment AB in local ENU meters centered at curr
                ax, ay = (a[1] - curr_p[1]) * 111320.0 * cosl, (a[0] - curr_p[0]) * 110540.0
                bx, by = (b[1] - curr_p[1]) * 111320.0 * cosl, (b[0] - curr_p[0]) * 110540.0
                if max(abs(ax), abs(bx)) > 26.0 or max(abs(ay), abs(by)) > 26.0:
                    continue
                sx, sy = bx - ax, by - ay
                denom = rx * (-sy) - ry * (-sx)
                if abs(denom) < 1e-5:
                    continue
                s = (ax * (-sy) - ay * (-sx)) / denom
                u = (rx * ay - ry * ax) / denom
                if 0.0 <= u <= 1.0:
                    if 3.2 <= s <= 15.5 and (best_r is None or s < best_r):
                        best_r = s
                    elif -15.5 <= s <= -3.2 and (best_l is None or (-s) < best_l):
                        best_l = -s
            if best_l is not None:
                wl = best_l
            if best_r is not None:
                wr = best_r
            if best_l is not None or best_r is not None:
                area_hits += 1

        wL_arr[i] = max(4.0, min(16.0, wl))
        wR_arr[i] = max(4.0, min(16.0, wr))

    # 3-tap circular smooth so vertex edge transitions remain clean
    smL = [round(0.25 * wL_arr[(i - 1) % n] + 0.5 * wL_arr[i] + 0.25 * wL_arr[(i + 1) % n], 1) for i in range(n)]
    smR = [round(0.25 * wR_arr[(i - 1) % n] + 0.5 * wR_arr[i] + 0.25 * wR_arr[(i + 1) % n], 1) for i in range(n)]
    path_with_edges = [[ded_path[i][0], ded_path[i][1], smL[i], smR[i]] for i in range(n)]
    avg_width = round(sum(smL[i] + smR[i] for i in range(n)) / n, 1)
    edge_src = "OSM_AREA" if area_hits >= 5 else ("OSM_WIDTH" if width_hits >= 5 else "CLASS_DEF")
    return path_with_edges, avg_width, edge_src


def add_straight_midpoints(pts, max_seg_m=380.0):
    out = []
    n = len(pts)
    for i in range(n):
        a = pts[i]
        b = pts[(i + 1) % n]
        out.append(a)
        d = hav(a, b)
        if d > max_seg_m:
            steps = int(math.ceil(d / max_seg_m))
            for k in range(1, steps):
                t = k / float(steps)
                out.append((a[0] + t * (b[0] - a[0]), a[1] + t * (b[1] - a[1])))
    return out


def pick_best_sector_on_loop(pts, target_frac, search_half=0.055):
    n = len(pts)
    cum = [0.0]
    for i in range(n):
        cum.append(cum[-1] + hav(pts[i], pts[(i + 1) % n]))
    tot = cum[-1] or 1.0

    best_score = -1e9
    best_lat, best_lon, best_hdg, best_frac = pts[0][0], pts[0][1], 0.0, target_frac
    for step in range(41):
        frac = (target_frac - search_half) + (2.0 * search_half) * (step / 40.0)
        s_target = (frac % 1.0) * tot
        # sample interpolated point & local heading
        lat, lon = pts[0]
        for i in range(n):
            if cum[i + 1] >= s_target - 1e-6:
                seg_l = max(1e-6, cum[i + 1] - cum[i])
                t = max(0.0, min(1.0, (s_target - cum[i]) / seg_l))
                a, b = pts[i], pts[(i + 1) % n]
                lat = a[0] + t * (b[0] - a[0])
                lon = a[1] + t * (b[1] - a[1])
                break
        h_fwd = tangent_heading_at_frac(pts, frac + 18.0 / tot, 12.0)
        h_bwd = tangent_heading_at_frac(pts, frac - 18.0 / tot, 12.0)
        curv = ang_diff(h_fwd, h_bwd)

        # Min distance to non-adjacent parts of loop (> 120m along track)
        min_other = 999.0
        for j in range(n):
            ds = abs((cum[j] - s_target + tot / 2.0) % tot - tot / 2.0)
            if ds > 120.0:
                d = hav((lat, lon), pts[j])
                if d < min_other:
                    min_other = d
        clearance = min(min_other, 120.0)
        straightness = max(0.0, 25.0 - curv)
        dist_pen = abs(frac - target_frac) * 180.0
        score = clearance * 1.5 + straightness * 2.0 - dist_pen
        if score > best_score:
            best_score = score
            best_lat, best_lon = lat, lon
            best_hdg = tangent_heading_at_frac(pts, frac, 15.0)
            best_frac = frac
    return best_lat, best_lon, best_hdg, best_frac


def sync_viewer_and_sim(built_tracks):
    # 1. Write android tracks_index.json
    index_arr = []
    for bn, obj in sorted(built_tracks):
        entry = {"file": bn}
        entry.update(obj)
        index_arr.append(entry)
    os.makedirs(os.path.dirname(ANDROID_INDEX), exist_ok=True)
    with open(ANDROID_INDEX, "w", encoding="utf-8") as f:
        json.dump(index_arr, f, separators=(",", ":"), ensure_ascii=False)
    print(f"Synced {ANDROID_INDEX} ({len(index_arr)} tracks, {os.path.getsize(ANDROID_INDEX)//1024} KB)")

    # 2. Sync track-map-viewer.html (embed full path & draw polyline!)
    with open(VIEWER_HTML, "r", encoding="utf-8") as f:
        vh = f.read()
    viewer_arr = []
    for bn, obj in sorted(built_tracks, key=lambda kv: kv[1]["name"]):
        vo = dict(obj)
        vo["_file"] = bn
        viewer_arr.append(vo)
    tracks_js = "const TRACKS = " + json.dumps(viewer_arr, separators=(",", ":"), ensure_ascii=False) + ";"
    vh_new, nsub = re.subn(r"const TRACKS = \[.*?\];", lambda _: tracks_js, vh, count=1, flags=re.S)
    assert nsub == 1, "Failed to replace const TRACKS in track-map-viewer.html"

    # Ensure track-map-viewer.html draws the polyline inside selectTrack(t)
    if "buildEdgePolys" not in vh_new:
        old_sel = "  const pts = [[t.sf.lat, t.sf.lon]];\n  drawGate(t.sf, \"#10b981\", \"S/F · \" + t.name);"
        new_sel = (
            "  const pts = [[t.sf.lat, t.sf.lon]];\n"
            "  if (Array.isArray(t.path) && t.path.length >= 3) {\n"
            "    const llPts = t.path.map(p => [p[0], p[1]]);\n"
            "    const loopPts = [...llPts, llPts[0]];\n"
            "    L.polyline(loopPts, { color: \"#09090b\", weight: 6, opacity: 0.85 }).addTo(gateGroup);\n"
            "    L.polyline(loopPts, { color: \"#38bdf8\", weight: 3, opacity: 0.95 }).addTo(gateGroup);\n"
            "    llPts.forEach(p => pts.push(p));\n"
            "  }\n"
            "  drawGate(t.sf, \"#10b981\", \"S/F · \" + t.name);"
        )
        if old_sel in vh_new:
            vh_new = vh_new.replace(old_sel, new_sel, 1)

    with open(VIEWER_HTML, "w", encoding="utf-8") as f:
        f.write(vh_new)
    print(f"Synced {VIEWER_HTML}")

    # Sync usb_data_parser.html + Android copy if BUILTIN_TRACKS marker is present
    for hp in (USB_PARSER_HTML, ANDROID_PARSER_HTML):
        if os.path.exists(hp):
            txt = open(hp, "r", encoding="utf-8").read()
            if "/*__BUILTIN_TRACKS_START__*/" in txt:
                repl = "/*__BUILTIN_TRACKS_START__*/" + json.dumps(viewer_arr, separators=(",", ":"), ensure_ascii=False) + "/*__BUILTIN_TRACKS_END__*/"
                txt_new, nh = re.subn(r"/\*__BUILTIN_TRACKS_START__\*/.*?/\*__BUILTIN_TRACKS_END__\*/", lambda _: repl, txt, count=1, flags=re.S)
                if nh == 1:
                    open(hp, "w", encoding="utf-8").write(txt_new)
                    print(f"Synced {hp} ({len(viewer_arr)} builtin tracks)")

    # 3. Sync recce-module.html gate metadata (preserves exact display order, updates sf/sectors/length_km)
    by_id = {obj["id"]: obj for _, obj in built_tracks}
    with open(SIM_HTML, "r", encoding="utf-8") as f:
        lines = f.readlines()
    updated = 0
    for idx, line in enumerate(lines):
        m = re.match(r'^(\s*)(\{"id":"([^"]+)",.*?\})(,?)\r?\n?$', line)
        if m and m.group(3) in by_id:
            indent, _, tid, comma = m.groups()
            src = by_id[tid]
            lite = {
                "id": src["id"],
                "name": src["name"],
            }
            if src.get("group"):
                lite["group"] = src["group"]
            if src.get("layout"):
                lite["layout"] = src["layout"]
            lite.update({
                "series": src["series"],
                "length_km": src["length_km"],
                "target_lap_sec": src["target_lap_sec"],
                "sf": src["sf"],
                "sectors": src["sectors"],
            })
            lines[idx] = f"{indent}{json.dumps(lite, separators=(',', ':'), ensure_ascii=False)}{comma}\n"
            updated += 1
    assert updated == len(built_tracks), f"Expected {len(built_tracks)} updated lines in recce-module.html, got {updated}"
    with open(SIM_HTML, "w", encoding="utf-8") as f:
        f.writelines(lines)
    print(f"Synced {SIM_HTML} ({updated} tracks updated)")


def main():
    f1_tracks = load_f1_circuits()
    built = []
    errors = []

    for fn in sorted(glob.glob(os.path.join(TRACKS_DIR, "*.json"))):
        bn = os.path.basename(fn)
        if bn == "free_track.json":
            continue
        orig = json.load(open(fn, encoding="utf-8"))
        raw_pts, src_tag = source_raw_loop(bn, orig, f1_tracks)
        raw_pts = dedupe_consecutive(raw_pts, 0.5)
        assert len(raw_pts) >= 12, f"{bn}: too few raw points"

        # Determine initial SF reference
        sf_ref = SF_OVERRIDES.get(bn, orig["sf"])
        d_sf, _, _, snap_lat, snap_lon, _ = project_point_on_loop(sf_ref["lat"], sf_ref["lon"], raw_pts)

        # Enforce forward racing direction
        area = signed_area(raw_pts)
        cur_dir = "CW" if area < 0 else "CCW"
        if bn in DIRECTION_OVERRIDES:
            if cur_dir != DIRECTION_OVERRIDES[bn]:
                raw_pts.reverse()
        else:
            # Orient to match existing SF heading at nearest point
            _, _, _, _, _, sf_frac0 = project_point_on_loop(sf_ref["lat"], sf_ref["lon"], raw_pts)
            h_fwd = tangent_heading_at_frac(raw_pts, sf_frac0, 18.0)
            h_rev = (h_fwd + 180.0) % 360.0
            if ang_diff(sf_ref["heading"], h_rev) < ang_diff(sf_ref["heading"], h_fwd):
                raw_pts.reverse()

        # Re-snap SF on oriented loop & insert exact vertex
        _, _, _, sf_lat, sf_lon, _ = project_point_on_loop(sf_ref["lat"], sf_ref["lon"], raw_pts)
        sf_idx = insert_point_into_loop(raw_pts, sf_lat, sf_lon, tol_m=1.2)
        raw_pts = raw_pts[sf_idx:] + raw_pts[:sf_idx]
        sf_hdg = round(tangent_heading_at_frac(raw_pts, 0.0, 15.0), 1)
        sf_obj = {
            "lat": round(raw_pts[0][0], 6),
            "lon": round(raw_pts[0][1], 6),
            "heading": sf_hdg,
            "half_width_m": int(orig["sf"].get("half_width_m", 16)),
        }

        # Pick/validate Sector 1 & Sector 2 on oriented loop
        tot_m = poly_len(raw_pts)
        tgt_lap = float(orig.get("target_lap_sec", 100.0))
        sec_specs = []
        if bn in EXPLICIT_SECTORS:
            for s_def in EXPLICIT_SECTORS[bn]:
                _, _, _, slat, slon, sfrac = project_point_on_loop(s_def["lat"], s_def["lon"], raw_pts)
                shdg = tangent_heading_at_frac(raw_pts, sfrac, 15.0)
                sec_specs.append((slat, slon, shdg, sfrac, s_def["target_sec"]))
        else:
            orig_secs = orig.get("sectors", [])
            valid_existing = []
            if len(orig_secs) == 2:
                f_prev = 0.0
                for k, os_g in enumerate(orig_secs):
                    sd, _, _, slat, slon, sfrac = project_point_on_loop(os_g["lat"], os_g["lon"], raw_pts)
                    if sd <= 20.0:
                        lo = 0.20 if k == 0 else 0.54
                        hi = 0.46 if k == 0 else 0.84
                        if lo <= sfrac <= hi and (k == 0 or sfrac - f_prev >= 0.22):
                            shdg = tangent_heading_at_frac(raw_pts, sfrac, 15.0)
                            valid_existing.append((slat, slon, shdg, sfrac))
                            f_prev = sfrac
            if len(valid_existing) == 2:
                f1, f2 = valid_existing[0][3], valid_existing[1][3]
                t1 = round(tgt_lap * f1, 1)
                t2 = round(tgt_lap * (f2 - f1), 1)
                sec_specs = [
                    (*valid_existing[0], t1),
                    (*valid_existing[1], t2),
                ]
            else:
                s1 = pick_best_sector_on_loop(raw_pts, 0.33, 0.06)
                s2 = pick_best_sector_on_loop(raw_pts, 0.67, 0.06)
                f1, f2 = s1[3], s2[3]
                t1 = round(tgt_lap * f1, 1)
                t2 = round(tgt_lap * (f2 - f1), 1)
                sec_specs = [(*s1, t1), (*s2, t2)]

        # Pin S1 & S2 vertices in raw_pts before dynamic RDP simplification
        pinned = []
        for s_lat, s_lon, _, _, _ in sec_specs:
            pidx = insert_point_into_loop(raw_pts, s_lat, s_lon, tol_m=1.2)
            pinned.append(pidx)

        # Dynamic curvature-adaptive RDP simplification (closed loop with endpoints pinned)
        closed_raw = raw_pts + [raw_pts[0]]
        eps_lo, eps_hi = 0.8, 12.0
        chosen_eps = eps_lo
        simp = rdp_simplify_pinned(closed_raw, eps_lo, pinned)[:-1]
        if len(simp) > MAX_SHAPE_PTS:
            for _ in range(18):
                mid = 0.5 * (eps_lo + eps_hi)
                cand = rdp_simplify_pinned(closed_raw, mid, pinned)[:-1]
                if len(cand) <= MAX_SHAPE_PTS:
                    eps_hi = mid
                    chosen_eps = mid
                    simp = cand
                else:
                    eps_lo = mid
            simp = rdp_simplify_pinned(closed_raw, eps_hi, pinned)[:-1]
            chosen_eps = eps_hi

        # Ensure long straights aren't > 380m single jump (keeps map projection & straight interpolation crisp)
        simp = add_straight_midpoints(simp, max_seg_m=380.0)
        if len(simp) > 495:
            simp = add_straight_midpoints(rdp_simplify_pinned(closed_raw, chosen_eps + 0.5, pinned)[:-1], max_seg_m=450.0)

        out_path = [[round(p[0], 5), round(p[1], 5)] for p in simp]
        # Remove any accidental duplicate adjacent rounded coordinates
        ded_path = [out_path[0]]
        for p in out_path[1:]:
            if p != ded_path[-1]:
                ded_path.append(p)
        if len(ded_path) > 2 and ded_path[-1] == ded_path[0]:
            ded_path.pop()

        sectors_out = []
        for s_lat, s_lon, s_hdg, _, s_tsec in sec_specs:
            sectors_out.append({
                "lat": round(s_lat, 6),
                "lon": round(s_lon, 6),
                "heading": round(s_hdg, 1),
                "half_width_m": 16,
                "target_sec": float(s_tsec),
            })

        # Keep official length_km where authentic (<10% diff) or update if previous metadata/geom was wrong (e.g. KOTARR)
        geom_km = round(poly_len(ded_path) / 1000.0, 3)
        final_len_km = orig["length_km"]
        if abs(geom_km - orig["length_km"]) / orig["length_km"] > 0.12:
            final_len_km = geom_km

        path_edges, avg_width_m, edge_src = extract_road_edges(bn, ded_path, orig)
        pit_info = extract_pit_lane(bn, ded_path, sf_obj)

        new_obj = {
            "id": orig["id"],
            "name": orig["name"],
        }
        if orig.get("group"):
            new_obj["group"] = orig["group"]
        if orig.get("layout"):
            new_obj["layout"] = orig["layout"]
        new_obj.update({
            "series": orig["series"],
            "length_km": final_len_km,
            "target_lap_sec": orig["target_lap_sec"],
            "width_m": avg_width_m,
            "off_track_m": round(avg_width_m * 0.5 + 1.5, 1),
            "sf": sf_obj,
            "sectors": sectors_out,
            "path": path_edges,
        })
        if pit_info:
            new_obj["pit_speed_kph"] = pit_info["pit_speed_kph"]
            if orig.get("pit_width_m"):
                new_obj["pit_width_m"] = orig["pit_width_m"]
            new_obj["pit_in"] = pit_info["pit_in"]
            new_obj["pit_out"] = pit_info["pit_out"]
            new_obj["pit_path"] = pit_info["pit_path"]

        # STRICT VALIDATION
        ll_path = [(p[0], p[1]) for p in ded_path]
        sf_d, _, _, _, _, sf_f = project_point_on_loop(sf_obj["lat"], sf_obj["lon"], ll_path)
        sf_h = tangent_heading_at_frac(ll_path, sf_f, 15.0)
        sf_herr = ang_diff(sf_obj["heading"], sf_h)
        s1_d, _, _, _, _, s1_f = project_point_on_loop(sectors_out[0]["lat"], sectors_out[0]["lon"], ll_path)
        s2_d, _, _, _, _, s2_f = project_point_on_loop(sectors_out[1]["lat"], sectors_out[1]["lon"], ll_path)
        s1_herr = ang_diff(sectors_out[0]["heading"], tangent_heading_at_frac(ll_path, s1_f, 15.0))
        s2_herr = ang_diff(sectors_out[1]["heading"], tangent_heading_at_frac(ll_path, s2_f, 15.0))
        rel1 = (s1_f - sf_f) % 1.0
        rel2 = (s2_f - sf_f) % 1.0
        t_sum = sectors_out[0]["target_sec"] + sectors_out[1]["target_sec"]
        segs = [hav(ll_path[i], ll_path[(i + 1) % len(ll_path)]) for i in range(len(ll_path))]

        raw_json = json.dumps(new_obj, separators=(",", ":"), ensure_ascii=False)
        if not (
            12 <= len(ded_path) <= 500
            and len(raw_json.encode("utf-8")) <= 36000
            and sf_d <= 2.5
            and sf_herr <= 8.0
            and s1_d <= 2.5
            and s2_d <= 2.5
            and s1_herr <= 12.0
            and s2_herr <= 12.0
            and 0.18 <= rel1 <= 0.48
            and 0.52 <= rel2 <= 0.85
            and rel2 - rel1 >= 0.20
            and t_sum < tgt_lap * 0.90
        ):
            errors.append(
                f"{bn}: n={len(ded_path)} bytes={len(raw_json)} sf=({sf_d:.1f}m,{sf_herr:.0f}d) "
                f"s1=({s1_d:.1f}m,{s1_herr:.0f}d,f={rel1:.2f}) s2=({s2_d:.1f}m,{s2_herr:.0f}d,f={rel2:.2f})"
            )

        with open(fn, "w", encoding="utf-8") as f:
            f.write(raw_json)
        built.append((bn, new_obj))
        pit_lbl = f"PIT:{len(pit_info['pit_path'])}({pit_info['_src'][4:]})" if pit_info else "NO_PIT"
        print(
            f"OK {bn:22s} edge={edge_src:9s} w={avg_width_m:4.1f}m {pit_lbl:16s} "
            f"pts={len(ded_path):3d} bytes={len(raw_json):5d} sf={sf_d:3.1f}m"
        )

    sync_viewer_and_sim(built)
    print(f"\nBuilt {len(built)} tracks, validation errors: {len(errors)}")
    if errors:
        for e in errors:
            print("  ERROR:", e)
        sys.exit(1)


if __name__ == "__main__":
    main()
