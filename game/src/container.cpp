// SPDX-License-Identifier: MIT
#include "game/container.h"

#include <cstring>

#include "game/rijndael256.h"
#include "game/zlib_api.h"
#if __has_include("ffpr_key.inc")
#include "ffpr_key.inc"  // game/generated: kFfprKey, kFfprIv (not part of the public source: the builder supplies it, see the README)
#elif defined(FFPR_LITE_NO_KEY)
// Host "lite" tests of the public source only (Makefile.host sets FFPR_LITE_NO_KEY when the key file is absent): a zero placeholder.
// Real saves cannot be read with it; the Switch build refuses to start without the real file (game/game.cmake).
static const unsigned char kFfprKey[32] = {0};
static const unsigned char kFfprIv[32] = {0};
#else
#error "game/generated/ffpr_key.inc is missing: it must be supplied by the builder (see the README, Build from source)"
#endif

namespace ffpr {

bool unpack(const std::vector<uint8_t>& file, Unpacked& out, std::string& err) {
    out = Unpacked();
    if (file.empty() || file.size() % 32 != 0) { err = "size is not a multiple of 32"; return false; }
    std::vector<uint8_t> plain;
    if (!cbc_decrypt(kFfprKey, kFfprIv, file, plain)) { err = "decryption failed"; return false; }
    z_stream zs;
    std::memset(&zs, 0, sizeof zs);
    if (inflateInit2(&zs, -15) != Z_OK) { err = "inflate init failed"; return false; }
    zs.next_in = plain.data();
    zs.avail_in = static_cast<uInt>(plain.size());
    std::string js;
    uint8_t buf[16384];
    int rc = Z_OK;
    while (rc == Z_OK) {
        zs.next_out = buf;
        zs.avail_out = sizeof buf;
        rc = inflate(&zs, Z_NO_FLUSH);
        js.append(reinterpret_cast<char*>(buf), sizeof buf - zs.avail_out);
        if (js.size() > (64u << 20)) { inflateEnd(&zs); err = "too large"; return false; }
    }
    const size_t used = plain.size() - zs.avail_in;
    inflateEnd(&zs);
    if (rc != Z_STREAM_END) { err = "not a valid compressed save (wrong key or damaged file)"; return false; }
    bool nonzero = false;
    for (size_t i = used; i < plain.size(); ++i) nonzero = nonzero || plain[i] != 0;
    out.json = std::move(js);
    if (nonzero) out.tail.assign(plain.begin() + static_cast<long>(used), plain.end());
    return true;
}

bool pack(const std::string& json, const std::vector<uint8_t>& tail, std::vector<uint8_t>& file, std::string& err) {
    z_stream zs;
    std::memset(&zs, 0, sizeof zs);
    if (deflateInit2(&zs, 6, Z_DEFLATED, -15, 8, Z_DEFAULT_STRATEGY) != Z_OK) { err = "deflate init failed"; return false; }
    std::vector<uint8_t> body(deflateBound(&zs, static_cast<uLong>(json.size())) + 64);
    zs.next_in = reinterpret_cast<Bytef*>(const_cast<char*>(json.data()));
    zs.avail_in = static_cast<uInt>(json.size());
    zs.next_out = body.data();
    zs.avail_out = static_cast<uInt>(body.size());
    const int rc = deflate(&zs, Z_FINISH);
    const size_t n = body.size() - zs.avail_out;
    deflateEnd(&zs);
    if (rc != Z_STREAM_END) { err = "compression failed"; return false; }
    body.resize(n);
    if (!tail.empty()) body.insert(body.end(), tail.begin(), tail.end());   // stale tail kept as it was
    else body.resize((n + 31) / 32 * 32, 0);
    if (body.size() % 32 != 0) { err = "stale tail breaks the block size"; return false; }
    return cbc_encrypt(kFfprKey, kFfprIv, body, file);
}

}  // namespace ffpr
