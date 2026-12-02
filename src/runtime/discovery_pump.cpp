// Broker-side cadences: discovery and the telemetry sample.
//
// The one-entity-per-iteration rule is the whole point of this file. Home
// Assistant discovery publishes ~30 entities; doing that in a loop means ~30
// synchronous publishes in series, and against a broker that has briefly stopped
// draining, each one waits out its own timeout — an observed single pass cost
// tens of seconds of main-loop stall, which then shows up in loop_max_ms as if
// the firmware had wedged. Draining one entity per iteration bounds the cost of a
// stalled broker to one timeout per loop pass.

#include <Arduino.h>

#include "runtime/runtime.h"

#include "link/ble.h"
#include "net/gateway_info.h"
#include "net/mqtt.h"

namespace runtime {
namespace {

uint32_t lastTelemetryMs = 0;

constexpr uint32_t kTelemetryPeriodMs = 60000;

}  // namespace

void pump_discovery_and_telemetry() {
    // The link reads the charger's firmware version during its own bring-up, so
    // the discovery payload published at connect time carries a placeholder. When
    // that read lands, republish once: the Home Assistant device page then shows
    // the real firmware instead of the gateway's version.
    if (evseLink.discoveryStale()) {
        evseLink.clearDiscoveryStale();
        mqttBridge.sendDiscovery();
    }
    mqttBridge.tickDiscovery();

    const uint32_t now = millis();
    if (now - lastTelemetryMs >= kTelemetryPeriodMs) {
        lastTelemetryMs = now;
        gateway_info::publish();
    }
}

}  // namespace runtime
