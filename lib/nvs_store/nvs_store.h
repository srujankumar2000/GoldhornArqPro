#pragma once

#include <string>
#include "controller_state.h"

namespace goldhorn {

struct WifiCredentials {
    std::string ssid;
    std::string password;
    std::string hostIp = "192.168.8.1";
};

class NvsSettingsStore {
public:
    ControllerSettings load();
    void save(const ControllerSettings& s);

    WifiCredentials loadWifi(const char* defaultSsid, const char* defaultPass, const char* defaultIp);
    void saveWifi(const WifiCredentials& creds);
    void clearWifi();

    std::string loadPreferredBlePeer();
    void savePreferredBlePeer(const std::string& addr);

    // Wipe entire "arq_pro" NVS namespace (settings, Wi-Fi creds, preferred BLE peer)
    void factoryReset();
};

}  // namespace goldhorn
