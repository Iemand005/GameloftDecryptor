// The ownedCars blob: u32 count, then one 20-byte record per car (u32 id + 16 unknown bytes).
// Layout inferred from a single one-car save, so treat it as experimental.
#pragma once
#include "asphalt8.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>

namespace a8::cars {

using Car = std::array<std::uint8_t, 20>;

inline std::uint32_t load32(const std::uint8_t* p) {
    return p[0] | p[1] << 8 | p[2] << 16 | std::uint32_t(p[3]) << 24;
}
inline std::uint32_t id(const Car& c) { return load32(c.data()); }

// A new record has the 16 unknown bytes zeroed, as in the sample.
inline Car make(std::uint32_t carId) {
    Car c{};
    for (int i = 0; i < 4; ++i) c[i] = std::uint8_t(carId >> (8 * i));
    return c;
}

// Throws if the blob does not match the layout, so nothing unknown gets rewritten.
inline std::vector<Car> parse(View blob) {
    if (blob.size() < 4 || (blob.size() - 4) % 20 || (blob.size() - 4) / 20 != load32(blob.data()))
        throw std::runtime_error("unexpected ownedCars layout");
    std::vector<Car> out((blob.size() - 4) / 20);
    for (std::size_t i = 0; i < out.size(); ++i)
        std::copy_n(blob.begin() + 4 + i * 20, 20, out[i].begin());
    return out;
}

inline Bytes serialize(const std::vector<Car>& list) {
    Bytes out;
    for (int i = 0; i < 4; ++i) out.push_back(std::uint8_t(list.size() >> (8 * i)));
    for (const Car& c : list) out.insert(out.end(), c.begin(), c.end());
    return out;
}

}  // namespace a8::cars
