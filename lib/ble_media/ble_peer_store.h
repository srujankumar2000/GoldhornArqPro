#pragma once

#include <map>
#include <string>

namespace goldhorn {

// Persistent NVS cache ("arq_ble") mapping bonded BLE identity addresses to resolved GAP Device Names.
class BlePeerNameStore {
public:
    void load();
    void save() const;

    bool set(const std::string& addr, const std::string& name);
    bool migrate(const std::string& oldAddr, const std::string& newAddr);
    bool erase(const std::string& addr);
    void clear();

    std::string resolve(const std::string& addr) const;
    static std::string formatFallbackLabel(const std::string& addr);

private:
    std::map<std::string, std::string> names_;
};

}  // namespace goldhorn
