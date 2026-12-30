#!/usr/bin/env python3
"""
Zero-dependency single-file HTML bundler for RECCE-HUD web tools.

Reads source templates from web/apps/ and shared modules from web/shared/ plus
circuit definitions from shared/tracks/, inlines all shared CSS/JS and track
data into standalone single-file HTML bundles compatible with offline file://,
Android WebView, and GitHub Pages.

Outputs:
  - dist/web/stage_planner.html
  - dist/web/usb_data_parser.html
  - dist/web/recce-module.html
  - dist/web/track-map-viewer.html
  - dist/web/phone-bridge.html
  - dist/web/codriver_soundbank_69.js
  - android-companion/app/src/main/assets/analyzer/usb_data_parser.html
  - docs/index.html
  - docs/codriver_soundbank_69.js

Usage:
  python tools/build_web.py          # Build all web bundles and verify SHA-256 parity
  python tools/build_web.py --check  # Dry-run parity check (non-zero exit on drift)
"""

from __future__ import annotations

import argparse
import hashlib
import json
import re
import shutil
import sys
from pathlib import Path
from typing import Dict, List, Optional, Tuple

ROOT = Path(__file__).resolve().parent.parent

SHARED_TRACKS = ROOT / "shared" / "tracks"
WEB_SHARED = ROOT / "web" / "shared"
WEB_APPS = ROOT / "web" / "apps"
DIST_WEB = ROOT / "dist" / "web"

ANDROID_ANALYZER_HTML = (
    ROOT / "android-companion" / "app" / "src" / "main" / "assets" / "analyzer" / "usb_data_parser.html"
)
DOCS_INDEX_HTML = ROOT / "docs" / "index.html"
DOCS_SOUNDBANK_JS = ROOT / "docs" / "codriver_soundbank_69.js"
SHARED_SOUNDBANK_JS = WEB_SHARED / "codriver_soundbank_69.js"

SHARED_MARKERS: Dict[str, Path] = {
    "/*__RECCE_THEME_CSS__*/": WEB_SHARED / "recce-theme.css",
    "/*__RECCE_TAILWIND_CSS__*/": WEB_SHARED / "recce-tailwind.css",
    "/*__RECCE_SHARED_SPEC_JS__*/": WEB_SHARED / "recce-spec.js",
    "/*__RECCE_SHARED_TLOG_PARSER_JS__*/": WEB_SHARED / "tlog-parser.js",
    "/*__RECCE_SHARED_BLE_PROTOCOL_JS__*/": WEB_SHARED / "ble-protocol.js",
    "/*__RECCE_SHARED_TRACKS_LOADER_JS__*/": WEB_SHARED / "tracks-loader.js",
}

# (source template, list of output paths, sync_sim_lines)
WEB_TARGETS: List[Tuple[Path, List[Path], bool]] = [
    (
        WEB_APPS / "stage-planner.html",
        [DIST_WEB / "stage_planner.html", DOCS_INDEX_HTML],
        False,
    ),
    (
        WEB_APPS / "analyzer.html",
        [DIST_WEB / "usb_data_parser.html", ANDROID_ANALYZER_HTML],
        False,
    ),
    (
        WEB_APPS / "simulator.html",
        [DIST_WEB / "recce-module.html"],
        True,
    ),
    (
        WEB_APPS / "track-viewer.html",
        [DIST_WEB / "track-map-viewer.html"],
        False,
    ),
    (
        WEB_APPS / "phone-bridge.html",
        [DIST_WEB / "phone-bridge.html"],
        False,
    ),
]


def _sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def _sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def _rel(path: Path) -> str:
    try:
        return str(path.relative_to(ROOT)).replace("\\", "/")
    except ValueError:
        return str(path)


def load_master_tracks() -> List[Tuple[str, dict]]:
    tracks: List[Tuple[str, dict]] = []
    for p in sorted(SHARED_TRACKS.glob("*.json")):
        if p.name == "free_track.json":
            continue
        with p.open("r", encoding="utf-8") as f:
            obj = json.load(f)
        tracks.append((p.name, obj))
    return tracks


def build_viewer_tracks_json(tracks: List[Tuple[str, dict]]) -> str:
    viewer_arr = []
    for bn, obj in sorted(tracks, key=lambda kv: kv[1]["name"]):
        vo = dict(obj)
        vo["_file"] = bn
        viewer_arr.append(vo)
    return json.dumps(viewer_arr, separators=(",", ":"), ensure_ascii=False)


def _sync_bytes(
    dst: Path,
    expected_bytes: bytes,
    check_only: bool,
    drifts: List[str],
    updated: List[str],
    verified: List[Tuple[str, str]],
) -> None:
    expected_hash = _sha256_bytes(expected_bytes)
    current_hash = _sha256_file(dst) if dst.exists() else None
    if current_hash != expected_hash:
        if check_only:
            status = "missing" if current_hash is None else "drift"
            drifts.append(f"{_rel(dst)} ({status})")
            return
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(expected_bytes)
        updated.append(_rel(dst))
        current_hash = _sha256_file(dst)
    if current_hash != expected_hash:
        drifts.append(f"{_rel(dst)} (SHA-256 verification failed)")
    else:
        verified.append((_rel(dst), expected_hash[:12]))


def _sync_copy(
    src: Path,
    dst: Path,
    check_only: bool,
    drifts: List[str],
    updated: List[str],
    verified: List[Tuple[str, str]],
) -> None:
    if not src.exists():
        drifts.append(f"{_rel(src)} (missing source)")
        return
    src_hash = _sha256_file(src)
    dst_hash = _sha256_file(dst) if dst.exists() else None
    if dst_hash != src_hash:
        if check_only:
            status = "missing" if dst_hash is None else "drift"
            drifts.append(f"{_rel(dst)} != {_rel(src)} ({status})")
            return
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)
        updated.append(_rel(dst))
        dst_hash = _sha256_file(dst)
    if dst_hash != src_hash:
        drifts.append(f"{_rel(dst)} (SHA-256 parity mismatch vs {_rel(src)})")
    else:
        verified.append((_rel(dst), src_hash[:12]))


def _sync_simulator_track_lines(text: str, tracks: List[Tuple[str, dict]]) -> Tuple[str, int]:
    by_id: Dict[str, dict] = {obj["id"]: obj for _, obj in tracks}
    lines = text.splitlines(keepends=True)
    matched = 0
    for idx, line in enumerate(lines):
        m = re.match(r'^(\s*)(\{"id":"([^"]+)",.*?\})(,?)(\r?\n?)$', line)
        if m and m.group(3) in by_id:
            indent, _, tid, comma, eol = m.groups()
            src = by_id[tid]
            lite: Dict[str, object] = {"id": src["id"], "name": src["name"]}
            if src.get("group"):
                lite["group"] = src["group"]
            if src.get("layout"):
                lite["layout"] = src["layout"]
            lite.update(
                {
                    "series": src["series"],
                    "length_km": src["length_km"],
                    "target_lap_sec": src["target_lap_sec"],
                    "sf": src["sf"],
                    "sectors": src["sectors"],
                }
            )
            lines[idx] = f"{indent}{json.dumps(lite, separators=(',', ':'), ensure_ascii=False)}{comma}{eol}"
            matched += 1
    return "".join(lines), matched


def bundle_template(
    src_path: Path,
    shared_cache: Dict[str, str],
    viewer_json: str,
    tracks: List[Tuple[str, dict]],
    sync_sim_lines: bool,
) -> bytes:
    text = src_path.read_text(encoding="utf-8")

    # 1. Inline shared CSS / JS modules wherever their markers appear
    for marker, content in shared_cache.items():
        if marker in text:
            text = text.replace(marker, content)

    # 2. Inline BUILTIN_TRACKS JSON array wherever marker pair appears
    if "/*__BUILTIN_TRACKS_START__*/" in text:
        repl = f"/*__BUILTIN_TRACKS_START__*/{viewer_json}/*__BUILTIN_TRACKS_END__*/"
        text, nsub = re.subn(
            r"/\*__BUILTIN_TRACKS_START__\*/.*?/\*__BUILTIN_TRACKS_END__\*/",
            lambda _: repl,
            text,
            count=1,
            flags=re.S,
        )
        if nsub != 1:
            raise RuntimeError(f"{_rel(src_path)}: failed to substitute BUILTIN_TRACKS marker")

    # 3. Sync per-line simulator track metadata entries if applicable
    if sync_sim_lines:
        text, matched = _sync_simulator_track_lines(text, tracks)
        if matched == 0:
            raise RuntimeError(f"{_rel(src_path)}: no simulator track metadata lines matched")

    return text.encode("utf-8")


def build_all_web(
    check_only: bool = False,
    master_tracks: Optional[List[Tuple[str, dict]]] = None,
    drifts: Optional[List[str]] = None,
    updated: Optional[List[str]] = None,
    verified: Optional[List[Tuple[str, str]]] = None,
) -> Tuple[List[str], List[str], List[Tuple[str, str]]]:
    if drifts is None:
        drifts = []
    if updated is None:
        updated = []
    if verified is None:
        verified = []
    if master_tracks is None:
        master_tracks = load_master_tracks()

    # Load all shared CSS/JS modules
    shared_cache: Dict[str, str] = {}
    for marker, path in SHARED_MARKERS.items():
        if not path.exists():
            drifts.append(f"{_rel(path)} (missing shared module)")
            return drifts, updated, verified
        shared_cache[marker] = path.read_text(encoding="utf-8").rstrip("\r\n")

    viewer_json = build_viewer_tracks_json(master_tracks)

    # Bundle each app template to its target destinations
    for src_path, dst_paths, sync_sim_lines in WEB_TARGETS:
        if not src_path.exists():
            drifts.append(f"{_rel(src_path)} (missing web app template)")
            continue
        try:
            bundled = bundle_template(src_path, shared_cache, viewer_json, master_tracks, sync_sim_lines)
        except Exception as exc:
            drifts.append(str(exc))
            continue
        for dst in dst_paths:
            _sync_bytes(dst, bundled, check_only, drifts, updated, verified)

    # Copy co-driver soundbank to dist/web/ and docs/
    _sync_copy(SHARED_SOUNDBANK_JS, DIST_WEB / "codriver_soundbank_69.js", check_only, drifts, updated, verified)
    _sync_copy(SHARED_SOUNDBANK_JS, DOCS_SOUNDBANK_JS, check_only, drifts, updated, verified)

    return drifts, updated, verified


def main() -> int:
    parser = argparse.ArgumentParser(description="Bundle RECCE-HUD standalone HTML tools from web/apps and web/shared.")
    parser.add_argument(
        "--check",
        action="store_true",
        help="Dry-run mode: verify all built web outputs match sources without modifying files.",
    )
    args = parser.parse_args()

    drifts, updated, verified = build_all_web(check_only=args.check)
    mode = "CHECK" if args.check else "BUILD"
    print(f"[{mode}] Verified SHA-256 parity on {len(verified)} web output(s).")
    if updated:
        print(f"[{mode}] Built/updated {len(updated)} web output(s):")
        for item in updated:
            print(f"  - {item}")
    if drifts:
        print(f"[{mode}] Web bundle FAILED ({len(drifts)} issue(s)):", file=sys.stderr)
        for item in drifts:
            print(f"  ! {item}", file=sys.stderr)
        return 1

    print(f"[{mode}] OK — all standalone web bundles match web/apps + web/shared + shared/tracks.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
