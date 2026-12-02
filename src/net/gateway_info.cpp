// Gateway telemetry: one composed JSON document per minute, published to the
// broker's "gateway" subtopic.
//
// Two constraints shape it. First, the document is built by ~50 appends on the
// main task, so the buffer is pre-reserved to its observed size rather than
// grown in place — a realloc chain inside a 60 s timer shows up as loop_max_ms,
// the field this very payload reports. Second, several fields duplicate values
// that /api/status also exposes (chip temperature, boot reason, session count),
// because they are built by different code paths and Home Assistant entities
// read one or the other; changing one without the other leaves an entity stuck
// at zero, which is how #162 was found.

#include <Arduino.h>
#include <WiFi.h>
#include <ArduinoJson.h>

#include "net/gateway_info.h"

#include "diag/health.h"
#include "link/ble.h"
#include "model/charge_log.h"
#include "model/config.h"
#include "net/mqtt.h"
#include "net/net.h"
#include "ui/web.h"
#include "version.h"

namespace gateway_info {

void publish() {
    if (!mqttBridge.isConnected()) return;
    // Pre-reserve so the ~50 += appends below don't churn the heap
    // every 60 s on the main task. Observed size ~700-900 bytes;
    // 1024 covers comfortably with no realloc — avoids the same
    // repeated-append heap churn seen on large HTML/JSON builders.
    String json;
    json.reserve(1152);  // +reminder fields on top of the ~900 B base
    json = "{\"rssi\":";
    json += String(evseLink.rssi());
    json += ",\"ble_state\":\"";
    json += evseLink.stateStr();
    json += "\",\"tx\":";
    json += String(evseLink.txCount());
    json += ",\"rx\":";
    json += String(evseLink.rxCount());
    json += ",\"uptime\":";
    json += String(millis() / 1000);
    json += ",\"heap\":";
    json += String(ESP.getFreeHeap());
    // Min-ever heap is the fragmentation watermark. HA can graph this to
    // spot a slow leak before it hits the panic threshold.
    json += ",\"heap_min_ever\":";
    json += String((uint32_t)esp_get_minimum_free_heap_size());
    // Omitted on the Ethernet build (#62) — there's no radio link, and its
    // discovery entity (#56) isn't published there either.
    if (!net::isWired()) {
        json += ",\"wifi_rssi\":";
        json += String(WiFi.RSSI());
    }
    // Die temperature — MUST match the /api/status field so the MQTT
    // "Gateway Temperature" discovery entity (reads value_json.chip_temp) isn't
    // stuck at 0. This gateway payload is a separate builder from
    // buildStatusJson(), so the field has to be added in both. (#162)
    // chipTempJson() emits null on hardware without a real sensor (classic
    // ESP32/WROOM) so HA shows the sensor unavailable, not a fake value.
    json += ",\"chip_temp\":";
    json += chipTempJson();
    json += ",\"ip\":\"" + net::localIP().toString() + "\"";
    // Gateway-side firmware version (gateway, not the BLE module) — so HA
    // can show which build is running and alert on unexpected downgrade.
    json += ",\"fw\":\"" WB_VERSION "\"";
    // Reentry tripwire + token bucket — proof fields surfaced over
    // MQTT so HA can alarm if max_reentry ever rises above 1 (regression)
    // and graph tokens-remaining for rate-limit pressure.
    json += ",\"max_reentry\":";
    json += String((int)g_webMaxReentry);
    json += ",\"tokens\":";
    json += String(webTokensRemaining());
    // Longest main-loop iteration gap since boot — wedge tripwire.
    // Same shape as max_reentry. Healthy: < ~200 ms. Multi-second
    // values mean the main task was blocked (the reported wedge class).
    json += ",\"loop_max_ms\":";
    json += String((uint32_t)g_loopMaxMs);
    // Boot reason + per-firmware bad-boot count — same data /info badge
    // shows, now visible from HA. Useful for fleet monitoring.
    json += ",\"boot_reason\":\"";
    json += health::currentBootReasonStr();
    json += "\"";
    // BLE pause state — when the user "Released BLE for App", HA users
    // need to know polling has stopped (sensors will stale) and roughly
    // how long until it resumes.
    json += ",\"ble_paused\":";
    json += (evseLink.isPaused() ? "true" : "false");
    json += ",\"ble_pause_remaining_s\":";
    json += String(evseLink.pauseRemainingMs() / 1000);
    json += ",\"chg_grounding\":\"" + jsonEsc(evseLink.chargerGrounding()) + "\"";
    // Charger application firmware (the version Wallbox app shows) +
    // canonical project name from fw_v_ BAPI. Distinct from dev_fw
    // (the BLE radio module's firmware) — a field report flagged the
    // confusion when our HA "BLE Firmware" label was being compared
    // to the Wallbox app's charger-firmware number.
    json += ",\"chg_app_fw\":\"" + jsonEsc(evseLink.chargerAppFirmware()) + "\"";
    json += ",\"chg_project\":\"" + jsonEsc(evseLink.chargerProject()) + "\"";
    {
        int32_t sc = evseLink.chargerSessionCount();
        json += sc >= 0 ? (",\"chg_sessions\":" + String((int)sc))
                        : ",\"chg_sessions\":null";
    }
    json += ",\"chg_power_boost\":" + String((int)evseLink.chargerPowerBoost());
    json += ",\"chg_lock_state\":" + String((int)evseLink.chargerLockState());
    json += ",\"chg_net_ssid\":\"" + jsonEsc(evseLink.chargerNetworkSsid()) + "\"";
    json += ",\"chg_net_ip\":\"" + jsonEsc(evseLink.chargerNetworkIp()) + "\"";
    json += ",\"chg_net_signal\":" + String(evseLink.chargerNetworkSignal());
    json += ",\"dev_mfg\":\"" + jsonEsc(evseLink.deviceManufacturer()) + "\"";
    json += ",\"dev_model\":\"" + jsonEsc(evseLink.deviceModel()) + "\"";
    json += ",\"dev_fw\":\"" + jsonEsc(evseLink.deviceFirmware()) + "\"";
    json += ",\"dev_name\":\"" + jsonEsc(evseLink.deviceName()) + "\"";
    json += ",\"chg_sn\":\"" + jsonEsc(evseLink.chargerSerial()) + "\"";
    json += ",\"chg_mac\":\"" + jsonEsc(evseLink.chargerMac()) + "\"";
    // Charge-reminder engine (#127) — gateway-computed, consumed by the
    // HA next_scheduled_charge + plug_reminder discovery entities.
    {
        uint32_t nsc = evseLink.nextScheduledChargeEpoch();
        json += nsc ? (",\"next_scheduled_charge\":" + String(nsc))
                    : String(",\"next_scheduled_charge\":null");
        const uint32_t remLead = configMgr.reminderLeadMin();
        json += ",\"plug_reminder\":";
        json += evseLink.plugReminderActive(remLead) ? "true" : "false";
        // Lead window (min) so hosts can recompute the reminder against a
        // timezone-correct next charge (firmware next_scheduled_charge is UTC).
        json += ",\"rem_lead\":" + String((unsigned)remLead);
        // Manual-override (schedules/Eco-Smart paused) — the model-aware signal
        // (r_lse.control_mode) so the MQTT Schedule Paused sensor stops reading
        // r_dat.gen (green energy on the MAX Pro), which false-tripped on solar.
        json += ",\"schedule_paused\":" + String(evseLink.schedulePaused() ? "true" : "false");
    }
    // Charge-interval capture (#141) — gateway-computed; consumed by the HA
    // last_burst_energy + charge_log_count MQTT entities (parity with the
    // same fields on /api/status / the HACS integration).
    json += ",\"charging_now\":";
    json += charge_log::chargingNow() ? "true" : "false";
    json += ",\"last_burst_wh\":" + String((unsigned)charge_log::lastBurstWh());
    json += ",\"charge_log_count\":" + String((unsigned)charge_log::count());
    json += "}";
    mqttBridge.publishResponse("gateway", json);
}

}  // namespace gateway_info
