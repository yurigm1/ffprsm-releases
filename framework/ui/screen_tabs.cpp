// SPDX-License-Identifier: MIT
// Root tabs: Saves, Notice (applet mode), Mod history, Restore, Diagnostics, About, Quit (framework/docs/UI_STANDARDS.md).
#include <algorithm>
#include <atomic>
#include "ffsm/project.h"
#include <mutex>
#include <thread>

#include <pthread.h>

#include <functional>

#include "diag_upload.hpp"
#include "ffsm/github.h"
#include "ffsm/relay.h"
#include "ffsm/platform.h"
#include "logic/ui_logic.hpp"
#include "model.hpp"
#include "screens.hpp"
#include "widgets.hpp"

using namespace ffsm;

namespace {

std::atomic<int> g_jobs{0};  // running run_worker workers (App::request_quit waits for 0)

// ---------------- Saves ----------------
class SavesTab : public Screen {
  public:
    explicit SavesTab(int title_index) : title_index_(title_index) {
        if (title_index_ >= 0) Model::get().select_title(title_index_);  // this tab's game, before anything is read
        users_ok_ = Model::get().load_users(users_err_);
        if (users_ok_) reload();
        Model::get().set_saves_listener([this]() { stale_ = true; });  // refreshed after the game's save changed
    }
    ~SavesTab() override { Model::get().set_saves_listener(nullptr); }
    std::string title() const override {
        return title_index_ >= 0 ? project::titles()[static_cast<size_t>(title_index_)].short_name + " SAVES" : "Saves";
    }

    void draw(App& app) override {
        if (title_index_ >= 0 && Model::get().current_title() != title_index_) {  // something else changed the active game
            Model::get().select_title(title_index_);
            stale_ = true;
        }
        if (stale_) { stale_ = false; reload(); }
        Model& m = Model::get();
        const SaveMode cur = m.config().cfg.save_mode;
        if (ui::row("mode", "Save mode", save_mode_name(cur))) pick_mode(app, cur);

        if (!users_ok_) {
            ui::text(users_err_, ui::col::kWarning);
        } else if (m.users().size() > 1) {
            if (ui::row("user", "User", m.users()[m.current_user()].nickname)) pick_user(app);
        } else if (!m.users().empty()) {
            ui::info_row("User", m.users()[m.current_user()].nickname);
        }
        if (!users_ok_) return;
        if (project::multi_title()) ui::info_row("Game", project::active_title_name());  // read-only: the tab decides the game

        if (!reload_ok_) {
            ui::header("Saves");
            ui::text(reload_err_);
            ui::text("Pick another user above, or press Try again.", ui::col::kTextDim, ui::kFontSmall);
            if (ui::row("retry", "Try again", "")) reload();
            return;
        }
        if (ui::row("backup", "Back up all saves", "verified copy on the SD card")) {
            app.busy("Backing up all saves...", [this]() {
                std::string result;
                Model::get().backup(result);
                status_ = result;
            });
        }
        if (!status_.empty()) ui::text(status_, ui::col::kTextDim, ui::kFontSmall);

        // slots, one section per group (entries are sorted slots first, by group, then by slot number: modded.cpp)
        const auto& entries = m.entries();
        int section = -1;
        for (size_t i = 0; i < entries.size(); ++i) {
            const auto& e = entries[i];
            if (!e.info.is_slot) continue;
            if (e.info.group != section) {
                section = e.info.group;
                ui::header(e.info.section.empty() ? project::active_title_name() : e.info.section);
            }
            ImGui::PushID(static_cast<int>(i));
            const std::string detail = (e.info.summary.empty() ? std::string() : e.info.summary + "  |  ") + (e.info.valid ? "OK" : "INVALID");
            if (ui::row("slot", e.info.label.empty() ? e.name : e.info.label, detail)) push_save_detail(app, e);
            ImGui::PopID();
        }
        bool other = false;
        for (size_t i = 0; i < entries.size(); ++i) {
            const auto& e = entries[i];
            if (e.info.is_slot) continue;
            if (!other) { ui::header("Other files (not save slots)"); other = true; }
            ImGui::PushID(static_cast<int>(i) + 10000);
            ui::row("other", slot_label(e.info, e.name), std::to_string(e.data.size()) + " bytes");  // focusable, no action
            ImGui::PopID();
        }
        if (entries.empty()) ui::text("No save files found for this user.");
    }

  private:
    void reload() {
        reload_err_.clear();
        reload_ok_ = Model::get().reload(reload_err_);
    }
    void pick_mode(App& app, SaveMode cur) {
        std::vector<PickOption> opts = {{"safe", 0}, {"override", 1}, {"append", 2}};
        push_picker(app, "Save mode", opts, static_cast<uint32_t>(cur), [&app, cur](uint32_t v) {
            const auto to = static_cast<SaveMode>(v);
            if (to == cur) return true;  // same option again: nothing to ask or write
            // the picker closes first, then the confirmation (non-cancelable: only the buttons decide)
            app.confirm(uilogic::save_mode_change_text(cur, to), "Change", [&app, to]() {
                std::string result;
                if (!Model::get().set_save_mode(to, result)) app.message("Could not change the save mode:\n" + result);
            });
            return true;
        });
    }
    void pick_user(App& app) {
        std::vector<PickOption> opts;
        const auto& us = Model::get().users();
        for (size_t i = 0; i < us.size(); ++i) opts.push_back({us[i].nickname, static_cast<uint32_t>(i)});
        push_picker(app, "User", opts, static_cast<uint32_t>(Model::get().current_user()), [this](uint32_t v) {
            if (static_cast<int>(v) == Model::get().current_user()) return true;
            Model::get().select_user(static_cast<int>(v));
            status_.clear();
            stale_ = true;
            return true;
        });
    }
    int title_index_ = -1;
    bool users_ok_ = false, reload_ok_ = false, stale_ = false;
    std::string users_err_, reload_err_, status_;
};

// ---------------- Notice (applet mode) ----------------
class NoticeTab : public Screen {
  public:
    std::string title() const override { return "Notice"; }
    void draw(App&) override {
        ui::header("Started in applet mode");
        ui::text("Saves, Mods and Restore are disabled: this app is meant to run over the game.");
        ui::spacer(6);
        ui::text(std::string("Close it, then hold R while launching ") + project::kGameName +
                 " from the game icon, and open the homebrew menu from there (title override).");
        ui::spacer(6);
        ui::text("Diagnostics and About still work.", ui::col::kTextDim, ui::kFontSmall);
    }
};

// ---------------- About ----------------
class AboutTab : public Screen {
  public:
    std::string title() const override { return "About"; }
    void draw(App&) override {
        const LoadedConfig& lc = Model::get().config();
        ui::header("About");
        ui::text(project::kIsHub ? std::string(project::kAppName) : std::string(project::kAppName) + " (" + project::kGameName + ")", ui::col::kText, 22);
        ui::text(std::string("Version ") + platform::app_version() + "  (Dear ImGui UI " + ImGui::GetVersion() + ")", ui::col::kTextDim,
                 ui::kFontSmall);
        ui::header("GitHub");
        if (project::kReleasesRepo[0])
            ui::text("Releases: https://github.com/" + std::string(project::kReleasesRepo), ui::col::kText, ui::kFontSmall);
        if (project::kIsHub) {
            ui::text("All FFSM apps are listed in the Apps tab; each app uses its public releases repo for downloads.", ui::col::kTextDim, ui::kFontSmall);
        } else {
            ui::text("FFSM Hub: https://github.com/" + std::string(project::kHubRepo), ui::col::kText, ui::kFontSmall);
        }
        if (project::kIsHub) {
            ui::text("Unofficial fan project. Not affiliated with or endorsed by Square Enix or Nintendo.", ui::col::kTextDim, ui::kFontSmall);
            ui::text("Data folder: " + project::sd_app_dir(), ui::col::kTextDim, ui::kFontSmall);
            return;
        }
        ui::text("Unofficial fan project. Edits are saved as described below; backups are always kept.", ui::col::kTextDim, ui::kFontSmall);
        ui::header("Save mode");
        const std::string source = lc.state == ConfigState::Missing     ? "default: no config.json found"
                                   : lc.state == ConfigState::Malformed ? "default: config.json could not be read"
                                   : lc.cfg.save_mode_set               ? "from config.json"
                                   : !lc.cfg.warnings.empty()           ? "default: the save_mode in config.json is not valid"
                                                                        : "default: config.json has no save_mode";
        ui::text(std::string("Current: ") + save_mode_name(lc.cfg.save_mode) + "  (" + source + ")");
        for (const auto& w : lc.cfg.warnings) ui::text("Warning: " + w, ui::col::kWarning, ui::kFontSmall);
        if (lc.state == ConfigState::Malformed) ui::text("config.json problem: " + lc.note, ui::col::kWarning, ui::kFontSmall);
        ui::text("- safe: writes a .zip to " + project::sd_app_dir() + "modded/ for you to import with JKSV. The game is not touched.",
                 ui::col::kTextDim, ui::kFontSmall);
        ui::text("- override: replaces the selected save inside the game (the game must be closed). A backup .zip of all saves is "
                 "written first.", ui::col::kTextDim, ui::kFontSmall);
        ui::text("- append: adds the edit as " + game::append_policy_text() + " inside the game; the original stays. The game "
                 "must be closed. A backup .zip of all saves is written first.", ui::col::kTextDim, ui::kFontSmall);
        ui::text("Change it on the Saves tab (Save mode), or in " + project::sd_app_dir() + "config.json:  { \"save_mode\": \"safe\" }.", ui::col::kTextDim, ui::kFontSmall);
        if (lc.state == ConfigState::Missing) {
            ui::spacer(6);
            if (ui::row("create", "Create config.json (safe)", "at " + project::sd_app_dir())) {
                std::string err;
                status_ = create_default_config(err) ? "Created " + project::sd_app_dir() + "config.json. Edit it and restart the app to apply changes."
                                                     : "Could not create it: " + err;
            }
            if (!status_.empty()) ui::text(status_, ui::col::kTextDim, ui::kFontSmall);
        }
    }

  private:
    std::string status_;
};

// ---------------- Mod history ----------------
const SaveEntry* current_file(const std::string& name) {
    for (const auto& e : Model::get().entries())
        if (e.name == name) return &e;
    return nullptr;
}

// The "RESTORE THIS" row (or why there is none). Reloads the save and reads the backup (call it from App::busy).
SummaryRow undo_row(App& app, const HistoryRecord& r) {
    using uilogic::HistKind;
    const HistKind k = uilogic::history_kind(r);
    if (k == HistKind::None || r.result != "OK") return {};  // safe-mode zips and failed attempts changed nothing
    auto names = uilogic::history_files(r, k);
    if (names.empty()) return {"Cannot undo this", "this record does not say which slot it changed"};
    // what the user sees for each file: the label of the file in the game now, else the label stored in the record
    auto label_of = [&r](const std::string& n) {
        if (const SaveEntry* cur = current_file(n)) return slot_label(cur->info, cur->name);
        for (size_t i = 0; i < r.files.size(); ++i) if (r.files[i] == n) return record_file_label(r, i);
        return n;
    };
    if (project::multi_title()) {  // act on THIS record's game, never on whichever game was active
        const int ti = uilogic::record_title_index(r);
        if (ti < 0) return {"Cannot undo this", "this record's game is not listed by this app"};
        Model::get().select_title(ti);
    }
    std::string reload_err;
    Model::get().reload(reload_err);  // current state of the game
    if (k == HistKind::Append) {
        const SaveEntry* cur = current_file(names[0]);
        if (!cur) return {"Cannot undo this", label_of(names[0]) + " is not in the game any more"};
        SaveEntry victim = *cur;
        return {"RESTORE THIS: undo the append", "delete the added slot " + slot_label(victim.info, victim.name), false, [victim, &app]() {
                    app.confirm("Undo this append: delete " + slot_label(victim.info, victim.name) + " (" + uilogic::describe_file(victim.name, victim.data) +
                                    ") from the game's save data?\n\nThe slot it was copied from is not touched. A backup of the current "
                                    "saves is written first. The game must be closed.",
                                "Delete it", [victim, &app]() {
                                    app.busy("Deleting...", [victim, &app]() {
                                        std::string result;
                                        const bool ok = Model::get().apply_direct(ApplyOp::Delete, victim, victim.data, victim.data, result, "undo");
                                        app.dialog(result, {{"OK", [ok, &app]() {
                                                       if (!ok) return;
                                                       app.pop();
                                                       Model::get().notify_history_changed();
                                                       Model::get().notify_backups_changed();
                                                   }}},
                                                   false);
                                    });
                                });
                }};
    }
    if (r.backup.empty() || r.backup == "-") return {"Cannot undo this", "no backup was recorded"};
    if (!Model::get().backup_exists(r.backup)) return {"Cannot undo this", undo_missing_backup_text()};  // deleted from the Restore tab, or gone
    ZipFiles zip;
    std::string err;
    if (!Model::get().read_backup(r.backup, zip, err)) return {"Cannot undo this", "backup unavailable: " + err};
    std::vector<std::string> in_zip, overwrites;
    std::string question;
    for (const auto& n : names) {
        for (const auto& f : zip) {
            if (f.first != n) continue;
            in_zip.push_back(n);
            const SaveEntry* cur = current_file(n);
            if (cur && cur->data != f.second) overwrites.push_back(label_of(n));  // shown to the user: labels, not file names
            question += (question.empty() ? "" : "\n") + label_of(n) + " (" + uilogic::describe_file(n, f.second) + ")" +
                        (cur ? " replaces the current one (" + uilogic::describe_file(n, cur->data) + ")" : " is added back");
        }
    }
    if (in_zip.empty()) return {"Cannot undo this", "the backup no longer holds the files this record changed"};
    const std::string label = k == HistKind::Delete ? "RESTORE THIS: bring back the deleted slot" : "RESTORE THIS: undo the change";
    const std::string rel = r.backup;
    return {label, "from the backup made before it", false, [rel, in_zip, question, overwrites, &app]() {
                confirm_restore(app, rel, in_zip, "Restore from the backup made before this change?\n\n" + question, overwrites);
            }};
}

void show_record(App& app, const HistoryRecord& r) {
    app.busy("Reading the record...", [r, &app]() {
        std::vector<SummaryRow> rows;
        SummaryRow undo = undo_row(app, r);
        if (!undo.label.empty()) { rows.push_back(undo); rows.push_back({"Record", "", true}); }
        const std::string game = uilogic::record_game_label(r);
        if (!game.empty()) rows.push_back({"Game", r.title.empty() ? game : r.title});
        rows.push_back({"Result", r.result});
        rows.push_back({"Save mode", r.mode});
        rows.push_back({"Changes", "", true});
        for (const auto& c : r.changes) {  // "Gil: 1 > 2" -> label "Gil", value "1 > 2"
            size_t p = c.find(": ");
            rows.push_back(p == std::string::npos ? SummaryRow{c, ""} : SummaryRow{c.substr(0, p), c.substr(p + 2)});
        }
        if (r.changes.empty()) rows.push_back({"Changes", "none recorded"});
        rows.push_back({"Details", "", true});
        rows.push_back({"Source", record_source_text(r)});
        rows.push_back({"Target", r.target});
        rows.push_back({"Backup", r.backup.empty() ? "-" : r.backup});
        rows.push_back({"Date (UTC)", r.date_utc});
        rows.push_back({"Console clock", r.date_local});
        rows.push_back({"User", r.user});
        rows.push_back({"App version", r.app});
        push_summary(app, "Mod: " + record_source_label(r) + " - " + r.action, std::move(rows));
    });
}

// ---------------- Managing backups and history (Restore and Mod history tabs) ----------------
// Scope pickers: value 0 = every game, i + 1 = project::titles()[i]. A single-title project has no scope picker.
std::vector<PickOption> scope_options() {
    std::vector<PickOption> o;
    o.push_back({"All games", 0});
    const auto& ts = project::titles();
    for (size_t i = 0; i < ts.size(); ++i) o.push_back({ts[i].name, static_cast<uint32_t>(i + 1)});
    return o;
}
std::string scope_label(uint32_t v) {
    if (!project::multi_title()) return std::string(project::kGameName);
    if (v == 0) return "all games";
    return project::titles()[static_cast<size_t>(v - 1)].name;
}
std::string scope_id(uint32_t v) { return (project::multi_title() && v > 0) ? project::titles()[static_cast<size_t>(v - 1)].id : std::string(); }
// "FF II" for a title folder id (the folder id itself when the project does not list it, "this game" in a single-title project).
std::string game_display(const std::string& id) {
    if (!project::multi_title()) return "this game";
    const int i = id.empty() ? -1 : project::title_index_for_id(id);
    return i >= 0 ? project::titles()[static_cast<size_t>(i)].short_name : id;
}

class HistoryTab : public Screen {
  public:
    HistoryTab() {
        rows_ = uilogic::load_history();
        Model::get().set_history_listener([this]() { stale_ = true; });
    }
    ~HistoryTab() override { Model::get().set_history_listener(nullptr); }
    std::string title() const override { return "Mod history"; }
    void draw(App& app) override {
        if (stale_) { stale_ = false; rows_ = uilogic::load_history(); }
        if (!rows_.empty() && ui::row("manage", "Manage history", "clear old records (per game or all)")) manage_start(app);
        ui::header("Mod history");
        if (rows_.empty()) {
            ui::text("No mods recorded yet. Every edit written with the Write row of a save is listed here.", ui::col::kTextDim, ui::kFontSmall);
            return;
        }
        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(rows_.size()));
        while (clip.Step())
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                const auto& r = rows_[i];
                ImGui::PushID(i);
                ui::RowOpts o;
                o.two_line = true;
                if (ui::row("h", r.label, r.detail, o) && r.ok) show_record(app, r.rec);
                ImGui::PopID();
            }
    }

  private:
    // Manage history: scope (game or all) -> Clear history / Clear history (keep manual) -> confirmation (+ warning) -> delete.
    void manage_start(App& app) {
        if (!project::multi_title()) { manage_action(app, 0); return; }
        push_picker(app, "Manage history: which game?", scope_options(), 0, [&app, this](uint32_t v) {
            app.defer([this, &app, v]() { manage_action(app, v); });
            return true;
        });
    }
    void manage_action(App& app, uint32_t scope) {
        std::vector<PickOption> opts = {{"Clear history", 0, "delete every record"},
                                        {"Clear history (keep manual)", 1, "keep the newest restore from a manual backup"}};
        push_picker(app, "Manage history: " + scope_label(scope), opts, 0, [&app, this, scope](uint32_t v) {
            app.defer([this, &app, scope, v]() { manage_confirm(app, scope, v == 1); });
            return true;
        });
    }
    void manage_confirm(App& app, uint32_t scope, bool keep_manual) {
        const auto plan = plan_history_clear(Model::get().history_files(), scope_id(scope), project::multi_title(), keep_manual);
        if (plan.remove.empty()) { app.message("Nothing to clear for " + scope_label(scope) + "."); return; }
        std::vector<std::string> names;
        for (const auto& g : plan.games_left_empty) names.push_back(game_display(g));
        const std::string warn = history_empty_warning_text(plan, scope_label(scope), scope == 0, names);
        auto run = [&app, plan]() {
            app.busy("Deleting history...", [&app, plan]() {
                const DeleteSummary s = Model::get().delete_history(plan.remove);
                app.message(s.text());
            });
        };
        app.confirm(history_clear_confirm_text(plan, keep_manual, scope_label(scope)), "Delete", [&app, warn, run]() {
            if (warn.empty()) run();
            else app.confirm(warn, "Continue", run);
        });
    }
    std::vector<uilogic::HistoryRow> rows_;
    bool stale_ = false;
};

// ---------------- Restore ----------------
class BackupScreen : public Screen {
  public:
    BackupScreen(Model::BackupInfo b, ZipFiles files) : b_(std::move(b)), files_(std::move(files)) {
        for (const auto& f : files_) {
            const SaveEntry* cur = current_file(f.first);
            FileRow r;
            r.name = f.first;
            r.label = slot_label(f.first, f.second);
            r.backed = uilogic::describe_file(f.first, f.second);
            r.now = cur ? uilogic::describe_file(f.first, cur->data) : "";
            r.present = cur != nullptr;
            r.same = cur && cur->data == f.second;
            if (!r.same) ++differing_;
            if (cur && !r.same) overwritten_.push_back(r.label);
            rows_.push_back(r);
        }
    }
    std::string title() const override { return "Restore: " + uilogic::pretty_backup_name(b_.name, b_.title_name); }
    void draw(App& app) override {
        if (!b_.title_name.empty()) ui::info_row("Game", project::titles()[static_cast<size_t>(b_.title_index)].name);
        ui::header("Whole backup");
        if (ui::row("all", "Restore everything (" + std::to_string(files_.size()) + " files)", std::to_string(differing_) + " differ from the game now")) {
            if (differing_ == 0) app.message("Every file in this backup already matches the game: nothing to restore.");
            else
                confirm_restore(app, b_.rel, {}, "Restore ALL " + std::to_string(files_.size()) + " files from this backup?\n\n" +
                                std::to_string(differing_) + " of them differ from the game now and will be replaced by their backed-up version.",
                                overwritten_);
        }
        ui::header("Single files");
        for (size_t i = 0; i < rows_.size(); ++i) {
            const auto& r = rows_[i];
            ImGui::PushID(static_cast<int>(i));
            ui::RowOpts o;
            o.two_line = true;
            const std::string state = !r.present ? "not in the game now" : r.same ? "same as the game now" : "differs from the game";
            if (ui::row("f", r.label + "  (" + r.backed + ")", state, o)) {
                if (r.same) app.message(r.label + " already matches the backup: nothing to restore.");
                else {
                    std::string q = "Restore " + r.label + " (" + r.backed + ") from this backup?";
                    q += r.now.empty() ? "\n\nIt is not in the game right now and will be added back."
                                       : "\n\nIt replaces the current " + r.label + " (" + r.now + ").";
                    confirm_restore(app, b_.rel, {r.name}, q, r.present ? std::vector<std::string>{r.label} : std::vector<std::string>{});
                }
            }
            ImGui::PopID();
        }
    }

  private:
    struct FileRow {
        std::string name, label, backed, now;
        bool present = false, same = false;
    };
    Model::BackupInfo b_;
    ZipFiles files_;
    std::vector<FileRow> rows_;
    int differing_ = 0;
    std::vector<std::string> overwritten_;
};

class RestoreTab : public Screen {
  public:
    RestoreTab() {
        backups_ = Model::get().list_backups();
        Model::get().set_backups_listener([this]() { stale_ = true; });
    }
    ~RestoreTab() override { Model::get().set_backups_listener(nullptr); }
    std::string title() const override { return "Restore"; }
    bool uses_minus() const override { return true; }
    void hints(std::vector<Hint>& h) const override { h.push_back({BTN_MINUS, "Delete"}); }
    void draw(App& app) override {
        if (stale_) { stale_ = false; backups_ = Model::get().list_backups(); }
        if (project::multi_title()) {
            if (ui::row("gfilter", "Game", filter_ == 0 ? std::string("All games") : project::titles()[filter_ - 1].name)) pick_filter(app);
        }
        if (ui::row("bulk", "Bulk manage saves", "delete several backups at once")) bulk_start(app);
        ui::header("Restore from a backup");
        ui::text("Backups made by this app for the selected user: \"Back up all saves\" and the zip written before every change. "
                 "Minus deletes the selected backup.",
                 ui::col::kTextDim, ui::kFontSmall);
        std::vector<int> shown;  // indices into backups_ for the Game filter
        for (size_t i = 0; i < backups_.size(); ++i)
            if (filter_ == 0 || backups_[i].title_index == static_cast<int>(filter_) - 1) shown.push_back(static_cast<int>(i));
        if (shown.empty()) { ui::text(backups_.empty() ? "No backups yet." : "No backups for this game.", ui::col::kTextDim, ui::kFontSmall); return; }
        ImGuiListClipper clip;
        clip.Begin(static_cast<int>(shown.size()));
        while (clip.Step())
            for (int i = clip.DisplayStart; i < clip.DisplayEnd; ++i) {
                const auto& b = backups_[static_cast<size_t>(shown[static_cast<size_t>(i)])];
                ImGui::PushID(i);
                const bool act = ui::row("b", uilogic::pretty_backup_name(b.name, b.title_name), std::to_string((b.size + 1023) / 1024) + " KB");
                if (ImGui::IsItemFocused() && app.pressed(BTN_MINUS)) delete_one(app, b);
                else if (act) open(app, b);
                ImGui::PopID();
            }
    }

  private:
    void pick_filter(App& app) {
        push_picker(app, "Game", scope_options(), filter_, [this](uint32_t v) {
            filter_ = v;
            return true;
        });
    }
    // Minus on a backup row: delete that backup after a confirmation (Mod history entries that need it can no longer undo).
    void delete_one(App& app, const Model::BackupInfo& b) {
        size_t records = 0;
        for (const auto& f : Model::get().history_files())
            if (f.parsed && f.rec.backup == b.rel) ++records;
        const std::string text = delete_backup_confirm_text(uilogic::pretty_backup_name(b.name, b.title_name), b.title_name,
                                                            backup_kind(b.name), b.size, records);
        const std::string rel = b.rel;
        app.confirm(text, "Delete", [&app, rel]() {
            app.busy("Deleting the backup...", [&app, rel]() {
                std::string err;
                const bool ok = Model::get().delete_backup(rel, err);
                app.message(ok ? "Backup deleted." : "Could not delete the backup: " + err);
            });
        });
    }
    // Bulk manage saves: scope (game or all) -> action -> confirmation(s) -> delete. Acts on the selected user's backups.
    void bulk_start(App& app) {
        if (!project::multi_title()) { bulk_action(app, 0); return; }
        push_picker(app, "Bulk manage saves: which game?", scope_options(), filter_, [&app, this](uint32_t v) {
            app.defer([this, &app, v]() { bulk_action(app, v); });
            return true;
        });
    }
    void bulk_action(App& app, uint32_t scope) {
        std::vector<PickOption> opts = {
            {bulk_action_label(BulkAction::DeleteAutomatic), 0, "keeps the manual backups"},
            {bulk_action_label(BulkAction::DeleteManual), 1, "keeps the automatic backups"},
            {bulk_action_label(BulkAction::KeepNewestManual), 2, "per game, keeps the newest manual one"},
            {bulk_action_label(BulkAction::DeleteAll), 3, "every backup"}};
        push_picker(app, "Bulk manage saves: " + scope_label(scope), opts, 0, [&app, this, scope](uint32_t v) {
            app.defer([this, &app, scope, v]() { bulk_confirm(app, scope, static_cast<BulkAction>(v)); });
            return true;
        });
    }
    void bulk_confirm(App& app, uint32_t scope, BulkAction action) {
        const BulkPlan plan = plan_backup_bulk(Model::get().backup_refs(), scope_id(scope), action);
        if (plan.remove.empty()) { app.message(bulk_nothing_text(action, scope_label(scope))); return; }
        const std::string user = Model::get().users().empty() ? "?" : Model::get().users()[static_cast<size_t>(Model::get().current_user())].nickname;
        auto run = [&app, plan]() {
            app.busy("Deleting backups...", [&app, plan]() {
                const DeleteSummary s = Model::get().delete_backups(plan.remove);
                app.message(s.text());
            });
        };
        app.confirm(bulk_confirm_text(plan, action, scope_label(scope), user), "Delete", [&app, action, scope, run]() {
            if (action == BulkAction::DeleteAll) app.confirm(bulk_second_confirm_text(scope_label(scope)), "Delete everything", run);
            else run();
        });
    }
    void open(App& app, const Model::BackupInfo& b) {
        app.busy("Reading the backup...", [b, &app]() {
            ZipFiles files;
            std::string err;
            if (project::multi_title()) {  // restore into THIS backup's game
                if (b.title_index < 0) {
                    push_summary(app, "Backup " + uilogic::pretty_backup_name(b.name),
                                 {{"Cannot be restored", "", true}, {"This backup is for a game this app does not list (" + b.title_id + ").", ""}});
                    return;
                }
                Model::get().select_title(b.title_index);
            }
            if (!Model::get().read_backup(b.rel, files, err)) {
                push_summary(app, "Backup " + uilogic::pretty_backup_name(b.name), {{"Cannot be restored", "", true}, {err, ""}});
                return;
            }
            std::string reload_err;
            Model::get().reload(reload_err);  // current state, so each file can say whether it differs
            app.push(std::make_unique<BackupScreen>(b, std::move(files)));
        });
    }
    std::vector<Model::BackupInfo> backups_;
    uint32_t filter_ = 0;  // 0 = all games, i + 1 = project::titles()[i]
    bool stale_ = false;
};

// ---------------- Diagnostics ----------------
// Worker threads for the network calls: libcurl + TLS need far more stack than std::thread gives on the Switch
// (a few hundred KiB at best, so the app crashed when the Diagnostics tab opened).
// Threads are JOINABLE and joined by join_workers() before the app exits: a detached thread made sphaira crash after we
// exited (netdiag test 5: a detached pthread alone, no network, reproduces it; a joined one does not).
namespace {
std::mutex g_workers_mu;
std::vector<pthread_t> g_workers;
}  // namespace

void spawn_worker(std::function<void()> fn) {
    ++g_jobs;
    auto* heap = new std::function<void()>([f = std::move(fn)]() {
        f();
        --g_jobs;
    });
    pthread_attr_t attr;
    pthread_attr_init(&attr);
    pthread_attr_setstacksize(&attr, 2 * 1024 * 1024);
    pthread_t th;
    const int rc = pthread_create(&th, &attr, [](void* a) -> void* {
        auto* f = static_cast<std::function<void()>*>(a);
        (*f)();
        delete f;
        return nullptr;
    }, heap);
    pthread_attr_destroy(&attr);
    if (rc != 0) { (*heap)(); delete heap; return; }  // no thread available: run here rather than lose the work
    std::lock_guard<std::mutex> lock(g_workers_mu);
    g_workers.push_back(th);
}

struct DiagShared {
    std::mutex mu;
    std::string status = "Checking credentials...";
    bool busy = true;
    bool report = false;         // a Send/Save action finished: show this once as a dialog
    std::string report_text;
};

class DiagTab : public Screen {
  public:
    DiagTab() : st_(std::make_shared<DiagShared>()) {
        const auto& c = Model::get().config().cfg;
        album_ = c.diag_include_album;
        album_count_ = c.diag_include_album_count;
        saves_ = c.diag_include_cur_saves;
        email_ = c.diag_contact_email;
        github_ = c.use_github();
        target_ = diag_target_line();
        summary_ = diag_upload_status();
        auto st = st_;
        spawn_worker([st]() {  // read-only credentials check; st outlives the tab if needed
            std::string result;
            const bool ok = run_credentials_check(result);
            std::lock_guard<std::mutex> lock(st->mu);
            st->busy = false;
            st->status = std::string(ok ? "" : "Credentials check failed: ") + result;
        });
    }
    std::string title() const override { return "Diagnostics"; }
    void draw(App& app) override {
        {
            std::string popup;
            {
                std::lock_guard<std::mutex> lock(st_->mu);
                if (st_->report) {
                    popup = st_->report_text;
                    st_->report = false;
                }
            }
            if (!popup.empty()) app.message(popup);   // completion confirmation: sent / saved / failed
        }
        ui::header("Diagnostics");
        ui::text("Target: " + target_, ui::col::kText, ui::kFontSmall);
        ui::text(summary_, ui::col::kTextDim, ui::kFontSmall);
        if (github_) {
            ui::text("Developer flow: \"Send\" commits the zip to the inbox branch of the repo set in " + project::sd_app_dir() + "config.json.", ui::col::kTextDim, ui::kFontSmall);
        } else {
            ui::text("\"Send\" uploads ONE zip to the maintainer's relay service (private storage, only the developer reads it). It holds: app and firmware "
                     "version, Atmosphere crash/fatal reports of the last 24 hours, the app log and which supported games are installed. "
                     "Screenshots, saves and your e-mail only when you switch them on or enter them below.", ui::col::kTextDim, ui::kFontSmall);
            ui::text("No network, or the upload fails: the zip is saved to " + std::string(platform::output_dir_label()) + "diagnostics/ and you can attach it to a GitHub issue. (check About for more details)",
                     ui::col::kTextDim, ui::kFontSmall);
        }
        if (ui::toggle_row("album", "Include album screenshots", album_)) { album_ = !album_; persist("diag_include_album", album_ ? "true" : "false"); }
        if (ui::row("count", "Number of screenshots", std::to_string(album_count_))) {
            App::NumberRequest rq;
            rq.title = "Number of screenshots";
            rq.hint = "1 to " + std::to_string(kMaxAlbumCount);
            rq.initial = album_count_;
            rq.digits = 2;
            rq.done = [this](int64_t v) {
                album_count_ = static_cast<int>(v < 1 ? 1 : v > kMaxAlbumCount ? kMaxAlbumCount : v);
                persist("diag_include_album_count", std::to_string(album_count_));
            };
            app.ask_number(std::move(rq));
        }
        if (ui::toggle_row("saves", "Include my current saves", saves_)) { saves_ = !saves_; persist("diag_include_cur_saves", saves_ ? "true" : "false"); }
        if (ui::row("email", "Email for follow-up (optional)", email_.empty() ? std::string("not set") : email_)) {
            App::TextRequest rq;
            rq.title = "Email for follow-up (optional)";
            rq.hint = "Leave empty to remove it";
            rq.initial = email_;
            rq.max_len = 120;
            rq.done = [this](const std::string& v) {
                const std::string e = strip_header_text(v, 200);
                if (!e.empty() && !valid_contact_email(e)) {
                    std::lock_guard<std::mutex> lock(st_->mu);
                    st_->status = "That does not look like an email address (one @, no spaces): not saved.";
                    return;
                }
                email_ = e;
                persist("diag_contact_email", "\"" + json_escape(email_) + "\"");
            };
            app.ask_text(std::move(rq));
        }
        ui::text("(Optional. Only used if the developer needs to follow up on this report)", ui::col::kTextDim, ui::kFontSmall);
        std::string status;
        bool busy = false;
        {
            std::lock_guard<std::mutex> lock(st_->mu);
            status = st_->status;
            busy = st_->busy;
        }
        if (busy) ui::text(status, ui::col::kWarning);
        else if (!status.empty()) ui::text(status, ui::col::kTextDim, ui::kFontSmall);
        if (ui::row("send", github_ ? "Send diagnostics to GitHub" : "Send diagnostics (online)", "")) send(false);
        if (ui::row("sd", "Save diagnostics to SD", "offline: " + std::string(platform::output_dir_label()) + "diagnostics/")) send(true);
        if (ui::row("clear", "Clear crash reports", "empties the Atmosphere report folders")) {
            app.confirm("Delete ALL crash and fatal report files in sdmc:/atmosphere/crash_reports, fatal_reports and fatal_errors?\n\n"
                        "They belong to every program on the console, not only this app. Send the diagnostics first if you still need them.",
                        "Delete", [this, &app]() {
                            std::string r;
                            const bool ok = clear_reports(platform::sd_access(), r);
                            summary_ = diag_upload_status();
                            app.message(ok ? "Done: " + r + "." : "Problem: " + r + ".");
                        });
        }
    }

  private:
    void persist(const char* key, const std::string& value) {
        std::string err;
        if (!Model::get().set_config_key(key, value, err)) {
            std::lock_guard<std::mutex> lock(st_->mu);
            st_->status = std::string("Could not update config.json: ") + err;
        }
    }
    void send(bool to_sd) {
        {
            std::lock_guard<std::mutex> lock(st_->mu);
            if (st_->busy) return;
            st_->busy = true;
            st_->status = to_sd ? "Saving to the SD card..." : "Uploading...";
        }
        DiagOptions opt;
        opt.album = album_;
        opt.album_count = album_count_;
        if (saves_) {  // read on this thread: the model is not touched by the upload thread
            if (!project::multi_title()) {
                for (const auto& e : Model::get().entries()) opt.saves.push_back({diag_save_zip_name(false, "", e.name), e.data});
            } else {
                // Every game's saves (or those config.json's diag_save_titles lists), not only the tab last focused: each title is opened
                // and closed here on the UI thread (nothing else mounts meanwhile); project::active_title is not touched.
                const auto& users = Model::get().users();
                if (!users.empty()) collect_diag_title_saves(users[static_cast<size_t>(Model::get().current_user())], Model::get().config().cfg, opt);
            }
        }
        {  // installed-game status for info.txt: asks ns, and (multi-title) opens each title's save, so it runs on this thread
            const auto& users = Model::get().users();
            SaveHint hint;
            if (!project::multi_title()) {  // the save is already loaded in the model: never mount it a second time
                hint.known = true;
                hint.files = Model::get().entries().size();
                for (const auto& e : Model::get().entries()) hint.bytes += e.data.size();
            }
            const platform::User* u = project::multi_title() && !users.empty() ? &users[static_cast<size_t>(Model::get().current_user())] : nullptr;
            opt.game_status = collect_game_status(u, hint);
        }
        auto st = st_;
        spawn_worker([st, opt, to_sd]() {
            std::string result;
            bool saved = false;
            const bool ok = to_sd ? save_diag_to_sd(result, opt) : run_diag_upload(result, opt, &saved);
            std::string msg;
            if (to_sd)
                msg = ok ? "Diagnostics saved to the SD card.\n\n" + result
                         : "Could not save the diagnostics.\n\n" + result;
            else if (ok)
                msg = "Diagnostics sent successfully.\n\n" + result;
            else
                msg = "Diagnostics not sent.\n\n" + result;
            std::lock_guard<std::mutex> lock(st->mu);
            st->busy = false;
            st->status = result;
            st->report_text = msg;
            st->report = true;
        });
    }
    std::shared_ptr<DiagShared> st_;
    bool album_ = false, saves_ = false;
    int album_count_ = 6;
    std::string summary_, target_, email_;
    bool github_ = false;
};

}  // namespace

void run_worker(std::function<void()> fn) { spawn_worker(std::move(fn)); }  // the public name (app.hpp); spawn_worker is file-local

void confirm_restore(App& app, const std::string& rel, const std::vector<std::string>& only, const std::string& question,
                     const std::vector<std::string>& overwrites) {
    const auto rc = uilogic::restore_confirm(only, question, overwrites);
    auto run = [&app](std::function<bool(std::string&)> call) {
        app.busy("Restoring...", [call, &app]() {
            std::string result;
            const bool ok = call(result);
            app.dialog(result, {{"OK", [ok, &app]() {
                           if (!ok) return;  // failed: stay here, the message says what happened
                           app.pop();
                           Model::get().notify_backups_changed();  // the restore wrote a new backup and a history record
                           Model::get().notify_history_changed();
                       }}},
                       false);
        });
    };
    auto overwrite = [rel, only, run]() { run([rel, only](std::string& r) { return Model::get().restore(rel, only, r); }); };
    if (rc.new_slot_option) {
        const std::string name = only[0];
        auto as_new = [rel, name, run]() { run([rel, name](std::string& r) { return Model::get().restore_as_new_slot(rel, name, r); }); };
        app.dialog(rc.text, {{"As new slot", as_new}, {"Overwrite", overwrite}, {"Cancel", {}}}, true);
        return;
    }
    app.confirm(rc.text, rc.button, overwrite);
}

// ---------------- Quit (sidebar entry: A quits, the content only explains) ----------------
namespace {
class QuitTab : public Screen {
  public:
    std::string title() const override { return "Quit"; }
    void draw(App&) override {
        ui::header("Quit");
        ui::text(std::string("Press A (or + on any screen) to close ") + project::kAppName + " and return to the HOME menu.");
        ui::spacer(6);
        ui::text("If a save has pending changes that are not written yet, the app asks first.", ui::col::kTextDim, ui::kFontSmall);
    }
};
}  // namespace

int background_jobs() { return g_jobs.load(); }

namespace {
std::vector<std::function<void()>>& exit_hooks() { static std::vector<std::function<void()>> v; return v; }
}  // namespace
void add_exit_hook(std::function<void()> fn) { exit_hooks().push_back(std::move(fn)); }
void run_exit_hooks() {
    auto v = std::move(exit_hooks());
    exit_hooks().clear();
    for (auto& f : v) f();
}

void join_workers() {
    std::vector<pthread_t> v;
    {
        std::lock_guard<std::mutex> lock(g_workers_mu);
        v.swap(g_workers);
    }
    for (pthread_t t : v) pthread_join(t, nullptr);
}


std::unique_ptr<Screen> make_saves_tab(int title_index) { return std::make_unique<SavesTab>(title_index); }
std::unique_ptr<Screen> make_notice_tab() { return std::make_unique<NoticeTab>(); }
std::unique_ptr<Screen> make_about_tab() { return std::make_unique<AboutTab>(); }
std::unique_ptr<Screen> make_history_tab() { return std::make_unique<HistoryTab>(); }
std::unique_ptr<Screen> make_restore_tab() { return std::make_unique<RestoreTab>(); }
std::unique_ptr<Screen> make_diag_tab() { return std::make_unique<DiagTab>(); }

namespace {
struct RegisteredTab { int order; TabDef tab; };
std::vector<RegisteredTab>& registered_tabs() { static std::vector<RegisteredTab> v; return v; }
}  // namespace

void register_root_tab(int order, TabDef tab) { registered_tabs().push_back({order, std::move(tab)}); }

std::vector<TabDef> root_tabs() {
    std::vector<TabDef> t;
    // the app is meant to run over the game (title override); in applet mode only a notice, Diagnostics and About.
    // A hub has no game: no save tabs, no notice, it works in applet mode too.
    if (project::kIsHub) {
        // only the registered tabs
    } else if (platform::is_title_override()) {
        if (project::multi_title()) {  // one Saves tab per game
            for (size_t i = 0; i < project::titles().size(); ++i) {
                const int idx = static_cast<int>(i);
                t.push_back({project::titles()[i].short_name + " SAVES", [idx] { return make_saves_tab(idx); }});
            }
        } else {
            t.push_back({"Saves", [] { return make_saves_tab(-1); }});
        }
        t.push_back({"Mod history", make_history_tab});
        t.push_back({"Restore", make_restore_tab});
    } else {
        t.push_back({"Notice", make_notice_tab});
    }
    {
        auto reg = registered_tabs();
        std::stable_sort(reg.begin(), reg.end(), [](const RegisteredTab& a, const RegisteredTab& b) { return a.order < b.order; });
        for (auto& r : reg) t.push_back(r.tab);
    }
    bool sep = true;
    t.push_back({"Diagnostics", make_diag_tab, sep});  // always: the public relay needs no configuration
    sep = false;
    t.push_back({"About", make_about_tab, sep});
    TabDef quit{"Quit", [] { return std::unique_ptr<Screen>(new QuitTab()); }};
    quit.bottom = true;
    quit.activate = [](App& app) { app.request_quit(); };
    t.push_back(std::move(quit));
    return t;
}
