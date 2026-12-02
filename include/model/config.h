#pragma once

#include <Arduino.h>
#include <Preferences.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>

// NVS-backed configuration with web UI for setup.
// On first boot (no WiFi saved), starts AP mode with captive portal.
// After config, reboots and connects normally.
// Web UI remains accessible on local network for changes.

struct WBConfig {
    // WiFi
    String wifiSSID;
    String wifiPass;

    // MQTT
    String mqttHost;
    uint16_t mqttPort = 1883;
    String mqttUser;
    String mqttPass;
    String mqttClientId = "wallbox-gw";

    // Wallbox BLE
    String bleAddr;
    String blePin;       // empty = no PIN
    String bleService;   // default u-blox (Pulsar MAX)
    String bleChar;      // single-char mode (MAX): both write + notify here
    String bleTxChar;    // dual-char mode (Pulsar Plus etc.): separate notify char
    String chargerModel; // "max" (default) | "plus" — for status code map + UI presets

    // Web auth
    bool authEnabled = false;
    String authUser = "admin";
    String authPass = "";

    // Timings
    uint32_t statusPollMs = 10000;
    uint32_t realtimePollMs = 30000;

    // Charge reminder: how many minutes before a scheduled charge to raise
    // the "plug in" nudge (plug_reminder). 0 disables the feature entirely.
    uint32_t reminderLeadMin = 10;

    // Nominal mains voltage (V), used to derive charge power from phase
    // currents on chargers that don't report `cp` (the original/Zentri
    // Pulsar, #12). Only used as a fallback when no Power Meter accessory is
    // fitted. 230 = UK/EU/AU/Asia (single- and 3-phase line-to-neutral);
    // 240 = North America Level 2; 200 = Japan; 120 = NA Level 1.
    uint32_t mainsVoltage = 230;

    // Charge control owner — who may autonomously start/stop charging.
    // Surfaces/controllers read control_owner from /api/status; only the
    // matching one acts. "wallbox_schedule" (default) | "integration" |
    // "addon" | "none". Advisory only — manual commands always work.
    String controlOwner = "wallbox_schedule";

    // HA
    String haDiscoveryPrefix = "homeassistant";
    String haDeviceId = "wallbox_pulsar_max";
    // Publish HA MQTT discovery (creates the entities). Default on. Turn OFF
    // if you drive HA via the HACS Integration instead — avoids duplicate
    // entities. Toggling off clears the retained discovery configs so HA
    // removes the MQTT entities cleanly.
    bool haDiscoveryEnabled = true;

    // Last-seen charger firmware string (GATT 0x180A 0x2A26).
    // Used to detect Wallbox-pushed auto-OTAs across our reboots.
    String lastSeenFw;
};

class ConfigManager {
public:
    bool begin();

    // Load config from NVS
    void load();

    // Save current config to NVS
    bool save();

    // True when NVS opened cleanly during begin()
    bool nvsReady() const { return _nvsReady; }

    // Return a thread-safe value snapshot of the active config
    WBConfig snapshot() const;

    // Atomically persist `next` to NVS and swap it into active memory on success
    bool commitAndSave(const WBConfig& next);

    // Serialised read-modify-save helper for single-field updates across tasks
    template <typename Fn>
    bool updateAndSave(Fn&& mutator) {
        if (_nvsMutex) xSemaphoreTake(_nvsMutex, portMAX_DELAY);
        WBConfig next = snapshot();
        mutator(next);
        bool ok = _persistAndCommitLocked(next);
        if (_nvsMutex) xSemaphoreGive(_nvsMutex);
        return ok;
    }

    // Thread-safe field queries for frequent checks (avoids copying all Strings)
    bool hasWiFi() const;
    bool hasBLE() const;
    bool hasMqttHost() const;
    bool isPlusFamily() const;
    String haDeviceId() const;
    uint32_t reminderLeadMin() const;

    // Friendly product name for a model string. Pure mapping (string literals
    // have static storage, so the const char* outputs stay valid).
    static void productNameFor(const String& m, const char*& fullName, const char*& shortName) {
        if      (m == "plus")    { fullName = "Wallbox Pulsar Plus"; shortName = "Pulsar Plus"; }
        else if (m == "copper")  { fullName = "Wallbox Copper SB";   shortName = "Copper SB"; }
        else if (m == "quasar")  { fullName = "Wallbox Quasar";      shortName = "Quasar"; }
        else if (m == "quasar2") { fullName = "Wallbox Quasar 2";    shortName = "Quasar 2"; }
        else                     { fullName = "Wallbox Pulsar MAX";  shortName = "Pulsar MAX"; }
    }

    // Friendly product name for the configured (transport) model. Callers that
    // want the true PRODUCT identity should map the charger's own chg_project
    // via productNameFor() instead — see mqtt populateDeviceBlock().
    void productName(const char*& fullName, const char*& shortName) const;

    // Reset all config to defaults
    void reset();

    // ---- Last WiFi-join failure (3.0 onboarding feedback) ----
    //
    // Persisted in its own NVS namespace ("wbfail") so the captive
    // portal /setup page can render a friendly "your last attempt
    // failed because X" banner. recordWifiFail() is called from
    // net::begin() on the failure path; clearWifiFail() runs on
    // the first successful WiFi join after reboot. Reason 0 = no
    // failure recorded.
    void recordWifiFail(uint8_t reason, const String& ssid);
    void clearWifiFail();
    uint8_t lastWifiFailReason() const;
    String  lastWifiFailSsid()   const;

private:
    bool _persistAndCommitLocked(const WBConfig& next);

    Preferences _prefs;
    WBConfig _cfg;
    mutable SemaphoreHandle_t _mutex = nullptr;
    mutable SemaphoreHandle_t _nvsMutex = nullptr;
    volatile bool _nvsReady = false;
};

extern ConfigManager configMgr;
