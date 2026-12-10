// SPDX-License-Identifier: MIT
// GAME FILE: the Items mod area of FFPR (mod area 2, docs/MODS_ROADMAP_FFPR.md): the stock list of a slot (userData.normalOwnedItemList).
// Per entry: the STACK (1..99, L/R +-1, ZL/ZR +-10, never below the number worn) and the TYPE (A opens a picker over the game's item
// table; refused when the type is already in the stock or when the game keeps a sort order; a WORN entry can only become another item of
// the same category, and the characters wearing it follow). "Add item" appends a new entry (count 1, then use the stack keys); Y removes
// an unworn entry after a confirmation. TEST TOOLS (DEV BUILDS ONLY, platform::is_dev_build(): a stable build never shows them) "Add item by ID" (any id
// 1-65535) and "Add item range by ID" (first-last, at most 128 ids): both always write to the normal item list, the game files an item under its own
// tab by the item's type (docs/MODS_ROADMAP_FFPR.md). The five
// "[Empty ...]" marker items of each game are hidden: they stand for empty equipment slots. The key list has its own screen (screen_key_items.cpp). Patterns: framework/docs/UI_STANDARDS.md
// (the item grid), the same as the template demo's items screen. Rules and evidence: research notes rules 4 and 5.
#include <algorithm>

#include "ffsm/platform.h"
#include "ffsm/project.h"
#include "game/ffpr_format.h"
#include "game/ffpr_item_details.h"
#include "game/ffpr_items.h"
#include "logic/ui_logic.hpp"
#include "screens.hpp"
#include "widgets.hpp"

using namespace ffsm;

namespace {

int game_index() { return project::active_title_index(); }

// How a list row names an entry: the table name, or "Unknown item (id N)" for an id that is not in our table (locked for editing, removable).
std::string entry_label(int game, int64_t id) {
    return ffpr::find_item_type(game, id) ? ffpr::item_label(game, id) : "Unknown item (id " + std::to_string(id) + ")";
}

// The Minus page: the game's description, stats, effects, equip list and prices (game/src/ffpr_item_details.cpp, the master data and the
// facts of this save. The raw content id is never shown.
std::string item_info(const EditCtx& c, uint32_t id) {
    const ffpr::ItemType* t = ffpr::find_item_type(game_index(), id);
    if (!t) return "";
    ffpr::ItemSaveFacts facts;
    std::vector<ffpr::ItemEntry> items;
    if (ffpr::list_items(c.cur, game_index(), items))
        for (const auto& e : items)
            if (e.id == static_cast<int64_t>(id)) { facts.present = true; facts.count = e.count; facts.worn = e.worn; }
    std::string txt = ffpr::item_details_text(game_index(), id, ffpr::item_label(game_index(), id), t->category, facts);
    const std::string alt = ffpr::item_alt_name(game_index(), id);   // a candidate id that another source names differently (labels stay short: the picker columns cut long ones)
    if (!alt.empty()) txt += "\nAnother source calls this id: " + alt + " (unverified id: test it in the game, docs/MODS_ROADMAP_FFPR.md).";
    return txt;
}

class ItemsScreen : public Screen {
  public:
    explicit ItemsScreen(Ctx ctx) : ctx_(std::move(ctx)) {}
    std::string title() const override { return "Items"; }
    bool page_keys() const override { return false; }  // the cells own L/R and ZL/ZR
    bool uses_minus() const override { return true; }
    void hints(std::vector<Hint>& h) const override {
        h.push_back({BTN_L, ""});
        h.push_back({BTN_R, "+-1"});
        h.push_back({BTN_ZL, ""});
        h.push_back({BTN_ZR, "+-10"});
        h.push_back({BTN_Y, "Remove"});
        h.push_back({BTN_MINUS, "Info"});
    }
    void draw(App& app) override {
        const int game = game_index();
        std::vector<ffpr::ItemEntry> all, shown;
        if (!ffpr::list_items(ctx_->cur, game, all)) { ui::text("This save has no readable item list.", ui::col::kWarning); return; }
        for (const auto& e : all)
            if (!e.marker) shown.push_back(e);   // the "[Empty ...]" markers are not items
        if (ui::row("add", "Add item", "a new entry, count 1")) add(app);
        if (platform::is_dev_build()) {   // test tools: dev builds only (they can make a slot unloadable)
            if (ui::row("addid", "Add item by ID", "test tool: any id, count 1")) add_by_id(app);
            if (ui::row("addrange", "Add item range by ID", "test tool: first to last id (max " + std::to_string(ffpr::kRangeAddMax) + "), count 1 each")) add_range_by_id(app);
        }
        ui::header("Items (" + std::to_string(shown.size()) + "): A changes the type, L/R +-1, ZL/ZR +-10 (1-" + std::to_string(ffpr::item_stack_max(game)) + "), Y removes, - info");
        if (shown.empty()) ui::text("No items in this save.");
        else ui::grid("##items", static_cast<int>(shown.size()), 2, [&](int s) {
            const ffpr::ItemEntry& e = shown[static_cast<size_t>(s)];
            ui::RowOpts o;
            if (!e.known) o.detail_color = ui::col::kDisabled;
            std::string detail = "x" + std::to_string(e.count);
            if (e.worn) detail += "  (worn " + std::to_string(e.worn) + ")";
            if (!e.known) detail += "  (locked)";
            const bool act = ui::row("i", entry_label(game, e.id), detail, o);
            if (ImGui::IsItemFocused()) {
                int delta = 0;
                if (app.repeated(BTN_L)) delta = -1;
                else if (app.repeated(BTN_R)) delta = 1;
                else if (app.pressed(BTN_ZL)) delta = -10;
                else if (app.pressed(BTN_ZR)) delta = 10;
                if (delta && e.editable()) {
                    const int64_t want = std::clamp<int64_t>(e.count + delta, e.min_stack(), ffpr::item_stack_max(game));
                    if (want != e.count && ffpr::set_item_stack(ctx_->cur, game, e.index, want)) ctx_->touched();
                }
                if (app.pressed(BTN_MINUS) && e.known) app.message(item_info(*ctx_, static_cast<uint32_t>(e.id)));
                if (app.pressed(BTN_Y)) remove(app, e);
            }
            if (act) pick(app, e);
        });
    }

  private:
    void remove(App& app, const ffpr::ItemEntry& e) {
        const int game = game_index();
        if (e.worn) { app.message(entry_label(game, e.id) + " is worn by " + std::to_string(e.worn) + " slot(s): take it off in the game first."); return; }
        if (!ffpr::sort_list_empty(ctx_->cur)) { app.message("This save keeps the game's own item sort order. Removing an entry there is not tested."); return; }
        Ctx ctx = ctx_;
        const size_t index = e.index;
        app.confirm("Remove " + entry_label(game, e.id) + " x" + std::to_string(e.count) + " from the items?\n\nNothing is written until you use the write row of the slot.", "Remove",
                    [ctx, index, game]() { if (ffpr::remove_item(ctx->cur, game, index)) ctx->touched(); });
    }
    void add(App& app) {
        const int game = game_index();
        if (!ffpr::sort_list_empty(ctx_->cur)) { app.message("This save keeps the game's own item sort order. Adding an entry there is not tested: only stacks can be changed."); return; }
        std::vector<ffpr::ItemEntry> all;
        if (!ffpr::list_items(ctx_->cur, game, all)) { app.message("This save has no readable item list."); return; }
        std::vector<PickOption> opts;
        for (const auto& t : ffpr::offered_item_types(game)) {
            bool held = false;
            for (const auto& o : all) held = held || o.id == static_cast<int64_t>(t.id);
            if (!held) opts.push_back({ffpr::item_label(game, t.id), t.id, ffpr::item_brief(game, t.id, t.category)});   // only types that are not in the stock
        }
        if (opts.empty()) { app.message("Every item of this game is already in the stock."); return; }
        Ctx ctx = ctx_;
        push_picker(app, "Add item (count 1; change the stack afterwards)", std::move(opts), 0xFFFFFFFFu,
                    [ctx, game, &app](uint32_t id) {
                        if (!ffpr::add_item(ctx->cur, game, id, 1)) {
                            app.message(ffpr::item_label(game, id) + " could not be added (it is already in the stock, or the list is not editable).");
                            return false;
                        }
                        ctx->touched();
                        return true;
                    },
                    nullptr, [ctx](uint32_t id) { return item_info(*ctx, id); });
    }
    // TEST TOOL "Add item by ID" (dev builds only): id entry -> confirmation -> the entry is appended to the normal item list (count 1). No list choice:
    // the game puts an item under its own tab by the item's type; duplicates are refused in either list (the game rejects the same id twice).
    void add_by_id(App& app) {
        App::NumberRequest rq;
        rq.title = "Add item by ID";
        rq.hint = "content id, 1 to " + std::to_string(ffpr::kItemIdMax) + " (test tool: see docs/MODS_ROADMAP_FFPR.md)";
        rq.initial = 1;
        rq.digits = uilogic::number_digits(static_cast<uint32_t>(ffpr::kItemIdMax));
        Ctx ctx = ctx_;
        App* a = &app;
        rq.done = [ctx, a](int64_t id) {
            const int game = game_index();
            if (id < 1 || id > ffpr::kItemIdMax) { a->message("The id must be between 1 and " + std::to_string(ffpr::kItemIdMax) + "."); return; }
            const std::string problem = ffpr::add_by_id_problem(ctx->cur, game, id, ffpr::ItemList::Normal);
            if (!problem.empty()) { a->message(problem); return; }
            a->defer([ctx, a, game, id]() {
                a->confirm(ffpr::add_by_id_confirm_text(game, id, ffpr::ItemList::Normal), "Add", [ctx, a, game, id]() {
                    if (!ffpr::add_item_by_id(ctx->cur, game, id, ffpr::ItemList::Normal)) { a->message("The entry could not be added."); return; }
                    ctx->touched();
                });
            });
        };
        app.ask_number(std::move(rq));
    }
    // TEST TOOL "Add item range by ID" (dev builds only): first id -> last id -> confirmation (counts, skips) -> every id of the range is added to the
    // normal item list in ascending order, exactly as if it had been added one by one with "Add item by ID" (ffpr::add_item_range). No list choice.
    void add_range_by_id(App& app) {
        App::NumberRequest rq;
        rq.title = "Add item range by ID: first id";
        rq.hint = "first content id, 1 to " + std::to_string(ffpr::kItemIdMax) + " (test tool: see docs/MODS_ROADMAP_FFPR.md)";
        rq.initial = 1;
        rq.digits = uilogic::number_digits(static_cast<uint32_t>(ffpr::kItemIdMax));
        Ctx ctx = ctx_;
        App* a = &app;
        rq.done = [ctx, a](int64_t first) {
            if (first < 1 || first > ffpr::kItemIdMax) { a->message("The id must be between 1 and " + std::to_string(ffpr::kItemIdMax) + "."); return; }
            a->defer([ctx, a, first]() {
                App::NumberRequest r2;
                r2.title = "Add item range by ID: last id";
                r2.hint = "last content id, " + std::to_string(first) + " to " + std::to_string(ffpr::kItemIdMax) + " (at most " +
                          std::to_string(ffpr::kRangeAddMax) + " ids from " + std::to_string(first) + ")";
                r2.initial = first;
                r2.digits = uilogic::number_digits(static_cast<uint32_t>(ffpr::kItemIdMax));
                r2.done = [ctx, a, first](int64_t last) {
                    const int game = game_index();
                    if (last < first || last > ffpr::kItemIdMax) { a->message("The last id must be between " + std::to_string(first) + " and " + std::to_string(ffpr::kItemIdMax) + "."); return; }
                    if (last - first + 1 > ffpr::kRangeAddMax) {
                        a->message("A range may hold at most " + std::to_string(ffpr::kRangeAddMax) + " ids (asked: " + std::to_string(last - first + 1) + ").");
                        return;
                    }
                    const ffpr::RangeAddPlan plan = ffpr::plan_range_add(ctx->cur, game, first, last, ffpr::ItemList::Normal);
                    if (!plan.refuse.empty()) { a->message(plan.refuse); return; }
                    a->defer([ctx, a, game, first, last, plan]() {
                        a->confirm(ffpr::range_add_confirm_text(game, first, last, ffpr::ItemList::Normal, plan), "Add", [ctx, a, game, first, last]() {
                            if (!ffpr::add_item_range(ctx->cur, game, first, last, ffpr::ItemList::Normal)) { a->message("The entries could not be added."); return; }
                            ctx->touched();
                        });
                    });
                };
                a->ask_number(std::move(r2));
            });
        };
        app.ask_number(std::move(rq));
    }
    void pick(App& app, const ffpr::ItemEntry& e) {
        const int game = game_index();
        if (!e.known) { app.message("Item " + std::to_string(e.id) + " is not in the name table of this game, so it is locked: its type and stack stay as they are."); return; }
        if (!ffpr::sort_list_empty(ctx_->cur)) { app.message("This save keeps the game's own item sort order. Changing a type there is not tested: only the stack can be changed."); return; }
        const ffpr::ItemType* cur = ffpr::find_item_type(game, e.id);
        std::vector<PickOption> opts;
        std::vector<ffpr::ItemEntry> all;
        ffpr::list_items(ctx_->cur, game, all);
        for (const auto& t : ffpr::offered_item_types(game)) {
            if (e.worn && cur && t.category != cur->category) continue;   // worn gear: same category only (ffpr_items.h)
            std::string detail = ffpr::item_brief(game, t.id, t.category);
            for (const auto& o : all)
                if (o.id == static_cast<int64_t>(t.id) && o.index != e.index) detail += "  (in stock x" + std::to_string(o.count) + ")";
            opts.push_back({ffpr::item_label(game, t.id), t.id, detail});
        }
        Ctx ctx = ctx_;
        const size_t index = e.index;
        const std::string old_name = ffpr::item_label(game, e.id);
        const std::string title = "Type for " + old_name + " x" + std::to_string(e.count) +
                                  (e.worn ? " (worn " + std::to_string(e.worn) + ": " + ffpr::item_category_name(cur ? cur->category : 0) + "s only)" : "");
        push_picker(app, title, std::move(opts), static_cast<uint32_t>(e.id),
                    [ctx, index, game, &app](uint32_t id) {
                        const std::string why = ffpr::item_type_problem(ctx->cur, game, index, static_cast<int64_t>(id));
                        if (!why.empty() || !ffpr::set_item_type(ctx->cur, game, index, id)) {
                            app.message(why.empty() ? std::string("The type could not be changed.") : why);
                            return false;
                        }
                        ctx->touched();
                        return true;
                    },
                    nullptr, [ctx](uint32_t id) { return item_info(*ctx, id); });
    }
    Ctx ctx_;
};

ModEntryRegistrar items_entry({30, "Items",
                               [](const EditCtx& c) {
                                   std::vector<ffpr::ItemEntry> v;
                                   if (!ffpr::list_items(c.cur, game_index(), v)) return std::string("?");
                                   size_t n = 0;
                                   for (const auto& e : v) n += !e.marker;
                                   return std::to_string(n) + " held";
                               },
                               [](App& a, Ctx c) { a.push(std::make_unique<ItemsScreen>(std::move(c))); },
                               [](const EditCtx& c) {
                                   std::vector<ffpr::ItemEntry> v;
                                   return ffpr::list_items(c.cur, game_index(), v);
                               }});

}  // namespace
