// SPDX-License-Identifier: MIT
// Screens of the Dear ImGui UI and the plug-in points for the game's screens (framework/docs/UI_STANDARDS.md, ARCHITECTURE.md).
#pragma once
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "app.hpp"
#include "ffsm/game.h"
#include "ffsm/modded.h"

// The save being edited: shared by the detail screen and every Mods screen opened from it. Mod screens edit `cur` (the
// game's editable form, game::Doc); the file is only rebuilt when writing (file()).
struct EditCtx {
    ffsm::SaveEntry src;         // the file as loaded (src.data); replaced by the written copy after a safe write
    std::vector<uint8_t> orig;   // as loaded: history shows original > new, delete uses it
    ffsm::game::Doc base;        // baseline for pending / dirty
    ffsm::game::Doc cur;         // working copy: every mod edits this
    std::string pending = "none";
    size_t pending_count = 0;    // values that change (aggregated rows count their N)
    int version = 0;             // bumped on every change (screens refresh cached values)
    void changed();              // recomputes the pending summary (describe_changes: only after an edit, never per frame)
    void touched();              // after an edit: game::doc_after_edit (derived values follow), then changed()
    bool dirty() const { return !ffsm::game::doc_same(cur, base); }
    std::vector<uint8_t> file() const { return ffsm::game::doc_file(cur); }  // the slot file to write
};
using Ctx = std::shared_ptr<EditCtx>;

struct PickOption {
    std::string label;
    uint32_t value;
    std::string detail;  // optional right-hand text ("current" wins when this is the current value)
};
// List screen; the current value is marked and gets the cursor. A calls `choose` (false = stay; it showed its own
// message), then the picker closes and `note` (optional) is shown as a message. `info` (optional): Minus on an option shows
// info(value) in a message (what an item does, its stats); the hint bar then shows "- Info".
void push_picker(App& app, const std::string& title, std::vector<PickOption> options, uint32_t current,
                 std::function<bool(uint32_t)> choose, std::function<std::string(uint32_t)> note = nullptr,
                 std::function<std::string(uint32_t)> info = nullptr);

struct SummaryRow {
    std::string label, value;
    bool header = false;
    std::function<void()> action;
};
void push_summary(App& app, const std::string& title, std::vector<SummaryRow> rows);

void push_save_detail(App& app, const ffsm::SaveEntry& e);

// A mod area adds its entry to the Mods grid of the save detail screen without touching screen_detail.cpp:
//   static ModEntryRegistrar reg({100, "Visions", [](const EditCtx& c) { return "8 characters"; }, [](App& a, Ctx c) { push_visions(a, c); }});
// `order` sorts the grid (Gil 10, Characters 20, Items 30 are built in; areas use 100, 200, ...). `detail` is recomputed
// only after an edit, never per frame.
struct ModEntry {
    int order = 100;
    std::string label;
    std::function<std::string(const EditCtx&)> detail;
    std::function<void(App&, Ctx)> open;
    std::function<bool(const EditCtx&)> visible;  // optional: false hides the entry for this save (data not there yet)
};
void register_mod_entry(ModEntry e);
std::vector<ModEntry> registered_mod_entries();  // sorted by order
struct ModEntryRegistrar {
    explicit ModEntryRegistrar(ModEntry e) { register_mod_entry(std::move(e)); }
};

// Root tabs.
// title_index < 0: the one Saves tab of a single-title project. Multi-title projects get one tab per title ("<short> SAVES"):
// it makes that title the active one and keeps it so while the tab (and the screens opened from it) are alive.
std::unique_ptr<Screen> make_saves_tab(int title_index = -1);
std::unique_ptr<Screen> make_notice_tab();
std::unique_ptr<Screen> make_about_tab();
std::unique_ptr<Screen> make_history_tab();
std::unique_ptr<Screen> make_restore_tab();
std::unique_ptr<Screen> make_diag_tab();
std::vector<TabDef> root_tabs();
// A project adds its own root tabs (a hub's "Apps" list, a game's extra screen) without touching shared files:
//   static RootTabRegistrar reg(10, {"Apps", [] { return std::unique_ptr<Screen>(new AppsTab()); }});
// They are placed in `order` (then registration order) before the Diagnostics / About / Quit tabs. In a game project they come
// after Saves / Mod history / Restore; in a hub (project::kIsHub) they are the main tabs.
void register_root_tab(int order, TabDef tab);
struct RootTabRegistrar {
    RootTabRegistrar(int order, TabDef tab) { register_root_tab(order, std::move(tab)); }
};

// Restore confirmation shared by the Restore tab and Mod history's undo row; pops one screen on success.
void confirm_restore(App& app, const std::string& rel, const std::vector<std::string>& only, const std::string& question,
                     const std::vector<std::string>& overwrites);
