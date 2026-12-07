#!/usr/bin/env bash
#
# mayhem/test.sh — RUN this repo's OWN functional test suite (already built by mayhem/build.sh).
# exit 0 = pass. EDIT per repo. PATCH-grade oracle: after an agent patches the source, the grader
# rebuilds (build.sh) then runs this. DELETE this file if the repo has no meaningful tests.
#
# IMPORTANT:
#  * Must assert BEHAVIOR/OUTPUT, not just exit status. The oracle has to check asserted values /
#    golden-output diffs / known-answer results — so a PATCH that "fixes" a bug by making the program
#    exit(0) (or any no-op) FAILS here. Running inputs and checking only "exit 0 / didn't crash" is
#    NOT a functional test (it's trivially reward-hackable) — use the project's real assertion suite.
#  * Do NOT build here — mayhem/build.sh already compiled the test suite (with the project's normal
#    flags). This script only RUNS the pre-built tests and reports counts. If the test runner is
#    missing, that's a build.sh bug — fail loudly rather than silently rebuilding.
#  * REQUIRED OUTPUT — a CTRF (https://ctrf.io) summary so Mayhem/the PATCH grader reads the counts:
#      - writes a CTRF JSON report to ${CTRF_REPORT:-$SRC/ctrf-report.json}, and
#      - prints a one-line `CTRF {...}` marker to stdout (same JSON, compact).
#    Only `results.summary` (with tests/passed/failed/pending/skipped/other) is required.
#    Use the emit_ctrf helper below; it computes tests = passed+failed+skipped and sets the exit
#    code (0 iff failed==0). Map your framework's output to passed/failed/skipped.
set -uo pipefail
[ -n "${SOURCE_DATE_EPOCH:-}" ] || unset SOURCE_DATE_EPOCH
: "${MAYHEM_JOBS:=$(nproc)}"   # build parallelism; env-overridable, falls back to nproc (use -j"$MAYHEM_JOBS")
cd "$SRC"

# emit_ctrf <tool> <passed> <failed> [skipped] [pending] [other]
# Writes a CTRF report (file + stdout `CTRF {...}` marker) and returns non-zero iff failed>0.
emit_ctrf() {
  local tool="$1" passed="$2" failed="$3" skipped="${4:-0}" pending="${5:-0}" other="${6:-0}"
  local tests=$(( passed + failed + skipped + pending + other ))
  cat > "${CTRF_REPORT:-$SRC/ctrf-report.json}" <<JSON
{
  "results": {
    "tool": { "name": "$tool" },
    "summary": {
      "tests": $tests,
      "passed": $passed,
      "failed": $failed,
      "pending": $pending,
      "skipped": $skipped,
      "other": $other
    }
  }
}
JSON
  printf 'CTRF {"results":{"tool":{"name":"%s"},"summary":{"tests":%d,"passed":%d,"failed":%d,"pending":%d,"skipped":%d,"other":%d}}}\n' \
    "$tool" "$tests" "$passed" "$failed" "$pending" "$skipped" "$other"
  [ "$failed" -eq 0 ]
}

# RUN drogon's own test suites (built by build.sh with normal flags), the same set upstream's
# `test.sh -t` runs offline: the drogon_test binaries (unittest, cookie_same_site, real_ip_resolver),
# the test-runner CLI check, the integration server/client pair (normal + request-stream mode) and the
# drogon_ctl generator. Each drogon_test binary asserts values (2000+ CHECKs) and prints a summary; a
# neutered binary prints none -> counted failed. Not run: PostgreSQL/MySQL/Redis tests (need live
# servers), SQLite3 (disabled in build.sh), and building the drogon_ctl-generated project (needs drogon
# installed system-wide).
T="$SRC/build/tests/lib/tests"
CTL="$SRC/build/tests/drogon_ctl/drogon_ctl"
PASSED=0; FAILED=0

# run_drogon_test <name> <cmd...>: run in $T, add its test-case counts to PASSED/FAILED.
run_drogon_test() {
  local name="$1"; shift
  local LOG rc OUT p=0 f=0 all line
  if [ ! -x "$1" ]; then
    echo "test runner missing: $1 (build.sh should have built it)" >&2
    FAILED=$((FAILED + 1)); return
  fi
  LOG=$(mktemp)
  ( cd "$T" && "$@" ) >"$LOG" 2>&1
  rc=$?
  OUT=$(sed 's/\x1B\[[0-9;]*m//g' "$LOG")
  rm -f "$LOG"
  echo "== $name (exit $rc)"
  echo "$OUT" | grep -v ' ERROR \| WARN ' | tail -n 8
  if all=$(echo "$OUT" | grep -oE 'All tests passed \([0-9]+ assertions in [0-9]+ tests cases\)'); then
    p=$(echo "$all" | grep -oE '[0-9]+ tests cases' | grep -oE '^[0-9]+')
  elif line=$(echo "$OUT" | grep -E '^test cases:'); then
    p=$(echo "$line" | grep -oE '[0-9]+ passed' | grep -oE '^[0-9]+'); p=${p:-0}
    f=$(echo "$line" | grep -oE '[0-9]+ failed' | grep -oE '^[0-9]+'); f=${f:-0}
  fi
  # No parsable summary, or a non-zero exit with nothing failed: the runner did not really run.
  if [ "$p" -eq 0 ] && [ "$f" -eq 0 ]; then f=1; fi
  if [ "$rc" -ne 0 ] && [ "$f" -eq 0 ]; then f=1; fi
  PASSED=$((PASSED + p)); FAILED=$((FAILED + f))
}

# check <name> <cmd...>: a single pass/fail test.
check() {
  local name="$1"; shift
  if "$@"; then PASSED=$((PASSED + 1)); echo "ok   $name"
  else FAILED=$((FAILED + 1)); echo "FAIL $name"; fi
}

run_drogon_test unittest "$T/unittest"
run_drogon_test cookie_same_site "$T/cookie_same_site"
run_drogon_test real_ip_resolver "$T/real_ip_resolver"
check drogon_test_runner_cli cmake -DTEST_RUNNER="$T/unittest" \
  -P "$SRC/lib/tests/DrogonTestRunnerCliTest.cmake"

# Integration test, as upstream's test.sh: integration_test_server on 127.0.0.1:8848/8849 (config
# from the build dir's config.example.json), then `integration_test_client -s`.
set_cfg() { sed -i -e "s/\"$1\".*\$/\"$1\": $2,/" "$T/config.example.json"; }
SERVER_PID=""
stop_server() {
  [ -n "$SERVER_PID" ] || return 0
  kill "$SERVER_PID" 2>/dev/null; wait "$SERVER_PID" 2>/dev/null; SERVER_PID=""
}
trap stop_server EXIT
integration() {
  local mode="$1" stream=false i
  [ "$mode" = stream_mode ] && stream=true
  if [ ! -x "$T/integration_test_server" ] || [ ! -f "$T/config.example.json" ]; then
    echo "integration_test_server missing in $T (build.sh should have built it)" >&2
    FAILED=$((FAILED + 1)); return
  fi
  set_cfg run_as_daemon false; set_cfg relaunch_on_error false; set_cfg number_of_threads 1
  set_cfg use_brotli true; set_cfg enable_request_stream "$stream"
  ( cd "$T" && exec ./integration_test_server ) >"$T/integration_test_server.log" 2>&1 &
  SERVER_PID=$!
  for i in $(seq 1 60); do
    (exec 3<>/dev/tcp/127.0.0.1/8848) 2>/dev/null && break
    kill -0 "$SERVER_PID" 2>/dev/null || break
    sleep 0.5
  done
  run_drogon_test "integration ($mode)" "$T/integration_test_client" -s
  stop_server
}
integration normal_mode
integration stream_mode

# drogon_ctl generator (upstream's do_drogon_ctl_test, minus building the generated project).
ctl_test() {
  local d rc=0 f
  [ -x "$CTL" ] || { echo "drogon_ctl missing: $CTL" >&2; return 1; }
  d=$(mktemp -d)
  (
    set -e
    cd "$d"
    "$CTL" create project drogon_test >/dev/null
    for f in CMakeLists.txt main.cc config.json controllers filters plugins views; do
      [ -e "drogon_test/$f" ] || { echo "create project: missing $f" >&2; exit 1; }
    done
    cd drogon_test/controllers
    "$CTL" create controller Test::SimpleCtrl >/dev/null
    "$CTL" create controller -h Test::HttpCtrl >/dev/null
    "$CTL" create controller -w Test::WebsockCtrl >/dev/null
    "$CTL" create controller SimpleCtrl >/dev/null
    "$CTL" create controller -h HttpCtrl >/dev/null
    "$CTL" create controller -w WebsockCtrl >/dev/null
    for f in Test_SimpleCtrl Test_HttpCtrl Test_WebsockCtrl SimpleCtrl HttpCtrl WebsockCtrl; do
      [ -f "$f.h" ] && [ -f "$f.cc" ] || { echo "create controller: missing $f" >&2; exit 1; }
    done
    grep -q 'public drogon::HttpController<' HttpCtrl.h
    grep -q 'public drogon::HttpSimpleController<' SimpleCtrl.h
    grep -q 'namespace Test' Test_WebsockCtrl.h
    grep -q 'public drogon::WebSocketController<' WebsockCtrl.h
    cd ../filters && "$CTL" create filter Test::TestFilter >/dev/null
    [ -f Test_TestFilter.h ] && [ -f Test_TestFilter.cc ]
    grep -q 'HttpFilter<TestFilter>' Test_TestFilter.h
    cd ../plugins && "$CTL" create plugin Test::TestPlugin >/dev/null
    [ -f Test_TestPlugin.h ] && [ -f Test_TestPlugin.cc ]
    grep -q 'Plugin<TestPlugin>' Test_TestPlugin.h
  ) || rc=1
  rm -rf "$d"
  return $rc
}
check drogon_ctl_create ctl_test

emit_ctrf "drogon_test" "$PASSED" "$FAILED" 0
