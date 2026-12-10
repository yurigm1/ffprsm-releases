// SPDX-License-Identifier: MIT
#include "config_file.hpp"
#include "ffsm/project.h"

#include "ffsm/platform.h"

namespace {
const std::string kPath = ffsm::project::app_dir() + "/config.json";
}

LoadedConfig load_config_file() {
    LoadedConfig r;
    std::string text, err;
    if (!ffsm::platform::read_sd_text(kPath, text)) {
        r.state = ConfigState::Missing;
        r.note = std::string("No config found at sdmc:/") + kPath;
        return r;
    }
    if (!ffsm::parse_config(text, r.cfg, err)) {
        r.state = ConfigState::Malformed;
        r.cfg = ffsm::Config();
        r.note = err;
        return r;
    }
    r.state = ConfigState::Loaded;
    return r;
}

bool create_default_config(std::string& err) {
    std::string existing;
    if (ffsm::platform::read_sd_text(kPath, existing)) { err = "config.json already exists, not touching it."; return false; }
    const std::string text = std::string("{\n  \"save_mode\": \"safe\",\n  \"github_repo\": \"") + ffsm::project::kCodeRepo +
                             "\",\n  \"branch\": \"inbox\"\n}\n";  // no token: "Send" uses the public relay until a developer adds one
    return ffsm::platform::write_output_file("config.json", std::vector<uint8_t>(text.begin(), text.end()), err);
}
