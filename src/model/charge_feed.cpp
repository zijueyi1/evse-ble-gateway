// Charge-interval capture — the model-side consumer of the status cache.
//
// Order matters here and is the whole reason this is one function rather than
// two drains: the green-energy sample (r_lse) has to land BEFORE the status
// sample (r_dat), because a session that opens on this tick baselines its
// energy against the freshest green reading available. Feeding them in the
// other order records a burst against the previous tick's green value, which
// shows up as a systematically short session.

#include <Arduino.h>
#include <ArduinoJson.h>

#include "model/charge_feed.h"

#include "link/ble.h"
#include "model/charge_log.h"

namespace charge_feed {
namespace {

uint32_t lastStatusSeq = 0;
uint32_t lastLseSeq = 0;

void feedGreenEnergy() {
    String lse; uint32_t seq = 0;
    evseLink.copyCachedLse(lse, seq);
    if (seq == 0 || seq == lastLseSeq || lse.isEmpty()) return;
    lastLseSeq = seq;
    JsonDocument doc;
    if (deserializeJson(doc, lse) != DeserializationError::Ok) return;
    JsonVariantConst green = doc["r"]["green_energy"];
    if (!green.isNull()) charge_log::onLseGreen(green.as<double>());
}

void feedStatus() {
    String status; uint32_t seq = 0;
    evseLink.copyCachedStatus(status, seq);
    if (seq == 0 || seq == lastStatusSeq || status.isEmpty()) return;
    lastStatusSeq = seq;
    charge_log::onRealtime(status);
}

}  // namespace

void tick() {
    feedGreenEnergy();
    feedStatus();
    // Housekeeping runs unconditionally, even when both sequences are frozen
    // (a stalled poll). That is exactly the case where a burst left open must
    // be closed: a mid-charge BLE stall or reboot would otherwise silently
    // drop the window. Self-throttled inside charge_log.
    charge_log::tick((uint32_t)time(nullptr));
}

}  // namespace charge_feed
