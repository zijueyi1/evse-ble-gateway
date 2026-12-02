#include <Arduino.h>

#include "model/stop_guard.h"
#include "test_harness.h"

namespace {

void testKindOf() {
    CHECK(safety::kindOf(nullptr, "1") == safety::Kind::None);
    CHECK(safety::kindOf("", "1") == safety::Kind::None);
    CHECK(safety::kindOf("r_dat", "null") == safety::Kind::None);
    CHECK(safety::kindOf("s_cmode", "{\"mode\":0}") == safety::Kind::None);

    CHECK(safety::kindOf("w_cha", "1") == safety::Kind::Start);
    CHECK(safety::kindOf("w_cha", "\"1\"") == safety::Kind::Start);
    CHECK(safety::kindOf("w_cha", "0") == safety::Kind::Stop);
    CHECK(safety::kindOf("w_cha", "2") == safety::Kind::Stop);
    CHECK(safety::kindOf("w_cha", nullptr) == safety::Kind::Stop);
}

void testSessionStarted() {
    CHECK(!safety::sessionStarted(""));
    CHECK(!safety::sessionStarted("not-json"));
    CHECK(!safety::sessionStarted("{\"id\":1}"));
    CHECK(!safety::sessionStarted("{\"r\":null}"));
    CHECK(!safety::sessionStarted("{\"r\":42}"));

    // st == 1 (charging) or st == 2 (waiting for car)
    CHECK(safety::sessionStarted("{\"r\":{\"st\":1,\"cp\":0}}"));
    CHECK(safety::sessionStarted("{\"r\":{\"st\":2,\"cp\":0.0}}"));

    // Non-started states below 0.5 kW
    CHECK(!safety::sessionStarted("{\"r\":{\"st\":0,\"cp\":0}}"));
    CHECK(!safety::sessionStarted("{\"r\":{\"st\":3,\"cp\":0}}"));
    CHECK(!safety::sessionStarted("{\"r\":{\"st\":4,\"cp\":0}}"));
    CHECK(!safety::sessionStarted("{\"r\":{\"st\":3,\"cp\":0.49}}"));

    // Power threshold cp >= 0.5 kW (float and integer)
    CHECK(safety::sessionStarted("{\"r\":{\"st\":3,\"cp\":0.5}}"));
    CHECK(safety::sessionStarted("{\"r\":{\"st\":4,\"cp\":3.7}}"));
    CHECK(safety::sessionStarted("{\"r\":{\"st\":0,\"cp\":1}}"));
}

void testDecideTruthTable() {
    const String charging("{\"r\":{\"st\":1,\"cp\":3.6}}");
    const String waitingCar("{\"r\":{\"st\":2,\"cp\":0}}");
    const String powerOnly("{\"r\":{\"st\":3,\"cp\":0.5}}");
    const String idle("{\"r\":{\"st\":0,\"cp\":0}}");
    const String waitingSched("{\"r\":{\"st\":3,\"cp\":0}}");
    const String paused("{\"r\":{\"st\":4,\"cp\":0}}");
    const String empty("");

    // Full 4-quadrant truth table (recentSameKind=false, legacyPulsar=false)
    CHECK(safety::decide(safety::Kind::Stop, false, charging, false) == safety::Verdict::Send);
    CHECK(safety::decide(safety::Kind::Stop, false, waitingCar, false) == safety::Verdict::Send);
    CHECK(safety::decide(safety::Kind::Stop, false, powerOnly, false) == safety::Verdict::Send);

    CHECK(safety::decide(safety::Kind::Stop, false, idle, false) == safety::Verdict::Skip);
    CHECK(safety::decide(safety::Kind::Stop, false, waitingSched, false) == safety::Verdict::Skip);
    CHECK(safety::decide(safety::Kind::Stop, false, paused, false) == safety::Verdict::Skip);

    CHECK(safety::decide(safety::Kind::Start, false, charging, false) == safety::Verdict::Skip);
    CHECK(safety::decide(safety::Kind::Start, false, waitingCar, false) == safety::Verdict::Skip);
    CHECK(safety::decide(safety::Kind::Start, false, powerOnly, false) == safety::Verdict::Skip);

    CHECK(safety::decide(safety::Kind::Start, false, idle, false) == safety::Verdict::Send);
    CHECK(safety::decide(safety::Kind::Start, false, waitingSched, false) == safety::Verdict::Send);
    CHECK(safety::decide(safety::Kind::Start, false, paused, false) == safety::Verdict::Send);

    // Cooldown skip overrides everything for Start/Stop
    CHECK(safety::decide(safety::Kind::Stop, true, charging, false) == safety::Verdict::Skip);
    CHECK(safety::decide(safety::Kind::Start, true, waitingSched, false) == safety::Verdict::Skip);
    CHECK(safety::decide(safety::Kind::Stop, true, empty, true) == safety::Verdict::Skip);
    CHECK(safety::decide(safety::Kind::Start, true, empty, true) == safety::Verdict::Skip);

    // Empty fresh reply -> Unreadable
    CHECK(safety::decide(safety::Kind::Stop, false, empty, false) == safety::Verdict::Unreadable);
    CHECK(safety::decide(safety::Kind::Start, false, empty, false) == safety::Verdict::Unreadable);

    // legacyPulsar bypasses status rules (time windows only)
    CHECK(safety::decide(safety::Kind::Start, false, charging, true) == safety::Verdict::Send);
    CHECK(safety::decide(safety::Kind::Stop, false, paused, true) == safety::Verdict::Send);
    CHECK(safety::decide(safety::Kind::Start, false, empty, true) == safety::Verdict::Send);
    CHECK(safety::decide(safety::Kind::Stop, false, empty, true) == safety::Verdict::Send);

    // Non-w_cha command always Send
    CHECK(safety::decide(safety::Kind::None, true, empty, false) == safety::Verdict::Send);
}

void testRepliesAndReasons() {
    CHECK_STREQ(safety::reason(safety::Kind::Stop, false, safety::Verdict::Send), "");
    CHECK(safety::reason(safety::Kind::Stop, true, safety::Verdict::Skip)[0] != '\0');
    CHECK(safety::reason(safety::Kind::Start, false, safety::Verdict::Skip)[0] != '\0');
    CHECK(safety::reason(safety::Kind::Start, false, safety::Verdict::Unreadable)[0] != '\0');

    CHECK(String(safety::skippedReply(safety::Kind::Start)).indexOf("already-started") >= 0);
    CHECK(String(safety::skippedReply(safety::Kind::Stop)).indexOf("not-charging") >= 0);
    CHECK(String(safety::unreadableReply()).indexOf("couldn't read charger state") >= 0);
}

}  // namespace

int main() {
    testKindOf();
    testSessionStarted();
    testDecideTruthTable();
    testRepliesAndReasons();
    return host_test::finish("stop_guard");
}
