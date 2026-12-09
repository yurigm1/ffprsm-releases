// SPDX-License-Identifier: MIT
// Reader for the zips this app writes (stored entries, flat file names). Used by Restore. Every entry's CRC-32 is
// verified; anything unexpected (compression, paths, bad sizes, damage) is refused instead of guessed at.
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace ffsm {

using ZipFiles = std::vector<std::pair<std::string, std::vector<uint8_t>>>;

// err explains the refusal ("compressed entries are not supported", "checksum mismatch in slot01", ...).
bool read_zip(const std::vector<uint8_t>& zip, ZipFiles& out, std::string& err);

}  // namespace ffsm
