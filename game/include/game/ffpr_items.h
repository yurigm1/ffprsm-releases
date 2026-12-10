// SPDX-License-Identifier: MIT
// GAME FILE: the inventory of a Pixel Remaster slot (mod area 2: items, docs/MODS_ROADMAP_FFPR.md). The editable list is
// userData.normalOwnedItemList (a JSON string holding {"target":[ "<{contentId,count}>", ... ]}); worn gear is counted inside it
// research notes rule 5). Names come from game/generated/ffpr_items.inc (the games' own master data; game/tools/gen_item_tables.py).
// Confidence tags as in the research notes: V verified on the owner's exports, H two editors agree, M one editor.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "game/game_types.h"

namespace ffpr {

constexpr uint8_t kKeyItemCategory = 6;  // KEY items (FF IV Crystal, Membership Pass...) belong in importantOwendItemList, not in the normal list: known and displayed when a save holds
                                         // them (owner round 2, issue #13), but never offered by the Add-item / type pickers and never written by add_item / set_item_type
// Stack 1..item_stack_max(game), from the games' own MAX_ITEM (game/generated/ffpr_limits.inc; see ffpr_format.h).

// One entry of a game's item table (index 0..5 = FF I..VI = project::active_title_index()).
struct ItemType {
    uint32_t id;
    const char* name;
    uint8_t category;  // 0 item, 1 weapon, 2 shield, 3 armor, 4 helmet, 5 gloves, 6 key item (kKeyItemCategory)
    uint8_t unverified = 0;  // 0 verified; 1 candidate id that another source contradicts; 2 only one source has it (research notes)
};
const std::vector<ItemType>& item_types(int game);          // the ids that have a trusted name, sorted by id; no markers
const ItemType* find_item_type(int game, int64_t id);       // nullptr: unknown or ambiguous id
// ID SAFETY (owner issue #7: a wrong content id written into a slot makes the GAME crash on load (FF I Masamune with
// another source's id 102). Flagged ids (ItemType::unverified) come from the id cross-check. TEST MODE (the generator's
// UNVERIFIED_IDS_MODE = label): every flagged id stays offered and its row shows "(id N)"; in 'hide' mode the flagged ids selected by the
// generator's mask are not offered and are refused by add_item / set_item_type. A flagged id already in a save stays displayed and editable.
bool item_offerable(int game, int64_t id);                  // in the table, not hidden by the mode, not a marker
const std::vector<ItemType>& offered_item_types(int game);  // item_types() without the hidden ids: what the pickers list
std::string item_label(int game, int64_t id);               // the name; "Name (id N)" for a flag-1 id (a conflicting candidate): list rows, pickers, details title
std::string item_alt_name(int game, int64_t id);            // the name another source gives that id ("" if none): shown in the row's detail text
bool unverified_ids_hidden();                               // the generator's mode: true = 'hide', false = 'label' (test mode)
const char* item_category_name(uint8_t category);           // "Item", "Weapon", "Shield", "Armor", "Helmet", "Gloves", "Key item"
// The five "[Empty ...]" marker items of a game: the stock holds them as the content of empty equipment slots (V: stock = 5 + copies
// worn in all six exports). Never listed for editing, never offered.
bool is_empty_marker(int game, int64_t id);
std::string item_name(int game, int64_t id);                // the table name, "Item <id>" when unknown

struct ItemEntry {
    size_t index = 0;           // position in normalOwnedItemList.target
    int64_t id = 0;
    int64_t count = 0;
    bool marker = false;        // an "[Empty ...]" marker: not editable
    bool known = false;         // id has a trusted name (and is not a marker)
    int worn = 0;               // equipment slots of all characters holding this id (equipmentList of every ownedCharacterList entry)
    int64_t worn_max_index = 0; // highest `count` among those worn entries: the game stores the instance index there (V, research notes rule 5)
    bool editable() const { return known && !marker; }
    // Lowest stack that keeps every worn copy inside the stack: the worn entries are 1..worn in the owner's saves, so max(worn, index).
    int64_t min_stack() const { int64_t m = worn > worn_max_index ? worn : worn_max_index; return m > 1 ? m : 1; }
};
// Every entry of the stock in file order, markers included. False when the slot has no readable inventory.
bool list_items(const ffsm::game::Doc& d, int game, std::vector<ItemEntry>& out);
// userData.normalOwnedItemSortIdList.target is empty (V in all fixtures). When the game has written a sort order we do not know
// whether it holds ids or positions: type changes are refused then (stack changes keep the list valid).
bool sort_list_empty(const ffsm::game::Doc& d);

// Stack of entry `index`: 1..item_stack_max(game) and not below ItemEntry::min_stack(); the entry must be editable. Changes nothing else.
bool set_item_stack(ffsm::game::Doc& d, int game, size_t index, int64_t count);
// Type (content id) of entry `index`, count unchanged. The new id must be in the game's table, not a marker, not the current id and not
// already in the stock (the game rejects duplicates, a reference editor: research notes rule 4); the sort list must be empty. An UNWORN entry may take any
// type. A WORN entry (worn > 0) may only take a type of the SAME category (weapon for weapon, armor for armor...), so that every slot that
// wears it still gets a fitting item: the stock entry and every equipmentList value of every character that holds the old id are rewritten
// to the new id together (the worn instance indices stay as they are: V, the research notes rules 5 and 5b; the references write the worn item
// as a copy of its stock entry, a reference editor). Whether the game accepts a worn type change is untested (Q11).
bool set_item_type(ffsm::game::Doc& d, int game, size_t index, int64_t new_id);
// Why set_item_type(d, game, index, new_id) would refuse ("" = it would work); for the screens' messages.
std::string item_type_problem(const ffsm::game::Doc& d, int game, size_t index, int64_t new_id);

// Adds a new entry {contentId: id, count: count} at the END of the stock (a reference editor pushes a new entry the same way). Refused:
// a marker, an id that is not in the game's table (key items are not in it), an id already in the stock, a count outside 1..item_stack_max(game),
// a non-empty sort list (the game's own order would not list the new entry: untested), a slot without a readable inventory.
bool add_item(ffsm::game::Doc& d, int game, int64_t id, int64_t count);
// Removes entry `index` of the normal list (a reference editor removes an entry when its count is set to 0). Refused: a marker, a worn entry, a non-empty
// sort list. An entry with an id that is not in our table ("locked": its stack and type stay as they are) CAN be removed: the owner needs to
// clean up the entries the "Add item by ID" test tool created.
bool remove_item(ffsm::game::Doc& d, int game, size_t index);

// ---- TEST TOOL: "Add item by ID" (owner request 2026-12-08, docs/MODS_ROADMAP_FFPR.md) ----
// Appends {contentId: id, count: 1} to the NORMAL list (userData.normalOwnedItemList) or the KEY list (userData.importantOwendItemList: the same
// entry shape in all six games, V on the exports: FF IV 71, FF V 40, FF VI 58, empty in FF I-III) for ANY id, also ids that are not in our
// table or outside the known blocks, so that the owner can test hypotheses in the game without a rebuild. Whether the game accepts the id is
// unknown: an id it does not know can make the slot unloadable (restore the backup). Refused: id outside 1..kItemIdMax, one of the game's five
// hidden empty-slot marker ids, an id already present in EITHER list (the game rejects duplicates), and (normal list only) a save that keeps
// the game's own item sort order. Not refused: unverified ids, key item ids, crash-listed ids (the screen warns).
enum class ItemList { Normal, Key };
constexpr int64_t kItemIdMax = 65535;
const char* item_list_name(ItemList l);                                  // "Items" / "Key items"
bool list_items_in(const ffsm::game::Doc& d, int game, ItemList list, std::vector<ItemEntry>& out);   // the key list has no worn entries
std::string add_by_id_problem(const ffsm::game::Doc& d, int game, int64_t id, ItemList list);          // "" = would work
bool add_item_by_id(ffsm::game::Doc& d, int game, int64_t id, ItemList list);
bool item_crashed_in_owner_test(int game, int64_t id);                   // the owner tests, result crash (the generator's FFPR_CRASH_IDS)
std::string item_label_by_id(int game, int64_t id);                      // "<name> (by id)" for an id of our table, "Unknown item (id N)" otherwise
std::string add_by_id_confirm_text(int game, int64_t id, ItemList list); // the confirmation of the screen: label, list, the crash warning, the test tool warning
// Removes entry `index` of the chosen list (the same rules as remove_item; the key list has no worn entries and no sort list).
bool remove_item_in(ffsm::game::Doc& d, int game, ItemList list, size_t index);

// ---- TEST TOOL: "Add item range by ID" (owner request 2026-12-08) ----
// Adds the ids first..last (ascending, at most kRangeAddMax per operation) to one list, each as {contentId: id, count: 1}, in ONE operation.
// It is the single-id add (add_item_by_id) applied to every id of the range in ascending order, so the resulting bytes are exactly those of
// adding the ids one by one by hand. Ids that cannot or must not be added are SKIPPED and counted, never fatal: id 0, one of the game's five
// hidden empty-slot marker ids, an id already present in EITHER list (the game rejects duplicates) and an id on the PROVEN crash list
// (item_crashed_in_owner_test: the owner would brick the slot). Everything else is added, also ids that are not in our table. The whole
// operation is refused (nothing changes) when the range itself is bad (first > last, an id above kItemIdMax or below 0, more than
// kRangeAddMax ids), when the save has no readable list, when the normal list is chosen and the save keeps the game's own item sort order, or
// when there is nothing to add.
constexpr int64_t kRangeAddMax = 128;
struct RangeAddPlan {
    std::vector<int64_t> add;       // ascending: the ids that will be added
    size_t n_zero = 0;              // skipped: id 0
    size_t n_marker = 0;            // skipped: hidden empty-slot marker ids
    size_t n_present = 0;           // skipped: already in either list
    size_t n_crash = 0;             // skipped: on the proven crash list
    std::string refuse;             // non-empty: the whole operation is refused (the reason, for the message)
    size_t skipped() const { return n_zero + n_marker + n_present + n_crash; }
};
RangeAddPlan plan_range_add(const ffsm::game::Doc& d, int game, int64_t first, int64_t last, ItemList list);
bool add_item_range(ffsm::game::Doc& d, int game, int64_t first, int64_t last, ItemList list);   // false (d unchanged) when refused
// The confirmation of the screen: how many entries, first and last id, the skips with their reasons, the test tool warning.
std::string range_add_confirm_text(int game, int64_t first, int64_t last, ItemList list, const RangeAddPlan& plan);
// "40-52, 54-65" for ascending ids (runs joined), used by the describer and the confirmation.
std::string id_runs_text(const std::vector<int64_t>& ids);

// ---- KEY ITEMS (mod area 3, docs/MODS_ROADMAP_FFPR.md) ----
// Key items live in userData.importantOwendItemList (the same entry shape {contentId, count}). The game's own master data tells which ids are key items
// (master item.txt type_id = 2; 17 / 14 / 12 / 14 / 16 / 13 ids in FF I..VI, all verified in the game by the owner).
// Names: game/generated/ffpr_key_items.inc (game/tools/gen_key_items.py, from the games' own text). Descriptions are publisher text in
// the optional private game/generated/ffpr_key_item_descriptions.inc (the public source ships names only; the build stays valid without it).
// The game files an item under its own tab by the item's type, so a key item added to either list shows under Key items; the screen writes
// to the key list.
struct KeyItemType {
    uint32_t id;
    const char* name;
};
const std::vector<KeyItemType>& key_item_types(int game);          // the key items of the game, sorted by id
const KeyItemType* find_key_item_type(int game, int64_t id);       // nullptr: not a key item of this game
bool is_key_item(int game, int64_t id);
std::string key_item_name(int game, int64_t id);                   // the game's name; "Item <id>" for an id that is not a key item of the game
const char* key_item_description(int game, int64_t id);            // the publisher's text; "" when the private descriptions table is absent
// Why add_key_item would refuse ("" = it would work): the id must be a key item of this game and must not be in EITHER list (the game rejects the
// same id twice), the save needs a readable key list. The sort list of the normal list does not apply to the key list.
std::string add_key_item_problem(const ffsm::game::Doc& d, int game, int64_t id);
// Appends {contentId: id, count: 1} to importantOwendItemList (the same entry the test tool writes). Nothing else changes.
bool add_key_item(ffsm::game::Doc& d, int game, int64_t id);
// Removes entry `index` of the key list (remove_item_in(Key)): an unknown id in the list can be removed too.
bool remove_key_item(ffsm::game::Doc& d, int game, size_t index);
// The warning every key item confirmation carries.
const char* key_item_warning();
std::string add_key_item_confirm_text(int game, int64_t id);       // name, description, the warning
std::string remove_key_item_confirm_text(int game, int64_t id);


}  // namespace ffpr
