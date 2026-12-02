// Is the main loop actually running?
//
// The metric is the gap between consecutive iterations, latched at the worst
// value since boot and reported at /api/status and over MQTT. Three things are
// excluded, and each exclusion is a false positive that was observed:
//
//   1. The first 60 s of uptime. Boot-phase discovery publishes ~30 messages
//      synchronously, which blocks the main task for seconds. That is expected
//      work, not the runtime wedge this measures.
//   2. A 30 s grace window after any tracked reconnect. A synchronous broker
//      connect blocks ~15 s per attempt, so one broker hiccup produced 40 s
//      readings while nothing was actually wrong.
//   3. The first iteration, which has no predecessor to subtract.
//
// Both endpoints of a gap must be past the boot phase. Checking only the current
// timestamp let a gap that straddled the boundary record the whole boot block as
// the first steady-state sample.

#include <Arduino.h>

#include "runtime/runtime.h"

#include "diag/diag.h"
#include "diag/health.h"
#include "diag/heapwatch.h"
#include "ui/web.h"

namespace runtime {
namespace {

constexpr uint32_t kBootPhaseMs = 60000;

}  // namespace

void track_gap() {
    const uint32_t now = millis();

    if (g_loopLastMs > kBootPhaseMs && !diag::loopMaxGateActive(now)) {
        const uint32_t gap = now - g_loopLastMs;   // unsigned: survives the ~49 d wrap
        if (gap > g_loopMaxMs) g_loopMaxMs = gap;
        // Ring of significant events, so a user can tell "one-off" from
        // "recurring". Self-filtering; no threshold check needed here.
        diag::recordLoopEvent(gap);
    }
    g_loopLastMs = now;

    // Crash breadcrumb: a counter that survives a panic in RTC memory says how
    // late in the run it happened. One non-atomic increment per iteration.
    health::bumpBreadcrumbLoop();
    heapwatch::tick();
}

}  // namespace runtime
