#!/bin/sh
# Build and run the Signal buddy-name tests (SignalNames.cpp, and the contact a buddy list makes of
# a Signal buddy in BuddyListConsolidator.cpp) on the x86-64 build host, against a Yocto qemux86-64
# imlibpurpleservice workdir (after do_configure: it needs recipe-sysroot, with mojodb, and the
# cross g++ in recipe-sysroot-native). Nothing touches a db: the tests check the records built for
# one. It is started through the sysroot's loader, so the host's libraries never mix in. The
# mojodb headers build only as the service does, with -fpermissive -DMOJ_LINUX.
#
#   test/signalnames/run.sh WORKDIR [OUT_DIR]
#   WORKDIR  e.g. tmp/work/corei7-64-webos-linux/imlibpurpleservice/<version>
#
# Environment: CXX (default: the workdir's x86_64-webos-linux-g++), EXTRA_CXXFLAGS (e.g.
# "-fsanitize=address,undefined" with a compiler that has the runtimes), RUNNER (e.g.
# "valgrind --error-exitcode=1").
set -eu

WORKDIR=${1:?usage: run.sh WORKDIR [OUT_DIR]}
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../.." && pwd)
OUT=${2:-$ROOT/build-signalnames-test}
SYSROOT=${SYSROOT:-$WORKDIR/recipe-sysroot}
CXX=${CXX:-$WORKDIR/recipe-sysroot-native/usr/bin/x86_64-webos-linux/x86_64-webos-linux-g++}

pc() { PKG_CONFIG_SYSROOT_DIR=$SYSROOT PKG_CONFIG_LIBDIR=$SYSROOT/usr/lib/pkgconfig:$SYSROOT/usr/share/pkgconfig pkg-config "$@"; }

mkdir -p "$OUT"
# shellcheck disable=SC2046,SC2086  # pkg-config output and EXTRA_CXXFLAGS are lists of flags
"$CXX" --sysroot="$SYSROOT" -std=c++17 -O1 -g -Wall -Wextra -fpermissive -DMOJ_LINUX ${EXTRA_CXXFLAGS:-} \
	-I"$ROOT/inc" $(pc --cflags mojodb glib-2.0 purple luna-service2) \
	"$HERE/signalnames_test.cpp" "$ROOT/src/SignalNames.cpp" "$ROOT/src/BuddyListConsolidator.cpp" \
	-L"$SYSROOT/usr/lib" -lgtest -lgtest_main -lpthread -lmojodb -lmojoluna -lmojocore $(pc --libs glib-2.0 luna-service2) \
	-Wl,--dynamic-linker="$SYSROOT/usr/lib/ld-linux-x86-64.so.2" -Wl,--disable-new-dtags -Wl,-rpath,"$SYSROOT/usr/lib:$SYSROOT/lib" \
	-o "$OUT/signalnames_test"

cd "$OUT"
${RUNNER:-} ./signalnames_test
