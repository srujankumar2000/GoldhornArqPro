# Goldhorn Arq Pro — Project Rules & Guidelines

## 1. Mission & Hardware Target

This personal-use project builds a standalone, car-safe rotary knob controller on a **LILYGO T-Encoder Pro** to control a **Goldhorn P2 DSPA Pro** car DSP amplifier over its built-in **2.4 GHz Wi-Fi AP** (`Device acts as AP`, `192.168.8.1`).

### Target Hardware: LILYGO T-Encoder Pro
- **MCU:** ESP32-S3-R8 (Dual-core 240 MHz, 16 MB QIO Flash, 8 MB OPI PSRAM, 2.4 GHz Wi-Fi)
- **Display:** Circular **390 × 390 AMOLED** over 80 MHz QSPI — runtime auto-detected across both LILYGO hardware revisions (`Rev 1: SH8601` / `Rev 2: CO5300`), pinout locked in `include/pin_config.h`
- **Touch:** Capacitive I²C touch (`Rev 1: CHSC5816 @ 0x2E` / `Rev 2: CST816 @ 0x15`, `SDA=IO5`, `SCL=IO6`, `RST=IO8`, `INT=IO9`)
- **Controls:** Mechanical rotary encoder (`IO1` / `IO2`, 2 edges/detent via hardware `PCNT_UNIT_0`), physical push-button (`IO0`, also BOOT strapping pin), built-in piezo buzzer (`IO17`)
- **Power:** Front-panel ignition-switched **USB-C (5V)** — **no LiPo battery** inside the hot car cabin

## 2. Hard Invariants

1. **Bit-Perfect Audio Path Stays Untouched:** This module only sends DSP control commands over Wi-Fi (`TCP :6600` and `TCP :3331`). It never handles or modifies audio streams.
2. **Protocol Single Source of Truth:** `docs/goldhorn-protocol.md` is authoritative for all Goldhorn TCP/UDP commands, state transitions, and UX flows. Keep it updated whenever behavior changes.
3. **Never Commit Wi-Fi Credentials:** Store default Goldhorn Wi-Fi SSID and password exclusively in a git-ignored `include/secrets.h` (overridable on-device via the NVS-backed iPhone QR setup portal), and commit only `include/secrets.h.example` with placeholders.
4. **Driving-First Responsiveness & Zero Blocking:**
   - Never block the main UI/encoder loop on Wi-Fi reconnects or TCP socket reads/writes.
   - Coalesce/debounce rapid rotary encoder twists (`60 ms` flush cadence + `280 ms` echo guard) so the AMOLED updates immediately on every detent while TCP stays smooth and flood-free.
   - Keep 4 persistent TCP sockets (cmd + idle on `:6600` MPD and `:3331` DSP) with keep-alives and automatic reconnect after car ignition or Wi-Fi drops.
5. **AMOLED Car Safety & Burn-In Care:**
   - Use true pitch-black (`#000000`) backgrounds for zero night-driving glare.
   - Support user-configurable brightness (`Low`/`Med`/`High`) and idle auto-dimming (`5s`/`10s`/`15s`, persisted in ESP32 NVS `Preferences` namespace `"arq_pro"`).
6. **Decoupled & Unit-Testable Architecture:**
   - Keep **Goldhorn protocol parsing/formatting** (`lib/goldhorn_protocol`), **UI state machine** (`lib/ui_state`), **network transport** (`lib/goldhorn_net`), **captive portal / storage / logging** (`lib/wifi_portal`, `lib/nvs_store`, `lib/net_log`), and **hardware/LVGL drivers** (`lib/board_hal`, `lib/arq_ui`) strictly decoupled so protocol & state-machine logic can be unit-tested on macOS (`pio test -e native`) without hardware attached.
7. **Lossless UI Asset & Memory Efficiency:**
   - Store monochrome UI icons, stripes, and wordmarks as tight-cropped `LV_IMG_CF_ALPHA_8BIT` (`1 B/px`) tinted via `ui::createAlphaImg()`; store multi-color graphics rendered on pitch-black `#000000` as tight-cropped `LV_IMG_CF_TRUE_COLOR` (`2 B/px`) — avoid bloated padded `LV_IMG_CF_TRUE_COLOR_ALPHA` bitmaps.
   - Keep high-frequency animated gauge fonts (e.g., `arq_font_sport_112`) uncompressed (`LV_FONT_FMT_TXT_PLAIN`) with minimal glyph subsets (`%`, `0-9`) so LVGL's 32-line partial draw strips never re-decompress tall glyphs during rapid rotary knob spins. Only use `LV_FONT_FMT_TXT_COMPRESSED` (`4 bpp` RLE + XOR prefilter; never `NO_PREFILTER` on LVGL 8.4) for large static/rarely-updated fonts.
   - Compress full-screen boot animations with Delta-RLE (keyframes at `0` and loop start) + raw DEFLATE (`wbits=-15`), inflated once into temporary PSRAM via ESP32-S3 ROM `miniz` with `tinfl_decompressor` heap/PSRAM-allocated (never on `loopTask`'s 8 KB stack) and freed immediately when playback stops.
   - Use `tools/optimize_assets.py` to optimize and bit-exact verify assets whenever UI bitmaps, fonts, or animations change.
8. **Toolchain:** Use **PlatformIO CLI (`pio`)** with the Arduino framework (`espressif32`) for automated builds, native tests, and USB-C flashing.

## 3. Verification Before Finishing Changes

- Run `pio test -e native` after editing protocol or state-machine logic.
- Run `python3 tools/optimize_assets.py --check` after adding or modifying UI assets, custom fonts, or boot animations.
- When hardware is connected and UI rendering/animation code changed, run `python3 tools/check_fps.py` (enforces 60 Hz gauge & 50+ FPS PSRAM slide targets) and verify visuals with `tools/capture_screenshot.py`.
- Run `pio run` to verify clean ESP32-S3 firmware compilation before asking the user to flash/test on the LILYGO T-Encoder Pro.
- Keep `README.md` and `docs/goldhorn-protocol.md` in sync with any user-facing feature changes.

## 4. Token & Context Efficiency

- Never `read_file` generated hex-array files (`lib/arq_ui/arq_assets.c`, `arq_font_sport_112.c`, `boot_rle_data.c`, `player_icons.c`); inspect them with `tools/optimize_assets.py --check` or targeted `grep`.
- Use targeted line ranges (`StartLine`/`EndLine`) on large files and batch parallel reads/edits in one turn.
- Batch edits before building/flashing; keep replies concise and avoid repeating file contents already shown.
