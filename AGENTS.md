# HX-Erabu

The owner's file picker: an xdg-desktop-portal FileChooser backend plus `hx-pick`, resident and on HX-UI-Qt.
Read the workspace and `apps/AGENTS.md` rules first. Here:

- Safety first: browsers open files through this every day. `packaging/setup.sh` keeps `hxerabu;kde` in the
  routing, `hx-erabu.service` has `OnFailure=hx-erabu-fallback.service` (routes back to KDE), a UI that fails to
  load forwards every call to KDE in-process. Never route without KDE as the next choice; check
  `scripts/dbus-e2e.sh` passes before changing the D-Bus layer.
- Layers: `src/core` (erabucore, Qt Core plus HX-UI-Qt's UpdateCore, unit tested in `tests/`), `src/app` (D-Bus boundary, picker
  state, image providers, hx-pick, bench, shooter), `qml/` (composition only). Components the UI lacks go into
  HX-UI-Qt first, then `cmake/HxUiQt.cmake` pins the new tag.
- Idle must stay at 0 CPU: no timers or animations while hidden; inotify and D-Bus events only. The one
  exception is the systemd watchdog ping (`Watchdog.cpp`, every 5 s under `WatchdogSec=10`): it is what turns a
  hung event loop into a kill and a KDE fallback (`scripts/hang-test.sh`), so do not make it conditional. Each closed
  dialog releases its folder, tree and image caches (`Picker::release`); `hx-erabu bench --soak 200` must stay flat.
- The owner's machine never compiles: CI builds the AppImage, `setup.sh install` installs it.
- Releases: a PR bumps `project(hx-erabu VERSION X.Y.Z)`; once it is on main, tag that commit `vX.Y.Z` and push the
  tag. `appimage.yml` refuses a tag that differs from CMakeLists.txt and publishes the Release (AppImage,
  `hx-erabu-setup.sh`, SHA256SUMS); main pushes only keep the artifact. The owner updates with
  `hx-erabu-setup update` and goes back with `hx-erabu-setup rollback`; never run either on the owner's machine.
- Upgrades (HX-Home `wiki/shared/upgrade-contract.md`, here `docs/UPGRADE.md`): state files go through HX-UI-Qt's
  `StateFile` (`"version"`; bump the schema and migrate on read for any change an older build would misread);
  `setup.sh update` / `rollback` run HX-UI-Qt's `hx-appimage-install.sh` from the new AppImage; keep the
  `integrate` step and keep update off routing, bus and systemd reloads.
- Verify: `ctest`, `scripts/dbus-e2e.sh <binary>`, `hx-erabu --shot DIR --theme dark|light` and look at the shots.
  On a Plasma machine, headless: `scripts/hang-test.sh <AppImage>` (watchdog kill, Response, OnFailure routing)
  and `scripts/focus-test.sh <AppImage> [kwinrc]` (nested `kwin_wayland --virtual`: the picker gets focus).
