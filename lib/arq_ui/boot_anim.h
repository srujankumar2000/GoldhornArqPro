#pragma once

#include <Arduino.h>
#include "amoled_qspi.h"

namespace goldhorn {

class BootRlePlayer {
public:
    static constexpr uint16_t kEqLoopStartFrame = 15;  // First frame of seamless EQ loop (top_diff == 0)

    bool start(AmoledQspiDisplay* display, uint32_t frameIntervalMs = 50, uint16_t startFrame = 0);

    // Plays 2.2s Audio Tunerz fade-in/hold/fade-out splash, then intro (0..14),
    // then seamlessly loops EQ frames (15..44) until `dspReady` is true.
    // Returns true while still showing boot/loading screen; returns false once dismissed.
    bool update(uint32_t nowMs, bool dspReady);
    void stop();

    bool isActive() const { return active_; }
    bool introFinished() const { return !inSplash_ && curFrame_ >= kEqLoopStartFrame; }
    bool isReadyToDismiss(bool dspReady) const { return active_ && dspReady && !inSplash_ && curFrame_ >= kEqLoopStartFrame; }
    const uint16_t* frameBuffer() const { return active_ ? frameBuf_ : nullptr; }
    uint16_t* takeFrameBuffer() {
        uint16_t* p = frameBuf_;
        frameBuf_ = nullptr;
        return p;
    }

private:
    void decodeAndDrawFrame(uint16_t frameIdx, bool eqStripOnly);
    void drawSplashFrame(uint8_t alpha);

    AmoledQspiDisplay* gfx_ = nullptr;
    uint16_t* frameBuf_ = nullptr;
    uint16_t* rleBuf_ = nullptr;
    bool active_ = false;
    bool inSplash_ = false;
    uint32_t splashStartMs_ = 0;
    uint8_t lastSplashAlpha_ = 0;
    uint16_t curFrame_ = 0;
    uint32_t frameIntervalMs_ = 50;
    uint32_t lastFrameMs_ = 0;
};

}  // namespace goldhorn
