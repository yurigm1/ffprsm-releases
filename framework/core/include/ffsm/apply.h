// SPDX-License-Identifier: MIT
// Direct changes to the game's save data (override / append / delete), with the safety sequence:
//   1 re-read and refuse if the source changed since it was loaded or the change is not allowed
//   2 write a backup zip of the whole save to the SD card (verified)
//   3 apply the change (nothing is permanent yet: the platform journals it until commit)
//   4 verify before commit: the target is as expected and EVERY other file is byte-identical
//   5 commit
// Any failure before step 5 means the caller closes the save without committing: the game save is unchanged.
// After the commit the caller re-opens the save and runs verify_final().
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "ffsm/modded.h"

namespace ffsm {

enum class ApplyOp { Override, Append, Delete };
const char* apply_op_name(ApplyOp op);  // "override" | "append" | "delete"

using FileList = std::vector<std::pair<std::string, std::vector<uint8_t>>>;

// Adapters to the platform (the host tests plug in a fake).
struct SaveIo {
    std::function<bool(FileList&)> read_all;                                                        // every file of the opened save
    std::function<bool(const std::string&, const std::vector<uint8_t>&, std::string&)> write;       // into the opened save (journaled)
    std::function<bool(const std::string&, std::string&)> remove;                                    // from the opened save (journaled)
    std::function<bool(std::string&)> commit;                                                        // makes the journal permanent
    std::function<bool(const std::string&, const std::vector<uint8_t>&, std::string&)> write_backup; // SD card, must verify itself
    std::function<bool(int64_t&)> free_space;                                                        // optional; false = unknown
};

struct ApplyResult {
    bool ok = false;
    bool committed = false;
    std::string target;        // file name that was written or removed
    std::string target_label;  // what the user sees for it ("Slot 3"; restore: the labels of the written files, ", " separated)
    std::string backup_rel;    // where the backup zip went (empty if it was never written)
    std::string error;         // human readable; says whether anything changed
    FileList snapshot;         // the save as it was before the change (for verify_final)
    std::vector<uint8_t> edited;  // what was written (CRC fixed); empty for delete
    std::vector<std::string> restored;  // files actually written by apply_restore
    std::vector<std::string> restored_labels;  // their labels, same order
};

std::vector<uint8_t> make_backup_zip(const FileList& files, uint16_t dos_date, uint16_t dos_time);

// work: the edited copy of src (ignored for Delete). src_as_loaded: the entry exactly as it was read when listed.
ApplyResult apply_edit(SaveIo& io, ApplyOp op, const SaveEntry& src_as_loaded, const std::vector<uint8_t>& work,
                       const std::string& backup_rel, uint16_t dos_date, uint16_t dos_time);

// Restores files from a backup zip (already read and verified by read_zip). Only files game::is_save_file_name() accepts and game::restorable() passes.
// Files that already match are skipped; everything else follows the same sequence (backup of the CURRENT save first).
// Files not mentioned in `restore` are left exactly as they are.
ApplyResult apply_restore(SaveIo& io, const FileList& restore, const std::string& backup_rel, uint16_t dos_date, uint16_t dos_time);
std::string verify_final_restore(const FileList& before, const FileList& restore, const FileList& now);

// Run after commit on a freshly re-opened save. Empty string = all good, otherwise what is wrong.
std::string verify_final(const FileList& before, ApplyOp op, const std::string& target, const std::vector<uint8_t>& edited,
                         const FileList& now);

}  // namespace ffsm
