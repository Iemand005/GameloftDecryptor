// Asphalt 8 (Windows) save codec: settings, profile, localprofile.
#pragma once
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace a8 {

using Bytes = std::vector<std::uint8_t>;
using View  = std::span<const std::uint8_t>;

// Profile covers both `profile` and `localprofile` (same key, same container).
enum class Kind { Settings, Profile };

struct Save  { Kind kind; Bytes payload; };
struct Entry { std::string name; std::uint8_t type; Bytes value; };
// type: 1=bool 2=int64 3=int32 4=float 6=string (u16 length + chars) 7=blob

// All functions throw std::runtime_error on bad input.
Save  decrypt(View file);                  // kind is detected from the data
Bytes encrypt(View payload, Kind kind);    // returns a complete save file

std::vector<Entry> parse(View payload);
Bytes              serialize(std::span<const Entry> entries);

}  // namespace a8
