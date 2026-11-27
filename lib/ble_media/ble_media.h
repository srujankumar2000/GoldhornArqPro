#pragma once

#include <Arduino.h>
#include <functional>
#include <string>
#include <vector>
#include "ble_peer_store.h"
#include "controller_state.h"

namespace goldhorn {

class BleMediaController {
public:
    static constexpr const char* kDeviceName      = "Goldhorn Arq Pro";
    static constexpr const char* kMetaServiceUuid = "A4C10001-7B2E-4D1A-9F3C-6E8B2D4A0001";
    static constexpr const char* kMetaCharUuid    = "A4C10002-7B2E-4D1A-9F3C-6E8B2D4A0001";
    static constexpr uint32_t kPairingTimeoutMs   = 60000;

    using ConnectionCallback = std::function<void(bool connected)>;
    using MetadataCallback   = std::function<void(const std::string& payload)>;
    using PeersCallback      = std::function<void(const std::vector<BlePeerInfo>& peers)>;
    using TargetCallback     = std::function<void(const std::string& addr)>;

    void begin(bool enabled = true, const std::string& preferredAddr = "");
    void loop();

    // Pause advertising while Wi-Fi Setup SoftAP portal is live to avoid 2.4 GHz contention
    void pauseForPortal();
    void resumeAfterPortal();

    // Explicit Bluetooth page controls (Arq Pro chooses which single device is allowed to connect)
    void setEnabled(bool enabled);
    void startPairing();                          // Disconnect current peer & open discoverable pairing for 60s
    void stopPairing();                           // Exit pairing mode
    void disconnectPeer();                        // Disconnect active peer and pause auto-reconnect
    void connectDevice(const std::string& addr);  // Select & connect strictly to this saved peer
    void forgetDevice(const std::string& addr);   // Forget specific bonded device (or all if empty)
    void forgetAll();

    // Non-blocking BLE HID Consumer Control commands (Play/Pause, Next, Prev)
    bool sendPlayPause();
    bool sendNext();
    bool sendPrev();

    void onConnectionChanged(ConnectionCallback cb) { onConnChanged_ = std::move(cb); }
    void onMetadataReceived(MetadataCallback cb) { onMetaReceived_ = std::move(cb); }
    void onPeersChanged(PeersCallback cb) { onPeersChanged_ = std::move(cb); }
    void onTargetChanged(TargetCallback cb) { onTargetChanged_ = std::move(cb); }

    bool isStarted() const { return started_; }
    bool isEnabled() const { return enabled_; }
    bool isConnected() const;
    bool isPairing() const { return pairingMode_; }
    int bondedCount() const { return started_ ? cachedBondCount_ : 0; }
    const std::string& targetPeerAddr() const { return targetAddr_; }
    std::vector<BlePeerInfo> snapshotPeers() const;

private:
    bool sendConsumerBit(uint8_t mask);
    void disconnectActiveLink();
    void setTargetPeer(const std::string& addr, bool notifyStore);
    bool isAddressBonded(const std::string& addr) const;
    std::string currentPeerIdentityAddr() const;
    void refreshBondCount();
    void updateAdvertisingState();
    void notifyPeersChanged();

    bool started_ = false;
    bool enabled_ = true;
    bool pausedForPortal_ = false;
    bool pairingMode_ = false;
    bool manuallyDisconnected_ = false;
    bool syncTargetFromLiveId_ = false;
    uint32_t pairingStartedMs_ = 0;
    uint32_t lastIdentityCheckMs_ = 0;
    uint32_t identitySyncDeadlineMs_ = 0;
    uint32_t lastBondPollMs_ = 0;
    bool lastNotifiedConn_ = false;
    int cachedBondCount_ = 0;
    std::string targetAddr_;
    BlePeerNameStore peerNames_{};

    bool nameReadPending_ = false;
    uint32_t nameReadAtMs_ = 0;
    uint8_t nameReadRetries_ = 0;

    bool keyReleasePending_ = false;
    uint32_t keyReleaseAtMs_ = 0;

    ConnectionCallback onConnChanged_;
    MetadataCallback onMetaReceived_;
    PeersCallback onPeersChanged_;
    TargetCallback onTargetChanged_;
};

}  // namespace goldhorn
