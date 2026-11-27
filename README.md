# Goldhorn Arq Pro (`v2026.1.0`)

Standalone, car-safe rotary knob controller running on a **LILYGO T-Encoder Pro** (ESP32-S3-R8, 390×390 circular AMOLED, hollow-shaft rotary encoder + push button, capacitive touch, piezo buzzer) to control a **Goldhorn P2 DSPA Pro** car DSP amplifier over its 2.4 GHz Wi-Fi AP (`192.168.8.1`).

> **Bit-Perfect Audio Path:** Goldhorn Arq Pro sends only plaintext ASCII control commands over `TCP :6600` (MPD) and `TCP :3331` (DSP). It never touches or modifies your digital audio stream.

---

## Screenshots

<p align="center">
  <img src="docs/screenshots/real-device.jpg" width="340" alt="Goldhorn Arq Pro running on LILYGO T-Encoder Pro" /><br/>
  <sub><i>Running on a LILYGO T-Encoder Pro (390×390 circular AMOLED)</i></sub>
</p>

*Direct 390×390 framebuffer captures over USB-C:*

| Boot Screen | Master Volume | Double-Tap Mute |
| :---: | :---: | :---: |
| <img src="docs/screenshots/boot.png" width="220" alt="Sonic Reactor Boot Screen" /> | <img src="docs/screenshots/master-volume.png" width="220" alt="Master Volume" /> | <img src="docs/screenshots/mute.png" width="220" alt="Muted Master Volume" /> |
| **Subwoofer** | **Settings** | **DSP Presets** |
| <img src="docs/screenshots/subwoofer-volume.png" width="220" alt="Subwoofer Volume" /> | <img src="docs/screenshots/settings.png" width="220" alt="Settings Menu" /> | <img src="docs/screenshots/presets.png" width="220" alt="DSP Presets" /> |

---

## Features
- **390×390 Pitch-Black Motorsport UI (LVGL 8.4):**
  - **Sonic Reactor** lossless 16-bit RGB565 RLE boot animation (intro + seamless pulsing red EQ loop) that waits for live Goldhorn DSP connection and transitions cleanly to **Master Volume** — or automatically opens **Wi-Fi Setup QR** on missing credentials, confirmed Wi-Fi auth failure, or after a **30 s** boot timeout.
  - **Mid-Drive Disconnect Protection:** Brief (`< 2.5 s`) Wi-Fi/TCP hiccups recover silently; sustained disconnects (`≥ 2.5 s`) lock out rotary/touch/short-press controls behind a pitch-black **Reconnecting** overlay with a Racing Red orbital spinner and live status (`HOLD KNOB FOR WI-FI SETUP`), dismissing automatically the instant Goldhorn reconnects.
  - True `#000000` AMOLED background, subtle `#24272D` outer bezel ring, `12 px` smooth `276°` arc with crisp `5 px` white radial needle framing `GOLDHORN` (top) and `ARQ [PRO]` (bottom), `110 px` custom Eurostile Black Italic `%` numerals, Racing Red (`#FF141E`) Master Volume, refined cockpit cyan (`#00A8C6`) Subwoofer (`0–100%`), bold red italic `MUTE` readout, full dual-layer screen slide transitions, and segmented-pill Settings cards.
  - Internal DMA SRAM double-buffers (`390×32 × 2`), FNV-1a diff-gated LVGL updates, zero idle background animations, and `80 MHz` QSPI for silky 60 fps gauge sweeps with low static DRAM (`30.2%`) and cool idle CPU usage.
- **ESP32-S3 Hardware PCNT Rotary Decoding:** Dedicated silicon pulse counter (`PCNT_UNIT_0`, 2 edges/detent) with hardware glitch filtering and asymmetric exponential velocity scaling on Goldhorn's native **`0–60`** Master Volume scale (`±1` slow precision, up to `+4×` fast ramp-up and `-6×` rapid quiet-down, instant reset on pause/reversal), coalesced at `60 ms` (`750 ms` echo guard) with exact fixed-point MPD `setvol` mapping so there is zero rounding jump or bounce-back.
- **Car-Safe Controls & BLE Media Player (iBasso DX180 / Android / iOS):**
  - **Turn knob:** Adjust Master Volume (`1–60` native Goldhorn steps on BOTH Master Volume and Media Player screens), Subwoofer (`0–100%`, mapped to DSP `0–30`), scroll DSP Presets, or navigate Settings.
  - **Short press (`IO0`):** Toggles **Player ↔ Subwoofer** when Bluetooth is connected (or **Master Volume ↔ Subwoofer** when disconnected), and selects items in menus.
  - **Media Player Screen (BLE HID Consumer Control + Optional GATT Metadata):** Automatically activates when your DX180 connects over Bluetooth — large center **Play/Pause** circle (`116 px` ring / `156 px` hit zone), Left/Right **Prev/Next** buttons + horizontal swipes, live Goldhorn `1–60` volume arc + brief `VOLUME XX` HUD on turn, and **Double-tap Mute/Unmute**.
  - **Hold knob / Swipe down / Tap `ARQ [PRO]`:** Open **Settings** (`Presets`, dedicated **`Wi-Fi`** sub-page [`Setup (QR)`, `Reconnect`, `Reset Wi-Fi`], dedicated **`Bluetooth`** sub-page [`Bluetooth` ON/OFF switch, `+ Pair New Device`, single-line `CONNECTED` & `SAVED` device list with `⋮` action popup where Arq Pro chooses which single device is allowed to connect], `Brightness`, `Auto Dim`, `Auto Return`, `Volume Unit` [`Number` default | `Percent` for both Master `0–60` and Sub `0–30`], `Buzzer`, `On Preset`, **`About`**, `Reboot`, `Back`). Main Settings `Wi-Fi` and `Bluetooth` rows display a clean green dot when connected.
- **iPhone QR Wi-Fi Captive Portal + Persistent Debug Logs:** Scan QR from `Settings → Wifi Setup` (`Goldhorn-Arq-Setup`, `192.168.4.1`) to configure SSID/password/IP in NVS or view/copy/download LittleFS Wi-Fi logs (`/logs`, `/logs.txt`, `/logs/clear`), hardened with strict input validation, non-echoed passwords, XSS-safe SSID attributes, security headers, and chunked streaming.
- **Auto-Detected Board Revisions:** Probes I²C at boot to support both LILYGO T-Encoder Pro hardware revisions (`Rev 1: SH8601 + CHSC5816 @ 0x2E` and `Rev 2: CO5300 + CST816 @ 0x15`).
- **Ignition-Safe Non-Blocking Wi-Fi & Thermal Protection:** 4 persistent TCP sockets (cmd + idle on `:6600` & `:3331`) at car-cabin `15 dBm` TX power with `1 Hz` DSP heartbeat, `15 s` MPD ping, and `40 s` MPD idle refresh watchdog. Two-stage ESP32-S3 thermal protection caps AMOLED brightness at **`80 °C`** active die (recovers `< 74 °C`) and cleanly powers off the AMOLED + radios into deep sleep at **`95 °C`** active die (or **`≥ 72 °C`** on sun-baked cold boot), showing a **`HIGH TEMP`** warning and shutting right back down if forced on while still hot (`≥ 65 °C`), or resuming automatically once cooled below `65 °C`.

---

## Project Layout
```text
include/
  app_config.h          # App name & firmware version
  pin_config.h          # Verified LILYGO T-Encoder Pro GPIO map
  lv_conf.h             # Tuned LVGL 8.4 configuration (80 KB heap)
  secrets.h.example     # Template for local git-ignored include/secrets.h
lib/
  goldhorn_protocol/    # Pure C++17 MPD :6600 & DSP :3331 formatters/parsers (unit-tested)
  ui_state/             # Pure C++17 controller state machine & rotary velocity curve (unit-tested)
  ble_media/            # NimBLE HID Consumer Control, GAP 0x2A00 resolver & NVS peer-name cache
  goldhorn_net/         # Non-blocking Wi-Fi STA + 4-socket TCP client (batched reads)
  wifi_portal/          # iPhone QR captive portal & streamed /logs web UI
  net_log/              # LittleFS rotating flash logger (/wifi.log + /wifi.prev.log)
  nvs_store/            # ESP32 Preferences persistence (settings, Wi-Fi creds & BT target)
  board_hal/            # Rev 1/Rev 2 QSPI AMOLED, I2C touch, PCNT encoder, buzzer HAL
  arq_ui/               # Modular LVGL UI (theme, core, gauge, player, menus, connectivity, boot)
src/
  main.cpp              # Main loop wiring HAL, state machine, UI, Wi-Fi & portal
test/                   # Native macOS Unity test suites (pio test -e native)
tools/
  capture_screenshot.py # Zero-dependency USB-C 390x390 PNG screenshot capture tool
docs/
  goldhorn-protocol.md  # Authoritative protocol & UX specification
  screenshots/          # On-device 390x390 AMOLED UI captures
```

---

## Setup & Flashing

### 1. Configure Goldhorn Wi-Fi Credentials (Never Committed)
Copy the template to a git-ignored `include/secrets.h`:
```bash
cp include/secrets.h.example include/secrets.h
```
Edit `include/secrets.h` with your Goldhorn P2 DSPA Pro AP SSID and password. *(You can also update SSID, password, and IP later right from `Settings → Wifi Setup` on the knob using your iPhone camera—saved credentials in NVS override `secrets.h`.)*

### 2. Run Native Unit Tests (macOS, no hardware required)
```bash
pio test -e native
```

### 3. Build & Flash over USB-C
```bash
pio run -t upload
pio device monitor
```
- USB Serial debug shortcuts: send **`M`** for live RAM/PSRAM/LVGL memory telemetry, **`L`** to dump stored LittleFS logs, **`C`** to clear logs, **`S`** to stream a raw 390×390 RGB565 screenshot.
- Capture a crisp round PNG over USB-C:
  ```bash
  python3 tools/capture_screenshot.py screenshot.png
  ```
- *(Tip: `IO0` is both the knob push-button and ESP32-S3 `BOOT` pin. If upload ever stalls, hold the knob pressed while plugging in USB-C.)*
- *(Presets come exclusively from the live Goldhorn P2 DSPA Pro over `TCP :3331` — no mock presets are seeded.)*

---

## Documentation
- [Protocol & UX Specification](docs/goldhorn-protocol.md)
- [Hardware Pinout (`include/pin_config.h`)](include/pin_config.h)
- [Project Rules & Invariants (`AGENTS.md`)](AGENTS.md)
