# Upgrades

How HX-Erabu is built, swapped, versioned and rolled back, per HX-Home `wiki/shared/upgrade-contract.md`.

## 产物

- `HX-Erabu-<version>-x86_64.AppImage`, `hx-erabu-setup.sh` (this repo's `packaging/setup.sh`) and `SHA256SUMS`
  listing both. `.github/workflows/appimage.yml` builds them with `packaging/build-appimage.sh`; a `v<version>` tag
  that matches `project(VERSION)` publishes them as a GitHub Release, a push to main only keeps the run artifact.
- The AppImage carries HX-UI-Qt's shared install script as `usr/share/hx/hx-appimage-install.sh` (installed by
  `src/app/CMakeLists.txt` from `HXUI_APPIMAGE_INSTALL_SCRIPT`, checked by `build-appimage.sh`).
- Nothing is compiled on the owner's machine.

## 安装位置

- `~/Apps/HX-Erabu.AppImage` is a symlink to `~/Apps/HX-Erabu-<version>-x86_64.AppImage`. The D-Bus service,
  `hx-erabu.service`, `hx-pick` and the desktop integration all start the symlink.
- `hx-erabu-setup update [vX.Y.Z] [--force]` downloads the Release with gh, checks `SHA256SUMS`, takes
  `hx-appimage-install.sh` out of the new AppImage and runs it with `--self-test`: checked again, self-tested
  offscreen before anything changes, the new file put in place and the symlink switched with one rename. The builds
  it replaced go to `~/Apps/.old/` (the newest 3 are kept), with the swap record `~/Apps/.old/HX-Erabu.swap.json`.
  Then it installs the Release's setup script as `~/.local/bin/hx-erabu-setup`, keeps the install script as
  `~/.local/share/hx-erabu/hx-appimage-install.sh` and runs `--install-integration` (archive types, Dolphin's
  extract menu).
- Update touches no routing (`kde-portals.conf`), no default apps, and reloads neither the bus nor systemd.
- An install updated by 0.2.0 or older is a plain file: the first update keeps it as `~/Apps/.old/HX-Erabu-legacy-<time>.AppImage`.
  Its old `HX-Erabu.AppImage.prev` is left where it is.

## 状态与版本

All three are JSON objects written through HX-UI-Qt's `StateFile` with the version in the key `"version"` (schema 1).
A file without the key is version 0 (written before it had one) and reads the same way; the first save over it keeps
it as `<file>.pre-v1` (the newest 3 snapshots kept).

| File | What | Code |
|---|---|---|
| `$XDG_STATE_HOME/hx-erabu/views.json` | sort and view per folder, last folder per app | `src/core/ViewStore.cpp` |
| `$XDG_CONFIG_HOME/hx-erabu/commands.json` | the user's context menu commands | `src/core/CustomCommands.cpp` |
| `$XDG_DATA_HOME/hx-erabu/password-vault.json` (0600), or one Secret Service secret | the password vault | `src/core/archive/Vault.cpp` |

- A file of a newer version is read and shown but never written: views are not saved, saving in the commands dialog
  reports the file as read-only and changes nothing, the vault page says so and its switch and add button are off. StateFile keeps a copy as
  `<file>.v<N>.bak` if a save is attempted anyway.
- A file that does not parse is moved to `<file>.corrupt-<time>` before anything is written. A Secret Service vault
  that does not parse is left as it is and the vault is read-only.
- Keys this build does not know, at the top level and inside each command or vault record, are written back as they
  were, so a downgrade and an upgrade again lose nothing.
- Any change an older build would misread bumps the schema and migrates on read (expand first, remove in a later
  release).
- Each save is atomic (QSaveFile). Views are saved when a dialog closes, commands and the vault on each change, so a
  SIGTERM loses nothing that was confirmed.

`tests/tst_statefiles.cpp` runs each file through upgrade, downgrade (a 0.2 build rewriting it) and upgrade again,
and checks that newer and broken files are never overwritten.

## 回滚

- `hx-erabu-setup rollback`: `hx-appimage-install.sh rollback` puts the previous build back behind the symlink and
  marks the version rejected (a later `update` skips it unless `--force`), then reinstalls the integration. Without a
  swap record (the last update predates this), it swaps `HX-Erabu.AppImage` with `.prev`, again to undo.
- Automatic: the browse window and `--portal` call `guardStartup()` first (HX-UI-Qt `swap_guard.h`) and
  `confirmSwap()` once the UI loaded (the portal also after it owns its bus name). A new build that starts twice
  without confirming puts the previous build back and execs it in the same process, so systemd and D-Bus activation
  keep waiting on it.
- Independently, `hx-erabu.service` fails over to `hx-erabu-fallback.service` (FileChooser back to KDE) when the
  service crashes or the watchdog (10 s) kills it.
- `tests/setup/test_setup_update.sh` (ctest `setup_update`) runs update and rollback against fake Releases.

## 会话

- Update replaces no running process: an open file chooser keeps its build until the service exits (it is started
  again on demand by the next portal call). Nothing is drained because nothing is restarted.
- Restarting `hx-erabu.service` by hand closes an open chooser dialog; the browser's portal request ends without a
  file and the user opens the dialog again. Extract or compress jobs running in that process are cut off and have
  to be started again.
