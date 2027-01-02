#!/bin/sh
# Build and run the MessagesInFlight.h tests on the build host. They need only a C++17 compiler
# and googletest.
#
#   test/messagesinflight/run.sh [OUT_DIR]
#
# Environment: CXX (default: g++), EXTRA_CXXFLAGS (e.g. "-fsanitize=address,undefined").
set -eu

HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
OUT=${1:-$ROOT/build-messagesinflight-test}

mkdir -p "$OUT"
# shellcheck disable=SC2086  # EXTRA_CXXFLAGS is a list of flags
"${CXX:-g++}" -std=c++17 -O1 -g -Wall -Wextra ${EXTRA_CXXFLAGS:-} -I"$ROOT/inc" \
	"$HERE/messagesinflight_test.cpp" -lgtest -lgtest_main -lpthread -o "$OUT/messagesinflight_test"
"$OUT/messagesinflight_test"
