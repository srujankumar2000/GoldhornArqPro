#include "arq_ui.h"
#include "arq_ui_theme.h"

#include <algorithm>
#include <cstdio>
#include <cstring>

LV_IMG_DECLARE(arq_img_stripes);
LV_IMG_DECLARE(arq_txt_presets);
LV_IMG_DECLARE(arq_txt_settings);

namespace goldhorn {

using namespace ui;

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

void ArqUi::buildPresetsLayer() {
    presetsLayer_ = lv_obj_create(scr_);
    styleTransparentLayer(presetsLayer_);
    lv_obj_add_flag(presetsLayer_, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t* stripes = createAlphaImg(presetsLayer_, &arq_img_stripes, kColRaceRed);
    lv_obj_align(stripes, LV_ALIGN_TOP_MID, 0, 24);
    lv_obj_t* hdrTxt = createAlphaImg(presetsLayer_, &arq_txt_presets, kColWhite);
    lv_obj_align(hdrTxt, LV_ALIGN_TOP_MID, 0, 50);

    presetUpChev_ = lv_label_create(presetsLayer_);
    lv_obj_set_style_text_font(presetUpChev_, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(presetUpChev_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(presetUpChev_, LV_SYMBOL_UP);
    lv_obj_align(presetUpChev_, LV_ALIGN_TOP_MID, 0, 74);

    // Opaque cover box [34..347, 82..329] contains list's (+5px, 2px-rounded) scroll dirty area -> skips bezel redraw
    lv_obj_t* presetsBg = lv_obj_create(presetsLayer_);
    lv_obj_remove_style_all(presetsBg);
    lv_obj_set_size(presetsBg, 314, 248);
    lv_obj_set_style_bg_color(presetsBg, lv_color_hex(kColBlack), 0);
    lv_obj_set_style_bg_opa(presetsBg, LV_OPA_COVER, 0);
    lv_obj_clear_flag(presetsBg, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(presetsBg, LV_ALIGN_CENTER, -4, 11);
    lv_obj_move_background(presetsBg);

    presetsList_ = lv_obj_create(presetsBg);
    lv_obj_remove_style_all(presetsList_);
    lv_obj_set_size(presetsList_, 302, 236);
    lv_obj_center(presetsList_);
    lv_obj_set_style_bg_color(presetsList_, lv_color_hex(kColBlack), 0);
    lv_obj_set_style_bg_opa(presetsList_, LV_OPA_COVER, 0);
    lv_obj_set_layout(presetsList_, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(presetsList_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(presetsList_, 6, 0);
    lv_obj_set_style_pad_ver(presetsList_, 2, 0);
    lv_obj_set_scrollbar_mode(presetsList_, LV_SCROLLBAR_MODE_OFF);

    for (int i = 0; i < kPresetSlotCount; ++i) {
        lv_obj_t* row = lv_obj_create(presetsList_);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, 300, 54);
        styleCardIdle(row, 16);
        lv_obj_set_style_pad_hor(row, 14, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t* nameLbl = lv_label_create(row);
        lv_obj_set_style_text_font(nameLbl, &lv_font_montserrat_26, 0);
        lv_obj_set_style_text_color(nameLbl, lv_color_hex(kColWhite), 0);
        lv_obj_set_width(nameLbl, 240);
        lv_label_set_long_mode(nameLbl, LV_LABEL_LONG_DOT);
        lv_obj_align(nameLbl, LV_ALIGN_LEFT_MID, 2, 0);

        lv_obj_t* chkLbl = lv_label_create(row);
        lv_obj_set_style_text_font(chkLbl, &lv_font_montserrat_24, 0);
        lv_obj_set_style_text_color(chkLbl, lv_color_hex(kColWhite), 0);
        lv_obj_align(chkLbl, LV_ALIGN_RIGHT_MID, 0, 0);

        presetRows_[i] = row;
        presetNameLabels_[i] = nameLbl;
        presetCheckLabels_[i] = chkLbl;
    }

    // Circular side-by-side Back & Home buttons with generous space above
    presetNavRow_ = lv_obj_create(presetsList_);
    lv_obj_remove_style_all(presetNavRow_);
    lv_obj_set_size(presetNavRow_, 300, 102);
    lv_obj_set_style_pad_top(presetNavRow_, 18, 0);
    lv_obj_set_layout(presetNavRow_, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(presetNavRow_, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(presetNavRow_, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(presetNavRow_, 20, 0);
    lv_obj_clear_flag(presetNavRow_, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    presetBackRow_ = createCircleNavBtn(presetNavRow_, LV_SYMBOL_LEFT, "BACK", &presetBackLabel_);
    presetHomeRow_ = createCircleNavBtn(presetNavRow_, LV_SYMBOL_HOME, "HOME", &presetHomeLabel_);

    styleNavPill(presetBackRow_, presetBackLabel_, false);
    styleNavPill(presetHomeRow_, presetHomeLabel_, false);

    presetDownChev_ = lv_label_create(presetsLayer_);
    lv_obj_set_style_text_font(presetDownChev_, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(presetDownChev_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(presetDownChev_, LV_SYMBOL_DOWN);
    lv_obj_align(presetDownChev_, LV_ALIGN_BOTTOM_MID, 0, -24);

    presetScrollThumb_ = createScrollbarThumb(presetsLayer_, 0, -31);

    // Centered loading pill shown over Presets list while awaiting DSP switch confirmation
    presetLoadingPill_ = lv_obj_create(presetsLayer_);
    lv_obj_remove_style_all(presetLoadingPill_);
    lv_obj_set_size(presetLoadingPill_, 268, 86);
    lv_obj_center(presetLoadingPill_);
    lv_obj_set_style_radius(presetLoadingPill_, 18, 0);
    lv_obj_set_style_bg_color(presetLoadingPill_, lv_color_hex(0x0D0F14), 0);
    lv_obj_set_style_bg_opa(presetLoadingPill_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(presetLoadingPill_, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_border_width(presetLoadingPill_, 2, 0);
    lv_obj_set_style_border_opa(presetLoadingPill_, LV_OPA_COVER, 0);
    lv_obj_clear_flag(presetLoadingPill_, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(presetLoadingPill_, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t* loadTitle = lv_label_create(presetLoadingPill_);
    lv_obj_set_style_text_font(loadTitle, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(loadTitle, lv_color_hex(kColSilver), 0);
    lv_obj_set_style_text_letter_space(loadTitle, 1, 0);
    lv_label_set_text(loadTitle, "LOADING PRESET...");
    lv_obj_align(loadTitle, LV_ALIGN_TOP_MID, 0, 14);

    presetLoadingName_ = lv_label_create(presetLoadingPill_);
    lv_obj_set_style_text_font(presetLoadingName_, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(presetLoadingName_, lv_color_hex(kColWhite), 0);
    lv_obj_set_width(presetLoadingName_, 240);
    lv_label_set_long_mode(presetLoadingName_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(presetLoadingName_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(presetLoadingName_, "");
    lv_obj_align(presetLoadingName_, LV_ALIGN_BOTTOM_MID, 0, -14);
}

void ArqUi::updatePresets(const ControllerState& ctrl) {
    const auto& dsp = ctrl.dspState();
    const int focusedPos = ctrl.focusedPresetListPos();
    const int activeSlot = ctrl.activePresetIndex();
    const bool switching = ctrl.isPresetSwitching();
    const int pendingSlot = ctrl.pendingPresetSlot();

    // Zero-allocation stack array + FNV-1a hash (no std::vector heap alloc on 1 Hz idle ticks)
    int slots[kPresetSlotCount];
    int slotCount = 0;
    Fnv1a hash;
    hash.mix(static_cast<uint32_t>(focusedPos + 10));
    hash.mix(static_cast<uint32_t>(activeSlot + 10));
    hash.mix(switching ? 1u : 0u);
    hash.mix(static_cast<uint32_t>(pendingSlot + 10));
    for (int i = 0; i < kPresetSlotCount; ++i) {
        if (dsp.presets[i].status != PresetSlotStatus::Empty) {
            slots[slotCount++] = i;
            hash.mix(static_cast<uint32_t>(i));
            hash.mixStr(dsp.presets[i].name);
        }
    }
    hash.mix(static_cast<uint32_t>(slotCount));
    const uint32_t h = hash.finish();
    if (h == lastPresetsHash_) {
        return;
    }
    lastPresetsHash_ = h;

    visiblePresetCount_ = slotCount;
    for (int i = 0; i < kPresetSlotCount; ++i) {
        if (i < visiblePresetCount_) {
            const int slotIdx = slots[i];
            const bool isFocused = (i == focusedPos);
            const bool isActive = (slotIdx == activeSlot);
            const bool isPending = switching && (slotIdx == pendingSlot);

            lv_obj_clear_flag(presetRows_[i], LV_OBJ_FLAG_HIDDEN);
            if (isFocused) styleCardFocusRed(presetRows_[i], 16);
            else styleCardIdle(presetRows_[i], 16);

            lv_label_set_text(presetNameLabels_[i], dsp.displayPresetName(slotIdx).c_str());
            lv_obj_set_style_text_color(presetNameLabels_[i], lv_color_hex(isFocused ? kColWhite : kColSilver), 0);

            lv_label_set_text(presetCheckLabels_[i], isPending ? "..." : (isActive ? LV_SYMBOL_OK : ""));
            lv_obj_set_style_text_color(presetCheckLabels_[i], lv_color_hex(isFocused ? kColWhite : kColRaceRed), 0);
        } else {
            lv_obj_add_flag(presetRows_[i], LV_OBJ_FLAG_HIDDEN);
        }
    }

    if (presetLoadingPill_) {
        if (switching) {
            const int labelSlot = (pendingSlot >= 0) ? pendingSlot : activeSlot;
            lv_label_set_text(presetLoadingName_, dsp.displayPresetName(labelSlot).c_str());
            lv_obj_clear_flag(presetLoadingPill_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(presetLoadingPill_);
        } else {
            lv_obj_add_flag(presetLoadingPill_, LV_OBJ_FLAG_HIDDEN);
        }
    }

    const bool backFocused = ctrl.isPresetBackFocused();
    const bool homeFocused = ctrl.isPresetHomeFocused();
    styleNavPill(presetBackRow_, presetBackLabel_, backFocused);
    styleNavPill(presetHomeRow_, presetHomeLabel_, homeFocused);

    const int visualPos = (homeFocused || backFocused) ? visiblePresetCount_ : focusedPos;
    updateScrollBar(presetScrollThumb_, presetUpChev_, presetDownChev_, visualPos, visiblePresetCount_ + 1);
    if (visualPos != lastFocusedPresetPos_) {
        const lv_anim_enable_t anim = (lastFocusedPresetPos_ < 0) ? LV_ANIM_OFF : LV_ANIM_ON;
        lastFocusedPresetPos_ = visualPos;
        if (homeFocused || backFocused) {
            lv_obj_scroll_to_view(presetNavRow_, anim);
        } else if (focusedPos >= 0 && focusedPos < visiblePresetCount_) {
            lv_obj_scroll_to_view(presetRows_[focusedPos], anim);
        }
    }
}

void ArqUi::buildSettingsLayer() {
    settingsLayer_ = lv_obj_create(scr_);
    styleTransparentLayer(settingsLayer_);
    lv_obj_add_flag(settingsLayer_, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t* stripes = createAlphaImg(settingsLayer_, &arq_img_stripes, kColRaceRed);
    lv_obj_align(stripes, LV_ALIGN_TOP_MID, 0, 24);
    lv_obj_t* hdrTxt = createAlphaImg(settingsLayer_, &arq_txt_settings, kColWhite);
    lv_obj_align(hdrTxt, LV_ALIGN_TOP_MID, 0, 50);

    settingUpChev_ = lv_label_create(settingsLayer_);
    lv_obj_set_style_text_font(settingUpChev_, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(settingUpChev_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(settingUpChev_, LV_SYMBOL_UP);
    lv_obj_align(settingUpChev_, LV_ALIGN_TOP_MID, 0, 74);

    // Opaque cover box [32..345, 78..329] contains list's (+5px, 2px-rounded) scroll dirty area -> skips bezel redraw
    lv_obj_t* settingsBg = lv_obj_create(settingsLayer_);
    lv_obj_remove_style_all(settingsBg);
    lv_obj_set_size(settingsBg, 314, 252);
    lv_obj_set_style_bg_color(settingsBg, lv_color_hex(kColBlack), 0);
    lv_obj_set_style_bg_opa(settingsBg, LV_OPA_COVER, 0);
    lv_obj_clear_flag(settingsBg, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(settingsBg, LV_ALIGN_CENTER, -4, 9);
    lv_obj_move_background(settingsBg);

    settingsList_ = lv_obj_create(settingsBg);
    lv_obj_remove_style_all(settingsList_);
    lv_obj_set_size(settingsList_, 302, 240);
    lv_obj_center(settingsList_);
    lv_obj_set_style_bg_color(settingsList_, lv_color_hex(kColBlack), 0);
    lv_obj_set_style_bg_opa(settingsList_, LV_OPA_COVER, 0);
    lv_obj_set_layout(settingsList_, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(settingsList_, LV_FLEX_FLOW_COLUMN);
    lv_obj_set_style_pad_row(settingsList_, 10, 0);
    lv_obj_set_style_pad_ver(settingsList_, 2, 0);
    lv_obj_set_scrollbar_mode(settingsList_, LV_SCROLLBAR_MODE_OFF);

    static const char* kIcons[kSettingsRows] = {
        LV_SYMBOL_AUDIO,
        LV_SYMBOL_WIFI,
        LV_SYMBOL_BLUETOOTH,
        LV_SYMBOL_EYE_OPEN,
        LV_SYMBOL_POWER,
        LV_SYMBOL_LOOP,
        LV_SYMBOL_LIST,
        LV_SYMBOL_VOLUME_MAX,
        LV_SYMBOL_NEXT,
        LV_SYMBOL_UPLOAD,
        LV_SYMBOL_REFRESH,
        LV_SYMBOL_WARNING,
        "",  // Custom circled 'i' info badge for About
        LV_SYMBOL_LEFT,
    };
    static const char* kTitles[kSettingsRows] = {
        "PRESET",
        "WI-FI",
        "BLUETOOTH",
        "BRIGHTNESS",
        "AUTO DIM",
        "AUTO RETURN",
        "VOLUME UNIT",
        "BUZZER",
        "ON PRESET",
        "UPDATE",
        "RESTART",
        "FACTORY RESET",
        "ABOUT",
        "BACK",
    };

    static const char* kBrightOpts[]      = {"Low", "Medium", "High"};
    static const char* kAutoDimOpts[]     = {"Off", "5s", "10s", "15s"};
    static const char* kAutoReturnOpts[]  = {"5s", "10s"};
    static const char* kVolDisplayOpts[]  = {"Number", "Percent"};
    static const char* kBuzzerOpts[]      = {"Off", "Mode", "All"};
    static const char* kAfterPresetOpts[] = {"Stay", "Settings", "Home"};

    auto addSegmentedBar = [this](lv_obj_t* card, int rowIdx, const char* const* labels, int count) {
        segCount_[rowIdx] = static_cast<uint8_t>(count);

        lv_obj_t* track = lv_obj_create(card);
        lv_obj_remove_style_all(track);
        lv_obj_set_size(track, 274, 38);
        lv_obj_set_style_radius(track, 19, 0);
        lv_obj_set_style_bg_color(track, lv_color_hex(0x0A0C10), 0);
        lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(track, 1, 0);
        lv_obj_set_style_border_color(track, lv_color_hex(0x2D323E), 0);
        lv_obj_set_layout(track, LV_LAYOUT_FLEX);
        lv_obj_set_flex_flow(track, LV_FLEX_FLOW_ROW);
        lv_obj_set_style_pad_all(track, 1, 0);
        lv_obj_set_style_pad_column(track, 0, 0);
        lv_obj_clear_flag(track, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_align(track, LV_ALIGN_BOTTOM_MID, 0, 0);

        for (int j = 0; j < count; ++j) {
            lv_obj_t* cell = lv_obj_create(track);
            lv_obj_remove_style_all(cell);
            lv_obj_set_height(cell, 34);
            lv_obj_set_flex_grow(cell, static_cast<uint8_t>(strlen(labels[j]) + 3));
            lv_obj_set_style_radius(cell, 17, 0);
            lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
            lv_obj_clear_flag(cell, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

            lv_obj_t* lbl = lv_label_create(cell);
            lv_obj_set_style_text_font(lbl, &lv_font_montserrat_20, 0);
            lv_obj_set_style_text_color(lbl, lv_color_hex(kColSilver), 0);
            lv_label_set_text(lbl, labels[j]);
            lv_obj_center(lbl);

            segCells_[rowIdx][j] = cell;
            segLabels_[rowIdx][j] = lbl;
        }
    };

    for (int i = 0; i < kSettingsRows; ++i) {
        const auto item = static_cast<SettingsItem>(i);
        const bool isPresetsRow = (item == SettingsItem::Presets);
        const bool isSegmented = (item == SettingsItem::Brightness || item == SettingsItem::AutoDim ||
                                  item == SettingsItem::AutoReturn || item == SettingsItem::VolumeDisplay ||
                                  item == SettingsItem::Buzzer || item == SettingsItem::AfterPreset);
        const bool isCardTwoRow = (isPresetsRow || isSegmented);
        const bool isBackRow = (item == SettingsItem::Back);
        const bool isDangerRow = (item == SettingsItem::FactoryReset);

        if (isBackRow) {
            lv_obj_t* backWrap = lv_obj_create(settingsList_);
            lv_obj_remove_style_all(backWrap);
            lv_obj_set_size(backWrap, 300, 102);
            lv_obj_set_style_pad_top(backWrap, 18, 0);
            lv_obj_set_layout(backWrap, LV_LAYOUT_FLEX);
            lv_obj_set_flex_flow(backWrap, LV_FLEX_FLOW_ROW);
            lv_obj_set_flex_align(backWrap, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
            lv_obj_clear_flag(backWrap, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

            lv_obj_t* backLbl = nullptr;
            lv_obj_t* backBtn = createCircleNavBtn(backWrap, LV_SYMBOL_LEFT, "BACK", &backLbl);
            styleNavPill(backBtn, backLbl, false);

            settingRows_[i] = backBtn;
            settingIconLabels_[i] = nullptr;
            settingKeyLabels_[i] = backLbl;
            settingValLabels_[i] = nullptr;
            continue;
        }

        lv_obj_t* row = lv_obj_create(settingsList_);
        lv_obj_remove_style_all(row);
        lv_obj_set_size(row, 300, isPresetsRow ? 82 : (isSegmented ? 96 : 60));
        styleCardIdle(row, isCardTwoRow ? 22 : 26);
        lv_obj_set_style_pad_hor(row, 13, 0);
        if (isCardTwoRow) lv_obj_set_style_pad_ver(row, 10, 0);
        lv_obj_clear_flag(row, LV_OBJ_FLAG_SCROLLABLE);

        lv_obj_t* iconLbl = nullptr;
        if (item == SettingsItem::About) {
            // Crisp automotive circled 'i' info icon (22x22)
            iconLbl = lv_obj_create(row);
            lv_obj_remove_style_all(iconLbl);
            lv_obj_set_size(iconLbl, 22, 22);
            lv_obj_set_style_radius(iconLbl, LV_RADIUS_CIRCLE, 0);
            lv_obj_set_style_bg_opa(iconLbl, LV_OPA_TRANSP, 0);
            lv_obj_set_style_border_width(iconLbl, 2, 0);
            lv_obj_set_style_border_color(iconLbl, lv_color_hex(kColWhite), 0);
            lv_obj_set_style_border_opa(iconLbl, LV_OPA_COVER, 0);
            lv_obj_clear_flag(iconLbl, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

            lv_obj_t* iGlyph = lv_label_create(iconLbl);
            lv_obj_set_style_text_font(iGlyph, &lv_font_montserrat_16, 0);
            lv_obj_set_style_text_color(iGlyph, lv_color_hex(kColWhite), 0);
            lv_label_set_text(iGlyph, "i");
            lv_obj_center(iGlyph);
        } else {
            iconLbl = lv_label_create(row);
            lv_obj_set_style_text_font(iconLbl, &lv_font_montserrat_22, 0);
            lv_obj_set_style_text_color(iconLbl, lv_color_hex(isDangerRow ? kColRaceRed : kColWhite), 0);
            lv_obj_set_width(iconLbl, 24);
            lv_obj_set_style_text_align(iconLbl, LV_TEXT_ALIGN_CENTER, 0);
            lv_label_set_text(iconLbl, kIcons[i]);
        }

        lv_obj_t* keyLbl = lv_label_create(row);
        lv_obj_set_style_text_font(keyLbl, &lv_font_montserrat_22, 0);
        lv_obj_set_style_text_color(keyLbl,
            lv_color_hex(isCardTwoRow ? kColSilver : kColWhite), 0);
        lv_obj_set_style_text_letter_space(keyLbl, 1, 0);
        lv_label_set_text(keyLbl, kTitles[i]);

        lv_obj_t* valLbl = nullptr;
        if (isPresetsRow) {
            lv_obj_align(iconLbl, LV_ALIGN_TOP_LEFT, 0, 2);
            lv_obj_align(keyLbl, LV_ALIGN_TOP_LEFT, 34, 2);

            valLbl = lv_label_create(row);
            lv_obj_set_style_text_font(valLbl, &lv_font_montserrat_24, 0);
            lv_obj_set_style_text_color(valLbl, lv_color_hex(kColWhite), 0);
            lv_obj_set_width(valLbl, 224);
            lv_label_set_long_mode(valLbl, LV_LABEL_LONG_DOT);
            lv_obj_set_style_text_align(valLbl, LV_TEXT_ALIGN_LEFT, 0);
            lv_label_set_text(valLbl, "");
            lv_obj_align(valLbl, LV_ALIGN_BOTTOM_LEFT, 34, -2);

            presetArrowLabel_ = lv_label_create(row);
            lv_obj_set_style_text_font(presetArrowLabel_, &lv_font_montserrat_22, 0);
            lv_obj_set_style_text_color(presetArrowLabel_, lv_color_hex(kColWhite), 0);
            lv_label_set_text(presetArrowLabel_, LV_SYMBOL_RIGHT);
            lv_obj_align(presetArrowLabel_, LV_ALIGN_RIGHT_MID, -2, 0);
        } else if (isSegmented) {
            lv_obj_align(iconLbl, LV_ALIGN_TOP_LEFT, 0, 1);
            lv_obj_align(keyLbl, LV_ALIGN_TOP_LEFT, 34, 0);

            if (item == SettingsItem::Brightness)         addSegmentedBar(row, i, kBrightOpts, 3);
            else if (item == SettingsItem::AutoDim)       addSegmentedBar(row, i, kAutoDimOpts, 4);
            else if (item == SettingsItem::AutoReturn)    addSegmentedBar(row, i, kAutoReturnOpts, 2);
            else if (item == SettingsItem::VolumeDisplay) addSegmentedBar(row, i, kVolDisplayOpts, 2);
            else if (item == SettingsItem::Buzzer)        addSegmentedBar(row, i, kBuzzerOpts, 3);
            else if (item == SettingsItem::AfterPreset)   addSegmentedBar(row, i, kAfterPresetOpts, 3);
        } else {
            lv_obj_align(iconLbl, LV_ALIGN_LEFT_MID, (item == SettingsItem::About) ? 1 : 0, 0);
            lv_obj_align(keyLbl, LV_ALIGN_LEFT_MID, 34, 0);

            valLbl = lv_label_create(row);
            lv_obj_set_style_text_font(valLbl, &lv_font_montserrat_20, 0);
            lv_obj_set_style_text_color(valLbl, lv_color_hex(kColSilver), 0);
            lv_obj_set_width(valLbl, 144);
            lv_label_set_long_mode(valLbl, LV_LABEL_LONG_DOT);
            lv_obj_set_style_text_align(valLbl, LV_TEXT_ALIGN_RIGHT, 0);
            lv_label_set_text(valLbl, "");
            lv_obj_align(valLbl, LV_ALIGN_RIGHT_MID, 0, 0);

            if (item == SettingsItem::WifiMenu || item == SettingsItem::BluetoothMenu) {
                lv_obj_t* dot = lv_obj_create(row);
                lv_obj_remove_style_all(dot);
                lv_obj_set_size(dot, 10, 10);
                lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
                lv_obj_set_style_bg_color(dot, lv_color_hex(kColEmerald), 0);
                lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
                lv_obj_align(dot, LV_ALIGN_RIGHT_MID, -22, 0);
                lv_obj_add_flag(dot, LV_OBJ_FLAG_HIDDEN);
                if (item == SettingsItem::WifiMenu) settingWifiDot_ = dot;
                else settingBtDot_ = dot;
            }
        }

        settingRows_[i] = row;
        settingIconLabels_[i] = iconLbl;
        settingKeyLabels_[i] = keyLbl;
        settingValLabels_[i] = valLbl;
    }

    settingDownChev_ = lv_label_create(settingsLayer_);
    lv_obj_set_style_text_font(settingDownChev_, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(settingDownChev_, lv_color_hex(kColWhite), 0);
    lv_label_set_text(settingDownChev_, LV_SYMBOL_DOWN);
    lv_obj_align(settingDownChev_, LV_ALIGN_BOTTOM_MID, 0, -24);

    settingScrollThumb_ = createScrollbarThumb(settingsLayer_, 0, -31);

    // Full-screen car-safe Factory Reset warning & confirmation modal
    factoryResetPopup_ = lv_obj_create(settingsLayer_);
    lv_obj_remove_style_all(factoryResetPopup_);
    lv_obj_set_size(factoryResetPopup_, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_center(factoryResetPopup_);
    lv_obj_set_style_bg_color(factoryResetPopup_, lv_color_hex(kColBlack), 0);
    lv_obj_set_style_bg_opa(factoryResetPopup_, LV_OPA_COVER, 0);
    lv_obj_clear_flag(factoryResetPopup_, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(factoryResetPopup_, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t* warnIcon = lv_label_create(factoryResetPopup_);
    lv_obj_set_style_text_font(warnIcon, &lv_font_montserrat_24, 0);
    lv_obj_set_style_text_color(warnIcon, lv_color_hex(kColRaceRed), 0);
    lv_label_set_text(warnIcon, LV_SYMBOL_WARNING);
    lv_obj_align(warnIcon, LV_ALIGN_TOP_MID, 0, 50);

    lv_obj_t* warnTitle = lv_label_create(factoryResetPopup_);
    lv_obj_set_style_text_font(warnTitle, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_color(warnTitle, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_text_letter_space(warnTitle, 1, 0);
    lv_label_set_text(warnTitle, "FACTORY RESET?");
    lv_obj_align(warnTitle, LV_ALIGN_TOP_MID, 0, 90);

    lv_obj_t* warnBody = lv_label_create(factoryResetPopup_);
    lv_obj_set_style_text_font(warnBody, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(warnBody, lv_color_hex(kColSilver), 0);
    lv_obj_set_style_text_align(warnBody, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_set_style_text_line_space(warnBody, 4, 0);
    lv_label_set_text(warnBody, "Erases Wi-Fi, Bluetooth,\nsettings & logs, then reboots.");
    lv_obj_align(warnBody, LV_ALIGN_TOP_MID, 0, 128);

    static const char* kResetBtnText[2] = {"Cancel", LV_SYMBOL_WARNING "  Reset Device"};
    for (int i = 0; i < 2; ++i) {
        lv_obj_t* btn = lv_obj_create(factoryResetPopup_);
        lv_obj_remove_style_all(btn);
        lv_obj_set_size(btn, 250, 54);
        styleCardIdle(btn, 20);
        lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_align(btn, LV_ALIGN_TOP_MID, 0, 198 + i * 66);

        lv_obj_t* lbl = lv_label_create(btn);
        lv_obj_set_style_text_font(lbl, &lv_font_montserrat_20, 0);
        lv_obj_set_style_text_color(lbl, lv_color_hex(i == 1 ? kColRaceRed : kColWhite), 0);
        lv_label_set_text(lbl, kResetBtnText[i]);
        lv_obj_center(lbl);

        factoryResetBtns_[i] = btn;
        factoryResetBtnLabels_[i] = lbl;
    }
}

void ArqUi::updateSettings(const ControllerState& ctrl, const NetStatusView& net) {
    const auto& s = ctrl.settings();
    const auto& dsp = ctrl.dspState();
    const int focused = static_cast<int>(ctrl.focusedSettingsItem());
    const bool wifiConnected = (ctrl.wifiUiState() == WifiUiState::Connected);
    const bool bleConnected = net.bleConnected;
    const int activeIdx = ctrl.activePresetIndex();
    const bool resetOpen = ctrl.isFactoryResetPopupOpen();
    const int resetIdx = ctrl.factoryResetPopupIndex();

    // Zero-allocation FNV-1a diff hash
    Fnv1a hash;
    hash.mix(static_cast<uint32_t>(focused));
    hash.mix(static_cast<uint32_t>(s.buzzer));
    hash.mix(static_cast<uint32_t>(s.brightness));
    hash.mix(static_cast<uint32_t>(s.autoDimSec));
    hash.mix(static_cast<uint32_t>(s.autoReturnSec));
    hash.mix(static_cast<uint32_t>(s.volumeDisplay));
    hash.mix(static_cast<uint32_t>(s.afterPreset));
    hash.mix(wifiConnected ? 1u : 0u);
    hash.mix(bleConnected ? 2u : (net.blePairing ? 1u : 0u));
    hash.mix(static_cast<uint32_t>(net.bleBonds));
    hash.mix(static_cast<uint32_t>(activeIdx + 10));
    hash.mix(resetOpen ? 1u : 0u);
    hash.mix(static_cast<uint32_t>(resetIdx));
    if (activeIdx >= 0 && activeIdx < kPresetSlotCount) {
        hash.mixStr(dsp.presets[activeIdx].name);
    }
    const uint32_t h = hash.finish();
    if (h == lastSettingsHash_) {
        return;
    }
    lastSettingsHash_ = h;

    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::Presets)],
                      dsp.displayPresetName(activeIdx).c_str());
    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::WifiMenu)], LV_SYMBOL_RIGHT);
    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::BluetoothMenu)], LV_SYMBOL_RIGHT);
    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::About)], LV_SYMBOL_RIGHT);
    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::UpdateFirmware)], LV_SYMBOL_RIGHT);
    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::Reboot)], "");
    lv_label_set_text(settingValLabels_[static_cast<int>(SettingsItem::FactoryReset)], "");

    if (settingWifiDot_) {
        if (wifiConnected) lv_obj_clear_flag(settingWifiDot_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(settingWifiDot_, LV_OBJ_FLAG_HIDDEN);
    }
    if (settingBtDot_) {
        if (bleConnected) lv_obj_clear_flag(settingBtDot_, LV_OBJ_FLAG_HIDDEN);
        else lv_obj_add_flag(settingBtDot_, LV_OBJ_FLAG_HIDDEN);
    }

    auto updateSeg = [this](SettingsItem item, int selIdx) {
        const int rowIdx = static_cast<int>(item);
        const int count = segCount_[rowIdx];
        for (int j = 0; j < count; ++j) {
            lv_obj_t* cell = segCells_[rowIdx][j];
            lv_obj_t* lbl = segLabels_[rowIdx][j];
            if (!cell || !lbl) continue;
            if (j == selIdx) {
                lv_obj_set_style_bg_color(cell, lv_color_hex(kColRaceRed), 0);
                lv_obj_set_style_bg_grad_color(cell, lv_color_hex(kColRaceRedDark), 0);
                lv_obj_set_style_bg_grad_dir(cell, LV_GRAD_DIR_VER, 0);
                lv_obj_set_style_bg_opa(cell, LV_OPA_COVER, 0);
                lv_obj_set_style_text_color(lbl, lv_color_hex(kColWhite), 0);
            } else {
                lv_obj_set_style_bg_opa(cell, LV_OPA_TRANSP, 0);
                lv_obj_set_style_text_color(lbl, lv_color_hex(kColSilver), 0);
            }
        }
    };

    const int dimIdx = (s.autoDimSec == 0) ? 0 : (s.autoDimSec == 5 ? 1 : (s.autoDimSec == 10 ? 2 : 3));
    const int retIdx = (s.autoReturnSec == 5) ? 0 : 1;

    updateSeg(SettingsItem::Brightness, static_cast<int>(s.brightness));
    updateSeg(SettingsItem::AutoDim, dimIdx);
    updateSeg(SettingsItem::AutoReturn, retIdx);
    updateSeg(SettingsItem::VolumeDisplay, static_cast<int>(s.volumeDisplay));
    updateSeg(SettingsItem::Buzzer, static_cast<int>(s.buzzer));
    updateSeg(SettingsItem::AfterPreset, static_cast<int>(s.afterPreset));

    for (int i = 0; i < kSettingsRows; ++i) {
        const auto item = static_cast<SettingsItem>(i);
        const bool isFocused = (i == focused);
        const bool isCardTwoRow = (item == SettingsItem::Presets || segCount_[i] > 0);
        const lv_coord_t rad = isCardTwoRow ? 22 : 26;

        if (item == SettingsItem::Back) {
            styleNavPill(settingRows_[i], settingKeyLabels_[i], isFocused);
            continue;
        }

        if (isFocused) styleCardFocusCrimson(settingRows_[i], rad, isCardTwoRow);
        else styleCardIdle(settingRows_[i], rad);

        if (isCardTwoRow) {
            lv_obj_set_style_text_color(settingKeyLabels_[i],
                lv_color_hex(isFocused ? kColWhite : kColSilver), 0);
        }
        if (settingValLabels_[i] && item != SettingsItem::Presets) {
            lv_obj_set_style_text_color(settingValLabels_[i],
                lv_color_hex(isFocused ? kColWhite : kColSilver), 0);
        }
    }
    if (presetArrowLabel_) {
        const bool presetsFocused = (focused == static_cast<int>(SettingsItem::Presets));
        lv_obj_set_style_text_color(presetArrowLabel_,
            lv_color_hex(presetsFocused ? kColWhite : kColSilver), 0);
    }

    updateScrollBar(settingScrollThumb_, settingUpChev_, settingDownChev_, focused, kSettingsRows);
    if (focused != lastFocusedSetting_ && focused >= 0 && focused < kSettingsRows) {
        const lv_anim_enable_t anim = (lastFocusedSetting_ < 0) ? LV_ANIM_OFF : LV_ANIM_ON;
        lastFocusedSetting_ = focused;
        lv_obj_t* scrollTarget = (focused == static_cast<int>(SettingsItem::Back))
                                     ? lv_obj_get_parent(settingRows_[focused])
                                     : settingRows_[focused];
        lv_obj_scroll_to_view(scrollTarget, anim);
    }

    if (factoryResetPopup_) {
        if (resetOpen) {
            for (int i = 0; i < 2; ++i) {
                const bool sel = (i == resetIdx);
                if (sel) styleCardFocusRed(factoryResetBtns_[i], 20);
                else styleCardIdle(factoryResetBtns_[i], 20);
                lv_obj_set_style_text_color(factoryResetBtnLabels_[i],
                    lv_color_hex(sel ? kColWhite : (i == 1 ? kColRaceRed : kColSilver)), 0);
            }
            lv_obj_clear_flag(factoryResetPopup_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(factoryResetPopup_);
        } else {
            lv_obj_add_flag(factoryResetPopup_, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

}  // namespace goldhorn
