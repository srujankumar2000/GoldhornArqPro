#pragma once

#include <Arduino.h>
#include <DNSServer.h>
#include <WebServer.h>
#include <string>
#include <vector>
#include "nvs_store.h"

namespace goldhorn {

class WifiSetupPortal {
public:
    static constexpr const char* kSetupApSsid = "Goldhorn-Arq-Setup";
    static constexpr const char* kQrPayload   = "WIFI:T:nopass;S:Goldhorn-Arq-Setup;;";

    void start(const WifiCredentials& current);
    void stop();
    void loop();

    bool isActive() const { return active_; }
    bool hasSavedCredentials() const { return savedReady_; }
    WifiCredentials consumeSavedCredentials();

    int connectedClients() const;

private:
    void scanNearbyNetworks();
    String buildPortalHtml() const;
    void handleRoot();
    void handleSave();
    void handleLogsPage();
    void handleLogsRaw();
    void handleLogsClear();

    bool active_ = false;
    bool savedReady_ = false;
    WifiCredentials current_{};
    WifiCredentials saved_{};
    std::vector<std::string> scannedSsids_;

    DNSServer dns_;
    WebServer server_{80};
};

}  // namespace goldhorn
