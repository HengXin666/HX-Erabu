#!/usr/bin/env bash
# Start the file manager window as the desktop entry does, once per state fixture (tests/fixtures/state/*), on a
# private session bus and offscreen, and check what #73 broke:
#   1. the window process is still alive after SMOKE_SECONDS and its stderr has no QML error of HX-Erabu's own
#      (TypeError, ReferenceError, "Error: Cannot assign ...");
#   2. a second start hands its folder to that window and exits 0, the first one stays;
#   3. closing the window (as ×) ends the process, so no windowless process keeps org.hx.Erabu.Browse;
#      a start after it opens a window of its own and stays alive.
# QML errors from HX-UI-Qt's own files are listed but do not fail (HX-Erabu pins that library).
# Usage: scripts/launch-smoke.sh <hx-erabu binary or AppImage> [fixture...]      env SMOKE_SECONDS (default 8)
set -uo pipefail
if [[ -z "${ERABU_SMOKE_INNER:-}" ]]; then
    exec env ERABU_SMOKE_INNER=1 dbus-run-session -- "$0" "$@"
fi
BIN="$(readlink -f "$1")"
shift
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
FIX="${ROOT}/tests/fixtures/state"
SECS="${SMOKE_SECONDS:-8}"
if [[ $# -gt 0 ]]; then NAMES=("$@"); else NAMES=(empty pre-v1 owner corrupt); fi
WORK="$(mktemp -d)"
PIDS=()
# each start is its own process group (setsid): an AppImage's runtime and the hx-erabu under it go together
stop() { kill -TERM -- "-$1" 2>/dev/null; wait_exit "$1" 5 || kill -KILL -- "-$1" 2>/dev/null; }
cleanup() { for p in "${PIDS[@]}"; do stop "$p"; done; rm -rf "${WORK}"; }
trap cleanup EXIT
export QT_QPA_PLATFORM=offscreen HXUI_REDUCED_MOTION=1 APPIMAGE_EXTRACT_AND_RUN="${APPIMAGE_EXTRACT_AND_RUN:-1}"
FAILS=0
fail() { echo "FAIL [$1]: $2" >&2; FAILS=$((FAILS + 1)); }

# HX-Erabu's own QML errors in a log (qrc:/qt/qml/HxErabu/...); HX-UI-Qt's are shown only
own_errors() { grep -E 'HxErabu/.*(TypeError|ReferenceError|Error:|is not a function|is not defined)' "$1"; }
lib_errors() { grep -E 'HxUi/.*(TypeError|ReferenceError|Error:)' "$1" | sort | uniq -c | head -5; }
alive() { kill -0 "$1" 2>/dev/null && [[ "$(ps -o stat= -p "$1" 2>/dev/null)" != Z* ]]; }
wait_exit() { # pid seconds -> 0 when it ended in time
    for _ in $(seq $(($2 * 10))); do alive "$1" || return 0; sleep 0.1; done
    return 1
}

for name in "${NAMES[@]}"; do
    [[ -d "${FIX}/${name}" ]] || { fail "${name}" "no fixture ${FIX}/${name}"; continue; }
    echo "== ${name}"
    H="${WORK}/${name}"
    mkdir -p "${H}/home/Downloads" "${H}/state/hx-erabu" "${H}/config/hx-erabu" "${H}/data" "${H}/cache"
    cp -a "${FIX}/${name}/state/." "${H}/state/hx-erabu/"
    cp -a "${FIX}/${name}/config/." "${H}/config/hx-erabu/"
    rm -f "${H}/state/hx-erabu/.keep" "${H}/config/hx-erabu/.keep"
    run() { env HOME="${H}/home" XDG_STATE_HOME="${H}/state" XDG_CONFIG_HOME="${H}/config" XDG_DATA_HOME="${H}/data" \
        XDG_CACHE_HOME="${H}/cache" "$@"; }

    # 1. the window as the menu starts it (no folder: the last session comes back)
    run setsid "${BIN}" > "${H}/first.log" 2>&1 &
    FIRST=$!
    PIDS+=("${FIRST}")
    sleep "${SECS}"
    if ! alive "${FIRST}"; then
        wait "${FIRST}"; fail "${name}" "the window process ended after < ${SECS}s (exit $?)"; tail -20 "${H}/first.log" >&2
        continue
    fi
    if own_errors "${H}/first.log" >&2; then fail "${name}" "QML errors of HX-Erabu at start (above)"; fi
    lib_errors "${H}/first.log" | sed 's/^/   HX-UI-Qt (not failing): /'

    # 2. a second start hands over and leaves
    run timeout 20 "${BIN}" "${H}/home/Downloads" > "${H}/second.log" 2>&1
    code=$?
    [[ ${code} -eq 0 ]] || { fail "${name}" "second start exit ${code}, expected 0 (handed over)"; tail -5 "${H}/second.log" >&2; }
    alive "${FIRST}" || fail "${name}" "the first window died when the second start handed over"
    stop "${FIRST}"

    # 3. × ends the process; a start after it opens its own window
    run setsid env ERABU_SMOKE_CLOSE_MS=1500 "${BIN}" > "${H}/closed.log" 2>&1 &
    CLOSED=$!
    PIDS+=("${CLOSED}")
    if ! wait_exit "${CLOSED}" $((SECS + 10)); then
        fail "${name}" "closing the window left the process running (it keeps org.hx.Erabu.Browse, #73)"
        stop "${CLOSED}"
    fi
    run setsid "${BIN}" > "${H}/again.log" 2>&1 &
    AGAIN=$!
    PIDS+=("${AGAIN}")
    sleep 4
    if alive "${AGAIN}"; then
        stop "${AGAIN}"
    else
        fail "${name}" "a start after closing the window did not stay open"; tail -5 "${H}/again.log" >&2
    fi
    own_errors "${H}/closed.log" >&2 && fail "${name}" "QML errors of HX-Erabu while closing (above)"
    echo "   ok ${name}"
done
if [[ ${FAILS} -gt 0 ]]; then
    echo "launch smoke: ${FAILS} failure(s)" >&2
    exit 1
fi
echo "launch smoke: all fixtures ok"
