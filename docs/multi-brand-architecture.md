# Multi-Brand Architecture & Release Design

## 1. Goals & Invariants

- **Zero disruption to personal device:** `brands/personal/` preserves the exact current **Goldhorn Arq Pro** visuals, boot animation, colors, and behavior byte-for-byte.
- **Single shared core:** All DSP protocol logic, Wi-Fi/TCP sockets, BLE HID media, UI state machine, 60 FPS LVGL engine, PSRAM slide transitions, and Phone Wi-Fi OTA live in `lib/` on a single `main` branch. Every bug fix and performance gain automatically ships to every brand.
- **2-tier brand customization:**
  - **Tier 1 (Config + Theme + Assets):** Zero C++ code needed to re-skin colors, logos, headers, AP/BLE names, About text, and boot animation.
  - **Tier 2 (Per-Screen Visual Overrides):** Any brand can optionally replace individual screen layouts (Gauge, Menus, Player, About, Connectivity) while still inheriting the shared 60 FPS engine and state machine.
- **Brand-locked OTA safety:** Every firmware binary embeds a `BRAND_ID` signature so a vendor unit rejects cross-brand `.bin` uploads over `/update`, backed by ESP32 dual-slot automatic rollback.
- **Credential isolation:** `include/secrets.h` is only compiled when `BRAND_USE_DEFAULT_SECRETS == 1` (`personal` builds). Vendor builds always ship with blank default Wi-Fi credentials and boot straight into QR Setup.

---

## 2. System & Build Architecture

```mermaid
flowchart TD
    subgraph Core["Shared Core (lib/ + src/)"]
        Proto["goldhorn_protocol + goldhorn_net"]
        State["ui_state (ControllerState + ThermalGuard)"]
        Hal["board_hal + ble_media + nvs_store + net_log"]
        Portal["wifi_portal (Captive Setup + /update OTA)"]
        UiEngine["arq_ui Engine (LVGL, 60Hz Spring, PSRAM Slides, Overlays)"]
        UiScreens["Default Screens (gauge, menus, player, about, connectivity)"]
    end

    subgraph Brands["Brand Profiles (brands/)"]
        subgraph Personal["brands/personal/"]
            PConf["brand_config.h + brand_theme.h"]
            PAssets["brand_assets.c + boot_rle_data.c"]
        end
        subgraph Vendor["brands/<vendor>/ (private or git-ignored)"]
            VConf["brand_config.h + brand_theme.h"]
            VAssets["brand_assets.c + boot_rle_data.c"]
            VUi["ui/*.cpp (Optional Tier-2 Screen Overrides)"]
        end
    end

    subgraph Pio["PlatformIO Build Matrix (platformio.ini)"]
        EnvBase["[env:base] Shared ESP32-S3 + LVGL + NimBLE"]
        EnvPers["[env:personal] / [env:personal-bench]"]
        EnvVend["[env:<vendor>-prod] / [env:<vendor>-bench]"]
    end

    subgraph Rel["Release Pipeline (tools/release.py)"]
        PersOut["personal-vX.Y.Z-ota.bin + factory.bin"]
        VendOut["<vendor>-vX.Y.Z-ota.bin + factory.bin"]
    end

    Core --> EnvBase
    Personal --> EnvPers
    Vendor --> EnvVend
    EnvBase --> EnvPers
    EnvBase --> EnvVend
    EnvPers --> PersOut
    EnvVend --> VendOut
```

---

## 3. Repository Directory Structure

```text
GoldhornArqPro/
├── include/
│   ├── version.h                   # Single FW_VERSION ("2026.2.0") shared across all brands
│   ├── app_config.h                # Includes active brand_config.h + build defaults
│   ├── pin_config.h                # Hardware pinout (Rev 1 & Rev 2 auto-detected)
│   ├── lv_conf.h                   # Shared LVGL 8.4 configuration
│   └── secrets.h                   # Personal Wi-Fi only (git-ignored; unused by vendor envs)
├── brands/
│   ├── personal/                   # Personal Goldhorn Arq Pro (committed, default)
│   │   ├── brand_config.h          # BRAND_ID, APP_NAME, AP SSID, BLE name, About text, boot loop
│   │   ├── brand_theme.h           # Palette hex constants & card/arc geometry
│   │   ├── brand_assets.c          # Optimized ALPHA_8BIT / TRUE_COLOR UI bitmaps
│   │   └── boot_rle_data.c         # Compressed Delta-RLE + DEFLATE boot animation
│   └── <vendor>/                   # Vendor white-label profile (git-ignored or private submodule)
│       ├── brand_config.h
│       ├── brand_theme.h
│       ├── brand_assets.c
│       ├── boot_rle_data.c
│       └── ui/                     # Optional Tier-2 screen overrides (e.g., brand_gauge.cpp)
├── lib/
│   ├── arq_ui/                     # Core UI engine + default screens (reads brand_theme.h)
│   ├── ble_media/                  # Uses BRAND_BLE_NAME
│   ├── board_hal/                  # Rev 1 / Rev 2 display, touch, PCNT, buzzer, temp
│   ├── goldhorn_net/               # Non-blocking 4-socket TCP client (:6600 & :3331)
│   ├── goldhorn_protocol/          # Unit-tested Goldhorn parser/formatter
│   ├── net_log/                    # 96 KB LittleFS ring logger
│   ├── nvs_store/                  # NVS persistence + factoryReset()
│   ├── ui_state/                   # Unit-tested state machine
│   └── wifi_portal/                # Captive portal + /logs + /update (Phone Wi-Fi OTA)
├── tools/
│   ├── optimize_assets.py          # Supports --brand <name> (verifies assets + boot RLE)
│   ├── check_fps.py                # 6-pass hardware FPS regression suite
│   ├── capture_screenshot.py       # Serial RGB565 screenshot capture
│   └── release.py                  # Automated test, build & OTA/factory .bin packager
└── releases/                       # Git-ignored versioned build outputs
```

---

## 4. Two-Tier Brand Customization Model

### Tier 1 — Declarative Brand Profile (Zero C++ Changes)

| File | What It Controls |
|------|------------------|
| `brand_config.h` | `BRAND_ID`, `APP_NAME`, `APP_SHORT_NAME`, `APP_CREATOR_LABEL`, `APP_CREATOR`, `BRAND_AP_SSID`, `BRAND_QR_PAYLOAD`, `BRAND_BLE_NAME`, `BRAND_USE_DEFAULT_SECRETS`, `BRAND_BOOT_LOOP_START_FRAME`, `BRAND_BOOT_FRAME_INTERVAL_MS`, optional Tier-2 override flags (`BRAND_CUSTOM_GAUGE_UI`, `BRAND_CUSTOM_ABOUT_UI`, etc.) |
| `brand_theme.h` | Primary accent, dark accent, border highlight, subwoofer accent, card idle/focus fills, bezel ring, arc dimensions/stroke, and portal CSS accent color |
| `brand_assets.c` | Tight-cropped `LV_IMG_CF_ALPHA_8BIT` / `LV_IMG_CF_TRUE_COLOR` brand logos, stripes/accent marks, and section headers |
| `boot_rle_data.c` | 100% lossless Delta-RLE + raw DEFLATE boot animation (45+ frames, intro + seamless loop) |

### Tier 2 — Optional Per-Screen Visual Overrides

When a vendor needs a fundamentally different layout (not just a re-skin), each screen file in `lib/arq_ui/` is guarded by a single macro:

| Default Screen File | Guard Macro | Brand Override File |
|---------------------|-------------|---------------------|
| `lib/arq_ui/arq_ui_gauge.cpp` | `BRAND_CUSTOM_GAUGE_UI` | `brands/<vendor>/ui/brand_gauge.cpp` |
| `lib/arq_ui/arq_ui_menus.cpp` | `BRAND_CUSTOM_MENUS_UI` | `brands/<vendor>/ui/brand_menus.cpp` |
| `lib/arq_ui/arq_ui_player.cpp` | `BRAND_CUSTOM_PLAYER_UI` | `brands/<vendor>/ui/brand_player.cpp` |
| `lib/arq_ui/arq_ui_about.cpp` | `BRAND_CUSTOM_ABOUT_UI` | `brands/<vendor>/ui/brand_about.cpp` |
| `lib/arq_ui/arq_ui_connectivity.cpp` | `BRAND_CUSTOM_CONNECTIVITY_UI` | `brands/<vendor>/ui/brand_connectivity.cpp` |

The override file implements the same `ArqUi::build*Layer()` and `ArqUi::update*()` methods directly against `ArqUi`'s widget/theme helpers, automatically inheriting:
- 60 Hz phase-locked spring damper & PSRAM slide engine (`arq_ui.cpp`)
- Global overlays (Reconnecting lockout, preset loading halo, High-Temp shutdown)
- Hardware FPS benchmark (`F`) & screenshot capture (`S`)

---

## 5. Brand-Locked Phone Wi-Fi OTA Flow

```mermaid
sequenceDiagram
    participant Phone as Buyer Phone (Browser)
    participant Portal as Arq Pro SoftAP (/update)
    participant Flash as ESP32-S3 OTA Partition (app0/app1)
    participant Boot as ESP32-S3 Bootloader

    Phone->>Portal: Scan QR & join Brand Setup Wi-Fi
    Phone->>Portal: POST /update (upload <brand>-vX.Y.Z-ota.bin)
    Portal->>Portal: Verify ESP32 image magic + embedded BRAND_ID tag
    alt Wrong brand or corrupted image
        Portal-->>Phone: HTTP 400 "Invalid firmware for this device"
    else Valid brand match
        Portal->>Flash: Stream chunks to inactive OTA slot (Update.write)
        Portal->>Flash: Verify MD5/SHA256 & mark pending boot slot
        Portal-->>Phone: HTTP 200 "Update complete — rebooting..."
        Portal->>Boot: ESP.restart()
        Boot->>Flash: Boot new OTA slot
        alt Boots cleanly & reaches loop()
            Flash->>Boot: esp_ota_mark_app_valid_cancel_rollback()
        else Crash / boot loop
            Boot->>Flash: Automatic rollback to previous working slot
        end
    end
```

---

## 6. PlatformIO Build Matrix & Release Management

### Build Environments (`platformio.ini`)

| Environment | Brand | Bench Mode | Prod Hardening | Default Wi-Fi |
|-------------|-------|------------|----------------|---------------|
| `personal-bench` | `personal` | `1` (8 sample presets, no Wi-Fi gate) | `0` (dev serial keys enabled) | `secrets.h` |
| `personal` *(default)* | `personal` | `0` (live car gating) | `0` | `secrets.h` |
| `<vendor>-bench` | `<vendor>` | `1` | `0` | Blank |
| `<vendor>-prod` | `<vendor>` | `0` | `1` (dev serial keys disabled) | Blank (boots to QR) |
| `native` | — | Unit tests on macOS | — | — |

### Release Packaging (`tools/release.py`)

Single command builds, verifies, and packages all selected brands from the shared `FW_VERSION` in `include/version.h`:

```bash
python3 tools/release.py --brands personal,<vendor>
```

Outputs to `releases/v<FW_VERSION>/`:
```text
releases/v2026.2.0/
├── personal/
│   ├── arq-pro-personal-v2026.2.0-ota.bin       # Phone Wi-Fi OTA upload
│   ├── arq-pro-personal-v2026.2.0-factory.bin   # Single merged USB flash @ 0x0
│   └── sha256.txt
└── <vendor>/
    ├── <vendor>-v2026.2.0-ota.bin               # Distribute to vendor/customers
    ├── <vendor>-v2026.2.0-factory.bin           # Flash onto blank T-Encoder Pro boards
    └── sha256.txt
```

### 4-Gate Release Checklist

1. **Automated Gate:** `pio test -e native` + `python3 tools/optimize_assets.py --check --brand <each>`.
2. **Bench & FPS Gate:** Flash `*-bench`, run `python3 tools/check_fps.py` (60 Hz gauge, 50+ FPS slides), verify boot animation, colors, About screen, and `/update` OTA upload.
3. **Car Dogfooding:** Flash `personal` to your own car first and verify live Goldhorn P2 DSPA Pro control before publishing vendor releases.
4. **Tag & Ship:** Bump `FW_VERSION` in `include/version.h`, update `CHANGELOG.md`, `git tag vX.Y.Z`, run `tools/release.py`, and distribute only each vendor's folder.

---

## 7. Phased Implementation Roadmap

| Phase | Scope | Verification Gate |
|-------|-------|-------------------|
| **Phase 1 — Brand Architecture** | Create `include/version.h`, `brands/personal/`, Tier-1 config/theme/assets, Tier-2 override hooks, and `[env:base]` / `[env:personal]` / `[env:personal-bench]` in `platformio.ini`. | `pio test -e native`, `optimize_assets.py --check`, `pio run -e personal`, identical visuals on hardware. |
| **Phase 2 — Phone Wi-Fi OTA** | Basic `/update` portal + live AMOLED progress + dual-slot rollback (**Done**). **TODO:** Add pre-encrypted + cryptographically signed OTA `.bin` format (AES-256 + ECDSA/Ed25519 + `BRAND_ID` verified via `mbedtls` on device before `Update.end(true)`). | End-to-end encrypted OTA upload + tampered/wrong-brand rejection test. |
| **Phase 3 — Release Pipeline** | Add `PROD_BUILD=1` flag (disables dev serial commands, strips symbols `-s`, `CORE_DEBUG_LEVEL=0`) + `tools/release.py` generating encrypted/signed `*-ota.bin`, merged `*-factory.bin`, and `sha256.txt`. | Clean build of both `personal` and sample vendor artifacts. |
| **Phase 4 — Onboard New Vendor** | Add `brands/<vendor>/` with vendor boot animation, palette, logos, About screen, and any Tier-2 custom screen layouts. | Bench FPS check + screenshot review + car DSP verification. |
| **Phase 5 — Commercial Hardening** *(pre-retail)* | Apache-2.0 QSPI DMA driver (**Done**). **TODO:** ESP-IDF Secure Boot v2 + Flash Encryption (Release Mode) + eFuse lockout (`DIS_DOWNLOAD_MODE`, `DIS_USB_JTAG`, `DIS_PAD_JTAG`, `DIS_DIRECT_BOOT`) for shipping units. | Verified signed-only boot, encrypted flash dump, and locked USB/JTAG. |

---

## 8. Security, Anti-Tamper & Anti-Reverse-Engineering TODO

- [ ] **Pre-Encrypted + Signed Wi-Fi OTA (Software Layer — Dev & Prod):**
  - Generate local self-owned ECDSA P-256 / Ed25519 signing keypair + AES-256 encryption key (\$0, no paid cert needed; private keys kept offline, never committed).
  - Encrypt & sign distributed `.bin` files in `tools/release.py` so customer-downloaded firmware files are opaque ciphertext (cannot be inspected in Ghidra/IDA/`strings`).
  - Decrypt chunks on the fly in RAM inside `/update` using ESP32-S3 `mbedtls`, verify signature + `BRAND_ID`, and reject invalid/tampered/wrong-brand uploads with `UPDATE FAILED`.
- [ ] **Production Build Hardening (`PROD_BUILD=1`):**
  - Compile out all USB serial dev commands (`L`, `C`, `M`, `S`, `F`, `T`, `1–3`).
  - Set `CORE_DEBUG_LEVEL=0` and strip debug symbols (`-s`).
- [ ] **Hardware Secure Boot v2 (Shipping Units Only — Irreversible eFuses):**
  - Build custom ESP-IDF bootloader with `CONFIG_SECURE_BOOT_V2_ENABLED` and burn public-key SHA-256 digest into ESP32-S3 eFuses so hardware ROM rejects any unsigned firmware.
- [ ] **Hardware Flash Encryption — Release Mode (Shipping Units Only — Irreversible eFuses):**
  - Enable `CONFIG_SECURE_FLASH_ENC_ENABLED` (AES-256-XTS per-chip hardware key in read-protected eFuses) so physical flash chip dumps yield only random ciphertext.
- [ ] **Hardware Anti-Format / Anti-Dump Lockout (Shipping Units Only — Irreversible eFuses):**
  - Burn `DIS_DOWNLOAD_MODE`, `DIS_USB_JTAG`, `DIS_PAD_JTAG`, and `DIS_DIRECT_BOOT` eFuses so nobody can format, reflash, or dump memory over USB-C (`esptool`/JTAG).
  - Keep dedicated unlocked dev boards for testing every OTA release before signing & shipping (protected in-field by dual-slot automatic rollback).
