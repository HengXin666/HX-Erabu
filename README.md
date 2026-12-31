<p align="center">
  <img src="docs/assets/hero.svg" alt="HX-Erabu: the file chooser for Firefox, Chrome and every portal app, replacing KDE's dialog; the mascot points one file out of a wall of files" width="100%">
</p>

<p align="center">
  <a href="../../actions/workflows/ci.yml"><img alt="ci" src="https://img.shields.io/github/actions/workflow/status/HengXin666/HX-Erabu/ci.yml?branch=main&style=flat-square&label=ci&color=3daee9"></a>
  <a href="../../actions/workflows/appimage.yml"><img alt="appimage" src="https://img.shields.io/github/actions/workflow/status/HengXin666/HX-Erabu/appimage.yml?branch=main&style=flat-square&label=appimage&color=ffa06b"></a>
  <img alt="KDE Plasma" src="https://img.shields.io/badge/KDE%20Plasma-xdg--desktop--portal-1d99f3?style=flat-square&logo=kde&logoColor=white">
  <img alt="C++ / Qt 6" src="https://img.shields.io/badge/C%2B%2B%20%C2%B7%20Qt%206-Quick%20%2B%20HX--UI--Qt-41cd52?style=flat-square&logo=qt&logoColor=white">
  <img alt="fallback: KDE" src="https://img.shields.io/badge/fallback-KDE%20(hxerabu%3Bkde)-ff88ff?style=flat-square">
  <a href="LICENSE"><img alt="license MIT" src="https://img.shields.io/badge/license-MIT-3daee9?style=flat-square"></a>
</p>

<p align="center">
  <b>選ぶ (erabu, "to pick"): the file chooser Firefox, Chrome and every portal app open, in place of KDE's file dialog</b><br>
  KDE's places and tree · filter as you type · thumbnails and preview · VS Code file icons · idle at 0 CPU · falls back to KDE
</p>

<table>
  <tr>
    <td width="50%"><img src="docs/img/screens/light-preview.png" alt="Open dialog, light theme: places and folder tree on the left, the folder as a list, preview pane with type, size and location on the right"></td>
    <td width="50%"><img src="docs/img/screens/dark-grid.png" alt="Open dialog, dark theme: the same folder as a grid with image thumbnails and VS Code file icons"></td>
  </tr>
  <tr>
    <td align="center"><sub>Open, light: list with preview (F3)</sub></td>
    <td align="center"><sub>Open, dark: grid with thumbnails</sub></td>
  </tr>
</table>
<p align="center"><sub>Rendered by <code>hx-erabu --shot DIR --theme light|dark</code> from the built-in fixture folder</sub></p>

---

## What it is

An `org.freedesktop.impl.portal.FileChooser` backend for xdg-desktop-portal plus `hx-pick`, a kdialog-style
command line, in one resident Qt Quick process built on HX-UI-Qt. Phase 1 of HengXin666/HX-Erabu#1; the file
manager (phase 2) and HX-CF-Drive locations (phase 3) grow on the same core.

- Places as Arke lists them (your folders, GTK bookmarks, drives, network shares), recent files, mounted drives, a folder tree, the folder as a list or a
  grid with thumbnails from the shared `~/.cache/thumbnails`, filter as you type, a path bar that turns into a
  text field with completion (Ctrl+L), hidden files with KDE's setting (Ctrl+H), build caches such as
  `node_modules` folded away, preview (F3), drag in and out, everything on the keyboard.
- Icons from the VS Code file icon theme you picked (`workbench.iconTheme`), else the KDE icon theme.
- Remembers each folder's sort and view and each app's last folder.
- Resident and quiet: the window is built once and hidden between requests, idle costs no CPU, and every closed
  dialog releases its folder and image caches.

## How it works

<p align="center"><img src="docs/assets/flow.svg" alt="One pick: App (Firefox, Chrome, hx-pick) to xdg-desktop-portal (FileChooser=hxerabu;kde) to the resident hx-erabu to the picker (places, tree, list or grid) to the answer (file:// URIs, caches released)" width="100%"></p>

1. **App**: Firefox, Chrome or any portal app calls xdg-desktop-portal's FileChooser; `hx-pick` talks to the resident service directly.
2. **Routing**: `org.freedesktop.impl.portal.FileChooser=hxerabu;kde` in `~/.config/xdg-desktop-portal/kde-portals.conf` sends only the file chooser here; every other portal stays KDE's.
3. **Resident**: `hx-erabu --portal` runs as `hx-erabu.service` and keeps its window built and hidden, so a call only shows it.
4. **Picker**: places, folder tree, list or grid, filters, choices and the current folder or name the app asked for.
5. **Answer**: the chosen `file://` URIs go back through the portal; closing the dialog releases its folder, tree and image caches.

If hx-erabu ever fails, or hangs long enough for the systemd watchdog (10 s) to kill it, the fallback unit routes the file chooser back to KDE; a picker UI that cannot load forwards each request to KDE.

How updates swap the build, which state files carry a version and how to go back: [docs/UPGRADE.md](docs/UPGRADE.md).

Started without `--portal` (`hx-erabu [PATH]`, the desktop entry, or double-clicking the AppImage) it is a file manager window on PATH or home: the same view, files open with their default app, closing the window quits.

## Features

<p align="center"><img src="docs/assets/features.svg" alt="Six features: KDE's places, filter as you type, preview drag and keys, VS Code file icons, resident and quiet, falls back to KDE" width="100%"></p>

<p align="center"><img src="docs/assets/terminal.svg" alt="Terminal: hx-pick --getopenfilename prints two picked paths, hx-pick --getsaveurl prints a file:// URL, and scripts/dbus-e2e.sh passes OpenFile, SaveFile, Request.Close and hx-pick" width="100%"></p>
<p align="center"><sub>Real output in a container: a resident <code>hx-erabu --portal --test-hooks</code> on a private session bus, each dialog answered with <code>TestAccept</code></sub></p>

## Screenshots

<table>
  <tr>
    <td width="50%"><img src="docs/img/screens/dark-save.png" alt="Save dialog, dark theme: file name field, a choice switch from the app and the PNG filter"></td>
    <td width="50%"><img src="docs/img/screens/light-folder.png" alt="Choose folder dialog, light theme: only folders are listed"></td>
  </tr>
  <tr>
    <td align="center"><sub>Save: name field, the app's choices, filter</sub></td>
    <td align="center"><sub>Choose a folder</sub></td>
  </tr>
</table>

## Install

```sh
packaging/setup.sh install HX-Erabu-<version>-x86_64.AppImage   # from the Release or the appimage CI run
hx-erabu-setup status
hx-erabu-setup update                                          # the latest Release; rollback goes back
hx-erabu-setup uninstall                                       # everything back to KDE
```

`install` copies the AppImage to `~/Apps`, writes the D-Bus service, `hx-erabu.service` (with
`OnFailure=hx-erabu-fallback.service`), the portal file and `~/.local/bin/hx-pick`, then sets
`org.freedesktop.impl.portal.FileChooser=hxerabu;kde` in `~/.config/xdg-desktop-portal/kde-portals.conf` (a copy of
the system file, so every other portal stays KDE's) and restarts xdg-desktop-portal. If hx-erabu ever fails, or hangs
long enough for the systemd watchdog (10 s) to kill it, the fallback unit routes the file chooser back to KDE; a picker UI that cannot load forwards each request to KDE.

How updates swap the build, which state files carry a version and how to go back: [docs/UPGRADE.md](docs/UPGRADE.md).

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
build/src/app/hx-erabu --shot shots --theme light    # picker and browse-window screenshots
build/src/app/hx-erabu ~/Downloads                   # the file manager window
hx-erabu bench --soak 200 --idle 60                  # against the installed service: latency, RSS / Pss, idle CPU
```

| Path | What |
|---|---|
| `src/core/` | erabucore, Qt Core only: request parsing, filters, KDE places and settings, hide rules, per-folder views, icon themes, mounts; unit tested in `tests/` |
| `src/app/` | the D-Bus boundary, picker state, image providers, `hx-pick`, bench, shooter, watchdog |
| `qml/` | the picker UI, composed from HX-UI-Qt |
| `packaging/` | AppImage build, `setup.sh` install and uninstall, desktop file and icon |
| `scripts/` | `dbus-e2e.sh`, `hang-test.sh`, `focus-test.sh` |

## Roadmap

- [x] Phase 1: FileChooser backend, `hx-pick`, watchdog fallback to KDE (#1, #2)
- [x] App icon: the mascot picking one file out of a folder (#3, #4)
- [x] Install without reloading D-Bus; stay on KDE when the backend cannot be activated (#5, #6)
- [x] README with mascot hero and animated cards (#7)
- [ ] Phase 2: a file manager window on the same core and views (tree, list / grid, path bar, preview) plus tabs and file operations; the picker becomes its "pick and return" mode (#1)
- [ ] Phase 3: HX-CF-Drive as a location: a `Location` interface (list, stat, watch, open as a local file, write) with a `CfDriveLocation` over its REST API; picked drive files download to a cache and return `file://`, saves go to a temp file and upload (#1)

## Contributing

- Open an issue saying what should change, then branch from `main` (`feat/<slug>`, `fix/<slug>`, `docs/<slug>`).
- Run `ctest` and `scripts/dbus-e2e.sh <binary>` before a PR, and look at `hx-erabu --shot DIR --theme dark|light`; keep `hxerabu;kde` in the routing and idle at 0 CPU (see `AGENTS.md`).
- PR titles follow Conventional Commits; the body has `## Why` and `Closes #N`; squash merge once CI is green.
- The README cards (`docs/assets/*.svg`) are generated from `docs/assets/showcase.json`: edit the JSON, then rerun `showcase.py` from the HX-Home `hx-readme-showcase` skill; never edit the SVGs by hand.

## License

[MIT](LICENSE)

<p align="center"><img src="docs/assets/art/sticker.png" alt="The mascot dozing on a pillow" width="96"><br><sub>Resident and idle at 0 CPU, she dozes between requests; the hero and the sticker are the same mascot as the HXLoLi blog</sub></p>
