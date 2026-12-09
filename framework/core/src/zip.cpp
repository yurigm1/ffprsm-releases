// SPDX-License-Identifier: MIT
#include "ffsm/zip.h"

namespace ffsm {
namespace {

void p16(std::vector<uint8_t>& o, uint16_t v) { o.push_back(v & 0xFF); o.push_back(v >> 8); }
void p32(std::vector<uint8_t>& o, uint32_t v) { p16(o, v & 0xFFFF); p16(o, v >> 16); }

}  // namespace

uint32_t crc32(const uint8_t* data, size_t len) {
    static uint32_t table[256];
    static bool init = false;
    if (!init) {
        for (uint32_t i = 0; i < 256; ++i) {
            uint32_t c = i;
            for (int k = 0; k < 8; ++k) c = (c & 1) ? 0xEDB88320u ^ (c >> 1) : c >> 1;
            table[i] = c;
        }
        init = true;
    }
    uint32_t c = 0xFFFFFFFFu;
    for (size_t i = 0; i < len; ++i) c = table[(c ^ data[i]) & 0xFF] ^ (c >> 8);
    return ~c;
}

void dos_datetime(int y, int mo, int d, int h, int mi, int s, uint16_t& date, uint16_t& time) {
    if (y < 1980) { y = 1980; mo = 1; d = 1; h = mi = s = 0; }
    date = static_cast<uint16_t>(((y - 1980) << 9) | (mo << 5) | d);
    time = static_cast<uint16_t>((h << 11) | (mi << 5) | (s / 2));
}

std::vector<uint8_t> make_zip(const std::vector<ZipEntry>& entries, uint16_t dos_date, uint16_t dos_time) {
    std::vector<uint8_t> out, central;
    for (const auto& e : entries) {
        uint32_t offset = static_cast<uint32_t>(out.size());
        uint32_t crc = crc32(e.data.data(), e.data.size());
        uint32_t size = static_cast<uint32_t>(e.data.size());
        // local file header
        p32(out, 0x04034b50); p16(out, 20); p16(out, 0); p16(out, 0);
        p16(out, dos_time); p16(out, dos_date);
        p32(out, crc); p32(out, size); p32(out, size);
        p16(out, static_cast<uint16_t>(e.name.size())); p16(out, 0);
        out.insert(out.end(), e.name.begin(), e.name.end());
        out.insert(out.end(), e.data.begin(), e.data.end());
        // central directory header
        p32(central, 0x02014b50); p16(central, 20); p16(central, 20); p16(central, 0); p16(central, 0);
        p16(central, dos_time); p16(central, dos_date);
        p32(central, crc); p32(central, size); p32(central, size);
        p16(central, static_cast<uint16_t>(e.name.size())); p16(central, 0); p16(central, 0);
        p16(central, 0); p16(central, 0); p32(central, 0); p32(central, offset);
        central.insert(central.end(), e.name.begin(), e.name.end());
    }
    uint32_t cd_off = static_cast<uint32_t>(out.size());
    out.insert(out.end(), central.begin(), central.end());
    p32(out, 0x06054b50); p16(out, 0); p16(out, 0);
    p16(out, static_cast<uint16_t>(entries.size())); p16(out, static_cast<uint16_t>(entries.size()));
    p32(out, static_cast<uint32_t>(central.size())); p32(out, cd_off); p16(out, 0);
    return out;
}

}  // namespace ffsm
