#include "wifi_portal.h"

#include <WiFi.h>
#include <algorithm>
#include "net_log.h"

namespace goldhorn {

namespace {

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

String htmlEscape(const std::string& in) {
    return htmlEscape(in.data(), in.size());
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

void WifiSetupPortal::start(const WifiCredentials& current) {
    if (active_) return;

    current_ = current;
    savedReady_ = false;
    active_ = true;

    Serial.println("[PORTAL] Starting iPhone QR Wi-Fi Setup Captive Portal...");
    WiFi.disconnect(false);
    WiFi.mode(WIFI_AP_STA);
    scanNearbyNetworks();

    const IPAddress apIp(192, 168, 4, 1);
    const IPAddress mask(255, 255, 255, 0);
    WiFi.softAPConfig(apIp, apIp, mask);
    WiFi.softAP(kSetupApSsid);  // Open AP so iPhone QR scan joins in 1 tap

    // Redirect all DNS queries to 192.168.4.1 so iOS Captive Portal pops up automatically
    dns_.start(53, "*", apIp);

    server_.on("/", HTTP_GET, [this]() { handleRoot(); });
    server_.on("/save", HTTP_POST, [this]() { handleSave(); });
    server_.on("/logs", HTTP_GET, [this]() { handleLogsPage(); });
    server_.on("/logs.txt", HTTP_GET, [this]() { handleLogsRaw(); });
    server_.on("/logs/clear", HTTP_POST, [this]() { handleLogsClear(); });
    // Common iOS / Android captive portal probe endpoints
    server_.on("/hotspot-detect.html", HTTP_GET, [this]() { handleRoot(); });
    server_.on("/library/test/success.html", HTTP_GET, [this]() { handleRoot(); });
    server_.on("/generate_204", HTTP_GET, [this]() { handleRoot(); });
    server_.onNotFound([this]() { handleRoot(); });
    server_.begin();

    Serial.printf("[PORTAL] AP '%s' live at http://192.168.4.1\n", kSetupApSsid);
}

void WifiSetupPortal::stop() {
    if (!active_) return;
    active_ = false;

    server_.stop();
    dns_.stop();
    WiFi.softAPdisconnect(true);
    WiFi.mode(WIFI_STA);
    scannedSsids_.clear();
    scannedSsids_.shrink_to_fit();
    Serial.println("[PORTAL] Stopped setup portal, returning to Wi-Fi STA");
}

void WifiSetupPortal::loop() {
    if (!active_) return;
    dns_.processNextRequest();
    server_.handleClient();
}

WifiCredentials WifiSetupPortal::consumeSavedCredentials() {
    savedReady_ = false;
    return saved_;
}

int WifiSetupPortal::connectedClients() const {
    return active_ ? static_cast<int>(WiFi.softAPgetStationNum()) : 0;
}

void WifiSetupPortal::scanNearbyNetworks() {
    scannedSsids_.clear();
    const int n = WiFi.scanNetworks(false /* sync quick scan */, false /* show hidden */);
    for (int i = 0; i < n && i < 12; ++i) {
        const String s = WiFi.SSID(i);
        if (s.length() == 0 || s.length() > 32 || hasControlChars(s)) continue;
        std::string ss(s.c_str());
        if (std::find(scannedSsids_.begin(), scannedSsids_.end(), ss) == scannedSsids_.end()) {
            scannedSsids_.push_back(ss);
        }
    }
    WiFi.scanDelete();

    // Put any Goldhorn APs ("GH-...") right at the top for 1-tap selection
    std::stable_sort(scannedSsids_.begin(), scannedSsids_.end(),
        [](const std::string& a, const std::string& b) {
            const bool aGh = (a.rfind("GH-", 0) == 0);
            const bool bGh = (b.rfind("GH-", 0) == 0);
            return aGh && !bGh;
        });
}

String WifiSetupPortal::buildPortalHtml() const {
    String chips;
    chips.reserve(scannedSsids_.size() * 96);
    for (const auto& s : scannedSsids_) {
        const String esc = htmlEscape(s);
        const bool isGh = (s.rfind("GH-", 0) == 0);
        // Safe data-ssid attribute prevents JS injection from malicious nearby AP SSIDs!
        chips += "<button type='button' class='chip";
        if (isGh) chips += " gh";
        chips += "' data-ssid='";
        chips += esc;
        chips += "' onclick='pick(this.dataset.ssid)'>";
        chips += esc;
        chips += "</button>";
    }
    if (chips.length() == 0) {
        chips = "<span style='color:#777;font-size:13px'>No nearby 2.4 GHz APs found — type SSID below</span>";
    }

    String html;
    html.reserve(2200 + chips.length());
    html += F(
        "<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>Goldhorn ARQ PRO Wi-Fi</title>"
        "<style>"
        "body{margin:0;background:#08090c;color:#f3f4f6;font-family:-apple-system,BlinkMacSystemFont,sans-serif;padding:20px;}"
        ".card{max-width:400px;margin:0 auto;background:#12141a;border:1px solid #262933;border-radius:16px;padding:22px;}"
        "h1{margin:0 0 4px;font-size:20px;letter-spacing:1px;} .red{color:#ff141e;}"
        "p{margin:0 0 18px;color:#9ca3af;font-size:13px;}"
        "label{display:block;font-size:12px;color:#9ca3af;margin:14px 0 6px;text-transform:uppercase;letter-spacing:1px;}"
        "input{width:100%;box-sizing:border-box;padding:12px 14px;border-radius:10px;border:1px solid #2d313d;background:#090b0f;color:#fff;font-size:16px;}"
        "input:focus{outline:none;border-color:#ff141e;}"
        ".chips{display:flex;flex-wrap:wrap;gap:8px;margin-bottom:8px;}"
        ".chip{background:#1b1f29;color:#e5e7eb;border:1px solid #303645;border-radius:999px;padding:7px 12px;font-size:13px;cursor:pointer;}"
        ".chip.gh{border-color:#ff141e;color:#fff;background:#2a1216;font-weight:600;}"
        ".save{width:100%;margin-top:20px;padding:14px;border:none;border-radius:12px;background:#ff141e;color:#fff;font-size:16px;font-weight:700;letter-spacing:1px;cursor:pointer;}"
        "</style></head><body><div class='card'>"
        "<h1>GOLDHORN ARQ <span class='red'>PRO</span></h1>"
        "<p>Tap your Goldhorn DSP Wi-Fi below or enter details manually.</p>"
        "<label>Nearby 2.4 GHz Networks</label><div class='chips'>"
    );
    html += chips;
    html += F("</div><form method='POST' action='/save'><label>Wi-Fi SSID</label><input id='ssid' name='ssid' maxlength='32' required value='");
    html += htmlEscape(current_.ssid);
    // Never echo stored Wi-Fi password back in plaintext over open setup AP!
    html += F("'><label>Wi-Fi Password</label><input name='pass' type='password' maxlength='63' autocomplete='off' placeholder='");
    html += current_.password.empty() ? F("Enter Wi-Fi password") : F("Leave blank to keep saved password");
    html += F("'><label>Goldhorn DSP IP</label><input name='ip' maxlength='15' value='");
    html += htmlEscape(current_.hostIp);
    html += F(
        "'><button class='save' type='submit'>SAVE &amp; CONNECT</button></form>"
        "<a href='/logs' style='display:block;text-align:center;margin-top:14px;padding:12px;border-radius:10px;border:1px solid #303645;background:#181b22;color:#e5e7eb;text-decoration:none;font-size:14px;font-weight:600;'>"
        "VIEW / COPY WIFI DEBUG LOGS</a>"
        "</div>"
        "<script>function pick(s){document.getElementById('ssid').value=s;}</script>"
        "</body></html>"
    );
    return html;
}

void WifiSetupPortal::handleRoot() {
    addSecurityHeaders(server_);
    server_.send(200, "text/html", buildPortalHtml());
}

void WifiSetupPortal::handleLogsPage() {
    addSecurityHeaders(server_);
    // Stream HTML in chunks to avoid huge 100KB+ RAM spikes on ESP32-S3!
    server_.setContentLength(CONTENT_LENGTH_UNKNOWN);
    server_.send(200, "text/html", "");
    server_.sendContent_P(PSTR(
        "<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>ARQ PRO Wi-Fi Logs</title>"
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

void WifiSetupPortal::handleSave() {
    addSecurityHeaders(server_);

    String ssid = server_.arg("ssid");
    ssid.trim();
    const String pass = server_.arg("pass");
    String ip = server_.arg("ip");
    ip.trim();
    if (ip.length() == 0) ip = "192.168.8.1";

    if (ssid.length() == 0 || ssid.length() > 32 || hasControlChars(ssid)) {
        server_.send(400, "text/plain", "Invalid SSID (must be 1-32 printable characters)");
        return;
    }
    if (pass.length() > 63 || hasControlChars(pass)) {
        server_.send(400, "text/plain", "Invalid Wi-Fi password (max 63 printable characters)");
        return;
    }
    IPAddress parsedIp;
    if (!parsedIp.fromString(ip)) {
        server_.send(400, "text/plain", "Invalid IPv4 address (e.g. 192.168.8.1)");
        return;
    }

    saved_.ssid = ssid.c_str();
    // If user left password blank, preserve existing saved password
    if (pass.length() == 0 && !current_.password.empty()) {
        saved_.password = current_.password;
    } else {
        saved_.password = pass.c_str();
    }
    saved_.hostIp = parsedIp.toString().c_str();
    savedReady_ = true;

    const String resp =
        "<!DOCTYPE html><html><head><meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<style>body{background:#08090c;color:#fff;font-family:-apple-system,sans-serif;text-align:center;padding:48px 20px;}"
        "h2{color:#00e676;} p{color:#9ca3af;}</style></head><body>"
        "<h2>Saved to Goldhorn ARQ PRO!</h2>"
        "<p>Connecting to <b>" + htmlEscape(saved_.ssid) + "</b> (" + htmlEscape(saved_.hostIp) + ").<br>You can close this page.</p>"
        "</body></html>";
    server_.send(200, "text/html", resp);
}

}  // namespace goldhorn
