#include <Arduino.h>
#include <ArduinoJson.h>

#include "transport/zentri_normalize.h"
#include "test_harness.h"

#include <cmath>

namespace {

float parseCp(const String& json) {
    JsonDocument doc;
    CHECK(deserializeJson(doc, json) == DeserializationError::Ok);
    CHECK(!doc["r"]["cp"].isNull());
    return doc["r"]["cp"].as<float>();
}

void testRejectsInvalidAndNonZentriFrames() {
    String empty("");
    CHECK(!zentri::normaliseStatus(empty, 230.0f, ""));
    CHECK_STREQ(empty.c_str(), "");

    String bad("not-json");
    CHECK(!zentri::normaliseStatus(bad, 230.0f, ""));
    CHECK_STREQ(bad.c_str(), "not-json");

    String noR("{\"id\":1}");
    CHECK(!zentri::normaliseStatus(noR, 230.0f, ""));

    String nullR("{\"r\":null}");
    CHECK(!zentri::normaliseStatus(nullR, 230.0f, ""));

    // Plus/MAX already carry cp -> untouched
    String hasCp("{\"r\":{\"st\":1,\"cp\":3.5,\"L1\":160}}");
    CHECK(!zentri::normaliseStatus(hasCp, 230.0f, ""));
    CHECK_STREQ(hasCp.c_str(), "{\"r\":{\"st\":1,\"cp\":3.5,\"L1\":160}}");

    String hasZeroCp("{\"r\":{\"st\":0,\"cp\":0,\"L1\":0}}");
    CHECK(!zentri::normaliseStatus(hasZeroCp, 230.0f, ""));

    // Missing L1 -> not a phase-current frame
    String noL1("{\"r\":{\"st\":1,\"cur\":16}}");
    CHECK(!zentri::normaliseStatus(noL1, 230.0f, ""));
}

void testAcceptsIntegerAndFloatMeterVoltages() {
    // Integer voltage (use distinct fallback 120V so fallback bug is caught)
    String rdat1("{\"r\":{\"st\":1,\"L1\":100,\"L2\":0,\"L3\":0}}");
    const String intMeter("{\"r\":{\"v1\":230}}");
    CHECK(zentri::normaliseStatus(rdat1, 120.0f, intMeter));
    CHECK(std::fabs(parseCp(rdat1) - 2.30f) < 0.01f);

    // 3-phase integer voltages
    String rdat3i("{\"r\":{\"st\":1,\"L1\":100,\"L2\":100,\"L3\":100}}");
    const String intMeter3("{\"r\":{\"v1\":230,\"v2\":231,\"v3\":229}}");
    CHECK(zentri::normaliseStatus(rdat3i, 120.0f, intMeter3));
    CHECK(std::fabs(parseCp(rdat3i) - 6.90f) < 0.01f);

    // Float voltage (use distinct fallback 120V so float rejection is caught)
    String rdatFloat("{\"r\":{\"st\":1,\"L1\":200,\"L2\":0,\"L3\":0}}");
    const String floatMeter("{\"r\":{\"v1\":235.5}}");
    CHECK(zentri::normaliseStatus(rdatFloat, 120.0f, floatMeter));
    CHECK(std::fabs(parseCp(rdatFloat) - 4.71f) < 0.01f);

    // Mixed integer + float 3-phase voltages
    String rdatMixed("{\"r\":{\"st\":1,\"L1\":100,\"L2\":200,\"L3\":100}}");
    const String mixedMeter("{\"r\":{\"v1\":230,\"v2\":235.5,\"v3\":240}}");
    CHECK(zentri::normaliseStatus(rdatMixed, 120.0f, mixedMeter));
    CHECK(std::fabs(parseCp(rdatMixed) - 9.41f) < 0.01f);

    // Single-phase meter supplies v1 only -> reused for L2/L3
    String rdatSingleReuse("{\"r\":{\"st\":1,\"L1\":100,\"L2\":100,\"L3\":0}}");
    const String singleMeter("{\"r\":{\"v1\":220}}");
    CHECK(zentri::normaliseStatus(rdatSingleReuse, 120.0f, singleMeter));
    CHECK(std::fabs(parseCp(rdatSingleReuse) - 4.40f) < 0.01f);
}

void testFallbacksAndNonChargingStates() {
    // Empty or malformed meter -> uses fallbackVoltage
    String rdatEmptyMeter("{\"r\":{\"st\":1,\"L1\":100,\"L2\":0,\"L3\":0}}");
    CHECK(zentri::normaliseStatus(rdatEmptyMeter, 120.0f, ""));
    CHECK(std::fabs(parseCp(rdatEmptyMeter) - 1.20f) < 0.01f);

    String rdatBadMeter("{\"r\":{\"st\":1,\"L1\":100,\"L2\":0,\"L3\":0}}");
    CHECK(zentri::normaliseStatus(rdatBadMeter, 240.0f, "bad-json"));
    CHECK(std::fabs(parseCp(rdatBadMeter) - 2.40f) < 0.01f);

    // Out-of-range meter voltage (<= 50 or >= 500) -> fallbackVoltage
    String rdatLowV("{\"r\":{\"st\":1,\"L1\":100}}");
    CHECK(zentri::normaliseStatus(rdatLowV, 230.0f, "{\"r\":{\"v1\":50}}"));
    CHECK(std::fabs(parseCp(rdatLowV) - 2.30f) < 0.01f);

    String rdatHighV("{\"r\":{\"st\":1,\"L1\":100}}");
    CHECK(zentri::normaliseStatus(rdatHighV, 230.0f, "{\"r\":{\"v1\":500.0}}"));
    CHECK(std::fabs(parseCp(rdatHighV) - 2.30f) < 0.01f);

    // Non-charging Zentri states must zero phantom standby power
    for (int st : {0, 2, 3, 4}) {
        String rdat(String("{\"r\":{\"st\":") + String(st) + ",\"L1\":50}}");
        CHECK(zentri::normaliseStatus(rdat, 230.0f, "{\"r\":{\"v1\":230}}"));
        CHECK(std::fabs(parseCp(rdat) - 0.0f) < 0.001f);
    }
}

}  // namespace

int main() {
    testRejectsInvalidAndNonZentriFrames();
    testAcceptsIntegerAndFloatMeterVoltages();
    testFallbacksAndNonChargingStates();
    return host_test::finish("zentri_normalize");
}
