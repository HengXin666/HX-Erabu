#!/usr/bin/env bash
# Portal round trip without a desktop: a private session bus, hx-erabu --portal --test-hooks (offscreen), then
# OpenFile with filters accepted through TestAccept, SaveFile with a choice, Request.Close, and hx-pick.
# Usage: scripts/dbus-e2e.sh <hx-erabu binary or AppImage>
set -euo pipefail
if [[ -z "${ERABU_E2E_INNER:-}" ]]; then
    exec env ERABU_E2E_INNER=1 dbus-run-session -- "$0" "$@"
fi
BIN="$(readlink -f "$1")"
NAME=org.freedesktop.impl.portal.desktop.hxerabu
OBJ=/org/freedesktop/portal/desktop
IFACE=org.freedesktop.impl.portal.FileChooser
WORK="$(mktemp -d)"
trap 'kill "${SVC:-0}" 2>/dev/null || true; rm -rf "${WORK}"' EXIT
export QT_QPA_PLATFORM=offscreen XDG_STATE_HOME="${WORK}/state"
mkdir -p "${WORK}/dir/sub"
echo a > "${WORK}/dir/a.txt"
echo b > "${WORK}/dir/b.png"

fail() { echo "FAIL: $*" >&2; exit 1; }
# a path as a GVariant byte array; not b'...', which gdbus of glib 2.90 sends as garbage bytes
ay() { printf '%s' "$1" | od -An -v -tx1 | tr -s ' \n' '\n' | sed '/^$/d; s/^/0x/' | paste -sd, | sed 's/^/[byte /; s/$/, 0x00]/'; }
state() { gdbus call --session --dest "${NAME}" --object-path /org/hx/Erabu --method org.hx.Erabu1.TestState; }
wait_active() {
    for _ in $(seq 100); do state 2>/dev/null | grep -q '\\"active\\":true\|"active":true' && return 0; sleep 0.1; done
    fail "dialog never opened: $(state 2>&1)"
}
accept() { gdbus call --session --dest "${NAME}" --object-path /org/hx/Erabu --method org.hx.Erabu1.TestAccept "$1" "$2"; }

"${BIN}" --portal --test-hooks > "${WORK}/svc.log" 2>&1 &
SVC=$!
for _ in $(seq 100); do gdbus introspect --session --dest "${NAME}" --object-path "${OBJ}" >/dev/null 2>&1 && break; sleep 0.1; done
gdbus introspect --session --dest "${NAME}" --object-path "${OBJ}" | grep -q SaveFiles || { cat "${WORK}/svc.log"; fail "service did not start"; }

echo "== OpenFile with filters, accepted"
gdbus call --session --timeout 60 --dest "${NAME}" --object-path "${OBJ}" --method "${IFACE}.OpenFile" \
    /org/hx/e2e/r1 e2e '' 'Open' \
    "{'multiple': <true>, 'current_folder': <$(ay "${WORK}/dir")>, 'filters': <[('Text', [(uint32 0, '*.txt')]), ('All', [(uint32 0, '*')])]>}" \
    > "${WORK}/r1" &
CALL=$!
wait_active
state | grep -q 'count\\":2\|"count":2' || fail "filter Text should show sub/ and a.txt: $(state)"
accept "['${WORK}/dir/a.txt']" '' >/dev/null
wait "${CALL}"
cat "${WORK}/r1"
grep -q "file://${WORK}/dir/a.txt" "${WORK}/r1" || fail "OpenFile answer lacks a.txt"
grep -q "uint32 0" "${WORK}/r1" || fail "OpenFile response is not 0"
grep -q "'current_filter': <('Text'" "${WORK}/r1" || fail "current_filter missing or untyped"

echo "== SaveFile with a choice and the filter's extension"
gdbus call --session --timeout 60 --dest "${NAME}" --object-path "${OBJ}" --method "${IFACE}.SaveFile" \
    /org/hx/e2e/r2 e2e '' 'Save' \
    "{'current_folder': <$(ay "${WORK}/dir")>, 'current_name': <'report'>, 'filters': <[('PNG', [(uint32 0, '*.png')])]>, 'choices': <[('meta', 'Keep metadata', @a(ss) [], 'true')]>}" \
    > "${WORK}/r2" &
CALL=$!
wait_active
accept "@as []" '' >/dev/null
wait "${CALL}"
cat "${WORK}/r2"
grep -q "file://${WORK}/dir/report.png" "${WORK}/r2" || fail "SaveFile answer lacks report.png"
grep -q "'choices': <\[('meta', 'true')\]>" "${WORK}/r2" || fail "choices missing"

echo "== Request.Close"
gdbus call --session --timeout 60 --dest "${NAME}" --object-path "${OBJ}" --method "${IFACE}.OpenFile" \
    /org/hx/e2e/r3 e2e '' 'Open' "{}" > "${WORK}/r3" &
CALL=$!
wait_active
gdbus call --session --dest "${NAME}" --object-path /org/hx/e2e/r3 --method org.freedesktop.impl.portal.Request.Close >/dev/null
wait "${CALL}"
grep -q "uint32 2" "${WORK}/r3" || fail "Close should answer 2: $(cat "${WORK}/r3")"
state | grep -q 'active\\":false\|"active":false' || fail "dialog still open after Close"

echo "== hx-pick --getexistingdirectory"
"${BIN}" pick --getexistingdirectory "${WORK}/dir" > "${WORK}/pick" &
CALL=$!
wait_active
accept "['${WORK}/dir/sub']" '' >/dev/null
wait "${CALL}"
[[ "$(cat "${WORK}/pick")" == "${WORK}/dir/sub" ]] || fail "hx-pick printed '$(cat "${WORK}/pick")'"

echo "e2e ok"
