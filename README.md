# EVSE aggregation gateway (ESP32)

[![CI](https://github.com/zijueyi1/evse-ble-gateway/actions/workflows/ci.yml/badge.svg)](https://github.com/zijueyi1/evse-ble-gateway/actions/workflows/ci.yml)

Firmware for an ESP32-class bridge between a local EVSE (the charging point) and a
home automation broker. The device speaks a charger-specific BLE transport on one
side and MQTT with Home Assistant discovery on the other, so the charging point can
be observed and controlled without any vendor cloud.

## Why it is worth reading

The interesting part is not "read one charger", it is the **transport-family
abstraction**. Chargers of different vintages expose mutually incompatible BLE
serial bridges: some answer a request with a single status character, some with
two, one family runs its own command language over the same characteristic layout.
The gateway probes the family at runtime, translates each family's frames into one
internal model, and serves that model over HTTP, WebSocket and MQTT.

```
            ┌──────────────┐   vendor frames   ┌──────────────────┐
  charger ──┤  link layer  ├──────────────────►│  protocol layer  │
  (BLE)     └──────────────┘                   │  (frame codec)   │
                                               └────────┬─────────┘
                                                        │ internal model
                        ┌───────────────────────────────┼──────────────────┐
                        ▼                               ▼                  ▼
                  ┌───────────┐                  ┌───────────┐      ┌───────────┐
                  │  egress   │                  │    ui     │      │   diag    │
                  │  (MQTT)   │                  │ (HTTP/WS) │      │ (health)  │
                  └───────────┘                  └───────────┘      └───────────┘
```

Three things in the tree are worth a closer look, because each is a claim with a
number attached rather than a description:

- **10-module layered architecture within a measured flash budget.** Every
  subsystem — `boot/`, `runtime/`, `link/`, `transport/`, `protocol/`, `net/`,
  `ui/`, `model/`, `diag/`, plus the 112-line `main.cpp` entry point — sits in
  its own contract-bounded unit with explicit `build_src_filter` compilation and
  `docs/flash-budget.md` tracking per-unit overhead (+352 B / +0.024 % for the
  layout split; +17 504 B / +1.170 % flash net and −48 B static RAM over the
  pre-modularisation baseline including the runtime hardening pass).
- **`main.cpp` is 112 lines over ten build entries** — a layer exists where a
  *contract* changes, not where a feature does, and every extraction had to name its
  seam out loud. [`docs/design-qa.md`](docs/design-qa.md) records the six decisions
  a reviewer would push back on, including the two files that were deliberately left
  whole because their seam does not exist yet (Q4).
- **Two builds of one tree produce one binary.** `WB_VERSION` comes from
  `git describe`, the build regenerates four page-body headers, and an exemption
  that matched a stale path prefix previously made every *second* build of a clean
  tree 48 bytes larger. The fix and the reproduction are in
  [`docs/BUILD-NOTES.md`](docs/BUILD-NOTES.md); the check is now sha256 equality
  between consecutive builds.

## Build

Four PlatformIO environments, three of which produce an image:

| variant | board | flash | uplink | console |
|---|---|---|---|---|
| `s3-devkit` | ESP32-S3-DevKitC-1 | 8 MB | WiFi | USB-CDC |
| `wroom32` | ESP32-WROOM-32 | 4 MB | WiFi | UART0 |
| `s3-eth` | ESP32-S3 + W5500 | 8 MB | wired Ethernet | USB-CDC |
| `ota` | (extends `s3-devkit`) | — | — | espota upload only |

```sh
tools/build.sh                                         # s3-devkit; makes its own 3.12 venv
tools/build.sh s3-devkit -t upload                     # flash over USB
tools/build.sh wroom32                                 # the tight variant — check it first
tools/build.sh ota -t upload --upload-port 192.0.2.10  # espota
```

### Host tests

```sh
sh tests/host/run.sh                                   # 4 suites (435 checks), ASan/UBSan clean
```

The variant name is compiled in and reported at `/api/status`; a release asset is
named after it. Adding a board means adding an environment, never editing the pin
map of an existing one — an image wired for different pins must not be silently
produced under an old name.

**Environments are named for what they build, not for a board part number**, so
they differ from the names an older checkout of this firmware used:

| old name | current name |
|---|---|
| `-e esp32s3` | `-e s3-devkit` |
| `-e esp32dev` | `-e wroom32` |
| `-e esp32s3-eth` | `-e s3-eth` |
| `-e ota` | `-e ota` (unchanged; upload convenience, builds `s3-devkit`) |

PlatformIO reports an unknown environment by listing the valid ones, so an
outdated command fails immediately rather than building the wrong board.

### Known issues

- **`pio run` alone does not work on a host whose default Python is 3.15.** A
  `pioarduino` development snapshot (`espressif32@src-b0683e39…`, version 55.3.39)
  in the shared PlatformIO home opens with a module-level `(3, 10) <= pyver < (3, 15)`
  gate, and the `lib_deps` pre-pass loads *every* installed platform, so the build
  dies with `ERROR: Python version must be 3.10, 3.11, 3.12, 3.13, 3.14.` — a message
  that names neither this tree nor the pin. `tools/build.sh` finds a 3.10–3.14
  interpreter (3.12 verified) and keeps a venv at
  `${XDG_CACHE_HOME:-$HOME/.cache}/wallbox-pio`. The `platform = espressif32@7.0.1`
  pin is correct and load-bearing; do not "fix" it,
  [`docs/BUILD-NOTES.md`](docs/BUILD-NOTES.md) works through the whole diagnosis.
- **A rebuild under a different Python may leave the four
  `include/ui/web_assets/_gen_*.h` files showing as modified with identical sizes.**
  Level-9 gzip output is not byte-stable across Python builds. Expected; the sizes
  that matter do not move, and `git checkout -- include/ui/web_assets/` restores the
  canonical copies.
- **Hosted CI covers host tests and the `s3-devkit` firmware build.**
  [`.github/workflows/ci.yml`](.github/workflows/ci.yml) runs `sh tests/host/run.sh`
  (ASan/UBSan) and `pio run -e s3-devkit` on every push and pull request. Multi-target
  builds (`wroom32`, `s3-eth`), firmware size checks, and the two-build `sha256`
  reproducibility check are still run locally via `tools/build.sh`, as documented in
  [`docs/BUILD-NOTES.md`](docs/BUILD-NOTES.md).

## Numbers

Measured with the pinned toolchain (`espressif32@7.0.1` → arduino-esp32 2.0.17 /
ESP-IDF 4.4.x), PlatformIO Core 6.2.0 on Python 3.12.16, clean tree:

| variant | static RAM | flash | app slot |
|---|---|---|---|
| `s3-devkit` | 75 528 B (23.0 %) | **1 513 433 B (48.1 %)** | 3 MB |
| `s3-eth` | 75 772 B (23.1 %) | 1 546 289 B (49.2 %) | 3 MB |
| `wroom32` | 79 364 B (24.2 %) | 1 626 753 B (**82.7 %**) | 1.875 MB |

`wroom32` is the variant to watch: 82.7 % of its app slot is gone, so anything that
adds code has to be measured there and not only on the primary variant.

Structural cost across the layout and hardening passes, per step, in
[`docs/flash-budget.md`](docs/flash-budget.md): net **−48 B RAM, +17 504 B flash
(+1.170 %)** (+352 B / +0.024 % from the modularisation and cleanup passes, plus
+24 B RAM / +17 152 B flash from thread-safety, validation, and NVS persistence
hardening), of which the single largest structural jump is +440 B for splitting
`main.cpp` 426 → 268 lines into six units. `main.cpp` itself went **755 → 426 →
268 → 112 lines** across a 10-module layered tree (`40` `.cpp` in `src/` and
`38` `.h` in `include/`).

Two consecutive builds of a clean tree produce the same `sha256`. The absolute
digest is not quoted here because `WB_VERSION` embeds the commit hash, so it moves
with every commit; what holds is that repeated builds agree with each other.

## Layout

```
src/
  main.cpp     112 lines: setup() and loop() only
  boot/        lifecycle phases — radio, link start, net bringup, services, OTA, console
  runtime/     reasons to run inside loop(): availability, discovery pump, gap monitor, housekeeping
  link/        BLE central, connection state machine, GATT discovery, per-family probes
  transport/   per-family normalisation (single-char, dual-char, own protocol language)
  protocol/    frame codec, command/parameter encoding, capability tracking
  net/         uplink (WiFi / Ethernet), MQTT client, egress bridge, boot fallback
  ui/          HTTP API + pages, WebSocket, build-time-gzipped page assets
  model/       configuration store, charge sessions, power cap, ceiling, ownership
  diag/        structured log, boot health, heap watch, watchdog, coredumps, OTA history
include/       one header per unit above, plus ui/web_assets/_gen_*.h (build products)
scripts/       pre-build hooks: version.py, precompress_settings.py
tools/         build.sh (the only supported entry point on a 3.15 host)
tests/host/    host behavioral test suite and stubs (`sh tests/host/run.sh`)
docs/          BUILD-NOTES.md, design-qa.md, flash-budget.md
```

`boot/` and `runtime/` are the deliberate exception to the contract rule: the split
inside them is by *reason to run*, because the alternative is a 755-line function
nobody can review. `build_src_filter` in `platformio.ini` lists all ten entries
explicitly, so a stray `.cpp` dropped into `src/` is never silently compiled.

## Scope and limits

- One BLE link at a time (one charger per gateway); `CONFIG_BT_NIMBLE_MAX_CONNECTIONS=1`.
- The vendor link sustains on the order of two operations per second. The gateway
  never polls faster than that; anything that needs to look live (dashboard,
  WebSocket) is served from a cache filled by the poll loop.
- No cloud dependency, no vendor account, no outbound connection except the MQTT
  broker and (optionally) NTP.
- Firmware updates: OTA over the network with rollback, or USB.
- Charging-point behaviour differs between firmware vintages; the gateway degrades
  to read-only where a write is not known to work on that vintage.
- Host behavioral suite (`sh tests/host/run.sh`, 4 suites / 435 checks compiled with
  `clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined` against
  minimal stubs in `tests/host/stubs/`) covers `frame_codec`, `stop_guard`,
  `zentri_normalize`, `cmd`, `control`, `config`, and `log`. Hardware-coupled
  units (`ble.cpp`, `web.cpp`, `mqtt.cpp`) remain gated by target compilation, the
  size lines, and `pio check -e s3-devkit --skip-packages`.

## Licence

MIT. See `LICENSE`; the notice of the source it was built on is inside it.
Third-party components and their licences are listed in `ATTRIBUTION.md`.
