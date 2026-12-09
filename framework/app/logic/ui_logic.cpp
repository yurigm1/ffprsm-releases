// SPDX-License-Identifier: MIT
#include "ui_logic.hpp"
#include "ffsm/project.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>

#include "ffsm/game.h"
#include "ffsm/platform.h"

using namespace ffsm;

namespace uilogic {

namespace {
bool ends_with(const std::string& s, const char* suf) {
    size_t n = std::strlen(suf);
    return s.size() >= n && s.compare(s.size() - n, n, suf) == 0;
}
}  // namespace

int effective_columns(size_t count, int per_line) { return count < 8 ? 1 : per_line; }

int number_digits(uint32_t max) {
    int d = 1;
    while (max >= 10) { max /= 10; ++d; }
    return d;
}

// ---- saves / detail ----

std::string save_mode_change_text(SaveMode from, SaveMode to) {
    std::string why = to == SaveMode::Safe
        ? "Edits will be written as a .zip in " + project::sd_app_dir() + "modded/ for you to import with JKSV. The game is not touched."
        : to == SaveMode::Override
        ? "Edits will replace the selected save inside the game, after a backup .zip of all saves. The game must be closed."
        : "Edits will be added as " + game::append_policy_text() + " inside the game, after a backup .zip of all saves. The original slot stays. The game must be closed.";
    return std::string("Change the save mode from ") + save_mode_name(from) + " to " + save_mode_name(to) + "?\n\n" + why +
           "\n\nThis updates " + project::sd_app_dir() + "config.json.";
}

std::string slot_title(const SaveEntry& e) { return slot_label(e.info, e.name); }

std::string write_label(SaveMode mode, const std::string& label) {
    return mode == SaveMode::Override ? "Overwrite " + label + " in the game"
         : mode == SaveMode::Append   ? std::string("Add as a new slot in the game")
                                      : std::string("Write modded save (zip)");
}

std::string direct_write_confirm(SaveMode mode, const SaveEntry& src, const std::string& pending, size_t total,
                                 const std::vector<SaveEntry>& entries, const Bytes& work) {
    const std::string what = slot_title(src);
    std::string text;
    if (mode == SaveMode::Override) {
        text = "Overwrite " + what + " in the game's save data?\n\n";
    } else {
        const NewSlotPreview p = preview_new_slot(entries, src, work);
        text = "Add the edited " + what + " as a NEW slot (" + (p.name.empty() ? "no free slot" : p.label) + ") in the game's save data? " +
               what + " itself stays as it is.\n\n";
    }
    text += "Changes: " + pending + "  (" + std::to_string(total) + " in total; the full list is under Pending changes)\n";
    text += "\nA backup .zip of all saves is written first. The game must be closed.";
    return text;
}

ModdedPrompt modded_prompt(const SaveEntry& src, const std::string& pending, size_t total, const std::vector<SaveEntry>& entries,
                           const Bytes& work) {
    ModdedPrompt m;
    const std::string what = slot_title(src);
    const NewSlotPreview p = preview_new_slot(entries, src, work);
    m.can_add = !p.name.empty();
    m.add_button = "Add as new slot (" + (m.can_add ? p.label : std::string("none free")) + ")";
    m.replace_button = "Replace " + what + " in the zip";
    m.text = "How should the edited " + what + " go into the modded zip?\n\n";
    m.text += m.can_add ? "Add as new slot: the zip holds all your saves plus the edited copy as " + p.label + "; " + what + " stays as it is.\n"
                        : "No new slot is possible: " + p.error + "\n";
    m.text += "Replace: the zip holds all your saves with the edited copy in place of " + what + "; nothing else changes.\n\n";
    m.text += "Changes: " + pending + "  (" + std::to_string(total) + " in total; the full list is under Pending changes)\n";
    m.text += "\nThe game is not touched: import the zip with JKSV afterwards.";
    return m;
}

std::string delete_confirm(const SaveEntry& v) {
    const std::string what = slot_title(v) + (v.info.brief.empty() ? std::string() : " (" + v.info.brief + ")");
    return "Delete " + what + " from the game's save data?\n\nThe game cannot bring it back. A backup .zip of all saves "
           "is written first (restore it with JKSV). The game must be closed.";
}

bool is_last_save(const SaveEntry& victim, const std::vector<SaveEntry>& entries) {
    int same = 0;
    for (const auto& e : entries) same += e.info.is_slot && e.info.group == victim.info.group;  // same kind of slot
    return same <= 1;
}

// ---- restore / history ----

std::string pretty_backup_name(const std::string& n, const std::string& game) {
    const std::string plain = pretty_backup_name(n);
    if (game.empty() || plain == n || plain.size() < 21) return plain;
    return plain.substr(0, 19) + "  " + game + plain.substr(19);  // "YYYY-MM-DD HH:MM:SS" + "  tag"
}

int record_title_index(const ffsm::HistoryRecord& r) {
    const std::string id = record_title_id(r);
    return id.empty() ? -1 : project::title_index_for_id(id);
}

std::string record_game_label(const ffsm::HistoryRecord& r) {
    if (!project::multi_title()) return "";
    const int i = record_title_index(r);
    if (i >= 0) return project::titles()[static_cast<size_t>(i)].short_name;
    return r.title;  // not listed any more (or none): the name written in the record
}

std::string pretty_backup_name(const std::string& n) {
    const std::string pre = project::prefixed("_backup_");
    if (n.compare(0, pre.size(), pre) != 0 || n.size() < pre.size() + 16) return n;
    std::string d = n.substr(pre.size(), 15);  // YYYYMMDD-HHMMSS
    std::string tag = n.substr(pre.size() + 16);
    if (ends_with(tag, ".zip")) tag.resize(tag.size() - 4);
    return d.substr(0, 4) + "-" + d.substr(4, 2) + "-" + d.substr(6, 2) + " " + d.substr(9, 2) + ":" + d.substr(11, 2) + ":" +
           d.substr(13, 2) + "  " + tag;
}

std::string describe_file(const std::string& name, const Bytes& data) {
    SaveInfo si = game::inspect(name, data);
    if (!si.is_slot) return game::is_save_file_name(name) ? "settings file" : "other file";
    if (!si.valid) return "slot, NOT VALID (" + si.reason + ")";
    return si.brief.empty() ? "slot" : si.brief;
}

RestoreConfirm restore_confirm(const std::vector<std::string>& only, const std::string& question,
                               const std::vector<std::string>& overwrites) {
    RestoreConfirm r;
    if (overwrites.size() == 1)
        r.text = "WARNING: a different " + overwrites[0] + " exists in the game now and will be OVERWRITTEN (a backup of it is kept).\n\n";
    else if (overwrites.size() > 1)
        r.text = "WARNING: " + std::to_string(overwrites.size()) +
                 " files that exist in the game now will be OVERWRITTEN (a backup of them is kept).\n\n";
    r.text += question + "\n\nA backup of the current saves is written first. The game must be closed.";
    r.new_slot_option = overwrites.size() == 1 && only.size() == 1 && game::is_slot_name(only[0]);
    r.button = overwrites.empty() ? "Restore" : "Overwrite";
    return r;
}

std::string first_word(const std::string& s) { return s.substr(0, s.find(' ')); }

HistKind history_kind(const HistoryRecord& r) {
    // restores and undos only document what happened: no undo entry of their own
    if (r.action == "delete") return HistKind::Delete;
    if (r.action == "edit") return r.mode == "override" ? HistKind::Override : r.mode == "append" ? HistKind::Append : HistKind::None;
    return HistKind::None;
}

std::vector<std::string> history_files(const HistoryRecord& r, HistKind k) {
    if (!r.files.empty()) return r.files;
    std::vector<std::string> out;  // older records: worked out from the text
    if (k == HistKind::Override || k == HistKind::Delete) out.push_back(first_word(r.source));
    else if (k == HistKind::Append) out.push_back(first_word(r.target));
    return out;
}

std::vector<HistoryRow> load_history(size_t max_rows) {
    static const std::string kDir = project::app_dir() + "/history";
    auto sd = platform::sd_access();
    std::vector<std::string> names, files;
    if (sd.list) sd.list(kDir, names);
    for (const auto& n : names)
        if (ends_with(n, ".txt")) files.push_back(n);
    std::sort(files.begin(), files.end(), std::greater<std::string>());  // names start with the date: newest first
    if (files.size() > max_rows) files.resize(max_rows);
    std::vector<HistoryRow> rows;
    for (const auto& f : files) {
        HistoryRow row;
        row.file = f;
        std::vector<uint8_t> data;
        row.ok = sd.read && sd.read(std::string(kDir) + "/" + f, data) && parse_history(std::string(data.begin(), data.end()), row.rec);
        if (!row.ok) {
            row.label = f;
            row.detail = "unreadable";
        } else {
            const std::string game = record_game_label(row.rec);
            row.label = row.rec.date_utc.substr(0, 16) + "  " + (game.empty() ? std::string() : game + "  ") + record_source_label(row.rec);
            std::string res = row.rec.result.compare(0, 6, "FAILED") == 0 ? "FAILED" : row.rec.result;
            row.detail = first_word(row.rec.mode) + " | " + res + " | " + std::to_string(row.rec.changes.size()) +
                         (row.rec.changes.size() == 1 ? " change" : " changes");
        }
        rows.push_back(std::move(row));
    }
    return rows;
}

}  // namespace uilogic
