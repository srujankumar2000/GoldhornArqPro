#include <cstdlib>
#include <unity.h>
#include "controller_state.h"
#include "thermal_guard.h"

using namespace goldhorn;

void setUp() {}
void tearDown() {}

void test_rotary_coalescing_and_echo_guard() {
    ControllerState ctrl(1000);
    ctrl.applyRemoteMasterVolume(50, false, 1000);  // MPD 50 -> step 30
    TEST_ASSERT_EQUAL_INT(30, ctrl.displayedMasterVolume());

    // Rapid rotary spins update display immediately on 0..60 scale, without sending immediately
    auto a1 = ctrl.onRotaryDelta(+1, 1010);
    TEST_ASSERT_FALSE(a1.sendMasterVol);
    TEST_ASSERT_EQUAL_INT(31, ctrl.displayedMasterVolume());

    auto a2 = ctrl.onRotaryDelta(+4, 1030);
    TEST_ASSERT_FALSE(a2.sendMasterVol);
    TEST_ASSERT_EQUAL_INT(35, ctrl.displayedMasterVolume());

    // Before 60ms coalesce window -> still queued
    auto t1 = ctrl.tick(1060);
    TEST_ASSERT_FALSE(t1.sendMasterVol);

    // At 1070ms (60ms since 1010ms) -> single coalesced TCP command emitted with exact MPD fixed-point (35 -> 58)!
    auto t2 = ctrl.tick(1070);
    TEST_ASSERT_TRUE(t2.sendMasterVol);
    TEST_ASSERT_EQUAL_INT(58, t2.masterVolToSend);

    // Stale remote echo during 750ms echo guard must NOT jump the dial backward
    ctrl.applyRemoteMasterVolume(52, false, 1600);
    TEST_ASSERT_EQUAL_INT(35, ctrl.displayedMasterVolume());

    // After echo guard expires (1070 + 750 = 1820) -> remote sync (e.g. from Goldhorn app) takes effect
    ctrl.applyRemoteMasterVolume(65, false, 1900);  // MPD 65 -> step 39
    TEST_ASSERT_EQUAL_INT(39, ctrl.displayedMasterVolume());
}

void test_double_tap_mute_and_restore() {
    ControllerState ctrl(1000);
    ctrl.applyRemoteMasterVolume(75, false, 1000);  // MPD 75 -> step 45

    // Double-tap -> mutes immediately, stores step 45, sends setvol 0
    auto m1 = ctrl.onDoubleTap(1100);
    TEST_ASSERT_TRUE(ctrl.isMuted());
    TEST_ASSERT_EQUAL_INT(0, ctrl.displayedMasterVolume());
    TEST_ASSERT_EQUAL_INT(45, ctrl.preMuteVolume());
    TEST_ASSERT_TRUE(m1.sendMasterVol);
    TEST_ASSERT_EQUAL_INT(0, m1.masterVolToSend);

    // Second double-tap -> restores exact step 45 and sends setvol 75 immediately
    auto m2 = ctrl.onDoubleTap(1500);
    TEST_ASSERT_FALSE(ctrl.isMuted());
    TEST_ASSERT_EQUAL_INT(45, ctrl.displayedMasterVolume());
    TEST_ASSERT_TRUE(m2.sendMasterVol);
    TEST_ASSERT_EQUAL_INT(75, m2.masterVolToSend);

    // Double-tap on SubVolume must NOT mute
    ctrl.onShortPress(1600);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::SubVolume), static_cast<int>(ctrl.screen()));
    auto mSub = ctrl.onDoubleTap(1700);
    TEST_ASSERT_FALSE(mSub.sendMasterVol);
    TEST_ASSERT_FALSE(ctrl.isMuted());
}

void test_screen_cycle_and_preset_selection() {
    ControllerState ctrl(1000);
    GoldhornDspState dsp;
    parseDspLine("DSPmode=21001000:\n", dsp);
    parseDspLine("DSP_MODE_NAME_LIST=Driver/Passenger///Bass///:\n", dsp);
    ctrl.applyRemoteDspState(dsp, 1000);

    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));

    // Short press -> SubVolume
    ctrl.onShortPress(1100);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::SubVolume), static_cast<int>(ctrl.screen()));

    // Rotary on Sub adjusts sub volume & coalesces
    ctrl.onRotaryDelta(+3, 1120);
    TEST_ASSERT_EQUAL_INT(18, ctrl.displayedSubVolume());
    auto subFlush = ctrl.tick(1185);
    TEST_ASSERT_TRUE(subFlush.sendSubVol);
    TEST_ASSERT_EQUAL_INT(18, subFlush.subVolToSend);

    // Short press on SubVolume -> toggles back to MasterVolume
    ctrl.onShortPress(1200);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));

    // Long press -> Settings (focused on Presets at index 0), Short press -> Presets!
    ctrl.onLongPress(1210);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::Presets), static_cast<int>(ctrl.focusedSettingsItem()));
    ctrl.onShortPress(1220);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Presets), static_cast<int>(ctrl.screen()));
    TEST_ASSERT_EQUAL_INT(0, ctrl.focusedPresetSlotIndex());

    // Turn knob +2 detents -> skips empty slots 2 & 3, focuses slot 4 ("Bass")!
    ctrl.onRotaryDelta(+2, 1250);
    TEST_ASSERT_EQUAL_INT(4, ctrl.focusedPresetSlotIndex());
    TEST_ASSERT_FALSE(ctrl.isPresetBackFocused());

    // One more detent -> focuses Back row, short press returns cleanly to Settings!
    ctrl.onRotaryDelta(+1, 1260);
    TEST_ASSERT_TRUE(ctrl.isPresetBackFocused());
    TEST_ASSERT_FALSE(ctrl.isPresetHomeFocused());
    // One more detent -> focuses Home row, short press returns cleanly to Home!
    ctrl.onRotaryDelta(+1, 1262);
    TEST_ASSERT_TRUE(ctrl.isPresetHomeFocused());
    auto homeAct = ctrl.onShortPress(1265);
    TEST_ASSERT_FALSE(homeAct.sendPreset);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));

    // Swipe-down on MasterVolume and SubVolume must NOT open Settings!
    ctrl.onSwipeDown(1266);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));
    ctrl.onShortPress(1267);  // -> SubVolume
    ctrl.onSwipeDown(1268);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::SubVolume), static_cast<int>(ctrl.screen()));
    ctrl.onShortPress(1269);  // -> MasterVolume

    // Re-enter Settings -> Presets -> test Back row returns to Settings
    ctrl.onLongPress(1270);
    ctrl.onShortPress(1271);
    ctrl.onRotaryDelta(+3, 1272);
    TEST_ASSERT_TRUE(ctrl.isPresetBackFocused());
    auto backAct = ctrl.onShortPress(1275);
    TEST_ASSERT_FALSE(backAct.sendPreset);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));

    // Re-enter Presets, select slot 4 -> sends G setDSPmode=4:, locks loading until DSP confirms, then STAYS on Presets!
    ctrl.onShortPress(1280);
    ctrl.onRotaryDelta(+2, 1290);
    auto sel = ctrl.onShortPress(1300);
    TEST_ASSERT_TRUE(sel.sendPreset);
    TEST_ASSERT_EQUAL_INT(4, sel.presetToSend);
    TEST_ASSERT_TRUE(ctrl.isPresetSwitching());
    TEST_ASSERT_EQUAL_INT(0, ctrl.activePresetIndex());
    parseDspLine("DSPmode=10102000:\n", dsp);
    ctrl.applyRemoteDspOnly(dsp, 1500);
    TEST_ASSERT_FALSE(ctrl.isPresetSwitching());
    TEST_ASSERT_EQUAL_INT(4, ctrl.activePresetIndex());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Presets), static_cast<int>(ctrl.screen()));
}

void test_auto_return_and_night_auto_dim() {
    ControllerState ctrl(1000);
    ControllerSettings s;
    s.autoReturnSec = 5;
    s.autoDimSec = 10;
    s.brightness = BrightnessPreset::High;
    ctrl.loadSettings(s);

    ctrl.onShortPress(1000);  // Move to SubVolume
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::SubVolume), static_cast<int>(ctrl.screen()));
    TEST_ASSERT_FALSE(ctrl.isDimmed());
    TEST_ASSERT_EQUAL_UINT8(255, ctrl.targetBrightnessByte());

    // After 5s inactivity -> auto-returns to MasterVolume, still bright
    ctrl.tick(6000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));
    TEST_ASSERT_FALSE(ctrl.isDimmed());

    // After 10s inactivity -> auto-dims for night driving
    ctrl.tick(11000);
    TEST_ASSERT_TRUE(ctrl.isDimmed());
    TEST_ASSERT_EQUAL_UINT8(28, ctrl.targetBrightnessByte());

    // Any knob turn wakes screen immediately
    ctrl.onRotaryDelta(+1, 11500);
    TEST_ASSERT_FALSE(ctrl.isDimmed());
    TEST_ASSERT_EQUAL_UINT8(255, ctrl.targetBrightnessByte());

    // Single tap wakes from auto-dim on any screen (and returns false when already awake)
    TEST_ASSERT_FALSE(ctrl.onWakeTap(11600));
    ctrl.onLongPress(12000);  // Enter Settings
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));
    // Settings stays bright and open for 15s, then auto-returns to Master Volume (still bright!)
    ctrl.tick(17000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));
    TEST_ASSERT_FALSE(ctrl.isDimmed());
    ctrl.tick(22000);
    TEST_ASSERT_FALSE(ctrl.isDimmed());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));
    ctrl.tick(27000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));
    TEST_ASSERT_FALSE(ctrl.isDimmed());
    // Auto-dim triggers 10s AFTER returning to Master Volume (27000 + 10000 = 37000)
    ctrl.tick(36999);
    TEST_ASSERT_FALSE(ctrl.isDimmed());
    ctrl.tick(37000);
    TEST_ASSERT_TRUE(ctrl.isDimmed());
    TEST_ASSERT_TRUE(ctrl.onWakeTap(37500));
    TEST_ASSERT_FALSE(ctrl.isDimmed());
    TEST_ASSERT_EQUAL_UINT8(255, ctrl.targetBrightnessByte());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));

    // Boot animation keeping idle timer fresh prevents immediate post-boot auto-dim
    ctrl.resetIdleTimer(45000);
    ctrl.tick(45000);
    TEST_ASSERT_FALSE(ctrl.isDimmed());
    ctrl.tick(54999);
    TEST_ASSERT_FALSE(ctrl.isDimmed());
    ctrl.tick(55000);
    TEST_ASSERT_TRUE(ctrl.isDimmed());
}

void test_settings_cycling_and_auto_dim_options() {
    ControllerState ctrl(1000);
    // Verify new defaults: Buzzer = Mode, Bright = Med
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BuzzerMode::ModeSwitch), static_cast<int>(ctrl.settings().buzzer));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BrightnessPreset::Medium), static_cast<int>(ctrl.settings().brightness));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(VolumeDisplayMode::Number), static_cast<int>(ctrl.settings().volumeDisplay));

    ctrl.onLongPress(1000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));

    // Order: Presets(0), Wi-Fi(1), Bluetooth(2), Brightness(3), AutoDim(4), AutoReturn(5),
    //        VolumeDisplay(6), Buzzer(7), AfterPreset(8), Reboot(9), Back(10)
    ctrl.onRotaryDelta(+3, 1020);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::Brightness), static_cast<int>(ctrl.focusedSettingsItem()));
    ctrl.onShortPress(1030);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BrightnessPreset::High), static_cast<int>(ctrl.settings().brightness));
    ctrl.onShortPress(1040);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BrightnessPreset::Low), static_cast<int>(ctrl.settings().brightness));

    // AutoDim (index 4): 15 -> 0 (Off) -> 5 -> 10
    ctrl.onRotaryDelta(+1, 1100);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::AutoDim), static_cast<int>(ctrl.focusedSettingsItem()));
    auto act = ctrl.onShortPress(1150);
    TEST_ASSERT_TRUE(act.settingsChanged);
    TEST_ASSERT_EQUAL_UINT16(0, ctrl.settings().autoDimSec);
    ctrl.tick(62000);
    TEST_ASSERT_FALSE(ctrl.isDimmed());
    // Settings auto-returned to MasterVolume during the 60s idle; re-enter Settings & return to AutoDim
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));
    ctrl.onLongPress(62010);
    ctrl.onRotaryDelta(+4, 62020);
    ctrl.onShortPress(62050);
    TEST_ASSERT_EQUAL_UINT16(5, ctrl.settings().autoDimSec);
    ctrl.onShortPress(62060);
    TEST_ASSERT_EQUAL_UINT16(10, ctrl.settings().autoDimSec);

    // AutoReturn (index 5): 5 -> 10
    ctrl.onRotaryDelta(+1, 62070);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::AutoReturn), static_cast<int>(ctrl.focusedSettingsItem()));
    ctrl.onShortPress(62080);
    TEST_ASSERT_EQUAL_UINT16(10, ctrl.settings().autoReturnSec);

    // VolumeDisplay / Volume Unit (index 6): Number (default) -> Percent -> Number
    ctrl.onRotaryDelta(+1, 62082);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::VolumeDisplay), static_cast<int>(ctrl.focusedSettingsItem()));
    auto vAct = ctrl.onShortPress(62084);
    TEST_ASSERT_TRUE(vAct.settingsChanged);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(VolumeDisplayMode::Percent), static_cast<int>(ctrl.settings().volumeDisplay));
    ctrl.onShortPress(62086);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(VolumeDisplayMode::Number), static_cast<int>(ctrl.settings().volumeDisplay));

    // Buzzer (index 7): Mode -> All -> Off
    ctrl.onRotaryDelta(+1, 62088);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::Buzzer), static_cast<int>(ctrl.focusedSettingsItem()));
    ctrl.onShortPress(62090);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BuzzerMode::AllClicks), static_cast<int>(ctrl.settings().buzzer));
    ctrl.onShortPress(62092);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BuzzerMode::Off), static_cast<int>(ctrl.settings().buzzer));

    // On Preset (index 8): Stay -> Settings -> Home -> Stay
    ctrl.onRotaryDelta(+1, 62095);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::AfterPreset), static_cast<int>(ctrl.focusedSettingsItem()));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PresetAction::Stay), static_cast<int>(ctrl.settings().afterPreset));
    ctrl.onShortPress(62100);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PresetAction::Settings), static_cast<int>(ctrl.settings().afterPreset));
    ctrl.onShortPress(62110);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PresetAction::Home), static_cast<int>(ctrl.settings().afterPreset));
    ctrl.onShortPress(62120);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(PresetAction::Stay), static_cast<int>(ctrl.settings().afterPreset));

    // Update Firmware (index 9) -> placeholder
    ctrl.onRotaryDelta(+1, 62125);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::UpdateFirmware), static_cast<int>(ctrl.focusedSettingsItem()));

    // Restart / Reboot (index 10)
    ctrl.onRotaryDelta(+1, 62132);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::Reboot), static_cast<int>(ctrl.focusedSettingsItem()));
    auto reb = ctrl.onShortPress(62140);
    TEST_ASSERT_TRUE(reb.rebootDevice);

    // Factory Reset (index 11): opens confirmation popup defaulting to Cancel (0)
    ctrl.onRotaryDelta(+1, 62142);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::FactoryReset), static_cast<int>(ctrl.focusedSettingsItem()));
    auto openPop = ctrl.onShortPress(62143);
    TEST_ASSERT_FALSE(openPop.factoryReset);
    TEST_ASSERT_TRUE(ctrl.isFactoryResetPopupOpen());
    TEST_ASSERT_EQUAL_INT(0, ctrl.factoryResetPopupIndex());  // Safe default: Cancel

    // Pressing immediately cancels without wiping
    auto cancelPop = ctrl.onShortPress(62144);
    TEST_ASSERT_FALSE(cancelPop.factoryReset);
    TEST_ASSERT_FALSE(ctrl.isFactoryResetPopupOpen());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));

    // Re-open and long-press dismisses popup safely (stays in Settings)
    ctrl.onShortPress(62145);
    TEST_ASSERT_TRUE(ctrl.isFactoryResetPopupOpen());
    ctrl.onLongPress(62146);
    TEST_ASSERT_FALSE(ctrl.isFactoryResetPopupOpen());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));

    // Re-open, rotate to Reset Device (1), press -> triggers factoryReset!
    ctrl.onShortPress(62147);
    ctrl.onRotaryDelta(+1, 62148);
    TEST_ASSERT_EQUAL_INT(1, ctrl.factoryResetPopupIndex());
    auto confirmReset = ctrl.onShortPress(62149);
    TEST_ASSERT_TRUE(confirmReset.factoryReset);
    TEST_ASSERT_FALSE(ctrl.isFactoryResetPopupOpen());

    // About (index 12, after Factory Reset): default focus on Back (0); +1 focuses More (1) -> opens Device Info -> press closes; Back returns to Settings
    ctrl.onRotaryDelta(+1, 62150);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::About), static_cast<int>(ctrl.focusedSettingsItem()));
    ctrl.onShortPress(62151);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::About), static_cast<int>(ctrl.screen()));
    TEST_ASSERT_EQUAL_INT(0, ctrl.focusedAboutIndex());
    ctrl.onRotaryDelta(+1, 62152);  // Focus More (1)
    ctrl.onShortPress(62153);
    TEST_ASSERT_TRUE(ctrl.isAboutDetailsOpen());
    ctrl.onShortPress(62154);  // Close Device Info
    TEST_ASSERT_FALSE(ctrl.isAboutDetailsOpen());
    ctrl.onRotaryDelta(-1, 62155);  // Focus Back (0)
    ctrl.onShortPress(62156);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::About), static_cast<int>(ctrl.focusedSettingsItem()));

    // Exit Settings back to MasterVolume
    ctrl.onLongPress(62160);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));
}

void test_after_preset_selection_modes() {
    ControllerState ctrl(1000);
    GoldhornDspState dsp;
    parseDspLine("DSPmode=21100000:\n", dsp);
    parseDspLine("DSP_MODE_NAME_LIST=Daily/Vocal/Jazz/////:\n", dsp);
    ctrl.applyRemoteDspState(dsp, 1000);

    // 1. PresetAction::Settings -> stays locked & loading on Presets until DSP confirms, then returns to Settings
    ControllerSettings s = ctrl.settings();
    s.afterPreset = PresetAction::Settings;
    ctrl.loadSettings(s);

    ctrl.onLongPress(1100);   // Settings
    ctrl.onShortPress(1120);  // Presets
    ctrl.onRotaryDelta(+1, 1140);
    auto a1 = ctrl.onShortPress(1160);
    TEST_ASSERT_TRUE(a1.sendPreset);
    TEST_ASSERT_EQUAL_INT(1, a1.presetToSend);
    TEST_ASSERT_TRUE(ctrl.isPresetSwitching());
    TEST_ASSERT_EQUAL_INT(1, ctrl.pendingPresetSlot());
    TEST_ASSERT_EQUAL_INT(0, ctrl.activePresetIndex());  // Not changed until DSP confirms
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Presets), static_cast<int>(ctrl.screen()));

    // All inputs on Presets are ignored while awaiting DSP confirmation
    ctrl.onRotaryDelta(+1, 1200);
    TEST_ASSERT_EQUAL_INT(1, ctrl.focusedPresetListPos());
    auto blockedPress = ctrl.onShortPress(1220);
    TEST_ASSERT_FALSE(blockedPress.sendPreset);
    ctrl.onLongPress(1240);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Presets), static_cast<int>(ctrl.screen()));

    // Unrelated DSP update before confirmation must keep loading
    ctrl.applyRemoteDspOnly(dsp, 1260);
    TEST_ASSERT_TRUE(ctrl.isPresetSwitching());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Presets), static_cast<int>(ctrl.screen()));

    // DSP sends dspswitchmode=1 then dspswitchmode=0 + updated active preset -> unlocks & navigates to Settings
    parseDspLine("dspswitchmode=1:\n", dsp);
    ctrl.applyRemoteDspOnly(dsp, 1300);
    TEST_ASSERT_TRUE(ctrl.isPresetSwitching());
    parseDspLine("dspswitchmode=0:\n", dsp);
    parseDspLine("DSPmode=12100000:\n", dsp);
    ctrl.applyRemoteDspOnly(dsp, 1605);
    // Regression: stale tick(now) slightly earlier than callback millis() must NEVER trigger auto-return or auto-dim!
    ctrl.tick(1600);
    TEST_ASSERT_FALSE(ctrl.isPresetSwitching());
    TEST_ASSERT_FALSE(ctrl.isDimmed());
    TEST_ASSERT_EQUAL_INT(1, ctrl.activePresetIndex());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));

    // 2. PresetAction::Home -> stays loading on Presets until DSP confirms, then returns straight to MasterVolume
    s.afterPreset = PresetAction::Home;
    ctrl.loadSettings(s);

    ctrl.onShortPress(1700);  // Enter Presets from Settings
    ctrl.onRotaryDelta(+1, 1720);
    auto a2 = ctrl.onShortPress(1740);
    TEST_ASSERT_TRUE(a2.sendPreset);
    TEST_ASSERT_EQUAL_INT(2, a2.presetToSend);
    TEST_ASSERT_TRUE(ctrl.isPresetSwitching());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Presets), static_cast<int>(ctrl.screen()));

    parseDspLine("DSPmode=11200000:\n", dsp);
    ctrl.applyRemoteDspOnly(dsp, 2000);
    TEST_ASSERT_FALSE(ctrl.isPresetSwitching());
    TEST_ASSERT_EQUAL_INT(2, ctrl.activePresetIndex());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));

    // 3. Safety timeout clears lockout if DSP never replies (e.g. lost packet)
    ctrl.onLongPress(2100);   // Settings
    ctrl.onShortPress(2120);  // Presets
    ctrl.onRotaryDelta(-1, 2140);
    auto a3 = ctrl.onShortPress(2160);
    TEST_ASSERT_TRUE(a3.sendPreset);
    TEST_ASSERT_TRUE(ctrl.isPresetSwitching());
    // Auto-return (5s) must NOT kick user out while switching
    ctrl.tick(2160 + 6000);
    TEST_ASSERT_TRUE(ctrl.isPresetSwitching());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Presets), static_cast<int>(ctrl.screen()));
    // At 8s safety timeout, lockout clears
    ctrl.tick(2160 + ControllerState::kPresetSwitchTimeoutMs);
    TEST_ASSERT_FALSE(ctrl.isPresetSwitching());
}

void test_wifi_setup_screen_entry_and_exit() {
    ControllerState ctrl(1000);
    ctrl.onLongPress(1000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));

    // Navigate to Wi-Fi sub-page (index 1), enter it, then select Setup (QR)
    ctrl.onRotaryDelta(+static_cast<int>(SettingsItem::WifiMenu), 1100);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::WifiMenu), static_cast<int>(ctrl.focusedSettingsItem()));
    ctrl.onShortPress(1150);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::WifiMenu), static_cast<int>(ctrl.screen()));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(WifiMenuItem::SetupQr), static_cast<int>(ctrl.focusedWifiMenuItem()));
    auto enter = ctrl.onShortPress(1200);
    TEST_ASSERT_TRUE(enter.enterWifiSetup);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::WifiSetup), static_cast<int>(ctrl.screen()));

    // Auto-dim must NOT dim while scanning QR code
    ctrl.tick(65000);
    TEST_ASSERT_FALSE(ctrl.isDimmed());

    // Pressing knob exits setup cleanly back to Wi-Fi sub-page
    auto exitAct = ctrl.onShortPress(66000);
    TEST_ASSERT_TRUE(exitAct.exitWifiSetup);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::WifiMenu), static_cast<int>(ctrl.screen()));

    // Connecting state -> row 0 = Cancel Connect, 1 = Back, 2 = Home
    ctrl.setWifiUiState(WifiUiState::Connecting);
    TEST_ASSERT_EQUAL_INT(3, ctrl.wifiMenuRowCount());
    auto cancelAct = ctrl.onShortPress(66100);
    TEST_ASSERT_TRUE(cancelAct.disconnectWifi);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(WifiUiState::NotConnected), static_cast<int>(ctrl.wifiUiState()));

    // Connected state -> row 0 = Disconnect, 1 = Forget Network (popup), 2 = Back, 3 = Home
    ctrl.setWifiUiState(WifiUiState::Connected, true);
    TEST_ASSERT_EQUAL_INT(4, ctrl.wifiMenuRowCount());
    ctrl.onRotaryDelta(+1, 66200);
    auto openForget = ctrl.onShortPress(66250);
    TEST_ASSERT_FALSE(openForget.resetWifi);
    TEST_ASSERT_TRUE(ctrl.isWifiForgetPopupOpen());
    TEST_ASSERT_EQUAL_INT(0, ctrl.wifiForgetPopupIndex());  // Safe default: Cancel
    ctrl.onShortPress(66260);  // Cancel
    TEST_ASSERT_FALSE(ctrl.isWifiForgetPopupOpen());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(WifiUiState::Connected), static_cast<int>(ctrl.wifiUiState()));
    ctrl.onShortPress(66270);  // Re-open popup
    ctrl.onRotaryDelta(+1, 66280);  // Select Forget (1)
    auto forgetAct = ctrl.onShortPress(66290);
    TEST_ASSERT_TRUE(forgetAct.resetWifi);
    TEST_ASSERT_FALSE(ctrl.isWifiForgetPopupOpen());
    TEST_ASSERT_EQUAL_INT(static_cast<int>(WifiUiState::NotConnected), static_cast<int>(ctrl.wifiUiState()));
    ctrl.onRotaryDelta(+1, 66300);  // Back (index 1 in NotConnected without saved)
    ctrl.onShortPress(66350);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));
}

void test_dsp_only_update_preserves_master_volume() {
    ControllerState ctrl(1000);
    ctrl.applyRemoteMasterVolume(80, false, 1000);  // MPD 80 -> step 48
    TEST_ASSERT_EQUAL_INT(48, ctrl.displayedMasterVolume());

    // Simulate stale masterVolume=72 inside GoldhornDspState when a :3331 sub push arrives
    GoldhornDspState staleDsp;
    staleDsp.masterVolume = 72;
    staleDsp.subVolume = 28;
    ctrl.applyRemoteDspOnly(staleDsp, 2000);

    // Master volume MUST stay 48, while sub volume updates to 28!
    TEST_ASSERT_EQUAL_INT(48, ctrl.displayedMasterVolume());
    TEST_ASSERT_EQUAL_INT(28, ctrl.displayedSubVolume());
}

void test_exponential_rotary_acceleration() {
    RotaryAccelerator accel;

    // 1. Slow deliberate clicks (>= 140ms) always stay exact +/-1
    TEST_ASSERT_EQUAL_INT(1, accel.scaleMasterVolume(+1, 1000));
    TEST_ASSERT_EQUAL_INT(1, accel.scaleMasterVolume(+1, 1200));
    TEST_ASSERT_EQUAL_INT(-1, accel.scaleMasterVolume(-1, 1400));
    TEST_ASSERT_EQUAL_INT(-1, accel.scaleMasterVolume(-1, 1600));

    // 2. Fast spin DOWN builds exponential weightage up to -6x (for 0..60 scale)
    accel.reset();
    int32_t downSteps[8] = {};
    uint32_t t = 2000;
    for (int i = 0; i < 8; ++i) {
        downSteps[i] = accel.scaleMasterVolume(-1, t);
        t += 30;  // Brisk 30ms between detents
    }
    TEST_ASSERT_EQUAL_INT(-1, downSteps[0]);        // First detent always exact -1
    TEST_ASSERT_TRUE(downSteps[1] <= -2);           // Immediately accelerates
    TEST_ASSERT_TRUE(downSteps[7] <= -5);           // Strong exponential drop on sustained spin
    TEST_ASSERT_TRUE(downSteps[7] >= -6);           // Clamped to -6x max

    // 3. Fast spin UP also accelerates smoothly, capped lower (+4x) than volume DOWN
    accel.reset();
    int32_t upSteps[8] = {};
    t = 4000;
    for (int i = 0; i < 8; ++i) {
        upSteps[i] = accel.scaleMasterVolume(+1, t);
        t += 30;
    }
    TEST_ASSERT_EQUAL_INT(1, upSteps[0]);
    TEST_ASSERT_TRUE(upSteps[7] >= 3);
    TEST_ASSERT_TRUE(upSteps[7] <= 4);
    TEST_ASSERT_TRUE(std::abs(downSteps[7]) > upSteps[7]);  // Reducing volume accelerates faster!

    // 4. Instant direction reversal resets momentum immediately back to exact -1
    const int32_t rev = accel.scaleMasterVolume(-1, t);
    TEST_ASSERT_EQUAL_INT(-1, rev);
}

void test_boot_gating_timeout_and_auth_fail() {
    // 1. Boot timeout after 30s auto-enters WifiSetup
    ControllerState ctrl(1000);
    ctrl.beginBootConnectionWait(1000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(LinkPhase::BootWaiting), static_cast<int>(ctrl.linkPhase()));
    TEST_ASSERT_TRUE(ctrl.isControlsLocked());
    TEST_ASSERT_FALSE(ctrl.showReconnectingOverlay());

    // Rotary/short press ignored while booting
    ctrl.onRotaryDelta(+5, 2000);
    TEST_ASSERT_EQUAL_INT(30, ctrl.displayedMasterVolume());
    ctrl.onShortPress(2100);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));

    // At 29.9s (still waiting) -> stays BootWaiting
    auto aWait = ctrl.updateLinkStatus(false, true, false, true, 30900);
    TEST_ASSERT_FALSE(aWait.enterWifiSetup);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));

    // At 30.0s -> auto-opens WifiSetup QR!
    auto aTimeout = ctrl.updateLinkStatus(false, true, false, true, 31000);
    TEST_ASSERT_TRUE(aTimeout.enterWifiSetup);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::WifiSetup), static_cast<int>(ctrl.screen()));

    // 2. Saving credentials enters Connecting overlay, then connects to Home
    ctrl.onWifiCredentialsSaved(35000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));
    TEST_ASSERT_TRUE(ctrl.showReconnectingOverlay());
    TEST_ASSERT_TRUE(ctrl.isControlsLocked());

    // Connecting succeeds -> unlocks Home immediately!
    ctrl.updateLinkStatus(true, true, false, true, 38000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(LinkPhase::Connected), static_cast<int>(ctrl.linkPhase()));
    TEST_ASSERT_FALSE(ctrl.isControlsLocked());
    TEST_ASSERT_FALSE(ctrl.showReconnectingOverlay());
    TEST_ASSERT_TRUE(ctrl.everConnected());

    // 3. Auth failure during boot jumps straight to WifiSetup once intro completes
    ControllerState ctrlAuth(1000);
    ctrlAuth.beginBootConnectionWait(1000);
    auto beforeIntro = ctrlAuth.updateLinkStatus(false, true, true, false, 2000);
    TEST_ASSERT_FALSE(beforeIntro.enterWifiSetup);
    auto afterIntro = ctrlAuth.updateLinkStatus(false, true, true, true, 3000);
    TEST_ASSERT_TRUE(afterIntro.enterWifiSetup);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::WifiSetup), static_cast<int>(ctrlAuth.screen()));

    // 4. Missing credentials during boot jumps straight to WifiSetup once intro completes
    ControllerState ctrlNoCreds(1000);
    ctrlNoCreds.beginBootConnectionWait(1000);
    auto noCreds = ctrlNoCreds.updateLinkStatus(false, false, false, true, 2800);
    TEST_ASSERT_TRUE(noCreds.enterWifiSetup);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::WifiSetup), static_cast<int>(ctrlNoCreds.screen()));
}

void test_mid_drive_disconnect_grace_lockout_and_recovery() {
    ControllerState ctrl(1000);
    ctrl.beginBootConnectionWait(1000);
    ctrl.updateLinkStatus(true, true, false, true, 5000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(LinkPhase::Connected), static_cast<int>(ctrl.linkPhase()));
    ctrl.applyRemoteMasterVolume(60, false, 5000);  // MPD 60 -> step 36

    // Brief 1.5s drop (< 2.5s grace) must NOT lock controls or show overlay
    ctrl.updateLinkStatus(false, true, false, true, 10000);
    ctrl.updateLinkStatus(false, true, false, true, 11500);
    TEST_ASSERT_FALSE(ctrl.showReconnectingOverlay());
    TEST_ASSERT_FALSE(ctrl.isControlsLocked());
    // Transient recovery resets grace window
    ctrl.updateLinkStatus(true, true, false, true, 12000);
    TEST_ASSERT_FALSE(ctrl.showReconnectingOverlay());

    // Sustained drop >= 2.5s -> locks out all controls and shows Reconnecting overlay!
    ctrl.updateLinkStatus(false, true, false, true, 20000);
    ctrl.updateLinkStatus(false, true, false, true, 22500);
    TEST_ASSERT_TRUE(ctrl.showReconnectingOverlay());
    TEST_ASSERT_TRUE(ctrl.isControlsLocked());

    // Rotary, short-press, double-tap, swipe-down all ignored while locked!
    ctrl.onRotaryDelta(+10, 23000);
    TEST_ASSERT_EQUAL_INT(36, ctrl.displayedMasterVolume());
    auto sp = ctrl.onShortPress(23100);
    TEST_ASSERT_FALSE(sp.playModeBeep);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));
    auto dt = ctrl.onDoubleTap(23200);
    TEST_ASSERT_FALSE(dt.sendMasterVol);
    TEST_ASSERT_FALSE(ctrl.isMuted());
    ctrl.onSwipeDown(23300);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));

    // Mid-drive disconnect stays on Reconnecting past 30s (does NOT unexpectedly flash white QR while driving!)
    auto stillReconn = ctrl.updateLinkStatus(false, true, false, true, 65000);
    TEST_ASSERT_FALSE(stillReconn.enterWifiSetup);
    TEST_ASSERT_TRUE(ctrl.showReconnectingOverlay());

    // Long press on Reconnecting overlay opens Wi-Fi Setup QR!
    auto lp = ctrl.onLongPress(66000);
    TEST_ASSERT_TRUE(lp.enterWifiSetup);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::WifiSetup), static_cast<int>(ctrl.screen()));
    TEST_ASSERT_FALSE(ctrl.showReconnectingOverlay());

    // Cancelling QR while still disconnected returns to Reconnecting (not unlocked offline Volume)
    auto cancel = ctrl.onShortPress(67000);
    TEST_ASSERT_TRUE(cancel.exitWifiSetup);
    TEST_ASSERT_TRUE(ctrl.showReconnectingOverlay());
    TEST_ASSERT_TRUE(ctrl.isControlsLocked());

    // Reconnection dismisses overlay immediately and unlocks controls!
    ctrl.updateLinkStatus(true, true, false, true, 70000);
    TEST_ASSERT_FALSE(ctrl.showReconnectingOverlay());
    TEST_ASSERT_FALSE(ctrl.isControlsLocked());
    ctrl.onRotaryDelta(+2, 70100);
    TEST_ASSERT_EQUAL_INT(38, ctrl.displayedMasterVolume());
}

void test_player_screen_controls_auto_return_and_resets() {
    ControllerState ctrl(1000);
    ctrl.applyRemoteMasterVolume(50, false, 1000);  // step 30

    // 1. With BLE disconnected: short press only cycles Master <-> Sub, auto-return goes to MasterVolume
    ControllerSettings s = ctrl.settings();
    s.autoReturnSec = 5;
    ctrl.loadSettings(s);

    ctrl.onShortPress(1100);  // Master -> Sub
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::SubVolume), static_cast<int>(ctrl.screen()));
    ctrl.onShortPress(1200);  // Sub -> Master (BLE offline)
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));

    ctrl.onShortPress(1300);  // Master -> Sub
    ctrl.tick(6300);          // 5s idle -> returns to MasterVolume
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));

    // 2. When DX180 connects over BLE -> automatically switches MasterVolume -> Player!
    ctrl.setBleConnected(true, 7000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Player), static_cast<int>(ctrl.screen()));

    // Rotary knob on Player controls Goldhorn Master Volume (0..60) directly!
    ctrl.onRotaryDelta(+3, 7100);
    TEST_ASSERT_EQUAL_INT(33, ctrl.displayedMasterVolume());
    auto fl = ctrl.tick(7170);
    TEST_ASSERT_TRUE(fl.sendMasterVol);
    TEST_ASSERT_EQUAL_INT(55, fl.masterVolToSend);  // step 33 -> fixed-point 55

    // Swipe right (from left) = Prev, Swipe left (from right) = Next, Tap center = Play/Pause
    auto aPrev = ctrl.onSwipeRight(7200);
    TEST_ASSERT_TRUE(aPrev.sendMediaPrev);
    auto aNext = ctrl.onSwipeLeft(7300);
    TEST_ASSERT_TRUE(aNext.sendMediaNext);
    TEST_ASSERT_FALSE(ctrl.mediaInfo().hasLiveState);
    auto aPlay = ctrl.onMediaPlayPause(7400);
    TEST_ASSERT_TRUE(aPlay.sendMediaPlayPause);

    // Double-tap on Player mutes / unmutes Goldhorn Master Volume!
    auto aMute = ctrl.onDoubleTap(7500);
    TEST_ASSERT_TRUE(ctrl.isMuted());
    TEST_ASSERT_TRUE(aMute.sendMasterVol);
    TEST_ASSERT_EQUAL_INT(0, aMute.masterVolToSend);
    auto aUnmute = ctrl.onDoubleTap(7600);
    TEST_ASSERT_FALSE(ctrl.isMuted());
    TEST_ASSERT_TRUE(aUnmute.sendMasterVol);
    TEST_ASSERT_EQUAL_INT(55, aUnmute.masterVolToSend);

    // While BLE connected: single press toggles Player <-> Subwoofer directly, auto-return goes to Player!
    TEST_ASSERT_TRUE(ctrl.isPlayerPrimaryMode());
    ctrl.onShortPress(8000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::SubVolume), static_cast<int>(ctrl.screen()));
    ctrl.onShortPress(8100);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Player), static_cast<int>(ctrl.screen()));
    ctrl.onShortPress(8200);  // Player -> Sub
    ctrl.tick(13200);         // 5s idle on Sub -> auto-returns to Player!
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Player), static_cast<int>(ctrl.screen()));

    // 3. BLE metadata payload parsing enables live 2-way Play/Pause state (hasLiveState == true)
    MediaTrackInfo m{};
    TEST_ASSERT_TRUE(parseBleMediaPayload("1|Time|Hans Zimmer", m));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MediaPlaybackState::Playing), static_cast<int>(m.playback));
    TEST_ASSERT_EQUAL_STRING("Time", m.title.c_str());
    TEST_ASSERT_EQUAL_STRING("Hans Zimmer", m.artist.c_str());
    TEST_ASSERT_TRUE(m.hasMetadata);
    TEST_ASSERT_TRUE(m.hasLiveState);
    ctrl.applyBleMediaMetadata(m);
    TEST_ASSERT_EQUAL_STRING("Time", ctrl.mediaInfo().title.c_str());
    ctrl.onMediaPlayPause(13300);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(MediaPlaybackState::Paused), static_cast<int>(ctrl.mediaInfo().playback));

    // 4. Dedicated Bluetooth sub-page: Toggle ON/OFF, Pair New, Device Action Popup (Disconnect/Connect/Forget), Back
    ctrl.setBlePeers({{"6d:30:76:22:e9:b9", "Audio E9:B9", true}, {"aa:bb:cc:dd:ee:ff", "Audio EE:FF", false}});
    ctrl.onLongPress(15000);  // Settings
    ctrl.onRotaryDelta(+static_cast<int>(SettingsItem::BluetoothMenu), 15100);
    ctrl.onShortPress(15200);  // Enter BluetoothMenu
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::BluetoothMenu), static_cast<int>(ctrl.screen()));
    TEST_ASSERT_EQUAL_INT(6, ctrl.bluetoothRowCount());  // Toggle + Pair New + 2 peers + Back + Home

    // Row 0: Bluetooth master switch OFF -> ON
    auto aOff = ctrl.onShortPress(15220);
    TEST_ASSERT_TRUE(aOff.btSetEnabled);
    TEST_ASSERT_FALSE(aOff.btEnabledValue);
    TEST_ASSERT_FALSE(ctrl.settings().btEnabled);
    TEST_ASSERT_EQUAL_INT(4, ctrl.bluetoothRowCount());  // Peers hidden while OFF (Toggle + Pair + Back + Home)
    auto aOn = ctrl.onShortPress(15240);
    TEST_ASSERT_TRUE(aOn.btSetEnabled);
    TEST_ASSERT_TRUE(aOn.btEnabledValue);
    TEST_ASSERT_TRUE(ctrl.settings().btEnabled);

    // Row 1: + Pair New Device
    ctrl.onRotaryDelta(+1, 15280);
    auto aPair = ctrl.onShortPress(15300);
    TEST_ASSERT_TRUE(aPair.btStartPairing);

    // Row 2: Connected Device -> press opens popup, select Disconnect
    ctrl.setBleConnected(true, 15400);
    ctrl.onRotaryDelta(+1, 15450);
    ctrl.onShortPress(15500);
    TEST_ASSERT_TRUE(ctrl.isBtPopupOpen());
    auto aDisc = ctrl.onShortPress(15550);
    TEST_ASSERT_TRUE(aDisc.btDisconnect);
    TEST_ASSERT_FALSE(ctrl.isBtPopupOpen());

    // Row 3: Saved Device -> press opens popup, select Connect -> emits btReconnect with exact chosen addr
    ctrl.setBleConnected(true, 15580);
    ctrl.onRotaryDelta(+1, 15600);
    ctrl.onShortPress(15620);
    TEST_ASSERT_TRUE(ctrl.isBtPopupOpen());
    auto aConn = ctrl.onShortPress(15640);
    TEST_ASSERT_TRUE(aConn.btReconnect);
    TEST_ASSERT_EQUAL_STRING("aa:bb:cc:dd:ee:ff", aConn.btTargetAddr.c_str());
    TEST_ASSERT_FALSE(ctrl.isBleConnected());

    // Row 3 again -> press opens popup, scroll to Forget -> forgets that specific addr
    ctrl.onShortPress(15660);
    TEST_ASSERT_TRUE(ctrl.isBtPopupOpen());
    ctrl.onRotaryDelta(+1, 15700);  // Focus Forget
    auto aForget = ctrl.onShortPress(15750);
    TEST_ASSERT_TRUE(aForget.btForget);
    TEST_ASSERT_EQUAL_STRING("aa:bb:cc:dd:ee:ff", aForget.btTargetAddr.c_str());
    TEST_ASSERT_EQUAL_UINT32(1, ctrl.blePeers().size());

    // After Forget erased row 3 (peer 1), focusedBtIdx_ stays at 3 (now Back row) -> returns to Settings
    auto aBtBack = ctrl.onShortPress(15850);
    TEST_ASSERT_TRUE(aBtBack.btStopPairing);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));

    // Re-enter BluetoothMenu -> scroll to Home row -> returns to Home and stops pairing
    ctrl.onShortPress(15860);
    ctrl.onRotaryDelta(+4, 15870);  // Home row (index 4)
    auto aBtHome = ctrl.onShortPress(15880);
    TEST_ASSERT_TRUE(aBtHome.btStopPairing);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));
    ctrl.onLongPress(15900);  // Back to Settings for Wi-Fi check
    ctrl.onRotaryDelta(+static_cast<int>(SettingsItem::BluetoothMenu), 15910);

    // 5. Dedicated 3-state Wi-Fi sub-page: Connected -> Disconnect -> NotConnected (with saved Wi-Fi -> Reconnect & Setup Wi-Fi)
    ctrl.setWifiUiState(WifiUiState::Connected, true);
    ctrl.onRotaryDelta(-1, 16200);  // Focus WifiMenu
    ctrl.onShortPress(16300);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::WifiMenu), static_cast<int>(ctrl.screen()));
    auto aWifiDisc = ctrl.onShortPress(16400);  // Row 0: Disconnect
    TEST_ASSERT_TRUE(aWifiDisc.disconnectWifi);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(WifiUiState::NotConnected), static_cast<int>(ctrl.wifiUiState()));
    TEST_ASSERT_EQUAL_INT(4, ctrl.wifiMenuRowCount());  // Reconnect, Setup Wi-Fi, Back, Home
    auto aWifiRec = ctrl.onShortPress(16450);  // Row 0: Reconnect
    TEST_ASSERT_TRUE(aWifiRec.reconnectWifi);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(WifiUiState::Connecting), static_cast<int>(ctrl.wifiUiState()));
    ctrl.onShortPress(16480);  // Cancel Connect -> back to NotConnected (saved)
    ctrl.onRotaryDelta(+1, 16490);  // Row 1: Setup Wi-Fi
    auto aWifiSetup = ctrl.onShortPress(16500);
    TEST_ASSERT_TRUE(aWifiSetup.enterWifiSetup);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::WifiSetup), static_cast<int>(ctrl.screen()));
}

void test_thermal_guard_throttle_hysteresis_and_shutdown() {
    ThermalGuard tg;
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ThermalLevel::Normal), static_cast<int>(tg.update(61.6f)));
    TEST_ASSERT_FALSE(tg.isThrottled());

    // Reaching 80 C active die (~45 C cabin) enters Throttled mode
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ThermalLevel::Throttled), static_cast<int>(tg.update(80.0f)));
    TEST_ASSERT_TRUE(tg.isThrottled());
    TEST_ASSERT_FALSE(tg.isCritical());

    // Hysteresis: stays Throttled at 76 C until it drops below 74 C
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ThermalLevel::Throttled), static_cast<int>(tg.update(76.0f)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ThermalLevel::Normal), static_cast<int>(tg.update(73.5f)));

    // Single critical spike (96 C) throttles immediately but requires 2 consecutive samples for shutdown
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ThermalLevel::Throttled), static_cast<int>(tg.update(96.0f)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ThermalLevel::Throttled), static_cast<int>(tg.update(82.0f)));  // Resets streak
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ThermalLevel::Throttled), static_cast<int>(tg.update(95.5f)));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ThermalLevel::Critical), static_cast<int>(tg.update(96.2f)));
    TEST_ASSERT_TRUE(tg.isCritical());

    // Boot / forced wake checks (unpowered/sleeping die tracks actual enclosure temperature)
    TEST_ASSERT_FALSE(ThermalGuard::isBootOverheated(62.0f, false));  // Cold boot < 72 C allowed
    TEST_ASSERT_TRUE(ThermalGuard::isBootOverheated(72.0f, false));   // Sun-baked cold boot >= 72 C warns & shuts down
    TEST_ASSERT_TRUE(ThermalGuard::isBootOverheated(66.0f, true));    // Forced wake from thermal sleep >= 65 C warns & shuts down
    TEST_ASSERT_FALSE(ThermalGuard::isBootOverheated(64.0f, true));   // Cooled < 65 C resumes normally
    TEST_ASSERT_TRUE(ThermalGuard::isSafeToResumeFromSleep(64.5f));
    TEST_ASSERT_FALSE(ThermalGuard::isSafeToResumeFromSleep(65.0f));
}

void test_firmware_update_screen_lifecycle_and_lockout() {
    ControllerState c(0);
    // Open Settings -> scroll to UpdateFirmware -> press
    c.onLongPress(100);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(c.screen()));
    c.onRotaryDelta(static_cast<int>(SettingsItem::UpdateFirmware), 200);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::UpdateFirmware),
                          static_cast<int>(c.focusedSettingsItem()));

    auto act = c.onShortPress(300);
    TEST_ASSERT_TRUE(act.enterFirmwareUpdate);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::FirmwareUpdate), static_cast<int>(c.screen()));

    // Never auto-returns and never auto-dims while waiting for OTA upload
    c.tick(60000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::FirmwareUpdate), static_cast<int>(c.screen()));
    TEST_ASSERT_FALSE(c.isDimmed());

    // While OTA is actively flashing, short press and long press are locked out
    c.setOtaInProgress(true);
    auto blockedShort = c.onShortPress(61000);
    TEST_ASSERT_FALSE(blockedShort.exitFirmwareUpdate);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::FirmwareUpdate), static_cast<int>(c.screen()));

    auto blockedLong = c.onLongPress(62000);
    TEST_ASSERT_FALSE(blockedLong.exitFirmwareUpdate);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::FirmwareUpdate), static_cast<int>(c.screen()));

    // Once OTA is idle (or failed), pressing knob exits cleanly back to Settings focused on UpdateFirmware
    c.setOtaInProgress(false);
    auto exitAct = c.onShortPress(63000);
    TEST_ASSERT_TRUE(exitAct.exitFirmwareUpdate);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(c.screen()));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::UpdateFirmware),
                          static_cast<int>(c.focusedSettingsItem()));
}

int main(int argc, char** argv) {
    (void)argc;
    (void)argv;
    UNITY_BEGIN();
    RUN_TEST(test_rotary_coalescing_and_echo_guard);
    RUN_TEST(test_double_tap_mute_and_restore);
    RUN_TEST(test_screen_cycle_and_preset_selection);
    RUN_TEST(test_auto_return_and_night_auto_dim);
    RUN_TEST(test_settings_cycling_and_auto_dim_options);
    RUN_TEST(test_after_preset_selection_modes);
    RUN_TEST(test_wifi_setup_screen_entry_and_exit);
    RUN_TEST(test_dsp_only_update_preserves_master_volume);
    RUN_TEST(test_exponential_rotary_acceleration);
    RUN_TEST(test_boot_gating_timeout_and_auth_fail);
    RUN_TEST(test_mid_drive_disconnect_grace_lockout_and_recovery);
    RUN_TEST(test_player_screen_controls_auto_return_and_resets);
    RUN_TEST(test_thermal_guard_throttle_hysteresis_and_shutdown);
    RUN_TEST(test_firmware_update_screen_lifecycle_and_lockout);
    return UNITY_END();
}
