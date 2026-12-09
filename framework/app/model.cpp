// SPDX-License-Identifier: MIT
#include "model.hpp"
#include "ffsm/project.h"

#include <algorithm>
#include <cstdio>

#include "ffsm/game.h"
#include "ffsm/zip.h"

using namespace ffsm;

Model& Model::get() {
    static Model m;
    return m;
}

bool Model::load_users(std::string& err) {
    users_.clear();
    if (!platform::list_users(users_) || users_.empty()) { err = "No users found."; return false; }
    if (cur_ >= static_cast<int>(users_.size())) cur_ = 0;
    return true;
}

bool Model::reload(std::string& err) {
    entries_.clear();
    if (users_.empty() && !load_users(err)) return false;
    if (!platform::open_save(users_[cur_], err)) { platform::log("open_save failed: " + err); return false; }
    std::vector<platform::File> files;
    bool ok = platform::read_all_files(files);
    platform::close_save();
    if (!ok) { err = "Could not read the save files."; return false; }
    std::vector<std::pair<std::string, std::vector<uint8_t>>> raw;
    for (auto& f : files) raw.push_back({f.name, std::move(f.data)});
    entries_ = make_entries(raw);
    platform::log("loaded " + std::to_string(entries_.size()) + " files for " + users_[cur_].nickname);
    return true;
}

bool Model::backup(std::string& result) {
    std::string err;
    if (users_.empty() || !platform::open_save(users_[cur_], err)) { result = "Backup failed: " + err; return false; }
    std::vector<platform::File> files;
    bool read_ok = platform::read_all_files(files);
    platform::close_save();
    if (!read_ok) { result = "Backup failed: could not read the save."; return false; }
    FileList fl;
    for (auto& f : files) fl.push_back({f.name, std::move(f.data)});
    int y, mo, d, h, mi, s;
    platform::now_parts(y, mo, d, h, mi, s);
    uint16_t dd, dt;
    dos_datetime(y, mo, d, h, mi, s, dd, dt);
    char ts[40];
    std::snprintf(ts, sizeof(ts), "%04d%02d%02d-%02d%02d%02d", y, mo, d, h, mi, s);
    std::string rel = backup_dir() + "/" + project::prefixed("_backup_") + ts + "_manual.zip";
    if (!platform::write_output_file(rel, make_backup_zip(fl, dd, dt), err)) { result = "Backup FAILED: " + err; platform::log(result); return false; }
    result = std::string("Backup written and verified:\n") + platform::output_dir_label() + rel + "\n(restore it from the Restore tab, or with JKSV)";
    platform::log("manual backup " + rel);
    return true;
}

namespace {
std::string two(int v) { char b[8]; std::snprintf(b, sizeof(b), "%02d", v); return b; }

// Writes the history record next to the other app files. A failure here never blocks the edit itself.
void write_history(const HistoryRecord& r, const std::string& slot_name) {
    int y, mo, d, h, mi, s;
    if (!platform::now_utc_parts(y, mo, d, h, mi, s)) platform::now_parts(y, mo, d, h, mi, s);
    std::string name = history_file_name(y, mo, d, h, mi, s, r.action, slot_name), err;
    std::string text = format_history(r);
    if (!platform::write_output_file("history/" + name, std::vector<uint8_t>(text.begin(), text.end()), err))
        platform::log("history write failed: " + err);
}
}  // namespace

std::string Model::backup_dir() const {
    return "backups/" + std::string(platform::game_id()) + "/" + safe_path_component(users_.empty() ? "unknown" : users_[cur_].nickname);
}
std::string Model::legacy_backup_dir() const { return "backups/" + safe_path_component(users_.empty() ? "unknown" : users_[cur_].nickname); }

SaveMode Model::effective_mode() const { return config_.cfg.save_mode; }

HistoryRecord Model::base_record(const SaveEntry& src, const std::vector<uint8_t>& original, const std::vector<uint8_t>& work) const {
    HistoryRecord rec;
    int y, mo, d, h, mi, s;
    platform::now_parts(y, mo, d, h, mi, s);
    char local[40];
    std::snprintf(local, sizeof(local), "%04d-%02d-%02d %02d:%02d:%02d", y, mo, d, h, mi, s);
    rec.date_local = local;
    int uy, umo, ud, uh, umi, us;
    rec.date_utc = platform::now_utc_parts(uy, umo, ud, uh, umi, us)
        ? std::to_string(uy) + "-" + two(umo) + "-" + two(ud) + " " + two(uh) + ":" + two(umi) + ":" + two(us) + " UTC"
        : "unavailable";
    rec.app = platform::app_version();
    rec.user = users_.empty() ? "?" : users_[cur_].nickname;
    if (project::multi_title()) { rec.title_id = project::active_title_id(); rec.title = project::active_title_name(); }
    rec.action = "edit";
    rec.source = src.name + (src.info.brief.empty() ? std::string() : " (" + src.info.brief + ")");
    if (!src.name.empty()) rec.source_label = slot_label(src.info, src.name);
    for (const auto& c : describe_file_changes(src.name, original, work)) rec.changes.push_back(format_change(c));
    rec.target = "-";
    rec.backup = "-";
    return rec;
}

bool Model::write_modded(const SaveEntry& src, const std::vector<uint8_t>& original, const std::vector<uint8_t>& work,
                         std::string& result, ModdedChoice choice) {
    int y, mo, d, h, mi, s;
    platform::now_parts(y, mo, d, h, mi, s);
    uint16_t dd, dt;
    dos_datetime(y, mo, d, h, mi, s, dd, dt);

    HistoryRecord rec = base_record(src, original, work);
    rec.mode = "safe";
    rec.action = choice == ModdedChoice::Replace ? "override" : "append";  // what the zip holds (the game is not touched)
    const std::string src_label = slot_label(src.info, src.name);

    ModdedResult r = build_modded_zip(entries_, src, work, dd, dt, choice);
    if (!r.ok) {
        result = r.error;
        rec.result = "FAILED: " + r.error;
        write_history(rec, src.name);
        return false;
    }
    std::string name = modded_zip_name(y, mo, d, h, mi, s), err;
    if (!platform::write_output_file("modded/" + name, r.zip, err)) {
        result = "Write FAILED: " + err;
        platform::log(result);
        rec.result = "FAILED: " + result;
        write_history(rec, src.name);
        return false;
    }
    rec.target = "modded/" + name + (r.replaced ? " (replaces " + r.slot_label + ")" : " (new slot " + r.slot_label + ")");
    rec.files = {r.slot};
    rec.file_labels = {r.slot_label};
    rec.result = "OK";
    write_history(rec, src.name);
    result = std::string("Written and verified:\n") + platform::output_dir_label() + "modded/" + name +
             (r.replaced ? "\n" + r.slot_label + " is replaced by the edited copy inside the zip."
                         : "\nNew slot: " + r.slot_label + " (from " + src_label + "); " + src_label + " stays as it is.") +
             "\nImport this zip with JKSV.\nThe change list is saved under Mod history.";
    platform::log("modded zip " + name + (r.replaced ? " replaces " : " new slot ") + r.slot + " from " + src.name);
    return true;
}

bool Model::run_direct(HistoryRecord rec, const std::string& history_slot, const std::string& backup_tag, const EngineFn& engine,
                       const FinalFn& final_check, const std::function<std::string(const ApplyResult&)>& ok_text,
                       const std::function<std::string(const ApplyResult&)>& target_text, std::string& result) {
    int y, mo, d, h, mi, s;
    platform::now_parts(y, mo, d, h, mi, s);
    uint16_t dd, dt;
    dos_datetime(y, mo, d, h, mi, s, dd, dt);
    char ts[40];
    std::snprintf(ts, sizeof(ts), "%04d%02d%02d-%02d%02d%02d", y, mo, d, h, mi, s);
    const std::string backup_rel = backup_dir() + "/" + project::prefixed("_backup_") + ts + "_before-" + backup_tag + ".zip";

    auto fail_with = [&](const std::string& msg, const std::string& backup) {
        rec.backup = backup.empty() ? "-" : backup;
        rec.result = "FAILED: " + msg;
        write_history(rec, history_slot);
        result = msg;
        if (!backup.empty()) result += std::string("\nBackup zip: ") + platform::output_dir_label() + backup;
        platform::log(backup_tag + " failed: " + msg);
        return false;
    };

    if (users_.empty()) return fail_with("No user selected.", "");
    SaveIo io;
    io.read_all = [](FileList& out) {
        std::vector<platform::File> files;
        if (!platform::read_all_files(files)) return false;
        for (auto& f : files) out.push_back({f.name, std::move(f.data)});
        return true;
    };
    io.write = [](const std::string& n, const std::vector<uint8_t>& d, std::string& e) { return platform::write_save_file(n, d, e); };
    io.remove = [](const std::string& n, std::string& e) { return platform::delete_save_file(n, e); };
    io.commit = [](std::string& e) { return platform::commit_save(e); };
    io.write_backup = [](const std::string& rel, const std::vector<uint8_t>& d, std::string& e) { return platform::write_output_file(rel, d, e); };
    io.free_space = [](int64_t& b) { return platform::save_free_space(b); };

    // Open, apply, close. close_save() without a commit discards everything, so every failure path leaves the game as it was.
    std::string err;
    if (!platform::open_save(users_[cur_], err)) return fail_with(err, "");
    ApplyResult r = engine(io, backup_rel, dd, dt);
    platform::close_save();
    if (!r.ok) return fail_with(r.error, r.backup_rel);

    // The commit happened: open the save again from scratch and check that it really holds what we wrote.
    std::string problem;
    if (!platform::open_save(users_[cur_], err)) {
        problem = "could not re-open the save to verify: " + err;
    } else {
        std::vector<platform::File> now;
        bool read_ok = platform::read_all_files(now);
        platform::close_save();
        if (!read_ok) problem = "could not re-read the save to verify";
        else {
            FileList fl;
            for (auto& f : now) fl.push_back({f.name, std::move(f.data)});
            problem = final_check(r, fl);
        }
    }
    rec.backup = r.backup_rel;
    rec.target = target_text(r);
    rec.files = r.restored.empty() ? std::vector<std::string>{r.target} : r.restored;
    rec.file_labels = r.restored.empty() ? std::vector<std::string>{r.target_label} : r.restored_labels;
    if (!problem.empty()) {
        rec.result = "COMMITTED, FINAL CHECK FAILED: " + problem;
        write_history(rec, history_slot);
        result = "The save was written but the final check found a problem (" + problem + ").\nRestore the backup zip: " +
                 std::string(platform::output_dir_label()) + r.backup_rel;
        platform::log(result);
        reload(err);
        return false;
    }
    rec.result = "OK";
    write_history(rec, history_slot);
    std::string e2;
    reload(e2);
    result = ok_text(r) + "\nBackup zip: " + platform::output_dir_label() + r.backup_rel + "\nThe change list is saved under Mod history.";
    platform::log(backup_tag + " ok: " + r.target);
    return true;
}

bool Model::apply_direct(ApplyOp op, const SaveEntry& src, const std::vector<uint8_t>& original,
                         const std::vector<uint8_t>& work, std::string& result, const std::string& action_name) {
    HistoryRecord rec = base_record(src, original, work);
    rec.action = !action_name.empty() ? action_name : op == ApplyOp::Delete ? "delete" : "edit";
    if (op == ApplyOp::Delete) {
        // Deleting is always direct (it does not depend on save_mode) and has no field changes: describe what went away.
        rec.mode = "direct";
        rec.changes = {std::string(action_name == "undo" ? "Undo of an append - deleted: " : "Deleted: ") + slot_label(src.info, src.name) +
                       (src.info.brief.empty() ? std::string() : " (" + src.info.brief + ")")};
    } else {
        rec.mode = apply_op_name(op);
    }
    return run_direct(
        rec, src.name, apply_op_name(op),
        [&](SaveIo& io, const std::string& backup_rel, uint16_t dd, uint16_t dt) { return apply_edit(io, op, src, work, backup_rel, dd, dt); },
        [op](const ApplyResult& r, const FileList& now) { return verify_final(r.snapshot, op, r.target, r.edited, now); },
        [op](const ApplyResult& r) {
            return op == ApplyOp::Override ? r.target_label + " was replaced inside the game."
                 : op == ApplyOp::Append ? r.target_label + " was added to the game." : r.target_label + " was deleted from the game.";
        },
        [op](const ApplyResult& r) {
            return r.target_label + (op == ApplyOp::Override ? " (replaced inside the game)" : op == ApplyOp::Append ? " (added inside the game)" : " (deleted from the game)");
        },
        result);
}

std::vector<Model::BackupInfo> Model::list_backups() const {
    std::vector<BackupInfo> out;
    if (users_.empty()) return out;
    // BackupInfo::rel is relative to the app folder (what write_output_file uses); find_backups lists them (core, tested).
    for (const auto& r : find_backups(platform::sd_access(), project::app_dir(), safe_path_component(users_[cur_].nickname))) {
        BackupInfo b;
        b.rel = r.rel;
        b.name = r.name;
        b.size = r.size;
        b.title_index = project::multi_title() ? r.title_index : -1;
        b.title_id = r.title_id;
        if (project::multi_title()) b.title_name = r.title_index >= 0 ? project::titles()[static_cast<size_t>(r.title_index)].short_name : r.title_id;
        out.push_back(b);
    }
    return out;
}

std::vector<ffsm::BackupRef> Model::backup_refs() const {
    if (users_.empty()) return {};
    return find_backups(platform::sd_access(), project::app_dir(), safe_path_component(users_[cur_].nickname));
}

bool Model::backup_exists(const std::string& rel) const { return ffsm::backup_exists(platform::sd_access(), project::app_dir(), rel); }

bool Model::delete_backup(const std::string& rel, std::string& err) {
    const bool ok = ffsm::delete_backup(platform::sd_access(), project::app_dir(), rel, project::prefixed("_backup_"), err);
    platform::log(ok ? "deleted one backup" : "delete backup failed: " + err);
    notify_backups_changed();
    return ok;
}

DeleteSummary Model::delete_backups(const std::vector<BackupRef>& list) {
    DeleteSummary s = ffsm::delete_backups(platform::sd_access(), project::app_dir(), project::prefixed("_backup_"), list);
    platform::log("bulk delete backups: deleted " + std::to_string(s.deleted) + ", failed " + std::to_string(s.failed));
    notify_backups_changed();
    return s;
}

std::vector<HistoryFileRef> Model::history_files() const { return list_history_files(platform::sd_access(), project::app_dir()); }

DeleteSummary Model::delete_history(const std::vector<std::string>& names) {
    DeleteSummary s;
    delete_history_files(platform::sd_access(), project::app_dir(), names, s);
    platform::log("clear history: deleted " + std::to_string(s.deleted) + ", failed " + std::to_string(s.failed));
    notify_history_changed();
    return s;
}

bool Model::select_title_of_backup(const std::string& rel, std::string& why) {
    if (!project::multi_title()) return true;
    const std::string id = title_id_from_backup_rel(rel);
    const int idx = id.empty() ? -1 : project::title_index_for_id(id);
    if (idx < 0) { why = "This backup is for a game this app does not list (" + (id.empty() ? std::string("no game in its path") : id) + ")."; return false; }
    project::select_title(idx);
    return true;
}

bool Model::read_backup(const std::string& rel, ZipFiles& files, std::string& err) const {
    std::vector<uint8_t> d;
    auto sd = platform::sd_access();
    if (!sd.read || !sd.read(project::app_dir() + "/" + rel, d)) { err = "Could not read the backup file."; return false; }
    return read_zip(d, files, err);
}

bool Model::restore(const std::string& rel, const std::vector<std::string>& only, std::string& result) {
    { std::string why; if (!select_title_of_backup(rel, why)) { result = why + " Nothing was changed in the game."; return false; } }
    HistoryRecord rec = base_record(SaveEntry(), {}, {});
    rec.action = "restore";
    rec.mode = "direct";
    rec.source = rel.substr(rel.find_last_of('/') + 1);
    rec.changes.clear();
    rec.target = "-";

    ZipFiles all;
    std::string err;
    if (!read_backup(rel, all, err)) {
        rec.result = "FAILED: " + err;
        write_history(rec, "backup");
        result = err + " Nothing was changed in the game.";
        return false;
    }
    FileList chosen;
    for (auto& f : all) {
        if (only.empty() || std::find(only.begin(), only.end(), f.first) != only.end()) chosen.push_back(f);
    }
    for (const auto& f : chosen) {
        SaveInfo si = game::inspect(f.first, f.second);
        rec.changes.push_back("Restored: " + slot_label(si, f.first) + (!si.valid || si.brief.empty() ? std::string() : " (" + si.brief + ")"));
    }
    const std::string slot = chosen.size() == 1 ? chosen[0].first : "all";
    return run_direct(
        rec, slot, "restore",
        [&](SaveIo& io, const std::string& backup_rel, uint16_t dd, uint16_t dt) { return apply_restore(io, chosen, backup_rel, dd, dt); },
        [&](const ApplyResult& r, const FileList& now) { return verify_final_restore(r.snapshot, chosen, now); },
        [](const ApplyResult& r) { return "Restored " + r.target_label + " inside the game."; },
        [](const ApplyResult& r) { return "restored inside the game: " + r.target_label; },
        result);
}

bool Model::restore_as_new_slot(const std::string& rel, const std::string& name, std::string& result) {
    { std::string why; if (!select_title_of_backup(rel, why)) { result = why + " Nothing was changed in the game."; return false; } }
    HistoryRecord rec = base_record(SaveEntry(), {}, {});
    rec.action = "restore";
    rec.mode = "direct";
    rec.source = rel.substr(rel.find_last_of('/') + 1);
    rec.changes.clear();
    rec.target = "-";

    ZipFiles all;
    std::string err;
    if (!read_backup(rel, all, err)) {
        rec.result = "FAILED: " + err;
        write_history(rec, "backup");
        result = err + " Nothing was changed in the game.";
        return false;
    }
    const std::vector<uint8_t>* data = nullptr;
    for (const auto& f : all) if (f.first == name) data = &f.second;
    SaveInfo si = data ? game::inspect(name, *data) : SaveInfo();
    const std::string name_label = data ? slot_label(si, name) : name;
    if (!data || !game::is_slot_name(name) || !si.valid) {
        result = name_label + " is not a save slot in that backup. Nothing was changed in the game.";
        rec.result = "FAILED: " + result;
        write_history(rec, name);
        return false;
    }
    FileList chosen = {{"", *data}};  // the name is picked inside the engine call, from a fresh read of the save
    rec.changes.push_back("Restored as a new slot: copy of " + name_label + " from the backup" +
                          (si.brief.empty() ? std::string() : " (" + si.brief + ")"));
    return run_direct(
        rec, name, "restore",
        [&](SaveIo& io, const std::string& backup_rel, uint16_t dd, uint16_t dt) {
            FileList snap;
            ApplyResult bad;
            if (!io.read_all || !io.read_all(snap)) { bad.error = "Could not read the save. Nothing was changed in the game."; return bad; }
            std::vector<std::string> names;
            for (const auto& f : snap) names.push_back(f.first);
            std::string picked = game::next_slot_filename(names, name);
            bool taken = false;
            for (const auto& n : names) taken = taken || n == picked;
            if (picked.empty() || taken) {
                bad.error = game::no_free_slot_text() + " Nothing was changed in the game.";
                return bad;
            }
            chosen[0].first = picked;
            if (!retarget_for_slot(picked, chosen[0].second) || !game::inspect(picked, chosen[0].second).valid) {
                bad.error = "The backed-up slot could not be prepared as a new slot. Nothing was changed in the game.";
                return bad;
            }
            return apply_restore(io, chosen, backup_rel, dd, dt);
        },
        [&](const ApplyResult& r, const FileList& now) { return verify_final_restore(r.snapshot, chosen, now); },
        [name_label](const ApplyResult& r) { return "The backed-up " + name_label + " was added as " + r.target_label + "; the current " + name_label + " was not touched."; },
        [name_label](const ApplyResult& r) { return "restored as a new slot: " + r.target_label + " (from " + name_label + ")"; },
        result);
}

bool Model::set_save_mode(SaveMode m, std::string& result) {
    return set_config_key("save_mode", std::string("\"") + save_mode_name(m) + "\"", result);
}

bool Model::set_config_key(const std::string& key, const std::string& value, std::string& result) {
    std::string old, out, err;
    bool existed = platform::read_sd_text(project::app_dir() + "/config.json", old);
    if (!set_key_in_json(existed ? old : std::string(), key, value, out, err)) { result = err; return false; }
    if (existed && !platform::write_output_file("config.json.bak", std::vector<uint8_t>(old.begin(), old.end()), err)) {
        result = "Could not keep a backup of config.json first: " + err;
        return false;
    }
    if (!platform::write_output_file("config.json", std::vector<uint8_t>(out.begin(), out.end()), err)) {
        result = "Could not write config.json: " + err;
        return false;
    }
    reload_config();
    platform::log("config.json: " + key + " = " + value);
    result = "ok";
    return true;
}
