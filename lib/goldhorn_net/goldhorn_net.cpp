#include "goldhorn_net.h"

#include "app_config.h"
#include "net_log.h"

namespace goldhorn {

namespace {

constexpr uint32_t kWifiKickIntervalMs = 20000;    // Let WiFi.setAutoReconnect scan; only kick every 20s
constexpr uint32_t kSocketRetryIntervalMs = 2000;
constexpr uint32_t kSocketChainDelayMs = 60;       // Fast chained bring-up between sockets when connect succeeds
constexpr uint32_t kSocketConnectTimeoutMs = 350;  // Short non-blocking-feel timeout on local AP
constexpr uint32_t kDspHeartbeatIntervalMs = 1000;
constexpr uint32_t kDspIdleRearmQuietMs = 200;     // Wait 200ms quiet after a push burst before re-arming g read=idle:
constexpr uint32_t kMpdPingIntervalMs = 15000;     // Keep MPD :6600 cmd socket alive well inside 60s timeout
constexpr uint32_t kMpdIdleRefreshMs = 40000;      // Cycle noidle/idle every 40s so MPD never drops idle socket
constexpr size_t kMaxRxLineLen = 512;
constexpr uint8_t kAuthFailThreshold = 2;          // 2 consecutive auth failures -> confirm wrong password (ignore 1-off RF glitch)

bool gWifiEventsRegistered = false;
volatile uint8_t gLastDisconnReason = 0;
volatile uint8_t gAuthFailCount = 0;
uint32_t gSuppressedDisconnCount = 0;
uint32_t gLastDisconnLogMs = 0;

bool isWifiAuthFailReason(uint8_t reason) {
    return reason == 15 || reason == 202;  // 4WAY_HANDSHAKE_TIMEOUT or AUTH_FAIL
}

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
                gAuthFailCount = 0;
                NetLog::logf("WIFI", "STA_CONNECTED ch=%u",
                             static_cast<unsigned>(info.wifi_sta_connected.channel));
                break;
            case ARDUINO_EVENT_WIFI_STA_GOT_IP:
                gAuthFailCount = 0;
                NetLog::logf("WIFI", "GOT_IP local=%s gw=%s rssi=%d dBm",
                             WiFi.localIP().toString().c_str(),
                             WiFi.gatewayIP().toString().c_str(),
                             static_cast<int>(WiFi.RSSI()));
                break;
            case ARDUINO_EVENT_WIFI_STA_DISCONNECTED: {
                const uint8_t reason = info.wifi_sta_disconnected.reason;
                const uint32_t now = millis();
                if (isWifiAuthFailReason(reason)) {
                    if (gAuthFailCount < 255) {
                        gAuthFailCount = static_cast<uint8_t>(gAuthFailCount + 1);
                    }
                } else {
                    gAuthFailCount = 0;
                }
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
    WiFi.setHostname("Arq-Pro");
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    // ESP32-S3 hardware Wi-Fi/BLE coexistence requires WIFI_PS_MIN_MODEM (WIFI_PS_NONE aborts coex_core_enable)
    WiFi.setSleep(WIFI_PS_MIN_MODEM);
    // 15 dBm is ample for 1-3 m inside a car cabin while cutting RF heat spikes vs 19.5 dBm max
    WiFi.setTxPower(WIFI_POWER_15dBm);

    if (!hasCredentials_) {
        NetLog::logLine("NET", "No Wi-Fi credentials configured");
        return;
    }

    gLastDisconnReason = 0;
    gAuthFailCount = 0;
    gSuppressedDisconnCount = 0;
    lastSocketAttemptMs_ = millis() - kSocketRetryIntervalMs;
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
    gAuthFailCount = 0;
    gLastDisconnReason = 0;
}

bool GoldhornNetClient::authFailed() const {
    return hasCredentials_ && !isWifiConnected() && gAuthFailCount >= kAuthFailThreshold;
}

uint8_t GoldhornNetClient::lastDisconnectReason() const {
    return gLastDisconnReason;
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
    lastSocketAttemptMs_ = nowMs - kSocketRetryIntervalMs;

    if (static_cast<uint32_t>(nowMs - lastWifiAttemptMs_) >= kWifiKickIntervalMs) {
        lastWifiAttemptMs_ = nowMs;
        WiFi.begin(ssid_.c_str(), pass_.c_str());
    }
}

void GoldhornNetClient::manageSockets(uint32_t nowMs) {
#if TEST_MODE
    // Desk test mode on non-DSP Wi-Fi: skip TCP retries to 192.168.8.1 so UI never stalls
    (void)nowMs;
    return;
#endif
    if (mpdCmd_.connected() && mpdIdle_.connected() && dspCmd_.connected() && dspIdle_.connected()) {
        return;
    }
    if (static_cast<uint32_t>(nowMs - lastSocketAttemptMs_) < kSocketRetryIntervalMs) {
        return;
    }
    lastSocketAttemptMs_ = nowMs;
    const auto scheduleQuickChain = [this, nowMs]() {
        // After a successful socket connect, connect the next missing socket in 60ms instead of waiting 2s
        lastSocketAttemptMs_ = nowMs - (kSocketRetryIntervalMs - kSocketChainDelayMs);
    };

    // Connect at most ONE missing socket per tick so UI/encoder loop never stalls
    if (!mpdCmd_.connected()) {
        mpdCmdBannerSeen_ = false;
        mpdCmdRx_.clear();
        if (mpdCmd_.connect(hostIp_.c_str(), mpdPort_, kSocketConnectTimeoutMs)) {
            mpdCmd_.setNoDelay(true);
            mpdCmdLastActivityMs_ = nowMs;
            scheduleQuickChain();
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
            scheduleQuickChain();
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
            scheduleQuickChain();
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
            scheduleQuickChain();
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

    int remaining = 512;  // Bound bytes read per loop iteration for UI responsiveness
    uint8_t chunk[128];
    while (remaining > 0) {
        const int avail = client.available();
        if (avail <= 0) break;

        const int toRead = std::min<int>(avail, std::min<int>(remaining, static_cast<int>(sizeof(chunk))));
        const int n = client.read(chunk, static_cast<size_t>(toRead));
        if (n <= 0) break;
        remaining -= n;

        if (isMpd) {
            if (isIdleSocket) mpdIdleLastActivityMs_ = nowMs;
            else mpdCmdLastActivityMs_ = nowMs;
        } else if (isIdleSocket) {
            dspIdleLastByteMs_ = nowMs;
        }

        for (int i = 0; i < n; ++i) {
            const char c = static_cast<char>(chunk[i]);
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
                const bool mixerChanged = mpdIdleChangedMixer_;
                mpdIdleChangedMixer_ = false;
                mpdIdleRefreshing_ = false;
                if (mixerChanged) {
                    requestMpdStatus();
                }
                // Always re-arm `idle mixer` after ANY OK on the idle socket so it can never get stranded!
                writeRaw(mpdIdle_, formatMpdIdle());
            }
            break;

        case MpdLineKind::Volume:
        case MpdLineKind::Mute:
            NetLog::logf("MPD", "RX: %s", line.c_str());
            notifyMpdUpdate();
            break;

        case MpdLineKind::AckError:
            NetLog::logf("MPD", "ERR(%s): %s", isIdleSocket ? "idle" : "cmd", line.c_str());
            if (isIdleSocket) {
                mpdIdleChangedMixer_ = false;
                mpdIdleRefreshing_ = false;
                writeRaw(mpdIdle_, formatMpdIdle());
            }
            break;

        case MpdLineKind::None:
            break;
    }
}

void GoldhornNetClient::handleDspLine(const std::string& line, bool isIdleSocket, uint32_t nowMs) {
    const bool wasSwitching = state_.dspSwitching;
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
            // Deduplicate back-to-back dspswitchmode=0: bursts (Goldhorn sends 2-3 within 10ms)
            if (wasSwitching || static_cast<uint32_t>(nowMs - lastSwitchRefreshMs_) >= 500) {
                lastSwitchRefreshMs_ = nowMs;
                NetLog::logf("DSP", "RX(%s): %s -> syncing MPD/presets", isIdleSocket ? "idle" : "cmd", line.c_str());
                requestMpdStatus();
                requestPresetRefresh();
            }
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
