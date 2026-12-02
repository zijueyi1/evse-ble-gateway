// Boot-time link-failure fallback — see net/boot_fallback.h for the contract.
//
// Failure modes this state machine is built around (all observed in the field):
//   * A configured uplink fails at boot because the router is still starting
//     after a power cut. The device parks in setup mode and stays there until
//     somebody notices and power-cycles it.
//   * Fixing that with an unconditional reboot loop makes a wrong password
//     fatal: the device reboots every few minutes, drops the setup access point
//     mid-configuration, and looks like dead hardware.
//   * The access point leaves the station interface up, so the driver's own
//     auto-reconnect can heal the link *after* the failure path already
//     returned from setup(). Half-initialised state is worse than a clean boot,
//     so a heal during the fallback triggers a reboot rather than a resume.

#include <Arduino.h>
#include <WiFi.h>
#include <esp_ota_ops.h>

#include "net/boot_fallback.h"

#include "diag/log.h"
#include "net/net.h"
#include "ui/web.h"

namespace boot_fallback {
namespace {

// Cold-boot tag. RTC no-init memory is undefined until something writes it, so
// a magic word distinguishes "resume the count" from "start at zero".
constexpr uint32_t kMagicValue = 0xA9F1B007UL;
constexpr uint32_t kMaxRetries = 3;
constexpr uint32_t kRetryMs    = 5UL * 60UL * 1000UL;  // 5 min of portal time

RTC_NOINIT_ATTR uint32_t retries;
RTC_NOINIT_ATTR uint32_t magic;

uint32_t rebootAtMs = 0;      // 0 = no retry-reboot armed
bool inFailureFallback = false;

void rebootAfterBriefDelay(const char* why) {
    Log.println(why);
    delay(50);   // let the log line reach the console before the reset
    ESP.restart();
}

}  // namespace

void initCounter() {
    if (magic != kMagicValue) {
        magic   = kMagicValue;
        retries = 0;
    }
}

void onLinkUp() {
    retries = 0;
    // Validate the running image now that the link is usable. On an Ethernet
    // build the driver returns before link/DHCP, so this only fires for WiFi;
    // the Ethernet path validates from health::markHealthy() once the lease is
    // up and the device has been up 30 s.
    if (net::isConnected()) {
        esp_ota_mark_app_valid_cancel_rollback();
        Log.println("[OTA] Firmware validated (network OK)");
    }
}

void enterUnconfigured() {
    Log.println("[Main] No uplink configured — starting setup portal");
    webServer.beginAP();
    // Loop() sees active()==false and keeps serving the portal forever: there
    // is nothing to retry until an uplink is configured.
}

void enterAfterFailure() {
    Log.println("[Main] Uplink failed — starting setup portal for reconfiguration");
    webServer.beginAP();
    inFailureFallback = true;
    if (retries < kMaxRetries) {
        retries++;
        rebootAtMs = millis() + kRetryMs;
        Log.printf("[Main] Armed uplink retry-reboot in %u s (attempt %u/%u)\n",
                   (unsigned)(kRetryMs / 1000), (unsigned)retries, (unsigned)kMaxRetries);
    } else {
        Log.println("[Main] Uplink retry budget exhausted — staying in setup mode");
    }
}

bool active() {
    return inFailureFallback;
}

void tick() {
    if (!inFailureFallback || retries >= kMaxRetries) return;

    if (net::isConnected()) {
        // Healed asynchronously on the still-up station interface. The services
        // above never started this boot, so reboot and run the normal path.
        rebootAfterBriefDelay("[Main] Uplink healed during fallback — rebooting for a clean bring-up");
    }
    if (rebootAtMs == 0) return;

    if (WiFi.softAPgetStationNum() > 0) {
        // Somebody is configuring the device. Push the deadline out instead of
        // pulling the portal out from under them.
        rebootAtMs = millis() + kRetryMs;
        return;
    }
    if ((int32_t)(millis() - rebootAtMs) >= 0) {
        rebootAfterBriefDelay("[Main] Fallback grace elapsed with no client — rebooting to retry the uplink");
    }
}

}  // namespace boot_fallback
