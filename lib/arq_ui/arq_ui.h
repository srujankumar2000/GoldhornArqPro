#pragma once

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <lvgl.h>
#include "boot_anim.h"
#include "controller_state.h"
#include "goldhorn_net.h"

namespace goldhorn {

struct NetStatusView {
    NetLinkState linkState = NetLinkState::NoCredentials;
    int32_t rssi = 0;
    const char* hostIp = "192.168.8.1";
    const char* ssid = "";
    const char* qrPayload = "WIFI:T:nopass;S:Goldhorn-Arq-Setup;;";
    int portalClients = 0;
};

enum class UiTapAction : uint8_t {
    None = 0,
    OpenSettings,
};

struct UiTapResult {
    UiTapAction action = UiTapAction::None;
    int value = 0;
};

class ArqUi {
public:
    bool begin(Arduino_GFX* display);

    void startBootAnimation();
    bool isBootAnimating() const;
    void stopBootAnimation();
    bool isArcAnimating() const;

    void sync(const ControllerState& ctrl, const NetStatusView& net);
    UiTapResult hitTestTap(int16_t x, int16_t y, const ControllerState& ctrl) const;
    void loop(bool dspReady);
    bool captureScreenshot(Stream& out);

private:
    void buildRoot();
    void buildGaugeLayer();
    void buildPresetsLayer();
    void buildSettingsLayer();
    void buildWifiSetupLayer();
    void buildOverlays();

    void updateNeedleGeometry(float arcScaledVal, bool visible);
    void updateScrollBar(lv_obj_t* thumb, lv_obj_t* upChev, lv_obj_t* downChev, int focusedIdx, int totalItems);
    void fadeInLayer(lv_obj_t* layer);

    void updateGauge(const ControllerState& ctrl);
    void updatePresets(const ControllerState& ctrl);
    void updateSettings(const ControllerState& ctrl, const NetStatusView& net);
    void updateWifiSetup(const NetStatusView& net);
    void updateOverlays(const ControllerState& ctrl, const NetStatusView& net);

    lv_disp_draw_buf_t drawBuf_{};
    lv_disp_drv_t dispDrv_{};
    lv_color_t* buf1_ = nullptr;
    lv_color_t* buf2_ = nullptr;
    Arduino_GFX* display_ = nullptr;
    BootRlePlayer bootPlayer_{};

    // Root stage + dark metallic edge ring + 4 screen layers
    lv_obj_t* scr_ = nullptr;
    lv_obj_t* outerBezelRing_ = nullptr;
    lv_obj_t* gaugeLayer_ = nullptr;
    lv_obj_t* presetsLayer_ = nullptr;
    lv_obj_t* settingsLayer_ = nullptr;
    lv_obj_t* wifiSetupLayer_ = nullptr;
    lv_obj_t* qrWidget_ = nullptr;
    lv_obj_t* wifiSetupStatusLabel_ = nullptr;
    std::string lastQrPayload_;

    // Motorsport Gauge widgets (Master Volume & Subwoofer)
    lv_obj_t* arc_ = nullptr;
    lv_obj_t* needleLine_ = nullptr;
    lv_point_t needlePts_[2] = {};
    lv_obj_t* arqProImg_ = nullptr;
    lv_obj_t* goldhornImg_ = nullptr;
    lv_obj_t* divLeft_ = nullptr;
    lv_obj_t* divRight_ = nullptr;
    lv_obj_t* modeLabel_ = nullptr;
    lv_obj_t* valueLabel_ = nullptr;
    lv_obj_t* muteTextImg_ = nullptr;

    // Motorsport Presets screen widgets (slot rows + Back row + chevrons + red scrollbar)
    lv_obj_t* presetsList_ = nullptr;
    lv_obj_t* presetRows_[kPresetSlotCount] = {};
    lv_obj_t* presetNumLabels_[kPresetSlotCount] = {};
    lv_obj_t* presetNameLabels_[kPresetSlotCount] = {};
    lv_obj_t* presetCheckLabels_[kPresetSlotCount] = {};
    lv_obj_t* presetBackRow_ = nullptr;
    lv_obj_t* presetBackLabel_ = nullptr;
    lv_obj_t* presetUpChev_ = nullptr;
    lv_obj_t* presetDownChev_ = nullptr;
    lv_obj_t* presetScrollThumb_ = nullptr;
    int visiblePresetCount_ = 0;

    // Motorsport Settings screen widgets (red-bordered capsule focus + chevrons + red scrollbar)
    static constexpr int kSettingsRows = static_cast<int>(SettingsItem::Count);
    lv_obj_t* settingsList_ = nullptr;
    lv_obj_t* settingRows_[kSettingsRows] = {};
    lv_obj_t* settingIconLabels_[kSettingsRows] = {};
    lv_obj_t* settingKeyLabels_[kSettingsRows] = {};
    lv_obj_t* settingValLabels_[kSettingsRows] = {};
    lv_obj_t* settingUpChev_ = nullptr;
    lv_obj_t* settingDownChev_ = nullptr;
    lv_obj_t* settingScrollThumb_ = nullptr;

    // Global overlay (preset switching halo)
    lv_obj_t* presetHaloSpinner_ = nullptr;

    // Smooth 60fps spring-interpolated arc state
    float arcCurrent_ = 500.0f;
    float arcTarget_ = 500.0f;
    int32_t arcDrawnInt_ = -1;
    uint32_t lastArcTickMs_ = 0;
    bool needleShouldShow_ = true;

    // Cached diff state (zero redundant LVGL invalidations!)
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
