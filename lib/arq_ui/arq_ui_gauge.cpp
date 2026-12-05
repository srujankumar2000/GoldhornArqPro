#include "arq_ui.h"
#include "arq_ui_theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

LV_FONT_DECLARE(arq_font_sport_112);
LV_IMG_DECLARE(arq_img_arq_pro);
LV_IMG_DECLARE(arq_img_goldhorn);
LV_IMG_DECLARE(arq_img_stripes);
LV_IMG_DECLARE(arq_img_mute_text);
LV_IMG_DECLARE(arq_txt_master);
LV_IMG_DECLARE(arq_txt_subwoofer);
LV_IMG_DECLARE(arq_txt_volume_sub);

namespace goldhorn {

using namespace ui;

void ArqUi::buildRoot() {
    scr_ = lv_scr_act();
    lv_obj_remove_style_all(scr_);
    lv_obj_set_style_bg_color(scr_, lv_color_hex(kColBlack), 0);
    lv_obj_set_style_bg_opa(scr_, LV_OPA_COVER, 0);
    lv_obj_clear_flag(scr_, LV_OBJ_FLAG_SCROLLABLE);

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

    // 1. Smooth Motorsport 276-deg Arc & White Radial Needle (created FIRST -> opaque valueLabel_ on top skips arc redraw!)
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

    needleLine_ = lv_line_create(gaugeLayer_);
    lv_obj_remove_style_all(needleLine_);
    lv_obj_set_pos(needleLine_, 0, 0);
    lv_obj_set_size(needleLine_, 1, 1);
    lv_obj_set_style_line_color(needleLine_, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_line_width(needleLine_, 5, 0);
    lv_obj_set_style_line_rounded(needleLine_, false, 0);
    lv_obj_clear_flag(needleLine_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(needleLine_, LV_OBJ_FLAG_HIDDEN);

    // 2. Motorsport Header: /// + italic "MASTER"/"SUBWOOFER" + spaced italic "V O L U M E"
    gaugeStripesImg_ = createAlphaImg(gaugeLayer_, &arq_img_stripes, kColRaceRed);
    lv_obj_align(gaugeStripesImg_, LV_ALIGN_TOP_MID, 0, 74);

    gaugeTitleImg_ = createAlphaImg(gaugeLayer_, &arq_txt_master, kColWhite);
    lv_obj_align(gaugeTitleImg_, LV_ALIGN_TOP_MID, 0, 93);

    gaugeSubImg_ = createAlphaImg(gaugeLayer_, &arq_txt_volume_sub, 0xAEB6C4);
    lv_obj_align(gaugeSubImg_, LV_ALIGN_TOP_MID, 0, 123);
    lv_obj_update_layout(gaugeSubImg_);

    divLeft_ = lv_obj_create(gaugeLayer_);
    lv_obj_remove_style_all(divLeft_);
    lv_obj_set_size(divLeft_, 34, 4);
    lv_obj_set_style_radius(divLeft_, 2, 0);
    lv_obj_set_style_bg_color(divLeft_, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_bg_opa(divLeft_, LV_OPA_COVER, 0);
    lv_obj_align_to(divLeft_, gaugeSubImg_, LV_ALIGN_OUT_LEFT_MID, -12, 0);

    divRight_ = lv_obj_create(gaugeLayer_);
    lv_obj_remove_style_all(divRight_);
    lv_obj_set_size(divRight_, 34, 4);
    lv_obj_set_style_radius(divRight_, 2, 0);
    lv_obj_set_style_bg_color(divRight_, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_bg_opa(divRight_, LV_OPA_COVER, 0);
    lv_obj_align_to(divRight_, gaugeSubImg_, LV_ALIGN_OUT_RIGHT_MID, 12, 0);

    // 3. Giant 110px Eurostile Black Italic Readout wrapped in a 2-stage clipping container:
    //    - Inner valueClip_ [52..335, 158..243] (284x86) clips lv_label's font_h/4 ext_draw_size;
    //      lv_obj_get_transformed_area (+5px) + rounder_cb yields [46..341, 152..249].
    //    - Outer opaque valueBox_ [46..343, 150..249] (298x100) fully contains [46..341, 152..249],
    //      triggering LVGL's LV_COVER_RES_COVER fast-path to skip arc_ & outerBezelRing_ 100%!
    valueBox_ = lv_obj_create(gaugeLayer_);
    lv_obj_remove_style_all(valueBox_);
    lv_obj_set_size(valueBox_, 298, 100);
    lv_obj_set_style_bg_color(valueBox_, lv_color_hex(kColBlack), 0);
    lv_obj_set_style_bg_opa(valueBox_, LV_OPA_COVER, 0);
    lv_obj_clear_flag(valueBox_, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(valueBox_, LV_ALIGN_CENTER, 0, 5);

    lv_obj_t* valueClip = lv_obj_create(valueBox_);
    lv_obj_remove_style_all(valueClip);
    lv_obj_set_size(valueClip, 284, 86);
    lv_obj_set_style_bg_opa(valueClip, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(valueClip, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(valueClip, LV_ALIGN_CENTER, -1, 1);

    valueLabel_ = lv_label_create(valueClip);
    lv_obj_set_style_text_font(valueLabel_, &arq_font_sport_112, 0);
    lv_obj_set_style_text_color(valueLabel_, lv_color_hex(kColWhite), 0);
    lv_obj_set_width(valueLabel_, 284);
    lv_label_set_long_mode(valueLabel_, LV_LABEL_LONG_CLIP);
    lv_obj_set_style_text_align(valueLabel_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(valueLabel_, "30");
    lv_obj_center(valueLabel_);

    muteTextImg_ = createAlphaImg(gaugeLayer_, &arq_img_mute_text, kColRaceRed);
    lv_obj_align(muteTextImg_, LV_ALIGN_CENTER, 0, 6);
    lv_obj_add_flag(muteTextImg_, LV_OBJ_FLAG_HIDDEN);

    // 4. "ARQ [PRO]" Emblem at Bottom
    arqProImg_ = lv_img_create(gaugeLayer_);
    lv_obj_remove_style_all(arqProImg_);
    lv_img_set_src(arqProImg_, &arq_img_arq_pro);
    lv_obj_align(arqProImg_, LV_ALIGN_BOTTOM_MID, 0, -52);
}

void ArqUi::buildOverlays() {
    // Preset Switching Halo (driven strictly when switching -> 0 idle LVGL anim overhead)
    presetHaloArc_ = lv_arc_create(scr_);
    lv_obj_set_size(presetHaloArc_, 376, 376);
    lv_obj_center(presetHaloArc_);
    lv_arc_set_bg_angles(presetHaloArc_, 0, 360);
    lv_arc_set_angles(presetHaloArc_, 0, 95);
    lv_arc_set_rotation(presetHaloArc_, 0);
    lv_obj_clear_flag(presetHaloArc_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_opa(presetHaloArc_, LV_OPA_TRANSP, LV_PART_MAIN);
    lv_obj_set_style_arc_color(presetHaloArc_, lv_color_hex(kColRaceRed), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(presetHaloArc_, 5, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(presetHaloArc_, true, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(presetHaloArc_, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_set_style_pad_all(presetHaloArc_, 0, LV_PART_KNOB);
    lv_obj_add_flag(presetHaloArc_, LV_OBJ_FLAG_HIDDEN);

    // Full-screen pitch-black Reconnecting / Connecting lockout overlay (zero CPU when hidden)
    reconnectingLayer_ = lv_obj_create(scr_);
    lv_obj_remove_style_all(reconnectingLayer_);
    lv_obj_set_size(reconnectingLayer_, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_center(reconnectingLayer_);
    lv_obj_set_style_bg_color(reconnectingLayer_, lv_color_hex(kColBlack), 0);
    lv_obj_set_style_bg_opa(reconnectingLayer_, LV_OPA_COVER, 0);
    lv_obj_clear_flag(reconnectingLayer_, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(reconnectingLayer_, LV_OBJ_FLAG_HIDDEN);

    reconnArc_ = lv_arc_create(reconnectingLayer_);
    lv_obj_set_size(reconnArc_, kArcSize, kArcSize);
    lv_obj_center(reconnArc_);
    lv_arc_set_bg_angles(reconnArc_, 0, 360);
    lv_arc_set_angles(reconnArc_, 0, 75);
    lv_arc_set_rotation(reconnArc_, 0);
    lv_obj_clear_flag(reconnArc_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_color(reconnArc_, lv_color_hex(0x181A1F), LV_PART_MAIN);
    lv_obj_set_style_arc_width(reconnArc_, 8, LV_PART_MAIN);
    lv_obj_set_style_arc_color(reconnArc_, lv_color_hex(kColRaceRed), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(reconnArc_, 8, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(reconnArc_, true, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(reconnArc_, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_set_style_pad_all(reconnArc_, 0, LV_PART_KNOB);

    lv_obj_t* reconnBrand = createAlphaImg(reconnectingLayer_, &arq_img_goldhorn, kColWhite);
    lv_obj_align(reconnBrand, LV_ALIGN_TOP_MID, 0, 77);

    lv_obj_t* wifiIcon = lv_label_create(reconnectingLayer_);
    lv_obj_set_style_text_font(wifiIcon, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(wifiIcon, lv_color_hex(kColRaceRed), 0);
    lv_label_set_text(wifiIcon, LV_SYMBOL_WIFI);
    lv_obj_align(wifiIcon, LV_ALIGN_CENTER, 0, -56);

    reconnTitleLabel_ = lv_label_create(reconnectingLayer_);
    lv_obj_set_style_text_font(reconnTitleLabel_, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_letter_space(reconnTitleLabel_, 2, 0);
    lv_obj_set_style_text_color(reconnTitleLabel_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(reconnTitleLabel_, "RECONNECTING");
    lv_obj_align(reconnTitleLabel_, LV_ALIGN_CENTER, 0, -18);

    reconnStatusLabel_ = lv_label_create(reconnectingLayer_);
    lv_obj_set_style_text_font(reconnStatusLabel_, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(reconnStatusLabel_, lv_color_hex(kColSilver), 0);
    lv_label_set_text(reconnStatusLabel_, "Connecting Wi-Fi...");
    lv_obj_align(reconnStatusLabel_, LV_ALIGN_CENTER, 0, 18);

    reconnSsidLabel_ = lv_label_create(reconnectingLayer_);
    lv_obj_set_style_text_font(reconnSsidLabel_, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(reconnSsidLabel_, lv_color_hex(kColMutedText), 0);
    lv_obj_set_width(reconnSsidLabel_, 240);
    lv_label_set_long_mode(reconnSsidLabel_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(reconnSsidLabel_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(reconnSsidLabel_, "");
    lv_obj_align(reconnSsidLabel_, LV_ALIGN_CENTER, 0, 48);

    lv_obj_t* hintLbl = lv_label_create(reconnectingLayer_);
    lv_obj_set_style_text_font(hintLbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_letter_space(hintLbl, 1, 0);
    lv_obj_set_style_text_color(hintLbl, lv_color_hex(kColSilver), 0);
    lv_obj_set_style_text_align(hintLbl, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(hintLbl, "HOLD KNOB FOR\nWI-FI SETUP");
    lv_obj_align(hintLbl, LV_ALIGN_BOTTOM_MID, 0, -60);
}

void ArqUi::updateNeedleGeometry(lv_obj_t* lineObj, lv_point_t* pts, float arcScaledVal, bool visible) {
    if (!lineObj || !pts) return;
    if (!visible) {
        if (!lv_obj_has_flag(lineObj, LV_OBJ_FLAG_HIDDEN)) {
            lv_obj_add_flag(lineObj, LV_OBJ_FLAG_HIDDEN);
        }
        return;
    }

    const float frac = constrain(arcScaledVal / static_cast<float>(kArcScaleMax), 0.0f, 1.0f);
    const float deg = static_cast<float>(kArcStartDeg) + frac * static_cast<float>(kArcSweepDeg);
    const float rad = deg * 0.0174532925f;
    const float c = cosf(rad);
    const float s = sinf(rad);

    constexpr float kCx = LCD_WIDTH * 0.5f;
    constexpr float kCy = LCD_HEIGHT * 0.5f;
    constexpr float kRInner = kArcMidRadius - 10.0f;
    constexpr float kROuter = kArcMidRadius + 10.0f;
    constexpr lv_coord_t kPad = 5;  // Covers 5px stroke + anti-aliasing without invalidating full 390x390 screen

    const lv_coord_t x0 = static_cast<lv_coord_t>(lroundf(kCx + c * kRInner));
    const lv_coord_t y0 = static_cast<lv_coord_t>(lroundf(kCy + s * kRInner));
    const lv_coord_t x1 = static_cast<lv_coord_t>(lroundf(kCx + c * kROuter));
    const lv_coord_t y1 = static_cast<lv_coord_t>(lroundf(kCy + s * kROuter));

    const lv_coord_t minX = std::min(x0, x1) - kPad;
    const lv_coord_t minY = std::min(y0, y1) - kPad;
    const lv_coord_t maxX = std::max(x0, x1) + kPad;
    const lv_coord_t maxY = std::max(y0, y1) + kPad;

    pts[0].x = x0 - minX;
    pts[0].y = y0 - minY;
    pts[1].x = x1 - minX;
    pts[1].y = y1 - minY;

    lv_obj_set_pos(lineObj, minX, minY);
    lv_obj_set_size(lineObj, maxX - minX + 1, maxY - minY + 1);
    lv_line_set_points(lineObj, pts, 2);
    if (lv_obj_has_flag(lineObj, LV_OBJ_FLAG_HIDDEN)) {
        lv_obj_clear_flag(lineObj, LV_OBJ_FLAG_HIDDEN);
    }
}

void ArqUi::updateGauge(const ControllerState& ctrl) {
    const bool isSub = (ctrl.screen() == ScreenId::SubVolume);
    const bool muted = (!isSub && ctrl.isMuted());
    const int visualMode = muted ? 2 : (isSub ? 1 : 0);

    const int val = isSub ? ctrl.displayedSubVolume() : ctrl.displayedMasterVolume();
    const int minV = isSub ? ctrl.subMin() : 0;
    const int maxV = isSub ? std::max(minV + 1, ctrl.subMax()) : ctrl.masterMax();
    const float frac = static_cast<float>(val - minV) / static_cast<float>(maxV - minV);
    arcTarget_ = muted ? 0.0f : (frac * static_cast<float>(kArcScaleMax));
    needleShouldShow_ = (!muted && val > minV);

    const bool showPercent = (ctrl.settings().volumeDisplay == VolumeDisplayMode::Percent);
    const int displayVal = showPercent ? static_cast<int>(lroundf(frac * 100.0f)) : (muted ? 0 : val);
    const int displayKey = (showPercent ? 1000 : 0) + displayVal;
    char valBuf[16];
    if (showPercent) {
        snprintf(valBuf, sizeof(valBuf), "%d%%", displayVal);
    } else {
        snprintf(valBuf, sizeof(valBuf), "%d", displayVal);
    }

    if (visualMode != lastGaugeVisualMode_) {
        const int prevVisualMode = lastGaugeVisualMode_;
        lastGaugeVisualMode_ = visualMode;

        // Snap accent color immediately on frame 1 so the arc sweep glides at 60fps (no 122K px per-frame color morph)
        const lv_color_t accent = lv_color_hex(isSub ? kColSubCyan : kColRaceRed);
        lv_obj_set_style_arc_color(arc_, accent, LV_PART_INDICATOR);
        lv_obj_set_style_bg_color(divLeft_, accent, 0);
        lv_obj_set_style_bg_color(divRight_, accent, 0);

        lv_img_set_src(gaugeTitleImg_, isSub ? &arq_txt_subwoofer : &arq_txt_master);
        lv_obj_align(gaugeTitleImg_, LV_ALIGN_TOP_MID, 0, 93);
        lv_obj_set_style_text_color(valueLabel_, lv_color_hex(kColWhite), 0);

        if (muted) {
            lv_obj_add_flag(valueBox_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_clear_flag(muteTextImg_, LV_OBJ_FLAG_HIDDEN);
            if (prevVisualMode == 0 && !bootPlayer_.isActive()) {
                animateMutePop(true);
            }
        } else {
            lv_obj_clear_flag(valueBox_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_add_flag(muteTextImg_, LV_OBJ_FLAG_HIDDEN);
            if (prevVisualMode == 2 && !bootPlayer_.isActive()) {
                animateMutePop(false);
            }
        }
    }

    if (displayKey != lastDisplayedVal_) {
        lastDisplayedVal_ = displayKey;
        // Compensate italic right overhang (+13px past adv_w) when displaying plain numbers without '%'
        lv_obj_align(valueLabel_, LV_ALIGN_CENTER, showPercent ? 0 : -8, 0);
        lv_label_set_text(valueLabel_, valBuf);
    }
}

void ArqUi::updateOverlays(const ControllerState& ctrl, const NetStatusView& net) {
    const bool showReconn = ctrl.showReconnectingOverlay();
    if (showReconn != reconnVisible_) {
        reconnVisible_ = showReconn;
        if (reconnVisible_) {
            reconnAngle_ = 0;
            lastReconnTickMs_ = millis();
            lastReconnHash_ = 0;
            if (reconnArc_) lv_arc_set_rotation(reconnArc_, 0);
            if (reconnectingLayer_) {
                lv_obj_clear_flag(reconnectingLayer_, LV_OBJ_FLAG_HIDDEN);
                lv_obj_move_foreground(reconnectingLayer_);
            }
            if (outerBezelRing_) lv_obj_move_foreground(outerBezelRing_);
        } else {
            if (reconnectingLayer_) lv_obj_add_flag(reconnectingLayer_, LV_OBJ_FLAG_HIDDEN);
            cancelAllLayerAnims(layerForScreen(ctrl.screen()), nullptr);
            if (outerBezelRing_) lv_obj_move_background(outerBezelRing_);
        }
    }

    if (reconnVisible_) {
        const char* ssid = (net.ssid && net.ssid[0] != '\0') ? net.ssid : "";
        Fnv1a hash;
        hash.mix(ctrl.everConnected() ? 1u : 0u);
        hash.mix(static_cast<uint32_t>(net.linkState));
        hash.mixStr(ssid);
        const uint32_t h = hash.finish();

        if (h != lastReconnHash_) {
            lastReconnHash_ = h;
            lv_label_set_text(reconnTitleLabel_, ctrl.everConnected() ? "RECONNECTING" : "CONNECTING");
            const char* statusStr = "Connecting Wi-Fi...";
            if (net.linkState == NetLinkState::ConnectingDsp) statusStr = "Connecting DSP...";
            else if (net.linkState == NetLinkState::NoCredentials) statusStr = "No Wi-Fi Saved";
            lv_label_set_text(reconnStatusLabel_, statusStr);
            lv_label_set_text(reconnSsidLabel_, ssid);
        }
    }

    const bool switching = !reconnVisible_ && ctrl.isPresetSwitching();
    if (switching != lastPresetSwitching_) {
        lastPresetSwitching_ = switching;
        if (switching) {
            presetHaloAngle_ = 0;
            lastHaloTickMs_ = millis();
            lv_arc_set_rotation(presetHaloArc_, 0);
            lv_obj_clear_flag(presetHaloArc_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(presetHaloArc_);
        } else {
            lv_obj_add_flag(presetHaloArc_, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void ArqUi::showHighTempWarning(float tempC) {
    if (!scr_) return;
    stopBootAnimation();
    cancelSlideTransition(false);

    // Built strictly on-demand right before thermal deep sleep -> 0 bytes LVGL RAM during normal driving!
    lv_obj_t* layer = lv_obj_create(scr_);
    lv_obj_remove_style_all(layer);
    lv_obj_set_size(layer, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_center(layer);
    lv_obj_set_style_bg_color(layer, lv_color_hex(kColBlack), 0);
    lv_obj_set_style_bg_opa(layer, LV_OPA_COVER, 0);
    lv_obj_clear_flag(layer, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t* ring = lv_obj_create(layer);
    lv_obj_remove_style_all(ring);
    lv_obj_set_size(ring, kArcSize, kArcSize);
    lv_obj_center(ring);
    lv_obj_set_style_radius(ring, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(ring, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(ring, 8, 0);
    lv_obj_set_style_border_color(ring, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_border_opa(ring, LV_OPA_COVER, 0);

    lv_obj_t* warnIcon = lv_label_create(layer);
    lv_obj_set_style_text_font(warnIcon, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(warnIcon, lv_color_hex(kColRaceRed), 0);
    lv_label_set_text(warnIcon, LV_SYMBOL_WARNING);
    lv_obj_align(warnIcon, LV_ALIGN_CENTER, 0, -96);

    lv_obj_t* title = lv_label_create(layer);
    lv_obj_set_style_text_font(title, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_letter_space(title, 2, 0);
    lv_obj_set_style_text_color(title, lv_color_hex(kColWhite), 0);
    lv_label_set_text(title, "HIGH TEMP");
    lv_obj_align(title, LV_ALIGN_CENTER, 0, -52);

    char tempBuf[16];
    snprintf(tempBuf, sizeof(tempBuf), "%d C", static_cast<int>(lroundf(tempC)));
    lv_obj_t* tempLbl = lv_label_create(layer);
    lv_obj_set_style_text_font(tempLbl, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_letter_space(tempLbl, 2, 0);
    lv_obj_set_style_text_color(tempLbl, lv_color_hex(kColRaceRed), 0);
    lv_label_set_text(tempLbl, tempBuf);
    lv_obj_align(tempLbl, LV_ALIGN_CENTER, 0, -8);

    lv_obj_t* sub = lv_label_create(layer);
    lv_obj_set_style_text_font(sub, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(sub, lv_color_hex(kColSilver), 0);
    lv_obj_set_style_text_align(sub, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(sub, "THERMAL PROTECTION\nCOOLING DOWN");
    lv_obj_align(sub, LV_ALIGN_CENTER, 0, 44);

    lv_obj_t* foot = lv_label_create(layer);
    lv_obj_set_style_text_font(foot, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_letter_space(foot, 1, 0);
    lv_obj_set_style_text_color(foot, lv_color_hex(kColRaceRed), 0);
    lv_label_set_text(foot, "SHUTTING DOWN...");
    lv_obj_align(foot, LV_ALIGN_BOTTOM_MID, 0, -64);

    lv_obj_move_foreground(layer);
    if (outerBezelRing_) lv_obj_move_foreground(outerBezelRing_);
    lv_obj_invalidate(scr_);
    lv_refr_now(nullptr);
}

}  // namespace goldhorn
