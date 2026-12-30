#!/usr/bin/env python3
"""
Single-source-of-truth asset sync & SHA-256 parity verifier for RECCE-HUD.

Syncs:
  1. shared/tracks/*.json -> firmware/data/tracks/*.json
  2. shared/tracks/*.json (excluding free_track.json) ->
       - android-companion/app/src/main/assets/tracks/tracks_index.json
  3. shared/audio/*.wav -> firmware/data/audio/*.wav
                        -> android-companion/app/src/main/assets/audio/*.wav
  4. shared/i18n/*.json -> firmware/data/lang/*.json
  5. web/apps/* + web/shared/* + shared/tracks/* (via tools/build_web.py) ->
       - dist/web/*.html + dist/web/codriver_soundbank_69.js
       - android-companion/app/src/main/assets/analyzer/usb_data_parser.html
       - docs/index.html + docs/codriver_soundbank_69.js

Usage:
  python tools/sync_project.py          # Apply sync + web build and verify SHA-256 parity
  python tools/sync_project.py --check  # Dry-run parity check (non-zero exit on drift)
"""

from __future__ import annotations

import argparse
import hashlib
import json
import shutil
import sys
from pathlib import Path
from typing import List, Tuple

TOOLS_DIR = Path(__file__).resolve().parent
if str(TOOLS_DIR) not in sys.path:
    sys.path.insert(0, str(TOOLS_DIR))

import build_web  # noqa: E402
import gen_spec  # noqa: E402

ROOT = TOOLS_DIR.parent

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

    for name, src_path in src_files.items():
        sync_file_copy(src_path, dst_dir / name, check_only, drifts, updated, verified)

    if dst_dir.is_dir():
        for dst_path in sorted(dst_dir.glob(pattern)):
            if dst_path.is_file() and dst_path.name not in src_files:
                if check_only:
                    drifts.append(f"{rel(dst_path)} (stale extra file)")
                else:
                    dst_path.unlink()
                    updated.append(f"{rel(dst_path)} (deleted stale)")


def build_android_tracks_index(tracks: List[Tuple[str, dict]]) -> bytes:
    index_arr = []
    for bn, obj in sorted(tracks, key=lambda kv: kv[0]):
        entry = {"file": bn}
        entry.update(obj)
        index_arr.append(entry)
    return json.dumps(index_arr, separators=(",", ":"), ensure_ascii=False).encode("utf-8")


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

    # 0. Cross-platform specs: shared/spec/*.json -> firmware, Android, Web
    gen_spec.generate_all_specs(
        check_only=check_only,
        drifts=drifts,
        updated=updated,
        verified=verified,
    )

    # 1. Tracks: shared/tracks -> firmware/data/tracks, Android tracks_index.json
    sync_directory(SHARED_TRACKS, FW_TRACKS, "*.json", check_only, drifts, updated, verified)
    master_tracks = build_web.load_master_tracks()
    sync_file_bytes(
        ANDROID_TRACKS_INDEX,
        build_android_tracks_index(master_tracks),
        check_only,
        drifts,
        updated,
        verified,
    )

    # 2. Audio: shared/audio -> firmware/data/audio & android assets/audio
    sync_directory(SHARED_AUDIO, FW_AUDIO, "*.wav", check_only, drifts, updated, verified)
    sync_directory(SHARED_AUDIO, ANDROID_AUDIO, "*.wav", check_only, drifts, updated, verified)

    # 3. i18n: shared/i18n -> firmware/data/lang
    if SHARED_I18N.is_dir():
        sync_directory(SHARED_I18N, FW_LANG, "*.json", check_only, drifts, updated, verified)

    # 4. Web tools: web/apps + web/shared + shared/tracks -> dist/web, Android WebView, docs/
    build_web.build_all_web(
        check_only=check_only,
        master_tracks=master_tracks,
        drifts=drifts,
        updated=updated,
        verified=verified,
    )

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
