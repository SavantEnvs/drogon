#!/usr/bin/env bash
# mayhem/build.sh — build drogon (sanitized + SanCov) and its fuzz harnesses, plus the upstream
# unit-test runner with normal flags. Re-runnable and offline: every dependency is an apt package
# installed by mayhem/Dockerfile; trantor is the in-tree submodule.
set -euo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${SANITIZER_FLAGS=-fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer}"
: "${DEBUG_FLAGS:=-g -gdwarf-3}"
: "${CC:=clang}" ; : "${CXX:=clang++}" ; : "${LIB_FUZZING_ENGINE:=-fsanitize=fuzzer}"
: "${MAYHEM_JOBS:=$(nproc)}"
: "${COVERAGE_FLAGS=}"
export SANITIZER_FLAGS DEBUG_FLAGS CC CXX LIB_FUZZING_ENGINE MAYHEM_JOBS COVERAGE_FLAGS
cd "$SRC"

# SanCov on the library too, so the fuzzer sees edges inside drogon/trantor (only when fuzzing with libFuzzer).
COV=""
case "$LIB_FUZZING_ENGINE" in *fuzzer*) COV="-fsanitize=fuzzer-no-link" ;; esac

COMMON_CMAKE=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_EXAMPLES=OFF -DBUILD_ORM=ON
  -DBUILD_SHARED_LIBS=OFF -DBUILD_BROTLI=ON -DBUILD_YAML_CONFIG=ON
  -DCMAKE_DISABLE_FIND_PACKAGE_PostgreSQL=ON -DCMAKE_DISABLE_FIND_PACKAGE_MySQL=ON
  -DCMAKE_DISABLE_FIND_PACKAGE_SQLite3=ON -DCMAKE_DISABLE_FIND_PACKAGE_Hiredis=ON)

# 1) sanitized library (build/ is gitignored upstream). Release's default -O3 -DNDEBUG would compile
# out every assert() in drogon/trantor; override the per-config flags so the asserts stay live.
cmake -S . -B build/fuzz "${COMMON_CMAKE[@]}" -DBUILD_CTL=OFF -DBUILD_TESTING=OFF \
  -DCMAKE_C_FLAGS_RELEASE=-O2 -DCMAKE_CXX_FLAGS_RELEASE=-O2 \
  -DCMAKE_C_FLAGS="$SANITIZER_FLAGS $DEBUG_FLAGS $COV" \
  -DCMAKE_CXX_FLAGS="$SANITIZER_FLAGS $DEBUG_FLAGS $COV"
if grep -q NDEBUG build/fuzz/build.ninja; then echo "build/fuzz: -DNDEBUG leaked into the fuzz build" >&2; exit 1; fi
cmake --build build/fuzz -j"$MAYHEM_JOBS"

B=build/fuzz
INC=(-std=c++17 -I lib/inc -I lib/src -I "$B" -I "$B/exports" -I trantor -I "$B/trantor/exports"
     -I /usr/include/jsoncpp -I orm_lib/inc -I nosql_lib/redis/inc)
LIBS=("$B/libdrogon.a" "$B/trantor/libtrantor.a" -ljsoncpp -luuid -lz -lssl -lcrypto
      -lbrotlidec -lbrotlienc -lbrotlicommon -lyaml-cpp -lcares -lpthread -ldl)

mkdir -p build/harness
$CXX $SANITIZER_FLAGS $DEBUG_FLAGS -c mayhem/lsan_off.cc -o build/harness/lsan_off.o
$CC $SANITIZER_FLAGS $DEBUG_FLAGS -c "$STANDALONE_FUZZ_MAIN" -o build/harness/standalone_main.o

for h in mayhem/harnesses/*.cc; do
  n=$(basename "$h" .cc)
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $COV "${INC[@]}" -c "$h" -o "build/harness/$n.o"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS $LIB_FUZZING_ENGINE "build/harness/$n.o" build/harness/lsan_off.o \
    "${LIBS[@]}" -o "/mayhem/$n"
  $CXX $SANITIZER_FLAGS $DEBUG_FLAGS "build/harness/$n.o" build/harness/standalone_main.o \
    build/harness/lsan_off.o "${LIBS[@]}" -o "/mayhem/$n-standalone"
done

# CSP template compiler (drogon_ctl create view): an AFL file-input target, because invalid
# templates exit(1). The library objects above carry SanCov, which afl-compiler-rt also collects.
AFL_QUIET=1 afl-clang-fast++ $SANITIZER_FLAGS $DEBUG_FLAGS "${INC[@]}" -I drogon_ctl \
  drogon_ctl/create_view.cc mayhem/csp/csp_view_main.cc build/harness/lsan_off.o "${LIBS[@]}" \
  -o /mayhem/csp_view

# 2) upstream tests, normal flags: unittest, cookie_same_site, real_ip_resolver, drogon_ctl and the
# integration_test_server/client pair (everything upstream's `test.sh -t` runs on loopback).
cmake -S . -B build/tests "${COMMON_CMAKE[@]}" -DBUILD_CTL=ON -DBUILD_TESTING=ON \
  -DCMAKE_C_FLAGS="$COVERAGE_FLAGS" -DCMAKE_CXX_FLAGS="$COVERAGE_FLAGS"
cmake --build build/tests -j"$MAYHEM_JOBS"
