// OTA listener: identity, credential, callbacks.
//
// The password is either the web password (when one is configured) or a
// per-device default derived from the MAC. Both are why the log line says which
// rule was used and never prints the value: users paste boot logs into issues,
// and a printed OTA password is a remote-flash credential on a public page.
//
// The upload handler pauses the charger link at FILE_START (see ui/), because a
// BLE poll in flight during a flash write is a watchdog reset with the image
// half written.

#include <Arduino.h>
#include <ArduinoOTA.h>
#include <WiFi.h>

#include "boot/boot.h"

#include "diag/log.h"
#include "model/config.h"

namespace boot {
namespace {

String deriveOtaPassword(const WBConfig& cfg) {
    if (cfg.authPass.length() > 0) return cfg.authPass;

    uint8_t mac[6];
    WiFi.macAddress(mac);
    char hex[13];
    snprintf(hex, sizeof(hex), "%02x%02x%02x%02x%02x%02x",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return "evse-" + String(hex).substring(6);   // last 6 hex digits are the unique part
}

}  // namespace

void start_ota() {
    ArduinoOTA.setHostname("evse-gw");

    const WBConfig cfg = configMgr.snapshot();
    const String password = deriveOtaPassword(cfg);
    ArduinoOTA.setPassword(password.c_str());

    if (cfg.authPass.length() > 0) {
        Log.println("[OTA] Password: same as the web login password (masked)");
    } else {
        Log.println("[OTA] Password: 'evse-' + last 6 hex digits of the WiFi MAC (masked, shown on /api/status)");
    }

    ArduinoOTA.onStart([]() { Log.println("[OTA] Update starting..."); });
    ArduinoOTA.onEnd([]() { Log.println("[OTA] Update complete!"); });
    ArduinoOTA.onProgress([](unsigned int progress, unsigned int total) {
        Log.printf("[OTA] %u%%\r", (progress * 100) / total);
    });
    ArduinoOTA.onError([](ota_error_t error) { Log.printf("[OTA] Error: %u\n", error); });

    ArduinoOTA.begin();
    Log.println("[OTA] Ready");
}

}  // namespace boot
