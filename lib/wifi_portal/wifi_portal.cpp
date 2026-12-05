#include "wifi_portal.h"

#include <Update.h>
#include <WiFi.h>
#include <algorithm>
#include <cstdio>
#include "app_config.h"
#include "net_log.h"

namespace goldhorn {

namespace {

constexpr uint32_t kWifiTestTimeoutMs    = 12000;
constexpr uint32_t kDspProbeTimeoutMs    = 3500;
constexpr uint32_t kSuccessHoldMs        = 1300;
constexpr uint16_t kGoldhornDspPort      = 3331;

String htmlEscape(const char* data, size_t len) {
    String out;
    out.reserve(len + 16);
    for (size_t i = 0; i < len; ++i) {
        const char c = data[i];
        switch (c) {
            case '&':  out += "&amp;"; break;
            case '<':  out += "&lt;"; break;
            case '>':  out += "&gt;"; break;
            case '"':  out += "&quot;"; break;
            case '\'': out += "&#39;"; break;
            default:   out += c; break;
        }
    }
    return out;
}

String jsonEscape(const std::string& in) {
    String out;
    out.reserve(in.size() + 8);
    for (char c : in) {
        if (c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if (c == '\n') {
            out += "\\n";
        } else if (static_cast<uint8_t>(c) >= 0x20) {
            out += c;
        }
    }
    return out;
}

bool hasControlChars(const String& s) {
    for (size_t i = 0; i < s.length(); ++i) {
        const uint8_t c = static_cast<uint8_t>(s[i]);
        if (c < 0x20 || c == 0x7F) return true;
    }
    return false;
}

void addSecurityHeaders(WebServer& srv) {
    srv.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
    srv.sendHeader("X-Content-Type-Options", "nosniff");
    srv.sendHeader("X-Frame-Options", "DENY");
}

}  // namespace

void WifiSetupPortal::start(const WifiCredentials& current, PortalMode mode) {
    if (active_) return;

    mode_ = mode;
    current_ = current;
    if (current_.hostIp.empty()) {
        current_.hostIp = "192.168.8.1";
    }
    savedReady_ = false;
    scanning_ = false;
    lastScanDoneMs_ = 0;
    testState_ = TestState::Idle;
    dspProbeSent_ = false;
    dspRxBuf_.clear();
    dspProbeClient_.stop();
    scannedNets_.clear();

    otaStatus_ = OtaStatus{};
    otaAborted_ = false;
    otaFirstChunkChecked_ = false;
    otaLastNotifiedPct_ = 255;
    otaLastNotifyMs_ = 0;
    otaSuccessAtMs_ = 0;

    active_ = true;

    Serial.printf("[PORTAL] Starting Arq-Pro %s Captive Portal...\n",
                  mode_ == PortalMode::FirmwareUpdate ? "Firmware Update" : "Wi-Fi Setup");
    WiFi.disconnect(false);
    WiFi.setHostname("Arq-Pro");
    WiFi.mode(WIFI_AP_STA);

    const IPAddress apIp(192, 168, 4, 1);
    const IPAddress mask(255, 255, 255, 0);
    WiFi.softAPConfig(apIp, apIp, mask);
    WiFi.softAP(kSetupApSsid);  // Open AP so phone QR scan joins in 1 tap

    // Redirect all DNS queries to 192.168.4.1; NOERROR for AAAA/HTTPS queries is required for iOS 17/18 CNA!
    dns_.setTTL(60);
    dns_.setErrorReplyCode(DNSReplyCode::NoError);
    dns_.start(53, "*", apIp);

    if (!routesRegistered_) {
        routesRegistered_ = true;
        server_.on("/", HTTP_GET, [this]() {
            if (mode_ == PortalMode::FirmwareUpdate) handleUpdatePage();
            else handleRoot();
        });
        server_.on("/scan", HTTP_GET, [this]() { handleScan(); });
        server_.on("/save", HTTP_POST, [this]() { handleSave(); });
        server_.on("/status", HTTP_GET, [this]() { handleStatus(); });
        server_.on("/update", HTTP_GET, [this]() { handleUpdatePage(); });
        server_.on("/update", HTTP_POST,
                   [this]() { handleUpdateComplete(); },
                   [this]() { handleUpdateUpload(); });
        server_.on("/logs", HTTP_GET, [this]() { handleLogsPage(); });
        server_.on("/logs.txt", HTTP_GET, [this]() { handleLogsRaw(); });
        server_.on("/logs/clear", HTTP_POST, [this]() { handleLogsClear(); });

        // Common iOS / Android / Windows captive portal probe endpoints -> 302 redirect to portal IP
        auto captiveRedirect = [this]() {
            const char* target = (mode_ == PortalMode::FirmwareUpdate)
                                     ? "http://192.168.4.1/update"
                                     : "http://192.168.4.1/";
            Serial.printf("[PORTAL] Captive probe '%s' -> 302 %s\n", server_.uri().c_str(), target);
            server_.sendHeader("Location", target, true);
            server_.sendHeader("Cache-Control", "no-store, no-cache, must-revalidate");
            server_.send(302, "text/plain", "");
        };
        server_.on("/hotspot-detect.html", HTTP_GET, captiveRedirect);
        server_.on("/library/test/success.html", HTTP_GET, captiveRedirect);
        server_.on("/generate_204", HTTP_GET, captiveRedirect);
        server_.on("/gen_204", HTTP_GET, captiveRedirect);
        server_.on("/connecttest.txt", HTTP_GET, captiveRedirect);
        server_.on("/ncsi.txt", HTTP_GET, captiveRedirect);
        server_.on("/redirect", HTTP_GET, captiveRedirect);
        server_.onNotFound(captiveRedirect);
    }
    server_.begin();

    // Do NOT scan immediately on SoftAP start: keeping the radio locked on channel 1 lets
    // the phone's DHCP + captive-portal probe complete instantly (<100ms). Scan starts once /scan is requested!
    Serial.printf("[PORTAL] AP '%s' live at http://192.168.4.1\n", kSetupApSsid);
}

void WifiSetupPortal::stop() {
    if (!active_) return;
    active_ = false;
    scanning_ = false;
    testState_ = TestState::Idle;

    dspProbeClient_.stop();
    server_.stop();
    dns_.stop();
    WiFi.scanDelete();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    scannedNets_.clear();
    scannedNets_.shrink_to_fit();
    Serial.println("[PORTAL] Stopped setup portal, returning to Wi-Fi STA");
}

void WifiSetupPortal::loop() {
    if (!active_) return;
    dns_.processNextRequest();
    server_.handleClient();
    if (mode_ == PortalMode::WifiSetup) {
        pollVerifyFlow();
        if (testState_ == TestState::Idle || testState_ == TestState::Failed) {
            pollAsyncScan();
        }
    }
}

bool WifiSetupPortal::isOtaRebootDue(uint32_t nowMs) const {
    return otaStatus_.state == OtaUiState::Success &&
           otaSuccessAtMs_ != 0 &&
           static_cast<uint32_t>(nowMs - otaSuccessAtMs_) >= 900;
}

WifiCredentials WifiSetupPortal::consumeSavedCredentials() {
    savedReady_ = false;
    return saved_;
}

int WifiSetupPortal::connectedClients() const {
    return active_ ? static_cast<int>(WiFi.softAPgetStationNum()) : 0;
}

void WifiSetupPortal::startAsyncScan() {
    if (!active_ || scanning_) return;
    const int16_t res = WiFi.scanNetworks(true /* async */, false /* show hidden */);
    if (res == WIFI_SCAN_RUNNING) {
        scanning_ = true;
    }
}

void WifiSetupPortal::pollAsyncScan() {
    const uint32_t now = millis();
    if (scanning_) {
        const int16_t n = WiFi.scanComplete();
        if (n == WIFI_SCAN_RUNNING) return;

        scanning_ = false;
        lastScanDoneMs_ = now;
        if (n >= 0) {
            std::vector<ScannedNet> fresh;
            fresh.reserve(std::min<int>(n, 16));
            for (int i = 0; i < n; ++i) {
                const String s = WiFi.SSID(i);
                if (s.length() == 0 || s.length() > 32 || hasControlChars(s)) continue;
                if (s == kSetupApSsid) continue;

                const std::string ss(s.c_str());
                const int32_t rssi = WiFi.RSSI(i);
                const bool isOpen = (WiFi.encryptionType(i) == WIFI_AUTH_OPEN);

                auto it = std::find_if(fresh.begin(), fresh.end(),
                                       [&ss](const ScannedNet& e) { return e.ssid == ss; });
                if (it == fresh.end()) {
                    ScannedNet entry;
                    entry.ssid = ss;
                    entry.rssi = rssi;
                    entry.open = isOpen;
                    fresh.push_back(std::move(entry));
                } else if (rssi > it->rssi) {
                    it->rssi = rssi;
                    it->open = isOpen;
                }
            }
            WiFi.scanDelete();

            // Put Goldhorn DSP APs ("GH-...") first, then sort by strongest signal
            std::sort(fresh.begin(), fresh.end(), [](const ScannedNet& a, const ScannedNet& b) {
                const bool aGh = (a.ssid.rfind("GH-", 0) == 0);
                const bool bGh = (b.ssid.rfind("GH-", 0) == 0);
                if (aGh != bGh) return aGh;
                return a.rssi > b.rssi;
            });
            if (fresh.size() > 16) fresh.resize(16);
            scannedNets_ = std::move(fresh);
        } else {
            WiFi.scanDelete();
        }
    }
}

void WifiSetupPortal::failTest(const char* title, const char* detail) {
    dspProbeClient_.stop();
    // Disconnect STA AND erase invalid credentials from ESP32 Wi-Fi NVS (keeping SoftAP alive)
    WiFi.disconnect(false, true);
    testState_ = TestState::Failed;
    testErrTitle_ = title ? title : "Connection Failed";
    testErrDetail_ = detail ? detail : "Please try again.";
    NetLog::logf("WIFI", "Portal verify FAILED (%s): %s", testErrTitle_.c_str(), testErrDetail_.c_str());
}

void WifiSetupPortal::pollVerifyFlow() {
    const uint32_t now = millis();

    if (testState_ == TestState::ConnectingWifi) {
        const wl_status_t st = WiFi.status();
        if (st == WL_CONNECTED) {
#if !TEST_MODE
            NetLog::logf("WIFI", "Portal STA connected to '%s' (IP %s) -> probing DSP",
                         testSsid_.c_str(), WiFi.localIP().toString().c_str());
            testState_ = TestState::VerifyingDsp;
            dspProbeStartedMs_ = now;
            dspProbeSent_ = false;
            dspRxBuf_.clear();
            dspProbeClient_.stop();
#else
            NetLog::logf("WIFI", "Portal STA connected to '%s' (DSP check bypassed) -> saving!", testSsid_.c_str());
            saved_.ssid = testSsid_;
            saved_.password = testPass_;
            saved_.hostIp = current_.hostIp.empty() ? "192.168.8.1" : current_.hostIp;
            testState_ = TestState::Success;
            successAtMs_ = now;
#endif
            return;
        }
        if (st == WL_CONNECT_FAILED) {
            failTest("Wrong Wi-Fi Password",
                     "Could not connect to this Wi-Fi network. Please check the password and try again.");
            return;
        }
        if (st == WL_NO_SSID_AVAIL) {
            failTest("Network Not Found",
                     "The selected Wi-Fi network is out of range or turned off. Make sure your Goldhorn DSP is powered on.");
            return;
        }
        if (static_cast<uint32_t>(now - testStartedMs_) >= kWifiTestTimeoutMs) {
            failTest("Connection Timed Out",
                     "Could not join this Wi-Fi network. Check the password and ensure your Goldhorn DSP is powered on.");
            return;
        }
    } else if (testState_ == TestState::VerifyingDsp) {
        if (!dspProbeSent_) {
            IPAddress hostIp;
            const char* ipStr = current_.hostIp.empty() ? "192.168.8.1" : current_.hostIp.c_str();
            hostIp.fromString(ipStr);

            if (!dspProbeClient_.connect(hostIp, kGoldhornDspPort, 1500)) {
                failTest("Not a Valid Goldhorn DSP Wi-Fi",
                         "This doesn't look like a Goldhorn DSP device. Please connect to a valid Goldhorn DSP Wi-Fi network (AP mode) and try again.");
                return;
            }
            dspProbeClient_.setNoDelay(true);
            dspProbeClient_.print("SET read=heartbeat:\n");
            dspProbeSent_ = true;
            dspProbeStartedMs_ = now;
            return;
        }

        // Read response from TCP :3331 and confirm it speaks Goldhorn DSP protocol
        while (dspProbeClient_.available() > 0) {
            const int ch = dspProbeClient_.read();
            if (ch < 0) break;
            if (ch == '\r') continue;
            if (ch == '\n' || ch == ':') {
                if (dspRxBuf_.find("result=ok") != std::string::npos ||
                    dspRxBuf_.find("dsp_") != std::string::npos ||
                    dspRxBuf_.find("DSP") != std::string::npos) {
                    dspProbeClient_.stop();
                    saved_.ssid = testSsid_;
                    saved_.password = testPass_;
                    saved_.hostIp = current_.hostIp.empty() ? "192.168.8.1" : current_.hostIp;
                    testState_ = TestState::Success;
                    successAtMs_ = now;
                    NetLog::logf("WIFI", "Portal verified Goldhorn DSP on '%s' -> saving!", saved_.ssid.c_str());
                    return;
                }
                dspRxBuf_.clear();
            } else if (dspRxBuf_.size() < 96) {
                dspRxBuf_.push_back(static_cast<char>(ch));
            }
        }

        if (!dspProbeClient_.connected() || static_cast<uint32_t>(now - dspProbeStartedMs_) >= kDspProbeTimeoutMs) {
            failTest("Not a Valid Goldhorn DSP Wi-Fi",
                     "This doesn't look like a Goldhorn DSP device. Please connect to a valid Goldhorn DSP Wi-Fi network (AP mode) and try again.");
            return;
        }
    } else if (testState_ == TestState::Success) {
        // Hold briefly so the phone's /status poll displays the green Verified screen before SoftAP closes
        if (!savedReady_ && static_cast<uint32_t>(now - successAtMs_) >= kSuccessHoldMs) {
            savedReady_ = true;
        }
    }
}

void WifiSetupPortal::handleScan() {
    addSecurityHeaders(server_);
    const bool idleForScan = (testState_ == TestState::Idle || testState_ == TestState::Failed);
    if (idleForScan && !scanning_ && (server_.hasArg("refresh") || lastScanDoneMs_ == 0)) {
        startAsyncScan();
    }
    String json;
    json.reserve(64 + scannedNets_.size() * 56);
    json += "{\"scanning\":";
    json += scanning_ ? "true" : "false";
    json += ",\"nets\":[";
    for (size_t i = 0; i < scannedNets_.size(); ++i) {
        if (i > 0) json += ',';
        json += "{\"s\":\"";
        json += jsonEscape(scannedNets_[i].ssid);
        json += "\",\"r\":";
        json += String(scannedNets_[i].rssi);
        json += ",\"o\":";
        json += scannedNets_[i].open ? "true" : "false";
        json += '}';
    }
    json += "]}";
    server_.send(200, "application/json", json);
}

void WifiSetupPortal::handleStatus() {
    addSecurityHeaders(server_);
    const char* stStr = "idle";
    switch (testState_) {
        case TestState::Idle:           stStr = "idle"; break;
        case TestState::ConnectingWifi: stStr = "wifi"; break;
        case TestState::VerifyingDsp:   stStr = "dsp"; break;
        case TestState::Success:        stStr = "ok"; break;
        case TestState::Failed:         stStr = "fail"; break;
    }
    String json;
    json.reserve(256);
    json += "{\"state\":\"";
    json += stStr;
    json += "\",\"ssid\":\"";
    json += jsonEscape(testSsid_);
    json += "\",\"title\":\"";
    json += jsonEscape(testErrTitle_);
    json += "\",\"detail\":\"";
    json += jsonEscape(testErrDetail_);
    json += "\"}";
    server_.send(200, "application/json", json);
}

void WifiSetupPortal::handleSave() {
    addSecurityHeaders(server_);

    String ssid = server_.arg("ssid");
    ssid.trim();
    const String pass = server_.arg("pass");

    if (ssid.length() == 0 || ssid.length() > 32 || hasControlChars(ssid)) {
        server_.send(400, "application/json",
                     "{\"ok\":false,\"error\":\"Invalid Wi-Fi name (1-32 printable characters).\"}");
        return;
    }
    if (pass.length() > 63 || hasControlChars(pass)) {
        server_.send(400, "application/json",
                     "{\"ok\":false,\"error\":\"Invalid Wi-Fi password (max 63 printable characters).\"}");
        return;
    }

    // Stop any background scan and begin live STA + Goldhorn DSP verification
    if (scanning_) {
        WiFi.scanDelete();
        scanning_ = false;
    }
    dspProbeClient_.stop();
    WiFi.disconnect(false);

    testSsid_ = ssid.c_str();
    testPass_ = pass.c_str();
    testErrTitle_.clear();
    testErrDetail_.clear();
    testStartedMs_ = millis();
    testState_ = TestState::ConnectingWifi;

    NetLog::logf("WIFI", "Portal testing Wi-Fi '%s'...", testSsid_.c_str());
    WiFi.begin(testSsid_.c_str(), testPass_.c_str());

    server_.send(200, "application/json", "{\"ok\":true}");
}

String WifiSetupPortal::buildPortalHtml() const {
    String html;
    html.reserve(6400);
    html += F(
        "<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>Arq-Pro Wi-Fi Setup</title>"
        "<style>"
        "*{box-sizing:border-box}"
        "body{margin:0;background:#08090c;color:#f3f4f6;font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',sans-serif;padding:18px;}"
        ".card{max-width:420px;margin:0 auto;background:#12141a;border:1px solid #262933;border-radius:18px;padding:22px;}"
        "h1{margin:0 0 6px;font-size:21px;letter-spacing:.5px;} .red{color:#ff141e;}"
        ".desc{margin:0 0 14px;color:#cbd5e1;font-size:13.5px;line-height:1.45;}"
        ".steps{background:#0c0e13;border:1px solid #20242e;border-radius:12px;padding:11px 14px;margin:0 0 18px;font-size:12.5px;color:#9ca3af;line-height:1.55;}"
        ".steps b{color:#e5e7eb;}"
        ".hdr{display:flex;align-items:center;justify-content:space-between;margin:0 0 10px;}"
        ".hdr-l{display:flex;align-items:center;gap:8px;}"
        ".hdr span{font-size:12px;color:#9ca3af;text-transform:uppercase;letter-spacing:1px;font-weight:600;}"
        ".ref{background:none;border:1px solid #2d3240;color:#d1d5db;border-radius:8px;padding:5px 10px;font-size:12px;cursor:pointer;}"
        ".spin{width:14px;height:14px;border:2px solid #2d3240;border-top-color:#ff141e;border-radius:50%;animation:sp .8s linear infinite;display:inline-block;}"
        ".spin-lg{width:40px;height:40px;border:3.5px solid #262b36;border-top-color:#ff141e;border-radius:50%;animation:sp .8s linear infinite;margin:8px auto 16px;}"
        "@keyframes sp{to{transform:rotate(360deg)}}"
        ".list{display:flex;flex-direction:column;gap:8px;min-height:60px;}"
        ".net{width:100%;display:flex;align-items:center;justify-content:space-between;padding:13px 14px;border-radius:12px;border:1px solid #282d3a;background:#171a22;color:#f3f4f6;font-size:15px;font-weight:500;cursor:pointer;text-align:left;}"
        ".net:active{background:#232836;}"
        ".net.gh{border-color:#ff141e;background:#241115;}"
        ".net-l{display:flex;align-items:center;gap:8px;overflow:hidden;}"
        ".net-name{white-space:nowrap;overflow:hidden;text-overflow:ellipsis;}"
        ".badge{background:#ff141e;color:#fff;font-size:10px;font-weight:700;padding:2px 6px;border-radius:6px;flex-shrink:0;}"
        ".meta{display:flex;align-items:center;gap:8px;color:#9ca3af;font-size:12px;flex-shrink:0;}"
        ".empty{text-align:center;color:#9ca3af;font-size:13px;padding:20px 8px;background:#0d0f14;border-radius:12px;border:1px dashed #262a36;}"
        ".btn{width:100%;padding:14px;border-radius:12px;font-size:15px;font-weight:600;cursor:pointer;border:none;}"
        ".btn-red{background:#ff141e;color:#fff;margin-top:16px;}"
        ".btn-ghost{background:#181b22;color:#e5e7eb;border:1px solid #2e3342;margin-top:12px;}"
        "label{display:block;font-size:12px;color:#9ca3af;margin:14px 0 6px;text-transform:uppercase;letter-spacing:1px;}"
        "input{width:100%;padding:13px 14px;border-radius:10px;border:1px solid #2d313d;background:#090b0f;color:#fff;font-size:16px;}"
        "input:focus{outline:none;border-color:#ff141e;}"
        ".pw-wrap{position:relative;}"
        ".pw-toggle{position:absolute;right:10px;top:50%;transform:translateY(-50%);background:none;border:none;color:#9ca3af;font-size:12px;font-weight:600;cursor:pointer;padding:6px;}"
        ".picked{padding:12px 14px;border-radius:12px;background:#191d26;border:1px solid #2e3444;font-size:16px;font-weight:600;color:#fff;margin-bottom:4px;}"
        ".status-box{text-align:center;padding:20px 10px 8px;}"
        ".st-title{font-size:18px;font-weight:700;margin:0 0 8px;color:#fff;}"
        ".st-msg{font-size:13.5px;color:#9ca3af;line-height:1.5;margin:0 0 8px;}"
        ".ok-ico{font-size:40px;color:#00e676;margin-bottom:10px;}"
        ".err-box{background:#241013;border:1px solid #ff141e;border-radius:14px;padding:16px;text-align:center;margin-bottom:6px;}"
        ".err-title{font-size:16px;font-weight:700;color:#ff4d55;margin:0 0 6px;}"
        ".err-msg{font-size:13.5px;color:#e5e7eb;line-height:1.5;margin:0;}"
        ".hide{display:none!important;}"
        ".foot{text-align:center;margin-top:18px;}"
        ".foot a{color:#6b7280;font-size:12px;text-decoration:none;}"
        "</style></head><body><div class='card'>"
        "<h1>Arq-<span class='red'>Pro</span> Wi-Fi Setup</h1>"
        "<p class='desc'>Pair your Arq-Pro controller with your Goldhorn DSP's built-in Wi-Fi network.</p>"
        "<div id='stepsBox' class='steps'>"
        "<b>How to connect:</b><br>"
        "1. Turn on your Goldhorn DSP (Wi-Fi AP mode).<br>"
        "2. Select its Wi-Fi network below, or enter it manually.<br>"
        "3. Enter the password — Arq-Pro will verify the DSP before saving."
        "</div>"

        // View 1: Dynamic Wi-Fi List
        "<div id='listView'>"
        "<div class='hdr'><div class='hdr-l'><span id='scanSpin' class='spin'></span><span id='scanStatus'>Scanning nearby Wi-Fi...</span></div>"
        "<button type='button' class='ref' onclick='loadNets(true)'>Refresh</button></div>"
        "<div id='netList' class='list'><div class='empty'>Scanning for 2.4 GHz networks...</div></div>"
        "<button type='button' class='btn btn-ghost' onclick='openManual()'>Enter Wi-Fi Name Manually</button>"
        "</div>"

        // View 2: Password prompt for selected Wi-Fi
        "<form id='passView' class='hide' onsubmit='return submitWifi(event,\"pickedSsid\",\"pickedPass\",\"pass\")'>"
        "<label>Selected Wi-Fi Network</label>"
        "<div id='pickedName' class='picked'></div>"
        "<input type='hidden' id='pickedSsid'>"
        "<label>Wi-Fi Password</label>"
        "<div class='pw-wrap'><input id='pickedPass' type='password' maxlength='63' autocomplete='off' placeholder='Enter Wi-Fi password'>"
        "<button type='button' class='pw-toggle' onclick='togglePw(\"pickedPass\",this)'>Show</button></div>"
        "<button class='btn btn-red' type='submit'>Connect &amp; Verify</button>"
        "<button type='button' class='btn btn-ghost' onclick='showView(\"listView\")'>&larr; Choose Another Network</button>"
        "</form>"

        // View 3: Manual SSID + Password
        "<form id='manualView' class='hide' onsubmit='return submitWifi(event,\"manSsid\",\"manPass\",\"manual\")'>"
        "<label>Wi-Fi Name (SSID)</label>"
        "<input id='manSsid' maxlength='32' required autocomplete='off' placeholder='e.g. GH-P2DSPA'>"
        "<label>Wi-Fi Password</label>"
        "<div class='pw-wrap'><input id='manPass' type='password' maxlength='63' autocomplete='off' placeholder='Enter Wi-Fi password'>"
        "<button type='button' class='pw-toggle' onclick='togglePw(\"manPass\",this)'>Show</button></div>"
        "<button class='btn btn-red' type='submit'>Connect &amp; Verify</button>"
        "<button type='button' class='btn btn-ghost' onclick='showView(\"listView\")'>&larr; Back to Network List</button>"
        "</form>"

        // View 4: Live Loading / Verification Progress
        "<div id='loadView' class='hide status-box'>"
        "<div class='spin-lg'></div>"
        "<div id='loadTitle' class='st-title'>Connecting to Wi-Fi...</div>"
        "<p id='loadMsg' class='st-msg'>Please wait while Arq-Pro connects and verifies your Goldhorn DSP.</p>"
        "</div>"

        // View 5: Error View
        "<div id='errView' class='hide'>"
        "<div class='err-box'>"
        "<div id='errTitle' class='err-title'>Connection Failed</div>"
        "<p id='errMsg' class='err-msg'></p>"
        "</div>"
        "<button type='button' class='btn btn-red' onclick='retryLast()'>Try Again</button>"
        "<button type='button' class='btn btn-ghost' onclick='showView(\"listView\")'>&larr; Choose Another Network</button>"
        "</div>"

        // View 6: Success View
        "<div id='okView' class='hide status-box'>"
        "<div class='ok-ico'>&#10004;</div>"
        "<div class='st-title' style='color:#00e676'>Goldhorn DSP Verified!</div>"
        "<p id='okMsg' class='st-msg'>Saved to Arq-Pro. You can close this window.</p>"
        "</div>"
        "</div>"

        "<script>"
        "let scanTimer=null, statusTimer=null, lastMode='pass';"
        "const views=['listView','passView','manualView','loadView','errView','okView'];"
        "function showView(id){"
        "  views.forEach(v=>document.getElementById(v).classList.toggle('hide',v!==id));"
        "  document.getElementById('stepsBox').classList.toggle('hide',id==='loadView'||id==='okView');"
        "  if(id==='listView') loadNets(false);"
        "}"
        "function sigStr(r){return r>-55?'&#9679;&#9679;&#9679;':(r>-72?'&#9679;&#9679;&#9675;':'&#9679;&#9675;&#9675;');}"
        "function esc(s){return s.replace(/[&<>\"']/g,c=>({'&':'&amp;','<':'&lt;','>':'&gt;','\"':'&quot;',\"'\":'&#39;'}[c]));}"
        "function render(nets,scanning){"
        "  document.getElementById('scanSpin').classList.toggle('hide',!scanning);"
        "  document.getElementById('scanStatus').textContent=scanning?'Scanning nearby Wi-Fi...':'Nearby Wi-Fi Networks';"
        "  const box=document.getElementById('netList');"
        "  if(!nets||nets.length===0){"
        "    box.innerHTML='<div class=\"empty\">'+(scanning?'Scanning for 2.4 GHz networks...':'No 2.4 GHz networks found yet. Tap Refresh or enter manually.')+'</div>';"
        "    return;"
        "  }"
        "  box.innerHTML=nets.map(n=>{"
        "    const gh=n.s.indexOf('GH-')===0;"
        "    return '<button type=\"button\" class=\"net'+(gh?' gh':'')+'\" data-s=\"'+esc(n.s)+'\" data-o=\"'+(n.o?'1':'0')+'\" onclick=\"pickNet(this)\">'"
        "      +'<span class=\"net-l\"><span class=\"net-name\">'+esc(n.s)+'</span>'+(gh?'<span class=\"badge\">DSP</span>':'')+'</span>'"
        "      +'<span class=\"meta\">'+(n.o?'Open':'&#128274;')+' '+sigStr(n.r)+'</span></button>';"
        "  }).join('');"
        "}"
        "function loadNets(force){"
        "  if(document.getElementById('listView').classList.contains('hide'))return;"
        "  if(force) document.getElementById('scanSpin').classList.remove('hide');"
        "  fetch('/scan'+(force?'?refresh=1':'')).then(r=>r.json()).then(d=>{"
        "    render(d.nets,d.scanning);"
        "    if(d.scanning){clearTimeout(scanTimer);scanTimer=setTimeout(()=>loadNets(false),1500);}"
        "  }).catch(()=>{});"
        "}"
        "function pickNet(el){"
        "  const s=el.dataset.s, isOpen=(el.dataset.o==='1');"
        "  document.getElementById('pickedName').textContent=s;"
        "  document.getElementById('pickedSsid').value=s;"
        "  const pw=document.getElementById('pickedPass');"
        "  pw.value=''; pw.required=!isOpen;"
        "  pw.placeholder=isOpen?'No password required (optional)':'Enter Wi-Fi password';"
        "  lastMode='pass'; showView('passView'); setTimeout(()=>pw.focus(),100);"
        "}"
        "function openManual(){"
        "  lastMode='manual'; showView('manualView'); setTimeout(()=>document.getElementById('manSsid').focus(),100);"
        "}"
        "function retryLast(){"
        "  showView(lastMode==='manual'?'manualView':'passView');"
        "}"
        "function togglePw(id,btn){"
        "  const el=document.getElementById(id), show=(el.type==='password');"
        "  el.type=show?'text':'password'; btn.textContent=show?'Hide':'Show';"
        "}"
        "function submitWifi(ev,ssidId,passId,mode){"
        "  ev.preventDefault(); lastMode=mode;"
        "  const ssid=document.getElementById(ssidId).value.trim();"
        "  const pass=document.getElementById(passId).value;"
        "  if(!ssid)return false;"
        "  document.getElementById('loadTitle').textContent='Connecting to '+ssid+'...';"
        "  document.getElementById('loadMsg').textContent='Step 1 of 2: Joining Wi-Fi network...';"
        "  showView('loadView');"
        "  const body='ssid='+encodeURIComponent(ssid)+'&pass='+encodeURIComponent(pass);"
        "  fetch('/save',{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body})"
        "    .then(r=>r.json()).then(d=>{"
        "      if(!d.ok){showErr('Invalid Input',d.error||'Check your Wi-Fi details.');return;}"
        "      pollStatus();"
        "    }).catch(()=>{pollStatus();});"
        "  return false;"
        "}"
        "function showErr(t,m){"
        "  clearTimeout(statusTimer);"
        "  document.getElementById('errTitle').textContent=t;"
        "  document.getElementById('errMsg').textContent=m;"
        "  showView('errView');"
        "}"
        "function pollStatus(){"
        "  clearTimeout(statusTimer);"
        "  fetch('/status').then(r=>r.json()).then(d=>{"
        "    if(d.state==='wifi'){"
        "      document.getElementById('loadTitle').textContent='Connecting to '+d.ssid+'...';"
        "      document.getElementById('loadMsg').textContent='Step 1 of 2: Joining Wi-Fi network...';"
        "      statusTimer=setTimeout(pollStatus,600);"
        "    }else if(d.state==='dsp'){"
        "      document.getElementById('loadTitle').textContent='Verifying Goldhorn DSP...';"
        "      document.getElementById('loadMsg').textContent='Step 2 of 2: Checking for Goldhorn DSP on '+d.ssid+'...';"
        "      statusTimer=setTimeout(pollStatus,500);"
        "    }else if(d.state==='ok'){"
        "      document.getElementById('okMsg').innerHTML='Connected to <b>'+esc(d.ssid)+'</b> and saved to Arq-Pro.<br>You can close this window.';"
        "      showView('okView');"
        "    }else if(d.state==='fail'){"
        "      showErr(d.title||'Connection Failed',d.detail||'Could not verify Goldhorn DSP.');"
        "    }else{"
        "      statusTimer=setTimeout(pollStatus,600);"
        "    }"
        "  }).catch(()=>{statusTimer=setTimeout(pollStatus,800);});"
        "}"
        "loadNets(true);"
        "</script></body></html>"
    );
    return html;
}

void WifiSetupPortal::handleRoot() {
    addSecurityHeaders(server_);
    server_.send(200, "text/html", buildPortalHtml());
}

void WifiSetupPortal::handleUpdatePage() {
    addSecurityHeaders(server_);
    server_.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server_.send(200, "text/html", "");
    server_.sendContent_P(PSTR(
        "<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>Arq-Pro Firmware Update</title>"
        "<style>"
        "*{box-sizing:border-box}"
        "body{margin:0;background:#08090c;color:#f3f4f6;font-family:-apple-system,BlinkMacSystemFont,'Segoe UI',sans-serif;padding:18px;}"
        ".card{max-width:420px;margin:0 auto;background:#12141a;border:1px solid #262933;border-radius:18px;padding:22px;}"
        "h1{margin:0 0 6px;font-size:21px;letter-spacing:.5px;} .red{color:#ff141e;}"
        ".desc{margin:0 0 14px;color:#cbd5e1;font-size:13.5px;line-height:1.45;}"
        ".meta{background:#0c0e13;border:1px solid #20242e;border-radius:12px;padding:12px 14px;margin:0 0 18px;display:flex;justify-content:space-between;align-items:center;font-size:13px;}"
        ".meta span{color:#9ca3af;} .meta b{color:#fff;font-size:14px;}"
        ".drop{display:block;border:1.5px dashed #323846;border-radius:14px;padding:22px 14px;text-align:center;background:#0c0e13;cursor:pointer;margin-bottom:14px;}"
        ".drop.ready{border-color:#ff141e;background:#1d0f13;}"
        ".drop-ico{font-size:28px;margin-bottom:6px;color:#ff141e;}"
        ".drop-txt{font-size:14px;color:#e5e7eb;font-weight:600;word-break:break-all;}"
        ".drop-sub{font-size:12px;color:#9ca3af;margin-top:4px;}"
        "input[type=file]{display:none;}"
        ".btn{width:100%;padding:14px;border-radius:12px;font-size:15px;font-weight:600;cursor:pointer;border:none;}"
        ".btn-red{background:#ff141e;color:#fff;} .btn-red:disabled{background:#3a181c;color:#888;cursor:not-allowed;}"
        ".btn-ghost{background:#181b22;color:#e5e7eb;border:1px solid #2e3342;margin-top:10px;}"
        ".bar-wrap{width:100%;height:12px;background:#1a1e28;border-radius:99px;overflow:hidden;margin:16px 0 10px;}"
        ".bar{height:100%;width:0%;background:#ff141e;transition:width .15s linear;}"
        ".pct{font-size:34px;font-weight:700;text-align:center;color:#fff;margin:8px 0 4px;}"
        ".warn{font-size:12.5px;color:#ffa726;text-align:center;margin:0 0 6px;}"
        ".status-box{text-align:center;padding:12px 6px;}"
        ".ok-ico{font-size:42px;color:#00e676;margin-bottom:8px;}"
        ".err-box{background:#241013;border:1px solid #ff141e;border-radius:14px;padding:14px;text-align:center;margin-bottom:12px;}"
        ".err-title{font-size:15px;font-weight:700;color:#ff4d55;margin:0 0 5px;}"
        ".err-msg{font-size:13px;color:#e5e7eb;margin:0;}"
        ".hide{display:none!important;}"
        "</style></head><body><div class='card'>"
        "<h1>Arq-<span class='red'>Pro</span> Firmware Update</h1>"
        "<p class='desc'>Upload a signed <b>.bin</b> firmware image to update your controller over Wi-Fi.</p>"
        "<div class='meta'><span>Current Version</span><b>v"
    ));
    server_.sendContent(APP_VERSION);
    server_.sendContent_P(PSTR(
        "</b></div>"
        "<div id='pickView'>"
        "<label class='drop' id='dropZone' for='fwFile'>"
        "<div class='drop-ico'>&#8679;</div>"
        "<div class='drop-txt' id='fileName'>Tap to choose firmware (.bin)</div>"
        "<div class='drop-sub' id='fileMeta'>Firmware</div>"
        "</label>"
        "<input id='fwFile' type='file' accept='.bin,application/octet-stream' onchange='onPick(this)'>"
        "<button id='upBtn' class='btn btn-red' type='button' disabled onclick='startUpload()'>Install Firmware</button>"
        "</div>"
        "<div id='progView' class='hide status-box'>"
        "<div class='pct' id='pctTxt'>0%</div>"
        "<div class='bar-wrap'><div class='bar' id='barFill'></div></div>"
        "<p class='warn'>Do not power off your Arq-Pro while updating.</p>"
        "</div>"
        "<div id='okView' class='hide status-box'>"
        "<div class='ok-ico'>&#10004;</div>"
        "<div style='font-size:18px;font-weight:700;color:#00e676;margin-bottom:6px'>Update Complete!</div>"
        "<p class='desc' style='margin:0'>Arq-Pro is rebooting into the new firmware. You can close this window.</p>"
        "</div>"
        "<div id='errView' class='hide'>"
        "<div class='err-box'>"
        "<div class='err-title'>Update Failed</div>"
        "<p class='err-msg' id='errMsg'>Could not flash firmware.</p>"
        "</div>"
        "<button class='btn btn-ghost' type='button' onclick='resetUi()'>Try Another File</button>"
        "</div>"
        "</div><script>"
        "let picked=null;"
        "function show(id){['pickView','progView','okView','errView'].forEach(v=>document.getElementById(v).classList.toggle('hide',v!==id));}"
        "function onPick(inp){"
        "  picked=inp.files&&inp.files[0]?inp.files[0]:null;"
        "  const dz=document.getElementById('dropZone');"
        "  if(!picked){dz.classList.remove('ready');document.getElementById('upBtn').disabled=true;return;}"
        "  dz.classList.add('ready');"
        "  document.getElementById('fileName').textContent=picked.name;"
        "  document.getElementById('fileMeta').textContent=(picked.size/1024).toFixed(1)+' KB';"
        "  document.getElementById('upBtn').disabled=false;"
        "}"
        "function resetUi(){picked=null;document.getElementById('fwFile').value='';"
        "  document.getElementById('dropZone').classList.remove('ready');"
        "  document.getElementById('fileName').textContent='Tap to choose firmware (.bin)';"
        "  document.getElementById('fileMeta').textContent='Firmware';"
        "  document.getElementById('upBtn').disabled=true;show('pickView');}"
        "function showErr(m){document.getElementById('errMsg').textContent=m||'Flash failed.';show('errView');}"
        "function startUpload(){"
        "  if(!picked)return;"
        "  if(!picked.name.toLowerCase().endsWith('.bin')){showErr('Please select a .bin firmware file.');return;}"
        "  document.getElementById('pctTxt').textContent='0%';"
        "  document.getElementById('barFill').style.width='0%';"
        "  show('progView');"
        "  const fd=new FormData(); fd.append('firmware',picked,picked.name);"
        "  const xhr=new XMLHttpRequest();"
        "  xhr.open('POST','/update?size='+picked.size,true);"
        "  xhr.upload.onprogress=e=>{"
        "    if(e.lengthComputable&&e.total>0){"
        "      const p=Math.min(99,Math.round(e.loaded*100/e.total));"
        "      document.getElementById('pctTxt').textContent=p+'%';"
        "      document.getElementById('barFill').style.width=p+'%';"
        "    }"
        "  };"
        "  xhr.onload=()=>{"
        "    try{const d=JSON.parse(xhr.responseText);"
        "      if(xhr.status===200&&d.ok){document.getElementById('pctTxt').textContent='100%';document.getElementById('barFill').style.width='100%';show('okView');return;}"
        "      showErr(d.error||'Invalid firmware image.');"
        "    }catch(_){showErr(xhr.status===200?'Update Complete':'Upload failed (HTTP '+xhr.status+')');}"
        "  };"
        "  xhr.onerror=()=>showErr('Connection lost during upload.');"
        "  xhr.send(fd);"
        "}"
        "</script></body></html>"
    ));
    server_.sendContent("");
}

void WifiSetupPortal::handleUpdateUpload() {
    HTTPUpload& upload = server_.upload();
    const uint32_t now = millis();

    auto notify = [this](bool force, uint32_t nowMs) {
        if (!otaProgressCb_) return;
        if (force || otaStatus_.percent != otaLastNotifiedPct_ ||
            static_cast<uint32_t>(nowMs - otaLastNotifyMs_) >= 100) {
            otaLastNotifiedPct_ = otaStatus_.percent;
            otaLastNotifyMs_ = nowMs;
            otaProgressCb_(otaStatus_);
        }
    };

    if (upload.status == UPLOAD_FILE_START) {
        otaStatus_ = OtaStatus{};
        otaStatus_.state = OtaUiState::Uploading;
        otaStatus_.total = static_cast<uint32_t>(std::max<long>(0L, server_.arg("size").toInt()));
        otaAborted_ = false;
        otaFirstChunkChecked_ = false;
        otaLastNotifiedPct_ = 255;
        otaLastNotifyMs_ = now;
        otaSuccessAtMs_ = 0;

        const String fname = upload.filename;
        bool endsWithBin = false;
        if (fname.length() >= 4) {
            String ext = fname.substring(fname.length() - 4);
            ext.toLowerCase();
            endsWithBin = (ext == ".bin");
        }
        if (!endsWithBin) {
            otaAborted_ = true;
            otaStatus_.state = OtaUiState::Failed;
            otaStatus_.error = "Select a .bin file";
            NetLog::logf("OTA", "Rejected non-.bin upload: '%s'", fname.c_str());
            notify(true, now);
            return;
        }

        const size_t expected = (otaStatus_.total > 0) ? otaStatus_.total : UPDATE_SIZE_UNKNOWN;
        if (!Update.begin(expected, U_FLASH)) {
            otaAborted_ = true;
            otaStatus_.state = OtaUiState::Failed;
            otaStatus_.error = "Insufficient flash";
            NetLog::logf("OTA", "Update.begin failed: %s", Update.errorString());
            notify(true, now);
            return;
        }
        NetLog::logf("OTA", "Receiving '%s' (%u B)", fname.c_str(), static_cast<unsigned>(otaStatus_.total));
        notify(true, now);
    } else if (upload.status == UPLOAD_FILE_WRITE) {
        if (otaAborted_) return;

        if (!otaFirstChunkChecked_ && upload.currentSize > 0) {
            otaFirstChunkChecked_ = true;
            // ESP32 app image header always begins with magic byte 0xE9
            if (upload.buf[0] != 0xE9) {
                Update.abort();
                otaAborted_ = true;
                otaStatus_.state = OtaUiState::Failed;
                otaStatus_.error = "Not a valid Firmware.";
                NetLog::logf("OTA", "Rejected bad image magic: 0x%02X", upload.buf[0]);
                notify(true, now);
                return;
            }
        }

        const size_t written = Update.write(upload.buf, upload.currentSize);
        if (written != upload.currentSize) {
            Update.abort();
            otaAborted_ = true;
            otaStatus_.state = OtaUiState::Failed;
            otaStatus_.error = "Flash write failed";
            NetLog::logf("OTA", "Update.write failed: %s", Update.errorString());
            notify(true, now);
            return;
        }

        otaStatus_.written += static_cast<uint32_t>(written);
        if (otaStatus_.total > 0) {
            const uint32_t pct = (static_cast<uint64_t>(otaStatus_.written) * 100ULL) / otaStatus_.total;
            otaStatus_.percent = static_cast<uint8_t>(std::min<uint32_t>(99, pct));
        } else {
            // Unknown total size fallback: ramp smoothly toward 95%
            otaStatus_.percent = static_cast<uint8_t>(std::min<uint32_t>(95, otaStatus_.written / 20480u));
        }
        notify(false, now);
    } else if (upload.status == UPLOAD_FILE_END) {
        if (!otaAborted_) {
            if (otaStatus_.written == 0) {
                Update.abort();
                otaStatus_.state = OtaUiState::Failed;
                otaStatus_.error = "Empty firmware file";
            } else if (Update.end(true)) {
                otaStatus_.state = OtaUiState::Success;
                otaStatus_.percent = 100;
                otaSuccessAtMs_ = now;
                NetLog::logf("OTA", "Update complete (%u B) — rebooting",
                             static_cast<unsigned>(otaStatus_.written));
                NetLog::flushNow();
            } else {
                otaStatus_.state = OtaUiState::Failed;
                otaStatus_.error = "Verification failed";
                NetLog::logf("OTA", "Update.end failed: %s", Update.errorString());
            }
            notify(true, now);
        }
    } else if (upload.status == UPLOAD_FILE_ABORTED) {
        if (!otaAborted_) {
            Update.abort();
            otaAborted_ = true;
            otaStatus_.state = OtaUiState::Failed;
            otaStatus_.error = "Upload interrupted";
            NetLog::logLine("OTA", "Upload aborted by client");
            notify(true, now);
        }
    }
}

void WifiSetupPortal::handleUpdateComplete() {
    addSecurityHeaders(server_);
    if (otaStatus_.state == OtaUiState::Success) {
        server_.send(200, "application/json", "{\"ok\":true}");
    } else {
        const String err = otaStatus_.error.empty() ? "Flash failed" : jsonEscape(otaStatus_.error);
        server_.send(400, "application/json", "{\"ok\":false,\"error\":\"" + err + "\"}");
    }
}

void WifiSetupPortal::handleLogsPage() {
    addSecurityHeaders(server_);
    server_.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server_.send(200, "text/html", "");
    server_.sendContent_P(PSTR(
        "<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>Arq-Pro Wi-Fi Logs</title>"
        "<style>"
        "body{margin:0;background:#08090c;color:#f3f4f6;font-family:-apple-system,sans-serif;padding:16px;}"
        ".bar{display:flex;gap:8px;flex-wrap:wrap;margin-bottom:12px;}"
        ".btn{padding:10px 14px;border-radius:10px;border:1px solid #303645;background:#181b22;color:#fff;font-size:14px;font-weight:600;text-decoration:none;cursor:pointer;}"
        ".btn.red{background:#ff141e;border-color:#ff141e;}"
        "pre{background:#0f1117;border:1px solid #262933;border-radius:12px;padding:12px;font-size:11px;line-height:1.45;overflow-x:auto;white-space:pre-wrap;word-break:break-word;max-height:70vh;overflow-y:auto;color:#d1d5db;}"
        "</style></head><body>"
        "<div class='bar'>"
        "<a class='btn' href='/'>&larr; Wi-Fi Setup</a>"
        "<button class='btn red' id='cpBtn' onclick='copyLogs()'>Copy Logs</button>"
        "<a class='btn' href='/logs.txt' download='arq_pro_wifi.log'>Download .txt</a>"
        "<form method='POST' action='/logs/clear' style='margin:0'><button class='btn' type='submit'>Clear</button></form>"
        "</div>"
        "<pre id='logbox'>"
    ));

    const String raw = NetLog::readAll();
    constexpr size_t kChunk = 1024;
    for (size_t off = 0; off < raw.length(); off += kChunk) {
        const size_t n = std::min(kChunk, raw.length() - off);
        server_.sendContent(htmlEscape(raw.c_str() + off, n));
    }

    server_.sendContent_P(PSTR(
        "</pre><script>"
        "const lb=document.getElementById('logbox'); lb.scrollTop=lb.scrollHeight;"
        "function copyLogs(){"
        "  const txt=lb.innerText;"
        "  if(navigator.clipboard){navigator.clipboard.writeText(txt).then(()=>{document.getElementById('cpBtn').innerText='Copied!';});}"
        "  else{const ta=document.createElement('textarea');ta.value=txt;document.body.appendChild(ta);ta.select();document.execCommand('copy');ta.remove();document.getElementById('cpBtn').innerText='Copied!';}"
        "}"
        "</script></body></html>"
    ));
    server_.sendContent("");
}

void WifiSetupPortal::handleLogsRaw() {
    addSecurityHeaders(server_);
    server_.send(200, "text/plain", NetLog::readAll());
}

void WifiSetupPortal::handleLogsClear() {
    addSecurityHeaders(server_);
    NetLog::clear();
    server_.sendHeader("Location", "/logs");
    server_.send(303, "text/plain", "Cleared");
}

}  // namespace goldhorn
