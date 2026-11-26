#include "controller_state.h"

#include <algorithm>

namespace goldhorn {

namespace {

int clampInt(int v, int lo, int hi) {
    return std::max(lo, std::min(hi, v));
}

bool elapsedSince(uint32_t now, uint32_t start, uint32_t duration) {
    return static_cast<uint32_t>(now - start) >= duration;
}

bool beforeDeadline(uint32_t now, uint32_t deadline) {
    return static_cast<int32_t>(deadline - now) > 0;
}

}  // namespace

uint8_t ControllerSettings::activeBrightnessByte() const {
    switch (brightness) {
        case BrightnessPreset::Low:    return 65;
        case BrightnessPreset::Medium: return 155;
        case BrightnessPreset::High:
        default:                       return 255;
    }
}

ControllerState::ControllerState(uint32_t nowMs) : lastActivityMs_(nowMs) {
    masterVolume_ = dsp_.masterVolume;
    preMuteVolume_ = std::max(1, masterVolume_);
    subVolume_ = dsp_.subVolume;
}

void ControllerState::loadSettings(const ControllerSettings& s) {
    settings_ = s;
    if (settings_.autoDimSec != 5 && settings_.autoDimSec != 10 && settings_.autoDimSec != 15) {
        settings_.autoDimSec = 15;
    }
    if (settings_.autoReturnSec != 5 && settings_.autoReturnSec != 10) {
        settings_.autoReturnSec = 5;
    }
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
    return focusedPresetListPos_ >= static_cast<int>(slots.size());
}

PendingActions ControllerState::onRotaryDelta(int32_t detents, uint32_t nowMs) {
    PendingActions act{};
    if (detents == 0) return act;

    recordActivity(nowMs);
    if (settings_.buzzer == BuzzerMode::AllClicks) {
        act.playClickBeep = true;
    }

    switch (screen_) {
        case ScreenId::MasterVolume: {
            if (muted_) {
                muted_ = false;
                masterVolume_ = (detents > 0) ? clampInt(preMuteVolume_, 1, 100) : clampInt(preMuteVolume_, 1, 100);
            }
            const int nextVol = clampInt(masterVolume_ + static_cast<int>(detents), 1, 100);
            if (nextVol != masterVolume_ || !masterDirty_) {
                masterVolume_ = nextVol;
                preMuteVolume_ = masterVolume_;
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
            // Last navigable item (index == count) is the Back row!
            focusedPresetListPos_ = clampInt(focusedPresetListPos_ + static_cast<int>(detents), 0, count);
            break;
        }

        case ScreenId::Settings: {
            const int count = static_cast<int>(SettingsItem::Count);
            focusedSettingsIdx_ = clampInt(focusedSettingsIdx_ + static_cast<int>(detents), 0, count - 1);
            break;
        }

        case ScreenId::WifiSetup:
            break;
    }

    return act;
}

PendingActions ControllerState::onShortPress(uint32_t nowMs) {
    PendingActions act{};
    recordActivity(nowMs);

    if (settings_.buzzer != BuzzerMode::Off) {
        act.playModeBeep = true;
    }

    switch (screen_) {
        case ScreenId::MasterVolume:
            screen_ = ScreenId::SubVolume;
            break;

        case ScreenId::SubVolume:
            screen_ = ScreenId::MasterVolume;
            break;

        case ScreenId::Presets: {
            if (isPresetBackFocused()) {
                focusedSettingsIdx_ = static_cast<int>(SettingsItem::Presets);
                screen_ = ScreenId::Settings;
            } else {
                const int targetSlot = focusedPresetSlotIndex();
                act.sendPreset = true;
                act.presetToSend = targetSlot;
                dsp_.activePresetIndex = targetSlot;
                dsp_.dspSwitching = true;
                // Stay on Presets page so user sees updated active checkmark status!
            }
            break;
        }

        case ScreenId::Settings: {
            const auto item = focusedSettingsItem();
            if (item == SettingsItem::Presets) {
                syncFocusedPresetToActive();
                screen_ = ScreenId::Presets;
            } else if (item == SettingsItem::Back) {
                screen_ = ScreenId::MasterVolume;
            } else if (item == SettingsItem::WifiSetup) {
                screen_ = ScreenId::WifiSetup;
                act.enterWifiSetup = true;
            } else if (item == SettingsItem::Reboot) {
                act.rebootDevice = true;
            } else {
                cycleSettingItem(item, +1, act);
            }
            break;
        }

        case ScreenId::WifiSetup:
            screen_ = ScreenId::Settings;
            act.exitWifiSetup = true;
            break;
    }

    return act;
}

PendingActions ControllerState::onLongPress(uint32_t nowMs) {
    PendingActions act{};
    recordActivity(nowMs);

    if (settings_.buzzer != BuzzerMode::Off) {
        act.playModeBeep = true;
    }

    if (screen_ == ScreenId::WifiSetup) {
        screen_ = ScreenId::MasterVolume;
        act.exitWifiSetup = true;
    } else if (screen_ == ScreenId::Settings) {
        screen_ = ScreenId::MasterVolume;
    } else {
        focusedSettingsIdx_ = 0;
        screen_ = ScreenId::Settings;
    }
    return act;
}

PendingActions ControllerState::onDoubleTap(uint32_t nowMs) {
    PendingActions act{};
    recordActivity(nowMs);

    if (screen_ != ScreenId::MasterVolume) {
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
        masterVolume_ = clampInt(preMuteVolume_, 1, 100);
        masterDirty_ = false;
        act.sendMasterVol = true;
        act.masterVolToSend = masterVolume_;
        masterEchoGuardUntilMs_ = nowMs + kEchoGuardMs;
    }

    return act;
}

PendingActions ControllerState::onSwipeDown(uint32_t nowMs) {
    PendingActions act{};
    // Touch disabled on Settings and Presets (rotary wheel + press only)
    if (screen_ == ScreenId::Settings || screen_ == ScreenId::Presets) {
        return act;
    }
    recordActivity(nowMs);
    if (screen_ == ScreenId::MasterVolume || screen_ == ScreenId::SubVolume) {
        if (settings_.buzzer != BuzzerMode::Off) {
            act.playModeBeep = true;
        }
        focusedSettingsIdx_ = 0;
        screen_ = ScreenId::Settings;
        return act;
    }
    return act;
}

PendingActions ControllerState::onSettingsIconTap(uint32_t nowMs) {
    PendingActions act{};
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

void ControllerState::closeWifiSetup(uint32_t nowMs) {
    recordActivity(nowMs);
    if (screen_ == ScreenId::WifiSetup) {
        screen_ = ScreenId::MasterVolume;
    }
}

PendingActions ControllerState::tick(uint32_t nowMs) {
    PendingActions act{};

    // 1. Flush coalesced Master Volume after ~60ms
    if (masterDirty_ && elapsedSince(nowMs, masterDirtySinceMs_, kCoalesceDelayMs)) {
        masterDirty_ = false;
        act.sendMasterVol = true;
        act.masterVolToSend = muted_ ? 0 : masterVolume_;
        masterEchoGuardUntilMs_ = nowMs + kEchoGuardMs;
    }

    // 2. Flush coalesced Sub Volume after ~60ms
    if (subDirty_ && elapsedSince(nowMs, subDirtySinceMs_, kCoalesceDelayMs)) {
        subDirty_ = false;
        act.sendSubVol = true;
        act.subVolToSend = subVolume_;
        subEchoGuardUntilMs_ = nowMs + kEchoGuardMs;
    }

    // 3. Auto-return from Sub / Presets back to Master Volume
    if (settings_.autoReturnSec > 0 &&
        (screen_ == ScreenId::SubVolume || screen_ == ScreenId::Presets) &&
        elapsedSince(nowMs, lastActivityMs_, static_cast<uint32_t>(settings_.autoReturnSec) * 1000u)) {
        screen_ = ScreenId::MasterVolume;
    }

    // 4. Night-driving idle auto-dim (never dim while user is scanning the Wi-Fi QR code!)
    if (screen_ != ScreenId::WifiSetup && settings_.autoDimSec > 0 && !dimmed_ &&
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

    if (dsp_.masterVolume == 0 || mutedFlag) {
        muted_ = true;
    } else {
        muted_ = false;
        masterVolume_ = dsp_.masterVolume;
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
    dsp_.activePresetIndex = remote.activePresetIndex;
    dsp_.dspSwitching = remote.dspSwitching;
    dsp_.presets = remote.presets;
    dsp_.subAvailable = remote.subAvailable;
    applyRemoteSubVolume(remote.subVolume, remote.subMin, remote.subMax, nowMs);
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
            // Cycle: 5s -> 10s -> 15s -> 5s
            constexpr uint16_t kOpts[] = {5, 10, 15};
            size_t idx = 0;
            for (size_t i = 0; i < 3; ++i) {
                if (kOpts[i] == settings_.autoDimSec) { idx = i; break; }
            }
            settings_.autoDimSec = kOpts[(idx + 1) % 3];
            act.settingsChanged = true;
            break;
        }
        case SettingsItem::AutoReturn: {
            // Cycle: 5s -> 10s -> 5s
            settings_.autoReturnSec = (settings_.autoReturnSec == 5) ? 10 : 5;
            act.settingsChanged = true;
            break;
        }
        case SettingsItem::Presets:
        case SettingsItem::WifiSetup:
        case SettingsItem::DeviceInfo:
        case SettingsItem::Reboot:
        case SettingsItem::Back:
        case SettingsItem::Count:
            break;
    }
}

}  // namespace goldhorn
