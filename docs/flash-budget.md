# Flash and RAM budget

The rule for every structural step in this repository: **build, then measure.**
No step is "done" until the build succeeds and its size line is recorded below.
A step that grows flash by more than 5 % of the running baseline is redone
rather than kept — the point of the work is structure, not features.

## Measured baseline

Pre-modularisation single-directory baseline, built with the
toolchain pinned in `platformio.ini` (`platform = espressif32@7.0.1`,
`framework = arduino` → arduino-esp32 2.0.17 / ESP-IDF 4.4.x).

| variant | RAM used / total | Flash used / total | share | app slot |
|---|---|---|---|---|
| `s3-devkit` | 75 576 B / 327 680 B | 1 495 929 B / 3 145 728 B | **23.1 % / 47.6 %** | 3 MB (`partitions_8mb.csv`) |
| `s3-eth` | 75 740 B / 327 680 B | 1 529 265 B / 3 145 728 B | **23.1 % / 48.6 %** | 3 MB (`partitions_8mb.csv`) |
| `wroom32` | 79 340 B / 327 680 B | 1 609 705 B / 1 966 080 B | **24.2 % / 81.9 %** | 1.875 MB (`partitions_ota.csv`) |

Both non-primary variants remain within their limits at head after the
modularisation, cleanup, and runtime hardening passes: `s3-eth` 75 772 B /
1 546 289 B (23.1 % / 49.2 %), `wroom32` 79 364 B / 1 626 753 B
(24.2 % / 82.7 %). `wroom32` leaves 339 327 B of its 1 966 080 B app slot,
which is the check that matters — the wired variant compiles different code
(different uplink path) and the 4 MB variant has the least room to absorb a
mistake.

**Read the `wroom32` row before assuming there is room.** The 8 MB variants sit
near half full and can absorb structural work; the 4 MB variant is above 80 % of
its app slot. Anything that adds code has to be checked on `wroom32`, not just on
the primary variant — a step that looks cheap at 47.6 % can be the one that
stops the small-flash build from linking.

Notes on reading the table:

- RAM headroom is real but not free: the firmware keeps a BLE stack, an async
  HTTP server and a JSON document pool alive at once, and these numbers are
  static allocation. Runtime heap is measured at /api/status, not here.
- Static figures move when source files are split, because inlining across
  translation-unit boundaries stops being possible. A step that only moves code
  should come out within ±0.3 %; a bigger change means something was
  accidentally duplicated or a `static` became external.
- Two steps below *reduced* RAM by collapsing duplicate string literals into one
  declaration. That is a real effect, not measurement noise: the linker keeps one
  copy of each literal, and the same UUID was previously emitted three times.

## Per-step record (`s3-devkit` unless noted)

Rows are ordered; each figure is a clean-tree build taken immediately after that
step and before the next one started.

| step | RAM | Flash | delta vs previous | note |
|---|---|---|---|---|
| baseline | 75 576 B (23.1 %) | 1 495 929 B (47.6 %) | — | pre-modularisation baseline |
| relocate into layers | 75 576 B (23.1 %) | 1 496 049 B (47.6 %) | +120 B | compiler embeds the longer source paths |
| module file-name cleanup | 75 576 B (23.1 %) | 1 496 049 B (47.6 %) | 0 | identifier cleanup only |
| namespace alignment | 75 576 B (23.1 %) | 1 496 049 B (47.6 %) | 0 | identifier cleanup only |
| singleton alignment | 75 576 B (23.1 %) | 1 496 049 B (47.6 %) | 0 | identifier cleanup only |
| extract egress bridge | 75 584 B (23.1 %) | 1 496 337 B (47.6 %) | +8 B / +288 B | one extra translation unit |
| extract charge feed | 75 584 B (23.1 %) | 1 496 229 B (47.6 %) | −108 B | statics left the main unit |
| extract gateway info | 75 584 B (23.1 %) | 1 496 261 B (47.6 %) | +32 B | — |
| extract uplink fallback | 75 584 B (23.1 %) | 1 496 405 B (47.6 %) | +144 B | — |
| frame codec isolation | 75 584 B (23.1 %) | 1 496 425 B (47.6 %) | +20 B | — |
| gatt profiles declared once | 75 504 B (23.0 %) | 1 496 345 B (47.6 %) | −80 B / −80 B | duplicate literals collapsed |
| page-asset provenance fix | 75 504 B (23.0 %) | 1 496 345 B (47.6 %) | 0 | comment-only regeneration; content hashes unchanged |
| boot sequence split | 75 504 B (23.0 %) | 1 496 785 B (47.6 %) | +440 B | `main.cpp` 426 → 268 lines, six new units |
| loop body split | 75 504 B (23.0 %) | 1 496 809 B (47.6 %) | +24 B | `main.cpp` 268 → 112 lines |
| log ring buffer initialised | 75 504 B (23.0 %) | 1 496 793 B (47.6 %) | −16 B | `= {}` on a 16 KB `.bss` member (+16 B) with clean-tree re-measurement (−32 B removing `-dirty`) |
| comment tidy in the page bodies | 75 504 B (23.0 %) | 1 496 761 B (47.6 %) | −32 B | comment-only; seven comments sat inside the compressed page bodies |
| web info page & comment cleanup | 75 504 B (23.0 %) | 1 496 281 B (47.6 %) | −480 B | removed external releases link from `/info` page body and cleaned internal comments |
| runtime safety & validation hardening (HEAD) | 75 528 B (23.0 %) | 1 513 433 B (48.1 %) | +24 B / +17 152 B | thread-safe config snapshots, NVS verification, BLE/MQTT/HTTP bounds and id checks, log-ring spinlock |

Net over the whole sequence: **−48 B RAM, +17 504 B flash (+1.170 %)** (+352 B /
+0.024 % from layered modularisation and asset cleanup, plus +24 B RAM /
+17 152 B flash from runtime hardening). The layered modularisation itself cost
very little, which is what a sequence made of contract-aligned translation units
and one file split per layer should cost; the subsequent hardening step added
explicit FreeRTOS mutex value-snapshots for configuration, per-key NVS write
verification, protocol bounds/ID validation, and log-ring spinlocks while keeping
static RAM change to +24 B (−48 B vs baseline).

## Modularisation overhead and flash budget

How layered modularisation and runtime hardening affect flash and RAM
usage across the build milestones. Every row is a clean-tree build of `s3-devkit`.

| milestone | RAM | Flash | vs baseline | what the pass did |
|---|---|---|---|---|
| pre-modularisation baseline | 75 576 B | 1 495 929 B | — | single-directory layout |
| layered layout | 75 576 B | 1 496 049 B | +120 B | 26 `.cpp` + 31 `.h` organised into layers; the delta is the longer source paths the compiler embeds |
| identifier normalisation | 75 576 B | 1 496 049 B | +120 B | module, namespace, and singleton identifiers aligned to layer boundaries — **0 bytes** delta vs previous |
| module & protocol extraction | 75 504 B | 1 496 345 B | **+416 B = 0.028 %** | four extracted modules, frame codec, shared GATT profiles |
| asset & comment cleanup | 75 504 B | 1 496 281 B | **+352 B = 0.024 %** | `main.cpp` split into 10 modules, log buffer initialised, and page/comment cleanup |
| head | 75 528 B | 1 513 433 B | **+17 504 B = 1.170 %** | runtime safety & validation hardening (mutex config snapshots, NVS checks, BLE/MQTT/HTTP guards, log spinlock) |

The key observation: **identifier and namespace normalisation costs zero bytes
of flash**, while real size changes come strictly from translation-unit boundaries
and shipped compressed assets.

### Where the 0.028 % actually comes from

Not from identifier length. Symbol names do not enter the flashable image at all —
they live in the ELF symbol table, which `esptool` does not put in the `.bin`. The
identifier-normalisation row is the proof: zero bytes changed. Anyone claiming
that "longer symbol names cost space" is reading the `.elf` size by mistake.

The delta comes from **translation-unit boundaries**. Every extracted module is a
new unit, so (a) calls that were previously inlined across the old file's internal
boundaries become real call frames, (b) small per-unit tables and constants that
used to exist once per file now exist once per unit, and (c) function-local
statics become named file-scope objects. Splitting `main.cpp` from 755 to 112
lines added +464 B of call-frame and boundary overhead (offset by compressed
page-asset cleanup to leave +352 B for the modularisation phase before runtime
hardening brought the tree to **+17 504 B** net), and that is a cheap structural
win — 10 units for 0.015 % of the 3 MB image.

Some steps also came out **smaller** than their predecessors, and not by accident:
extracting the charge feed moved statics out of the main unit (−108 B), declaring
the GATT profiles once let the linker keep one copy of each UUID literal instead of
three (−80 B), and tidying comments and removing an unused external link inside the
compressed page bodies shortened the served bytes because everything inside the
`PRECOMPRESS_*` blocks ships in flash. A step that only moves code should land
within ±0.3 %; anything larger means something was duplicated, or a `static` went
external and started being emitted per unit.

### Measure on a clean tree, or the number moves

`WB_VERSION` comes from `git describe`, and the hook appends `-dirty` when the
tree has tracked changes. A six-character suffix moves the flash figure by around
32–48 bytes depending on image section alignment, so a size taken mid-work is not
comparable with one taken after the change is in place. Every row above is from a
clean tree; each figure was reproduced by rebuilding the same tree in a different
absolute path, which produced the identical byte count.

"Clean tree" has to mean clean *before the build as well as after it*, and until
late in the work it did not. The build regenerates four page-body headers (next
section), and the hook that appends `-dirty` was supposed to exempt them; the
exemption matched `include/_gen_`, a path the headers had already moved away from.
So in the earlier reproduction, the first build of a clean tree stamped
`-dirty`-free and measured 1 496 745 B, while a *second* build of the same tree
saw the headers it had just rewritten and measured 1 496 793 B. Same tree, two
binaries, 48 bytes apart — the difference the suffix is supposed to signal was
being manufactured by the build itself. Fixed in two places: the exemption now keys
on the file name, and the committed headers are the ones the build produces. Two
consecutive builds now produce the same `sha256`; `docs/BUILD-NOTES.md` has the
reproduction.

### The committed page assets are build products, not sources

Four headers — `include/ui/web_assets/_gen_{settings,info,dashboard,sessions}_body_gz.h`
— are generated by `scripts/precompress_settings.py` at the start of every build,
and they are **also committed**. That is deliberate, and it buys one specific
property: after a build of a clean checkout, the work tree is still clean, so
"the build changed nothing" can be checked with `git status --short` instead of
argued about.

Three things follow, and a reader comparing sizes should know all three:

1. They are **output**, not input. The build re-gzips the `PRECOMPRESS_*` bodies
   out of `src/ui/web.cpp` every time, so editing these headers changes nothing,
   and the committed copies are never what a build actually links.
2. **Their bytes depend on the host's Python zlib.** Level-9 gzip output is not
   stable across Python builds: on Python 3.12 these files hold one set of bytes,
   on 3.9 or 3.15 another set of exactly the same length. The committed copies
   are the ones the recorded toolchain (Python 3.12.16) produces.
3. So a rebuild under a different Python may leave them showing as modified with
   **the sizes unchanged** — the two numbers this document is about do not move.
   That is expected, not damage; the repository's copy stays the canonical one
   and `git checkout -- include/ui/web_assets/` puts it back.

## Interface names are a separate decision from structure

One thing in this tree is deliberately *not* renamed by the layout work, and the
measurement above is why it can wait: the HTTP command contract (`?action=bapi`
and the JSON keys beside it) is sent by the bundled UI and by a separately shipped
integration, so changing it is an interface-design task with a deprecation window,
not a structural one. The reasoning is recorded as Q1 in `docs/design-qa.md`.
Nothing in the size figures depends on it: the name lives in the API surface, not
in any module boundary.

## Reproducing a measurement

```sh
tools/build.sh s3-devkit                        # RAM 75 528 B / flash 1 513 433 B
tools/build.sh wroom32 | tail -8                # the tight one; check it before adding code
tools/build.sh s3-eth  | tail -8                # wired variant: different uplink code paths
```

`tools/build.sh` is not decoration: PlatformIO has to run on Python 3.10–3.14,
and the `pio` on `PATH` here is a Python 3.15 install that aborts before
compiling anything. The wrapper finds a supported interpreter and keeps a venv
outside the repository. `pio run -e <env>` works identically once you are inside
such an interpreter; see `docs/BUILD-NOTES.md` for why the interpreter, and not
the platform pin, is the thing that has to be right.

A first build after changing `platformio.ini` (or after a fresh checkout) takes
longer than later ones because the framework is rebuilt; the numbers above were
taken from builds of the same source that produced `firmware.bin`. Compare sizes
only between builds that share a `PLATFORMIO_CORE_DIR`: the package root path is
embedded in the image, and pointing it elsewhere moves the flash figure by a
couple of hundred bytes.
