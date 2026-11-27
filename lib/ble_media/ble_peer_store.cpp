#include "ble_peer_store.h"

#include <Preferences.h>
#include <cctype>

namespace goldhorn {

namespace {
constexpr const char* kBleStoreNamespace = "arq_ble";
constexpr const char* kBleNamesKey = "names";
}  // namespace

void BlePeerNameStore::load() {
    names_.clear();
    Preferences prefs;
    if (!prefs.begin(kBleStoreNamespace, true /* readOnly */)) return;
    const String raw = prefs.getString(kBleNamesKey, "");
    prefs.end();

    const std::string data(raw.c_str());
    size_t pos = 0;
    while (pos < data.size()) {
        size_t nl = data.find('\n', pos);
        if (nl == std::string::npos) nl = data.size();
        const std::string line = data.substr(pos, nl - pos);
        const size_t eq = line.find('=');
        if (eq != std::string::npos && eq > 0 && eq + 1 < line.size()) {
            names_[line.substr(0, eq)] = line.substr(eq + 1);
        }
        pos = nl + 1;
    }
}

void BlePeerNameStore::save() const {
    std::string out;
    for (const auto& kv : names_) {
        if (!kv.first.empty() && !kv.second.empty()) {
            out += kv.first;
            out += '=';
            out += kv.second;
            out += '\n';
        }
    }
    Preferences prefs;
    if (!prefs.begin(kBleStoreNamespace, false /* readWrite */)) return;
    if (out.empty()) {
        prefs.remove(kBleNamesKey);
    } else {
        prefs.putString(kBleNamesKey, out.c_str());
    }
    prefs.end();
}

bool BlePeerNameStore::set(const std::string& addr, const std::string& name) {
    if (addr.empty() || name.empty()) return false;
    auto it = names_.find(addr);
    if (it != names_.end() && it->second == name) {
        return false;
    }
    names_[addr] = name;
    save();
    return true;
}

bool BlePeerNameStore::migrate(const std::string& oldAddr, const std::string& newAddr) {
    if (oldAddr.empty() || newAddr.empty() || oldAddr == newAddr) return false;
    auto it = names_.find(oldAddr);
    if (it == names_.end()) return false;
    if (names_.find(newAddr) == names_.end()) {
        names_[newAddr] = it->second;
    }
    names_.erase(it);
    save();
    return true;
}

bool BlePeerNameStore::erase(const std::string& addr) {
    if (names_.erase(addr) > 0) {
        save();
        return true;
    }
    return false;
}

void BlePeerNameStore::clear() {
    names_.clear();
    save();
}

std::string BlePeerNameStore::resolve(const std::string& addr) const {
    const auto it = names_.find(addr);
    if (it != names_.end() && !it->second.empty()) {
        return it->second;
    }
    return formatFallbackLabel(addr);
}

std::string BlePeerNameStore::formatFallbackLabel(const std::string& addr) {
    if (addr.size() >= 5) {
        std::string tail = addr.substr(addr.size() - 5);
        for (char& c : tail) {
            c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
        }
        return "Audio " + tail;
    }
    return "BT Device";
}

}  // namespace goldhorn
