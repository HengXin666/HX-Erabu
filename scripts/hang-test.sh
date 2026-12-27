#!/usr/bin/env bash
# Hang fallback check on a desktop with a systemd user manager, nothing shown and the live portal untouched:
# a private D-Bus with a throwaway xdg-desktop-portal routed hxerabu;kde, hx-erabu --portal --test-hooks
# (offscreen) as a transient unit with the same watchdog settings as hx-erabu.service and an OnFailure unit that
# runs `setup.sh route kde` on a temp config. TestHang freezes the event loop, then a portal OpenFile must get
# its Response once the watchdog kills the service, and the temp routing must be back to kde.
# Usage: scripts/hang-test.sh <hx-erabu AppImage or binary> [watchdog seconds, default 5]
set -euo pipefail
BIN="$(readlink -f "$1")"
WD="${2:-5}"
SETUP="$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/../packaging" && pwd)/setup.sh"
NAME=org.freedesktop.impl.portal.desktop.hxerabu
UNIT=hx-erabu-hangtest
export XDG_RUNTIME_DIR="${XDG_RUNTIME_DIR:-/run/user/$(id -u)}"
RUNTIME_UNITS="${XDG_RUNTIME_DIR}/systemd/user"
WORK="$(mktemp -d)"
cleanup() {
    systemctl --user stop "${UNIT}.service" 2>/dev/null || true
    systemctl --user reset-failed "${UNIT}.service" "${UNIT}-fallback.service" 2>/dev/null || true
    rm -f "${RUNTIME_UNITS}/${UNIT}-fallback.service"
    systemctl --user daemon-reload
    kill "${XDP:-0}" 2>/dev/null || true
    kill "${BUS_PID:-0}" 2>/dev/null || true
    rm -rf "${WORK}"
}
trap cleanup EXIT
fail() { echo "FAIL: $*" >&2; exit 1; }

# a bus with no service directories, so nothing on it is activated
cat > "${WORK}/bus.conf" <<EOT
<busconfig><type>session</type><listen>unix:path=${WORK}/bus</listen><auth>EXTERNAL</auth>
<policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/></policy></busconfig>
EOT
dbus-daemon --config-file="${WORK}/bus.conf" --fork --print-pid > "${WORK}/bus.pid"
BUS_PID="$(cat "${WORK}/bus.pid")"
export DBUS_SESSION_BUS_ADDRESS="unix:path=${WORK}/bus"

mkdir -p "${WORK}/portals" "${WORK}/cfg" "${RUNTIME_UNITS}"
printf '[portal]\nDBusName=%s\nInterfaces=org.freedesktop.impl.portal.FileChooser;\n' "${NAME}" > "${WORK}/portals/hxerabu.portal"
XDG_CONFIG_HOME="${WORK}/cfg" XDG_DATA_HOME="${WORK}/data" NO_RESTART=1 bash "${SETUP}" route hxerabu >/dev/null
# with XDG_DESKTOP_PORTAL_DIR set, xdg-desktop-portal reads its config from that directory too
cp "${WORK}/cfg/xdg-desktop-portal/kde-portals.conf" "${WORK}/portals/"
cat > "${RUNTIME_UNITS}/${UNIT}-fallback.service" <<EOT
[Service]
Type=oneshot
Environment=XDG_CONFIG_HOME=${WORK}/cfg XDG_DATA_HOME=${WORK}/data NO_RESTART=1
ExecStart=/usr/bin/bash ${SETUP} route kde
EOT
systemctl --user daemon-reload

systemd-run --user --quiet --unit "${UNIT}" -p Type=simple -p WatchdogSec="${WD}" -p WatchdogSignal=SIGKILL \
    -p NotifyAccess=all -p OnFailure="${UNIT}-fallback.service" \
    -E DBUS_SESSION_BUS_ADDRESS="${DBUS_SESSION_BUS_ADDRESS}" -E QT_QPA_PLATFORM=offscreen -E XDG_STATE_HOME="${WORK}/state" \
    "${BIN}" --portal --test-hooks
for _ in $(seq 100); do gdbus introspect --session --dest "${NAME}" --object-path /org/hx/Erabu >/dev/null 2>&1 && break; sleep 0.1; done

XDG_DESKTOP_PORTAL_DIR="${WORK}/portals" XDG_CONFIG_HOME="${WORK}/cfg" XDG_CURRENT_DESKTOP=KDE \
    /usr/lib/xdg-desktop-portal -r -v > "${WORK}/xdp.log" 2>&1 &
XDP=$!
for _ in $(seq 100); do gdbus introspect --session --dest org.freedesktop.portal.Desktop --object-path /org/freedesktop/portal/desktop 2>/dev/null | grep -q portal.FileChooser && break; sleep 0.1; done
gdbus introspect --session --dest org.freedesktop.portal.Desktop --object-path /org/freedesktop/portal/desktop 2>/dev/null \
    | grep -q portal.FileChooser || { grep -i -E "filechooser|hxerabu|portal" "${WORK}/xdp.log" | head -n 20; fail "xdg-desktop-portal has no FileChooser"; }

echo "== backend alive, watchdog ${WD} s"
systemctl --user show -p ActiveState -p WatchdogUSec "${UNIT}.service" | tr '\n' ' '; echo
gdbus call --session --dest "${NAME}" --object-path /org/hx/Erabu --method org.hx.Erabu1.TestHang >/dev/null
echo "== OpenFile through xdg-desktop-portal while the backend hangs (the caller stays connected, as a browser)"
python3 "$(dirname -- "${BASH_SOURCE[0]}")/portal-call.py" --timeout 30 | tee "${WORK}/call" || true
grep -q '^response=' "${WORK}/call" || {
    systemctl --user show -p Result -p ActiveState "${UNIT}.service" | tr '\n' ' '; tail -n 5 "${WORK}/xdp.log"; fail "no Response within 30 s"; }
for _ in $(seq 50); do grep -q 'FileChooser=kde$' "${WORK}/cfg/xdg-desktop-portal/kde-portals.conf" && break; sleep 0.1; done
systemctl --user show -p Result -p ActiveState "${UNIT}.service" | tr '\n' ' '; echo
grep -q '^org.freedesktop.impl.portal.FileChooser=kde$' "${WORK}/cfg/xdg-desktop-portal/kde-portals.conf" \
    || fail "fallback did not route to kde: $(grep FileChooser "${WORK}/cfg/xdg-desktop-portal/kde-portals.conf")"
echo "fallback routed: $(grep FileChooser "${WORK}/cfg/xdg-desktop-portal/kde-portals.conf")"
echo "hang test ok"
