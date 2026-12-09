// SPDX-License-Identifier: MIT
// FRAMEWORK TEST (shared): what tests/test_framework.cpp needs from a game beyond the contract. Implemented once per project
// in game/tests/game_test_hooks.cpp (a few lines).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace testhooks {
// Every file of the project's fixture JKSV export (tests/fixtures/saves/*.zip) that the platform would list: at least two
// valid slots, ideally a settings file too. JKSV's .nx_save_meta.bin is a JKSV file, not a save file: leave it out.
std::vector<std::string> fixture_file_names();
// Change one value of the valid slot file `name` so that it stays valid (checksums fixed). False if that is not possible.
bool make_edit(const std::string& name, std::vector<uint8_t>& slot_file);
}  // namespace testhooks
