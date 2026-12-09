// SPDX-License-Identifier: MIT
// GAME FILE: describers (what the pending list, confirmations and history say changed). One per mod area; only Gil exists so far.
#include <algorithm>

#include "ffsm/changes.h"
#include "ffsm/game.h"
#include "game/ffpr_format.h"
#include "game/ffpr_items.h"
#include "ffsm/project.h"

namespace {

void describe_gil(const ffsm::game::Doc& a, const ffsm::game::Doc& b, std::vector<ffsm::Change>& out) {
    ffpr::SlotSummary x, y;
    std::string why;
    if (!ffpr::summarize(a.root, x, why) || !ffpr::summarize(b.root, y, why) || x.gil == y.gil) return;
    out.push_back({"Gil", ffpr::group_digits(x.gil), ffpr::group_digits(y.gil), "Gil"});
}

ffsm::DescribeRegistrar reg_gil(100, describe_gil);

// Items. Same length: entry by entry (a changed type is one row "Item N" with "Potion x5 > Hi-Potion x5", plus "(worn)" for worn gear;
// a changed stack under the same type is "<name>: x5 > x99"). A different length (an entry was added at the end or removed): the entries are
// matched by id; an id only in `before` was removed ("Remove <name>"), an id only in `after` was added ("Add <name>"); a removed and an
// added entry at the same position are one type change, as above.
std::string entry_text(const ffsm::game::Doc&, int game, const ffpr::ItemEntry& e, bool show_worn) {
    return ffpr::item_label(game, e.id) + " x" + std::to_string(e.count) + (show_worn && e.worn > 0 ? " (worn)" : "");
}

// More than this many entries added to one list in one edit are described by ONE aggregated row.
constexpr size_t kAggregateAdds = 3;

// "Add items by id (Items)": "26 entries: ids 40-52, 54-65" (the ids as runs; a gap in a run is an id the range skipped), count = entries.
ffsm::Change aggregated_add(const char* list_name, const std::vector<ffpr::ItemEntry>& after, const std::vector<size_t>& added) {
    std::vector<int64_t> ids;
    for (size_t i : added) ids.push_back(after[i].id);
    std::sort(ids.begin(), ids.end());
    std::string runs = ffpr::id_runs_text(ids);
    if (runs.size() > 70) runs = runs.substr(0, 67) + "...";
    return {std::string("Add items by id (") + list_name + ")", "-", std::to_string(ids.size()) + " entries: ids " + runs, "item|items",
            static_cast<int>(ids.size())};
}

void describe_items(const ffsm::game::Doc& a, const ffsm::game::Doc& b, std::vector<ffsm::Change>& out) {
    const int game = ffsm::project::active_title_index();
    std::vector<ffpr::ItemEntry> x, y;
    if (!ffpr::list_items(a, game, x) || !ffpr::list_items(b, game, y)) return;
    auto shown_pos = [](const std::vector<ffpr::ItemEntry>& v, size_t i) {   // position in the Items screen: markers do not count
        size_t n = 0;
        for (size_t k = 0; k <= i && k < v.size(); ++k) n += !v[k].marker;
        return n;
    };
    auto find_id = [](const std::vector<ffpr::ItemEntry>& v, int64_t id) -> const ffpr::ItemEntry* {
        for (const auto& e : v) if (e.id == id) return &e;
        return nullptr;
    };
    std::vector<bool> paired_x(x.size(), false), paired_y(y.size(), false);
    for (size_t i = 0; i < x.size() && i < y.size(); ++i) {
        if (x[i].id == y[i].id) continue;
        if (find_id(y, x[i].id) || find_id(x, y[i].id)) continue;   // moved, not retyped (not produced by the screens)
        paired_x[i] = paired_y[i] = true;
        out.push_back({"Item " + std::to_string(shown_pos(x, i)), entry_text(a, game, x[i], true), entry_text(b, game, y[i], false), "item|items"});
    }
    for (size_t i = 0; i < x.size(); ++i) {
        if (paired_x[i]) continue;
        const ffpr::ItemEntry* q = find_id(y, x[i].id);
        if (q) {
            if (q->count != x[i].count)
                out.push_back({ffpr::item_label(game, x[i].id), "x" + std::to_string(x[i].count), "x" + std::to_string(q->count), "item|items"});
        } else if (!x[i].marker) {
            out.push_back({"Remove " + ffpr::item_label(game, x[i].id), "x" + std::to_string(x[i].count), "-", "item|items"});
        }
    }
    std::vector<size_t> added;   // entries only in `after` (and not retyped above)
    for (size_t i = 0; i < y.size(); ++i)
        if (!paired_y[i] && !find_id(x, y[i].id) && !y[i].marker) added.push_back(i);
    if (added.size() > kAggregateAdds) {
        // many entries at once (the test tool "Add item range by ID"): ONE row that stands for all of them (Change::count), not one row each
        out.push_back(aggregated_add("Items", y, added));
        return;
    }
    for (size_t i : added)
        // an id the pickers never offer (unknown, key item, hidden) was added by the test tool "Add item by ID"
        out.push_back({ffpr::item_offerable(game, y[i].id) ? "Add " + ffpr::item_label(game, y[i].id)
                                                           : "Add item by id " + std::to_string(y[i].id) + " (Items)",
                       "-", "x" + std::to_string(y[i].count), "item|items"});
}

ffsm::DescribeRegistrar reg_items(110, describe_items);

// The key list (userData.importantOwendItemList): the Key items screen adds / removes entries ("Add key item Bomb Ring"); an id that is not a key
// item of the game (the test tool wrote it) is described by its id.
void describe_key_items(const ffsm::game::Doc& a, const ffsm::game::Doc& b, std::vector<ffsm::Change>& out) {
    const int game = ffsm::project::active_title_index();
    std::vector<ffpr::ItemEntry> x, y;
    if (!ffpr::list_items_in(a, game, ffpr::ItemList::Key, x) || !ffpr::list_items_in(b, game, ffpr::ItemList::Key, y)) return;
    auto has = [](const std::vector<ffpr::ItemEntry>& v, int64_t id) { for (const auto& e : v) if (e.id == id) return true; return false; };
    std::vector<size_t> added;
    for (size_t i = 0; i < y.size(); ++i)
        if (!has(x, y[i].id)) added.push_back(i);
    if (added.size() > kAggregateAdds) out.push_back(aggregated_add("Key items", y, added));
    else
        for (size_t i : added) {
            if (ffpr::is_key_item(game, y[i].id)) out.push_back({"Add key item " + ffpr::key_item_name(game, y[i].id), "-", "added", "key item|key items"});
            else out.push_back({"Add item by id " + std::to_string(y[i].id) + " (Key items)", "-", "x" + std::to_string(y[i].count), "item|items"});
        }
    for (const auto& e : x)
        if (!has(y, e.id))
            out.push_back({"Remove key item " + (ffpr::is_key_item(game, e.id) ? ffpr::key_item_name(game, e.id) : "Item " + std::to_string(e.id)), "held", "-", "key item|key items"});
}

ffsm::DescribeRegistrar reg_key_items(111, describe_key_items);

}  // namespace
