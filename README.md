# Goldhorn Arq Pro

Standalone, car-safe rotary knob controller running on a **LILYGO T-Encoder Pro** (ESP32-S3-R8, 390×390 circular AMOLED, hollow-shaft rotary encoder + push button, capacitive touch, piezo buzzer) to control a **Goldhorn P2 DSPA Pro** car DSP amplifier over its 2.4 GHz Wi-Fi AP (`192.168.8.1`).

> **Bit-Perfect Audio Path:** Goldhorn Arq Pro sends only control commands over `TCP :6600` (MPD) and `TCP :3331` (DSP). It never touches or modifies your digital audio stream.

---

## Features
- **390×390 Pitch-Black Motorsport UI (LVGL 8.4):**
  - 5-second **Sonic Reactor** lossless RGB565 RLE boot animation transitioning cleanly to **Master Volume**.
  - True `#000000` AMOLED background with Racing Red (`Master Volume`), refined cockpit cyan (`Subwoofer`), `110 px` Eurostile Black Italic percentage numerals, and bold red `MUTE` readout.
  - Diff-gated LVGL updates, internal DMA SRAM double-buffers, and 80 MHz QSPI for silky 60 fps gauge sweeps with minimal idle CPU usage.
- **ESP32-S3 Hardware PCNT Rotary Decoding:** Dedicated silicon pulse counter with hardware glitch filtering and velocity scaling on Master Volume, coalesced at ~60 ms so TCP stays smooth and flood-free.
- **Car-Safe Controls:**
  - **Turn knob:** Adjust Master Volume (`1–100%`), Subwoofer (`0–100%`), scroll DSP Presets, or navigate Settings.
  - **Short press (`IO0`):** Toggle **Master Volume ↔ Subwoofer**, select items in Settings/Presets (selecting a preset updates the active checkmark in place).
  - **Double-tap screen (Master Volume only):** Instant **Mute / Unmute** with exact previous-volume restoration.
  - **Hold knob / Swipe down / Tap `ARQ PRO`:** Open **Settings** (`Presets`, `Buzzer`, `Bright`, `AutoDim`, `Return`, `Wifi Setup`, `Wifi Info`, `Reboot`, `Back` — rotary + press only inside Settings & Presets; persisted in NVS `Preferences`).
- **iPhone QR Wi-Fi Captive Portal + Persistent Debug Logs:** Scan QR from `Settings → Wifi Setup` to configure SSID/IP or view/download LittleFS Wi-Fi logs (hardened with strict input validation, XSS-safe attributes, and chunked streaming).
- **Auto-Detected Board Revisions:** Probes I²C at boot to support both LILYGO T-Encoder Pro hardware revisions (`Rev 1: SH8601 + CHSC5816 @ 0x2E` and `Rev 2: CO5300 + CST816 @ 0x15`).
- **Ignition-Safe Non-Blocking Wi-Fi:** Persistent `:6600` + `:3331` sockets with 1 Hz DSP heartbeat (`o  heartbeat=1:`), 15 s MPD keep-alive, 40 s idle watchdog, and automatic recovery.

---

## Setup & Flashing

### 1. Configure Goldhorn Wi-Fi Credentials (Never Committed)
Copy the template to a git-ignored `include/secrets.h`:
```bash
cp include/secrets.h.example include/secrets.h
```
Edit `include/secrets.h` with your Goldhorn P2 DSPA Pro AP SSID and password.

### 2. Run Native Unit Tests (macOS, no hardware required)
```bash
pio test -e native
```

### 3. Build & Flash over USB-C
```bash
pio run -t upload
pio device monitor
```
- USB Serial debug shortcuts: send **`M`** for live RAM/PSRAM/LVGL memory telemetry, **`L`** to dump stored LittleFS logs, **`C`** to clear logs.
- *(Tip: `IO0` is both the knob push-button and ESP32-S3 `BOOT` pin. If upload ever stalls, hold the knob pressed while plugging in USB-C.)*

---

## Documentation
- [Protocol & UX Specification](docs/goldhorn-protocol.md)
- [Hardware Pinout (`include/pin_config.h`)](include/pin_config.h)
