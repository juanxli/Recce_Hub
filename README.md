# RECCE-HUD

Motorsport Rally, Hill Climb & Track Day HUD built on the **LILYGO T4-S3 (ESP32-S3R8 2.41" AMOLED)**, paired with an **Android Companion app** and standalone **Web Studio tools**.

---

## Repository Architecture

```text
recce-mode/
├── shared/                      # Single source of truth for cross-platform assets
│   ├── tracks/                  # Master circuit definitions (*.json)
│   ├── audio/                   # Master 69 co-driver WAV callouts (*.wav)
│   └── i18n/                    # Localization tables (en.json, es.json)
├── firmware/                    # ESP32-S3 PlatformIO + FreeRTOS firmware
│   ├── src/                     # C++ firmware modules & AMOLED HUD UI
│   ├── data/                    # LittleFS payload (synced from shared/)
│   └── test/                    # Native Unity unit tests (test_hud_logic)
├── android-companion/           # Kotlin + Jetpack Compose BLE companion & audio bridge
├── integrations/
│   └── google-sheets/           # Apps Script telemetry logger (Code.gs)
├── docs/
│   ├── manuals/                 # User Guide & Reference Manual PDFs
│   ├── index.html               # GitHub Pages Stage Planner (synced from stage_planner.html)
│   └── codriver_soundbank_69.js # Synced from root codriver_soundbank_69.js
├── tools/
│   ├── sync_project.py          # Asset sync & SHA-256 parity verifier
│   ├── rebuild_tracks.py        # Circuit centerline/gate generator (writes shared/tracks/)
│   └── hud_usb_stress_test.py   # USB MSC / CDC hardware stress harness
├── usb_data_parser.html         # Telemetry (.TLOG) analyzer & track editor
├── stage_planner.html           # Rally stage & pacenote planner
├── track-map-viewer.html        # Circuit & sector gate map viewer
├── recce-module.html            # Interactive HUD simulator
└── phone-bridge.html            # Web BLE bridge utility
```

---

## Common Commands

### 1. Sync Shared Assets & Verify Parity
Always edit master tracks, audio, and i18n files under `shared/` (or root web tools), then run:

```bash
python tools/sync_project.py
python tools/sync_project.py --check
```

To regenerate circuit geometries from OSM / GeoJSON cache (optional `RECCE_OSM_CACHE_DIR` env var defaults to `.cache/osm_cache`):

```bash
python tools/rebuild_tracks.py
python tools/sync_project.py
```

### 2. Firmware (PlatformIO)
```bash
# Build production firmware (LILYGO T4-S3)
pio run -d firmware -e lilygo-t4-s3

# Run native host unit tests
pio test -d firmware -e native

# Flash firmware and LittleFS data partition
pio run -d firmware -e lilygo-t4-s3 -t upload
pio run -d firmware -e lilygo-t4-s3 -t uploadfs
```

### 3. Android Companion (Gradle)
```powershell
cd android-companion
.\gradlew.bat testDebugUnitTest
.\gradlew.bat assembleDebug
```

### 4. Hardware Stress Test
```powershell
tools\run_usb_stress_test.bat
```
