// SPDX-License-Identifier: MIT
// GAME FILE: see game/include/game/ffpr_item_details.h.
#include "game/ffpr_item_details.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "game/ffpr_items.h"

namespace ffpr {

namespace {

// LITE BUILD: the item details table (descriptions, stats, equip lists, prices) is the publisher's text, decoded from the games' own
// master data. It is NOT part of the public source because of potential rights issues, so game/generated/ffpr_item_details.inc is
// absent there and an EMPTY table is compiled instead: find_item_detail() returns null and the Minus page shows the name, the
// category and the facts of the save only. You can generate the full table from your own copy of the game (the NSP pipeline in
// docs/kb/tools/nsp, then game/tools/gen_item_details.py), or read the information in the game itself.
#if __has_include("../generated/ffpr_item_details.inc")
#define FFPR_DETAILS_BEGIN(g) const ItemDetail kDetails##g[] = {
#define FFPR_DETAILS_END(g) };
#define FFPR_DETAIL(id, desc, buy, sell, atk, acc, crit, def, mdef, eva, meva, weight, elemental, status, bonuses, special, equip, conf, two) \
    {id, desc, buy, sell, atk, acc, crit, def, mdef, eva, meva, weight, elemental, status, bonuses, special, equip, conf, two != 0},
#include "../generated/ffpr_item_details.inc"
#undef FFPR_DETAILS_BEGIN
#undef FFPR_DETAILS_END
#undef FFPR_DETAIL
#define TB(g) {kDetails##g, sizeof(kDetails##g) / sizeof(kDetails##g[0])}
#else
#define TB(g) {nullptr, 0}
#endif

struct Table {
    const ItemDetail* rows;
    size_t n;
};
const Table kTables[6] = {TB(1), TB(2), TB(3), TB(4), TB(5), TB(6)};
#undef TB

bool has(const char* s) { return s && *s; }

std::string with_commas(int64_t v) {
    std::string d = std::to_string(v), out;
    for (size_t i = 0; i < d.size(); ++i) {
        if (i && (d.size() - i) % 3 == 0) out += ',';
        out += d[i];
    }
    return out;
}

// Rough number of lines a block takes in the message box (about 56 characters per line).
size_t est_lines(const std::string& s) {
    size_t lines = 1, col = 0;
    for (char c : s) {
        if (c == '\n') { ++lines; col = 0; }
        else if (++col > 56) { ++lines; col = 0; }
    }
    return lines;
}

}  // namespace

const ItemDetail* find_item_detail(int game, int64_t id) {
    if (game < 0 || game > 5) return nullptr;
    const Table& t = kTables[game];
    const ItemDetail* end = t.rows + t.n;
    const ItemDetail* it = std::lower_bound(t.rows, end, id, [](const ItemDetail& d, int64_t v) { return static_cast<int64_t>(d.id) < v; });
    return it != end && static_cast<int64_t>(it->id) == id ? it : nullptr;
}

std::string item_category_label(int game, uint8_t category) {
    if (category == 5) {
        if (game == 5) return "Relic";
        if (game == 3 || game == 4) return "Gloves / accessory";
    }
    return item_category_name(category);
}

std::string item_details_text(int game, int64_t id, const std::string& name, uint8_t category, const ItemSaveFacts& facts) {
    const ItemDetail* d = find_item_detail(game, id);
    std::string head = name + "\n" + item_category_label(game, category);
    if (d && d->two_handed) head += ", two-handed";

    std::vector<std::string> blocks;   // separated by a blank line in the page; the facts block is last and never trimmed
    if (d) {
        if (has(d->desc)) blocks.push_back(d->desc);
        std::string stats;
        auto add = [&stats](const char* label, const char* v) {
            if (!has(v)) return;
            if (!stats.empty()) stats += "   ";
            stats += std::string(label) + " " + v;
        };
        add("ATK", d->atk); add("ACC", d->acc); add("Crit", d->crit);
        add("DEF", d->def); add("M.DEF", d->mdef); add("EVA", d->eva); add("M.EVA", d->meva); add("Weight", d->weight);
        if (!stats.empty()) blocks.push_back(stats);
        std::string fx;
        auto row = [&fx](const char* label, const char* v) {
            if (!has(v)) return;
            if (!fx.empty()) fx += "\n";
            fx += std::string(label) + ": " + v;
        };
        row("Element", d->elemental); row("Status", d->status); row("Bonuses", d->bonuses); row("Effect", d->special);
        if (!fx.empty()) blocks.push_back(fx);
        if (has(d->equip)) blocks.push_back(std::string("Equip: ") + d->equip);
        std::string price;
        if (d->buy >= 0) price = "Buy " + with_commas(d->buy) + " Gil";
        if (d->sell >= 0) price += (price.empty() ? "" : ", ") + std::string("sell ") + with_commas(d->sell) + " Gil";
        if (!price.empty()) blocks.push_back("Price: " + price);
        if (d->conf == 'L') blocks.push_back("(source unverified)");
    }
    std::string save;
    if (facts.present) save = "In this save: x" + std::to_string(facts.count) + (facts.worn ? ", worn " + std::to_string(facts.worn) + " time(s)" : "");

    // fit the message box (about 16 lines): shorten the longest blocks first, never the head or the save facts
    const size_t kMaxLines = 16;
    auto total = [&]() {
        size_t n = est_lines(head) + (save.empty() ? 0 : 2 + est_lines(save));
        for (const auto& b : blocks) n += 1 + est_lines(b);
        return n;
    };
    while (total() > kMaxLines) {
        auto longest = std::max_element(blocks.begin(), blocks.end(), [](const std::string& a, const std::string& b) { return a.size() < b.size(); });
        if (longest == blocks.end() || longest->size() < 60) break;
        longest->resize(longest->size() > 80 ? longest->size() - 40 : longest->size() - 10);
        while (!longest->empty() && longest->back() == ' ') longest->pop_back();
        if (longest->size() < 4 || longest->compare(longest->size() - 3, 3, "...") != 0) *longest += "...";
    }
    std::string out = head;
    for (const auto& b : blocks) out += "\n\n" + b;
    if (!save.empty()) out += "\n\n" + save;
    return out;
}

std::string item_brief(int game, int64_t id, uint8_t category) {
    std::string s = item_category_label(game, category);
    const ItemDetail* d = find_item_detail(game, id);
    if (!d) return s;
    if (has(d->atk)) s += std::string(", ATK ") + d->atk;
    else if (has(d->def)) s += std::string(", DEF ") + d->def;
    else if (d->buy >= 0) s += ", " + with_commas(d->buy) + " Gil";
    return s;
}

}  // namespace ffpr
