#pragma once

#include <Arduino.h>

// Gateway die-temperature as a JSON value. ESP32-S3/S2/C3/C6 have a usable
// internal temperature sensor; the classic ESP32 (WROOM — future esp32dev
// target, #154) does NOT — temperatureRead() there returns a fixed/garbage value
// (~53.3 °C). So emit the real reading only where it's meaningful, else JSON
// `null` so HA shows the "Gateway Temperature" sensor as unavailable instead of a
// misleading number. Shared by /api/status (web.cpp) and the MQTT gateway
// payload (main.cpp) so both stay consistent.
inline String chipTempJson() {
#if defined(CONFIG_IDF_TARGET_ESP32S3) || defined(CONFIG_IDF_TARGET_ESP32S2) || \
    defined(CONFIG_IDF_TARGET_ESP32C3) || defined(CONFIG_IDF_TARGET_ESP32C6)
    float t = temperatureRead();
    // temperatureRead() can transiently return NaN/inf; String(NaN,1) serialises
    // to "nan", which is INVALID JSON and breaks the whole gateway payload for HA
    // ("Invalid state message ''"). Emit null on a bad read instead.
    if (isnan(t) || isinf(t)) return String("null");
    return String(t, 1);
#else
    return String("null");
#endif
}

// Escape a device-reported string for safe interpolation into the hand-built
// gateway / status JSON (these use += concatenation, not a serializer). A stray
// quote/backslash or control char — a partial BLE read, or an odd WiFi SSID —
// would otherwise produce invalid JSON that HA can't parse. Quotes/backslashes
// are escaped; control chars are dropped.
inline String jsonEsc(const String& s) {
    String out;
    out.reserve(s.length() + 8);
    for (size_t i = 0; i < s.length(); i++) {
        char c = s[i];
        if (c == '"' || c == '\\') { out += '\\'; out += c; }
        else if ((uint8_t)c >= 0x20)  out += c;   // drop control chars (< 0x20)
    }
    return out;
}

// Web server for configuration UI.
// In AP mode: captive portal for initial WiFi/MQTT/BLE setup.
// In STA mode: config page accessible at device IP.

class HttpFrontend {
public:
    // Start in AP mode (captive portal) — no WiFi config yet
    void beginAP();

    // Start in STA mode — config page on local network
    void beginSTA();

    // Call from main loop
    void loop();

    // Update cached charger data (called from main loop after BLE poll)
    void updateCache(const String& status, const String& realtime);

    // Check if user submitted config and wants to reboot
    bool shouldReboot() const { return _rebootRequested; }

    void requestReboot() { _rebootRequested = true; }

    // Lets htmlHead() decide whether to render the boot overlay. In AP /
    // setup mode there is no BLE link to wait for, so the overlay would
    // never dismiss and the setup page would appear stuck. That was hit in
    // the field, on a fresh USB-flash of an early release.
    bool isAPMode() const { return _apMode; }

private:
    bool _rebootRequested = false;
    bool _apMode = false;
};

extern HttpFrontend webServer;

// Proof fields the HTTP server keeps for its own diagnostics and that the MQTT
// gateway payload also reports, so a Home Assistant alarm can fire on a value
// that only a serial console could otherwise see.
//
// g_webMaxReentry latches the deepest re-entry into HttpFrontend::loop() ever
// observed. Healthy is 1; anything above means a handler pumped the server's
// client loop from inside itself.
extern volatile int g_webMaxReentry;

// g_loopLastMs / g_loopMaxMs track main-loop iteration gaps: the last
// timestamp the loop reached and the worst gap seen since boot. Multi-second
// values mean the main task was blocked; ~0.2 s is normal.
extern volatile uint32_t g_loopLastMs;
extern volatile uint32_t g_loopMaxMs;

// Tokens left in the bucket that rate-limits the serialised link resource.
// Exposed for diagnostics: a persistently empty bucket says a client is
// hammering /api/command.
int webTokensRemaining();
