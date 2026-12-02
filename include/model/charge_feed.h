#pragma once

// Charge-interval capture: turns the status cache into session records.
//
// This is the one drain that must never be behind a connectivity check. A
// charge window is real whether or not a broker is listening, and the record is
// lost for good if the sample that opens or closes it is skipped — the ring
// buffer is the only copy. The internet-facing sinks (MQTT, WebSocket) are
// allowed to miss data; the recording must not.
namespace charge_feed {

// Sample the status and green-energy caches, feeding model/charge_log. Safe to
// call every loop iteration: each cache is only consumed on a sequence advance,
// and charge_log::tick() self-throttles its housekeeping.
void tick();

}  // namespace charge_feed
