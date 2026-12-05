#include "arq_ui.h"
#include "arq_ui_theme.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

LV_IMG_DECLARE(arq_img_stripes);
LV_IMG_DECLARE(arq_txt_wifi);
LV_IMG_DECLARE(arq_txt_bluetooth);
LV_FONT_DECLARE(arq_font_sport_112);

namespace goldhorn {

using namespace ui;

void ArqUi::buildWifiMenuLayer() {
    wifiMenuLayer_ = lv_obj_create(scr_);
    styleTransparentLayer(wifiMenuLayer_);
    lv_obj_add_flag(wifiMenuLayer_, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t* stripes = createAlphaImg(wifiMenuLayer_, &arq_img_stripes, kColRaceRed);
    lv_obj_align(stripes, LV_ALIGN_TOP_MID, 0, 24);
    lv_obj_t* hdrTxt = createAlphaImg(wifiMenuLayer_, &arq_txt_wifi, kColWhite);
    lv_obj_align(hdrTxt, LV_ALIGN_TOP_MID, 0, 50);

    // Clean borderless hero status area (extra breathing room above title, no Wi-Fi icon)
    wifiHeroCard_ = lv_obj_create(wifiMenuLayer_);
    lv_obj_remove_style_all(wifiHeroCard_);
    lv_obj_set_size(wifiHeroCard_, 286, 66);
    lv_obj_set_style_bg_opa(wifiHeroCard_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(wifiHeroCard_, 0, 0);
    lv_obj_clear_flag(wifiHeroCard_, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(wifiHeroCard_, LV_ALIGN_TOP_MID, 0, 84);

    wifiHeroTitle_ = lv_label_create(wifiHeroCard_);
    lv_obj_set_style_text_font(wifiHeroTitle_, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_color(wifiHeroTitle_, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_text_letter_space(wifiHeroTitle_, 1, 0);
    lv_label_set_text(wifiHeroTitle_, "NOT CONNECTED");
    lv_obj_align(wifiHeroTitle_, LV_ALIGN_TOP_MID, 0, 0);

    wifiMenuStatusLabel_ = lv_label_create(wifiHeroCard_);
    lv_obj_set_style_text_font(wifiMenuStatusLabel_, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(wifiMenuStatusLabel_, lv_color_hex(kColSilver), 0);
    lv_obj_set_width(wifiMenuStatusLabel_, 264);
    lv_label_set_long_mode(wifiMenuStatusLabel_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(wifiMenuStatusLabel_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(wifiMenuStatusLabel_, "No Wi-Fi Saved");
    lv_obj_align(wifiMenuStatusLabel_, LV_ALIGN_TOP_MID, 0, 28);

    // 3 amber progress dots inside hero card when Connecting
    for (int d = 0; d < 3; ++d) {
        lv_obj_t* dot = lv_obj_create(wifiHeroCard_);
        lv_obj_remove_style_all(dot);
        lv_obj_set_size(dot, 8, 8);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(d < 2 ? 0xFFA726 : 0x5C3D10), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_align(dot, LV_ALIGN_BOTTOM_MID, (d - 1) * 16, 0);
        lv_obj_add_flag(dot, LV_OBJ_FLAG_HIDDEN);
        wifiConnDots_[d] = dot;
    }

    // Action pills matching Settings pill shape & font (280x50, radius 25, montserrat_22)
    for (int i = 0; i < kWifiActionBtns; ++i) {
        lv_obj_t* row = lv_obj_create(wifiMenuLayer_);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, 280, 50);
        styleCardIdle(row, 25);
        lv_obj_set_style_pad_hor(row, 16, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

        lv_obj_t* iconLbl = lv_label_create(row);
        lv_obj_set_style_text_font(iconLbl, &lv_font_montserrat_22, 0);
        lv_obj_set_style_text_color(iconLbl, lv_color_hex(kColWhite), 0);
        lv_obj_align(iconLbl, LV_ALIGN_LEFT_MID, 2, 0);

        lv_obj_t* keyLbl = lv_label_create(row);
        lv_obj_set_style_text_font(keyLbl, &lv_font_montserrat_22, 0);
        lv_obj_set_style_text_color(keyLbl, lv_color_hex(kColWhite), 0);
        lv_obj_align(keyLbl, LV_ALIGN_LEFT_MID, 34, 0);

        lv_obj_t* valLbl = lv_label_create(row);
        lv_obj_set_style_text_font(valLbl, &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_color(valLbl, lv_color_hex(kColSilver), 0);
        lv_obj_align(valLbl, LV_ALIGN_RIGHT_MID, 0, 0);

        wifiMenuRows_[i] = row;
        wifiMenuIconLabels_[i] = iconLbl;
        wifiMenuKeyLabels_[i] = keyLbl;
        wifiMenuValLabels_[i] = valLbl;
    }

    // Circular side-by-side Back & Home buttons matching circular AMOLED bezel
    lv_obj_t* wifiNavRow = lv_obj_create(wifiMenuLayer_);
    lv_obj_remove_style_all(wifiNavRow);
    lv_obj_set_size(wifiNavRow, 200, 84);
    lv_obj_set_layout(wifiNavRow, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(wifiNavRow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(wifiNavRow, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(wifiNavRow, 20, 0);
    lv_obj_clear_flag(wifiNavRow, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(wifiNavRow, LV_ALIGN_TOP_MID, 0, 278);

    wifiBackBtn_ = createCircleNavBtn(wifiNavRow, LV_SYMBOL_LEFT, "BACK", &wifiBackLabel_);
    wifiHomeBtn_ = createCircleNavBtn(wifiNavRow, LV_SYMBOL_HOME, "HOME", &wifiHomeLabel_);

    // Full-screen confirmation modal for Forget Network
    wifiForgetPopup_ = lv_obj_create(wifiMenuLayer_);
    lv_obj_remove_style_all(wifiForgetPopup_);
    lv_obj_set_size(wifiForgetPopup_, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_center(wifiForgetPopup_);
    lv_obj_set_style_bg_color(wifiForgetPopup_, lv_color_hex(kColBlack), 0);
    lv_obj_set_style_bg_opa(wifiForgetPopup_, LV_OPA_COVER, 0);
    lv_obj_clear_flag(wifiForgetPopup_, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(wifiForgetPopup_, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t* wIcon = lv_label_create(wifiForgetPopup_);
    lv_obj_set_style_text_font(wIcon, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(wIcon, lv_color_hex(kColRaceRed), 0);
    lv_label_set_text(wIcon, LV_SYMBOL_WARNING);
    lv_obj_align(wIcon, LV_ALIGN_TOP_MID, 0, 50);

    lv_obj_t* wTitle = lv_label_create(wifiForgetPopup_);
    lv_obj_set_style_text_font(wTitle, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_color(wTitle, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_text_letter_space(wTitle, 1, 0);
    lv_label_set_text(wTitle, "FORGET NETWORK?");
    lv_obj_align(wTitle, LV_ALIGN_TOP_MID, 0, 90);

    lv_obj_t* wBody = lv_label_create(wifiForgetPopup_);
    lv_obj_set_style_text_font(wBody, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(wBody, lv_color_hex(kColSilver), 0);
    lv_obj_set_style_text_align(wBody, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(wBody, 4, 0);
    lv_label_set_text(wBody, "Saved Wi-Fi will be cleared.\nUse QR setup to connect again.");
    lv_obj_align(wBody, LV_ALIGN_TOP_MID, 0, 128);

    static const char* kForgetBtnText[2] = {"Cancel", LV_SYMBOL_TRASH "  Forget"};
    for (int i = 0; i < 2; ++i) {
        lv_obj_t* btn = lv_obj_create(wifiForgetPopup_);
        lv_obj_remove_style_all(btn);
        lv_obj_set_size(btn, 250, 54);
        styleCardIdle(btn, 20);
        lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_align(btn, LV_ALIGN_TOP_MID, 0, 198 + i * 66);

        lv_obj_t* lbl = lv_label_create(btn);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_22, 0);
        lv_obj_set_style_text_color(lbl, lv_color_hex(i == 1 ? kColRaceRed : kColWhite), 0);
        lv_label_set_text(lbl, kForgetBtnText[i]);
        lv_obj_center(lbl);

        wifiForgetBtns_[i] = btn;
        wifiForgetBtnLabels_[i] = lbl;
    }
}

void ArqUi::updateWifiMenu(const ControllerState& ctrl, const NetStatusView& net) {
    const int focused = ctrl.focusedWifiRowIndex();
    const auto st = ctrl.wifiUiState();
    const bool hasSaved = ctrl.wifiHasSaved();
    const bool forgetOpen = ctrl.isWifiForgetPopupOpen();
    const int forgetIdx = ctrl.wifiForgetPopupIndex();
    const char* ssid = (net.ssid && net.ssid[0] != '\0') ? net.ssid : "";

    Fnv1a hash;
    hash.mix(static_cast<uint32_t>(focused));
    hash.mix(static_cast<uint32_t>(st));
    hash.mix(hasSaved ? 1u : 0u);
    hash.mix(forgetOpen ? 1u : 0u);
    hash.mix(static_cast<uint32_t>(forgetIdx));
    hash.mixStr(ssid);
    const uint32_t h = hash.finish();
    if (h == lastWifiMenuHash_) {
        return;
    }
    lastWifiMenuHash_ = h;

    constexpr uint32_t kColAmber = 0xFFA726;

    // 1. Update borderless hero status per state (Green Connected / Amber Connecting / Red Not Connected)
    if (st == WifiUiState::Connected) {
        lv_label_set_text(wifiHeroTitle_, "CONNECTED");
        lv_obj_set_style_text_color(wifiHeroTitle_, lv_color_hex(kColEmerald), 0);
        lv_label_set_text(wifiMenuStatusLabel_, ssid[0] ? ssid : "Goldhorn DSP");
        lv_obj_set_style_text_color(wifiMenuStatusLabel_, lv_color_hex(kColWhite), 0);
        for (int d = 0; d < 3; ++d) lv_obj_add_flag(wifiConnDots_[d], LV_OBJ_FLAG_HIDDEN);
    } else if (st == WifiUiState::Connecting) {
        lv_label_set_text(wifiHeroTitle_, "CONNECTING...");
        lv_obj_set_style_text_color(wifiHeroTitle_, lv_color_hex(kColAmber), 0);
        lv_label_set_text(wifiMenuStatusLabel_, ssid[0] ? ssid : "Searching...");
        lv_obj_set_style_text_color(wifiMenuStatusLabel_, lv_color_hex(kColWhite), 0);
        for (int d = 0; d < 3; ++d) lv_obj_clear_flag(wifiConnDots_[d], LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_label_set_text(wifiHeroTitle_, "NOT CONNECTED");
        lv_obj_set_style_text_color(wifiHeroTitle_, lv_color_hex(kColRaceRed), 0);
        lv_label_set_text(wifiMenuStatusLabel_, ssid[0] ? ssid : "No Wi-Fi Saved");
        lv_obj_set_style_text_color(wifiMenuStatusLabel_, lv_color_hex(ssid[0] ? kColWhite : kColMutedText), 0);
        for (int d = 0; d < 3; ++d) lv_obj_add_flag(wifiConnDots_[d], LV_OBJ_FLAG_HIDDEN);
    }

    // 2. Configure Settings-matched action pills (284x58, radius 26) + side-by-side Back/Home footer
    auto setupAction = [this, focused](int idx, lv_coord_t yTop,
                                       const char* icon, const char* text, const char* arrow,
                                       bool primaryRedIdle) {
        lv_obj_t* row = wifiMenuRows_[idx];
        lv_obj_clear_flag(row, LV_OBJ_FLAG_HIDDEN);
        lv_obj_align(row, LV_ALIGN_TOP_MID, 0, yTop);

        const bool sel = (idx == focused);
        if (sel) styleCardFocusCrimson(row, 26);
        else if (primaryRedIdle) styleCardFocusCrimson(row, 26);
        else styleCardIdle(row, 26);
        if (sel) styleCardFocusRed(row, 26);

        lv_label_set_text(wifiMenuIconLabels_[idx], icon);
        lv_label_set_text(wifiMenuKeyLabels_[idx], text);
        lv_label_set_text(wifiMenuValLabels_[idx], arrow);
        if (arrow[0] != '\0') lv_obj_clear_flag(wifiMenuValLabels_[idx], LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(wifiMenuValLabels_[idx], LV_OBJ_FLAG_HIDDEN);
        lv_obj_set_style_text_color(wifiMenuValLabels_[idx],
            lv_color_hex(sel ? kColWhite : kColSilver), 0);
    };

    int backIdx = 1;
    if (st == WifiUiState::Connected) {
        setupAction(0, 152, LV_SYMBOL_POWER, "Disconnect", LV_SYMBOL_RIGHT, false);
        setupAction(1, 208, LV_SYMBOL_TRASH, "Forget Network", LV_SYMBOL_RIGHT, false);
        backIdx = 2;
    } else if (st == WifiUiState::Connecting) {
        setupAction(0, 178, LV_SYMBOL_CLOSE, "Cancel Connect", "", false);
        lv_obj_add_flag(wifiMenuRows_[1], LV_OBJ_FLAG_HIDDEN);
        backIdx = 1;
    } else if (hasSaved) {
        setupAction(0, 152, LV_SYMBOL_REFRESH, "Reconnect", LV_SYMBOL_RIGHT, true);
        setupAction(1, 208, LV_SYMBOL_WIFI, "Setup Wi-Fi", LV_SYMBOL_RIGHT, false);
        backIdx = 2;
    } else {
        setupAction(0, 178, LV_SYMBOL_WIFI, "Setup Wi-Fi", LV_SYMBOL_RIGHT, true);
        lv_obj_add_flag(wifiMenuRows_[1], LV_OBJ_FLAG_HIDDEN);
        backIdx = 1;
    }

    styleNavPill(wifiBackBtn_, wifiBackLabel_, focused == backIdx);
    styleNavPill(wifiHomeBtn_, wifiHomeLabel_, focused == backIdx + 1);

    // 3. Forget Network confirmation modal
    if (wifiForgetPopup_) {
        if (forgetOpen) {
            for (int i = 0; i < 2; ++i) {
                const bool sel = (i == forgetIdx);
                if (sel) styleCardFocusRed(wifiForgetBtns_[i], 20);
                else styleCardIdle(wifiForgetBtns_[i], 20);
                lv_obj_set_style_text_color(wifiForgetBtnLabels_[i],
                    lv_color_hex(sel ? kColWhite : (i == 1 ? kColRaceRed : kColSilver)), 0);
            }
            lv_obj_clear_flag(wifiForgetPopup_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(wifiForgetPopup_);
        } else {
            lv_obj_add_flag(wifiForgetPopup_, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

void ArqUi::buildBluetoothMenuLayer() {
    btMenuLayer_ = lv_obj_create(scr_);
    styleTransparentLayer(btMenuLayer_);
    lv_obj_add_flag(btMenuLayer_, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t* stripes = createAlphaImg(btMenuLayer_, &arq_img_stripes, kColRaceRed);
    lv_obj_align(stripes, LV_ALIGN_TOP_MID, 0, 24);
    lv_obj_t* hdrTxt = createAlphaImg(btMenuLayer_, &arq_txt_bluetooth, kColWhite);
    lv_obj_align(hdrTxt, LV_ALIGN_TOP_MID, 0, 50);

    btUpChev_ = lv_label_create(btMenuLayer_);
    lv_obj_set_style_text_font(btUpChev_, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(btUpChev_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(btUpChev_, LV_SYMBOL_UP);
    lv_obj_align(btUpChev_, LV_ALIGN_TOP_MID, 0, 74);
    lv_obj_add_flag(btUpChev_, LV_OBJ_FLAG_HIDDEN);

    btList_ = lv_obj_create(btMenuLayer_);
    lv_obj_remove_style_all(btList_);
    lv_obj_set_size(btList_, 294, 236);
    lv_obj_align(btList_, LV_ALIGN_CENTER, -6, 12);
    lv_obj_set_layout(btList_, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(btList_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(btList_, 9, 0);
    lv_obj_set_style_pad_ver(btList_, 2, 0);
    lv_obj_set_scrollbar_mode(btList_, LV_SCROLLBAR_MODE_OFF);

    // 1. Bluetooth Master Toggle Row
    btToggleRow_ = lv_obj_create(btList_);
    lv_obj_remove_style_all(btToggleRow_);
    lv_obj_set_size(btToggleRow_, 290, 54);
    styleCardIdle(btToggleRow_, 27);
    lv_obj_set_style_pad_hor(btToggleRow_, 16, 0);
    lv_obj_clear_flag(btToggleRow_, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* btIcon = lv_label_create(btToggleRow_);
    lv_obj_set_style_text_font(btIcon, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(btIcon, lv_color_hex(kColWhite), 0);
    lv_label_set_text(btIcon, LV_SYMBOL_BLUETOOTH);
    lv_obj_align(btIcon, LV_ALIGN_LEFT_MID, 0, 0);

    lv_obj_t* btLbl = lv_label_create(btToggleRow_);
    lv_obj_set_style_text_font(btLbl, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(btLbl, lv_color_hex(kColWhite), 0);
    lv_label_set_text(btLbl, "Bluetooth");
    lv_obj_align(btLbl, LV_ALIGN_LEFT_MID, 28, 0);

    btSwitchTrack_ = lv_obj_create(btToggleRow_);
    lv_obj_remove_style_all(btSwitchTrack_);
    lv_obj_set_size(btSwitchTrack_, 50, 28);
    lv_obj_set_style_radius(btSwitchTrack_, 14, 0);
    lv_obj_set_style_bg_color(btSwitchTrack_, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_bg_opa(btSwitchTrack_, LV_OPA_COVER, 0);
    lv_obj_align(btSwitchTrack_, LV_ALIGN_RIGHT_MID, 0, 0);

    btSwitchKnob_ = lv_obj_create(btSwitchTrack_);
    lv_obj_remove_style_all(btSwitchKnob_);
    lv_obj_set_size(btSwitchKnob_, 22, 22);
    lv_obj_set_style_radius(btSwitchKnob_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(btSwitchKnob_, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_bg_opa(btSwitchKnob_, LV_OPA_COVER, 0);
    lv_obj_align(btSwitchKnob_, LV_ALIGN_RIGHT_MID, -3, 0);

    // 2. + Pair New Device Row
    btPairRow_ = lv_obj_create(btList_);
    lv_obj_remove_style_all(btPairRow_);
    lv_obj_set_size(btPairRow_, 290, 54);
    lv_obj_set_style_radius(btPairRow_, 27, 0);
    lv_obj_set_style_bg_color(btPairRow_, lv_color_hex(0x2A060A), 0);
    lv_obj_set_style_bg_grad_color(btPairRow_, lv_color_hex(0x130406), 0);
    lv_obj_set_style_bg_grad_dir(btPairRow_, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_opa(btPairRow_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(btPairRow_, 2, 0);
    lv_obj_set_style_border_color(btPairRow_, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_pad_hor(btPairRow_, 16, 0);
    lv_obj_clear_flag(btPairRow_, LV_OBJ_FLAG_SCROLLABLE);

    lv_obj_t* plusIcon = lv_label_create(btPairRow_);
    lv_obj_set_style_text_font(plusIcon, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(plusIcon, lv_color_hex(kColWhite), 0);
    lv_label_set_text(plusIcon, LV_SYMBOL_PLUS);
    lv_obj_align(plusIcon, LV_ALIGN_LEFT_MID, 0, 0);

    btPairLabel_ = lv_label_create(btPairRow_);
    lv_obj_set_style_text_font(btPairLabel_, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(btPairLabel_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(btPairLabel_, "Pair New Device");
    lv_obj_align(btPairLabel_, LV_ALIGN_LEFT_MID, 28, 0);

    btPairArrow_ = lv_label_create(btPairRow_);
    lv_obj_set_style_text_font(btPairArrow_, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(btPairArrow_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(btPairArrow_, LV_SYMBOL_RIGHT);
    lv_obj_align(btPairArrow_, LV_ALIGN_RIGHT_MID, 0, 0);

    auto makeSectionHdr = [this](const char* text) -> lv_obj_t* {
        lv_obj_t* row = lv_obj_create(btList_);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, 290, 22);
        lv_obj_set_style_bg_opa(row, LV_OPA_TRANSP, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t* bar = lv_obj_create(row);
        lv_obj_remove_style_all(bar);
        lv_obj_set_size(bar, 3, 14);
        lv_obj_set_style_radius(bar, 1, 0);
        lv_obj_set_style_bg_color(bar, lv_color_hex(kColRaceRed), 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_align(bar, LV_ALIGN_LEFT_MID, 4, 0);

        lv_obj_t* lbl = lv_label_create(row);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_letter_space(lbl, 1, 0);
        lv_obj_set_style_text_color(lbl, lv_color_hex(kColSilver), 0);
        lv_label_set_text(lbl, text);
        lv_obj_align(lbl, LV_ALIGN_LEFT_MID, 14, 0);
        lv_obj_add_flag(row, LV_OBJ_FLAG_HIDDEN);
        return row;
    };

    btConnHdr_ = makeSectionHdr("CONNECTED");
    btPairedHdr_ = makeSectionHdr("SAVED");

    // 3. Connected (max 1) & Saved Device Rows — single-line Device Name + 3 vertical dots
    for (int i = 0; i < kMaxBlePeers; ++i) {
        lv_obj_t* card = lv_obj_create(btList_);
        lv_obj_remove_style_all(card);
        lv_obj_set_size(card, 290, 48);
        styleCardIdle(card, 16);
        lv_obj_set_style_pad_hor(card, 14, 0);
        lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_add_flag(card, LV_OBJ_FLAG_HIDDEN);

        lv_obj_t* ico = lv_label_create(card);
        lv_obj_set_style_text_font(ico, &lv_font_montserrat_18, 0);
        lv_obj_set_style_text_color(ico, lv_color_hex(kColSilver), 0);
        lv_label_set_text(ico, LV_SYMBOL_AUDIO);
        lv_obj_align(ico, LV_ALIGN_LEFT_MID, 0, 0);

        lv_obj_t* nameLbl = lv_label_create(card);
        lv_obj_set_style_text_font(nameLbl, &lv_font_montserrat_18, 0);
        lv_obj_set_style_text_color(nameLbl, lv_color_hex(kColWhite), 0);
        lv_obj_set_width(nameLbl, 194);
        lv_label_set_long_mode(nameLbl, LV_LABEL_LONG_DOT);
        lv_label_set_text(nameLbl, "");
        lv_obj_align(nameLbl, LV_ALIGN_LEFT_MID, 28, 0);

        lv_obj_t* moreBtn = lv_obj_create(card);
        lv_obj_remove_style_all(moreBtn);
        lv_obj_set_size(moreBtn, 30, 30);
        lv_obj_set_style_radius(moreBtn, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(moreBtn, lv_color_hex(0x191D26), 0);
        lv_obj_set_style_bg_opa(moreBtn, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(moreBtn, 1, 0);
        lv_obj_set_style_border_color(moreBtn, lv_color_hex(0x3A404E), 0);
        lv_obj_clear_flag(moreBtn, LV_OBJ_FLAG_SCROLLABLE);
        lv_obj_align(moreBtn, LV_ALIGN_RIGHT_MID, 0, 0);

        for (int d = -1; d <= 1; ++d) {
            lv_obj_t* dot = lv_obj_create(moreBtn);
            lv_obj_remove_style_all(dot);
            lv_obj_set_size(dot, 3, 3);
            lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_color(dot, lv_color_hex(kColWhite), 0);
            lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
            lv_obj_align(dot, LV_ALIGN_CENTER, 0, d * 6);
        }

        btPeerRows_[i] = card;
        btPeerIconLabels_[i] = ico;
        btPeerNameLabels_[i] = nameLbl;
        btPeerMoreBtns_[i] = moreBtn;
    }

    // 4. Circular side-by-side Back & Home buttons with generous space above
    btNavRow_ = lv_obj_create(btList_);
    lv_obj_remove_style_all(btNavRow_);
    lv_obj_set_size(btNavRow_, 290, 102);
    lv_obj_set_style_pad_top(btNavRow_, 18, 0);
    lv_obj_set_layout(btNavRow_, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(btNavRow_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(btNavRow_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(btNavRow_, 20, 0);
    lv_obj_clear_flag(btNavRow_, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    btBackRow_ = createCircleNavBtn(btNavRow_, LV_SYMBOL_LEFT, "BACK", &btBackLabel_);
    btHomeRow_ = createCircleNavBtn(btNavRow_, LV_SYMBOL_HOME, "HOME", &btHomeLabel_);

    styleNavPill(btBackRow_, btBackLabel_, false);
    styleNavPill(btHomeRow_, btHomeLabel_, false);

    btDownChev_ = lv_label_create(btMenuLayer_);
    lv_obj_set_style_text_font(btDownChev_, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(btDownChev_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(btDownChev_, LV_SYMBOL_DOWN);
    lv_obj_align(btDownChev_, LV_ALIGN_BOTTOM_MID, 0, -24);

    btScrollThumb_ = createScrollbarThumb(btMenuLayer_, 14);

    // 5. Floating Device Action Popup (Disconnect/Connect, Forget, Cancel)
    btPopupBackdrop_ = lv_obj_create(btMenuLayer_);
    lv_obj_remove_style_all(btPopupBackdrop_);
    lv_obj_set_size(btPopupBackdrop_, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_center(btPopupBackdrop_);
    lv_obj_set_style_bg_color(btPopupBackdrop_, lv_color_hex(kColBlack), 0);
    lv_obj_set_style_bg_opa(btPopupBackdrop_, LV_OPA_70, 0);
    lv_obj_add_flag(btPopupBackdrop_, LV_OBJ_FLAG_HIDDEN);

    btPopupCard_ = lv_obj_create(btPopupBackdrop_);
    lv_obj_remove_style_all(btPopupCard_);
    lv_obj_set_size(btPopupCard_, 226, 168);
    lv_obj_center(btPopupCard_);
    lv_obj_set_style_radius(btPopupCard_, 18, 0);
    lv_obj_set_style_bg_color(btPopupCard_, lv_color_hex(0x14171F), 0);
    lv_obj_set_style_bg_opa(btPopupCard_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(btPopupCard_, 2, 0);
    lv_obj_set_style_border_color(btPopupCard_, lv_color_hex(0x3D4352), 0);
    lv_obj_set_layout(btPopupCard_, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(btPopupCard_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_all(btPopupCard_, 10, 0);
    lv_obj_set_style_pad_row(btPopupCard_, 6, 0);
    lv_obj_clear_flag(btPopupCard_, LV_OBJ_FLAG_SCROLLABLE);

    static const char* kPopupIcons[3]  = {LV_SYMBOL_POWER, LV_SYMBOL_TRASH, LV_SYMBOL_LEFT};
    static const char* kPopupLabels[3] = {"Disconnect", "Forget", "Cancel"};

    for (int p = 0; p < 3; ++p) {
        lv_obj_t* prow = lv_obj_create(btPopupCard_);
        lv_obj_remove_style_all(prow);
        lv_obj_set_size(prow, 202, 44);
        lv_obj_set_style_radius(prow, 12, 0);
        lv_obj_set_style_bg_opa(prow, LV_OPA_TRANSP, 0);
        lv_obj_set_style_pad_hor(prow, 14, 0);
        lv_obj_clear_flag(prow, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t* pico = lv_label_create(prow);
        lv_obj_set_style_text_font(pico, &lv_font_montserrat_18, 0);
        lv_obj_set_style_text_color(pico, lv_color_hex((p == 1) ? kColRaceRed : kColWhite), 0);
        lv_label_set_text(pico, kPopupIcons[p]);
        lv_obj_align(pico, LV_ALIGN_LEFT_MID, 0, 0);

        lv_obj_t* plbl = lv_label_create(prow);
        lv_obj_set_style_text_font(plbl, &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_color(plbl, lv_color_hex(kColWhite), 0);
        lv_label_set_text(plbl, kPopupLabels[p]);
        lv_obj_align(plbl, LV_ALIGN_LEFT_MID, 32, 0);

        btPopupRows_[p] = prow;
        btPopupIconLabels_[p] = pico;
        btPopupTextLabels_[p] = plbl;
    }
}

void ArqUi::updateBluetoothMenu(const ControllerState& ctrl, const NetStatusView& net) {
    const int focused = ctrl.focusedBluetoothRow();
    const bool btOn = ctrl.settings().btEnabled;
    const auto& peers = ctrl.blePeers();
    const int visiblePeers = btOn ? std::min<int>(static_cast<int>(peers.size()), kMaxBlePeers) : 0;
    const bool popupOpen = ctrl.isBtPopupOpen();
    const int popupIdx = static_cast<int>(ctrl.focusedBtPopupAction());
    const int popupPeer = ctrl.btPopupPeerIndex();

    Fnv1a hash;
    hash.mix(static_cast<uint32_t>(focused));
    hash.mix(btOn ? 1u : 0u);
    hash.mix(net.bleConnected ? 1u : 0u);
    hash.mix(net.blePairing ? 1u : 0u);
    hash.mix(popupOpen ? 1u : 0u);
    hash.mix(static_cast<uint32_t>(popupIdx + 10));
    hash.mix(static_cast<uint32_t>(popupPeer + 10));
    hash.mix(static_cast<uint32_t>(visiblePeers));
    for (int i = 0; i < visiblePeers; ++i) {
        hash.mix(peers[i].connected ? 1u : 0u);
        hash.mixStr(peers[i].name);
    }
    const uint32_t h = hash.finish();
    if (h == lastBtMenuHash_) {
        return;
    }
    lastBtMenuHash_ = h;

    // 1. Bluetooth Toggle Row
    if (focused == 0) styleCardFocusCrimson(btToggleRow_, 27);
    else styleCardIdle(btToggleRow_, 27);
    lv_obj_set_style_bg_color(btSwitchTrack_, lv_color_hex(btOn ? kColRaceRed : 0x262A34), 0);
    lv_obj_align(btSwitchKnob_, btOn ? LV_ALIGN_RIGHT_MID : LV_ALIGN_LEFT_MID, btOn ? -3 : 3, 0);

    // 2. + Pair New Device Row
    lv_label_set_text(btPairLabel_, net.blePairing ? "Pairing... (60s)" : "Pair New Device");
    lv_label_set_text(btPairArrow_, net.blePairing ? "" : LV_SYMBOL_RIGHT);
    if (focused == 1) {
        styleCardFocusRed(btPairRow_, 27);
        lv_obj_set_style_border_width(btPairRow_, 2, 0);
    } else {
        lv_obj_set_style_bg_color(btPairRow_, lv_color_hex(0x2A060A), 0);
        lv_obj_set_style_bg_grad_color(btPairRow_, lv_color_hex(0x130406), 0);
        lv_obj_set_style_border_color(btPairRow_, lv_color_hex(btOn ? kColRaceRed : 0x4A1820), 0);
        lv_obj_set_style_border_width(btPairRow_, 2, 0);
    }

    // 3. Connected (max 1) & Saved sections
    const bool hasConnected = (visiblePeers > 0 && peers[0].connected);
    const bool hasSaved = (visiblePeers > (hasConnected ? 1 : 0));

    if (hasConnected) lv_obj_clear_flag(btConnHdr_, LV_OBJ_FLAG_HIDDEN);
    else lv_obj_add_flag(btConnHdr_, LV_OBJ_FLAG_HIDDEN);

    if (hasSaved) {
        lv_obj_clear_flag(btPairedHdr_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_to_index(btPairedHdr_, hasConnected ? 4 : 3);
    } else {
        lv_obj_add_flag(btPairedHdr_, LV_OBJ_FLAG_HIDDEN);
    }

    lv_obj_t* focusedObj = nullptr;
    if (focused == 0) focusedObj = btToggleRow_;
    else if (focused == 1) focusedObj = btPairRow_;

    for (int i = 0; i < kMaxBlePeers; ++i) {
        if (i < visiblePeers) {
            const bool isFocused = (focused == 2 + i);
            const bool isConn = peers[i].connected;
            lv_obj_clear_flag(btPeerRows_[i], LV_OBJ_FLAG_HIDDEN);
            if (isFocused) {
                focusedObj = btPeerRows_[i];
                styleCardFocusCrimson(btPeerRows_[i], 16);
                lv_obj_set_style_border_color(btPeerMoreBtns_[i], lv_color_hex(kColRaceRed), 0);
            } else {
                styleCardIdle(btPeerRows_[i], 16);
                lv_obj_set_style_border_color(btPeerMoreBtns_[i], lv_color_hex(0x3A404E), 0);
            }
            lv_obj_set_style_text_color(btPeerIconLabels_[i],
                                        lv_color_hex(isConn ? kColEmerald : kColSilver), 0);
            lv_label_set_text(btPeerNameLabels_[i], peers[i].name.c_str());
        } else {
            lv_obj_add_flag(btPeerRows_[i], LV_OBJ_FLAG_HIDDEN);
        }
    }

    // 4. Side-by-side Back & Home Pills
    const int backRowIdx = 2 + visiblePeers;
    const int homeRowIdx = backRowIdx + 1;
    styleNavPill(btBackRow_, btBackLabel_, focused == backRowIdx);
    styleNavPill(btHomeRow_, btHomeLabel_, focused == homeRowIdx);
    if (focused == backRowIdx || focused == homeRowIdx) {
        focusedObj = btNavRow_;
    }

    const int visualRow = (focused >= backRowIdx) ? backRowIdx : focused;
    updateScrollBar(btScrollThumb_, btUpChev_, btDownChev_, visualRow, backRowIdx + 1);
    if (visualRow != lastFocusedBtRow_ && focusedObj) {
        const lv_anim_enable_t anim = (lastFocusedBtRow_ < 0) ? LV_ANIM_OFF : LV_ANIM_ON;
        lastFocusedBtRow_ = visualRow;
        lv_obj_scroll_to_view(focusedObj, anim);
    }

    // 5. Floating Device Action Popup
    if (popupOpen && popupPeer >= 0 && popupPeer < visiblePeers) {
        lv_obj_clear_flag(btPopupBackdrop_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_move_foreground(btPopupBackdrop_);
        lv_label_set_text(btPopupTextLabels_[0], peers[popupPeer].connected ? "Disconnect" : "Connect");
        for (int p = 0; p < 3; ++p) {
            if (p == popupIdx) {
                lv_obj_set_style_bg_color(btPopupRows_[p], lv_color_hex(kColRaceRed), 0);
                lv_obj_set_style_bg_opa(btPopupRows_[p], LV_OPA_COVER, 0);
                lv_obj_set_style_text_color(btPopupIconLabels_[p], lv_color_hex(kColWhite), 0);
                lv_obj_set_style_text_color(btPopupTextLabels_[p], lv_color_hex(kColWhite), 0);
            } else {
                lv_obj_set_style_bg_opa(btPopupRows_[p], LV_OPA_TRANSP, 0);
                lv_obj_set_style_text_color(btPopupIconLabels_[p], lv_color_hex((p == 1) ? kColRaceRed : kColSilver), 0);
                lv_obj_set_style_text_color(btPopupTextLabels_[p], lv_color_hex(kColSilver), 0);
            }
        }
    } else {
        lv_obj_add_flag(btPopupBackdrop_, LV_OBJ_FLAG_HIDDEN);
    }
}

void ArqUi::buildWifiSetupLayer() {
    wifiSetupLayer_ = lv_obj_create(scr_);
    styleTransparentLayer(wifiSetupLayer_);
    lv_obj_add_flag(wifiSetupLayer_, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t* qrCard = lv_obj_create(wifiSetupLayer_);
    lv_obj_remove_style_all(qrCard);
    lv_obj_set_size(qrCard, 232, 232);
    lv_obj_set_style_radius(qrCard, 16, 0);
    lv_obj_set_style_bg_color(qrCard, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_bg_opa(qrCard, LV_OPA_COVER, 0);
    lv_obj_align(qrCard, LV_ALIGN_CENTER, 0, -28);

    qrWidget_ = lv_qrcode_create(qrCard, 208, lv_color_hex(kColBlack), lv_color_hex(kColWhite));
    lv_obj_center(qrWidget_);

    wifiSetupStatusLabel_ = lv_label_create(wifiSetupLayer_);
    lv_obj_set_style_text_font(wifiSetupStatusLabel_, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(wifiSetupStatusLabel_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(wifiSetupStatusLabel_, LV_SYMBOL_WIFI "  Arq-Pro-Setup");
    lv_obj_align(wifiSetupStatusLabel_, LV_ALIGN_BOTTOM_MID, 0, -68);

    lv_obj_t* cancelLbl = lv_label_create(wifiSetupLayer_);
    lv_obj_set_style_text_font(cancelLbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(cancelLbl, lv_color_hex(kColSilver), 0);
    lv_label_set_text(cancelLbl, "PRESS KNOB TO EXIT");
    lv_obj_align(cancelLbl, LV_ALIGN_BOTTOM_MID, 0, -36);
}

void ArqUi::updateWifiSetup(const NetStatusView& net) {
    const char* payload = (net.qrPayload && net.qrPayload[0] != '\0')
                              ? net.qrPayload
                              : "WIFI:T:nopass;S:Arq-Pro-Setup;;";
    if (lastQrPayload_ != payload) {
        lastQrPayload_ = payload;
        lv_qrcode_update(qrWidget_, payload, strlen(payload));
    }

    if (net.portalClients != lastWifiPortalClients_) {
        lastWifiPortalClients_ = net.portalClients;
        if (net.portalClients > 0) {
            lv_obj_set_style_text_color(wifiSetupStatusLabel_, lv_color_hex(kColEmerald), 0);
            lv_label_set_text(wifiSetupStatusLabel_, LV_SYMBOL_OK "  Phone Joined");
        } else {
            lv_obj_set_style_text_color(wifiSetupStatusLabel_, lv_color_hex(kColWhite), 0);
            lv_label_set_text(wifiSetupStatusLabel_, LV_SYMBOL_WIFI "  Arq-Pro-Setup");
        }
    }
}

void ArqUi::buildFirmwareUpdateLayer() {
    fwUpdateLayer_ = lv_obj_create(scr_);
    styleTransparentLayer(fwUpdateLayer_);
    lv_obj_add_flag(fwUpdateLayer_, LV_OBJ_FLAG_HIDDEN);

    // Group 1: QR Captive Portal onboarding (visible when otaState == 0)
    fwQrGroup_ = lv_obj_create(fwUpdateLayer_);
    styleTransparentLayer(fwQrGroup_);

    lv_obj_t* stripes = createAlphaImg(fwQrGroup_, &arq_img_stripes, kColRaceRed);
    lv_obj_align(stripes, LV_ALIGN_TOP_MID, 0, 20);

    lv_obj_t* hdr = lv_label_create(fwQrGroup_);
    lv_obj_set_style_text_font(hdr, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_color(hdr, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_text_letter_space(hdr, 2, 0);
    lv_label_set_text(hdr, "UPDATE");
    lv_obj_align(hdr, LV_ALIGN_TOP_MID, 0, 42);

    lv_obj_t* qrCard = lv_obj_create(fwQrGroup_);
    lv_obj_remove_style_all(qrCard);
    lv_obj_set_size(qrCard, 196, 196);
    lv_obj_set_style_radius(qrCard, 16, 0);
    lv_obj_set_style_bg_color(qrCard, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_bg_opa(qrCard, LV_OPA_COVER, 0);
    lv_obj_align(qrCard, LV_ALIGN_CENTER, 0, -6);

    fwQrWidget_ = lv_qrcode_create(qrCard, 176, lv_color_hex(kColBlack), lv_color_hex(kColWhite));
    lv_obj_center(fwQrWidget_);

    fwQrStatusLabel_ = lv_label_create(fwQrGroup_);
    lv_obj_set_style_text_font(fwQrStatusLabel_, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(fwQrStatusLabel_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(fwQrStatusLabel_, LV_SYMBOL_WIFI "  Arq-Pro-Setup");
    lv_obj_align(fwQrStatusLabel_, LV_ALIGN_BOTTOM_MID, 0, -58);

    lv_obj_t* exitLbl = lv_label_create(fwQrGroup_);
    lv_obj_set_style_text_font(exitLbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(exitLbl, lv_color_hex(kColSilver), 0);
    lv_label_set_text(exitLbl, "PRESS KNOB TO EXIT");
    lv_obj_align(exitLbl, LV_ALIGN_BOTTOM_MID, 0, -30);

    // Group 2: Live OTA Progress / Complete / Failed view (visible when otaState != 0)
    constexpr uint32_t kColOtaBlue  = 0x00A3FF;
    constexpr uint32_t kColOtaGreen = 0x00E64D;
    constexpr uint32_t kColOtaAmber = 0xFFB300;

    fwProgGroup_ = lv_obj_create(fwUpdateLayer_);
    styleTransparentLayer(fwProgGroup_);
    lv_obj_add_flag(fwProgGroup_, LV_OBJ_FLAG_HIDDEN);

    fwProgArc_ = lv_arc_create(fwProgGroup_);
    lv_obj_set_size(fwProgArc_, 346, 346);
    lv_obj_center(fwProgArc_);
    lv_arc_set_bg_angles(fwProgArc_, 0, 360);
    lv_arc_set_rotation(fwProgArc_, 270);
    lv_arc_set_range(fwProgArc_, 0, 100);
    lv_arc_set_value(fwProgArc_, 0);
    lv_obj_remove_style(fwProgArc_, nullptr, LV_PART_KNOB);
    lv_obj_clear_flag(fwProgArc_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_width(fwProgArc_, 14, LV_PART_MAIN);
    lv_obj_set_style_arc_color(fwProgArc_, lv_color_hex(0x1C1F26), LV_PART_MAIN);
    lv_obj_set_style_arc_width(fwProgArc_, 14, LV_PART_INDICATOR);
    lv_obj_set_style_arc_color(fwProgArc_, lv_color_hex(kColOtaBlue), LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(fwProgArc_, true, LV_PART_INDICATOR);

    // 2a. Updating sub-group (Electric Blue arc + Update icon + 68% + amber warning)
    fwUpdatingGroup_ = lv_obj_create(fwProgGroup_);
    styleTransparentLayer(fwUpdatingGroup_);

    lv_obj_t* upBadge = lv_obj_create(fwUpdatingGroup_);
    lv_obj_remove_style_all(upBadge);
    lv_obj_set_size(upBadge, 38, 38);
    lv_obj_set_style_radius(upBadge, 9, 0);
    lv_obj_set_style_border_width(upBadge, 2, 0);
    lv_obj_set_style_border_color(upBadge, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_bg_opa(upBadge, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(upBadge, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(upBadge, LV_ALIGN_TOP_MID, 0, 48);

    lv_obj_t* upIcon = lv_label_create(upBadge);
    lv_obj_set_style_text_font(upIcon, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(upIcon, lv_color_hex(kColOtaBlue), 0);
    lv_label_set_text(upIcon, LV_SYMBOL_UPLOAD);
    lv_obj_center(upIcon);

    lv_obj_t* upTitle = lv_label_create(fwUpdatingGroup_);
    lv_obj_set_style_text_font(upTitle, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(upTitle, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_text_letter_space(upTitle, 1, 0);
    lv_label_set_text(upTitle, "FIRMWARE UPDATE");
    lv_obj_align(upTitle, LV_ALIGN_TOP_MID, 0, 94);

    lv_obj_t* upSub = lv_label_create(fwUpdatingGroup_);
    lv_obj_set_style_text_font(upSub, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(upSub, lv_color_hex(kColOtaBlue), 0);
    lv_obj_set_style_text_letter_space(upSub, 2, 0);
    lv_label_set_text(upSub, "UPDATING...");
    lv_obj_align(upSub, LV_ALIGN_TOP_MID, 0, 120);

    fwProgPctLabel_ = lv_label_create(fwUpdatingGroup_);
    lv_obj_set_style_text_font(fwProgPctLabel_, &arq_font_sport_112, 0);
    lv_obj_set_style_text_color(fwProgPctLabel_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(fwProgPctLabel_, "0%");
    lv_obj_align(fwProgPctLabel_, LV_ALIGN_TOP_MID, 0, 142);

    // Warning icon flanked by thin blue horizontal rules
    lv_obj_t* warnLineL = lv_obj_create(fwUpdatingGroup_);
    lv_obj_remove_style_all(warnLineL);
    lv_obj_set_size(warnLineL, 62, 2);
    lv_obj_set_style_bg_color(warnLineL, lv_color_hex(kColOtaBlue), 0);
    lv_obj_set_style_bg_opa(warnLineL, LV_OPA_COVER, 0);
    lv_obj_align(warnLineL, LV_ALIGN_TOP_MID, -52, 260);

    lv_obj_t* warnLineR = lv_obj_create(fwUpdatingGroup_);
    lv_obj_remove_style_all(warnLineR);
    lv_obj_set_size(warnLineR, 62, 2);
    lv_obj_set_style_bg_color(warnLineR, lv_color_hex(kColOtaBlue), 0);
    lv_obj_set_style_bg_opa(warnLineR, LV_OPA_COVER, 0);
    lv_obj_align(warnLineR, LV_ALIGN_TOP_MID, 52, 260);

    lv_obj_t* warnIco = lv_label_create(fwUpdatingGroup_);
    lv_obj_set_style_text_font(warnIco, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(warnIco, lv_color_hex(kColOtaAmber), 0);
    lv_label_set_text(warnIco, LV_SYMBOL_WARNING);
    lv_obj_align(warnIco, LV_ALIGN_TOP_MID, 0, 248);

    lv_obj_t* warnLbl = lv_label_create(fwUpdatingGroup_);
    lv_obj_set_style_text_font(warnLbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(warnLbl, lv_color_hex(kColOtaAmber), 0);
    lv_obj_set_style_text_letter_space(warnLbl, 1, 0);
    lv_label_set_text(warnLbl, "DO NOT POWER OFF");
    lv_obj_align(warnLbl, LV_ALIGN_TOP_MID, 0, 276);

    lv_obj_t* warnSub = lv_label_create(fwUpdatingGroup_);
    lv_obj_set_style_text_font(warnSub, &lv_font_montserrat_14, 0);
    lv_obj_set_style_text_color(warnSub, lv_color_hex(0xD1D5DB), 0);
    lv_label_set_text(warnSub, "This may take a few minutes.");
    lv_obj_align(warnSub, LV_ALIGN_TOP_MID, 0, 300);

    // 2b. Complete sub-group (Vibrant Green ring + checkmark badge + blue refresh + Rebooting...)
    fwCompleteGroup_ = lv_obj_create(fwProgGroup_);
    styleTransparentLayer(fwCompleteGroup_);
    lv_obj_add_flag(fwCompleteGroup_, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t* okBadge = lv_obj_create(fwCompleteGroup_);
    lv_obj_remove_style_all(okBadge);
    lv_obj_set_size(okBadge, 46, 46);
    lv_obj_set_style_radius(okBadge, 11, 0);
    lv_obj_set_style_border_width(okBadge, 2, 0);
    lv_obj_set_style_border_color(okBadge, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_bg_opa(okBadge, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(okBadge, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(okBadge, LV_ALIGN_TOP_MID, 0, 82);

    lv_obj_t* okIco = lv_label_create(okBadge);
    lv_obj_set_style_text_font(okIco, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(okIco, lv_color_hex(kColOtaGreen), 0);
    lv_label_set_text(okIco, LV_SYMBOL_OK);
    lv_obj_center(okIco);

    lv_obj_t* okTitle = lv_label_create(fwCompleteGroup_);
    lv_obj_set_style_text_font(okTitle, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_color(okTitle, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_text_letter_space(okTitle, 1, 0);
    lv_label_set_text(okTitle, "UPDATE COMPLETE");
    lv_obj_align(okTitle, LV_ALIGN_TOP_MID, 0, 144);

    lv_obj_t* okSpin = lv_label_create(fwCompleteGroup_);
    lv_obj_set_style_text_font(okSpin, &lv_font_montserrat_26, 0);
    lv_obj_set_style_text_color(okSpin, lv_color_hex(kColOtaBlue), 0);
    lv_label_set_text(okSpin, LV_SYMBOL_REFRESH);
    lv_obj_align(okSpin, LV_ALIGN_TOP_MID, 0, 188);

    lv_obj_t* okSub = lv_label_create(fwCompleteGroup_);
    lv_obj_set_style_text_font(okSub, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(okSub, lv_color_hex(kColOtaBlue), 0);
    lv_obj_set_style_text_letter_space(okSub, 2, 0);
    lv_label_set_text(okSub, "REBOOTING...");
    lv_obj_align(okSub, LV_ALIGN_TOP_MID, 0, 228);

    lv_obj_t* okDesc = lv_label_create(fwCompleteGroup_);
    lv_obj_set_style_text_font(okDesc, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(okDesc, lv_color_hex(0xD1D5DB), 0);
    lv_obj_set_style_text_align(okDesc, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(okDesc, 4, 0);
    lv_label_set_text(okDesc, "The device will restart\nin a few seconds.");
    lv_obj_align(okDesc, LV_ALIGN_TOP_MID, 0, 266);

    // 2c. Failed sub-group (Full Red ring + X badge + error + red rule + two-tone PRESS KNOB TO EXIT)
    fwFailedGroup_ = lv_obj_create(fwProgGroup_);
    styleTransparentLayer(fwFailedGroup_);
    lv_obj_add_flag(fwFailedGroup_, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t* failBadge = lv_obj_create(fwFailedGroup_);
    lv_obj_remove_style_all(failBadge);
    lv_obj_set_size(failBadge, 46, 46);
    lv_obj_set_style_radius(failBadge, 11, 0);
    lv_obj_set_style_border_width(failBadge, 2, 0);
    lv_obj_set_style_border_color(failBadge, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_bg_opa(failBadge, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(failBadge, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(failBadge, LV_ALIGN_TOP_MID, 0, 82);

    lv_obj_t* failIco = lv_label_create(failBadge);
    lv_obj_set_style_text_font(failIco, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(failIco, lv_color_hex(kColRaceRed), 0);
    lv_label_set_text(failIco, LV_SYMBOL_CLOSE);
    lv_obj_center(failIco);

    lv_obj_t* failTitle = lv_label_create(fwFailedGroup_);
    lv_obj_set_style_text_font(failTitle, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_color(failTitle, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_text_letter_space(failTitle, 1, 0);
    lv_label_set_text(failTitle, "UPDATE FAILED");
    lv_obj_align(failTitle, LV_ALIGN_TOP_MID, 0, 144);

    fwFailMsgLabel_ = lv_label_create(fwFailedGroup_);
    lv_obj_set_style_text_font(fwFailMsgLabel_, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(fwFailMsgLabel_, lv_color_hex(0xE5E7EB), 0);
    lv_obj_set_width(fwFailMsgLabel_, 270);
    lv_obj_set_style_text_align(fwFailMsgLabel_, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(fwFailMsgLabel_, LV_ALIGN_TOP_MID, 0, 182);

    lv_obj_t* failRule = lv_obj_create(fwFailedGroup_);
    lv_obj_remove_style_all(failRule);
    lv_obj_set_size(failRule, 52, 3);
    lv_obj_set_style_radius(failRule, 2, 0);
    lv_obj_set_style_bg_color(failRule, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_bg_opa(failRule, LV_OPA_COVER, 0);
    lv_obj_align(failRule, LV_ALIGN_TOP_MID, 0, 224);

    lv_obj_t* failHint = lv_label_create(fwFailedGroup_);
    lv_label_set_recolor(failHint, true);
    lv_obj_set_style_text_font(failHint, &lv_font_montserrat_18, 0);
    lv_obj_set_style_text_color(failHint, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_text_letter_space(failHint, 1, 0);
    lv_label_set_text(failHint, "#FF141E PRESS KNOB# TO EXIT");
    lv_obj_align(failHint, LV_ALIGN_TOP_MID, 0, 248);
}

void ArqUi::updateFirmwareUpdate(const NetStatusView& net) {
    const char* payload = (net.qrPayload && net.qrPayload[0] != '\0')
                              ? net.qrPayload
                              : "WIFI:T:nopass;S:Arq-Pro-Setup;;";
    if (lastFwQrPayload_ != payload) {
        lastFwQrPayload_ = payload;
        lv_qrcode_update(fwQrWidget_, payload, strlen(payload));
    }

    const char* errStr = (net.otaError && net.otaError[0] != '\0') ? net.otaError : "Flash failed";

    Fnv1a hash;
    hash.mix(static_cast<uint32_t>(net.otaState));
    hash.mix(static_cast<uint32_t>(net.otaPercent));
    hash.mix(static_cast<uint32_t>(net.portalClients));
    hash.mixStr(errStr);
    const uint32_t h = hash.finish();
    if (h == lastFwUpdateHash_) return;
    lastFwUpdateHash_ = h;

    if (net.otaState == 0) {
        // Idle: show QR onboarding
        lv_obj_clear_flag(fwQrGroup_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(fwProgGroup_, LV_OBJ_FLAG_HIDDEN);
        if (net.portalClients > 0) {
            lv_obj_set_style_text_color(fwQrStatusLabel_, lv_color_hex(kColEmerald), 0);
            lv_label_set_text(fwQrStatusLabel_, LV_SYMBOL_OK "  192.168.4.1");
        } else {
            lv_obj_set_style_text_color(fwQrStatusLabel_, lv_color_hex(kColWhite), 0);
            lv_label_set_text(fwQrStatusLabel_, LV_SYMBOL_WIFI "  Arq-Pro-Setup");
        }
        return;
    }

    constexpr uint32_t kColOtaBlue  = 0x00A3FF;
    constexpr uint32_t kColOtaGreen = 0x00E64D;

    lv_obj_add_flag(fwQrGroup_, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(fwProgGroup_, LV_OBJ_FLAG_HIDDEN);

    if (net.otaState == 1) {
        lv_obj_set_style_arc_color(fwProgArc_, lv_color_hex(kColOtaBlue), LV_PART_INDICATOR);
        lv_arc_set_value(fwProgArc_, net.otaPercent);
        lv_obj_clear_flag(fwUpdatingGroup_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(fwCompleteGroup_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(fwFailedGroup_, LV_OBJ_FLAG_HIDDEN);

        char pctBuf[8];
        snprintf(pctBuf, sizeof(pctBuf), "%u%%", static_cast<unsigned>(net.otaPercent));
        lv_label_set_text(fwProgPctLabel_, pctBuf);
    } else if (net.otaState == 2) {
        lv_obj_set_style_arc_color(fwProgArc_, lv_color_hex(kColOtaGreen), LV_PART_INDICATOR);
        lv_arc_set_value(fwProgArc_, 100);
        lv_obj_add_flag(fwUpdatingGroup_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(fwCompleteGroup_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(fwFailedGroup_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_set_style_arc_color(fwProgArc_, lv_color_hex(kColRaceRed), LV_PART_INDICATOR);
        lv_arc_set_value(fwProgArc_, 100);
        lv_obj_add_flag(fwUpdatingGroup_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(fwCompleteGroup_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(fwFailedGroup_, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(fwFailMsgLabel_, errStr);
    }
}

}  // namespace goldhorn
