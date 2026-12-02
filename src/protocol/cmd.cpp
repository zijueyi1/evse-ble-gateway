#include "protocol/cmd.h"
#include "link/ble.h"
#include "model/control.h"
#include "diag/log.h"
#include "protocol/frame_codec.h"

namespace cmd {

Plan buildCommand(const String& action, const String& value,
                  const String& owner, const String& metParam,
                  const String& parParam) {
    Plan p;

    // Idempotent start/stop (#23): skip a start that's already charging, or a
    // stop that's already stopped. Some chargers (e.g. Pulsar Plus USA fw) treat
    // a redundant w_cha as a TOGGLE and flip the wrong way; skipping also avoids
    // a needless BLE round-trip. Report success — already in the target state.
    if ((action == "start" || action == "stop") &&
        evseLink.startStopRedundant(action == "start")) {
        Log.printf("[CMD] %s SKIPPED as redundant (isCharging=%d)\n",
                   action.c_str(), (int)evseLink.isCharging());
        p.outcome     = Plan::RESPOND;
        p.statusCode  = 200;
        p.responseJson = "{\"status\":\"ok\",\"skipped\":\"already-in-target-state\"}";
        return p;
    }

    // Tag the commander for arbitration (advisory; see docs/control-owner.md).
    // Charge-affecting actions record who issued them (empty owner -> "manual")
    // so controllers can detect a recent manual/other override.
    // A current-limit change is not taking over charging: it doesn't start,
    // stop or pause anything, so it doesn't count (30 Oct: setting 6 A from
    // HA held the Charge Assistant off for 30 min, and a load-balancing
    // automation that trims the current would do the same every time).
    if (action == "start" || action == "stop" || action == "resume") {
        control::recordCommand(owner);
    }

    p.outcome = Plan::ENQUEUE;
    if (action == "start") {
        // If the charger is schedule/Eco-Smart paused, a bare w_cha start can be
        // re-paused within ~10 s: the override flag is still
        // set. Clear it FIRST, then start. The order matters: s_cmode mode 0
        // hands control to Eco-Smart, so sent AFTER the start it re-queues the
        // charge at night (Pulsar MAX, measured 2026-10-27: every overnight start
        // since at least 19 Oct). Cleared first, the w_cha 1 that follows puts it
        // in manual and it holds. Only when paused; a normal start is unchanged.
        // No defensive Stop (that can fault the charger, error 114).
        if (evseLink.schedulePaused()) {
            evseLink.enqueueRequest("s_cmode", "{\"mode\":0}");  // clear the pause first
            p.met = codec::MET_START_STOP;                            // then start (manual)
            p.par = "1";
        } else {
            p.met = codec::MET_START_STOP;
            p.par = "1";
        }
    }
    // w_cha stop par follows the charger's PRODUCT (chg_project), not the BLE
    // transport the auto-switch adopts: Pulsar Plus family -> par=0 (pause; a
    // Plus ACKs par=2 but ignores it, #4/#99), Pulsar MAX -> par=2 (hard stop).
    // A Plus on the Max single-char stack is still a Plus (par=0) — confirmed on
    // a prj08-pulsar-plus-pm3. isPlusCommandFamily() reads chg_project, falling
    // back to the configured model until fw_v_ is read.
    else if (action == "stop") {
        p.met = codec::MET_START_STOP;
        p.par = evseLink.isPlusCommandFamily() ? "0" : "2";
        Log.printf("[CMD] stop: chg_project='%s' inferred='%s' isPlusCmd=%d -> w_cha par=%s\n",
                   evseLink.chargerProject().c_str(), evseLink.inferredModel().c_str(),
                   (int)evseLink.isPlusCommandFamily(), p.par.c_str());
    }
    // Resume clears the schedule/eco manual-override flag (r_dat.gen -> 0).
    // s_cmode mode=0 is rejected (subcode 6) ONLY while actively charging, so we
    // queue a defensive Stop first in that case alone. Sending the hard Stop
    // (par=2 on the MAX) when merely paused/waiting is NOT a harmless no-op — it
    // can fault the charger (error 114), so we skip it unless actually charging.
    else if (action == "resume") {
        // Idempotent: if nothing is actually paused/overridden there is nothing
        // to clear. Re-sending resume while charging normally would otherwise
        // fire the defensive Stop below and interrupt charging for ~10 s — an
        // automation re-affirming an already-active session every 15 min caused
        // exactly that (10/25 drops on the quarter-hour in a field report). Skip
        // when not schedule-paused.
        if (!evseLink.schedulePaused()) {
            p.outcome = Plan::RESPOND;
            p.statusCode = 200;
            p.responseJson = "{\"status\":\"ok\",\"skipped\":\"not-paused\"}";
            return p;
        }
        // End a started session first (s_cmode is rejected while charging AND
        // while waiting for the car, st 2). Always queued: the BLE-side guard
        // (safety) sends it only if a FRESH read shows a started
        // session, so it can never land on a paused one and toggle it back on.
        // After a stop it actually sends, it lets the session settle before
        // this s_cmode.
        const char* stopPar = evseLink.isPlusCommandFamily() ? "0" : "2";
        evseLink.enqueueRequest(codec::MET_START_STOP, stopPar);
        p.met = "s_cmode";
        p.par = "{\"mode\":0}";
    }
    else if (action == "lock" || action == "unlock") {
        // Logged with its sender so repeated w_lck frames can be traced (#68).
        Log.printf("[CMD] %s via HTTP (owner='%s')\n", action.c_str(), owner.c_str());
        p.met = codec::MET_LOCK;
        p.par = evseLink.lockPar(action == "lock");   // + usid on the original Pulsar (#68)
    }
    // Clamp to the charger's own envelope (6 A .. charger-reported ceiling, #39).
    // Hard-coding 32 A capped 40 A USA Pulsar Plus units; maxCurrentCeiling()
    // falls back to 32 A when the charger doesn't report one. toInt()==0 on
    // garbage -> safe 6 A floor.
    else if (action == "current") {
        int amps = value.toInt();
        int hi = evseLink.maxCurrentCeiling();
        if (amps < 6)  amps = 6;
        if (amps > hi) amps = hi;
        p.met = codec::MET_SET_CURRENT;
        p.par = String(amps);
    }
    else if (action == "reboot") {
        p.met = codec::MET_REBOOT;
        p.par = "null";
    }
    // Raw vendor passthrough. Unlike the old sync copy (which forwarded an empty
    // met straight to the charger), a missing met is now a clean 400 — matching
    // what the async copy already did.
    else if (action == "bapi") {
        if (metParam.isEmpty()) {
            p.outcome     = Plan::RESPOND;
            p.statusCode  = 400;
            p.responseJson = "{\"error\":\"missing met\"}";
            return p;
        }
        p.met = metParam;
        p.par = parParam.isEmpty() ? String("null") : parParam;
    }
    else {
        p.outcome     = Plan::RESPOND;
        p.statusCode  = 400;
        p.responseJson = "{\"error\":\"unknown action\"}";
    }
    if (p.outcome == Plan::ENQUEUE &&
        (p.met.length() > EvseLink::kMaxReqMetLen ||
         p.par.length() > EvseLink::kMaxReqParLen)) {
        p.outcome     = Plan::RESPOND;
        p.statusCode  = 400;
        p.responseJson = (p.met.length() > EvseLink::kMaxReqMetLen)
            ? "{\"error\":\"met too long\"}"
            : "{\"error\":\"par too long\"}";
    }
    return p;
}

}  // namespace cmd
