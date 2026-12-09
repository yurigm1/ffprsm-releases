// SPDX-License-Identifier: MIT
// Rijndael with a 256-bit key and a 256-bit BLOCK (32 bytes), CBC mode, no padding: the cipher of the Pixel Remaster saves
// the research notes. Not AES (AES has 128-bit blocks; mbedtls cannot do this). Small and table driven; saves are ~100 KB.
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

namespace ffpr {

class Rijndael256 {
  public:
    static constexpr size_t kBlock = 32;
    explicit Rijndael256(const uint8_t key[32]);
    void encrypt_block(const uint8_t in[32], uint8_t out[32]) const;
    void decrypt_block(const uint8_t in[32], uint8_t out[32]) const;

  private:
    uint8_t rk_[15][32];  // 14 rounds + the initial key addition
};

// CBC over whole blocks. `in` must be a multiple of 32 bytes; returns false otherwise.
bool cbc_decrypt(const uint8_t key[32], const uint8_t iv[32], const std::vector<uint8_t>& in, std::vector<uint8_t>& out);
bool cbc_encrypt(const uint8_t key[32], const uint8_t iv[32], const std::vector<uint8_t>& in, std::vector<uint8_t>& out);

}  // namespace ffpr
