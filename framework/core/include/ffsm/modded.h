// SPDX-License-Identifier: MIT
// Save list handling and the JKSV-importable "modded" zip (all files + the edited copy as the next free slot).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "ffsm/game.h"

namespace ffsm {

struct SaveEntry {
    std::string name;
    std::vector<uint8_t> data;
    SaveInfo info;  // info.is_slot is false for files that are not save slots
};

// Inspects every file and sorts: save slots ascending, then other files by name.
std::vector<SaveEntry> make_entries(const std::vector<std::pair<std::string, std::vector<uint8_t>>>& files);

// What the safe-mode zip holds for the edited slot: a NEW slot (the original stays) or the edited slot REPLACING the original.
enum class ModdedChoice { NewSlot, Replace };

struct ModdedResult {
    bool ok = false;
    std::string slot;        // file name inside the zip: the new slot (game::next_slot_filename()) or, for Replace, the source slot
    std::string slot_label;  // what the user sees for it ("Slot 4")
    bool replaced = false;   // the choice that was applied
    std::string error;
    std::vector<uint8_t> zip;
};

// The slot a NewSlot zip / an append would create from `work`: file name and label (after finalize and the game's retarget hook).
// name empty = no free slot (error holds the game's reason).
struct NewSlotPreview {
    std::string name, label, error;
};
NewSlotPreview preview_new_slot(const std::vector<SaveEntry>& all, const SaveEntry& src, const std::vector<uint8_t>& work);

// work: the edited copy of src (CRC is recomputed here). All other files go into the zip unchanged (Replace: the edited
// copy takes the place of src, same file set; NewSlot: it is added as the next free slot).
ModdedResult build_modded_zip(const std::vector<SaveEntry>& all, const SaveEntry& src, const std::vector<uint8_t>& work,
                              uint16_t dos_date, uint16_t dos_time, ModdedChoice choice = ModdedChoice::NewSlot);

std::string modded_zip_name(int y, int mo, int d, int h, int mi, int s);  // <app id>_modded_YYYYMMDD-HHMMSS.zip

}  // namespace ffsm
