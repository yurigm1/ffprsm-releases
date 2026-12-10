// SPDX-License-Identifier: MIT
// GAME FILE: tests of the Pixel Remaster code on the owner's six JKSV exports (tests/fixtures/ref/ff1..ff6, run from the repo
// root) and on the framework fixture (argv[1], the FF I export). Values asserted are read from the owner's saves .
// Usage: test_game FIXTURE_DIR
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <set>
#include <string>

#include "ffsm/changes.h"
#include "ffsm/game.h"
#include "ffsm/zip_read.h"
#include "game/container.h"
#include "game/rijndael256.h"
#include "game/ffpr_format.h"
#include "game/ffpr_item_details.h"
#include "game/ffpr_items.h"
#include "ffsm/project.h"
#include "test_util.h"

using namespace ffsm;
namespace fs = std::filesystem;

namespace {
const char* kSlot1 = "ookrbATYovG3tEOXIH4HqWnsv8TrUlRWzM8AlCmW2mk=";
const char* kSlot2 = "vgU2wnuaPje2Or53Iqs8Mp=Al6sdM+GM04Iymv229Ow=";
const char* kAuto = "7nCxyzTwG31W3Zlg70mo751W8ETH1n+Km0dWOzRU84Y=";
const char* kQuick = "Rl18osV3e9kPX9SMWQj8mqShFpTUmu1lf6Mb=FVVfqk=";
const char* kProgress = "dp3fS2vqP7GDj8eF72YKqbT7FIAF=e7Shy2CsTITm2E=";
const char* kSettings = "V=SfwyU31ksiHpTxO7Rg2aBJrA18kSKvtF4jvDB4hRE=";

struct Expect { int game; const char* title_id; const char* lead; int64_t gil; long play_s; bool has_quick; };
// V: read from the owner's slot 1 (docs/SWITCH_SAVE_FACTS.md); play time = userData.playTime truncated to whole seconds (FF V: 387.5)
const Expect kExpect[] = {
    {1, "01000EA014150000", "Rukus", 500, 135, false},    {2, "01006B7014156000", "Firion", 400, 262, true},
    {3, "01002E2014158000", "Ryco", 1030, 2355, true},    {4, "01004B301415A000", "Cecil", 0, 1236, true},
    {5, "0100AA201415C000", "???", 500, 387, true},       {6, "0100AA001415E000", "??????", 3654, 210, true},
};

// The JKSV zips are deflate-compressed (the framework's zip reader only handles what it writes itself): the system unzip
// extracts them into build-host/ref/ffN, as Makefile.host does for the framework fixture.
bool load_export(const std::string& name, ZipFiles& out) {
    const fs::path dir = fs::path("tests/fixtures/ref") / name;
    const fs::path dst = fs::path("build-host/ref") / name;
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
const std::vector<uint8_t>* find(const ZipFiles& z, const std::string& n) {
    for (const auto& f : z) if (f.first == n) return &f.second;
    return nullptr;
}
}  // namespace

// decrypts a file and parses its JSON (test helper)
static bool read_slot_json_t(const std::vector<uint8_t>& file, ffpr::JVal& root, std::string& err) {
    ffpr::Unpacked u;
    return ffpr::unpack(file, u, err) && ffpr::json_parse(u.json, root, err);
}

// Gil edit (mod area 1) on EVERY slot file of an export (slots, auto, quick): +1, Max and 0 where they differ from the stored Gil;
// only userData.owendGil changes (text compare of the nested string, outer JSON identical), the rebuilt file is a valid slot of its own
// name, re-opens with the new value, the describer reports exactly one "Gil" row; refusals change nothing; an unchanged set is lossless.
static int check_gil_edits(const ZipFiles& z, const char* label, int game) {
    ffsm::project::select_title(game);
    const int64_t gmax = ffpr::gil_max(game);   // 999,999 in FF I, 9,999,999 in FF II-VI
    int slots = 0;
    for (const auto& f : z) {
        if (!game::is_slot_name(f.first)) continue;
        ++slots;
        game::Doc d; std::string err;
        CHECK(game::doc_open(f.first, f.second, d, err));
        int64_t g0 = -1;
        CHECK(ffpr::get_gil(d, g0) && g0 >= 0 && g0 <= gmax);
        const std::string ud0 = d.root.get("userData")->s;
        const std::string old_field = "\"owendGil\":" + std::to_string(g0);
        CHECK(ud0.find(old_field) != std::string::npos && ud0.find(old_field) == ud0.rfind(old_field));   // exactly one copy of the field
        { game::Doc u = d; CHECK(ffpr::set_gil(u, g0) && game::doc_same(u, d) && game::doc_file(u) == f.second); }   // no-op set is lossless, stale tail kept
        { game::Doc u = d; CHECK(!ffpr::set_gil(u, gmax + 1) && !ffpr::set_gil(u, 1000000 * (game == 0 ? 1 : 10)) && !ffpr::set_gil(u, 10000000) && !ffpr::set_gil(u, -1) && !ffpr::set_gil(u, INT64_MAX) && !ffpr::set_gil(u, INT64_MIN) &&
                                 game::doc_same(u, d) && game::doc_file(u) == f.second); }   // refusals change nothing
        const int64_t targets[3] = {g0 + 1, gmax, 0};
        for (int64_t v : targets) {
            if (v == g0 || v > gmax) continue;
            game::Doc e = d;
            CHECK(ffpr::set_gil(e, v));
            int64_t got = -1;
            CHECK(ffpr::get_gil(e, got) && got == v && !game::doc_same(d, e));
            std::string expect = ud0;
            expect.replace(expect.find(old_field), old_field.size(), "\"owendGil\":" + std::to_string(v));
            CHECK(e.root.get("userData")->s == expect);                        // only the Gil text of userData changed
            game::Doc outer = e;
            outer.root.get("userData")->s = ud0;
            CHECK(ffpr::json_dump(outer.root) == ffpr::json_dump(d.root));    // and nothing outside userData
            game::doc_after_edit(e);
            const auto ef = game::doc_file(e);
            CHECK(!ef.empty() && ef != f.second && game::inspect(f.first, ef).valid);
            ffpr::Unpacked u; std::string uerr;
            CHECK(ffpr::unpack(ef, u, uerr) && u.json == ffpr::json_dump(e.root));   // the decrypted JSON is what the Doc held
            game::Doc back;
            int64_t g1 = -1;
            CHECK(game::doc_open(f.first, ef, back, uerr) && ffpr::get_gil(back, g1) && g1 == v && game::doc_same(back, e));
            const auto ch = describe_changes(d, e);
            CHECK(ch.size() == 1 && ch[0].label == "Gil" && ch[0].before == ffpr::group_digits(g0) && ch[0].after == ffpr::group_digits(v) && pending_summary(ch) == "Gil");
            CHECK(game::inspect(f.first, ef).summary.find("Gil " + ffpr::group_digits(v)) != std::string::npos);
            CHECK(describe_file_changes(f.first, f.second, ef).size() == 1);   // the history records see it too
        }
    }
    std::printf("%s: Gil edits checked on %d slot files\n", label, slots);
    return slots;
}

// Items (mod area 2): on every slot file of an export. `game` = 0..5 (FF I..VI). Checks the list (markers, worn, no duplicates), stack edits
// (range, minimum = worn, only that entry changes, valid rebuild, describer row), type edits (duplicates, worn, markers, unknown ids,
// sort order) and that refusals change nothing.
static bool json_parse_ok(const std::string& t, ffpr::JVal& out) { std::string e; return ffpr::json_parse(t, out, e); }
static std::string doc_ud_without_items(const game::Doc& d) {
    ffpr::JVal ud;
    if (!ffpr::nested(d.root, "userData", ud)) return "?";
    if (ffpr::JVal* l = ud.get("normalOwnedItemList")) l->s = "";
    return ffpr::json_dump(ud);
}
// every worn entry {contentId, count} of every character, flattened in file order (userData.ownedCharacterList -> equipmentList.values)
static std::vector<std::pair<int64_t, int64_t>> worn_values(const game::Doc& d) {
    std::vector<std::pair<int64_t, int64_t>> out;
    ffpr::JVal ud, cl; std::string err;
    if (!ffpr::nested(d.root, "userData", ud) || !ffpr::nested(ud, "ownedCharacterList", cl)) return out;
    const ffpr::JVal* tg = cl.get("target");
    if (!tg) return out;
    for (const auto& cs : tg->items) {
        ffpr::JVal c, eq;
        if (!json_parse_ok(cs.s, c) || !ffpr::nested(c, "equipmentList", eq)) continue;
        const ffpr::JVal* vals = eq.get("values");
        if (!vals) continue;
        for (const auto& vs : vals->items) {
            ffpr::JVal v;
            if (json_parse_ok(vs.s, v) && v.get("contentId") && v.get("count")) out.push_back({v.get("contentId")->as_int(), v.get("count")->as_int()});
        }
    }
    return out;
}
// userData with the stock list and the characters blanked: what must not change when items change (worn type changes touch the characters)
static std::string doc_ud_without_items_and_chars(const game::Doc& d) {
    ffpr::JVal ud;
    if (!ffpr::nested(d.root, "userData", ud)) return "?";
    if (ffpr::JVal* l = ud.get("normalOwnedItemList")) l->s = "";
    if (ffpr::JVal* c = ud.get("ownedCharacterList")) c->s = "";
    return ffpr::json_dump(ud);
}
// TEST TOOL "Add item by ID" (owner request 2026-12-08): any id 1..65535 into the normal or the KEY list; refusals change nothing; only the
// chosen list changes; duplicates are refused across both lists; markers, id 0 and out-of-range ids are refused; unknown-id entries can be removed.
static std::string doc_ud_without_list(const game::Doc& d, const char* key) {
    ffpr::JVal ud;
    if (!ffpr::nested(d.root, "userData", ud)) return "?";
    if (ffpr::JVal* l = ud.get(key)) l->s = "";
    return ffpr::json_dump(ud);
}
static void check_add_by_id(const game::Doc& d, int game, const std::vector<uint8_t>& original) {
    using ffpr::ItemList;
    std::vector<ffpr::ItemEntry> normal, key;
    CHECK(ffpr::list_items_in(d, game, ItemList::Normal, normal) && ffpr::list_items_in(d, game, ItemList::Key, key));
    std::set<int64_t> held;
    for (const auto& e : normal) held.insert(e.id);
    for (const auto& e : key) held.insert(e.id);
    // refusals: id 0, negative, too big, extremes; a marker id; an id already in the normal list; an id already in the key list (both lists): nothing changes
    for (ItemList l : {ItemList::Normal, ItemList::Key}) {
        game::Doc u = d;
        const int64_t bad[] = {0, -1, ffpr::kItemIdMax + 1, INT64_MAX, INT64_MIN};
        for (int64_t id : bad) CHECK(!ffpr::add_by_id_problem(u, game, id, l).empty() && !ffpr::add_item_by_id(u, game, id, l));
        for (const auto& e : normal) {
            CHECK(!ffpr::add_item_by_id(u, game, e.id, l));
            const std::string why = ffpr::add_by_id_problem(u, game, e.id, l);
            CHECK(why.find(e.marker ? "empty-slot" : "already in this save (Items)") != std::string::npos);
        }
        for (const auto& e : key) {
            CHECK(!ffpr::add_item_by_id(u, game, e.id, l));
            CHECK(ffpr::add_by_id_problem(u, game, e.id, l).find("already in this save (Key items)") != std::string::npos);
        }
        CHECK(game::doc_same(u, d) && game::doc_file(u) == original);
    }
    // a known id that is not held, and an unknown id (not in our table, outside the known blocks)
    int64_t known_id = -1;
    for (const auto& t : ffpr::item_types(game)) if (!held.count(t.id) && t.category != ffpr::kKeyItemCategory) { known_id = t.id; break; }
    CHECK(known_id > 0);
    int64_t unknown_id = 60001;
    CHECK(ffpr::find_item_type(game, unknown_id) == nullptr && !held.count(unknown_id));
    for (ItemList l : {ItemList::Normal, ItemList::Key}) {
        const char* other_key = l == ItemList::Normal ? "importantOwendItemList" : "normalOwnedItemList";
        const char* this_key = l == ItemList::Normal ? "normalOwnedItemList" : "importantOwendItemList";
        for (int64_t id : {known_id, unknown_id, static_cast<int64_t>(ffpr::kItemIdMax)}) {
            if (held.count(id) || id < 1) continue;
            game::Doc u = d;
            CHECK(ffpr::add_by_id_problem(u, game, id, l).empty() && ffpr::add_item_by_id(u, game, id, l));
            // only the chosen list changed (everything else of userData and the root is byte for byte the same text)
            CHECK(doc_ud_without_list(u, other_key) != doc_ud_without_list(d, other_key));   // (guard: the helper blanks the OTHER list, the chosen one differs)
            std::vector<ffpr::ItemEntry> after, other_after;
            CHECK(ffpr::list_items_in(u, game, l, after) && after.size() == (l == ItemList::Normal ? normal.size() : key.size()) + 1);
            CHECK(after.back().id == id && after.back().count == 1);
            CHECK(ffpr::list_items_in(u, game, l == ItemList::Normal ? ItemList::Key : ItemList::Normal, other_after));
            CHECK(other_after.size() == (l == ItemList::Normal ? key.size() : normal.size()));
            { game::Doc a = u, b = d; ffpr::JVal ua, ub;
              CHECK(ffpr::nested(a.root, "userData", ua) && ffpr::nested(b.root, "userData", ub));
              ua.get(this_key)->s = ""; ub.get(this_key)->s = "";
              CHECK(ffpr::json_dump(ua) == ffpr::json_dump(ub)); }   // userData equal once the chosen list is blanked in both: nothing else changed
            // the same id is now refused in both lists, the rebuild is a valid slot, the describer names the add by id
            CHECK(!ffpr::add_item_by_id(u, game, id, ItemList::Normal) && !ffpr::add_item_by_id(u, game, id, ItemList::Key));
            const std::vector<uint8_t> bytes = game::doc_file(u);
            CHECK(bytes != original && !bytes.empty());
            const auto ch = ffsm::describe_changes(d, u);
            bool row = false;
            for (const auto& c : ch) row = row || c.label.find("by id " + std::to_string(id)) != std::string::npos || (l == ItemList::Normal && c.label.find("Add ") == 0);
            CHECK(row);
            // removal of the entry again (locked unknown-id entries too): back to the original bytes
            std::vector<ffpr::ItemEntry> now;
            CHECK(ffpr::list_items_in(u, game, l, now));
            CHECK(ffpr::remove_item_in(u, game, l, now.size() - 1));
            CHECK(game::doc_same(u, d) && game::doc_file(u) == original);
        }
    }
    // an unknown entry is locked for edits but removable (normal list): add it, the stack and type stay locked, the removal works
    {
        game::Doc u = d;
        CHECK(ffpr::add_item_by_id(u, game, unknown_id, ItemList::Normal));
        std::vector<ffpr::ItemEntry> v;
        CHECK(ffpr::list_items(u, game, v) && !v.back().known && !v.back().editable() && !ffpr::set_item_stack(u, game, v.back().index, 5));
        CHECK(ffpr::remove_item(u, game, v.back().index) && game::doc_same(u, d));
    }
    // labels and the crash list
    CHECK(ffpr::item_label_by_id(game, unknown_id) == "Unknown item (id 60001)");
    CHECK(ffpr::item_label_by_id(game, known_id) == std::string(ffpr::find_item_type(game, known_id)->name) + " (by id)");
    CHECK(!ffpr::item_crashed_in_owner_test(game, known_id) && !ffpr::item_crashed_in_owner_test(game, 0));
    CHECK(ffpr::add_by_id_confirm_text(game, unknown_id, ItemList::Key).find("Key items") != std::string::npos);
    CHECK(ffpr::add_by_id_confirm_text(game, unknown_id, ItemList::Normal).find("Test tool: an id the game does not know can make this slot unloadable") != std::string::npos);
    CHECK(ffpr::add_by_id_confirm_text(game, unknown_id, ItemList::Normal).find("crashed the game in an earlier test") == std::string::npos);
}

static int check_item_edits(const ZipFiles& z, const char* label, int game) {
    ffsm::project::select_title(game);
    const int64_t stack_max = ffpr::item_stack_max(game);
    int slots = 0, editable_total = 0, type_edits = 0;
    bool by_id_done = false;
    for (const auto& f : z) {
        if (!game::is_slot_name(f.first)) continue;
        ++slots;
        game::Doc d; std::string err;
        CHECK(game::doc_open(f.first, f.second, d, err));
        std::vector<ffpr::ItemEntry> items;
        CHECK(ffpr::list_items(d, game, items) && !items.empty());
        CHECK(ffpr::sort_list_empty(d));   // V: empty in every fixture
        // V on the owner's saves: no duplicate ids; every non-marker id has a trusted name; worn instance indices fit in the stack;
        // each marker in the stock holds at least the 5 spare copies the game starts with
        std::set<int64_t> ids;
        int markers = 0;
        for (const auto& e : items) {
            CHECK(ids.insert(e.id).second);
            CHECK(e.marker || e.known);
            if (!e.marker) { const ffpr::ItemType* ot = ffpr::find_item_type(game, e.id); CHECK(ot && ot->unverified == 0); }   // an id in the owner's exports loads in the game: verified, never labelled
            CHECK(e.worn_max_index <= e.count && e.worn <= e.count && e.count >= 1 && e.count <= stack_max);
            if (e.marker) { ++markers; CHECK(e.count >= 5 && !e.editable()); }
        }
        CHECK(markers >= 4 && markers <= 5);
        { game::Doc u = d; CHECK(game::doc_same(u, d) && game::doc_file(u) == f.second); }
        if (!by_id_done) { by_id_done = true; check_add_by_id(d, game, f.second); }   // the test tool, once per export
        for (const auto& e : items) {
            if (!e.editable()) {   // markers: every edit refused, nothing changes
                game::Doc u = d;
                CHECK(!ffpr::set_item_stack(u, game, e.index, 50) && !ffpr::set_item_type(u, game, e.index, 2) && game::doc_same(u, d));
                continue;
            }
            ++editable_total;
            // no-op set is lossless (count already inside the range)
            { game::Doc u = d; CHECK(ffpr::set_item_stack(u, game, e.index, e.count) && game::doc_same(u, d) && game::doc_file(u) == f.second); }
            // refusals change nothing: 0, 100, negative, extremes, below the worn minimum, bad index
            { game::Doc u = d;
              CHECK(!ffpr::set_item_stack(u, game, e.index, 0) && !ffpr::set_item_stack(u, game, e.index, 100) && !ffpr::set_item_stack(u, game, e.index, -1) &&
                    !ffpr::set_item_stack(u, game, e.index, INT64_MAX) && !ffpr::set_item_stack(u, game, e.index, INT64_MIN) &&
                    !ffpr::set_item_stack(u, game, items.size(), 5) && !ffpr::set_item_stack(u, game, 100000, 5));
              if (e.min_stack() > 1) CHECK(!ffpr::set_item_stack(u, game, e.index, e.min_stack() - 1));
              CHECK(game::doc_same(u, d) && game::doc_file(u) == f.second); }
            const int64_t targets[3] = {e.min_stack(), stack_max, e.count + 1};
            for (int64_t v : targets) {
                if (v == e.count || v > stack_max || v < e.min_stack()) continue;
                game::Doc ed = d;
                CHECK(ffpr::set_item_stack(ed, game, e.index, v));
                std::vector<ffpr::ItemEntry> after;
                CHECK(ffpr::list_items(ed, game, after) && after.size() == items.size());
                for (size_t i = 0; i < items.size() && i < after.size(); ++i) {
                    CHECK(after[i].id == items[i].id && after[i].worn == items[i].worn && after[i].worn_max_index == items[i].worn_max_index);
                    CHECK(after[i].count == (i == e.index ? v : items[i].count));
                }
                CHECK(doc_ud_without_items(ed) == doc_ud_without_items(d));          // nothing else in userData changed
                game::Doc outer = ed; outer.root.get("userData")->s = d.root.get("userData")->s;
                CHECK(ffpr::json_dump(outer.root) == ffpr::json_dump(d.root));       // nor outside userData
                const auto ef = game::doc_file(ed);
                CHECK(!ef.empty() && ef != f.second && game::inspect(f.first, ef).valid);
                game::Doc back; std::string e2;
                CHECK(game::doc_open(f.first, ef, back, e2) && game::doc_same(back, ed));
                std::vector<ffpr::ItemEntry> again;
                CHECK(ffpr::list_items(back, game, again) && again.size() == after.size() && again[e.index].count == v);
                const auto ch = describe_changes(d, ed);
                CHECK(ch.size() == 1 && ch[0].label == ffpr::item_name(game, e.id) && ch[0].before == "x" + std::to_string(e.count) &&
                      ch[0].after == "x" + std::to_string(v) && pending_summary(ch) == "1 item");
                CHECK(describe_file_changes(f.first, f.second, ef).size() == 1);
            }
        }
        // type edits: the first editable, unworn entry gets a type that is not in the stock. A save whose editable items are all worn (FF I, II, IV
        // early game) gets one entry re-typed by hand (test only: the JSON is edited directly) so that the unworn case is still exercised.
        game::Doc bd = d;
        std::vector<ffpr::ItemEntry> bitems = items;
        std::set<int64_t> bids = ids;
        const ffpr::ItemEntry* tgt = nullptr;
        for (const auto& e : bitems) if (e.editable() && e.worn == 0) { tgt = &e; break; }
        if (!tgt) {
            const ffpr::ItemEntry* w = nullptr;
            for (const auto& e : bitems) if (e.editable()) { w = &e; break; }
            int64_t spare = -1;
            for (const auto& t : ffpr::offered_item_types(game)) if (!bids.count(t.id)) { spare = t.id; break; }
            const size_t widx = w ? w->index : 0;
            if (w && spare > 0) {
                ffpr::JVal ud, lst; ffpr::JVal ent; std::string perr;
                CHECK(ffpr::nested(bd.root, "userData", ud) && ffpr::nested(ud, "normalOwnedItemList", lst));
                ffpr::JVal* tg = lst.get("target");
                CHECK(tg && json_parse_ok(tg->items[widx].s, ent));
                if (tg && ent.get("contentId")) {
                    ent.get("contentId")->s = std::to_string(spare);
                    tg->items[widx].s = ffpr::json_dump(ent);
                    ud.get("normalOwnedItemList")->s = ffpr::json_dump(lst);
                    bd.root.get("userData")->s = ffpr::json_dump(ud);
                }
                CHECK(ffpr::list_items(bd, game, bitems));
                bids.clear();
                for (const auto& e : bitems) bids.insert(e.id);
                for (const auto& e : bitems) if (e.index == widx) tgt = &e;
            }
        }
        const std::vector<uint8_t> bbytes = game::doc_file(bd);
        if (tgt) {
            int64_t fresh = -1;
            for (const auto& t : ffpr::offered_item_types(game)) if (!bids.count(t.id)) { fresh = t.id; break; }
            CHECK(fresh > 0);
            // flagged ids: offered in label mode (test mode), refused in hide mode (owner issue #7; the mask is the generator's UNVERIFIED_IDS_MODE)
            for (const auto& t : ffpr::item_types(game)) {
                if (t.category == ffpr::kKeyItemCategory && !bids.count(t.id)) {   // key items live in importantOwendItemList: never created in the normal list
                    game::Doc ku = bd;
                    CHECK(!ffpr::item_offerable(game, t.id) && !ffpr::add_item(ku, game, t.id, 1) && !ffpr::set_item_type(ku, game, tgt->index, t.id));
                    CHECK(ffpr::item_type_problem(ku, game, tgt->index, t.id).find("key item") != std::string::npos);
                    CHECK(game::doc_file(ku) == bbytes);
                    continue;
                }
                if (!t.unverified || bids.count(t.id)) continue;
                game::Doc ud2 = bd;
                const bool hidden = ffpr::unverified_ids_hidden() && (t.unverified & 1);   // flag 2 is hidden only with STRICT_IDS: not tested here
                if (hidden) {
                    CHECK(!ffpr::add_item(ud2, game, t.id, 1) && !ffpr::set_item_type(ud2, game, tgt->index, t.id));
                    CHECK(ffpr::item_type_problem(ud2, game, tgt->index, t.id).find("not verified") != std::string::npos);
                    CHECK(game::doc_file(ud2) == bbytes);
                } else if (!ffpr::unverified_ids_hidden()) {
                    CHECK(ffpr::item_offerable(game, t.id));
                    CHECK(ffpr::add_item(ud2, game, t.id, 1));
                }
            }
            game::Doc ed = bd;
            CHECK(ffpr::set_item_type(ed, game, tgt->index, fresh));
            std::vector<ffpr::ItemEntry> after;
            CHECK(ffpr::list_items(ed, game, after) && after.size() == bitems.size() && after[tgt->index].id == fresh && after[tgt->index].count == tgt->count);
            for (size_t i = 0; i < bitems.size(); ++i) if (i != tgt->index) CHECK(after[i].id == bitems[i].id && after[i].count == bitems[i].count);
            CHECK(doc_ud_without_items(ed) == doc_ud_without_items(bd));
            const auto ef = game::doc_file(ed);
            CHECK(game::inspect(f.first, ef).valid);
            game::Doc back; std::string e2;
            CHECK(game::doc_open(f.first, ef, back, e2) && game::doc_same(back, ed));
            const auto ch = describe_changes(bd, ed);
            size_t shown_pos = 0;   // position in the Items screen (markers hidden)
            for (const auto& e : bitems) { if (!e.marker) ++shown_pos; if (e.index == tgt->index) break; }
            CHECK(ch.size() == 1 && ch[0].label == "Item " + std::to_string(shown_pos) &&
                  ch[0].before == ffpr::item_name(game, tgt->id) + " x" + std::to_string(tgt->count) &&
                  ch[0].after == ffpr::item_name(game, fresh) + " x" + std::to_string(tgt->count));
            ++type_edits;
            // refusals: same id, a type already in the stock, an unknown id, a marker id, id 0 / negative; nothing changes
            game::Doc u = bd;
            const ffpr::ItemEntry* other = nullptr;
            for (const auto& e : bitems) if (e.index != tgt->index) { other = &e; break; }
            CHECK(!ffpr::set_item_type(u, game, tgt->index, tgt->id));
            if (other) CHECK(!ffpr::set_item_type(u, game, tgt->index, other->id));
            CHECK(!ffpr::set_item_type(u, game, tgt->index, 99999) && !ffpr::set_item_type(u, game, tgt->index, 0) && !ffpr::set_item_type(u, game, tgt->index, -5));
            for (const auto& e : bitems) if (e.marker) { CHECK(!ffpr::set_item_type(u, game, tgt->index, e.id)); break; }
            CHECK(!ffpr::set_item_type(u, game, bitems.size(), fresh));
            CHECK(game::doc_same(u, bd) && game::doc_file(u) == bbytes);
            // a save that holds the game's own sort order: type changes refused, stack changes still fine
            { game::Doc w = bd;
              ffpr::JVal ud; CHECK(ffpr::nested(w.root, "userData", ud));
              ffpr::JVal* sl = ud.get("normalOwnedItemSortIdList");
              CHECK(sl != nullptr);
              if (sl) { sl->s = "{\"target\":[1,2]}"; w.root.get("userData")->s = ffpr::json_dump(ud); }
              CHECK(!ffpr::sort_list_empty(w) && !ffpr::set_item_type(w, game, tgt->index, fresh));
              CHECK(ffpr::set_item_stack(w, game, tgt->index, tgt->count == 50 ? 51 : 50)); }
        }
        // ---- add / remove (on the doc that has an unworn editable entry when there is one: bd) ----
        {
            int64_t fresh = -1;
            for (const auto& t : ffpr::offered_item_types(game)) if (!ids.count(t.id)) { fresh = t.id; break; }
            CHECK(fresh > 0);
            const int64_t counts[2] = {1, stack_max};
            for (int64_t cnt : counts) {
                game::Doc ed = d;
                CHECK(ffpr::add_item(ed, game, fresh, cnt));
                std::vector<ffpr::ItemEntry> after;
                CHECK(ffpr::list_items(ed, game, after) && after.size() == items.size() + 1);
                for (size_t i = 0; i < items.size() && i < after.size(); ++i) CHECK(after[i].id == items[i].id && after[i].count == items[i].count);
                CHECK(after.back().id == fresh && after.back().count == cnt && after.back().known && after.back().worn == 0);
                CHECK(doc_ud_without_items(ed) == doc_ud_without_items(d));
                game::Doc outer = ed; outer.root.get("userData")->s = d.root.get("userData")->s;
                CHECK(ffpr::json_dump(outer.root) == ffpr::json_dump(d.root));
                const auto ef = game::doc_file(ed);
                CHECK(!ef.empty() && game::inspect(f.first, ef).valid);
                game::Doc back; std::string e2;
                CHECK(game::doc_open(f.first, ef, back, e2) && game::doc_same(back, ed));
                const auto ch = describe_changes(d, ed);
                CHECK(ch.size() == 1 && ch[0].label == "Add " + ffpr::item_name(game, fresh) && ch[0].before == "-" && ch[0].after == "x" + std::to_string(cnt));
                CHECK(describe_file_changes(f.first, f.second, ef).size() == 1);
                // the added entry's stack can be edited like any other, and removing it again gives the original JSON
                game::Doc u = ed;
                CHECK(ffpr::set_item_stack(u, game, after.back().index, 2) && ffpr::remove_item(u, game, after.back().index));
                CHECK(ffpr::json_dump(u.root) == ffpr::json_dump(d.root));
            }
            // refusals change nothing
            game::Doc u = d;
            CHECK(!ffpr::add_item(u, game, fresh, 0) && !ffpr::add_item(u, game, fresh, 100) && !ffpr::add_item(u, game, fresh, -1) &&
                  !ffpr::add_item(u, game, fresh, INT64_MAX) && !ffpr::add_item(u, game, fresh, INT64_MIN));
            CHECK(!ffpr::add_item(u, game, 99999, 1) && !ffpr::add_item(u, game, 0, 1) && !ffpr::add_item(u, game, -3, 1));
            for (const auto& e : items) {
                CHECK(!ffpr::add_item(u, game, e.id, 1));                       // already in the stock (markers included)
                if (e.marker) CHECK(!ffpr::remove_item(u, game, e.index));
                if (e.worn > 0) CHECK(!ffpr::remove_item(u, game, e.index));
            }
            CHECK(!ffpr::remove_item(u, game, items.size()) && !ffpr::remove_item(u, game, 100000));
            { game::Doc w = d;                                                  // a save with the game's own sort order: no add, no remove
              ffpr::JVal wud; CHECK(ffpr::nested(w.root, "userData", wud));
              ffpr::JVal* sl = wud.get("normalOwnedItemSortIdList");
              if (sl) { sl->s = "{\"target\":[1,2]}"; w.root.get("userData")->s = ffpr::json_dump(wud); }
              const game::Doc w0 = w;
              CHECK(!ffpr::add_item(w, game, fresh, 1));
              for (const auto& e : items) if (e.editable() && e.worn == 0) { CHECK(!ffpr::remove_item(w, game, e.index)); break; }
              CHECK(game::doc_same(w, w0)); }
            CHECK(game::doc_same(u, d) && game::doc_file(u) == f.second);
        }
        if (tgt) {   // remove an unworn entry (bd, tgt)
            game::Doc ed = bd;
            CHECK(ffpr::remove_item(ed, game, tgt->index));
            std::vector<ffpr::ItemEntry> after;
            CHECK(ffpr::list_items(ed, game, after) && after.size() == bitems.size() - 1);
            for (size_t i = 0, k = 0; i < bitems.size(); ++i) {
                if (i == tgt->index) continue;
                CHECK(k < after.size() && after[k].id == bitems[i].id && after[k].count == bitems[i].count);
                ++k;
            }
            CHECK(doc_ud_without_items(ed) == doc_ud_without_items(bd));
            const auto ef = game::doc_file(ed);
            CHECK(game::inspect(f.first, ef).valid);
            game::Doc back; std::string e2;
            CHECK(game::doc_open(f.first, ef, back, e2) && game::doc_same(back, ed));
            const auto ch = describe_changes(bd, ed);
            CHECK(ch.size() == 1 && ch[0].label == "Remove " + ffpr::item_name(game, tgt->id) && ch[0].before == "x" + std::to_string(tgt->count) && ch[0].after == "-");
            CHECK(ffpr::add_item(ed, game, tgt->id, static_cast<int64_t>(tgt->count)));   // put it back at the end: the same content, other position
            std::vector<ffpr::ItemEntry> again;
            CHECK(ffpr::list_items(ed, game, again) && again.back().id == tgt->id && again.back().count == tgt->count);
        }
        // ---- worn entries: the type may become another item of the SAME category (stock entry and every wearer follow), never another category ----
        for (const auto& e : items) {
            if (!e.editable() || e.worn == 0) continue;
            const ffpr::ItemType* from = ffpr::find_item_type(game, e.id);
            CHECK(from != nullptr);
            if (!from) break;
            int64_t same = -1, other_cat = -1;
            for (const auto& t : ffpr::offered_item_types(game)) {
                if (ids.count(t.id)) continue;
                if (same < 0 && t.category == from->category) same = t.id;
                if (other_cat < 0 && t.category != from->category) other_cat = t.id;
            }
            const auto worn_before = worn_values(d);
            // refusals: another category, a type already in the stock; nothing changes
            { game::Doc u = d;
              if (other_cat > 0) CHECK(!ffpr::set_item_type(u, game, e.index, other_cat) && !ffpr::item_type_problem(u, game, e.index, other_cat).empty());
              for (const auto& o : items) if (o.index != e.index) { CHECK(!ffpr::set_item_type(u, game, e.index, o.id)); break; }
              CHECK(game::doc_same(u, d) && game::doc_file(u) == f.second); }
            CHECK(same > 0);
            if (same < 0) break;
            game::Doc ed = d;
            CHECK(ffpr::item_type_problem(ed, game, e.index, same).empty() && ffpr::set_item_type(ed, game, e.index, same));
            std::vector<ffpr::ItemEntry> after;
            CHECK(ffpr::list_items(ed, game, after) && after.size() == items.size());
            for (size_t i = 0; i < items.size() && i < after.size(); ++i) {
                if (i == e.index) CHECK(after[i].id == same && after[i].count == e.count && after[i].worn == e.worn && after[i].worn_max_index == e.worn_max_index);
                else CHECK(after[i].id == items[i].id && after[i].count == items[i].count && after[i].worn == items[i].worn);
            }
            // every wearer follows: the old id is nowhere in the equipment any more, the same positions hold the new id, counts untouched
            const auto worn_after = worn_values(ed);
            CHECK(worn_after.size() == worn_before.size());
            for (size_t i = 0; i < worn_before.size() && i < worn_after.size(); ++i) {
                CHECK(worn_after[i].second == worn_before[i].second);
                CHECK(worn_after[i].first == (worn_before[i].first == e.id ? same : worn_before[i].first));
            }
            CHECK(doc_ud_without_items_and_chars(ed) == doc_ud_without_items_and_chars(d));
            const auto ef = game::doc_file(ed);
            CHECK(!ef.empty() && game::inspect(f.first, ef).valid);
            game::Doc back; std::string e2;
            CHECK(game::doc_open(f.first, ef, back, e2) && game::doc_same(back, ed));
            const auto ch = describe_changes(d, ed);
            size_t pos = 0;
            for (const auto& x : items) { if (!x.marker) ++pos; if (x.index == e.index) break; }
            CHECK(ch.size() == 1 && ch[0].label == "Item " + std::to_string(pos) &&
                  ch[0].before == ffpr::item_name(game, e.id) + " x" + std::to_string(e.count) + " (worn)" &&
                  ch[0].after == ffpr::item_name(game, same) + " x" + std::to_string(e.count));
            // and back: the old id is free again, the JSON equals the original
            game::Doc u = ed;
            CHECK(ffpr::set_item_type(u, game, e.index, e.id) && ffpr::json_dump(u.root) == ffpr::json_dump(d.root));
            // stack of the worn entry after the change: still bounded by the minimum
            if (e.min_stack() > 1) { game::Doc v = ed; CHECK(!ffpr::set_item_stack(v, game, e.index, e.min_stack() - 1)); }
            ++type_edits;
            break;
        }
    }
    ffsm::project::select_title(0);
    std::printf("%s: item edits checked on %d slot files (%d editable entries, %d type edits)\n", label, slots, editable_total, type_edits);
    return slots;
}


// ---- item details (the Minus page): data from the master data tsv via game/generated/ffpr_item_details.inc ----
static void check_item_details() {
    using ffpr::find_item_detail;
    using ffpr::ItemSaveFacts;
    // every entry of every game's name table has a detail row (FF IV id 61, the round 3 candidate, crashed and is gone); the tested ids all have rows
    for (int g = 0; g < 6; ++g) {
        int missing = 0;
        for (const auto& t : ffpr::item_types(g)) {
            const ffpr::ItemDetail* d = find_item_detail(g, t.id);
            if (!d) {
                ++missing;
                CHECK(false);   // no entry may lack a detail row
            } else {
                // some rows have no description (FF I armor nobody sells: the guide's armor page has none) but then they have stats
                CHECK((d->desc && d->desc[0]) || (d->def && d->def[0]) || (d->atk && d->atk[0]) || (d->special && d->special[0]));
                CHECK(d->conf == 'H' || d->conf == 'M' || d->conf == 'L');
            }
        }
        CHECK(missing == 0);
        CHECK(find_item_detail(g, 0x7fffffff) == nullptr && find_item_detail(g, -1) == nullptr);
    }
    CHECK(find_item_detail(-1, 2) == nullptr && find_item_detail(6, 2) == nullptr);
    // the ids the owner tested: Masamune 103 (102 crashed), Sasuke's Blade 100 (101 crashed), Crosier 122 with what he saw in the game
    for (int64_t id : {100, 103, 122, 123, 166}) CHECK(find_item_detail(0, id) != nullptr);
    CHECK(find_item_detail(0, 103) && std::string(find_item_detail(0, 103)->atk) == "56");
    { const auto* d = find_item_detail(0, 122); CHECK(d && std::string(d->atk) == "14" && std::string(d->desc) == "A staff topped with an iron ring." && d->conf == 'H'); }
    { const auto* d = find_item_detail(0, 166); CHECK(d && std::string(d->def) == "12" && std::string(d->desc) == "A shield imbued with the power of fire that guards against ice." && d->conf == 'H'); }
    CHECK(find_item_detail(2, 82) && std::string(find_item_detail(2, 82)->desc).find("Blizzaga") != std::string::npos);        // FF III Rune Staff (id 82)
    CHECK(find_item_detail(3, 143) && std::string(find_item_detail(3, 143)->atk) == "105");                                       // FF IV Defender
    CHECK(find_item_detail(5, 223) && find_item_detail(5, 224));                                                                   // FF VI Hypno Crown, Priest's Miter
    CHECK(find_item_detail(3, 147) == nullptr && find_item_detail(3, 197) == nullptr && find_item_detail(0, 101) == nullptr && find_item_detail(0, 102) == nullptr);
    // spot values (decoded from the games' own master tables;
    { const auto* d = find_item_detail(0, 2); CHECK(d && std::string(d->desc) == "Restores 50 HP." && d->buy == 40 && d->conf == 'H'); }       // FF I Potion
    { const auto* d = find_item_detail(0, 71); CHECK(d && std::string(d->atk) == "9" && std::string(d->acc) == "5" && std::string(d->crit) == "4%" &&
                                                     std::string(d->equip).find("Warrior") != std::string::npos && d->buy == 8); }              // FF I Rapier
    { const auto* d = find_item_detail(0, 145); CHECK(d && std::string(d->def) == "4" && d->buy == 40); }                                      // FF I Leather Armor
    { const auto* d = find_item_detail(1, 121); CHECK(d && std::string(d->def) == "1" && d->buy == 20); }                                      // FF II Clothes
    { const auto* d = find_item_detail(2, 167); CHECK(d && std::string(d->def) == "3" && d->buy == 90); }                                      // FF III Leather Armor
    { const auto* d = find_item_detail(3, 262); CHECK(d && std::string(d->def) == "1" && d->buy == 50); }                                      // FF IV Clothes
    { const auto* d = find_item_detail(4, 213); CHECK(d && std::string(d->def) == "1" && d->buy == 80); }                                      // FF V Leather Armor
    { const auto* d = find_item_detail(5, 244); CHECK(d && std::string(d->def) == "28"); }                                                    // FF VI Leather Armor
    { const auto* d = find_item_detail(5, 300); CHECK(d && std::string(d->desc).find("ancient hero") != std::string::npos); }   // FF VI Hero's Ring (the effect is in the game's text)
    { const auto* d = find_item_detail(3, 150); CHECK(d && std::string(d->atk) == "66" && d->buy == 11000); }                                   // FF IV Fire Lance
    { const auto* d = find_item_detail(4, 21); CHECK(d && d->conf == 'H' && d->sell == 2500); }                                                 // FF V Dragon Fang (master data)

    // the page text
    { ItemSaveFacts f; f.present = true; f.count = 3; f.worn = 0;
      const std::string t = ffpr::item_details_text(0, 2, "Potion", 0, f);
      CHECK(t == "Potion\nItem\n\nRestores 50 HP.\n\nPrice: Buy 40 Gil, sell 20 Gil\n\nIn this save: x3");
      CHECK(t.find("content id") == std::string::npos && t.find("source unverified") == std::string::npos); }
    { ItemSaveFacts f; f.present = true; f.count = 2; f.worn = 2;
      const std::string t = ffpr::item_details_text(0, 71, "Rapier", 1, f);
      CHECK(t.find("ATK 9   ACC 5   Crit 4%") != std::string::npos && t.find("Equip: Warrior") != std::string::npos);
      CHECK(t.find("A sword with a slender blade.") != std::string::npos && t.find("In this save: x2, worn 2 time(s)") != std::string::npos);
      CHECK(t.find("Price: Buy 8 Gil") != std::string::npos); }
    // what the owner saw in the game (#17): these rows override the guide data
    { const std::string t = ffpr::item_details_text(0, 67, "Cat Claws", 1, ItemSaveFacts());
      CHECK(t.find("ATK 22   ACC 35") != std::string::npos && t.find("A weapon with razor-sharp blades") != std::string::npos && t.find("(source unverified)") == std::string::npos); }
    { const std::string t = ffpr::item_details_text(0, 151, "Knight's Armor", 3, ItemSaveFacts());
      CHECK(t.find("DEF 34") != std::string::npos && t.find("Armor crafted from steel plate") != std::string::npos); }
    { const std::string t = ffpr::item_details_text(0, 4, "X-Potion", 0, ItemSaveFacts());
      CHECK(t.find("Fully restores HP") != std::string::npos && t.find("content id") == std::string::npos); }
    { const std::string t = ffpr::item_details_text(0, 145, "Leather Armor", 3, ItemSaveFacts());   // not in the save: no facts block
      CHECK(t.find("DEF 4") != std::string::npos && t.find("In this save") == std::string::npos); }
    { const std::string t = ffpr::item_details_text(1, 30, "Garlic", 0, ItemSaveFacts());          // FF II Garlic: the game's own text, never "source unverified"
      CHECK(t.find("(source unverified)") == std::string::npos && t.find("Deals damage to the undead") != std::string::npos); }
    { ItemSaveFacts f; f.present = true; f.count = 1;                                              // no data (an id without a row): name, category, save facts only
      CHECK(ffpr::item_details_text(5, 99999, "Test Hat", 4, f) == "Test Hat\nHelmet\n\nIn this save: x1"); }
    CHECK(ffpr::item_details_text(5, 300, "Hero's Ring", 5, ItemSaveFacts()).find("\nRelic") != std::string::npos);   // FF VI category 5 = relic
    CHECK(ffpr::item_category_label(3, 5) == "Gloves / accessory" && ffpr::item_category_label(0, 5) == "Gloves" && ffpr::item_category_label(0, 1) == "Weapon");
    CHECK(ffpr::item_brief(0, 71, 1) == "Weapon, ATK 9" && ffpr::item_brief(0, 145, 3) == "Armor, DEF 4" && ffpr::item_brief(0, 2, 0) == "Item, 40 Gil");
    CHECK(ffpr::item_brief(5, 99999, 4) == "Helmet");
    // limits: no page is longer than the message box allows, never shows the raw content id, never empty
    for (int g = 0; g < 6; ++g)
        for (const auto& t : ffpr::item_types(g)) {
            ItemSaveFacts f; f.present = true; f.count = 99; f.worn = 6;
            const std::string txt = ffpr::item_details_text(g, t.id, t.name, t.category, f);
            size_t nl = 0;
            for (char c : txt) nl += c == '\n';
            CHECK(txt.compare(0, std::string(t.name).size(), t.name) == 0 && txt.size() < 900 && nl <= 24);
            CHECK(txt.find("content id") == std::string::npos && txt.find("In this save: x99, worn 6 time(s)") != std::string::npos);
        }
    std::printf("item details: tables and pages checked\n");
}
// ID SAFETY (owner issue #7: ids are unique per game; names may repeat only for flagged candidate ids (flag 1:
// another source puts the name at another id) and those rows are labelled "(id N)"; the FF I / FF IV decisions of the owner's id decisions.
static void check_item_ids() {
    const bool hidden = ffpr::unverified_ids_hidden();
    for (int g = 0; g < 6; ++g) {
        const auto& all = ffpr::item_types(g);
        const auto& off = ffpr::offered_item_types(g);
        std::set<uint32_t> ids;
        std::map<std::string, int> names, labelled_names;
        size_t hidden_n = 0;
        for (const auto& t : all) {
            CHECK(ids.insert(t.id).second);                               // an id appears once
            ++names[t.name];
            if (t.unverified & 1) ++labelled_names[t.name];
            CHECK(!ffpr::is_empty_marker(g, t.id));
            const bool in_off = std::any_of(off.begin(), off.end(), [&](const ffpr::ItemType& o) { return o.id == t.id; });
            CHECK(in_off == ffpr::item_offerable(g, t.id));
            if (!in_off) { ++hidden_n; CHECK((hidden && t.unverified) || t.category == ffpr::kKeyItemCategory); }    // only the hide mode (and key items) keep ids out of the pickers
            const std::string label = ffpr::item_label(g, t.id);
            if (t.unverified & 1) CHECK(label.find("(id " + std::to_string(t.id) + ")") != std::string::npos && label.compare(0, std::string(t.name).size(), t.name) == 0);
            else CHECK(label == t.name);                                  // verified and single-source ids keep the plain name
        }
        CHECK(off.size() + hidden_n == all.size());
        // a name may appear twice only when at least one of its rows is a labelled candidate id
        for (const auto& kv : names) CHECK(kv.second == 1 || labelled_names[kv.first] >= kv.second - 1);
        CHECK(!ffpr::item_offerable(g, 0) && !ffpr::item_offerable(g, 99999));
        CHECK(ffpr::item_label(g, 99999) == "Item 99999");
    }
    auto name_of = [](int g, int64_t id) { const ffpr::ItemType* t = ffpr::find_item_type(g, id); return t ? std::string(t->name) : std::string("-"); };
    // THE OWNER'S IN-GAME TESTS (the owner tests, dev build 0.1.0-dev.58724e9): the ids that crashed are gone, the ids that loaded
    // are verified with the game's own names and plain labels
    auto label_ok = [&](int g, int64_t id, const char* name) { return name_of(g, id) == name && ffpr::item_label(g, id) == name && (ffpr::find_item_type(g, id)->unverified & 1) == 0; };   // plain name, not a labelled candidate
    auto absent = [&](int g, int64_t id) { return ffpr::find_item_type(g, id) == nullptr && !ffpr::item_offerable(g, id); };
    // FF I (#7): another source right: Masamune 103 (another source's 102 bricked the slot), Sasuke's Blade 100 (101 crashed), id 122 is the Crosier
    CHECK(label_ok(0, 100, "Sasuke's Blade") && label_ok(0, 103, "Masamune") && label_ok(0, 122, "Crosier") && label_ok(0, 123, "Wizard's Staff"));
    CHECK(label_ok(0, 165, "Ice Shield") && label_ok(0, 166, "Flame Shield") && absent(0, 101) && absent(0, 102));
    CHECK(label_ok(0, 35, "Protect Drink") && label_ok(0, 2, "Potion"));
    // FF I round 3 (#17, build 0.1.0-dev.b90b5bb): X-Potion 4, Cat Claws 67 and Knight's Armor 151 exist; the tested ids load with another source's names; the holes crash
    CHECK(label_ok(0, 4, "X-Potion") && label_ok(0, 67, "Cat Claws") && label_ok(0, 151, "Knight's Armor"));
    CHECK(label_ok(0, 32, "Giant's Tonic") && label_ok(0, 34, "Strength Tonic") && label_ok(0, 36, "Speed Drink") && label_ok(0, 65, "Mythril Knife") &&
          label_ok(0, 71, "Rapier") && label_ok(0, 96, "Scimitar") && label_ok(0, 114, "Hammer") && label_ok(0, 145, "Leather Armor"));
    for (int64_t hole : {6, 9, 16, 20, 21, 22, 23, 24, 25, 28, 30, 31, 33, 37, 38, 41, 42, 43, 66, 68, 69, 70, 98, 99, 124, 125, 126, 152})   // crashed in the owner's tests (rounds 3 and 4): never offered, warned by Add item by ID
        CHECK(absent(0, hole) && ffpr::item_crashed_in_owner_test(0, hole));
    CHECK(ffpr::item_crashed_in_owner_test(0, 101) && ffpr::item_crashed_in_owner_test(0, 102));
    CHECK(!ffpr::item_crashed_in_owner_test(0, 4) && !ffpr::item_crashed_in_owner_test(0, 67) && !ffpr::item_crashed_in_owner_test(0, 151));
    // FF I round 4 (#17): Nunchaku 104 and Iron Nunchaku 105 load (Attack +12 / +16); Dry Ether 7, Elixir 8 and Protect Drink 35 are verified; 26, 27, 29, 39, 40 are only ASSUMED holes
    // the owner tests): not offered, but NOT in the proven crash list
    CHECK(label_ok(0, 104, "Nunchaku") && label_ok(0, 105, "Iron Nunchaku") && label_ok(0, 7, "Dry Ether") && label_ok(0, 8, "Elixir"));
    for (const auto& t : {std::pair<int, int64_t>{0, 7}, {0, 8}, {0, 35}, {0, 104}, {0, 105}}) {
        const ffpr::ItemType* it = ffpr::find_item_type(t.first, t.second);
        CHECK(it && it->unverified == 0 && ffpr::item_offerable(t.first, t.second));
    }
    for (int64_t h : {26, 27, 29, 39, 40}) CHECK(absent(0, h) && !ffpr::item_crashed_in_owner_test(0, h));
    { const std::string t = ffpr::item_details_text(0, 104, "Nunchaku", 1, ffpr::ItemSaveFacts());
      CHECK(t.find("ATK 12") != std::string::npos && t.find("Wooden nunchaku") != std::string::npos && t.find("content id") == std::string::npos); }
    { const std::string t = ffpr::item_details_text(0, 105, "Iron Nunchaku", 1, ffpr::ItemSaveFacts());
      CHECK(t.find("ATK 16") != std::string::npos && t.find("Nunchaku made of iron") != std::string::npos); }
    // FF I item table: 40 weapons (category 1) and 40 armor pieces (shields 2, armor 3, helmets 4, gloves 5) = the guide's counts
    { int w = 0, a = 0;
      for (const ffpr::ItemType& t : ffpr::item_types(0)) { if (t.category == 1) ++w; else if (t.category >= 2 && t.category <= 5) ++a; }
      CHECK(w == 40 && a == 40); }
    // no FF I key item is in the item table (key items are 45-61, all verified, kept in the master data tsv: a key item editor is a future phase)
    for (int64_t k = 45; k <= 61; ++k) CHECK(ffpr::find_item_type(0, k) == nullptr);
    // FF II (#10): another source's Bronze Shield 203 crashed (103 loads), 100 crashed (Yoichi Bow is 101)
    CHECK(label_ok(1, 101, "Yoichi Bow") && label_ok(1, 103, "Bronze Shield") && label_ok(1, 130, "Dragon Armor") && absent(1, 100) && absent(1, 203));
    // FF III (#11): both staves one id lower than another source, Rune Staff is 82
    CHECK(label_ok(2, 80, "Light Staff") && label_ok(2, 81, "Golem Staff") && label_ok(2, 82, "Rune Staff"));
    CHECK(label_ok(2, 156, "Black Cowl") && label_ok(2, 157, "Chakra Band") && label_ok(2, 181, "Black Belt Gi"));
    // FF II round 3 (#16, build 0.1.0-dev.b90b5bb): the block edges load with the table's names (another source's order is right; a model's 85/86 and a wiki's tome order are wrong);
    // 185 and 190 were reported with a question mark (confidence M) but are recorded as loaded; 191, 192 and 207 crash; 1, 212 and 520 load but show nothing
    // (the owner tests: not offered); the 14 key items 2-15 are kept in the master data tsv, not in the item table
    CHECK(label_ok(1, 46, "Hellfire") && label_ok(1, 48, "Knife") && label_ok(1, 85, "Excalibur") && label_ok(1, 86, "Masamune") && label_ok(1, 99, "Ice Bow") &&
          label_ok(1, 110, "Aegis Shield") && label_ok(1, 111, "Leather Cap") && label_ok(1, 140, "Black Garb") && label_ok(1, 141, "Leather Gloves") && label_ok(1, 150, "Power Armlet"));
    CHECK(label_ok(1, 151, "Fire Tome") && label_ok(1, 164, "Toad Tome") && label_ok(1, 166, "Death Tome") && label_ok(1, 183, "Sap Tome") && label_ok(1, 185, "Slow Tome") && label_ok(1, 190, "Ultima Tome"));
    for (int64_t hole : {191, 192, 207}) CHECK(absent(1, hole) && ffpr::item_crashed_in_owner_test(1, hole));
    for (int64_t invisible : {1, 212, 520}) CHECK(absent(1, invisible) && !ffpr::item_crashed_in_owner_test(1, invisible));
    for (int64_t k = 2; k <= 15; ++k) CHECK(ffpr::find_item_type(1, k) == nullptr);
    // FF III round 3 (#18): the consumable and gear block ends load with the table's names and the game's own descriptions; the wiki-only name "Earthen Drums" is confirmed;
    // spells are inventory items (278-333, Items tab); the key items 38-49 (the master data tsv) are not in the item table; 1, 203, 240, 273, 277, 334 load but show nothing
    CHECK(label_ok(2, 17, "Zeus's Wrath") && label_ok(2, 25, "Earthen Drums") && label_ok(2, 27, "Demon's Sigh") && label_ok(2, 37, "White Musk") && label_ok(2, 14, "Magic Key") &&
          label_ok(2, 55, "Orichalcum") && label_ok(2, 72, "Onion Sword") && label_ok(2, 134, "Loki Harp") && label_ok(2, 148, "Onion Shield") && label_ok(2, 164, "Onion Helm") &&
          label_ok(2, 189, "Onion Armor") && label_ok(2, 202, "Onion Gauntlets"));
    CHECK(label_ok(2, 278, "Cure") && label_ok(2, 285, "Teleport") && label_ok(2, 296, "Curaja") && label_ok(2, 302, "Fire") && label_ok(2, 333, "Bahamur") &&
          label_ok(2, 70, "Excalibur") && label_ok(2, 84, "Mythril Rod") && label_ok(2, 88, "Omnirod") && label_ok(2, 131, "Rune Bell"));
    for (int64_t k = 38; k <= 49; ++k) CHECK(ffpr::find_item_type(2, k) == nullptr);
    for (int64_t invisible : {1, 203, 240, 273, 277, 334}) CHECK(absent(2, invisible) && !ffpr::item_crashed_in_owner_test(2, invisible));
    { const std::string t = ffpr::item_details_text(2, 17, "Zeus's Wrath", 1, ffpr::ItemSaveFacts());
      CHECK(t.find("Deals lightning damage") != std::string::npos && t.find("content id") == std::string::npos); }
    { const std::string t = ffpr::item_details_text(2, 72, "Onion Sword", 1, ffpr::ItemSaveFacts());
      CHECK(t.find("ATK 160") != std::string::npos && t.find("A sword of unparalleled attack power") != std::string::npos); }
    { const std::string t = ffpr::item_details_text(2, 148, "Onion Shield", 1, ffpr::ItemSaveFacts());
      CHECK(t.find("DEF 30") != std::string::npos && t.find("prevents many kinds of status ailments") != std::string::npos); }
    // FF IV (#8): a reference editor right in every conflict; another source's 147 and 197 crashed; the bow run is one id higher
    CHECK(label_ok(3, 41, "Rage of the Gods") && label_ok(3, 143, "Defender") && label_ok(3, 217, "Blitz Whip") && label_ok(3, 59, "Crystal") && label_ok(3, 521, "Crossbow"));
    CHECK(label_ok(3, 198, "Great Bow") && label_ok(3, 199, "Killer Bow") && label_ok(3, 200, "Elven Bow") && label_ok(3, 201, "Yoichi's Bow") && label_ok(3, 202, "Artemis's Bow"));
    CHECK(label_ok(3, 39, "Arctic Wind") && label_ok(3, 219, "Dragon's Whisker") && absent(3, 147) && absent(3, 197));
    // FF V (#9): another source right; 53 is the second tablet (a key item), not the World Map
    CHECK(label_ok(4, 27, "Ash") && label_ok(4, 56, "World Map") && label_ok(4, 172, "Moonring Blade") && label_ok(4, 173, "Rising Sun") && absent(4, 53));
    // FF V round 3 (#15, FF V index 4; its failure mode is a HANG): Shuriken 28 / Fuma Shuriken 29, the summon items 33-35, Dragon Seal 36, Omega Badge 37 load (Items tab);
    // the hang ids are not offered (Thornlet 211 of another source does not exist); Elven Mantle is 262 in the game (another source 261), the Kornago Gourd is 266 (found in the game's master content table)
    CHECK(label_ok(4, 28, "Shuriken") && label_ok(4, 29, "Fuma Shuriken") && label_ok(4, 33, "Ramuh") && label_ok(4, 34, "Catoblepas") && label_ok(4, 35, "Golem"));
    CHECK(label_ok(4, 36, "Dragon Seal") && label_ok(4, 37, "Omega Badge") && label_ok(4, 262, "Elven Mantle") && label_ok(4, 60, "Knife") && label_ok(4, 72, "Chicken Knife") && label_ok(4, 95, "Brave Blade"));
    CHECK(label_ok(4, 266, "Kornago Gourd"));   // master data
    CHECK(absent(4, 30) && absent(4, 31) && absent(4, 32) && absent(4, 38) && absent(4, 41) && absent(4, 46) && absent(4, 48) && absent(4, 211));
    // FF VI (#12): the GBA order was right: Hypno Crown 223, Priest's Miter 224 (Bard's Hat is the SNES name)
    CHECK(label_ok(5, 223, "Hypno Crown") && label_ok(5, 224, "Priest's Miter"));
    // every id the owner tested and that loaded is fully verified (flag 0), not even silent
    {
        const int tested[][2] = {{0, 100}, {0, 103}, {0, 122}, {0, 166}, {0, 7}, {0, 8}, {0, 35}, {0, 104}, {0, 105}, {1, 101}, {1, 103}, {1, 130}, {2, 80}, {2, 81}, {2, 82}, {2, 156}, {2, 157}, {2, 181},
                                 {3, 41}, {3, 143}, {3, 198}, {3, 199}, {3, 200}, {3, 201}, {3, 202}, {3, 521}, {3, 217}, {4, 27}, {4, 56}, {4, 172}, {4, 173}, {5, 223}, {5, 224},
                                 // round 3 (issues #16, #18): FF II (index 1) and FF III (index 2) block edges, weapons, spells and consumables that loaded with the table's names
                                 {1, 46}, {1, 48}, {1, 85}, {1, 86}, {1, 99}, {1, 110}, {1, 111}, {1, 140}, {1, 141}, {1, 150}, {1, 151}, {1, 164}, {1, 166}, {1, 183}, {1, 185}, {1, 190},
                                 {2, 17}, {2, 25}, {2, 27}, {2, 37}, {2, 14}, {2, 55}, {2, 72}, {2, 134}, {2, 148}, {2, 164}, {2, 189}, {2, 202}, {2, 278}, {2, 70}, {2, 84}, {2, 88}, {2, 131},
                                 {2, 285}, {2, 296}, {2, 302}, {2, 333},
                                 // round 2 (issue #13): all 13 candidates load; round 3 (#14): Crystal 59 and Membership Pass 60 show under the Items tab: normal items
                                 {1, 25}, {3, 30}, {3, 33}, {3, 34}, {3, 35}, {3, 42}, {3, 59}, {3, 60}, {3, 76}, {3, 77}, {3, 78}, {3, 79}, {3, 520}, {4, 102},
                                 // round 3 (issue #19): FF VI (index 5) Rename Card, Heiji's Jitte, Safety Bit, Sprint Shoes load with the table's names
                                 {5, 25}, {5, 313}, {5, 319}, {5, 329},
                                 // round 3 (issue #15): FF V (index 4)
                                 {4, 28}, {4, 29}, {4, 33}, {4, 34}, {4, 35}, {4, 36}, {4, 37}, {4, 60}, {4, 72}, {4, 95}, {4, 262},
                                 // round 4 (issue #15): FF V block probes that loaded with the game names (the owner's answers of 2026-12-08)
                                 {4, 194}, {4, 220}, {4, 261}, {4, 190}, {4, 195}, {4, 203}, {4, 210}, {4, 242}, {4, 247}, {4, 255}, {4, 259}, {4, 260}, {4, 214}, {4, 219}, {4, 221},
                                 {4, 230}, {4, 239}, {4, 178}, {4, 183}, {4, 188}, {4, 70}, {4, 86}, {4, 108}, {4, 125}, {4, 134}, {4, 143}, {4, 156}, {4, 158}, {4, 3}, {4, 14},
                                 {4, 21}, {4, 23}, {4, 26},
                                 // round 5 (issue #15): the owner's answers to the revised probes (steps 1-3 and batches B1-B5: all loaded ids carry the game's names)
                                 {4, 218}, {4, 238}, {4, 248}, {4, 251}, {4, 254}, {4, 256}, {4, 258}, {4, 215}, {4, 216}, {4, 231}, {4, 237}, {4, 103}, {4, 105}, {4, 107}, {4, 109},
                                 {4, 110}, {4, 116}, {4, 118}, {4, 73}, {4, 75}, {4, 88}, {4, 93}, {4, 127}, {4, 136}, {4, 191}, {4, 204}, {4, 212}};
        for (const auto& t : tested) { const ffpr::ItemType* it = ffpr::find_item_type(t[0], t[1]); CHECK(it && it->unverified == 0 && ffpr::item_offerable(t[0], t[1])); }
    }
    // ROUND 2 (issue #13): nothing is labelled any more; the round 2 ids have plain names and the descriptions the owner saw in the game
    CHECK(label_ok(1, 25, "Ether") && label_ok(3, 30, "Siren") && label_ok(3, 33, "Red Fang") && label_ok(3, 34, "White Fang") && label_ok(3, 35, "Blue Fang") && label_ok(3, 42, "Gaia Drum"));
    CHECK(label_ok(3, 76, "Goblin") && label_ok(3, 77, "Bomb") && label_ok(3, 78, "Cockatrice") && label_ok(3, 79, "Mind Flayer") && label_ok(3, 520, "Grimoire") && label_ok(4, 102, "Twin Lance"));
    // ROUND 3 (issue #14): nothing is labelled any more; FF IV id 61 crashed and is gone from the table; every id has its plain name
    // FF V round 4 (#15): ten INFERRED ids (forced between verified anchors or one hole assumed) are labelled "Name (id N)" candidates until tested
    // everything else has its plain name
    // FF V round 5 (#15): the owner's probes resolved all of them (B1 and B3 matched; 252, 253, 257 and Genji Armor 240 are forced between verified anchors): nothing is labelled
    const std::set<int64_t> ff5_candidates = {};
    for (int g = 0; g < 6; ++g)
        for (const auto& t : ffpr::item_types(g)) {
            const bool cand = g == 4 && ff5_candidates.count(t.id) != 0;
            CHECK(((t.unverified & 1) != 0) == cand);
            const std::string lab = ffpr::item_label(g, t.id);
            if (cand) CHECK(lab.find("(id " + std::to_string(t.id) + ")") != std::string::npos && lab.compare(0, std::string(t.name).size(), t.name) == 0);
            else CHECK(lab == std::string(t.name));
        }
    // FF V round 4 (#15): what the game showed at the block probes (names), the holes that hang (193, 250, 263), and the moved items
    CHECK(label_ok(4, 194, "Green Beret") && label_ok(4, 220, "Silver Plate") && label_ok(4, 261, "Silver Specs") && label_ok(4, 219, "Kenpo Gi") && label_ok(4, 239, "Crystal Armor"));
    CHECK(label_ok(4, 255, "Flame Ring") && label_ok(4, 259, "Cursed Ring") && label_ok(4, 260, "Kaiser Knuckles") && label_ok(4, 108, "Mythril Hammer") && label_ok(4, 190, "Leather Cap"));
    CHECK(label_ok(4, 195, "Headband") && label_ok(4, 203, "Ribbon") && label_ok(4, 210, "Genji Helm") && label_ok(4, 242, "Mythril Gloves") && label_ok(4, 247, "Silver Armlet"));
    CHECK(label_ok(4, 214, "Angel Robe") && label_ok(4, 221, "Ninja Suit") && label_ok(4, 230, "Luminous Robe") && label_ok(4, 178, "Leather Shield") && label_ok(4, 183, "Aegis Shield") &&
          label_ok(4, 188, "Genji Shield"));
    CHECK(label_ok(4, 70, "Man-Eater") && label_ok(4, 86, "Enhancer") && label_ok(4, 125, "Murakumo") && label_ok(4, 134, "Wonder Wand") && label_ok(4, 143, "Flail") &&
          label_ok(4, 156, "Artemis's Bow") && label_ok(4, 158, "Silver Harp"));
    CHECK(label_ok(4, 3, "Hi-Potion") && label_ok(4, 14, "Elixir") && label_ok(4, 21, "Dragon Fang") && label_ok(4, 23, "Magic Lamp") && label_ok(4, 26, "Lightning Scroll"));
    CHECK(absent(4, 193) && absent(4, 250) && absent(4, 263) && absent(4, 106));
    // FF V round 5 (#15): the armor holes are 217 and 233 (both hang), Copper Cuirass is 218, Bronze Armor .. Diamond Armor are 234-238, Thornlet is 212, 241 and 264 hang
    CHECK(absent(4, 217) && absent(4, 233) && absent(4, 241) && absent(4, 264) && absent(4, 211));
    CHECK(label_ok(4, 218, "Copper Cuirass") && label_ok(4, 234, "Bronze Armor") && label_ok(4, 235, "Iron Armor") && label_ok(4, 236, "Mythril Armor") &&
          label_ok(4, 237, "Golden Armor") && label_ok(4, 238, "Diamond Armor") && label_ok(4, 212, "Thornlet"));
    // the formerly inferred ids sit at their new places (round 5: verified or forced between verified anchors, plain names)
    CHECK(ffpr::item_name(4, 107) == "Battle Axe" && ffpr::item_name(4, 109) == "Ogre Killer" && ffpr::item_name(4, 240) == "Genji Armor" && ffpr::item_name(4, 251) == "Leather Shoes" &&
          ffpr::item_name(4, 252) == "Hermes' Sandals" && ffpr::item_name(4, 253) == "Red Slippers" && ffpr::item_name(4, 254) == "Angel Ring" && ffpr::item_name(4, 256) == "Coral Ring" &&
          ffpr::item_name(4, 257) == "Reflect Ring" && ffpr::item_name(4, 258) == "Protect Ring");
    CHECK(ffpr::find_item_type(3, 61) == nullptr && ffpr::find_item_type(3, 62) == nullptr && !ffpr::item_offerable(3, 61));
    {
        // owner test #14: Crystal 59 and Membership Pass 60 show under the ITEMS tab from either list: normal items, offered, plain names (the
        // earlier key item marking was removed); the FF IV key items 62-75 (Dark Matter 65 among them) are in the master data tsv, not in the table
        for (int64_t id : {59, 60}) {
            const ffpr::ItemType* k = ffpr::find_item_type(3, id);
            CHECK(k && k->category == 0 && k->unverified == 0 && ffpr::item_offerable(3, id));
            const auto& off = ffpr::offered_item_types(3);
            CHECK(std::any_of(off.begin(), off.end(), [&](const ffpr::ItemType& o) { return o.id == static_cast<uint32_t>(id); }));
            CHECK(ffpr::item_label(3, id) == ffpr::item_name(3, id) && std::string(ffpr::item_category_name(k->category)) == "Item");
        }
        CHECK(ffpr::item_name(3, 60) == "Membership Pass" && ffpr::item_name(3, 59) == "Crystal");
        for (int64_t id = 62; id <= 75; ++id) CHECK(ffpr::find_item_type(3, id) == nullptr);
        // details: Membership Pass has the description the owner saw and no key item line any more
        const std::string kt = ffpr::item_details_text(3, 60, ffpr::item_label(3, 60), 0, ffpr::ItemSaveFacts());
        CHECK(kt.find("Proof of membership at King's Pub") != std::string::npos && kt.find("Key item") == std::string::npos);
        const std::string tl = ffpr::item_details_text(4, 102, ffpr::item_label(4, 102), 1, ffpr::ItemSaveFacts());
        CHECK(tl.find("A special lance that cuts enemies twice") != std::string::npos && tl.find("ATK 61") != std::string::npos);
        const std::string si = ffpr::item_details_text(3, 30, ffpr::item_label(3, 30), 0, ffpr::ItemSaveFacts());
        CHECK(si.find("An alarm that calls monsters") != std::string::npos);
    }
    // the ids that crashed the game in the owner's tests (the generator's FFPR_CRASH_IDS from id_owner_tests.tsv): the test tool warns before writing one
    CHECK(ffpr::item_crashed_in_owner_test(4, 193) && ffpr::item_crashed_in_owner_test(4, 250) && ffpr::item_crashed_in_owner_test(4, 263) && ffpr::item_crashed_in_owner_test(4, 211) &&
          ffpr::item_crashed_in_owner_test(4, 30) && ffpr::item_crashed_in_owner_test(4, 217) && ffpr::item_crashed_in_owner_test(4, 233) &&
          ffpr::item_crashed_in_owner_test(4, 241) && ffpr::item_crashed_in_owner_test(4, 264));   // FF V round 3/4/5: hangs
    CHECK(ffpr::item_crashed_in_owner_test(0, 101) && ffpr::item_crashed_in_owner_test(0, 102) && ffpr::item_crashed_in_owner_test(1, 100) &&
          ffpr::item_crashed_in_owner_test(1, 203) && ffpr::item_crashed_in_owner_test(3, 147) && ffpr::item_crashed_in_owner_test(3, 197) &&
          ffpr::item_crashed_in_owner_test(1, 191) && ffpr::item_crashed_in_owner_test(1, 192) && ffpr::item_crashed_in_owner_test(1, 207));
    // FF VI round 3 (#19, index 5; 'infinite save loading'): the hole 184-196 (13 ids, the GBA-only Dragons' Den weapons do not exist here), 51 and 57, 243 and 330 hang;
    // 62 (Esper id) loads without showing anything (the owner tests) and 52-56 are only ASSUMED holes (the owner tests): none of these is a proven crash
    for (int64_t id = 184; id <= 196; ++id) CHECK(ffpr::item_crashed_in_owner_test(5, id));
    for (int64_t id : {51, 57, 243, 330}) CHECK(ffpr::item_crashed_in_owner_test(5, id));
    for (int64_t id : {25, 313, 319, 329, 223, 224, 62, 52, 53, 54, 55, 56, 58, 39, 50}) CHECK(!ffpr::item_crashed_in_owner_test(5, id));
    for (int64_t id : {51, 57, 243, 330, 184, 190, 196}) CHECK(!ffpr::item_offerable(5, id));
    // FF IV round 3 (#14): the holes that crashed; 415, 519, 522 load but show nothing (the owner tests): not crashes; 59, 60, 65 load
    for (int64_t id : {8, 31, 32, 61, 80, 103, 126, 144, 145, 146, 240, 261, 289, 310}) CHECK(ffpr::item_crashed_in_owner_test(3, id));
    for (int64_t id : {59, 60, 65, 415, 519, 522, 62, 75}) CHECK(!ffpr::item_crashed_in_owner_test(3, id));
    CHECK(!ffpr::item_crashed_in_owner_test(0, 103) && !ffpr::item_crashed_in_owner_test(0, 100) && !ffpr::item_crashed_in_owner_test(2, 101) && !ffpr::item_crashed_in_owner_test(5, 102));
    CHECK(ffpr::add_by_id_confirm_text(0, 102, ffpr::ItemList::Normal).find("This id crashed the game in an earlier test.") != std::string::npos);
    CHECK(ffpr::item_label_by_id(0, 102) == "Unknown item (id 102)" && ffpr::item_label_by_id(0, 103) == "Masamune (by id)");
    // every id in the owner's unmodified exports is verified (check_item_edits asserts known ids; here: none of them is a labelled candidate)
    std::printf("item ids: tables, labels and decisions checked (%s mode)\n", hidden ? "hide" : "label");
}
int main(int argc, char** argv) {
    if (!fs::exists("tests/fixtures/ref")) { std::printf("skipped (no fixtures): the game tests need the saves of your own game in tests/fixtures/ref\n"); return 0; }
    if (argc < 2) { std::printf("usage: test_game DIR\n"); return 2; }

    check_item_details();
    check_item_ids();

    // ---- names and roles ----
    CHECK(game::is_slot_name(kSlot1) && game::is_slot_name(kSlot2) && game::is_slot_name(kAuto) && game::is_slot_name(kQuick));
    CHECK(!game::is_slot_name(kProgress) && !game::is_slot_name(kSettings));
    CHECK(game::is_save_file_name(kProgress) && game::is_save_file_name(kSettings) && !game::is_save_file_name(".nx_save_meta.bin"));
    CHECK(game::next_slot_filename({kSlot1, kSlot2, kAuto, kQuick, kProgress, kSettings}, kSlot1) == ffpr::kManualSlotNames[2]);   // slot 3
    CHECK(game::no_free_slot_text() == "All 20 save slots are taken." && game::append_policy_text() == "the lowest free slot (1-20)");

    // ---- crypto: Rijndael-256 is a permutation, CBC round trips; json: escapes ----
    {
        uint8_t key[32], iv[32];
        for (int i = 0; i < 32; ++i) { key[i] = static_cast<uint8_t>(i * 7 + 1); iv[i] = static_cast<uint8_t>(255 - i); }
        std::vector<uint8_t> plain(96), enc, dec;
        for (size_t i = 0; i < plain.size(); ++i) plain[i] = static_cast<uint8_t>(i * 31);
        CHECK(ffpr::cbc_encrypt(key, iv, plain, enc) && enc != plain && ffpr::cbc_decrypt(key, iv, enc, dec) && dec == plain);
        CHECK(!ffpr::cbc_encrypt(key, iv, std::vector<uint8_t>(33), enc));
        ffpr::JVal v; std::string err;
        const std::string text = "{\"a\":[1,2.50,\"x\\\"y\\\\z\\n\\u0001\\u00e9\",true,null],\"b\":{}}";
        CHECK(ffpr::json_parse(text, v, err) && ffpr::json_dump(v) == "{\"a\":[1,2.50,\"x\\\"y\\\\z\\n\\u0001\xc3\xa9\",true,null],\"b\":{}}");
        CHECK(!ffpr::json_parse("{\"a\":", v, err) && !ffpr::json_parse("[1] x", v, err));
        CHECK(ffpr::group_digits(1234567) == "1.234.567" && ffpr::group_digits(0) == "0" && ffpr::playtime_text(3725.9) == "1:02:05");
        CHECK(ffpr::timestamp_text("12/1/2026 7:49:59 PM") == "2026-12-01 19:49" && ffpr::timestamp_text("1/5/2027 12:03:00 AM") == "2027-01-05 00:03" && ffpr::timestamp_text("x").empty());
    }

    // ---- per-game limits (generated from the games' own game_constant_int; no fixtures needed) ----
    {
        CHECK(ffpr::gil_max(0) == 999999);   // FF I: the game's own cap
        for (int g = 1; g < 6; ++g) CHECK(ffpr::gil_max(g) == 9999999);
        CHECK(ffpr::limits_for_game(5).exp == 15000000 && ffpr::limits_for_game(0).exp == 9999999);
        for (int g = 0; g < 6; ++g) CHECK(ffpr::limits_for_game(g).item_stack == 99 && ffpr::item_stack_max(g) == 99 && ffpr::limits_for_game(g).level == 99);
        CHECK(ffpr::gil_max(-1) == 999999 && ffpr::gil_max(6) == 999999);   // an unlisted title gets the strictest limit
        ffsm::project::select_title(0);
        CHECK(ffpr::gil_max_active() == 999999);
        ffsm::project::select_title(1);
        CHECK(ffpr::gil_max_active() == 9999999);
        ffsm::project::select_title(0);
    }

    // ---- the six exports ----
    int files_checked = 0, tails = 0;
    for (const Expect& ex : kExpect) {
        ZipFiles z;
        CHECK(load_export("ff" + std::to_string(ex.game), z));
        if (z.empty()) continue;
        std::printf("FF%d: %zu files\n", ex.game, z.size());
        CHECK(check_gil_edits(z, ("FF" + std::to_string(ex.game)).c_str(), ex.game - 1) == (ex.has_quick ? 4 : 3));   // slot 1, slot 2, auto (+ quick)
        CHECK(check_item_edits(z, ("FF" + std::to_string(ex.game)).c_str(), ex.game - 1) == (ex.has_quick ? 4 : 3));
        // every save file: decrypts, rebuilds BYTE FOR BYTE through unpack/pack (stale tails included)
        for (const auto& f : z) {
            if (f.first == ".nx_save_meta.bin") { CHECK(!game::is_save_file_name(f.first) && !game::inspect(f.first, f.second).is_slot); continue; }
            ffpr::Unpacked u; std::string err;
            CHECK(game::is_save_file_name(f.first));
            CHECK(ffpr::unpack(f.second, u, err));
            std::vector<uint8_t> again;
            CHECK(ffpr::pack(u.json, u.tail, again, err) && again == f.second);
            tails += u.tail.empty() ? 0 : 1;
            // parse + dump identical (the writer reproduces the game's JSON text) and the nested userData too
            ffpr::JVal root, nest;
            CHECK(ffpr::json_parse(u.json, root, err) && ffpr::json_dump(root) == u.json);
            if (ffpr::nested(root, "userData", nest)) CHECK(ffpr::json_dump(nest) == root.get("userData")->s);
            // Docs of slots rebuild identically too (doc_open / doc_file is what the engine uses)
            if (game::is_slot_name(f.first)) {
                game::Doc d;
                CHECK(game::doc_open(f.first, f.second, d, err) && game::doc_file(d) == f.second && game::doc_same(d, d));
                std::vector<uint8_t> copy = f.second;
                CHECK(game::restorable(f.first, f.second) && game::finalize(f.first, copy) && copy == f.second);
                std::vector<uint8_t> bad = f.second; bad[3] ^= 1;   // first block: the format has no checksum, only damage that breaks the stream is detectable
                CHECK(!game::restorable(f.first, bad) && !game::inspect(f.first, bad).valid);
            }
            ++files_checked;
        }
        // roles and values of slot 1 / slot 2 (V)
        const auto* s1 = find(z, kSlot1); const auto* s2 = find(z, kSlot2);
        CHECK(s1 && s2);
        if (!s1 || !s2) continue;
        const SaveInfo i1 = game::inspect(kSlot1, *s1), i2 = game::inspect(kSlot2, *s2);
        CHECK(i1.is_slot && i1.valid && i1.slot == 1 && i1.label == "Slot 1" && i1.group == 0 && i1.section.empty());
        CHECK(i2.is_slot && i2.valid && i2.slot == 2 && i2.label == "Slot 2");
        game::Doc d1, d2; std::string err;
        CHECK(game::doc_open(kSlot1, *s1, d1, err) && game::doc_open(kSlot2, *s2, d2, err));
        ffpr::SlotSummary a, b;
        CHECK(ffpr::summarize(d1.root, a, err) && ffpr::summarize(d2.root, b, err));
        {   // V: the stock of slot 1 as read from the owner's save: real items per game + the five "[Empty ...]" markers, worn gear counted in the stock
            const int real[6] = {3, 6, 6, 10, 3, 6};
            std::vector<ffpr::ItemEntry> it;
            CHECK(ffpr::list_items(d1, ex.game - 1, it));
            int n_real = 0, n_marker = 0;
            for (const auto& e : it) { (e.marker ? n_marker : n_real)++; }
            CHECK(n_real == real[ex.game - 1] && n_marker == 5 && it.size() == static_cast<size_t>(n_real + n_marker));
            auto has = [&](const char* name, int64_t count, int worn) {
                for (const auto& e : it) if (!e.marker && ffpr::item_name(ex.game - 1, e.id) == name) return e.count == count && e.worn == worn;
                return false;
            };
            if (ex.game == 1) CHECK(has("Knife", 2, 2) && has("Clothes", 4, 4) && has("Staff", 2, 2));
            if (ex.game == 4) CHECK(has("Dark Sword", 1, 1) && has("Iron Helm", 1, 1));
            if (ex.game == 6) CHECK(has("Mythril Knife", 1, 1) && has("Buckler", 3, 3) && has("Mythril Sword", 2, 2) && has("Potion", 1, 0));
            if (ex.game == 5) CHECK(has("Potion", 3, 0) && has("Broadsword", 1, 1));
        }
        CHECK(a.lead_name == ex.lead && a.gil == ex.gil && static_cast<long>(a.play_seconds) == ex.play_s && b.gil == ex.gil);
        CHECK(a.save_count == 1 && b.save_count == 2 && b.play_seconds >= a.play_seconds && !a.saved.empty() && a.saved <= b.saved);
        CHECK(i1.summary == std::string(ex.lead) + "  |  Gil " + ffpr::group_digits(ex.gil) + "  |  " + ffpr::playtime_text(a.play_seconds) + "  |  " + a.saved);
        CHECK(i1.brief == ffpr::playtime_text(a.play_seconds) + ", Gil " + ffpr::group_digits(ex.gil));
        // slot 2 differs from slot 1 only in id, timeStamp, userData.playTime, userData.saveCompleteCount (V, KB 04)
        CHECK(!game::doc_same(d1, d2));
        // auto save (id 21) / quick save (id 22): own section; FF I has no quick save
        const auto* au = find(z, kAuto); const auto* qu = find(z, kQuick);
        CHECK(au != nullptr && (qu != nullptr) == ex.has_quick);
        if (au) { const SaveInfo ia = game::inspect(kAuto, *au); CHECK(ia.valid && ia.slot == 21 && ia.label == "Auto save" && ia.group == 1 && ia.section == "Auto and quick save"); }
        if (qu) { const SaveInfo iq = game::inspect(kQuick, *qu); CHECK(iq.valid && iq.slot == 22 && iq.label == "Quick save" && iq.group == 1); }
        // names and ids: a file holds the id of its own name. A slot copied under another name is invalid until the retarget hook
        // (template 1.7.0) rewrites its id; auto and quick are never targets; progress / settings names are no slot names
        CHECK(!game::inspect(kSlot2, *s1).valid && !game::restorable(kSlot2, *s1));
        CHECK(!game::inspect(kAuto, *s1).valid && !game::restorable(kAuto, *s1) && !game::inspect(kQuick, *s1).valid);
        if (au) CHECK(!game::inspect(kSlot1, *au).valid);
        {   // retarget: every source (slot 1, slot 2, auto, quick) into every one of the 20 slot names
            std::vector<const std::vector<uint8_t>*> sources = {s1, s2};
            if (au) sources.push_back(au);
            if (qu) sources.push_back(qu);
            for (const auto* src : sources) {
                ffpr::JVal sroot; std::string e0;
                CHECK(read_slot_json_t(*src, sroot, e0));
                for (int n = 1; n <= 20; ++n) {
                    std::vector<uint8_t> copy = *src;
                    const std::string target = ffpr::slot_file_name(n);
                    CHECK(ffsm::retarget_for_slot(target, copy));
                    const SaveInfo ci = game::inspect(target, copy);
                    CHECK(ci.valid && ci.slot == n && game::restorable(target, copy));
                    ffpr::JVal croot; std::string e1;
                    CHECK(read_slot_json_t(copy, croot, e1));
                    const ffpr::JVal* cid = croot.get("id");
                    CHECK(cid && cid->as_int() == n);
                    ffpr::JVal a2 = sroot, b2 = croot;      // everything but the id is the source's (key order and number text too)
                    a2.get("id")->s = "0"; b2.get("id")->s = "0";
                    CHECK(ffpr::json_dump(a2) == ffpr::json_dump(b2));
                    game::Doc dd0; std::string e2;
                    CHECK(game::doc_open(target, copy, dd0, e2) && game::doc_file(dd0) == copy);   // and it round trips exactly
                }
            }
            std::vector<uint8_t> same = *s1;   // already that slot: the bytes do not change
            CHECK(ffsm::retarget_for_slot(kSlot1, same) && same == *s1);
            std::vector<uint8_t> x = *s1;      // auto, quick, progress, settings, unknown names are no targets
            CHECK(!ffsm::retarget_for_slot(kAuto, x) && !ffsm::retarget_for_slot(kQuick, x) && !ffsm::retarget_for_slot(kProgress, x) &&
                  !ffsm::retarget_for_slot(kSettings, x) && !ffsm::retarget_for_slot("nonsense", x) && x == *s1);
        }
        // progress and settings: not slots, but save files that may be restored
        const auto* pr = find(z, kProgress); const auto* se = find(z, kSettings);
        CHECK(pr && se && !game::inspect(kProgress, *pr).is_slot && !game::inspect(kSettings, *se).is_slot);
        CHECK(game::restorable(kProgress, *pr) && game::restorable(kSettings, *se) && !game::restorable(kProgress, *se) && !game::restorable(kSettings, *pr));
        CHECK(!game::inspect(kProgress, *pr).valid && !game::inspect(kProgress, *pr).reason.empty());
        // Gil edit: only owendGil changes, limits, the rebuilt file is valid and describes itself
        game::Doc e = d1;
        ffsm::project::select_title(ex.game - 1);
        const int64_t gmax = ffpr::gil_max(ex.game - 1);
        CHECK(ffpr::set_gil(e, gmax) && !ffpr::set_gil(e, gmax + 1) && !ffpr::set_gil(e, -1));
        game::doc_after_edit(e);
        const auto ef = game::doc_file(e);
        CHECK(!ef.empty() && ef != *s1 && game::inspect(kSlot1, ef).valid && !game::doc_same(d1, e));
        const auto ch = describe_changes(d1, e);
        CHECK(ex.gil == gmax || (ch.size() == 1 && ch[0].label == "Gil" && ch[0].after == ffpr::group_digits(gmax) && pending_summary(ch) == "Gil"));
        game::Doc back;
        CHECK(game::doc_open(kSlot1, ef, back, err) && ffpr::summarize(back.root, b, err) && b.gil == gmax);
        CHECK(ffpr::set_gil(back, ex.gil) && game::doc_same(back, d1));   // setting it back restores the same content
        CHECK(game::doc_info(d1).size() >= 4 && game::doc_info(d1)[2].first == "Gil");
        (void)ex.title_id;
    }
    CHECK(files_checked == 35);   // 6 games x (5 or 6 save files + JKSV meta excluded) = 35 (V: KB 03)
    CHECK(tails == 3);            // the three auto saves with non-zero leftover bytes (FF II, IV, VI)

    // ---- the two full exports (20 manual slots + quick + auto, FF I and FF VI): the slot name table (V) ----
    {
        std::map<std::string, int> ids[2];   // file name -> JSON id, per game
        const char* const dirs[2] = {"ff1_full", "ff6_full"};
        for (int g = 0; g < 2; ++g) {
            ZipFiles z;
            CHECK(load_export(dirs[g], z));
            if (z.empty()) continue;
            std::vector<std::string> names;
            int slot_files = 0;
            for (const auto& f : z) {
                if (f.first == ".nx_save_meta.bin") continue;
                names.push_back(f.first);
                ffpr::Unpacked u; std::string err;
                CHECK(game::is_save_file_name(f.first) && ffpr::unpack(f.second, u, err));
                std::vector<uint8_t> again;
                CHECK(ffpr::pack(u.json, u.tail, again, err) && again == f.second);   // every file rebuilds byte for byte
                ffpr::JVal root;
                CHECK(ffpr::json_parse(u.json, root, err));
                const ffpr::JVal* id = root.get("id");
                ids[g][f.first] = id ? static_cast<int>(id->as_int()) : 0;
                if (!game::is_slot_name(f.first)) continue;
                ++slot_files;
                game::Doc d;
                CHECK(game::doc_open(f.first, f.second, d, err) && game::doc_file(d) == f.second);
                const SaveInfo si = game::inspect(f.first, f.second);
                CHECK(si.valid && si.slot == ids[g][f.first]);
            }
            CHECK(check_gil_edits(z, dirs[g], g == 0 ? 0 : 5) == 22);
            CHECK(check_item_edits(z, dirs[g], g == 0 ? 0 : 5) == 22);   // ff1_full, ff6_full
            CHECK(names.size() == 24 && slot_files == 22);   // 20 slots + auto + quick + progress + settings = 24 files
            // table: slot N's name holds JSON id N; auto / quick / progress / settings by name
            for (int id = 1; id <= 20; ++id) {
                const std::string n = ffpr::slot_file_name(id);
                CHECK(!n.empty() && ids[g].count(n) == 1 && ids[g][n] == id);
                CHECK(game::is_slot_name(n) && game::is_save_file_name(n));
                const auto* f = find(z, n);
                if (f) { const SaveInfo si = game::inspect(n, *f); CHECK(si.valid && si.slot == id && si.label == "Slot " + std::to_string(id) && si.group == 0); }
            }
            CHECK(ffpr::slot_file_name(0).empty() && ffpr::slot_file_name(21).empty());
            CHECK(ids[g][kAuto] == 21 && ids[g][kQuick] == 22 && ids[g][kProgress] == 0 && ids[g][kSettings] == 0);
            // append: all 20 taken -> refused; one slot file missing -> exactly that slot's name; never auto / quick
            CHECK(game::next_slot_filename(names, ffpr::kManualSlotNames[0]).empty() && ffpr::lowest_free_slot(names) == 0);
            for (int id = 1; id <= 20; ++id) {
                std::vector<std::string> some;
                for (const auto& n : names) if (n != ffpr::slot_file_name(id)) some.push_back(n);
                CHECK(game::next_slot_filename(some, kAuto) == ffpr::slot_file_name(id) && ffpr::lowest_free_slot(some) == id);
            }
            // two free slots: the lowest; only the five non-manual files: slot 1
            std::vector<std::string> two;
            for (const auto& n : names) if (n != ffpr::slot_file_name(7) && n != ffpr::slot_file_name(15)) two.push_back(n);
            CHECK(game::next_slot_filename(two, kSlot1) == ffpr::slot_file_name(7));
            const std::vector<std::string> none = {kAuto, kQuick, kProgress, kSettings};
            CHECK(game::next_slot_filename(none, kAuto) == ffpr::slot_file_name(1));
        }
        CHECK(ids[0] == ids[1]);   // the same name -> id table in FF I and FF VI
        std::set<std::string> uniq;
        for (int id = 1; id <= 20; ++id) uniq.insert(ffpr::slot_file_name(id));
        CHECK(uniq.size() == 20 && uniq.count(kAuto) == 0 && uniq.count(kQuick) == 0 && uniq.count(kProgress) == 0 && uniq.count(kSettings) == 0);
    }

    // ---- the framework fixture (FF I) and the test hooks ----
    {   // (the hooks live in game_test_hooks.cpp, linked into test_framework only)
        const fs::path fx = fs::path(argv[1]);
        std::vector<uint8_t> f = load((fx / kSlot1).string());
        CHECK(!f.empty() && game::inspect(kSlot1, f).valid);
        game::Doc d; std::string err;
        CHECK(game::doc_open(kSlot1, f, d, err) && game::doc_file(d) == f);   // the framework fixture round-trips too
        for (const char* n : {kSlot2, kAuto, kProgress, kSettings}) CHECK(fs::exists(fx / n));
    }
    std::printf(fails ? "%d FAILED\n" : "test_game OK (0 failures)\n", fails);
    return fails ? 1 : 0;
}
