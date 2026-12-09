// SPDX-License-Identifier: MIT
#include "ffsm/apply.h"

#include <algorithm>
#include <map>

#include "ffsm/game.h"
#include "ffsm/zip.h"

namespace ffsm {
namespace {

const std::vector<uint8_t>* find_file(const FileList& l, const std::string& n) {
    for (const auto& f : l)
        if (f.first == n) return &f.second;
    return nullptr;
}

// Everything except `target` must be identical between the two lists; the target itself is checked by the caller.
std::string others_identical(const FileList& a, const FileList& b, const std::string& target) {
    for (const auto& f : a) {
        if (f.first == target) continue;
        const auto* o = find_file(b, f.first);
        if (!o) return slot_label(f.first, f.second) + " disappeared";
        if (*o != f.second) return slot_label(f.first, f.second) + " changed unexpectedly";
    }
    for (const auto& f : b)
        if (f.first != target && !find_file(a, f.first)) return "unexpected new file " + slot_label(f.first, f.second);
    return "";
}

ApplyResult fail(ApplyResult r, const std::string& msg) {
    r.ok = false;
    r.error = msg;
    return r;
}

}  // namespace

const char* apply_op_name(ApplyOp op) { return op == ApplyOp::Override ? "override" : op == ApplyOp::Append ? "append" : "delete"; }

std::vector<uint8_t> make_backup_zip(const FileList& files, uint16_t dd, uint16_t dt) {
    std::vector<ZipEntry> z;
    for (const auto& f : files) z.push_back({f.first, f.second});
    return make_zip(z, dd, dt);
}

ApplyResult apply_edit(SaveIo& io, ApplyOp op, const SaveEntry& src, const std::vector<uint8_t>& work,
                       const std::string& backup_rel, uint16_t dd, uint16_t dt) {
    ApplyResult r;
    const std::string kUnchanged = " Nothing was changed in the game.";

    // 1. current state; refuse if the source is not a slot, changed since loaded, or the request makes no sense
    const std::string src_label = slot_label(src.info, src.name);
    if (!src.info.is_slot) return fail(r, src_label + " is not a save slot." + kUnchanged);
    if (!io.read_all || !io.read_all(r.snapshot)) return fail(r, "Could not read the save." + kUnchanged);
    const auto* cur = find_file(r.snapshot, src.name);
    if (!cur) return fail(r, src_label + " is not in the save any more." + kUnchanged);
    if (*cur != src.data) return fail(r, src_label + " changed since it was loaded (is the game running?). Reload and try again." + kUnchanged);

    std::vector<uint8_t> edited;
    if (op != ApplyOp::Delete) {
        edited = work;
        if (!game::finalize(src.name, edited) || !game::inspect(src.name, edited).valid) return fail(r, "Internal check failed: the edited save is not valid." + kUnchanged);
    }
    r.target = src.name;
    r.target_label = src_label;
    if (op == ApplyOp::Override) {
        if (edited == *cur) return fail(r, "There is nothing to change." + kUnchanged);
        int64_t freeb = 0;  // a slot that grows (added entries) needs room for the difference
        if (edited.size() > cur->size() && io.free_space && io.free_space(freeb) &&
            freeb < static_cast<int64_t>(edited.size() - cur->size()) + 65536)
            return fail(r, "Not enough free space in the game's save data." + kUnchanged);
    } else if (op == ApplyOp::Append) {
        std::vector<std::string> names;
        for (const auto& f : r.snapshot) names.push_back(f.first);
        r.target = game::next_slot_filename(names, src.name);
        if (r.target.empty()) return fail(r, game::no_free_slot_text() + " Append needs a free slot." + kUnchanged);
        if (find_file(r.snapshot, r.target)) return fail(r, "Could not pick a free slot number." + kUnchanged);
        if (!retarget_for_slot(r.target, edited) || !game::inspect(r.target, edited).valid)
            return fail(r, "Internal check failed: the new slot is not valid." + kUnchanged);
        r.target_label = slot_label(game::inspect(r.target, edited), r.target);
        int64_t freeb = 0;
        if (io.free_space && io.free_space(freeb) && freeb < static_cast<int64_t>(edited.size()) + 65536)
            return fail(r, "Not enough free space in the game's save data." + kUnchanged);
    }

    // 2. backup of the whole save, written and verified on the SD card, BEFORE anything is touched
    if (!io.write_backup) return fail(r, "No backup available." + kUnchanged);
    std::string err;
    if (!io.write_backup(backup_rel, make_backup_zip(r.snapshot, dd, dt), err)) return fail(r, "Could not write the backup zip (" + err + ")." + kUnchanged);
    r.backup_rel = backup_rel;

    // 3. apply (journaled: not permanent until commit)
    if (op == ApplyOp::Delete) {
        if (!io.remove || !io.remove(r.target, err)) return fail(r, "Could not delete " + r.target_label + " (" + err + ")." + kUnchanged);
    } else {
        if (!io.write || !io.write(r.target, edited, err)) return fail(r, "Could not write " + r.target_label + " (" + err + ")." + kUnchanged);
    }
    r.edited = edited;

    // 4. verify before commit
    FileList mid;
    if (!io.read_all(mid)) return fail(r, "Could not re-read the save to verify." + kUnchanged);
    const auto* t = find_file(mid, r.target);
    if (op == ApplyOp::Delete ? t != nullptr : (!t || *t != edited)) return fail(r, "Verification failed for " + r.target_label + "." + kUnchanged);
    std::string other = others_identical(r.snapshot, mid, r.target);
    if (!other.empty()) return fail(r, "Verification failed: " + other + "." + kUnchanged);

    // 5. commit
    if (!io.commit || !io.commit(err)) return fail(r, "The commit failed (" + err + ")." + kUnchanged);
    r.committed = true;
    r.ok = true;
    return r;
}

ApplyResult apply_restore(SaveIo& io, const FileList& restore, const std::string& backup_rel, uint16_t dd, uint16_t dt) {
    ApplyResult r;
    const std::string kUnchanged = " Nothing was changed in the game.";
    if (restore.empty()) return fail(r, "No files selected." + kUnchanged);
    for (const auto& f : restore) {
        if (!game::is_save_file_name(f.first)) return fail(r, "Refusing to restore " + slot_label(f.first, f.second) + ": not a save file." + kUnchanged);
        if (!game::restorable(f.first, f.second))
            return fail(r, slot_label(f.first, f.second) + " in the backup does not pass the game's checks (wrong size, checksum or content)." + kUnchanged);
    }
    if (!io.read_all || !io.read_all(r.snapshot)) return fail(r, "Could not read the save." + kUnchanged);

    FileList to_write;
    int64_t new_bytes = 0;
    for (const auto& f : restore) {
        const auto* cur = find_file(r.snapshot, f.first);
        if (cur && *cur == f.second) continue;  // already identical
        to_write.push_back(f);
        if (!cur) new_bytes += static_cast<int64_t>(f.second.size());
    }
    if (to_write.empty()) return fail(r, "The selected files already match the backup: there is nothing to restore." + kUnchanged);
    int64_t freeb = 0;
    if (new_bytes > 0 && io.free_space && io.free_space(freeb) && freeb < new_bytes + 65536)
        return fail(r, "Not enough free space in the game's save data." + kUnchanged);

    if (!io.write_backup) return fail(r, "No backup available." + kUnchanged);
    std::string err;
    if (!io.write_backup(backup_rel, make_backup_zip(r.snapshot, dd, dt), err)) return fail(r, "Could not write the backup zip (" + err + ")." + kUnchanged);
    r.backup_rel = backup_rel;

    for (const auto& f : to_write) {
        if (!io.write || !io.write(f.first, f.second, err)) return fail(r, "Could not write " + slot_label(f.first, f.second) + " (" + err + ")." + kUnchanged);
        r.restored.push_back(f.first);
        r.restored_labels.push_back(slot_label(f.first, f.second));
        r.target += (r.target.empty() ? "" : ", ") + f.first;
        r.target_label += (r.target_label.empty() ? "" : ", ") + r.restored_labels.back();
    }

    FileList mid;
    if (!io.read_all(mid)) return fail(r, "Could not re-read the save to verify." + kUnchanged);
    std::string problem = verify_final_restore(r.snapshot, restore, mid);
    if (!problem.empty()) return fail(r, "Verification failed: " + problem + "." + kUnchanged);

    if (!io.commit || !io.commit(err)) return fail(r, "The commit failed (" + err + ")." + kUnchanged);
    r.committed = true;
    r.ok = true;
    return r;
}

std::string verify_final_restore(const FileList& before, const FileList& restore, const FileList& now) {
    for (const auto& f : restore) {
        const auto* t = find_file(now, f.first);
        if (!t || *t != f.second) return slot_label(f.first, f.second) + " does not match the backup";
    }
    for (const auto& f : before) {
        bool restored = false;
        for (const auto& g : restore) restored = restored || g.first == f.first;
        if (restored) continue;
        const auto* o = find_file(now, f.first);
        if (!o) return slot_label(f.first, f.second) + " disappeared";
        if (*o != f.second) return slot_label(f.first, f.second) + " changed unexpectedly";
    }
    for (const auto& f : now) {
        bool known = find_file(before, f.first) != nullptr;
        for (const auto& g : restore) known = known || g.first == f.first;
        if (!known) return "unexpected new file " + slot_label(f.first, f.second);
    }
    return "";
}

std::string verify_final(const FileList& before, ApplyOp op, const std::string& target, const std::vector<uint8_t>& edited,
                         const FileList& now) {
    const auto* t = find_file(now, target);
    if (op == ApplyOp::Delete) {
        if (t) return target + " is still present after the commit";
    } else if (!t || *t != edited) {
        return target + " does not match what was written";
    }
    return others_identical(before, now, target);
}

}  // namespace ffsm
