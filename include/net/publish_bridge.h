#pragma once

// Drains the link-layer caches into every egress sink.
//
// The link task (link/ble.cpp) owns all polling: each poll lands in a
// mutex-protected cache slot and bumps that slot's sequence number. Nothing in
// the link layer knows or cares who consumes the data. This module is the
// consumer side — it notices an advanced sequence and pushes the payload to the
// web cache, the WebSocket and MQTT.
//
// The split between drain_always() and drain_when_mqtt_connected() is the
// important part, and it is not an optimisation. The web cache and the
// WebSocket feed /api/charger, which both the dashboard and the Home Assistant
// integration read; the MQTT publish is one sink among several. An earlier
// revision drained everything behind "if (mqtt connected)", so a gateway with
// no broker — the supported integration-only setup — served null status to
// every HTTP consumer. The always-drain group therefore never consults MQTT,
// and each drain gates only its own publish.
namespace publish_bridge {

// Status, realtime, meter and settings. Always runs; each payload reaches the
// web cache and the WebSocket unconditionally.
void drain_always();

// Notifications and the green-energy (r_lse) sample, which have no HTTP or
// WebSocket consumer, plus the queue of responses the link task parked for
// publishing. Call only while the broker connection is up.
void drain_when_mqtt_connected();

}  // namespace publish_bridge
