#pragma once

#include <Arduino.h>

class IPAddress {
public:
    String toString() const { return String("0.0.0.0"); }
};

class WiFiClient {
public:
    explicit operator bool() const { return false; }
    bool connected() const { return false; }
    void setNoDelay(bool) {}
    size_t printf(const char*, ...) { return 0; }
    IPAddress remoteIP() const { return {}; }
    void stop() {}
    int available() const { return 0; }
    int read() { return -1; }
    size_t write(uint8_t) { return 0; }
    size_t write(const uint8_t*, size_t) { return 0; }
};
