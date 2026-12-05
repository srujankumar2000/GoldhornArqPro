#include "controller_state.h"

#include <algorithm>

namespace goldhorn {

namespace {

int clampInt(int v, int lo, int hi) {
    return std::max(lo, std::min(hi, v));
}

bool elapsedSince(uint32_t now, uint32_t start, uint32_t duration) {
    const int32_t diff = static_cast<int32_t>(now - start);
    return diff >= 0 && static_cast<uint32_t>(diff) >= duration;
}

bool beforeDeadline(uint32_t now, uint32_t deadline) {
    return static_cast<int32_t>(deadline - now) > 0;
}

}  // namespace

ControllerState::ControllerState(uint32_t nowMs) : lastActivityMs_(nowMs) {
    masterVolume_ = mpdVolToMasterStep(dsp_.masterVolume);
    preMuteVolume_ = std::max(1, masterVolume_);
    subVolume_ = dsp_.subVolume;
}

void ControllerState::loadSettings(const ControllerSettings& s) {
    settings_ = s;
    if (settings_.autoDimSec != 0 && settings_.autoDimSec != 5 &&
        settings_.autoDimSec != 10 && settings_.autoDimSec != 15) {
        settings_.autoDimSec = 15;
    }
    if (settings_.autoReturnSec != 5 && settings_.autoReturnSec != 10) {
        settings_.autoReturnSec = 5;
    }
    if (static_cast<uint8_t>(settings_.afterPreset) > static_cast<uint8_t>(PresetAction::Home)) {
        settings_.afterPreset = PresetAction::Stay;
    }
    if (static_cast<uint8_t>(settings_.volumeDisplay) > static_cast<uint8_t>(VolumeDisplayMode::Percent)) {
        settings_.volumeDisplay = VolumeDisplayMode::Number;
    }
}

ScreenId ControllerState::defaultIdleScreen() const {
    return bleConnected_ ? ScreenId::Player : ScreenId::MasterVolume;
}

void ControllerState::setWifiUiState(WifiUiState st, bool hasSavedWifi) {
    if (wifiUiState_ == st && wifiHasSaved_ == hasSavedWifi) return;
    wifiUiState_ = st;
    wifiHasSaved_ = hasSavedWifi;
    focusedWifiIdx_ = clampInt(focusedWifiIdx_, 0, wifiMenuRowCount() - 1);
}

void ControllerState::setBleConnected(bool connected, uint32_t nowMs) {
    if (bleConnected_ == connected) return;
    bleConnected_ = connected;
    if (!connected) {
        media_ = MediaTrackInfo{};
        if (screen_ == ScreenId::Player) {
            screen_ = ScreenId::MasterVolume;
            recordActivity(nowMs);
        }
    } else {
        // When DX180 connects over Bluetooth, automatically upgrade Master Volume -> Player!
        if (!isControlsLocked() && screen_ == ScreenId::MasterVolume) {
            screen_ = ScreenId::Player;
            recordActivity(nowMs);
        }
    }
}

void ControllerState::setBlePeers(const std::vector<BlePeerInfo>& peers) {
    blePeers_ = peers;
    if (blePeers_.size() > static_cast<size_t>(kMaxBlePeers)) {
        blePeers_.resize(kMaxBlePeers);
    }
    const int maxRow = std::max(0, bluetoothRowCount() - 1);
    focusedBtIdx_ = clampInt(focusedBtIdx_, 0, maxRow);
    if (btPopupOpen_ && (btPopupPeerIdx_ < 0 || btPopupPeerIdx_ >= static_cast<int>(blePeers_.size()))) {
        btPopupOpen_ = false;
        btPopupPeerIdx_ = -1;
    }
}

int ControllerState::bluetoothRowCount() const {
    // Row 0: Bluetooth ON/OFF toggle
    // Row 1: + Pair New Device
    // Rows 2..2+N-1: Connected / Paired device cards (when BT enabled)
    // Row 2+N: <- Back, Row 2+N+1: Home
    const int peerRows = settings_.btEnabled ? static_cast<int>(blePeers_.size()) : 0;
    return 2 + peerRows + 2;
}

void ControllerState::applyBleMediaMetadata(const MediaTrackInfo& info) {
    media_ = info;
}

void ControllerState::recordActivity(uint32_t nowMs) {
    lastActivityMs_ = nowMs;
    dimmed_ = false;
}

uint8_t ControllerState::targetBrightnessByte() const {
    return dimmed_ ? settings_.dimmedBrightnessByte() : settings_.activeBrightnessByte();
}

void ControllerState::syncFocusedPresetToActive() {
    const auto slots = dsp_.populatedPresetIndices();
    focusedPresetListPos_ = 0;
    for (size_t i = 0; i < slots.size(); ++i) {
        if (slots[i] == dsp_.activePresetIndex) {
            focusedPresetListPos_ = static_cast<int>(i);
            break;
        }
    }
}

int ControllerState::focusedPresetSlotIndex() const {
    const auto slots = dsp_.populatedPresetIndices();
    if (slots.empty()) return 0;
    const int pos = clampInt(focusedPresetListPos_, 0, static_cast<int>(slots.size()) - 1);
    return slots[pos];
}

bool ControllerState::isPresetBackFocused() const {
    const auto slots = dsp_.populatedPresetIndices();
    return focusedPresetListPos_ == static_cast<int>(slots.size());
}

bool ControllerState::isPresetHomeFocused() const {
    const auto slots = dsp_.populatedPresetIndices();
    return focusedPresetListPos_ >= static_cast<int>(slots.size()) + 1;
}

void ControllerState::beginBootConnectionWait(uint32_t nowMs) {
    connectionGating_ = true;
    linkPhase_ = LinkPhase::BootWaiting;
    everConnected_ = false;
    awaitingInitialConnect_ = true;
    wifiSetupFromSettings_ = false;
    disconnectPending_ = false;
    connectWaitStartMs_ = nowMs;
    disconnectSinceMs_ = 0;
    screen_ = ScreenId::MasterVolume;
    masterDirty_ = false;
    subDirty_ = false;
    recordActivity(nowMs);
}

PendingActions ControllerState::updateLinkStatus(bool isReady, bool hasCredentials, bool authFailed,
                                                 bool bootIntroComplete, uint32_t nowMs) {
    PendingActions act{};
    if (!connectionGating_ || screen_ == ScreenId::WifiSetup || screen_ == ScreenId::FirmwareUpdate) {
        return act;
    }

    if (isReady) {
        disconnectPending_ = false;
        awaitingInitialConnect_ = false;
        if (linkPhase_ != LinkPhase::Connected) {
            const bool wasBoot = (linkPhase_ == LinkPhase::BootWaiting);
            linkPhase_ = LinkPhase::Connected;
            everConnected_ = true;
            recordActivity(nowMs);
            if (wasBoot) {
                screen_ = defaultIdleScreen();
            }
        }
        return act;
    }

    // Disconnected / not ready yet
    if (linkPhase_ == LinkPhase::BootWaiting) {
        if (bootIntroComplete &&
            (!hasCredentials || authFailed || elapsedSince(nowMs, connectWaitStartMs_, kConnectTimeoutMs))) {
            recordActivity(nowMs);
            wifiSetupFromSettings_ = false;
            screen_ = ScreenId::WifiSetup;
            act.enterWifiSetup = true;
        }
        return act;
    }

    if (linkPhase_ == LinkPhase::Connected) {
        if (!disconnectPending_) {
            disconnectPending_ = true;
            disconnectSinceMs_ = nowMs;
        } else if (elapsedSince(nowMs, disconnectSinceMs_, kDisconnectGraceMs)) {
            linkPhase_ = LinkPhase::Reconnecting;
            masterDirty_ = false;
            subDirty_ = false;
            recordActivity(nowMs);
        }
        return act;
    }

    // LinkPhase::Reconnecting
    if (awaitingInitialConnect_) {
        if (!hasCredentials || authFailed || elapsedSince(nowMs, connectWaitStartMs_, kConnectTimeoutMs)) {
            recordActivity(nowMs);
            wifiSetupFromSettings_ = false;
            screen_ = ScreenId::WifiSetup;
            act.enterWifiSetup = true;
        }
    }
    return act;
}

void ControllerState::onWifiCredentialsSaved(uint32_t nowMs) {
    recordActivity(nowMs);
    screen_ = ScreenId::MasterVolume;
    wifiSetupFromSettings_ = false;
    if (connectionGating_) {
        linkPhase_ = LinkPhase::Reconnecting;
        awaitingInitialConnect_ = true;
        disconnectPending_ = false;
        connectWaitStartMs_ = nowMs;
        masterDirty_ = false;
        subDirty_ = false;
    }
}

PendingActions ControllerState::onRotaryDelta(int32_t detents, uint32_t nowMs) {
    PendingActions act{};
    if (detents == 0 || isControlsLocked()) return act;
    if (screen_ == ScreenId::Presets && isPresetSwitching()) return act;

    recordActivity(nowMs);
    if (settings_.buzzer == BuzzerMode::AllClicks) {
        act.playClickBeep = true;
    }

    switch (screen_) {
        case ScreenId::MasterVolume:
        case ScreenId::Player: {
            if (muted_) {
                muted_ = false;
                masterVolume_ = clampInt(preMuteVolume_, 1, kMasterStepMax);
            }
            const int nextVol = clampInt(masterVolume_ + static_cast<int>(detents), 0, kMasterStepMax);
            if (nextVol != masterVolume_ || !masterDirty_) {
                masterVolume_ = nextVol;
                if (masterVolume_ > 0) {
                    preMuteVolume_ = masterVolume_;
                }
                if (!masterDirty_) {
                    masterDirty_ = true;
                    masterDirtySinceMs_ = nowMs;
                }
            }
            break;
        }

        case ScreenId::SubVolume: {
            const int nextSub = clampInt(subVolume_ + static_cast<int>(detents), dsp_.subMin, dsp_.subMax);
            if (nextSub != subVolume_ || !subDirty_) {
                subVolume_ = nextSub;
                if (!subDirty_) {
                    subDirty_ = true;
                    subDirtySinceMs_ = nowMs;
                }
            }
            break;
        }

        case ScreenId::Presets: {
            const auto slots = dsp_.populatedPresetIndices();
            const int count = static_cast<int>(slots.size());
            // index == count is Back, index == count + 1 is Home
            focusedPresetListPos_ = clampInt(focusedPresetListPos_ + static_cast<int>(detents), 0, count + 1);
            break;
        }

        case ScreenId::Settings: {
            if (factoryResetPopupOpen_) {
                factoryResetPopupIdx_ = clampInt(factoryResetPopupIdx_ + static_cast<int>(detents), 0, 1);
            } else {
                const int count = static_cast<int>(SettingsItem::Count);
                focusedSettingsIdx_ = clampInt(focusedSettingsIdx_ + static_cast<int>(detents), 0, count - 1);
            }
            break;
        }

        case ScreenId::WifiMenu: {
            if (wifiForgetPopupOpen_) {
                wifiForgetPopupIdx_ = clampInt(wifiForgetPopupIdx_ + static_cast<int>(detents), 0, 1);
            } else {
                const int count = wifiMenuRowCount();
                focusedWifiIdx_ = clampInt(focusedWifiIdx_ + static_cast<int>(detents), 0, count - 1);
            }
            break;
        }

        case ScreenId::BluetoothMenu: {
            if (btPopupOpen_) {
                const int count = static_cast<int>(BtPopupAction::Count);
                btPopupIdx_ = clampInt(btPopupIdx_ + static_cast<int>(detents), 0, count - 1);
            } else {
                const int count = bluetoothRowCount();
                focusedBtIdx_ = clampInt(focusedBtIdx_ + static_cast<int>(detents), 0, count - 1);
            }
            break;
        }

        case ScreenId::About:
            if (!aboutDetailsOpen_) {
                focusedAboutIdx_ = clampInt(focusedAboutIdx_ + static_cast<int>(detents), 0, 1);
            }
            break;

        case ScreenId::WifiSetup:
        case ScreenId::FirmwareUpdate:
            break;
    }

    return act;
}

PendingActions ControllerState::onShortPress(uint32_t nowMs) {
    PendingActions act{};
    if (isControlsLocked()) return act;
    if (screen_ == ScreenId::Presets && isPresetSwitching()) return act;

    recordActivity(nowMs);

    if (settings_.buzzer != BuzzerMode::Off) {
        act.playModeBeep = true;
    }

    switch (screen_) {
        case ScreenId::MasterVolume:
            screen_ = ScreenId::SubVolume;
            break;

        case ScreenId::SubVolume:
            // When Player is primary (Return To: Player + BLE connected), skip separate Master Volume!
            screen_ = bleConnected_ ? ScreenId::Player : ScreenId::MasterVolume;
            break;

        case ScreenId::Player:
            // Single press on Player goes straight to Subwoofer (when Player is primary), or Master Volume
            screen_ = isPlayerPrimaryMode() ? ScreenId::SubVolume : ScreenId::MasterVolume;
            break;

        case ScreenId::Presets: {
            if (isPresetBackFocused()) {
                focusedSettingsIdx_ = static_cast<int>(SettingsItem::Presets);
                screen_ = ScreenId::Settings;
            } else if (isPresetHomeFocused()) {
                screen_ = defaultIdleScreen();
            } else {
                const int targetSlot = focusedPresetSlotIndex();
                if (targetSlot == dsp_.activePresetIndex) {
                    // Already active on DSP -> apply afterPreset navigation immediately
                    if (settings_.afterPreset == PresetAction::Settings) {
                        focusedSettingsIdx_ = static_cast<int>(SettingsItem::Presets);
                        screen_ = ScreenId::Settings;
                    } else if (settings_.afterPreset == PresetAction::Home) {
                        screen_ = defaultIdleScreen();
                    }
                } else {
                    // Send switch command, stay locked on Presets with loading indicator until DSP confirms
                    act.sendPreset = true;
                    act.presetToSend = targetSlot;
                    presetSwitchPending_ = true;
                    presetSwitchAcked_ = false;
                    pendingPresetSlot_ = targetSlot;
                    presetSwitchStartedMs_ = nowMs;
                    dsp_.dspSwitching = true;
                }
            }
            break;
        }

        case ScreenId::Settings: {
            if (factoryResetPopupOpen_) {
                const int choice = factoryResetPopupIdx_;
                factoryResetPopupOpen_ = false;
                factoryResetPopupIdx_ = 0;
                if (choice == 1) {
                    act.factoryReset = true;
                }
                break;
            }
            const auto item = focusedSettingsItem();
            if (item == SettingsItem::Presets) {
                syncFocusedPresetToActive();
                screen_ = ScreenId::Presets;
            } else if (item == SettingsItem::WifiMenu) {
                focusedWifiIdx_ = 0;
                wifiForgetPopupOpen_ = false;
                wifiForgetPopupIdx_ = 0;
                screen_ = ScreenId::WifiMenu;
            } else if (item == SettingsItem::BluetoothMenu) {
                focusedBtIdx_ = 0;
                btPopupOpen_ = false;
                btPopupIdx_ = 0;
                btPopupPeerIdx_ = -1;
                screen_ = ScreenId::BluetoothMenu;
            } else if (item == SettingsItem::About) {
                focusedAboutIdx_ = 0;  // Default focus on Back (rotary +1 = More -> Device Info)
                aboutDetailsOpen_ = false;
                screen_ = ScreenId::About;
            } else if (item == SettingsItem::UpdateFirmware) {
                otaInProgress_ = false;
                screen_ = ScreenId::FirmwareUpdate;
                act.enterFirmwareUpdate = true;
            } else if (item == SettingsItem::Back) {
                screen_ = defaultIdleScreen();
            } else if (item == SettingsItem::Reboot) {
                act.rebootDevice = true;
            } else if (item == SettingsItem::FactoryReset) {
                factoryResetPopupOpen_ = true;
                factoryResetPopupIdx_ = 0;  // Safe default: Cancel
            } else {
                cycleSettingItem(item, +1, act);
            }
            break;
        }

        case ScreenId::WifiMenu: {
            if (wifiForgetPopupOpen_) {
                const int choice = wifiForgetPopupIdx_;
                wifiForgetPopupOpen_ = false;
                wifiForgetPopupIdx_ = 0;
                if (choice == 1) {
                    everConnected_ = false;
                    act.resetWifi = true;
                    wifiUiState_ = WifiUiState::NotConnected;
                    wifiHasSaved_ = false;
                    focusedWifiIdx_ = 0;
                }
                break;
            }
            if (wifiUiState_ == WifiUiState::Connected) {
                if (focusedWifiIdx_ == 0) {
                    // Disconnect
                    act.disconnectWifi = true;
                    wifiUiState_ = WifiUiState::NotConnected;
                    focusedWifiIdx_ = 0;
                } else if (focusedWifiIdx_ == 1) {
                    // Forget Network -> open confirmation popup (safe default: Cancel)
                    wifiForgetPopupOpen_ = true;
                    wifiForgetPopupIdx_ = 0;
                } else if (focusedWifiIdx_ == 2) {
                    // Back
                    focusedSettingsIdx_ = static_cast<int>(SettingsItem::WifiMenu);
                    screen_ = ScreenId::Settings;
                } else {
                    // Home
                    screen_ = defaultIdleScreen();
                }
            } else if (wifiUiState_ == WifiUiState::Connecting) {
                if (focusedWifiIdx_ == 0) {
                    // Cancel Connect
                    act.disconnectWifi = true;
                    wifiUiState_ = WifiUiState::NotConnected;
                    focusedWifiIdx_ = 0;
                } else if (focusedWifiIdx_ == 1) {
                    // Back
                    focusedSettingsIdx_ = static_cast<int>(SettingsItem::WifiMenu);
                    screen_ = ScreenId::Settings;
                } else {
                    // Home
                    screen_ = defaultIdleScreen();
                }
            } else if (wifiHasSaved_) {
                // NotConnected with saved Wi-Fi: 0 = Reconnect, 1 = Setup Wi-Fi, 2 = Back, 3 = Home
                if (focusedWifiIdx_ == 0) {
                    act.reconnectWifi = true;
                    wifiUiState_ = WifiUiState::Connecting;
                    focusedWifiIdx_ = 0;
                } else if (focusedWifiIdx_ == 1) {
                    wifiSetupFromSettings_ = true;
                    screen_ = ScreenId::WifiSetup;
                    act.enterWifiSetup = true;
                } else if (focusedWifiIdx_ == 2) {
                    focusedSettingsIdx_ = static_cast<int>(SettingsItem::WifiMenu);
                    screen_ = ScreenId::Settings;
                } else {
                    screen_ = defaultIdleScreen();
                }
            } else {
                // NotConnected with no saved Wi-Fi: 0 = Setup Wi-Fi, 1 = Back, 2 = Home
                if (focusedWifiIdx_ == 0) {
                    wifiSetupFromSettings_ = true;
                    screen_ = ScreenId::WifiSetup;
                    act.enterWifiSetup = true;
                } else if (focusedWifiIdx_ == 1) {
                    focusedSettingsIdx_ = static_cast<int>(SettingsItem::WifiMenu);
                    screen_ = ScreenId::Settings;
                } else {
                    screen_ = defaultIdleScreen();
                }
            }
            break;
        }

        case ScreenId::BluetoothMenu: {
            if (btPopupOpen_) {
                const auto popupAct = focusedBtPopupAction();
                const int pIdx = btPopupPeerIdx_;
                btPopupOpen_ = false;
                btPopupPeerIdx_ = -1;

                if (pIdx >= 0 && pIdx < static_cast<int>(blePeers_.size())) {
                    const auto peer = blePeers_[pIdx];
                    if (popupAct == BtPopupAction::Primary) {
                        if (peer.connected) {
                            bleConnected_ = false;
                            media_ = MediaTrackInfo{};
                            act.btDisconnect = true;
                        } else {
                            // Switching to a chosen Saved device disconnects any active peer first
                            bleConnected_ = false;
                            media_ = MediaTrackInfo{};
                            act.btReconnect = true;
                            act.btTargetAddr = peer.addr;
                        }
                    } else if (popupAct == BtPopupAction::Forget) {
                        if (peer.connected) {
                            bleConnected_ = false;
                            media_ = MediaTrackInfo{};
                        }
                        act.btForget = true;
                        act.btTargetAddr = peer.addr;
                        blePeers_.erase(blePeers_.begin() + pIdx);
                        focusedBtIdx_ = clampInt(focusedBtIdx_, 0, std::max(0, bluetoothRowCount() - 1));
                    }
                }
                break;
            }

            const int peerRows = settings_.btEnabled ? static_cast<int>(blePeers_.size()) : 0;
            const int backRow = 2 + peerRows;
            if (focusedBtIdx_ == 0) {
                // Toggle Bluetooth Master Switch ON <-> OFF
                settings_.btEnabled = !settings_.btEnabled;
                act.settingsChanged = true;
                act.btSetEnabled = true;
                act.btEnabledValue = settings_.btEnabled;
                if (!settings_.btEnabled) {
                    bleConnected_ = false;
                    media_ = MediaTrackInfo{};
                }
            } else if (focusedBtIdx_ == 1) {
                // + Pair New Device (auto-enables BT if OFF!)
                if (!settings_.btEnabled) {
                    settings_.btEnabled = true;
                    act.settingsChanged = true;
                    act.btSetEnabled = true;
                    act.btEnabledValue = true;
                }
                bleConnected_ = false;
                media_ = MediaTrackInfo{};
                act.btStartPairing = true;
            } else if (focusedBtIdx_ >= 2 && focusedBtIdx_ < backRow) {
                // Open Disconnect / Connect + Forget popup for selected device
                btPopupPeerIdx_ = focusedBtIdx_ - 2;
                btPopupIdx_ = 0;
                btPopupOpen_ = true;
            } else if (focusedBtIdx_ == backRow) {
                // Back row -> exit Bluetooth sub-page to Settings
                act.btStopPairing = true;
                focusedSettingsIdx_ = static_cast<int>(SettingsItem::BluetoothMenu);
                screen_ = ScreenId::Settings;
            } else {
                // Home row -> exit Bluetooth sub-page to Home
                act.btStopPairing = true;
                screen_ = defaultIdleScreen();
            }
            break;
        }

        case ScreenId::About:
            if (aboutDetailsOpen_) {
                aboutDetailsOpen_ = false;
            } else if (focusedAboutIdx_ == 1) {
                aboutDetailsOpen_ = true;
            } else {
                focusedSettingsIdx_ = static_cast<int>(SettingsItem::About);
                screen_ = ScreenId::Settings;
            }
            break;

        case ScreenId::WifiSetup:
            act.exitWifiSetup = true;
            if (connectionGating_) {
                screen_ = wifiSetupFromSettings_ ? ScreenId::WifiMenu : defaultIdleScreen();
                linkPhase_ = LinkPhase::Reconnecting;
                awaitingInitialConnect_ = !everConnected_;
                disconnectPending_ = false;
                connectWaitStartMs_ = nowMs;
                wifiSetupFromSettings_ = false;
            } else {
                screen_ = wifiSetupFromSettings_ ? ScreenId::WifiMenu : ScreenId::Settings;
                wifiSetupFromSettings_ = false;
            }
            break;

        case ScreenId::FirmwareUpdate:
            if (otaInProgress_) {
                act.playModeBeep = false;
                break;
            }
            act.exitFirmwareUpdate = true;
            focusedSettingsIdx_ = static_cast<int>(SettingsItem::UpdateFirmware);
            screen_ = ScreenId::Settings;
            if (connectionGating_) {
                linkPhase_ = LinkPhase::Reconnecting;
                awaitingInitialConnect_ = !everConnected_;
                disconnectPending_ = false;
                connectWaitStartMs_ = nowMs;
            }
            break;
    }

    return act;
}

PendingActions ControllerState::onLongPress(uint32_t nowMs) {
    PendingActions act{};
    if (!isControlsLocked() && screen_ == ScreenId::Presets && isPresetSwitching()) return act;
    recordActivity(nowMs);

    if (settings_.buzzer != BuzzerMode::Off) {
        act.playModeBeep = true;
    }

    if (isControlsLocked()) {
        // Long press during Boot or Reconnecting overlay jumps straight into Wi-Fi Setup QR!
        wifiSetupFromSettings_ = false;
        screen_ = ScreenId::WifiSetup;
        act.enterWifiSetup = true;
        return act;
    }

    if (screen_ == ScreenId::FirmwareUpdate) {
        if (otaInProgress_) {
            act.playModeBeep = false;
            return act;
        }
        act.exitFirmwareUpdate = true;
        focusedSettingsIdx_ = static_cast<int>(SettingsItem::UpdateFirmware);
        screen_ = ScreenId::Settings;
        if (connectionGating_) {
            linkPhase_ = LinkPhase::Reconnecting;
            awaitingInitialConnect_ = !everConnected_;
            disconnectPending_ = false;
            connectWaitStartMs_ = nowMs;
        }
        return act;
    }

    if (screen_ == ScreenId::WifiSetup) {
        act.exitWifiSetup = true;
        screen_ = defaultIdleScreen();
        if (connectionGating_) {
            linkPhase_ = LinkPhase::Reconnecting;
            awaitingInitialConnect_ = !everConnected_;
            disconnectPending_ = false;
            connectWaitStartMs_ = nowMs;
            wifiSetupFromSettings_ = false;
        }
    } else if (screen_ == ScreenId::WifiMenu) {
        if (wifiForgetPopupOpen_) {
            wifiForgetPopupOpen_ = false;
            wifiForgetPopupIdx_ = 0;
        } else {
            focusedSettingsIdx_ = static_cast<int>(SettingsItem::WifiMenu);
            screen_ = ScreenId::Settings;
        }
    } else if (screen_ == ScreenId::BluetoothMenu) {
        if (btPopupOpen_) {
            btPopupOpen_ = false;
            btPopupPeerIdx_ = -1;
        } else {
            act.btStopPairing = true;
            focusedSettingsIdx_ = static_cast<int>(SettingsItem::BluetoothMenu);
            screen_ = ScreenId::Settings;
        }
    } else if (screen_ == ScreenId::About) {
        if (aboutDetailsOpen_) {
            aboutDetailsOpen_ = false;
        } else {
            focusedSettingsIdx_ = static_cast<int>(SettingsItem::About);
            screen_ = ScreenId::Settings;
        }
    } else if (screen_ == ScreenId::Settings) {
        if (factoryResetPopupOpen_) {
            factoryResetPopupOpen_ = false;
            factoryResetPopupIdx_ = 0;
        } else {
            screen_ = defaultIdleScreen();
        }
    } else {
        focusedSettingsIdx_ = 0;
        factoryResetPopupOpen_ = false;
        factoryResetPopupIdx_ = 0;
        screen_ = ScreenId::Settings;
    }
    return act;
}

PendingActions ControllerState::onDoubleTap(uint32_t nowMs) {
    PendingActions act{};
    if (isControlsLocked()) return act;
    recordActivity(nowMs);

    if (screen_ != ScreenId::MasterVolume && screen_ != ScreenId::Player) {
        return act;
    }

    if (settings_.buzzer != BuzzerMode::Off) {
        act.playMuteBeep = true;
    }

    if (!muted_) {
        if (masterVolume_ > 0) {
            preMuteVolume_ = masterVolume_;
        }
        muted_ = true;
        masterDirty_ = false;
        act.sendMasterVol = true;
        act.masterVolToSend = 0;
        masterEchoGuardUntilMs_ = nowMs + kEchoGuardMs;
    } else {
        muted_ = false;
        masterVolume_ = clampInt(preMuteVolume_, 1, kMasterStepMax);
        masterDirty_ = false;
        act.sendMasterVol = true;
        act.masterVolToSend = masterStepToMpdVol(masterVolume_);
        masterEchoGuardUntilMs_ = nowMs + kEchoGuardMs;
    }

    return act;
}

PendingActions ControllerState::onSwipeDown(uint32_t nowMs) {
    PendingActions act{};
    if (isControlsLocked()) return act;
    // Swipe-down disabled on Master Volume, Subwoofer, and all menu screens
    if (screen_ != ScreenId::Player) {
        return act;
    }
    recordActivity(nowMs);
    if (settings_.buzzer != BuzzerMode::Off) {
        act.playModeBeep = true;
    }
    focusedSettingsIdx_ = 0;
    screen_ = ScreenId::Settings;
    return act;
}

PendingActions ControllerState::onSwipeLeft(uint32_t nowMs) {
    // Swipe from right -> left triggers Next Track on Player screen
    return onMediaNext(nowMs);
}

PendingActions ControllerState::onSwipeRight(uint32_t nowMs) {
    // Swipe from left -> right triggers Previous Track on Player screen
    return onMediaPrev(nowMs);
}

PendingActions ControllerState::onMediaPlayPause(uint32_t nowMs) {
    PendingActions act{};
    if (isControlsLocked() || screen_ != ScreenId::Player || !bleConnected_) return act;
    recordActivity(nowMs);
    if (settings_.buzzer != BuzzerMode::Off) {
        act.playModeBeep = true;
    }
    act.sendMediaPlayPause = true;
    // Only flip Play/Pause icon state when an authoritative 2-way source/companion is active;
    // for 1-way BLE HID devices (like DX180 without companion), UI shows combined Play/Pause icon!
    if (media_.hasLiveState) {
        media_.playback = (media_.playback == MediaPlaybackState::Playing)
                              ? MediaPlaybackState::Paused
                              : MediaPlaybackState::Playing;
    }
    return act;
}

PendingActions ControllerState::onMediaNext(uint32_t nowMs) {
    PendingActions act{};
    if (isControlsLocked() || screen_ != ScreenId::Player || !bleConnected_) return act;
    recordActivity(nowMs);
    if (settings_.buzzer != BuzzerMode::Off) {
        act.playModeBeep = true;
    }
    act.sendMediaNext = true;
    return act;
}

PendingActions ControllerState::onMediaPrev(uint32_t nowMs) {
    PendingActions act{};
    if (isControlsLocked() || screen_ != ScreenId::Player || !bleConnected_) return act;
    recordActivity(nowMs);
    if (settings_.buzzer != BuzzerMode::Off) {
        act.playModeBeep = true;
    }
    act.sendMediaPrev = true;
    return act;
}

PendingActions ControllerState::onSettingsIconTap(uint32_t nowMs) {
    PendingActions act{};
    if (isControlsLocked()) return act;
    if (screen_ == ScreenId::Presets && isPresetSwitching()) return act;
    recordActivity(nowMs);
    if (screen_ != ScreenId::Settings) {
        if (settings_.buzzer != BuzzerMode::Off) {
            act.playModeBeep = true;
        }
        focusedSettingsIdx_ = 0;
        screen_ = ScreenId::Settings;
    }
    return act;
}

bool ControllerState::onWakeTap(uint32_t nowMs) {
    if (!dimmed_) return false;
    recordActivity(nowMs);
    return true;
}

void ControllerState::closeWifiSetup(uint32_t nowMs) {
    recordActivity(nowMs);
    if (screen_ == ScreenId::WifiSetup) {
        screen_ = defaultIdleScreen();
    }
}

PendingActions ControllerState::tick(uint32_t nowMs) {
    PendingActions act{};

    const bool locked = isControlsLocked();

    // 1. Flush coalesced Master Volume after ~60ms (only when controls are unlocked)
    if (!locked && masterDirty_ && elapsedSince(nowMs, masterDirtySinceMs_, kCoalesceDelayMs)) {
        masterDirty_ = false;
        act.sendMasterVol = true;
        act.masterVolToSend = muted_ ? 0 : masterStepToMpdVol(masterVolume_);
        masterEchoGuardUntilMs_ = nowMs + kEchoGuardMs;
    }

    // 2. Flush coalesced Sub Volume after ~60ms (only when controls are unlocked)
    if (!locked && subDirty_ && elapsedSince(nowMs, subDirtySinceMs_, kCoalesceDelayMs)) {
        subDirty_ = false;
        act.sendSubVol = true;
        act.subVolToSend = subVolume_;
        subEchoGuardUntilMs_ = nowMs + kEchoGuardMs;
    }

    // 2b. Safety timeout for preset switch confirmation (prevents permanent lockout on lost packets)
    if (presetSwitchPending_ && elapsedSince(nowMs, presetSwitchStartedMs_, kPresetSwitchTimeoutMs)) {
        presetSwitchPending_ = false;
        presetSwitchAcked_ = false;
        pendingPresetSlot_ = -1;
        dsp_.dspSwitching = false;
        lastActivityMs_ = nowMs;
    }

    // 3. Auto-return to Home (Master Volume) or Player (if Return To == Player && BLE connected)
    //    - Quick screens (SubVolume, Player, Presets): user's configured autoReturnSec (5s / 10s)
    //    - Settings & sub-screens (Settings, Wi-Fi, Bluetooth, About): fixed 15s idle auto-return
    const ScreenId returnTarget = defaultIdleScreen();
    const bool isQuickAutoReturn = (screen_ == ScreenId::MasterVolume ||
                                    screen_ == ScreenId::SubVolume ||
                                    screen_ == ScreenId::Player ||
                                    (screen_ == ScreenId::Presets && !isPresetSwitching()));
    const bool isSettingsSubAutoReturn = (screen_ == ScreenId::Settings ||
                                          screen_ == ScreenId::WifiMenu ||
                                          screen_ == ScreenId::BluetoothMenu ||
                                          screen_ == ScreenId::About);
    if (!locked && screen_ != returnTarget) {
        const bool quickExpired = isQuickAutoReturn && settings_.autoReturnSec > 0 &&
            elapsedSince(nowMs, lastActivityMs_, static_cast<uint32_t>(settings_.autoReturnSec) * 1000u);
        const bool settingsExpired = isSettingsSubAutoReturn &&
            elapsedSince(nowMs, lastActivityMs_, 15000u);
        if (quickExpired || settingsExpired) {
            factoryResetPopupOpen_ = false;
            wifiForgetPopupOpen_ = false;
            btPopupOpen_ = false;
            aboutDetailsOpen_ = false;
            screen_ = returnTarget;
            if (settingsExpired) {
                // Start fresh auto-dim countdown on the home screen after returning from Settings
                lastActivityMs_ = nowMs;
            }
        }
    }

    // 4. Night-driving idle auto-dim (never dim during Boot wait, QR Setup, OTA Update, or while browsing Settings)
    if (screen_ != ScreenId::WifiSetup &&
        screen_ != ScreenId::FirmwareUpdate &&
        !isSettingsSubAutoReturn &&
        (!connectionGating_ || linkPhase_ != LinkPhase::BootWaiting) &&
        settings_.autoDimSec > 0 && !dimmed_ &&
        elapsedSince(nowMs, lastActivityMs_, static_cast<uint32_t>(settings_.autoDimSec) * 1000u)) {
        dimmed_ = true;
    }

    return act;
}

void ControllerState::applyRemoteMasterVolume(int vol, bool mutedFlag, uint32_t nowMs) {
    dsp_.masterVolume = clampInt(vol, 0, 100);
    dsp_.mpdMuted = mutedFlag;

    // Do not overwrite active user knob movement or recent echo window
    if (masterDirty_ || beforeDeadline(nowMs, masterEchoGuardUntilMs_)) {
        return;
    }

    const int step = mpdVolToMasterStep(dsp_.masterVolume);
    if (step == 0 || mutedFlag) {
        muted_ = true;
    } else {
        muted_ = false;
        masterVolume_ = step;
        preMuteVolume_ = masterVolume_;
    }
}

void ControllerState::applyRemoteSubVolume(int subVol, int minSub, int maxSub, uint32_t nowMs) {
    dsp_.subMin = minSub;
    dsp_.subMax = maxSub;
    dsp_.subVolume = clampInt(subVol, minSub, maxSub);

    if (subDirty_ || beforeDeadline(nowMs, subEchoGuardUntilMs_)) {
        return;
    }
    subVolume_ = dsp_.subVolume;
}

void ControllerState::applyRemoteDspOnly(const GoldhornDspState& remote, uint32_t nowMs) {
    dsp_.presets = remote.presets;
    dsp_.subAvailable = remote.subAvailable;
    applyRemoteSubVolume(remote.subVolume, remote.subMin, remote.subMax, nowMs);

    if (presetSwitchPending_) {
        if (remote.dspSwitching) {
            presetSwitchAcked_ = true;
            dsp_.dspSwitching = true;
            return;
        }
        const bool confirmed = presetSwitchAcked_ || (remote.activePresetIndex == pendingPresetSlot_);
        if (!confirmed) {
            // Unrelated status frame arrived before DSP started/finished switching -> keep loading
            dsp_.dspSwitching = true;
            return;
        }

        // DSP confirmed preset switch!
        presetSwitchPending_ = false;
        presetSwitchAcked_ = false;
        pendingPresetSlot_ = -1;
        dsp_.activePresetIndex = remote.activePresetIndex;
        dsp_.dspSwitching = false;
        recordActivity(nowMs);

        if (screen_ == ScreenId::Presets) {
            if (settings_.afterPreset == PresetAction::Settings) {
                focusedSettingsIdx_ = static_cast<int>(SettingsItem::Presets);
                screen_ = ScreenId::Settings;
            } else if (settings_.afterPreset == PresetAction::Home) {
                screen_ = defaultIdleScreen();
            }
        }
        return;
    }

    dsp_.activePresetIndex = remote.activePresetIndex;
    dsp_.dspSwitching = remote.dspSwitching;
}

void ControllerState::applyRemoteDspState(const GoldhornDspState& remote, uint32_t nowMs) {
    applyRemoteDspOnly(remote, nowMs);
    applyRemoteMasterVolume(remote.masterVolume, remote.mpdMuted, nowMs);
}

void ControllerState::cycleSettingItem(SettingsItem item, int dir, PendingActions& act) {
    (void)dir;
    switch (item) {
        case SettingsItem::Buzzer: {
            // Cycle: Off -> Mode -> All -> Off
            const uint8_t next = (static_cast<uint8_t>(settings_.buzzer) + 1) % 3;
            settings_.buzzer = static_cast<BuzzerMode>(next);
            act.settingsChanged = true;
            break;
        }
        case SettingsItem::Brightness: {
            // Cycle: Low -> Med -> High -> Low
            const uint8_t next = (static_cast<uint8_t>(settings_.brightness) + 1) % 3;
            settings_.brightness = static_cast<BrightnessPreset>(next);
            act.settingsChanged = true;
            break;
        }
        case SettingsItem::AutoDim: {
            // Cycle: Off (0) -> 5s -> 10s -> 15s -> Off
            constexpr uint16_t kOpts[] = {0, 5, 10, 15};
            size_t idx = 0;
            for (size_t i = 0; i < 4; ++i) {
                if (kOpts[i] == settings_.autoDimSec) { idx = i; break; }
            }
            settings_.autoDimSec = kOpts[(idx + 1) % 4];
            if (settings_.autoDimSec == 0) {
                dimmed_ = false;
            }
            act.settingsChanged = true;
            break;
        }
        case SettingsItem::AutoReturn: {
            // Cycle: 5s -> 10s -> 5s
            settings_.autoReturnSec = (settings_.autoReturnSec == 5) ? 10 : 5;
            act.settingsChanged = true;
            break;
        }
        case SettingsItem::VolumeDisplay: {
            // Toggle: Number (default) <-> Percent
            settings_.volumeDisplay = (settings_.volumeDisplay == VolumeDisplayMode::Number)
                                          ? VolumeDisplayMode::Percent
                                          : VolumeDisplayMode::Number;
            act.settingsChanged = true;
            break;
        }
        case SettingsItem::AfterPreset: {
            // Cycle: Stay -> Settings -> Home -> Stay
            const uint8_t next = (static_cast<uint8_t>(settings_.afterPreset) + 1) % 3;
            settings_.afterPreset = static_cast<PresetAction>(next);
            act.settingsChanged = true;
            break;
        }
        case SettingsItem::Presets:
        case SettingsItem::WifiMenu:
        case SettingsItem::BluetoothMenu:
        case SettingsItem::About:
        case SettingsItem::UpdateFirmware:
        case SettingsItem::Reboot:
        case SettingsItem::FactoryReset:
        case SettingsItem::Back:
        case SettingsItem::Count:
            break;
    }
}

}  // namespace goldhorn
