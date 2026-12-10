# FFPR Save Manager

A homebrew save manager for **Final Fantasy I-VI Pixel Remaster** on a modded Nintendo Switch (custom firmware). It runs straight on the
console, with no PC or web tool needed.

This repository hosts the downloads ([Releases](../../releases)) and the source code (see "Build from source" below). The easiest way to get and update it is **[FFSM Hub](https://github.com/yurigm1/ffsm-hub-releases)**,
one app that installs and updates every FFSM save manager. You can also get the latest `ffprsm.nro` from the
[Releases](../../releases) page, or let [sphaira](https://github.com/ITotalJustice/sphaira) download it (see below).

> **Unofficial fan project.** Not affiliated with or endorsed by Square Enix or Nintendo. Always keep your own backups.
> Use at your own risk.

## What it does

Works with all six games, **Final Fantasy I, II, III, IV, V and VI Pixel Remaster**: pick the game in the Saves tab (each game is a
separate title on the console, each with its own saves).

- Lists the saves of each Switch user: manual slots 1-20, the auto save and the quick save, with lead character, Gil, play time
  and save time.
- **Back up all saves** as a verified, JKSV-compatible zip; **Restore** brings back a whole backup or a single file, or puts a
  backed-up slot into the next free slot.
- Every change to a save is preceded by a verified backup of all saves, checked before and after; any failure leaves the game
  untouched.
- Edits **Gil** (typed, up to the game's own limit: 999,999 in FF I, 9,999,999 in FF II-VI), the **Items** of a slot (stack 1-99, type, add, remove, with the game's own descriptions and
  stats on the details page) and its **Key items** (add or remove, with a story warning), with three save modes: **safe** (writes a zip you import
  with JKSV, asking whether to add the edit as a new slot or replace the slot; the default), **override** (replaces the slot) and **append**
  (adds the edit as a new slot).
- **Mod history** records every change and can undo most of them; **Manage history** cleans it up per game.
- **Restore** has a game filter and **Bulk manage saves** to delete old backups per game (all, manual only, automatic only, keep the newest manual).
- **Diagnostics** (optional): send a report to the maintainer's relay service, or save it to the SD card (see "Diagnostics and privacy").

## Install

**With FFSM Hub (recommended):** install [FFSM Hub](https://github.com/yurigm1/ffsm-hub-releases) once, open it and pick **FFPR Save Manager**
to install or update it (with checks before anything is written).

**Alternative, with sphaira's GitHub downloads:**

1. Download [`ffprsm.json`](ffprsm.json) and copy it to `sdmc:/config/sphaira/github/ffprsm.json` on the SD card.
2. Open sphaira, go to the GitHub menu and pick **FFPR Save Manager**, then the latest release.
3. It installs to `/switch/ffsm/ffprsm.nro`.

**Manually:** download `ffprsm.nro` from the latest release and copy it to `sdmc:/switch/ffsm/`.

All data (config, backups, history, logs) is kept in `sdmc:/switch/ffsm/ffprsm/`.

## Using it

1. **Start the game while holding R**, then open the homebrew menu and launch **FFPR Save Manager** (it needs to run over the
   game to reach its saves safely; opened from the album it only offers Diagnostics and About).
2. Open the tab of the game (**FF I SAVES** ... **FF VI SAVES**), pick a slot, make your changes in **Mods**, then use the write row.
3. **Restore**: bring back a backup, or clean up old ones. **Mod history**: what the app changed, with an undo entry.

## Diagnostics and privacy

The **Diagnostics** tab is always available. "Send diagnostics" uploads one zip to the maintainer's relay service. It contains: the app
version, the firmware version, Atmosphere crash and fatal reports of the **last 24 hours** (those folders can also hold reports of other
homebrew), the app log, and which supported games are installed (with their update and save status). **Screenshots and save files are
opt-in** (two toggles, off by default), and the e-mail address is **optional**. Nothing else is read. The relay keeps a report for 60 days;
only the developer can read it. If the upload fails, the app saves the same zip to the SD card and shows the path, so you can attach it to
an issue instead. The app never shows the private issue URL.


## About the source

**FFPR Save Manager** is a homebrew save manager and editor for **Final Fantasy I-VI Pixel Remaster** on a modded Nintendo Switch (custom
firmware). This repository holds its source code. It is an **unofficial fan project**: not affiliated with or endorsed by Square Enix or
Nintendo, not for profit. "Final Fantasy" and the game names belong to their owners.

## Build from source

The app is built with the devkitPro Docker image (no host install needed):

```
scripts/ui-build.sh switch 1.0.1     # the NRO, with the devkitPro/devkita64 image
scripts/ui-build.sh pc               # a PC preview (GLFW + OpenGL), needs scripts/pc-image.sh once
```

`scripts/ui-build.sh` and the other scripts read the project identity from `project.conf`. Host tests (native g++):
`make -f Makefile.host test`.

**The builder must supply the save key; two publisher-text tables are optional:**

1. **The save key file `game/generated/ffpr_key.inc` is NOT included.** It holds the encryption parameters of the game's save files
   (two 32-byte arrays, `kFfprKey` and `kFfprIv`, as `static const unsigned char`). They come from the game's own save encryption and can be
   obtained from the public documentation of the save format. Without this file the Switch/PC build stops with an error (`game/game.cmake`),
   because the app could not read or write any save.
2. **The item details table `game/generated/ffpr_item_details.inc` (descriptions, stats, equip lists, prices) and the key item descriptions
   table `game/generated/ffpr_key_item_descriptions.inc` are not included because of potential rights issues.** Without them you get a
   **lite build**: everything works, but the Minus page of an item shows only its name, category and the facts of your save, and a key item
   confirmation shows the name and the warning without the description. A user can generate both from their own copy of the game with the
   NSP pipeline in `docs/kb/tools/nsp` (it reads your own dump; see its README), then
   `python3 -I game/tools/gen_item_details.py --data DIR` and `python3 -I game/tools/gen_key_items.py --data DIR`, or simply read the
   information in the game.

The item id tables (`game/generated/ffpr_items.inc`) and the key item **names** (`game/generated/ffpr_key_items.inc`) are included; the
generators in `game/tools/` can rebuild all of them from the master data of your own copy of the game (`--data DIR` or
`FFPR_MASTER_DATA`). The key item generator writes the names file and the optional descriptions file.

Without the key file the host test build runs only the framework tests and prints a notice (the game half is simply absent; this is not a
"lite build"). The game tests need the key and saves of your own game (`tests/fixtures/ref`, not included); they skip themselves without
them.

## License

The code in this repository is licensed under the **MIT License**, see [LICENSE](LICENSE). Third-party components keep their own licenses,
see [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).

## Acknowledgements

A voluntary thank-you to the community Pixel Remaster save editors whose public work helped the research:
[KiameV/final-fantasy-pr-save-editor](https://github.com/KiameV/final-fantasy-pr-save-editor),
[Anub1sR0cks/FFPRSaveEditor](https://github.com/Anub1sR0cks/FFPRSaveEditor),
[RyudoSynbios/game-tools-collection](https://github.com/RyudoSynbios/game-tools-collection),
[GiulioSamp/AnotherFFVIPRSaveEditor](https://github.com/GiulioSamp/AnotherFFVIPRSaveEditor) and
[turtle-insect/FFPixelRemaster](https://github.com/turtle-insect/FFPixelRemaster).
Thanks to them for documenting the save format in public.
