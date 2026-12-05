#include <Arduino.h>
#include <esp_ota_ops.h>
#include <esp_sleep.h>
#include <esp_task_wdt.h>
#include <algorithm>
#include <cmath>
#include "app_config.h"
#include "arq_ui.h"
#include "ble_media.h"
#include "board_hal.h"
#include "controller_state.h"
#include "goldhorn_net.h"
#include "net_log.h"
#include "nvs_store.h"
#include "pin_config.h"
#include "thermal_guard.h"
#include "wifi_portal.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.h.example"
#endif

// Persists across ESP32-S3 Deep Sleep (cleared on full ignition power-off or cool-down)
RTC_DATA_ATTR bool gThermalSleepActive = false;

namespace {

BoardHal gHal;
goldhorn::NvsSettingsStore gStore;
goldhorn::WifiCredentials gWifiCreds;
goldhorn::ControllerState gCtrl(0);
goldhorn::GoldhornNetClient gNet;
goldhorn::BleMediaController gBle;
goldhorn::WifiSetupPortal gPortal;
goldhorn::ArqUi gUi;
goldhorn::RotaryAccelerator gMasterAccel;
goldhorn::ThermalGuard gThermal;

float gCurrentBrightness = 255.0f;
uint8_t gLastHwBrightness = 255;
uint32_t gLastBriStepMs = 0;
uint32_t gLastNetSyncMs = 0;
uint32_t gLastThermalCheckMs = 0;
uint32_t gBootStartMs = 0;
#if TEST_MODE
uint8_t gOtaPreviewState = 0;  // 0=off, 1=Updating 68%, 2=Complete, 3=Failed
#endif
bool gWifiStarted = false;
bool gUiDirty = true;
uint32_t gLoopAccUs = 0;
uint32_t gLoopSamples = 0;
uint32_t gLoopMaxUs = 0;

void triggerThermalShutdown(float tempC, bool radiosActive) {
    goldhorn::NetLog::logf("THERM", "HIGH TEMP %.1f C -> showing warning & shutting down", tempC);
    if (radiosActive) {
        if (gPortal.isActive()) gPortal.stop();
        gNet.stop();
        gBle.setEnabled(false);
    }

    gHal.setBrightness(90);
    gUi.showHighTempWarning(tempC);
    if (gCtrl.settings().buzzer != goldhorn::BuzzerMode::Off) {
        gHal.beepDoubleTap();
    }

    const uint32_t warnStart = millis();
    while (static_cast<uint32_t>(millis() - warnStart) < 3500) {
        gHal.updateBuzzer();
        delay(20);
    }

    goldhorn::NetLog::flushNow();
    gThermalSleepActive = true;
    gHal.enterThermalDeepSleep(60);
}

void startGoldhornWifi() {
    gNet.begin(gWifiCreds.ssid.c_str(),
               gWifiCreds.password.c_str(),
               gWifiCreds.hostIp.c_str(),
               GOLDHORN_MPD_PORT,
               GOLDHORN_DSP_PORT);
}

#if TEST_MODE
bool gBenchSwitchActive = false;
int gBenchSwitchSlot = 0;
uint32_t gBenchSwitchDoneMs = 0;
#endif

void dispatchActions(const goldhorn::PendingActions& act) {
    if (act.playClickBeep) gHal.beepClick();
    if (act.playModeBeep) gHal.beepModeSwitch();
    if (act.playMuteBeep) gHal.beepDoubleTap();

    if (act.settingsChanged) {
        gStore.save(gCtrl.settings());
    }
    if (act.rebootDevice) {
        goldhorn::NetLog::logLine("SYS", "User requested reboot from Settings");
        goldhorn::NetLog::flushNow();
        delay(120);
        ESP.restart();
    }
    if (act.factoryReset) {
        goldhorn::NetLog::logLine("SYS", "Factory reset confirmed -> wiping NVS, BLE bonds & logs");
        goldhorn::NetLog::flushNow();
        gStore.factoryReset();
        gBle.forgetAll();
        goldhorn::NetLog::clear();
        delay(150);
        ESP.restart();
    }
    if (act.reconnectWifi) {
        goldhorn::NetLog::logLine("WIFI", "User requested Wi-Fi reconnect");
        gNet.stop();
        startGoldhornWifi();
        gUiDirty = true;
    }
    if (act.disconnectWifi) {
        goldhorn::NetLog::logLine("WIFI", "User disconnected / cancelled Wi-Fi");
        gNet.stop();
        gUiDirty = true;
    }
    if (act.resetWifi) {
        goldhorn::NetLog::logLine("WIFI", "User requested Forget Network -> clearing saved credentials");
        gNet.stop();
        gStore.clearWifi();
        gWifiCreds.ssid.clear();
        gWifiCreds.password.clear();
        gWifiCreds.hostIp = GOLDHORN_HOST_IP;
        gUiDirty = true;
    }
    if (act.btSetEnabled) {
        gBle.setEnabled(act.btEnabledValue);
        gUiDirty = true;
    }
    if (act.btStartPairing) {
        gBle.startPairing();
        gUiDirty = true;
    }
    if (act.btStopPairing) {
        gBle.stopPairing();
        gUiDirty = true;
    }
    if (act.btDisconnect) {
        gBle.disconnectPeer();
        gUiDirty = true;
    }
    if (act.btReconnect) {
        gBle.connectDevice(act.btTargetAddr);
        gUiDirty = true;
    }
    if (act.btForget) {
        gBle.forgetDevice(act.btTargetAddr);
        gUiDirty = true;
    }
    if (act.enterWifiSetup) {
        goldhorn::NetLog::logLine("UI", "Entering Wi-Fi Setup QR Portal");
        goldhorn::NetLog::flushNow();
        gUi.stopBootAnimation();
        gNet.stop();
        gBle.pauseForPortal();
        gPortal.start(gWifiCreds);
        gUiDirty = true;
        return;
    }
    if (act.exitWifiSetup) {
        goldhorn::NetLog::logLine("UI", "Exiting Wi-Fi Setup QR Portal");
        gPortal.stop();
        gBle.resumeAfterPortal();
        startGoldhornWifi();
        gUiDirty = true;
        return;
    }
    if (act.enterFirmwareUpdate) {
        goldhorn::NetLog::logLine("UI", "Entering Firmware Update QR Portal");
        goldhorn::NetLog::flushNow();
        gUi.stopBootAnimation();
        gNet.stop();
        gBle.pauseForPortal();
        gPortal.start(gWifiCreds, goldhorn::PortalMode::FirmwareUpdate);
        gUiDirty = true;
        return;
    }
    if (act.exitFirmwareUpdate) {
        goldhorn::NetLog::logLine("UI", "Exiting Firmware Update QR Portal");
        gPortal.stop();
        gCtrl.setOtaInProgress(false);
        gBle.resumeAfterPortal();
        startGoldhornWifi();
        gUiDirty = true;
        return;
    }
    if (act.sendMasterVol) {
        const bool ok = gNet.sendMasterVolume(act.masterVolToSend);
        goldhorn::NetLog::logf("CMD", "TX setvol %d (%s)", act.masterVolToSend, ok ? "ok" : "offline");
    }
    if (act.sendSubVol) {
        const bool ok = gNet.sendSubVolume(act.subVolToSend);
        goldhorn::NetLog::logf("CMD", "TX SET DSP_SB_VOLUME=%d: (%s)", act.subVolToSend, ok ? "ok" : "offline");
    }
    if (act.sendPreset) {
        const bool ok = gNet.sendSelectPreset(act.presetToSend);
        goldhorn::NetLog::logf("CMD", "TX G setDSPmode=%d: (%s)", act.presetToSend, ok ? "ok" : "offline");
#if TEST_MODE
        if (!ok) {
            // Simulate realistic ~1.2s DSP switch confirmation in bench mode
            gBenchSwitchActive = true;
            gBenchSwitchSlot = act.presetToSend;
            gBenchSwitchDoneMs = millis() + 1200;
            gUiDirty = true;
        }
#endif
    }
    if (act.sendMediaPlayPause) {
        gBle.sendPlayPause();
        gUi.flashPlayerButton(1);
    }
    if (act.sendMediaNext) {
        gBle.sendNext();
        gUi.flashPlayerButton(2);
    }
    if (act.sendMediaPrev) {
        gBle.sendPrev();
        gUi.flashPlayerButton(0);
    }
}

// Exponential rotary acceleration on Master Volume (1-60 native Goldhorn steps):
// Slow clicks = exact ±1; fast twists ramp exponentially (even faster when turning DOWN)
int32_t applyMasterVelocity(int32_t rawDetents, uint32_t nowMs) {
    const auto scr = gCtrl.screen();
    if ((scr != goldhorn::ScreenId::MasterVolume && scr != goldhorn::ScreenId::Player) || rawDetents == 0) {
        gMasterAccel.reset();
        return rawDetents;
    }
    return gMasterAccel.scaleMasterVolume(rawDetents, nowMs);
}

void updateSmoothBrightness(uint32_t nowMs) {
    if (static_cast<uint32_t>(nowMs - gLastBriStepMs) < 16) return;
    gLastBriStepMs = nowMs;

    uint8_t targetByte = gCtrl.targetBrightnessByte();
    if (gThermal.isThrottled()) {
        targetByte = std::min<uint8_t>(targetByte, 65);  // Thermal cap to Low brightness
    }
    const float target = static_cast<float>(targetByte);
    const float diff = target - gCurrentBrightness;
    if (fabsf(diff) < 1.0f) {
        gCurrentBrightness = target;
    } else {
        const float rate = (diff > 0.0f) ? 0.28f : 0.12f;
        gCurrentBrightness += diff * rate;
    }

    const uint8_t hw = static_cast<uint8_t>(constrain(static_cast<int>(lroundf(gCurrentBrightness)), 10, 255));
    if (hw != gLastHwBrightness) {
        gLastHwBrightness = hw;
        gHal.setBrightness(hw);
    }
}

goldhorn::NetStatusView buildNetView() {
    static char sDeviceIp[24] = "Not Connected";
    static char sDeviceMac[24] = "";
    if (WiFi.status() == WL_CONNECTED) {
        snprintf(sDeviceIp, sizeof(sDeviceIp), "%s", WiFi.localIP().toString().c_str());
    } else {
        snprintf(sDeviceIp, sizeof(sDeviceIp), "Not Connected");
    }
    if (sDeviceMac[0] == '\0') {
        snprintf(sDeviceMac, sizeof(sDeviceMac), "%s", WiFi.macAddress().c_str());
    }

    goldhorn::NetStatusView view{};
    view.linkState = gNet.linkState();
    view.rssi = gNet.rssi();
    view.hostIp = gWifiCreds.hostIp.c_str();
    view.ssid = gWifiCreds.ssid.c_str();
    view.deviceIp = sDeviceIp;
    view.deviceMac = sDeviceMac;
    view.qrPayload = goldhorn::WifiSetupPortal::kQrPayload;
    view.portalClients = gPortal.connectedClients();
    view.otaState = static_cast<uint8_t>(gPortal.otaStatus().state);
    view.otaPercent = gPortal.otaStatus().percent;
    view.otaError = gPortal.otaStatus().error.c_str();
#if TEST_MODE
    if (gOtaPreviewState > 0) {
        view.otaState = gOtaPreviewState;
        view.otaPercent = (gOtaPreviewState == 1) ? 68 : (gOtaPreviewState == 2 ? 100 : 0);
        view.otaError = "Not a valid Firmware.";
    }
#endif
    view.bleConnected = gBle.isConnected();
    view.blePairing = gBle.isPairing();
    view.bleBonds = gBle.bondedCount();
    return view;
}

void printSystemTelemetry() {
    const uint32_t avgUs = gLoopSamples ? (gLoopAccUs / gLoopSamples) : 0;
    const float dieTempC = BoardHal::readChipTempC();
    Serial.printf("[SYS] Heap free=%u B (min=%u B) | PSRAM free=%u B | Loop avg=%lu us max=%lu us | Temp=%.1f C\n",
                  static_cast<unsigned>(ESP.getFreeHeap()),
                  static_cast<unsigned>(ESP.getMinFreeHeap()),
                  static_cast<unsigned>(ESP.getFreePsram()),
                  static_cast<unsigned long>(avgUs),
                  static_cast<unsigned long>(gLoopMaxUs),
                  dieTempC);
    gLoopAccUs = 0;
    gLoopSamples = 0;
    gLoopMaxUs = 0;
}

}  // namespace

void setup() {
    // 0. Check thermal sleep state BEFORE powering display, Wi-Fi, or BLE
    const esp_sleep_wakeup_cause_t wakeCause = esp_sleep_get_wakeup_cause();
    const float bootTempC = BoardHal::readChipTempC();
    if (wakeCause == ESP_SLEEP_WAKEUP_TIMER && gThermalSleepActive) {
        if (!goldhorn::ThermalGuard::isSafeToResumeFromSleep(bootTempC)) {
            gHal.enterThermalDeepSleep(60);  // Still hot -> stay asleep with screen dark
        }
        gThermalSleepActive = false;
    }

    Serial.begin(115200);
    const uint32_t waitStart = millis();
    while (!Serial && (millis() - waitStart) < 1000) {
        delay(10);
    }

    goldhorn::NetLog::begin();
    gCtrl.loadSettings(gStore.load());

    // If user forced switch-on (knob press or ignition) while overheated -> show HIGH TEMP warning & shut down!
    if (goldhorn::ThermalGuard::isBootOverheated(bootTempC, gThermalSleepActive)) {
        gHal.begin();
        gUi.begin(gHal.display());

    // Mark newly OTA-flashed firmware valid once display + HAL initialized cleanly (prevents bootloader rollback)
    esp_ota_mark_app_valid_cancel_rollback();

    // Live AMOLED progress + watchdog feed during Phone Wi-Fi OTA uploads
    gPortal.setOtaProgressCallback([](const goldhorn::OtaStatus& st) {
        esp_task_wdt_reset();
        const bool busy = (st.state == goldhorn::OtaUiState::Uploading ||
                           st.state == goldhorn::OtaUiState::Success);
        gCtrl.setOtaInProgress(busy);
        gUi.sync(gCtrl, buildNetView());
        gUi.refreshNow();
    });
        triggerThermalShutdown(bootTempC, false);
    }
    gThermalSleepActive = false;

    Serial.println("\n================================================");
    Serial.printf(" %s v%s — Live Goldhorn Wi-Fi + QR Setup\n", APP_NAME, APP_VERSION);
    Serial.println("================================================");

    // Load Wi-Fi credentials strictly from NVS (no hardcoded default SSID; user selects via QR Wi-Fi Setup)
    gWifiCreds = gStore.loadWifi("", "", GOLDHORN_HOST_IP);
    goldhorn::NetLog::logf("BOOT", "=== %s v%s | SSID='%s' IP=%s | Temp=%.1f C ===",
                           APP_NAME, APP_VERSION,
                           gWifiCreds.ssid.c_str(), gWifiCreds.hostIp.c_str(), bootTempC);

    gHal.begin();
    gCurrentBrightness = static_cast<float>(gCtrl.targetBrightnessByte());
    gLastHwBrightness = gCtrl.targetBrightnessByte();
    gHal.setBrightness(gLastHwBrightness);

    if (gCtrl.settings().buzzer != goldhorn::BuzzerMode::Off) {
        gHal.beepStartup();
    }

    gUi.begin(gHal.display());

    // Mark newly OTA-flashed firmware valid once display + HAL initialized cleanly (prevents bootloader rollback)
    esp_ota_mark_app_valid_cancel_rollback();

    // Live AMOLED progress + watchdog feed during Phone Wi-Fi OTA uploads
    gPortal.setOtaProgressCallback([](const goldhorn::OtaStatus& st) {
        esp_task_wdt_reset();
        const bool busy = (st.state == goldhorn::OtaUiState::Uploading ||
                           st.state == goldhorn::OtaUiState::Success);
        gCtrl.setOtaInProgress(busy);
        gUi.sync(gCtrl, buildNetView());
        gUi.refreshNow();
    });

    gNet.onMpdUpdated([](int masterVol, bool muted) {
        gCtrl.applyRemoteMasterVolume(masterVol, muted, millis());
        gUiDirty = true;
    });
    gNet.onDspUpdated([](const goldhorn::GoldhornDspState& st) {
        gCtrl.applyRemoteDspOnly(st, millis());
        gUiDirty = true;
    });
    gBle.onConnectionChanged([](bool connected) {
        gCtrl.setBleConnected(connected, millis());
        gUiDirty = true;
    });
    gBle.onPeersChanged([](const std::vector<goldhorn::BlePeerInfo>& peers) {
        gCtrl.setBlePeers(peers);
        gUiDirty = true;
    });
    gBle.onTargetChanged([](const std::string& addr) {
        gStore.savePreferredBlePeer(addr);
    });
    gBle.onMetadataReceived([](const std::string& payload) {
        goldhorn::MediaTrackInfo info{};
        if (goldhorn::parseBleMediaPayload(payload, info)) {
            gCtrl.applyBleMediaMetadata(info);
            gUiDirty = true;
        }
    });

    gBootStartMs = millis();
#if !TEST_MODE
    gCtrl.beginBootConnectionWait(gBootStartMs);
#else
    // Seed 8 sample car-audio presets for bench testing without the Goldhorn DSP connected
    {
        static constexpr const char* kBenchPresets[goldhorn::kPresetSlotCount] = {
            "Daily Drive",
            "SQ Reference",
            "Deep Bass",
            "Highway Cruise",
            "Vocal Stage",
            "Night Lounge",
            "Front Focus",
            "Rock Live",
        };
        goldhorn::GoldhornDspState benchDsp = gCtrl.dspState();
        for (int i = 0; i < goldhorn::kPresetSlotCount; ++i) {
            benchDsp.presets[i].index = i;
            benchDsp.presets[i].name = kBenchPresets[i];
            benchDsp.presets[i].status = (i == 0) ? goldhorn::PresetSlotStatus::Active
                                                  : goldhorn::PresetSlotStatus::Saved;
        }
        benchDsp.activePresetIndex = 0;
        benchDsp.dspSwitching = false;
        gCtrl.applyRemoteDspOnly(benchDsp, gBootStartMs);
    }
#endif

    gUi.sync(gCtrl, buildNetView());
    // Play Sonic Reactor intro + pulsing EQ bars until Goldhorn connects (auto-opens QR Setup after 30s or auth failure)
    gUi.startBootAnimation();
    gWifiStarted = false;  // Defer Wi-Fi scan until after the 1.65s intro burst for silky 60fps animation

    // Arm 10s hardware Task Watchdog on loopTask so any unexpected driver stall auto-recovers
    esp_task_wdt_init(10, true);
    esp_task_wdt_add(nullptr);
}

void loop() {
    esp_task_wdt_reset();
    const uint32_t loopStartUs = micros();
    const uint32_t now = millis();

    gHal.updateBuzzer();
    // Defer SPI-flash log flushes during boot intro, live rotary spins & slide transitions (zero flash-write frame drops!)
    if (gWifiStarted && !gUi.isArcAnimating() && !gUi.isTransitionAnimating()) {
        goldhorn::NetLog::loop();
    }

    // Optional USB Serial commands: 'L'=logs, 'C'=clear logs, 'M'=telemetry, 'S'=screenshot, 'F'=FPS bench, 'T'=test thermal shutdown
    while (Serial.available() > 0) {
        const char c = static_cast<char>(Serial.read());
        if (c == 'L' || c == 'l') goldhorn::NetLog::dumpToSerial();
        else if (c == 'C' || c == 'c') goldhorn::NetLog::clear();
        else if (c == 'M' || c == 'm') printSystemTelemetry();
        else if (c == 'S' || c == 's') gUi.captureScreenshot(Serial);
        else if (c == 'F' || c == 'f') {
            esp_task_wdt_delete(nullptr);
            gUi.runFpsBenchmark(Serial);
            esp_task_wdt_add(nullptr);
        }
        else if (c == 'T' || c == 't') triggerThermalShutdown(88.0f, true);
#if TEST_MODE
        else if (c == '1' || c == '2' || c == '3' || c == '0') {
            gOtaPreviewState = static_cast<uint8_t>(c - '0');
            if (gOtaPreviewState > 0 && gCtrl.screen() != goldhorn::ScreenId::FirmwareUpdate) {
                gUi.stopBootAnimation();
                if (gCtrl.screen() != goldhorn::ScreenId::Settings) gCtrl.onLongPress(now);
                const int delta = static_cast<int>(goldhorn::SettingsItem::UpdateFirmware) -
                                  static_cast<int>(gCtrl.focusedSettingsItem());
                if (delta != 0) gCtrl.onRotaryDelta(delta, now);
                gCtrl.onShortPress(now);  // Enters FirmwareUpdate without starting SoftAP
            } else if (gOtaPreviewState == 0 && gCtrl.screen() == goldhorn::ScreenId::FirmwareUpdate) {
                gCtrl.onShortPress(now);
            }
            gUiDirty = true;
        }
#endif
    }

    // Periodic ESP32-S3 silicon thermal protection check (every 5s)
    if (static_cast<uint32_t>(now - gLastThermalCheckMs) >= 5000) {
        gLastThermalCheckMs = now;
        const float tempC = BoardHal::readChipTempC();
        const auto prevLvl = gThermal.level();
        const auto lvl = gThermal.update(tempC);
        if (lvl != prevLvl) {
            if (lvl == goldhorn::ThermalLevel::Throttled) {
                goldhorn::NetLog::logf("THERM", "High temp %.1f C -> capping AMOLED brightness to Low", tempC);
            } else if (lvl == goldhorn::ThermalLevel::Normal) {
                goldhorn::NetLog::logf("THERM", "Cooled to %.1f C -> restoring normal brightness", tempC);
            }
        }
        if (lvl == goldhorn::ThermalLevel::Critical) {
            triggerThermalShutdown(tempC, true);
        }
    }

    // Start BLE HID + Wi-Fi STA silently during the static hold phase of the Audio Tunerz splash
    // (after the 500ms fade-in completes, so neither fade-in nor Sonic Reactor ever stutters)
    if (!gWifiStarted && (!gUi.isBootAnimating() || static_cast<uint32_t>(now - gBootStartMs) >= 550)) {
        gWifiStarted = true;
        gBle.begin(gCtrl.settings().btEnabled, gStore.loadPreferredBlePeer());
        startGoldhornWifi();
    }

    if (gWifiStarted) {
        gBle.loop();
    }

    if (gPortal.isActive()) {
        gPortal.loop();
        if (gPortal.isOtaRebootDue(now)) {
            goldhorn::NetLog::logLine("OTA", "Rebooting into new firmware");
            goldhorn::NetLog::flushNow();
            gPortal.stop();
            Serial.println("[OTA] Rebooting into new firmware...");
            Serial.flush();
            delay(80);
            ESP.restart();
        }
        if (gPortal.hasSavedCredentials()) {
            gWifiCreds = gPortal.consumeSavedCredentials();
            gStore.saveWifi(gWifiCreds);
            delay(250);  // Let HTTP confirmation reach iPhone before dropping SoftAP
            gPortal.stop();
            gBle.resumeAfterPortal();
            gCtrl.onWifiCredentialsSaved(now);
            if (gCtrl.settings().buzzer != goldhorn::BuzzerMode::Off) {
                gHal.beepStartup();
            }
            startGoldhornWifi();
            gUiDirty = true;
        }
    } else if (gWifiStarted && !gUi.isTransitionAnimating() && !gUi.isArcAnimating()) {
        gNet.loop();
    }

    // Update boot-to-Wi-Fi gating (30s timeout / auth-fail -> QR Setup) and mid-drive disconnect lockout
    if (!gPortal.isActive()) {
        const auto ls = gNet.linkState();
#if !TEST_MODE
        const bool wifiUiConnected = (ls == goldhorn::NetLinkState::Connected);
        const bool wifiUiConnecting = (ls == goldhorn::NetLinkState::ConnectingWifi ||
                                       ls == goldhorn::NetLinkState::ConnectingDsp);
#else
        // In test mode, treat Wi-Fi STA association as Connected for desk UI testing
        const bool wifiUiConnected = (ls == goldhorn::NetLinkState::Connected ||
                                      ls == goldhorn::NetLinkState::ConnectingDsp);
        const bool wifiUiConnecting = (ls == goldhorn::NetLinkState::ConnectingWifi);
#endif
        const auto wUi = wifiUiConnected ? goldhorn::WifiUiState::Connected
                                         : (wifiUiConnecting ? goldhorn::WifiUiState::Connecting
                                                             : goldhorn::WifiUiState::NotConnected);
        gCtrl.setWifiUiState(wUi, !gWifiCreds.ssid.empty());

        const bool bootIntroDone = gWifiStarted && gUi.isBootIntroFinished();
        const auto prevPhase = gCtrl.linkPhase();
        const auto prevScr = gCtrl.screen();
        dispatchActions(gCtrl.updateLinkStatus(gNet.isReady(),
                                               gNet.hasCredentials(),
                                               gNet.authFailed(),
                                               bootIntroDone,
                                               now));
        if (gCtrl.linkPhase() != prevPhase || gCtrl.screen() != prevScr) {
            gUiDirty = true;
        }
    }

    // 1. Hardware PCNT Rotary Encoder (locked out during Boot & Reconnecting overlay)
    const int32_t rawDelta = gHal.consumeEncoderDelta();
    if (rawDelta != 0 && !gUi.isBootAnimating() && !gCtrl.isControlsLocked()) {
        const int32_t scaledDelta = applyMasterVelocity(rawDelta, now);
        dispatchActions(gCtrl.onRotaryDelta(scaledDelta, now));
        gUiDirty = true;
    }

    // 2. Physical Push Button (IO0)
    //    During Boot or Reconnecting: ONLY LongPress is active (opens Wi-Fi Setup QR).
    const ButtonEvent btn = gHal.pollButton();
    if (btn == ButtonEvent::ShortPress) {
        if (!gUi.isBootAnimating() && !gCtrl.isControlsLocked()) {
            dispatchActions(gCtrl.onShortPress(now));
            gUiDirty = true;
        }
    } else if (btn == ButtonEvent::LongPress) {
        dispatchActions(gCtrl.onLongPress(now));
        gUiDirty = true;
    } else if (btn == ButtonEvent::HardReset) {
        goldhorn::NetLog::logf("SYS", "Hard restart triggered (6s knob hold)");
        goldhorn::NetLog::loop();
        if (gCtrl.settings().buzzer != goldhorn::BuzzerMode::Off) {
            gHal.beepDoubleTap();
        }
        Serial.flush();
        delay(120);
        ESP.restart();
    }

    // 3. Capacitive Touch Gestures
    //    Poll on any unlocked screen so tapping anywhere restarts the auto-dim / auto-return timer,
    //    or wakes brightness cleanly when auto-dimmed.
    const bool touchGesturesAllowed = !gUi.isBootAnimating() &&
                                      !gCtrl.isControlsLocked() &&
                                      (gCtrl.screen() == goldhorn::ScreenId::MasterVolume ||
                                       gCtrl.screen() == goldhorn::ScreenId::SubVolume ||
                                       gCtrl.screen() == goldhorn::ScreenId::Player);
    const bool pollTouch = !gUi.isBootAnimating() && (!gCtrl.isControlsLocked() || gCtrl.isDimmed());
    if (pollTouch) {
        const TouchState ts = gHal.pollTouch();
        if (ts.gesture == TouchGesture::Tap && gCtrl.onWakeTap(now)) {
            // Single tap on any dimmed screen wakes brightness cleanly without triggering underlying buttons
            gUiDirty = true;
        } else if (ts.gesture != TouchGesture::None) {
            // Any tap/swipe restarts the auto-dim & auto-return idle timers
            gCtrl.resetIdleTimer(now);
            if (touchGesturesAllowed) {
                if (ts.gesture == TouchGesture::DoubleTap) {
                    dispatchActions(gCtrl.onDoubleTap(now));
                    gUiDirty = true;
                } else if (ts.gesture == TouchGesture::SwipeDown) {
                    dispatchActions(gCtrl.onSwipeDown(now));
                    gUiDirty = true;
                } else if (ts.gesture == TouchGesture::SwipeLeft) {
                    dispatchActions(gCtrl.onSwipeLeft(now));
                    gUiDirty = true;
                } else if (ts.gesture == TouchGesture::SwipeRight) {
                    dispatchActions(gCtrl.onSwipeRight(now));
                    gUiDirty = true;
                } else if (ts.gesture == TouchGesture::Tap) {
                    const auto hit = gUi.hitTestTap(ts.x, ts.y, gCtrl);
                    if (hit.action == goldhorn::UiTapAction::OpenSettings) {
                        dispatchActions(gCtrl.onSettingsIconTap(now));
                        gUiDirty = true;
                    } else if (hit.action == goldhorn::UiTapAction::MediaPlayPause) {
                        dispatchActions(gCtrl.onMediaPlayPause(now));
                        gUiDirty = true;
                    } else if (hit.action == goldhorn::UiTapAction::MediaNext) {
                        dispatchActions(gCtrl.onMediaNext(now));
                        gUiDirty = true;
                    } else if (hit.action == goldhorn::UiTapAction::MediaPrev) {
                        dispatchActions(gCtrl.onMediaPrev(now));
                        gUiDirty = true;
                    }
                }
            }
        }
    }

    // 4. State-machine timers (keep idle timer fresh while boot animation is playing so display never auto-dims on boot!)
    if (gUi.isBootAnimating()) {
        gCtrl.resetIdleTimer(now);
    }
    const auto prevScreen = gCtrl.screen();
    const bool prevSwitching = gCtrl.isPresetSwitching();
    dispatchActions(gCtrl.tick(now));
#if TEST_MODE
    if (gBenchSwitchActive && static_cast<int32_t>(now - gBenchSwitchDoneMs) >= 0) {
        gBenchSwitchActive = false;
        goldhorn::GoldhornDspState benchDsp = gCtrl.dspState();
        benchDsp.activePresetIndex = gBenchSwitchSlot;
        benchDsp.dspSwitching = false;
        for (int i = 0; i < goldhorn::kPresetSlotCount; ++i) {
            if (benchDsp.presets[i].status != goldhorn::PresetSlotStatus::Empty) {
                benchDsp.presets[i].status = (i == gBenchSwitchSlot)
                                                 ? goldhorn::PresetSlotStatus::Active
                                                 : goldhorn::PresetSlotStatus::Saved;
            }
        }
        gCtrl.applyRemoteDspOnly(benchDsp, now);
        gUiDirty = true;
    }
#endif
    if (gCtrl.screen() != prevScreen || gCtrl.isPresetSwitching() != prevSwitching) {
        gUiDirty = true;
    }

    // 5. Smooth hardware AMOLED brightness ramp
    updateSmoothBrightness(now);

    // 6. Sync LVGL widgets on state changes + 1 Hz link/portal refresh (defer 1 Hz idle sync during active slide/spin!)
    const bool idleSyncDue = !gUi.isTransitionAnimating() && !gUi.isArcAnimating() &&
                             static_cast<uint32_t>(now - gLastNetSyncMs) >= 1000;
    if (gUiDirty || gUi.consumeNeedsSync() || idleSyncDue) {
        gUiDirty = false;
        gLastNetSyncMs = now;
        gUi.sync(gCtrl, buildNetView());
    }

    // 7. Pump Sonic Reactor boot animation, then drive 60fps LVGL UI
#if TEST_MODE
    const bool bootReady = static_cast<uint32_t>(now - gBootStartMs) >= 7200;
#else
    const bool bootReady = (gCtrl.linkPhase() == goldhorn::LinkPhase::Connected);
#endif
    const bool wasBootAnim = gUi.isBootAnimating();
    gUi.loop(bootReady);
    if (wasBootAnim && !gUi.isBootAnimating()) {
        // Start auto-dim countdown cleanly from the moment live UI appears
        gCtrl.resetIdleTimer(millis());
    }

    const uint32_t loopDurUs = static_cast<uint32_t>(micros() - loopStartUs);
    gLoopAccUs += loopDurUs;
    ++gLoopSamples;
    if (loopDurUs > gLoopMaxUs) gLoopMaxUs = loopDurUs;

    // Adaptive CPU cadence: 1ms during active animations/transitions/portal, 4ms cool idle (4x fewer wakeups!)
    const bool highActivity = gUi.isBootAnimating() || gUi.isArcAnimating() ||
                              gUi.isTransitionAnimating() || gPortal.isActive();
    delay(highActivity ? 1 : 4);
}
