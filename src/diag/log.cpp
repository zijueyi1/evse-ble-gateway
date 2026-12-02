#include "diag/log.h"

#include <stdlib.h>
#include <string.h>

TelnetLog Log;

void TelnetLog::begin(uint16_t port) {
    _server = new WiFiServer(port);
    _server->begin();
    _server->setNoDelay(true);
    Serial.printf("[Telnet] Listening on port %u\n", port);
}

void TelnetLog::loop() {
    if (!_server) return;

    // Accept new connections
    if (_server->hasClient()) {
        WiFiClient incoming = _server->available();
        int slot = -1;
        for (int i = 0; i < MAX_CLIENTS; i++) {
            if (!_clients[i] || !_clients[i].connected()) {
                slot = i;
                break;
            }
        }
        if (slot >= 0) {
            _clients[slot] = incoming;
            _clients[slot].setNoDelay(true);
            _clients[slot].printf("=== Wallbox Gateway telnet log ===\r\n");
            Serial.printf("[Telnet] Client connected from %s (slot %d)\n",
                incoming.remoteIP().toString().c_str(), slot);
        } else {
            incoming.printf("Max clients reached, goodbye.\r\n");
            incoming.stop();
        }
    }

    // Clean up disconnected clients and discard input from live ones
    _clientCount = 0;
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!_clients[i]) continue;
        if (!_clients[i].connected()) {
            _clients[i].stop();
            continue;
        }
        _clientCount++;
        while (_clients[i].available()) _clients[i].read();
    }
}

// Telnet RFC 854 requires CRLF for line endings. Serial Monitor / IDE
// terminals are forgiving with LF-only, but raw TCP clients on Windows
// (built-in telnet.exe, PowerShell, etc.) render unreadably without it.
// We mirror raw bytes to Serial, but inject \r before any unpaired \n
// when writing to telnet clients.

size_t TelnetLog::write(uint8_t c) {
    Serial.write(c);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (_clients[i] && _clients[i].connected()) {
            if (c == '\n' && _lastByte != '\r') _clients[i].write('\r');
            _clients[i].write(c);
        }
    }
    _lastByte = c;
    // Append to the in-RAM ring buffer (raw byte — no CR injection, so
    // /api/logs returns clean LF-terminated text the web can render).
    portENTER_CRITICAL(&_bufMux);
    _buf[_head] = (char)c;
    _head = (_head + 1) % BUFFER_SIZE;
    if (_head == 0) _wrapped = true;
    portEXIT_CRITICAL(&_bufMux);
    return 1;
}

size_t TelnetLog::write(const uint8_t* buf, size_t len) {
    if (!buf || len == 0) return 0;
    Serial.write(buf, len);
    for (int i = 0; i < MAX_CLIENTS; i++) {
        if (!_clients[i] || !_clients[i].connected()) continue;
        size_t start = 0;
        uint8_t prev = _lastByte;
        for (size_t j = 0; j < len; j++) {
            if (buf[j] == '\n' && prev != '\r') {
                if (j > start) _clients[i].write(buf + start, j - start);
                _clients[i].write('\r');
                start = j;  // re-emit the \n below as part of next run
            }
            prev = buf[j];
        }
        if (start < len) _clients[i].write(buf + start, len - start);
    }
    _lastByte = buf[len - 1];
    // Mirror into ring buffer under spinlock (bounded to memory copy only)
    portENTER_CRITICAL(&_bufMux);
    if (len >= BUFFER_SIZE) {
        memcpy(_buf, buf + (len - BUFFER_SIZE), BUFFER_SIZE);
        _head = 0;
        _wrapped = true;
    } else {
        size_t first = BUFFER_SIZE - _head;
        if (len < first) {
            memcpy(_buf + _head, buf, len);
            _head += len;
        } else {
            memcpy(_buf + _head, buf, first);
            size_t rem = len - first;
            if (rem > 0) memcpy(_buf, buf + first, rem);
            _head = rem;
            _wrapped = true;
        }
    }
    portEXIT_CRITICAL(&_bufMux);
    return len;
}

size_t TelnetLog::copyBuffer(String& out) const {
    out = "";
    char* tmp = static_cast<char*>(malloc(BUFFER_SIZE + 1));
    if (!tmp) return 0;

    size_t n = 0;
    portENTER_CRITICAL(&_bufMux);
    if (!_wrapped) {
        n = _head;
        if (n > 0) memcpy(tmp, _buf, n);
    } else {
        // Wrapped: oldest byte is at _head, newest is just before it.
        size_t tail = BUFFER_SIZE - _head;
        memcpy(tmp, _buf + _head, tail);
        if (_head > 0) memcpy(tmp + tail, _buf, _head);
        n = BUFFER_SIZE;
    }
    portEXIT_CRITICAL(&_bufMux);

    if (n > 0) {
        tmp[n] = '\0';
        if (out.reserve(n)) {
            out.concat(tmp, n);
        } else {
            n = 0;
        }
    }
    free(tmp);
    return n;
}
