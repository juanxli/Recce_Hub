#!/usr/bin/env python3
"""
RECCE HUD - USB Hardware-in-the-Loop (HIL) & .TLB.GZ Stress-Test Suite
======================================================================
Exercises the LilyGO T4-S3 HUD end-to-end over USB CDC + USB Mass Storage:
  1. Baseline & pure-math firmware self-test (!X STAT, !U)
  2. Multi-mode simulation & 25 Hz GZIP telemetry logging stress
     (DEMO_TRACK, DEMO_DRAG, DEMO_RALLY, DEMO_HC, !V, !S, !X UI_CYCLE)
  3. Custom Stage + Recce Notes upload/round-trip + corrupt-input fuzz (!P, !L, !K, !X DEL_TRK)
  4. USB Mass Storage (RECCE_HUD) FAT16 & multi-member GZIP TLB1 deep audit
  5. Heap/PSRAM leak, stack watermark & WDT/panic fault verdict

Modes:
  python tools/hud_usb_stress_test.py                  # Auto-detect COM + RECCE_HUD, run full 5-phase suite
  python tools/hud_usb_stress_test.py --port COM5      # Explicit COM port
  python tools/hud_usb_stress_test.py --soak 600       # Extended 10-minute continuous soak test
  python tools/hud_usb_stress_test.py --skip-msc       # Skip USB Mass Storage verification
  python tools/hud_usb_stress_test.py --offline-verify <dir_or_tlb_gz>
  python tools/hud_usb_stress_test.py --self-test      # Offline parser/generator self-test
"""

from __future__ import annotations

import argparse
import ctypes
import datetime
import json
import math
import os
import string
import struct
import sys
import tempfile
import time
import zlib
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple


# TlbHeader (16 B): magic[4], version(u8), recordSize(u8), nominalHz(u8), flags(u8), startMs(u32), reserved(u32)
TLB_HDR_STRUCT = struct.Struct("<4sBBBBII")
# TlbRecord (28 B): elapsedMs(u32), latE7(i32), lonE7(i32), speedCmS(u16), latGmG(i16),
# lonGmG(i16), rpm(u16), boostOrEvKw10(i16), tempOrSoc(i8), micDbFs(i8),
# gearSats(u8), hdopX10(u8), syncCode(u8), flags(u8)
TLB_REC_STRUCT = struct.Struct("<IiiHhhHhbbBBBB")

assert TLB_HDR_STRUCT.size == 16
assert TLB_REC_STRUCT.size == 28


def gunzip_all_members(raw: bytes) -> Tuple[bytes, int, List[str]]:
    """Decompress single or multi-member GZIP streams cleanly, validating each member."""
    if len(raw) < 2 or raw[0:2] != b"\x1f\x8b":
        return raw, 0, []
    out = bytearray()
    warnings: List[str] = []
    pos = 0
    members = 0
    while pos < len(raw):
        if pos + 2 > len(raw):
            warnings.append(f"trailing_{len(raw) - pos}_bytes")
            break
        if raw[pos:pos + 2] != b"\x1f\x8b":
            warnings.append(f"non_gzip_magic_at_{pos}")
            break
        dec = zlib.decompressobj(16 + zlib.MAX_WBITS)
        try:
            chunk = dec.decompress(raw[pos:])
            tail = dec.flush()
            out.extend(chunk)
            out.extend(tail)
            members += 1
        except zlib.error as exc:
            raise ValueError(f"GZIP member #{members + 1} corrupt at offset {pos}: {exc}") from exc
        if not dec.eof:
            raise ValueError(f"GZIP member #{members} truncated before trailer at offset {pos}")
        consumed = len(raw) - pos - len(dec.unused_data)
        if consumed <= 0:
            raise ValueError(f"GZIP decoder stalled at offset {pos}")
        pos += consumed
    return bytes(out), members, warnings


def parse_and_validate_tlb(raw: bytes, allow_zero_records: bool = False) -> Dict[str, Any]:
    """Parse raw .TLB or multi-member .TLB.GZ payload and audit integrity + monotonic time."""
    is_gz = len(raw) >= 2 and raw[0:2] == b"\x1f\x8b"
    payload, members, gz_warnings = gunzip_all_members(raw) if is_gz else (raw, 0, [])
    if len(payload) < TLB_HDR_STRUCT.size:
        raise ValueError(f"Payload too short ({len(payload)} B) for 16-byte TLB1 header")

    magic, version, rec_size, nominal_hz, hdr_flags, start_ms, _ = TLB_HDR_STRUCT.unpack_from(payload, 0)
    if magic != b"TLB1":
        raise ValueError(f"Invalid TLB magic: {magic!r}")
    if version != 1 or rec_size != TLB_REC_STRUCT.size:
        raise ValueError(f"Unexpected TLB version/recordSize: v={version} rec={rec_size}")

    body = payload[TLB_HDR_STRUCT.size:]
    remainder = len(body) % rec_size
    rec_count = len(body) // rec_size
    if rec_count == 0 and not allow_zero_records:
        raise ValueError(f"TLB header-only file (0 telemetry records, {len(raw)} B on disk)")

    prev_elapsed = 0
    backward_jumps = 0
    bad_coords = 0
    max_speed_kph = 0.0
    sync_tags = 0

    for i in range(rec_count):
        (
            elapsed_ms,
            lat_e7,
            lon_e7,
            speed_cms,
            lat_mg,
            lon_mg,
            _rpm,
            _boost_kw,
            _temp_soc,
            _mic_dbfs,
            _gear_sats,
            _hdop_x10,
            sync_code,
            _flags,
        ) = TLB_REC_STRUCT.unpack_from(body, i * rec_size)

        if i > 0 and elapsed_ms < prev_elapsed:
            backward_jumps += 1
        prev_elapsed = elapsed_ms

        lat = lat_e7 * 1e-7
        lon = lon_e7 * 1e-7
        if not (-90.0 <= lat <= 90.0 and -180.0 <= lon <= 180.0):
            bad_coords += 1
        if abs(lat_mg) > 32000 or abs(lon_mg) > 32000:
            raise ValueError(f"G value out of range at rec {i}: ({lat_mg}, {lon_mg})")
        spd_kph = (speed_cms * 0.01) * 3.6
        if spd_kph > max_speed_kph:
            max_speed_kph = spd_kph
        if sync_code != 0:
            sync_tags += 1

    if bad_coords > 0:
        raise ValueError(f"Invalid GPS coordinates in {bad_coords} record(s)")
    if backward_jumps > 0:
        raise ValueError(f"Non-monotonic elapsedMs: {backward_jumps} backward jump(s)")

    return {
        "gzip": is_gz,
        "gzipMembers": members,
        "gzipWarnings": gz_warnings,
        "rawBytes": len(raw),
        "decompressedBytes": len(payload),
        "nominalHz": nominal_hz,
        "hdrFlags": hdr_flags,
        "startMs": start_ms,
        "recordCount": rec_count,
        "trailingBytes": remainder,
        "durationSec": round(prev_elapsed / 1000.0, 3) if rec_count > 0 else 0.0,
        "maxSpeedKph": round(max_speed_kph, 1),
        "syncTags": sync_tags,
    }


def make_synthetic_stage_json(num_pts: int = 650, num_notes: int = 20) -> str:
    """Build a valid 650-point open-loop rally stage JSON with 20 embedded recce notes."""
    lat0 = 43.479688
    lon0 = -3.794671
    path = []
    for i in range(num_pts):
        ang = (i / float(num_pts - 1)) * 4.0 * math.pi
        lat = round(lat0 + 0.018 * (i / float(num_pts - 1)) + 0.0012 * math.sin(ang), 6)
        lon = round(lon0 + 0.014 * (i / float(num_pts - 1)) + 0.0015 * math.cos(ang), 6)
        path.append([lat, lon, 5.5, 5.5])

    notes = []
    dirs = ["L", "R", "L", "R", "HP_L", "HP_R", "CREST", "R"]
    mods = ["", "CUT", "DONT CUT", "TIGHTENS", "OPENS", "CAUTION", "SHORT", "LONG"]
    for n in range(num_notes):
        idx = min(num_pts - 1, int((n + 1) * (num_pts - 2) / (num_notes + 1)))
        dist_m = int(round((n + 1) * 2400.0 / (num_notes + 1)))
        d = dirs[n % len(dirs)]
        grade = 0 if d == "CREST" else ((n % 5) + 2)
        mod = mods[n % len(mods)]
        notes.append([dist_m, d, grade, mod, path[idx][0], path[idx][1]])

    p0 = path[0]
    p_end = path[-1]
    stage = {
        "id": "STRESS_STG",
        "name": "HIL STRESS STAGE",
        "type": "stage",
        "series": "CUSTOM",
        "custom": True,
        "length_km": 2.40,
        "width_m": 11.0,
        "target_lap_sec": 78.0,
        "sf": {"lat": p0[0], "lon": p0[1], "heading_deg": 45.0, "half_width_m": 10.0},
        "fin": {"lat": p_end[0], "lon": p_end[1], "heading_deg": 45.0, "half_width_m": 10.0},
        "path": path,
        "recce_notes": notes,
    }
    return json.dumps(stage, separators=(",", ":"))


def find_recce_hud_drive() -> Optional[Path]:
    """Locate the RECCE_HUD FAT16 USB Mass Storage drive root on Windows without spawning subshells."""
    if os.name == "nt":
        bitmask = ctypes.windll.kernel32.GetLogicalDrives()
        vol_buf = ctypes.create_unicode_buffer(261)
        for idx, letter in enumerate(string.ascii_uppercase):
            if not (bitmask & (1 << idx)):
                continue
            root = f"{letter}:\\"
            ok = ctypes.windll.kernel32.GetVolumeInformationW(
                root, vol_buf, 260, None, None, None, None, 0
            )
            if ok and vol_buf.value.strip().upper() == "RECCE_HUD":
                return Path(root)
    else:
        for base in (Path("/media"), Path("/mnt"), Path("/Volumes")):
            if not base.exists():
                continue
            cand = base / "RECCE_HUD"
            if cand.is_dir():
                return cand
            for sub in base.iterdir():
                c2 = sub / "RECCE_HUD"
                if c2.is_dir():
                    return c2
    return None


def verify_msc_or_dir(target: Path, require_nonzero_log: bool = False) -> Dict[str, Any]:
    """Audit a RECCE_HUD drive/directory or a single .TLB/.TLB.GZ file."""
    if target.is_file():
        res = parse_and_validate_tlb(target.read_bytes(), allow_zero_records=not require_nonzero_log)
        return {"mode": "single_file", "file": str(target), "telemetry": res}

    if not target.is_dir():
        raise FileNotFoundError(f"Path not found: {target}")

    files = {p.name.upper(): p for p in target.iterdir() if p.is_file()}
    missing_core = [req for req in ("README.TXT", "BESTS.CSV") if req not in files]
    if missing_core:
        raise AssertionError(f"RECCE_HUD missing expected files: {missing_core}")

    json_checked: List[str] = []
    for jname in ("DRIVERS.JSN", "CONFIG.JSN"):
        if jname in files:
            json.loads(files[jname].read_text(encoding="utf-8", errors="replace"))
            json_checked.append(jname)

    tlogs = sorted(
        [p for name, p in files.items() if name.startswith("TLOG") and (name.endswith(".GZ") or name.endswith(".TLB"))],
        key=lambda p: p.name.upper(),
    )
    parsed_logs: List[Dict[str, Any]] = []
    newest_records = 0
    for idx, lp in enumerate(tlogs):
        # Historic header-only bench files might exist; enforce >0 records on newest or if explicitly checked
        allow_empty = idx < len(tlogs) - 1 or not require_nonzero_log
        try:
            info = parse_and_validate_tlb(lp.read_bytes(), allow_zero_records=allow_empty)
            info["file"] = lp.name
            parsed_logs.append(info)
            newest_records = info["recordCount"]
        except ValueError as exc:
            # Fail immediately if newest log is corrupt/empty when records are required
            if idx == len(tlogs) - 1 and require_nonzero_log:
                raise
            parsed_logs.append({"file": lp.name, "warning": str(exc)})

    if require_nonzero_log and (not tlogs or newest_records <= 0):
        raise AssertionError("No non-empty TLOG*.GZ/.TLB found on RECCE_HUD after simulation run")

    return {
        "mode": "directory",
        "path": str(target),
        "fileCount": len(files),
        "jsonValidated": json_checked,
        "tlogs": parsed_logs,
    }


def make_gzip_member(payload: bytes) -> bytes:
    comp = zlib.compressobj(level=6, wbits=16 + zlib.MAX_WBITS)
    return comp.compress(payload) + comp.flush()


def run_self_test() -> None:
    """Offline verification of GZIP multi-member decompression, TLB1 parsing, and track JSON generation."""
    # 1. Multi-member GZIP TLB1 synthesis & parse
    hdr = TLB_HDR_STRUCT.pack(b"TLB1", 1, 28, 25, 0x00, 1000, 0)
    recs = bytearray()
    for i in range(50):
        recs.extend(
            TLB_REC_STRUCT.pack(
                i * 40,
                int(43.479688e7) + i * 20,
                int(-3.794671e7) - i * 15,
                2500 + i * 10,
                450,
                -220,
                4800 + i * 20,
                90,
                88,
                -42,
                (11 << 4) | 3,
                8,
                1 if i == 0 else 0,
                0x01,
            )
        )
    gz_multi = make_gzip_member(hdr) + make_gzip_member(bytes(recs))
    parsed = parse_and_validate_tlb(gz_multi)
    assert parsed["gzip"] is True and parsed["gzipMembers"] == 2
    assert parsed["recordCount"] == 50 and parsed["syncTags"] == 1
    assert parsed["durationSec"] == 1.96

    # 2. Backward timestamp rejection
    bad_recs = bytearray(recs)
    bad_rec0 = TLB_REC_STRUCT.pack(5000, int(43.4e7), int(-3.7e7), 1000, 0, 0, 3000, 0, 85, -50, 0xA2, 8, 0, 1)
    bad_rec1 = TLB_REC_STRUCT.pack(100, int(43.4e7), int(-3.7e7), 1000, 0, 0, 3000, 0, 85, -50, 0xA2, 8, 0, 1)
    bad_gz = make_gzip_member(hdr + bad_rec0 + bad_rec1)
    rejected_backward = False
    try:
        parse_and_validate_tlb(bad_gz)
    except ValueError:
        rejected_backward = True
    assert rejected_backward, "Expected backward timestamp jump to fail"

    # 3. Synthetic 650-point stage JSON validation
    stg_raw = make_synthetic_stage_json(650, 20)
    stg_obj = json.loads(stg_raw)
    assert len(stg_obj["path"]) == 650 and len(stg_obj["recce_notes"]) == 20
    assert len(stg_raw) < 49152

    # 4. Temporary RECCE_HUD folder audit
    with tempfile.TemporaryDirectory() as tmp:
        root = Path(tmp)
        (root / "README.TXT").write_text("RECCE_HUD OK\n", encoding="utf-8")
        (root / "BESTS.CSV").write_text("driver,stage,best_sec\nJUA,FREE,75.0\n", encoding="utf-8")
        (root / "DRIVERS.JSN").write_text('{"active_driver":0,"drivers":[]}', encoding="utf-8")
        (root / "TLOG0001.GZ").write_bytes(gz_multi)
        rep = verify_msc_or_dir(root, require_nonzero_log=True)
        assert rep["tlogs"][0]["recordCount"] == 50

    print("SELF_TEST_PASS")


class HudSerialClient:
    """Thin pyserial wrapper tracking panic lines while driving CLI commands."""

    def __init__(self, port: str, baud: int = 115200, verbose: bool = False):
        import serial  # Deferred so --self-test / --offline-verify need no pyserial

        self.port = port
        self.verbose = verbose
        self.ser = serial.Serial(port, baud, timeout=0.1, write_timeout=2.0)
        self.ser.dtr = True
        self.ser.rts = True
        time.sleep(0.35)
        self.panic_lines: List[str] = []
        self.rx_buf = bytearray()
        self.drain_lines(0.25)

    def close(self) -> None:
        if self.ser and self.ser.is_open:
            self.ser.close()

    def write(self, data: bytes) -> None:
        self.ser.write(data)
        self.ser.flush()

    def drain_lines(self, wait_s: float = 0.1) -> List[str]:
        deadline = time.monotonic() + wait_s
        lines: List[str] = []
        while time.monotonic() < deadline:
            n = self.ser.in_waiting
            chunk = self.ser.read(n if n > 0 else 1)
            if chunk:
                self.rx_buf.extend(chunk)
                while b"\n" in self.rx_buf:
                    raw_line, _, rest = self.rx_buf.partition(b"\n")
                    self.rx_buf = bytearray(rest)
                    line = raw_line.decode("utf-8", errors="replace").rstrip("\r")
                    if line:
                        lines.append(line)
                        if "[PANIC]" in line or "Guru Meditation" in line or "Backtrace:" in line:
                            self.panic_lines.append(line)
                        if self.verbose:
                            print(f"  [SER] {line}")
        return lines

    def send_and_wait(
        self,
        cmd_bytes: bytes,
        match_prefix: str,
        timeout_s: float = 4.0,
        match_prefix_alt: Optional[str] = None,
    ) -> Tuple[str, List[str]]:
        self.drain_lines(0.05)
        self.write(cmd_bytes)
        seen: List[str] = []
        deadline = time.monotonic() + timeout_s
        while time.monotonic() < deadline:
            for ln in self.drain_lines(0.08):
                seen.append(ln)
                if match_prefix in ln or (match_prefix_alt and match_prefix_alt in ln):
                    return ln, seen
        raise TimeoutError(f"Timeout waiting for '{match_prefix}' after {cmd_bytes!r}; got {seen[-6:]}")

    def get_stat(self) -> Dict[str, Any]:
        line, _ = self.send_and_wait(b"!X STAT\n", "[STRESS_STAT] ", timeout_s=3.0)
        idx = line.find("{")
        if idx < 0:
            raise ValueError(f"Malformed STRESS_STAT line: {line}")
        return json.loads(line[idx:])


def auto_detect_esp32_port() -> Optional[str]:
    try:
        from serial.tools import list_ports
    except ImportError:
        return None
    ports = list(list_ports.comports())
    for p in ports:
        if p.vid == 0x303A:
            return p.device
    for p in ports:
        desc = (p.description or "").upper()
        if "USB" in desc or "JTAG" in desc or "ESP" in desc or "CDC" in desc:
            return p.device
    return ports[0].device if len(ports) == 1 else None


def run_live_stress(args: argparse.Namespace) -> int:
    port = args.port or auto_detect_esp32_port()
    if not port:
        print("ERROR: No LilyGO T4-S3 USB CDC COM port found. Connect device or pass --port COMx.", file=sys.stderr)
        return 2

    print(f"[HIL] Connecting to {port} ...")
    cli = HudSerialClient(port, verbose=args.verbose)
    report: Dict[str, Any] = {
        "timestamp": datetime.datetime.now().isoformat(),
        "port": port,
        "phases": {},
        "passed": False,
    }

    try:
        # Phase 1: Baseline & Pure Math Self-Test
        print("[Phase 1] Baseline & Self-Test (!X STAT + !U)")
        base = cli.get_stat()
        print(
            f"  ledDriver={base['ledDriver']} intFree={base['intFree']} psFree={base['psFree']} "
            f"W{base['wdt']} B{base['bo']} P{base['pan']} hw=0x{base['hw']:02X} trkCnt={base['trkCnt']}"
        )
        u_line, _ = cli.send_and_wait(b"!U", "[SELFTEST]", timeout_s=4.0)
        if "PASS" not in u_line:
            raise AssertionError(f"!U self-test failed: {u_line}")
        report["phases"]["baseline"] = base
        report["phases"]["selftest"] = u_line

        # Phase 2: Multi-Mode Simulation & 25 Hz GZIP Logging Stress
        print("[Phase 2] Multi-Mode Sim, UI Overlay Cycling & 25Hz Logger Stress")
        cli.send_and_wait(b"!X DEMO_TRACK\n", "[STRESS_ACK] DEMO_TRACK", timeout_s=3.0)
        t_end = time.monotonic() + (14.0 if args.soak == 0 else max(14.0, args.soak * 0.45))
        step = 0
        max_rows = 0
        min_int_seen = base["intFree"]
        while time.monotonic() < t_end:
            time.sleep(1.3)
            if step % 2 == 0:
                cli.write(b"!V")
            elif step % 5 == 1:
                cli.write(b"!S")
                time.sleep(0.4)
                cli.write(b"!S")
            else:
                cli.send_and_wait(b"!X UI_CYCLE\n", "[STRESS_ACK] UI_CYCLE", timeout_s=3.0)
            st = cli.get_stat()
            min_int_seen = min(min_int_seen, st["intFree"])
            max_rows = max(max_rows, st["logRows"])
            step += 1
        last_st = cli.get_stat()
        print(
            f"  TRACK sim: logRows={max_rows}, minIntFree={min_int_seen}, "
            f"logRate={last_st.get('logRate')}, logErr={last_st.get('logErr')}"
        )
        if max_rows <= 0:
            raise AssertionError(
                f"25Hz logger recorded 0 rows during DEMO_TRACK "
                f"(logRate={last_st.get('logRate')}, logErr={last_st.get('logErr')})!"
            )

        # Run Drag, Rally & Hill Climb sims
        modes: List[Tuple[bytes, float]] = [
            (b"!X DEMO_DRAG\n", 9.0 if args.soak == 0 else max(9.0, args.soak * 0.20)),
            (b"!X DEMO_RALLY\n", 7.0 if args.soak == 0 else max(7.0, args.soak * 0.15)),
            (b"!X DEMO_HC\n", 7.0 if args.soak == 0 else max(7.0, args.soak * 0.15)),
        ]
        for cmd, dur in modes:
            ack, _ = cli.send_and_wait(cmd, "[STRESS_ACK]", timeout_s=3.0)
            print(f"  {ack} ({dur:.0f}s)")
            m_end = time.monotonic() + dur
            while time.monotonic() < m_end:
                time.sleep(1.5)
                cli.write(b"!V")
                st = cli.get_stat()
                min_int_seen = min(min_int_seen, st["intFree"])

        cli.send_and_wait(b"!X STOP\n", "[STRESS_ACK] STOP", timeout_s=5.0)
        cli.send_and_wait(b"!X FLUSH\n", "[STRESS_ACK] FLUSH", timeout_s=8.0)
        report["phases"]["simMaxLogRows"] = max_rows
        report["phases"]["minIntFreeDuringRun"] = min_int_seen

        # Phase 3: Track + Recce Upload / Round-Trip / Corrupt Input Fuzz
        print("[Phase 3] 650-pt Stage + 20 Recce Upload, Round-Trip & Corrupt Fuzz")
        stg_json = make_synthetic_stage_json(650, 20).encode("utf-8")
        hdr = f"!P stress_stg.json {len(stg_json)}\n".encode("ascii")
        cli.write(hdr)
        time.sleep(0.05)
        for off in range(0, len(stg_json), 256):
            cli.write(stg_json[off:off + 256])
            time.sleep(0.008)
        up_line, _ = cli.send_and_wait(b"", "[TRK_UPLOAD]", timeout_s=8.0)
        if "[TRK_UPLOAD] OK" not in up_line:
            raise AssertionError(f"Stage upload failed: {up_line}")
        print(f"  {up_line}")
        cli.send_and_wait(b"!X FLUSH\n", "[STRESS_ACK] FLUSH", timeout_s=10.0)

        _, list_lines = cli.send_and_wait(b"!L", "[TRK_LIST] END", timeout_s=12.0)
        if not any("stress_stg.json" in ln for ln in list_lines):
            raise AssertionError("Uploaded stress_stg.json missing from !L output")

        # Round-trip download via !K (retry briefly if live FAT16 USB-MSC rebuild holds xSdMutex)
        dl_buf = bytearray()
        dl_end = False
        for attempt in range(3):
            cli.write(b"!K stress_stg.json\n")
            dl_buf = bytearray()
            dl_end = False
            fs_busy = False
            deadline = time.monotonic() + 15.0
            while time.monotonic() < deadline:
                chunk = cli.ser.read(cli.ser.in_waiting or 1)
                if chunk:
                    dl_buf.extend(chunk)
                    if b"[TRK_GET] END" in dl_buf:
                        dl_end = True
                        break
                    if b"[TRK_GET] ERR fs_busy" in dl_buf and attempt < 2:
                        fs_busy = True
                        break
                    if b"[TRK_GET] ERR" in dl_buf:
                        raise AssertionError(f"!K error: {dl_buf.decode(errors='replace')}")
            if dl_end:
                break
            if fs_busy:
                time.sleep(1.5)
                continue
        if not dl_end or b"STRESS_STG" not in dl_buf:
            raise AssertionError(f"Round-trip !K download incomplete (rx={len(dl_buf)} B)")
        print(f"  Round-trip !K OK ({len(dl_buf)} B rx)")

        # Corrupt JSON fuzz test — must return ERR without crashing
        bad_payload = b'{"id":"BROKEN","name":"BAD'
        cli.write(f"!P bad_fuzz.json {len(bad_payload)}\n".encode("ascii"))
        time.sleep(0.04)
        bad_line, _ = cli.send_and_wait(bad_payload, "[TRK_UPLOAD] ERR", timeout_s=5.0)
        print(f"  Corrupt payload cleanly rejected: {bad_line}")

        # Clean up test stage
        cli.send_and_wait(b"!X DEL_TRK STRESS_STG\n", "[STRESS_ACK] DEL_TRK", timeout_s=6.0)
        cli.send_and_wait(b"!X FLUSH\n", "[STRESS_ACK] FLUSH", timeout_s=8.0)
        time.sleep(0.5)
        # Snapshot steady-state PSRAM after all modes and track/recce upload pools are allocated
        post_warmup = cli.get_stat()
        report["phases"]["postWarmupPsFree"] = post_warmup["psFree"]
        report["phases"]["trackUpload"] = up_line

        # Phase 4: USB Mass Storage & .TLB.GZ Audit
        if not args.skip_msc:
            print("[Phase 4] Auditing RECCE_HUD USB Mass Storage & .TLB.GZ logs")
            msc_root = None
            for _ in range(16):
                msc_root = find_recce_hud_drive()
                if msc_root is not None:
                    break
                time.sleep(0.5)
            if msc_root is None:
                print("  WARN: RECCE_HUD drive letter not mounted; skipping MSC read")
                report["phases"]["msc"] = {"skipped": "not_mounted"}
            else:
                time.sleep(1.5)  # Allow FAT16 rebuild to present cleanly to OS
                msc_rep = verify_msc_or_dir(msc_root, require_nonzero_log=True)
                print(
                    f"  RECCE_HUD ({msc_root}): {msc_rep['fileCount']} files, "
                    f"{len(msc_rep['tlogs'])} log(s), newest={msc_rep['tlogs'][-1]}"
                )
                report["phases"]["msc"] = msc_rep

        # Phase 5: Heap/PSRAM Leak, Stack & Fault Verdict
        print("[Phase 5] Heap/PSRAM Leak, Stack & Fault Verdict")
        # Repeat stage upload/delete + all sim modes briefly so steadyPsDelta proves zero leak
        cli.write(hdr)
        time.sleep(0.05)
        for off in range(0, len(stg_json), 256):
            cli.write(stg_json[off:off + 256])
            time.sleep(0.008)
        up2_line, _ = cli.send_and_wait(b"", "[TRK_UPLOAD]", timeout_s=8.0)
        if "[TRK_UPLOAD] OK" not in up2_line:
            raise AssertionError(f"Repeat stage upload failed: {up2_line}")
        cli.send_and_wait(b"!X DEL_TRK STRESS_STG\n", "[STRESS_ACK] DEL_TRK", timeout_s=6.0)
        for cmd in (b"!X DEMO_DRAG\n", b"!X DEMO_RALLY\n", b"!X DEMO_HC\n"):
            cli.send_and_wait(cmd, "[STRESS_ACK]", timeout_s=3.0)
            time.sleep(2.0)
        cli.send_and_wait(b"!X STOP\n", "[STRESS_ACK] STOP", timeout_s=5.0)
        cli.send_and_wait(b"!X FLUSH\n", "[STRESS_ACK] FLUSH", timeout_s=8.0)
        time.sleep(3.0)
        end_st = cli.get_stat()
        int_drop = base["intFree"] - end_st["intFree"]
        total_ps_drop = base["psFree"] - end_st["psFree"]
        steady_ps_drop = post_warmup["psFree"] - end_st["psFree"]
        print(
            f"  end intFree={end_st['intFree']} (delta={-int_drop:+d} B) | "
            f"psFree={end_st['psFree']} (steadyPsDelta={-steady_ps_drop:+d} B, totalPsDelta={-total_ps_drop:+d} B) | "
            f"stkL={end_st['stkL']} stkS={end_st['stkS']} | "
            f"W{end_st['wdt']} B{end_st['bo']} P{end_st['pan']} panics={len(cli.panic_lines)}"
        )
        if int_drop > 8192:
            raise AssertionError(f"Internal SRAM leak detected: dropped {int_drop} B (> 8192 B)")
        if steady_ps_drop > 16384:
            raise AssertionError(f"Steady-state PSRAM leak detected: dropped {steady_ps_drop} B (> 16384 B)")
        if total_ps_drop > 750000:
            raise AssertionError(f"Total cold-boot PSRAM drop too high: dropped {total_ps_drop} B (> 750000 B)")
        if end_st["wdt"] > base["wdt"] or end_st["bo"] > base["bo"] or end_st["pan"] > base["pan"]:
            raise AssertionError("WDT / Brownout / Panic counter incremented during stress test!")
        if end_st["stkL"] < 512 or end_st["stkS"] < 512:
            raise AssertionError(f"Low task stack headroom: stkL={end_st['stkL']}, stkS={end_st['stkS']}")
        if cli.panic_lines:
            raise AssertionError(f"Panic lines observed on serial: {cli.panic_lines}")

        report["phases"]["steadyPsDelta"] = -steady_ps_drop
        report["phases"]["totalPsDelta"] = -total_ps_drop
        report["phases"]["finalStat"] = end_st
        report["passed"] = True
        out_path = Path(__file__).resolve().parent / f"stress_report_{datetime.datetime.now():%Y%m%d_%H%M%S}.json"
        out_path.write_text(json.dumps(report, indent=2), encoding="utf-8")
        print(f"ALL_STRESS_TESTS_PASS (report saved to {out_path})")
        return 0
    finally:
        try:
            cli.write(b"!X STOP\n")
        except Exception:
            pass
        cli.close()


def main() -> int:
    ap = argparse.ArgumentParser(description="RECCE HUD USB HIL & .TLB.GZ Stress-Test Suite")
    ap.add_argument("--port", help="Explicit serial COM port (e.g. COM5)")
    ap.add_argument("--soak", type=float, default=0.0, help="Extended soak duration in seconds (e.g. 600)")
    ap.add_argument("--skip-msc", action="store_true", help="Skip RECCE_HUD USB Mass Storage verification")
    ap.add_argument("--offline-verify", help="Verify an existing RECCE_HUD folder or .TLB/.TLB.GZ file")
    ap.add_argument("--self-test", action="store_true", help="Run offline parser & synthetic payload self-test")
    ap.add_argument("-v", "--verbose", action="store_true", help="Echo all serial lines")
    args = ap.parse_args()

    if args.self_test:
        run_self_test()
        return 0

    if args.offline_verify:
        rep = verify_msc_or_dir(Path(args.offline_verify), require_nonzero_log=False)
        print(json.dumps(rep, indent=2))
        print("OFFLINE_VERIFY_PASS")
        return 0

    return run_live_stress(args)


if __name__ == "__main__":
    sys.exit(main())
