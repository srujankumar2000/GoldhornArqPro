#pragma once

#include <Arduino.h>
#include <lvgl.h>
#include "amoled_qspi.h"
#include "boot_anim.h"
#include "controller_state.h"
#include "goldhorn_net.h"

namespace goldhorn {

struct NetStatusView {
    NetLinkState linkState = NetLinkState::NoCredentials;
    int32_t rssi = 0;
    const char* hostIp = "192.168.8.1";
    const char* ssid = "";
    const char* deviceIp = "";
    const char* deviceMac = "";
    const char* qrPayload = "WIFI:T:nopass;S:Arq-Pro-Setup;;";
    int portalClients = 0;
    uint8_t otaState = 0;   // 0=Idle, 1=Uploading, 2=Success, 3=Failed
    uint8_t otaPercent = 0; // 0..100
    const char* otaError = "";
    bool bleConnected = false;
    bool blePairing = false;
    int bleBonds = 0;
};

enum class UiTapAction : uint8_t {
    None = 0,
    OpenSettings,
    MediaPlayPause,
    MediaNext,
    MediaPrev,
};

struct UiTapResult {
    UiTapAction action = UiTapAction::None;
    int value = 0;
};

class ArqUi {
public:
    bool begin(AmoledQspiDisplay* display);

    void startBootAnimation();
    bool isBootAnimating() const;
    bool isBootIntroFinished() const;
    void stopBootAnimation();
    bool isArcAnimating() const;
    bool isTransitionAnimating() const;

    void sync(const ControllerState& ctrl, const NetStatusView& net);
    void showHighTempWarning(float tempC);
    UiTapResult hitTestTap(int16_t x, int16_t y, const ControllerState& ctrl) const;
    void flashPlayerButton(int buttonIdx);  // 0=Prev, 1=Play/Pause, 2=Next
    bool consumeNeedsSync();
    void loop(bool dspReady);
    void refreshNow() { lv_timer_handler(); }
    bool captureScreenshot(Stream& out);
    void runFpsBenchmark(Stream& out);

private:
    void buildRoot();
    void buildGaugeLayer();
    void buildPlayerLayer();
    void buildPresetsLayer();
    void buildSettingsLayer();
    void buildWifiMenuLayer();
    void buildBluetoothMenuLayer();
    void buildAboutLayer();
    void buildWifiSetupLayer();
    void buildFirmwareUpdateLayer();
    void buildOverlays();

    void updateNeedleGeometry(lv_obj_t* lineObj, lv_point_t* pts, float arcScaledVal, bool visible);
    void updateScrollBar(lv_obj_t* thumb, lv_obj_t* upChev, lv_obj_t* downChev, int focusedIdx, int totalItems);
    lv_obj_t* layerForScreen(ScreenId scr) const;
    void cancelAllLayerAnims(lv_obj_t* keepVisibleA, lv_obj_t* keepVisibleB);
    bool captureLayerSnapshot(lv_obj_t* layer, uint16_t* dst, bool includeBezel);
    void startSlideTransition(uint16_t* outBuf, lv_obj_t* incoming, lv_coord_t dx, lv_coord_t dy, uint16_t durationMs = 220);
    void startCrossfadeTransition(uint16_t* outBuf, lv_obj_t* incoming, uint16_t durationMs = 420);
    bool stepSlideTransition(uint32_t now);
    void cancelSlideTransition(bool invalidateScreen);
    void resetGaugeTextAnims();
    void animateMutePop(bool muted);

    void updateGauge(const ControllerState& ctrl);
    void updatePlayer(const ControllerState& ctrl);
    void updatePresets(const ControllerState& ctrl);
    void updateSettings(const ControllerState& ctrl, const NetStatusView& net);
    void updateWifiMenu(const ControllerState& ctrl, const NetStatusView& net);
    void updateBluetoothMenu(const ControllerState& ctrl, const NetStatusView& net);
    void updateAbout(const ControllerState& ctrl, const NetStatusView& net);
    void updateWifiSetup(const NetStatusView& net);
    void updateFirmwareUpdate(const NetStatusView& net);
    void updateOverlays(const ControllerState& ctrl, const NetStatusView& net);

    lv_disp_draw_buf_t drawBuf_{};
    lv_disp_drv_t dispDrv_{};
    lv_color_t* buf1_ = nullptr;
    lv_color_t* buf2_ = nullptr;
    AmoledQspiDisplay* display_ = nullptr;
    BootRlePlayer bootPlayer_{};

    // Root stage + dark metallic edge ring + 7 screen layers
    lv_obj_t* scr_ = nullptr;
    lv_obj_t* outerBezelRing_ = nullptr;
    lv_obj_t* gaugeLayer_ = nullptr;
    lv_obj_t* playerLayer_ = nullptr;
    lv_obj_t* presetsLayer_ = nullptr;
    lv_obj_t* settingsLayer_ = nullptr;
    lv_obj_t* wifiMenuLayer_ = nullptr;
    lv_obj_t* btMenuLayer_ = nullptr;
    lv_obj_t* aboutLayer_ = nullptr;
    lv_obj_t* wifiSetupLayer_ = nullptr;
    lv_obj_t* qrWidget_ = nullptr;
    lv_obj_t* wifiSetupStatusLabel_ = nullptr;
    std::string lastQrPayload_;

    // Firmware Update (QR Captive Portal OTA) screen widgets
    lv_obj_t* fwUpdateLayer_ = nullptr;
    lv_obj_t* fwQrGroup_ = nullptr;
    lv_obj_t* fwQrWidget_ = nullptr;
    lv_obj_t* fwQrStatusLabel_ = nullptr;
    lv_obj_t* fwProgGroup_ = nullptr;
    lv_obj_t* fwProgArc_ = nullptr;
    lv_obj_t* fwUpdatingGroup_ = nullptr;
    lv_obj_t* fwProgPctLabel_ = nullptr;
    lv_obj_t* fwCompleteGroup_ = nullptr;
    lv_obj_t* fwFailedGroup_ = nullptr;
    lv_obj_t* fwFailMsgLabel_ = nullptr;
    std::string lastFwQrPayload_;
    uint32_t lastFwUpdateHash_ = 0;

    // Motorsport Gauge widgets (Master Volume & Subwoofer)
    lv_obj_t* arc_ = nullptr;
    lv_obj_t* needleLine_ = nullptr;
    lv_point_t needlePts_[2] = {};
    lv_obj_t* arqProImg_ = nullptr;
    lv_obj_t* gaugeStripesImg_ = nullptr;
    lv_obj_t* gaugeTitleImg_ = nullptr;
    lv_obj_t* gaugeSubImg_ = nullptr;
    lv_obj_t* divLeft_ = nullptr;
    lv_obj_t* divRight_ = nullptr;
    lv_obj_t* valueBox_ = nullptr;
    lv_obj_t* valueLabel_ = nullptr;
    lv_obj_t* muteTextImg_ = nullptr;

    // Motorsport BLE Media Player widgets (matches reference mockup with live Master Volume arc)
    lv_obj_t* playerArc_ = nullptr;
    lv_obj_t* playerNeedleLine_ = nullptr;
    lv_point_t playerNeedlePts_[2] = {};
    lv_obj_t* playerTitleLabel_ = nullptr;
    lv_obj_t* playerArtistLabel_ = nullptr;
    lv_obj_t* playerEqLineL_ = nullptr;
    lv_obj_t* playerEqLineR_ = nullptr;
    lv_obj_t* playerEqBars_[9] = {};
    lv_obj_t* playerPrevBtn_ = nullptr;
    lv_obj_t* playerPrevIcon_ = nullptr;
    lv_obj_t* playerPlayGlow_ = nullptr;
    lv_obj_t* playerPlayBtn_ = nullptr;
    lv_obj_t* playerPlayIcon_ = nullptr;
    lv_obj_t* playerPlayPauseIcon_ = nullptr;
    lv_obj_t* playerPauseBarL_ = nullptr;
    lv_obj_t* playerPauseBarR_ = nullptr;
    lv_obj_t* playerNextBtn_ = nullptr;
    lv_obj_t* playerNextIcon_ = nullptr;
    int playerFlashBtn_ = -1;
    uint32_t playerFlashUntilMs_ = 0;
    int lastPlayerVolStep_ = -1;
    uint32_t playerVolHudUntilMs_ = 0;
    bool playerVolHudActive_ = false;
    bool needsSync_ = false;
    uint32_t lastPlayerHash_ = 0;

    // Motorsport Presets screen widgets (slot rows + Back row + chevrons + red scrollbar)
    lv_obj_t* presetsList_ = nullptr;
    lv_obj_t* presetRows_[kPresetSlotCount] = {};
    lv_obj_t* presetNameLabels_[kPresetSlotCount] = {};
    lv_obj_t* presetCheckLabels_[kPresetSlotCount] = {};
    lv_obj_t* presetNavRow_ = nullptr;
    lv_obj_t* presetBackRow_ = nullptr;
    lv_obj_t* presetBackLabel_ = nullptr;
    lv_obj_t* presetHomeRow_ = nullptr;
    lv_obj_t* presetHomeLabel_ = nullptr;
    lv_obj_t* presetUpChev_ = nullptr;
    lv_obj_t* presetDownChev_ = nullptr;
    lv_obj_t* presetScrollThumb_ = nullptr;
    lv_obj_t* presetLoadingPill_ = nullptr;
    lv_obj_t* presetLoadingName_ = nullptr;
    int visiblePresetCount_ = 0;

    // Motorsport Settings screen widgets (segmented pill cards + chevrons + red scrollbar)
    static constexpr int kSettingsRows = static_cast<int>(SettingsItem::Count);
    static constexpr int kMaxSegBtns = 4;
    lv_obj_t* settingsList_ = nullptr;
    lv_obj_t* settingRows_[kSettingsRows] = {};
    lv_obj_t* settingIconLabels_[kSettingsRows] = {};
    lv_obj_t* settingKeyLabels_[kSettingsRows] = {};
    lv_obj_t* settingValLabels_[kSettingsRows] = {};
    lv_obj_t* segCells_[kSettingsRows][kMaxSegBtns] = {};
    lv_obj_t* segLabels_[kSettingsRows][kMaxSegBtns] = {};
    uint8_t segCount_[kSettingsRows] = {};
    lv_obj_t* presetArrowLabel_ = nullptr;
    lv_obj_t* settingWifiDot_ = nullptr;
    lv_obj_t* settingBtDot_ = nullptr;
    lv_obj_t* settingUpChev_ = nullptr;
    lv_obj_t* settingDownChev_ = nullptr;
    lv_obj_t* settingScrollThumb_ = nullptr;
    lv_obj_t* factoryResetPopup_ = nullptr;
    lv_obj_t* factoryResetBtns_[2] = {};
    lv_obj_t* factoryResetBtnLabels_[2] = {};

    // Dedicated 3-state Wi-Fi sub-page widgets (Connected / Connecting / Not Connected)
    static constexpr int kWifiActionBtns = 2;
    lv_obj_t* wifiHeroCard_ = nullptr;
    lv_obj_t* wifiHeroTitle_ = nullptr;
    lv_obj_t* wifiMenuStatusLabel_ = nullptr;
    lv_obj_t* wifiConnDots_[3] = {};
    lv_obj_t* wifiMenuRows_[kWifiActionBtns] = {};
    lv_obj_t* wifiMenuIconLabels_[kWifiActionBtns] = {};
    lv_obj_t* wifiMenuKeyLabels_[kWifiActionBtns] = {};
    lv_obj_t* wifiMenuValLabels_[kWifiActionBtns] = {};
    lv_obj_t* wifiBackBtn_ = nullptr;
    lv_obj_t* wifiBackLabel_ = nullptr;
    lv_obj_t* wifiHomeBtn_ = nullptr;
    lv_obj_t* wifiHomeLabel_ = nullptr;
    lv_obj_t* wifiForgetPopup_ = nullptr;
    lv_obj_t* wifiForgetBtns_[2] = {};
    lv_obj_t* wifiForgetBtnLabels_[2] = {};
    uint32_t lastWifiMenuHash_ = 0;

    // About screen + Device Info overlay
    lv_obj_t* aboutBackBtn_ = nullptr;
    lv_obj_t* aboutBackLabel_ = nullptr;
    lv_obj_t* aboutMoreBtn_ = nullptr;
    lv_obj_t* aboutMoreLabel_ = nullptr;
    lv_obj_t* aboutDetailsModal_ = nullptr;
    lv_obj_t* aboutIpValLabel_ = nullptr;
    lv_obj_t* aboutMacValLabel_ = nullptr;
    uint32_t lastAboutHash_ = 0;

    // Dedicated Motorsport Bluetooth sub-page (toggle, Pair New, Connected/Paired devices, action popup)
    lv_obj_t* btList_ = nullptr;
    lv_obj_t* btToggleRow_ = nullptr;
    lv_obj_t* btSwitchTrack_ = nullptr;
    lv_obj_t* btSwitchKnob_ = nullptr;
    lv_obj_t* btPairRow_ = nullptr;
    lv_obj_t* btPairLabel_ = nullptr;
    lv_obj_t* btPairArrow_ = nullptr;
    lv_obj_t* btConnHdr_ = nullptr;
    lv_obj_t* btPairedHdr_ = nullptr;
    lv_obj_t* btPeerRows_[kMaxBlePeers] = {};
    lv_obj_t* btPeerIconLabels_[kMaxBlePeers] = {};
    lv_obj_t* btPeerNameLabels_[kMaxBlePeers] = {};
    lv_obj_t* btPeerMoreBtns_[kMaxBlePeers] = {};
    lv_obj_t* btNavRow_ = nullptr;
    lv_obj_t* btBackRow_ = nullptr;
    lv_obj_t* btBackLabel_ = nullptr;
    lv_obj_t* btHomeRow_ = nullptr;
    lv_obj_t* btHomeLabel_ = nullptr;
    lv_obj_t* btUpChev_ = nullptr;
    lv_obj_t* btDownChev_ = nullptr;
    lv_obj_t* btScrollThumb_ = nullptr;
    lv_obj_t* btPopupBackdrop_ = nullptr;
    lv_obj_t* btPopupCard_ = nullptr;
    lv_obj_t* btPopupRows_[3] = {};
    lv_obj_t* btPopupIconLabels_[3] = {};
    lv_obj_t* btPopupTextLabels_[3] = {};
    int lastFocusedBtRow_ = -1;
    uint32_t lastBtMenuHash_ = 0;

    // Global overlays (zero-idle-overhead preset switching halo + full-screen Reconnecting lockout overlay)
    lv_obj_t* presetHaloArc_ = nullptr;
    uint16_t presetHaloAngle_ = 0;
    uint32_t lastHaloTickMs_ = 0;
    lv_obj_t* reconnectingLayer_ = nullptr;
    lv_obj_t* reconnArc_ = nullptr;
    lv_obj_t* reconnTitleLabel_ = nullptr;
    lv_obj_t* reconnStatusLabel_ = nullptr;
    lv_obj_t* reconnSsidLabel_ = nullptr;
    bool reconnVisible_ = false;
    uint16_t reconnAngle_ = 0;
    uint32_t lastReconnTickMs_ = 0;
    uint32_t lastReconnHash_ = 0;

    // Smooth 60fps spring-interpolated arc state
    float arcCurrent_ = 500.0f;
    float arcTarget_ = 500.0f;
    int32_t arcDrawnInt_ = -1;
    uint32_t lastArcTickMs_ = 0;
    bool needleShouldShow_ = true;

    // Hardware-accelerated PSRAM snapshot slide / crossfade transition (~55-60 FPS)
    bool slideActive_ = false;
    bool slideCrossfade_ = false;
    uint16_t* slideOutBuf_ = nullptr;
    uint16_t* slideInBuf_ = nullptr;
    lv_coord_t slideDx_ = 0;
    lv_coord_t slideDy_ = 0;
    uint32_t slideStartMs_ = 0;
    uint16_t slideDurMs_ = 220;

    // Cached diff state (zero redundant LVGL invalidations!)
    bool hasSyncedOnce_ = false;
    bool suppressNextTransition_ = false;
    uint32_t transitionUntilMs_ = 0;
    ScreenId lastScreen_ = ScreenId::Settings;  // Force initial sync
    int lastGaugeVisualMode_ = -1;              // 0=Vol, 1=Sub, 2=Muted
    int lastDisplayedVal_ = -999;
    int lastFocusedPresetPos_ = -1;
    int lastFocusedSetting_ = -1;
    uint32_t lastPresetsHash_ = 0;
    uint32_t lastSettingsHash_ = 0;
    int lastWifiPortalClients_ = -1;
    bool lastPresetSwitching_ = false;
};

}  // namespace goldhorn
