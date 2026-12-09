# FFPR Save Manager — Releases

A homebrew save manager for **Final Fantasy I-VI Pixel Remaster** on a modded Nintendo Switch (custom firmware). It runs straight on the
console, with no PC or web tool needed.

This repository only hosts the downloads. The easiest way to get and update it is **[FFSM Hub](https://github.com/yurigm1/ffsm-hub-releases)**,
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
- Edits **Gil** (0 to 9,999,999, typed), the **Items** of a slot (stack 1-99, type, add, remove, with the game's own descriptions and
  stats on the details page) and its **Key items** (add or remove, with a story warning), with three save modes: **safe** (writes a zip you import
  with JKSV, asking whether to add the edit as a new slot or replace the slot; the default), **override** (replaces the slot) and **append**
  (adds the edit as a new slot).
- **Mod history** records every change and can undo most of them; **Manage history** cleans it up per game.
- **Restore** has a game filter and **Bulk manage saves** to delete old backups per game (all, manual only, automatic only, keep the newest manual).
- Optional **diagnostics upload** (crash reports, the app log and your saves) to a GitHub repository you own.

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

## License

GPL-3.0-or-later, see [LICENSE](LICENSE).
