// SPDX-License-Identifier: MIT
// GAME FILE. The editable form of one Pixel Remaster save file, as the framework holds it (EditCtx::base / cur). Copyable.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "game/json.h"

namespace ffsm::game {

struct Doc {
    ffpr::JVal root;             // the file's JSON (nested JSON-in-string fields stay strings until a mod area edits them)
    std::string orig_json;       // the JSON text the file held when opened: the tail is only valid while the text is unchanged
    std::vector<uint8_t> tail;   // non-zero leftover bytes after the deflate stream (3 auto saves of the owner's exports), kept verbatim
};

}  // namespace ffsm::game
