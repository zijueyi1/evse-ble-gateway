// Uplink bring-up: coexistence tuning, the association attempt, and the two
// pieces of state that have to agree with it (the retry budget and the OTA
// image validation).
//
// The failure path is not an error return: it parks the device in the setup
// portal, which is the only place a user can fix a wrong password. That is why
// this returns bool and why setup() returns immediately on false — the services
// started later all assume a live interface.

#include <Arduino.h>
#include <WiFi.h>
#include <esp_coexist.h>
#include <esp_wifi.h>
#include <time.h>

#include "boot/boot.h"

#include "diag/log.h"
#include "model/charge_log.h"
#include "model/config.h"
#include "net/boot_fallback.h"
#include "net/net.h"

namespace boot {

bool bring_up_uplink() {
    // The retry counter has to be tagged before the first attempt: a warm reboot
    // from the fallback path resumes the count, a cold boot starts at zero.
    boot_fallback::initCounter();

#ifndef WB_ETH_W5500
    if (!configMgr.hasWiFi()) {
        boot_fallback::enterUnconfigured();
        return false;   // first boot: only the portal, nothing to retry
    }

    // Radio coexistence: WiFi and BLE share 2.4 GHz, and power save is what
    // makes BLE connections stall mid-poll. Both settings are one-way for the
    // life of the boot, so they are set before the first association.
    esp_wifi_set_ps(WIFI_PS_NONE);
    esp_coex_preference_set(ESP_COEX_PREFER_BALANCE);
    Log.println("[Radio] Coexistence: BALANCE, WiFi PS: OFF");
#endif  // !WB_ETH_W5500

    if (!net::begin()) {
        boot_fallback::enterAfterFailure();
        return false;
    }

    // Uplink is up: clear the retry budget and validate the running image. On
    // WiFi, begin() returns only after the address is acquired; on the Ethernet
    // build it returns once the driver starts, so validation there is deferred
    // to health::markHealthy() when the lease arrives.
    boot_fallback::onLinkUp();

    // SNTP, so boot-history entries get a wall-clock timestamp once sync lands
    // (a second or two after association). UTC, no further configuration.
    configTime(0, 0, "pool.ntp.org");

    charge_log::begin();   // load the persisted charge-interval ring

    // net::tick() drains the pending-mDNS flag; the initial bind has to happen
    // before the HTTP server and OTA start, both of which publish a name.
    net::tick();
    return true;
}

}  // namespace boot
