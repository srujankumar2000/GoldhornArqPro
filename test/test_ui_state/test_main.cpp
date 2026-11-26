#include <unity.h>
#include "controller_state.h"

using namespace goldhorn;

void setUp() {}
void tearDown() {}

void test_rotary_coalescing_and_echo_guard() {
    ControllerState ctrl(1000);
    ctrl.applyRemoteMasterVolume(50, false, 1000);

    // Rapid rotary spins update display immediately, without sending immediately
    auto a1 = ctrl.onRotaryDelta(+1, 1010);
    TEST_ASSERT_FALSE(a1.sendMasterVol);
    TEST_ASSERT_EQUAL_INT(51, ctrl.displayedMasterVolume());

    auto a2 = ctrl.onRotaryDelta(+4, 1030);
    TEST_ASSERT_FALSE(a2.sendMasterVol);
    TEST_ASSERT_EQUAL_INT(55, ctrl.displayedMasterVolume());

    // Before 60ms coalesce window -> still queued
    auto t1 = ctrl.tick(1060);
    TEST_ASSERT_FALSE(t1.sendMasterVol);

    // At 1070ms (60ms since 1010ms) -> single coalesced TCP command emitted!
    auto t2 = ctrl.tick(1070);
    TEST_ASSERT_TRUE(t2.sendMasterVol);
    TEST_ASSERT_EQUAL_INT(55, t2.masterVolToSend);

    // Stale remote echo during echo guard (280ms) must NOT jump the dial backward
    ctrl.applyRemoteMasterVolume(51, false, 1150);
    TEST_ASSERT_EQUAL_INT(55, ctrl.displayedMasterVolume());

    // After echo guard expires -> remote sync (e.g. from Goldhorn mobile app) takes effect
    ctrl.applyRemoteMasterVolume(62, false, 1400);
    TEST_ASSERT_EQUAL_INT(62, ctrl.displayedMasterVolume());
}

void test_double_tap_mute_and_restore() {
    ControllerState ctrl(1000);
    ctrl.applyRemoteMasterVolume(74, false, 1000);

    // Double-tap -> mutes immediately, stores 74, sends setvol 0
    auto m1 = ctrl.onDoubleTap(1100);
    TEST_ASSERT_TRUE(ctrl.isMuted());
    TEST_ASSERT_EQUAL_INT(0, ctrl.displayedMasterVolume());
    TEST_ASSERT_EQUAL_INT(74, ctrl.preMuteVolume());
    TEST_ASSERT_TRUE(m1.sendMasterVol);
    TEST_ASSERT_EQUAL_INT(0, m1.masterVolToSend);

    // Second double-tap -> restores exact 74 immediately
    auto m2 = ctrl.onDoubleTap(1500);
    TEST_ASSERT_FALSE(ctrl.isMuted());
    TEST_ASSERT_EQUAL_INT(74, ctrl.displayedMasterVolume());
    TEST_ASSERT_TRUE(m2.sendMasterVol);
    TEST_ASSERT_EQUAL_INT(74, m2.masterVolToSend);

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
    auto backAct = ctrl.onShortPress(1270);
    TEST_ASSERT_FALSE(backAct.sendPreset);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));

    // Re-enter Presets, select slot 4 -> sends G setDSPmode=4:, updates active preset, and STAYS on Presets!
    ctrl.onShortPress(1280);
    ctrl.onRotaryDelta(+2, 1290);
    auto sel = ctrl.onShortPress(1300);
    TEST_ASSERT_TRUE(sel.sendPreset);
    TEST_ASSERT_EQUAL_INT(4, sel.presetToSend);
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
}

void test_settings_cycling_and_auto_dim_options() {
    ControllerState ctrl(1000);
    // Verify new defaults: Buzzer = Mode, Bright = Med
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BuzzerMode::ModeSwitch), static_cast<int>(ctrl.settings().buzzer));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BrightnessPreset::Medium), static_cast<int>(ctrl.settings().brightness));

    ctrl.onLongPress(1000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));

    // Buzzer order: Off | Mode | All (starts at Mode -> All -> Off -> Mode)
    ctrl.onRotaryDelta(+1, 1020);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::Buzzer), static_cast<int>(ctrl.focusedSettingsItem()));
    ctrl.onShortPress(1030);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BuzzerMode::AllClicks), static_cast<int>(ctrl.settings().buzzer));
    ctrl.onShortPress(1040);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BuzzerMode::Off), static_cast<int>(ctrl.settings().buzzer));

    // Bright order: Low | Med | High (starts at Med -> High -> Low -> Med)
    ctrl.onRotaryDelta(+1, 1050);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::Brightness), static_cast<int>(ctrl.focusedSettingsItem()));
    ctrl.onShortPress(1060);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BrightnessPreset::High), static_cast<int>(ctrl.settings().brightness));
    ctrl.onShortPress(1070);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(BrightnessPreset::Low), static_cast<int>(ctrl.settings().brightness));

    // Navigate to AutoDim (index 3) and verify 15 -> 5 -> 10 -> 15 cycle
    ctrl.onRotaryDelta(+1, 1100);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::AutoDim), static_cast<int>(ctrl.focusedSettingsItem()));
    auto act = ctrl.onShortPress(1150);
    TEST_ASSERT_TRUE(act.settingsChanged);
    TEST_ASSERT_EQUAL_UINT16(5, ctrl.settings().autoDimSec);
    ctrl.onShortPress(1160);
    TEST_ASSERT_EQUAL_UINT16(10, ctrl.settings().autoDimSec);

    // Navigate to Return (index 4) and toggle 5 -> 10
    ctrl.onRotaryDelta(+1, 1170);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::AutoReturn), static_cast<int>(ctrl.focusedSettingsItem()));
    ctrl.onShortPress(1180);
    TEST_ASSERT_EQUAL_UINT16(10, ctrl.settings().autoReturnSec);

    // Navigate to Reboot (index 7) and verify rebootDevice action
    ctrl.onRotaryDelta(+3, 1185);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::Reboot), static_cast<int>(ctrl.focusedSettingsItem()));
    auto reb = ctrl.onShortPress(1190);
    TEST_ASSERT_TRUE(reb.rebootDevice);

    // Exit Settings back to MasterVolume
    ctrl.onLongPress(1200);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::MasterVolume), static_cast<int>(ctrl.screen()));
}

void test_wifi_setup_screen_entry_and_exit() {
    ControllerState ctrl(1000);
    ctrl.onLongPress(1000);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));

    // Navigate to WifiSetup (index 5) and press
    ctrl.onRotaryDelta(+5, 1100);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(SettingsItem::WifiSetup), static_cast<int>(ctrl.focusedSettingsItem()));
    auto enter = ctrl.onShortPress(1200);
    TEST_ASSERT_TRUE(enter.enterWifiSetup);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::WifiSetup), static_cast<int>(ctrl.screen()));

    // Auto-dim must NOT dim while scanning QR code
    ctrl.tick(65000);
    TEST_ASSERT_FALSE(ctrl.isDimmed());

    // Pressing knob exits setup cleanly back to Settings
    auto exitAct = ctrl.onShortPress(66000);
    TEST_ASSERT_TRUE(exitAct.exitWifiSetup);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(ScreenId::Settings), static_cast<int>(ctrl.screen()));
}

void test_dsp_only_update_preserves_master_volume() {
    ControllerState ctrl(1000);
    ctrl.applyRemoteMasterVolume(82, false, 1000);
    TEST_ASSERT_EQUAL_INT(82, ctrl.displayedMasterVolume());

    // Simulate stale masterVolume=72 inside GoldhornDspState when a :3331 sub push arrives
    GoldhornDspState staleDsp;
    staleDsp.masterVolume = 72;
    staleDsp.subVolume = 28;
    ctrl.applyRemoteDspOnly(staleDsp, 2000);

    // Master volume MUST stay 82, while sub volume updates to 28!
    TEST_ASSERT_EQUAL_INT(82, ctrl.displayedMasterVolume());
    TEST_ASSERT_EQUAL_INT(28, ctrl.displayedSubVolume());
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
    RUN_TEST(test_wifi_setup_screen_entry_and_exit);
    RUN_TEST(test_dsp_only_update_preserves_master_volume);
    return UNITY_END();
}
