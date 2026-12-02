# BUILD-NOTES — what this tree needs to build, and how it broke

This file exists because the repository shipped a `firmware.bin` that the machine
that produced it could no longer rebuild. The binary was real (it rebuilds byte
for byte, see *Verification* below), but `pio run -e s3-devkit` failed with an
error that named neither the tree nor the pin. This is the record of what
happened, so the next person does not spend an hour on the same contradiction.

Short version:

```sh
tools/build.sh                # s3-devkit; creates its own Python 3.12 venv
tools/build.sh wroom32        # any env from platformio.ini
```

Do not call `pio run` directly on this machine — the `pio` on `PATH` runs on
Python 3.15 and every build dies before compiling anything. Why is below.

## Toolchain requirements

| item | requirement | why |
|---|---|---|
| PlatformIO Core | **6.2.0** (`pio --version`) | the version every measurement in `docs/flash-budget.md` was taken with |
| PlatformIO host Python | **3.10 – 3.14, 3.12 verified** | Core itself runs on newer Pythons; the failure comes from platform scripts that gate on the version, see below. 3.12.16 is what the recorded sizes were produced with |
| platform | `espressif32@7.0.1` (pinned in `platformio.ini:24`) | official release; ships arduino-esp32 2.0.17 / ESP-IDF 4.4.x. **The pin is correct and resolves to the real package** — see *Is the pin wrong?* |
| framework package | `framework-arduinoespressif32 ~3.20017.0` → installed `3.20017.241212+sha.dcc1105b` | that is arduino-esp32 2.0.17 |
| cross toolchain | `toolchain-xtensa-esp32s3 8.4.0+2021r2-patch5` | from the platform manifest |
| board definition | `esp32-s3-devkitc-1`, 8 MB flash, `partitions_8mb.csv` | 3 MB OTA app slot |

The venv `tools/build.sh` creates lives outside the repository
(`${XDG_CACHE_HOME:-$HOME/.cache}/wallbox-pio`), reuses the existing
`~/.platformio` package store, and is never committed. Nothing global is
modified: the pipx `pio`, the system Python and `~/.platformio/platforms` are all
left exactly as they were.

## The failure, and what actually caused it

Observed on 2026-11-12 at 17:53, with `.pio/build/s3-devkit/firmware.bin` sitting
there from 16:16 the same afternoon:

```
$ pio run -e s3-devkit
Processing s3-devkit (board: esp32-s3-devkitc-1; platform: espressif32@7.0.1; framework: arduino)
ERROR: Python version must be 3.10, 3.11, 3.12, 3.13, 3.14.
Current Python version: 3.15.2
```

The message is not from `espressif32@7.0.1`. It comes from a **different, unrelated
platform that happened to be installed in the same PlatformIO home**: a
`pioarduino` development build, the git snapshot kept at
`~/.platformio/platforms/espressif32@src-b0683e39f42abb423519f4ec756d4ea1`
(`platform.json` version `55.03.39`, repository
`github.com/pioarduino/platform-espressif32`). Its `platform.py` opens with a
module-level gate:

```python
allowed = (3, 10) <= pyver < (3, 15)
if not allowed:
    print(f"ERROR: Python version must be {supported}.", file=sys.stderr)
    raise SystemExit(1)
```

Every `pio run` reaches that file, because the library-dependency pre-pass
sweeps **all** installed platforms to work out which libraries are built in:

```
pio run
 → run/processor.py        install_project_env_dependencies()
 → package/commands/install.py  _install_project_env_libraries()
 → package/manager/library.py   install_dependency() → is_builtin_lib(name)
 → package/manager/library.py   get_builtin_libs()
 → for pkg in PlatformPackageManager().get_installed():
       PlatformFactory.new(pkg)          # ← loads every platform's platform.py
```

`lib_deps` has five entries, so the sweep runs; the pioarduino platform raises
`SystemExit(1)` on the way past, and the build dies with a message about Python
versions that has nothing to do with the tree, the board or the pin.

Reproduced directly, without the build:

```python
# python3.15, from the pipx venv
for pkg in PlatformPackageManager().get_installed():
    PlatformFactory.new(pkg)
# OK       .../platforms/espressif32            6.9.0
# OK       .../platforms/espressif32@6.12.0     6.12.0
# OK       .../platforms/espressif32@7.0.1      7.0.1
# SystemExit .../platforms/espressif32@src-b0683e39... 55.3.39 -> 1
```

### Why the 16:16 build worked and the 17:53 one did not

Nothing in the repository changed between them. The host changed, twice, and the
evidence is timestamped on disk:

| when | what happened | evidence on this machine |
|---|---|---|
| 11:36 | a build under **Python 3.15** succeeded — the tree was buildable on the default `pio` at that point | `.pio/build/s3-devkit/.sconsign315.dblite`, mtime 11:36 |
| **12:15:07** | the pioarduino platform snapshot was installed into `~/.platformio/platforms/` | `espressif32@src-b0683e39…/.piopm`, mtime 12:15:07 |
| 14:55 | `python@3.12` was installed and a 3.12 venv (`/tmp/pio312`) created | `/opt/homebrew/bin/python3.12` symlink, mtime 14:55; venv mtime 14:55 |
| 14:55–16:16 | every build ran from that venv; the last one produced the 16:16 `firmware.bin` | `.pio/build/s3-devkit/.sconsign312.dblite`, mtime 16:16 |
| 17:53 | back on the default 3.15 `pio`: the sweep hits the platform installed at 12:15 and exits | the error above |

So the shape of the contradiction is: **the pin (`platform = espressif32@7.0.1`)
never changed**, **the tree never changed**, and the 16:16 binary was built
by a Python 3.12 PlatformIO that satisfies the unrelated platform's gate. The
`.bin` was not smuggled in under a different configuration: it is reproducible
here, byte for byte, on 3.12.

The one thing the earlier notes got wrong is worth naming, because it is the trap
itself: they claimed the build was verified with "Python 3.15 for the two pre-build
hooks". That was true at 11:36 and stopped being true at 12:15:07, when the platform
above landed in the shared PlatformIO home. A build that only ever ran on one
machine can carry a claim like that for days.

### Is the pin wrong? No

`platform = espressif32@7.0.1` is a real, published PlatformIO release:

```
$ curl -s https://api.registry.platformio.org/v3/packages/platformio/platform/espressif32
versions: 8.0.0, 7.1.3, 7.1.2, 7.1.1, 7.1.0, 7.0.1, 7.0.0, 6.13.0, 6.12.0, 6.11.0, 6.10.0, 6.9.0
```

and the spec resolves to the release, not to the snapshot:

```
$ python -c 'PlatformPackageManager().get_package("espressif32@7.0.1").path'
~/.platformio/platforms/espressif32@7.0.1
```

`8.0.0` is the current head of that list, which is exactly what the comment in
`platformio.ini:20-23` warns about (8.x moves to arduino-esp32 3.x / ESP-IDF 5
and this firmware does not build against it). The dependency pinned around it is
also right: the platform manifest asks for
`framework-arduinoespressif32 ~3.20017.0`, installed as
`3.20017.241212+sha.dcc1105b` — arduino-esp32 2.0.17.

**Do not "fix" the pin.** Changing it to `6.12.0` or `6.9.0` would change
arduino-esp32 underneath the firmware and invalidate every size in
`docs/flash-budget.md`. The pin is load-bearing and correct; the host interpreter
is what has to move.

### Two ways out, and which one this repository uses

| | remedy | status |
|---|---|---|
| A | run PlatformIO from a Python 3.10–3.14 interpreter | **the supported path**, wrapped by `tools/build.sh` |
| B | keep `pio` as it is but remove the pioarduino snapshot from the sweep (`pio pkg uninstall --global 'platform-espressif32@…'`, or point `PLATFORMIO_CORE_DIR` at a core dir whose `platforms/` omits it) | works — verified — but it edits or duplicates a shared, machine-wide PlatformIO home that other projects use, and it changes the build root, which moves the flash figure (measured on an earlier baseline tree as 1 496 553 B instead of 1 496 745 B — a 192 B shift because absolute package paths are embedded in the image). Diagnostic only |

A is what is committed. B is documented because it is the fastest way to confirm
the diagnosis on a new machine: if the build passes once the snapshot is out of
the sweep, the platform is the cause and nothing in the tree needs touching.

## The second bug, found while proving the first

Once the build ran, it was not idempotent: **two builds of the same tree produced
two different `firmware.bin` files**, 48 bytes apart in that reproduction.

`WB_VERSION` comes from `git describe` plus a `-dirty` suffix, and
`scripts/version.py` exempts the four generated page-body headers from the
`-dirty` decision because every build rewrites them. The exemption matched a path
prefix — `include/_gen_` — but the headers moved to
`include/ui/web_assets/_gen_*_body_gz.h` when the sources were split into layers.
After that move nothing matched, so:

1. first build of a clean tree: `WB_VERSION = <hash>`, then the build regenerates
   the four headers and leaves them modified;
2. second build: the tree now looks dirty, `WB_VERSION = <hash>-dirty`, six extra
   bytes in the version string, moving flash by 48 B (observed on an
   earlier baseline tree as 1 496 793 B instead of 1 496 745 B).

Two changes fix it, and both have to be in place:

| file | change |
|---|---|
| `scripts/version.py` | matches the generated headers on their **file name** (`_gen_*_body_gz.h`) instead of a path prefix, so relocation cannot silently break the exemption again |
| `include/ui/web_assets/_gen_*.h` | the four headers in the tree are the ones the build generates; before this, the dashboard and info bodies had a source hash and raw length that no longer matched `src/ui/web.cpp`, so every build dirtied the tree |

The second one changes no firmware: the pages are re-gzipped from
`src/ui/web.cpp` on every build regardless of what is checked in.

## Verification

A correct build, from a clean tree and an empty `.pio/build/s3-devkit`, prints:

```
[version.py] WB_VERSION = <hash>          # no -dirty
RAM:   [==        ]  23.0% (used 75528 bytes from 327680 bytes)
Flash: [=====     ]  48.1% (used 1513433 bytes from 3145728 bytes)
========================= [SUCCESS] =========================
```

and `git status --short` is empty **afterwards** — a build that leaves four
modified `_gen_*.h` files behind is a regression, not normal.

Expected size lines for all three variants (from `docs/flash-budget.md`):

| variant | RAM | flash | header total |
|---|---|---|---|
| `s3-devkit` | 75 528 B = 23.0 % | 1 513 433 B = 48.1 % | 3 145 728 B |
| `s3-eth` | 75 772 B = 23.1 % | 1 546 289 B = 49.2 % | 3 145 728 B |
| `wroom32` | 79 364 B = 24.2 % | 1 626 753 B = **82.7 %** | 1 966 080 B |

Byte-for-byte reproducibility was checked the hard way: the 16:16 `firmware.bin`
(`sha256 96a26c1b…`) was reproduced exactly by rebuilding the same tree with the
3.12 PlatformIO, and a clean `.pio/build/s3-devkit` produces **the same `sha256` on
every run** — two builds in a row, and a second copy of the tree built elsewhere,
agree. The absolute digest is not quoted because it moves with `WB_VERSION`, which
embeds the commit hash; what has to hold is that repeated builds agree with each
other.

Two things are host-dependent and cannot be made portable, so they are stated
rather than promised:

- **gzip output varies between Python builds.** `scripts/precompress_settings.py`
  compresses at level 9 with `mtime=0`; the four compiled sizes are identical on
  Python 3.9 / 3.12 / 3.15, but the compressed bytes are not, so a rebuild on a
  different interpreter writes different `_gen_*.h` content. Size is stable, byte
  identity is per-host. `tools/build.sh` pins the interpreter to 3.12 to keep one
  machine's builds comparable.
- **the package root path is embedded in the image.** Building with a different
  `PLATFORMIO_CORE_DIR` moves the flash figure by a couple of hundred bytes
  (measured on an earlier baseline tree as 1 496 553 B vs 1 496 745 B
  at `/tmp/piocore2`, whose path is nine characters shorter than
  `~/.platformio`). Compare sizes only between builds that share a core dir.

## Known failure modes

| symptom | cause | what to do |
|---|---|---|
| `ERROR: Python version must be 3.10, 3.11, 3.12, 3.13, 3.14.` | the `pio` you called runs on Python 3.15 and some installed platform gates on the version | use `tools/build.sh`; do not change the pin |
| `No Python in the 3.10-3.14 range found` | no supported interpreter on the box | `brew install python@3.12`, or set `PYTHON=/path/to/python3.12` |
| flash figure 32–48 B higher than the table above | the tree has tracked changes, so `WB_VERSION` carries `-dirty` | build the committed tree, not a working copy mid-edit |
| flash figure off by a few hundred bytes | different `PLATFORMIO_CORE_DIR` / package root | build with the default core dir |
| a first build takes ~2–4 min, later ones 15 s | the framework is rebuilt when the platform or the venv changes | normal |
| four `_gen_*.h` files show as modified after a build | you are on a Python whose gzip differs from the one the committed copies were made with | harmless — the build re-gzips from source; sizes are unaffected |
| `pio run` stalls with `xtensa-esp32s3-elf-gcc` children in state `S` | seen occasionally while compiling NimBLE | kill the stuck compilers and re-run; do not delete `.pio/` |
| `UnknownEnvNamesError: esp32s3` | the environments are named for what they build, not for a board part number | `-e esp32s3` → `-e s3-devkit`; `-e esp32dev` → `-e wroom32`; `-e esp32s3-eth` → `-e s3-eth`; `-e ota` unchanged |

## Host tests and CI scope

`sh tests/host/run.sh` runs four host behavioral suites (435 checks across
`frame_codec`, `stop_guard`, `zentri_normalize`, `cmd`, `control`, `config`, and
`log`) compiled with `clang++ -std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined`
against minimal stubs under `tests/host/stubs/` and leaves no binaries on disk.

Honest gap on the firmware target side: `.github/workflows/ci.yml` runs the host
behavioral suite and builds `s3-devkit`, while multi-target builds (`wroom32`,
`s3-eth`), the two-build `sha256` reproducibility check, and size comparisons
against the table above are still checked locally — build a clean tree
twice, compare `sha256`, compare the two size lines against the table. A one-shot
script that does exactly that (`pio run -t clean`, build, read the size lines,
compare) would catch both the interpreter problem and a reintroduced `-dirty`
drift, and it is the obvious next piece of work here rather than something
already done.
