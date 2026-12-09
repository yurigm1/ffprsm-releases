// SPDX-License-Identifier: MIT
// Uploads a file into the repo's inbox folder using the GitHub contents API (PUT).
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "ffsm/config.h"
#include "ffsm/http.h"

namespace ffsm {

// name: file name inside cfg.inbox_dir (letters, digits, '.', '_', '-' only).
// On success result = the path in the repo; on failure result = a human-readable reason.
bool github_put_file(const Config& cfg, const std::string& name, const std::vector<uint8_t>& data,
                     const std::string& message, const HttpFn& http, std::string& result);

// Read-only credentials check: GET repos/<repo>/branches/<branch>. Confirms the repo, branch and token can be read;
// write permission is NOT checked (a read-only token fails later at upload).
bool github_check_repo(const Config& cfg, const HttpFn& http, std::string& result);

std::string json_escape(const std::string& s);

}  // namespace ffsm
