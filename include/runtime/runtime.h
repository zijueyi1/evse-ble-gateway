#pragma once

// The main loop's own work, one module per reason the loop exists.
//
// main.cpp keeps the schedule: what runs every iteration, what is gated on the
// uplink, and what is gated on the broker. Each function below does one thing
// and owns its own timers as file-scope state, so a cadence can be read and
// changed without scanning the loop body.

namespace runtime {

// Loop-iteration gap measurement plus the crash breadcrumb.
//
// Call first, every iteration. It is the thing that proves the loop was running
// before whatever comes next blocks it, so it must not sit behind another call.
void track_gap();

// Publish whether the charger is reachable, and push link health to any open
// WebSocket. Both are edge-triggered on the link's own state, so the cost when
// nothing changes is one comparison.
void track_availability();

// Once-per-minute, self-throttled maintenance: OTA image validation once the
// device has been up long enough to be trusted, and the boot-history timestamp
// patch once NTP has landed.
void housekeeping();

// MQTT-side cadences: re-arm Home Assistant discovery when the link has finished
// reading the charger's firmware version, drain one discovery entity per
// iteration, and publish the gateway telemetry sample once a minute.
//
// Call only while the broker connection is up; one entity per iteration is what
// keeps a wedged broker from turning a discovery burst into a many-second stall.
void pump_discovery_and_telemetry();

}  // namespace runtime
