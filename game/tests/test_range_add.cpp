// SPDX-License-Identifier: MIT
// GAME FILE: tests of the test tool "Add item range by ID" (ffpr::plan_range_add / add_item_range, docs/MODS_ROADMAP_FFPR.md) on the owner's
// six exports (tests/fixtures/ref/ff1..ff6, run from the repo root). The core claim: a range add gives exactly the bytes of adding every
// non-skipped id by hand with "Add item by ID", in ascending order. Self-contained (does not use test_game.cpp). Usage: test_range_add DIR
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

// The JKSV zips are deflate-compressed: the system unzip extracts them (as test_game.cpp does), into a folder of its own.
bool load_export(const std::string& name, ZipFiles& out) {
    const fs::path dir = fs::path("tests/fixtures/ref") / name;
    const fs::path dst = fs::path("build-host/ref_range") / name;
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

bool first_slot(const ZipFiles& z, std::string& name, std::vector<uint8_t>& bytes) {
    for (const auto& f : z)
        if (game::is_slot_name(f.first)) { name = f.first; bytes = f.second; return true; }
    return false;
}

std::set<int64_t> held_ids(const game::Doc& d, int game) {
    std::set<int64_t> h;
    std::vector<ffpr::ItemEntry> v;
    if (ffpr::list_items_in(d, game, ItemList::Normal, v)) for (const auto& e : v) h.insert(e.id);
    v.clear();
    if (ffpr::list_items_in(d, game, ItemList::Key, v)) for (const auto& e : v) h.insert(e.id);
    return h;
}

// Independent classification of an id of the range (not using the plan): what should happen to it.
enum class Fate { Add, Zero, Marker, Present, Crash };
Fate fate_of(int game, const std::set<int64_t>& held, int64_t id) {
    if (id < 1) return Fate::Zero;
    if (ffpr::is_empty_marker(game, id)) return Fate::Marker;
    if (held.count(id)) return Fate::Present;
    if (ffpr::item_crashed_in_owner_test(game, id)) return Fate::Crash;
    return Fate::Add;
}

// The range add must equal the single adds in ascending order, byte for byte, and the plan must classify every id like fate_of().
void check_equivalence(const game::Doc& d, int game, int64_t first, int64_t last, ItemList list, bool expect_some_skip) {
    const std::set<int64_t> held = held_ids(d, game);
    const ffpr::RangeAddPlan plan = ffpr::plan_range_add(d, game, first, last, list);
    CHECK(plan.refuse.empty() && !plan.add.empty());
    size_t nz = 0, nm = 0, np = 0, nc = 0;
    std::vector<int64_t> want;
    for (int64_t id = first; id <= last; ++id) {
        switch (fate_of(game, held, id)) {
            case Fate::Zero: ++nz; break;
            case Fate::Marker: ++nm; break;
            case Fate::Present: ++np; break;
            case Fate::Crash: ++nc; break;
            case Fate::Add: want.push_back(id); break;
        }
    }
    CHECK(plan.add == want && plan.n_zero == nz && plan.n_marker == nm && plan.n_present == np && plan.n_crash == nc);
    CHECK(plan.skipped() == static_cast<size_t>(last - first + 1) - want.size());
    if (expect_some_skip) CHECK(plan.skipped() > 0);
    CHECK(std::is_sorted(plan.add.begin(), plan.add.end()));

    game::Doc by_hand = d;
    for (int64_t id : plan.add) CHECK(ffpr::add_item_by_id(by_hand, game, id, list));
    game::Doc ranged = d;
    CHECK(ffpr::add_item_range(ranged, game, first, last, list));
    CHECK(game::doc_same(by_hand, ranged) && game::doc_file(by_hand) == game::doc_file(ranged));

    // entries: ascending ids appended at the end, count 1 each, only the chosen list changed in userData
    std::vector<ffpr::ItemEntry> before, after;
    CHECK(ffpr::list_items_in(d, game, list, before) && ffpr::list_items_in(ranged, game, list, after));
    CHECK(after.size() == before.size() + plan.add.size());
    for (size_t i = 0; i < plan.add.size() && before.size() + i < after.size(); ++i) {
        CHECK(after[before.size() + i].id == plan.add[i] && after[before.size() + i].count == 1);
    }
    const ItemList other = list == ItemList::Normal ? ItemList::Key : ItemList::Normal;
    std::vector<ffpr::ItemEntry> o0, o1;
    CHECK(ffpr::list_items_in(d, game, other, o0) && ffpr::list_items_in(ranged, game, other, o1) && o0.size() == o1.size());

    // the describer: ONE aggregated row for more than three entries, Change::count = entries; the summary counts them
    const auto ch = describe_changes(d, ranged);
    if (plan.add.size() > 3) {
        size_t rows = 0;
        for (const auto& c : ch) if (c.label.find("Add items by id") == 0) { ++rows; CHECK(c.count == static_cast<int>(plan.add.size())); CHECK(c.after.find(ffpr::id_runs_text(plan.add).substr(0, 20)) != std::string::npos || c.after.find("...") != std::string::npos); }
        CHECK(rows == 1 && ch.size() == 1);
        CHECK(pending_summary(ch) == std::to_string(plan.add.size()) + " items");   // the summary sums Change::count: one row, N items
    }
    // the rebuild is a valid slot; the removal of every added entry gives the original back
    const std::vector<uint8_t> bytes = game::doc_file(ranged);
    CHECK(!bytes.empty());
    game::Doc cleanup = ranged;
    for (size_t k = 0; k < plan.add.size(); ++k) {
        std::vector<ffpr::ItemEntry> now;
        CHECK(ffpr::list_items_in(cleanup, game, list, now) && !now.empty());
        CHECK(ffpr::remove_item_in(cleanup, game, list, now.size() - 1));
    }
    CHECK(game::doc_same(cleanup, d) && game::doc_file(cleanup) == game::doc_file(d));
}

}  // namespace

int main(int argc, char** argv) {
    if (!fs::exists("tests/fixtures/ref")) { std::printf("skipped (no fixtures): the game tests need the saves of your own game in tests/fixtures/ref\n"); return 0; }
    (void)argc; (void)argv;
    int games_done = 0;
    for (int g = 0; g < 6; ++g) {
        const std::string exp = "ff" + std::to_string(g + 1);
        ZipFiles z;
        CHECK(load_export(exp, z));
        std::string slot; std::vector<uint8_t> bytes;
        CHECK(first_slot(z, slot, bytes));
        project::select_title(g);
        game::Doc d; std::string err;
        CHECK(game::doc_open(slot, bytes, d, err));
        ++games_done;

        // equivalence: the owner's example range 40-65 and a wide one (1-128, the maximum), both lists
        for (ItemList l : {ItemList::Normal, ItemList::Key}) {
            check_equivalence(d, g, 40, 65, l, false);
            check_equivalence(d, g, 1, 128, l, true);   // contains held ids and the markers of every game? (held at least: asserted by expect_some_skip)
        }

        // skip reasons, each on its own: a held id, a marker id, id 0, a crash-listed id (where the game has any)
        {
            const std::set<int64_t> held = held_ids(d, g);
            CHECK(!held.empty());
            const int64_t h = *held.begin();
            // range = {h, h+1..}: pick a window that holds h and a fresh id
            int64_t fresh = 0;
            for (int64_t id = 1000; id < 1200; ++id) if (fate_of(g, held, id) == Fate::Add) { fresh = id; break; }
            CHECK(fresh > 0);
            const auto p1 = ffpr::plan_range_add(d, g, std::min(h, fresh), std::max(h, fresh) > std::min(h, fresh) + 127 ? std::min(h, fresh) + 127 : std::max(h, fresh), ItemList::Normal);
            // (h and fresh may be too far apart for one range: then the window is clipped to 128 ids; only check what is in the window)
            CHECK(p1.refuse.empty() || p1.refuse.find("Nothing to add") == std::string::npos);
            // a window of exactly the held id: nothing to add -> refused with the reason; the doc is untouched
            const auto p2 = ffpr::plan_range_add(d, g, h, h, ItemList::Normal);
            CHECK(!p2.refuse.empty() && p2.add.empty() && (p2.n_present == 1 || p2.n_marker == 1));
            game::Doc u = d;
            CHECK(!ffpr::add_item_range(u, g, h, h, ItemList::Normal) && game::doc_same(u, d) && game::doc_file(u) == game::doc_file(d));
            CHECK(!ffpr::add_item_range(u, g, h, h, ItemList::Key) && game::doc_same(u, d));
            // id 0 is skipped (first = 0 is accepted by the core, the screen asks 1..65535)
            const auto p0 = ffpr::plan_range_add(d, g, 0, 2, ItemList::Key);
            CHECK(p0.n_zero == 1 && p0.refuse.empty() == !p0.add.empty());
            // a marker id of this game alone: refused
            std::vector<ffpr::ItemEntry> all;
            CHECK(ffpr::list_items(d, g, all));
            for (const auto& e : all) if (e.marker) {
                const auto pm = ffpr::plan_range_add(d, g, e.id, e.id, ItemList::Normal);
                CHECK(pm.n_marker == 1 && pm.add.empty() && !pm.refuse.empty());
                break;
            }
            // crash-listed ids are skipped, never added: every crash-listed id inside a window
            for (int64_t id = 1; id < 600; ++id)
                if (ffpr::item_crashed_in_owner_test(g, id) && !held.count(id)) {
                    const auto pc = ffpr::plan_range_add(d, g, id, id, ItemList::Normal);
                    CHECK(pc.n_crash == 1 && pc.add.empty() && pc.refuse.find("known to crash") != std::string::npos);
                    CHECK(ffpr::range_add_confirm_text(g, id, id, ItemList::Normal, pc).find("test tool") == std::string::npos);   // (confirmation texts are built only for working plans; just no crash)
                    game::Doc u2 = d;
                    CHECK(!ffpr::add_item_range(u2, g, id, id, ItemList::Normal) && game::doc_same(u2, d));
                    break;
                }
        }

        // range checks: first > last, too big, negative, above the maximum, exactly 128 ok, 129 refused
        {
            game::Doc u = d;
            CHECK(!ffpr::plan_range_add(d, g, 10, 9, ItemList::Normal).refuse.empty());
            CHECK(!ffpr::plan_range_add(d, g, 1, 129, ItemList::Normal).refuse.empty());
            CHECK(ffpr::plan_range_add(d, g, 1, 129, ItemList::Normal).refuse.find("at most 128") != std::string::npos);
            CHECK(!ffpr::plan_range_add(d, g, -5, 3, ItemList::Normal).refuse.empty());
            CHECK(!ffpr::plan_range_add(d, g, 65500, 65536, ItemList::Normal).refuse.empty());
            CHECK(!ffpr::plan_range_add(d, g, INT64_MIN, INT64_MAX, ItemList::Key).refuse.empty());
            CHECK(ffpr::plan_range_add(d, g, 65408, 65535, ItemList::Key).refuse.empty());   // exactly 128 ids at the top of the id space
            CHECK(!ffpr::add_item_range(u, g, 1, 129, ItemList::Normal) && !ffpr::add_item_range(u, g, 10, 9, ItemList::Key) && game::doc_same(u, d));
        }

        // a save that keeps the game's own sort order: the NORMAL list is refused, the KEY list is not
        {
            game::Doc w = d;
            ffpr::JVal ud; CHECK(ffpr::nested(w.root, "userData", ud));
            ffpr::JVal* sl = ud.get("normalOwnedItemSortIdList");
            CHECK(sl != nullptr);
            if (sl) { sl->s = "{\"target\":[1,2]}"; w.root.get("userData")->s = ffpr::json_dump(ud); }
            CHECK(!ffpr::sort_list_empty(w));
            const auto pn = ffpr::plan_range_add(w, g, 40, 50, ItemList::Normal);
            CHECK(pn.refuse.find("sort order") != std::string::npos && pn.add.empty());
            game::Doc u = w;
            CHECK(!ffpr::add_item_range(u, g, 40, 50, ItemList::Normal) && game::doc_same(u, w));
            CHECK(ffpr::plan_range_add(w, g, 40, 50, ItemList::Key).refuse.empty() || ffpr::plan_range_add(w, g, 40, 50, ItemList::Key).refuse.find("Nothing to add") != std::string::npos);
        }

        // the key variant changes only importantOwendItemList (the normal list text is byte for byte the same), the normal variant the reverse
        {
            game::Doc k = d;
            CHECK(ffpr::add_item_range(k, g, 40, 65, ItemList::Key));
            ffpr::JVal ua, ub;
            CHECK(ffpr::nested(k.root, "userData", ua) && ffpr::nested(d.root, "userData", ub));
            CHECK(ua.get("normalOwnedItemList")->s == ub.get("normalOwnedItemList")->s);
            CHECK(ua.get("importantOwendItemList")->s != ub.get("importantOwendItemList")->s);
            ua.get("importantOwendItemList")->s = ""; ub.get("importantOwendItemList")->s = "";
            CHECK(ffpr::json_dump(ua) == ffpr::json_dump(ub));   // nothing else in userData
            game::Doc n = d;
            CHECK(ffpr::add_item_range(n, g, 40, 65, ItemList::Normal));
            ffpr::JVal uc, ud2;
            CHECK(ffpr::nested(n.root, "userData", uc) && ffpr::nested(d.root, "userData", ud2));
            CHECK(uc.get("importantOwendItemList")->s == ud2.get("importantOwendItemList")->s);
            // an added id is now refused in both lists (the range added it to ONE list; the other list refuses it too)
            CHECK(!ffpr::add_item_by_id(n, g, 40, ItemList::Key) || held_ids(d, g).count(40) > 0);
        }

        // texts: the confirmation names the counts, first/last id, the skips and the test tool warning; the history/describer text
        {
            const ffpr::RangeAddPlan p = ffpr::plan_range_add(d, g, 1, 128, ItemList::Normal);
            const std::string t = ffpr::range_add_confirm_text(g, 1, 128, ItemList::Normal, p);
            CHECK(t.find("Add " + std::to_string(p.add.size()) + " entries to the item list") == 0);
            CHECK(t.find("ids 1 to 128") != std::string::npos && t.find("Test tool: an id the game does not know can make this slot unloadable") != std::string::npos);
            CHECK(t.find("restore the backup from the Restore tab") != std::string::npos);
            if (p.n_crash) CHECK(t.find(std::to_string(p.n_crash) + " ids skipped: known to crash the game") != std::string::npos);
            if (p.n_present) CHECK(t.find("already in this save") != std::string::npos);
            CHECK(ffpr::id_runs_text({40, 41, 42, 44, 46, 47}) == "40-42, 44, 46-47" && ffpr::id_runs_text({}).empty() && ffpr::id_runs_text({7}) == "7");
            // key list label
            const ffpr::RangeAddPlan pk = ffpr::plan_range_add(d, g, 40, 65, ItemList::Key);
            CHECK(ffpr::range_add_confirm_text(g, 40, 65, ItemList::Key, pk).find("to Key items") != std::string::npos);
        }
        // small ranges (three entries or fewer) keep one row per entry (the describer rows of Add item by ID); an aggregated row above that
        {
            game::Doc u = d;
            std::vector<int64_t> add;
            for (int64_t id = 2000; add.size() < 3; ++id) if (fate_of(g, held_ids(d, g), id) == Fate::Add) add.push_back(id);
            CHECK(ffpr::add_item_range(u, g, add.front(), add.back(), ItemList::Normal));
            CHECK(describe_changes(d, u).size() == add.size());
            game::Doc v = d;
            CHECK(ffpr::add_item_range(v, g, 2000, 2003, ItemList::Normal) && describe_changes(d, v).size() == 1);
        }
    }
    CHECK(games_done == 6);
    std::printf(fails ? "%d FAILED\n" : "test_range_add OK (0 failures)\n", fails);
    return fails ? 1 : 0;
}
