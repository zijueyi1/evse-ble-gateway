#!/bin/sh
set -eu

ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
CXX="${CXX:-clang++}"

TMP_DIR="$(mktemp -d)"
trap 'rm -rf "$TMP_DIR"' EXIT

CXXFLAGS="-std=c++17 -Wall -Wextra -Werror -fsanitize=address,undefined"
INCLUDES="-I$ROOT/tests/host -I$ROOT/tests/host/stubs -I$ROOT/include"

COMMON_SRCS="$ROOT/tests/host/stubs/host_stubs.cpp \
  $ROOT/src/protocol/frame_codec.cpp \
  $ROOT/src/model/stop_guard.cpp \
  $ROOT/src/transport/zentri_normalize.cpp \
  $ROOT/src/protocol/cmd.cpp \
  $ROOT/src/model/control.cpp \
  $ROOT/src/model/config.cpp \
  $ROOT/src/diag/log.cpp"

compile_and_run() {
    name="$1"
    src="$2"
    # shellcheck disable=SC2086
    "$CXX" $CXXFLAGS $INCLUDES "$src" $COMMON_SRCS -o "$TMP_DIR/$name"
    "$TMP_DIR/$name"
}

compile_and_run test_frame_codec "$ROOT/tests/host/test_frame_codec.cpp"
compile_and_run test_stop_guard "$ROOT/tests/host/test_stop_guard.cpp"
compile_and_run test_zentri_normalize "$ROOT/tests/host/test_zentri_normalize.cpp"
compile_and_run test_cmd_and_config "$ROOT/tests/host/test_cmd_and_config.cpp"
