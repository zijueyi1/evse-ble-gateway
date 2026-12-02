#pragma once

#include <Arduino.h>
#include <string>

class Preferences {
public:
    bool begin(const char* name, bool readOnly = false);
    void end();
    bool clear();
    bool isKey(const char* key);
    bool remove(const char* key);

    size_t putString(const char* key, const char* value);
    size_t putString(const char* key, const String& value);
    size_t putUShort(const char* key, uint16_t value);
    size_t putULong(const char* key, uint32_t value);
    size_t putBool(const char* key, bool value);
    size_t putUChar(const char* key, uint8_t value);
    size_t putInt(const char* key, int32_t value);

    String getString(const char* key, const String& defaultValue = String());
    uint16_t getUShort(const char* key, uint16_t defaultValue = 0);
    uint32_t getULong(const char* key, uint32_t defaultValue = 0);
    bool getBool(const char* key, bool defaultValue = false);
    uint8_t getUChar(const char* key, uint8_t defaultValue = 0);
    int32_t getInt(const char* key, int32_t defaultValue = 0);

private:
    std::string ns_;
    bool open_ = false;
    bool readOnly_ = false;
};
