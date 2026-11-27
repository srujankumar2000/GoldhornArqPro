# Goldhorn Arq Pro — Protocol & Controller UX Specification

This document is the authoritative specification for **Goldhorn Arq Pro**, a standalone rotary controller running on a **LILYGO T-Encoder Pro** communicating with a **Goldhorn P2 DSPA Pro** (`hardwareversion=1.2`, `softwareversion=3.2.0`) over 2.4 GHz Wi-Fi (`Device acts as AP` mode).

> **Personal Use Only:** Built for personal car-audio use. Store Wi-Fi credentials in a local git-ignored `include/secrets.h` (never commit SSID/password).

---

## 1. Verified Goldhorn P2 DSPA Pro Wi-Fi Protocol (`192.168.8.1`)

- **Network:** 2.4 GHz Wi-Fi AP (`Device acts as AP`), fixed DSP IP: **`192.168.8.1`**
- **Wire Format:** 100% plaintext ASCII — **no encryption, no authentication, no checksums**
- **Multi-Client Safe:** Goldhorn accepts 5+ simultaneous TCP connections on `:6600` and `:3331`, so the official Goldhorn tuning app continues working even while the controller is connected.
- **Line Endings:**
  - `TCP :6600` (MPD 0.20.0): commands and responses end with `\n`
  - `TCP :3331` (DSP control): commands and responses end with `:\n`

### 1.1 Complete Command & Response Table

| Action | Protocol & Port | Input (`Controller -> DSP`) | Exact Response (`DSP -> Controller`) | Notes |
| :--- | :--- | :--- | :--- | :--- |
| **Device Discovery** *(optional)* | `UDP :8888` | `goldhorn` | `companyname=goldhorn:productname=P2 DSPA PRO:hardwaretype=9:hardwareversion=1.2:softwareversion=3.2.0:...` | Optional; IP is fixed `192.168.8.1` in AP mode |
| **MPD Connect Banner** | `TCP :6600` | *(on TCP connect)* | `OK MPD 0.20.0\n` | Read/consume banner before sending commands |
| **Read Master Vol & Mute** | `TCP :6600` | `status\n` | `mute: 0\n...\nvolume: 85\n...\nOK\n` | Live Master Volume (`0–100`) and mute flag (`0`/`1`) |
| **Set Master Volume** | `TCP :6600` | `setvol <0..100>\n` | `OK\n` | Goldhorn hardware has **`0–60`** steps (`VOLUME_LEVEL_MAX=60`) and snaps MPD volume via `((vol + 1) * 60) / 100`. Controller operates natively on **`0–60`** (`0` = mute, `1–60` active) and sends exact fixed-point `round(step * 100 / 60)` values (`0, 2, 3, 5, ..., 98, 100`) for zero delayed bounce-back. |
| **Watch Master Vol Changes** | `TCP :6600` | `idle mixer\n` | `changed: mixer\nOK\n` | Subsystem-filtered (`mixer` only so player/track changes never wake or strand the idle socket); re-arms `idle mixer\n` after every `OK`/`ACK`. |
| **Heartbeat / Keep-Alive** | `TCP :3331` | `o  heartbeat=1:\n` | `result=ok:\n` | Note **two spaces** after `o`; ~1 Hz keep-alive |
| **Read Live Sub Vol & Preset / Watch Push** | `TCP :3331` | `g read=idle:\n` | `lineinmode=device:\n...\ndspmode=0:\nuse_dsp_sb_vol=1:\ndsp_sb_vol=28:\nexist_dsp_sb_vol=1:\ndsp_max_sb_vol=30:\ndsp_min_sb_vol=0:\n...` | First call returns initial DSP state immediately; subsequent calls block until next DSP change (re-send after each push) |
| **Read Config Limits** | `TCP :3331` | `SET read=ConfigValue:\n` | 23 `key=value:` lines (see §1.2) | Static limits & feature flags |
| **Set Subwoofer Volume** | `TCP :3331` | `SET DSP_SB_VOLUME=<0..30>:\n` | `dsp_sb_vol=<0..30>:\n` | Direct integer `0–30` |
| **Read Preset Slot Map** | `TCP :3331` | `H read=DSPmode:\n` | `DSPmode=21111110:\n` | 8 digits (Presets 1–8): `2` = active, `1` = saved, `0` = empty |
| **Read Custom Preset Names** | `TCP :3331` | `SET read=DSP_MODE_NAME_LIST:\n` | `DSP_MODE_NAME_LIST=Name1/Name2/.../:\n` | Slash-separated (`/`) custom names in slot order `0..7` |
| **Switch DSP Preset** | `TCP :3331` | `G setDSPmode=<0..7>:\n` | `dspswitchmode=1:\nuse_dsp_sb_vol=0:\n...\ndspswitchmode=0:\ndspmode=<idx>:\nuse_dsp_sb_vol=1:\ndsp_sb_vol=<val>:\n...` | `0` = Preset 1, `1` = Preset 2, etc.; DSP also pushes `changed: mixer` on `:6600` with the preset's saved Master Volume |

### 1.2 Full `SET read=ConfigValue:` Response (Captured from P2 DSPA Pro)

```text
HasNoSignalTime=0:
NoSignalTimeMin=2:
NoSignalTimeMax=20:
NoSignalTimeDefault=8:
HasLineinMode=0:
HasLineinModeAux=1:
HasLineinModeAuto=0:
HasEq=0:
ShowEqSwitchButton=0:
HasSpdif=0:
HasDop=0:
HasSystemVolumeRegulate=0:
HasMultiSystemVolumeRegulate=0:
HasAmplifier=0:
VOLUME_LEVEL_MAX=60:
VOLUME_LEVEL_DEFAULT=50:
HasCarPresetVolume=0:
HasDsp=1:
HasBluetooth=1:
exist_dsp_sb_vol=1:
dsp_mode_name_support=1:
dsp_max_sb_vol=30:
dsp_min_sb_vol=0:
```

### 1.3 Initial Sync, Socket Architecture & Reliability

1. **Deferred Boot Wi-Fi Start, Car-Cabin TX Power & Auth-Fail Detection:** Wi-Fi STA initialization (`WiFi.setSleep(WIFI_PS_MIN_MODEM)` for ESP32-S3 Wi-Fi + BLE coexistence, `WiFi.setTxPower(WIFI_POWER_15dBm)` for cooler cabin operation, `WiFi.setAutoReconnect(true)`) starts `1.65 s` after boot so the initial Sonic Reactor RLE intro burst runs without radio/flash contention. Reconnect kicks run every `20 s`, repeated identical disconnect reasons are deduplicated in logs every `30 s`, and 2 consecutive auth failures (`reason 15` `4WAY_HANDSHAKE_TIMEOUT` or `reason 202` `AUTH_FAIL`) flag `authFailed()` for immediate Wi-Fi Setup QR fallback.
   - **Two-Stage Thermal Protection (`ThermalGuard`):** Polls ESP32-S3 internal die temperature every `5 s` (calibrated to the T-Encoder Pro's live `~61.6 °C` active die baseline). Stage 1 (`≥ 80 °C` active die, recovers `< 74 °C`) caps AMOLED brightness to `Low (65)`. Stage 2 (2 consecutive samples `≥ 95 °C` active die, or `≥ 72 °C` on a sun-baked cold boot) stops Wi-Fi/BLE, shows a 3.5 s **`HIGH TEMP`** warning, powers off the AMOLED (`LCD_VCI_EN = LOW`), and enters Deep Sleep (`ext0` wake on `IO0` + silent 60 s cool-down check). Forcing switch-on while still hot (`≥ 65 °C` from thermal sleep or `≥ 72 °C` on cold boot) displays the **`HIGH TEMP`** warning and immediately shuts back down; once cooled below `65 °C`, it resumes normally.
2. **Four Persistent Non-Blocking TCP Sockets** (`TCP_NODELAY`, `350 ms` connect timeout, `60 ms` chained bring-up on success / `2 s` retry backoff on failure, max 1 missing socket per tick):
   - **MPD Command (`:6600`):** Consumes `OK MPD ...` banner → sends `status\n` → sends `setvol` commands and `15 s` `ping\n` keep-alives (preventing MPD's 60 s idle disconnect).
   - **MPD Idle (`:6600`):** Consumes banner → arms `idle mixer\n` → on `changed: mixer` triggers `status\n` on the command socket and always re-arms `idle mixer\n` on any `OK`/`ACK`. Cycles `noidle\n` → `OK` → `idle mixer\n` every `40 s` with a `5 s` watchdog reconnect.
   - **DSP Command (`:3331`):** Sends `H read=DSPmode:\n` and `SET read=DSP_MODE_NAME_LIST:\n` on connect → sends `SET DSP_SB_VOLUME` / `G setDSPmode` commands and `1 Hz` `o  heartbeat=1:\n` keep-alives.
   - **DSP Idle (`:3331`):** Sends `g read=idle:\n` to receive initial `dspmode`, `dsp_sb_vol`, `dsp_min_sb_vol`, `dsp_max_sb_vol` and subsequent pushes; waits `200 ms` quiet after each push burst before re-arming `g read=idle:\n`.
3. **State Isolation & Coalescing:**
   - MPD updates (`onMpdUpdated`) and DSP updates (`onDspUpdated`) are strictly separated so `:3331` pushes never overwrite live Master Volume.
   - Rotary adjustments coalesce at `60 ms` with a `750 ms` echo-guard window so delayed DSP mixer syncs never fight active knob twists.
   - During a preset switch (`dspswitchmode=1:`), transient `use_dsp_sb_vol=0:` / `dsp_sb_vol=0:` lines are ignored; once `dspswitchmode=0:` arrives (deduplicated across back-to-back bursts), the client refreshes MPD `status\n` and DSP preset maps/names.
   - Parser clamps `dsp_min_sb_vol` / `dsp_max_sb_vol` to `-60..100` (enforcing `subMin < subMax`).

---

## 2. LILYGO T-Encoder Pro UX & Interaction Design (`v2026.1.0`)

### 2.1 Screens & Physical + Touch Controls

| Screen | How to Enter | Rotary Knob Turn | Physical Knob Press (`IO0`) | Touchscreen Interaction |
| :--- | :--- | :--- | :--- | :--- |
| **0. Boot Animation** *(Sonic Reactor)* | Power-on / Reboot (plays intro `0–1.65 s`, then seamlessly loops pulsing red EQ bars while connecting to Goldhorn) | Ignored | **Short press:** Ignored.<br>**Long press (`600 ms`):** Stops animation and opens **Wi-Fi Setup (QR)**. | Disabled (I²C polling skipped). Auto-transitions to **Master Volume** once Wi-Fi + `:6600` + `:3331` are ready, or auto-opens **Wi-Fi Setup (QR)** on missing creds, confirmed Wi-Fi auth failure, or **30 s** timeout. |
| **1. Master Volume** *(Default when BLE disconnected)* | Automatically after Goldhorn connects (when Bluetooth is disconnected), auto-return, or `Back` / Long-press from Settings | Adjusts **Master Volume** on Goldhorn's native **`1–60`** hardware step scale with asymmetric exponential velocity scaling (`±1` slow, up to `+4×` fast up and `-6×` rapid down; resets instantly on pause or direction reversal), coalesced at `60 ms` and mapped to exact fixed-point MPD `setvol` values (`round(step * 100 / 60)`). Turning while muted unmutes from `preMuteVolume`. | **Short press:** Toggles to **Subwoofer**.<br>**Long press:** Opens **Settings**. | **Double-tap** anywhere → **Mute / Unmute** (`setvol 0` / restores exact previous step).<br>**Swipe down** or **tap `ARQ [PRO]`** → Opens **Settings**. |
| **2. Subwoofer** | Short press from Master Volume or Media Player | Adjusts raw DSP subwoofer level (`subMin..subMax`, typically `0–30`, sent via `SET DSP_SB_VOLUME=X:` coalesced at `60 ms`), displayed as **`0–100%`**. | **Short press:** Returns to **Media Player** (when Bluetooth is connected) or **Master Volume** (when disconnected).<br>**Long press:** Opens **Settings**. | **Swipe down** or **tap `ARQ [PRO]`** → Opens **Settings**.<br>*(Double-tap mute is Master Volume & Player only.)* |
| **3. Media Player** *(Default when BLE connected)* | Automatically active whenever Bluetooth is connected (e.g., iBasso DX180), auto-return, or `Back` / Long-press from Settings | Adjusts **Master Volume** (`1–60` on Goldhorn DSP) directly around the perimeter Racing Red arc + white radial needle, flashing **`VOLUME XX`** briefly (`1.2 s`) at the top while turning. | **Short press:** Toggles straight to **Subwoofer** (2-screen **`Player ↔ Subwoofer`** loop, no redundant Master Volume screen).<br>**Long press:** Opens **Settings**. | **Tap center** (large `116 px` ring / `156 px` hit zone; displays combined **`▶⏸`** on 1-way BLE HID devices like stock DX180, or exact dynamic **`▶`/`⏸`** when live metadata is active) → **Play / Pause**.<br>**Tap Left / Swipe from Left (rightward)** → **Previous Track**.<br>**Tap Right / Swipe from Right (leftward)** → **Next Track**.<br>**Double-tap** → **Mute / Unmute** Master Volume.<br>**Swipe down** or **tap `ARQ [PRO]`** → Opens **Settings**. |
| **4. Settings** | Long-press knob, swipe down, or tap `ARQ [PRO]` from Master / Subwoofer / Player | Scrolls Settings rows (`Presets` through `Back`) | **Short press:** Enters sub-screen (`Presets`, `Wi-Fi`, `Bluetooth`), cycles option (`Buzzer`, `Bright`, `AutoDim`, `Return`, `On Preset`), executes `Reboot`, or exits (`Back`).<br>**Long press:** Returns to active home screen (**Player** if BLE connected, else **Master Volume**). | **Disabled** (I²C polling skipped — strictly rotary + press for car safety) |
| **5. Presets** | Select **`Presets`** inside **Settings** | Scrolls live DSP-populated presets (`01`–`08`, slots marked `1`/`2` in `DSPmode`) plus a bottom **`← Back`** row | **Short press:** On a preset, sends `G setDSPmode=<idx>:` and follows `On Preset` (`Stay` on Presets updating `✓` in place, return to `Settings`, or jump to default idle screen); on `← Back`, returns to **Settings**.<br>**Long press:** Returns to **Settings**. | **Disabled** (I²C polling skipped — strictly rotary + press for car safety) |
| **6. Wi-Fi Setup (QR Portal)** | Auto-opened if boot fails (`NoCredentials`, auth fail, or `30 s` timeout), Long-press during Boot/Reconnecting, `Settings → Wifi Setup`, or `Settings → Reset Wi-Fi` | Ignored | **Short press / Long press:** Stops portal, resumes BLE advertising, restarts STA, and shows **Connecting / Reconnecting** overlay until Goldhorn connects. | **Disabled** (auto-dim paused while QR is displayed). Saving new credentials stops portal, shows **Connecting**, and moves straight to default idle screen once Goldhorn connects (re-opens QR after `30 s` or auth failure). |
| **7. Reconnecting Overlay** *(Mid-Drive Disconnect)* | Automatically shown if Wi-Fi or DSP (`:6600`/`:3331`) stays disconnected for `≥ 2.5 s` mid-drive (brief `< 2.5 s` hiccups reconnect silently) | **Locked / Ignored** | **Short press:** Locked / Ignored.<br>**Long press (`600 ms`):** Opens **Wi-Fi Setup (QR)**. | **Disabled** (I²C polling skipped). Displays Racing Red orbital spinner, live stage (`Connecting Wi-Fi...` / `Connecting DSP...`), SSID, and `HOLD KNOB FOR WI-FI SETUP`; auto-dismisses the instant Goldhorn reconnects. |

> **Live DSP Presets Only:** Presets and their custom names come exclusively from the live Goldhorn P2 DSPA Pro (`H read=DSPmode:` and `SET read=DSP_MODE_NAME_LIST:`). No mock/placeholder preset names are seeded in firmware.

### 2.2 Settings Screen Options (Persisted in ESP32 NVS Namespace `"arq_pro"`)

Settings appear in the exact order below; configurable values persist in ESP32 NVS `Preferences`:

1. **`Presets`** (two-line card: icon + `PRESET` on top, full active preset name on bottom, right arrow `>` vertically centered) — Opens `/// PRESETS` sub-screen.
2. **`Wi-Fi`** (shows a `#00E676` green dot next to `>` when connected, or just `>` when disconnected) — Opens the dedicated **`WI-FI`** sub-page showing live link status & SSID plus:
   - **`Setup (QR)`** — Launches open local AP `Goldhorn-Arq-Setup` (`192.168.4.1`) with wildcard DNS captive portal, QR code (`WIFI:T:nopass;S:Goldhorn-Arq-Setup;;`), and streamed `/logs` web viewer.
   - **`Reconnect`** — Restarts Wi-Fi STA cleanly.
   - **`Reset Wi-Fi`** — Clears saved NVS Wi-Fi credentials and opens the QR Setup portal immediately.
   - **`← Back`** — Returns to Settings.
3. **`Bluetooth`** (shows a `#00E676` green dot next to `>` when connected, or just `>` when disconnected) — Opens the dedicated **`/// BLUETOOTH`** sub-page (new device pairing happens exclusively from this screen; Arq Pro enforces single-device connection and remembers the user-selected target device in NVS `"bt_pref"`):
   - **`Bluetooth`** — Master ON/OFF pill switch (persisted in NVS `"bt_en"`). Turning OFF disconnects and stops BLE advertising cleanly; turning ON resumes connecting strictly to the chosen target device.
   - **`+ Pair New Device >`** — Crimson-bordered pill that disconnects any active peer and enters 60 s discoverable pairing mode (`Goldhorn Arq Pro`, standard BLE HID Consumer Control `0xCD`/`0xB5`/`0xB6` + optional GATT metadata `A4C10001-...`). The newly paired device automatically becomes the active target, and Arq Pro reads its real GAP Device Name (`0x2A00`) and caches it in NVS `"arq_ble"`.
   - **`| CONNECTED` (max 1) & `| SAVED`** — Clean single-line device rows showing only **Device Name** + a **`⋮` (3-vertical-dots)** button. Pressing a device opens a floating rotary action popup with **`Disconnect` / `Connect`** (selecting `Connect` on a saved device persists it as the active target in NVS, disconnects any previous peer, and rejects non-selected bonded peers), **`Forget`** (removes that individual bond via `NimBLEDevice::deleteBond`), and **`Cancel`**.
   - **`← Back`** — Stops pairing mode and returns to Settings.
4. **`Brightness`** (`Low` `65` | `Medium` `155` | `High` `255`, default **`Medium`**) — Smooth-ramped AMOLED brightness via QSPI register `0x51`.
5. **`Auto Dim`** (`Off` | `5s` | `10s` | `15s`, default **`15s`**) — Smoothly dims AMOLED to brightness `28` after inactivity (`Off` disables dimming); wakes immediately on any knob turn, press, or touch (paused on `Wifi Setup`).
6. **`Auto Return`** (`5s` | `10s`, default **`5s`**) — Auto-return inactivity timer (automatically returns to **Player** when Bluetooth is connected, or **Master Volume** when disconnected).
7. **`Volume Unit`** (`Number` | `Percent`, default **`Number`**, persisted in NVS `"vol_disp"`) — Controls readout format for **both** Master Volume (`0–60` vs `0–100%`, including Player HUD) and Subwoofer (`0–30` vs `0–100%`).
8. **`Buzzer`** (`Off` | `Mode` | `All`, default **`Mode`**) — Controls onboard piezo buzzer (`IO17`): `Off` (silent), `Mode` (button presses & mute), `All` (adds rotary click ticks).
9. **`On Preset`** (`Stay` | `Settings` | `Home`, default **`Stay`**) — Controls navigation immediately after selecting a preset: stay on `/// PRESETS`, return to `/// SETTINGS`, or return straight to the active home screen (**Player** if BLE connected, else **Master Volume**).
10. **`About`** (`>`) — Opens the minimal motorsport **About** page displaying `///`, `GOLDHORN ARQ [PRO]`, firmware `Version`, `— CREATOR —` (`Sai Srujan Kumar Dommati`), and a crimson-bordered `< Back` pill. Short-press or long-press returns to Settings.
11. **`Reboot`** — Flushes LittleFS logs and performs a clean `ESP.restart()`.
12. **`Back`** — Returns to the active home screen (**Player** when BLE connected, else **Master Volume**).

### 2.3 Visual Design Notes (390 × 390 Round AMOLED — Motorsport Red & Carbon)

- **Canvas & Bezel:** True pitch-black `#000000` background for zero night-driving glare, framed by a subtle `386×386` `2 px` dark metallic edge ring (`#24272D`).
- **Gauge Geometry:** `350×350` smooth rounded `12 px` arc spanning `276°` (`132° → 48°`) over a `#202226` track with a `5 px` crisp white radial tick-bar needle, driven by a 60 fps spring damper (`390×32 × 2` internal DMA SRAM buffers at `80 MHz` QSPI).
- **Branding & Typography:** Exact `GOLDHORN` wordmark at top, flanked mode label (`— MASTER VOLUME —` / `— SUBWOOFER —`), `110 px` custom **Eurostile Black Italic** white percentage numerals (`0–100%`), and bottom `ARQ [PRO]` logo nestled symmetrically between the `276°` arc tips.
- **Screen Accents:**
  - **Master Volume:** Racing Red (`#FF141E`) arc & flanking dashes. Double-tap mute replaces `0%` with a bold red motorsport-italic **`MUTE`** graphic.
  - **Subwoofer:** Refined, car-safe cockpit cyan (`#00A8C6`) arc & flanking dashes, displaying `0–100%`.
  - **Presets (`/// PRESETS`):** Dark carbon cards (`#13151A → #1B1E25`) with solid Racing Red focus bar (`#FF141E → #CC0D16`), `01`–`08` slot indices, active `✓` checkmark, bottom `← Back` row, up/down scroll chevrons, and right-side red scrollbar.
  - **Settings (`/// SETTINGS`):** Dark carbon pill rows with deep crimson horizontal glow (`#48070D → #1A0507`) + `2 px` Racing Red border on the focused item, icons, right-aligned values, scroll chevrons, and right-side red scrollbar.
  - **Preset Switching Overlay:** `376×376` Racing Red orbital spinner active while `dspswitchmode=1`.
