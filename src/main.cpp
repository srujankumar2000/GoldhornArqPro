#include <Arduino.h>
#include <cmath>
#include "app_config.h"
#include "arq_ui.h"
#include "board_hal.h"
#include "controller_state.h"
#include "goldhorn_net.h"
#include "net_log.h"
#include "nvs_store.h"
#include "pin_config.h"
#include "wifi_portal.h"

#if __has_include("secrets.h")
#include "secrets.h"
#else
#include "secrets.h.example"
#endif

namespace {

BoardHal gHal;
goldhorn::NvsSettingsStore gStore;
goldhorn::WifiCredentials gWifiCreds;
goldhorn::ControllerState gCtrl(0);
goldhorn::GoldhornNetClient gNet;
goldhorn::WifiSetupPortal gPortal;
goldhorn::ArqUi gUi;

float gCurrentBrightness = 255.0f;
uint8_t gLastHwBrightness = 255;
uint32_t gLastBriStepMs = 0;
uint32_t gLastNetSyncMs = 0;
uint32_t gLastMasterDetentMs = 0;
uint32_t gBootStartMs = 0;
bool gWifiStarted = false;
bool gUiDirty = true;

void startGoldhornWifi() {
    gNet.begin(gWifiCreds.ssid.c_str(),
               gWifiCreds.password.c_str(),
               gWifiCreds.hostIp.c_str(),
               GOLDHORN_MPD_PORT,
               GOLDHORN_DSP_PORT);
}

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
    if (act.enterWifiSetup) {
        goldhorn::NetLog::logLine("UI", "Entering Wi-Fi Setup QR Portal");
        goldhorn::NetLog::flushNow();
        gNet.stop();
        gPortal.start(gWifiCreds);
        gUiDirty = true;
        return;
    }
    if (act.exitWifiSetup) {
        goldhorn::NetLog::logLine("UI", "Exiting Wi-Fi Setup QR Portal");
        gPortal.stop();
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
        if (!ok) {
            // Offline desk test: immediately apply selected preset locally so all 8 test presets work!
            goldhorn::GoldhornDspState sim = gCtrl.dspState();
            sim.activePresetIndex = act.presetToSend;
            sim.dspSwitching = false;
            gCtrl.applyRemoteDspOnly(sim, millis());
        }
    }
}

// Automotive rotary acceleration on Master Volume (0-100):
// Slow clicks = exact ±1 precision; brisk twists = effortless 2x/3x sweep
int32_t applyMasterVelocity(int32_t rawDetents, uint32_t nowMs) {
    if (gCtrl.screen() != goldhorn::ScreenId::MasterVolume || rawDetents == 0) {
        return rawDetents;
    }
    const uint32_t dt = nowMs - gLastMasterDetentMs;
    gLastMasterDetentMs = nowMs;

    int32_t mult = 1;
    if (dt < 45) {
        mult = 3;
    } else if (dt < 110) {
        mult = 2;
    }
    return rawDetents * mult;
}

void updateSmoothBrightness(uint32_t nowMs) {
    if (static_cast<uint32_t>(nowMs - gLastBriStepMs) < 16) return;
    gLastBriStepMs = nowMs;

    const float target = static_cast<float>(gCtrl.targetBrightnessByte());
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
    goldhorn::NetStatusView view{};
    view.linkState = gNet.linkState();
    view.rssi = gNet.rssi();
    view.hostIp = gWifiCreds.hostIp.c_str();
    view.ssid = gWifiCreds.ssid.c_str();
    view.qrPayload = goldhorn::WifiSetupPortal::kQrPayload;
    view.portalClients = gPortal.connectedClients();
    return view;
}

void printSystemTelemetry() {
    lv_mem_monitor_t lvMon{};
    lv_mem_monitor(&lvMon);
    Serial.printf("[SYS] Heap free=%u B (min=%u B) | PSRAM free=%u B | LVGL used=%u%% (%u/%u B, frag=%u%%)\n",
                  static_cast<unsigned>(ESP.getFreeHeap()),
                  static_cast<unsigned>(ESP.getMinFreeHeap()),
                  static_cast<unsigned>(ESP.getFreePsram()),
                  static_cast<unsigned>(lvMon.used_pct),
                  static_cast<unsigned>(lvMon.total_size - lvMon.free_size),
                  static_cast<unsigned>(lvMon.total_size),
                  static_cast<unsigned>(lvMon.frag_pct));
}

}  // namespace

void setup() {
    Serial.begin(115200);
    const uint32_t waitStart = millis();
    while (!Serial && (millis() - waitStart) < 1000) {
        delay(10);
    }

    Serial.println("\n================================================");
    Serial.printf(" %s v%s — Live Goldhorn Wi-Fi + QR Setup\n", APP_NAME, APP_VERSION);
    Serial.println("================================================");

    goldhorn::NetLog::begin();
    gCtrl.loadSettings(gStore.load());
    gWifiCreds = gStore.loadWifi(GOLDHORN_WIFI_SSID, GOLDHORN_WIFI_PASS, GOLDHORN_HOST_IP);
    goldhorn::NetLog::logf("BOOT", "=== %s v%s | SSID='%s' IP=%s ===",
                           APP_NAME, APP_VERSION,
                           gWifiCreds.ssid.c_str(), gWifiCreds.hostIp.c_str());

    gHal.begin();
    gCurrentBrightness = static_cast<float>(gCtrl.targetBrightnessByte());
    gLastHwBrightness = gCtrl.targetBrightnessByte();
    gHal.setBrightness(gLastHwBrightness);

    if (gCtrl.settings().buzzer != goldhorn::BuzzerMode::Off) {
        gHal.beepStartup();
    }

    gUi.begin(gHal.display());

    gNet.onMpdUpdated([](int masterVol, bool muted) {
        gCtrl.applyRemoteMasterVolume(masterVol, muted, millis());
        gUiDirty = true;
    });
    gNet.onDspUpdated([](const goldhorn::GoldhornDspState& st) {
        gCtrl.applyRemoteDspOnly(st, millis());
        gUiDirty = true;
    });

    // Seed 8 test presets for desk preview (overwritten automatically when real Goldhorn DSP connects)
    {
        goldhorn::GoldhornDspState seed{};
        goldhorn::parseDspLine("DSPmode=21111111:\n", seed);
        goldhorn::parseDspLine(
            "DSP_MODE_NAME_LIST=Daily Drive/Vocal Focus/Jazz Club/Rock Live/Classical Hall/Bass Boost/Highway Mode/Studio Flat:\n",
            seed);
        gCtrl.applyRemoteDspOnly(seed, 0);
    }

    gUi.sync(gCtrl, buildNetView());
    // Play Sonic Reactor boot animation for 5 seconds, then transition straight to Master Volume!
    gUi.startBootAnimation();
    gBootStartMs = millis();
    gWifiStarted = false;  // Defer Wi-Fi scan until after the 1.65s intro burst for silky 60fps animation
}

void loop() {
    const uint32_t now = millis();

    gHal.updateBuzzer();
    // Defer SPI-flash log flushes only during the 1.65s intro burst
    if (gWifiStarted) {
        goldhorn::NetLog::loop();
    }

    // Optional USB Serial commands: 'L'=dump logs, 'C'=clear logs, 'M'=memory telemetry, 'S'=screenshot
    while (Serial.available() > 0) {
        const char c = static_cast<char>(Serial.read());
        if (c == 'L' || c == 'l') goldhorn::NetLog::dumpToSerial();
        else if (c == 'C' || c == 'c') goldhorn::NetLog::clear();
        else if (c == 'M' || c == 'm') printSystemTelemetry();
        else if (c == 'S' || c == 's') gUi.captureScreenshot(Serial);
    }

    // Start Wi-Fi STA silently after the heavy 1.65s gyro/shockwave/ARQ burst finishes
    if (!gWifiStarted && (!gUi.isBootAnimating() || static_cast<uint32_t>(now - gBootStartMs) >= 1650)) {
        gWifiStarted = true;
        startGoldhornWifi();
    }

    if (gPortal.isActive()) {
        gPortal.loop();
        if (gPortal.hasSavedCredentials()) {
            gWifiCreds = gPortal.consumeSavedCredentials();
            gStore.saveWifi(gWifiCreds);
            delay(250);  // Let HTTP confirmation reach iPhone before dropping SoftAP
            gPortal.stop();
            gCtrl.closeWifiSetup(now);
            if (gCtrl.settings().buzzer != goldhorn::BuzzerMode::Off) {
                gHal.beepStartup();
            }
            startGoldhornWifi();
            gUiDirty = true;
        }
    } else if (gWifiStarted) {
        gNet.loop();
    }

    // 1. Hardware PCNT Rotary Encoder
    const int32_t rawDelta = gHal.consumeEncoderDelta();
    if (rawDelta != 0 && !gUi.isBootAnimating()) {
        const int32_t scaledDelta = applyMasterVelocity(rawDelta, now);
        dispatchActions(gCtrl.onRotaryDelta(scaledDelta, now));
        gUiDirty = true;
    }

    // 2. Physical Push Button (IO0)
    //    On loading screen: ONLY LongPress opens Settings; ShortPress does not enter Volume.
    const ButtonEvent btn = gHal.pollButton();
    if (btn == ButtonEvent::ShortPress) {
        if (!gUi.isBootAnimating()) {
            dispatchActions(gCtrl.onShortPress(now));
            gUiDirty = true;
        }
    } else if (btn == ButtonEvent::LongPress) {
        if (gUi.isBootAnimating()) {
            gUi.stopBootAnimation();
        }
        dispatchActions(gCtrl.onLongPress(now));
        gUiDirty = true;
    }

    // 3. Capacitive Touch Gestures (skip I2C polling completely on Settings, Presets, WifiSetup & boot!)
    const bool touchAllowed = !gUi.isBootAnimating() &&
                              (gCtrl.screen() == goldhorn::ScreenId::MasterVolume ||
                               gCtrl.screen() == goldhorn::ScreenId::SubVolume);
    if (touchAllowed) {
        const TouchState ts = gHal.pollTouch();
        if (ts.gesture == TouchGesture::DoubleTap) {
            dispatchActions(gCtrl.onDoubleTap(now));
            gUiDirty = true;
        } else if (ts.gesture == TouchGesture::SwipeDown) {
            dispatchActions(gCtrl.onSwipeDown(now));
            gUiDirty = true;
        } else if (ts.gesture == TouchGesture::Tap) {
            const auto hit = gUi.hitTestTap(ts.x, ts.y, gCtrl);
            if (hit.action == goldhorn::UiTapAction::OpenSettings) {
                dispatchActions(gCtrl.onSettingsIconTap(now));
                gUiDirty = true;
            }
        }
    }

    // 4. State-machine timers
    const auto prevScreen = gCtrl.screen();
    dispatchActions(gCtrl.tick(now));
    if (gCtrl.screen() != prevScreen) {
        gUiDirty = true;
    }

    // 5. Smooth hardware AMOLED brightness ramp
    updateSmoothBrightness(now);

    // 6. Sync LVGL widgets on state changes + 1 Hz link/portal refresh
    if (gUiDirty || static_cast<uint32_t>(now - gLastNetSyncMs) >= 1000) {
        gUiDirty = false;
        gLastNetSyncMs = now;
        gUi.sync(gCtrl, buildNetView());
    }

    // 7. Pump 5-second Sonic Reactor boot animation, then hand off cleanly to Master Volume LVGL UI
    const bool bootDurationDone = static_cast<uint32_t>(now - gBootStartMs) >= 5000;
    gUi.loop(bootDurationDone);

    // Adaptive CPU cadence: 1ms during active animations/portal, 4ms cool idle (4x fewer wakeups!)
    const bool highActivity = gUi.isBootAnimating() || gUi.isArcAnimating() || gPortal.isActive();
    delay(highActivity ? 1 : 4);
}
