# Goldhorn Arq Pro — Device Logs Reference

## 1. How Logs Are Stored & Viewed

- **Storage:** Two rotating LittleFS files on flash — `/wifi.log` (**48 KB** current) and `/wifi.prev.log` (**48 KB** archive), **96 KB max**. Batched in RAM and flushed every **3 s** or **512 B**.
- **Line format (persisted logs):** `[uptime_sec][TAG] message` (e.g., `[12.450][WIFI] GOT_IP local=192.168.8.2 gw=192.168.8.1 rssi=-48 dBm`).
- **Serial-only lines:** `[TAG] message` (printed live over USB serial, not stored in LittleFS).

### Viewing & Clearing Logs
- **Over USB (Mac):** Run `pio device monitor -b 115200` (`Ctrl+C` to exit), then press:
  - `L` — Dump all stored LittleFS logs
  - `C` — Clear stored logs
  - `M` — Print live Heap / PSRAM / LVGL / Loop / Temperature telemetry
  - `F` — Run 6-pass FPS benchmark
  - `T` — Test simulated `88 °C` thermal shutdown
- **Over Phone (Wi-Fi Setup Portal):** Open **Settings → Wi-Fi → Setup (QR)**, join `Goldhorn-Arq-Setup`, and open `http://192.168.4.1/logs`.

---

## 2. Persisted Log Tags (`NetLog` — Saved to Flash)

| Tag | Source | What It Means | Common Messages |
|---|---|---|---|
| `BOOT` | `main.cpp` | Firmware startup banner with version, target Wi-Fi SSID/IP, and initial ESP32-S3 die temp. | `=== Goldhorn Arq Pro v2026.1.0 \| SSID='...' IP=192.168.8.1 \| Temp=56.6 C ===` |
| `WIFI` | `goldhorn_net.cpp`, `main.cpp` | 2.4 GHz Wi-Fi STA connection lifecycle, RSSI, disconnect reasons, and user reconnect/reset actions. | `Connecting STA to '...'`, `STA_CONNECTED ch=6`, `GOT_IP local=... rssi=-48 dBm`, `DISCONNECTED reason=201 (NO_AP_FOUND) [+16 repeats]` |
| `NET` | `goldhorn_net.cpp` | High-level network config warnings. | `No Wi-Fi credentials configured` |
| `TCP` | `goldhorn_net.cpp` | Connection status of the 4 persistent Goldhorn sockets (`MPD cmd/idle :6600`, `DSP cmd/idle :3331`). | `Connected MPD cmd 192.168.8.1:6600`, `Connected DSP cmd ... -> reading presets`, `Connect FAILED ...` |
| `MPD` | `goldhorn_net.cpp` | Goldhorn MPD (`:6600`) master volume responses, mixer change push notifications, errors, and idle watchdog reconnects. | `RX(idle): changed: mixer`, `RX(cmd): volume: 50`, `Idle watchdog timeout -> reconnecting :6600 idle`, `ERR(cmd): ...` |
| `DSP` | `goldhorn_net.cpp` | Goldhorn DSP (`:3331`) subwoofer volume, preset list, and active preset state messages. | `RX(idle): ...`, `RX(cmd): ...` |
| `CMD` | `main.cpp` | Outgoing DSP/MPD control commands sent from the rotary knob or menus (`ok` = sent, `offline` = socket not ready). | `TX setvol 50 (ok)`, `TX SET DSP_SB_VOLUME=18: (ok)`, `TX G setDSPmode=2: (ok)` |
| `BLE` | `ble_media.cpp` | Bluetooth LE HID media controller lifecycle: init, pairing, single-device target enforcement, peer GAP name resolution (`0x2A00`), forget/disconnect, and Play/Next/Prev HID keys. | `Ready 'Goldhorn Arq Pro' (en=1, bonds=1, target=...)`, `Paired & authenticated peer=...`, `Resolved peer GAP name: 'SaiPhone' (...)`, `Rejected peer=... (selected=...)`, `TX HID Play/Pause (ok)` |
| `THERM` | `main.cpp` | Two-stage ESP32-S3 thermal protection: Stage 1 brightness cap (`≥ 80 °C`, recovers `< 74 °C`) and Stage 2 thermal deep-sleep shutdown (`≥ 95 °C` active / `≥ 72 °C` cold boot). | `High temp 81.2 C -> capping AMOLED brightness to Low`, `Cooled to 73.4 C -> restoring normal brightness`, `HIGH TEMP 95.4 C -> showing warning & shutting down` |
| `UI` | `main.cpp` | Captive portal / screen mode transitions. | `Entering Wi-Fi Setup QR Portal`, `Exiting Wi-Fi Setup QR Portal` |
| `SYS` | `main.cpp` | System-level actions (e.g., user-initiated reboot). | `User requested reboot from Settings` |

### Common Wi-Fi Disconnect Reason Codes (`WIFI`)
| Code | Name | Meaning |
|---:|---|---|
| `201` | `NO_AP_FOUND` | Goldhorn DSP Wi-Fi AP is off or out of range (normal when testing on desk). |
| `202` | `AUTH_FAIL` | Wrong Wi-Fi password or AP rejected authentication. |
| `200` | `BEACON_TIMEOUT` | Lost signal / car DSP powered down mid-session. |
| `2` / `15` | `AUTH_EXPIRE` / `4WAY_HANDSHAKE_TIMEOUT` | Password mismatch or weak signal during WPA handshake. |

---

## 3. Live Serial-Only Tags (Not Saved to Flash)

| Tag | Source | What It Means |
|---|---|---|
| `[HAL]` | `board_hal.cpp` | Hardware boot probe: I²C scan, board revision (`Rev1: SH8601 + CHSC5816` or `Rev2: CO5300 + CST816`), display/touch status, and PSRAM size (`8386215 bytes`). |
| `[NVS]` | `nvs_store.cpp` | Settings, Wi-Fi credentials, and preferred BLE device loaded/saved/cleared in ESP32 NVS (`"arq_pro"`). |
| `[LOG]` | `net_log.cpp` | LittleFS mount status and total stored log bytes on boot. |
| `[UI]` | `arq_ui.cpp` | LVGL display init (`390x390`) and DMA buffer status. |
| `[BOOT]` | `boot_anim.cpp` | Sonic Reactor boot animation inflate timing (`77 KB -> 192 KB in X ms`) and EQ loop handoff. |
| `[PORTAL]` | `wifi_portal.cpp` | Captive portal SoftAP start/stop (`http://192.168.4.1`). |
| `[SYS]` | `main.cpp` (`'M'`) | On-demand telemetry: `Heap free (min)`, `PSRAM free`, `LVGL used % (frag %)`, `Loop avg/max us`, `Temp C`. |
| `[FPS]` | `arq_ui.cpp` (`'F'`) | On-demand 6-pass hardware FPS benchmark (`Arc+Needle`, `Arc+Digits`, `60Hz cap`, `Slide Vert`, `Slide Horz`, `Settings Scroll`). |
