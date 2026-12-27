#!/usr/bin/env bash
# Does KWin give the picker keyboard focus when a portal call opens it over another app's focused window?
# Runs headless: a private session bus, a nested `kwin_wayland --virtual` with its own config (optionally a copy
# of a real kwinrc), kwrite as the focused app, then hx-erabu --portal --test-hooks on that compositor and an
# OpenFile straight to it; prints TestState's "focused" and closes the dialog.
# Usage: scripts/focus-test.sh <hx-erabu AppImage or binary> [kwinrc to copy]
set -euo pipefail
if [[ -z "${ERABU_FOCUS_INNER:-}" ]]; then
    exec env ERABU_FOCUS_INNER=1 dbus-run-session -- "$0" "$@"
fi
BIN="$(readlink -f "$1")"
NAME=org.freedesktop.impl.portal.desktop.hxerabu
WORK="$(mktemp -d)"
SOCK="hx-focus-$$"
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
trap 'kill "${SVC:-0}" "${APP:-0}" 2>/dev/null || true; sleep 0.3; kill "${KWIN:-0}" 2>/dev/null || true; rm -rf "${WORK}"' EXIT
export XDG_CONFIG_HOME="${WORK}/cfg" XDG_DATA_HOME="${WORK}/data" XDG_CACHE_HOME="${WORK}/cache" XDG_STATE_HOME="${WORK}/state"
mkdir -p "${XDG_CONFIG_HOME}"
[[ -n "${2:-}" ]] && cp "$2" "${XDG_CONFIG_HOME}/kwinrc"
echo "focus stealing prevention: $(grep -s FocusStealingPrevention "${XDG_CONFIG_HOME}/kwinrc" || echo 'default (Low)')"

kwin_wayland --virtual --no-lockscreen --no-global-shortcuts --socket "${SOCK}" --width 1280 --height 800 > "${WORK}/kwin.log" 2>&1 &
KWIN=$!
for _ in $(seq 100); do [[ -S "${XDG_RUNTIME_DIR}/${SOCK}" ]] && break; sleep 0.1; done
[[ -S "${XDG_RUNTIME_DIR}/${SOCK}" ]] || { tail "${WORK}/kwin.log"; echo "FAIL: nested kwin did not start"; exit 1; }
export WAYLAND_DISPLAY="${SOCK}" QT_QPA_PLATFORM=wayland
unset DISPLAY

kwrite > "${WORK}/app.log" 2>&1 &
APP=$!
sleep 2
"${BIN}" --portal --test-hooks > "${WORK}/svc.log" 2>&1 &
SVC=$!
for _ in $(seq 100); do gdbus introspect --session --dest "${NAME}" --object-path /org/hx/Erabu >/dev/null 2>&1 && break; sleep 0.1; done
state() { gdbus call --session --dest "${NAME}" --object-path /org/hx/Erabu --method org.hx.Erabu1.TestState; }

gdbus call --session --timeout 30 --dest "${NAME}" --object-path /org/freedesktop/portal/desktop \
    --method org.freedesktop.impl.portal.FileChooser.OpenFile /org/hx/focus/r1 org.kde.kwrite '' 'Open' "{}" > "${WORK}/r1" &
CALL=$!
for _ in $(seq 50); do state | grep -q '\\"active\\":true\|"active":true' && break; sleep 0.1; done
sleep 1
S="$(state)"
gdbus call --session --dest "${NAME}" --object-path /org/hx/focus/r1 --method org.freedesktop.impl.portal.Request.Close >/dev/null
wait "${CALL}" || true
echo "${S}" | grep -o '\\\?"\(active\|focused\|platform\)\\\?":\\\?"\?[a-z]*' | tr -d '\\"' | tr '\n' ' '
kill -0 "${APP}" 2>/dev/null && echo "(kwrite still running)" || echo "(kwrite exited)"
echo "${S}" | grep -q 'focused\\\?":true' && echo "focus ok" || { echo "picker NOT focused"; exit 3; }
