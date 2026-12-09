// SPDX-License-Identifier: MIT
// Save detail: Mods grid, pending changes, write (safe / override / append), delete, back with discard.
#include <cstdio>

#include "ffsm/apply.h"
#include "ffsm/changes.h"
#include "ffsm/game.h"
#include "logic/ui_logic.hpp"
#include "model.hpp"
#include "screens.hpp"
#include "widgets.hpp"

using namespace ffsm;

namespace {

class DetailScreen : public Screen {
  public:
    explicit DetailScreen(const SaveEntry& e) : ctx_(std::make_shared<EditCtx>()) {
        ctx_->src = e;
        ctx_->orig = e.data;
        opened_ = game::doc_open(e.name, e.data, ctx_->base, open_err_);  // an invalid slot opens without mods (write / delete stay)
        ctx_->cur = ctx_->base;
        for (auto& m : registered_mod_entries())  // entries hide themselves when this save lacks their data
            if (!m.visible || m.visible(*ctx_)) extra_.push_back(std::move(m));
        mode_ = Model::get().effective_mode();  // read when the screen opens
        refresh_counts();
    }
    std::string title() const override {
        const auto& s = ctx_->src;
        const std::string label = uilogic::slot_title(s);  // the label ("Slot 1"); file names can be obfuscated
        return (s.info.section.empty() ? std::string() : s.info.section + " - ") + label + (s.info.brief.empty() ? "" : " - " + s.info.brief);
    }
    void on_resume(App&) override { refresh_counts(); }
    bool unsaved() const override { return ctx_->dirty(); }

    bool on_back(App& app) override {
        if (!ctx_->dirty()) return true;
        app.dialog("Discard the pending changes?", {{"Keep editing", {}}, {"Discard", [&app]() { app.pop(); }}}, true);
        return false;
    }

    void draw(App& app) override {
        const auto& s = ctx_->src;
        if (!s.info.valid) ui::info_row("Checksum", "INVALID (" + s.info.reason + ")");
        if (counts_version_ != ctx_->version) refresh_counts();
        for (const auto& r : info_) ui::info_row(r.first, r.second);

        ui::header("Mods");
        if (!opened_) {
            ui::text("This slot cannot be edited: " + open_err_, ui::col::kWarning);
        } else {
            // every entry comes from a ModEntryRegistrar in the game's screens (screens.hpp), ordered by `order`
            ui::grid("##mods", static_cast<int>(extra_.size()), 3, [&](int i) {
                const auto& e = extra_[i];
                if (ui::row("x", e.label, extra_detail_[i])) e.open(app, ctx_);
            });
        }

        ui::header("Output");
        if (ui::row("pending", "Pending changes", ctx_->pending)) show_pending(app);
        const bool direct = mode_ != SaveMode::Safe;
        if (ui::row("write", uilogic::write_label(mode_, uilogic::slot_title(s)), direct ? "backup zip first" : "zip for JKSV: add as new slot or replace")) write(app);

        ui::header("Danger zone");
        if (ui::row("delete", "Delete " + uilogic::slot_title(s) + " from the game", "backup zip first")) del(app);
    }

  private:
    void refresh_counts() {
        info_ = opened_ ? game::doc_info(ctx_->cur) : std::vector<std::pair<std::string, std::string>>{};
        extra_detail_.clear();
        for (const auto& e : extra_) extra_detail_.push_back(e.detail ? e.detail(*ctx_) : std::string());
        counts_version_ = ctx_->version;
    }
    void show_pending(App& app) {
        auto ch = describe_changes(ctx_->base, ctx_->cur);
        if (ch.empty()) { app.message("No changes yet."); return; }
        std::vector<SummaryRow> rows;
        for (const auto& c : ch) rows.push_back({c.label, c.before + " > " + c.after});
        push_summary(app, "Pending changes (" + std::to_string(ch.size()) + ")", std::move(rows));
    }
    void write(App& app) {
        Ctx ctx = ctx_;
        if (!ctx->dirty()) { app.message("Nothing to write yet: change a value first."); return; }
        if (mode_ == SaveMode::Safe) {
            // The zip is a copy of the whole save: ask whether the edited slot is added as a new slot or replaces the original.
            const std::vector<uint8_t> file = ctx->file();
            const auto pr = uilogic::modded_prompt(ctx->src, ctx->pending, ctx->pending_count, Model::get().entries(), file);
            auto run = [ctx, file, &app](ModdedChoice choice) {
                app.busy("Writing the modded save...", [ctx, file, choice, &app]() {
                    std::string result;
                    if (Model::get().write_modded(ctx->src, ctx->orig, file, result, choice)) {
                        ctx->src.data = file;  // pending cleared
                        ctx->base = ctx->cur;
                        ctx->changed();
                    }
                    app.message(result);
                });
            };
            std::vector<DialogButton> buttons;
            if (pr.can_add) buttons.push_back({pr.add_button, [run]() { run(ModdedChoice::NewSlot); }});
            buttons.push_back({pr.replace_button, [run]() { run(ModdedChoice::Replace); }});
            buttons.push_back({"Cancel", {}});
            app.dialog(pr.text, buttons, true);
            return;
        }
        const SaveMode mode = mode_;
        const std::string text = uilogic::direct_write_confirm(mode, ctx->src, ctx->pending, ctx->pending_count, Model::get().entries(), ctx->file());
        app.confirm(text, mode == SaveMode::Override ? "Overwrite" : "Add slot", [ctx, mode, &app]() {
            app.busy("Writing to the game's save data...", [ctx, mode, &app]() {
                std::string result;
                const std::vector<uint8_t> file = ctx->file();
                const bool ok = Model::get().apply_direct(mode == SaveMode::Override ? ApplyOp::Override : ApplyOp::Append, ctx->src,
                                                          ctx->orig, file, result);
                app.dialog(result, {{"OK", [ok, &app]() {
                               if (!ok) return;  // failed: stay here, nothing was changed (the message says so)
                               app.pop_to_root();
                               Model::get().notify_saves_changed();
                           }}},
                           false);
            });
        });
    }
    void del(App& app) {
        SaveEntry victim = ctx_->src;
        victim.data = ctx_->orig;  // the entry exactly as loaded: delete refuses if the save changed since
        auto run = [victim, &app]() {
            app.busy("Deleting...", [victim, &app]() {
                std::string result;
                const bool ok = Model::get().apply_direct(ApplyOp::Delete, victim, victim.data, victim.data, result);
                app.dialog(result, {{"OK", [ok, &app]() {
                               if (!ok) return;
                               app.pop_to_root();
                               Model::get().notify_saves_changed();
                           }}},
                           false);
            });
        };
        app.confirm(uilogic::delete_confirm(victim), "Delete", [victim, run, &app]() {
            if (!uilogic::is_last_save(victim, Model::get().entries())) { run(); return; }
            app.confirm("This is your LAST save. Delete it anyway?", "Delete anyway", run);
        });
    }

    Ctx ctx_;
    SaveMode mode_ = SaveMode::Safe;
    bool opened_ = false;
    std::string open_err_;
    std::vector<std::pair<std::string, std::string>> info_;
    std::vector<ModEntry> extra_;
    std::vector<std::string> extra_detail_;
    int counts_version_ = -1;
};

}  // namespace

void push_save_detail(App& app, const SaveEntry& e) { app.push(std::make_unique<DetailScreen>(e)); }
