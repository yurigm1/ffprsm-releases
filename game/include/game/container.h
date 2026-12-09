// SPDX-License-Identifier: MIT
// The Pixel Remaster save container (see the research notes):
//   file = Rijndael-256-CBC( raw deflate (zlib level 6) of the compact JSON text, then zero padding to a multiple of 32 )
// Key and IV: game/generated/ffpr_key.inc. No checksum. Three auto-save files of the owner's exports carry NON-ZERO leftover
// bytes after the deflate stream; they are kept verbatim ("tail") so an unedited file is rebuilt byte for byte.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ffpr {

struct Unpacked {
    std::string json;            // the JSON text
    std::vector<uint8_t> tail;   // bytes after the deflate stream when any is non-zero, else empty (zero padding is regenerated)
};

bool unpack(const std::vector<uint8_t>& file, Unpacked& out, std::string& err);
// JSON text (+ the stale tail of the file it came from, if any) -> file bytes. False only if compression fails.
bool pack(const std::string& json, const std::vector<uint8_t>& tail, std::vector<uint8_t>& file, std::string& err);

}  // namespace ffpr
