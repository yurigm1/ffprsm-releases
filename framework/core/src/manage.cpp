// SPDX-License-Identifier: MIT
#include "ffsm/manage.h"

#include <algorithm>
#include <cctype>
#include <map>

namespace ffsm {

namespace {
bool ends_with(const std::string& s, const char* suf) {
    const std::string x(suf);
    return s.size() >= x.size() && s.compare(s.size() - x.size(), x.size(), x) == 0;
}
bool icontains(const std::string& s, const char* what) {
    std::string a = s, b = what;
    for (auto& c : a) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    for (auto& c : b) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return a.find(b) != std::string::npos;
}
}  // namespace

std::string kb_text(uint64_t bytes) { return std::to_string((bytes + 1023) / 1024) + " KB"; }

BackupKind backup_kind(const std::string& file_name) { return ends_with(file_name, "_manual.zip") ? BackupKind::Manual : BackupKind::Automatic; }
const char* backup_kind_name(BackupKind k) { return k == BackupKind::Manual ? "manual" : "automatic"; }

BulkPlan plan_backup_bulk(const std::vector<BackupRef>& all, const std::string& scope_title_id, BulkAction action) {
    BulkPlan p;
    std::vector<const BackupRef*> in_scope;
    for (const auto& b : all)
        if (scope_title_id.empty() || b.title_id == scope_title_id) in_scope.push_back(&b);
    // the newest manual backup of each game (names start with the date, so the larger name is the newer one)
    std::map<std::string, const BackupRef*> newest_manual;
    if (action == BulkAction::KeepNewestManual)
        for (const BackupRef* b : in_scope)
            if (backup_kind(b->name) == BackupKind::Manual) {
                auto& slot = newest_manual[b->title_id];
                if (!slot || b->name > slot->name) slot = b;
            }
    for (const BackupRef* b : in_scope) {
        const BackupKind k = backup_kind(b->name);
        bool del = false;
        switch (action) {
            case BulkAction::DeleteAutomatic: del = k == BackupKind::Automatic; break;
            case BulkAction::DeleteManual: del = k == BackupKind::Manual; break;
            case BulkAction::DeleteAll: del = true; break;
            case BulkAction::KeepNewestManual: {
                auto it = newest_manual.find(b->title_id);
                del = !(it != newest_manual.end() && it->second == b);
                break;
            }
        }
        if (!del) continue;
        p.remove.push_back(*b);
        if (k == BackupKind::Manual) { ++p.n_manual; p.bytes_manual += b->size; }
        else { ++p.n_automatic; p.bytes_automatic += b->size; }
    }
    p.kept_manual = newest_manual.size();
    return p;
}

std::string DeleteSummary::text() const {
    std::string t = "Deleted " + std::to_string(deleted) + (deleted == 1 ? " file" : " files") + " (" + kb_text(freed) + " freed)";
    if (failed) {
        t += ", " + std::to_string(failed) + " could not be deleted";
        for (size_t i = 0; i < errors.size() && i < 3; ++i) t += "\n- " + errors[i];
    }
    return t;
}

bool is_deletable_backup_rel(const std::string& rel, const std::string& app_prefix) {
    if (rel.compare(0, 8, "backups/") != 0 || rel.size() <= 8) return false;
    if (rel.find("..") != std::string::npos || rel.find('\\') != std::string::npos || rel.find("//") != std::string::npos) return false;
    if (!ends_with(rel, ".zip")) return false;
    const std::string name = rel.substr(rel.find_last_of('/') + 1);
    return !app_prefix.empty() && name.compare(0, app_prefix.size(), app_prefix) == 0;
}

bool delete_backup(const SdAccess& sd, const std::string& app_dir, const std::string& rel, const std::string& app_prefix, std::string& err) {
    if (!is_deletable_backup_rel(rel, app_prefix)) { err = "not one of this app's backup files: " + rel; return false; }
    if (!sd.remove) { err = "this platform cannot delete files"; return false; }
    if (!sd.remove(app_dir + "/" + rel)) { err = "could not delete " + rel.substr(rel.find_last_of('/') + 1); return false; }
    return true;
}

DeleteSummary delete_backups(const SdAccess& sd, const std::string& app_dir, const std::string& app_prefix, const std::vector<BackupRef>& list) {
    DeleteSummary s;
    for (const auto& b : list) {
        std::string err;
        if (delete_backup(sd, app_dir, b.rel, app_prefix, err)) { ++s.deleted; s.freed += b.size; }
        else { ++s.failed; s.errors.push_back(err); }
    }
    return s;
}

bool backup_exists(const SdAccess& sd, const std::string& app_dir, const std::string& rel) {
    const size_t slash = rel.find_last_of('/');
    if (slash == std::string::npos || !sd.list) return false;
    std::vector<std::string> names;
    if (!sd.list(app_dir + "/" + rel.substr(0, slash), names)) return false;
    return std::find(names.begin(), names.end(), rel.substr(slash + 1)) != names.end();
}

const char* undo_missing_backup_text() { return "The backup this record needs is gone: cannot undo."; }

bool is_history_file_name(const std::string& n) {
    // YYYYMMDD-HHMMSS_<action>_<slot>.txt
    if (n.size() < 20 || !ends_with(n, ".txt")) return false;
    for (size_t i = 0; i < 15; ++i) {
        if (i == 8) { if (n[i] != '-') return false; }
        else if (!std::isdigit(static_cast<unsigned char>(n[i]))) return false;
    }
    if (n[15] != '_') return false;
    return n.find('/') == std::string::npos && n.find('\\') == std::string::npos && n.find("..") == std::string::npos;
}

std::vector<HistoryFileRef> list_history_files(const SdAccess& sd, const std::string& app_dir) {
    std::vector<HistoryFileRef> out;
    const std::string dir = app_dir + "/history";
    std::vector<std::string> names;
    if (!sd.list || !sd.list(dir, names)) return out;
    std::sort(names.begin(), names.end(), std::greater<std::string>());
    for (const auto& n : names) {
        if (!is_history_file_name(n)) continue;
        HistoryFileRef f;
        f.name = n;
        std::vector<uint8_t> data;
        f.parsed = sd.read && sd.read(dir + "/" + n, data) && parse_history(std::string(data.begin(), data.end()), f.rec);
        out.push_back(std::move(f));
    }
    return out;
}

bool is_manual_restore_record(const HistoryRecord& r) {
    return r.action == "restore" && r.result.compare(0, 2, "OK") == 0 && icontains(r.source, "manual");
}

HistoryClearPlan plan_history_clear(const std::vector<HistoryFileRef>& all, const std::string& scope_title_id, bool multi_title, bool keep_manual) {
    HistoryClearPlan p;
    auto game_of = [&](const HistoryFileRef& f) { return (multi_title && f.parsed) ? record_title_id(f.rec) : std::string(); };
    auto in_scope = [&](const HistoryFileRef& f) {
        if (scope_title_id.empty()) return true;
        return f.parsed && game_of(f) == scope_title_id;
    };
    // the newest manual restore record of each game in scope (file names start with the date: the larger name is newer)
    std::map<std::string, const HistoryFileRef*> keeper;
    if (keep_manual)
        for (const auto& f : all)
            if (in_scope(f) && f.parsed && is_manual_restore_record(f.rec)) {
                auto& slot = keeper[game_of(f)];
                if (!slot || f.name > slot->name) slot = &f;
            }
    std::map<std::string, bool> game_has_delete;
    for (const auto& f : all) {
        if (!in_scope(f)) continue;
        const std::string g = f.parsed ? game_of(f) : std::string("?unreadable");
        auto it = keeper.find(g);
        const bool keep = keep_manual && it != keeper.end() && it->second == &f;
        if (keep) { ++p.kept; continue; }
        p.remove.push_back(f.name);
        game_has_delete[g] = true;
    }
    if (keep_manual) {
        for (const auto& kv : game_has_delete)
            if (kv.first != "?unreadable" && keeper.find(kv.first) == keeper.end()) p.games_left_empty.push_back(kv.first);
    }
    p.nothing_left_at_all = p.kept == 0 && !p.remove.empty();
    return p;
}

bool delete_history_files(const SdAccess& sd, const std::string& app_dir, const std::vector<std::string>& names, DeleteSummary& out) {
    bool ok = true;
    for (const auto& n : names) {
        if (!is_history_file_name(n)) { ++out.failed; out.errors.push_back("not a history record file: " + n); ok = false; continue; }
        if (!sd.remove || !sd.remove(app_dir + "/history/" + n)) { ++out.failed; out.errors.push_back("could not delete " + n); ok = false; continue; }
        ++out.deleted;
    }
    return ok;
}

const char* bulk_action_label(BulkAction a) {
    switch (a) {
        case BulkAction::DeleteAutomatic: return "Delete all (except manual)";
        case BulkAction::DeleteManual: return "Delete all (manual only)";
        case BulkAction::KeepNewestManual: return "Delete all (keep 1 most recent manual)";
        case BulkAction::DeleteAll: return "Delete all";
    }
    return "";
}

std::string bulk_confirm_text(const BulkPlan& p, BulkAction a, const std::string& scope_label, const std::string& user) {
    std::string t = std::string(bulk_action_label(a)) + ": " + scope_label + ", backups of " + user + ".\n\n";
    t += "- " + std::to_string(p.n_automatic) + " automatic (" + kb_text(p.bytes_automatic) + ")\n";
    t += "- " + std::to_string(p.n_manual) + " manual (" + kb_text(p.bytes_manual) + ")\n";
    t += "Total: " + std::to_string(p.remove.size()) + (p.remove.size() == 1 ? " file, " : " files, ") + kb_text(p.bytes_automatic + p.bytes_manual) + ".\n";
    if (a == BulkAction::KeepNewestManual)
        t += std::string("The newest manual backup of each game stays (") + std::to_string(p.kept_manual) + ").\n";
    t += "\nThis cannot be undone. The game's saves are not touched. Mod history entries that need a deleted backup can no longer be undone.";
    return t;
}

std::string bulk_nothing_text(BulkAction a, const std::string& scope_label) {
    return std::string(bulk_action_label(a)) + ": nothing to delete for " + scope_label + ".";
}

std::string bulk_second_confirm_text(const std::string& scope_label) {
    return "Delete EVERY backup of " + scope_label + ", including the manual ones?\n\nThis cannot be undone.";
}

std::string delete_backup_confirm_text(const std::string& pretty_name, const std::string& game, BackupKind kind, uint64_t size,
                                       size_t history_records) {
    std::string t = "Delete this backup?\n\n" + pretty_name + "\n";
    if (!game.empty()) t += "Game: " + game + "\n";
    t += std::string("Kind: ") + backup_kind_name(kind) + "\nSize: " + kb_text(size) + "\n";
    if (history_records)
        t += "\n" + std::to_string(history_records) + (history_records == 1 ? " Mod history entry needs" : " Mod history entries need") +
             " this backup and can no longer be undone.\n";
    t += "\nThis cannot be undone.";
    return t;
}

std::string history_clear_confirm_text(const HistoryClearPlan& p, bool keep_manual, const std::string& scope_label) {
    std::string t = std::string(keep_manual ? "Clear history (keep manual)" : "Clear history") + ": " + scope_label + ".\n\n";
    t += std::to_string(p.remove.size()) + (p.remove.size() == 1 ? " record" : " records") + " will be deleted";
    if (keep_manual) {
        if (p.kept == 0) t += ", 0 records stay (no restore from a manual backup was found)";
        else t += ", " + std::to_string(p.kept) + (p.kept == 1 ? " record stays" : " records stay") + " (the newest restore from a manual backup of each game)";
    }
    t += ".\nBackups are not touched.";
    return t;
}

std::string history_empty_warning_text(const HistoryClearPlan& p, const std::string& scope_label, bool scope_is_all,
                                       const std::vector<std::string>& game_names) {
    if (p.remove.empty()) return "";
    if (p.nothing_left_at_all) return "No history will be left for " + (scope_is_all ? std::string("all games") : scope_label) + ": continue?";
    if (p.games_left_empty.empty()) return "";
    std::string names;
    for (size_t i = 0; i < game_names.size(); ++i) names += (i ? ", " : "") + game_names[i];
    return "No restore from a manual backup was found for " + names + ": all of its history will be deleted. Continue?";
}

}  // namespace ffsm
