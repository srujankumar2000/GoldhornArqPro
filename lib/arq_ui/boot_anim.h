#pragma once

#include <Arduino.h>
#include <Arduino_GFX_Library.h>

namespace goldhorn {

class BootRlePlayer {
public:
    static constexpr uint16_t kEqLoopStartFrame = 27;  // First peak of seamless EQ cycle (top_diff == 0)

    bool start(Arduino_GFX* display, uint32_t frameIntervalMs = 68, uint16_t startFrame = 0);

    // Keeps playing intro (0..26), then seamlessly loops EQ frames (27..44) until `dspReady` is true.
    // Returns true while still showing boot/loading screen; returns false once dismissed.
    bool update(uint32_t nowMs, bool dspReady);
    void stop();

    bool isActive() const { return active_; }
    bool introFinished() const { return curFrame_ >= kEqLoopStartFrame; }
    const uint16_t* frameBuffer() const { return active_ ? frameBuf_ : nullptr; }

private:
    void decodeAndDrawFrame(uint16_t frameIdx, bool eqStripOnly);

    Arduino_GFX* gfx_ = nullptr;
    uint16_t* frameBuf_ = nullptr;
    uint16_t* rleBuf_ = nullptr;
    bool active_ = false;
    uint16_t curFrame_ = 0;
    uint32_t frameIntervalMs_ = 68;
    uint32_t lastFrameMs_ = 0;
};

}  // namespace goldhorn
