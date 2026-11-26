#pragma once

#include <cstdint>
#include <vector>
#include "goldhorn_protocol.h"

namespace goldhorn {

enum class ScreenId : uint8_t {
    MasterVolume = 0,
    SubVolume,
    Presets,
    Settings,
    WifiSetup,
};

enum class BuzzerMode : uint8_t {
    Off = 0,
    ModeSwitch = 1,
    AllClicks = 2,
};

enum class BrightnessPreset : uint8_t {
    Low = 0,
    Medium = 1,
    High = 2,
};

enum class SettingsItem : uint8_t {
    Presets = 0,
    Buzzer,
    Brightness,
    AutoDim,
    AutoReturn,
    WifiSetup,
    DeviceInfo,
    Reboot,
    Back,
    Count,
};

struct ControllerSettings {
    BuzzerMode buzzer = BuzzerMode::ModeSwitch;              // Default: Mode (Off | Mode | All)
    BrightnessPreset brightness = BrightnessPreset::Medium;  // Default: Med (Low | Med | High)
    uint16_t autoDimSec = 15;     // 5, 10, 15
    uint16_t autoReturnSec = 5;   // 5, 10

    uint8_t activeBrightnessByte() const;
    uint8_t dimmedBrightnessByte() const { return 28; }
};

struct PendingActions {
    bool sendMasterVol = false;
    int masterVolToSend = 0;

    bool sendSubVol = false;
    int subVolToSend = 0;

    bool sendPreset = false;
    int presetToSend = 0;

    bool settingsChanged = false;
    bool enterWifiSetup = false;
    bool exitWifiSetup = false;
    bool rebootDevice = false;
    bool playClickBeep = false;
    bool playModeBeep = false;
    bool playMuteBeep = false;
};

class ControllerState {
public:
    static constexpr uint32_t kCoalesceDelayMs = 60;
    static constexpr uint32_t kEchoGuardMs = 280;

    explicit ControllerState(uint32_t nowMs = 0);

    // Input handlers (return immediate actions; coalesced vol/sub dispatches happen in tick())
    PendingActions onRotaryDelta(int32_t detents, uint32_t nowMs);
    PendingActions onShortPress(uint32_t nowMs);
    PendingActions onLongPress(uint32_t nowMs);
    PendingActions onDoubleTap(uint32_t nowMs);
    PendingActions onSwipeDown(uint32_t nowMs);
    PendingActions onSettingsIconTap(uint32_t nowMs);
    void closeWifiSetup(uint32_t nowMs);

    // Periodic timer tick (handles rotary coalescing, auto-return, auto-dim)
    PendingActions tick(uint32_t nowMs);

    // Apply authoritative DSP state updates received from network
    void applyRemoteMasterVolume(int vol, bool mutedFlag, uint32_t nowMs);
    void applyRemoteSubVolume(int subVol, int minSub, int maxSub, uint32_t nowMs);
    void applyRemoteDspOnly(const GoldhornDspState& remote, uint32_t nowMs);
    void applyRemoteDspState(const GoldhornDspState& remote, uint32_t nowMs);

    // Direct settings load/save
    void loadSettings(const ControllerSettings& s);
    const ControllerSettings& settings() const { return settings_; }

    // Read-only state for UI rendering
    ScreenId screen() const { return screen_; }
    int displayedMasterVolume() const { return muted_ ? 0 : masterVolume_; }
    int preMuteVolume() const { return preMuteVolume_; }
    bool isMuted() const { return muted_; }

    int displayedSubVolume() const { return subVolume_; }
    int subMin() const { return dsp_.subMin; }
    int subMax() const { return dsp_.subMax; }

    int activePresetIndex() const { return dsp_.activePresetIndex; }
    int focusedPresetListPos() const { return focusedPresetListPos_; }
    int focusedPresetSlotIndex() const;
    bool isPresetBackFocused() const;
    bool isPresetSwitching() const { return dsp_.dspSwitching; }
    const GoldhornDspState& dspState() const { return dsp_; }

    SettingsItem focusedSettingsItem() const { return static_cast<SettingsItem>(focusedSettingsIdx_); }
    bool isDimmed() const { return dimmed_; }
    uint8_t targetBrightnessByte() const;

private:
    void recordActivity(uint32_t nowMs);
    void syncFocusedPresetToActive();
    void cycleSettingItem(SettingsItem item, int dir, PendingActions& act);

    GoldhornDspState dsp_{};
    ControllerSettings settings_{};

    ScreenId screen_ = ScreenId::MasterVolume;
    int masterVolume_ = 50;
    int preMuteVolume_ = 50;
    bool muted_ = false;

    int subVolume_ = 15;

    int focusedPresetListPos_ = 0;
    int focusedSettingsIdx_ = 0;

    // Coalescing + echo guard
    bool masterDirty_ = false;
    uint32_t masterDirtySinceMs_ = 0;
    uint32_t masterEchoGuardUntilMs_ = 0;

    bool subDirty_ = false;
    uint32_t subDirtySinceMs_ = 0;
    uint32_t subEchoGuardUntilMs_ = 0;

    // Idle timers
    uint32_t lastActivityMs_ = 0;
    bool dimmed_ = false;
};

}  // namespace goldhorn
