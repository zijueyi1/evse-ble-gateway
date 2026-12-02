// Start the charger link — last, because everything it produces goes somewhere
// that must already exist: caches have consumers, discovery has a broker, and
// the link task starts polling the moment it is spawned.
//
// One deliberate absence: there is no yield callback. An earlier design pumped
// the OTA and MQTT loops from inside a BLE response wait, which was correct when
// commands ran on the main task. Commands now run on the link's own FreeRTOS
// task, so doing that again would drive PubSubClient, WiFiClient and lwip from
// two tasks at once — none of them are thread-safe, and the observed failure was
// an lwip pbuf assertion inside the link task (a corrupted pbuf freed twice).
// The original reason for the callback, keepalive starvation, is gone with the
// task split: the link's wait yields to the scheduler and the main loop keeps
// servicing its own timers.

#include <Arduino.h>

#include "boot/boot.h"

#include "diag/log.h"
#include "link/ble.h"
#include "model/config.h"

namespace boot {

void start_link() {
    if (!configMgr.hasBLE()) {
        Log.println("[Main] No link address configured — set it via the web UI or MQTT");
        return;
    }

    const WBConfig cfg = configMgr.snapshot();
    evseLink.begin(cfg.bleAddr.c_str());

    // A configured profile overrides discovery. Empty transmit characteristic
    // means the family answers on the write handle, which is the single-char
    // case; a set one selects the dual-char path.
    if (cfg.bleService.length() > 0 && cfg.bleChar.length() > 0) {
        evseLink.setUUIDs(cfg.bleService.c_str(), cfg.bleChar.c_str(),
                          cfg.bleTxChar.c_str());
    }
    evseLink.setChargerModel(cfg.chargerModel.c_str());
    evseLink.setMainsVoltage(cfg.mainsVoltage);
    evseLink.setStatusPollMs(cfg.statusPollMs);
    evseLink.setRealtimePollMs(cfg.realtimePollMs);
    if (cfg.blePin.length() > 0) {
        evseLink.setPin(cfg.blePin.c_str());
    }
}

}  // namespace boot
