# HX-Erabu

The owner's file picker: an xdg-desktop-portal FileChooser backend plus `hx-pick`, resident and on HX-UI-Qt.
Read the workspace and `apps/AGENTS.md` rules first. Here:

- Safety first: browsers open files through this every day. `packaging/setup.sh` keeps `hxerabu;kde` in the
  routing, `hx-erabu.service` has `OnFailure=hx-erabu-fallback.service` (routes back to KDE), a UI that fails to
  load forwards every call to KDE in-process. Never route without KDE as the next choice; check
  `scripts/dbus-e2e.sh` passes before changing the D-Bus layer.
- Layers: `src/core` (erabucore, Qt Core only, unit tested in `tests/`), `src/app` (D-Bus boundary, picker
  state, image providers, hx-pick, bench, shooter), `qml/` (composition only). Components the UI lacks go into
  HX-UI-Qt first, then `cmake/HxUiQt.cmake` pins the new tag.
- Idle must stay at 0 CPU: no timers or animations while hidden; inotify and D-Bus events only. Each closed
  dialog releases its folder, tree and image caches (`Picker::release`); `hx-erabu bench --soak 200` must stay flat.
- The owner's machine never compiles: CI builds the AppImage, `setup.sh install` installs it.
- Verify: `ctest`, `scripts/dbus-e2e.sh <binary>`, `hx-erabu --shot DIR --theme dark|light` and look at the shots.
