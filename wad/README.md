# wad/

Put your DOOM IWAD here as `doom1.wad`. **Not included in this repo** — see the main [README's Licensing section](../README.md#licensing) for why.

The shareware IWAD used by this project contains E1M1, the level `avr/src/level1.c` runs. The setup scripts download it from this Internet Archive file URL only when `wad/doom1.wad` does not already exist:

```
https://archive.org/download/doom-1_202612/DOOM1.WAD
```

You can download it manually with:

```bash
mkdir -p wad
curl --fail --location -o wad/doom1.wad https://archive.org/download/doom-1_202612/DOOM1.WAD
```

The installers perform a structural sanity check before saving a newly downloaded file: it must have an `IWAD` header and a lump directory that fits inside the file. This does not verify a cryptographic checksum or independently establish the file's provenance. Existing `wad/doom1.wad` files are preserved and never overwritten by setup.

If you already own a commercial IWAD (`DOOM.WAD`, `DOOM2.WAD`, etc.) from a legal copy of the game, that works too — just name it `doom1.wad` (or edit `MAP_NAME`/paths in `tools/gen_map.py` if you want a different starting level than E1M1).

Once it's here, run `python doomavr.py regen-map` if you didn't already have `avr/src/map_data.h` / `host/map_data.py` generated.
