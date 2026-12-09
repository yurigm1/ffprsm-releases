// SPDX-License-Identifier: MIT
// Minimal ZIP writer (stored, no compression): enough for JKSV to restore.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace ffsm {

struct ZipEntry {
    std::string name;  // ASCII, no directories
    std::vector<uint8_t> data;
};

uint32_t crc32(const uint8_t* data, size_t len);

// date/time in DOS format; see dos_datetime().
std::vector<uint8_t> make_zip(const std::vector<ZipEntry>& entries, uint16_t dos_date, uint16_t dos_time);

void dos_datetime(int year, int month, int day, int hour, int min, int sec, uint16_t& date, uint16_t& time);

}  // namespace ffsm
