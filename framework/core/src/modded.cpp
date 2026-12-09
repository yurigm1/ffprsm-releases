// SPDX-License-Identifier: MIT
#include "ffsm/modded.h"
#include "ffsm/project.h"

#include <algorithm>
#include <cstdio>

#include "ffsm/zip.h"

namespace ffsm {

std::vector<SaveEntry> make_entries(const std::vector<std::pair<std::string, std::vector<uint8_t>>>& files) {
    std::vector<SaveEntry> out;
    for (const auto& f : files) {
        SaveEntry e;
        e.name = f.first;
        e.data = f.second;
        e.info = game::inspect(e.name, e.data);
        out.push_back(std::move(e));
    }
    std::stable_sort(out.begin(), out.end(), [](const SaveEntry& x, const SaveEntry& y) {
        const bool sx = x.info.is_slot, sy = y.info.is_slot;
        if (sx != sy) return sx;                                              // slots first
        if (sx && x.info.group != y.info.group) return x.info.group < y.info.group;  // then by group (FFX before FFX-2)
        if (sx && x.info.slot != y.info.slot) return x.info.slot < y.info.slot;
        return x.name < y.name;
    });
    return out;
}

NewSlotPreview preview_new_slot(const std::vector<SaveEntry>& all, const SaveEntry& src, const std::vector<uint8_t>& work) {
    NewSlotPreview p;
    std::vector<std::string> names;
    for (const auto& e : all) names.push_back(e.name);
    p.name = game::next_slot_filename(names, src.name);
    if (p.name.empty()) { p.error = game::no_free_slot_text(); return p; }
    std::vector<uint8_t> edited = work;
    if (!game::finalize(src.name, edited) || !retarget_for_slot(p.name, edited)) { p.error = "Could not prepare the new slot."; p.name.clear(); return p; }
    const SaveInfo si = game::inspect(p.name, edited);
    if (!si.valid) { p.error = "Internal check failed: the new slot is not valid."; p.name.clear(); return p; }
    p.label = slot_label(si, p.name);
    return p;
}

ModdedResult build_modded_zip(const std::vector<SaveEntry>& all, const SaveEntry& src, const std::vector<uint8_t>& work,
                              uint16_t dos_date, uint16_t dos_time, ModdedChoice choice) {
    ModdedResult r;
    if (!src.info.is_slot) { r.error = slot_label(src.info, src.name) + " is not a save slot."; return r; }
    std::vector<uint8_t> edited = work;
    if (choice == ModdedChoice::Replace) {
        // the edited slot takes the place of the original: same file set, only that file differs
        if (!game::finalize(src.name, edited)) { r.error = "Could not prepare the edited slot."; return r; }
        const SaveInfo si = game::inspect(src.name, edited);
        if (!si.valid) { r.error = "Internal check failed: the edited slot is not valid. Nothing written."; return r; }
        std::vector<ZipEntry> z;
        for (const auto& e : all) z.push_back({e.name, e.name == src.name ? edited : e.data});
        r.slot = src.name;
        r.slot_label = slot_label(si, src.name);
        r.replaced = true;
        r.zip = make_zip(z, dos_date, dos_time);
        r.ok = true;
        return r;
    }
    std::vector<std::string> names;
    for (const auto& e : all) names.push_back(e.name);
    r.slot = game::next_slot_filename(names, src.name);
    if (r.slot.empty()) { r.error = game::no_free_slot_text(); return r; }
    if (!game::finalize(src.name, edited)) { r.error = "Could not prepare the new slot."; return r; }
    if (!retarget_for_slot(r.slot, edited)) { r.error = "Could not prepare the new slot."; return r; }
    const SaveInfo si = game::inspect(r.slot, edited);
    if (!si.valid) { r.error = "Internal check failed: new slot checksum invalid. Nothing written."; return r; }
    r.slot_label = slot_label(si, r.slot);

    std::vector<ZipEntry> z;
    for (const auto& e : all) z.push_back({e.name, e.data});
    z.push_back({r.slot, edited});
    r.zip = make_zip(z, dos_date, dos_time);
    r.ok = true;
    return r;
}

std::string modded_zip_name(int y, int mo, int d, int h, int mi, int s) {
    char b[64];
    std::snprintf(b, sizeof(b), "_modded_%04d%02d%02d-%02d%02d%02d.zip", y, mo, d, h, mi, s);
    return project::prefixed(b);
}

}  // namespace ffsm
