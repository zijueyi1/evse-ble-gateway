// First thing that runs: say who we are, then write down what happened last time.
//
// Both halves matter for support. The banner carries the version and the running
// partition — the two facts every bug report needs and nobody remembers to
// include. The records matter because the evidence they capture disappears on
// the next crash: the previous run's reset reason is only available from
// esp_reset_reason() before something else resets, and the minimum-free-heap
// figure has to be snapshotted before this boot allocates over it.
//
// The boot counter is bumped here, early, on purpose. If this firmware panics
// during bring-up, the counter has already moved, and the next boot can say
// "third attempt for this image" instead of looking like a first boot.

#include <Arduino.h>
#include <esp_ota_ops.h>

#include "boot/boot.h"

#include "diag/health.h"
#include "diag/heapwatch.h"
#include "diag/log.h"
#include "version.h"

namespace boot {

void report_and_record() {
    Serial.begin(115200);
    delay(500);   // let the USB-CDC console enumerate before the first line

    Log.println("\n============================");
    Log.printf("  EVSE gateway %s\n", WB_VERSION);
    Log.println("============================\n");

    const esp_partition_t* running = esp_ota_get_running_partition();
    if (running) {
        Log.printf("[OTA] Running from: %s (0x%x)\n", running->label, running->address);
    }

    // Order: the heap snapshot is taken by heapwatch::begin() before
    // recordBootReason() writes the entry, so a crash-class entry can carry the
    // previous run's watermark.
    heapwatch::begin();
    health::recordBootReason();

    const uint8_t attempts = health::bootCountBumpAndRead();
    Log.printf("[Health] Boot attempt #%u for this firmware\n", attempts);
    if (attempts >= health::BOOT_FAIL_THRESHOLD) {
        Log.printf("[Health] WARNING: %u failed-to-be-healthy boots in a row — current firmware is suspect\n",
                   attempts);
    }
}

}  // namespace boot
