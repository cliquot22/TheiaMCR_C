#!/bin/sh
# Build and run the TheiaMCR_C tests on Linux: in the tests/linux Docker image, or on a Linux machine over SSH
# (tests/run_all_tests.py --ssh).
#   SRC  the repository (default /src)    OUT  results: JUnit XML, logs (default /out)    WORK  build folders (default /work)
#   RUN_NAME  JUnit file name part (default linux: junit-linux-gcc-release.xml, ...)
# Usage: run_linux_tests.sh [fuzz seconds]   (default 300; 0 = no fuzzing; needs clang)
set -u
FUZZ_SECONDS=${1:-300}
SRC=${SRC:-/src}
OUT=${OUT:-/out}
WORK=${WORK:-/work}
RUN_NAME=${RUN_NAME:-linux}
mkdir -p "$OUT" "$WORK"
status=0

echo "=== GCC Release (hardening flags)"
cmake -S "$SRC" -B "$WORK"/gcc -DBUILD_TESTS=ON -DCMAKE_BUILD_TYPE=Release > "$OUT"/build-gcc.log 2>&1 \
  && cmake --build "$WORK"/gcc -j"$(nproc)" >> "$OUT"/build-gcc.log 2>&1 \
  || { echo "GCC build failed"; tail -30 "$OUT"/build-gcc.log; exit 2; }
"$WORK"/gcc/TheiaMCR_tests --junit "$OUT"/junit-${RUN_NAME}-gcc-release.xml > "$OUT"/tests-gcc.log 2>&1 || status=1
tail -1 "$OUT"/tests-gcc.log; grep -E "FAIL" "$OUT"/tests-gcc.log

echo "=== GCC AddressSanitizer + UndefinedBehaviorSanitizer"
cmake -S "$SRC" -B "$WORK"/asan -DBUILD_TESTS=ON -DTHEIAMCR_SANITIZE=ON -DCMAKE_BUILD_TYPE=Debug > "$OUT"/build-asan.log 2>&1 \
  && cmake --build "$WORK"/asan -j"$(nproc)" >> "$OUT"/build-asan.log 2>&1 \
  || { echo "ASan build failed"; tail -30 "$OUT"/build-asan.log; exit 2; }
ASAN_OPTIONS=detect_leaks=1:abort_on_error=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1 \
  "$WORK"/asan/TheiaMCR_tests --junit "$OUT"/junit-${RUN_NAME}-gcc-asan.xml > "$OUT"/tests-asan.log 2>&1 || status=1
tail -1 "$OUT"/tests-asan.log; grep -E "FAIL|ERROR: |runtime error" "$OUT"/tests-asan.log

if [ "$FUZZ_SECONDS" -gt 0 ]; then
  echo "=== clang libFuzzer ($FUZZ_SECONDS s)"
  CC=clang CXX=clang++ cmake -S "$SRC" -B "$WORK"/fuzz -DBUILD_FUZZERS=ON -DCMAKE_BUILD_TYPE=RelWithDebInfo > "$OUT"/build-fuzz.log 2>&1 \
    && cmake --build "$WORK"/fuzz -j"$(nproc)" >> "$OUT"/build-fuzz.log 2>&1 \
    || { echo "fuzzer build failed"; tail -30 "$OUT"/build-fuzz.log; exit 2; }
  mkdir -p "$WORK"/corpus "$OUT"/fuzz-artifacts
  "$WORK"/fuzz/fuzz_mcr_replies -max_total_time="$FUZZ_SECONDS" -max_len=600 -timeout=30 -print_final_stats=1 \
      -artifact_prefix="$OUT"/fuzz-artifacts/ "$WORK"/corpus > "$OUT"/fuzz.log 2>&1
  rc=$?
  echo "fuzz exit code $rc" >> "$OUT"/fuzz.log
  grep -E "^Done|stat::number_of_executed_units|cov: .*ft:" "$OUT"/fuzz.log | tail -3
  [ $rc -eq 0 ] || { status=1; grep -E "ERROR|SUMMARY" "$OUT"/fuzz.log | head; }
fi
exit $status
