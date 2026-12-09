// SPDX-License-Identifier: MIT
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

namespace ffsm {
std::string base64_encode(const uint8_t* data, size_t len);
}
