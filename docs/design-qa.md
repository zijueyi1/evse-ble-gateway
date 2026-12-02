# Design Q&A

Decisions that a reviewer would reasonably challenge, with the reasoning that
produced them. Each entry is written to be answerable out loud, not just
defensible on paper: question, decision, why, and when it would be revisited.

The point of keeping this file is that "we thought about it and decided" is a
different artefact from "nobody noticed". Where a decision deliberately leaves a
problem in place, the entry says so and says what would have to be true for the
answer to change.

---

## Q1. Why does the HTTP contract stay untouched?

**Question.** The tree renames modules, namespaces, device objects and files, and
confines the vendor's binary-protocol vocabulary to one constant — but the HTTP API
still takes `?action=bapi`, and its JSON keys still say what they said. Why is
*that* name exempt?

**Decision.** The HTTP contract is left exactly as it is. Renaming an API surface
is not a structural change; it is a semantic one, and it is a separate piece of
work with its own compatibility burden.

**Why.**

1. **`action=bapi` is not an internal name, it is a published one.** It is sent
   by the bundled web UI (41 call sites in `ui/web.cpp`) *and* by the Home
   Assistant integration, which people install separately and which this
   repository does not control. Renaming it server-side breaks every existing
   integration silently: the call returns an error object, and the UI shows a
   blank card rather than "your version is too old".
2. **A compatibility alias is a design decision, not a rename.** Keeping the old
   value working means two code paths, a deprecation note, and a documented
   removal version — a small piece of interface design. Mixing that into a change
   whose whole claim is "nothing changed but the layout" would make the claim
   false: the API would have grown a second spelling, and the measured cost of
   the layout work would no longer be the only thing that moved.
3. **The documentation would disagree with the firmware mid-flight.** The MQTT
   contract and the integration notes describe the current spelling. Renaming
   halfway leaves the docs describing the old API and the firmware accepting a new
   one, which is worse than either consistent state.
4. **The cost of waiting is zero.** The name is in the API surface, not in the
   code's structure: no module is harder to move because of it.

**What this leaves behind, stated plainly.** `bapi` survives in the tree as an
HTTP query value (`action=bapi`, 41 references) and as the MQTT command subtopic
`<base>/bapi`. It is the last vendor-derived word in an externally visible
contract, and it is still there because two clients this repository does not ship
speak it.

**When this gets revisited.** With the interface redesign: the command surface
moves to a versioned path (`/api/v1/...`) with an explicit deprecation window for
the old spelling, and the MQTT subtopic moves with it so that both transports are
renamed in one release rather than two.

**One-line answer.** "Structure changed, contracts did not — and `action=bapi` is
a contract two separately-shipped clients depend on, so renaming it needs a
deprecation path, which is an interface-design task and not a rename."

---

## Q2. Why does a rename cost 0 bytes while a file split costs 0.06 %?

**Question.** The measurement record says a whole-tree rename of 50 files costs
exactly zero bytes of flash, but splitting `main.cpp` into ten units costs 464.
Is the second number a sign the split was done badly?

**Decision.** Neither: it is the expected shape, and it is the reason the record
keeps both figures.

**Why.** Symbol names never enter the flashable image — they live in the ELF
symbol table, which `esptool` does not package — so renaming everything is free.
A translation-unit boundary is not free: calls that could be inlined across the
old file's internal boundaries become real call frames, per-file constants become
per-unit constants, and function-local statics become named file-scope objects.
464 bytes is 0.015 % of a 3 MB app slot for ten units, which is the cheapest
structural change in the tree.

**One-line answer.** "Renaming is free because names are not in the image;
splitting costs a little because inlining is."

---

## Q3. Why is +17 504 B (+1.170 %) of flash accepted instead of pushed back with LTO or a partition-table edit — and what does waiting cost?

**Question.** The modularisation pass ended 352 B above where it started
(1 495 929 B at baseline → 1 496 281 B after page-asset and comment cleanup,
having peaked at 1 496 809 B right after the `main.cpp` split), and the
subsequent concurrency, protocol-validation, and NVS persistence hardening pass
added 17 152 B to end at 1 513 433 B at head (+17 504 B net over baseline). Two
standard levers would take bytes back — `-flto` on the link line, or a partition
table that hands the app slot more room. Neither is pulled, and the growth is
recorded as the price of the work. Why is +17 504 B not worth a lever?

**Decision.** The growth stays and is carried in `docs/flash-budget.md`. LTO is
not used; the partition tables are not re-laid-out to buy the bytes back.

**Why.**

1. **The number is inside the tolerance the ledger already set.** `docs/flash-budget.md`
   states two rules: a move-only step must land within ±0.3 % of the running
   baseline, and a step that grows flash by more than 5 % is redone rather than
   merged. The modularisation itself landed at +352 B (+0.024 %, well inside
   ±0.3 %), and the hardening pass added +17 152 B (+1.146 % of the modularised
   figure), bringing net growth over the 1 495 929 B baseline to +17 504 B
   (+1.170 %) — well under the 5 % ceiling. Everything after the extraction
   milestone nets to +17 088 B (1 496 345 → 1 513 433 B, +1.142 % of that
   milestone's figure). By the ledger's own arithmetic nothing was spent here
   that a lever should be pulled for.
2. **LTO was never attempted in this tree, so "LTO would have been cheaper" is
   an unmeasured claim here.** `grep -rni flto` over the repository (excluding
   `.git/` and `.pio/`) returns nothing, and `grep -rnwi lto` returns nothing
   either: no `-flto` in `platformio.ini`, no experiment recorded in `docs/`, no
   branch. What the tree does have is a link line the Arduino core already passes
   `-fno-lto` to, which makes the lever link-flag surgery — remove that flag, add
   `-flto` — rather than a build option. And while `tests/host/run.sh` provides
   host behavioural checks for pure protocol, safety, normalization, command-plan,
   and configuration units (435 checks across 4 suites under ASan/UBSan), it stubs
   out FreeRTOS, NimBLE, and the Arduino core — so neither those checks nor
   "it links", the size line, and `pio check -e s3-devkit --skip-packages`
   can see an LTO build inlining and reordering across the Arduino core; the one
   that moves is the size line, which is exactly the number that would be read as
   proof of success. **Needs an LTO build of this tree to answer** — item 1 at the
   end of this file.
3. **The partition-table lever buys back 17 504 B out of 3 145 728 B and cannot
   reach the devices it would be for.** `partitions_8mb.csv` gives `app0`/`app1`
   0x300000 each — the 3 MB slot head is 48.1 % of, so 17 504 B is 0.556 % of
   one slot. The 4 MB table has nothing to lend: `partitions_ota.csv` allocates
   0x1E0000 per app partition (1 966 080 B, the slot `wroom32` fills to 82.7 %),
   and `platformio.ini` states that the 4 MB part "fits `partitions_ota.csv`
   exactly". Both partition files carry the same warning in their own headers: a
   partition-table change cannot be applied over OTA, so existing installs keep
   the old table until a USB re-flash. A re-layout that reclaims 17.5 KB cannot
   be delivered to a single unit already in the field.

**What this costs, stated plainly.** Two things a reader has to accept. The
thresholds are *documented ceilings*, not free headroom: the 17 504 B net growth
is real, it sits alongside tight headroom on the 4 MB variant, and
`docs/flash-budget.md` requires every later change to be measured on `wroom32`
first — where the entire remaining budget is 339 327 B of the 1 966 080 B slot.
And the decision is defensible as "inside budget and honestly recorded", not
as "optimal": the cheaper lever has never been measured here, so what is being
defended is the bookkeeping, not a proof that no lever would have paid.

**When this gets revisited.** When the next change cannot fit `wroom32`, in this order:
measure the LTO build first (item 1), and re-lay out the 8 MB table only if that
is not enough — because a flag change ships in the next image and a slot change
needs a USB cable.

**One-line answer.** "+352 B (0.024 %) was the cost of modularisation and +17 152 B
bought mutex-guarded config snapshots, NVS verification, protocol bounds/ID checks,
and log-ring locking (+1.170 % net, well inside the 5 % budget) — while LTO is
untested link surgery and a partition re-layout cannot be delivered over OTA."

---

## Q4. Why is `main.cpp` 112 lines over ten build entries, rather than three or five files split by feature?

**Question.** `src/main.cpp` went 755 → 426 → 268 → 112 lines, and
`platformio.ini`'s `build_src_filter` now lists ten entries — `main.cpp` plus
nine directories. Ten units for 643 lines of code is a lot of boundaries. Why
this shape rather than three or five files split by feature?

**Decision.** The split follows contracts, not features. A layer exists where a
*contract* changes, and each extraction is one translation-unit boundary that
has to be justifiable by a seam a reader can name out loud.

**Why.**

1. **The criterion is a sentence per boundary.** Every directory in
   `platformio.ini` that also appears in `README.md` "Layout" is a place where the
   contract changes: `link/` (BLE link: connection state, GATT discovery),
   `transport/` (per-family normalisation — one status character, two, or a family
   with its own command language), `protocol/` (frame codec and the charger's
   method codes), `net/` (uplink, MQTT client, egress bridge), `ui/` (HTTP surface,
   WebSocket, build-time-gzipped page assets), `model/` (config store, charge
   sessions, power cap, ownership), `diag/` (log, boot health, heap watch,
   watchdog, coredumps). A *feature* split has no such sentence: "the BLE stuff"
   is not something a reader can check a call against.
2. **`boot/` and `runtime/` are the deliberate exception: phases, not contracts.**
   `setup()` and `loop()` are the two things the framework calls, and inside them
   the split is by *reason to run* — six units in `src/boot/` (299 lines), four in
   `src/runtime/` (210 lines) — because the alternative is a 755-line function
   nobody can review. Their price is the visible part of the ledger: +440 B for
   `main.cpp` 426 → 268 with six new units, +24 B for 268 → 112 with four, so
   464 B for 643 lines leaving one file.
3. **Three or five files by feature would have produced the three files that are
   already too large.** At head `src/ui/web.cpp` is 5 105 lines, `src/link/ble.cpp`
   2 313 and `src/net/mqtt.cpp` 1 745 — the feature split is where this tree
   already is, and those are its leftovers. Judgement, based on those line counts:
   a feature boundary is a directory, and a directory does not stop a file from
   growing to five thousand lines, because nothing crosses it at compile time.

**What this costs, stated plainly.** 464 B of call frames and per-unit constants
(0.015 % of the 3 MB slot), ten `.cpp` files where one existed, one jump across a
unit boundary for every call that used to be inlined, and a `build_src_filter`
that has to be edited whenever a directory is added. That last one is deliberate —
the comment says a stray `.cpp` dropped into `src/` must not be silently compiled
— but it is a standing tax on adding a layer, paid by whoever adds the eleventh
entry.

**Two limits of this answer, stated as such.**

- **Why `link/ble.cpp` and `ui/web.cpp` were not split further.** This is where
  the criterion stops paying. `link/ble.cpp`'s seam is per-family — a probe plus
  three family implementations — and those three files share no vocabulary until
  the family enum exists; `ui/web.cpp`'s seam is api / pages / backpressure /
  auth, and the page bodies, the `PRECOMPRESS_*` markers and
  `scripts/precompress_settings.py`'s `SOURCE = Path("src/ui/web.cpp")` all have
  to move with it. Both omissions are tabulated at the end of this file, each with
  the dependency that blocks it.
- **What would make it pay.** One named seam each, and the same treatment the
  ten-unit split got: build, size line, and a count of the state that becomes
  cross-unit. **Needs those two splits measured to answer** — item 3 at the end of
  this file. Splitting the largest file in the tree against an unmeasured cost is
  how a size argument stops being checkable, which is why the criterion is allowed
  to stop here and say so.

**When this gets revisited.** With the two splits above, in this order: `ble.cpp`
once the family enum exists (it unblocks three files at once), then `web.cpp`
together with the page-asset pipeline, because doing them in the other order means
moving `scripts/precompress_settings.py` twice.

**One-line answer.** "A layer is a place where a contract changes, and every
extraction had to name its seam — ten boundaries for 464 B is the price of
`main.cpp` fitting on a screen, and the two files that stayed whole are the two
where the seam does not exist yet."

---

## Q5. Why is `platform = espressif32@7.0.1` kept, and PlatformIO wrapped in `tools/build.sh` instead of changing the pin?

**Question.** The tree failed to build with `ERROR: Python version must be 3.10,
3.11, 3.12, 3.13, 3.14.` while `platformio.ini` pinned `espressif32@7.0.1`. The
obvious responses are to change the pin, to drop the pin, or to point PlatformIO
at a different interpreter. The tree takes the third and neither of the first
two, which is a shell script instead of a one-line edit. Why?

**Decision.** The pin stays byte-identical, and `tools/build.sh` finds a
3.10–3.14 interpreter, keeps a virtualenv outside the repository, and runs
PlatformIO from it.

**Why.**

1. **The error was not from this platform.** `docs/BUILD-NOTES.md` records the
   mechanism end to end: a `pioarduino` development snapshot landed in the shared
   PlatformIO home at 12:15:07 (`~/.platformio/platforms/espressif32@src-b0683e39…`,
   `platform.json` version `55.03.39`) whose `platform.py` opens with
   `(3, 10) <= pyver < (3, 15)` or `SystemExit(1)`. Every `pio run` loads it,
   because the `lib_deps` pre-pass sweeps *all* installed platforms to work out
   which libraries are built in — `install_project_env_dependencies()` →
   `_install_project_env_libraries()` → `install_dependency()` →
   `get_builtin_libs()` → `PlatformFactory.new()` per installed platform. Five
   `lib_deps` entries is enough to trigger the sweep. Meanwhile 7.0.1 resolves to
   `~/.platformio/platforms/espressif32@7.0.1` and installs arduino-esp32 2.0.17
   (`3.20017.241212+sha.dcc1105b`).
2. **Changing the pin would move the yardstick every size in this repository was
   measured with.** 8.x brings arduino-esp32 3.x / ESP-IDF 5, which
   `platformio.ini`'s comment says this firmware does not build against; dropping
   to 6.12.0 or 6.9.0 changes the core underneath the image and invalidates
   1 513 433 B, the whole per-step table, and the `wroom32` ceiling every later
   change is checked against.
3. **Wrapping is the fix that touches only the host.** `tools/build.sh` searches
   `python3.14` … `python3.10`, creates
   `${XDG_CACHE_HOME:-$HOME/.cache}/wallbox-pio`, reuses the existing
   `~/.platformio` package store, and execs `pio run -e "$env_name"`. The
   documented alternative — pointing `PLATFORMIO_CORE_DIR` at a core dir whose
   `platforms/` omits the snapshot — does work, and was verified, but the core-dir
   path is embedded in the image (measured on an earlier baseline tree
   as 1 496 553 B instead of 1 496 745 B — a 192 B shift). So it is a
   diagnostic, not the committed path.

**What this costs, stated plainly.**

- **The tree now depends on an out-of-tree venv.** `pio run -e s3-devkit` does not
  work on this host, so `tools/build.sh` is the only correct entry point. Every
  build instruction in `README.md` therefore goes through the wrapper, which means
  the quickstart is one indirection longer than "the obvious command" — and a
  reader who types `pio run` from memory gets the interpreter error back.
- **The tree depends on the host having *some* 3.10–3.14 interpreter.** No
  interpreter, no build; the failure-mode table's remedy is
  `brew install python@3.12` or `PYTHON=/path/to/python3.12`.
- **A reader who deletes the cache pays a 2–4 min framework rebuild**, against
  4–20 s for later builds — and the venv is invisible until it is missing.
- **The wrapper has one job and no test.** If it picks a wrong interpreter the
  failure is the same message it exists to prevent, so the thing that has to be
  right is a `python_ok()` range check in a shell script.

**When this gets revisited.** When ESP-IDF 5 support is actually undertaken —
then the pin moves to an 8.x release and every figure in `docs/flash-budget.md`
is re-measured in one pass. Not before: a pin bump is a re-baselining, not a fix.

**One-line answer.** "The pin was never the problem — an unrelated platform in
the shared PlatformIO home gates on the host interpreter — so the fix belongs to
the host, and a wrapper that finds a 3.10–3.14 venv costs one wrapper
indirection in the build commands instead of invalidating every measured byte."

---

## Q6. Why are the four `_gen_*_body_gz.h` headers committed, and why is "two builds, one sha256" checkable?

**Question.** The build regenerates
`include/ui/web_assets/_gen_{settings,info,dashboard,sessions}_body_gz.h` on every
run — 3 102 lines, 306 735 B committed. Committing build output is normally a
mistake. And twice, on the same earlier tree, the build produced two
different binaries 48 bytes apart. Why do the headers stay in Git, and why is
byte-identity between two builds a gate rather than a nicety?

**Decision.** The headers stay committed, and "two consecutive builds of a clean
tree produce the same `sha256`" is checkable — sha equality, not size equality.

**Why.**

1. **The gate exists because the failure was exactly the double build.**
   `scripts/version.py` derives `WB_VERSION` from `git describe` and appends
   `-dirty` while the tree has tracked changes, and it exempted the generated
   headers from that decision by matching a path prefix, `include/_gen_`. When the
   sources were split into layers the headers moved to `include/ui/web_assets/`,
   so the anchor matched nothing: in the earlier reproduction, the first
   build of a clean tree stamped a clean version and measured 1 496 745 B,
   rewrote the four headers and left them modified, and the second build saw the
   changes the first one had just made and measured 1 496 793 B. Same tree, two
   binaries, 48 bytes apart — and the difference the `-dirty` suffix exists to
   signal was being manufactured by the build itself.
2. **Two fixes, and both have to be in place or the gate is unreachable.**
   `scripts/version.py`'s `_is_generated()` now tests the basename —
   `name.startswith("_gen_") and name.endswith("_body_gz.h")` — so a future move
   cannot silently break the exemption again; and the committed bytes are the ones
   the build emits, so the first build has nothing left to dirty. The second
   changes no firmware: the pages are re-gzipped from `src/ui/web.cpp` every build
   regardless of what is checked in.
3. **Committing the output buys one property worth more than the usual
   objection.** After a build of a clean checkout, `git status --short` is empty,
   so "the build changed nothing" is a command rather than an argument. With an
   untracked build product there is nothing to compare and the question cannot be
   asked of Git at all. The bytes here are the build hook's output, not a
   hand-edited copy: a stale header would be a second source of truth for the same
   page.
4. **sha, not size, because the size line is insensitive to the thing that
   broke.** The 48 B shift (or 32 B depending on image alignment) moved only
   because `-dirty` is six characters on a version string; a regenerated header
   whose gzip bytes differ while its length is identical leaves the flash figure
   identical and changes what is served. And the size line is a function of
   `WB_VERSION`, the toolchain and the embedded `PLATFORMIO_CORE_DIR` as well, so
   two equal sizes from two different trees prove nothing in either direction —
   while a digest answers the only question the check asks: did this build produce
   what the last one produced?

**What this costs, stated plainly.**

- **`git status` has one documented false-positive mode.** Level-9 gzip output is
  not stable across Python builds — `scripts/precompress_settings.py` compresses
  at level 9 with `mtime=0`, and the four lengths are identical on Python
  3.9/3.12/3.15 while the bytes are not — so a rebuild on a different interpreter
  can leave these four files showing as modified with the sizes unchanged. That is
  expected, not damage, and `git checkout -- include/ui/web_assets/` puts the
  canonical copy back; but anyone scripting "clean tree" has to exempt these four
  paths the way `scripts/version.py` does, and a naive CI check will fail on a
  correct build.
- **306 735 B of committed output that no build links.** The pages are re-gzipped
  from source every time, so editing these headers changes nothing, and a reviewer
  reading them is reading a build product that happens to be versioned.
- **The check is run by hand.** There is no CI — `docs/BUILD-NOTES.md`
  names that gap in its own section — so the property holds because someone built
  twice and compared digests, not because something enforces it.

**When this gets revisited.** When the one-shot script that `docs/BUILD-NOTES.md`
describes as the obvious next piece of work exists: clean, build, read both size
lines, compare `sha256`, fail on drift. That script is also what would turn the
false-positive mode above from a paragraph into a rule.

**One-line answer.** "The headers are committed so a rebuild can be *checked* —
`git status` empty means the build changed nothing — and the gate is sha equality
because the failure was two builds disagreeing, which the size line cannot see."

---

## Measurements this log is waiting on

Three claims in the entries above are open. None of them can be settled by
argument, so each is written as the measurement that would settle it.

1. **An LTO build of this tree.** `-flto` on the link line with `-fno-lto`
   removed from the framework's link flags, built clean, on `s3-devkit` and
   `wroom32`, with the same `PLATFORMIO_CORE_DIR` as the recorded figures. Until
   it exists, Q3's "LTO would have been cheaper" is a hypothesis, and the only
   fact is that `flto` appears nowhere in the tree.
2. **The cost of a partition-table re-layout.** Needs a variant of
   `partitions_8mb.csv` that gives the net flash growth back, its measured image,
   and the number of deployed units that would keep the old slots until a USB
   re-flash. The last figure is a field count nobody has taken.
3. **The flash cost and the coupling cost of splitting `ui/web.cpp` (5 105 lines)
   and `link/ble.cpp` (2 313 lines).** Both need the treatment the ten-unit split
   got — a build, a size line, and a count of the state that becomes cross-unit —
   before Q4's "this is where the criterion stops paying" is anything but a
   judgement.
