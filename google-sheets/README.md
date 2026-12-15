# Rally HUD 1.0 — Google Sheets Telemetry Sync Setup

This folder contains the Google Apps Script backend (`Code.gs`) for **RALLY HUD 1.0 (LILYGO T4-S3)**.  
All telemetry logs, pending lap queues, driver profiles, tracks, and language packs are stored strictly on the device's **internal flash memory (`LittleFS` + `NVS`)**—no MicroSD card is used.

---

## 1. Create the Google Sheet & Deploy `Code.gs`

1. Create a new spreadsheet in Google Sheets (e.g., `Rally HUD Track Day Telemetry`).
2. Open **Extensions → Apps Script**.
3. Delete the default `myFunction` code and paste the complete contents of [`Code.gs`](Code.gs).
4. Save (`Ctrl+S`), select **`setupWorkbook`** in the function dropdown, and click **Run** once (authorize the spreadsheet permissions when prompted).
   - Four tabs are created automatically:
     1. **`Raw_Laps`** — Master log of every synced lap (`Timestamp`, `Date`, `Track`, `Session_ID`, `Driver`, `Stint`, `Lap`, `Lap_Sec`, `Lap_Formatted`, `S1`, `S2`, `S3`, `Top_Speed`, `Max_RPM`, `Max_Lat_G`, `Max_Lon_G`, `Valid`, `HDOP`, plus `Driver_Tag` and `Min_Apex`).
     2. **`Driver_Standings`** — Formula-driven per-driver & per-track summary (`Best Valid Lap`, `Best S1..S3`, `Theoretical Best`, `Gap to Overall Best`, `Top-3 Lap Avg`, `Valid Laps`, `Top Speed`).
     3. **`Overall_Leaderboard`** — Live-ranked valid laps across all drivers and sessions highlighting `ALL-TIME RECORD` and `TRACK RECORD`.
     4. **`Stint_Breakdown`** — Formula-driven stint consistency (`StdDev Consistency`), first-to-best pace delta, average pace, and max RPM/speed per stint.
5. *(Optional Secret)*: In Apps Script **Project Settings → Script Properties**, add `WEBHOOK_SECRET` if you want to require a shared secret matching `/config.json` on the device.
6. Click **Deploy → New deployment**:
   - **Select type:** `Web app`
   - **Description:** `Rally HUD Sync v1`
   - **Execute as:** `Me`
   - **Who has access:** `Anyone` *(required so the ESP32 can POST without interactive Google OAuth cookies)*
7. Copy the generated Web App URL (`https://script.google.com/macros/s/.../exec`).

> **Note on Apps Script Redirects:** `script.google.com` responds to HTTPS `POST` requests with HTTP `302 Found` pointing to `script.googleusercontent.com`. The firmware's `SheetSyncEngine` explicitly handles this redirect (`HTTPC_DISABLE_FOLLOW_REDIRECTS` + follow `Location:` with `GET`) and only purges records from `/queue/pending_laps.jsonl` after verifying HTTP `200 OK` with `"ok":true`.

---

## 2. Configure the Device via Pit Wi-Fi AP (Recommended) or LittleFS Image

### Option A — Over-the-Air from Phone/Laptop (Zero Reflashing Needed)
1. While the vehicle is stationary (`< 3 km/h`), open the **Paddock / Setup Menu** on the T4-S3 HUD, enter **Pit Hub (`PIT / SYNC`)**, and tap **`PIT AP`**.
2. Connect your phone or laptop to the Wi-Fi network:
   - **SSID:** `RALLY-HUD-SETUP`
   - **Password:** `rally1234`
   - **URL:** `http://192.168.4.1`
3. In the captive setup portal you can:
   - Set the **Pit Wi-Fi SSID / Password**, **Google Apps Script Webhook URL**, and **Auto-Sync** toggle (writes `/config.json` on internal flash).
   - Edit all **8 Driver Profiles** (Name + 3-letter Tag).
   - Upload a custom track gate JSON file to `/tracks/` or inspect/export pending queue records.
4. Disable **Pit AP** (or drive away; the portal disables automatically if desired) and trigger **`SYNC SHEETS`** on the Track Summary screen or inside Pit Hub (`3. SYNC`).

### Option B — Pre-bake Internal Flash (`LittleFS`) Before Track Day
1. Edit [`../firmware/data/config.json`](../firmware/data/config.json) with your Wi-Fi hotspot credentials and `webhook_url`.
2. Customize [`../firmware/data/drivers.json`](../firmware/data/drivers.json) and add track gate JSONs under [`../firmware/data/tracks/`](../firmware/data/tracks/).
3. Flash the LittleFS filesystem image to internal flash with PlatformIO:
   ```bash
   pio run -d firmware -e lilygo-t4-s3 -t uploadfs
   ```
   *(Make sure you still preserve `/audio/*.wav` intact in `firmware/data/audio/` before running `uploadfs`.)*
