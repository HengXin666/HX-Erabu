#!/usr/bin/env bash
# Installs, routes and removes HX-Erabu for the current user. Every file is written beside its target and
# renamed over it; the portal routing always keeps KDE as the next choice.
#   setup.sh install [HX-Erabu-<ver>-x86_64.AppImage]   AppImage, D-Bus service, systemd units, portal file,
#                                                       hx-pick, this script as ~/.local/bin/hx-erabu-setup, the
#                                                       desktop integration (archive types, Dolphin's extract menu);
#                                                       then routes FileChooser to hx-erabu (see route) once the
#                                                       session bus lists the backend as activatable
#   setup.sh route hxerabu|kde   FileChooser=hxerabu;kde or back to kde in ~/.config/xdg-desktop-portal/
#                                kde-portals.conf, then restarts xdg-desktop-portal (unless NO_RESTART=1);
#                                hxerabu is refused while the bus cannot activate the backend
#   setup.sh status              routing, unit state, what xdg-desktop-portal loaded
#   setup.sh uninstall           routes back to KDE and removes everything install wrote
#   setup.sh update [vX.Y.Z] [--force]
#                                the latest (or named) GitHub Release through gh, sha256-checked against its
#                                SHA256SUMS; then HX-UI-Qt's hx-appimage-install.sh from inside the new AppImage
#                                (usr/share/hx) installs it: checked again, self-tested before it replaces anything,
#                                HX-Erabu.AppImage becomes a symlink to HX-Erabu-<ver>-x86_64.AppImage switched with
#                                one rename, the replaced builds kept in .old/ (3), a swap record the new build
#                                confirms (two starts without it put the previous build back). Then this script as
#                                hx-erabu-setup and --install-integration. A version rolled back before needs --force.
#                                Touches no routing, no default apps, no bus or systemd reload
#   setup.sh rollback            hx-appimage-install.sh rollback (the previous build back, the version rejected),
#                                or, before the first such update, swaps the AppImage with .prev (again to undo);
#                                then reinstalls the integration
# hx-erabu.service runs hx-erabu-fallback.service (route kde) when it fails, so a crash, or a hang the systemd
# watchdog kills after 10 s, puts KDE back.
# The bus is never reloaded: dbus-broker re-reads its service dirs on ReloadConfig, and a failed re-read (no free
# inotify instance) takes the broker and the whole Plasma session down. A new service file becomes activatable at
# the next login instead.
# Environment: APPS_DIR (default ~/Apps), NO_RESTART=1 (no systemctl --user daemon-reload, no
#              xdg-desktop-portal restart: files only), ERABU_REPO (update's GitHub repo, default
#              HengXin666/HX-Erabu)
set -euo pipefail

HERE="$(cd -- "$(dirname -- "${BASH_SOURCE[0]:-$0}")" && pwd)"
APPS_DIR="${APPS_DIR:-${HOME}/Apps}"
APPIMAGE="${APPS_DIR}/HX-Erabu.AppImage"
PREV="${APPIMAGE}.prev"          # the single kept build of updates before hx-appimage-install.sh
SWAP_RECORD="${APPS_DIR}/.old/HX-Erabu.swap.json"
REPO="${ERABU_REPO:-HengXin666/HX-Erabu}"
DATA_HOME="${XDG_DATA_HOME:-${HOME}/.local/share}"
CONFIG_HOME="${XDG_CONFIG_HOME:-${HOME}/.config}"
BUS_NAME=org.freedesktop.impl.portal.desktop.hxerabu
DBUS_SERVICE="${DATA_HOME}/dbus-1/services/${BUS_NAME}.service"
PORTAL_FILE="${DATA_HOME}/xdg-desktop-portal/portals/hxerabu.portal"
UNIT_DIR="${CONFIG_HOME}/systemd/user"
PORTALS_CONF="${CONFIG_HOME}/xdg-desktop-portal/kde-portals.conf"
STATE_DIR="${DATA_HOME}/hx-erabu"
CREATED_MARK="${STATE_DIR}/created-kde-portals.conf"
INSTALLER="${STATE_DIR}/hx-appimage-install.sh" # kept from the installed AppImage, for rollback
BIN_DIR="${HOME}/.local/bin"
KEY=org.freedesktop.impl.portal.FileChooser

log() { printf '\033[1m==> %s\033[0m\n' "$*"; }
die() { echo "error: $*" >&2; exit 1; }

# put <dest> <mode>: stdin beside dest, then rename over it
put() {
    mkdir -p "$(dirname -- "$1")"
    cat > "$1.new"
    chmod "$2" "$1.new"
    mv -f "$1.new" "$1"
}

restart_portal() {
    [[ "${NO_RESTART:-0}" == 1 ]] && return 0
    systemctl --user daemon-reload || true
    systemctl --user try-restart xdg-desktop-portal.service || true
}

# activatable: the session bus lists the backend's name (read-only ListActivatableNames, no reload)
activatable() {
    local names
    names="$(gdbus call --session --dest org.freedesktop.DBus --object-path /org/freedesktop/DBus \
        --method org.freedesktop.DBus.ListActivatableNames 2>/dev/null)" || return 1
    [[ "${names}" == *"'${BUS_NAME}'"* ]]
}

relogin_note() {
    log "the session bus cannot activate ${BUS_NAME} yet; FileChooser stays on KDE"
    echo "log out and back in, then run: hx-erabu-setup route hxerabu"
}

# route <hxerabu|kde>: set FileChooser in the user's kde-portals.conf; the file starts as a copy of the
# system one, so every other interface keeps its KDE choice
route() {
    local to="$1" value
    case "${to}" in
        hxerabu) activatable || { relogin_note; return 0; }; value="hxerabu;kde" ;;
        kde) value="kde" ;;
        *) die "route hxerabu|kde" ;;
    esac
    if [[ ! -f "${PORTALS_CONF}" ]]; then
        mkdir -p "${STATE_DIR}"
        touch "${CREATED_MARK}"
        if [[ -f /usr/share/xdg-desktop-portal/kde-portals.conf ]]; then
            put "${PORTALS_CONF}" 0644 < /usr/share/xdg-desktop-portal/kde-portals.conf
        else
            printf '[preferred]\ndefault=kde\n' | put "${PORTALS_CONF}" 0644
        fi
    fi
    awk -v key="${KEY}" -v value="${value}" '
        /^\[/ { if (in_pref && !done) { print key "=" value; done = 1 } in_pref = ($0 == "[preferred]") }
        in_pref && index($0, key "=") == 1 { if (!done) { print key "=" value; done = 1 } next }
        { print }
        END { if (!done) { if (!in_pref) print "[preferred]"; print key "=" value } }' "${PORTALS_CONF}" | put "${PORTALS_CONF}" 0644
    log "FileChooser -> ${value} (${PORTALS_CONF})"
    restart_portal
}

install_all() {
    local src="${1:-}"
    if [[ -z "${src}" ]]; then
        src="$(ls -t ./HX-Erabu-*.AppImage "${HERE}"/../dist/HX-Erabu-*.AppImage 2>/dev/null | head -n1 || true)"
        [[ -n "${src}" ]] || die "no HX-Erabu-*.AppImage here or in dist/; pass its path"
    fi
    [[ -f "${src}" ]] || die "${src}: no such file"
    is_appimage "${src}" || die "${src} is not a type 2 AppImage"
    if [[ "$(readlink -f "${src}")" != "$(readlink -f "${APPIMAGE}" 2>/dev/null || true)" ]]; then
        log "AppImage -> ${APPIMAGE}"
        put "${APPIMAGE}" 0755 < "${src}"
    fi
    "${APPIMAGE}" --self-test >/dev/null 2>&1 || QT_QPA_PLATFORM=offscreen "${APPIMAGE}" --self-test \
        || die "the AppImage failed its self test; nothing routed"

    log "D-Bus service, systemd units, portal file"
    put "${DBUS_SERVICE}" 0644 <<EOT
[D-BUS Service]
Name=${BUS_NAME}
Exec=${APPIMAGE} --portal
SystemdService=hx-erabu.service
EOT
    put "${UNIT_DIR}/hx-erabu.service" 0644 <<EOT
[Unit]
Description=HX-Erabu file chooser (xdg-desktop-portal backend)
PartOf=graphical-session.target
After=graphical-session.target
OnFailure=hx-erabu-fallback.service

[Service]
Type=dbus
BusName=${BUS_NAME}
ExecStart=${APPIMAGE} --portal
Restart=no
Slice=session.slice
# the event loop pings every 5 s (Watchdog.cpp); a hang is killed outright, which fails the unit
# and runs OnFailure, so a browser waits at most WatchdogSec before its portal call errors out
WatchdogSec=10
WatchdogSignal=SIGKILL
NotifyAccess=all
EOT
    put "${UNIT_DIR}/hx-erabu-fallback.service" 0644 <<EOT
[Unit]
Description=Route the file chooser back to KDE after HX-Erabu failed

[Service]
Type=oneshot
ExecStart=${BIN_DIR}/hx-erabu-setup route kde
EOT
    put "${PORTAL_FILE}" 0644 <<EOT
[portal]
DBusName=${BUS_NAME}
Interfaces=${KEY};
EOT
    put "${BIN_DIR}/hx-pick" 0755 <<EOT
#!/bin/sh
exec "${APPIMAGE}" pick "\$@"
EOT
    put "${BIN_DIR}/hx-erabu-setup" 0755 < "${BASH_SOURCE[0]}"
    installer_from "${APPIMAGE}" "${INSTALLER}" || true
    log "desktop integration (archive types, Dolphin service menu)"
    "${APPIMAGE}" --install-integration >/dev/null || echo "warning: --install-integration failed; Dolphin's extract menu is missing" >&2
    [[ "${NO_RESTART:-0}" == 1 ]] || systemctl --user daemon-reload
    route hxerabu
    echo "installed; undo with: hx-erabu-setup uninstall"
}

uninstall_all() {
    [[ -x "${APPIMAGE}" ]] && "${APPIMAGE}" --uninstall-integration >/dev/null 2>&1 || true
    NO_RESTART=1 route kde
    systemctl --user stop hx-erabu.service 2>/dev/null || true
    if [[ -f "${CREATED_MARK}" ]]; then
        rm -f "${PORTALS_CONF}" "${CREATED_MARK}"
    fi
    # the versioned build the symlink points at, and the builds and swap record hx-appimage-install.sh kept
    [[ -L "${APPIMAGE}" ]] && rm -f -- "$(readlink -f "${APPIMAGE}")"
    rm -f -- "${APPS_DIR}"/.old/HX-Erabu-*.AppImage "${SWAP_RECORD}" "${APPS_DIR}/.old/.HX-Erabu.lock"
    rm -f "${DBUS_SERVICE}" "${PORTAL_FILE}" "${UNIT_DIR}/hx-erabu.service" "${UNIT_DIR}/hx-erabu-fallback.service" \
        "${BIN_DIR}/hx-pick" "${APPIMAGE}"
    systemctl --user reset-failed hx-erabu.service 2>/dev/null || true
    restart_portal
    rm -f "${BIN_DIR}/hx-erabu-setup" "${STATE_DIR}/integration-declined" "${INSTALLER}"
    rmdir "${STATE_DIR}" 2>/dev/null || true
    echo "removed; the file chooser is KDE's again"
}

is_appimage() { [[ "$(od -An -c -j8 -N3 "$1" | tr -d ' ')" == 'AI002' ]]; }

# self_test <AppImage>: loads the UI offscreen (no window) and quits
self_test() { QT_QPA_PLATFORM=offscreen "$1" --self-test >/dev/null 2>&1; }

# integrate: archive MimeTypes and Dolphin's service menu under ~/.local/share (hx-erabu --install-integration);
# a build from before that option rejects it and changes nothing
integrate() {
    local out
    if out="$(QT_QPA_PLATFORM=offscreen "${APPIMAGE}" --install-integration 2>&1)"; then
        [[ -z "${out}" ]] || echo "${out}"
        log "integration installed (archive types, Dolphin service menu)"
    elif [[ "${out}" == *"nknown option"* ]]; then
        log "this build has no --install-integration; skipped"
    else
        echo "${out}" >&2
        die "--install-integration failed"
    fi
}

version_of() { QT_QPA_PLATFORM=offscreen "$1" --version 2>/dev/null | tail -n1 || echo unknown; }

# installer_from <AppImage> <dest>: HX-UI-Qt's hx-appimage-install.sh as the AppImage ships it (usr/share/hx);
# false when the build predates it
installer_from() {
    local dir rc=1 f=usr/share/hx/hx-appimage-install.sh
    dir="$(mktemp -d)"
    (cd "${dir}" && "$1" --appimage-extract "${f}" >/dev/null 2>&1) || true
    if [[ -s "${dir}/squashfs-root/${f}" ]]; then
        put "$2" 0755 < "${dir}/squashfs-root/${f}"
        rc=0
    fi
    rm -rf -- "${dir}"
    return "${rc}"
}

update_all() {
    local tag="" force=() tmp src a
    for a in "$@"; do
        case "${a}" in --force) force=(--force) ;; *) tag="${a}" ;; esac
    done
    command -v gh >/dev/null || die "update needs gh (GitHub CLI)"
    tmp="$(mktemp -d)"
    # shellcheck disable=SC2064  # expand now: tmp is local
    trap "rm -rf -- '${tmp}'" EXIT
    log "download ${REPO} ${tag:-latest release}"
    gh release download ${tag:+"${tag}"} -R "${REPO}" -D "${tmp}" \
        -p 'HX-Erabu-*-x86_64.AppImage' -p SHA256SUMS -p hx-erabu-setup.sh
    (cd "${tmp}" && sha256sum --check --strict SHA256SUMS) || die "sha256 mismatch; nothing changed"
    src="$(ls "${tmp}"/HX-Erabu-*-x86_64.AppImage)"
    is_appimage "${src}" || die "${src##*/} is not a type 2 AppImage"
    chmod 0755 "${src}"
    installer_from "${src}" "${tmp}/hx-appimage-install.sh" ||
        die "${src##*/} has no hx-appimage-install.sh (0.2.0 or older); nothing changed"
    # checks SHA256SUMS again, self-tests, switches the symlink, keeps the old build in .old/, writes the swap record;
    # no --unit: the running file chooser keeps its build until it exits
    APPS_DIR="${APPS_DIR}" bash "${tmp}/hx-appimage-install.sh" install --app HX-Erabu --arch x86_64 \
        --base "file://${tmp}" --self-test "${force[@]}"
    put "${INSTALLER}" 0755 < "${tmp}/hx-appimage-install.sh"
    put "${BIN_DIR}/hx-erabu-setup" 0755 < "${tmp}/hx-erabu-setup.sh"
    integrate
    echo "now: $(version_of "${APPIMAGE}"); back with: hx-erabu-setup rollback"
    if systemctl --user -q is-active hx-erabu.service 2>/dev/null; then
        echo "the running file chooser keeps the old build until it exits (or: systemctl --user restart hx-erabu.service)"
    fi
}

rollback() {
    local inst="${INSTALLER}"
    if [[ -f "${SWAP_RECORD}" ]]; then
        if [[ ! -s "${inst}" ]]; then
            inst="$(mktemp -d)/hx-appimage-install.sh"
            installer_from "${APPIMAGE}" "${inst}" || die "no hx-appimage-install.sh to roll back with"
        fi
        APPS_DIR="${APPS_DIR}" bash "${inst}" rollback --app HX-Erabu
    else
        # an update from before hx-appimage-install.sh: the plain file and its .prev
        [[ -f "${PREV}" ]] || die "no ${SWAP_RECORD} and no ${PREV} to roll back to"
        is_appimage "${PREV}" || die "${PREV} is not a type 2 AppImage"
        if [[ -f "${APPIMAGE}" ]]; then
            # hard link first, so ${APPIMAGE} is never missing while the portal may start it
            ln -f "${APPIMAGE}" "${APPIMAGE}.swap"
            mv -f "${PREV}" "${APPIMAGE}"
            mv -f "${APPIMAGE}.swap" "${PREV}"
        else
            mv -f "${PREV}" "${APPIMAGE}"
        fi
        log "rollback once more to undo"
    fi
    log "${APPIMAGE} is $(version_of "${APPIMAGE}") again"
    integrate
}

status() {
    echo "routing: $(grep -s "^${KEY}=" "${PORTALS_CONF}" || echo 'none (system default: kde)')"
    echo "service: $(systemctl --user is-active hx-erabu.service 2>/dev/null || true) / fallback: $(systemctl --user is-active hx-erabu-fallback.service 2>/dev/null || true)"
    echo "portal file: $([[ -f "${PORTAL_FILE}" ]] && echo present || echo missing)"
    echo "bus: $(activatable && echo activatable || echo 'not activatable (log in again)')"
}

case "${1:-}" in
    install) shift; install_all "$@" ;;
    route) route "${2:-}" ;;
    status) status ;;
    uninstall) uninstall_all ;;
    update) shift; update_all "$@" ;;
    rollback) rollback ;;
    *) sed -n '2,33p' "${BASH_SOURCE[0]:-$0}"; exit 2 ;;
esac
