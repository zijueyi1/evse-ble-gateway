// Startup order and loop schedule. Nothing else.
//
// This file answers two questions and should never answer a third: what has to
// happen before the device is usable, and in what order does the loop service the
// subsystems. The bodies live in boot/ and runtime/.
//
// Reading setup() top to bottom is meant to be reading the boot sequence: console
// and records, configuration, radio, uplink (the one step that can park the device
// in the setup portal instead), services, OTA, then the charger link.
//
// Reading loop() top to bottom is meant to be reading the budget: prove the loop
// is alive, keep the console and the UI serviced, stop if there is no uplink,
// service the network, publish what the link produced, run the broker cadences,
// yield.

#include <Arduino.h>
#include <ArduinoOTA.h>

#include "boot/boot.h"
#include "diag/log.h"
#include "link/ble.h"
#include "model/charge_feed.h"
#include "model/config.h"
#include "net/boot_fallback.h"
#include "net/mqtt.h"
#include "net/net.h"
#include "net/publish_bridge.h"
#include "runtime/runtime.h"
#include "ui/web.h"
#include "ui/ws.h"

void setup() {
    // Console, version banner, running partition, plus the two records that must
    // exist before anything else in this file can fail: the previous boot's
    // reason and this boot's attempt counter.
    boot::report_and_record();

    configMgr.begin();

    // Device side of the radio. No connection is attempted: that is the link
    // task's job, and it does not start on a device with nothing configured.
    boot::init_radio();

    // The only step that can legitimately end setup() early. Returns false when
    // the device is now serving the setup portal — first boot, or a configured
    // uplink that failed and handed over to the bounded retry fallback.
    if (!boot::bring_up_uplink()) return;

    boot::start_services();
    boot::start_ota();

    // Last, because everything the link produces goes to a cache, a broker or a
    // page that has to exist first.
    boot::start_link();

    Log.println("[Main] Setup complete\n");
}

void loop() {
    // First, and unconditionally: this measures the gap between iterations, so it
    // has to run before anything that might block.
    runtime::track_gap();

    // Serviced in every state, including the setup portal: the portal is how a
    // user fixes a broken configuration, and the log sink is how they read what
    // went wrong without a cable.
    ArduinoOTA.handle();
    webServer.loop();
    Log.loop();

    // No uplink, or a boot-time failure parked us in the portal. Serving the
    // portal is all that is safe: MQTT, the WebSocket and the station-mode server
    // were never started this boot. A heal while the fallback is active reboots
    // into a clean bring-up rather than resuming half-initialised state, and a
    // runtime drop (services did start) never reaches this branch at all.
#ifdef WB_ETH_W5500
    const bool uplinkConfigured = true;              // no credentials to configure
#else
    const bool uplinkConfigured = configMgr.hasWiFi();
#endif
    if (!uplinkConfigured || !net::isConnected() || boot_fallback::active()) {
        boot_fallback::tick();
        delay(10);
        return;
    }

    net::tick();
    mqttBridge.loop();
    // Tells the link task whether queued responses are worth holding: with no
    // broker (integration-only setups) they would only fill the pending ring and
    // be dropped.
    evseLink.setMqttPubEnabled(mqttBridge.isConnected());
    wbws::loop();

    runtime::housekeeping();
    runtime::track_availability();

    // Charge-interval capture is ungated: a charge window is real whether or not a
    // broker is listening, and the ring is the only copy of it.
    charge_feed::tick();

    // Link caches to every egress sink. The bridge decides internally what is
    // MQTT-gated, so the web cache and the WebSocket keep working without a broker.
    publish_bridge::drain_always();

    if (mqttBridge.isConnected()) {
        runtime::pump_discovery_and_telemetry();
        publish_bridge::drain_when_mqtt_connected();
    }

    delay(10);
}
