#include "boot_anim.h"

#include <esp_heap_caps.h>
#include <lvgl.h>
#include <rom/miniz.h>
#include <algorithm>
#include <cstring>

LV_IMG_DECLARE(arq_img_audiotunerz_boot);

namespace {

inline uint16_t scaleRgb565(uint16_t px, uint8_t alpha) {
    if (px == 0 || alpha == 0) return 0;
    if (alpha == 255) return px;
    const uint32_t a = static_cast<uint32_t>(alpha) + 1U;
    const uint32_t r = (((px >> 11) & 0x1FU) * a) >> 8;
    const uint32_t g = (((px >> 5) & 0x3FU) * a) >> 8;
    const uint32_t b = ((px & 0x1FU) * a) >> 8;
    return static_cast<uint16_t>((r << 11) | (g << 5) | b);
}

inline uint8_t smoothstepAlpha(uint32_t elapsed, uint32_t dur) {
    if (elapsed >= dur) return 255;
    const float t = static_cast<float>(elapsed) / static_cast<float>(dur);
    const float s = t * t * (3.0f - 2.0f * t);
    return static_cast<uint8_t>(s * 255.0f + 0.5f);
}

}  // namespace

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

bool BootRlePlayer::start(AmoledQspiDisplay* display, uint32_t frameIntervalMs, uint16_t startFrame) {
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
    const uint16_t first = (startFrame == kEqLoopStartFrame && startFrame < kBootRleFrameCount)
                               ? kEqLoopStartFrame
                               : 0;
    curFrame_ = first;
    active_ = true;

    if (first == 0) {
        // Cold boot: clear to pitch-black and start 60fps Audio Tunerz fade-in / hold / fade-out splash
        memset(frameBuf_, 0, totalPx * sizeof(uint16_t));
        gfx_->draw16bitRGBBitmap(0, 0, frameBuf_, kBootRleWidth, kBootRleHeight);
        inSplash_ = true;
        splashStartMs_ = millis();
        lastSplashAlpha_ = 0;
        lastFrameMs_ = splashStartMs_;
    } else {
        // Reconnect overlay: jump straight into seamless EQ loop
        inSplash_ = false;
        decodeAndDrawFrame(first, false);
        curFrame_ = first + 1;
        if (curFrame_ >= kBootRleFrameCount) {
            curFrame_ = kEqLoopStartFrame;
        }
        lastFrameMs_ = millis();
    }
    Serial.printf("[BOOT] Sonic Reactor inflated (%u KB -> %u KB in %lu ms), frame %u (EQ loop %u..%u)\n",
                  static_cast<unsigned>(kBootRleCompressedSize / 1024U),
                  static_cast<unsigned>(rleBytes / 1024U),
                  static_cast<unsigned long>(millis() - t0),
                  static_cast<unsigned>(first),
                  static_cast<unsigned>(kEqLoopStartFrame),
                  static_cast<unsigned>(kBootRleFrameCount - 1));
    return true;
}

void BootRlePlayer::drawSplashFrame(uint8_t alpha) {
    if (!gfx_ || !frameBuf_ || !arq_img_audiotunerz_boot.data) return;
    const uint16_t logoW = arq_img_audiotunerz_boot.header.w;
    const uint16_t logoH = arq_img_audiotunerz_boot.header.h;
    const uint16_t x0 = (kBootRleWidth - logoW) / 2;
    const uint16_t y0 = (kBootRleHeight - logoH) / 2;
    const size_t count = static_cast<size_t>(logoW) * static_cast<size_t>(logoH);
    const auto* srcPx = reinterpret_cast<const uint16_t*>(arq_img_audiotunerz_boot.data);

    if (alpha == 0) {
        memset(frameBuf_, 0, count * sizeof(uint16_t));
    } else if (alpha == 255) {
        memcpy(frameBuf_, srcPx, count * sizeof(uint16_t));
    } else {
        for (size_t i = 0; i < count; ++i) {
            frameBuf_[i] = scaleRgb565(srcPx[i], alpha);
        }
    }
    gfx_->draw16bitRGBBitmap(static_cast<int16_t>(x0), static_cast<int16_t>(y0),
                             frameBuf_, static_cast<int16_t>(logoW), static_cast<int16_t>(logoH));
}

bool BootRlePlayer::update(uint32_t nowMs, bool dspReady) {
    if (!active_) return false;

    if (inSplash_) {
        static constexpr uint32_t kFadeInMs  = 500;
        static constexpr uint32_t kHoldEndMs = 2700;
        static constexpr uint32_t kTotalMs   = 3200;

        const uint32_t elapsed = static_cast<uint32_t>(nowMs - splashStartMs_);
        if (elapsed >= kTotalMs) {
            if (lastSplashAlpha_ != 0) {
                lastSplashAlpha_ = 0;
                drawSplashFrame(0);
            }
            inSplash_ = false;
            decodeAndDrawFrame(0, false);
            curFrame_ = 1;
            lastFrameMs_ = nowMs;
            return true;
        }
        if (static_cast<uint32_t>(nowMs - lastFrameMs_) >= 16) {
            lastFrameMs_ = nowMs;
            uint8_t alpha = 255;
            if (elapsed < kFadeInMs) {
                alpha = smoothstepAlpha(elapsed, kFadeInMs);
            } else if (elapsed >= kHoldEndMs) {
                alpha = static_cast<uint8_t>(255U - smoothstepAlpha(elapsed - kHoldEndMs, kTotalMs - kHoldEndMs));
            }
            if (alpha != lastSplashAlpha_) {
                lastSplashAlpha_ = alpha;
                drawSplashFrame(alpha);
            }
        }
        return true;
    }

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
            curFrame_ = (kEqLoopStartFrame < kBootRleFrameCount) ? kEqLoopStartFrame : 0;
        }
    }

    return true;
}

void BootRlePlayer::stop() {
    active_ = false;
    inSplash_ = false;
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
            const uint32_t count = ctrl & 0x3FFFU;
            const size_t n = std::min<size_t>(count, static_cast<size_t>(dstEnd - dst));
            dst += n;
        } else {
            const size_t avail = static_cast<size_t>(end - src);
            const size_t n = std::min<size_t>(ctrl, std::min<size_t>(avail, static_cast<size_t>(dstEnd - dst)));
            memcpy(dst, src, n * sizeof(uint16_t));
            src += n;
            dst += n;
        }
    }

    if (eqStripOnly && kBootRleHeight >= 230) {
        static constexpr int16_t kEqY = 230;
        const int16_t eqH = static_cast<int16_t>(kBootRleHeight - kEqY);
        gfx_->draw16bitRGBBitmap(0, kEqY, frameBuf_ + static_cast<size_t>(kEqY) * kBootRleWidth, kBootRleWidth, eqH);
    } else {
        gfx_->draw16bitRGBBitmap(0, 0, frameBuf_, kBootRleWidth, kBootRleHeight);
    }
}

}  // namespace goldhorn
