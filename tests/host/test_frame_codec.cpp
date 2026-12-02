#include <Arduino.h>
#include <ArduinoJson.h>

#include "protocol/frame_codec.h"
#include "test_harness.h"

#include <cstdint>
#include <cstring>
#include <string>

namespace {

uint8_t sumBytes(const char* data, size_t len) {
    uint32_t sum = 0;
    for (size_t i = 0; i < len; ++i) {
        sum += static_cast<uint8_t>(data[i]);
    }
    return static_cast<uint8_t>(sum & 0xFFu);
}

void verifyShortFrame(const String& payload) {
    const size_t plen = payload.length();
    CHECK(plen < 256);

    const String framed = codec::frame(payload);
    CHECK_EQ(framed.length(), static_cast<unsigned int>(plen + 5));

    const std::string& raw = framed.std_str();
    CHECK_EQ(static_cast<uint8_t>(raw[0]), codec::kFrameMagic[0]);
    CHECK_EQ(static_cast<uint8_t>(raw[1]), codec::kFrameMagic[1]);
    CHECK_EQ(static_cast<uint8_t>(raw[2]), codec::kFrameMagic[2]);
    CHECK_EQ(static_cast<uint8_t>(raw[3]), static_cast<uint8_t>(plen));
    CHECK(std::memcmp(raw.data() + 4, payload.c_str(), plen) == 0);

    const uint8_t expectedCs = sumBytes(raw.data(), 4 + plen);
    CHECK_EQ(static_cast<uint8_t>(raw[4 + plen]), expectedCs);
}

void verifyExtendedFrame(const String& payload) {
    const size_t plen = payload.length();
    CHECK(plen >= 256);

    const std::string lenDec = std::to_string(plen);
    const size_t expectedTotal = 3 + 1 + lenDec.size() + 1 + plen + 1;
    const String framed = codec::frame(payload);
    CHECK_EQ(framed.length(), static_cast<unsigned int>(expectedTotal));

    const std::string& raw = framed.std_str();
    CHECK_EQ(static_cast<uint8_t>(raw[0]), codec::kFrameMagic[0]);
    CHECK_EQ(static_cast<uint8_t>(raw[1]), codec::kFrameMagic[1]);
    CHECK_EQ(static_cast<uint8_t>(raw[2]), codec::kFrameMagic[2]);
    CHECK_EQ(static_cast<uint8_t>(raw[3]), static_cast<uint8_t>(0));
    CHECK(std::memcmp(raw.data() + 4, lenDec.data(), lenDec.size()) == 0);
    CHECK_EQ(raw[4 + lenDec.size()], '\0');

    const size_t payloadOff = 4 + lenDec.size() + 1;
    CHECK(std::memcmp(raw.data() + payloadOff, payload.c_str(), plen) == 0);

    const uint8_t expectedCs = sumBytes(raw.data(), payloadOff + plen);
    CHECK_EQ(static_cast<uint8_t>(raw[payloadOff + plen]), expectedCs);
}

void testFrameAndBuildCmd() {
    // plen < 256 path: empty, 1-byte, normal command, and 255-byte boundary
    verifyShortFrame(String(""));
    verifyShortFrame(String("Z"));

    const String cmd = codec::buildCmd("r_dat", "null", 7);
    CHECK_STREQ(cmd.c_str(), "{\"met\":\"r_dat\",\"par\":null,\"id\":7}");
    verifyShortFrame(cmd);

    const String objCmd = codec::buildCmd("s_cmode", "{\"mode\":0}", 42);
    JsonDocument doc;
    CHECK(deserializeJson(doc, objCmd) == DeserializationError::Ok);
    CHECK_STREQ(doc["met"] | "", "s_cmode");
    CHECK_EQ(doc["par"]["mode"] | -1, 0);
    CHECK_EQ(doc["id"] | -1, 42);

    const String defaultCmd = codec::buildCmd("ping");
    CHECK_STREQ(defaultCmd.c_str(), "{\"met\":\"ping\",\"par\":null,\"id\":0}");

    std::string s255(255, 'A');
    s255[0] = '{';
    s255[254] = '}';
    verifyShortFrame(String(s255.c_str()));

    // plen >= 256 path: 256 boundary, 300, and 1024 bytes
    std::string s256(256, 'B');
    s256[0] = '{';
    s256[255] = '}';
    verifyExtendedFrame(String(s256.c_str()));

    std::string s300(300, 'C');
    s300[0] = '{';
    s300[299] = 'X';
    verifyExtendedFrame(String(s300.c_str()));

    std::string s1024(1024, 'D');
    s1024[0] = '[';
    s1024[1023] = ']';
    verifyExtendedFrame(String(s1024.c_str()));
}

void testResponseParserBasicAndChunks() {
    codec::ResponseParser parser;
    parser.reset();

    const char* single = "{\"r\":{\"st\":1},\"id\":42}";
    CHECK(parser.feed(reinterpret_cast<const uint8_t*>(single), std::strlen(single)));
    CHECK_STREQ(parser.json().c_str(), single);
    CHECK_EQ(parser.responseId(), 42);
    CHECK(!parser.isError());

    // Error detection and responseId() mismatch / missing id / invalid JSON
    parser.reset();
    const char* errFrame = "{\"error\":{\"code\":4,\"message\":\"unsupported\"},\"id\":9}";
    CHECK(parser.feed(reinterpret_cast<const uint8_t*>(errFrame), std::strlen(errFrame)));
    CHECK_EQ(parser.responseId(), 9);
    CHECK(parser.responseId() != 10);
    CHECK(parser.isError());

    parser.reset();
    const char* zeroIdFrame = "{\"r\":0,\"id\":0}";
    CHECK(parser.feed(reinterpret_cast<const uint8_t*>(zeroIdFrame), std::strlen(zeroIdFrame)));
    CHECK_EQ(parser.responseId(), 0);

    parser.reset();
    const char* noIdFrame = "{\"r\":1}";
    CHECK(parser.feed(reinterpret_cast<const uint8_t*>(noIdFrame), std::strlen(noIdFrame)));
    CHECK_EQ(parser.responseId(), -1);

    // Multi-chunk 1-byte delivery
    parser.reset();
    const std::string chunked = "{\"r\":{\"st\":2,\"nested\":{\"k\":1}},\"id\":123}";
    for (size_t i = 0; i + 1 < chunked.size(); ++i) {
        CHECK(!parser.feed(reinterpret_cast<const uint8_t*>(&chunked[i]), 1));
    }
    CHECK(parser.feed(reinterpret_cast<const uint8_t*>(&chunked.back()), 1));
    CHECK_STREQ(parser.json().c_str(), chunked.c_str());
    CHECK_EQ(parser.responseId(), 123);
}

void testStickyFramesAndTakeBuffer() {
    codec::ResponseParser parser;
    parser.reset();

    const std::string f1 = "{\"r\":1,\"id\":11}";
    const std::string f2 = "{\"r\":2,\"id\":12}";
    const std::string combined = f1 + f2;

    // feed() must stop at the end of the first complete object rather than
    // gluing both frames together.
    CHECK(parser.feed(reinterpret_cast<const uint8_t*>(combined.data()), combined.size()));
    CHECK_STREQ(parser.json().c_str(), f1.c_str());
    CHECK_EQ(parser.responseId(), 11);

    String taken = parser.takeBuffer();
    CHECK_STREQ(taken.c_str(), f1.c_str());
    CHECK(parser.json().isEmpty());
    CHECK_EQ(parser.responseId(), -1);

    const uint8_t* tail = reinterpret_cast<const uint8_t*>(combined.data() + f1.size());
    CHECK(parser.feed(tail, f2.size()));
    CHECK_STREQ(parser.json().c_str(), f2.c_str());
    CHECK_EQ(parser.responseId(), 12);
}

void testStringsEscapesAndGarbage() {
    codec::ResponseParser parser;
    parser.reset();

    // Braces inside strings, escaped quotes containing an unbalanced closing
    // brace \"}\", and escaped backslash before closing quote \\"
    const char* tricky =
        "{\"msg\":\"a{b}c \\\"}\\\" tail\\\\\",\"nested\":{\"x\":\"}\"},\"id\":17}";
    const size_t trickyLen = std::strlen(tricky);
    for (size_t i = 0; i + 1 < trickyLen; ++i) {
        CHECK(!parser.feed(reinterpret_cast<const uint8_t*>(&tricky[i]), 1));
    }
    CHECK(parser.feed(reinterpret_cast<const uint8_t*>(&tricky[trickyLen - 1]), 1));
    CHECK_STREQ(parser.json().c_str(), tricky);
    CHECK_EQ(parser.responseId(), 17);

    // Negative brace depth reset: stray closing braces discarded cleanly
    parser.reset();
    const char* strayClose = "}}}";
    CHECK(!parser.feed(reinterpret_cast<const uint8_t*>(strayClose), 3));
    CHECK(parser.json().isEmpty());

    const char* clean = "{\"r\":2,\"id\":9}";
    CHECK(parser.feed(reinterpret_cast<const uint8_t*>(clean), std::strlen(clean)));
    CHECK_STREQ(parser.json().c_str(), clean);
    CHECK_EQ(parser.responseId(), 9);

    // Truncated trailing fragment followed by '}' then a valid object
    parser.reset();
    const char* resynced = "err}{\"r\":5,\"id\":21}";
    CHECK(parser.feed(reinterpret_cast<const uint8_t*>(resynced), std::strlen(resynced)));
    CHECK_STREQ(parser.json().c_str(), "{\"r\":5,\"id\":21}");
    CHECK_EQ(parser.responseId(), 21);

    // Leading non-JSON noise without '}' still returns true at closing brace,
    // and responseId() rejects it as -1 because deserializeJson fails.
    parser.reset();
    const char* noiseBefore = "noise{\"r\":1,\"id\":5}";
    CHECK(parser.feed(reinterpret_cast<const uint8_t*>(noiseBefore), std::strlen(noiseBefore)));
    CHECK_EQ(parser.responseId(), -1);
}

void testOverflowRecovery() {
    codec::ResponseParser parser;
    parser.reset();

    // Scenario A: stuck _inString via unbalanced '"' reaching kMaxBufBytes,
    // followed by 1 stray byte (discarded by `if (c != '{') continue`) and a
    // clean frame.
    const char quote = '"';
    CHECK(!parser.feed(reinterpret_cast<const uint8_t*>(&quote), 1));
    std::string flood(codec::ResponseParser::kMaxBufBytes - 1, 'x');
    CHECK(!parser.feed(reinterpret_cast<const uint8_t*>(flood.data()), flood.size()));
    const char stray = 'x';
    CHECK(!parser.feed(reinterpret_cast<const uint8_t*>(&stray), 1));
    CHECK(parser.json().isEmpty());

    const char* recover = "{\"r\":1,\"id\":77}";
    CHECK(parser.feed(reinterpret_cast<const uint8_t*>(recover), std::strlen(recover)));
    CHECK_STREQ(parser.json().c_str(), recover);
    CHECK_EQ(parser.responseId(), 77);

    // Scenario B: unclosed '{' reaching kMaxBufBytes resets depth and recovers
    // cleanly on the next '{' object start.
    parser.reset();
    std::string unclosed(codec::ResponseParser::kMaxBufBytes, 'a');
    unclosed[0] = '{';
    CHECK(!parser.feed(reinterpret_cast<const uint8_t*>(unclosed.data()), unclosed.size()));

    const char* recover2 = "{\"r\":9,\"id\":88}";
    CHECK(parser.feed(reinterpret_cast<const uint8_t*>(recover2), std::strlen(recover2)));
    CHECK_STREQ(parser.json().c_str(), recover2);
    CHECK_EQ(parser.responseId(), 88);

    // Scenario C: sustained >kMaxBufBytes stream breaks out of stuck _inString
    // so buffer size stays bounded instead of growing without bound.
    parser.reset();
    CHECK(!parser.feed(reinterpret_cast<const uint8_t*>(&quote), 1));
    std::string longFlood(codec::ResponseParser::kMaxBufBytes + 32, 'y');
    CHECK(!parser.feed(reinterpret_cast<const uint8_t*>(longFlood.data()), longFlood.size()));
    CHECK(parser.json().length() < 64);
    CHECK(parser.feed(reinterpret_cast<const uint8_t*>(recover), std::strlen(recover)));

    // Scenario D: valid frame just below kMaxBufBytes succeeds without reset
    parser.reset();
    std::string large = "{\"pad\":\"";
    large.append(15000, 'p');
    large += "\",\"id\":99}";
    CHECK(large.size() < codec::ResponseParser::kMaxBufBytes);
    CHECK(parser.feed(reinterpret_cast<const uint8_t*>(large.data()), large.size()));
    CHECK_EQ(parser.responseId(), 99);
}

}  // namespace

int main() {
    testFrameAndBuildCmd();
    testResponseParserBasicAndChunks();
    testStickyFramesAndTakeBuffer();
    testStringsEscapesAndGarbage();
    testOverflowRecovery();
    return host_test::finish("frame_codec");
}
