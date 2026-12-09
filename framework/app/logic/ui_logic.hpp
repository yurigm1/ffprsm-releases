// SPDX-License-Identifier: MIT
// Toolkit-independent UI decisions: pending text, confirm texts, history/restore helpers. Used by the Dear ImGui UI
// (ui_imgui/); no UI toolkit is included here.
#pragma once
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "ffsm/changes.h"
#include "ffsm/config.h"
#include "ffsm/history.h"
#include "ffsm/modded.h"
#include "ffsm/game.h"
#include "ffsm/zip_read.h"

namespace uilogic {

using Bytes = std::vector<uint8_t>;

// ---- layout ----
int effective_columns(size_t count, int per_line);  // fewer than 8 entries: one per line (framework/docs/UI_STANDARDS.md)
int number_digits(uint32_t max);                    // input length for a number: the digits of its maximum

// ---- pending changes ----
using ffsm::pending_summary;  // "none" | "Gil, 2 characters, 37 items" (ffsm/changes.h)

// ---- saves tab / detail texts ----
std::string save_mode_change_text(ffsm::SaveMode from, ffsm::SaveMode to);
std::string write_label(ffsm::SaveMode mode, const std::string& slot_label);  // "Overwrite Slot 1 in the game"
// `work`: the edited copy (the new slot's label is worked out from it: finalize + the game's retarget hook + inspect).
std::string direct_write_confirm(ffsm::SaveMode mode, const ffsm::SaveEntry& src, const std::string& pending, size_t total,
                                 const std::vector<ffsm::SaveEntry>& entries, const Bytes& work);
// Safe mode: the prompt before the zip is written (Add as new slot / Replace in the zip / Cancel).
struct ModdedPrompt {
    std::string text;
    bool can_add = false;       // a free slot exists
    std::string add_button;     // "Add as new slot (Slot 3)"
    std::string replace_button; // "Replace Slot 1 in the zip"
};
ModdedPrompt modded_prompt(const ffsm::SaveEntry& src, const std::string& pending, size_t total,
                           const std::vector<ffsm::SaveEntry>& entries, const Bytes& work);
std::string delete_confirm(const ffsm::SaveEntry& victim);
bool is_last_save(const ffsm::SaveEntry& victim, const std::vector<ffsm::SaveEntry>& entries);

// ---- restore / history ----
std::string pretty_backup_name(const std::string& file);  // "2026-11-27 11:18:56  before-override"
// Multi-title projects: the game goes between the date and the tag, "2026-11-27 11:18:56  FF II  before-override" (game "" = none).
std::string pretty_backup_name(const std::string& file, const std::string& game);
// The game a record is about, as the lists show it (short name; "" for a single-title project or a record that names none).
std::string record_game_label(const ffsm::HistoryRecord& r);
// Index in project::titles() of the game a record is about (title_id, else the title folder of its backup path), -1 when unknown.
int record_title_index(const ffsm::HistoryRecord& r);
std::string slot_title(const ffsm::SaveEntry& e);  // "Slot 1" (the label), the file name only when there is no label
std::string describe_file(const std::string& name, const Bytes& data);  // the game's SaveInfo::brief, "settings file" or "other file"
struct RestoreConfirm {
    std::string text;
    bool new_slot_option = false;  // 3 choices: As new slot / Overwrite / Cancel (B)
    std::string button;            // "Restore" or "Overwrite" (when there is no new-slot option)
};
// `overwrites`: the LABELS of the files that exist in the game now and would be replaced (shown to the user); `only`: file names.
RestoreConfirm restore_confirm(const std::vector<std::string>& only, const std::string& question,
                               const std::vector<std::string>& overwrites);

enum class HistKind { None, Override, Append, Delete };
HistKind history_kind(const ffsm::HistoryRecord& r);
std::vector<std::string> history_files(const ffsm::HistoryRecord& r, HistKind k);
std::string first_word(const std::string& s);

struct HistoryRow {
    std::string file;
    bool ok = false;
    ffsm::HistoryRecord rec;
    std::string label, detail;
};
std::vector<HistoryRow> load_history(size_t max_rows = 200);  // newest first

}  // namespace uilogic
