// SPDX-License-Identifier: MIT
// Runs the read-only credentials check the Diagnostics tab does on opening (reads ./pc_sdmc/).
#include <cstdio>
#include <string>

#include "diag_upload.hpp"

int main() {
    std::string result;
    bool ok = ffsm::run_credentials_check(result);
    std::printf("%s: %s\n", ok ? "OK" : "FAILED", result.c_str());
    return ok ? 0 : 1;
}
