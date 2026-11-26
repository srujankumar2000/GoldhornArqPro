#include "goldhorn_net.h"

#include "net_log.h"

namespace goldhorn {

namespace {

constexpr uint32_t kWifiKickIntervalMs = 20000;    // Let WiFi.setAutoReconnect scan; only kick every 20s
constexpr uint32_t kSocketRetryIntervalMs = 2000;
constexpr uint32_t kSocketConnectTimeoutMs = 350;  // Short non-blocking-feel timeout on local AP
constexpr uint32_t kDspHeartbeatIntervalMs = 1000;
constexpr uint32_t kDspIdleRearmQuietMs = 200;     // Wait 200ms quiet after a push burst before re-arming g read=idle:
constexpr uint32_t kMpdPingIntervalMs = 15000;     // Keep MPD :6600 cmd socket alive well inside 60s timeout
constexpr uint32_t kMpdIdleRefreshMs = 40000;      // Cycle noidle/idle every 40s so MPD never drops idle socket
constexpr size_t kMaxRxLineLen = 512;

bool gWifiEventsRegistered = false;
uint8_t gLastDisconnReason = 0;
uint32_t gSuppressedDisconnCount = 0;
uint32_t gLastDisconnLogMs = 0;

const char* wifiDisconnectReasonStr(uint8_t r) {
    switch (r) {
        case 2:   return "AUTH_EXPIRE";
        case 4:   return "ASSOC_EXPIRE";
        case 8:   return "ASSOC_LEAVE";
        case 15:  return "4WAY_HANDSHAKE_TIMEOUT (wrong pwd?)";
        case 200: return "BEACON_TIMEOUT";
        case 201: return "NO_AP_FOUND";
        case 202: return "AUTH_FAIL";
        case 203: return "ASSOC_FAIL";
        case 204: return "HANDSHAKE_TIMEOUT";
        default:  return "OTHER";
    }
}

void registerWifiEventLogger() {
    if (gWifiEventsRegistered) return;
    gWifiEventsRegistered = true;

    WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info) {
        switch (event) {
            case ARDUINO_EVENT_WIFI_STA_CONNECTED:
                gSuppressedDisconnCount = 0;
                gLastDisconnReason = 0;
                NetLog::logf("WIFI", "STA_CONNECTED ch=%u",
                             static_cast<unsigned>(info.wifi_sta_connected.channel));
                break;
            case ARDUINO_EVENT_WIFI_STA_GOT_IP:
                NetLog::logf("WIFI", "GOT_IP local=%s gw=%s rssi=%d dBm",
                             WiFi.localIP().toString().c_str(),
                             WiFi.gatewayIP().toString().c_str(),
                             static_cast<int>(WiFi.RSSI()));
                NetLog::flushNow();
                break;
            case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: {
                const uint8_t reason = info.wifi_sta_disconnected.reason;
                const uint32_t now = millis();
                // Deduplicate repetitive NO_AP_FOUND spam when car is off (summarize every 30s)
                if (reason == gLastDisconnReason && static_cast<uint32_t>(now - gLastDisconnLogMs) < 30000) {
                    ++gSuppressedDisconnCount;
                    break;
                }
                if (gSuppressedDisconnCount > 0) {
                    NetLog::logf("WIFI", "DISCONNECTED reason=%u (%s) [+%lu repeats]",
                                 static_cast<unsigned>(reason),
                                 wifiDisconnectReasonStr(reason),
                                 static_cast<unsigned long>(gSuppressedDisconnCount));
                    gSuppressedDisconnCount = 0;
                } else {
                    NetLog::logf("WIFI", "DISCONNECTED reason=%u (%s)",
                                 static_cast<unsigned>(reason),
                                 wifiDisconnectReasonStr(reason));
                }
                gLastDisconnReason = reason;
                gLastDisconnLogMs = now;
                break;
            }
            default:
                break;
        }
    });
}

bool isPlaceholder(const char* s) {
    if (!s || s[0] == '\0') return true;
    return std::string(s).find("YOUR_GOLDHORN") != std::string::npos;
}

}  // namespace

void GoldhornNetClient::begin(const char* ssid, const char* pass, const char* hostIp,
                              uint16_t mpdPort, uint16_t dspPort) {
    ssid_ = ssid ? ssid : "";
    pass_ = pass ? pass : "";
    hostIp_ = (hostIp && hostIp[0] != '\0') ? hostIp : "192.168.8.1";
    mpdPort_ = mpdPort;
    dspPort_ = dspPort;
    hasCredentials_ = !isPlaceholder(ssid);

    mpdCmdRx_.reserve(128);
    mpdIdleRx_.reserve(128);
    dspCmdRx_.reserve(128);
    dspIdleRx_.reserve(128);

    registerWifiEventLogger();
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.setSleep(false);  // Low latency for real-time rotary control

    if (!hasCredentials_) {
        NetLog::logLine("NET", "No Wi-Fi credentials configured");
        return;
    }

    gLastDisconnReason = 0;
    gSuppressedDisconnCount = 0;
    NetLog::logf("WIFI", "Connecting STA to '%s' (target %s:%u / :%u)",
                 ssid_.c_str(), hostIp_.c_str(),
                 static_cast<unsigned>(mpdPort_), static_cast<unsigned>(dspPort_));
    WiFi.begin(ssid_.c_str(), pass_.c_str());
    lastWifiAttemptMs_ = millis();
}

void GoldhornNetClient::stop() {
    if (mpdCmd_.connected()) mpdCmd_.stop();
    if (mpdIdle_.connected()) mpdIdle_.stop();
    if (dspCmd_.connected()) dspCmd_.stop();
    if (dspIdle_.connected()) dspIdle_.stop();
    mpdCmdBannerSeen_ = false;
    mpdIdleBannerSeen_ = false;
    mpdIdleRefreshing_ = false;
    dspIdleArmed_ = false;
    dspIdleRearmPending_ = false;
    hasCredentials_ = false;
}

NetLinkState GoldhornNetClient::linkState() const {
    if (!hasCredentials_) return NetLinkState::NoCredentials;
    if (!isWifiConnected()) return NetLinkState::ConnectingWifi;
    if (!isReady()) return NetLinkState::ConnectingDsp;
    return NetLinkState::Connected;
}

void GoldhornNetClient::loop() {
    if (!hasCredentials_) return;
    const uint32_t now = millis();

    manageWifi(now);
    if (!isWifiConnected()) {
        return;
    }

    manageSockets(now);

    pollSocketLines(mpdCmd_, mpdCmdRx_, true, false, now);
    pollSocketLines(mpdIdle_, mpdIdleRx_, true, true, now);
    pollSocketLines(dspCmd_, dspCmdRx_, false, false, now);
    pollSocketLines(dspIdle_, dspIdleRx_, false, true, now);

    // Re-arm DSP idle listener cleanly after a push burst settles
    if (dspIdleRearmPending_ && dspIdle_.connected() &&
        static_cast<uint32_t>(now - dspIdleLastByteMs_) >= kDspIdleRearmQuietMs) {
        dspIdleRearmPending_ = false;
        writeRaw(dspIdle_, formatDspReadIdle());
        dspIdleArmed_ = true;
    }

    // 1 Hz keep-alive heartbeat on :3331
    if (dspCmd_.connected() && static_cast<uint32_t>(now - lastHeartbeatMs_) >= kDspHeartbeatIntervalMs) {
        lastHeartbeatMs_ = now;
        writeRaw(dspCmd_, formatDspHeartbeat());
    }

    // 15s MPD ping keep-alive on :6600 cmd socket (prevents MPD 60s idle disconnect)
    if (mpdCmd_.connected() && mpdCmdBannerSeen_ &&
        static_cast<uint32_t>(now - mpdCmdLastActivityMs_) >= kMpdPingIntervalMs) {
        mpdCmdLastActivityMs_ = now;
        writeRaw(mpdCmd_, "ping\n");
    }

    // 40s MPD idle socket keep-alive cycle (noidle -> OK -> re-arm idle)
    if (mpdIdle_.connected() && mpdIdleBannerSeen_ && !mpdIdleRefreshing_ &&
        static_cast<uint32_t>(now - mpdIdleLastActivityMs_) >= kMpdIdleRefreshMs) {
        mpdIdleRefreshing_ = true;
        mpdIdleLastActivityMs_ = now;
        writeRaw(mpdIdle_, formatMpdNoIdle());
    } else if (mpdIdle_.connected() && mpdIdleRefreshing_ &&
               static_cast<uint32_t>(now - mpdIdleLastActivityMs_) >= 5000) {
        // If MPD idle didn't answer OK within 5s, force clean socket reconnect
        NetLog::logLine("MPD", "Idle watchdog timeout -> reconnecting :6600 idle");
        mpdIdle_.stop();
        mpdIdleBannerSeen_ = false;
        mpdIdleRefreshing_ = false;
    }
}

void GoldhornNetClient::manageWifi(uint32_t nowMs) {
    if (WiFi.status() == WL_CONNECTED) return;

    // Tear down dead sockets cleanly while Wi-Fi is down
    if (mpdCmd_.connected()) mpdCmd_.stop();
    if (mpdIdle_.connected()) mpdIdle_.stop();
    if (dspCmd_.connected()) dspCmd_.stop();
    if (dspIdle_.connected()) dspIdle_.stop();
    mpdCmdBannerSeen_ = false;
    mpdIdleBannerSeen_ = false;
    mpdIdleRefreshing_ = false;
    dspIdleArmed_ = false;
    dspIdleRearmPending_ = false;

    if (static_cast<uint32_t>(nowMs - lastWifiAttemptMs_) >= kWifiKickIntervalMs) {
        lastWifiAttemptMs_ = nowMs;
        WiFi.begin(ssid_.c_str(), pass_.c_str());
    }
}

void GoldhornNetClient::manageSockets(uint32_t nowMs) {
    if (mpdCmd_.connected() && mpdIdle_.connected() && dspCmd_.connected() && dspIdle_.connected()) {
        return;
    }
    if (static_cast<uint32_t>(nowMs - lastSocketAttemptMs_) < kSocketRetryIntervalMs) {
        return;
    }
    lastSocketAttemptMs_ = nowMs;

    // Connect at most ONE missing socket per retry tick so UI/encoder loop never stalls
    if (!mpdCmd_.connected()) {
        mpdCmdBannerSeen_ = false;
        mpdCmdRx_.clear();
        if (mpdCmd_.connect(hostIp_.c_str(), mpdPort_, kSocketConnectTimeoutMs)) {
            mpdCmd_.setNoDelay(true);
            mpdCmdLastActivityMs_ = nowMs;
            NetLog::logf("TCP", "Connected MPD cmd %s:%u", hostIp_.c_str(), static_cast<unsigned>(mpdPort_));
        } else {
            NetLog::logf("TCP", "Connect FAILED MPD cmd %s:%u", hostIp_.c_str(), static_cast<unsigned>(mpdPort_));
        }
        return;
    }

    if (!dspCmd_.connected()) {
        dspCmdRx_.clear();
        if (dspCmd_.connect(hostIp_.c_str(), dspPort_, kSocketConnectTimeoutMs)) {
            dspCmd_.setNoDelay(true);
            NetLog::logf("TCP", "Connected DSP cmd %s:%u -> reading presets", hostIp_.c_str(), static_cast<unsigned>(dspPort_));
            writeRaw(dspCmd_, formatDspReadPresetMap());
            writeRaw(dspCmd_, formatDspReadPresetNames());
            lastHeartbeatMs_ = nowMs;
        } else {
            NetLog::logf("TCP", "Connect FAILED DSP cmd %s:%u", hostIp_.c_str(), static_cast<unsigned>(dspPort_));
        }
        return;
    }

    if (!dspIdle_.connected()) {
        dspIdleRx_.clear();
        dspIdleArmed_ = false;
        dspIdleRearmPending_ = false;
        if (dspIdle_.connect(hostIp_.c_str(), dspPort_, kSocketConnectTimeoutMs)) {
            dspIdle_.setNoDelay(true);
            NetLog::logf("TCP", "Connected DSP idle %s:%u -> g read=idle:", hostIp_.c_str(), static_cast<unsigned>(dspPort_));
            writeRaw(dspIdle_, formatDspReadIdle());
            dspIdleArmed_ = true;
            dspIdleLastByteMs_ = nowMs;
        } else {
            NetLog::logf("TCP", "Connect FAILED DSP idle %s:%u", hostIp_.c_str(), static_cast<unsigned>(dspPort_));
        }
        return;
    }

    if (!mpdIdle_.connected()) {
        mpdIdleBannerSeen_ = false;
        mpdIdleChangedMixer_ = false;
        mpdIdleRefreshing_ = false;
        mpdIdleRx_.clear();
        if (mpdIdle_.connect(hostIp_.c_str(), mpdPort_, kSocketConnectTimeoutMs)) {
            mpdIdle_.setNoDelay(true);
            mpdIdleLastActivityMs_ = nowMs;
            NetLog::logf("TCP", "Connected MPD idle %s:%u", hostIp_.c_str(), static_cast<unsigned>(mpdPort_));
        } else {
            NetLog::logf("TCP", "Connect FAILED MPD idle %s:%u", hostIp_.c_str(), static_cast<unsigned>(mpdPort_));
        }
        return;
    }
}

void GoldhornNetClient::pollSocketLines(WiFiClient& client, std::string& rxBuf,
                                        bool isMpd, bool isIdleSocket, uint32_t nowMs) {
    if (!client.connected()) return;

    int budget = 512;  // Bound bytes read per loop iteration for UI responsiveness
    while (client.available() > 0 && budget-- > 0) {
        const char c = static_cast<char>(client.read());
        if (isMpd) {
            if (isIdleSocket) mpdIdleLastActivityMs_ = nowMs;
            else mpdCmdLastActivityMs_ = nowMs;
        } else if (isIdleSocket) {
            dspIdleLastByteMs_ = nowMs;
        }
        if (c == '\n') {
            if (!rxBuf.empty()) {
                if (isMpd) {
                    handleMpdLine(rxBuf, isIdleSocket);
                } else {
                    handleDspLine(rxBuf, isIdleSocket, nowMs);
                }
                rxBuf.clear();
            }
        } else if (c != '\r') {
            if (rxBuf.size() < kMaxRxLineLen) {
                rxBuf.push_back(c);
            }
        }
    }
}

void GoldhornNetClient::handleMpdLine(const std::string& line, bool isIdleSocket) {
    const MpdParseResult res = parseMpdLine(line, state_);
    switch (res.kind) {
        case MpdLineKind::Banner:
            NetLog::logf("MPD", "RX(%s): %s", isIdleSocket ? "idle" : "cmd", line.c_str());
            if (isIdleSocket) {
                mpdIdleBannerSeen_ = true;
                mpdIdleRefreshing_ = false;
                writeRaw(mpdIdle_, formatMpdIdle());
            } else {
                mpdCmdBannerSeen_ = true;
                writeRaw(mpdCmd_, formatMpdStatus());
            }
            break;

        case MpdLineKind::ChangedMixer:
            NetLog::logLine("MPD", "RX(idle): changed: mixer");
            if (isIdleSocket) {
                mpdIdleChangedMixer_ = true;
            }
            break;

        case MpdLineKind::Ok:
            if (isIdleSocket) {
                if (mpdIdleChangedMixer_) {
                    mpdIdleChangedMixer_ = false;
                    mpdIdleRefreshing_ = false;
                    requestMpdStatus();
                    writeRaw(mpdIdle_, formatMpdIdle());
                } else if (mpdIdleRefreshing_) {
                    mpdIdleRefreshing_ = false;
                    writeRaw(mpdIdle_, formatMpdIdle());
                }
            }
            break;

        case MpdLineKind::Volume:
        case MpdLineKind::Mute:
            NetLog::logf("MPD", "RX: %s", line.c_str());
            notifyMpdUpdate();
            break;

        case MpdLineKind::AckError:
            NetLog::logf("MPD", "ERR: %s", line.c_str());
            break;

        case MpdLineKind::None:
            break;
    }
}

void GoldhornNetClient::handleDspLine(const std::string& line, bool isIdleSocket, uint32_t nowMs) {
    const DspLineKind kind = parseDspLine(line, state_);
    if (isIdleSocket) {
        dspIdleLastByteMs_ = nowMs;
        dspIdleRearmPending_ = true;
    }

    switch (kind) {
        case DspLineKind::DspMode:
        case DspLineKind::SubVolume:
        case DspLineKind::SubLimits:
        case DspLineKind::PresetMap:
        case DspLineKind::PresetNames:
        case DspLineKind::SwitchStarted:
            NetLog::logf("DSP", "RX(%s): %s", isIdleSocket ? "idle" : "cmd", line.c_str());
            notifyDspUpdate();
            break;

        case DspLineKind::SwitchCompleted:
            NetLog::logf("DSP", "RX(%s): %s -> syncing MPD/presets", isIdleSocket ? "idle" : "cmd", line.c_str());
            requestMpdStatus();
            requestPresetRefresh();
            notifyDspUpdate();
            break;

        case DspLineKind::HeartbeatOk:
        case DspLineKind::IgnoredDuringSwitch:
        case DspLineKind::None:
            break;
    }
}

bool GoldhornNetClient::writeRaw(WiFiClient& client, const std::string& payload) {
    if (!client.connected()) return false;
    const size_t written = client.write(reinterpret_cast<const uint8_t*>(payload.data()), payload.size());
    return written == payload.size();
}

void GoldhornNetClient::notifyMpdUpdate() {
    if (onMpdUpdated_) {
        onMpdUpdated_(state_.masterVolume, state_.mpdMuted);
    }
}

void GoldhornNetClient::notifyDspUpdate() {
    if (onDspUpdated_) {
        onDspUpdated_(state_);
    }
}

bool GoldhornNetClient::sendMasterVolume(int vol) {
    if (!mpdCmd_.connected() || !mpdCmdBannerSeen_) return false;
    mpdCmdLastActivityMs_ = millis();
    state_.masterVolume = constrain(vol, 0, 100);
    return writeRaw(mpdCmd_, formatMpdSetVol(vol));
}

bool GoldhornNetClient::sendSubVolume(int vol) {
    if (!dspCmd_.connected()) return false;
    return writeRaw(dspCmd_, formatDspSetSubVol(vol, state_.subMin, state_.subMax));
}

bool GoldhornNetClient::sendSelectPreset(int presetIndex) {
    if (!dspCmd_.connected()) return false;
    return writeRaw(dspCmd_, formatDspSetPreset(presetIndex));
}

bool GoldhornNetClient::requestMpdStatus() {
    if (!mpdCmd_.connected() || !mpdCmdBannerSeen_) return false;
    mpdCmdLastActivityMs_ = millis();
    return writeRaw(mpdCmd_, formatMpdStatus());
}

bool GoldhornNetClient::requestPresetRefresh() {
    if (!dspCmd_.connected()) return false;
    const bool a = writeRaw(dspCmd_, formatDspReadPresetMap());
    const bool b = writeRaw(dspCmd_, formatDspReadPresetNames());
    return a && b;
}

}  // namespace goldhorn
