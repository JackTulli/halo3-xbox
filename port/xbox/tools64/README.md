# tools64: the converter of the 64 MB maps

The maps of the 64 MB disc (build 75: the main menu and the eleven multiplayer maps) were made by a copy of
`port/xbox/tools` that grew apart from it while the 64 MB console was fitted: it cuts objects out of a map
(`--cut`, `--cut-forge-only`, `--keep`, `--repoint`, h3x_objcut.py), keeps one permutation of each model
(`--one-permutation`), trims the tag section (`--tags-trim`, `--drop-list`, h3x_trim.py), leaves out animations and
dual wielding (`--drop-animations`, `--no-dual-wield`), and has the 64 MB look's `--dxt1`, `--weapon-side` and
`--one-level`. The option files in `tools/look/mb64` are written for it.

This folder is that copy as it made those maps, with one change: `h3x_hash.py` is `tools/h3x_hash.py`, which deflates
through zlib 1.3 when `$H3X_DEFLATE_LIB` names the converter's library, so that every computer writes the same
bytes. The disc converter runs it for a 64 MB console (`converter/recipes.py`, `map_tool`); its output is the tested
disc's, byte for byte. The 128 MB maps are made by `tools/`.

Run it as `tools/` is run, from `port/xbox/tools` (the option files' paths are relative to it), for example:

    cd port/xbox/tools
    python3 ../tools64/h3x_resources.py retail/riverworld.map out/riverworld.map --maps-dir retail \
        @look/mb64/base64.args @look/mb64/cut64.args ...
