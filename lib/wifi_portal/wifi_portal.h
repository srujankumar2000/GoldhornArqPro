#pragma once

#include <Arduino.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <WiFiClient.h>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>
#include "nvs_store.h"

namespace goldhorn {

enum class PortalMode : uint8_t {
    WifiSetup = 0,
    FirmwareUpdate = 1,
};

enum class OtaUiState : uint8_t {
    Idle = 0,
    Uploading = 1,
    Success = 2,
    Failed = 3,
};

struct OtaStatus {
    OtaUiState state = OtaUiState::Idle;
    uint8_t percent = 0;
    uint32_t written = 0;
    uint32_t total = 0;
    std::string error;
};

using OtaProgressCallback = std::function<void(const OtaStatus&)>;

class WifiSetupPortal {
public:
    static constexpr const char* kSetupApSsid = "Arq-Pro-Setup";
    static constexpr const char* kQrPayload   = "WIFI:T:nopass;S:Arq-Pro-Setup;;";

    void start(const WifiCredentials& current, PortalMode mode = PortalMode::WifiSetup);
    void stop();
    void loop();

    bool isActive() const { return active_; }
    PortalMode mode() const { return mode_; }
    bool hasSavedCredentials() const { return savedReady_; }
    WifiCredentials consumeSavedCredentials();

    void setOtaProgressCallback(OtaProgressCallback cb) { otaProgressCb_ = std::move(cb); }
    const OtaStatus& otaStatus() const { return otaStatus_; }
    bool isOtaRebootDue(uint32_t nowMs) const;

    int connectedClients() const;

private:
    enum class TestState : uint8_t {
        Idle = 0,
        ConnectingWifi,
        VerifyingDsp,
        Success,
        Failed,
    };

    struct ScannedNet {
        std::string ssid;
        int32_t rssi = -100;
        bool open = false;
    };

    void startAsyncScan();
    void pollAsyncScan();
    void pollVerifyFlow();
    void failTest(const char* title, const char* detail);

    String buildPortalHtml() const;
    void handleRoot();
    void handleScan();
    void handleSave();
    void handleStatus();
    void handleUpdatePage();
    void handleUpdateUpload();
    void handleUpdateComplete();
    void handleLogsPage();
    void handleLogsRaw();
    void handleLogsClear();

    bool active_ = false;
    bool routesRegistered_ = false;
    PortalMode mode_ = PortalMode::WifiSetup;
    bool savedReady_ = false;
    bool scanning_ = false;
    uint32_t lastScanDoneMs_ = 0;

    // OTA Firmware Update state
    OtaStatus otaStatus_{};
    OtaProgressCallback otaProgressCb_{};
    bool otaAborted_ = false;
    bool otaFirstChunkChecked_ = false;
    uint8_t otaLastNotifiedPct_ = 255;
    uint32_t otaLastNotifyMs_ = 0;
    uint32_t otaSuccessAtMs_ = 0;

    // Live Wi-Fi + Goldhorn DSP verification state
    TestState testState_ = TestState::Idle;
    uint32_t testStartedMs_ = 0;
    uint32_t dspProbeStartedMs_ = 0;
    uint32_t successAtMs_ = 0;
    bool dspProbeSent_ = false;
    std::string testSsid_;
    std::string testPass_;
    std::string testErrTitle_;
    std::string testErrDetail_;
    std::string dspRxBuf_;
    WiFiClient dspProbeClient_;

    WifiCredentials current_{};
    WifiCredentials saved_{};
    std::vector<ScannedNet> scannedNets_;

    DNSServer dns_;
    WebServer server_{80};
};

}  // namespace goldhorn
