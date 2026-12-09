// SPDX-License-Identifier: MIT
// GAME FILE: description, prices, stats, effects and equip lists of the items (Items screen, Minus page). Data: game/generated/
// ffpr_item_details.inc (game/tools/gen_item_details.py from the master data tsv files: decoded from the games' own master
// tables. Pure functions: host tested.
#pragma once
#include <cstdint>
#include <string>

namespace ffpr {

struct ItemDetail {
    uint32_t id;
    const char *desc;
    int32_t buy, sell;  // Gil, -1 = none
    const char *atk, *acc, *crit, *def, *mdef, *eva, *meva, *weight;  // text ("9", "4%"); "" = none
    const char *elemental, *status, *bonuses, *special, *equip;
    char conf;          // always 'H': the data is decoded from the games' own master tables (the NSP pipeline, master_details.py)
    bool two_handed;
};
// game 0..5 = FF I..VI. nullptr: the entry has no data (a few markers / unknown ids).
const ItemDetail* find_item_detail(int game, int64_t id);

// "Item", "Weapon", "Shield", "Armor", "Helmet", "Gloves"; categories 5 differ per game ("Gloves / accessory" in FF IV and V, "Relic" in FF VI).
std::string item_category_label(int game, uint8_t category);

struct ItemSaveFacts {   // what the open save says about the entry (optional part of the page)
    bool present = false;
    int64_t count = 0;
    int worn = 0;
};
// The Minus page: name, category line, description, stat lines, effects, equip list, prices, "source unverified" for conf L, and the
// save facts. Rows without data are left out; the raw content id is never shown. Entries without data show name, category and save facts.
std::string item_details_text(int game, int64_t id, const std::string& name, uint8_t category, const ItemSaveFacts& facts);
// Short right-hand text for the pickers: "Weapon, ATK 9" / "Armor, DEF 4" / "Item, 40 Gil".
std::string item_brief(int game, int64_t id, uint8_t category);

}  // namespace ffpr
