#!/bin/sh
# Build and run the TeamsNames.cpp tests on the x86-64 build host, against a Yocto qemux86-64
# imlibpurpleservice workdir (after do_configure: it needs recipe-sysroot, for gtest, and the
# cross g++ in recipe-sysroot-native). It is started through the sysroot's loader, so the host's
# libraries never mix in. TeamsNames.cpp needs nothing of libpurple or db8.
#
#   test/teamsnames/run.sh WORKDIR [OUT_DIR]
#   WORKDIR  e.g. tmp/work/corei7-64-webos-linux/imlibpurpleservice/<version>
#
# Environment: CXX (default: the workdir's x86_64-webos-linux-g++), EXTRA_CXXFLAGS (e.g.
# "-fsanitize=address,undefined" with a compiler that has the runtimes), RUNNER (e.g.
# "valgrind --error-exitcode=1").
set -eu

WORKDIR=${1:?usage: run.sh WORKDIR [OUT_DIR]}
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
OUT=${2:-$ROOT/build-teamsnames-test}
SYSROOT=${SYSROOT:-$WORKDIR/recipe-sysroot}
CXX=${CXX:-$WORKDIR/recipe-sysroot-native/usr/bin/x86_64-webos-linux/x86_64-webos-linux-g++}

mkdir -p "$OUT"
# shellcheck disable=SC2086  # EXTRA_CXXFLAGS is a list of flags
"$CXX" --sysroot="$SYSROOT" -std=c++17 -O1 -g -Wall -Wextra ${EXTRA_CXXFLAGS:-} \
	-I"$ROOT/inc" "$HERE/teamsnames_test.cpp" "$ROOT/src/TeamsNames.cpp" \
	-L"$SYSROOT/usr/lib" -lgtest -lgtest_main -lpthread \
	-Wl,--dynamic-linker="$SYSROOT/usr/lib/ld-linux-x86-64.so.2" -Wl,--disable-new-dtags -Wl,-rpath,"$SYSROOT/usr/lib:$SYSROOT/lib" \
	-o "$OUT/teamsnames_test"

cd "$OUT"
${RUNNER:-} ./teamsnames_test
