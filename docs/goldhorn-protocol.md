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
| **Set Master Volume** | `TCP :6600` | `setvol <0..100>\n` | `OK\n` | Controller uses direct **`1–100`** scale (`0` = mute/silent). Sync back from `status` if DSP quantizes any value. |
| **Watch Master Vol Changes** | `TCP :6600` | `idle\n` | `changed: mixer\nOK\n` | Blocks until volume changes (e.g. preset switch or app change); then query `status\n` and re-arm `idle\n` |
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

1. **Deferred Boot Wi-Fi Start:** Wi-Fi STA initialization (`WiFi.setSleep(false)`, `WiFi.setAutoReconnect(true)`) starts `1.65 s` after boot so the initial Sonic Reactor RLE intro burst runs without radio/flash contention. Reconnect kicks run every `20 s`, with repeated identical disconnect reasons deduplicated in logs every `30 s`.
2. **Four Persistent Non-Blocking TCP Sockets** (`TCP_NODELAY`, `350 ms` connect timeout, max 1 missing socket connected per `2 s` retry tick):
   - **MPD Command (`:6600`):** Consumes `OK MPD ...` banner → sends `status\n` → sends `setvol` commands and `15 s` `ping\n` keep-alives (preventing MPD's 60 s idle disconnect).
   - **MPD Idle (`:6600`):** Consumes banner → arms `idle\n` → on `changed: mixer` triggers `status\n` on the command socket and re-arms `idle\n`. Cycles `noidle\n` → `OK` → `idle\n` every `40 s` with a `5 s` watchdog reconnect.
   - **DSP Command (`:3331`):** Sends `H read=DSPmode:\n` and `SET read=DSP_MODE_NAME_LIST:\n` on connect → sends `SET DSP_SB_VOLUME` / `G setDSPmode` commands and `1 Hz` `o  heartbeat=1:\n` keep-alives.
   - **DSP Idle (`:3331`):** Sends `g read=idle:\n` to receive initial `dspmode`, `dsp_sb_vol`, `dsp_min_sb_vol`, `dsp_max_sb_vol` and subsequent pushes; waits `200 ms` quiet after each push burst before re-arming `g read=idle:\n`.
3. **State Isolation & Coalescing:**
   - MPD updates (`onMpdUpdated`) and DSP updates (`onDspUpdated`) are strictly separated so `:3331` pushes never overwrite live Master Volume.
   - Rotary adjustments coalesce at `60 ms` with a `280 ms` echo-guard window so stale echoes never fight active knob twists.
   - During a preset switch (`dspswitchmode=1:`), transient `use_dsp_sb_vol=0:` / `dsp_sb_vol=0:` lines are ignored; once `dspswitchmode=0:` arrives, the client refreshes MPD `status\n` and DSP preset maps/names.
   - Parser clamps `dsp_min_sb_vol` / `dsp_max_sb_vol` to `-60..100` (enforcing `subMin < subMax`).

---

## 2. LILYGO T-Encoder Pro UX & Interaction Design (`v0.2.0`)

### 2.1 Screens & Physical + Touch Controls

| Screen | How to Enter | Rotary Knob Turn | Physical Knob Press (`IO0`) | Touchscreen Interaction |
| :--- | :--- | :--- | :--- | :--- |
| **0. Boot Animation** *(Sonic Reactor)* | Power-on / Reboot (runs for **5 seconds**, then transitions to Master Volume) | Ignored | **Short press:** Ignored.<br>**Long press (`600 ms`):** Stops animation and opens **Settings**. | Disabled (I²C polling skipped) |
| **1. Master Volume** *(Default / Idle)* | After 5 s boot animation, or auto-return from Sub / Presets, or `Back` / Long-press from Settings | Adjusts **Master Volume** (`1–100%`) with automotive velocity scaling (`1×` slow, `2×` `<110 ms`, `3×` `<45 ms`), coalesced at `60 ms` (`setvol`). Turning while muted unmutes from `preMuteVolume`. | **Short press:** Toggles to **Subwoofer**.<br>**Long press:** Opens **Settings**. | **Double-tap** anywhere → **Mute / Unmute** (`setvol 0` / restores exact previous volume).<br>**Swipe down** or **tap `ARQ [PRO]`** → Opens **Settings**. |
| **2. Subwoofer** | Short press from Master Volume | Adjusts raw DSP subwoofer level (`subMin..subMax`, typically `0–30`, sent via `SET DSP_SB_VOLUME=X:` coalesced at `60 ms`), displayed as **`0–100%`**. | **Short press:** Toggles back to **Master Volume**.<br>**Long press:** Opens **Settings**. | **Swipe down** or **tap `ARQ [PRO]`** → Opens **Settings**.<br>*(Double-tap mute is Master Volume only.)* |
| **3. Settings** | Long-press knob, swipe down, or tap `ARQ [PRO]` from Master / Subwoofer | Scrolls Settings rows (`Presets` through `Back`) | **Short press:** Enters sub-screen (`Presets`, `Wifi Setup`), cycles option (`Buzzer`, `Bright`, `AutoDim`, `Return`), executes `Reboot`, or exits (`Back`).<br>**Long press:** Returns to **Master Volume**. | **Disabled** (I²C polling skipped — strictly rotary + press for car safety) |
| **4. Presets** | Select **`Presets`** inside **Settings** | Scrolls populated presets (`01`–`08`, slots marked `1`/`2` in `DSPmode`) plus a bottom **`← Back`** row | **Short press:** On a preset, sends `G setDSPmode=<idx>:` and **stays on Presets** updating the active `✓` checkmark in place; on `← Back`, returns to **Settings**.<br>**Long press:** Returns to **Settings**. | **Disabled** (I²C polling skipped — strictly rotary + press for car safety) |
| **5. Wi-Fi Setup (QR Portal)** | Select **`Wifi Setup`** inside **Settings** | Ignored | **Short press:** Stops portal and returns to **Settings**.<br>**Long press:** Stops portal and returns to **Master Volume**. | **Disabled** (auto-dim also paused while QR is displayed) |

> **Desk Testing Behavior:** At boot, `src/main.cpp` seeds 8 placeholder presets (`01 Daily Drive` … `08 Studio Flat`) and locally applies preset selection when offline so all UI flows can be exercised on a desk without the DSP powered on. As soon as the real Goldhorn P2 DSPA Pro connects, live preset slots and names overwrite the placeholders automatically.

### 2.2 Settings Screen Options (Persisted in ESP32 NVS Namespace `"arq_pro"`)

Settings appear in the exact order below; configurable values persist in ESP32 NVS `Preferences`:

1. **`Presets`** (`<Active Preset Name> >`) — Opens `/// PRESETS` sub-screen.
2. **`Buzzer`** (`Off` | `Mode` | `All`, default **`Mode`**) — Controls onboard piezo buzzer (`IO17`): `Off` (silent), `Mode` (button presses & mute), `All` (adds rotary click ticks).
3. **`Bright`** (`Low` `65` | `Med` `155` | `High` `255`, default **`Med`**) — Smooth-ramped AMOLED brightness via QSPI register `0x51`.
4. **`AutoDim`** (`5s` | `10s` | `15s`, default **`15s`**) — Smoothly dims AMOLED to brightness `28` after inactivity; wakes immediately on any knob turn, press, or touch (paused on `Wifi Setup`).
5. **`Return`** (`5s` | `10s`, default **`5s`**) — Auto-returns from **Subwoofer** or **Presets** back to **Master Volume** after inactivity.
6. **`Wifi Setup`** (`QR >`) — Stops STA client and launches open local AP `Goldhorn-Arq-Setup` (`192.168.4.1`) with wildcard DNS captive portal and scannable QR code (`WIFI:T:nopass;S:Goldhorn-Arq-Setup;;`):
   - Lists nearby 2.4 GHz APs with `GH-*` Goldhorn networks pinned first for 1-tap selection (XSS-safe `data-ssid` binding).
   - Saves SSID (1–32 printable chars), password (≤63 printable chars; never echoed in HTML, blank preserves saved password), and strict IPv4 DSP IP to NVS, then reconnects STA automatically.
   - Includes a streamed **Wi-Fi Debug Logs** page (`/logs`, raw download `/logs.txt`, clear `/logs/clear`) backed by LittleFS ring-buffer logs (`/wifi.log` + `/wifi.prev.log`, 48 KB × 2) with security headers (`Cache-Control: no-store`, `X-Content-Type-Options: nosniff`, `X-Frame-Options: DENY`).
7. **`Wifi Info`** (`Searching` / `Connected`, read-only) — Shows live Goldhorn link state (`Connected` in emerald `#00E676` once Wi-Fi + `:6600` + `:3331` are ready).
8. **`Reboot`** — Flushes LittleFS logs and performs a clean `ESP.restart()`.
9. **`Back`** — Returns to **Master Volume**.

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
