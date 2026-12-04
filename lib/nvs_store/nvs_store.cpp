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
    if (dim == 0 || dim == 5 || dim == 10 || dim == 15) s.autoDimSec = dim;

    const uint16_t ret = prefs.getUShort("autoret", s.autoReturnSec);
    if (ret == 5 || ret == 10) s.autoReturnSec = ret;

    const uint8_t pAct = prefs.getUChar("pset_act", static_cast<uint8_t>(s.afterPreset));
    if (pAct <= 2) s.afterPreset = static_cast<PresetAction>(pAct);

    const uint8_t vDisp = prefs.getUChar("vol_disp", static_cast<uint8_t>(s.volumeDisplay));
    if (vDisp <= 1) s.volumeDisplay = static_cast<VolumeDisplayMode>(vDisp);

    s.btEnabled = prefs.getBool("bt_en", s.btEnabled);

    prefs.end();
    Serial.printf("[NVS] Loaded: buzzer=%u bright=%u autoDim=%us autoRet=%us volDisp=%u afterPreset=%u bt=%u\n",
                  static_cast<unsigned>(s.buzzer),
                  static_cast<unsigned>(s.brightness),
                  static_cast<unsigned>(s.autoDimSec),
                  static_cast<unsigned>(s.autoReturnSec),
                  static_cast<unsigned>(s.volumeDisplay),
                  static_cast<unsigned>(s.afterPreset),
                  static_cast<unsigned>(s.btEnabled ? 1 : 0));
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
    prefs.putUChar("vol_disp", static_cast<uint8_t>(s.volumeDisplay));
    prefs.putUChar("pset_act", static_cast<uint8_t>(s.afterPreset));
    prefs.putBool("bt_en", s.btEnabled);
    prefs.end();

    Serial.printf("[NVS] Saved: buzzer=%u bright=%u autoDim=%us autoRet=%us volDisp=%u afterPreset=%u bt=%u\n",
                  static_cast<unsigned>(s.buzzer),
                  static_cast<unsigned>(s.brightness),
                  static_cast<unsigned>(s.autoDimSec),
                  static_cast<unsigned>(s.autoReturnSec),
                  static_cast<unsigned>(s.volumeDisplay),
                  static_cast<unsigned>(s.afterPreset),
                  static_cast<unsigned>(s.btEnabled ? 1 : 0));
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

void NvsSettingsStore::clearWifi() {
    Preferences prefs;
    if (!prefs.begin(kNamespace, false /* readWrite */)) {
        Serial.println("[NVS] ERROR: failed to clear Wi-Fi credentials");
        return;
    }
    prefs.remove("wifi_ssid");
    prefs.remove("wifi_pass");
    prefs.remove("wifi_ip");
    prefs.end();
    Serial.println("[NVS] Cleared saved Wi-Fi credentials");
}

std::string NvsSettingsStore::loadPreferredBlePeer() {
    Preferences prefs;
    if (!prefs.begin(kNamespace, true /* readOnly */)) {
        return "";
    }
    const String addr = prefs.getString("bt_pref", "");
    prefs.end();
    if (addr.length() > 0) {
        Serial.printf("[NVS] Loaded preferred BLE device '%s'\n", addr.c_str());
    }
    return std::string(addr.c_str());
}

void NvsSettingsStore::savePreferredBlePeer(const std::string& addr) {
    Preferences prefs;
    if (!prefs.begin(kNamespace, false /* readWrite */)) {
        Serial.println("[NVS] ERROR: failed to save preferred BLE device");
        return;
    }
    if (addr.empty()) {
        prefs.remove("bt_pref");
        Serial.println("[NVS] Cleared preferred BLE device");
    } else {
        prefs.putString("bt_pref", addr.c_str());
        Serial.printf("[NVS] Saved preferred BLE device '%s'\n", addr.c_str());
    }
    prefs.end();
}

void NvsSettingsStore::factoryReset() {
    Preferences prefs;
    if (!prefs.begin(kNamespace, false /* readWrite */)) {
        Serial.println("[NVS] ERROR: failed to open preferences for factory reset");
        return;
    }
    prefs.clear();
    prefs.end();
    Serial.println("[NVS] Factory reset: cleared all settings, Wi-Fi & BLE preferences");
}

}  // namespace goldhorn
