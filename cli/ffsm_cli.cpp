// SPDX-License-Identifier: MIT
// FRAMEWORK TOOL (shared): look at save files from the PC through the game contract.
//   ffsm_cli info FILE...     what the app shows for each file (slot, valid, summary, reason)
//   ffsm_cli verify FILE...   open + rebuild every slot: the rebuilt file must be byte-identical (exit 1 if not)
// Games add their own research tools next to it (e.g. a dump of every value) under game/tools/ or cli/.
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "ffsm/game.h"
#include "ffsm/project.h"

using namespace ffsm;

static bool slurp(const char* p, std::vector<uint8_t>& out) {
    std::ifstream f(p, std::ios::binary);
    if (!f) return false;
    out.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
    return true;
}

int main(int argc, char** argv) {
    if (argc < 3) { std::fprintf(stderr, "%s CLI. usage: ffsm_cli info|verify FILE...\n", project::kAppName); return 2; }
    const std::string cmd = argv[1];
    int rc = 0;
    for (int i = 2; i < argc; ++i) {
        std::vector<uint8_t> d;
        if (!slurp(argv[i], d)) { std::fprintf(stderr, "cannot read %s\n", argv[i]); rc = 1; continue; }
        std::string name = argv[i];
        const size_t sl = name.find_last_of('/');
        if (sl != std::string::npos) name = name.substr(sl + 1);
        const SaveInfo si = game::inspect(name, d);
        if (cmd == "info") {
            std::printf("%-24s %s %s  %s%s\n", name.c_str(), si.is_slot ? "slot" : "file", si.is_slot ? (si.valid ? "valid  " : "INVALID") : "       ",
                        si.summary.c_str(), si.reason.empty() ? "" : ("  (" + si.reason + ")").c_str());
        } else if (cmd == "verify") {
            if (!si.is_slot) { std::printf("%s: not a slot, skipped\n", name.c_str()); continue; }
            game::Doc doc;
            std::string err;
            if (!game::doc_open(name, d, doc, err)) { std::printf("%s: does not open (%s)\n", name.c_str(), err.c_str()); rc = 1; continue; }
            const bool same = game::doc_file(doc) == d;
            std::printf("%s: round trip %s\n", name.c_str(), same ? "identical" : "DIFFERENT");
            if (!same) rc = 1;
        } else {
            std::fprintf(stderr, "unknown command %s\n", cmd.c_str());
            return 2;
        }
    }
    return rc;
}
