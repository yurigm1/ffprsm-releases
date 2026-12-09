// SPDX-License-Identifier: MIT
// GAME FILE: the Pixel Remaster implementation of the game contract (framework/core/include/ffsm/game.h). All six games share
// the container and the file layout (see the research notes), so one implementation serves every title; project::active_title_index() is
// not needed until a mod area differs per game.
#include "ffsm/changes.h"
#include "ffsm/game.h"
#include "game/container.h"
#include "game/ffpr_format.h"

namespace ffsm::game {

using namespace ffpr;

namespace {

// Decrypts a file and parses its JSON. why = reason when it is not a Pixel Remaster save.
bool read_json(const std::vector<uint8_t>& data, JVal& root, Unpacked* up, std::string& why) {
    Unpacked u;
    if (!unpack(data, u, why)) return false;
    std::string err;
    if (!json_parse(u.json, root, err)) { why = "decrypted but not valid JSON (" + err + ")"; return false; }
    if (!root.is_obj()) { why = "not a save object"; return false; }
    if (up) *up = std::move(u);
    return true;
}

std::string slot_label(int id) {
    if (id == kAutoSaveId) return "Auto save";
    if (id == kQuickSaveId) return "Quick save";
    return "Slot " + std::to_string(id);
}

}  // namespace

bool is_slot_name(const std::string& name) {
    const FileRole* r = role_of_name(name);
    return r && r->id != 0;
}

bool is_save_file_name(const std::string& name) { return role_of_name(name) != nullptr; }

SaveInfo inspect(const std::string& filename, const std::vector<uint8_t>& data) {
    SaveInfo si;
    JVal root;
    std::string why;
    if (!read_json(data, root, nullptr, why)) {
        si.reason = why;
        if (is_save_file_name(filename)) { si.is_slot = is_slot_name(filename); si.label = filename; }
        return si;
    }
    if (!root.get("id")) {  // global progress, settings: not slots
        si.reason = root.get("scenarioFlags") ? "global progress (not a save slot)" : root.get("language") ? "game settings (not a save slot)" : "not a save slot";
        // readable names for the two shared files instead of their obfuscated file names (owner issue #5)
        if (root.get("scenarioFlags")) si.label = "Progress data";
        else if (root.get("language")) si.label = "Game settings";
        return si;
    }
    SlotSummary s;
    si.is_slot = true;
    si.valid = false;
    if (!summarize(root, s, why)) { si.reason = why; si.slot = -1; return si; }
    const FileRole* r = role_of_name(filename);
    if (!id_fits_name(r, s.id)) { si.reason = "the file holds slot id " + std::to_string(s.id) + ", not " + std::to_string(r->id); return si; }
    const int slot = r && r->id ? r->id : s.id;
    si.slot = slot;
    si.label = slot_label(slot);
    si.group = slot > kLastManualId ? 1 : 0;
    si.section = si.group == 1 ? "Auto and quick save" : "";
    si.valid = true;
    const std::string time = playtime_text(s.play_seconds), gil = group_digits(s.gil);
    si.summary = (s.lead_name.empty() ? std::string("?") : s.lead_name) + "  |  Gil " + gil + "  |  " + time;
    if (!s.saved.empty()) si.summary += "  |  " + s.saved;
    si.brief = time + ", Gil " + gil;
    return si;
}

// The 20 manual slots have fixed file names (kManualSlotNames, V on two full exports): a new slot is the lowest free one. Auto and
// quick save are never a target. A slot file must hold the id of its own name (inspect / doc_open / restorable check it); the
// retarget hook below rewrites the id of a copy for the target's file name.
std::string next_slot_filename(const std::vector<std::string>& existing, const std::string&) {
    return slot_file_name(lowest_free_slot(existing));
}
std::string no_free_slot_text() { return "All 20 save slots are taken."; }
std::string append_policy_text() { return "the lowest free slot (1-20)"; }

bool restorable(const std::string& name, const std::vector<uint8_t>& data) {
    const FileRole* r = role_of_name(name);
    if (!r) return false;
    JVal root;
    std::string why;
    if (!read_json(data, root, nullptr, why)) return false;
    if (r->id != 0) return inspect(name, data).valid;           // a slot: valid and the id of its own file
    return root.get(r->kind[0] == 'p' ? "scenarioFlags" : "language") != nullptr;   // progress / settings: right kind of file
}

bool finalize(const std::string& name, std::vector<uint8_t>& file) {
    return is_slot_name(name) && inspect(name, file).valid;  // doc_file() already produced a complete container: nothing to fix
}

// Retarget hook (template 1.7.0): the engine copies a slot into the NEW slot's file (append, safe-mode zip, restore as new slot).
// Only the JSON `id` changes, to the target slot's number; every other value stays the source's (timeStamp, userData.playTime and
// saveCompleteCount included: the copy is "this slot saved again under another number", the game rewrites them on its next save;
// KB 04: slot 2 differs from slot 1 only in these four fields). Key order and number text are kept (json_dump), the container is
// rebuilt like doc_file(); the stale tail of an auto save goes away because the text changes. Only the 20 manual slot names are
// valid targets (auto and quick save never are).
bool retarget_slot(const std::string& target, std::vector<uint8_t>& file) {
    const FileRole* r = role_of_name(target);
    if (!r || r->id < kFirstManualId || r->id > kLastManualId) return false;
    Unpacked u;
    std::string err;
    if (!unpack(file, u, err)) return false;
    JVal root;
    if (!json_parse(u.json, root, err) || !root.is_obj()) return false;
    JVal* id = root.get("id");
    if (!id || id->type != JVal::Num) return false;
    const std::string want = std::to_string(r->id);
    if (id->s == want) return true;  // already that slot: the file stays byte for byte
    id->s = want;
    std::vector<uint8_t> out;
    if (!pack(json_dump(root), std::vector<uint8_t>(), out, err)) return false;
    file = std::move(out);
    return true;
}
static RetargetRegistrar g_retarget_reg(retarget_slot);

bool doc_open(const std::string& name, const std::vector<uint8_t>& file, Doc& out, std::string& err) {
    Unpacked u;
    if (!is_slot_name(name)) { err = "not a known Pixel Remaster slot file"; return false; }
    if (!unpack(file, u, err)) return false;
    JVal root;
    std::string perr;
    if (!json_parse(u.json, root, perr)) { err = "not valid JSON: " + perr; return false; }
    SlotSummary s;
    std::string why;
    if (!summarize(root, s, why)) { err = "not a usable slot: " + why; return false; }
    const FileRole* r = role_of_name(name);
    if (!id_fits_name(r, s.id)) { err = "the file holds slot id " + std::to_string(s.id) + ", not " + std::to_string(r->id); return false; }
    out.root = std::move(root);
    out.orig_json = std::move(u.json);
    out.tail = std::move(u.tail);
    return true;
}

std::vector<uint8_t> doc_file(const Doc& d) {
    const std::string js = json_dump(d.root);
    std::vector<uint8_t> file;
    std::string err;
    // the stale tail of the original is only kept while the text is unchanged (a longer or shorter stream would misalign it)
    if (!pack(js, js == d.orig_json ? d.tail : std::vector<uint8_t>(), file, err)) return {};
    return file;
}

bool doc_same(const Doc& a, const Doc& b) { return json_dump(a.root) == json_dump(b.root); }
void doc_after_edit(Doc&) {}  // nothing derived yet (HP/MP clamps arrive with the character mods

std::vector<std::pair<std::string, std::string>> doc_info(const Doc& d) {
    SlotSummary s;
    std::string why;
    if (!summarize(d.root, s, why)) return {};
    std::vector<std::pair<std::string, std::string>> rows;
    rows.push_back({"Saved", s.saved_raw.empty() ? std::string("?") : s.saved_raw});
    rows.push_back({"Play time", playtime_text(s.play_seconds)});
    rows.push_back({"Gil", group_digits(s.gil)});
    rows.push_back({"Characters", std::to_string(s.characters) + (s.lead_name.empty() ? "" : ", lead " + s.lead_name)});
    if (s.id >= kFirstManualId && s.id <= kLastManualId) rows.push_back({"Manual saves so far", std::to_string(s.save_count)});
    return rows;
}

}  // namespace ffsm::game
