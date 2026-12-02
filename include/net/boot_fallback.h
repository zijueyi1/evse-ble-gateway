#pragma once

// Boot-time link-failure fallback.
//
// When the configured uplink does not come up at boot, the device falls back to
// its setup access point so the settings can be corrected over the air instead
// of requiring a cable. That fallback is the only reachable state, so it has to
// be safe in both directions:
//
//   * A transient failure (router still booting after a power blip, congested
//     channel) must self-heal rather than strand the box in setup mode until
//     somebody power-cycles it.
//   * A permanent one (wrong password, decommissioned SSID) must NOT reboot in
//     a loop, because a reboot loop is indistinguishable from dead hardware and
//     also loses the access point a person is trying to use to fix it.
//
// The compromise: at most kMaxRetries retry-reboots, spaced kRetryMs apart, and
// none of them while a client is associated with the setup access point (somebody
// is mid-fix). The counter lives in RTC memory so it survives the very reboot it
// schedules, and is cleared the moment the uplink comes up.
namespace boot_fallback {

// Prepare the retry counter. Call once, before the uplink is brought up: RTC
// memory holds garbage until tagged, so the tag decides between "resume the
// count from the last boot" and "this is a cold boot".
void initCounter();

// Uplink came up at boot. Clears the retry budget and validates the running
// firmware image if the link is already usable.
void onLinkUp();

// First boot: no uplink is configured yet. Serves the setup portal; no retry is
// armed, because there is nothing to retry.
void enterUnconfigured();

// Configured uplink failed at boot. Serves the setup portal and arms a
// retry-reboot if the budget allows it.
void enterAfterFailure();

// True while the device is serving the portal because a configured uplink failed
// at boot (as opposed to first boot). Services that need the uplink were never
// started, so the caller must not fall through to them even if the link heals
// asynchronously.
bool active();

// Called every loop iteration while the fallback is active. Reboots when the
// link healed (to redo the uplink bring-up cleanly) or when the grace period
// expired with nobody on the access point.
void tick();

}  // namespace boot_fallback
