#include "ble_media.h"

#include <NimBLEDevice.h>
#include <NimBLEHIDDevice.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <algorithm>
#include "net_log.h"

namespace goldhorn {

namespace {

constexpr uint8_t kBitPlayPause = 0x01;  // HID Usage 0xCD (Play/Pause)
constexpr uint8_t kBitNextTrack = 0x02;  // HID Usage 0xB5 (Scan Next Track)
constexpr uint8_t kBitPrevTrack = 0x04;  // HID Usage 0xB6 (Scan Previous Track)
constexpr uint32_t kKeyPulseMs  = 22;
constexpr uint32_t kBondPollIntervalMs = 2000;
constexpr uint32_t kIdentitySyncIntervalMs = 250;
constexpr uint32_t kIdentitySyncWindowMs = 6000;
constexpr uint32_t kUnauthLinkTimeoutMs = 15000;

const uint8_t kConsumerHidReportMap[] = {
    0x05, 0x0C,  // Usage Page (Consumer)
    0x09, 0x01,  // Usage (Consumer Control)
    0xA1, 0x01,  // Collection (Application)
    0x85, 0x01,  //   Report ID (1)
    0x15, 0x00,  //   Logical Minimum (0)
    0x25, 0x01,  //   Logical Maximum (1)
    0x75, 0x01,  //   Report Size (1)
    0x95, 0x03,  //   Report Count (3)
    0x09, 0xCD,  //   Usage (Play/Pause)
    0x09, 0xB5,  //   Usage (Scan Next Track)
    0x09, 0xB6,  //   Usage (Scan Previous Track)
    0x81, 0x02,  //   Input (Data, Var, Abs)
    0x75, 0x05,  //   Report Size (5)
    0x95, 0x01,  //   Report Count (1)
    0x81, 0x01,  //   Input (Const, Array, Abs)
    0xC0,        // End Collection
};

NimBLEServer* gServer = nullptr;
NimBLEHIDDevice* gHid = nullptr;
NimBLECharacteristic* gInputReport = nullptr;

volatile bool gBleConnected = false;
volatile bool gHasPendingConn = false;
volatile uint32_t gPendingConnAtMs = 0;
volatile bool gAdvUpdatePending = false;
volatile bool gPeersDirty = false;
volatile bool gPairingActive = false;
volatile bool gPairedNewDirty = false;
volatile bool gPeerNameDirty = false;
volatile bool gScheduleNameRead = false;
volatile bool gMetaDirty = false;
volatile uint16_t gConnHandle = BLE_HS_CONN_HANDLE_NONE;

SemaphoreHandle_t gStateMutex = nullptr;
std::string gActivePeerAddr;
std::string gAllowedPeerAddr;
std::string gPairedNewAddr;
std::string gPendingNameAddr;
std::string gPendingNameVal;
std::string gPendingMeta;

bool lockState(TickType_t ticks = pdMS_TO_TICKS(15)) {
    return gStateMutex && xSemaphoreTake(gStateMutex, ticks) == pdTRUE;
}

void unlockState() {
    if (gStateMutex) xSemaphoreGive(gStateMutex);
}

int onPeerNameReadCb(uint16_t conn_handle,
                     const struct ble_gatt_error* error,
                     struct ble_gatt_attr* attr,
                     void* /*arg*/) {
    if (!error) return 0;
    if (error->status == 0 && attr && attr->om) {
        const uint16_t len = OS_MBUF_PKTLEN(attr->om);
        if (len > 0) {
            char buf[33] = {};
            const uint16_t copyLen = (len > 32) ? 32 : len;
            os_mbuf_copydata(attr->om, 0, copyLen, buf);
            buf[copyLen] = '\0';

            std::string name;
            name.reserve(copyLen);
            for (uint16_t i = 0; i < copyLen; ++i) {
                const unsigned char ch = static_cast<unsigned char>(buf[i]);
                if (ch == 0) break;
                if (ch >= 0x20 && ch != 0x7F && ch != '=' && ch != '\n' && ch != '\r') {
                    name.push_back(static_cast<char>(ch));
                }
            }
            while (!name.empty() && name.back() == ' ') name.pop_back();
            while (!name.empty() && name.front() == ' ') name.erase(name.begin());

            if (!name.empty()) {
                std::string resolvedAddr;
                ble_gap_conn_desc desc{};
                if (ble_gap_conn_find(conn_handle, &desc) == 0) {
                    resolvedAddr = NimBLEAddress(desc.peer_id_addr).toString();
                }
                if (lockState()) {
                    if (resolvedAddr.empty()) resolvedAddr = gActivePeerAddr;
                    if (!resolvedAddr.empty()) {
                        gActivePeerAddr = resolvedAddr;
                        gPendingNameAddr = resolvedAddr;
                        gPendingNameVal = name;
                        gPeerNameDirty = true;
                    }
                    unlockState();
                }
                NetLog::logf("BLE", "Resolved peer GAP name: '%s' (%s)", name.c_str(), resolvedAddr.c_str());
            }
        }
    } else if (error->status != BLE_HS_EDONE) {
        NetLog::logf("BLE", "Peer GAP name read status=%u", static_cast<unsigned>(error->status));
    }
    return 0;
}

class BleServerCb : public NimBLEServerCallbacks {
    void onConnect(NimBLEServer* /*pServer*/, ble_gap_conn_desc* desc) override {
        gHasPendingConn = true;
        gPendingConnAtMs = millis();
        gAdvUpdatePending = false;
        gConnHandle = desc ? desc->conn_handle : BLE_HS_CONN_HANDLE_NONE;
        if (desc) {
            const std::string addrStr = NimBLEAddress(desc->peer_id_addr).toString();
            NetLog::logf("BLE", "Link opened addr=%s (starting security, enc=%u)",
                         addrStr.c_str(), desc->sec_state.encrypted ? 1u : 0u);
            if (!desc->sec_state.encrypted) {
                NimBLEDevice::startSecurity(desc->conn_handle);
            }
        }
    }

    void onAuthenticationComplete(ble_gap_conn_desc* desc) override {
        if (!desc) return;
        const std::string addrStr = NimBLEAddress(desc->peer_id_addr).toString();

        if (!desc->sec_state.encrypted) {
            NetLog::logf("BLE", "Auth failed (unencrypted) peer=%s -> disconnecting", addrStr.c_str());
            gHasPendingConn = false;
            gBleConnected = false;
            if (gServer) gServer->disconnect(desc->conn_handle);
            gAdvUpdatePending = true;
            gPeersDirty = true;
            return;
        }

        if (gPairingActive) {
            if (lockState()) {
                gActivePeerAddr = addrStr;
                gAllowedPeerAddr = addrStr;
                gPairedNewAddr = addrStr;
                gPairedNewDirty = true;
                unlockState();
            }
            gPairingActive = false;
            gHasPendingConn = false;
            gBleConnected = true;
            gConnHandle = desc->conn_handle;
            if (gServer) gServer->updateConnParams(desc->conn_handle, 24, 48, 0, 400);
            gScheduleNameRead = true;
            gPeersDirty = true;
            NetLog::logf("BLE", "Paired & authenticated peer=%s (bonded=%u)",
                         addrStr.c_str(), desc->sec_state.bonded ? 1u : 0u);
            return;
        }

        std::string allowed;
        if (lockState()) {
            allowed = gAllowedPeerAddr;
            unlockState();
        }
        if (allowed.empty() || addrStr != allowed) {
            NetLog::logf("BLE", "Rejected peer=%s (selected=%s)",
                         addrStr.c_str(), allowed.empty() ? "none" : allowed.c_str());
            gHasPendingConn = false;
            gBleConnected = false;
            if (gServer) gServer->disconnect(desc->conn_handle);
            gAdvUpdatePending = true;
            gPeersDirty = true;
            return;
        }

        if (lockState()) {
            gActivePeerAddr = addrStr;
            unlockState();
        }
        gHasPendingConn = false;
        gBleConnected = true;
        gConnHandle = desc->conn_handle;
        if (gServer) gServer->updateConnParams(desc->conn_handle, 24, 48, 0, 400);
        gScheduleNameRead = true;
        gPeersDirty = true;
        NetLog::logf("BLE", "Authenticated peer=%s", addrStr.c_str());
    }

    void onDisconnect(NimBLEServer* /*pServer*/, ble_gap_conn_desc* desc) override {
        const bool wasAuthed = gBleConnected;
        gBleConnected = false;
        gHasPendingConn = false;
        gConnHandle = BLE_HS_CONN_HANDLE_NONE;
        if (lockState()) {
            gActivePeerAddr.clear();
            unlockState();
        }
        gAdvUpdatePending = true;
        gPeersDirty = true;
        if (desc) {
            const std::string addrStr = NimBLEAddress(desc->peer_id_addr).toString();
            NetLog::logf("BLE", "Disconnected peer=%s (wasAuthed=%u)",
                         addrStr.c_str(), wasAuthed ? 1u : 0u);
        } else {
            NetLog::logf("BLE", "Disconnected (wasAuthed=%u)", wasAuthed ? 1u : 0u);
        }
    }
};

class BleMetaCharCb : public NimBLECharacteristicCallbacks {
    void onWrite(NimBLECharacteristic* pChr) override {
        if (!pChr) return;
        std::string val = pChr->getValue();
        if (val.size() > 160) val.resize(160);
        if (lockState()) {
            gPendingMeta = std::move(val);
            gMetaDirty = true;
            unlockState();
        }
    }
};

BleServerCb gServerCb;
BleMetaCharCb gMetaCb;

}  // namespace

void BleMediaController::begin(bool enabled, const std::string& preferredAddr) {
    if (started_) return;
    enabled_ = enabled;
    if (!gStateMutex) {
        gStateMutex = xSemaphoreCreateMutex();
    }

    NimBLEDevice::init(kDeviceName);
    NimBLEDevice::setPower(ESP_PWR_LVL_P3);
    NimBLEDevice::setSecurityAuth(true /* bonding */, false /* mitm */, true /* sc */);
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_NO_INPUT_OUTPUT);

    gServer = NimBLEDevice::createServer();
    gServer->setCallbacks(&gServerCb);
    gServer->advertiseOnDisconnect(false);

    gHid = new NimBLEHIDDevice(gServer);
    gInputReport = gHid->inputReport(1);
    gHid->manufacturer()->setValue("Goldhorn Arq Pro");
    gHid->pnp(0x02, 0x16C0, 0x05DF, 0x0100);
    gHid->hidInfo(0x00, 0x01);
    gHid->reportMap(const_cast<uint8_t*>(kConsumerHidReportMap), sizeof(kConsumerHidReportMap));
    gHid->startServices();
    gHid->setBatteryLevel(100);

    NimBLEService* metaSvc = gServer->createService(kMetaServiceUuid);
    NimBLECharacteristic* metaChr = metaSvc->createCharacteristic(
        kMetaCharUuid,
        NIMBLE_PROPERTY::WRITE | NIMBLE_PROPERTY::WRITE_NR);
    metaChr->setCallbacks(&gMetaCb);
    metaSvc->start();

    NimBLEAdvertising* adv = NimBLEDevice::getAdvertising();
    adv->setAppearance(0x0180);  // Generic Remote Control
    adv->addServiceUUID(gHid->hidService()->getUUID());
    adv->addServiceUUID(kMetaServiceUuid);
    adv->setScanResponse(true);

    started_ = true;
    pausedForPortal_ = false;
    pairingMode_ = false;
    gPairingActive = false;
    manuallyDisconnected_ = false;
    lastNotifiedConn_ = false;
    cachedBondCount_ = NimBLEDevice::getNumBonds();
    lastBondPollMs_ = millis();
    peerNames_.load();

    // Restore chosen target device (or auto-select when exactly 1 bond exists)
    if (!preferredAddr.empty() && isAddressBonded(preferredAddr)) {
        setTargetPeer(preferredAddr, false);
    } else if (cachedBondCount_ == 1) {
        setTargetPeer(NimBLEDevice::getBondedAddress(0).toString(), true);
    } else {
        setTargetPeer("", !preferredAddr.empty());
    }

    updateAdvertisingState();
    notifyPeersChanged();
    NetLog::logf("BLE", "Ready '%s' (en=%u, bonds=%d, target=%s)",
                 kDeviceName, enabled_ ? 1u : 0u, cachedBondCount_,
                 targetAddr_.empty() ? "none" : targetAddr_.c_str());
}

bool BleMediaController::isAddressBonded(const std::string& addr) const {
    if (!started_ || addr.empty()) return false;
    const int n = NimBLEDevice::getNumBonds();
    for (int i = 0; i < n; ++i) {
        if (NimBLEDevice::getBondedAddress(i).toString() == addr) return true;
    }
    return false;
}

void BleMediaController::setTargetPeer(const std::string& addr, bool notifyStore) {
    targetAddr_ = addr;
    if (lockState()) {
        gAllowedPeerAddr = addr;
        unlockState();
    }
    if (notifyStore && onTargetChanged_) {
        onTargetChanged_(targetAddr_);
    }
}

void BleMediaController::disconnectActiveLink() {
    if (gServer && gConnHandle != BLE_HS_CONN_HANDLE_NONE) {
        gServer->disconnect(gConnHandle);
    }
    gBleConnected = false;
    gHasPendingConn = false;
    gConnHandle = BLE_HS_CONN_HANDLE_NONE;
    if (lockState()) {
        gActivePeerAddr.clear();
        unlockState();
    }
    if (lastNotifiedConn_) {
        lastNotifiedConn_ = false;
        if (onConnChanged_) onConnChanged_(false);
    }
}

void BleMediaController::refreshBondCount() {
    if (!started_) return;
    const int bonds = NimBLEDevice::getNumBonds();
    if (bonds != cachedBondCount_) {
        cachedBondCount_ = bonds;
        gPeersDirty = true;
    }
}

void BleMediaController::updateAdvertisingState() {
    if (!started_) return;
    const bool hasValidTarget = !targetAddr_.empty() && isAddressBonded(targetAddr_);
    const bool shouldAdv = enabled_ &&
                           !pausedForPortal_ &&
                           !gBleConnected &&
                           !gHasPendingConn &&
                           (pairingMode_ || (!manuallyDisconnected_ && hasValidTarget));
    if (shouldAdv) {
        NimBLEDevice::startAdvertising();
    } else {
        NimBLEDevice::stopAdvertising();
    }
}

std::string BleMediaController::currentPeerIdentityAddr() const {
    if (gConnHandle != BLE_HS_CONN_HANDLE_NONE) {
        ble_gap_conn_desc desc{};
        if (ble_gap_conn_find(gConnHandle, &desc) == 0) {
            return NimBLEAddress(desc.peer_id_addr).toString();
        }
    }
    std::string fallback;
    if (lockState()) {
        fallback = gActivePeerAddr;
        unlockState();
    }
    return fallback;
}

std::vector<BlePeerInfo> BleMediaController::snapshotPeers() const {
    std::vector<BlePeerInfo> out;
    if (!started_) return out;

    const std::string activeAddr = gBleConnected ? currentPeerIdentityAddr() : "";
    const int n = NimBLEDevice::getNumBonds();
    bool hasActive = false;

    if (gBleConnected && !activeAddr.empty()) {
        BlePeerInfo p{};
        p.addr = activeAddr;
        p.name = peerNames_.resolve(activeAddr);
        p.connected = true;
        out.push_back(std::move(p));
        hasActive = true;
    }

    for (int i = 0; i < n && static_cast<int>(out.size()) < kMaxBlePeers; ++i) {
        const std::string addr = NimBLEDevice::getBondedAddress(i).toString();
        if (hasActive && addr == activeAddr) continue;
        BlePeerInfo p{};
        p.addr = addr;
        p.name = peerNames_.resolve(addr);
        p.connected = false;
        out.push_back(std::move(p));
    }

    if (gBleConnected && out.empty()) {
        BlePeerInfo p{};
        p.addr = "";
        p.name = "BT Audio Device";
        p.connected = true;
        out.push_back(std::move(p));
    }
    return out;
}

void BleMediaController::notifyPeersChanged() {
    if (onPeersChanged_) {
        onPeersChanged_(snapshotPeers());
    }
}

void BleMediaController::loop() {
    if (!started_) return;
    const uint32_t now = millis();

    // 1. Complete 22ms HID button pulse (zero alloc)
    if (keyReleasePending_ && static_cast<int32_t>(now - keyReleaseAtMs_) >= 0) {
        keyReleasePending_ = false;
        if (gBleConnected && gInputReport) {
            uint8_t zero = 0x00;
            gInputReport->setValue(&zero, 1);
            gInputReport->notify();
        }
    }

    // 2. Schedule & execute post-auth GATT GAP Device Name (0x2A00) query
    if (gScheduleNameRead) {
        gScheduleNameRead = false;
        nameReadPending_ = true;
        nameReadAtMs_ = now + 1000;
        nameReadRetries_ = 0;
    }
    if (nameReadPending_) {
        if (!gBleConnected || gConnHandle == BLE_HS_CONN_HANDLE_NONE) {
            nameReadPending_ = false;
        } else if (static_cast<int32_t>(now - nameReadAtMs_) >= 0) {
            nameReadPending_ = false;
            static const ble_uuid16_t kGapNameUuid = BLE_UUID16_INIT(0x2A00);
            const int rc = ble_gattc_read_by_uuid(gConnHandle, 0x0001, 0xFFFF,
                                                  &kGapNameUuid.u, onPeerNameReadCb, nullptr);
            if (rc != 0) {
                NetLog::logf("BLE", "GAP name read rc=%d (try %u)", rc, static_cast<unsigned>(nameReadRetries_ + 1));
                if (nameReadRetries_ < 2) {
                    ++nameReadRetries_;
                    nameReadPending_ = true;
                    nameReadAtMs_ = now + 1200;
                }
            }
        }
    }

    // 3. Guard single connection slot against stale unauthenticated probes outside Pairing Mode
    if (!pairingMode_ && gHasPendingConn && !gBleConnected && gConnHandle != BLE_HS_CONN_HANDLE_NONE &&
        static_cast<uint32_t>(now - gPendingConnAtMs) >= kUnauthLinkTimeoutMs) {
        NetLog::logLine("BLE", "Unauthenticated link timed out (15s) -> disconnecting");
        gHasPendingConn = false;
        if (gServer) gServer->disconnect(gConnHandle);
        gAdvUpdatePending = true;
    }

    // 4. Persist newly resolved GAP Device Name (only runs when callback sets flag -> 0 idle cost)
    if (gPeerNameDirty && lockState(0)) {
        std::string nAddr = std::move(gPendingNameAddr);
        std::string nVal = std::move(gPendingNameVal);
        gPeerNameDirty = false;
        unlockState();
        if (peerNames_.set(nAddr, nVal)) {
            gPeersDirty = true;
        }
    }

    // 5. Finalize newly paired device & start brief post-pairing identity address sync window
    if (gPairedNewDirty && lockState(0)) {
        std::string newAddr = std::move(gPairedNewAddr);
        gPairedNewDirty = false;
        unlockState();
        if (!newAddr.empty()) {
            const std::string liveId = currentPeerIdentityAddr();
            const std::string finalAddr = !liveId.empty() ? liveId : newAddr;
            setTargetPeer(finalAddr, true);
            syncTargetFromLiveId_ = true;
            lastIdentityCheckMs_ = now;
            identitySyncDeadlineMs_ = now + kIdentitySyncWindowMs;
            pairingMode_ = false;
            gPairingActive = false;
            manuallyDisconnected_ = false;
            refreshBondCount();
            gPeersDirty = true;
            NetLog::logf("BLE", "Pairing complete -> selected target %s", finalAddr.c_str());
        }
    }

    // 6. Throttled post-pairing RPA -> bonded identity sync (250ms cadence for <=6s, 0 Hz during steady driving!)
    if (syncTargetFromLiveId_) {
        if (!gBleConnected || static_cast<int32_t>(now - identitySyncDeadlineMs_) >= 0) {
            syncTargetFromLiveId_ = false;
        } else if (static_cast<uint32_t>(now - lastIdentityCheckMs_) >= kIdentitySyncIntervalMs) {
            lastIdentityCheckMs_ = now;
            const std::string liveId = currentPeerIdentityAddr();
            if (!liveId.empty()) {
                std::string prevActive;
                if (lockState(0)) {
                    prevActive = gActivePeerAddr;
                    if (gActivePeerAddr != liveId) gActivePeerAddr = liveId;
                    unlockState();
                }
                if (prevActive != liveId) {
                    peerNames_.migrate(prevActive, liveId);
                    gPeersDirty = true;
                }
                if (isAddressBonded(liveId)) {
                    syncTargetFromLiveId_ = false;
                    if (targetAddr_ != liveId) {
                        setTargetPeer(liveId, true);
                        NetLog::logf("BLE", "Updated target to bonded identity %s", liveId.c_str());
                    }
                    refreshBondCount();
                    gPeersDirty = true;
                }
            }
        }
    }

    if (pairingMode_ && !gHasPendingConn &&
        static_cast<uint32_t>(now - pairingStartedMs_) >= kPairingTimeoutMs) {
        pairingMode_ = false;
        gPairingActive = false;
        updateAdvertisingState();
        NetLog::logLine("BLE", "Pairing window timed out (60s)");
    }

    if (gAdvUpdatePending) {
        gAdvUpdatePending = false;
        updateAdvertisingState();
    }

    const bool conn = gBleConnected;
    if (conn != lastNotifiedConn_) {
        lastNotifiedConn_ = conn;
        refreshBondCount();
        gPeersDirty = true;
        if (onConnChanged_) onConnChanged_(conn);
    }

    // Low-frequency bond-table sync (0.5 Hz instead of 250 Hz!)
    if (static_cast<uint32_t>(now - lastBondPollMs_) >= kBondPollIntervalMs) {
        lastBondPollMs_ = now;
        refreshBondCount();
    }

    if (gPeersDirty) {
        gPeersDirty = false;
        notifyPeersChanged();
    }

    if (gMetaDirty && lockState(0)) {
        std::string payload = std::move(gPendingMeta);
        gPendingMeta.clear();
        gMetaDirty = false;
        unlockState();
        if (!payload.empty() && onMetaReceived_) {
            onMetaReceived_(payload);
        }
    }
}

void BleMediaController::pauseForPortal() {
    if (!started_ || pausedForPortal_) return;
    pausedForPortal_ = true;
    pairingMode_ = false;
    gPairingActive = false;
    NimBLEDevice::stopAdvertising();
    NetLog::logLine("BLE", "Paused advertising for Wi-Fi Setup portal");
}

void BleMediaController::resumeAfterPortal() {
    if (!started_ || !pausedForPortal_) return;
    pausedForPortal_ = false;
    updateAdvertisingState();
}

void BleMediaController::setEnabled(bool enabled) {
    enabled_ = enabled;
    if (!started_) return;
    NetLog::logf("BLE", "Bluetooth master switch -> %s", enabled ? "ON" : "OFF");
    if (!enabled_) {
        pairingMode_ = false;
        gPairingActive = false;
        keyReleasePending_ = false;
        disconnectActiveLink();
        NimBLEDevice::stopAdvertising();
    } else {
        manuallyDisconnected_ = false;
        updateAdvertisingState();
    }
    notifyPeersChanged();
}

void BleMediaController::startPairing() {
    if (!started_) return;
    enabled_ = true;
    NetLog::logLine("BLE", "Starting Pairing Mode (discoverable for 60s)");
    keyReleasePending_ = false;
    manuallyDisconnected_ = false;
    pairingMode_ = true;
    gPairingActive = true;
    pairingStartedMs_ = millis();

    disconnectActiveLink();
    NimBLEDevice::stopAdvertising();
    updateAdvertisingState();
    notifyPeersChanged();
}

void BleMediaController::stopPairing() {
    if (!started_ || !pairingMode_) return;
    pairingMode_ = false;
    gPairingActive = false;
    updateAdvertisingState();
    NetLog::logLine("BLE", "Stopped Pairing Mode");
}

void BleMediaController::disconnectPeer() {
    if (!started_) return;
    NetLog::logLine("BLE", "User disconnected Bluetooth peer");
    keyReleasePending_ = false;
    pairingMode_ = false;
    gPairingActive = false;
    manuallyDisconnected_ = true;

    disconnectActiveLink();
    updateAdvertisingState();
    notifyPeersChanged();
}

void BleMediaController::connectDevice(const std::string& addr) {
    if (!started_ || !enabled_) return;
    if (addr.empty() || !isAddressBonded(addr)) return;

    NetLog::logf("BLE", "Selected target peer=%s (enforcing single-device connect)", addr.c_str());
    keyReleasePending_ = false;
    pairingMode_ = false;
    gPairingActive = false;
    manuallyDisconnected_ = false;
    setTargetPeer(addr, true);

    if (gBleConnected && currentPeerIdentityAddr() == addr) {
        notifyPeersChanged();
        return;
    }

    disconnectActiveLink();
    NimBLEDevice::stopAdvertising();
    updateAdvertisingState();
    notifyPeersChanged();
}

void BleMediaController::forgetDevice(const std::string& addr) {
    if (!started_) return;
    if (addr.empty()) {
        forgetAll();
        return;
    }

    NetLog::logf("BLE", "Forgetting bonded device %s", addr.c_str());
    keyReleasePending_ = false;
    pairingMode_ = false;
    gPairingActive = false;

    if (gBleConnected && currentPeerIdentityAddr() == addr) {
        disconnectActiveLink();
    }

    const int n = NimBLEDevice::getNumBonds();
    for (int i = 0; i < n; ++i) {
        const NimBLEAddress bAddr = NimBLEDevice::getBondedAddress(i);
        if (bAddr.toString() == addr) {
            NimBLEDevice::deleteBond(bAddr);
            break;
        }
    }
    if (targetAddr_ == addr) {
        setTargetPeer("", true);
        manuallyDisconnected_ = true;
    }
    peerNames_.erase(addr);
    cachedBondCount_ = NimBLEDevice::getNumBonds();
    updateAdvertisingState();
    notifyPeersChanged();
}

void BleMediaController::forgetAll() {
    if (!started_) return;
    NetLog::logLine("BLE", "Forgetting all Bluetooth devices (clearing NVS bonds)");
    keyReleasePending_ = false;
    pairingMode_ = false;
    gPairingActive = false;
    manuallyDisconnected_ = false;
    setTargetPeer("", true);

    disconnectActiveLink();
    NimBLEDevice::stopAdvertising();
    NimBLEDevice::deleteAllBonds();
    peerNames_.clear();
    cachedBondCount_ = 0;
    notifyPeersChanged();
}

bool BleMediaController::sendConsumerBit(uint8_t mask) {
    if (!started_ || !enabled_ || !gBleConnected || !gInputReport) return false;
    gInputReport->setValue(&mask, 1);
    gInputReport->notify();
    keyReleasePending_ = true;
    keyReleaseAtMs_ = millis() + kKeyPulseMs;
    return true;
}

bool BleMediaController::sendPlayPause() {
    const bool ok = sendConsumerBit(kBitPlayPause);
    NetLog::logf("BLE", "TX HID Play/Pause (%s)", ok ? "ok" : "offline");
    return ok;
}

bool BleMediaController::sendNext() {
    const bool ok = sendConsumerBit(kBitNextTrack);
    NetLog::logf("BLE", "TX HID Next (%s)", ok ? "ok" : "offline");
    return ok;
}

bool BleMediaController::sendPrev() {
    const bool ok = sendConsumerBit(kBitPrevTrack);
    NetLog::logf("BLE", "TX HID Prev (%s)", ok ? "ok" : "offline");
    return ok;
}

bool BleMediaController::isConnected() const {
    return started_ && enabled_ && gBleConnected;
}

}  // namespace goldhorn
