#!/usr/bin/env bash
# packaging/setup.sh update / rollback against releases on disk: a fake gh copies them, fake AppImages (fake_appimage
# with the type 2 magic and a trailer) answer --self-test, --version, --install-integration and --appimage-extract.
# Covers the switch from the plain file of older updates, a failing self test, a checksum mismatch, a build without
# the shared installer, rollback (and the rejected version), and the .prev rollback of older updates.
#   test_setup_update.sh <setup.sh> <fake_appimage>
set -euo pipefail
SETUP="$(cd "$(dirname "$1")" && pwd)/$(basename "$1")"
FAKE="$2"
d="$(mktemp -d)"; trap 'rm -rf -- "${d}"' EXIT
export HOME="${d}/home" XDG_DATA_HOME="${d}/home/.local/share" XDG_CONFIG_HOME="${d}/home/.config"
export APPS_DIR="${d}/home/Apps" NO_RESTART=1
A="${APPS_DIR}"
mkdir -p "${HOME}" "${A}" "${d}/bin"
fails=0

ok() { echo "ok   $*"; }
bad() { echo "FAIL $*"; fails=$((fails + 1)); if [[ -n "${DEBUG:-}" ]]; then ls -la "${A}" "${A}/.old" || true; cat "${d}/out"; fi; }
check() { local what="$1"; shift; if "$@"; then ok "${what}"; else bad "${what}"; fi; }
fails_with() { ! "$@"; }

# fake <file> <version> <ok|fail> <installer|none>
fake() {
    cp "${FAKE}" "$1"
    printf 'AI\002' | dd of="$1" bs=1 seek=8 conv=notrunc status=none
    printf '\nfake:%s:%s:%s\n' "$2" "$3" "$4" >> "$1"
    chmod 0755 "$1"
}
# release <tag> <ok|fail> <installer|none> [bad]: rel/<tag>/{HX-Erabu-<ver>-x86_64.AppImage,hx-erabu-setup.sh,SHA256SUMS}
release() {
    local dir="${d}/rel/$1" v="${1#v}"
    mkdir -p "${dir}"
    fake "${dir}/HX-Erabu-${v}-x86_64.AppImage" "${v}" "$2" "$3"
    cp "${SETUP}" "${dir}/hx-erabu-setup.sh"
    (cd "${dir}" && sha256sum "HX-Erabu-${v}-x86_64.AppImage" hx-erabu-setup.sh > SHA256SUMS)
    if [[ "${4:-}" == bad ]]; then printf 'x' >> "${dir}/HX-Erabu-${v}-x86_64.AppImage"; fi
    return 0
}
latest() { ln -sfn "${d}/rel/$1" "${d}/rel/latest"; }

# gh release download [TAG] -R REPO -D DIR -p PATTERN...
cat > "${d}/bin/gh" <<'EOF'
#!/usr/bin/env bash
shift 2
tag=latest dir=""
pats=()
while (($#)); do
    case "$1" in -R) shift ;; -D) dir="$2"; shift ;; -p) pats+=("$2"); shift ;; *) tag="$1" ;; esac
    shift
done
for p in "${pats[@]}"; do cp "${FAKE_RELEASES}/${tag}"/${p} "${dir}/"; done
EOF
printf '#!/bin/sh\nexit 1\n' > "${d}/bin/systemctl"
chmod 0755 "${d}/bin/gh" "${d}/bin/systemctl"
export PATH="${d}/bin:${PATH}" FAKE_RELEASES="${d}/rel"

run() { bash "${SETUP}" "$@" >"${d}/out" 2>&1; }
linked() { [[ "$(readlink "${A}/HX-Erabu.AppImage")" == "HX-Erabu-$1-x86_64.AppImage" ]]; }
runs() { [[ "$("${A}/HX-Erabu.AppImage" --version)" == "hx-erabu $1" ]]; }
integrated() { [[ "$(tail -n1 "${HOME}/integrations.log")" == "$1" ]]; }
said() { grep -q -- "$1" "${d}/out"; }
state() { grep -q "\"state\": \"$1\"" "${A}/.old/HX-Erabu.swap.json"; }

release v0.3.0 ok installer
release v0.4.0 fail installer
release v0.5.0 ok installer
release v0.6.0 ok installer bad
release v0.2.1 ok none

# an install from before: a plain file, as the old update left it
fake "${A}/HX-Erabu.AppImage" 0.2.0 ok none
latest v0.3.0
check "update from a plain file" run update
check "symlink to 0.3.0" linked 0.3.0
check "0.3.0 runs" runs 0.3.0
check "the plain file kept in .old" compgen -G "${A}/.old/HX-Erabu-legacy-*.AppImage" >/dev/null
check "swap record pending" state pending
check "installer kept for rollback" test -x "${XDG_DATA_HOME}/hx-erabu/hx-appimage-install.sh"
check "setup script installed" cmp -s "${SETUP}" "${HOME}/.local/bin/hx-erabu-setup"
check "integration step ran on 0.3.0" integrated 0.3.0

check "failing self test refused" fails_with run update v0.4.0
check "  because: failed its self test" said "failed its self test"
check "still 0.3.0 after the failed self test" linked 0.3.0
check "checksum mismatch refused" fails_with run update v0.6.0
check "  because: sha256 mismatch" said "sha256 mismatch"
check "still 0.3.0 after the mismatch" linked 0.3.0
check "a build without the installer refused" fails_with run update v0.2.1
check "  because: has no hx-appimage-install.sh" said "has no hx-appimage-install.sh"
check "still 0.3.0 after the old build" linked 0.3.0

latest v0.5.0
check "update to 0.5.0" run update
check "symlink to 0.5.0" linked 0.5.0
check "0.3.0 kept in .old" test -f "${A}/.old/HX-Erabu-0.3.0-x86_64.AppImage"
check "integration step ran on 0.5.0" integrated 0.5.0

check "rollback" run rollback
check "symlink back to 0.3.0" linked 0.3.0
check "0.3.0 runs again" runs 0.3.0
check "swap record rolledBack" state rolledBack
check "integration step ran on 0.3.0 again" integrated 0.3.0
check "rolled back version refused" fails_with run update
check "  because: was rolled back before" said "was rolled back before"
check "--force installs it" run update --force
check "symlink to 0.5.0 again" linked 0.5.0

# the .prev of an update from before hx-appimage-install.sh, with no swap record
rm -rf "${A}" && mkdir -p "${A}"
fake "${A}/HX-Erabu.AppImage" 0.2.1 ok none
fake "${A}/HX-Erabu.AppImage.prev" 0.2.0 ok none
check "rollback with .prev" run rollback
check "0.2.0 back from .prev" runs 0.2.0
check "rollback with .prev again" run rollback
check "0.2.1 back" runs 0.2.1

echo "${fails} failed"
[[ "${fails}" -eq 0 ]]
