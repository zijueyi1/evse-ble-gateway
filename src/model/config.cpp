#include "model/config.h"

#include "link/ble_ids.h"
#include "diag/log.h"

ConfigManager configMgr;

// Boot defaults: the single-characteristic family's GATT profile, which is what
// a device with no stored config is assumed to speak. Corrected in place by the
// family probe if the charger answers on a different profile.
static const char* DEFAULT_BLE_SVC = ble_ids::kSingleChar.service;
static const char* DEFAULT_BLE_CHR = ble_ids::kSingleChar.rx;

bool ConfigManager::begin() {
    if (!_mutex) _mutex = xSemaphoreCreateMutex();
    if (!_nvsMutex) _nvsMutex = xSemaphoreCreateMutex();
    _nvsReady = _prefs.begin("wbconfig", false);
    if (!_nvsReady) {
        Log.println("[Config] ERROR: NVS namespace 'wbconfig' failed to open — settings will NOT persist");
    }
    load();
    return _nvsReady;
}

void ConfigManager::load() {
    if (_nvsMutex) xSemaphoreTake(_nvsMutex, portMAX_DELAY);

    WBConfig loaded;
    loaded.bleService = DEFAULT_BLE_SVC;
    loaded.bleChar    = DEFAULT_BLE_CHR;

    // Per-board default (MAC-derived) so two out-of-box gateways don't collide
    // on MQTT topics / HA unique_ids. Any configured install has already saved
    // ha_devid, so existing users keep their value — only a fresh/wiped flash
    // picks up the unique default.
    char devIdDefault[28];
    snprintf(devIdDefault, sizeof(devIdDefault), "wallbox_pulsar_%06x",
             (uint32_t)(ESP.getEfuseMac() & 0xFFFFFF));
    loaded.haDeviceId = devIdDefault;

    if (_nvsReady) {
        loaded.wifiSSID     = _prefs.getString("wifi_ssid", "");
        loaded.wifiPass     = _prefs.getString("wifi_pass", "");
        loaded.mqttHost     = _prefs.getString("mqtt_host", "");
        loaded.mqttPort     = _prefs.getUShort("mqtt_port", 1883);
        loaded.mqttUser     = _prefs.getString("mqtt_user", "");
        loaded.mqttPass     = _prefs.getString("mqtt_pass", "");
        loaded.mqttClientId = _prefs.getString("mqtt_cid", "wallbox-gw");
        loaded.bleAddr      = _prefs.getString("ble_addr", "");
        loaded.blePin       = _prefs.getString("ble_pin", "");
        loaded.bleService   = _prefs.getString("ble_svc", DEFAULT_BLE_SVC);
        loaded.bleChar      = _prefs.getString("ble_chr", DEFAULT_BLE_CHR);
        loaded.bleTxChar    = _prefs.getString("ble_txchr", "");
        loaded.chargerModel = _prefs.getString("chg_model", "max");
        loaded.authEnabled  = _prefs.getBool("auth_en", false);
        loaded.authUser     = _prefs.getString("auth_user", "admin");
        loaded.authPass     = _prefs.getString("auth_pass", "");
        loaded.statusPollMs = _prefs.getULong("poll_status", 10000);
        loaded.realtimePollMs = _prefs.getULong("poll_rt", 30000);
        loaded.reminderLeadMin = _prefs.getULong("rem_lead", 10);
        loaded.mainsVoltage = _prefs.getULong("mains_v", 230);
        loaded.controlOwner = _prefs.getString("ctrl_owner", "wallbox_schedule");
        loaded.haDiscoveryPrefix = _prefs.getString("ha_prefix", "homeassistant");
        loaded.haDeviceId   = _prefs.getString("ha_devid", devIdDefault);
        loaded.haDiscoveryEnabled = _prefs.getBool("ha_disc", true);
        loaded.lastSeenFw   = _prefs.getString("last_fw", "");
    }

    loaded.haDiscoveryPrefix.trim();
    if (loaded.haDiscoveryPrefix.isEmpty()) loaded.haDiscoveryPrefix = "homeassistant";
    loaded.haDeviceId.trim();
    if (loaded.haDeviceId.isEmpty()) loaded.haDeviceId = devIdDefault;
    if (loaded.mqttPort == 0) loaded.mqttPort = 1883;

    if (_mutex) xSemaphoreTake(_mutex, portMAX_DELAY);
    _cfg = loaded;
    if (_mutex) xSemaphoreGive(_mutex);

    if (_nvsMutex) xSemaphoreGive(_nvsMutex);

    // Boot diagnostic: also log the LENGTHS so trailing whitespace,
    // hidden control characters, or empty-but-set values surface in the
    // boot trace. Quote strings so we can see whitespace at the edges.
    Log.println("[Config] Loaded from NVS:");
    Log.printf("  WiFi SSID:  '%s' (len=%u)\n",
        loaded.wifiSSID.c_str(), loaded.wifiSSID.length());
    Log.printf("  WiFi pass:  len=%u (masked)\n", loaded.wifiPass.length());
    Log.printf("  MQTT host:  '%s' (len=%u) port=%u\n",
        loaded.mqttHost.c_str(), loaded.mqttHost.length(), loaded.mqttPort);
    Log.printf("  MQTT user:  '%s' (len=%u)\n",
        loaded.mqttUser.c_str(), loaded.mqttUser.length());
    Log.printf("  MQTT pass:  len=%u (masked)\n", loaded.mqttPass.length());
    Log.printf("  MQTT cid:   '%s'\n", loaded.mqttClientId.c_str());
    Log.printf("  BLE addr:   '%s' (len=%u) pin=%s\n",
        loaded.bleAddr.c_str(), loaded.bleAddr.length(),
        loaded.blePin.length() > 0 ? "set" : "none");
    Log.printf("  BLE svc:    '%s' (len=%u)\n",
        loaded.bleService.c_str(), loaded.bleService.length());
    Log.printf("  BLE chr:    '%s' (len=%u)\n",
        loaded.bleChar.c_str(), loaded.bleChar.length());
    Log.printf("  BLE txchr:  '%s' (len=%u)\n",
        loaded.bleTxChar.c_str(), loaded.bleTxChar.length());
    Log.printf("  chg_model:  '%s'\n", loaded.chargerModel.c_str());
    Log.printf("  auth:       en=%d user='%s' pass_len=%u\n",
        (int)loaded.authEnabled, loaded.authUser.c_str(), loaded.authPass.length());
    Log.printf("  polls:      status=%lums realtime=%lums\n",
        (unsigned long)loaded.statusPollMs, (unsigned long)loaded.realtimePollMs);
    Log.printf("  reminder:   lead=%lumin\n", (unsigned long)loaded.reminderLeadMin);
    Log.printf("  mains_v:    %luV (phase-current power fallback)\n", (unsigned long)loaded.mainsVoltage);
    Log.printf("  HA:         prefix='%s' devid='%s' discovery=%s\n",
        loaded.haDiscoveryPrefix.c_str(), loaded.haDeviceId.c_str(),
        loaded.haDiscoveryEnabled ? "on" : "off");
}

WBConfig ConfigManager::snapshot() const {
    if (_mutex) xSemaphoreTake(_mutex, portMAX_DELAY);
    WBConfig copy = _cfg;
    if (_mutex) xSemaphoreGive(_mutex);
    return copy;
}

bool ConfigManager::hasWiFi() const {
    if (_mutex) xSemaphoreTake(_mutex, portMAX_DELAY);
    bool res = _cfg.wifiSSID.length() > 0;
    if (_mutex) xSemaphoreGive(_mutex);
    return res;
}

bool ConfigManager::hasBLE() const {
    if (_mutex) xSemaphoreTake(_mutex, portMAX_DELAY);
    bool res = _cfg.bleAddr.length() > 0;
    if (_mutex) xSemaphoreGive(_mutex);
    return res;
}

bool ConfigManager::hasMqttHost() const {
    if (_mutex) xSemaphoreTake(_mutex, portMAX_DELAY);
    bool res = !_cfg.mqttHost.isEmpty();
    if (_mutex) xSemaphoreGive(_mutex);
    return res;
}

bool ConfigManager::isPlusFamily() const {
    if (_mutex) xSemaphoreTake(_mutex, portMAX_DELAY);
    const String& m = _cfg.chargerModel;
    bool res = (m == "plus" || m == "copper" || m == "quasar" || m == "quasar2");
    if (_mutex) xSemaphoreGive(_mutex);
    return res;
}

String ConfigManager::haDeviceId() const {
    if (_mutex) xSemaphoreTake(_mutex, portMAX_DELAY);
    String id = _cfg.haDeviceId;
    if (_mutex) xSemaphoreGive(_mutex);
    return id;
}

uint32_t ConfigManager::reminderLeadMin() const {
    if (_mutex) xSemaphoreTake(_mutex, portMAX_DELAY);
    uint32_t v = _cfg.reminderLeadMin;
    if (_mutex) xSemaphoreGive(_mutex);
    return v;
}

void ConfigManager::productName(const char*& fullName, const char*& shortName) const {
    if (_mutex) xSemaphoreTake(_mutex, portMAX_DELAY);
    String m = _cfg.chargerModel;
    if (_mutex) xSemaphoreGive(_mutex);
    productNameFor(m, fullName, shortName);
}

bool ConfigManager::_persistAndCommitLocked(const WBConfig& next) {
    if (!_nvsReady) {
        Log.println("[Config] ERROR: Save skipped — NVS is not initialized");
        return false;
    }

    auto putStr = [&](const char* key, const String& val) -> bool {
        size_t n = _prefs.putString(key, val);
        // Preferences::putString returns strlen(val) on success, so 0 is valid
        // when val is empty; only treat a mismatch on non-empty values as failure.
        if (val.length() > 0 && n != val.length()) {
            Log.printf("[Config] ERROR: NVS putString('%s') failed (wrote %u/%u)\n",
                       key, (unsigned)n, (unsigned)val.length());
            return false;
        }
        return true;
    };
    auto putU16 = [&](const char* key, uint16_t val) -> bool {
        if (_prefs.putUShort(key, val) != sizeof(uint16_t)) {
            Log.printf("[Config] ERROR: NVS putUShort('%s') failed\n", key);
            return false;
        }
        return true;
    };
    auto putU32 = [&](const char* key, uint32_t val) -> bool {
        if (_prefs.putULong(key, val) != sizeof(uint32_t)) {
            Log.printf("[Config] ERROR: NVS putULong('%s') failed\n", key);
            return false;
        }
        return true;
    };
    auto putB = [&](const char* key, bool val) -> bool {
        if (_prefs.putBool(key, val) != 1) {
            Log.printf("[Config] ERROR: NVS putBool('%s') failed\n", key);
            return false;
        }
        return true;
    };

    bool ok = true;
    if (!putStr("wifi_ssid", next.wifiSSID))            ok = false;
    if (!putStr("wifi_pass", next.wifiPass))            ok = false;
    if (!putStr("mqtt_host", next.mqttHost))            ok = false;
    if (!putU16("mqtt_port", next.mqttPort))            ok = false;
    if (!putStr("mqtt_user", next.mqttUser))            ok = false;
    if (!putStr("mqtt_pass", next.mqttPass))            ok = false;
    if (!putStr("mqtt_cid",  next.mqttClientId))        ok = false;
    if (!putStr("ble_addr",  next.bleAddr))             ok = false;
    if (!putStr("ble_pin",   next.blePin))              ok = false;
    if (!putStr("ble_svc",   next.bleService))          ok = false;
    if (!putStr("ble_chr",   next.bleChar))             ok = false;
    if (!putStr("ble_txchr", next.bleTxChar))           ok = false;
    if (!putStr("chg_model", next.chargerModel))        ok = false;
    if (!putB  ("auth_en",   next.authEnabled))         ok = false;
    if (!putStr("auth_user", next.authUser))            ok = false;
    if (!putStr("auth_pass", next.authPass))            ok = false;
    if (!putU32("poll_status", next.statusPollMs))      ok = false;
    if (!putU32("poll_rt",   next.realtimePollMs))      ok = false;
    if (!putU32("rem_lead",  next.reminderLeadMin))     ok = false;
    if (!putU32("mains_v",   next.mainsVoltage))        ok = false;
    if (!putStr("ctrl_owner", next.controlOwner))       ok = false;
    if (!putStr("ha_prefix", next.haDiscoveryPrefix))   ok = false;
    if (!putStr("ha_devid",  next.haDeviceId))          ok = false;
    if (!putB  ("ha_disc",   next.haDiscoveryEnabled))  ok = false;
    if (!putStr("last_fw",   next.lastSeenFw))          ok = false;

    if (!ok) {
        Log.println("[Config] ERROR: NVS save failed (in-memory config left unchanged)");
        return false;
    }

    if (_mutex) xSemaphoreTake(_mutex, portMAX_DELAY);
    _cfg = next;
    if (_mutex) xSemaphoreGive(_mutex);

    Log.println("[Config] Saved to NVS");
    return true;
}

bool ConfigManager::commitAndSave(const WBConfig& next) {
    if (_nvsMutex) xSemaphoreTake(_nvsMutex, portMAX_DELAY);
    bool ok = _persistAndCommitLocked(next);
    if (_nvsMutex) xSemaphoreGive(_nvsMutex);
    return ok;
}

bool ConfigManager::save() {
    if (_nvsMutex) xSemaphoreTake(_nvsMutex, portMAX_DELAY);
    WBConfig next = snapshot();
    bool ok = _persistAndCommitLocked(next);
    if (_nvsMutex) xSemaphoreGive(_nvsMutex);
    return ok;
}

void ConfigManager::reset() {
    if (_nvsMutex) xSemaphoreTake(_nvsMutex, portMAX_DELAY);
    if (_nvsReady) _prefs.clear();
    if (_mutex) xSemaphoreTake(_mutex, portMAX_DELAY);
    _cfg = WBConfig{};
    if (_mutex) xSemaphoreGive(_mutex);
    Log.println("[Config] Reset to defaults");
    // Also wipe the failure-history namespace so a freshly-onboarded
    // gateway doesn't carry forward a stale "last attempt failed"
    // banner from before the reset.
    Preferences p;
    if (p.begin("wbfail", false)) { p.clear(); p.end(); }
    if (_nvsMutex) xSemaphoreGive(_nvsMutex);
}

void ConfigManager::recordWifiFail(uint8_t reason, const String& ssid) {
    Preferences p;
    if (!p.begin("wbfail", false)) return;
    p.putUChar("reason", reason);
    p.putString("ssid", ssid);
    p.end();
    Log.printf("[Config] Recorded WiFi-join failure: reason=%u ssid='%s'\n",
        (unsigned)reason, ssid.c_str());
}

void ConfigManager::clearWifiFail() {
    Preferences p;
    if (!p.begin("wbfail", false)) return;
    if (p.isKey("reason")) p.remove("reason");
    if (p.isKey("ssid"))   p.remove("ssid");
    p.end();
}

uint8_t ConfigManager::lastWifiFailReason() const {
    Preferences p;
    if (!p.begin("wbfail", true)) return 0;
    uint8_t r = p.getUChar("reason", 0);
    p.end();
    return r;
}

String ConfigManager::lastWifiFailSsid() const {
    Preferences p;
    if (!p.begin("wbfail", true)) return "";
    String s = p.getString("ssid", "");
    p.end();
    return s;
}
