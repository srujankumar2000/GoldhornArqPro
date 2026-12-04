#include "arq_ui.h"
#include "arq_ui_theme.h"

#include <cstdio>
#include "app_config.h"

LV_IMG_DECLARE(arq_img_stripes);
LV_IMG_DECLARE(arq_img_arq_pro);
LV_IMG_DECLARE(arq_img_audiotunerz);

namespace goldhorn {

using namespace ui;

void ArqUi::buildAboutLayer() {
    aboutLayer_ = lv_obj_create(scr_);
    styleTransparentLayer(aboutLayer_);
    lv_obj_add_flag(aboutLayer_, LV_OBJ_FLAG_HIDDEN);

    // 1. Top motorsport slanted red /// stripes (centered composition inside 390x390 circle)
    lv_obj_t* stripes = createAlphaImg(aboutLayer_, &arq_img_stripes, kColRaceRed);
    lv_obj_align(stripes, LV_ALIGN_TOP_MID, 0, 56);

    // 2. ARQ [PRO] Brand Lockup
    lv_obj_t* arqLogo = lv_img_create(aboutLayer_);
    lv_obj_remove_style_all(arqLogo);
    lv_img_set_src(arqLogo, &arq_img_arq_pro);
    lv_obj_align(arqLogo, LV_ALIGN_TOP_MID, 0, 80);

    // 3. Version number ("2026.1.0") + wide Racing Red divider rule
    lv_obj_t* verLbl = lv_label_create(aboutLayer_);
    lv_obj_set_style_text_font(verLbl, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_color(verLbl, lv_color_hex(kColWhite), 0);
    lv_label_set_text(verLbl, APP_VERSION);
    lv_obj_align(verLbl, LV_ALIGN_TOP_MID, 0, 122);

    lv_obj_t* rule = lv_obj_create(aboutLayer_);
    lv_obj_remove_style_all(rule);
    lv_obj_set_size(rule, 248, 3);
    lv_obj_set_style_radius(rule, 2, 0);
    lv_obj_set_style_bg_color(rule, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    lv_obj_align(rule, LV_ALIGN_TOP_MID, 0, 154);

    // 4. AUDIO TUNERZ + waveform graphic
    lv_obj_t* atLogo = lv_img_create(aboutLayer_);
    lv_obj_remove_style_all(atLogo);
    lv_img_set_src(atLogo, &arq_img_audiotunerz);
    lv_obj_align(atLogo, LV_ALIGN_TOP_MID, 0, 170);

    // 5. Circular side-by-side Back & More ("..." icon) buttons
    lv_obj_t* navRow = lv_obj_create(aboutLayer_);
    lv_obj_remove_style_all(navRow);
    lv_obj_set_size(navRow, 204, 84);
    lv_obj_set_layout(navRow, LV_LAYOUT_FLEX);
    lv_obj_set_flex_flow(navRow, LV_FLEX_FLOW_ROW);
    lv_obj_set_flex_align(navRow, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER, LV_FLEX_ALIGN_CENTER);
    lv_obj_set_style_pad_column(navRow, 22, 0);
    lv_obj_clear_flag(navRow, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(navRow, LV_ALIGN_TOP_MID, 0, 264);

    aboutBackBtn_ = createCircleNavBtn(navRow, LV_SYMBOL_LEFT, "Back", &aboutBackLabel_);
    aboutMoreBtn_ = createCircleNavBtn(navRow, "", "More", &aboutMoreLabel_);
    // Three crisp horizontal "..." dots inside the More circle
    for (int d = -1; d <= 1; ++d) {
        lv_obj_t* dot = lv_obj_create(aboutMoreBtn_);
        lv_obj_remove_style_all(dot);
        lv_obj_set_size(dot, 6, 6);
        lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(dot, lv_color_hex(kColWhite), 0);
        lv_obj_set_style_bg_opa(dot, LV_OPA_COVER, 0);
        lv_obj_clear_flag(dot, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_align(dot, LV_ALIGN_TOP_MID, d * 11, 24);
    }

    styleNavPill(aboutBackBtn_, aboutBackLabel_, true);
    styleNavPill(aboutMoreBtn_, aboutMoreLabel_, false);

    // 6. Full-screen Device Information overlay (Creator, IP, MAC + Back circle)
    aboutDetailsModal_ = lv_obj_create(aboutLayer_);
    lv_obj_remove_style_all(aboutDetailsModal_);
    lv_obj_set_size(aboutDetailsModal_, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_center(aboutDetailsModal_);
    lv_obj_set_style_bg_color(aboutDetailsModal_, lv_color_hex(kColBlack), 0);
    lv_obj_set_style_bg_opa(aboutDetailsModal_, LV_OPA_COVER, 0);
    lv_obj_clear_flag(aboutDetailsModal_, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(aboutDetailsModal_, LV_OBJ_FLAG_HIDDEN);

    lv_obj_t* dStripes = createAlphaImg(aboutDetailsModal_, &arq_img_stripes, kColRaceRed);
    lv_obj_align(dStripes, LV_ALIGN_TOP_MID, 0, 26);

    lv_obj_t* dTitle = lv_label_create(aboutDetailsModal_);
    lv_obj_set_style_text_font(dTitle, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(dTitle, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_text_letter_space(dTitle, 1, 0);
    lv_label_set_text(dTitle, "DEVICE INFO");
    lv_obj_align(dTitle, LV_ALIGN_TOP_MID, 0, 52);

    lv_obj_t* card = lv_obj_create(aboutDetailsModal_);
    lv_obj_remove_style_all(card);
    lv_obj_set_size(card, 286, 174);
    styleCardIdle(card, 20);
    lv_obj_set_style_pad_hor(card, 16, 0);
    lv_obj_set_style_pad_ver(card, 12, 0);
    lv_obj_clear_flag(card, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(card, LV_ALIGN_TOP_MID, 0, 88);

    auto addRow = [&](lv_coord_t y, const char* k, const char* v) -> lv_obj_t* {
        lv_obj_t* kLbl = lv_label_create(card);
        lv_obj_set_style_text_font(kLbl, &lv_font_montserrat_14, 0);
        lv_obj_set_style_text_color(kLbl, lv_color_hex(kColMutedText), 0);
        lv_obj_set_style_text_letter_space(kLbl, 1, 0);
        lv_label_set_text(kLbl, k);
        lv_obj_align(kLbl, LV_ALIGN_TOP_MID, 0, y);

        lv_obj_t* vLbl = lv_label_create(card);
        lv_obj_set_style_text_font(vLbl, &lv_font_montserrat_18, 0);
        lv_obj_set_style_text_color(vLbl, lv_color_hex(kColWhite), 0);
        lv_obj_set_width(vLbl, 254);
        lv_label_set_long_mode(vLbl, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(vLbl, LV_TEXT_ALIGN_CENTER, 0);
        lv_label_set_text(vLbl, v);
        lv_obj_align(vLbl, LV_ALIGN_TOP_MID, 0, y + 18);
        return vLbl;
    };

    addRow(0, "CREATOR", APP_CREATOR);
    aboutIpValLabel_  = addRow(52, "IP ADDRESS", "Not Connected");
    aboutMacValLabel_ = addRow(104, "MAC ADDRESS", "--:--:--:--:--:--");

    lv_obj_t* detBackLbl = nullptr;
    lv_obj_t* detBackBtn = createCircleNavBtn(aboutDetailsModal_, LV_SYMBOL_LEFT, "Back", &detBackLbl);
    styleNavPill(detBackBtn, detBackLbl, true);
    lv_obj_align(detBackBtn, LV_ALIGN_TOP_MID, 0, 276);
}

void ArqUi::updateAbout(const ControllerState& ctrl, const NetStatusView& net) {
    const int idx = ctrl.focusedAboutIndex();
    const bool detOpen = ctrl.isAboutDetailsOpen();
    const char* ip = (net.deviceIp && net.deviceIp[0] != '\0') ? net.deviceIp : "Not Connected";
    const char* mac = (net.deviceMac && net.deviceMac[0] != '\0') ? net.deviceMac : "--:--:--:--:--:--";

    Fnv1a hash;
    hash.mix(static_cast<uint32_t>(idx));
    hash.mix(detOpen ? 1u : 0u);
    hash.mixStr(ip);
    hash.mixStr(mac);
    const uint32_t h = hash.finish();
    if (h == lastAboutHash_) return;
    lastAboutHash_ = h;

    if (aboutBackBtn_ && aboutBackLabel_) {
        styleNavPill(aboutBackBtn_, aboutBackLabel_, idx == 0);
    }
    if (aboutMoreBtn_ && aboutMoreLabel_) {
        styleNavPill(aboutMoreBtn_, aboutMoreLabel_, idx == 1);
    }

    if (aboutDetailsModal_) {
        if (detOpen) {
            if (aboutIpValLabel_) lv_label_set_text(aboutIpValLabel_, ip);
            if (aboutMacValLabel_) lv_label_set_text(aboutMacValLabel_, mac);
            lv_obj_clear_flag(aboutDetailsModal_, LV_OBJ_FLAG_HIDDEN);
            lv_obj_move_foreground(aboutDetailsModal_);
        } else {
            lv_obj_add_flag(aboutDetailsModal_, LV_OBJ_FLAG_HIDDEN);
        }
    }
}

}  // namespace goldhorn
