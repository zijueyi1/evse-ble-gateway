#!/usr/bin/env bash
# Build this firmware with a PlatformIO that can actually run it.
#
# Why this wrapper exists: the platform pin (espressif32@7.0.1) is fine, but
# PlatformIO Core is only runnable on Python 3.10-3.14. The host default here is
# Python 3.15, where every `pio run` dies in the dependency pre-pass with
#
#   ERROR: Python version must be 3.10, 3.11, 3.12, 3.13, 3.14.
#
# See docs/BUILD-NOTES.md for the full explanation. This script finds a
# supported interpreter, keeps a virtualenv outside the repository, and runs
# PlatformIO from it. It does not touch the system Python, the pipx install, or
# the shared ~/.platformio package store (which the venv reuses).
#
#   tools/build.sh                 # s3-devkit
#   tools/build.sh wroom32        # another env from platformio.ini
#   tools/build.sh s3-devkit -t upload --upload-port /dev/cu.usbmodem14201
#
# Environment:
#   PIO_VENV   override the venv location
#   PYTHON     force a specific interpreter
set -eu

repo_root=$(cd "$(dirname "$0")/.." && pwd)
env_name=${1:-s3-devkit}
[ $# -gt 0 ] && shift

venv=${PIO_VENV:-${XDG_CACHE_HOME:-$HOME/.cache}/wallbox-pio}

# PlatformIO Core refuses to run outside this window, so anything else is a
# false start. 3.10 is the floor the platform's own scripts assume.
python_ok() {
  "$1" -c 'import sys; sys.exit(0 if (3, 10) <= sys.version_info < (3, 15) else 1)' 2>/dev/null
}

find_python() {
  if [ -n "${PYTHON:-}" ]; then
    python_ok "$PYTHON" && { printf '%s\n' "$PYTHON"; return 0; }
    echo "PYTHON=$PYTHON is not in the 3.10-3.14 range PlatformIO needs" >&2
    return 1
  fi
  for candidate in python3.14 python3.13 python3.12 python3.11 python3.10 \
                   /opt/homebrew/bin/python3.12 python3; do
    if command -v "$candidate" >/dev/null 2>&1 && python_ok "$candidate"; then
      command -v "$candidate"
      return 0
    fi
  done
  return 1
}

if [ ! -x "$venv/bin/pio" ]; then
  if ! py=$(find_python); then
    cat >&2 <<'EOF'
No Python in the 3.10-3.14 range found. PlatformIO Core will not run on the
host default, and this build cannot proceed without one. Install one, e.g.

    brew install python@3.12      # then re-run tools/build.sh

or point PYTHON at an existing interpreter in that range.
EOF
    exit 1
  fi
  echo "[build.sh] creating $venv with $py ($("$py" -V 2>&1))"
  "$py" -m venv "$venv"
  "$venv/bin/pip" install --quiet --disable-pip-version-check platformio
fi

echo "[build.sh] $("$venv/bin/pio" --version)"
echo "[build.sh] $("$venv/bin/python" --version) -> $venv"
cd "$repo_root"
exec "$venv/bin/pio" run -e "$env_name" "$@"
