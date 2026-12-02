#include <Arduino.h>
#include <ArduinoJson.h>

#include "diag/log.h"
#include "link/ble.h"
#include "model/config.h"
#include "model/control.h"
#include "protocol/cmd.h"
#include "protocol/frame_codec.h"
#include "test_harness.h"

#include <cstring>
#include <string>

namespace {

void testCmdStartStopAndResume() {
    host_stub::resetAll();
    configMgr.begin();

    // Start when idle & not paused
    host_stub::setBleCharging(false);
    host_stub::setBleSchedulePaused(false);
    cmd::Plan p = cmd::buildCommand("start", "", "", "", "");
    CHECK(p.outcome == cmd::Plan::ENQUEUE);
    CHECK_STREQ(p.met.c_str(), codec::MET_START_STOP);
    CHECK_STREQ(p.par.c_str(), "1");
    CHECK_STREQ(control::lastCommandBy().c_str(), "manual");
    CHECK_EQ(host_stub::enqueuedRequestCount(), static_cast<size_t>(0));

    // Start when already charging -> idempotent skip 200
    host_stub::setBleCharging(true);
    p = cmd::buildCommand("start", "", "integration", "", "");
    CHECK(p.outcome == cmd::Plan::RESPOND);
    CHECK_EQ(p.statusCode, 200);
    CHECK(p.responseJson.indexOf("already-in-target-state") >= 0);
    CHECK_STREQ(control::lastCommandBy().c_str(), "manual");

    // Start when schedulePaused -> clears override with s_cmode before start
    host_stub::setBleCharging(false);
    host_stub::setBleSchedulePaused(true);
    host_stub::clearEnqueuedRequests();
    p = cmd::buildCommand("start", "", "addon", "", "");
    CHECK(p.outcome == cmd::Plan::ENQUEUE);
    CHECK_STREQ(p.met.c_str(), codec::MET_START_STOP);
    CHECK_STREQ(p.par.c_str(), "1");
    CHECK_EQ(host_stub::enqueuedRequestCount(), static_cast<size_t>(1));
    CHECK_STREQ(host_stub::enqueuedMet(0), "s_cmode");
    CHECK_STREQ(host_stub::enqueuedPar(0), "{\"mode\":0}");
    CHECK_STREQ(control::lastCommandBy().c_str(), "addon");

    // Stop when already idle -> idempotent skip 200
    host_stub::setBleCharging(false);
    p = cmd::buildCommand("stop", "", "integration", "", "");
    CHECK(p.outcome == cmd::Plan::RESPOND);
    CHECK_EQ(p.statusCode, 200);
    CHECK(p.responseJson.indexOf("already-in-target-state") >= 0);

    // Stop when charging: MAX -> par="2", Plus -> par="0"
    host_stub::setBleCharging(true);
    host_stub::setBlePlusFamily(false);
    host_stub::setBleChargerProject("prj15-pulsar-max");
    p = cmd::buildCommand("stop", "", "integration", "", "");
    CHECK(p.outcome == cmd::Plan::ENQUEUE);
    CHECK_STREQ(p.met.c_str(), codec::MET_START_STOP);
    CHECK_STREQ(p.par.c_str(), "2");
    CHECK_STREQ(control::lastCommandBy().c_str(), "integration");

    host_stub::setBleChargerProject("prj08-pulsar-plus-pm3");
    p = cmd::buildCommand("stop", "", "", "", "");
    CHECK(p.outcome == cmd::Plan::ENQUEUE);
    CHECK_STREQ(p.met.c_str(), codec::MET_START_STOP);
    CHECK_STREQ(p.par.c_str(), "0");

    // Resume when NOT paused -> skip 200, no defensive Stop
    host_stub::setBleSchedulePaused(false);
    host_stub::clearEnqueuedRequests();
    p = cmd::buildCommand("resume", "", "", "", "");
    CHECK(p.outcome == cmd::Plan::RESPOND);
    CHECK_EQ(p.statusCode, 200);
    CHECK(p.responseJson.indexOf("not-paused") >= 0);
    CHECK_EQ(host_stub::enqueuedRequestCount(), static_cast<size_t>(0));

    // Resume when paused -> enqueues defensive Stop ahead of s_cmode
    host_stub::setBleSchedulePaused(true);
    host_stub::clearEnqueuedRequests();
    host_stub::setBleChargerProject("prj15-pulsar-max");
    p = cmd::buildCommand("resume", "", "", "", "");
    CHECK(p.outcome == cmd::Plan::ENQUEUE);
    CHECK_STREQ(p.met.c_str(), "s_cmode");
    CHECK_STREQ(p.par.c_str(), "{\"mode\":0}");
    CHECK_EQ(host_stub::enqueuedRequestCount(), static_cast<size_t>(1));
    CHECK_STREQ(host_stub::enqueuedMet(0), codec::MET_START_STOP);
    CHECK_STREQ(host_stub::enqueuedPar(0), "2");

    // Plus family defensive Stop uses par="0"
    host_stub::clearEnqueuedRequests();
    host_stub::setBleChargerProject("prj08-pulsar-plus-pm3");
    p = cmd::buildCommand("resume", "", "", "", "");
    CHECK(p.outcome == cmd::Plan::ENQUEUE);
    CHECK_EQ(host_stub::enqueuedRequestCount(), static_cast<size_t>(1));
    CHECK_STREQ(host_stub::enqueuedMet(0), codec::MET_START_STOP);
    CHECK_STREQ(host_stub::enqueuedPar(0), "0");
}

void testCmdCurrentClampLockRebootAndBounds() {
    host_stub::resetAll();
    configMgr.begin();
    control::recordCommand("prev-owner");

    // Default ceiling is 32 A when charger reports none (< 6)
    cmd::Plan p = cmd::buildCommand("current", "0", "ha-balancer", "", "");
    CHECK(p.outcome == cmd::Plan::ENQUEUE);
    CHECK_STREQ(p.met.c_str(), codec::MET_SET_CURRENT);
    CHECK_STREQ(p.par.c_str(), "6");

    p = cmd::buildCommand("current", "bad", "ha-balancer", "", "");
    CHECK_STREQ(p.par.c_str(), "6");

    p = cmd::buildCommand("current", "40", "ha-balancer", "", "");
    CHECK_STREQ(p.par.c_str(), "32");

    // 40 A ceiling (e.g. USA Pulsar Plus) allows [6, 40] and clamps above 40
    host_stub::setBleMaxCurrentCeiling(40);
    p = cmd::buildCommand("current", "5", "ha-balancer", "", "");
    CHECK_STREQ(p.par.c_str(), "6");
    p = cmd::buildCommand("current", "36", "ha-balancer", "", "");
    CHECK_STREQ(p.par.c_str(), "36");
    p = cmd::buildCommand("current", "40", "ha-balancer", "", "");
    CHECK_STREQ(p.par.c_str(), "40");
    p = cmd::buildCommand("current", "45", "ha-balancer", "", "");
    CHECK_STREQ(p.par.c_str(), "40");

    // current / lock / unlock must not overwrite control::lastCommandBy()
    CHECK_STREQ(control::lastCommandBy().c_str(), "prev-owner");

    // lock / unlock + legacy Pulsar usid injection
    p = cmd::buildCommand("lock", "", "ha-balancer", "", "");
    CHECK(p.outcome == cmd::Plan::ENQUEUE);
    CHECK_STREQ(p.met.c_str(), codec::MET_LOCK);
    CHECK_STREQ(p.par.c_str(), "1");
    CHECK_STREQ(control::lastCommandBy().c_str(), "prev-owner");

    host_stub::setBleLegacyPulsar(true, 4242);
    p = cmd::buildCommand("unlock", "", "ha-balancer", "", "");
    CHECK(p.outcome == cmd::Plan::ENQUEUE);
    CHECK_STREQ(p.met.c_str(), codec::MET_LOCK);
    CHECK_STREQ(p.par.c_str(), "0,\"usid\":4242");
    CHECK_STREQ(control::lastCommandBy().c_str(), "prev-owner");

    // reboot
    p = cmd::buildCommand("reboot", "", "", "", "");
    CHECK(p.outcome == cmd::Plan::ENQUEUE);
    CHECK_STREQ(p.met.c_str(), codec::MET_REBOOT);
    CHECK_STREQ(p.par.c_str(), "null");

    // bapi valid + empty par -> "null"
    p = cmd::buildCommand("bapi", "", "", "r_dat", "");
    CHECK(p.outcome == cmd::Plan::ENQUEUE);
    CHECK_STREQ(p.met.c_str(), "r_dat");
    CHECK_STREQ(p.par.c_str(), "null");

    // bapi missing met -> 400
    p = cmd::buildCommand("bapi", "", "", "", "1");
    CHECK(p.outcome == cmd::Plan::RESPOND);
    CHECK_EQ(p.statusCode, 400);
    CHECK(p.responseJson.indexOf("missing met") >= 0);

    // Unknown action -> 400
    p = cmd::buildCommand("bogus", "", "", "", "");
    CHECK(p.outcome == cmd::Plan::RESPOND);
    CHECK_EQ(p.statusCode, 400);
    CHECK(p.responseJson.indexOf("unknown action") >= 0);

    // Exact BleReq bounds (kMaxReqMetLen=15, kMaxReqParLen=191)
    const std::string okMet(EvseLink::kMaxReqMetLen, 'm');
    const std::string okPar(EvseLink::kMaxReqParLen, 'p');
    p = cmd::buildCommand("bapi", "", "", okMet.c_str(), okPar.c_str());
    CHECK(p.outcome == cmd::Plan::ENQUEUE);
    CHECK_EQ(p.met.length(), static_cast<unsigned int>(EvseLink::kMaxReqMetLen));
    CHECK_EQ(p.par.length(), static_cast<unsigned int>(EvseLink::kMaxReqParLen));

    const std::string longMet(EvseLink::kMaxReqMetLen + 1, 'm');
    p = cmd::buildCommand("bapi", "", "", longMet.c_str(), "null");
    CHECK(p.outcome == cmd::Plan::RESPOND);
    CHECK_EQ(p.statusCode, 400);
    CHECK(p.responseJson.indexOf("met too long") >= 0);

    const std::string longPar(EvseLink::kMaxReqParLen + 1, 'p');
    p = cmd::buildCommand("bapi", "", "", "w_sch", longPar.c_str());
    CHECK(p.outcome == cmd::Plan::RESPOND);
    CHECK_EQ(p.statusCode, 400);
    CHECK(p.responseJson.indexOf("par too long") >= 0);
}

void testConfigManagerAndLog() {
    host_stub::resetAll();
    host_stub::setEfuseMac(0x001122ABCDEFULL);

    // 1. NVS open failure marks nvsReady=false and blocks commitAndSave
    host_stub::setNvsOpenFail("wbconfig", true);
    CHECK(!configMgr.begin());
    CHECK(!configMgr.nvsReady());
    WBConfig blocked = configMgr.snapshot();
    blocked.wifiSSID = "ShouldNotPersist";
    CHECK(!configMgr.commitAndSave(blocked));
    CHECK_STREQ(configMgr.snapshot().wifiSSID.c_str(), "");

    // 2. Normal open + load normalization (blank prefix/devid + port 0 -> defaults)
    host_stub::resetAll();
    host_stub::setEfuseMac(0x001122ABCDEFULL);
    host_stub::nvsSeedString("wbconfig", "ha_prefix", "   ");
    host_stub::nvsSeedString("wbconfig", "ha_devid", " ");
    host_stub::nvsSeedUShort("wbconfig", "mqtt_port", 0);
    CHECK(configMgr.begin());
    CHECK(configMgr.nvsReady());
    WBConfig loaded = configMgr.snapshot();
    CHECK_STREQ(loaded.haDiscoveryPrefix.c_str(), "homeassistant");
    CHECK_STREQ(loaded.haDeviceId.c_str(), "wallbox_pulsar_abcdef");
    CHECK_EQ(loaded.mqttPort, static_cast<uint16_t>(1883));

    // 3. Empty-string keys (putString returning 0) succeed cleanly on save
    WBConfig next = loaded;
    next.wifiSSID = "HomeNet";
    next.wifiPass = "";
    next.authPass = "";
    next.mqttPort = 1884;
    next.chargerModel = "plus";
    CHECK(configMgr.commitAndSave(next));
    CHECK(configMgr.isPlusFamily());
    CHECK_STREQ(configMgr.snapshot().wifiSSID.c_str(), "HomeNet");
    CHECK_EQ(configMgr.snapshot().mqttPort, static_cast<uint16_t>(1884));

    // 4. Write failure on any key rejects save and keeps active snapshot intact
    host_stub::setNvsWriteFailKey("mqtt_port", true);
    WBConfig failed = configMgr.snapshot();
    failed.wifiSSID = "BrokenWrite";
    failed.mqttPort = 8883;
    CHECK(!configMgr.commitAndSave(failed));
    CHECK_STREQ(configMgr.snapshot().wifiSSID.c_str(), "HomeNet");
    CHECK_EQ(configMgr.snapshot().mqttPort, static_cast<uint16_t>(1884));
    host_stub::setNvsWriteFailKey("mqtt_port", false);

    // 5. Product naming + WiFi failure persistence
    const char* full = nullptr;
    const char* shortName = nullptr;
    ConfigManager::productNameFor("quasar2", full, shortName);
    CHECK_STREQ(shortName, "Quasar 2");
    configMgr.recordWifiFail(7, "GuestNet");
    CHECK_EQ(configMgr.lastWifiFailReason(), static_cast<uint8_t>(7));
    CHECK_STREQ(configMgr.lastWifiFailSsid().c_str(), "GuestNet");
    configMgr.clearWifiFail();
    CHECK_EQ(configMgr.lastWifiFailReason(), static_cast<uint8_t>(0));

    // 6. TelnetLog ring buffer wrap-around and NUL-terminated copyBuffer()
    const size_t kLogCap = +TelnetLog::BUFFER_SIZE;
    std::string chunkA(kLogCap - 10, 'A');
    std::string chunkB(30, 'B');
    Log.write(reinterpret_cast<const uint8_t*>(chunkA.data()), chunkA.size());
    Log.write(reinterpret_cast<const uint8_t*>(chunkB.data()), chunkB.size());

    String out;
    const size_t copied = Log.copyBuffer(out);
    CHECK_EQ(copied, kLogCap);
    CHECK_EQ(out.length(), static_cast<unsigned int>(kLogCap));
    CHECK_EQ(std::strlen(out.c_str()), kLogCap);
    CHECK_EQ(out[0], 'A');
    CHECK_EQ(out[kLogCap - 1], 'B');
}

}  // namespace

int main() {
    testCmdStartStopAndResume();
    testCmdCurrentClampLockRebootAndBounds();
    testConfigManagerAndLog();
    return host_test::finish("cmd_and_config");
}
