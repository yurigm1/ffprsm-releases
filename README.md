# FFPR Save Manager — Releases

A homebrew save manager for **Final Fantasy I-VI Pixel Remaster** on a modded Nintendo Switch (custom firmware). It runs straight on the
console, with no PC or web tool needed.

This repository only hosts the downloads. Get the latest `ffprsm.nro` from the [Releases](../../releases) page, or let
[sphaira](https://github.com/ITotalJustice/sphaira) keep it up to date (see below).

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
- **Mod history** records the changes.
- Optional **diagnostics upload** (crash reports and the app log) to a GitHub repository you own.

> **Early test build.** Editing is not available yet: there are no mod screens (Gil, items, characters come next), so for now the
> app is a save browser with backups and restore. Test builds are the `dev` entry below.

## Install

**With sphaira (recommended), for automatic updates:**

1. Download [`ffprsm.json`](ffprsm.json) and copy it to `sdmc:/config/sphaira/github/ffprsm.json` on the SD card.
2. Open sphaira, go to the GitHub menu and pick **FFPR Save Manager**, then the latest release.
3. It installs to `/switch/ffsm/ffprsm.nro`.

**Manually:** download `ffprsm.nro` from the latest release and copy it to `sdmc:/switch/ffsm/`.

**Test builds** (not stable): [`ffprsm-dev.json`](ffprsm-dev.json) installs the rolling dev build to
`/switch/ffsm/`, [`ffprsm-diag.json`](ffprsm-diag.json) the diagnostic binaries to `/switch/ffsm/`.
All channels share the data folder `sdmc:/switch/ffsm/ffprsm/` (config, backups, history, logs).

## Using it

1. **Start the game while holding R**, then open the homebrew menu and launch **FFPR Save Manager** (it needs to run over the
   game to reach its saves safely; opened from the album it only offers Diagnostics and About).
2. **Saves** tab: pick the user and the game, then a slot.
3. **Restore**: bring back a backup. **Mod history**: what the app changed.

## License

GPL-3.0-or-later, see [LICENSE](LICENSE).
