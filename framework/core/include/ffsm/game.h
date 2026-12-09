// SPDX-License-Identifier: MIT
// THE GAME CONTRACT: everything the shared framework needs from a game, and nothing else. A project implements these
// functions in game/ (see framework/docs/GAME_CONTRACT.md for each rule and framework/docs/NEW_GAME.md for the order to write them in) and
// provides "game/game_types.h" with its editable document type `ffsm::game::Doc`.
//
// The framework never looks inside a save file. It only:
//   - asks inspect() what a file is (slot or not, valid or not, the texts to show),
//   - asks which file names it may write (is_slot_name / is_save_file_name) and which name a new slot gets,
//   - opens a slot as a Doc for the mod screens, turns the Doc back into file bytes, and compares two Docs,
//   - asks whether a file of a backup may be restored,
//   - collects change descriptions from the describers the game registers.
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "ffsm/changes.h"
#include "game/game_types.h"  // provided by the game: struct ffsm::game::Doc (copyable)

namespace ffsm {

// What a file of the save is, as the lists, confirmations and history show it. Filled by game::inspect().
struct SaveInfo {
    bool is_slot = false;   // a save slot the user can open, edit, write, delete (else: settings or another file)
    bool valid = false;     // slot whose integrity checks pass (checksum, decryption, structure); invalid ones are refused
    std::string reason;     // why it is not a usable slot, "" when valid
    int slot = -1;          // slot number: sorting, "last save" warnings, messages ("slot 3")
    std::string label;      // row label in the Saves list and screen titles: "Slot 3" or the file name ("" = file name)
    int group = 0;          // games with several kinds of slot in one save (FFX and FFX-2): one Saves list section each
    std::string section;    // header of that section ("" = project::kGameName)
    std::string summary;    // Saves list detail: "Gil 5.096  |  8:07:21  |  2026-10-22 17:56"
    std::string brief;      // confirmations and history: "8:13:41, Gil 5.949"
};

// What the user sees for a file: SaveInfo::label ("Slot 3"), else the file name (settings and unknown files, games without labels).
// File names of some games are obfuscated: NEVER put a file name in user-facing text where a slot label can go.
inline std::string slot_label(const SaveInfo& si, const std::string& file) { return si.label.empty() ? file : si.label; }
std::string slot_label(const std::string& file, const std::vector<uint8_t>& data);  // inspects the bytes (backup files, new slots)

}  // namespace ffsm

namespace ffsm::game {

// ---- files ----
SaveInfo inspect(const std::string& filename, const std::vector<uint8_t>& data);  // never throws, never fails: unknown files
                                                                                 // come back with is_slot = false
bool is_slot_name(const std::string& name);       // the only files override / append / delete may touch
bool is_save_file_name(const std::string& name);  // slots and settings files: what a restore may write (never JKSV's
                                                  // .nx_save_meta.bin or anything unknown)
// Name of the slot "append" and "safe mode" create, given every file name in the save and the file name of the slot the
// operation is about (`source_name`: the edited slot, the slot being restored as a new one). Games with several slot series
// (FFX: ffx_NNN / ffx2_main_NNN / ffx2_lastmission_NNN) pick the series from it; games with one series ignore it.
// "" when none is free.
std::string next_slot_filename(const std::vector<std::string>& existing, const std::string& source_name);
std::string no_free_slot_text();                  // why next_slot_filename gave "": "All 10 slots of that series are taken."
std::string append_policy_text();                 // how append picks the slot, for the save-mode texts:
                                                  // "the lowest free slot of the same series" / "the next slot number (highest + 1)"
// May this file of a backup zip be written back into the game? (Restore and undo.) Called only for names that pass
// is_save_file_name(). The usual rule: slots must be valid (inspect().valid); settings files only a sane size.
bool restorable(const std::string& name, const std::vector<uint8_t>& data);
// Last step before a slot is written (fix checksums, ...). Identity for formats where doc_file() already did it.
// False = the file cannot be made valid: nothing is written. `name` is the file name of the slot (the source slot for an
// append / modded zip), for formats whose checksum depends on the series.
bool finalize(const std::string& name, std::vector<uint8_t>& file);

// ---- editing ----
// a slot (file name + bytes) -> its editable form; the name tells the series, like inspect()
bool doc_open(const std::string& name, const std::vector<uint8_t>& file, Doc& out, std::string& err);
std::vector<uint8_t> doc_file(const Doc& d);                                  // and back (encrypt / checksums included)
bool doc_same(const Doc& a, const Doc& b);                                    // "pending changes?" without rebuilding files
// Called after every edit a mod screen makes: values the game derives from others follow (FFX: Al Bhed primers from key
// items). Nothing to do for most formats.
void doc_after_edit(Doc& d);
// Rows shown read-only at the top of a slot's detail screen ("Saved (as stored)", "Chapter 2"...). May be empty.
std::vector<std::pair<std::string, std::string>> doc_info(const Doc& d);

}  // namespace ffsm::game

namespace ffsm {

// ---- change descriptions (pending list, confirmations, history) ----
// Each mod area registers a describer; describe_changes() runs them all in `order` (then registration order):
//   static ffsm::DescribeRegistrar reg(100, [](const game::Doc& a, const game::Doc& b, std::vector<Change>& out) { ... });
using DescribeFn = void (*)(const game::Doc& before, const game::Doc& after, std::vector<Change>& out);
struct DescribeRegistrar {
    DescribeRegistrar(int order, DescribeFn fn);
};
std::vector<Change> describe_changes(const game::Doc& before, const game::Doc& after);
// The same for two slot files (opens both; empty if either does not open). Used by the history records.
// ---- retarget hook (optional) ----
// A file that goes into a NEW slot (append, safe-mode zip, restore as new slot) is a copy of another slot. A game whose slot
// files carry their own number inside (FFPR: JSON `id`) registers a hook that rewrites it for the target slot's file name:
//   static ffsm::RetargetRegistrar reg([](const std::string& target_name, std::vector<uint8_t>& file) { ...; return true; });
// It runs after finalize(); the result must pass inspect(target_name, file).valid. False = refuse (nothing is written).
// No hook registered = the copy is used as is (every game before template 1.7.0).
using RetargetFn = bool (*)(const std::string& target_name, std::vector<uint8_t>& file);
struct RetargetRegistrar {
    explicit RetargetRegistrar(RetargetFn fn);
};
bool retarget_for_slot(const std::string& target_name, std::vector<uint8_t>& file);  // framework: runs the hook(s)

std::vector<Change> describe_file_changes(const std::string& name, const std::vector<uint8_t>& before, const std::vector<uint8_t>& after);

}  // namespace ffsm
