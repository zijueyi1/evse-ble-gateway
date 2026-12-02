#pragma once

#include <algorithm>
#include <cctype>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

#include "freertos/portmacro.h"

class String {
public:
    String() = default;
    String(const char* cstr) : s_(cstr ? cstr : "") {}
    String(const char* cstr, unsigned int len)
        : s_(cstr ? std::string(cstr, len) : std::string()) {}
    String(const String&) = default;
    String(String&&) noexcept = default;
    explicit String(char c) : s_(1, c) {}
    explicit String(int v) : s_(std::to_string(v)) {}
    explicit String(unsigned int v) : s_(std::to_string(v)) {}
    explicit String(long v) : s_(std::to_string(v)) {}
    explicit String(unsigned long v) : s_(std::to_string(v)) {}

    String& operator=(const String&) = default;
    String& operator=(String&&) noexcept = default;
    String& operator=(const char* cstr) {
        s_ = cstr ? cstr : "";
        return *this;
    }

    bool reserve(unsigned int size) {
        s_.reserve(size);
        return true;
    }

    unsigned int length() const { return static_cast<unsigned int>(s_.size()); }
    bool isEmpty() const { return s_.empty(); }
    void clear() { s_.clear(); }
    const char* c_str() const { return s_.c_str(); }
    const std::string& std_str() const { return s_; }

    char operator[](unsigned int idx) const {
        return idx < s_.size() ? s_[idx] : '\0';
    }

    bool concat(const String& o) { s_.append(o.s_); return true; }
    bool concat(const char* p) {
        if (!p) return false;
        s_.append(p);
        return true;
    }
    bool concat(const char* p, unsigned int len) {
        if (!p) return false;
        s_.append(p, len);
        return true;
    }
    bool concat(char c) { s_.push_back(c); return true; }
    bool concat(int v) { s_.append(std::to_string(v)); return true; }
    bool concat(unsigned int v) { s_.append(std::to_string(v)); return true; }
    bool concat(long v) { s_.append(std::to_string(v)); return true; }
    bool concat(unsigned long v) { s_.append(std::to_string(v)); return true; }

    String& operator+=(const String& o) { concat(o); return *this; }
    String& operator+=(const char* p) { concat(p); return *this; }
    String& operator+=(char c) { concat(c); return *this; }
    String& operator+=(int v) { concat(v); return *this; }
    String& operator+=(unsigned int v) { concat(v); return *this; }
    String& operator+=(long v) { concat(v); return *this; }
    String& operator+=(unsigned long v) { concat(v); return *this; }

    bool operator==(const String& o) const { return s_ == o.s_; }
    bool operator!=(const String& o) const { return s_ != o.s_; }
    bool operator==(const char* p) const { return p ? (s_ == p) : s_.empty(); }
    bool operator!=(const char* p) const { return !(*this == p); }

    void trim() {
        size_t first = 0;
        while (first < s_.size() && std::isspace(static_cast<unsigned char>(s_[first]))) {
            ++first;
        }
        size_t last = s_.size();
        while (last > first && std::isspace(static_cast<unsigned char>(s_[last - 1]))) {
            --last;
        }
        s_ = s_.substr(first, last - first);
    }

    long toInt() const { return std::atol(s_.c_str()); }
    float toFloat() const { return std::strtof(s_.c_str(), nullptr); }

    void toLowerCase() {
        for (char& c : s_) {
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        }
    }

    int indexOf(char ch) const {
        size_t pos = s_.find(ch);
        return pos == std::string::npos ? -1 : static_cast<int>(pos);
    }

    int indexOf(const char* sub) const {
        if (!sub) return -1;
        size_t pos = s_.find(sub);
        return pos == std::string::npos ? -1 : static_cast<int>(pos);
    }

    int indexOf(const String& sub) const {
        size_t pos = s_.find(sub.s_);
        return pos == std::string::npos ? -1 : static_cast<int>(pos);
    }

    String substring(unsigned int beginIdx) const {
        if (beginIdx >= s_.size()) return String();
        return String(s_.substr(beginIdx).c_str());
    }

    String substring(unsigned int beginIdx, unsigned int endIdx) const {
        if (beginIdx >= s_.size() || endIdx <= beginIdx) return String();
        return String(s_.substr(beginIdx, endIdx - beginIdx).c_str());
    }

private:
    std::string s_;
};

inline String operator+(const String& a, const String& b) {
    String out(a);
    out += b;
    return out;
}

inline String operator+(const String& a, const char* b) {
    String out(a);
    out += b;
    return out;
}

inline String operator+(const char* a, const String& b) {
    String out(a);
    out += b;
    return out;
}

class Print {
public:
    virtual ~Print() = default;
    virtual size_t write(uint8_t c) = 0;
    virtual size_t write(const uint8_t* buf, size_t size) {
        size_t written = 0;
        for (size_t i = 0; i < size; ++i) {
            written += write(buf[i]);
        }
        return written;
    }
    size_t print(const char* s) {
        if (!s) return 0;
        return write(reinterpret_cast<const uint8_t*>(s), std::strlen(s));
    }
    size_t println(const char* s = "") {
        size_t n = print(s);
        n += write(static_cast<uint8_t>('\n'));
        return n;
    }
    size_t printf(const char* fmt, ...) {
        char stackBuf[256];
        va_list ap;
        va_start(ap, fmt);
        va_list apCopy;
        va_copy(apCopy, ap);
        int needed = std::vsnprintf(stackBuf, sizeof(stackBuf), fmt, ap);
        va_end(ap);
        if (needed < 0) {
            va_end(apCopy);
            return 0;
        }
        size_t ulen = static_cast<size_t>(needed);
        if (ulen < sizeof(stackBuf)) {
            va_end(apCopy);
            return write(reinterpret_cast<const uint8_t*>(stackBuf), ulen);
        }
        std::string dyn(ulen + 1, '\0');
        std::vsnprintf(&dyn[0], dyn.size(), fmt, apCopy);
        va_end(apCopy);
        return write(reinterpret_cast<const uint8_t*>(dyn.data()), ulen);
    }
};

class SerialClass : public Print {
public:
    size_t write(uint8_t) override { return 1; }
    size_t write(const uint8_t*, size_t len) override { return len; }
};

class EspClass {
public:
    uint64_t getEfuseMac() const;
};

extern SerialClass Serial;
extern EspClass ESP;

uint32_t millis();
void delay(uint32_t ms);

namespace host_stub {
void resetAll();
void setMillis(uint32_t ms);
void setEfuseMac(uint64_t mac);

// EvseLink test controls
void setBleCharging(bool charging);
void setBleSchedulePaused(bool paused);
void setBlePlusFamily(bool plusFamily);
void setBleLegacyPulsar(bool legacy, uint32_t usid = 0);
void setBleChargerProject(const char* project);
void setBleMaxCurrentCeiling(int32_t amps);
void clearEnqueuedRequests();
size_t enqueuedRequestCount();
const char* enqueuedMet(size_t index);
const char* enqueuedPar(size_t index);

// Preferences (NVS) test controls
void resetNvs();
void setNvsOpenFail(const char* ns, bool fail);
void setNvsWriteFailKey(const char* key, bool fail);
void nvsSeedString(const char* ns, const char* key, const char* val);
void nvsSeedUShort(const char* ns, const char* key, uint16_t val);
void nvsSeedULong(const char* ns, const char* key, uint32_t val);
void nvsSeedBool(const char* ns, const char* key, bool val);
}  // namespace host_stub
