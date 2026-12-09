// SPDX-License-Identifier: MIT
// Runs the same upload the app does, on the PC (reads ./pc_sdmc/). Used by scripts/test-upload.sh.
//   diag_upload_cli            reports + log only
//   diag_upload_cli --saves    plus the save files like the "Include my current saves" toggle (saves/<file>, or saves/<TITLE_ID>/<file>
//                              for every game of a multi-title project, as config.json's diag_save_titles says); FFSM_SAVES_DIR = the saves
#include <cstdio>
#include <cstring>
#include <string>

#include "config_file.hpp"
#include "diag_upload.hpp"
#include "ffsm/platform.h"
#include "ffsm/project.h"

int main(int argc, char** argv) {
    ffsm::DiagOptions opt;
    if (argc > 1 && std::strcmp(argv[1], "--saves") == 0) {
        std::vector<ffsm::platform::User> users;
        if (!ffsm::platform::list_users(users) || users.empty()) { std::printf("FAILED: no user\n"); return 1; }
        if (ffsm::project::multi_title()) {
            ffsm::collect_diag_title_saves(users[0], load_config_file().cfg, opt);
        } else {
            std::string err;
            std::vector<ffsm::platform::File> files;
            if (ffsm::platform::open_save(users[0], err)) {
                ffsm::platform::read_all_files(files);
                ffsm::platform::close_save();
            }
            for (auto& f : files) opt.saves.push_back({ffsm::diag_save_zip_name(false, "", f.name), std::move(f.data)});
        }
    }
    std::string result;
    bool ok = ffsm::run_diag_upload(result, opt);
    std::printf("%s: %s\n", ok ? "OK" : "FAILED", result.c_str());
    return ok ? 0 : 1;
}
