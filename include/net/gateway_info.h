#pragma once

// Gateway telemetry published to the broker's "gateway" subtopic every minute.
//
// This payload is the fleet-health channel: radio state, heap watermarks, boot
// reason, loop wedge evidence, plus the charger identity fields Home Assistant
// shows on the device page. It is separate from the status/realtime payloads,
// which are raw link responses — this one is composed by the gateway from its
// own state, so nothing here is pass-through data.
namespace gateway_info {

// Publish once. No-op when the broker is down: this is a periodic sample, so
// dropping one is harmless and blocking on a reconnect here would stall the
// main loop, which is the very thing the loop_max_ms field reports on.
void publish();

}  // namespace gateway_info
