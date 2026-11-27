#include "arq_ui.h"
#include "arq_ui_theme.h"

#include <cstdio>
#include "app_config.h"

LV_IMG_DECLARE(arq_img_stripes);
LV_IMG_DECLARE(arq_img_goldhorn);
LV_IMG_DECLARE(arq_img_arq_pro);

namespace goldhorn {

using namespace ui;

void ArqUi::buildAboutLayer() {
    aboutLayer_ = lv_obj_create(scr_);
    styleTransparentLayer(aboutLayer_);
    lv_obj_add_flag(aboutLayer_, LV_OBJ_FLAG_HIDDEN);

    // 1. Top motorsport slanted red /// stripes (exact match to Presets/Settings header)
    lv_obj_t* stripes = createAlphaImg(aboutLayer_, &arq_img_stripes, kColRaceRed);
    lv_obj_align(stripes, LV_ALIGN_TOP_MID, 0, 44);

    // 2. GOLDHORN + ARQ [PRO] Brand Lockup + Racing Red divider rule
    lv_obj_t* ghLogo = createAlphaImg(aboutLayer_, &arq_img_goldhorn, kColWhite);
    lv_obj_align(ghLogo, LV_ALIGN_TOP_MID, 0, 73);

    lv_obj_t* arqLogo = lv_img_create(aboutLayer_);
    lv_obj_remove_style_all(arqLogo);
    lv_img_set_src(arqLogo, &arq_img_arq_pro);
    lv_obj_align(arqLogo, LV_ALIGN_TOP_MID, 0, 103);

    lv_obj_t* rule = lv_obj_create(aboutLayer_);
    lv_obj_remove_style_all(rule);
    lv_obj_set_size(rule, 244, 3);
    lv_obj_set_style_radius(rule, 2, 0);
    lv_obj_set_style_bg_color(rule, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_bg_opa(rule, LV_OPA_COVER, 0);
    lv_obj_align(rule, LV_ALIGN_TOP_MID, 0, 148);

    // 3. Version X.Y.Z (silver label + crisp white version number)
    char verBuf[48];
    snprintf(verBuf, sizeof(verBuf), "#B8BEC9 Version#  #FFFFFF %s#", APP_VERSION);
    lv_obj_t* verLbl = lv_label_create(aboutLayer_);
    lv_label_set_recolor(verLbl, true);
    lv_obj_set_style_text_font(verLbl, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(verLbl, lv_color_hex(kColWhite), 0);
    lv_label_set_text(verLbl, verBuf);
    lv_obj_align(verLbl, LV_ALIGN_TOP_MID, 0, 168);

    // 4. "—  CREATOR  —" + Creator Name
    lv_obj_t* creatorHdr = lv_label_create(aboutLayer_);
    lv_obj_set_style_text_font(creatorHdr, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_letter_space(creatorHdr, 2, 0);
    lv_obj_set_style_text_color(creatorHdr, lv_color_hex(kColWhite), 0);
    lv_label_set_text(creatorHdr, "CREATOR");
    lv_obj_align(creatorHdr, LV_ALIGN_TOP_MID, 0, 214);
    lv_obj_update_layout(creatorHdr);

    lv_obj_t* dashL = lv_obj_create(aboutLayer_);
    lv_obj_remove_style_all(dashL);
    lv_obj_set_size(dashL, 34, 3);
    lv_obj_set_style_radius(dashL, 2, 0);
    lv_obj_set_style_bg_color(dashL, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_bg_opa(dashL, LV_OPA_COVER, 0);
    lv_obj_align_to(dashL, creatorHdr, LV_ALIGN_OUT_LEFT_MID, -12, 0);

    lv_obj_t* dashR = lv_obj_create(aboutLayer_);
    lv_obj_remove_style_all(dashR);
    lv_obj_set_size(dashR, 34, 3);
    lv_obj_set_style_radius(dashR, 2, 0);
    lv_obj_set_style_bg_color(dashR, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_bg_opa(dashR, LV_OPA_COVER, 0);
    lv_obj_align_to(dashR, creatorHdr, LV_ALIGN_OUT_RIGHT_MID, 12, 0);

    lv_obj_t* creatorName = lv_label_create(aboutLayer_);
    lv_obj_set_style_text_font(creatorName, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_color(creatorName, lv_color_hex(kColWhite), 0);
    lv_label_set_text(creatorName, APP_CREATOR);
    lv_obj_align(creatorName, LV_ALIGN_TOP_MID, 0, 244);

    // 5. "< Back" pill highlighted with the exact Settings crimson focus style
    lv_obj_t* backBtn = lv_obj_create(aboutLayer_);
    lv_obj_remove_style_all(backBtn);
    lv_obj_set_size(backBtn, 136, 44);
    styleCardFocusCrimson(backBtn, 22);
    lv_obj_clear_flag(backBtn, LV_OBJ_FLAG_SCROLLABLE);
    lv_obj_align(backBtn, LV_ALIGN_BOTTOM_MID, 0, -40);

    lv_obj_t* backLbl = lv_label_create(backBtn);
    lv_obj_set_style_text_font(backLbl, &lv_font_montserrat_20, 0);
    lv_obj_set_style_text_color(backLbl, lv_color_hex(kColWhite), 0);
    lv_label_set_text(backLbl, LV_SYMBOL_LEFT "  Back");
    lv_obj_center(backLbl);
}

}  // namespace goldhorn
