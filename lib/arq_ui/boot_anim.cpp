#include "boot_anim.h"

#include <esp_heap_caps.h>
#include <rom/miniz.h>
#include <algorithm>
#include <cstring>

extern "C" {
extern const uint16_t kBootRleFrameCount;
extern const uint16_t kBootRleWidth;
extern const uint16_t kBootRleHeight;
extern const uint32_t kBootRleUncompressedWords;
extern const uint32_t kBootRleCompressedSize;
extern const uint32_t kBootRleOffsets[];
extern const uint32_t kBootRleLengths[];
extern const uint8_t kBootRleCompressed[];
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

    const size_t rleBytes = static_cast<size_t>(kBootRleUncompressedWords) * sizeof(uint16_t);
    rleBuf_ = static_cast<uint16_t*>(heap_caps_malloc(rleBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!rleBuf_) {
        Serial.println("[BOOT] ERROR: PSRAM RLE stream buffer alloc failed");
        stop();
        return false;
    }

    // Allocate tinfl_decompressor (~11 KB) in PSRAM so we don't blow loopTask's 8 KB stack
    auto* decomp = static_cast<tinfl_decompressor*>(
        heap_caps_malloc(sizeof(tinfl_decompressor), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!decomp) {
        Serial.println("[BOOT] ERROR: PSRAM tinfl_decompressor alloc failed");
        stop();
        return false;
    }

    const uint32_t t0 = millis();
    tinfl_init(decomp);
    size_t inBytes = kBootRleCompressedSize;
    size_t outBytes = rleBytes;
    const tinfl_status status = tinfl_decompress(
        decomp,
        kBootRleCompressed, &inBytes,
        reinterpret_cast<uint8_t*>(rleBuf_), reinterpret_cast<uint8_t*>(rleBuf_), &outBytes,
        TINFL_FLAG_USING_NON_WRAPPING_OUTPUT_BUF);
    free(decomp);

    if (status != TINFL_STATUS_DONE || outBytes != rleBytes) {
        Serial.printf("[BOOT] ERROR: DEFLATE inflate failed (st=%d, %u != %u)\n",
                      static_cast<int>(status),
                      static_cast<unsigned>(outBytes), static_cast<unsigned>(rleBytes));
        stop();
        return false;
    }

    gfx_ = display;
    frameIntervalMs_ = frameIntervalMs;
    // Keyframes are at 0 and kEqLoopStartFrame (27); clamp any other startFrame to 0
    const uint16_t first = (startFrame == kEqLoopStartFrame && startFrame < kBootRleFrameCount)
                               ? kEqLoopStartFrame
                               : 0;
    curFrame_ = first;
    active_ = true;

    // Draw full first frame so logo + EQ cleanly paint over any previous screen
    decodeAndDrawFrame(first, false);
    curFrame_ = first + 1;
    if (curFrame_ >= kBootRleFrameCount) {
        curFrame_ = kEqLoopStartFrame;
    }
    lastFrameMs_ = millis();
    Serial.printf("[BOOT] Sonic Reactor inflated (%u KB -> %u KB in %lu ms), frame %u (EQ loop %u..%u)\n",
                  static_cast<unsigned>(kBootRleCompressedSize / 1024U),
                  static_cast<unsigned>(rleBytes / 1024U),
                  static_cast<unsigned long>(millis() - t0),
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
    if (rleBuf_) {
        free(rleBuf_);
        rleBuf_ = nullptr;
    }
    if (frameBuf_) {
        free(frameBuf_);
        frameBuf_ = nullptr;
    }
    gfx_ = nullptr;
}

void BootRlePlayer::decodeAndDrawFrame(uint16_t frameIdx, bool eqStripOnly) {
    if (!gfx_ || !frameBuf_ || !rleBuf_ || frameIdx >= kBootRleFrameCount) return;

    const uint32_t off = kBootRleOffsets[frameIdx];
    const uint32_t len = kBootRleLengths[frameIdx];
    const uint16_t* src = rleBuf_ + off;
    const uint16_t* end = src + len;

    const size_t totalPx = static_cast<size_t>(kBootRleWidth) * static_cast<size_t>(kBootRleHeight);
    uint16_t* dst = frameBuf_;
    uint16_t* dstEnd = frameBuf_ + totalPx;

    while (src < end && dst < dstEnd) {
        const uint16_t ctrl = *src++;
        if (ctrl & 0x8000U) {
            // Repeat run (1..32767)
            if (src >= end) break;
            const uint32_t count = ctrl & 0x7FFFU;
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
        } else if (ctrl & 0x4000U) {
            // Skip unchanged pixels from previous frame (1..16383)
            const uint32_t count = ctrl & 0x3FFFU;
            const size_t n = std::min<size_t>(count, static_cast<size_t>(dstEnd - dst));
            dst += n;
        } else {
            // Literal run (1..16383)
            const uint32_t count = ctrl & 0x3FFFU;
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
