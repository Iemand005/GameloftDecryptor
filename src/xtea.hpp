// Minimal header-only XTEA (32 rounds), C++20.
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <span>

namespace xtea {

using Key = std::array<std::uint32_t, 4>;

inline constexpr std::uint32_t kDelta  = 0x9E3779B9;
inline constexpr int           kRounds = 32;

namespace detail {

constexpr std::uint32_t mix(std::uint32_t v) { return v + (v << 4 ^ v >> 5); }

constexpr std::uint32_t load(const std::uint8_t* p) {   // little-endian
    return p[0] | p[1] << 8 | p[2] << 16 | std::uint32_t(p[3]) << 24;
}

constexpr void store(std::uint8_t* p, std::uint32_t v) {
    for (int i = 0; i < 4; ++i) p[i] = std::uint8_t(v >> (8 * i));
}

template <class Block>
constexpr void apply(std::span<std::uint8_t> data, const Key& key, Block block) {
    for (std::size_t i = 0; i + 8 <= data.size(); i += 8) {
        std::uint32_t a = load(&data[i]), b = load(&data[i + 4]);
        block(a, b, key);
        store(&data[i], a);
        store(&data[i + 4], b);
    }
}

}  // namespace detail

// One 64-bit block, as two words.
constexpr void encryptBlock(std::uint32_t& a, std::uint32_t& b, const Key& k) {
    std::uint32_t sum = 0;
    for (int r = 0; r < kRounds; ++r) {
        a += detail::mix(b) ^ (sum + k[sum & 3]);
        sum += kDelta;
        b += detail::mix(a) ^ (sum + k[sum >> 11 & 3]);
    }
}

constexpr void decryptBlock(std::uint32_t& a, std::uint32_t& b, const Key& k) {
    std::uint32_t sum = kDelta * kRounds;
    for (int r = 0; r < kRounds; ++r) {
        b -= detail::mix(a) ^ (sum + k[sum >> 11 & 3]);
        sum -= kDelta;
        a -= detail::mix(b) ^ (sum + k[sum & 3]);
    }
}

// Whole buffers: in place, ECB, little-endian words.
// No padding: trailing bytes short of a full 8-byte block are left unchanged.
constexpr void encrypt(std::span<std::uint8_t> data, const Key& key) {
    detail::apply(data, key, encryptBlock);
}

constexpr void decrypt(std::span<std::uint8_t> data, const Key& key) {
    detail::apply(data, key, decryptBlock);
}

}  // namespace xtea
