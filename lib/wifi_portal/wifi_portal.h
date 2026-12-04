#pragma once

#include <Arduino.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <WiFiClient.h>
#include <cstdint>
#include <string>
#include <vector>
#include "nvs_store.h"

namespace goldhorn {

class WifiSetupPortal {
public:
    static constexpr const char* kSetupApSsid = "Arq-Pro-Setup";
    static constexpr const char* kQrPayload   = "WIFI:T:nopass;S:Arq-Pro-Setup;;";

    void start(const WifiCredentials& current);
    void stop();
    void loop();

    bool isActive() const { return active_; }
    bool hasSavedCredentials() const { return savedReady_; }
    WifiCredentials consumeSavedCredentials();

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
    void handleLogsPage();
    void handleLogsRaw();
    void handleLogsClear();

    bool active_ = false;
    bool savedReady_ = false;
    bool scanning_ = false;
    uint32_t lastScanDoneMs_ = 0;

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
