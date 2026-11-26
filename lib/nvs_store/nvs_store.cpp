#include "nvs_store.h"

#include <Arduino.h>
#include <Preferences.h>

namespace goldhorn {

namespace {
constexpr const char* kNamespace = "arq_pro";
}

ControllerSettings NvsSettingsStore::load() {
    ControllerSettings s{};
    Preferences prefs;
    if (!prefs.begin(kNamespace, true /* readOnly */)) {
        return s;
    }

    const uint8_t buz = prefs.getUChar("buzzer", static_cast<uint8_t>(s.buzzer));
    if (buz <= 2) s.buzzer = static_cast<BuzzerMode>(buz);

    const uint8_t bri = prefs.getUChar("bright", static_cast<uint8_t>(s.brightness));
    if (bri <= 2) s.brightness = static_cast<BrightnessPreset>(bri);

    const uint16_t dim = prefs.getUShort("autodim", s.autoDimSec);
    if (dim == 5 || dim == 10 || dim == 15) s.autoDimSec = dim;

    const uint16_t ret = prefs.getUShort("autoret", s.autoReturnSec);
    if (ret == 5 || ret == 10) s.autoReturnSec = ret;

    prefs.end();
    Serial.printf("[NVS] Loaded: buzzer=%u bright=%u autoDim=%us autoRet=%us\n",
                  static_cast<unsigned>(s.buzzer),
                  static_cast<unsigned>(s.brightness),
                  static_cast<unsigned>(s.autoDimSec),
                  static_cast<unsigned>(s.autoReturnSec));
    return s;
}

void NvsSettingsStore::save(const ControllerSettings& s) {
    Preferences prefs;
    if (!prefs.begin(kNamespace, false /* readWrite */)) {
        Serial.println("[NVS] ERROR: failed to open preferences for write");
        return;
    }

    prefs.putUChar("buzzer", static_cast<uint8_t>(s.buzzer));
    prefs.putUChar("bright", static_cast<uint8_t>(s.brightness));
    prefs.putUShort("autodim", s.autoDimSec);
    prefs.putUShort("autoret", s.autoReturnSec);
    prefs.end();

    Serial.printf("[NVS] Saved: buzzer=%u bright=%u autoDim=%us autoRet=%us\n",
                  static_cast<unsigned>(s.buzzer),
                  static_cast<unsigned>(s.brightness),
                  static_cast<unsigned>(s.autoDimSec),
                  static_cast<unsigned>(s.autoReturnSec));
}

WifiCredentials NvsSettingsStore::loadWifi(const char* defaultSsid, const char* defaultPass, const char* defaultIp) {
    WifiCredentials c{};
    c.ssid = defaultSsid ? defaultSsid : "";
    c.password = defaultPass ? defaultPass : "";
    c.hostIp = (defaultIp && defaultIp[0] != '\0') ? defaultIp : "192.168.8.1";

    Preferences prefs;
    if (!prefs.begin(kNamespace, true /* readOnly */)) {
        return c;
    }

    const String savedSsid = prefs.getString("wifi_ssid", "");
    const String savedPass = prefs.getString("wifi_pass", "");
    const String savedIp   = prefs.getString("wifi_ip", "");
    prefs.end();

    if (savedSsid.length() > 0) {
        c.ssid = savedSsid.c_str();
        c.password = savedPass.c_str();
        if (savedIp.length() > 0) {
            c.hostIp = savedIp.c_str();
        }
        Serial.printf("[NVS] Loaded custom Wi-Fi SSID '%s' (IP %s)\n", c.ssid.c_str(), c.hostIp.c_str());
    } else {
        Serial.printf("[NVS] Using default Wi-Fi SSID '%s' (IP %s)\n", c.ssid.c_str(), c.hostIp.c_str());
    }
    return c;
}

void NvsSettingsStore::saveWifi(const WifiCredentials& creds) {
    Preferences prefs;
    if (!prefs.begin(kNamespace, false /* readWrite */)) {
        Serial.println("[NVS] ERROR: failed to save Wi-Fi credentials");
        return;
    }

    prefs.putString("wifi_ssid", creds.ssid.c_str());
    prefs.putString("wifi_pass", creds.password.c_str());
    prefs.putString("wifi_ip", creds.hostIp.c_str());
    prefs.end();

    Serial.printf("[NVS] Saved new Wi-Fi SSID '%s' (IP %s)\n", creds.ssid.c_str(), creds.hostIp.c_str());
}

}  // namespace goldhorn
