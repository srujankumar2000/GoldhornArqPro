#include "arq_ui.h"
#include "arq_ui_theme.h"

#include <esp_heap_caps.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include "app_config.h"
#include "boot_anim.h"
#include "pin_config.h"

namespace goldhorn {

using namespace ui;

namespace {

// 390 x 32 x 2 = ~25 KB per buffer (fits cleanly in fast internal DMA SRAM for 60fps QSPI)
constexpr uint16_t kBufLines = 32;

AmoledQspiDisplay* gFlushGfx = nullptr;
uint16_t* gCaptureBuf = nullptr;
bool gBenchActive = false;
uint32_t gBenchFlushUs = 0;
uint32_t gBenchDirtyPx = 0;
uint32_t gBenchFlushCalls = 0;

uint32_t crc32Update(uint32_t crc, const uint8_t* data, size_t len) {
    crc = ~crc;
    for (size_t i = 0; i < len; ++i) {
        crc ^= data[i];
        for (int b = 0; b < 8; ++b) {
            crc = (crc >> 1) ^ (0xEDB88320u & (-(crc & 1u)));
        }
    }
    return ~crc;
}

bool streamRgb565Frame(Stream& out, const uint16_t* pixels) {
    constexpr size_t kTotalBytes = static_cast<size_t>(LCD_WIDTH) * static_cast<size_t>(LCD_HEIGHT) * sizeof(uint16_t);
    const uint8_t* raw = reinterpret_cast<const uint8_t*>(pixels);
    const uint32_t crc = crc32Update(0, raw, kTotalBytes);

    out.printf("\nARQSHOT %u %u %u\n",
               static_cast<unsigned>(LCD_WIDTH),
               static_cast<unsigned>(LCD_HEIGHT),
               static_cast<unsigned>(kTotalBytes));
    out.flush();

    size_t sent = 0;
    uint32_t lastProgressMs = millis();
    while (sent < kTotalBytes) {
        const size_t chunk = std::min<size_t>(512, kTotalBytes - sent);
        const size_t n = out.write(raw + sent, chunk);
        if (n > 0) {
            sent += n;
            lastProgressMs = millis();
        } else {
            if (static_cast<uint32_t>(millis() - lastProgressMs) > 5000) return false;
            delay(1);
        }
        if ((sent & 0x3FFFU) == 0) yield();
    }
    out.printf("\nARQSHOT_END %08lX\n", static_cast<unsigned long>(crc));
    out.flush();
    return true;
}

void lvDispFlushCb(lv_disp_drv_t* drv, const lv_area_t* area, lv_color_t* color_p) {
    const uint32_t w = static_cast<uint32_t>(area->x2 - area->x1 + 1);
    const uint32_t h = static_cast<uint32_t>(area->y2 - area->y1 + 1);
    const uint16_t* src = reinterpret_cast<const uint16_t*>(color_p);
    if (gCaptureBuf) {
        for (uint32_t row = 0; row < h; ++row) {
            const int32_t dy = area->y1 + static_cast<int32_t>(row);
            if (dy < 0 || dy >= LCD_HEIGHT) continue;
            memcpy(gCaptureBuf + (dy * LCD_WIDTH) + area->x1, src + (row * w), w * sizeof(uint16_t));
        }
    } else if (gFlushGfx) {
        if (gBenchActive) {
            const uint32_t t0 = micros();
            gFlushGfx->draw16bitRGBBitmap(area->x1, area->y1, const_cast<uint16_t*>(src), w, h);
            gBenchFlushUs += static_cast<uint32_t>(micros() - t0);
            gBenchDirtyPx += w * h;
            ++gBenchFlushCalls;
        } else {
            gFlushGfx->draw16bitRGBBitmap(area->x1, area->y1, const_cast<uint16_t*>(src), w, h);
        }
    }
    lv_disp_flush_ready(drv);
}

void lvDispRounderCb(lv_disp_drv_t* /*drv*/, lv_area_t* area) {
    area->x1 = area->x1 & ~1;
    area->y1 = area->y1 & ~1;
    area->x2 = area->x2 | 1;
    area->y2 = area->y2 | 1;
    if (area->x2 >= LCD_WIDTH) area->x2 = LCD_WIDTH - 1;
    if (area->y2 >= LCD_HEIGHT) area->y2 = LCD_HEIGHT - 1;
}

void animSetX(void* obj, int32_t v) { lv_obj_set_x(static_cast<lv_obj_t*>(obj), static_cast<lv_coord_t>(v)); }
void animSetY(void* obj, int32_t v) { lv_obj_set_y(static_cast<lv_obj_t*>(obj), static_cast<lv_coord_t>(v)); }

void animSetMuteY(void* obj, int32_t v)  { lv_obj_align(static_cast<lv_obj_t*>(obj), LV_ALIGN_CENTER, 0, static_cast<lv_coord_t>(v)); }
void animSetValueY(void* obj, int32_t v) { lv_obj_align(static_cast<lv_obj_t*>(obj), LV_ALIGN_CENTER, 0, static_cast<lv_coord_t>(v)); }

}  // namespace

bool ArqUi::begin(AmoledQspiDisplay* display) {
    if (!display) return false;
    display_ = display;
    gFlushGfx = display;

    lv_init();

    const size_t pixels = static_cast<size_t>(LCD_WIDTH) * kBufLines;
    buf1_ = static_cast<lv_color_t*>(heap_caps_malloc(pixels * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    buf2_ = static_cast<lv_color_t*>(heap_caps_malloc(pixels * sizeof(lv_color_t), MALLOC_CAP_INTERNAL | MALLOC_CAP_DMA));
    if (!buf1_ || !buf2_) {
        Serial.println("[UI] WARN: Internal DMA alloc fallback to PSRAM");
        if (buf1_) free(buf1_);
        if (buf2_) free(buf2_);
        buf1_ = static_cast<lv_color_t*>(heap_caps_malloc(pixels * sizeof(lv_color_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        buf2_ = static_cast<lv_color_t*>(heap_caps_malloc(pixels * sizeof(lv_color_t), MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    }
    lv_disp_draw_buf_init(&drawBuf_, buf1_, buf2_, pixels);

    lv_disp_drv_init(&dispDrv_);
    dispDrv_.hor_res = LCD_WIDTH;
    dispDrv_.ver_res = LCD_HEIGHT;
    dispDrv_.flush_cb = lvDispFlushCb;
    dispDrv_.rounder_cb = lvDispRounderCb;
    dispDrv_.draw_buf = &drawBuf_;
    lv_disp_drv_register(&dispDrv_);

    buildRoot();
    buildGaugeLayer();
    buildPlayerLayer();
    buildPresetsLayer();
    buildSettingsLayer();
    buildWifiMenuLayer();
    buildBluetoothMenuLayer();
    buildAboutLayer();
    buildWifiSetupLayer();
    buildFirmwareUpdateLayer();
    buildOverlays();
    lv_obj_move_background(outerBezelRing_);

    lastArcTickMs_ = millis();
    Serial.println("[UI] Goldhorn ARQ PRO Motorsport UI initialized (390x390)");
    return true;
}

void ArqUi::startBootAnimation()    { bootPlayer_.start(display_, 50, 0); }
bool ArqUi::isBootAnimating() const { return bootPlayer_.isActive(); }
bool ArqUi::isBootIntroFinished() const { return !bootPlayer_.isActive() || bootPlayer_.introFinished(); }

void ArqUi::stopBootAnimation() {
    if (bootPlayer_.isActive()) {
        bootPlayer_.stop();
        suppressNextTransition_ = true;
        lv_obj_invalidate(scr_);
    }
}

bool ArqUi::isArcAnimating() const {
    return (lastScreen_ == ScreenId::MasterVolume || lastScreen_ == ScreenId::SubVolume ||
            lastScreen_ == ScreenId::Player) &&
           fabsf(arcTarget_ - arcCurrent_) >= 0.8f;
}

bool ArqUi::isTransitionAnimating() const {
    return slideActive_ || static_cast<int32_t>(transitionUntilMs_ - millis()) > 0;
}

bool ArqUi::consumeNeedsSync() {
    const bool v = needsSync_;
    needsSync_ = false;
    return v;
}

lv_obj_t* ArqUi::layerForScreen(ScreenId scr) const {
    switch (scr) {
        case ScreenId::MasterVolume:
        case ScreenId::SubVolume:     return gaugeLayer_;
        case ScreenId::Player:        return playerLayer_;
        case ScreenId::Presets:       return presetsLayer_;
        case ScreenId::Settings:      return settingsLayer_;
        case ScreenId::WifiMenu:      return wifiMenuLayer_;
        case ScreenId::BluetoothMenu: return btMenuLayer_;
        case ScreenId::About:          return aboutLayer_;
        case ScreenId::FirmwareUpdate: return fwUpdateLayer_;
        case ScreenId::WifiSetup:
        default:                       return wifiSetupLayer_;
    }
}

void ArqUi::cancelAllLayerAnims(lv_obj_t* keepVisibleA, lv_obj_t* keepVisibleB) {
    lv_obj_t* allLayers[9] = {
        gaugeLayer_, playerLayer_, presetsLayer_, settingsLayer_,
        wifiMenuLayer_, btMenuLayer_, aboutLayer_, wifiSetupLayer_,
        fwUpdateLayer_
    };
    for (lv_obj_t* l : allLayers) {
        if (!l) continue;
        lv_anim_del(l, animSetX);
        lv_anim_del(l, animSetY);
        lv_obj_set_pos(l, 0, 0);
        if (l == keepVisibleA || l == keepVisibleB) {
            lv_obj_clear_flag(l, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(l, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

bool ArqUi::captureLayerSnapshot(lv_obj_t* layer, uint16_t* dst, bool includeBezel) {
    if (!scr_ || !layer || !dst) return false;
    constexpr size_t kTotalBytes = static_cast<size_t>(LCD_WIDTH) * static_cast<size_t>(LCD_HEIGHT) * sizeof(uint16_t);

    cancelAllLayerAnims(layer, nullptr);
    const bool bezelWasHidden = outerBezelRing_ && lv_obj_has_flag(outerBezelRing_, LV_OBJ_FLAG_HIDDEN);
    if (outerBezelRing_) {
        if (includeBezel) {
            lv_obj_clear_flag(outerBezelRing_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_background(outerBezelRing_);
        } else {
            lv_obj_add_flag(outerBezelRing_, LV_OBJ_FLAG_HIDDEN);
        }
    }

    memset(dst, 0, kTotalBytes);
    gCaptureBuf = dst;
    lv_obj_invalidate(scr_);
    lv_refr_now(nullptr);
    gCaptureBuf = nullptr;

    if (outerBezelRing_) {
        if (bezelWasHidden) lv_obj_add_flag(outerBezelRing_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_clear_flag(outerBezelRing_, LV_OBJ_FLAG_HIDDEN);
    }
    return true;
}

void ArqUi::cancelSlideTransition(bool invalidateScreen) {
    slideActive_ = false;
    if (slideOutBuf_) {
        free(slideOutBuf_);
        slideOutBuf_ = nullptr;
    }
    if (slideInBuf_) {
        free(slideInBuf_);
        slideInBuf_ = nullptr;
    }
    slideDx_ = 0;
    slideDy_ = 0;
    slideCrossfade_ = false;
    if (invalidateScreen && scr_) {
        lv_obj_invalidate(scr_);
    }
}

void ArqUi::startSlideTransition(uint16_t* outBuf, lv_obj_t* incoming, lv_coord_t dx, lv_coord_t dy, uint16_t durationMs) {
    if (!display_ || !outBuf || !incoming || (dx == 0 && dy == 0)) {
        if (outBuf) free(outBuf);
        cancelAllLayerAnims(incoming, nullptr);
        if (scr_) lv_obj_invalidate(scr_);
        return;
    }

    constexpr size_t kTotalBytes = static_cast<size_t>(LCD_WIDTH) * static_cast<size_t>(LCD_HEIGHT) * sizeof(uint16_t);
    auto* inBuf = static_cast<uint16_t*>(heap_caps_malloc(kTotalBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!inBuf) {
        free(outBuf);
        cancelAllLayerAnims(incoming, nullptr);
        if (scr_) lv_obj_invalidate(scr_);
        return;
    }

    captureLayerSnapshot(incoming, inBuf, true);

    slideOutBuf_ = outBuf;
    slideInBuf_ = inBuf;
    slideDx_ = dx;
    slideDy_ = dy;
    slideCrossfade_ = false;
    slideDurMs_ = durationMs;
    slideStartMs_ = millis();
    slideActive_ = true;

    // Immediately render first animated step so transition starts with zero delay
    stepSlideTransition(slideStartMs_);
}

void ArqUi::startCrossfadeTransition(uint16_t* outBuf, lv_obj_t* incoming, uint16_t durationMs) {
    if (!display_ || !outBuf || !incoming) {
        if (outBuf) free(outBuf);
        cancelAllLayerAnims(incoming, nullptr);
        if (scr_) lv_obj_invalidate(scr_);
        return;
    }

    constexpr size_t kTotalBytes = static_cast<size_t>(LCD_WIDTH) * static_cast<size_t>(LCD_HEIGHT) * sizeof(uint16_t);
    auto* inBuf = static_cast<uint16_t*>(heap_caps_malloc(kTotalBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!inBuf) {
        free(outBuf);
        cancelAllLayerAnims(incoming, nullptr);
        if (scr_) lv_obj_invalidate(scr_);
        return;
    }

    captureLayerSnapshot(incoming, inBuf, true);

    slideOutBuf_ = outBuf;
    slideInBuf_ = inBuf;
    slideDx_ = 0;
    slideDy_ = 0;
    slideCrossfade_ = true;
    slideDurMs_ = durationMs;
    slideStartMs_ = millis();
    slideActive_ = true;

    stepSlideTransition(slideStartMs_);
}

bool ArqUi::stepSlideTransition(uint32_t now) {
    if (!slideActive_ || !display_ || !slideOutBuf_ || !slideInBuf_) {
        cancelSlideTransition(false);
        return false;
    }

    const uint32_t elapsed = now - slideStartMs_;
    const float t = (slideDurMs_ > 0) ? std::min(1.0f, static_cast<float>(elapsed) / static_cast<float>(slideDurMs_)) : 1.0f;
    // Silky automotive cubic ease-out: fast launch, velvety deceleration
    const float inv = 1.0f - t;
    const float eased = 1.0f - inv * inv * inv;

    if (t >= 1.0f) {
        display_->draw16bitRGBBitmap(0, 0, slideInBuf_, LCD_WIDTH, LCD_HEIGHT);
        cancelSlideTransition(false);
        // Clear pending LVGL dirty areas: slideInBuf_ is already pixel-identical to the active LVGL layer
        _lv_inv_area(lv_disp_get_default(), nullptr);
        return false;
    }

    if (slideCrossfade_ && buf1_) {
        // Silky 60fps RGB565 crossfade composited in 32-line internal DMA SRAM strips
        const float s = t * t * (3.0f - 2.0f * t);
        const uint32_t alpha = static_cast<uint32_t>(s * 256.0f + 0.5f);
        const uint32_t invA = 256U - alpha;
        uint16_t* strip = reinterpret_cast<uint16_t*>(buf1_);
        for (int32_t y0 = 0; y0 < LCD_HEIGHT; y0 += kBufLines) {
            const int32_t h = std::min<int32_t>(kBufLines, LCD_HEIGHT - y0);
            const int32_t count = h * LCD_WIDTH;
            const uint16_t* outPx = slideOutBuf_ + y0 * LCD_WIDTH;
            const uint16_t* inPx = slideInBuf_ + y0 * LCD_WIDTH;
            for (int32_t i = 0; i < count; ++i) {
                const uint16_t p0 = outPx[i];
                const uint16_t p1 = inPx[i];
                if (p0 == p1) {
                    strip[i] = p0;
                } else {
                    const uint32_t r = ((((p0 >> 11) & 0x1FU) * invA) + (((p1 >> 11) & 0x1FU) * alpha)) >> 8;
                    const uint32_t g = ((((p0 >> 5) & 0x3FU) * invA) + (((p1 >> 5) & 0x3FU) * alpha)) >> 8;
                    const uint32_t b = (((p0 & 0x1FU) * invA) + ((p1 & 0x1FU) * alpha)) >> 8;
                    strip[i] = static_cast<uint16_t>((r << 11) | (g << 5) | b);
                }
            }
            display_->draw16bitRGBBitmap(0, y0, strip, LCD_WIDTH, h);
        }
    } else if (slideDy_ != 0) {
        // Zero-copy vertical slide: two direct QSPI bursts (top strip + bottom strip)
        const int32_t shift = std::max<int32_t>(0, std::min<int32_t>(LCD_HEIGHT, static_cast<int32_t>(lroundf(eased * LCD_HEIGHT)) & ~1));
        if (slideDy_ > 0) {
            const int32_t hOut = LCD_HEIGHT - shift;
            if (hOut > 0) display_->draw16bitRGBBitmap(0, 0, slideOutBuf_ + shift * LCD_WIDTH, LCD_WIDTH, hOut);
            if (shift > 0) display_->draw16bitRGBBitmap(0, hOut, slideInBuf_, LCD_WIDTH, shift);
        } else {
            const int32_t hOut = LCD_HEIGHT - shift;
            if (shift > 0) display_->draw16bitRGBBitmap(0, 0, slideInBuf_ + (LCD_HEIGHT - shift) * LCD_WIDTH, LCD_WIDTH, shift);
            if (hOut > 0) display_->draw16bitRGBBitmap(0, shift, slideOutBuf_, LCD_WIDTH, hOut);
        }
    } else if (slideDx_ != 0 && buf1_) {
        // Horizontal slide composited in 32-line internal DMA SRAM strips (3x less PSRAM traffic -> ~55+ FPS!)
        const int32_t shift = std::max<int32_t>(0, std::min<int32_t>(LCD_WIDTH, static_cast<int32_t>(lroundf(eased * LCD_WIDTH)) & ~1));
        const int32_t rem = LCD_WIDTH - shift;
        uint16_t* strip = reinterpret_cast<uint16_t*>(buf1_);
        for (int32_t y0 = 0; y0 < LCD_HEIGHT; y0 += kBufLines) {
            const int32_t h = std::min<int32_t>(kBufLines, LCD_HEIGHT - y0);
            if (slideDx_ > 0) {
                for (int32_t r = 0; r < h; ++r) {
                    uint16_t* dstRow = strip + r * LCD_WIDTH;
                    const uint16_t* outRow = slideOutBuf_ + (y0 + r) * LCD_WIDTH;
                    const uint16_t* inRow = slideInBuf_ + (y0 + r) * LCD_WIDTH;
                    if (rem > 0) memcpy(dstRow, outRow + shift, static_cast<size_t>(rem) * sizeof(uint16_t));
                    if (shift > 0) memcpy(dstRow + rem, inRow, static_cast<size_t>(shift) * sizeof(uint16_t));
                }
            } else {
                for (int32_t r = 0; r < h; ++r) {
                    uint16_t* dstRow = strip + r * LCD_WIDTH;
                    const uint16_t* outRow = slideOutBuf_ + (y0 + r) * LCD_WIDTH;
                    const uint16_t* inRow = slideInBuf_ + (y0 + r) * LCD_WIDTH;
                    if (shift > 0) memcpy(dstRow, inRow + rem, static_cast<size_t>(shift) * sizeof(uint16_t));
                    if (rem > 0) memcpy(dstRow + shift, outRow, static_cast<size_t>(rem) * sizeof(uint16_t));
                }
            }
            display_->draw16bitRGBBitmap(0, y0, strip, LCD_WIDTH, h);
        }
    }

    return true;
}

void ArqUi::resetGaugeTextAnims() {
    if (valueBox_) {
        lv_anim_del(valueBox_, animSetValueY);
        lv_obj_align(valueBox_, LV_ALIGN_CENTER, 0, 5);
    }
    if (muteTextImg_) {
        lv_anim_del(muteTextImg_, animSetMuteY);
        lv_obj_align(muteTextImg_, LV_ALIGN_CENTER, 0, 6);
    }
}

void ArqUi::animateMutePop(bool muted) {
    constexpr uint16_t durMs = 220;
    lv_obj_t* target = muted ? muteTextImg_ : valueBox_;
    lv_anim_exec_xcb_t execCb = muted ? animSetMuteY : animSetValueY;
    const int32_t startY = muted ? -30 : 41;
    const int32_t endY = muted ? 6 : 5;

    lv_anim_del(target, execCb);
    execCb(target, startY);
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, target);
    lv_anim_set_exec_cb(&a, execCb);
    lv_anim_set_values(&a, startY, endY);
    lv_anim_set_time(&a, durMs);
    lv_anim_set_path_cb(&a, lv_anim_path_overshoot);
    lv_anim_start(&a);

    transitionUntilMs_ = millis() + durMs + 30;
}

void ArqUi::sync(const ControllerState& ctrl, const NetStatusView& net) {
    const ScreenId scr = ctrl.screen();

    // If the user interacted mid-slide, cancel the slide immediately so input feels instant
    if (slideActive_) {
        cancelSlideTransition(true);
    }

    lv_obj_t* pendingSlideIn = nullptr;
    uint16_t* pendingSlideOutBuf = nullptr;
    lv_coord_t pendingDx = 0;
    lv_coord_t pendingDy = 0;
    uint16_t pendingDurMs = 220;

    if (scr != lastScreen_) {
        const ScreenId prev = lastScreen_;
        const bool showGauge = (scr == ScreenId::MasterVolume || scr == ScreenId::SubVolume);
        const bool wasGauge = (prev == ScreenId::MasterVolume || prev == ScreenId::SubVolume);
        const bool animate = hasSyncedOnce_ && !bootPlayer_.isActive() && !suppressNextTransition_ && !reconnVisible_;
        hasSyncedOnce_ = true;
        suppressNextTransition_ = false;

        lastScreen_ = scr;
        lastGaugeVisualMode_ = -1;
        arcDrawnInt_ = -1;
        lastDisplayedVal_ = -999;
        lastPlayerHash_ = 0;
        lastPlayerVolStep_ = -1;
        playerVolHudActive_ = false;
        lastFocusedPresetPos_ = -1;
        lastFocusedSetting_ = -1;
        lastFocusedBtRow_ = -1;
        lastPresetsHash_ = 0;
        lastSettingsHash_ = 0;
        lastWifiMenuHash_ = 0;
        lastBtMenuHash_ = 0;
        lastWifiPortalClients_ = -1;
        lastFwUpdateHash_ = 0;

        if (!animate) {
            resetGaugeTextAnims();
            cancelAllLayerAnims(layerForScreen(scr), nullptr);
        } else if (showGauge && wasGauge) {
            cancelAllLayerAnims(gaugeLayer_, nullptr);
        } else {
            resetGaugeTextAnims();
            lv_obj_t* outLayer = layerForScreen(prev);
            lv_obj_t* inLayer = layerForScreen(scr);
            const bool isPrimaryIn = (showGauge || scr == ScreenId::Player);
            const bool isPrimaryOut = (wasGauge || prev == ScreenId::Player);

            if (isPrimaryIn && isPrimaryOut) {
                pendingDx = (scr == ScreenId::Player) ? LCD_WIDTH : -LCD_WIDTH;
                pendingDurMs = 210;
            } else if (isPrimaryIn && !isPrimaryOut) {
                pendingDy = -LCD_HEIGHT;
                pendingDurMs = 220;
            } else if (scr == ScreenId::Settings) {
                if (prev == ScreenId::Presets || prev == ScreenId::WifiMenu ||
                    prev == ScreenId::BluetoothMenu || prev == ScreenId::About ||
                    prev == ScreenId::WifiSetup || prev == ScreenId::FirmwareUpdate) {
                    pendingDx = -LCD_WIDTH;
                    pendingDurMs = 210;
                } else {
                    pendingDy = LCD_HEIGHT;
                    pendingDurMs = 220;
                }
            } else if (scr == ScreenId::WifiMenu && prev == ScreenId::WifiSetup) {
                pendingDx = -LCD_WIDTH;
                pendingDurMs = 210;
            } else if (scr == ScreenId::Presets || scr == ScreenId::WifiMenu ||
                       scr == ScreenId::BluetoothMenu || scr == ScreenId::About ||
                       scr == ScreenId::WifiSetup || scr == ScreenId::FirmwareUpdate) {
                pendingDx = LCD_WIDTH;
                pendingDurMs = 210;
            }

            if ((pendingDx != 0 || pendingDy != 0) && outLayer && inLayer && outLayer != inLayer) {
                constexpr size_t kTotalBytes =
                    static_cast<size_t>(LCD_WIDTH) * static_cast<size_t>(LCD_HEIGHT) * sizeof(uint16_t);
                pendingSlideOutBuf = static_cast<uint16_t*>(
                    heap_caps_malloc(kTotalBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
                if (pendingSlideOutBuf && captureLayerSnapshot(outLayer, pendingSlideOutBuf, false)) {
                    pendingSlideIn = inLayer;
                } else {
                    if (pendingSlideOutBuf) free(pendingSlideOutBuf);
                    pendingSlideOutBuf = nullptr;
                    cancelAllLayerAnims(inLayer, nullptr);
                }
            } else {
                cancelAllLayerAnims(inLayer, nullptr);
            }
        }
    }

    switch (scr) {
        case ScreenId::MasterVolume:
        case ScreenId::SubVolume:
            updateGauge(ctrl);
            break;
        case ScreenId::Player:        updatePlayer(ctrl); break;
        case ScreenId::Presets:       updatePresets(ctrl); break;
        case ScreenId::Settings:      updateSettings(ctrl, net); break;
        case ScreenId::WifiMenu:      updateWifiMenu(ctrl, net); break;
        case ScreenId::BluetoothMenu: updateBluetoothMenu(ctrl, net); break;
        case ScreenId::About:          updateAbout(ctrl, net); break;
        case ScreenId::WifiSetup:      updateWifiSetup(net); break;
        case ScreenId::FirmwareUpdate: updateFirmwareUpdate(net); break;
    }

    // Update global overlays (e.g. hide presetHaloArc_) BEFORE capturing slide-in snapshot
    // so a completed loading halo never gets baked into the incoming Home/Settings frame!
    updateOverlays(ctrl, net);

    // Ensure incoming gauge/player arc & needle are already positioned before taking slide-in snapshot
    if (pendingSlideIn && pendingSlideOutBuf) {
        if (scr == ScreenId::MasterVolume || scr == ScreenId::SubVolume) {
            arcCurrent_ = arcTarget_;
            arcDrawnInt_ = static_cast<int32_t>(lroundf(arcCurrent_));
            lv_arc_set_value(arc_, static_cast<int16_t>(arcDrawnInt_));
            updateNeedleGeometry(needleLine_, needlePts_, arcCurrent_, needleShouldShow_);
        } else if (scr == ScreenId::Player) {
            arcCurrent_ = arcTarget_;
            arcDrawnInt_ = static_cast<int32_t>(lroundf(arcCurrent_));
            lv_arc_set_value(playerArc_, static_cast<int16_t>(arcDrawnInt_));
            updateNeedleGeometry(playerNeedleLine_, playerNeedlePts_, arcCurrent_, needleShouldShow_);
        }
        startSlideTransition(pendingSlideOutBuf, pendingSlideIn, pendingDx, pendingDy, pendingDurMs);
    }
}

UiTapResult ArqUi::hitTestTap(int16_t x, int16_t y, const ControllerState& ctrl) const {
    UiTapResult res{};
    const ScreenId scr = ctrl.screen();

    if (scr == ScreenId::MasterVolume || scr == ScreenId::SubVolume) {
        if (y >= 304 && x >= 90 && x <= 300) res.action = UiTapAction::OpenSettings;
        return res;
    }

    if (scr == ScreenId::Player) {
        if (y >= 304 && x >= 90 && x <= 300) {
            res.action = UiTapAction::OpenSettings;
            return res;
        }
        if (y >= 134 && y <= 290) {
            if (x <= 116) res.action = UiTapAction::MediaPrev;
            else if (x >= 274) res.action = UiTapAction::MediaNext;
            else res.action = UiTapAction::MediaPlayPause;
        }
    }
    return res;
}

void ArqUi::loop(bool dspReady) {
    const uint32_t now = millis();

    if (bootPlayer_.isActive()) {
        if (bootPlayer_.isReadyToDismiss(dspReady)) {
            uint16_t* bootSnap = bootPlayer_.takeFrameBuffer();
            bootPlayer_.stop();
            if (bootSnap && !reconnVisible_) {
                lv_obj_t* activeL = layerForScreen(lastScreen_);
                startCrossfadeTransition(bootSnap, activeL ? activeL : gaugeLayer_, 420);
            } else {
                if (bootSnap) free(bootSnap);
                lv_obj_invalidate(scr_);
                lv_timer_handler();
            }
        } else if (!bootPlayer_.update(now, dspReady)) {
            lv_obj_invalidate(scr_);
            lv_timer_handler();
        }
        return;
    }

    if (reconnVisible_) {
        if (slideActive_) cancelSlideTransition(true);
        if (static_cast<uint32_t>(now - lastReconnTickMs_) >= 33) {
            lastReconnTickMs_ = now;
            reconnAngle_ = static_cast<uint16_t>((reconnAngle_ + 10) % 360);
            if (reconnArc_) lv_arc_set_rotation(reconnArc_, reconnAngle_);
        }
        lv_timer_handler();
        return;
    }

    if (slideActive_) {
        stepSlideTransition(now);
        return;
    }

    if (lastPresetSwitching_ && static_cast<uint32_t>(now - lastHaloTickMs_) >= 25) {
        lastHaloTickMs_ = now;
        presetHaloAngle_ = static_cast<uint16_t>((presetHaloAngle_ + 13) % 360);
        if (presetHaloArc_) lv_arc_set_rotation(presetHaloArc_, presetHaloAngle_);
    }

    if (playerVolHudActive_ && static_cast<int32_t>(now - playerVolHudUntilMs_) >= 0) {
        playerVolHudActive_ = false;
        needsSync_ = true;
    }

    if (playerFlashBtn_ >= 0 && static_cast<int32_t>(now - playerFlashUntilMs_) >= 0) {
        if (playerFlashBtn_ == 0 && playerPrevBtn_) {
            lv_obj_set_style_border_color(playerPrevBtn_, lv_color_hex(0x323744), 0);
            lv_obj_set_style_border_width(playerPrevBtn_, 1, 0);
        } else if (playerFlashBtn_ == 1 && playerPlayBtn_) {
            lv_obj_set_style_border_color(playerPlayBtn_, lv_color_hex(kColRaceRed), 0);
            lv_obj_set_style_border_width(playerPlayBtn_, 3, 0);
        } else if (playerFlashBtn_ == 2 && playerNextBtn_) {
            lv_obj_set_style_border_color(playerNextBtn_, lv_color_hex(0x323744), 0);
            lv_obj_set_style_border_width(playerNextBtn_, 1, 0);
        }
        playerFlashBtn_ = -1;
    }

    // 60fps spring damper phase-locked to LVGL's refresh timer (1:1 step per display frame -> zero beat judder)
    lv_timer_t* refrTimer = _lv_disp_get_refr_timer(nullptr);
    const uint32_t dtMs = now - lastArcTickMs_;
    const bool refrDue = refrTimer
                             ? (static_cast<uint32_t>(now - refrTimer->last_run) >= refrTimer->period)
                             : (dtMs >= 16);
    if (refrDue && dtMs > 0) {
        lastArcTickMs_ = now;
        const float dt = std::min(0.05f, static_cast<float>(dtMs) * 0.001f);
        const float diff = arcTarget_ - arcCurrent_;
        if (fabsf(diff) < 0.8f) {
            arcCurrent_ = arcTarget_;
        } else {
            // Velocity-capped spring: keeps single-frame arc dirty bounding boxes compact during rapid back-and-forth spins
            // (2400 units/s = full 0->100% sweep in ~0.42s, <=10 deg/frame -> steady 60fps with zero chop)
            const float maxStep = 2400.0f * dt;
            float step = diff * (1.0f - expf(-20.0f * dt));
            if (step > maxStep) step = maxStep;
            else if (step < -maxStep) step = -maxStep;
            arcCurrent_ += step;
        }

        const int32_t nextInt = static_cast<int32_t>(lroundf(arcCurrent_));
        if (nextInt != arcDrawnInt_) {
            if (lastScreen_ == ScreenId::MasterVolume || lastScreen_ == ScreenId::SubVolume) {
                arcDrawnInt_ = nextInt;
                lv_arc_set_value(arc_, static_cast<int16_t>(nextInt));
                updateNeedleGeometry(needleLine_, needlePts_, arcCurrent_, needleShouldShow_);
            } else if (lastScreen_ == ScreenId::Player) {
                arcDrawnInt_ = nextInt;
                lv_arc_set_value(playerArc_, static_cast<int16_t>(nextInt));
                updateNeedleGeometry(playerNeedleLine_, playerNeedlePts_, arcCurrent_, needleShouldShow_);
            }
        }
    }

    lv_timer_handler();
}

bool ArqUi::captureScreenshot(Stream& out) {
    if (slideActive_) cancelSlideTransition(true);
    if (bootPlayer_.isActive() && bootPlayer_.frameBuffer() != nullptr) {
        return streamRgb565Frame(out, bootPlayer_.frameBuffer());
    }
    if (!scr_) return false;

    constexpr size_t kTotalBytes = static_cast<size_t>(LCD_WIDTH) * static_cast<size_t>(LCD_HEIGHT) * sizeof(uint16_t);
    uint16_t* fb = static_cast<uint16_t*>(heap_caps_malloc(kTotalBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
    if (!fb) {
        out.println("\nARQSHOT_ERR PSRAM_ALLOC_FAILED");
        return false;
    }

    memset(fb, 0, kTotalBytes);
    gCaptureBuf = fb;
    lv_obj_invalidate(scr_);
    lv_refr_now(nullptr);
    gCaptureBuf = nullptr;

    const bool ok = streamRgb565Frame(out, fb);
    free(fb);
    return ok;
}

void ArqUi::runFpsBenchmark(Stream& out) {
    if (!scr_ || !arc_ || !needleLine_ || !valueLabel_) return;
    cancelSlideTransition(false);
    cancelAllLayerAnims(gaugeLayer_, nullptr);
    lv_obj_invalidate(scr_);
    lv_refr_now(nullptr);

    auto runPass = [&](const char* label, bool updateDigits, bool freeRun) {
        out.printf("[FPS] Starting pass: %s ...\n", label);
        uint32_t frames = 0;
        uint32_t totalFrameUs = 0;
        uint32_t maxFrameUs = 0;
        uint32_t totalFlushUs = 0;
        uint32_t maxFlushUs = 0;
        uint64_t totalDirtyPx = 0;
        uint32_t maxDirtyPx = 0;
        uint32_t totalFlushCalls = 0;
        uint32_t prevFrameStartUs = micros();
        uint32_t maxInterFrameUs = 0;

        const uint32_t tStartMs = millis();
        float angleVal = 0.0f;
        float dir = 1.0f;
        int lastNum = -1;
        char numBuf[16];

        gBenchActive = true;
        while (static_cast<uint32_t>(millis() - tStartMs) < 2000u) {
            angleVal += dir * 16.0f;  // ~1 full sweep per second at 60fps
            if (angleVal >= static_cast<float>(kArcScaleMax)) {
                angleVal = static_cast<float>(kArcScaleMax);
                dir = -1.0f;
            } else if (angleVal <= 0.0f) {
                angleVal = 0.0f;
                dir = 1.0f;
            }

            const int32_t arcInt = static_cast<int32_t>(lroundf(angleVal));
            lv_arc_set_value(arc_, static_cast<int16_t>(arcInt));
            updateNeedleGeometry(needleLine_, needlePts_, angleVal, arcInt > 0);
            if (updateDigits) {
                const int num = static_cast<int>(lroundf(angleVal * 0.1f));
                if (num != lastNum) {
                    lastNum = num;
                    snprintf(numBuf, sizeof(numBuf), "%d%%", num);
                    lv_label_set_text(valueLabel_, numBuf);
                }
            }

            gBenchFlushUs = 0;
            gBenchDirtyPx = 0;
            gBenchFlushCalls = 0;

            const uint32_t f0 = micros();
            if (freeRun) {
                lv_refr_now(nullptr);
            } else {
                lv_timer_handler();
            }
            const uint32_t fDur = static_cast<uint32_t>(micros() - f0);

            if (gBenchFlushCalls > 0) {
                if (frames > 0) {
                    const uint32_t inter = static_cast<uint32_t>(f0 - prevFrameStartUs);
                    if (inter > maxInterFrameUs) maxInterFrameUs = inter;
                }
                prevFrameStartUs = f0;
                ++frames;
                totalFrameUs += fDur;
                if (fDur > maxFrameUs) maxFrameUs = fDur;
                totalFlushUs += gBenchFlushUs;
                if (gBenchFlushUs > maxFlushUs) maxFlushUs = gBenchFlushUs;
                totalDirtyPx += gBenchDirtyPx;
                if (gBenchDirtyPx > maxDirtyPx) maxDirtyPx = gBenchDirtyPx;
                totalFlushCalls += gBenchFlushCalls;
            }
            if (!freeRun) delay(1);
        }
        gBenchActive = false;

        const float sec = static_cast<float>(millis() - tStartMs) * 0.001f;
        const float fps = (sec > 0.0f) ? (static_cast<float>(frames) / sec) : 0.0f;
        const uint32_t avgFrameUs = frames ? (totalFrameUs / frames) : 0;
        const uint32_t avgFlushUs = frames ? (totalFlushUs / frames) : 0;
        const uint32_t avgRenderUs = (avgFrameUs > avgFlushUs) ? (avgFrameUs - avgFlushUs) : 0;
        const uint32_t avgDirty = frames ? static_cast<uint32_t>(totalDirtyPx / frames) : 0;
        const float avgStrips = frames ? (static_cast<float>(totalFlushCalls) / static_cast<float>(frames)) : 0.0f;

        out.printf("[FPS] %-22s | %.1f FPS (%u frames) | Frame avg=%.2fms max=%.2fms (render=%.2fms flush=%.2fms maxFlush=%.2fms) | InterMax=%.2fms | DirtyPx avg=%u max=%u (%.1f%% scr, %.1f strips)\n",
                   label,
                   fps,
                   static_cast<unsigned>(frames),
                   avgFrameUs * 0.001f,
                   maxFrameUs * 0.001f,
                   avgRenderUs * 0.001f,
                   avgFlushUs * 0.001f,
                   maxFlushUs * 0.001f,
                   maxInterFrameUs * 0.001f,
                   static_cast<unsigned>(avgDirty),
                   static_cast<unsigned>(maxDirtyPx),
                   100.0f * static_cast<float>(avgDirty) / static_cast<float>(LCD_WIDTH * LCD_HEIGHT),
                   avgStrips);
    };

    runPass("Arc+Needle (uncapped)", false, true);
    runPass("Arc+Digits (uncapped)", true, true);
    runPass("Arc+Digits (60Hz cap)", true, false);

    // Benchmark PSRAM Snapshot Slide transitions (Vertical: Master->Settings, Horizontal: Settings->Presets)
    auto benchSlide = [&](const char* label, lv_obj_t* fromL, lv_obj_t* toL, lv_coord_t dx, lv_coord_t dy) {
        constexpr size_t kBytes = static_cast<size_t>(LCD_WIDTH) * static_cast<size_t>(LCD_HEIGHT) * sizeof(uint16_t);
        auto* outBuf = static_cast<uint16_t*>(heap_caps_malloc(kBytes, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
        if (!outBuf) return;
        const uint32_t tCap0 = micros();
        captureLayerSnapshot(fromL, outBuf, false);
        startSlideTransition(outBuf, toL, dx, dy, 220);
        const uint32_t capMs = static_cast<uint32_t>((micros() - tCap0) / 1000u);
        uint32_t frames = 1;
        uint32_t maxStepUs = 0;
        const uint32_t t0 = millis();
        while (slideActive_) {
            const uint32_t s0 = micros();
            stepSlideTransition(millis());
            const uint32_t sDur = static_cast<uint32_t>(micros() - s0);
            if (sDur > maxStepUs) maxStepUs = sDur;
            ++frames;
        }
        const float sec = std::max(0.001f, static_cast<float>(millis() - t0) * 0.001f);
        out.printf("[FPS] %-22s | %.1f FPS (%u frames in %.0fms, setup=%lums, maxFrame=%.2fms)\n",
                   label, static_cast<float>(frames) / sec, static_cast<unsigned>(frames),
                   sec * 1000.0f, static_cast<unsigned long>(capMs), maxStepUs * 0.001f);
    };
    benchSlide("Slide Vert (M->Set)", gaugeLayer_, settingsLayer_, 0, LCD_HEIGHT);
    benchSlide("Slide Horz (Set->Pre)", settingsLayer_, presetsLayer_, LCD_WIDTH, 0);

    // Benchmark Settings list scroll animation (smooth LV_ANIM_ON scrolling through rows)
    if (settingsLayer_ && settingsList_) {
        cancelAllLayerAnims(settingsLayer_, nullptr);
        lv_obj_scroll_to_y(settingsList_, 0, LV_ANIM_OFF);
        lv_obj_invalidate(scr_);
        lv_refr_now(nullptr);

        uint32_t frames = 0, totalFrameUs = 0, maxFrameUs = 0, totalFlushUs = 0;
        uint64_t totalDirtyPx = 0;
        const lv_coord_t maxScrollY = lv_obj_get_scroll_bottom(settingsList_);
        bool scrollDown = true;
        lv_obj_scroll_to_y(settingsList_, maxScrollY, LV_ANIM_ON);

        const uint32_t tStartMs = millis();
        uint32_t lastFlipMs = tStartMs;
        gBenchActive = true;
        while (static_cast<uint32_t>(millis() - tStartMs) < 2000u) {
            if (static_cast<uint32_t>(millis() - lastFlipMs) >= 500u) {
                lastFlipMs = millis();
                scrollDown = !scrollDown;
                lv_obj_scroll_to_y(settingsList_, scrollDown ? maxScrollY : 0, LV_ANIM_ON);
            }
            gBenchFlushUs = 0;
            gBenchDirtyPx = 0;
            gBenchFlushCalls = 0;
            const uint32_t f0 = micros();
            lv_timer_handler();
            const uint32_t fDur = static_cast<uint32_t>(micros() - f0);
            if (gBenchFlushCalls > 0) {
                ++frames;
                totalFrameUs += fDur;
                if (fDur > maxFrameUs) maxFrameUs = fDur;
                totalFlushUs += gBenchFlushUs;
                totalDirtyPx += gBenchDirtyPx;
            }
            delay(1);
        }
        gBenchActive = false;
        lv_obj_scroll_to_y(settingsList_, 0, LV_ANIM_OFF);

        const float sec = std::max(0.001f, static_cast<float>(millis() - tStartMs) * 0.001f);
        const uint32_t avgUs = frames ? (totalFrameUs / frames) : 0;
        const uint32_t avgFlushUs = frames ? (totalFlushUs / frames) : 0;
        const uint32_t avgRenUs = (avgUs > avgFlushUs) ? (avgUs - avgFlushUs) : 0;
        const uint32_t avgDirty = frames ? static_cast<uint32_t>(totalDirtyPx / frames) : 0;
        out.printf("[FPS] %-22s | %.1f FPS (%u frames) | Frame avg=%.2fms max=%.2fms (render=%.2fms flush=%.2fms) | DirtyPx avg=%u (%.1f%% scr)\n",
                   "Settings Scroll",
                   static_cast<float>(frames) / sec,
                   static_cast<unsigned>(frames),
                   avgUs * 0.001f, maxFrameUs * 0.001f,
                   avgRenUs * 0.001f, avgFlushUs * 0.001f,
                   static_cast<unsigned>(avgDirty),
                   100.0f * static_cast<float>(avgDirty) / static_cast<float>(LCD_WIDTH * LCD_HEIGHT));
    }

    // Restore previous active screen cleanly
    cancelAllLayerAnims(layerForScreen(lastScreen_), nullptr);
    arcDrawnInt_ = -1;
    lastDisplayedVal_ = -9999;
    needsSync_ = true;
    lv_obj_invalidate(scr_);
}

}  // namespace goldhorn
