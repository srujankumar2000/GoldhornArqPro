#include "controller_state.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace goldhorn {

bool parseBleMediaPayload(const std::string& raw, MediaTrackInfo& out) {
    if (raw.empty()) return false;
    const size_t p1 = raw.find('|');
    if (p1 == std::string::npos) return false;
    const size_t p2 = raw.find('|', p1 + 1);

    const std::string stStr = trimLine(raw.substr(0, p1));
    if (stStr.empty()) return false;
    const char c = stStr[0];
    if (c == '1') {
        out.playback = MediaPlaybackState::Playing;
    } else if (c == '2') {
        out.playback = MediaPlaybackState::Paused;
    } else if (c == '0') {
        out.playback = MediaPlaybackState::Idle;
    } else {
        return false;
    }

    if (p2 == std::string::npos) {
        out.title = trimLine(raw.substr(p1 + 1));
        out.artist.clear();
    } else {
        out.title = trimLine(raw.substr(p1 + 1, p2 - p1 - 1));
        out.artist = trimLine(raw.substr(p2 + 1));
    }
    out.hasMetadata = (!out.title.empty() || !out.artist.empty());
    out.hasLiveState = true;
    return true;
}

uint8_t ControllerSettings::activeBrightnessByte() const {
    switch (brightness) {
        case BrightnessPreset::Low:    return 65;
        case BrightnessPreset::Medium: return 155;
        case BrightnessPreset::High:
        default:                       return 255;
    }
}

void RotaryAccelerator::reset() {
    lastDetentMs_ = 0;
    lastDir_ = 0;
    streak_ = 0;
    initialized_ = false;
}

int32_t RotaryAccelerator::scaleMasterVolume(int32_t rawDetents, uint32_t nowMs) {
    if (rawDetents == 0) return 0;

    const int8_t dir = (rawDetents > 0) ? 1 : -1;
    const int32_t mag = std::abs(rawDetents);

    if (!initialized_) {
        initialized_ = true;
        lastDetentMs_ = nowMs;
        lastDir_ = dir;
        streak_ = 0;
        return rawDetents;
    }

    const uint32_t dtTotal = static_cast<uint32_t>(nowMs - lastDetentMs_);
    lastDetentMs_ = nowMs;

    // Pause (>180ms) or direction reversal resets momentum immediately for pinpoint +/-1 step control
    if (dir != lastDir_ || dtTotal > 180u) {
        lastDir_ = dir;
        streak_ = 0;
        return rawDetents;
    }

    const uint32_t dtPerDetent = dtTotal / static_cast<uint32_t>(mag);
    if (dtPerDetent >= 140u) {
        streak_ = 0;
        return rawDetents;
    }

    const uint32_t nextStreak = static_cast<uint32_t>(streak_) + static_cast<uint32_t>(mag);
    streak_ = static_cast<uint8_t>(std::min<uint32_t>(nextStreak, 10u));

    // Normalized angular velocity (0.0 at 140ms -> 1.0 at <=25ms) + streak momentum
    const float v = std::max(0.0f, std::min(1.0f, (140.0f - static_cast<float>(dtPerDetent)) / 115.0f));
    const float s = static_cast<float>(streak_) / 10.0f;
    const float u = std::max(0.0f, std::min(1.0f, v * 0.72f + s * 0.28f));

    // Asymmetric exponential curve tuned for Goldhorn's native 0..60 step scale:
    // - Volume DOWN: exp(1.7918 * u) -> 1x..6x for rapid car-safe quiet-down
    // - Volume UP:   exp(1.3863 * u) -> 1x..4x for smooth, ear-safe ramp-up
    const float kExp = (dir < 0) ? 1.791759f : 1.386294f;
    const int32_t maxMult = (dir < 0) ? 6 : 4;
    const int32_t mult = std::max<int32_t>(1, std::min<int32_t>(maxMult, static_cast<int32_t>(std::lround(std::exp(kExp * u)))));
    return rawDetents * mult;
}

}  // namespace goldhorn
