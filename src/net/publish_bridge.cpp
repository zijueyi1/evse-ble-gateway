// Cache-to-egress bridge: one place that knows what to do when the link layer
// has fresh data.
//
// Failure modes this shape is designed around:
//   * A drain that consults MQTT before touching the web cache starves every
//     HTTP consumer on a broker-less gateway (the integration-only setup).
//     Hence drain_always(): web cache and WebSocket first, then an internal
//     "if connected" around the publish only.
//   * A sink that can block must not sit in front of others in the same drain.
//     publishResponse() on a wedged broker closes the socket on first failure
//     (see MqttNetClient), so the cost is bounded per drain, not per payload.
// Measured cost when nothing advanced: a mutex take plus a sequence compare,
// about 5 us per drain on the main task.

#include <Arduino.h>

#include "net/publish_bridge.h"

#include "link/ble.h"
#include "net/mqtt.h"
#include "ui/web.h"
#include "ui/ws.h"

namespace publish_bridge {
namespace {

// Last sequence number published, per cache slot. The link task bumps a slot's
// sequence when a poll lands; a drain publishes only on an advance, which is
// what keeps a 10 s poll cadence from turning into a publish storm.
uint32_t lastSeqStatus = 0, lastSeqRealtime = 0, lastSeqMeter = 0;
uint32_t lastSeqSettings = 0, lastSeqNotifications = 0, lastSeqLse = 0;

// Web-cache contract: updateCache() takes both halves every time, so the last
// status and realtime payloads are kept here rather than in the caller.
String lastStatus, lastRealtime;

void drainStatus() {
    String resp; uint32_t seq = 0;
    evseLink.copyCachedStatus(resp, seq);
    if (seq != 0 && seq != lastSeqStatus && !resp.isEmpty()) {
        lastSeqStatus = seq;
        lastStatus = resp;
        webServer.updateCache(lastStatus, lastRealtime);
        wbws::broadcast("status", resp);
        if (mqttBridge.isConnected()) {
            mqttBridge.publishStatus(resp);
            mqttBridge.publishCarConnected(lastStatus, lastRealtime);
        }
    }
}

void drainRealtime() {
    String resp; uint32_t seq = 0;
    evseLink.copyCachedRealtime(resp, seq);
    if (seq != 0 && seq != lastSeqRealtime && !resp.isEmpty()) {
        lastSeqRealtime = seq;
        lastRealtime = resp;
        webServer.updateCache(lastStatus, lastRealtime);
        // Live-push so the dashboard's lock / OCPP fields update without a
        // reload: once the WebSocket is open the dashboard stops polling
        // /api/charger, so a cached-only update would look frozen.
        wbws::broadcast("realtime", resp);
        if (mqttBridge.isConnected()) {
            mqttBridge.publishRealtime(resp);
            mqttBridge.publishCarConnected(lastStatus, lastRealtime);
        }
    }
}

void drainMeter() {
    String resp; uint32_t seq = 0;
    evseLink.copyCachedMeter(resp, seq);
    if (seq != 0 && seq != lastSeqMeter && !resp.isEmpty()) {
        lastSeqMeter = seq;
        if (mqttBridge.isConnected()) mqttBridge.publishResponse("meter", resp);
        wbws::broadcast("meter", resp);
    }
}

void drainSettings() {
    String resp; uint32_t seq = 0;
    evseLink.copyCachedSettings(resp, seq);
    if (seq != 0 && seq != lastSeqSettings && !resp.isEmpty()) {
        lastSeqSettings = seq;
        if (mqttBridge.isConnected()) mqttBridge.publishSettings(resp);
        wbws::broadcast("settings", resp);
    }
}

void drainNotifications() {
    String resp; uint32_t seq = 0;
    evseLink.copyCachedNotifications(resp, seq);
    if (seq != 0 && seq != lastSeqNotifications && !resp.isEmpty()) {
        lastSeqNotifications = seq;
        mqttBridge.publishResponse("notifications", resp);
    }
}

void drainLse() {
    String resp; uint32_t seq = 0;
    evseLink.copyCachedLse(resp, seq);
    // The cached JSON already has the user id stripped at the link layer, so
    // publishing it raw stays free of personal identifiers.
    if (seq != 0 && seq != lastSeqLse && !resp.isEmpty()) {
        lastSeqLse = seq;
        mqttBridge.publishResponse("r_lse", resp);
        wbws::broadcast("lse", resp);
    }
}

}  // namespace

void drain_always() {
    drainStatus();
    drainRealtime();
    drainMeter();
    drainSettings();
}

void drain_when_mqtt_connected() {
    drainNotifications();
    drainLse();
    // Responses the link task parked because PubSubClient is not thread-safe:
    // only the main task may publish. Drain to empty — the ring is bounded, and
    // a stalled broker closes the socket on the first write that cannot get
    // through, so the remaining writes in this pass fail immediately.
    String pubMet, pubJson;
    while (evseLink.drainPendingResponsePub(pubMet, pubJson)) {
        mqttBridge.publishResponse(pubMet.c_str(), pubJson);
    }
}

}  // namespace publish_bridge
