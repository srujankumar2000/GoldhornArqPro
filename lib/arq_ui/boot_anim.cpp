#include "boot_anim.h"

#include <esp_heap_caps.h>
#include <cstring>

extern "C" {
extern const uint16_t kBootRleFrameCount;
extern const uint16_t kBootRleWidth;
extern const uint16_t kBootRleHeight;
extern const uint32_t kBootRleOffsets[];
extern const uint32_t kBootRleLengths[];
extern const uint16_t kBootRleData[];
}

namespace goldhorn {

bool BootRlePlayer::start(Arduino_GFX* display, uint32_t frameIntervalMs, uint16_t startFrame) {
    stop();
    if (!display || kBootRleFrameCount == 0) return false;

    const size_t totalPx = static_cast<size_t>(kBootRleWidth) * static_cast<size_t>(kBootRleHeight);
    frameBuf_ = static_cast<uint16_t*>(heap_caps_malloc(totalPx * sizeof(uint16_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!frameBuf_) {
        Serial.println("[BOOT] ERROR: PSRAM frame buffer alloc failed");
        return false;
    }

    gfx_ = display;
    frameIntervalMs_ = frameIntervalMs;
    const uint16_t first = (startFrame < kBootRleFrameCount) ? startFrame : 0;
    curFrame_ = first;
    active_ = true;

    // Draw full first frame so logo + EQ cleanly paint over any previous screen
    decodeAndDrawFrame(first, false);
    curFrame_ = first + 1;
    if (curFrame_ >= kBootRleFrameCount) {
        curFrame_ = kEqLoopStartFrame;
    }
    lastFrameMs_ = millis();
    Serial.printf("[BOOT] Sonic Reactor started at frame %u (EQ loop %u..%u until DSP ready)\n",
                  static_cast<unsigned>(first),
                  static_cast<unsigned>(kEqLoopStartFrame),
                  static_cast<unsigned>(kBootRleFrameCount - 1));
    return true;
}

bool BootRlePlayer::update(uint32_t nowMs, bool dspReady) {
    if (!active_) return false;

    // Once intro finishes AND Goldhorn DSP is connected (:6600 + :3331), hand off cleanly to Master Volume!
    if (dspReady && curFrame_ >= kEqLoopStartFrame) {
        Serial.println("[BOOT] DSP connected -> entering Master Volume screen");
        stop();
        return false;
    }

    if (static_cast<uint32_t>(nowMs - lastFrameMs_) >= frameIntervalMs_) {
        lastFrameMs_ = nowMs;

        const bool inEqLoop = (curFrame_ >= kEqLoopStartFrame);
        decodeAndDrawFrame(curFrame_, inEqLoop);

        ++curFrame_;
        if (curFrame_ >= kBootRleFrameCount) {
            if (dspReady) {
                stop();
                return false;
            }
            // Seamless infinite loop over the glowing EQ cycle (frames 27..44) until DSP connects
            curFrame_ = (kEqLoopStartFrame < kBootRleFrameCount) ? kEqLoopStartFrame : 0;
        }
    }

    return true;
}

void BootRlePlayer::stop() {
    active_ = false;
    if (frameBuf_) {
        free(frameBuf_);
        frameBuf_ = nullptr;
    }
    gfx_ = nullptr;
}

void BootRlePlayer::decodeAndDrawFrame(uint16_t frameIdx, bool eqStripOnly) {
    if (!gfx_ || !frameBuf_ || frameIdx >= kBootRleFrameCount) return;

    const uint32_t off = kBootRleOffsets[frameIdx];
    const uint32_t len = kBootRleLengths[frameIdx];
    const uint16_t* src = kBootRleData + off;
    const uint16_t* end = src + len;

    const size_t totalPx = static_cast<size_t>(kBootRleWidth) * static_cast<size_t>(kBootRleHeight);
    uint16_t* dst = frameBuf_;
    uint16_t* dstEnd = frameBuf_ + totalPx;

    while (src < end && dst < dstEnd) {
        const uint16_t ctrl = *src++;
        const uint32_t count = ctrl & 0x7FFFU;
        if (ctrl & 0x8000U) {
            if (src >= end) break;
            const uint16_t pixel = *src++;
            const size_t n = std::min<size_t>(count, static_cast<size_t>(dstEnd - dst));
            if (pixel == 0) {
                memset(dst, 0, n * sizeof(uint16_t));
                dst += n;
            } else {
                for (size_t i = 0; i < n; ++i) {
                    *dst++ = pixel;
                }
            }
        } else {
            const size_t avail = static_cast<size_t>(end - src);
            const size_t n = std::min<size_t>(std::min<size_t>(count, avail), static_cast<size_t>(dstEnd - dst));
            memcpy(dst, src, n * sizeof(uint16_t));
            src += n;
            dst += n;
        }
    }

    // During EQ loop (frames 27..44), top logo pixels never change -> blit only EQ band (y=290..356) for ultra-fast 1.2ms QSPI!
    if (eqStripOnly) {
        constexpr int16_t kEqY = 290;  // Even start Y for CO5300
        constexpr int16_t kEqH = 66;   // Even height covering entire EQ glow
        gfx_->draw16bitRGBBitmap(0, kEqY, frameBuf_ + (kEqY * kBootRleWidth), kBootRleWidth, kEqH);
    } else {
        gfx_->draw16bitRGBBitmap(0, 0, frameBuf_, kBootRleWidth, kBootRleHeight);
    }
}

}  // namespace goldhorn
