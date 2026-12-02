// Slow, self-throttled maintenance. Nothing here is urgent; all of it must
// happen eventually.
//
// Two jobs, both of which have a "too early" hazard:
//
//   * Image validation. Marking the running image good is what cancels an OTA
//     rollback, so it must not happen before the device has proved it can hold an
//     uplink — hence the 30 s floor as well as the connectivity check.
//   * Boot-history timestamp. Records are written at boot with no clock (NTP has
//     not landed yet), so the wall-clock time is patched in later. One a minute
//     is plenty: the patch is a no-op once it has succeeded.

#include <Arduino.h>

#include "runtime/runtime.h"

#include "diag/health.h"
#include "net/net.h"

namespace runtime {
namespace {

uint32_t lastBootTimePatchMs = 0;

constexpr uint32_t kTrustFloorMs = 30000;
constexpr uint32_t kBootTimePatchPeriodMs = 60000;

}  // namespace

void housekeeping() {
    if (!health::isHealthy() && net::isConnected() && millis() > kTrustFloorMs) {
        health::markHealthy();
    }

    const uint32_t now = millis();
    if (now - lastBootTimePatchMs >= kBootTimePatchPeriodMs) {
        lastBootTimePatchMs = now;
        health::updateBootTimeIfPossible();
    }
}

}  // namespace runtime
