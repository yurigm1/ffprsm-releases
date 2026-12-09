// SPDX-License-Identifier: MIT
// Reads sdmc:/switch/ffsm/<app id>/config.json through the platform layer.
#pragma once
#include <string>

#include "ffsm/config.h"

enum class ConfigState { Missing, Malformed, Loaded };

struct LoadedConfig {
    ConfigState state = ConfigState::Missing;
    ffsm::Config cfg;  // defaults when Missing or Malformed (save_mode safe, no upload)
    std::string note;   // why it is Missing/Malformed, for the user
};

LoadedConfig load_config_file();

// Writes a minimal config.json ({"save_mode": "safe"}) only when none exists. Returns false with err otherwise.
bool create_default_config(std::string& err);
