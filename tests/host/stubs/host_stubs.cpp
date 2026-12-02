#include <Arduino.h>
#include <Preferences.h>

#include "link/ble.h"
#include "model/config.h"

#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

SerialClass Serial;
EspClass ESP;
EvseLink evseLink;
EvseLink* EvseLink::_instance = nullptr;

namespace {

uint32_t g_millis = 0;
uint64_t g_efuseMac = 0x112233AABBCCULL;

struct BleStubState {
    bool charging = false;
    bool schedulePaused = false;
    bool plusFamily = false;
    bool legacyPulsar = false;
    uint32_t usid = 0;
    std::string project;
    int32_t maxAvailCurrent = -1;
    uint32_t nextReqId = 1;
    std::vector<std::pair<std::string, std::string>> queue;
};

BleStubState g_ble;

struct NvsValue {
    enum class Type { Str, U16, U32, Bool, U8, I32 };
    Type type = Type::Str;
    std::string s;
    uint16_t u16 = 0;
    uint32_t u32 = 0;
    bool b = false;
    uint8_t u8 = 0;
    int32_t i32 = 0;
};

struct NvsState {
    std::map<std::string, std::map<std::string, NvsValue>> namespaces;
    std::set<std::string> failOpenNamespaces;
    std::set<std::string> failWriteKeys;
};

NvsState g_nvs;

}  // namespace

uint64_t EspClass::getEfuseMac() const {
    return g_efuseMac;
}

uint32_t millis() {
    return g_millis;
}

void delay(uint32_t ms) {
    g_millis += ms;
}

void EvseLink::begin(const char*) {
    _isZentri = g_ble.legacyPulsar;
    _lastUsid = g_ble.usid;
    _chgProject = g_ble.project.c_str();
    _maxAvailCurrent = g_ble.maxAvailCurrent;
    _chargerModel = g_ble.plusFamily ? "plus" : "max";
}

bool EvseLink::isCharging() {
    return g_ble.charging;
}

bool EvseLink::schedulePaused() {
    return g_ble.schedulePaused;
}

bool EvseLink::startStopRedundant(bool wantStart) {
    return wantStart ? isCharging() : !isCharging();
}

bool EvseLink::isPlusCommandFamily() const {
    if (isLegacyPulsar()) return true;
    const String m = inferredModel();
    if (m.length()) {
        return m == "plus" || m == "copper" || m == "quasar" || m == "quasar2";
    }
    if (g_ble.plusFamily) return true;
    return configMgr.isPlusFamily();
}

String EvseLink::lockPar(bool lock) const {
    String par = lock ? "1" : "0";
    if (isLegacyPulsar() && _lastUsid) {
        par += ",\"usid\":" + String(_lastUsid);
    }
    return par;
}

uint32_t EvseLink::enqueueRequest(const char* met, const char* par,
                                  ReplyMode, TaskHandle_t, uint32_t) {
    if (!met || !met[0]) return 0;
    if (std::strlen(met) > kMaxReqMetLen) return 0;
    const size_t parLen = par ? std::strlen(par) : 0;
    if (parLen > kMaxReqParLen) return 0;
    g_ble.queue.emplace_back(met, par ? par : "");
    return g_ble.nextReqId++;
}

bool Preferences::begin(const char* name, bool readOnly) {
    if (!name || !name[0]) return false;
    if (g_nvs.failOpenNamespaces.count(name) != 0) {
        open_ = false;
        return false;
    }
    ns_ = name;
    readOnly_ = readOnly;
    open_ = true;
    return true;
}

void Preferences::end() {
    open_ = false;
}

bool Preferences::clear() {
    if (!open_ || readOnly_) return false;
    g_nvs.namespaces[ns_].clear();
    return true;
}

bool Preferences::isKey(const char* key) {
    if (!open_ || !key) return false;
    auto nsIt = g_nvs.namespaces.find(ns_);
    if (nsIt == g_nvs.namespaces.end()) return false;
    return nsIt->second.find(key) != nsIt->second.end();
}

bool Preferences::remove(const char* key) {
    if (!open_ || readOnly_ || !key) return false;
    auto nsIt = g_nvs.namespaces.find(ns_);
    if (nsIt == g_nvs.namespaces.end()) return false;
    return nsIt->second.erase(key) > 0;
}

size_t Preferences::putString(const char* key, const char* value) {
    if (!open_ || readOnly_ || !key) return 0;
    if (g_nvs.failWriteKeys.count(key) != 0) return 0;
    const char* safe = value ? value : "";
    NvsValue v;
    v.type = NvsValue::Type::Str;
    v.s = safe;
    g_nvs.namespaces[ns_][key] = std::move(v);
    return std::strlen(safe);
}

size_t Preferences::putString(const char* key, const String& value) {
    return putString(key, value.c_str());
}

size_t Preferences::putUShort(const char* key, uint16_t value) {
    if (!open_ || readOnly_ || !key) return 0;
    if (g_nvs.failWriteKeys.count(key) != 0) return 0;
    NvsValue v;
    v.type = NvsValue::Type::U16;
    v.u16 = value;
    g_nvs.namespaces[ns_][key] = std::move(v);
    return sizeof(uint16_t);
}

size_t Preferences::putULong(const char* key, uint32_t value) {
    if (!open_ || readOnly_ || !key) return 0;
    if (g_nvs.failWriteKeys.count(key) != 0) return 0;
    NvsValue v;
    v.type = NvsValue::Type::U32;
    v.u32 = value;
    g_nvs.namespaces[ns_][key] = std::move(v);
    return sizeof(uint32_t);
}

size_t Preferences::putBool(const char* key, bool value) {
    if (!open_ || readOnly_ || !key) return 0;
    if (g_nvs.failWriteKeys.count(key) != 0) return 0;
    NvsValue v;
    v.type = NvsValue::Type::Bool;
    v.b = value;
    g_nvs.namespaces[ns_][key] = std::move(v);
    return 1;
}

size_t Preferences::putUChar(const char* key, uint8_t value) {
    if (!open_ || readOnly_ || !key) return 0;
    if (g_nvs.failWriteKeys.count(key) != 0) return 0;
    NvsValue v;
    v.type = NvsValue::Type::U8;
    v.u8 = value;
    g_nvs.namespaces[ns_][key] = std::move(v);
    return 1;
}

size_t Preferences::putInt(const char* key, int32_t value) {
    if (!open_ || readOnly_ || !key) return 0;
    if (g_nvs.failWriteKeys.count(key) != 0) return 0;
    NvsValue v;
    v.type = NvsValue::Type::I32;
    v.i32 = value;
    g_nvs.namespaces[ns_][key] = std::move(v);
    return sizeof(int32_t);
}

String Preferences::getString(const char* key, const String& defaultValue) {
    if (!open_ || !key) return defaultValue;
    auto nsIt = g_nvs.namespaces.find(ns_);
    if (nsIt == g_nvs.namespaces.end()) return defaultValue;
    auto it = nsIt->second.find(key);
    if (it == nsIt->second.end() || it->second.type != NvsValue::Type::Str) {
        return defaultValue;
    }
    return String(it->second.s.c_str());
}

uint16_t Preferences::getUShort(const char* key, uint16_t defaultValue) {
    if (!open_ || !key) return defaultValue;
    auto nsIt = g_nvs.namespaces.find(ns_);
    if (nsIt == g_nvs.namespaces.end()) return defaultValue;
    auto it = nsIt->second.find(key);
    if (it == nsIt->second.end() || it->second.type != NvsValue::Type::U16) {
        return defaultValue;
    }
    return it->second.u16;
}

uint32_t Preferences::getULong(const char* key, uint32_t defaultValue) {
    if (!open_ || !key) return defaultValue;
    auto nsIt = g_nvs.namespaces.find(ns_);
    if (nsIt == g_nvs.namespaces.end()) return defaultValue;
    auto it = nsIt->second.find(key);
    if (it == nsIt->second.end() || it->second.type != NvsValue::Type::U32) {
        return defaultValue;
    }
    return it->second.u32;
}

bool Preferences::getBool(const char* key, bool defaultValue) {
    if (!open_ || !key) return defaultValue;
    auto nsIt = g_nvs.namespaces.find(ns_);
    if (nsIt == g_nvs.namespaces.end()) return defaultValue;
    auto it = nsIt->second.find(key);
    if (it == nsIt->second.end() || it->second.type != NvsValue::Type::Bool) {
        return defaultValue;
    }
    return it->second.b;
}

uint8_t Preferences::getUChar(const char* key, uint8_t defaultValue) {
    if (!open_ || !key) return defaultValue;
    auto nsIt = g_nvs.namespaces.find(ns_);
    if (nsIt == g_nvs.namespaces.end()) return defaultValue;
    auto it = nsIt->second.find(key);
    if (it == nsIt->second.end() || it->second.type != NvsValue::Type::U8) {
        return defaultValue;
    }
    return it->second.u8;
}

int32_t Preferences::getInt(const char* key, int32_t defaultValue) {
    if (!open_ || !key) return defaultValue;
    auto nsIt = g_nvs.namespaces.find(ns_);
    if (nsIt == g_nvs.namespaces.end()) return defaultValue;
    auto it = nsIt->second.find(key);
    if (it == nsIt->second.end() || it->second.type != NvsValue::Type::I32) {
        return defaultValue;
    }
    return it->second.i32;
}

namespace host_stub {

void resetAll() {
    g_millis = 0;
    g_efuseMac = 0x112233AABBCCULL;
    g_ble = BleStubState{};
    evseLink.begin("00:00:00:00:00:00");
    resetNvs();
}

void setMillis(uint32_t ms) {
    g_millis = ms;
}

void setEfuseMac(uint64_t mac) {
    g_efuseMac = mac;
}

void setBleCharging(bool charging) {
    g_ble.charging = charging;
}

void setBleSchedulePaused(bool paused) {
    g_ble.schedulePaused = paused;
}

void setBlePlusFamily(bool plusFamily) {
    g_ble.plusFamily = plusFamily;
    evseLink.begin("00:00:00:00:00:00");
}

void setBleLegacyPulsar(bool legacy, uint32_t usid) {
    g_ble.legacyPulsar = legacy;
    g_ble.usid = usid;
    evseLink.begin("00:00:00:00:00:00");
}

void setBleChargerProject(const char* project) {
    g_ble.project = project ? project : "";
    evseLink.begin("00:00:00:00:00:00");
}

void setBleMaxCurrentCeiling(int32_t amps) {
    g_ble.maxAvailCurrent = amps;
    evseLink.begin("00:00:00:00:00:00");
}

void clearEnqueuedRequests() {
    g_ble.queue.clear();
}

size_t enqueuedRequestCount() {
    return g_ble.queue.size();
}

const char* enqueuedMet(size_t index) {
    return index < g_ble.queue.size() ? g_ble.queue[index].first.c_str() : "";
}

const char* enqueuedPar(size_t index) {
    return index < g_ble.queue.size() ? g_ble.queue[index].second.c_str() : "";
}

void resetNvs() {
    g_nvs.namespaces.clear();
    g_nvs.failOpenNamespaces.clear();
    g_nvs.failWriteKeys.clear();
}

void setNvsOpenFail(const char* ns, bool fail) {
    if (!ns) return;
    if (fail) g_nvs.failOpenNamespaces.insert(ns);
    else g_nvs.failOpenNamespaces.erase(ns);
}

void setNvsWriteFailKey(const char* key, bool fail) {
    if (!key) return;
    if (fail) g_nvs.failWriteKeys.insert(key);
    else g_nvs.failWriteKeys.erase(key);
}

void nvsSeedString(const char* ns, const char* key, const char* val) {
    NvsValue v;
    v.type = NvsValue::Type::Str;
    v.s = val ? val : "";
    g_nvs.namespaces[ns][key] = std::move(v);
}

void nvsSeedUShort(const char* ns, const char* key, uint16_t val) {
    NvsValue v;
    v.type = NvsValue::Type::U16;
    v.u16 = val;
    g_nvs.namespaces[ns][key] = std::move(v);
}

void nvsSeedULong(const char* ns, const char* key, uint32_t val) {
    NvsValue v;
    v.type = NvsValue::Type::U32;
    v.u32 = val;
    g_nvs.namespaces[ns][key] = std::move(v);
}

void nvsSeedBool(const char* ns, const char* key, bool val) {
    NvsValue v;
    v.type = NvsValue::Type::Bool;
    v.b = val;
    g_nvs.namespaces[ns][key] = std::move(v);
}

}  // namespace host_stub
