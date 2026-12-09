// SPDX-License-Identifier: MIT
#include "ffsm/zip_read.h"

#include "ffsm/zip.h"

namespace ffsm {
namespace {

bool rd16(const std::vector<uint8_t>& z, size_t o, uint16_t& v) {
    if (o + 2 > z.size()) return false;
    v = static_cast<uint16_t>(z[o] | (z[o + 1] << 8));
    return true;
}
bool rd32(const std::vector<uint8_t>& z, size_t o, uint32_t& v) {
    if (o + 4 > z.size()) return false;
    v = static_cast<uint32_t>(z[o]) | (static_cast<uint32_t>(z[o + 1]) << 8) | (static_cast<uint32_t>(z[o + 2]) << 16) |
        (static_cast<uint32_t>(z[o + 3]) << 24);
    return true;
}

bool safe_entry_name(const std::string& n) {
    if (n.empty() || n.size() > 64 || n[0] == '.') return false;
    for (unsigned char c : n)
        if (c == '/' || c == '\\' || c == ':' || c < 0x20) return false;
    return true;
}

}  // namespace

bool read_zip(const std::vector<uint8_t>& z, ZipFiles& out, std::string& err) {
    const size_t kMaxEntry = 8u << 20, kMaxEntries = 256;
    // end of central directory: scan back for its signature
    if (z.size() < 22) { err = "not a zip file (too small)"; return false; }
    size_t eocd = std::string::npos;
    for (size_t i = z.size() - 22 + 1; i-- > 0 && z.size() - i <= 22 + 65535;) {
        uint32_t sig;
        if (rd32(z, i, sig) && sig == 0x06054b50) { eocd = i; break; }
    }
    if (eocd == std::string::npos) { err = "not a zip file (no directory found)"; return false; }
    uint16_t total = 0;
    uint32_t cd_size = 0, cd_off = 0;
    if (!rd16(z, eocd + 10, total) || !rd32(z, eocd + 12, cd_size) || !rd32(z, eocd + 16, cd_off)) { err = "damaged zip directory"; return false; }
    if (total == 0 || total > kMaxEntries) { err = "unexpected number of files in the zip"; return false; }
    if (static_cast<uint64_t>(cd_off) + cd_size > eocd) { err = "damaged zip directory"; return false; }

    ZipFiles files;
    size_t p = cd_off;
    for (uint16_t n = 0; n < total; ++n) {
        uint32_t sig = 0, crc = 0, csize = 0, usize = 0, lho = 0;
        uint16_t method = 0, nlen = 0, xlen = 0, clen = 0, flags = 0;
        if (!rd32(z, p, sig) || sig != 0x02014b50 || !rd16(z, p + 8, flags) || !rd16(z, p + 10, method) || !rd32(z, p + 16, crc) ||
            !rd32(z, p + 20, csize) || !rd32(z, p + 24, usize) || !rd16(z, p + 28, nlen) || !rd16(z, p + 30, xlen) ||
            !rd16(z, p + 32, clen) || !rd32(z, p + 42, lho) || p + 46 + nlen > z.size()) { err = "damaged zip directory"; return false; }
        std::string name(z.begin() + p + 46, z.begin() + p + 46 + nlen);
        p += 46 + nlen + xlen + clen;
        if (flags & 1) { err = "encrypted zips are not supported"; return false; }
        if (method != 0) { err = "compressed zips are not supported: only backups made by this app can be restored"; return false; }
        if (csize != usize || usize > kMaxEntry) { err = "unexpected size for " + name; return false; }
        if (!safe_entry_name(name)) { err = "refusing unsafe file name in the zip"; return false; }
        for (const auto& f : files) if (f.first == name) { err = "duplicate file in the zip: " + name; return false; }
        // local header -> data
        uint32_t lsig = 0;
        uint16_t lnlen = 0, lxlen = 0;
        if (!rd32(z, lho, lsig) || lsig != 0x04034b50 || !rd16(z, lho + 26, lnlen) || !rd16(z, lho + 28, lxlen)) { err = "damaged zip entry " + name; return false; }
        size_t data = static_cast<size_t>(lho) + 30 + lnlen + lxlen;
        if (data + usize > z.size()) { err = "zip is truncated (" + name + ")"; return false; }
        std::vector<uint8_t> bytes(z.begin() + data, z.begin() + data + usize);
        if (crc32(bytes.data(), bytes.size()) != crc) { err = "checksum mismatch in " + name + " (the zip is damaged)"; return false; }
        files.push_back({name, std::move(bytes)});
    }
    out = std::move(files);
    return true;
}

}  // namespace ffsm
