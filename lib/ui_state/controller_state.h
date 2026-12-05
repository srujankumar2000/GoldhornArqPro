#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include "goldhorn_protocol.h"

namespace goldhorn {

enum class ScreenId : uint8_t {
    MasterVolume = 0,
    SubVolume,
    Player,
    Presets,
    Settings,
    WifiMenu,
    BluetoothMenu,
    About,
    WifiSetup,
    FirmwareUpdate,
};

enum class LinkPhase : uint8_t {
    BootWaiting = 0,   // Initial boot: Sonic Reactor EQ loop until connected or 30s timeout / auth-fail
    Connected,         // Online and unlocked (or inside 2.5s mid-drive disconnect grace window)
    Reconnecting,      // Controls locked behind Reconnecting overlay (long-press opens Wi-Fi Setup)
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

enum class PresetAction : uint8_t {
    Stay = 0,
    Settings = 1,
    Home = 2,
};

enum class VolumeDisplayMode : uint8_t {
    Number = 0,   // Native DSP step (Master: 0-60, Sub: 0-30)
    Percent = 1,  // Scaled percentage (0-100%)
};

enum class MediaPlaybackState : uint8_t {
    Idle = 0,
    Playing = 1,
    Paused = 2,
};

struct MediaTrackInfo {
    MediaPlaybackState playback = MediaPlaybackState::Idle;
    std::string title;
    std::string artist;
    bool hasMetadata = false;
    bool hasLiveState = false;  // true only when connected source/companion pushes authoritative Play/Pause state
};

// Parse custom BLE GATT metadata payload "<state>|<title>|<artist>" (state: 0=Idle, 1=Playing, 2=Paused)
bool parseBleMediaPayload(const std::string& raw, MediaTrackInfo& out);

enum class SettingsItem : uint8_t {
    Presets = 0,
    WifiMenu,
    BluetoothMenu,
    Brightness,
    AutoDim,
    AutoReturn,
    VolumeDisplay,
    Buzzer,
    AfterPreset,
    UpdateFirmware,
    Reboot,
    FactoryReset,
    About,
    Back,
    Count,
};

enum class WifiUiState : uint8_t {
    NotConnected = 0,
    Connecting,
    Connected,
};

enum class WifiMenuItem : uint8_t {
    SetupQr = 0,
    Reconnect,
    ResetWifi,
    Back,
    Home,
    Count,
};

struct BlePeerInfo {
    std::string addr;     // Canonical BLE address (e.g., "6d:30:76:22:e9:b9")
    std::string name;     // Display label (e.g., "DX180" or "BT Audio E9:B9")
    bool connected = false;
};

constexpr int kMaxBlePeers = 4;

enum class BtPopupAction : uint8_t {
    Primary = 0,  // Disconnect (if connected) or Connect (if paired)
    Forget = 1,
    Cancel = 2,
    Count = 3,
};

struct ControllerSettings {
    BuzzerMode buzzer = BuzzerMode::ModeSwitch;              // Default: Mode (Off | Mode | All)
    BrightnessPreset brightness = BrightnessPreset::Medium;  // Default: Med (Low | Med | High)
    uint16_t autoDimSec = 15;                                // 0 (Off), 5, 10, 15
    uint16_t autoReturnSec = 5;                              // 5, 10
    VolumeDisplayMode volumeDisplay = VolumeDisplayMode::Number;  // Number (default) | Percent
    PresetAction afterPreset = PresetAction::Stay;           // Stay | Settings | Home
    bool btEnabled = true;                                   // Bluetooth Master Toggle (ON | OFF)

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

    bool sendMediaPlayPause = false;
    bool sendMediaNext = false;
    bool sendMediaPrev = false;

    bool settingsChanged = false;
    bool enterWifiSetup = false;
    bool exitWifiSetup = false;
    bool enterFirmwareUpdate = false;
    bool exitFirmwareUpdate = false;
    bool reconnectWifi = false;
    bool disconnectWifi = false;
    bool resetWifi = false;
    bool btSetEnabled = false;
    bool btEnabledValue = true;
    bool btStartPairing = false;
    bool btStopPairing = false;
    bool btDisconnect = false;
    bool btReconnect = false;
    bool btForget = false;
    std::string btTargetAddr;
    bool rebootDevice = false;
    bool factoryReset = false;
    bool playClickBeep = false;
    bool playModeBeep = false;
    bool playMuteBeep = false;
};

class ControllerState {
public:
    static constexpr uint32_t kCoalesceDelayMs = 60;
    static constexpr uint32_t kEchoGuardMs = 750;
    static constexpr uint32_t kConnectTimeoutMs = 30000;
    static constexpr uint32_t kDisconnectGraceMs = 2500;
    static constexpr uint32_t kPresetSwitchTimeoutMs = 8000;

    explicit ControllerState(uint32_t nowMs = 0);

    // Enable boot-to-Wi-Fi gating and mid-drive disconnect lockout
    void beginBootConnectionWait(uint32_t nowMs);
    PendingActions updateLinkStatus(bool isReady, bool hasCredentials, bool authFailed,
                                    bool bootIntroComplete, uint32_t nowMs);
    void onWifiCredentialsSaved(uint32_t nowMs);

    // Input handlers (return immediate actions; coalesced vol/sub dispatches happen in tick())
    PendingActions onRotaryDelta(int32_t detents, uint32_t nowMs);
    PendingActions onShortPress(uint32_t nowMs);
    PendingActions onLongPress(uint32_t nowMs);
    PendingActions onDoubleTap(uint32_t nowMs);
    PendingActions onSwipeDown(uint32_t nowMs);
    PendingActions onSwipeLeft(uint32_t nowMs);
    PendingActions onSwipeRight(uint32_t nowMs);
    PendingActions onMediaPlayPause(uint32_t nowMs);
    PendingActions onMediaNext(uint32_t nowMs);
    PendingActions onMediaPrev(uint32_t nowMs);
    PendingActions onSettingsIconTap(uint32_t nowMs);
    bool onWakeTap(uint32_t nowMs);  // Wakes from auto-dim on any screen; returns true if consumed
    void resetIdleTimer(uint32_t nowMs) { recordActivity(nowMs); }
    void closeWifiSetup(uint32_t nowMs);
    void setOtaInProgress(bool active) { otaInProgress_ = active; }
    bool isOtaInProgress() const { return otaInProgress_; }

    // Bluetooth media connection, bonded peer list & optional companion metadata updates
    void setBleConnected(bool connected, uint32_t nowMs);
    void setBlePeers(const std::vector<BlePeerInfo>& peers);
    void applyBleMediaMetadata(const MediaTrackInfo& info);
    bool isBleConnected() const { return bleConnected_; }
    bool isPlayerPrimaryMode() const { return bleConnected_; }
    const MediaTrackInfo& mediaInfo() const { return media_; }
    const std::vector<BlePeerInfo>& blePeers() const { return blePeers_; }
    ScreenId defaultIdleScreen() const;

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
    LinkPhase linkPhase() const { return linkPhase_; }
    bool everConnected() const { return everConnected_; }
    bool isControlsLocked() const {
        return connectionGating_ && screen_ != ScreenId::WifiSetup &&
               screen_ != ScreenId::FirmwareUpdate && linkPhase_ != LinkPhase::Connected;
    }
    bool showReconnectingOverlay() const {
        return connectionGating_ && screen_ != ScreenId::WifiSetup &&
               screen_ != ScreenId::FirmwareUpdate && linkPhase_ == LinkPhase::Reconnecting;
    }
    int displayedMasterVolume() const { return muted_ ? 0 : masterVolume_; }
    int masterMax() const { return kMasterStepMax; }
    int preMuteVolume() const { return preMuteVolume_; }
    bool isMuted() const { return muted_; }

    int displayedSubVolume() const { return subVolume_; }
    int subMin() const { return dsp_.subMin; }
    int subMax() const { return dsp_.subMax; }

    int activePresetIndex() const { return dsp_.activePresetIndex; }
    int focusedPresetListPos() const { return focusedPresetListPos_; }
    int focusedPresetSlotIndex() const;
    bool isPresetBackFocused() const;
    bool isPresetHomeFocused() const;
    bool isPresetSwitching() const { return dsp_.dspSwitching || presetSwitchPending_; }
    int pendingPresetSlot() const { return presetSwitchPending_ ? pendingPresetSlot_ : -1; }
    const GoldhornDspState& dspState() const { return dsp_; }

    SettingsItem focusedSettingsItem() const { return static_cast<SettingsItem>(focusedSettingsIdx_); }
    bool isFactoryResetPopupOpen() const { return factoryResetPopupOpen_; }
    int factoryResetPopupIndex() const { return factoryResetPopupIdx_; }
    void setWifiUiState(WifiUiState st, bool hasSavedWifi = false);
    WifiUiState wifiUiState() const { return wifiUiState_; }
    bool wifiHasSaved() const { return wifiHasSaved_; }
    int wifiMenuRowCount() const {
        if (wifiUiState_ == WifiUiState::Connected) return 4;
        if (wifiUiState_ == WifiUiState::NotConnected && wifiHasSaved_) return 4;
        return 3;
    }
    int focusedWifiRowIndex() const { return focusedWifiIdx_; }
    bool isWifiForgetPopupOpen() const { return wifiForgetPopupOpen_; }
    int wifiForgetPopupIndex() const { return wifiForgetPopupIdx_; }
    int focusedAboutIndex() const { return focusedAboutIdx_; }
    bool isAboutDetailsOpen() const { return aboutDetailsOpen_; }
    WifiMenuItem focusedWifiMenuItem() const { return static_cast<WifiMenuItem>(focusedWifiIdx_); }
    int focusedBluetoothRow() const { return focusedBtIdx_; }
    int bluetoothRowCount() const;
    bool isBtPopupOpen() const { return btPopupOpen_; }
    BtPopupAction focusedBtPopupAction() const { return static_cast<BtPopupAction>(btPopupIdx_); }
    int btPopupPeerIndex() const { return btPopupPeerIdx_; }
    bool isDimmed() const { return dimmed_; }
    uint8_t targetBrightnessByte() const;

private:
    void recordActivity(uint32_t nowMs);
    void syncFocusedPresetToActive();
    void cycleSettingItem(SettingsItem item, int dir, PendingActions& act);

    GoldhornDspState dsp_{};
    ControllerSettings settings_{};

    ScreenId screen_ = ScreenId::MasterVolume;
    int masterVolume_ = 30;     // Native Goldhorn 0..60 hardware steps (0 = mute, 1..60 active)
    int preMuteVolume_ = 30;
    bool muted_ = false;

    int subVolume_ = 15;

    int focusedPresetListPos_ = 0;
    int focusedSettingsIdx_ = 0;
    bool factoryResetPopupOpen_ = false;
    int factoryResetPopupIdx_ = 0;  // 0 = Cancel (safe default), 1 = Confirm Reset
    int focusedWifiIdx_ = 0;
    WifiUiState wifiUiState_ = WifiUiState::NotConnected;
    bool wifiHasSaved_ = false;
    bool wifiForgetPopupOpen_ = false;
    int wifiForgetPopupIdx_ = 0;  // 0 = Cancel (safe default), 1 = Forget
    int focusedAboutIdx_ = 0;     // 0 = Back (default), 1 = More (Device Info)
    bool aboutDetailsOpen_ = false;
    int focusedBtIdx_ = 0;
    bool btPopupOpen_ = false;
    int btPopupIdx_ = 0;
    int btPopupPeerIdx_ = -1;

    // Coalescing + echo guard
    bool masterDirty_ = false;
    uint32_t masterDirtySinceMs_ = 0;
    uint32_t masterEchoGuardUntilMs_ = 0;

    bool subDirty_ = false;
    uint32_t subDirtySinceMs_ = 0;
    uint32_t subEchoGuardUntilMs_ = 0;

    // Preset switch confirmation lock (blocks Presets UI until DSP confirms)
    bool presetSwitchPending_ = false;
    bool presetSwitchAcked_ = false;
    int pendingPresetSlot_ = -1;
    uint32_t presetSwitchStartedMs_ = 0;

    // Idle timers
    uint32_t lastActivityMs_ = 0;
    bool dimmed_ = false;

    // Boot & mid-drive connection gating state
    bool connectionGating_ = false;
    LinkPhase linkPhase_ = LinkPhase::Connected;
    bool everConnected_ = false;
    bool awaitingInitialConnect_ = false;
    bool wifiSetupFromSettings_ = false;
    bool otaInProgress_ = false;
    bool disconnectPending_ = false;
    uint32_t connectWaitStartMs_ = 0;
    uint32_t disconnectSinceMs_ = 0;

    // Bluetooth media control & metadata state
    bool bleConnected_ = false;
    MediaTrackInfo media_{};
    std::vector<BlePeerInfo> blePeers_{};
};

// Exponential rotary velocity accelerator for Master Volume (1-100%):
// - Slow deliberate clicks stay exact +/-1%
// - Fast continuous spins ramp exponentially (stronger curve when reducing volume for quick car-safe quiet-down)
// - Reversing direction or pausing resets momentum immediately to +/-1%
class RotaryAccelerator {
public:
    int32_t scaleMasterVolume(int32_t rawDetents, uint32_t nowMs);
    void reset();

private:
    uint32_t lastDetentMs_ = 0;
    int8_t lastDir_ = 0;
    uint8_t streak_ = 0;
    bool initialized_ = false;
};

}  // namespace goldhorn
