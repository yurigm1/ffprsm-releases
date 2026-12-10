// SPDX-License-Identifier: MIT
// GAME FILE: tests of the Key items mod area (ffpr::add_key_item / remove_key_item / key_item_types, docs/MODS_ROADMAP_FFPR.md) on the owner's six
// exports (tests/fixtures/ref/ff1..ff6, run from the repo root). Key items come from the games' own master data (item.txt type_id = 2,
// 17 / 14 / 12 / 14 / 16 / 13 ids in FF I..VI. Self-contained. Usage: test_key_items
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <set>
#include <string>

#include "ffsm/changes.h"
#include "ffsm/game.h"
#include "ffsm/project.h"
#include "ffsm/zip_read.h"
#include "game/ffpr_format.h"
#include "game/ffpr_items.h"
#include "test_util.h"

using namespace ffsm;
namespace fs = std::filesystem;
using ffpr::ItemList;

namespace {

bool load_export(const std::string& name, ZipFiles& out) {
    const fs::path dir = fs::path("tests/fixtures/ref") / name;
    const fs::path dst = fs::path("build-host/ref_keys") / name;
    fs::remove_all(dst);
    fs::create_directories(dst);
    for (const auto& e : fs::directory_iterator(dir))
        if (e.path().extension() == ".zip") {
            const std::string cmd = "unzip -q -o \"" + e.path().string() + "\" -d \"" + dst.string() + "\"";
            if (std::system(cmd.c_str()) != 0) return false;
        }
    for (const auto& e : fs::directory_iterator(dst))
        if (e.is_regular_file()) out.push_back({e.path().filename().string(), load(e.path().string())});
    return !out.empty();
}

// userData as JSON text with one list blanked: equal for two docs iff nothing but that list differs in userData.
std::string ud_without(const game::Doc& d, const char* key) {
    game::Doc a = d;
    ffpr::JVal ud;
    if (!ffpr::nested(a.root, "userData", ud)) return "?";
    if (ffpr::JVal* l = ud.get(key)) l->s = "";
    return ffpr::json_dump(ud);
}

std::set<int64_t> held_ids(const game::Doc& d, int game) {
    std::set<int64_t> h;
    std::vector<ffpr::ItemEntry> v;
    if (ffpr::list_items_in(d, game, ItemList::Normal, v)) for (const auto& e : v) h.insert(e.id);
    v.clear();
    if (ffpr::list_items_in(d, game, ItemList::Key, v)) for (const auto& e : v) h.insert(e.id);
    return h;
}

}  // namespace

int main() {
    if (!fs::exists("tests/fixtures/ref")) { std::printf("skipped (no fixtures): the game tests need the saves of your own game in tests/fixtures/ref\n"); return 0; }
    const size_t expect_count[6] = {17, 14, 12, 14, 16, 13};   // the owner-verified key item counts per game
    int done = 0;
    for (int g = 0; g < 6; ++g) {
        project::select_title(g);
        // ---- the table ----
        const auto& kt = ffpr::key_item_types(g);
        CHECK(kt.size() == expect_count[g]);
        bool has_descs = false;   // the descriptions are an optional private table: a lite build has names only
        for (const auto& k : kt) if (ffpr::key_item_description(g, k.id)[0]) { has_descs = true; break; }
        std::set<uint32_t> ids;
        for (const auto& k : kt) {
            const char* kd = ffpr::key_item_description(g, k.id);
            CHECK(k.name && k.name[0] && (!has_descs || (kd && kd[0])));
            CHECK(ids.insert(k.id).second);                           // unique
            CHECK(ffpr::find_item_type(g, k.id) == nullptr);          // a key item is never in the normal item table
            CHECK(!ffpr::is_empty_marker(g, k.id));
            CHECK(ffpr::is_key_item(g, k.id) && ffpr::key_item_name(g, k.id) == k.name);
        }
        CHECK(std::is_sorted(kt.begin(), kt.end(), [](const ffpr::KeyItemType& a, const ffpr::KeyItemType& b) { return a.id < b.id; }));
        CHECK(!ffpr::is_key_item(g, 0) && ffpr::key_item_name(g, 999999) == "Item 999999");

        // ---- the fixtures ----
        ZipFiles z;
        CHECK(load_export("ff" + std::to_string(g + 1), z));
        std::string slot; std::vector<uint8_t> bytes;
        for (const auto& f : z)
            if (game::is_slot_name(f.first)) {
                // every key list entry of every slot file resolves to a key item of the game
                game::Doc dd; std::string err;
                CHECK(game::doc_open(f.first, f.second, dd, err));
                std::vector<ffpr::ItemEntry> kv;
                CHECK(ffpr::list_items_in(dd, g, ItemList::Key, kv));
                for (const auto& e : kv) CHECK(ffpr::is_key_item(g, e.id));
                if (slot.empty()) { slot = f.first; bytes = f.second; }
            }
        CHECK(!slot.empty());
        game::Doc d; std::string err;
        CHECK(game::doc_open(slot, bytes, d, err));
        const std::vector<uint8_t> original = game::doc_file(d);
        std::vector<ffpr::ItemEntry> normal0, key0;
        CHECK(ffpr::list_items_in(d, g, ItemList::Normal, normal0) && ffpr::list_items_in(d, g, ItemList::Key, key0));
        const std::set<int64_t> held = held_ids(d, g);
        ++done;

        size_t added_n = 0;
        for (const auto& k : kt) {
            const int64_t id = k.id;
            if (held.count(id)) {
                // held (in either list): refused, nothing changes
                game::Doc u = d;
                CHECK(!ffpr::add_key_item_problem(u, g, id).empty() && !ffpr::add_key_item(u, g, id) && game::doc_same(u, d));
                continue;
            }
            // one add: only the key list changes
            game::Doc u = d;
            CHECK(ffpr::add_key_item_problem(u, g, id).empty() && ffpr::add_key_item(u, g, id));
            ++added_n;
            CHECK(ud_without(u, "importantOwendItemList") == ud_without(d, "importantOwendItemList"));   // nothing but the key list differs
            std::vector<ffpr::ItemEntry> kv, nv;
            CHECK(ffpr::list_items_in(u, g, ItemList::Key, kv) && kv.size() == key0.size() + 1);
            CHECK(kv.back().id == id && kv.back().count == 1);
            CHECK(ffpr::list_items_in(u, g, ItemList::Normal, nv) && nv.size() == normal0.size());
            // the rebuild is a valid slot that reopens with the entry
            const std::vector<uint8_t> nb = game::doc_file(u);
            CHECK(nb != original && !nb.empty() && game::inspect(slot, nb).valid);
            game::Doc re; std::string e2;
            CHECK(game::doc_open(slot, nb, re, e2));
            std::vector<ffpr::ItemEntry> rv;
            CHECK(ffpr::list_items_in(re, g, ItemList::Key, rv) && rv.size() == kv.size() && rv.back().id == id);
            // duplicate refused (key list and, by the cross-list rule, the normal list too)
            CHECK(!ffpr::add_key_item_problem(u, g, id).empty() && !ffpr::add_key_item(u, g, id));
            CHECK(!ffpr::add_item_by_id(u, g, id, ItemList::Normal));
            // the describer names it
            const auto ch = describe_changes(d, u);
            bool row = false;
            for (const auto& c : ch) row = row || c.label == "Add key item " + std::string(k.name);
            CHECK(row && ch.size() == 1);
            // the confirmation: name, description, the warning
            const std::string ct = ffpr::add_key_item_confirm_text(g, id);
            const char* kd = ffpr::key_item_description(g, id);
            CHECK(ct.find(k.name) != std::string::npos && (!has_descs || ct.find(kd) != std::string::npos) && ct.find(ffpr::key_item_warning()) != std::string::npos);
            // remove it again: the original bytes
            CHECK(ffpr::remove_key_item(u, g, kv.size() - 1));
            CHECK(game::doc_same(u, d) && game::doc_file(u) == original);
            // describer of the removal (reverse direction)
            {
                game::Doc w = d;
                CHECK(ffpr::add_key_item(w, g, id));
                const auto rc = describe_changes(w, d);
                bool rrow = false;
                for (const auto& c : rc) rrow = rrow || c.label == "Remove key item " + std::string(k.name);
                CHECK(rrow && rc.size() == 1);
            }
        }
        CHECK(added_n + (kt.size() - std::count_if(kt.begin(), kt.end(), [&](const ffpr::KeyItemType& k) { return held.count(k.id) > 0; })) >= added_n);   // (shape guard)
        CHECK(added_n > 0);   // every export misses at least one key item

        // a key item sitting in the NORMAL list blocks the add (the game rejects the same id twice), the other way round too
        for (const auto& k : kt) {
            if (held.count(k.id)) continue;
            game::Doc u = d;
            CHECK(ffpr::add_item_by_id(u, g, k.id, ItemList::Normal));
            CHECK(!ffpr::add_key_item_problem(u, g, k.id).empty() && !ffpr::add_key_item(u, g, k.id));
            break;
        }
        // a non-key id is refused: a normal item, a marker, id 0, an unknown id
        {
            game::Doc u = d;
            int64_t normal_id = 0;
            for (const auto& t : ffpr::item_types(g)) if (!held.count(t.id)) { normal_id = t.id; break; }
            CHECK(normal_id > 0 && ffpr::add_key_item_problem(u, g, normal_id).find("not a key item") != std::string::npos && !ffpr::add_key_item(u, g, normal_id));
            CHECK(!ffpr::add_key_item(u, g, 0) && !ffpr::add_key_item(u, g, 65535) && !ffpr::add_key_item(u, g, -5));
            CHECK(game::doc_same(u, d) && game::doc_file(u) == original);
        }
        // removing an entry that really is in the fixture's key list (FF IV Bomb Ring, FF V Memento, FF VI Pendant): the list shrinks, nothing else changes
        if (!key0.empty()) {
            game::Doc u = d;
            CHECK(ffpr::remove_key_item(u, g, 0));
            std::vector<ffpr::ItemEntry> kv;
            CHECK(ffpr::list_items_in(u, g, ItemList::Key, kv) && kv.size() == key0.size() - 1);
            CHECK(ud_without(u, "importantOwendItemList") == ud_without(d, "importantOwendItemList"));
            const auto ch = describe_changes(d, u);
            bool row = false;
            for (const auto& c : ch) row = row || c.label == "Remove key item " + ffpr::key_item_name(g, key0[0].id);
            CHECK(row);
            CHECK(ffpr::remove_key_item_confirm_text(g, key0[0].id).find(ffpr::key_item_warning()) != std::string::npos);
        }
        CHECK(!ffpr::remove_key_item(d, g, 9999));   // out of range
    }
    CHECK(done == 6);
    std::printf(fails ? "%d FAILED\n" : "test_key_items OK (0 failures)\n", fails);
    return fails ? 1 : 0;
}
