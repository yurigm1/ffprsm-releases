// SPDX-License-Identifier: MIT
// GAME FILE: item tables and the inventory edit functions (see game/include/game/ffpr_items.h).
#include "game/ffpr_items.h"

#include <algorithm>

#include "game/ffpr_format.h"

namespace ffpr {

namespace {

struct AltName {
    uint32_t id;
    const char* name;   // the name another source gives this id (label only); {0, nullptr} ends a list
};

#define FFPR_HIDE_MASK(m) constexpr uint8_t kHideMask = (m);   // UNVERIFIED_IDS_MODE: flags that keep an id out of the pickers (0 = label mode)
#define FFPR_EMPTY_IDS(g, ...) const int kEmpty##g[] = {__VA_ARGS__};
#define FFPR_CRASH_IDS(g, ...) const int kCrash##g[] = {__VA_ARGS__};
#define FFPR_ITEMS_BEGIN(g) const ItemType kItems##g[] = {
#define FFPR_ITEMS_END(g) };
#define FFPR_ALTS_BEGIN(g) const AltName kAlts##g[] = {
#define FFPR_ALTS_END(g) {0, nullptr}};
#include "../generated/ffpr_items.inc"
#undef FFPR_HIDE_MASK
#undef FFPR_EMPTY_IDS
#undef FFPR_CRASH_IDS
#undef FFPR_ITEMS_BEGIN
#undef FFPR_ITEMS_END
#undef FFPR_ALTS_BEGIN
#undef FFPR_ALTS_END

#define FFPR_KEYS_BEGIN(g) const KeyItemType kKeys##g[] = {
#define FFPR_KEY(id, name) {id, name},
#define FFPR_KEYS_END(g) };
#include "../generated/ffpr_key_items.inc"
#undef FFPR_KEYS_BEGIN
#undef FFPR_KEY
#undef FFPR_KEYS_END

// LITE BUILD: the key item descriptions are the publisher's text, not part of the public source. The private table is optional; without
// it the build is a lite build and the confirmations show the name and the warning only.
struct KeyDesc {
    uint32_t id;
    const char* description;
};
#if __has_include("../generated/ffpr_key_item_descriptions.inc")
#define FFPR_KEY_DESCS_BEGIN(g) const KeyDesc kKeyDescs##g[] = {
#define FFPR_KEY_DESC(id, desc) {id, desc},
#define FFPR_KEY_DESCS_END(g) };
#include "../generated/ffpr_key_item_descriptions.inc"
#undef FFPR_KEY_DESCS_BEGIN
#undef FFPR_KEY_DESC
#undef FFPR_KEY_DESCS_END
#define KD(g) {kKeyDescs##g, sizeof(kKeyDescs##g) / sizeof(kKeyDescs##g[0])}
#else
#define KD(g) {nullptr, 0}
#endif

struct KeyTable {
    const KeyItemType* items;
    size_t count;
};
#define KT(g) {kKeys##g, sizeof(kKeys##g) / sizeof(kKeys##g[0])}
const KeyTable kKeyTables[6] = {KT(1), KT(2), KT(3), KT(4), KT(5), KT(6)};
#undef KT

struct KeyDescTable {
    const KeyDesc* rows;
    size_t count;
};
const KeyDescTable kKeyDescTables[6] = {KD(1), KD(2), KD(3), KD(4), KD(5), KD(6)};
#undef KD

struct GameTables {
    const ItemType* items;
    size_t item_count;
    const int* empty;
    size_t empty_count;
    const AltName* alts;
    const int* crash;     // ids that crashed the game in the owner's tests (a lone 0 = none)
    size_t crash_count;
};
#define GT(g) {kItems##g, sizeof(kItems##g) / sizeof(kItems##g[0]), kEmpty##g, sizeof(kEmpty##g) / sizeof(kEmpty##g[0]), kAlts##g, kCrash##g, sizeof(kCrash##g) / sizeof(kCrash##g[0])}
const GameTables kTables[6] = {GT(1), GT(2), GT(3), GT(4), GT(5), GT(6)};
#undef GT

const GameTables* tables(int game) { return game >= 0 && game < 6 ? &kTables[game] : nullptr; }

// ---- the nested JSON ----
// userData (string) -> normalOwnedItemList (string) -> target[] (strings) -> {"contentId","count"}
struct Inv {
    JVal ud, list;
    bool ok = false;
    const char* key = "normalOwnedItemList";   // the list this Inv holds: normalOwnedItemList or (test tool) importantOwendItemList
};

const char* list_key(ItemList l) { return l == ItemList::Key ? "importantOwendItemList" : "normalOwnedItemList"; }

bool open_inv(const ffsm::game::Doc& d, Inv& inv, ItemList which = ItemList::Normal) {
    inv = Inv();
    inv.key = list_key(which);
    if (!nested(d.root, "userData", inv.ud)) return false;
    if (!nested(inv.ud, inv.key, inv.list)) return false;
    const JVal* t = inv.list.get("target");
    if (!t || t->type != JVal::Arr) return false;
    for (const auto& e : t->items) {
        JVal v; std::string err;
        if (!e.is_str() || !json_parse(e.s, v, err) || !v.is_obj()) return false;
        const JVal *id = v.get("contentId"), *c = v.get("count");
        if (!id || id->type != JVal::Num || !c || c->type != JVal::Num) return false;
    }
    inv.ok = true;
    return true;
}

// Dumps the edited lists back through the string levels (normalOwnedItemList -> userData -> root).
bool commit_inv(ffsm::game::Doc& d, Inv& inv) {
    JVal* lst = inv.ud.get(inv.key);
    if (!lst) return false;
    lst->s = json_dump(inv.list);
    JVal* ud = d.root.get("userData");
    if (!ud) return false;
    ud->s = json_dump(inv.ud);
    return true;
}

// Writes the edited entry back. entry_text: the new text of target[index].
bool store_inv(ffsm::game::Doc& d, Inv& inv, size_t index, const std::string& entry_text) {
    JVal* t = inv.list.get("target");
    if (!t || index >= t->items.size()) return false;
    t->items[index].s = entry_text;
    return commit_inv(d, inv);
}

// Rewrites every worn entry {contentId: from} of every character to `to` (count, the instance index, stays). Returns how many entries it
// changed, -1 when the characters cannot be read. Only the strings that change are re-dumped (the others stay byte for byte).
int rewrite_worn(JVal& ud, int64_t from, int64_t to) {
    JVal* clv = ud.get("ownedCharacterList");
    if (!clv || !clv->is_str()) return -1;
    JVal cl; std::string err;
    if (!json_parse(clv->s, cl, err) || !cl.is_obj()) return -1;
    JVal* tg = cl.get("target");
    if (!tg || tg->type != JVal::Arr) return -1;
    int changed = 0;
    for (auto& cs : tg->items) {
        JVal c;
        if (!cs.is_str() || !json_parse(cs.s, c, err) || !c.is_obj()) return -1;
        JVal* eqv = c.get("equipmentList");
        if (!eqv || !eqv->is_str()) continue;
        JVal eq;
        if (!json_parse(eqv->s, eq, err) || !eq.is_obj()) return -1;
        JVal* vals = eq.get("values");
        if (!vals || vals->type != JVal::Arr) continue;
        int here = 0;
        for (auto& vs : vals->items) {
            JVal v;
            if (!vs.is_str() || !json_parse(vs.s, v, err) || !v.is_obj()) return -1;
            JVal* id = v.get("contentId");
            if (!id || id->type != JVal::Num || id->as_int() != from) continue;
            id->s = std::to_string(to);
            vs.s = json_dump(v);
            ++here;
        }
        if (!here) continue;
        eqv->s = json_dump(eq);
        cs.s = json_dump(c);
        changed += here;
    }
    if (changed) clv->s = json_dump(cl);
    return changed;
}

// worn[id] = {entries, max index} over every character's equipmentList
void collect_worn(const JVal& ud, std::vector<std::pair<int64_t, int64_t>>& worn) {  // (contentId, count) of every worn entry
    JVal cl;
    if (!nested(ud, "ownedCharacterList", cl)) return;
    const JVal* tg = cl.get("target");
    if (!tg) return;
    for (const auto& cs : tg->items) {
        JVal c; std::string err;
        if (!cs.is_str() || !json_parse(cs.s, c, err)) continue;
        JVal eq;
        if (!nested(c, "equipmentList", eq)) continue;
        const JVal* vals = eq.get("values");
        if (!vals) continue;
        for (const auto& vs : vals->items) {
            JVal v;
            if (!vs.is_str() || !json_parse(vs.s, v, err)) continue;
            const JVal *id = v.get("contentId"), *cnt = v.get("count");
            if (id && cnt) worn.push_back({id->as_int(), cnt->as_int()});
        }
    }
}

}  // namespace

const std::vector<ItemType>& item_types(int game) {
    static std::vector<ItemType> cache[6];
    static bool built = false;
    if (!built) {
        for (int g = 0; g < 6; ++g) cache[g].assign(kTables[g].items, kTables[g].items + kTables[g].item_count);
        built = true;
    }
    static const std::vector<ItemType> none;
    return game >= 0 && game < 6 ? cache[game] : none;
}

bool item_hidden(const ItemType& t) { return (t.unverified & kHideMask) != 0; }
bool unverified_ids_hidden() { return kHideMask != 0; }

const std::vector<ItemType>& offered_item_types(int game) {
    static std::vector<ItemType> cache[6];
    static bool built = false;
    if (!built) {
        for (int g = 0; g < 6; ++g)
            for (const ItemType& t : item_types(g))
                if (!item_hidden(t) && t.category != kKeyItemCategory) cache[g].push_back(t);
        built = true;
    }
    static const std::vector<ItemType> none;
    return game >= 0 && game < 6 ? cache[game] : none;
}

bool item_offerable(int game, int64_t id) {
    const ItemType* t = find_item_type(game, id);
    return t && !item_hidden(*t) && t->category != kKeyItemCategory && !is_empty_marker(game, id);
}

std::string item_label(int game, int64_t id) {
    const ItemType* t = find_item_type(game, id);
    if (!t) return "Item " + std::to_string(id);
    if (!(t->unverified & 1)) return t->name;   // verified, or single-source (silent): the plain name
    return std::string(t->name) + " (id " + std::to_string(id) + ")";   // short on purpose: the picker columns cut long labels
}

std::string item_alt_name(int game, int64_t id) {
    const ItemType* t = find_item_type(game, id);
    const GameTables* g = tables(game);
    if (!t || !g || !(t->unverified & 1)) return "";
    for (const AltName* a = g->alts; a->name; ++a)
        if (a->id == t->id) return a->name;
    return "";
}

const ItemType* find_item_type(int game, int64_t id) {
    const GameTables* t = tables(game);
    if (!t || id < 0) return nullptr;
    const ItemType* b = t->items;
    const ItemType* e = t->items + t->item_count;
    const ItemType* it = std::lower_bound(b, e, id, [](const ItemType& x, int64_t v) { return static_cast<int64_t>(x.id) < v; });
    return it != e && static_cast<int64_t>(it->id) == id ? it : nullptr;
}

const char* item_category_name(uint8_t c) {
    static const char* const n[] = {"Item", "Weapon", "Shield", "Armor", "Helmet", "Gloves", "Key item"};
    return c < 7 ? n[c] : "Item";
}

bool is_empty_marker(int game, int64_t id) {
    const GameTables* t = tables(game);
    if (!t) return false;
    for (size_t i = 0; i < t->empty_count; ++i)
        if (t->empty[i] == id) return true;
    return false;
}

std::string item_name(int game, int64_t id) {
    if (const ItemType* t = find_item_type(game, id)) return t->name;
    return "Item " + std::to_string(id);
}

bool list_items_in(const ffsm::game::Doc& d, int game, ItemList list, std::vector<ItemEntry>& out) {
    out.clear();
    Inv inv;
    if (!tables(game) || !open_inv(d, inv, list)) return false;
    std::vector<std::pair<int64_t, int64_t>> worn;
    if (list == ItemList::Normal) collect_worn(inv.ud, worn);   // the key list has no worn entries
    const JVal* t = inv.list.get("target");
    for (size_t i = 0; i < t->items.size(); ++i) {
        JVal v; std::string err;
        json_parse(t->items[i].s, v, err);
        ItemEntry e;
        e.index = i;
        e.id = v.get("contentId")->as_int();
        e.count = v.get("count")->as_int();
        e.marker = is_empty_marker(game, e.id);
        e.known = !e.marker && find_item_type(game, e.id) != nullptr;
        for (const auto& w : worn)
            if (w.first == e.id) { ++e.worn; e.worn_max_index = std::max(e.worn_max_index, w.second); }
        out.push_back(e);
    }
    return true;
}

bool list_items(const ffsm::game::Doc& d, int game, std::vector<ItemEntry>& out) { return list_items_in(d, game, ItemList::Normal, out); }

const char* item_list_name(ItemList l) { return l == ItemList::Key ? "Key items" : "Items"; }

bool sort_list_empty(const ffsm::game::Doc& d) {
    JVal ud, sl;
    if (!nested(d.root, "userData", ud) || !nested(ud, "normalOwnedItemSortIdList", sl)) return false;
    const JVal* t = sl.get("target");
    return t && t->type == JVal::Arr && t->items.empty();
}

bool set_item_stack(ffsm::game::Doc& d, int game, size_t index, int64_t count) {
    if (count < 1 || count > item_stack_max(game)) return false;
    std::vector<ItemEntry> items;
    if (!list_items(d, game, items) || index >= items.size()) return false;
    const ItemEntry& e = items[index];
    if (!e.editable() || count < e.min_stack()) return false;
    Inv inv;
    if (!open_inv(d, inv)) return false;
    JVal entry; std::string err;
    if (!json_parse(inv.list.get("target")->items[index].s, entry, err)) return false;
    entry.get("count")->s = std::to_string(count);
    return store_inv(d, inv, index, json_dump(entry));
}

std::string item_type_problem(const ffsm::game::Doc& d, int game, size_t index, int64_t new_id) {
    std::vector<ItemEntry> items;
    if (!list_items(d, game, items) || index >= items.size()) return "This save has no readable item list.";
    const ItemEntry& e = items[index];
    if (e.marker) return "That entry stands for an empty equipment slot.";
    if (!e.known) return "Item " + std::to_string(e.id) + " is not in the name table of this game, so it is locked.";
    if (new_id == e.id) return "That is already this item's type.";
    const ItemType* to = find_item_type(game, new_id);
    if (!to || is_empty_marker(game, new_id)) return "That type is not in the game's item table.";
    if (to->category == kKeyItemCategory) return item_name(game, new_id) + " is a key item: the game keeps key items in another list, so it cannot be created in the normal item list.";
    if (item_hidden(*to)) return item_name(game, new_id) + " is not verified for this game yet (its id is doubtful: a wrong id makes the game crash on load).";
    for (const auto& o : items)
        if (o.id == new_id) return item_name(game, new_id) + " is already in this save (two entries never hold the same item): change its stack there.";
    if (!sort_list_empty(d)) return "This save keeps the game's own item sort order. Changing a type there is not tested: only the stack can be changed.";
    if (e.worn > 0) {
        const ItemType* from = find_item_type(game, e.id);
        if (!from || from->category != to->category)
            return item_name(game, e.id) + " is worn by " + std::to_string(e.worn) + " slot(s): a worn item can only become another " +
                   std::string(item_category_name(from ? from->category : 0)) + " (take it off in the game for other changes).";
    }
    return "";
}

bool set_item_type(ffsm::game::Doc& d, int game, size_t index, int64_t new_id) {
    if (!item_type_problem(d, game, index, new_id).empty()) return false;
    std::vector<ItemEntry> items;
    if (!list_items(d, game, items)) return false;
    const ItemEntry& e = items[index];
    Inv inv;
    if (!open_inv(d, inv)) return false;
    JVal entry; std::string err;
    if (!json_parse(inv.list.get("target")->items[index].s, entry, err)) return false;
    entry.get("contentId")->s = std::to_string(new_id);
    if (e.worn > 0 && rewrite_worn(inv.ud, e.id, new_id) != e.worn) return false;   // nothing was stored yet: the Doc is unchanged
    return store_inv(d, inv, index, json_dump(entry));
}

bool add_item(ffsm::game::Doc& d, int game, int64_t id, int64_t count) {
    if (count < 1 || count > item_stack_max(game)) return false;
    if (!item_offerable(game, id)) return false;   // unknown, marker or unverified id: never written (a wrong id bricks the slot)
    std::vector<ItemEntry> items;
    if (!list_items(d, game, items)) return false;
    for (const auto& o : items)
        if (o.id == id) return false;
    if (!sort_list_empty(d)) return false;
    Inv inv;
    if (!open_inv(d, inv)) return false;
    JVal entry;
    entry.type = JVal::Obj;
    entry.keys = {"contentId", "count"};
    entry.items = {JVal::number(std::to_string(id)), JVal::number(std::to_string(count))};
    inv.list.get("target")->items.push_back(JVal::string(json_dump(entry)));
    return commit_inv(d, inv);
}

bool remove_item_in(ffsm::game::Doc& d, int game, ItemList list, size_t index) {
    std::vector<ItemEntry> items;
    if (!list_items_in(d, game, list, items) || index >= items.size()) return false;
    const ItemEntry& e = items[index];
    if (e.marker || e.worn > 0) return false;                       // locked (unknown id) entries ARE removable: test entries must be cleanable
    if (list == ItemList::Normal && !sort_list_empty(d)) return false;
    Inv inv;
    if (!open_inv(d, inv, list)) return false;
    JVal* t = inv.list.get("target");
    t->items.erase(t->items.begin() + static_cast<std::ptrdiff_t>(index));
    return commit_inv(d, inv);
}

bool remove_item(ffsm::game::Doc& d, int game, size_t index) { return remove_item_in(d, game, ItemList::Normal, index); }

bool item_crashed_in_owner_test(int game, int64_t id) {
    const GameTables* t = tables(game);
    if (!t || id <= 0) return false;
    for (size_t i = 0; i < t->crash_count; ++i)
        if (t->crash[i] == id) return true;
    return false;
}

std::string item_label_by_id(int game, int64_t id) {
    if (const ItemType* t = find_item_type(game, id)) return std::string(t->name) + " (by id)";
    return "Unknown item (id " + std::to_string(id) + ")";
}

std::string add_by_id_problem(const ffsm::game::Doc& d, int game, int64_t id, ItemList list) {
    if (!tables(game)) return "Unknown game.";
    if (id < 1 || id > kItemIdMax) return "The id must be between 1 and " + std::to_string(kItemIdMax) + ".";
    if (is_empty_marker(game, id))
        return "Id " + std::to_string(id) + " is one of the five hidden empty-slot entries of this game: they are real entries and are never created or duplicated.";
    std::vector<ItemEntry> normal, key;
    if (!list_items_in(d, game, ItemList::Normal, normal)) return "This save has no readable item list.";
    const bool key_ok = list_items_in(d, game, ItemList::Key, key);
    if (list == ItemList::Key && !key_ok) return "This save has no readable key item list.";
    for (const auto& e : normal)
        if (e.id == id) return "Id " + std::to_string(id) + " is already in this save (Items): the game rejects the same id twice.";
    for (const auto& e : key)
        if (e.id == id) return "Id " + std::to_string(id) + " is already in this save (Key items): the game rejects the same id twice.";
    if (list == ItemList::Normal && !sort_list_empty(d))
        return "This save keeps the game's own item sort order. Adding an entry there is not tested.";
    return "";
}

bool add_item_by_id(ffsm::game::Doc& d, int game, int64_t id, ItemList list) {
    if (!add_by_id_problem(d, game, id, list).empty()) return false;
    Inv inv;
    if (!open_inv(d, inv, list)) return false;
    JVal entry;
    entry.type = JVal::Obj;
    entry.keys = {"contentId", "count"};
    entry.items = {JVal::number(std::to_string(id)), JVal::number("1")};
    inv.list.get("target")->items.push_back(JVal::string(json_dump(entry)));
    return commit_inv(d, inv);
}

std::string id_runs_text(const std::vector<int64_t>& ids) {
    std::string out;
    for (size_t i = 0; i < ids.size();) {
        size_t j = i;
        while (j + 1 < ids.size() && ids[j + 1] == ids[j] + 1) ++j;
        if (!out.empty()) out += ", ";
        out += std::to_string(ids[i]);
        if (j > i) out += "-" + std::to_string(ids[j]);
        i = j + 1;
    }
    return out;
}

RangeAddPlan plan_range_add(const ffsm::game::Doc& d, int game, int64_t first, int64_t last, ItemList list) {
    RangeAddPlan p;
    if (!tables(game)) { p.refuse = "Unknown game."; return p; }
    if (first < 0 || last < 0 || first > kItemIdMax || last > kItemIdMax) { p.refuse = "The ids must be between 1 and " + std::to_string(kItemIdMax) + "."; return p; }
    if (last < first) { p.refuse = "The last id (" + std::to_string(last) + ") must not be below the first (" + std::to_string(first) + ")."; return p; }
    if (last - first + 1 > kRangeAddMax) {
        p.refuse = "A range may hold at most " + std::to_string(kRangeAddMax) + " ids (asked: " + std::to_string(last - first + 1) + ").";
        return p;
    }
    std::vector<ItemEntry> normal, key;
    if (!list_items_in(d, game, ItemList::Normal, normal)) { p.refuse = "This save has no readable item list."; return p; }
    const bool key_ok = list_items_in(d, game, ItemList::Key, key);
    if (list == ItemList::Key && !key_ok) { p.refuse = "This save has no readable key item list."; return p; }
    if (list == ItemList::Normal && !sort_list_empty(d)) { p.refuse = "This save keeps the game's own item sort order. Adding entries there is not tested."; return p; }
    auto held = [&](int64_t id) {
        for (const auto& e : normal) if (e.id == id) return true;
        for (const auto& e : key) if (e.id == id) return true;
        return false;
    };
    for (int64_t id = first; id <= last; ++id) {
        if (id < 1) ++p.n_zero;
        else if (is_empty_marker(game, id)) ++p.n_marker;
        else if (held(id)) ++p.n_present;
        else if (item_crashed_in_owner_test(game, id)) ++p.n_crash;
        else p.add.push_back(id);
    }
    if (p.add.empty()) {
        p.refuse = "Nothing to add: all " + std::to_string(last - first + 1) + " ids are skipped (" + std::to_string(p.n_present) + " already in the save, " +
                   std::to_string(p.n_crash) + " known to crash the game, " + std::to_string(p.n_marker) + " hidden empty-slot entries" +
                   (p.n_zero ? ", id 0" : "") + ").";
    }
    return p;
}

bool add_item_range(ffsm::game::Doc& d, int game, int64_t first, int64_t last, ItemList list) {
    const RangeAddPlan p = plan_range_add(d, game, first, last, list);
    if (!p.refuse.empty() || p.add.empty()) return false;
    ffsm::game::Doc work = d;   // all or nothing
    for (int64_t id : p.add)
        if (!add_item_by_id(work, game, id, list)) return false;   // the single-id add: the same bytes as adding by hand one after the other
    d = work;
    return true;
}

std::string range_add_confirm_text(int game, int64_t first, int64_t last, ItemList list, const RangeAddPlan& p) {
    (void)game;
    std::string t = "Add " + std::to_string(p.add.size()) + " entries to " + (list == ItemList::Normal ? "the item list" : item_list_name(list)) + ", ids " + std::to_string(first) + " to " +
                    std::to_string(last) + " (each count 1, in ascending order)?\n";
    if (!p.add.empty()) t += "Ids: " + id_runs_text(p.add) + "\n";
    if (p.skipped()) {
        t += "\n" + std::to_string(p.skipped()) + " ids are skipped:";
        if (p.n_present) t += "\n- " + std::to_string(p.n_present) + " already in this save (the game rejects the same id twice)";
        if (p.n_crash) t += "\n- " + std::to_string(p.n_crash) + " ids skipped: known to crash the game";
        if (p.n_marker) t += "\n- " + std::to_string(p.n_marker) + (p.n_marker == 1 ? " hidden empty-slot entry" : " hidden empty-slot entries");
        if (p.n_zero) t += "\n- id 0";
        t += "\n";
    }
    t += "\nTest tool: an id the game does not know can make this slot unloadable (the game crashes when loading it). "
         "The app backs up all saves first: restore the backup from the Restore tab.\n\n"
         "Nothing is written until you use the write row of the slot.";
    return t;
}

std::string add_by_id_confirm_text(int game, int64_t id, ItemList list) {
    std::string t = "Add " + item_label_by_id(game, id) + " to " + (list == ItemList::Normal ? "the item list" : item_list_name(list)) + " as a new entry (count 1)?\n\n";
    if (item_crashed_in_owner_test(game, id)) t += "This id crashed the game in an earlier test.\n\n";
    t += "Test tool: an id the game does not know can make this slot unloadable (the game crashes when loading it). "
         "The app backs up all saves first: restore the backup from the Restore tab.\n\n"
         "Nothing is written until you use the write row of the slot.";
    return t;
}

// ---- key items ----
const std::vector<KeyItemType>& key_item_types(int game) {
    static std::vector<KeyItemType> cache[6];
    static bool built[6] = {false, false, false, false, false, false};
    static const std::vector<KeyItemType> none;
    if (game < 0 || game >= 6) return none;
    if (!built[game]) {
        cache[game].assign(kKeyTables[game].items, kKeyTables[game].items + kKeyTables[game].count);
        std::sort(cache[game].begin(), cache[game].end(), [](const KeyItemType& a, const KeyItemType& b) { return a.id < b.id; });
        built[game] = true;
    }
    return cache[game];
}

const KeyItemType* find_key_item_type(int game, int64_t id) {
    for (const auto& k : key_item_types(game))
        if (static_cast<int64_t>(k.id) == id) return &k;
    return nullptr;
}

bool is_key_item(int game, int64_t id) { return find_key_item_type(game, id) != nullptr; }

std::string key_item_name(int game, int64_t id) {
    const KeyItemType* k = find_key_item_type(game, id);
    return k ? std::string(k->name) : "Item " + std::to_string(id);
}

const char* key_item_description(int game, int64_t id) {
    if (game < 0 || game >= 6) return "";
    const KeyDescTable& t = kKeyDescTables[game];
    for (size_t i = 0; i < t.count; ++i)
        if (static_cast<int64_t>(t.rows[i].id) == id && t.rows[i].description) return t.rows[i].description;
    return "";
}

std::string add_key_item_problem(const ffsm::game::Doc& d, int game, int64_t id) {
    if (!tables(game)) return "Unknown game.";
    if (!is_key_item(game, id)) return "Item " + std::to_string(id) + " is not a key item of this game.";
    return add_by_id_problem(d, game, id, ItemList::Key);   // not a marker, not in either list, readable key list
}

bool add_key_item(ffsm::game::Doc& d, int game, int64_t id) {
    if (!add_key_item_problem(d, game, id).empty()) return false;
    return add_item_by_id(d, game, id, ItemList::Key);
}

bool remove_key_item(ffsm::game::Doc& d, int game, size_t index) { return remove_item_in(d, game, ItemList::Key, index); }

const char* key_item_warning() {
    return "Key items drive story events: adding or removing one can block the story or leave the game in a state it was not designed for. "
           "The app backs up all saves first; restore the backup from the Restore tab.";
}

std::string add_key_item_confirm_text(int game, int64_t id) {
    std::string t = "Add the key item " + key_item_name(game, id) + " to this save?\n";
    const char* desc = key_item_description(game, id);
    if (desc && desc[0]) t += "\n" + std::string(desc) + "\n";
    t += "\n" + std::string(key_item_warning()) + "\n\nNothing is written until you use the write row of the slot.";
    return t;
}

std::string remove_key_item_confirm_text(int game, int64_t id) {
    std::string t = "Remove the key item " + key_item_name(game, id) + " from this save?\n\n" + key_item_warning() + "\n\nNothing is written until you use the write row of the slot.";
    return t;
}


}  // namespace ffpr
