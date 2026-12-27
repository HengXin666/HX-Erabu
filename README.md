# HX-Erabu

選ぶ (erabu, "to pick"): the file chooser Firefox, Chrome and every portal app open, in place of KDE's file dialog.
An `org.freedesktop.impl.portal.FileChooser` backend for xdg-desktop-portal plus `hx-pick`, a kdialog-style
command line, in one resident Qt Quick process built on HX-UI-Qt. Phase 1 of HengXin666/HX-Erabu#1; the file
manager (phase 2) and HX-CF-Drive locations (phase 3) grow on the same core.

- Places from KDE (`user-places.xbel`), recent files, mounted drives, a folder tree, the folder as a list or a
  grid with thumbnails from the shared `~/.cache/thumbnails`, filter as you type, a path bar that turns into a
  text field with completion (Ctrl+L), hidden files with KDE's setting (Ctrl+H), build caches such as
  `node_modules` folded away, preview (F3), drag in and out, everything on the keyboard.
- Icons from the VS Code file icon theme you picked (`workbench.iconTheme`), else the KDE icon theme.
- Remembers each folder's sort and view and each app's last folder.
- Resident and quiet: the window is built once and hidden between requests, idle costs no CPU, and every closed
  dialog releases its folder and image caches.

## Install

```sh
packaging/setup.sh install HX-Erabu-<version>-x86_64.AppImage   # from the Release or the appimage CI run
hx-erabu-setup status
hx-erabu-setup uninstall                                       # everything back to KDE
```

`install` copies the AppImage to `~/Apps`, writes the D-Bus service, `hx-erabu.service` (with
`OnFailure=hx-erabu-fallback.service`), the portal file and `~/.local/bin/hx-pick`, then sets
`org.freedesktop.impl.portal.FileChooser=hxerabu;kde` in `~/.config/xdg-desktop-portal/kde-portals.conf` (a copy of
the system file, so every other portal stays KDE's) and restarts xdg-desktop-portal. If hx-erabu ever fails, or hangs
long enough for the systemd watchdog (10 s) to kill it, the fallback unit routes the file chooser back to KDE; a picker UI that cannot load forwards each request to KDE.

## hx-pick

```sh
hx-pick --getopenfilename ~/Pictures "*.png *.jpg|Images" --multiple --separate-output
hx-pick --getsavefilename ~/report.pdf
hx-pick --getexistingdirectory ~
```

Prints the chosen paths (`--getopenurl` / `--getsaveurl` print URLs) and exits 1 when cancelled, like kdialog.

## Build and check

```sh
cmake -S . -B build -G Ninja && cmake --build build && ctest --test-dir build
scripts/dbus-e2e.sh build/src/app/hx-erabu           # portal round trip on a private session bus
scripts/hang-test.sh HX-Erabu.AppImage               # a hung backend is killed, the call answers, routing -> kde
scripts/focus-test.sh HX-Erabu.AppImage              # nested headless KWin: the picker gets keyboard focus
build/src/app/hx-erabu --shot shots --theme light    # picker screenshots
hx-erabu bench --soak 200 --idle 60                  # against the installed service: latency, RSS / Pss, idle CPU
```
