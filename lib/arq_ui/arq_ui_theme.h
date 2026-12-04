#pragma once

#include <lvgl.h>
#include <cstdint>
#include <string>
#include "pin_config.h"

namespace goldhorn::ui {

// Motorsport Red & Dark Carbon Cluster Palette
constexpr uint32_t kColBlack         = 0x000000;
constexpr uint32_t kColBezelRing     = 0x171A1E;
constexpr uint32_t kColTrack         = 0x202226;
constexpr uint32_t kColRaceRed       = 0xFF141E;
constexpr uint32_t kColRaceRedDark   = 0xCC0D16;
constexpr uint32_t kColSubCyan       = 0x00A8C6;  // Refined cockpit cyan (car-safe, zero glare)
constexpr uint32_t kColEmerald       = 0x00E676;
constexpr uint32_t kColWhite         = 0xFFFFFF;
constexpr uint32_t kColSilver        = 0xDCE1E8;
constexpr uint32_t kColMutedText     = 0x9BA2AE;
constexpr uint32_t kColCardBgLeft    = 0x13151A;
constexpr uint32_t kColCardBorder    = 0x252831;
constexpr uint32_t kColScrollTrack   = 0x22252C;

// Smooth Motorsport Arc Geometry (350x350, 12px stroke, 276-deg sweep framing ARQ [PRO])
constexpr int16_t kArcSize      = 350;
constexpr int16_t kArcWidth     = 12;
constexpr int16_t kArcStartDeg  = 132;
constexpr int16_t kArcSweepDeg  = 276;
constexpr float   kArcMidRadius = 169.0f;
constexpr int32_t kArcScaleMax  = 1000;

constexpr int16_t kScrollTrackH = 136;
constexpr int16_t kScrollThumbH = 44;

// Zero-allocation FNV-1a 32-bit diff hash helper for LVGL idle-tick skipping
struct Fnv1a {
    uint32_t h = 2166136261u;

    void mix(uint32_t v) {
        h ^= v;
        h *= 16777619u;
    }

    void mixStr(const char* s) {
        if (!s) return;
        for (const char* p = s; *p != '\0'; ++p) {
            mix(static_cast<uint8_t>(*p));
        }
    }

    void mixStr(const std::string& s) {
        for (char c : s) {
            mix(static_cast<uint8_t>(c));
        }
    }

    uint32_t finish() const { return h ? h : 1u; }
};

inline void styleTransparentLayer(lv_obj_t* obj) {
    lv_obj_remove_style_all(obj);
    lv_obj_set_size(obj, LCD_WIDTH, LCD_HEIGHT);
    lv_obj_center(obj);
    lv_obj_set_style_bg_opa(obj, LV_OPA_TRANSP, 0);
    lv_obj_clear_flag(obj, LV_OBJ_FLAG_SCROLLABLE);
}

inline lv_obj_t* createAlphaImg(lv_obj_t* parent, const lv_img_dsc_t* src, uint32_t colorHex) {
    lv_obj_t* img = lv_img_create(parent);
    lv_obj_remove_style_all(img);
    lv_img_set_src(img, src);
    lv_obj_set_style_img_recolor(img, lv_color_hex(colorHex), 0);
    lv_obj_set_style_img_recolor_opa(img, LV_OPA_COVER, 0);
    return img;
}

inline void styleCardIdle(lv_obj_t* row, lv_coord_t radius) {
    lv_obj_set_style_radius(row, radius, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(0x161920), 0);
    lv_obj_set_style_bg_grad_dir(row, LV_GRAD_DIR_NONE, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(row, 1, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(kColCardBorder), 0);
}

inline void styleCardFocusRed(lv_obj_t* row, lv_coord_t radius) {
    lv_obj_set_style_radius(row, radius, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_bg_grad_color(row, lv_color_hex(kColRaceRedDark), 0);
    lv_obj_set_style_bg_grad_dir(row, LV_GRAD_DIR_HOR, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(0xFF4D55), 0);
    lv_obj_set_style_border_width(row, 1, 0);
}

inline void styleCardFocusCrimson(lv_obj_t* row, lv_coord_t radius, bool subtleTwoRow = false) {
    lv_obj_set_style_radius(row, radius, 0);
    lv_obj_set_style_bg_color(row, lv_color_hex(subtleTwoRow ? 0x1B0608 : 0x31060B), 0);
    lv_obj_set_style_bg_grad_dir(row, LV_GRAD_DIR_NONE, 0);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(row, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_border_width(row, 2, 0);
}

inline lv_obj_t* createCircleNavBtn(lv_obj_t* parent, const char* icon, const char* text, lv_obj_t** outTextLbl = nullptr) {
    lv_obj_t* btn = lv_obj_create(parent);
    lv_obj_remove_style_all(btn);
    lv_obj_set_size(btn, 80, 80);
    lv_obj_clear_flag(btn, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);

    lv_obj_t* ico = lv_label_create(btn);
    lv_obj_set_style_text_font(ico, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_color(ico, lv_color_hex(kColWhite), 0);
    lv_label_set_text(ico, icon);
    lv_obj_align(ico, LV_ALIGN_TOP_MID, 0, 15);

    lv_obj_t* lbl = lv_label_create(btn);
    lv_obj_set_style_text_font(lbl, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(lbl, lv_color_hex(kColSilver), 0);
    lv_label_set_text(lbl, text);
    lv_obj_align(lbl, LV_ALIGN_BOTTOM_MID, 0, -15);
    if (outTextLbl) *outTextLbl = lbl;
    return btn;
}

inline void styleNavPill(lv_obj_t* btn, lv_obj_t* lbl, bool focused) {
    if (focused) {
        styleCardFocusCrimson(btn, LV_RADIUS_CIRCLE);
        if (lbl) lv_obj_set_style_text_color(lbl, lv_color_hex(kColWhite), 0);
    } else {
        styleCardIdle(btn, LV_RADIUS_CIRCLE);
        lv_obj_set_style_border_color(btn, lv_color_hex(0x3A404E), 0);
        if (lbl) lv_obj_set_style_text_color(lbl, lv_color_hex(kColSilver), 0);
    }
}

inline lv_obj_t* createScrollbarThumb(lv_obj_t* parent, lv_coord_t yOff) {
    lv_obj_t* track = lv_obj_create(parent);
    lv_obj_remove_style_all(track);
    lv_obj_set_size(track, 5, kScrollTrackH);
    lv_obj_set_style_radius(track, 3, 0);
    lv_obj_set_style_bg_color(track, lv_color_hex(kColScrollTrack), 0);
    lv_obj_set_style_bg_opa(track, LV_OPA_COVER, 0);
    lv_obj_align(track, LV_ALIGN_RIGHT_MID, -22, yOff);

    lv_obj_t* thumb = lv_obj_create(track);
    lv_obj_remove_style_all(thumb);
    lv_obj_set_size(thumb, 5, kScrollThumbH);
    lv_obj_set_style_radius(thumb, 3, 0);
    lv_obj_set_style_bg_color(thumb, lv_color_hex(kColRaceRed), 0);
    lv_obj_set_style_bg_opa(thumb, LV_OPA_COVER, 0);
    lv_obj_set_pos(thumb, 0, 0);
    return thumb;
}

}  // namespace goldhorn::ui
