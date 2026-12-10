// SPDX-License-Identifier: MIT
#include "game/ffpr_format.h"

#include "ffsm/project.h"

#include <cstdio>
#include <cstdlib>

namespace ffpr {

const char* const kManualSlotNames[20] = {
    "ookrbATYovG3tEOXIH4HqWnsv8TrUlRWzM8AlCmW2mk=",  // slot 1
    "vgU2wnuaPje2Or53Iqs8Mp=Al6sdM+GM04Iymv229Ow=",  // slot 2
    "uhHNR4g5QL5twqCc+IhexaltjtBjJnzzcxh5RBSy4G4=",  // slot 3
    "fmsBRQ+D6YzdjCbBbl7BQuagHyg=7iX3I=EnhccyGDM=",  // slot 4
    "NXa+MQ+hiHKlPAHJ6GiVWi2Wk5JR2xQQaQxzhyCbK2E=",  // slot 5
    "UWtRedIOaeA6ig=8r6DIvxg33X92oMM9P8JBwiag4d0=",  // slot 6
    "e1gfNt2iCE2I3yucQ8zfXn0ou+P2=lREb2q7Lqm04Gc=",  // slot 7
    "6Pf6Ky7e4QBPuKH9EFJ1Iu+BUEz0zNrXdaS8866Gcq0=",  // slot 8
    "9dHjN5+9JJWfJ9xoprXo=ehwoEwJwKRYL1Hlc92UNQk=",  // slot 9
    "oY6N7KlcC4jscZnfa4ea6Nr=TUSR+I=29kwPNZe2NAo=",  // slot 10
    "NKQ3ux2pea=DqE=vXPKb8+oix5Lt467opYaG0p0brgU=",  // slot 11
    "HyhjsKWa=tCVf3TWB3qRy7NyrJbc8orciJCntDpqT=I=",  // slot 12
    "hl9YCUf633k79xePC9PiKAEOq1ajUcSZkLofQuNw2OM=",  // slot 13
    "C=ozNkSxgKEoLCgOPLJakAUUhnL820LbGlpMz0irQFI=",  // slot 14
    "z2837SldCS+oIV8y4w5LrnJK9URKYy1QrnoA9bvCg5o=",  // slot 15
    "CnvUyfaDeqDg3XbVpVWJOj=sPKcGMCV3dR=xM8Ze5jE=",  // slot 16
    "eQ9Km3NT1WoE4h0hFD90ggFIZayYxfHkIVntc7akYVo=",  // slot 17
    "Lnbq+GaFOc4ybPZaCf=llI0arXo06rJL32Eu+mCwsLg=",  // slot 18
    "9GkO1xc52WAzswcEtJxs963MkuCohOHgYj0Fhio=fPE=",  // slot 19
    "mkYfUr4Mtg0zUmF=6lw+bxRLnbnBYp9ayg1KgploDpQ=",  // slot 20
};

namespace {
const FileRole kOtherRoles[] = {
    {"7nCxyzTwG31W3Zlg70mo751W8ETH1n+Km0dWOzRU84Y=", kAutoSaveId, "auto"},
    {"Rl18osV3e9kPX9SMWQj8mqShFpTUmu1lf6Mb=FVVfqk=", kQuickSaveId, "quick"},
    {"dp3fS2vqP7GDj8eF72YKqbT7FIAF=e7Shy2CsTITm2E=", 0, "progress"},
    {"V=SfwyU31ksiHpTxO7Rg2aBJrA18kSKvtF4jvDB4hRE=", 0, "settings"},
};
FileRole g_manual[20];  // built once from kManualSlotNames
bool g_built = false;
void build() {
    if (g_built) return;
    for (int i = 0; i < 20; ++i) g_manual[i] = {kManualSlotNames[i], i + 1, "slot"};
    g_built = true;
}
}  // namespace

const FileRole* role_of_name(const std::string& name) {
    build();
    for (const auto& r : g_manual)
        if (name == r.name) return &r;
    for (const auto& r : kOtherRoles)
        if (name == r.name) return &r;
    return nullptr;
}

bool id_fits_name(const FileRole* r, int json_id) {
    // exact: a file holds the id of its own name. Copies into a new slot get the target's id from the retarget hook
    // (template 1.7.0, game/src/ffpr_game.cpp), so no slot sits under another slot's name.
    return !r || r->id == json_id;
}

std::string slot_file_name(int id) { return id >= kFirstManualId && id <= kLastManualId ? kManualSlotNames[id - 1] : ""; }

int lowest_free_slot(const std::vector<std::string>& existing) {
    for (int id = kFirstManualId; id <= kLastManualId; ++id) {
        bool taken = false;
        for (const auto& n : existing) taken = taken || n == kManualSlotNames[id - 1];
        if (!taken) return id;
    }
    return 0;
}

bool nested(const JVal& root, const char* key, JVal& out) {
    const JVal* v = root.get(key);
    if (!v || !v->is_str()) return false;
    std::string err;
    return json_parse(v->s, out, err) && out.is_obj();
}

bool summarize(const JVal& root, SlotSummary& out, std::string& why) {
    out = SlotSummary();
    const JVal* id = root.get("id");
    if (!id || id->type != JVal::Num) { why = "no slot id"; return false; }
    out.id = static_cast<int>(id->as_int());
    if (!((out.id >= kFirstManualId && out.id <= kLastManualId) || out.id == kAutoSaveId || out.id == kQuickSaveId)) { why = "slot id " + std::to_string(out.id) + " is out of range"; return false; }
    JVal ud;
    if (!nested(root, "userData", ud)) { why = "no readable userData"; return false; }
    const JVal* gil = ud.get("owendGil");
    if (!gil || gil->type != JVal::Num) { why = "no Gil value"; return false; }
    out.gil = gil->as_int();
    if (const JVal* pt = ud.get("playTime")) out.play_seconds = pt->as_double();
    if (const JVal* sc = ud.get("saveCompleteCount")) out.save_count = static_cast<int>(sc->as_int());
    if (const JVal* ts = root.get("timeStamp"); ts && ts->is_str()) { out.saved_raw = ts->s; out.saved = timestamp_text(ts->s); }
    // JSON inside strings, three deep: userData."ownedCharacterList" (string) -> {"target":[ "<character>" ...]} -> each entry a string
    JVal cl;
    if (nested(ud, "ownedCharacterList", cl)) {
        if (const JVal* tg = cl.get("target")) {
            out.characters = static_cast<int>(tg->items.size());
            if (!tg->items.empty() && tg->items[0].is_str()) {
                std::string err;
                JVal c;
                if (json_parse(tg->items[0].s, c, err))
                    if (const JVal* nm = c.get("name"); nm && nm->is_str()) out.lead_name = nm->s;
            }
        }
    }
    return true;
}

std::string group_digits(int64_t v) {
    std::string d = std::to_string(v < 0 ? -v : v), o;
    for (size_t i = 0; i < d.size(); ++i) {
        if (i && (d.size() - i) % 3 == 0) o += '.';
        o += d[i];
    }
    return v < 0 ? "-" + o : o;
}

std::string playtime_text(double seconds) {
    const long s = seconds < 0 ? 0 : static_cast<long>(seconds);
    char b[32];
    std::snprintf(b, sizeof b, "%ld:%02ld:%02ld", s / 3600, s / 60 % 60, s % 60);
    return b;
}

std::string timestamp_text(const std::string& raw) {  // "12/1/2026 7:49:59 PM" -> "2026-12-01 19:49"
    int mo, d, y, h, mi, s;
    char ap[8] = {0};
    if (std::sscanf(raw.c_str(), "%d/%d/%d %d:%d:%d %7s", &mo, &d, &y, &h, &mi, &s, ap) != 7) return "";
    if (mo < 1 || mo > 12 || d < 1 || d > 31 || h < 1 || h > 12) return "";
    const bool pm = ap[0] == 'P' || ap[0] == 'p';
    h = h % 12 + (pm ? 12 : 0);
    char b[32];
    std::snprintf(b, sizeof b, "%04d-%02d-%02d %02d:%02d", y, mo, d, h, mi);
    return b;
}

bool get_gil(const ffsm::game::Doc& d, int64_t& gil) {
    JVal ud;
    if (!nested(d.root, "userData", ud)) return false;
    const JVal* g = ud.get("owendGil");
    if (!g || g->type != JVal::Num) return false;
    gil = g->as_int();
    return true;
}

namespace {
#define FFPR_LIMITS(g, gil, item, lv, exp) {gil, item, lv, exp},
const Limits kLimits[6] = {
#include "../generated/ffpr_limits.inc"
};
#undef FFPR_LIMITS
}  // namespace

const Limits& limits_for_game(int game) {
    if (game >= 0 && game < 6) return kLimits[game];
    static const Limits strictest = [] {
        Limits m = kLimits[0];
        for (const Limits& l : kLimits) {
            if (l.gil < m.gil) m.gil = l.gil;
            if (l.item_stack < m.item_stack) m.item_stack = l.item_stack;
            if (l.level < m.level) m.level = l.level;
            if (l.exp < m.exp) m.exp = l.exp;
        }
        return m;
    }();
    return strictest;
}
int64_t gil_max_active() { return gil_max(ffsm::project::active_title_index()); }

bool set_gil(ffsm::game::Doc& d, int64_t gil) { return set_gil(d, gil, ffsm::project::active_title_index()); }

bool set_gil(ffsm::game::Doc& d, int64_t gil, int game) {
    if (gil < 0 || gil > gil_max(game)) return false;
    JVal ud;
    if (!nested(d.root, "userData", ud)) return false;
    JVal* g = ud.get("owendGil");
    if (!g || g->type != JVal::Num) return false;
    g->s = std::to_string(gil);
    d.root.get("userData")->s = json_dump(ud);
    return true;
}

}  // namespace ffpr
