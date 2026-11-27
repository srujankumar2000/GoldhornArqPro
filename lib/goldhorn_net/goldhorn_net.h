#pragma once

#include <Arduino.h>
#include <WiFi.h>
#include <functional>
#include <string>
#include "goldhorn_protocol.h"

namespace goldhorn {

enum class NetLinkState : uint8_t {
    NoCredentials = 0,
    ConnectingWifi,
    ConnectingDsp,
    Connected,
};

class GoldhornNetClient {
public:
    using MpdUpdatedCallback = std::function<void(int masterVol, bool muted)>;
    using DspUpdatedCallback = std::function<void(const GoldhornDspState&)>;

    void begin(const char* ssid, const char* pass, const char* hostIp,
               uint16_t mpdPort = 6600, uint16_t dspPort = 3331);
    void stop();

    // Must be called frequently in loop(); strictly non-blocking
    void loop();

    // Outgoing DSP control commands
    bool sendMasterVolume(int vol);
    bool sendSubVolume(int vol);
    bool sendSelectPreset(int presetIndex);
    bool requestMpdStatus();
    bool requestPresetRefresh();

    void onMpdUpdated(MpdUpdatedCallback cb) { onMpdUpdated_ = std::move(cb); }
    void onDspUpdated(DspUpdatedCallback cb) { onDspUpdated_ = std::move(cb); }

    NetLinkState linkState() const;
    bool hasCredentials() const { return hasCredentials_; }
    bool authFailed() const;
    uint8_t lastDisconnectReason() const;
    bool isWifiConnected() const { return WiFi.status() == WL_CONNECTED; }
    bool isMpdConnected() const { return mpdCmd_.connected(); }
    bool isDspConnected() const { return dspCmd_.connected(); }
    bool isReady() const { return isWifiConnected() && isMpdConnected() && mpdCmdBannerSeen_ && isDspConnected(); }
    int32_t rssi() const { return isWifiConnected() ? WiFi.RSSI() : 0; }
    String localIp() const { return isWifiConnected() ? WiFi.localIP().toString() : String("0.0.0.0"); }
    const char* hostIp() const { return hostIp_.c_str(); }
    const GoldhornDspState& dspState() const { return state_; }

private:
    void manageWifi(uint32_t nowMs);
    void manageSockets(uint32_t nowMs);
    void pollSocketLines(WiFiClient& client, std::string& rxBuf, bool isMpd, bool isIdleSocket, uint32_t nowMs);
    void handleMpdLine(const std::string& line, bool isIdleSocket);
    void handleDspLine(const std::string& line, bool isIdleSocket, uint32_t nowMs);
    bool writeRaw(WiFiClient& client, const std::string& payload);
    void notifyMpdUpdate();
    void notifyDspUpdate();

    std::string ssid_;
    std::string pass_;
    std::string hostIp_ = "192.168.8.1";
    uint16_t mpdPort_ = 6600;
    uint16_t dspPort_ = 3331;
    bool hasCredentials_ = false;

    mutable WiFiClient mpdCmd_;
    WiFiClient mpdIdle_;
    mutable WiFiClient dspCmd_;
    WiFiClient dspIdle_;

    std::string mpdCmdRx_;
    std::string mpdIdleRx_;
    std::string dspCmdRx_;
    std::string dspIdleRx_;

    bool mpdCmdBannerSeen_ = false;
    bool mpdIdleBannerSeen_ = false;
    bool mpdIdleChangedMixer_ = false;
    bool mpdIdleRefreshing_ = false;
    uint32_t mpdCmdLastActivityMs_ = 0;
    uint32_t mpdIdleLastActivityMs_ = 0;

    bool dspIdleArmed_ = false;
    bool dspIdleRearmPending_ = false;
    uint32_t dspIdleLastByteMs_ = 0;
    uint32_t lastSwitchRefreshMs_ = 0;

    uint32_t lastWifiAttemptMs_ = 0;
    uint32_t lastSocketAttemptMs_ = 0;
    uint32_t lastHeartbeatMs_ = 0;

    GoldhornDspState state_{};
    MpdUpdatedCallback onMpdUpdated_;
    DspUpdatedCallback onDspUpdated_;
};

}  // namespace goldhorn
