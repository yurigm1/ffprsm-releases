// SPDX-License-Identifier: MIT
// Managing the app's own files on the SD card: bulk deletion of backups (Restore tab) and clearing the Mod history (Mod history tab).
// Pure functions over a SdAccess so the rules are tested on the host; the UI only asks, confirms and calls them.
// Deletion is restricted: only zips named "<app id>_backup_..." under <app folder>/backups/ and history records under
// <app folder>/history/; never the game's save, never anything else.
#pragma once
#include <string>
#include <vector>

#include "ffsm/diag.h"
#include "ffsm/history.h"

namespace ffsm {

// ---- backups ----
enum class BackupKind { Manual, Automatic };
// "<app id>_backup_<time>_manual.zip" (made by "Back up all saves") is Manual; every other name ("..._before-override.zip", ...) is Automatic.
BackupKind backup_kind(const std::string& file_name);
const char* backup_kind_name(BackupKind k);  // "manual" / "automatic"

enum class BulkAction {
    DeleteAutomatic,   // "Delete all (except manual)": the automatic backups go, the manual ones stay
    DeleteManual,      // "Delete all (manual only)"
    KeepNewestManual,  // "Delete all (keep 1 most recent manual)": per game, the newest manual backup stays, everything else of that game goes
    DeleteAll          // "Delete all"
};

struct BulkPlan {
    std::vector<BackupRef> remove;  // what would be deleted
    size_t n_automatic = 0, n_manual = 0;
    uint64_t bytes_automatic = 0, bytes_manual = 0;
    size_t kept_manual = 0;         // KeepNewestManual: how many backups stay (newest manual of each game)
    size_t bytes() const { return static_cast<size_t>(bytes_automatic + bytes_manual); }
};
// scope_title_id: "" = every game (including title folders the project does not list); else only that game's backups.
// "Game" for KeepNewestManual is the backup's title folder (BackupRef::title_id; one group in a single-title project).
BulkPlan plan_backup_bulk(const std::vector<BackupRef>& all, const std::string& scope_title_id, BulkAction action);

struct DeleteSummary {
    size_t deleted = 0, failed = 0;
    uint64_t freed = 0;
    std::vector<std::string> errors;  // one short line per failure
    std::string text() const;         // "Deleted 5 files (320 KB freed)" (+ ", 1 could not be deleted: ...")
};
// True for "backups/.../<app id prefix>_backup_....zip": no "..", no backslash, no absolute path, starts with "backups/".
bool is_deletable_backup_rel(const std::string& rel, const std::string& app_prefix);  // app_prefix = project::prefixed("_backup_")
bool delete_backup(const SdAccess& sd, const std::string& app_dir, const std::string& rel, const std::string& app_prefix, std::string& err);
DeleteSummary delete_backups(const SdAccess& sd, const std::string& app_dir, const std::string& app_prefix, const std::vector<BackupRef>& list);
// Does the backup zip exist on the SD card? (rel = "backups/<title id>/<user>/x.zip", relative to the app folder)
bool backup_exists(const SdAccess& sd, const std::string& app_dir, const std::string& rel);
// What Undo / Restore say when the backup a history record needs is gone.
const char* undo_missing_backup_text();

// ---- history ----
struct HistoryFileRef {
    std::string name;       // "20261127-111856_edit_slot01.txt"
    bool parsed = false;    // false: unreadable file (belongs to no game)
    HistoryRecord rec;
};
// "YYYYMMDD-HHMMSS_<action>_<slot>.txt": the only file names the history deletion touches.
bool is_history_file_name(const std::string& name);
// Every record file under <app folder>/history/, newest first.
std::vector<HistoryFileRef> list_history_files(const SdAccess& sd, const std::string& app_dir);
// A restore record whose restored backup is a manual one: action "restore", result "OK", and the backup file name in `source`
// (Model::restore / restore_as_new_slot store it there) contains "manual".
bool is_manual_restore_record(const HistoryRecord& r);

struct HistoryClearPlan {
    std::vector<std::string> remove;  // file names to delete
    size_t kept = 0;                  // records that stay (keep-manual: the newest manual restore record of each game)
    // keep_manual only: game folders (title ids; "" in a single-title project) in scope that have records to delete and no
    // manual restore record to keep: nothing of their history will be left (the UI warns before going on).
    std::vector<std::string> games_left_empty;
    bool nothing_left_at_all = false;  // every record in scope goes
};
// scope_title_id: "" = every game. multi_title: the game of a record is record_title_id(); a single-title project has one game "".
// Unreadable record files belong to no game: they are only touched with scope "" (every game).
HistoryClearPlan plan_history_clear(const std::vector<HistoryFileRef>& all, const std::string& scope_title_id, bool multi_title, bool keep_manual);
bool delete_history_files(const SdAccess& sd, const std::string& app_dir, const std::vector<std::string>& names, DeleteSummary& out);

// ---- texts (pure, so they are tested) ----
std::string kb_text(uint64_t bytes);                    // "320 KB"
const char* bulk_action_label(BulkAction a);            // "Delete all (except manual)", ...
std::string bulk_confirm_text(const BulkPlan& p, BulkAction a, const std::string& scope_label, const std::string& user);
std::string bulk_nothing_text(BulkAction a, const std::string& scope_label);
std::string bulk_second_confirm_text(const std::string& scope_label);  // only for DeleteAll
std::string delete_backup_confirm_text(const std::string& pretty_name, const std::string& game, BackupKind kind, uint64_t size,
                                       size_t history_records_needing_it);
std::string history_clear_confirm_text(const HistoryClearPlan& p, bool keep_manual, const std::string& scope_label);
// The extra warning of "Clear history (keep manual)" when a game has no manual restore record to keep ("" = no warning needed).
// game_names: display names of plan.games_left_empty in the same order ("this game" for a single-title project).
std::string history_empty_warning_text(const HistoryClearPlan& p, const std::string& scope_label, bool scope_is_all,
                                       const std::vector<std::string>& game_names);

}  // namespace ffsm
