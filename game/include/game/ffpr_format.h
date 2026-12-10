// SPDX-License-Identifier: MIT
// GAME FILE: everything the code knows about the Pixel Remaster save files in one place (research notes have the evidence).
// Confidence tags as in the research notes: V = verified on the owner's six exports, H = two reference editors agree, M = one editor.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "game/game_types.h"
#include "game/json.h"

namespace ffpr {

// ---- the files (V: same names in all six games; JKSV shows '/' as '=') ----
struct FileRole {
    const char* name;
    int id;               // JSON "id" of a slot file; 0 for the other files
    const char* kind;     // "slot", "auto", "quick", "progress", "settings"
};
// The 20 manual slot file names, index 0 = slot 1 (V: identical in FF I and FF VI, both owner exports with all 20 slots filled
// (tests/fixtures/ref/ff1_full, ff6_full) and in the six small exports; the name is game independent). The name is a hash
// of the logical slot name that we cannot reproduce, so the table is the only way to name a new slot.
extern const char* const kManualSlotNames[20];
const FileRole* role_of_name(const std::string& name);  // the 20 slots, auto, quick, global progress, settings (24 files)
// The file name of manual slot `id` (1..20); "" outside that range.
std::string slot_file_name(int id);
// Does a file named `r` (role_of_name) hold the JSON id of its own name? Exact for every known file (slots 1..20, auto 21, quick 22);
// unknown names always fit. A slot copied into a new file gets the target's id from the retarget hook (ffpr_game.cpp).
bool id_fits_name(const FileRole* r, int json_id);
// Lowest manual slot 1..20 whose file is not in `existing`; 0 when all 20 are taken. Auto and quick save are never a target.
int lowest_free_slot(const std::vector<std::string>& existing);

constexpr int kFirstManualId = 1, kLastManualId = 20;  // V: ids 1..20 are the manual slots in both full exports
constexpr int kAutoSaveId = 21, kQuickSaveId = 22;     // V (Q1 settled: file 7nCxy... = id 21 = auto save, Rl18o... = id 22 = quick save;
                                                       // the owner's FF I export without quick save holds 7nCxy... but not Rl18o...)

// ---- limits (see the research notes) ----
// The games' OWN limits, from the master table game_constant_int (generated: game/generated/ffpr_limits.inc by game/tools/gen_limits.py).
// FF I caps Gil at 999,999; FF II-VI at 9,999,999 (1.0.0 wrongly allowed 9,999,999 everywhere). `game` = 0..5 = FF I..VI = project::active_title_index().
struct Limits {
    int64_t gil;         // MAX_GIL
    int item_stack;      // MAX_ITEM
    int level;           // MAX_LV
    int64_t exp;         // MAX_EXP
};
// The limits of a game; an index outside 0..5 (a title the app does not list) gets the strictest value of each limit.
const Limits& limits_for_game(int game);
inline int64_t gil_max(int game) { return limits_for_game(game).gil; }
inline int item_stack_max(int game) { return limits_for_game(game).item_stack; }
int64_t gil_max_active();  // gil_max(project::active_title_index())

// ---- reading ----
// Parses the JSON-in-string field `key` of a slot ("userData", "mapData", ...). False when absent or not JSON.
bool nested(const JVal& root, const char* key, JVal& out);
struct SlotSummary {
    int id = 0;
    std::string lead_name;   // first character of ownedCharacterList
    int64_t gil = 0;
    double play_seconds = 0;
    std::string saved;       // "2026-12-01 19:49" (timeStamp "M/D/YYYY h:mm:ss AM/PM" reformatted; "" if unreadable)
    std::string saved_raw;
    int characters = 0;
    int save_count = 0;      // userData.saveCompleteCount
};
bool summarize(const JVal& root, SlotSummary& out, std::string& why);  // false: not a usable slot (why = the reason)
std::string group_digits(int64_t v);            // 1234567 -> "1.234.567" (the other FFSM apps use dots)
std::string playtime_text(double seconds);      // "3:04:05"
std::string timestamp_text(const std::string& raw);

// ---- editing: Gil (mod area 1; game/ui/screen_gil.cpp, tests in game/tests/test_game.cpp) ----
// Gil is userData.owendGil in every game and every slot file incl. auto / quick save (V: 67 slot files of the six exports and both
// full sets, all ints; no other copy of it exists: only totalGil, "total earned", which is left alone: see the research notes, row 'Total Gil').
bool get_gil(const ffsm::game::Doc& d, int64_t& gil);  // false when the slot has no readable Gil
// false outside 0..gil_max(game) or when the slot has no Gil; changes nothing else. Without `game`: the active title's limit.
bool set_gil(ffsm::game::Doc& d, int64_t gil, int game);
bool set_gil(ffsm::game::Doc& d, int64_t gil);

}  // namespace ffpr
