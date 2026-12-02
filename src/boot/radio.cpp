// BLE host stack initialisation — the device side, not the charger side.
//
// Nothing here connects to anything: it names the radio, sizes the MTU, sets
// transmit power and declares the security capability. The connection state
// machine lives in link/ and is started later (boot::start_link), because on a
// device with nothing configured the link must never start at all.

#include <Arduino.h>
#include <NimBLEDevice.h>

#include "boot/boot.h"

#include "diag/log.h"

namespace boot {

void init_radio() {
    NimBLEDevice::init("EVSE-GW");
    // 247 rather than the 517 maximum: every charger seen so far accepts 247,
    // and a larger value costs heap per connection for no measured gain.
    NimBLEDevice::setMTU(247);
    NimBLEDevice::setPower(ESP_PWR_LVL_P9);   // +9 dBm, the maximum
    NimBLEDevice::setSecurityAuth(true, true, true);

    // KeyboardOnly is the capability that works across both generations of both
    // charger families: a newer unit shows a passcode in its app that the user
    // copies into our PIN field, and we answer onPassKeyRequest() with it; an
    // older one has no passcode, and the BLE spec falls back to Just Works
    // because the peer cannot express input. NoInputNoOutput would break the
    // first case, KeyboardDisplay would demand a display we do not have.
    NimBLEDevice::setSecurityIOCap(BLE_HS_IO_KEYBOARD_ONLY);

    Log.println("[BLE] TX power: +9 dBm, IO cap: KeyboardOnly");
}

}  // namespace boot
