// SPDX-License-Identifier: MIT
// Application state shared by the screens: users, the saves of the selected user, backup and the modded zip.
#pragma once
#include <string>
#include <vector>

#include "config_file.hpp"
#include <functional>

#include "ffsm/apply.h"
#include "ffsm/changes.h"
#include "ffsm/history.h"
#include "ffsm/zip_read.h"
#include "ffsm/manage.h"
#include "ffsm/modded.h"
#include "ffsm/platform.h"
#include "ffsm/project.h"

class Model {
  public:
    static Model& get();

    // config.json: read at startup (and again on demand)
    void reload_config() { config_ = load_config_file(); }
    const LoadedConfig& config() const { return config_; }
    // Persists save_mode in config.json (created when missing; only that key changes) and reloads the config.
    // The previous file is kept as config.json.bak first. Refuses a config.json that is not valid JSON.
    bool set_save_mode(ffsm::SaveMode m, std::string& result);
    // Sets one key of config.json (raw JSON value), keeping config.json.bak; refuses an invalid file. Reloads the config.
    bool set_config_key(const std::string& key, const std::string& value, std::string& result);

    bool load_users(std::string& err);
    const std::vector<ffsm::platform::User>& users() const { return users_; }
    int current_user() const { return cur_; }
    void select_user(int i) { cur_ = i; }

    // Titles (games) of a multi-title project (project.conf TITLES). Platform mounts and backup folders follow the active one.
    int current_title() const { return ffsm::project::active_title_index(); }
    void select_title(int i) { ffsm::project::select_title(i); }

    // Opens the selected user's save, reads every file, closes it again (nothing stays mounted).
    bool reload(std::string& err);
    const std::vector<ffsm::SaveEntry>& entries() const { return entries_; }

    // The configured save mode (safe | override | append).
    ffsm::SaveMode effective_mode() const;

    // Direct change to the game's save (override and append; delete later): backup zip first, verification before and
    // after the commit, history record. On failure the game save is unchanged (or the message says what to restore).
    // action_name: what the history calls it; "" = edit/delete as usual, "undo" = removal of an appended slot from Mod history.
    bool apply_direct(ffsm::ApplyOp op, const ffsm::SaveEntry& src, const std::vector<uint8_t>& original,
                      const std::vector<uint8_t>& work, std::string& result, const std::string& action_name = "");

    // The Saves tab registers here to be refreshed after the game's save changed.
    void set_saves_listener(std::function<void()> f) { saves_listener_ = std::move(f); }
    void notify_saves_changed() { if (saves_listener_) saves_listener_(); }
    // The Restore tab registers here to refresh its backup list (a restore writes a new backup first).
    void set_backups_listener(std::function<void()> f) { backups_listener_ = std::move(f); }
    void notify_backups_changed() { if (backups_listener_) backups_listener_(); }
    // The Mod history tab registers here to rebuild its list after an undo/restore added a record.
    void set_history_listener(std::function<void()> f) { history_listener_ = std::move(f); }
    void notify_history_changed() { if (history_listener_) history_listener_(); }

    // Restore: backups made by this app (zips under <app folder>/backups/<user>/), newest first.
    struct BackupInfo {
        std::string rel;    // "backups/<title id>/<user>/<app id>_backup_20261127-111856_manual.zip"
        std::string name;   // the file name
        size_t size = 0;
        int title_index = -1;     // multi-title projects: index in project::titles() (-1 = a game this app does not list / single title)
        std::string title_id;     // the backup's title folder
        std::string title_name;   // short name of the title ("FF II"), "" for a single-title project; the folder id when unlisted
    };
    std::vector<BackupInfo> list_backups() const;
    // The selected user's backups as the core lists them (for the bulk plans of the Restore tab).
    std::vector<ffsm::BackupRef> backup_refs() const;
    bool backup_exists(const std::string& rel) const;                       // is the zip still on the SD card?
    bool delete_backup(const std::string& rel, std::string& err);           // one backup (restricted to this app's backup zips)
    ffsm::DeleteSummary delete_backups(const std::vector<ffsm::BackupRef>& list);  // bulk; notifies the Restore tab
    // Mod history records (all games), newest first; clear = delete the planned record files; notifies the Mod history tab.
    std::vector<ffsm::HistoryFileRef> history_files() const;
    ffsm::DeleteSummary delete_history(const std::vector<std::string>& names);
    bool read_backup(const std::string& rel, ffsm::ZipFiles& files, std::string& err) const;  // read + verify every checksum
    // Restores `only` (or every file when empty) from the backup into the game's save, after a backup of the current
    // state. Same safety sequence as the other direct writes. The Saves list reloads afterwards.
    bool restore(const std::string& rel, const std::vector<std::string>& only, std::string& result);
    // Same, but the backed-up slot file goes to the NEXT FREE slot number (highest + 1) instead of replacing the file
    // of the same name: both versions end up in the game. Only for slot files.
    bool restore_as_new_slot(const std::string& rel, const std::string& name, std::string& result);

    bool backup(std::string& result);  // zip of the whole save under backups/<user>/ (restorable)  // verified copy of the whole save under <app folder>/backups/
    // Writes <app folder>/modded/<app id>_modded_<time>.zip: every file + the edited copy as the next free slot, and a
    // history record (also for failures). `original` is the save as it was loaded: the history shows original > new.
    bool write_modded(const ffsm::SaveEntry& src, const std::vector<uint8_t>& original, const std::vector<uint8_t>& work,
                      std::string& result, ffsm::ModdedChoice choice = ffsm::ModdedChoice::NewSlot);

  private:
    // Multi-title: makes the title named in a backup path ("backups/<title id>/...") the active one before a restore. False (with
    // `why`) when the backup is for a game this project does not list.
    bool select_title_of_backup(const std::string& rel, std::string& why);
    std::string backup_dir() const;         // "backups/<title id>/<user>" (relative to the app folder)
    std::string legacy_backup_dir() const;  // "backups/<user>": where earlier builds put them; still listed
    // Shared by override/append/delete/restore: open the save, run `engine`, close WITHOUT committing on failure, then
    // re-open and run `final_check` on what is really in the save. Writes the history record in every case.
    using EngineFn = std::function<ffsm::ApplyResult(ffsm::SaveIo&, const std::string& backup_rel, uint16_t dd, uint16_t dt)>;
    using FinalFn = std::function<std::string(const ffsm::ApplyResult&, const ffsm::FileList& now)>;
    bool run_direct(ffsm::HistoryRecord rec, const std::string& history_slot, const std::string& backup_tag, const EngineFn& engine,
                    const FinalFn& final_check, const std::function<std::string(const ffsm::ApplyResult&)>& ok_text,
                    const std::function<std::string(const ffsm::ApplyResult&)>& target_text, std::string& result);
    ffsm::HistoryRecord base_record(const ffsm::SaveEntry& src, const std::vector<uint8_t>& original, const std::vector<uint8_t>& work) const;
    std::function<void()> saves_listener_;
    std::function<void()> backups_listener_;
    std::function<void()> history_listener_;
    std::vector<ffsm::platform::User> users_;
    int cur_ = 0;
    LoadedConfig config_;
    std::vector<ffsm::SaveEntry> entries_;
};

