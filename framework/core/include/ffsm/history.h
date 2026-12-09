// SPDX-License-Identifier: MIT
// Mod history: one small text file per edit under <app folder>/history/, listed by the "Mod history" tab.
#pragma once
#include <string>
#include <vector>

#include "ffsm/diag.h"

namespace ffsm {

struct HistoryRecord {
    std::string date_utc;    // "2026-11-26 19:00:00 UTC" ("unavailable" when the clock service failed)
    std::string date_local;  // console clock
    std::string app;         // app version
    std::string user;        // console user nickname
    std::string title_id;    // multi-title projects only (project.conf TITLES): the game this record is about, "" otherwise
    std::string title;       // its name when written ("FINAL FANTASY II")
    std::string action;      // "edit"
    std::string mode;        // save mode used: "safe", later "override" / "append"
    std::string source;      // "<slot file> (<short description from the game>)"
    std::string source_label;  // what the user sees for the source slot ("Slot 1"); "" in records of builds before 1.9.0 (use the file name)
    std::string target;      // what was produced: "modded/<app id>_modded_....zip (new slot <file>)"
    std::string backup;      // backup zip written first, "-" when none
    std::string result;      // "OK" or "FAILED: <reason>"
    std::vector<std::string> changes;  // "Gil: 6.589 > 9.999.999", "Item (Potion): 45 > 98"
    std::vector<std::string> file_labels;  // labels of `files`, same order ("" / shorter in records before 1.9.0)
    std::vector<std::string> files;    // save files this record touched ("slot01"; append: the new slot; restore: every file written). May be empty in old records.
};

// The label of files[i] (file_labels[i], else the file name).
std::string record_file_label(const HistoryRecord& r, size_t i);
// The label of the source slot (source_label, else the first word of `source`, which is its file name).
std::string record_source_label(const HistoryRecord& r);
// "<label> (<description>)" for a record's source: the file name in `source` is replaced by the label.
std::string record_source_text(const HistoryRecord& r);

std::string format_history(const HistoryRecord& r);
bool parse_history(const std::string& text, HistoryRecord& out);  // tolerant: unknown keys are ignored

// The title a record is about: its title_id, else the title folder of its backup path ("backups/<title id>/<user>/..."), else "".
// Records written before template 1.8.0 have no title_id, but their backup path names the game.
std::string record_title_id(const HistoryRecord& r);
// "0100AA001415E000" from "backups/0100AA001415E000/<user>/x.zip" (16 hex digits as the first folder after "backups/"), else "".
std::string title_id_from_backup_rel(const std::string& rel);

// A backup zip found on the SD card.
struct BackupRef {
    std::string rel;       // relative to the app folder: "backups/<title id>/<user>/<file>.zip"
    std::string name;      // the file name
    size_t size = 0;
    int title_index = -1;  // index in project::titles(); -1 = a title folder this project does not list
    std::string title_id;  // the title folder ("" for the legacy backups/<user>/ folder of a single-title project)
};
// Backups of one user (safe_user = safe_path_component(nickname)), newest first (names start with the date).
// Single-title project: backups/<TITLE_ID>/<user>/ and the legacy backups/<user>/. Multi-title project: backups/<title id>/<user>/
// for EVERY title folder found (unlisted ids are returned with title_index -1; the legacy folder is not listed: it does not say
// which game a backup is from). app_dir = project::app_dir().
std::vector<BackupRef> find_backups(const SdAccess& sd, const std::string& app_dir, const std::string& safe_user);

// "YYYYMMDD-HHMMSS_<action>_<slot>.txt" (names sort chronologically).
std::string history_file_name(int y, int mo, int d, int h, int mi, int s, const std::string& action, const std::string& slot);

// Reduces text to characters that are safe in a FAT file name (letters, digits, . _ - and space become themselves).
std::string safe_path_component(const std::string& s);

}  // namespace ffsm
