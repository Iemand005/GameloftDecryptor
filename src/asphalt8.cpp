#include "asphalt8.hpp"

#include <algorithm>
#include <array>
#include <stdexcept>
#include <string_view>

namespace a8 {
namespace {

using u8  = std::uint8_t;
using u32 = std::uint32_t;

// RedundantStream markers from the game's .rdata.
constexpr u8 kHeaderMagic[176] = {
    0x3c,0x71,0x05,0x50,0xaa,0x41,0x02,0x27,0x10,0x10,0x0b,0xbe,0x86,0x20,0x0c,0xc9,
    0x25,0xb5,0x68,0x57,0xb3,0x85,0x6f,0x20,0x09,0xd4,0x66,0xb9,0x9f,0xe4,0x61,0xce,
    0x0e,0xf9,0xde,0x5e,0x98,0xc9,0xd9,0x29,0x22,0x98,0xd0,0xb0,0xb4,0xa8,0xd7,0xc7,
    0x17,0x3d,0xb3,0x59,0x81,0x0d,0xb4,0x2e,0x3b,0x5c,0xbd,0xb7,0xad,0x6c,0xba,0xc0,
    0x20,0x83,0xb8,0xed,0xb6,0xb3,0xbf,0x9a,0x0c,0xe2,0xb6,0x03,0x9a,0xd2,0xb1,0x74,
    0x39,0x47,0xd5,0xea,0xaf,0x77,0xd2,0x9d,0x15,0x26,0xdb,0x04,0x83,0x16,0xdc,0x73,
    0x12,0x0b,0x63,0xe3,0x84,0x3b,0x64,0x94,0x3e,0x6a,0x6d,0x0d,0xa8,0x5a,0x6a,0x7a,
    0x0b,0xcf,0x0e,0xe4,0x9d,0xff,0x09,0x93,0x27,0xae,0x00,0x0a,0xb1,0x9e,0x07,0x7d,
    0x44,0x93,0x0f,0xf0,0xd2,0xa3,0x08,0x87,0x68,0xf2,0x01,0x1e,0xfe,0xc2,0x06,0x69,
    0x5d,0x57,0x62,0xf7,0xcb,0x67,0x65,0x80,0x71,0x36,0x6c,0x19,0xe7,0x06,0x6b,0x6e,
    0x76,0x1b,0xd4,0xfe,0xe0,0x2b,0xd3,0x89,0x5a,0x7a,0xda,0x10,0xcc,0x4a,0xdd,0x67,
};
constexpr u8 kDataMagic[144] = {
    0xcd,0x16,0xbe,0x81,0x5b,0x26,0xb9,0xf6,0xe1,0x77,0xb0,0x6f,0x77,0x47,0xb7,0x18,
    0xe6,0x5a,0x08,0x88,0x70,0x6a,0x0f,0xff,0xca,0x3b,0x06,0x66,0x5c,0x0b,0x01,0x11,
    0xff,0x9e,0x65,0x8f,0x69,0xae,0x62,0xf8,0xd3,0xff,0x6b,0x61,0x45,0xcf,0x6c,0x16,
    0x78,0xe2,0x0a,0xa0,0xee,0xd2,0x0d,0xd7,0x54,0x83,0x04,0x4e,0xc2,0xb3,0x03,0x39,
    0x61,0x26,0x67,0xa7,0xf7,0x16,0x60,0xd0,0x4d,0x47,0x69,0x49,0xdb,0x77,0x6e,0x3e,
    0x4a,0x6a,0xd1,0xae,0xdc,0x5a,0xd6,0xd9,0x66,0x0b,0xdf,0x40,0xf0,0x3b,0xd8,0x37,
    0x53,0xae,0xbc,0xa9,0xc5,0x9e,0xbb,0xde,0x7f,0xcf,0xb2,0x47,0xe9,0xff,0xb5,0x30,
    0x1c,0xf2,0xbd,0xbd,0x8a,0xc2,0xba,0xca,0x30,0x93,0xb3,0x53,0xa6,0xa3,0xb4,0x24,
    0x05,0x36,0xd0,0xba,0x93,0x06,0xd7,0xcd,0x29,0x57,0xde,0x54,0xbf,0x67,0xd9,0x23,
};

constexpr std::size_t kCopies = 10;
constexpr u32 kDelta = 0x9E3779B9;

[[noreturn]] void fail(const char* why) { throw std::runtime_error(why); }

u32 load32(const u8* p) {
    return p[0] | p[1] << 8 | p[2] << 16 | u32(p[3]) << 24;
}

void put(Bytes& out, std::uint64_t v, int bytes) {   // little-endian
    for (int i = 0; i < bytes; ++i) out.push_back(u8(v >> (8 * i)));
}

void append(Bytes& out, View in) { out.insert(out.end(), in.begin(), in.end()); }

u32 crc32(View data) {
    static constexpr auto table = [] {
        std::array<u32, 256> t{};
        for (u32 i = 0; i < 256; ++i) {
            u32 c = i;
            for (int k = 0; k < 8; ++k) c = c >> 1 ^ (c & 1 ? 0xEDB88320 : 0);
            t[i] = c;
        }
        return t;
    }();
    u32 c = ~0u;
    for (u8 b : data) c = table[(c ^ b) & 0xFF] ^ c >> 8;
    return ~c;
}

// XTEA, 32 rounds. The key is the game's key string XOR-folded into 16 bytes.
Bytes xtea(View in, Kind kind, bool enc) {
    const std::string_view source = kind == Kind::Settings
        ? "trying to map a file opened for writing !"
        : "ERROR: cannot open stream '%s'";

    std::array<u8, 16> folded{};
    for (std::size_t i = 0; i < source.size(); ++i) folded[i & 15] ^= u8(source[i]);
    u32 k[4];
    for (int i = 0; i < 4; ++i) k[i] = load32(&folded[i * 4]);

    auto mix = [](u32 v) { return v + (v << 4 ^ v >> 5); };

    Bytes out;
    out.reserve(in.size());
    for (std::size_t i = 0; i + 8 <= in.size(); i += 8) {
        u32 a = load32(&in[i]), b = load32(&in[i + 4]);
        u32 sum = enc ? 0 : kDelta * 32;
        for (int r = 0; r < 32; ++r) {
            if (enc) {
                a += mix(b) ^ (sum + k[sum & 3]);
                sum += kDelta;
                b += mix(a) ^ (sum + k[sum >> 11 & 3]);
            } else {
                b -= mix(a) ^ (sum + k[sum >> 11 & 3]);
                sum -= kDelta;
                a -= mix(b) ^ (sum + k[sum & 3]);
            }
        }
        put(out, a, 4);
        put(out, b, 4);
    }
    return out;
}

// Returns the first copy in the container whose CRC matches.
View unwrap(View file) {
    for (auto from = file.begin();;) {
        const auto hit = std::search(from, file.end(),
                                     std::begin(kDataMagic), std::end(kDataMagic));
        if (hit == file.end()) fail("no intact copy in redundant stream");

        const std::size_t at = hit - file.begin(), start = at + sizeof kDataMagic;
        if (at >= 8) {
            const u32 crc = load32(&file[at - 8]), len = load32(&file[at - 4]);
            if (len <= file.size() - start && crc32(file.subspan(start, len)) == crc)
                return file.subspan(start, len);
        }
        from = hit + 1;
    }
}

Bytes wrap(View data) {
    Bytes header(std::begin(kHeaderMagic), std::end(kHeaderMagic));
    put(header, crc32(data), 4);
    put(header, data.size(), 4);

    Bytes out;
    auto headers = [&](int n) { while (n--) append(out, header); };
    auto block   = [&] { append(out, kDataMagic); append(out, data); };

    headers(2);
    for (std::size_t i = 1; i < kCopies; ++i) { block(); headers(2); }
    headers(5);
    block();
    return out;
}

// Bounds-checked little-endian reader.
struct Reader {
    View data;
    View take(std::size_t n) {
        if (n > data.size()) fail("truncated data");
        const View head = data.first(n);
        data = data.subspan(n);
        return head;
    }
    u32 num(int bytes) {
        u32 v = 0;
        const View b = take(bytes);
        for (int i = 0; i < bytes; ++i) v |= u32(b[i]) << (8 * i);
        return v;
    }
};

}  // namespace

Save decrypt(View file) {
    const bool wrapped = file.size() >= 4 && std::equal(kHeaderMagic, kHeaderMagic + 4, file.begin());
    Reader r{wrapped ? unwrap(file) : file};

    // u8 0xED | u32 encMode | u32 outerLen | u32 innerLen | ciphertext
    if (r.num(1) != 0xED) fail("not an Asphalt 8 save");
    if (r.num(4) != 1) fail("unsupported encryption mode");
    const u32 outer = r.num(4), inner = r.num(4);
    const std::size_t padded = (std::size_t(inner) + 7) & ~std::size_t(7);
    if (inner < 4 || outer != padded + 4) fail("inconsistent lengths");
    const View cipher = r.take(padded);

    // Plaintext is [u32 crc32][payload]; the CRC also tells us which key is right.
    for (Kind kind : {Kind::Profile, Kind::Settings}) {
        const Bytes plain = xtea(cipher, kind, false);
        const View payload = View(plain).subspan(4, inner - 4);
        if (crc32(payload) == load32(plain.data()))
            return {kind, Bytes(payload.begin(), payload.end())};
    }
    fail("CRC mismatch: corrupt file or unknown key");
}

Bytes encrypt(View payload, Kind kind) {
    if (payload.size() > 0x7FFFFFFF) fail("payload too large");

    Bytes plain;
    put(plain, crc32(payload), 4);
    append(plain, payload);
    const std::size_t inner = plain.size();
    plain.resize((inner + 7) & ~std::size_t(7));   // zero padding

    Bytes out{0xED};
    put(out, 1, 4);
    put(out, plain.size() + 4, 4);
    put(out, inner, 4);
    append(out, xtea(plain, kind, true));
    return kind == Kind::Settings ? out : wrap(out);
}

std::vector<Entry> parse(View payload) {
    Reader r{payload};
    std::vector<Entry> entries;
    for (u32 n = r.num(4); n; --n) {
        const View name = r.take(r.num(2));
        const u8 type = u8(r.num(1));
        const View value = r.take(r.num(4));
        entries.push_back({{name.begin(), name.end()}, type, {value.begin(), value.end()}});
    }
    if (!r.data.empty()) fail("trailing bytes after last entry");
    return entries;
}

Bytes serialize(std::span<const Entry> entries) {
    Bytes out;
    put(out, entries.size(), 4);
    for (const Entry& e : entries) {
        if (e.name.size() > 0xFFFF) fail("entry name too long");
        put(out, e.name.size(), 2);
        out.insert(out.end(), e.name.begin(), e.name.end());
        out.push_back(e.type);
        put(out, e.value.size(), 4);
        append(out, e.value);
    }
    return out;
}

}  // namespace a8
