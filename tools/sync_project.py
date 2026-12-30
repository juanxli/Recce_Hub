#!/usr/bin/env python3
"""
Single-source-of-truth asset sync & SHA-256 parity verifier for RECCE-HUD.

Syncs:
  1. shared/tracks/*.json -> firmware/data/tracks/*.json
  2. shared/tracks/*.json (excluding free_track.json) ->
       - android-companion/app/src/main/assets/tracks/tracks_index.json
       - track-map-viewer.html (const TRACKS = [...];)
       - usb_data_parser.html (/*__BUILTIN_TRACKS_START__*/.../*__BUILTIN_TRACKS_END__*/)
       - recce-module.html (per-line track metadata entries)
  3. shared/audio/*.wav -> firmware/data/audio/*.wav
                        -> android-companion/app/src/main/assets/audio/*.wav
  4. shared/i18n/*.json -> firmware/data/lang/*.json
  5. Root web artifacts ->
       - usb_data_parser.html -> android-companion/app/src/main/assets/analyzer/usb_data_parser.html
       - stage_planner.html   -> docs/index.html
       - codriver_soundbank_69.js -> docs/codriver_soundbank_69.js

Usage:
  python tools/sync_project.py          # Apply sync and verify SHA-256 parity
  python tools/sync_project.py --check  # Dry-run parity check (non-zero exit on drift)
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import sys
from pathlib import Path
from typing import Dict, List, Tuple

ROOT = Path(__file__).resolve().parent.parent

SHARED_TRACKS = ROOT / "shared" / "tracks"
SHARED_AUDIO = ROOT / "shared" / "audio"
SHARED_I18N = ROOT / "shared" / "i18n"

FW_TRACKS = ROOT / "firmware" / "data" / "tracks"
FW_AUDIO = ROOT / "firmware" / "data" / "audio"
FW_LANG = ROOT / "firmware" / "data" / "lang"

ANDROID_TRACKS_INDEX = (
    ROOT / "android-companion" / "app" / "src" / "main" / "assets" / "tracks" / "tracks_index.json"
)
ANDROID_AUDIO = ROOT / "android-companion" / "app" / "src" / "main" / "assets" / "audio"
ANDROID_ANALYZER_HTML = (
    ROOT / "android-companion" / "app" / "src" / "main" / "assets" / "analyzer" / "usb_data_parser.html"
)

VIEWER_HTML = ROOT / "track-map-viewer.html"
USB_PARSER_HTML = ROOT / "usb_data_parser.html"
SIM_HTML = ROOT / "recce-module.html"
STAGE_PLANNER_HTML = ROOT / "stage_planner.html"
SOUNDBANK_JS = ROOT / "codriver_soundbank_69.js"

DOCS_INDEX_HTML = ROOT / "docs" / "index.html"
DOCS_SOUNDBANK_JS = ROOT / "docs" / "codriver_soundbank_69.js"


def sha256_bytes(data: bytes) -> str:
    return hashlib.sha256(data).hexdigest()


def sha256_file(path: Path) -> str:
    h = hashlib.sha256()
    with path.open("rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def rel(path: Path) -> str:
    try:
        return str(path.relative_to(ROOT)).replace("\\", "/")
    except ValueError:
        return str(path)


def sync_file_bytes(
    dst: Path,
    expected_bytes: bytes,
    check_only: bool,
    drifts: List[str],
    updated: List[str],
    verified: List[Tuple[str, str]],
) -> None:
    expected_hash = sha256_bytes(expected_bytes)
    current_hash = sha256_file(dst) if dst.exists() else None
    if current_hash != expected_hash:
        if check_only:
            status = "missing" if current_hash is None else "drift"
            drifts.append(f"{rel(dst)} ({status})")
            return
        dst.parent.mkdir(parents=True, exist_ok=True)
        dst.write_bytes(expected_bytes)
        updated.append(rel(dst))
        current_hash = sha256_file(dst)
    if current_hash != expected_hash:
        drifts.append(f"{rel(dst)} (SHA-256 verification failed)")
    else:
        verified.append((rel(dst), expected_hash[:12]))


def sync_file_copy(
    src: Path,
    dst: Path,
    check_only: bool,
    drifts: List[str],
    updated: List[str],
    verified: List[Tuple[str, str]],
) -> None:
    if not src.exists():
        drifts.append(f"{rel(src)} (missing source)")
        return
    src_hash = sha256_file(src)
    dst_hash = sha256_file(dst) if dst.exists() else None
    if dst_hash != src_hash:
        if check_only:
            status = "missing" if dst_hash is None else "drift"
            drifts.append(f"{rel(dst)} != {rel(src)} ({status})")
            return
        dst.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(src, dst)
        updated.append(rel(dst))
        dst_hash = sha256_file(dst)
    if dst_hash != src_hash:
        drifts.append(f"{rel(dst)} (SHA-256 parity mismatch vs {rel(src)})")
    else:
        verified.append((rel(dst), src_hash[:12]))


def sync_directory(
    src_dir: Path,
    dst_dir: Path,
    pattern: str,
    check_only: bool,
    drifts: List[str],
    updated: List[str],
    verified: List[Tuple[str, str]],
) -> None:
    if not src_dir.is_dir():
        drifts.append(f"{rel(src_dir)} (missing source directory)")
        return
    src_files = {p.name: p for p in sorted(src_dir.glob(pattern)) if p.is_file()}
    if not check_only:
        dst_dir.mkdir(parents=True, exist_ok=True)

    # Copy/verify all source files
    for name, src_path in src_files.items():
        sync_file_copy(src_path, dst_dir / name, check_only, drifts, updated, verified)

    # Remove stale files matching pattern in dst_dir
    if dst_dir.is_dir():
        for dst_path in sorted(dst_dir.glob(pattern)):
            if dst_path.is_file() and dst_path.name not in src_files:
                if check_only:
                    drifts.append(f"{rel(dst_path)} (stale extra file)")
                else:
                    dst_path.unlink()
                    updated.append(f"{rel(dst_path)} (deleted stale)")


def load_master_tracks() -> List[Tuple[str, dict]]:
    tracks: List[Tuple[str, dict]] = []
    for p in sorted(SHARED_TRACKS.glob("*.json")):
        if p.name == "free_track.json":
            continue
        with p.open("r", encoding="utf-8") as f:
            obj = json.load(f)
        tracks.append((p.name, obj))
    return tracks


def build_android_tracks_index(tracks: List[Tuple[str, dict]]) -> bytes:
    index_arr = []
    for bn, obj in sorted(tracks, key=lambda kv: kv[0]):
        entry = {"file": bn}
        entry.update(obj)
        index_arr.append(entry)
    return json.dumps(index_arr, separators=(",", ":"), ensure_ascii=False).encode("utf-8")


def build_viewer_tracks_array(tracks: List[Tuple[str, dict]]) -> List[dict]:
    viewer_arr = []
    for bn, obj in sorted(tracks, key=lambda kv: kv[1]["name"]):
        vo = dict(obj)
        vo["_file"] = bn
        viewer_arr.append(vo)
    return viewer_arr


def sync_html_track_markers(
    tracks: List[Tuple[str, dict]],
    check_only: bool,
    drifts: List[str],
    updated: List[str],
    verified: List[Tuple[str, str]],
) -> None:
    viewer_arr = build_viewer_tracks_array(tracks)
    viewer_json = json.dumps(viewer_arr, separators=(",", ":"), ensure_ascii=False)

    # 1. track-map-viewer.html (const TRACKS = [...];)
    if VIEWER_HTML.exists():
        raw = VIEWER_HTML.read_bytes()
        text = raw.decode("utf-8")
        tracks_js = f"const TRACKS = {viewer_json};"
        new_text, nsub = re.subn(r"const TRACKS = \[.*?\];", lambda _: tracks_js, text, count=1, flags=re.S)
        if nsub != 1:
            drifts.append(f"{rel(VIEWER_HTML)} (missing 'const TRACKS = [...];' marker)")
        else:
            sync_file_bytes(VIEWER_HTML, new_text.encode("utf-8"), check_only, drifts, updated, verified)

    # 2. usb_data_parser.html (/*__BUILTIN_TRACKS_START__*/.../*__BUILTIN_TRACKS_END__*/)
    if USB_PARSER_HTML.exists():
        raw = USB_PARSER_HTML.read_bytes()
        text = raw.decode("utf-8")
        if "/*__BUILTIN_TRACKS_START__*/" not in text:
            drifts.append(f"{rel(USB_PARSER_HTML)} (missing BUILTIN_TRACKS marker)")
        else:
            repl = f"/*__BUILTIN_TRACKS_START__*/{viewer_json}/*__BUILTIN_TRACKS_END__*/"
            new_text, nsub = re.subn(
                r"/\*__BUILTIN_TRACKS_START__\*/.*?/\*__BUILTIN_TRACKS_END__\*/",
                lambda _: repl,
                text,
                count=1,
                flags=re.S,
            )
            if nsub != 1:
                drifts.append(f"{rel(USB_PARSER_HTML)} (failed to substitute BUILTIN_TRACKS marker)")
            else:
                sync_file_bytes(USB_PARSER_HTML, new_text.encode("utf-8"), check_only, drifts, updated, verified)

    # 3. recce-module.html (per-line track metadata)
    if SIM_HTML.exists():
        raw = SIM_HTML.read_bytes()
        text = raw.decode("utf-8")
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
        if matched == 0:
            drifts.append(f"{rel(SIM_HTML)} (no track metadata lines matched)")
        else:
            sync_file_bytes(SIM_HTML, "".join(lines).encode("utf-8"), check_only, drifts, updated, verified)


def main() -> int:
    parser = argparse.ArgumentParser(description="Sync shared RECCE-HUD assets and verify SHA-256 parity.")
    parser.add_argument(
        "--check",
        action="store_true",
        help="Dry-run mode: verify all synced targets match single-source inputs without modifying files.",
    )
    args = parser.parse_args()
    check_only = args.check

    drifts: List[str] = []
    updated: List[str] = []
    verified: List[Tuple[str, str]] = []

    # 1. Tracks: shared/tracks -> firmware/data/tracks, Android tracks_index.json, HTML markers
    sync_directory(SHARED_TRACKS, FW_TRACKS, "*.json", check_only, drifts, updated, verified)
    master_tracks = load_master_tracks()
    sync_file_bytes(
        ANDROID_TRACKS_INDEX,
        build_android_tracks_index(master_tracks),
        check_only,
        drifts,
        updated,
        verified,
    )
    sync_html_track_markers(master_tracks, check_only, drifts, updated, verified)

    # 2. Audio: shared/audio -> firmware/data/audio & android assets/audio
    sync_directory(SHARED_AUDIO, FW_AUDIO, "*.wav", check_only, drifts, updated, verified)
    sync_directory(SHARED_AUDIO, ANDROID_AUDIO, "*.wav", check_only, drifts, updated, verified)

    # 3. i18n: shared/i18n -> firmware/data/lang
    if SHARED_I18N.is_dir():
        sync_directory(SHARED_I18N, FW_LANG, "*.json", check_only, drifts, updated, verified)

    # 4. Root web tools -> Android WebView & GitHub Pages docs/
    # (Run AFTER HTML track marker sync so usb_data_parser.html is already up to date)
    sync_file_copy(USB_PARSER_HTML, ANDROID_ANALYZER_HTML, check_only, drifts, updated, verified)
    sync_file_copy(STAGE_PLANNER_HTML, DOCS_INDEX_HTML, check_only, drifts, updated, verified)
    sync_file_copy(SOUNDBANK_JS, DOCS_SOUNDBANK_JS, check_only, drifts, updated, verified)

    mode = "CHECK" if check_only else "SYNC"
    print(f"[{mode}] Verified SHA-256 parity on {len(verified)} targets ({len(master_tracks)} circuits).")
    if updated:
        print(f"[{mode}] Updated {len(updated)} target(s):")
        for item in updated:
            print(f"  - {item}")
    if drifts:
        print(f"[{mode}] Parity FAILED ({len(drifts)} issue(s)):", file=sys.stderr)
        for item in drifts:
            print(f"  ! {item}", file=sys.stderr)
        return 1

    print(f"[{mode}] OK — all synced outputs match single-source-of-truth SHA-256 checksums.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
