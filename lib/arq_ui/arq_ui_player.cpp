#include "arq_ui.h"
#include "arq_ui_theme.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

LV_IMG_DECLARE(arq_img_arq_pro);
LV_IMG_DECLARE(arq_icon_play);
LV_IMG_DECLARE(arq_icon_play_pause);
LV_IMG_DECLARE(arq_icon_prev);
LV_IMG_DECLARE(arq_icon_next);

namespace goldhorn {

using namespace ui;

void ArqUi::buildPlayerLayer() {
    playerLayer_ = lv_obj_create(scr_);
    styleTransparentLayer(playerLayer_);
    lv_obj_add_flag(playerLayer_, LV_OBJ_FLAG_HIDDEN);

    // 1. Track Title & Artist (or connected device name / 1.2s Volume HUD)
    playerTitleLabel_ = lv_label_create(playerLayer_);
    lv_obj_set_style_text_font(playerTitleLabel_, &lv_font_montserrat_22, 0);
    lv_obj_set_style_text_color(playerTitleLabel_, lv_color_hex(kColWhite), 0);
    lv_obj_set_width(playerTitleLabel_, 224);
    lv_label_set_long_mode(playerTitleLabel_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(playerTitleLabel_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(playerTitleLabel_, "Now Playing");
    lv_obj_align(playerTitleLabel_, LV_ALIGN_TOP_MID, 0, 72);

    playerArtistLabel_ = lv_label_create(playerLayer_);
    lv_obj_set_style_text_font(playerArtistLabel_, &lv_font_montserrat_16, 0);
    lv_obj_set_style_text_color(playerArtistLabel_, lv_color_hex(kColMutedText), 0);
    lv_obj_set_width(playerArtistLabel_, 220);
    lv_label_set_long_mode(playerArtistLabel_, LV_LABEL_LONG_DOT);
    lv_obj_set_style_text_align(playerArtistLabel_, LV_TEXT_ALIGN_CENTER, 0);
    lv_label_set_text(playerArtistLabel_, "Bluetooth Remote");
    lv_obj_align(playerArtistLabel_, LV_ALIGN_TOP_MID, 0, 100);

    // 2. Motorsport red mini waveform divider
    playerEqLineL_ = lv_obj_create(playerLayer_);
    lv_obj_remove_style_all(playerEqLineL_);
    lv_obj_set_size(playerEqLineL_, 46, 2);
    lv_obj_set_style_bg_color(playerEqLineL_, lv_color_hex(0x6E0B10), 0);
    lv_obj_set_style_bg_opa(playerEqLineL_, LV_OPA_COVER, 0);
    lv_obj_align(playerEqLineL_, LV_ALIGN_TOP_MID, -56, 134);

    playerEqLineR_ = lv_obj_create(playerLayer_);
    lv_obj_remove_style_all(playerEqLineR_);
    lv_obj_set_size(playerEqLineR_, 46, 2);
    lv_obj_set_style_bg_color(playerEqLineR_, lv_color_hex(0x6E0B10), 0);
    lv_obj_set_style_bg_opa(playerEqLineR_, LV_OPA_COVER, 0);
    lv_obj_align(playerEqLineR_, LV_ALIGN_TOP_MID, 56, 134);

    static constexpr int16_t kEqHeights[9] = {4, 8, 12, 18, 22, 18, 12, 8, 4};
    for (int i = 0; i < 9; ++i) {
        lv_obj_t* bar = lv_obj_create(playerLayer_);
        lv_obj_remove_style_all(bar);
        lv_obj_set_size(bar, 3, kEqHeights[i]);
        lv_obj_set_style_radius(bar, 1, 0);
        lv_obj_set_style_bg_color(bar, lv_color_hex(kColRaceRed), 0);
        lv_obj_set_style_bg_opa(bar, LV_OPA_COVER, 0);
        lv_obj_align(bar, LV_ALIGN_TOP_MID, (i - 4) * 5, 135 - (kEqHeights[i] / 2));
        playerEqBars_[i] = bar;
    }

    // 3. Left Prev & Right Next Buttons (56x56 dark carbon circles)
    auto makeSideBtn = [this](lv_coord_t xOff, const lv_img_dsc_t* iconSrc, lv_obj_t*& outBtn, lv_obj_t*& outIcon) {
        outBtn = lv_obj_create(playerLayer_);
        lv_obj_remove_style_all(outBtn);
        lv_obj_set_size(outBtn, 56, 56);
        lv_obj_set_style_radius(outBtn, LV_RADIUS_CIRCLE, 0);
        lv_obj_set_style_bg_color(outBtn, lv_color_hex(kColCardBgLeft), 0);
        lv_obj_set_style_bg_opa(outBtn, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(outBtn, 1, 0);
        lv_obj_set_style_border_color(outBtn, lv_color_hex(0x323744), 0);
        lv_obj_clear_flag(outBtn, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
        lv_obj_align(outBtn, LV_ALIGN_CENTER, xOff, 14);

        outIcon = lv_img_create(outBtn);
        lv_obj_remove_style_all(outIcon);
        lv_img_set_src(outIcon, iconSrc);
        lv_obj_set_style_img_recolor(outIcon, lv_color_hex(kColWhite), 0);
        lv_obj_set_style_img_recolor_opa(outIcon, LV_OPA_COVER, 0);
        lv_obj_center(outIcon);
    };
    makeSideBtn(-118, &arq_icon_prev, playerPrevBtn_, playerPrevIcon_);
    makeSideBtn(+118, &arq_icon_next, playerNextBtn_, playerNextIcon_);

    // 4. Large Center Play/Pause Button (116x116 with glowing Racing Red ring)
    playerPlayGlow_ = lv_obj_create(playerLayer_);
    lv_obj_remove_style_all(playerPlayGlow_);
    lv_obj_set_size(playerPlayGlow_, 126, 126);
    lv_obj_set_style_radius(playerPlayGlow_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_opa(playerPlayGlow_, LV_OPA_TRANSP, 0);
    lv_obj_set_style_border_width(playerPlayGlow_, 3, 0);
    lv_obj_set_style_border_color(playerPlayGlow_, lv_color_hex(0x52080E), 0);
    lv_obj_clear_flag(playerPlayGlow_, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(playerPlayGlow_, LV_ALIGN_CENTER, 0, 14);

    playerPlayBtn_ = lv_obj_create(playerLayer_);
    lv_obj_remove_style_all(playerPlayBtn_);
    lv_obj_set_size(playerPlayBtn_, 116, 116);
    lv_obj_set_style_radius(playerPlayBtn_, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_bg_color(playerPlayBtn_, lv_color_hex(0x2A060B), 0);
    lv_obj_set_style_bg_grad_color(playerPlayBtn_, lv_color_hex(0x100204), 0);
    lv_obj_set_style_bg_grad_dir(playerPlayBtn_, LV_GRAD_DIR_VER, 0);
    lv_obj_set_style_bg_opa(playerPlayBtn_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_width(playerPlayBtn_, 3, 0);
    lv_obj_set_style_border_color(playerPlayBtn_, lv_color_hex(kColRaceRed), 0);
    lv_obj_clear_flag(playerPlayBtn_, LV_OBJ_FLAG_SCROLLABLE | LV_OBJ_FLAG_CLICKABLE);
    lv_obj_align(playerPlayBtn_, LV_ALIGN_CENTER, 0, 14);

    playerPauseBarL_ = lv_obj_create(playerPlayBtn_);
    lv_obj_remove_style_all(playerPauseBarL_);
    lv_obj_set_size(playerPauseBarL_, 12, 40);
    lv_obj_set_style_radius(playerPauseBarL_, 5, 0);
    lv_obj_set_style_bg_color(playerPauseBarL_, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_bg_opa(playerPauseBarL_, LV_OPA_COVER, 0);
    lv_obj_align(playerPauseBarL_, LV_ALIGN_CENTER, -12, 0);

    playerPauseBarR_ = lv_obj_create(playerPlayBtn_);
    lv_obj_remove_style_all(playerPauseBarR_);
    lv_obj_set_size(playerPauseBarR_, 12, 40);
    lv_obj_set_style_radius(playerPauseBarR_, 5, 0);
    lv_obj_set_style_bg_color(playerPauseBarR_, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_bg_opa(playerPauseBarR_, LV_OPA_COVER, 0);
    lv_obj_align(playerPauseBarR_, LV_ALIGN_CENTER, 12, 0);

    playerPlayIcon_ = lv_img_create(playerPlayBtn_);
    lv_obj_remove_style_all(playerPlayIcon_);
    lv_img_set_src(playerPlayIcon_, &arq_icon_play);
    lv_obj_set_style_img_recolor(playerPlayIcon_, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_img_recolor_opa(playerPlayIcon_, LV_OPA_COVER, 0);
    lv_obj_align(playerPlayIcon_, LV_ALIGN_CENTER, 4, 0);
    lv_obj_add_flag(playerPlayIcon_, LV_OBJ_FLAG_HIDDEN);

    playerPlayPauseIcon_ = lv_img_create(playerPlayBtn_);
    lv_obj_remove_style_all(playerPlayPauseIcon_);
    lv_img_set_src(playerPlayPauseIcon_, &arq_icon_play_pause);
    lv_obj_set_style_img_recolor(playerPlayPauseIcon_, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_img_recolor_opa(playerPlayPauseIcon_, LV_OPA_COVER, 0);
    lv_obj_align(playerPlayPauseIcon_, LV_ALIGN_CENTER, 2, 0);
    lv_obj_add_flag(playerPlayPauseIcon_, LV_OBJ_FLAG_HIDDEN);

    // 5. Bottom ARQ [PRO] emblem
    lv_obj_t* arqBrand = lv_img_create(playerLayer_);
    lv_obj_remove_style_all(arqBrand);
    lv_img_set_src(arqBrand, &arq_img_arq_pro);
    lv_obj_align(arqBrand, LV_ALIGN_BOTTOM_MID, 0, -52);

    // 6. Perimeter Racing Red Master Volume Arc + White Radial Needle
    playerArc_ = lv_arc_create(playerLayer_);
    lv_obj_set_size(playerArc_, kArcSize, kArcSize);
    lv_obj_center(playerArc_);
    lv_arc_set_rotation(playerArc_, kArcStartDeg);
    lv_arc_set_bg_angles(playerArc_, 0, kArcSweepDeg);
    lv_arc_set_range(playerArc_, 0, kArcScaleMax);
    lv_arc_set_value(playerArc_, 500);
    lv_obj_clear_flag(playerArc_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_set_style_arc_color(playerArc_, lv_color_hex(kColTrack), LV_PART_MAIN);
    lv_obj_set_style_arc_width(playerArc_, kArcWidth, LV_PART_MAIN);
    lv_obj_set_style_arc_rounded(playerArc_, true, LV_PART_MAIN);
    lv_obj_set_style_arc_color(playerArc_, lv_color_hex(kColRaceRed), LV_PART_INDICATOR);
    lv_obj_set_style_arc_width(playerArc_, kArcWidth, LV_PART_INDICATOR);
    lv_obj_set_style_arc_rounded(playerArc_, true, LV_PART_INDICATOR);
    lv_obj_set_style_bg_opa(playerArc_, LV_OPA_TRANSP, LV_PART_KNOB);
    lv_obj_set_style_pad_all(playerArc_, 0, LV_PART_KNOB);

    playerNeedleLine_ = lv_line_create(playerLayer_);
    lv_obj_remove_style_all(playerNeedleLine_);
    lv_obj_set_pos(playerNeedleLine_, 0, 0);
    lv_obj_set_size(playerNeedleLine_, 1, 1);
    lv_obj_set_style_line_color(playerNeedleLine_, lv_color_hex(kColWhite), 0);
    lv_obj_set_style_line_width(playerNeedleLine_, 5, 0);
    lv_obj_set_style_line_rounded(playerNeedleLine_, false, 0);
    lv_obj_clear_flag(playerNeedleLine_, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_flag(playerNeedleLine_, LV_OBJ_FLAG_HIDDEN);
}

void ArqUi::flashPlayerButton(int buttonIdx) {
    playerFlashBtn_ = buttonIdx;
    playerFlashUntilMs_ = millis() + 160;
    if (buttonIdx == 0 && playerPrevBtn_) {
        lv_obj_set_style_border_color(playerPrevBtn_, lv_color_hex(kColWhite), 0);
        lv_obj_set_style_border_width(playerPrevBtn_, 2, 0);
    } else if (buttonIdx == 1 && playerPlayBtn_) {
        lv_obj_set_style_border_color(playerPlayBtn_, lv_color_hex(kColWhite), 0);
        lv_obj_set_style_border_width(playerPlayBtn_, 4, 0);
    } else if (buttonIdx == 2 && playerNextBtn_) {
        lv_obj_set_style_border_color(playerNextBtn_, lv_color_hex(kColWhite), 0);
        lv_obj_set_style_border_width(playerNextBtn_, 2, 0);
    }
}

void ArqUi::updatePlayer(const ControllerState& ctrl) {
    const uint32_t now = millis();
    const bool muted = ctrl.isMuted();
    const int val = ctrl.displayedMasterVolume();
    const int maxV = std::max(1, ctrl.masterMax());
    const float frac = static_cast<float>(val) / static_cast<float>(maxV);
    arcTarget_ = muted ? 0.0f : (frac * static_cast<float>(kArcScaleMax));
    needleShouldShow_ = (!muted && val > 0);

    if (lastPlayerVolStep_ >= 0 && val != lastPlayerVolStep_ && !muted) {
        playerVolHudUntilMs_ = now + 1200;
        playerVolHudActive_ = true;
    }
    lastPlayerVolStep_ = val;
    const bool showVolHud = (!muted && playerVolHudActive_ && static_cast<int32_t>(playerVolHudUntilMs_ - now) > 0);
    if (!showVolHud) {
        playerVolHudActive_ = false;
    }

    const auto& media = ctrl.mediaInfo();
    const bool hasLiveState = media.hasLiveState;
    const bool isPlaying = (media.playback == MediaPlaybackState::Playing);
    const bool isIdle = hasLiveState && (media.playback == MediaPlaybackState::Idle && !media.hasMetadata);

    // Zero-allocation lookup of connected peer's resolved Bluetooth name
    const char* connectedPeerName = "";
    for (const auto& p : ctrl.blePeers()) {
        if (p.connected && !p.name.empty()) {
            connectedPeerName = p.name.c_str();
            break;
        }
    }

    const bool showPercent = (ctrl.settings().volumeDisplay == VolumeDisplayMode::Percent);
    const int hudVal = showPercent ? static_cast<int>(lroundf(frac * 100.0f)) : val;

    Fnv1a hash;
    hash.mix(muted ? 1u : 0u);
    hash.mix(showVolHud ? static_cast<uint32_t>(hudVal + (showPercent ? 500 : 100)) : 0u);
    hash.mix(hasLiveState ? 1u : 0u);
    hash.mix(static_cast<uint32_t>(media.playback));
    hash.mix(media.hasMetadata ? 1u : 0u);
    hash.mixStr(media.title);
    hash.mix(0xFFu);
    hash.mixStr(media.artist);
    hash.mix(0xFEu);
    hash.mixStr(connectedPeerName);
    const uint32_t h = hash.finish();
    if (h == lastPlayerHash_) {
        return;
    }
    lastPlayerHash_ = h;

    char volBuf[24];
    const char* line1 = "";
    const char* line2 = "";
    uint32_t line1Col = kColWhite;

    if (muted) {
        line1 = "MUTED";
        line1Col = kColRaceRed;
        line2 = !media.title.empty() ? media.title.c_str() : "Double-Tap to Unmute";
    } else if (showVolHud) {
        if (showPercent) snprintf(volBuf, sizeof(volBuf), "VOLUME  %d%%", hudVal);
        else snprintf(volBuf, sizeof(volBuf), "VOLUME  %d", hudVal);
        line1 = volBuf;
        line2 = "MASTER";
    } else if (!media.title.empty() && !media.artist.empty()) {
        line1 = media.title.c_str();
        line2 = media.artist.c_str();
    } else if (!media.title.empty()) {
        line1 = media.title.c_str();
    } else if (!media.artist.empty()) {
        line1 = media.artist.c_str();
        line2 = "Now Playing";
    } else if (!hasLiveState) {
        line1 = (connectedPeerName[0] != '\0') ? connectedPeerName : "Bluetooth Audio";
        line2 = "Bluetooth Remote";
    } else if (isPlaying) {
        line1 = "Now Playing";
        line2 = "Audio source connected";
    } else if (media.playback == MediaPlaybackState::Paused) {
        line1 = "Paused";
        line2 = "Audio source connected";
    } else {
        line1 = "No Audio Playing";
        line1Col = kColMutedText;
    }

    lv_obj_set_style_text_color(playerTitleLabel_, lv_color_hex(line1Col), 0);
    lv_label_set_text(playerTitleLabel_, line1);
    if (line2[0] == '\0') {
        lv_obj_align(playerTitleLabel_, LV_ALIGN_TOP_MID, 0, 86);
        lv_obj_add_flag(playerArtistLabel_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_align(playerTitleLabel_, LV_ALIGN_TOP_MID, 0, 72);
        lv_obj_clear_flag(playerArtistLabel_, LV_OBJ_FLAG_HIDDEN);
        lv_label_set_text(playerArtistLabel_, line2);
    }

    const bool eqLit = !muted && (!hasLiveState || isPlaying);
    const uint32_t eqBarCol = eqLit ? kColRaceRed : 0x4A4E58;
    const uint32_t eqLineCol = eqLit ? 0x6E0B10 : 0x262932;
    lv_obj_set_style_bg_color(playerEqLineL_, lv_color_hex(eqLineCol), 0);
    lv_obj_set_style_bg_color(playerEqLineR_, lv_color_hex(eqLineCol), 0);
    for (int i = 0; i < 9; ++i) {
        if (playerEqBars_[i]) {
            lv_obj_set_style_bg_color(playerEqBars_[i], lv_color_hex(eqBarCol), 0);
        }
    }

    if (!hasLiveState) {
        lv_obj_clear_flag(playerPlayPauseIcon_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(playerPauseBarL_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(playerPauseBarR_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(playerPlayIcon_, LV_OBJ_FLAG_HIDDEN);
    } else if (isPlaying) {
        lv_obj_add_flag(playerPlayPauseIcon_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(playerPauseBarL_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(playerPauseBarR_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(playerPlayIcon_, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(playerPlayPauseIcon_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(playerPauseBarL_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(playerPauseBarR_, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(playerPlayIcon_, LV_OBJ_FLAG_HIDDEN);
    }

    const uint32_t sideCol = isIdle ? 0x9BA2AE : kColWhite;
    lv_obj_set_style_img_recolor(playerPrevIcon_, lv_color_hex(sideCol), 0);
    lv_obj_set_style_img_recolor(playerNextIcon_, lv_color_hex(sideCol), 0);
}

}  // namespace goldhorn
