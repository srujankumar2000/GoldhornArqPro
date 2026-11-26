#include "arq_ui.h"

#include <esp_heap_caps.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include "app_config.h"
#include "boot_anim.h"
#include "pin_config.h"

LV_FONT_DECLARE(arq_font_sport_112);
LV_IMG_DECLARE(arq_img_arq_pro);
LV_IMG_DECLARE(arq_img_goldhorn);
LV_IMG_DECLARE(arq_img_mute_text);
LV_IMG_DECLARE(arq_hdr_presets);
LV_IMG_DECLARE(arq_hdr_settings);

namespace goldhorn {

namespace {

// Motorsport Red & Dark Carbon Cluster Palette
constexpr uint32_t kColBlack           = 0x000000;
constexpr uint32_t kColBezelRing       = 0x24272D;  // Darker subtle edge border
constexpr uint32_t kColTrack           = 0x202226;
constexpr uint32_t kColRaceRed         = 0xFF141E;
constexpr uint32_t kColRaceRedDark     = 0xCC0D16;
constexpr uint32_t kColSubCyan         = 0x00A8C6;  // Refined cockpit cyan (car-safe, not glaring)
constexpr uint32_t kColEmerald         = 0x00E676;
constexpr uint32_t kColWhite           = 0xFFFFFF;
constexpr uint32_t kColSilver          = 0xDCE1E8;
constexpr uint32_t kColMutedText       = 0x9BA2AE;
constexpr uint32_t kColCardBgLeft      = 0x13151A;
constexpr uint32_t kColCardBgRight     = 0x1B1E25;
constexpr uint32_t kColCardBorder      = 0x252831;
constexpr uint32_t kColSettingFocusL   = 0x48070D;  // Deep crimson glow (left)
constexpr uint32_t kColSettingFocusR   = 0x1A0507;  // Subtle dark crimson (right)
constexpr uint32_t kColScrollTrack     = 0x22252C;

// Smooth Motorsport Arc Geometry (350x350, 12px sleek stroke, 276-deg sweep framing ARQ [PRO]!)
constexpr int16_t kArcSize      = 350;
constexpr int16_t kArcWidth     = 12;
constexpr int16_t kArcStartDeg  = 132;   // Starts cleanly left of ARQ [PRO] (18px gap)
constexpr int16_t kArcSweepDeg  = 276;   // Ends symmetrically right of ARQ [PRO] (48 deg, 18px gap)
constexpr float   kArcMidRadius = 169.0f;
constexpr int32_t kArcScaleMax  = 1000;

constexpr int16_t kScrollTrackH = 136;
constexpr int16_t kScrollThumbH = 44;

// 390 x 32 x 2 = ~25 KB per buffer (fits cleanly in fast internal DMA SRAM for 60fps QSPI!)
constexpr uint16_t kBufLines = 32;

Arduino_GFX* gFlushGfx = nullptr;
uint16_t* gCaptureBuf = nullptr;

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
            if (static_cast<uint32_t>(millis() - lastProgressMs) > 5000) {
                return false;
            }
            delay(1);
        }
        if ((sent & 0x3FFFU) == 0) {
            yield();
        }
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
        gFlushGfx->draw16bitRGBBitmap(area->x1, area->y1, const_cast<uint16_t*>(src), w, h);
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

void animSetOpa(void* obj, int32_t v) {
    lv_obj_set_style_opa(static_cast<lv_obj_t*>(obj), static_cast<lv_opa_t>(v), LV_PART_MAIN);
}

void styleTransparentLayer(lv_obj_t* obj) {
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_center(obj);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

void styleCardIdle(lv_obj_t* row, lv_coord_t radius) {
    lv_obj_set_style_radius(row, radius, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(kColCardBgLeft), 0);
    lv_obj_set_style_bg_grad_color(row, lv_color_hex(kColCardBgRight), 0);
    lv_obj_set_style_bg_grad_dir(row, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(kColCardBorder), 0);
}

}  // namespace

bool ArqUi::begin(Arduino_GFX* display) {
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
    buildPresetsLayer();
    buildSettingsLayer();
    buildWifiSetupLayer();
    buildOverlays();

    lastArcTickMs_ = millis();
    Serial.println("[UI] Goldhorn ARQ PRO Motorsport UI initialized (390x390)");
    return true;
}

void ArqUi::startBootAnimation() {
    bootPlayer_.start(display_, 68, 0);
}

bool ArqUi::isBootAnimating() const {
    return bootPlayer_.isActive();
}

void ArqUi::stopBootAnimation() {
    if (bootPlayer_.isActive()) {
        bootPlayer_.stop();
        lv_obj_invalidate(scr_);
    }
}

bool ArqUi::isArcAnimating() const {
    return (lastScreen_ == ScreenId::MasterVolume || lastScreen_ == ScreenId::SubVolume) &&
           fabsf(arcTarget_ - arcCurrent_) >= 1.5f;
}

void ArqUi::buildRoot() {
    scr_ = lv_scr_act();
    lv_obj_remove_style_all(scr_);
    lv_obj_set_style_bg_color(scr_, lv_color_hex(kColBlack), 0);
    lv_obj_set_style_bg_opa(scr_, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr_, LV_OBJ_FLAG_SCROLLABLE);

    // Subtle dark circular border hugging the 390x390 AMOLED outer edge
    outerBezelRing_ = lv_obj_create(scr_);
    lv_obj_remove_style_all(outerBezelRing_);
    lv_obj_set_size(outerBezelRing_, 386, 386);
    lv_obj_center(outerBezelRing_);
    lv_obj_set_style_radius(outerBezelRing_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(outerBezelRing_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(outerBezelRing_, 2, 0);
    lv_obj_set_style_border_color(outerBezelRing_, lv_color_hex(kColBezelRing), 0);
    lv_obj_set_style_border_opa(outerBezelRing_, LV_OPA_COVER, 0);
    lv_obj_clear_flag(outerBezelRing_, LV_OBJ_FLAG_CLICKABLE);
}

void ArqUi::buildGaugeLayer() {
    gaugeLayer_ = lv_obj_create(scr_);
    styleTransparentLayer(gaugeLayer_);

    // 1. Bold Smooth Motorsport 244-deg Arc (350x350, 18px stroke, rounded caps)
    arc_ = lv_arc_create(gaugeLayer_);
    lv_obj_set_size(arc_, kArcSize, kArcSize);
    lv_obj_center(arc_);
    lv_arc_set_rotation(arc_, kArcStartDeg);
    lv_arc_set_bg_angles(arc_, 0, kArcSweepDeg);
    lv_arc_set_range(arc_, 0, kArcScaleMax);
    lv_arc_set_value(arc_, 500);
    lv_obj_clear_flag(arc_, LV_OBJ_FLAG_CLICKABLE);

    lv_obj_set_style_arc_color(arc_, lv_color_hex(kColTrack), LV_PART_MAIN);
    lv_obj_set_style_arc_width(arc_, kArcWidth, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(arc_, true, LV_PART_MAIN);

    lv_obj_set_style_arc_color(arc_, lv_color_hex(kColRaceRed), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(arc_, kArcWidth, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(arc_, true, LV_PART_INDICATOR);

    lv_obj_set_style_bg_opa(arc_, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_set_style_pad_all(arc_, 0, LV_PART_KNOB);

    // 2. Crisp White Radial Tick-Bar Needle perpendicular to arc tip
    needleLine_ = lv_line_create(gaugeLayer_);
    lv_obj_remove_style_all(needleLine_);
    lv_obj_set_pos(needleLine_, 0, 0);
    lv_obj_set_size(needleLine_, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_set_style_line_color(needleLine_, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_line_width(needleLine_, 5, 0);
    lv_obj_set_style_line_rounded(needleLine_, false, 0);
    lv_obj_clear_flag(needleLine_, LV_OBJ_FLAG_CLICKABLE);

    // 3. Exact "GOLDHORN" Wordmark at Top (ample clearance from inner red arc above)
    goldhornImg_ = lv_img_create(gaugeLayer_);
    lv_obj_remove_style_all(goldhornImg_);
    lv_img_set_src(goldhornImg_, &arq_img_goldhorn);
    lv_obj_align(goldhornImg_, LV_ALIGN_TOP_MID, 0, 74);

    // 4. Mode Divider Row: "—  MASTER VOLUME  —" (moved up 10px to y=108)
    modeLabel_ = lv_label_create(gaugeLayer_);
    lv_obj_set_style_text_font(modeLabel_, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_letter_space(modeLabel_, 3, 0);
    lv_obj_set_style_text_color(modeLabel_, lv_color_hex(kColSilver), 0);
    lv_label_set_text(modeLabel_, "MASTER VOLUME");
    lv_obj_align(modeLabel_, LV_ALIGN_TOP_MID, 0, 108);
    lv_obj_update_layout(modeLabel_);

    divLeft_ = lv_obj_create(gaugeLayer_);
    lv_obj_remove_style_all(divLeft_);
    lv_obj_set_size(divLeft_, 26, 2);
    lv_obj_set_style_bg_color(divLeft_, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_bg_opa(divLeft_, LV_OPA_COVER, 0);
    lv_obj_align_to(divLeft_, modeLabel_, LV_ALIGN_OUT_LEFT_MID, -12, 0);

    divRight_ = lv_obj_create(gaugeLayer_);
    lv_obj_remove_style_all(divRight_);
    lv_obj_set_size(divRight_, 26, 2);
    lv_obj_set_style_bg_color(divRight_, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_bg_opa(divRight_, LV_OPA_COVER, 0);
    lv_obj_align_to(divRight_, modeLabel_, LV_ALIGN_OUT_RIGHT_MID, 12, 0);

    // 5. Giant 110px Eurostile Black Italic Readout ("72%" / "50%") — moved up 10px to y=+6
    valueLabel_ = lv_label_create(gaugeLayer_);
    lv_obj_set_style_text_font(valueLabel_, &arq_font_sport_112, 0);
    lv_obj_set_style_text_color(valueLabel_, lv_color_hex(kColWhite), 0);
    lv_obj_set_width(valueLabel_, 310);
    lv_obj_set_style_text_align(valueLabel_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(valueLabel_, "50%");
    lv_obj_align(valueLabel_, LV_ALIGN_CENTER, -2, 6);

    // 6. Bold Motorsport Italic "MUTE" Readout (replaces 0% when muted; aligned at y=+6)
    muteTextImg_ = lv_img_create(gaugeLayer_);
    lv_obj_remove_style_all(muteTextImg_);
    lv_img_set_src(muteTextImg_, &arq_img_mute_text);
    lv_obj_align(muteTextImg_, LV_ALIGN_CENTER, 0, 6);
    lv_obj_add_flag(muteTextImg_, LV_OBJ_FLAG_HIDDEN);

    // 7. Exact "ARQ [PRO]" Emblem aligned down 5px with the 276-deg arc tips!
    arqProImg_ = lv_img_create(gaugeLayer_);
    lv_obj_remove_style_all(arqProImg_);
    lv_img_set_src(arqProImg_, &arq_img_arq_pro);
    lv_obj_align(arqProImg_, LV_ALIGN_BOTTOM_MID, 0, -51);
}

void ArqUi::buildPresetsLayer() {
    presetsLayer_ = lv_obj_create(scr_);
    styleTransparentLayer(presetsLayer_);
    lv_obj_add_flag(presetsLayer_, LV_OBJ_FLAG_HIDDEN);

    // Header: /// PRESETS
    lv_obj_t* hdrImg = lv_img_create(presetsLayer_);
    lv_obj_remove_style_all(hdrImg);
    lv_img_set_src(hdrImg, &arq_hdr_presets);
    lv_obj_align(hdrImg, LV_ALIGN_TOP_MID, 0, 22);

    // Top scroll chevron (^)
    presetUpChev_ = lv_label_create(presetsLayer_);
    lv_obj_set_style_text_font(presetUpChev_, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(presetUpChev_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(presetUpChev_, LV_SYMBOL_UP);
    lv_obj_align(presetUpChev_, LV_ALIGN_TOP_MID, 0, 74);

    // Scrollable Presets list (shifted 6px left for sleek right-side red scrollbar)
    presetsList_ = lv_obj_create(presetsLayer_);
    lv_obj_remove_style_all(presetsList_);
    lv_obj_set_size(presetsList_, 292, 232);
    lv_obj_align(presetsList_, LV_ALIGN_CENTER, -6, 10);
    lv_obj_set_layout(presetsList_, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(presetsList_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(presetsList_, 8, 0);
    lv_obj_set_style_pad_ver(presetsList_, 2, 0);
    lv_obj_set_scrollbar_mode(presetsList_, LV_SCROLLBAR_MODE_OFF);

    for (int i = 0; i < kPresetSlotCount; ++i) {
        lv_obj_t* row = lv_obj_create(presetsList_);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, 290, 44);
        styleCardIdle(row, 14);
        lv_obj_set_style_pad_hor(row, 14, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t* numLbl = lv_label_create(row);
        lv_obj_set_style_text_font(numLbl, &lv_font_montserrat_16, 0);
        lv_obj_set_style_text_color(numLbl, lv_color_hex(kColMutedText), 0);
        lv_obj_align(numLbl, LV_ALIGN_LEFT_MID, 0, 0);

        lv_obj_t* nameLbl = lv_label_create(row);
        lv_obj_set_style_text_font(nameLbl, &lv_font_montserrat_18, 0);
        lv_obj_set_style_text_color(nameLbl, lv_color_hex(kColWhite), 0);
        lv_obj_set_width(nameLbl, 192);
        lv_label_set_long_mode(nameLbl, LV_LABEL_LONG_DOT);
        lv_obj_align(nameLbl, LV_ALIGN_LEFT_MID, 32, 0);

        lv_obj_t* chkLbl = lv_label_create(row);
        lv_obj_set_style_text_font(chkLbl, &lv_font_montserrat_18, 0);
        lv_obj_set_style_text_color(chkLbl, lv_color_hex(kColWhite), 0);
        lv_obj_align(chkLbl, LV_ALIGN_RIGHT_MID, 0, 0);

        presetRows_[i] = row;
        presetNumLabels_[i] = numLbl;
        presetNameLabels_[i] = nameLbl;
        presetCheckLabels_[i] = chkLbl;
    }

    // Navigable "← Back" row at bottom of Presets list (returns cleanly to Settings!)
    presetBackRow_ = lv_obj_create(presetsList_);
    lv_obj_remove_style_all(presetBackRow_);
    lv_obj_set_size(presetBackRow_, 290, 44);
    styleCardIdle(presetBackRow_, 14);
    lv_obj_set_style_pad_hor(presetBackRow_, 14, 0);
    lv_obj_clear_flag(presetBackRow_, LV_OBJ_FLAG_SCROLLABLE);

    presetBackLabel_ = lv_label_create(presetBackRow_);
    lv_obj_set_style_text_font(presetBackLabel_, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(presetBackLabel_, lv_color_hex(kColRaceRed), 0);
    lv_label_set_text(presetBackLabel_, LV_SYMBOL_LEFT "  Back");
    lv_obj_align(presetBackLabel_, LV_ALIGN_LEFT_MID, 2, 0);

    // Bottom scroll chevron (v)
    presetDownChev_ = lv_label_create(presetsLayer_);
    lv_obj_set_style_text_font(presetDownChev_, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(presetDownChev_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(presetDownChev_, LV_SYMBOL_DOWN);
    lv_obj_align(presetDownChev_, LV_ALIGN_BOTTOM_MID, 0, -24);

    // Right-side Racing Red vertical scrollbar track + thumb
    lv_obj_t* track = lv_obj_create(presetsLayer_);
    lv_obj_remove_style_all(track);
    lv_obj_set_size(track, 5, kScrollTrackH);
    lv_obj_set_style_radius(track, 3, 0);
    lv_obj_set_style_bg_color(track, lv_color_hex(kColScrollTrack), 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
    lv_obj_align(track, LV_ALIGN_RIGHT_MID, -22, 10);

    presetScrollThumb_ = lv_obj_create(track);
    lv_obj_remove_style_all(presetScrollThumb_);
    lv_obj_set_size(presetScrollThumb_, 5, kScrollThumbH);
    lv_obj_set_style_radius(presetScrollThumb_, 3, 0);
    lv_obj_set_style_bg_color(presetScrollThumb_, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_bg_opa(presetScrollThumb_, LV_OPA_COVER, 0);
    lv_obj_set_pos(presetScrollThumb_, 0, 0);
}

void ArqUi::buildSettingsLayer() {
    settingsLayer_ = lv_obj_create(scr_);
    styleTransparentLayer(settingsLayer_);
    lv_obj_add_flag(settingsLayer_, LV_OBJ_FLAG_HIDDEN);

    // Header: /// SETTINGS
    lv_obj_t* hdrImg = lv_img_create(settingsLayer_);
    lv_obj_remove_style_all(hdrImg);
    lv_img_set_src(hdrImg, &arq_hdr_settings);
    lv_obj_align(hdrImg, LV_ALIGN_TOP_MID, 0, 22);

    // Top scroll chevron (^)
    settingUpChev_ = lv_label_create(settingsLayer_);
    lv_obj_set_style_text_font(settingUpChev_, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(settingUpChev_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(settingUpChev_, LV_SYMBOL_UP);
    lv_obj_align(settingUpChev_, LV_ALIGN_TOP_MID, 0, 74);

    // Scrollable Settings list (matches right panel of user mockup!)
    settingsList_ = lv_obj_create(settingsLayer_);
    lv_obj_remove_style_all(settingsList_);
    lv_obj_set_size(settingsList_, 292, 232);
    lv_obj_align(settingsList_, LV_ALIGN_CENTER, -6, 10);
    lv_obj_set_layout(settingsList_, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(settingsList_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(settingsList_, 8, 0);
    lv_obj_set_style_pad_ver(settingsList_, 2, 0);
    lv_obj_set_scrollbar_mode(settingsList_, LV_SCROLLBAR_MODE_OFF);

    static const char* kIcons[kSettingsRows] = {
        LV_SYMBOL_AUDIO,
        LV_SYMBOL_VOLUME_MAX,
        LV_SYMBOL_EYE_OPEN,
        LV_SYMBOL_POWER,
        LV_SYMBOL_LOOP,
        LV_SYMBOL_WIFI,
        LV_SYMBOL_SETTINGS,
        LV_SYMBOL_REFRESH,
        LV_SYMBOL_LEFT,
    };

    static const char* kTitles[kSettingsRows] = {
        "Presets",
        "Buzzer",
        "Bright",
        "AutoDim",
        "Return",
        "Wifi Setup",
        "Wifi Info",
        "Reboot",
        "Back",
    };

    for (int i = 0; i < kSettingsRows; ++i) {
        lv_obj_t* row = lv_obj_create(settingsList_);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, 290, 50);
        styleCardIdle(row, 24);
        lv_obj_set_style_pad_hor(row, 16, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t* iconLbl = lv_label_create(row);
        lv_obj_set_style_text_font(iconLbl, &lv_font_montserrat_18, 0);
        lv_obj_set_style_text_color(iconLbl,
            (i == static_cast<int>(SettingsItem::Back)) ? lv_color_hex(kColRaceRed) : lv_color_hex(kColWhite), 0);
        lv_label_set_text(iconLbl, kIcons[i]);
        lv_obj_align(iconLbl, LV_ALIGN_LEFT_MID, 0, 0);

        lv_obj_t* keyLbl = lv_label_create(row);
        lv_obj_set_style_text_font(keyLbl, &lv_font_montserrat_18, 0);
        lv_obj_set_style_text_color(keyLbl,
            (i == static_cast<int>(SettingsItem::Back)) ? lv_color_hex(kColRaceRed) : lv_color_hex(kColWhite), 0);
        lv_label_set_text(keyLbl, kTitles[i]);
        lv_obj_align(keyLbl, LV_ALIGN_LEFT_MID, 30, 0);

        lv_obj_t* valLbl = lv_label_create(row);
        lv_obj_set_style_text_font(valLbl, &lv_font_montserrat_16, 0);
        lv_obj_set_style_text_color(valLbl, lv_color_hex(kColSilver), 0);
        lv_obj_set_width(valLbl, 134);
        lv_label_set_long_mode(valLbl, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(valLbl, LV_TEXT_ALIGN_RIGHT, 0);
        lv_label_set_text(valLbl, "");
        lv_obj_align(valLbl, LV_ALIGN_RIGHT_MID, 0, 0);

        settingRows_[i] = row;
        settingIconLabels_[i] = iconLbl;
        settingKeyLabels_[i] = keyLbl;
        settingValLabels_[i] = valLbl;
    }

    // Bottom scroll chevron (v)
    settingDownChev_ = lv_label_create(settingsLayer_);
    lv_obj_set_style_text_font(settingDownChev_, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(settingDownChev_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(settingDownChev_, LV_SYMBOL_DOWN);
    lv_obj_align(settingDownChev_, LV_ALIGN_BOTTOM_MID, 0, -24);

    // Right-side Racing Red vertical scrollbar track + thumb
    lv_obj_t* track = lv_obj_create(settingsLayer_);
    lv_obj_remove_style_all(track);
    lv_obj_set_size(track, 5, kScrollTrackH);
    lv_obj_set_style_radius(track, 3, 0);
    lv_obj_set_style_bg_color(track, lv_color_hex(kColScrollTrack), 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
    lv_obj_align(track, LV_ALIGN_RIGHT_MID, -22, 10);

    settingScrollThumb_ = lv_obj_create(track);
    lv_obj_remove_style_all(settingScrollThumb_);
    lv_obj_set_size(settingScrollThumb_, 5, kScrollThumbH);
    lv_obj_set_style_radius(settingScrollThumb_, 3, 0);
    lv_obj_set_style_bg_color(settingScrollThumb_, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_bg_opa(settingScrollThumb_, LV_OPA_COVER, 0);
    lv_obj_set_pos(settingScrollThumb_, 0, 0);
}

void ArqUi::buildWifiSetupLayer() {
    wifiSetupLayer_ = lv_obj_create(scr_);
    styleTransparentLayer(wifiSetupLayer_);
    lv_obj_add_flag(wifiSetupLayer_, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t* hdr = lv_label_create(wifiSetupLayer_);
    lv_obj_set_style_text_font(hdr, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_letter_space(hdr, 2, 0);
    lv_obj_set_style_text_color(hdr, lv_color_hex(kColWhite), 0);
    lv_label_set_text(hdr, "SCAN WITH IPHONE");
    lv_obj_align(hdr, LV_ALIGN_TOP_MID, 0, 42);

    // Pure white quiet-zone card so iPhone Camera locks onto QR code instantly
    lv_obj_t* qrCard = lv_obj_create(wifiSetupLayer_);
    lv_obj_remove_style_all(qrCard);
    lv_obj_set_size(qrCard, 206, 206);
    lv_obj_set_style_radius(qrCard, 16, 0);
    lv_obj_set_style_bg_color(qrCard, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_bg_opa(qrCard, LV_OPA_COVER, 0);
    lv_obj_align(qrCard, LV_ALIGN_CENTER, 0, -6);

    qrWidget_ = lv_qrcode_create(qrCard, 180, lv_color_hex(kColBlack), lv_color_hex(kColWhite));
    lv_obj_center(qrWidget_);

    wifiSetupStatusLabel_ = lv_label_create(wifiSetupLayer_);
    lv_obj_set_style_text_font(wifiSetupStatusLabel_, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(wifiSetupStatusLabel_, lv_color_hex(kColSilver), 0);
    lv_label_set_text(wifiSetupStatusLabel_, "AP: Goldhorn-Arq-Setup");
    lv_obj_align(wifiSetupStatusLabel_, LV_ALIGN_BOTTOM_MID, 0, -56);

    lv_obj_t* cancelLbl = lv_label_create(wifiSetupLayer_);
    lv_obj_set_style_text_font(cancelLbl, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(cancelLbl, lv_color_hex(kColRaceRed), 0);
    lv_label_set_text(cancelLbl, "PRESS KNOB TO CANCEL");
    lv_obj_align(cancelLbl, LV_ALIGN_BOTTOM_MID, 0, -28);
}

void ArqUi::buildOverlays() {
    // Preset Switching Halo (motorsport red orbital sweep during active DSP preset switch)
    presetHaloSpinner_ = lv_spinner_create(scr_, 700, 95);
    lv_obj_set_size(presetHaloSpinner_, 376, 376);
    lv_obj_center(presetHaloSpinner_);
    lv_obj_clear_flag(presetHaloSpinner_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_opa(presetHaloSpinner_, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_color(presetHaloSpinner_, lv_color_hex(kColRaceRed), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(presetHaloSpinner_, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(presetHaloSpinner_, true, LV_PART_INDICATOR);
    lv_obj_add_flag(presetHaloSpinner_, LV_OBJ_FLAG_HIDDEN);
}

void ArqUi::updateNeedleGeometry(float arcScaledVal, bool visible) {
    if (!visible) {
        lv_obj_add_flag(needleLine_, LV_OBJ_FLAG_HIDDEN);
        return;
    }
    lv_obj_clear_flag(needleLine_, LV_OBJ_FLAG_HIDDEN);

    const float frac = constrain(arcScaledVal / static_cast<float>(kArcScaleMax), 0.0f, 1.0f);
    const float deg = static_cast<float>(kArcStartDeg) + frac * static_cast<float>(kArcSweepDeg);
    const float rad = deg * 0.0174532925f;
    const float c = cosf(rad);
    const float s = sinf(rad);

    constexpr float kCx = LCD_WIDTH * 0.5f;
    constexpr float kCy = LCD_HEIGHT * 0.5f;
    constexpr float kRInner = kArcMidRadius - 10.0f;
    constexpr float kROuter = kArcMidRadius + 10.0f;

    needlePts_[0].x = static_cast<lv_coord_t>(lroundf(kCx + c * kRInner));
    needlePts_[0].y = static_cast<lv_coord_t>(lroundf(kCy + s * kRInner));
    needlePts_[1].x = static_cast<lv_coord_t>(lroundf(kCx + c * kROuter));
    needlePts_[1].y = static_cast<lv_coord_t>(lroundf(kCy + s * kROuter));
    lv_line_set_points(needleLine_, needlePts_, 2);
}

void ArqUi::updateScrollBar(lv_obj_t* thumb, lv_obj_t* upChev, lv_obj_t* downChev, int focusedIdx, int totalItems) {
    const int maxIdx = std::max(1, totalItems - 1);
    const int clamped = std::max(0, std::min(focusedIdx, maxIdx));
    const int travel = kScrollTrackH - kScrollThumbH;
    const lv_coord_t y = static_cast<lv_coord_t>((clamped * travel) / maxIdx);
    lv_obj_set_y(thumb, y);

    if (clamped > 0) lv_obj_clear_flag(upChev, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(upChev, LV_OBJ_FLAG_HIDDEN);

    if (clamped < totalItems - 1) lv_obj_clear_flag(downChev, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(downChev, LV_OBJ_FLAG_HIDDEN);
}

void ArqUi::fadeInLayer(lv_obj_t* layer) {
    lv_anim_t a;
    lv_anim_init(&a);
    lv_anim_set_var(&a, layer);
    lv_anim_set_exec_cb(&a, animSetOpa);
    lv_anim_set_values(&a, LV_OPA_30, LV_OPA_COVER);
    lv_anim_set_time(&a, 140);
    lv_anim_set_path_cb(&a, lv_anim_path_ease_out);
    lv_anim_start(&a);
}

void ArqUi::sync(const ControllerState& ctrl, const NetStatusView& net) {
    const ScreenId scr = ctrl.screen();
    if (scr != lastScreen_) {
        const bool showGauge = (scr == ScreenId::MasterVolume || scr == ScreenId::SubVolume);
        const bool wasGauge = (lastScreen_ == ScreenId::MasterVolume || lastScreen_ == ScreenId::SubVolume);

        if (showGauge) lv_obj_clear_flag(gaugeLayer_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(gaugeLayer_, LV_OBJ_FLAG_HIDDEN);

        if (scr == ScreenId::Presets) lv_obj_clear_flag(presetsLayer_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(presetsLayer_, LV_OBJ_FLAG_HIDDEN);

        if (scr == ScreenId::Settings) lv_obj_clear_flag(settingsLayer_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(settingsLayer_, LV_OBJ_FLAG_HIDDEN);

        if (scr == ScreenId::WifiSetup) lv_obj_clear_flag(wifiSetupLayer_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(wifiSetupLayer_, LV_OBJ_FLAG_HIDDEN);

        if (showGauge && !wasGauge) fadeInLayer(gaugeLayer_);
        else if (scr == ScreenId::Presets) fadeInLayer(presetsLayer_);
        else if (scr == ScreenId::Settings) fadeInLayer(settingsLayer_);
        else if (scr == ScreenId::WifiSetup) fadeInLayer(wifiSetupLayer_);

        lastScreen_ = scr;
        lastGaugeVisualMode_ = -1;
        arcDrawnInt_ = -1;
        lastDisplayedVal_ = -999;
        lastFocusedPresetPos_ = -1;
        lastFocusedSetting_ = -1;
        lastPresetsHash_ = 0;
        lastSettingsHash_ = 0;
        lastWifiPortalClients_ = -1;
    }

    if (scr == ScreenId::MasterVolume || scr == ScreenId::SubVolume) {
        updateGauge(ctrl);
    } else if (scr == ScreenId::Presets) {
        updatePresets(ctrl);
    } else if (scr == ScreenId::Settings) {
        updateSettings(ctrl, net);
    } else {
        updateWifiSetup(net);
    }

    updateOverlays(ctrl, net);
}

void ArqUi::updateGauge(const ControllerState& ctrl) {
    const bool isSub = (ctrl.screen() == ScreenId::SubVolume);
    const bool muted = (!isSub && ctrl.isMuted());
    const int visualMode = muted ? 2 : (isSub ? 1 : 0);

    if (visualMode != lastGaugeVisualMode_) {
        lastGaugeVisualMode_ = visualMode;
        const uint32_t accentHex = isSub ? kColSubCyan : kColRaceRed;
        const lv_color_t accent = lv_color_hex(accentHex);

        lv_obj_set_style_arc_color(arc_, accent, LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(divLeft_, accent, 0);
        lv_obj_set_style_bg_color(divRight_, accent, 0);

        lv_label_set_text(modeLabel_, isSub ? "SUBWOOFER" : "MASTER VOLUME");
        lv_obj_update_layout(modeLabel_);
        lv_obj_align(modeLabel_, LV_ALIGN_TOP_MID, 0, 108);
        lv_obj_align_to(divLeft_, modeLabel_, LV_ALIGN_OUT_LEFT_MID, -12, 0);
        lv_obj_align_to(divRight_, modeLabel_, LV_ALIGN_OUT_RIGHT_MID, 12, 0);
        lv_obj_set_style_text_color(modeLabel_, lv_color_hex(kColSilver), 0);
        lv_obj_set_style_text_color(valueLabel_, lv_color_hex(kColWhite), 0);

        if (muted) {
            lv_obj_add_flag(valueLabel_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(muteTextImg_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_clear_flag(valueLabel_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(muteTextImg_, LV_OBJ_FLAG_HIDDEN);
        }
    }

    const int val = isSub ? ctrl.displayedSubVolume() : ctrl.displayedMasterVolume();
    const int minV = isSub ? ctrl.subMin() : 0;
    const int maxV = isSub ? std::max(minV + 1, ctrl.subMax()) : 100;
    const float frac = static_cast<float>(val - minV) / static_cast<float>(maxV - minV);
    arcTarget_ = muted ? 0.0f : (frac * static_cast<float>(kArcScaleMax));
    needleShouldShow_ = (!muted && val > minV);

    // Display 0-100% on BOTH Master Volume and Subwoofer Volume!
    const int displayPct = muted ? 0 : static_cast<int>(lroundf(frac * 100.0f));
    if (displayPct != lastDisplayedVal_) {
        lastDisplayedVal_ = displayPct;
        char buf[16];
        snprintf(buf, sizeof(buf), "%d%%", displayPct);
        lv_label_set_text(valueLabel_, buf);
    }
}

void ArqUi::updatePresets(const ControllerState& ctrl) {
    const auto& dsp = ctrl.dspState();
    const auto slots = dsp.populatedPresetIndices();
    const int focusedPos = ctrl.focusedPresetListPos();
    const int activeSlot = ctrl.activePresetIndex();

    // Fast FNV-1a diff hash -> zero LVGL invalidations on idle 1 Hz sync ticks!
    uint32_t h = 2166136261u;
    auto mix = [&h](uint32_t v) { h ^= v; h *= 16777619u; };
    mix(static_cast<uint32_t>(focusedPos + 10));
    mix(static_cast<uint32_t>(activeSlot + 10));
    mix(static_cast<uint32_t>(slots.size()));
    for (int sIdx : slots) {
        mix(static_cast<uint32_t>(sIdx));
        for (char c : dsp.presets[sIdx].name) mix(static_cast<uint8_t>(c));
    }
    if (h == lastPresetsHash_ && lastPresetsHash_ != 0) {
        return;
    }
    lastPresetsHash_ = h ? h : 1u;

    visiblePresetCount_ = static_cast<int>(slots.size());
    for (int i = 0; i < kPresetSlotCount; ++i) {
        if (i < visiblePresetCount_) {
            const int slotIdx = slots[i];
            const bool isFocused = (i == focusedPos);
            const bool isActive = (slotIdx == activeSlot);

            lv_obj_clear_flag(presetRows_[i], LV_OBJ_FLAG_HIDDEN);
            if (isFocused) {
                // Solid vibrant Racing Red focus bar matching user mockup!
                lv_obj_set_style_bg_color(presetRows_[i], lv_color_hex(kColRaceRed), 0);
                lv_obj_set_style_bg_grad_color(presetRows_[i], lv_color_hex(kColRaceRedDark), 0);
                lv_obj_set_style_border_color(presetRows_[i], lv_color_hex(0xFF4D55), 0);
                lv_obj_set_style_border_width(presetRows_[i], 1, 0);
            } else {
                styleCardIdle(presetRows_[i], 14);
            }

            char numBuf[8];
            snprintf(numBuf, sizeof(numBuf), "%02d", slotIdx + 1);
            lv_label_set_text(presetNumLabels_[i], numBuf);
            lv_obj_set_style_text_color(presetNumLabels_[i], lv_color_hex(isFocused ? kColWhite : kColMutedText), 0);

            lv_label_set_text(presetNameLabels_[i], dsp.displayPresetName(slotIdx).c_str());
            lv_obj_set_style_text_color(presetNameLabels_[i], lv_color_hex(isFocused ? kColWhite : kColSilver), 0);

            lv_label_set_text(presetCheckLabels_[i], isActive ? LV_SYMBOL_OK : "");
            lv_obj_set_style_text_color(presetCheckLabels_[i], lv_color_hex(isFocused ? kColWhite : kColRaceRed), 0);
        } else {
            lv_obj_add_flag(presetRows_[i], LV_OBJ_FLAG_HIDDEN);
        }
    }

    // Back row at index == visiblePresetCount_
    const bool backFocused = ctrl.isPresetBackFocused();
    if (backFocused) {
        lv_obj_set_style_bg_color(presetBackRow_, lv_color_hex(kColRaceRed), 0);
        lv_obj_set_style_bg_grad_color(presetBackRow_, lv_color_hex(kColRaceRedDark), 0);
        lv_obj_set_style_border_color(presetBackRow_, lv_color_hex(0xFF4D55), 0);
        lv_obj_set_style_text_color(presetBackLabel_, lv_color_hex(kColWhite), 0);
    } else {
        styleCardIdle(presetBackRow_, 14);
        lv_obj_set_style_text_color(presetBackLabel_, lv_color_hex(kColRaceRed), 0);
    }

    const int totalItems = visiblePresetCount_ + 1;
    updateScrollBar(presetScrollThumb_, presetUpChev_, presetDownChev_, focusedPos, totalItems);

    if (focusedPos != lastFocusedPresetPos_) {
        lastFocusedPresetPos_ = focusedPos;
        if (backFocused) {
            lv_obj_scroll_to_view(presetBackRow_, LV_ANIM_ON);
        } else if (focusedPos >= 0 && focusedPos < visiblePresetCount_) {
            lv_obj_scroll_to_view(presetRows_[focusedPos], LV_ANIM_ON);
        }
    }
}

void ArqUi::updateSettings(const ControllerState& ctrl, const NetStatusView& net) {
    const auto& s = ctrl.settings();
    const auto& dsp = ctrl.dspState();
    const int focused = static_cast<int>(ctrl.focusedSettingsItem());
    const bool wifiConnected = (net.linkState == NetLinkState::Connected);
    const std::string activeName = dsp.displayPresetName(ctrl.activePresetIndex());

    // Fast FNV-1a diff hash -> zero redundant LVGL invalidations on idle 1 Hz sync ticks!
    uint32_t h = 2166136261u;
    auto mix = [&h](uint32_t v) { h ^= v; h *= 16777619u; };
    mix(static_cast<uint32_t>(focused));
    mix(static_cast<uint32_t>(s.buzzer));
    mix(static_cast<uint32_t>(s.brightness));
    mix(static_cast<uint32_t>(s.autoDimSec));
    mix(static_cast<uint32_t>(s.autoReturnSec));
    mix(wifiConnected ? 1u : 0u);
    for (char c : activeName) mix(static_cast<uint8_t>(c));
    if (h == lastSettingsHash_ && lastSettingsHash_ != 0) {
        return;
    }
    lastSettingsHash_ = h ? h : 1u;

    char presetBuf[40];
    snprintf(presetBuf, sizeof(presetBuf), "%s  " LV_SYMBOL_RIGHT, activeName.c_str());

    const char* buzStr = (s.buzzer == BuzzerMode::Off) ? "Off"
                         : (s.buzzer == BuzzerMode::ModeSwitch ? "Mode" : "All");
    const char* briStr = (s.brightness == BrightnessPreset::Low) ? "Low"
                         : (s.brightness == BrightnessPreset::Medium ? "Med" : "High");

    char dimBuf[16];
    snprintf(dimBuf, sizeof(dimBuf), "%us", static_cast<unsigned>(s.autoDimSec));

    char retBuf[16];
    snprintf(retBuf, sizeof(retBuf), "%us", static_cast<unsigned>(s.autoReturnSec));

    const char* wifiInfoStr = wifiConnected ? "Connected" : "Searching";

    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::Presets)], presetBuf);
    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::Buzzer)], buzStr);
    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::Brightness)], briStr);
    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::AutoDim)], dimBuf);
    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::AutoReturn)], retBuf);
    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::WifiSetup)], "QR  " LV_SYMBOL_RIGHT);
    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::DeviceInfo)], wifiInfoStr);
    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::Reboot)], "");
    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::Back)], "");

    lv_obj_set_style_text_color(
        settingValLabels_[static_cast<int>(SettingsItem::DeviceInfo)],
        lv_color_hex(wifiConnected ? kColEmerald : kColMutedText), 0);

    for (int i = 0; i < kSettingsRows; ++i) {
        const bool isFocused = (i == focused);
        if (isFocused) {
            // Deep crimson horizontal glow + crisp glowing Racing Red pill border matching mockup!
            lv_obj_set_style_bg_color(settingRows_[i], lv_color_hex(kColSettingFocusL), 0);
            lv_obj_set_style_bg_grad_color(settingRows_[i], lv_color_hex(kColSettingFocusR), 0);
            lv_obj_set_style_bg_grad_dir(settingRows_[i], LV_GRAD_DIR_HOR, 0);
            lv_obj_set_style_border_color(settingRows_[i], lv_color_hex(kColRaceRed), 0);
            lv_obj_set_style_border_width(settingRows_[i], 2, 0);
        } else {
            styleCardIdle(settingRows_[i], 24);
        }

        if (i != static_cast<int>(SettingsItem::DeviceInfo)) {
            lv_obj_set_style_text_color(settingValLabels_[i],
                lv_color_hex(isFocused ? kColWhite : kColSilver), 0);
        }
    }

    updateScrollBar(settingScrollThumb_, settingUpChev_, settingDownChev_, focused, kSettingsRows);

    if (focused != lastFocusedSetting_ && focused >= 0 && focused < kSettingsRows) {
        lastFocusedSetting_ = focused;
        lv_obj_scroll_to_view(settingRows_[focused], LV_ANIM_ON);
    }
}

void ArqUi::updateWifiSetup(const NetStatusView& net) {
    const std::string payload = (net.qrPayload && net.qrPayload[0] != '\0')
                                ? std::string(net.qrPayload)
                                : std::string("WIFI:T:nopass;S:Goldhorn-Arq-Setup;;");
    if (payload != lastQrPayload_) {
        lastQrPayload_ = payload;
        lv_qrcode_update(qrWidget_, payload.c_str(), payload.size());
    }

    if (net.portalClients != lastWifiPortalClients_) {
        lastWifiPortalClients_ = net.portalClients;
        if (net.portalClients > 0) {
            lv_obj_set_style_text_color(wifiSetupStatusLabel_, lv_color_hex(kColEmerald), 0);
            lv_label_set_text(wifiSetupStatusLabel_, "Phone Joined — Save on Phone");
        } else {
            lv_obj_set_style_text_color(wifiSetupStatusLabel_, lv_color_hex(kColSilver), 0);
            lv_label_set_text(wifiSetupStatusLabel_, "AP: Goldhorn-Arq-Setup");
        }
    }
}

void ArqUi::updateOverlays(const ControllerState& ctrl, const NetStatusView& /*net*/) {
    const bool switching = ctrl.isPresetSwitching();
    if (switching != lastPresetSwitching_) {
        lastPresetSwitching_ = switching;
        if (switching) {
            lv_obj_clear_flag(presetHaloSpinner_, LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(presetHaloSpinner_, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

UiTapResult ArqUi::hitTestTap(int16_t x, int16_t y, const ControllerState& ctrl) const {
    UiTapResult res{};
    const ScreenId scr = ctrl.screen();

    // Settings and Presets are strictly rotary wheel + press only (no touch navigation/selection!)
    if (scr == ScreenId::Settings || scr == ScreenId::Presets) {
        return res;
    }

    if (scr == ScreenId::MasterVolume || scr == ScreenId::SubVolume) {
        // Mute/unmute happens ONLY via double-tap on Master Volume
        // Tap bottom ARQ PRO emblem to open Settings
        if (y >= 304 && x >= 90 && x <= 300) {
            res.action = UiTapAction::OpenSettings;
            return res;
        }
        return res;
    }

    return res;
}

void ArqUi::loop(bool dspReady) {
    const uint32_t now = millis();

    if (bootPlayer_.isActive()) {
        if (!bootPlayer_.update(now, dspReady)) {
            lv_obj_invalidate(scr_);
            lv_timer_handler();
        }
        return;
    }

    // Silky 60fps spring damper driving BOTH the arc and crisp radial white needle!
    const uint32_t dtMs = now - lastArcTickMs_;
    if (dtMs >= 12) {
        lastArcTickMs_ = now;
        const float dt = std::min(0.05f, static_cast<float>(dtMs) * 0.001f);
        const float diff = arcTarget_ - arcCurrent_;
        if (fabsf(diff) < 1.5f) {
            arcCurrent_ = arcTarget_;
        } else {
            const float alpha = 1.0f - expf(-24.0f * dt);
            arcCurrent_ += diff * alpha;
        }

        const int32_t nextInt = static_cast<int32_t>(lroundf(arcCurrent_));
        if (nextInt != arcDrawnInt_ &&
            (lastScreen_ == ScreenId::MasterVolume || lastScreen_ == ScreenId::SubVolume)) {
            arcDrawnInt_ = nextInt;
            lv_arc_set_value(arc_, static_cast<int16_t>(nextInt));
            updateNeedleGeometry(arcCurrent_, needleShouldShow_);
        }
    }

    lv_timer_handler();
}

bool ArqUi::captureScreenshot(Stream& out) {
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

}  // namespace goldhorn
