#pragma once

#include "WiFiClient.h"

class WiFiServer {
public:
    explicit WiFiServer(uint16_t) {}
    void begin() {}
    void setNoDelay(bool) {}
    bool hasClient() const { return false; }
    WiFiClient available() { return {}; }
};
