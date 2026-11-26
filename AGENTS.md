# Goldhorn Arq Pro — Project Rules & Guidelines

## 1. Mission & Hardware Target

This personal-use project builds a standalone, car-safe rotary knob controller on a **LILYGO T-Encoder Pro** to control a **Goldhorn P2 DSPA Pro** car DSP amplifier over its built-in **2.4 GHz Wi-Fi AP** (`Device acts as AP`, `192.168.8.1`).

### Target Hardware: LILYGO T-Encoder Pro
- **MCU:** ESP32-S3-R8 (Dual-core 240 MHz, 16 MB Flash, 8 MB OPI PSRAM, 2.4 GHz Wi-Fi)
- **Display:** Circular **390 × 390 AMOLED** (QSPI driver `SH8601` / `CO5300` — verify exact board revision against official `Xinyuan-LilyGO/T-Encoder-Pro` repo before locking pin constants)
- **Touch:** Capacitive I2C touch (`CHSC5816` / `CST816` — verify against official LILYGO repo)
- **Controls:** Mechanical rotary encoder (`IO1` / `IO2`), physical push-button (`IO0`), built-in buzzer (`IO17`)
- **Power:** Front-panel ignition-switched **USB-C (5V)** — **no LiPo battery** inside the hot car cabin

## 2. Hard Invariants

1. **Bit-Perfect Audio Path Stays Untouched:** This module only sends DSP control commands over Wi-Fi (`TCP :6600` and `TCP :3331`). It never handles or modifies audio streams.
2. **Protocol Single Source of Truth:** `docs/goldhorn-protocol.md` is authoritative for all Goldhorn TCP/UDP commands, state transitions, and UX flows. Keep it updated whenever behavior changes.
3. **Never Commit Wi-Fi Credentials:** Store Goldhorn Wi-Fi SSID and password exclusively in a git-ignored `include/secrets.h`, and commit only `include/secrets.h.example` with placeholders.
4. **Driving-First Responsiveness & Zero Blocking:**
   - Never block the main UI/encoder loop on Wi-Fi reconnects or TCP socket reads/writes.
   - Coalesce/debounce rapid rotary encoder twists (~50–75 ms flush cadence) so the AMOLED updates immediately on every detent while TCP stays smooth and flood-free.
   - Keep persistent TCP sockets (`:6600` MPD and `:3331` DSP) with automatic reconnect after car ignition or Wi-Fi drops.
5. **AMOLED Car Safety & Burn-In Care:**
   - Use true pitch-black (`#000000`) backgrounds for zero night-driving glare.
   - Support user-configurable brightness and idle auto-dimming (persisted in ESP32 NVS `Preferences`).
6. **Decoupled & Unit-Testable Architecture:**
   - Keep **Goldhorn protocol parsing/formatting**, **UI state machine** (Volume / Sub / Presets / Settings / Mute), **network transport**, and **hardware/LVGL drivers** strictly decoupled so protocol & state-machine logic can be unit-tested on macOS (`pio test -e native`) without hardware attached.
7. **Toolchain:** Use **PlatformIO CLI (`pio`)** with the Arduino framework (`espressif32`) for automated builds, native tests, and USB-C flashing.

## 3. Verification Before Finishing Changes

- Run `pio test -e native` after editing protocol or state-machine logic.
- Run `pio run` to verify clean ESP32-S3 firmware compilation before asking the user to flash/test on the LILYGO T-Encoder Pro.
- Keep `README.md` and `docs/goldhorn-protocol.md` in sync with any user-facing feature changes.
