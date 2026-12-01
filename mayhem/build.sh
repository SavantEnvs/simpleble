#!/usr/bin/env bash
#
# mayhem/build.sh — build simpleble's fuzz harnesses and its GTest suite.
#
# Runs inside the commit image as `mayhem` in /mayhem. Uses the base image's build contract
# (CC/CXX/SANITIZER_FLAGS/LIB_FUZZING_ENGINE/STANDALONE_FUZZ_MAIN). Re-runnable and offline: every
# dependency is vendored in the tree (fmt, nanopb, kvn) or comes from apt (libdbus-1-dev, libgtest-dev).
#
# Build directories live at the repo root as /build_* (gitignored by upstream's .gitignore):
#   build_fuzz_ble   simpleble core (SIMPLEBLE_PLAIN: Dongl + Simulator backends), sanitized
#   build_fuzz_dbus  simpledbus (libdbus wrapper), sanitized
#   build_fuzz_bluez simplebluez (BlueZ object model; compiles simpledbus in), sanitized
#   build_test       simpleble_test (upstream GTest suite), normal flags
set -euo pipefail

[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH

: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS

cd "$SRC"

# Project code is compiled with the sanitizers, SanCov edge instrumentation (fuzzer-no-link) and DWARF 3.
LIBFLAGS="$SANITIZER_FLAGS -fsanitize=fuzzer-no-link $DEBUG_FLAGS -O1"

# 1) Sanitized libraries.
cmake -S simpleble -B build_fuzz_ble -G Ninja \
    -DCMAKE_BUILD_TYPE=None -DBUILD_SHARED_LIBS=OFF -DSIMPLEBLE_PLAIN=ON -DSIMPLEBLE_INSTALL=OFF \
    -DCMAKE_C_FLAGS="$LIBFLAGS" -DCMAKE_CXX_FLAGS="$LIBFLAGS"
cmake --build build_fuzz_ble -j"$MAYHEM_JOBS"

cmake -S simpledbus -B build_fuzz_dbus -G Ninja \
    -DCMAKE_BUILD_TYPE=None -DBUILD_SHARED_LIBS=OFF -DSIMPLEDBUS_INSTALL=OFF \
    -DCMAKE_C_FLAGS="$LIBFLAGS" -DCMAKE_CXX_FLAGS="$LIBFLAGS"
cmake --build build_fuzz_dbus -j"$MAYHEM_JOBS"

cmake -S simplebluez -B build_fuzz_bluez -G Ninja \
    -DCMAKE_BUILD_TYPE=None -DBUILD_SHARED_LIBS=OFF -DSIMPLEBLUEZ_INSTALL=OFF \
    -DCMAKE_C_FLAGS="$LIBFLAGS" -DCMAKE_CXX_FLAGS="$LIBFLAGS"
cmake --build build_fuzz_bluez -j"$MAYHEM_JOBS"

BLE_LIB=$(find build_fuzz_ble -name 'libsimpleble.a' | head -n1)
DBUS_LIB=$(find build_fuzz_dbus -name 'libsimpledbus.a' | head -n1)
BLE_EXPORT=$(dirname "$(find build_fuzz_ble -path '*simpleble/export.h' | head -n1)")/..
BLUEZ_LIB=$(find build_fuzz_bluez -name 'libsimplebluez.a' | head -n1)
BLUEZ_EXPORT=$(dirname "$(find build_fuzz_bluez -path '*simplebluez/export.h' | head -n1)")/..
DBUS_EXPORT=$(dirname "$(find build_fuzz_dbus -path '*simpledbus/export.h' | head -n1)")/..

# 2) Harnesses: a libFuzzer binary and a run-once -standalone reproducer each.
HFLAGS="$SANITIZER_FLAGS $DEBUG_FLAGS -O1 -std=c++17 -DFMT_HEADER_ONLY"
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o build_fuzz_ble/lsan_off.o
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o build_fuzz_ble/standalone_main.o

BLE_INC=(-I"$BLE_EXPORT" -Isimpleble/include -Isimpleble/src -Isimpleble/src/external
         -Isimpleble/src/backends/common -Isimpleble/src/backends/dongl -Isimpleble/src/builders
         -Isimpleble/src/frontends/safe -Idependencies/internal/include -Idependencies/external)
DBUS_INC=(-I"$DBUS_EXPORT" -Isimpledbus/include -Idependencies/external $(pkg-config --cflags dbus-1))

link_pair() {  # name source libs...
    local name="$1" src="$2"; shift 2
    $CXX $HFLAGS -fsanitize=fuzzer-no-link -c "$src" "${INC[@]}" -o "build_fuzz_ble/$name.o"
    $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "build_fuzz_ble/$name.o" build_fuzz_ble/lsan_off.o \
        "$@" -lpthread -o "/mayhem/$name"
    $CXX $SANITIZER_FLAGS $DEBUG_FLAGS build_fuzz_ble/standalone_main.o "build_fuzz_ble/$name.o" \
        build_fuzz_ble/lsan_off.o "$@" -lpthread -o "/mayhem/$name-standalone"
}

INC=("${BLE_INC[@]}" -DSIMPLEBLE_BACKEND_PLAIN=1)
link_pair fuzz_dongl_serial mayhem/harnesses/fuzz_dongl_serial.cpp "$BLE_LIB"

INC=("${DBUS_INC[@]}")
link_pair fuzz_dbus_message mayhem/harnesses/fuzz_dbus_message.cpp "$DBUS_LIB" $(pkg-config --libs dbus-1)
link_pair fuzz_path_bytearray mayhem/harnesses/fuzz_path_bytearray.cpp "$DBUS_LIB" $(pkg-config --libs dbus-1)

INC=(-I"$BLUEZ_EXPORT" -Isimplebluez/include "${DBUS_INC[@]}")
link_pair fuzz_bluez_proxy mayhem/harnesses/fuzz_bluez_proxy.cpp "$BLUEZ_LIB" $(pkg-config --libs dbus-1)

# 3) Upstream test suite (simpleble_test, GTest) with NORMAL flags, for mayhem/test.sh.
cmake -S simpleble -B build_test -G Ninja \
    -DCMAKE_BUILD_TYPE=Release -DSIMPLEBLE_TEST=ON -DSIMPLEBLE_INSTALL=OFF \
    -DCMAKE_C_FLAGS="$COVERAGE_FLAGS" -DCMAKE_CXX_FLAGS="$COVERAGE_FLAGS"
cmake --build build_test -j"$MAYHEM_JOBS" --target simpleble_test
