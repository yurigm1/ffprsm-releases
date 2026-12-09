# Game master data from your own copy of the game (NSP pipeline)

These scripts read the item/weapon/armor master tables and the English texts of a Pixel Remaster game from **your own** base + update NSP
(dumped from your own console and your own copy of the game). They are provided as instructions for your own files. **Nothing from a dump
is part of this repository**: the NSP files, your `prod.keys` and the extracted files stay on your machine and are git-ignored; do not
share them.

Put your files in `tools/ref/NSP_DUMP/` (`prod.keys`, `<base>.nsp`, `<update>.nsp`); the extraction writes to `~/nsp_work/ff<N>/` (outside the repo).

Steps (all in throwaway Docker containers, no host installs; see `nsp_extract.sh`):
1. build `nstool` once (git clone, `make deps && make`);
2. `nstool -x` the base and update NSP to NCAs; `nstool --tik <update .tik> --basenca <base program NCA> --part1 <dir> <update program NCA>`
   gives the patched RomFS (`Data/StreamingAssets/aa/Switch/*.bundle`);
3. `UnityPy` (python:3.11-slim) extracts the `TextAsset` tables of `master_assets_all.bundle` and the text bundles (`unity_extract.py`);
4. copy the extracted `master/` and `message_switch/` folders to `docs/kb/source/ff<N>/`, then run
   `master_export.py N` (every content id joined with the weapon/armor/item stats and the names: `docs/kb/data/ff<N>_master.tsv`),
   `master_details.py` (`ff<N>_details_master.tsv`: descriptions, stats, equip lists) and `master_key_items.py` (`ff<N>_key_items_master.tsv`).

With those tables the generators in `game/tools/` can rebuild the item tables (`gen_item_tables.py`, ids, names, categories),
the key items (`gen_key_items.py`) and the full item details (`gen_item_details.py`, descriptions, stats, equip lists: the table that is not
part of the public source because of potential rights issues). Use `--data DIR` / the environment variable `FFPR_MASTER_DATA` to point them
at another folder. The master `content` table is the authority for which ids exist.
