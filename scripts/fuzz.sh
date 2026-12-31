#!/usr/bin/env bash
# Run the archive engine's fuzz targets (tests/fuzz) for a while each.
#   scripts/fuzz.sh <build-dir> [seconds-per-target=60] [parallel=4] [target...]
# The build dir is configured with: cmake -S . -B <dir> -G Ninja -DCMAKE_CXX_COMPILER=clang++ -DERABU_FUZZ=ON
#   -DERABU_BUILD_APP=OFF -DCMAKE_BUILD_TYPE=RelWithDebInfo   (then cmake --build <dir> --target fuzz_detect ... fuzz_7zcheck)
# Each target keeps its corpus in <dir>/fuzz-corpus/<target> (seeded from tests/fuzz/seeds and regress) and writes
# what it finds to <dir>/fuzz-artifacts/<target>/ (crash-*, leak-*, timeout-*, oom-*). Copy a fixed one into
# tests/fuzz/regress/ so the replay tests keep it. Exit 1 when any target found something.
set -euo pipefail
build=$(cd "${1:?build dir}" && pwd)
secs=${2:-60}
par=${3:-4}
shift $(( $# < 3 ? $# : 3 ))
src=$(cd "$(dirname "$0")/.." && pwd)/tests/fuzz
targets=("$@")
[ ${#targets[@]} -gt 0 ] || targets=(fuzz_detect fuzz_codec fuzz_list fuzz_extract fuzz_7zcheck)
export ASAN_OPTIONS=${ASAN_OPTIONS:-detect_leaks=1:abort_on_error=1:allocator_may_return_null=1}
export UBSAN_OPTIONS=${UBSAN_OPTIONS:-print_stacktrace=1:halt_on_error=1}

run() {
    local t=$1 corpus=$build/fuzz-corpus/$1 art=$build/fuzz-artifacts/$1
    mkdir -p "$corpus" "$art"
    local seeds=("$src/seeds" "$src/regress")
    [ "$t" = fuzz_codec ] && seeds=("$src/seeds/names" "$src/regress")
    "$build/tests/fuzz/$t" "$corpus" "${seeds[@]}" -max_total_time="$secs" -timeout=20 -rss_limit_mb=2048 \
        -max_len=262144 -artifact_prefix="$art/" -print_final_stats=1 > "$build/fuzz-$t.log" 2>&1
}

pids=() names=()
for t in "${targets[@]}"; do
    while [ "$(jobs -rp | wc -l)" -ge "$par" ]; do sleep 1; done
    run "$t" & pids+=($!) names+=("$t")
done
fail=0
for i in "${!pids[@]}"; do
    if wait "${pids[$i]}"; then status=ok; else status=FOUND; fail=1; fi
    found=$(ls "$build/fuzz-artifacts/${names[$i]}" 2>/dev/null | wc -l)
    execs=$(grep -o 'stat::number_of_executed_units: *[0-9]*' "$build/fuzz-${names[$i]}.log" | grep -o '[0-9]*$' || echo ?)
    cov=$(grep -o 'cov: [0-9]*' "$build/fuzz-${names[$i]}.log" | tail -1 || true)
    echo "${names[$i]}: $status, ${execs} runs, ${cov:-cov ?}, ${found} artifacts (log: $build/fuzz-${names[$i]}.log)"
    [ "$status" = ok ] || tail -40 "$build/fuzz-${names[$i]}.log"
done
exit $fail
