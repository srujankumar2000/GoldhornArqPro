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

### 1.3 Initial Sync Sequence on Boot / Reconnect
1. Connect Wi-Fi STA to Goldhorn AP (`192.168.8.1`).
2. Open `:6600` (MPD command + idle listener): read `OK MPD ...` banner → send `status\n` → parse `volume` & `mute`.
3. Open `:3331` (DSP command + idle listener):
   - Send `g read=idle:\n` → parse initial `dspmode`, `dsp_sb_vol`, `dsp_min_sb_vol`, `dsp_max_sb_vol`.
   - Send `H read=DSPmode:\n` → parse which preset slots (`0..7`) are populated (`1`/`2`) and active (`2`).
   - Send `SET read=DSP_MODE_NAME_LIST:\n` → parse live preset names for display.
4. Keep heartbeats (`o  heartbeat=1:\n`) and idle listeners running non-blockingly; ignore intermediate `use_dsp_sb_vol=0:` while `dspswitchmode=1:` is active during a preset switch, then sync fresh values once `dspswitchmode=0:`.

---

## 2. LILYGO T-Encoder Pro UX & Interaction Design

### 2.1 Screens & Physical + Touch Controls

| Screen | How to Enter | Rotary Knob Turn | Physical Knob Press (`IO0`) | Touchscreen Interaction |
| :--- | :--- | :--- | :--- | :--- |
| **1. Master Volume** *(Default / Idle)* | Boot default, or after selecting a preset / idle auto-return | Adjusts **Master Volume** (`1–100`) immediately (`setvol`) | Moves to **Subwoofer Volume** screen | **Double-tap** anywhere on dial → **Mute / Unmute** *(stores previous volume & sets `setvol 0` or mute command; restores exact previous volume on unmute)*. Small Settings icon (or swipe down) opens **Settings**. |
| **2. Subwoofer Volume** | Single press from Master Volume | Adjusts **Subwoofer Volume** (`0–30`) immediately (`SET DSP_SB_VOLUME=X:`) | Moves to **Presets** screen | **Double-tap** → Mute / Unmute |
| **3. Presets** | Single press from Subwoofer Volume | Scrolls through populated presets (`1`/`2` in `DSPmode`), highlighting focused item (active preset clearly badged) | Selects & activates highlighted preset (`G setDSPmode=<idx>:`) and returns to Master Volume | **Swipe** vertically to scroll preset list; **tap** any preset to select & activate it |
| **4. Settings** | Tap Settings icon (or long-press knob / swipe down from Volume) | Scrolls settings / adjusts selected setting value | Enters / toggles / confirms setting | Tap/swipe settings items directly; **Back** returns to Master Volume |

### 2.2 Settings Screen Options (Persisted in ESP32 NVS `Preferences`)

User can configure all display and feedback preferences right on the device:
1. **Buzzer Feedback:** `Off` / `Mode Switch` / `All Clicks` *(uses onboard buzzer on `IO17`)*
2. **Brightness:** `Low` / `Medium` / `High` *(or stepped % slider for AMOLED)*
3. **Auto-Dim After Idle:** `Off` / `10s` / `30s` / `60s` *(dims AMOLED cleanly for night driving; wakes instantly on any knob turn, press, or touch)*
4. **Auto-Return to Volume:** `Off` / `5s` / `10s` *(returns from Sub / Presets back to Master Volume after inactivity)*
5. **Volume Step Size:** `1` / `2` *(steps per rotary detent)*
6. **Wi-Fi Setup & Debug Logs (iPhone QR Captive Portal):** Launches temporary local AP `Goldhorn-Arq-Setup` (`192.168.4.1`) and displays a scannable QR code (`WIFI:T:nopass;S:Goldhorn-Arq-Setup;;`) right on the AMOLED. Scanning with iPhone Camera auto-joins and pops up a captive web page listing nearby `GH-*` Goldhorn APs so SSID, password, and DSP IP can be updated in NVS with zero on-screen keyboard. Also includes a **View / Copy / Download Wi-Fi Debug Logs** page (`/logs`) reading persistent LittleFS logs (`/wifi.log` + `/wifi.prev.log`) capturing Wi-Fi disconnect reasons, RSSI, TCP `:6600`/`:3331` socket events, and DSP protocol traffic across ignition cycles.
7. **Device Info (Read-Only):** Wi-Fi status, Goldhorn IP (`192.168.8.1`), RSSI signal strength, active firmware version

### 2.3 Visual Design Notes (390 × 390 Round AMOLED)
- True black `#000000` background for zero glare in a dark car cabin.
- Distinct accent colors per screen so a split-second glance confirms the active mode:
  - **Master Volume:** Electric Cyan / White arc + huge tabular numeral (`1–100`), red `MUTED` badge when muted, subtle footer showing active Preset name & Sub level.
  - **Subwoofer Volume:** Warm Amber / Orange arc + large `SUB` label & `0–30` numeral.
  - **Presets:** High-contrast scrollable vertical list with active preset highlighted (green dot/border) and knob-focused item framed cleanly.
  - **Connecting / Disconnected:** Clean subtle reconnecting ring (never blocks knob/settings access).
