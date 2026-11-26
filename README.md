# Goldhorn Arq Pro (`v0.2.0`)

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
  - 5-second **Sonic Reactor** lossless 16-bit RGB565 RLE boot animation transitioning cleanly to **Master Volume**.
  - True `#000000` AMOLED background, subtle `#24272D` outer bezel ring, `12 px` smooth `276°` arc with crisp `5 px` white radial needle framing `GOLDHORN` (top) and `ARQ [PRO]` (bottom), `110 px` custom Eurostile Black Italic `%` numerals, Racing Red (`#FF141E`) Master Volume, refined cockpit cyan (`#00A8C6`) Subwoofer (`0–100%`), and bold red italic `MUTE` readout.
  - Internal DMA SRAM double-buffers (`390×32 × 2`), FNV-1a diff-gated LVGL updates, and `80 MHz` QSPI for silky 60 fps gauge sweeps with low static DRAM (`30.0%`) and cool idle CPU usage.
- **ESP32-S3 Hardware PCNT Rotary Decoding:** Dedicated silicon pulse counter (`PCNT_UNIT_0`, 2 edges/detent) with hardware glitch filtering and automotive velocity scaling (`1×`/`2×`/`3×`) on Master Volume, coalesced at `60 ms` (`280 ms` echo guard) so TCP stays smooth and flood-free.
- **Car-Safe Controls:**
  - **Turn knob:** Adjust Master Volume (`1–100%`), Subwoofer (`0–100%`, mapped to DSP `0–30`), scroll DSP Presets, or navigate Settings.
  - **Short press (`IO0`):** Toggle **Master Volume ↔ Subwoofer**, select items in Settings/Presets (selecting a preset updates the active `✓` checkmark in place without leaving Presets).
  - **Double-tap screen (Master Volume only):** Instant **Mute / Unmute** with exact previous-volume restoration.
  - **Hold knob / Swipe down / Tap `ARQ [PRO]`:** Open **Settings** (`Presets`, `Buzzer`, `Bright`, `AutoDim`, `Return`, `Wifi Setup`, `Wifi Info`, `Reboot`, `Back` — strictly rotary + press inside Settings & Presets; persisted in NVS `"arq_pro"` with defaults `Buzzer: Mode`, `Bright: Med`, `AutoDim: 15s`, `Return: 5s`).
- **iPhone QR Wi-Fi Captive Portal + Persistent Debug Logs:** Scan QR from `Settings → Wifi Setup` (`Goldhorn-Arq-Setup`, `192.168.4.1`) to configure SSID/password/IP in NVS or view/copy/download LittleFS Wi-Fi logs (`/logs`, `/logs.txt`, `/logs/clear`), hardened with strict input validation, non-echoed passwords, XSS-safe SSID attributes, security headers, and chunked streaming.
- **Auto-Detected Board Revisions:** Probes I²C at boot to support both LILYGO T-Encoder Pro hardware revisions (`Rev 1: SH8601 + CHSC5816 @ 0x2E` and `Rev 2: CO5300 + CST816 @ 0x15`).
- **Ignition-Safe Non-Blocking Wi-Fi:** 4 persistent TCP sockets (cmd + idle on `:6600` & `:3331`) with split MPD/DSP callbacks, `1 Hz` DSP heartbeat (`o  heartbeat=1:`), `15 s` MPD ping, `40 s` MPD idle refresh watchdog, and automatic recovery.

---

## Project Layout
```text
include/
  app_config.h          # App name & firmware version
  pin_config.h          # Verified LILYGO T-Encoder Pro GPIO map
  lv_conf.h             # Tuned LVGL 8.4 configuration (48 KB heap)
  secrets.h.example     # Template for local git-ignored include/secrets.h
lib/
  goldhorn_protocol/    # Pure C++17 MPD :6600 & DSP :3331 formatters/parsers (unit-tested)
  ui_state/             # Pure C++17 controller state machine & coalescing (unit-tested)
  goldhorn_net/         # Non-blocking Wi-Fi STA + 4-socket TCP client
  wifi_portal/          # iPhone QR captive portal & streamed /logs web UI
  net_log/              # LittleFS rotating flash logger (/wifi.log + /wifi.prev.log)
  nvs_store/            # ESP32 Preferences persistence (settings + Wi-Fi credentials)
  board_hal/            # Rev 1/Rev 2 QSPI AMOLED, I2C touch, PCNT encoder, buzzer HAL
  arq_ui/               # Motorsport LVGL screens, RLE boot player, Eurostile font & assets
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
- *(Desk testing note: 8 placeholder presets are seeded at boot when offline so you can test the UI without the car DSP; they are overwritten automatically once the Goldhorn P2 DSPA Pro connects.)*

---

## Documentation
- [Protocol & UX Specification](docs/goldhorn-protocol.md)
- [Hardware Pinout (`include/pin_config.h`)](include/pin_config.h)
- [Project Rules & Invariants (`AGENTS.md`)](AGENTS.md)
