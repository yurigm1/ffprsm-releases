// SPDX-License-Identifier: MIT
// Rijndael, 256-bit block and key (Nb = Nk = 8, 14 rounds, ShiftRows offsets 0/1/3/4). Port of a reference implementation (Python),
// which was checked against AES at 128-bit blocks and against the real files at 256 bits.
#include "game/rijndael256.h"

#include <cstring>

namespace ffpr {
namespace {

constexpr int kNb = 8, kNk = 8, kNr = 14;
constexpr int kShift[4] = {0, 1, 3, 4};

uint8_t xt(uint8_t a) { return static_cast<uint8_t>((a << 1) ^ ((a & 0x80) ? 0x1b : 0)); }
uint8_t gmul(uint8_t a, uint8_t b) {
    uint8_t r = 0;
    while (b) {
        if (b & 1) r ^= a;
        a = xt(a);
        b >>= 1;
    }
    return r;
}

struct Tables {
    uint8_t sb[256], isb[256], m2[256], m3[256], m9[256], m11[256], m13[256], m14[256];
    Tables() {
        uint8_t inv[256] = {0};
        for (int a = 1; a < 256; ++a)
            for (int b = 1; b < 256; ++b)
                if (gmul(static_cast<uint8_t>(a), static_cast<uint8_t>(b)) == 1) { inv[a] = static_cast<uint8_t>(b); break; }
        for (int x = 0; x < 256; ++x) {
            const uint8_t b = inv[x];
            uint8_t r = b;
            for (int i = 1; i < 5; ++i) r ^= static_cast<uint8_t>((b << i) | (b >> (8 - i)));
            sb[x] = static_cast<uint8_t>(r ^ 0x63);
        }
        for (int i = 0; i < 256; ++i) isb[sb[i]] = static_cast<uint8_t>(i);
        for (int i = 0; i < 256; ++i) {
            const uint8_t v = static_cast<uint8_t>(i);
            m2[i] = gmul(v, 2); m3[i] = gmul(v, 3); m9[i] = gmul(v, 9);
            m11[i] = gmul(v, 11); m13[i] = gmul(v, 13); m14[i] = gmul(v, 14);
        }
    }
};
const Tables& T() { static const Tables t; return t; }

void shift_rows(const uint8_t* st, uint8_t* o, bool inverse) {
    for (int c = 0; c < kNb; ++c)
        for (int r = 0; r < 4; ++r) {
            const int d = ((c + (inverse ? -kShift[r] : kShift[r])) % kNb + kNb) % kNb;
            o[4 * c + r] = st[4 * d + r];
        }
}

}  // namespace

Rijndael256::Rijndael256(const uint8_t key[32]) {
    const Tables& t = T();
    uint8_t w[kNb * (kNr + 1)][4];
    for (int i = 0; i < kNk; ++i) std::memcpy(w[i], key + 4 * i, 4);
    uint8_t rc = 1;
    for (int i = kNk; i < kNb * (kNr + 1); ++i) {
        uint8_t tmp[4];
        std::memcpy(tmp, w[i - 1], 4);
        if (i % kNk == 0) {
            const uint8_t first = tmp[0];
            tmp[0] = t.sb[tmp[1]]; tmp[1] = t.sb[tmp[2]]; tmp[2] = t.sb[tmp[3]]; tmp[3] = t.sb[first];
            tmp[0] ^= rc;
            rc = xt(rc);
        } else if (i % kNk == 4) {  // Nk > 6
            for (auto& b : tmp) b = t.sb[b];
        }
        for (int j = 0; j < 4; ++j) w[i][j] = static_cast<uint8_t>(w[i - kNk][j] ^ tmp[j]);
    }
    for (int r = 0; r <= kNr; ++r)
        for (int c = 0; c < kNb; ++c) std::memcpy(rk_[r] + 4 * c, w[r * kNb + c], 4);
}

void Rijndael256::encrypt_block(const uint8_t in[32], uint8_t out[32]) const {
    const Tables& t = T();
    uint8_t st[32], tmp[32];
    for (int i = 0; i < 32; ++i) st[i] = static_cast<uint8_t>(in[i] ^ rk_[0][i]);
    for (int r = 1; r <= kNr; ++r) {
        for (int i = 0; i < 32; ++i) tmp[i] = t.sb[st[i]];
        shift_rows(tmp, st, false);
        if (r < kNr) {
            for (int c = 0; c < kNb; ++c) {
                const uint8_t* a = st + 4 * c;
                uint8_t* o = tmp + 4 * c;
                o[0] = t.m2[a[0]] ^ t.m3[a[1]] ^ a[2] ^ a[3];
                o[1] = a[0] ^ t.m2[a[1]] ^ t.m3[a[2]] ^ a[3];
                o[2] = a[0] ^ a[1] ^ t.m2[a[2]] ^ t.m3[a[3]];
                o[3] = t.m3[a[0]] ^ a[1] ^ a[2] ^ t.m2[a[3]];
            }
            std::memcpy(st, tmp, 32);
        }
        for (int i = 0; i < 32; ++i) st[i] ^= rk_[r][i];
    }
    std::memcpy(out, st, 32);
}

void Rijndael256::decrypt_block(const uint8_t in[32], uint8_t out[32]) const {
    const Tables& t = T();
    uint8_t st[32], tmp[32];
    for (int i = 0; i < 32; ++i) st[i] = static_cast<uint8_t>(in[i] ^ rk_[kNr][i]);
    for (int r = kNr - 1; r >= 0; --r) {
        shift_rows(st, tmp, true);
        for (int i = 0; i < 32; ++i) st[i] = static_cast<uint8_t>(t.isb[tmp[i]] ^ rk_[r][i]);
        if (r > 0) {
            for (int c = 0; c < kNb; ++c) {
                const uint8_t* a = st + 4 * c;
                uint8_t* o = tmp + 4 * c;
                o[0] = t.m14[a[0]] ^ t.m11[a[1]] ^ t.m13[a[2]] ^ t.m9[a[3]];
                o[1] = t.m9[a[0]] ^ t.m14[a[1]] ^ t.m11[a[2]] ^ t.m13[a[3]];
                o[2] = t.m13[a[0]] ^ t.m9[a[1]] ^ t.m14[a[2]] ^ t.m11[a[3]];
                o[3] = t.m11[a[0]] ^ t.m13[a[1]] ^ t.m9[a[2]] ^ t.m14[a[3]];
            }
            std::memcpy(st, tmp, 32);
        }
    }
    std::memcpy(out, st, 32);
}

bool cbc_decrypt(const uint8_t key[32], const uint8_t iv[32], const std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
    if (in.size() % 32 != 0) return false;
    const Rijndael256 r(key);
    out.resize(in.size());
    const uint8_t* prev = iv;
    for (size_t i = 0; i < in.size(); i += 32) {
        uint8_t d[32];
        r.decrypt_block(in.data() + i, d);
        for (int j = 0; j < 32; ++j) out[i + j] = static_cast<uint8_t>(d[j] ^ prev[j]);
        prev = in.data() + i;
    }
    return true;
}

bool cbc_encrypt(const uint8_t key[32], const uint8_t iv[32], const std::vector<uint8_t>& in, std::vector<uint8_t>& out) {
    if (in.size() % 32 != 0) return false;
    const Rijndael256 r(key);
    out.resize(in.size());
    uint8_t prev[32];
    std::memcpy(prev, iv, 32);
    for (size_t i = 0; i < in.size(); i += 32) {
        uint8_t x[32];
        for (int j = 0; j < 32; ++j) x[j] = static_cast<uint8_t>(in[i + j] ^ prev[j]);
        r.encrypt_block(x, out.data() + i);
        std::memcpy(prev, out.data() + i, 32);
    }
    return true;
}

}  // namespace ffpr
