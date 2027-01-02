# Start-up state fixtures (scripts/launch-smoke.sh)

Each folder is a user's state: `state/` is `~/.local/state/hx-erabu`, `config/` is `~/.config/hx-erabu`.

- `empty`: a first start.
- `pre-v1`: views.json as builds before the v1 schema wrote it.
- `owner`: the owner's state from 0.5.1 (#73), paths renamed, folders that do not exist here, Home as the start page.
- `corrupt`: cut-off JSON, `null` and wrong types.
