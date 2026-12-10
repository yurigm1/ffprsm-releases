// SPDX-License-Identifier: MIT
// GAME FILE: the Key items mod area of FFPR (mod area 3, docs/MODS_ROADMAP_FFPR.md): the key list of a slot (userData.importantOwendItemList).
// Names come from the game's own master data (game/generated/ffpr_key_items.inc); descriptions are the optional private
// ffpr_key_item_descriptions.inc (a lite build shows names only). "Add key item" offers the key items of this
// game that the save does not hold (a picker with the description as the detail), then a confirmation with the story warning; Y removes an entry
// after a confirmation; Minus shows the description. A key list entry whose id is not a key item of the game (written by a test tool) is listed
// and removable too. The game files an item under its own tab by the item's type: a key item written to either list shows under Key items.
// Patterns: framework/docs/UI_STANDARDS.md (the item grid), the same as the Items screen.
#include <algorithm>

#include "ffsm/project.h"
#include "game/ffpr_items.h"
#include "screens.hpp"
#include "widgets.hpp"

using namespace ffsm;

namespace {

int game_index() { return project::active_title_index(); }

// How a list row names an entry: the key item's name; an id that is not a key item of the game keeps the Items screen's naming.
std::string key_label(int game, int64_t id) {
    if (ffpr::is_key_item(game, id)) return ffpr::key_item_name(game, id);
    return ffpr::find_item_type(game, id) ? ffpr::item_label(game, id) : "Unknown item (id " + std::to_string(id) + ")";
}

std::string key_info(int game, int64_t id) {
    const ffpr::KeyItemType* k = ffpr::find_key_item_type(game, id);
    if (!k) return key_label(game, id) + "\n\nNot a key item of this game (written by a test tool): the app only lists it and can remove it.";
    std::string t = std::string(k->name) + "\nKey item\n";
    const char* desc = ffpr::key_item_description(game, id);
    if (desc && desc[0]) t += "\n" + std::string(desc) + "\n";
    return t;
}

class KeyItemsScreen : public Screen {
  public:
    explicit KeyItemsScreen(Ctx ctx) : ctx_(std::move(ctx)) {}
    std::string title() const override { return "Key items"; }
    bool uses_minus() const override { return true; }
    void hints(std::vector<Hint>& h) const override {
        h.push_back({BTN_Y, "Remove"});
        h.push_back({BTN_MINUS, "Info"});
    }
    void draw(App& app) override {
        const int game = game_index();
        std::vector<ffpr::ItemEntry> keys;
        if (!ffpr::list_items_in(ctx_->cur, game, ffpr::ItemList::Key, keys)) { ui::text("This save has no readable key item list.", ui::col::kWarning); return; }
        const size_t available = available_ids(keys).size();
        if (ui::row("addkey", "Add key item", std::to_string(available) + " of this game not held")) add(app);
        ui::header("Key items (" + std::to_string(keys.size()) + "): Y removes, - info");
        if (keys.empty()) { ui::text("No key items in this save."); return; }
        ui::grid("##keyitems", static_cast<int>(keys.size()), 2, [&](int s) {
            const ffpr::ItemEntry& e = keys[static_cast<size_t>(s)];
            ui::RowOpts o;
            const bool is_key = ffpr::is_key_item(game, e.id);
            if (!is_key) o.detail_color = ui::col::kDisabled;
            std::string detail = is_key ? std::string() : "(not a key item of this game)";
            if (e.count != 1) detail += std::string(detail.empty() ? "" : "  ") + "x" + std::to_string(e.count);
            ui::row("k", key_label(game, e.id), detail, o);
            if (ImGui::IsItemFocused()) {
                if (app.pressed(BTN_MINUS)) app.message(key_info(game, e.id));
                if (app.pressed(BTN_Y)) remove(app, e);
            }
        });
    }

  private:
    // The key items of this game that are in neither list (the game rejects the same id twice).
    std::vector<uint32_t> available_ids(const std::vector<ffpr::ItemEntry>& keys) const {
        const int game = game_index();
        std::vector<ffpr::ItemEntry> normal;
        ffpr::list_items_in(ctx_->cur, game, ffpr::ItemList::Normal, normal);
        std::vector<uint32_t> out;
        for (const auto& k : ffpr::key_item_types(game)) {
            bool held = false;
            for (const auto& e : keys) held = held || e.id == static_cast<int64_t>(k.id);
            for (const auto& e : normal) held = held || e.id == static_cast<int64_t>(k.id);
            if (!held) out.push_back(k.id);
        }
        return out;
    }
    void remove(App& app, const ffpr::ItemEntry& e) {
        const int game = game_index();
        Ctx ctx = ctx_;
        const size_t index = e.index;
        app.confirm(ffpr::remove_key_item_confirm_text(game, e.id), "Remove",
                    [ctx, index, game]() { if (ffpr::remove_key_item(ctx->cur, game, index)) ctx->touched(); });
    }
    void add(App& app) {
        const int game = game_index();
        std::vector<ffpr::ItemEntry> keys;
        if (!ffpr::list_items_in(ctx_->cur, game, ffpr::ItemList::Key, keys)) { app.message("This save has no readable key item list."); return; }
        const std::vector<uint32_t> ids = available_ids(keys);
        if (ids.empty()) { app.message("Every key item of this game is already in this save."); return; }
        std::vector<PickOption> opts;
        for (uint32_t id : ids) {
            const ffpr::KeyItemType* k = ffpr::find_key_item_type(game, id);
            opts.push_back({k->name, id, ffpr::key_item_description(game, id)});
        }
        Ctx ctx = ctx_;
        App* a = &app;
        push_picker(app, "Add key item", std::move(opts), 0xFFFFFFFFu,
                    [ctx, a, game](uint32_t id) {
                        const std::string why = ffpr::add_key_item_problem(ctx->cur, game, id);
                        if (!why.empty()) { a->message(why); return false; }
                        // the picker closes first, then the confirmation with the story warning
                        a->defer([ctx, a, game, id]() {
                            a->confirm(ffpr::add_key_item_confirm_text(game, id), "Add", [ctx, a, game, id]() {
                                if (!ffpr::add_key_item(ctx->cur, game, id)) { a->message("The key item could not be added."); return; }
                                ctx->touched();
                            });
                        });
                        return true;
                    },
                    nullptr, [game](uint32_t id) { return key_info(game, id); });
    }
    Ctx ctx_;
};

ModEntryRegistrar key_items_entry({31, "Key items",
                                   [](const EditCtx& c) {
                                       std::vector<ffpr::ItemEntry> v;
                                       if (!ffpr::list_items_in(c.cur, game_index(), ffpr::ItemList::Key, v)) return std::string("?");
                                       return std::to_string(v.size()) + " held";
                                   },
                                   [](App& a, Ctx c) { a.push(std::make_unique<KeyItemsScreen>(std::move(c))); },
                                   [](const EditCtx& c) {
                                       std::vector<ffpr::ItemEntry> v;
                                       return ffpr::list_items_in(c.cur, game_index(), ffpr::ItemList::Key, v);
                                   }});

}  // namespace
