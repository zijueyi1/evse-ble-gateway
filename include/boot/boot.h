#pragma once

// Boot-time modules. setup() is a numbered list of these, in the order they must
// run; each one either does its job or parks the device somewhere reachable.
//
// The order is the interface here. Bringing the uplink up before the services
// exist is deliberate (services bind to an interface that is already up), and
// initialising the radio before the uplink is deliberate in the other direction
// (the coexistence configuration belongs to both, and it is set once).

namespace boot {

// Console, version banner, running-partition report, then the two records that
// have to exist before anything else can crash: the previous boot's reason (with
// its heap evidence attached) and this boot's attempt counter. If this firmware
// has failed to reach a healthy state too many times in a row, say so — but do
// not try to swap partitions from here, it is too early to do that safely.
void report_and_record();

// Bring up the BLE host stack: name, MTU, transmit power, security capability.
// No connection is attempted here; that is the link task's job, started later.
void init_radio();

// Configure and start the uplink.
//
// Returns false when the device is now serving the setup portal instead of a
// live uplink — either because nothing is configured yet (first boot) or because
// a configured uplink failed and the bounded-retry fallback has taken over. In
// both cases setup() must stop: the services below assume an uplink that works.
bool bring_up_uplink();

// Start the network-facing services: HTTP, MQTT, WebSocket, the async server
// alongside it, and the telnet log sink.
void start_services();

// OTA: hostname, password (per-device default when none is configured), the four
// progress/error callbacks, and the listener itself.
void start_ota();

// Start the charger link: hand the configured address, GATT profile, model key,
// mains voltage, poll cadence and PIN to the link layer, which spawns its own
// task. Called last, because everything it reports goes somewhere.
void start_link();

}  // namespace boot
