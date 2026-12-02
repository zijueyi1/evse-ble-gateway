#pragma once

// BLE identifiers of the three link families.
//
// These UUIDs are hardware fact: they are the charger's GATT table, and the only
// way to know them is to read them off a device. They are therefore declared
// once, here, and referenced everywhere else — the config form, the boot
// defaults and the family probe all point at the same three constants, so a
// correction lands in one place.
//
// The families are named for how they talk, not for who makes them, because
// that is what the gateway's code branches on:
//
//   kSingleChar   one characteristic both ways; a write is answered on the same
//                 handle. Frame sync word, length, payload, checksum.
//   kDualChar     separate receive and transmit characteristics, so an answer
//                 arrives as a notification on the other handle.
//   kAsciiBridge  a bridge that exposes its own command mode: writes are framed
//                 the same way, but at connect time it may answer in text
//                 ("ERR", "ready") until switched into data mode.
//
// `tx` is the characteristic that carries answers when it differs from `rx`;
// an empty `tx` means answers come back on `rx`.
namespace ble_ids {

struct GattProfile {
    const char* service;
    const char* rx;   // writes go here
    const char* tx;   // answers arrive here, or empty for "same handle as rx"
};

constexpr GattProfile kSingleChar = {
    "2456e1b9-26e2-8f83-e744-f34f01e9d701",   // service
    "2456e1b9-26e2-8f83-e744-f34f01e9d703",   // rx / tx
    "",
};

constexpr GattProfile kDualChar = {
    "331a36f5-2459-45ea-9d95-6142f0c4b307",
    "a9da6040-0823-4995-94ec-9ce41ca28833",
    "a73e9a10-628f-4494-a099-12efaf72258f",
};

constexpr GattProfile kAsciiBridge = {
    "175f8f23-a570-49bd-9627-815a6a27de2a",
    "1cce1ea8-bd34-4813-a00a-c76e028fadcb",
    "cacc07ff-ffff-4c48-8fae-a9ef71b75e26",
};

// Mode characteristic of kAsciiBridge: selects transparent passthrough versus
// the bridge's own command modes. Its presence is what identifies this family
// during discovery — neither of the other two exposes a characteristic in this
// role, so the probe is inert on them.
constexpr const char* kAsciiBridgeModeChar = "20b9794f-da1a-4d14-8014-a0fb9cefb2f7";

}  // namespace ble_ids
