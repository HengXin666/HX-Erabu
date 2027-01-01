# scripts/arke — generators from Arke's source

Arke (rev df73254) is read, not copied: these turn its tables into HX-Erabu's C++ data.

```sh
export ARKE=/path/to/arke          # a checkout of Arke
python3 scripts/arke/gen_rows.py        # registry.rs rows + locales -> scripts/arke/rows.json (not committed)
python3 scripts/arke/gen_registry.py    # -> src/core/SettingsRegistryData.cpp and scripts/arke/registry.json
python3 scripts/arke/gen_commands.py    # commands.rs + cmd.* names -> src/core/CommandListData.cpp
```

`registry.json` is kept: each Arke setting row with its registry.rs line, zh-CN text and HX-Erabu's status (not on
Linux / owned by another area / here), which `docs/arke-parity/home-settings.md` is written from.
