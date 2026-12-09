// SPDX-License-Identifier: MIT
// GAME FILE: the two hooks the shared engine tests need (tests/game_test_hooks.h). The framework fixture is the FF I export
// (tests/fixtures/saves/*.zip): auto save, slot 1, slot 2, global progress and settings (FF I has no quick save).
#include "game_test_hooks.h"

#include "ffsm/game.h"
#include "game/ffpr_format.h"

namespace testhooks {

std::vector<std::string> fixture_file_names() {
    return {"ookrbATYovG3tEOXIH4HqWnsv8TrUlRWzM8AlCmW2mk=", "vgU2wnuaPje2Or53Iqs8Mp=Al6sdM+GM04Iymv229Ow=",
            "7nCxyzTwG31W3Zlg70mo751W8ETH1n+Km0dWOzRU84Y=", "dp3fS2vqP7GDj8eF72YKqbT7FIAF=e7Shy2CsTITm2E=",
            "V=SfwyU31ksiHpTxO7Rg2aBJrA18kSKvtF4jvDB4hRE="};
}

bool make_edit(const std::string& name, std::vector<uint8_t>& f) {
    ffsm::game::Doc d;
    std::string err;
    if (!ffsm::game::doc_open(name, f, d, err)) return false;
    ffpr::SlotSummary s;
    if (!ffpr::summarize(d.root, s, err)) return false;
    if (!ffpr::set_gil(d, s.gil == 777 ? 778 : 777)) return false;
    f = ffsm::game::doc_file(d);
    return !f.empty() && ffsm::game::finalize(name, f);
}

}  // namespace testhooks
