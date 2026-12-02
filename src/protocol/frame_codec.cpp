#include "protocol/frame_codec.h"

#include <utility>  // std::move for ResponseParser::takeBuffer

namespace codec {

// ---- Request framing ----
// The charger's binary protocol takes a three-byte sync word, a length, the
// JSON payload and a one-byte additive checksum. Length is a single byte while
// the payload fits in 255 bytes; beyond that the length byte is 0 and the real
// length follows as decimal ASCII between two NULs.
//
// The sync word is a protocol fact — it is what the charger reads — so it lives
// in exactly one constant below and nowhere else. Responses carry no framing at
// all: they arrive as bare JSON, possibly split across notifications.

static uint8_t calcChecksum(const uint8_t* data, size_t len) {
    uint32_t sum = 0;
    for (size_t i = 0; i < len; i++) sum += data[i];
    return sum & 0xFF;
}

String frame(const String& json_payload) {
    size_t plen = json_payload.length();
    String out;
    // Pre-reserve so the += chain does not realloc: frame() sits on the request
    // path, which runs on every poll and every command. Worst case is the sync
    // word plus a decimal length frame plus the payload plus the checksum;
    // typical payloads are well under 256 bytes, so +16 covers the rest.
    out.reserve(plen + 16);

    for (uint8_t b : kFrameMagic) out += (char)b;

    if (plen < 256) {
        out += (char)plen;
    } else {
        out += (char)0;
        out += String(plen);
        out += (char)0;
    }

    out += json_payload;

    // Checksum over everything before this byte
    uint8_t cs = calcChecksum((const uint8_t*)out.c_str(), out.length());
    out += (char)cs;

    return out;
}

String buildCmd(const char* met, const char* par, int id) {
    // Build minimal JSON: {"met":"xxx","par":yyy,"id":n}
    // Pre-reserve to avoid the realloc chain across 6 += operations.
    // 128 bytes covers every vendor command with comfortable headroom;
    // even s_sch with a full schedule body fits.
    String json;
    json.reserve(128);
    json += "{\"met\":\"";
    json += met;
    json += "\",\"par\":";
    json += par;  // already JSON (null, 32, {"pin":"1234"}, etc.)
    json += ",\"id\":";
    json += String(id);
    json += "}";
    return json;
}

// ---- Response parser ----
// Responses are bare JSON, unframed, and may arrive split across several
// BLE notifications. Reassembly is by brace balance, not by length prefix.

void ResponseParser::reset() {
    _buf = "";
    // Pre-reserve so feed()'s `_buf += c` chain doesn't trigger
    // grow-and-copy reallocations during BLE notification handling.
    // Each notification is 20 bytes and a full response is typically
    // 100-3000 bytes (sometimes larger for r_log). Without reserve,
    // a 3 KB response triggers ~6 reallocations on the NimBLE host
    // task while web/MQTT tasks may be allocating concurrently —
    // exactly the heap-fragmentation race that caused the /info OOM.
    _buf.reserve(kReserveBytes);
    _braceDepth = 0;
    _inString = false;
    _escape = false;
}

String ResponseParser::takeBuffer() {
    // Move semantics: hands ownership of the accumulated buffer to
    // the caller. After this call, _buf is reset to default
    // (empty, no capacity); the NEXT reset() will reserve again.
    // Eliminates the copy that used to happen at the call site
    // (`_lastResponse = _parser.json()` was a full String copy).
    String taken = std::move(_buf);
    _buf = String();  // make sure subsequent json() / take returns empty
    _braceDepth = 0;
    _inString = false;
    _escape = false;
    return taken;  // RVO completes the move out
}

bool ResponseParser::feed(const uint8_t* data, size_t len) {
    for (size_t i = 0; i < len; i++) {
        char c = (char)data[i];

        // Framing-desync backstop. The buffer only clears when a complete
        // brace-balanced object arrives or the next command calls reset(). A
        // single stray/dropped byte on a marginal link — a leading '}' (drives
        // depth negative so it can never return to 0), or an unbalanced '"'
        // (sticks _inString so braces stop counting) — would otherwise make
        // every subsequent byte accumulate forever, exhausting internal heap.
        // This is far more likely on the Plus/BGX path where responses stream
        // as async notifications. No real vendor response approaches this size
        // (r_log, the largest, is a few KB), so exceeding it means we have lost
        // sync: drop what we have and resync from the next '{'. Bytes up to the
        // next object start are discarded, which is the correct recovery.
        if (_buf.length() >= kMaxBufBytes) {
            reset();
            if (c != '{') continue;  // wait for a fresh object start
        }

        _buf += c;

        if (_escape) {
            _escape = false;
            continue;
        }
        if (c == '\\' && _inString) {
            _escape = true;
            continue;
        }
        if (c == '"') {
            _inString = !_inString;
            continue;
        }
        if (_inString) continue;

        if (c == '{') _braceDepth++;
        else if (c == '}') {
            _braceDepth--;
            if (_braceDepth == 0 && _buf.length() > 0) {
                return true;  // complete JSON object
            }
            // A '}' with no matching '{' means we started mid-frame (a dropped
            // opening packet). Depth can never climb back to 0, so every later
            // byte would accumulate forever. Resync: discard and wait for the
            // next object start rather than growing without bound.
            if (_braceDepth < 0) reset();
        }
    }
    return false;
}

int ResponseParser::responseId() const {
    JsonDocument doc;
    if (deserializeJson(doc, _buf) != DeserializationError::Ok) return -1;
    return doc["id"] | -1;
}

bool ResponseParser::isError() const {
    JsonDocument doc;
    if (deserializeJson(doc, _buf) != DeserializationError::Ok) return false;
    return doc.containsKey("error");
}

} // namespace codec
