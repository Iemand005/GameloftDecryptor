// CLI for asphalt8.cpp.
// Build: g++ -std=c++20 -O2 -s asphalt8.cpp a8tool.cpp -o a8tool
#include "asphalt8.hpp"

#include <bit>
#include <charconv>
#include <cstdio>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string_view>

namespace {

using a8::Bytes;
using a8::Entry;
using std::string;
using std::string_view;

constexpr const char* kUsage =
    "usage: a8tool d <save> <text>   decrypt to editable text\n"
    "       a8tool e <text> <save>   encrypt back\n";

[[noreturn]] void fail(const string& why) { throw std::runtime_error(why); }

string readFile(const char* path) {
    std::ifstream f(path, std::ios::binary);
    if (!f) fail(string("cannot open ") + path);
    return {std::istreambuf_iterator<char>(f), {}};
}

void writeFile(const char* path, string_view data) {
    std::ofstream f(path, std::ios::binary);
    f.write(data.data(), std::streamsize(data.size()));
    f.close();
    if (!f) fail(string("cannot write ") + path);
}

// Keep names and strings on one line, with no tabs.
string escape(string_view in) {
    string out;
    for (char c : in) {
        if (c == '\\') out += "\\\\";
        else if (c == '\t') out += "\\t";
        else if (c == '\n') out += "\\n";
        else if (c == '\r') out += "\\r";
        else out += c;
    }
    return out;
}

string unescape(string_view in) {
    string out;
    for (std::size_t i = 0; i < in.size(); ++i) {
        if (in[i] != '\\') { out += in[i]; continue; }
        const char c = ++i < in.size() ? in[i] : '\0';
        if (c == '\\') out += '\\';
        else if (c == 't') out += '\t';
        else if (c == 'n') out += '\n';
        else if (c == 'r') out += '\r';
        else fail("bad escape");
    }
    return out;
}

template <class T>
T number(string_view s, int base = 10) {
    T v{};
    std::from_chars_result r;
    if constexpr (std::is_floating_point_v<T>) r = std::from_chars(s.data(), s.data() + s.size(), v);
    else r = std::from_chars(s.data(), s.data() + s.size(), v, base);
    if (r.ec != std::errc{} || r.ptr != s.data() + s.size()) fail("bad number: " + string(s));
    return v;
}

Bytes le(std::uint64_t v, int n) {
    Bytes out;
    for (int i = 0; i < n; ++i) out.push_back(std::uint8_t(v >> (8 * i)));
    return out;
}

// Text form -> raw entry. Types: bool i32 i64 float str, or <id>:hex for anything else.
Entry decode(string_view name, string_view type, string_view text) {
    Entry e{unescape(name), 0, {}};
    if (type == "bool") {
        if (text != "true" && text != "false") fail("bool must be true or false");
        e.type = 1; e.value = le(text == "true", 4);
    } else if (type == "i64") {
        e.type = 2; e.value = le(std::uint64_t(number<std::int64_t>(text)), 8);
    } else if (type == "i32") {
        e.type = 3; e.value = le(std::uint32_t(number<std::int32_t>(text)), 4);
    } else if (type == "float") {
        e.type = 4; e.value = le(std::bit_cast<std::uint32_t>(number<float>(text)), 4);
    } else if (type == "str") {
        const string s = unescape(text);
        if (s.size() > 0xFFFF) fail("string too long");
        e.type = 6; e.value = le(s.size(), 2);
        e.value.insert(e.value.end(), s.begin(), s.end());
    } else if (type.ends_with(":hex")) {
        e.type = number<std::uint8_t>(type.substr(0, type.size() - 4));
        if (text.size() % 2) fail("odd-length hex");
        for (std::size_t i = 0; i < text.size(); i += 2)
            e.value.push_back(number<std::uint8_t>(text.substr(i, 2), 16));
    } else {
        fail("unknown type: " + string(type));
    }
    return e;
}

string line(const string& name, const char* type, const string& value) {
    return escape(name) + '\t' + type + '\t' + value;
}

// Raw entry -> text line. Falls back to hex unless the typed form is lossless.
string encode(const Entry& e) {
    const Bytes& v = e.value;
    std::uint64_t n = 0;
    for (std::size_t i = 0; i < v.size() && i < 8; ++i) n |= std::uint64_t(v[i]) << (8 * i);

    const char* type = nullptr;
    string text;
    if (e.type == 1 && v.size() == 4 && n <= 1) {
        type = "bool"; text = n ? "true" : "false";
    } else if (e.type == 2 && v.size() == 8) {
        type = "i64"; text = std::to_string(std::int64_t(n));
    } else if (e.type == 3 && v.size() == 4) {
        type = "i32"; text = std::to_string(std::int32_t(n));
    } else if (e.type == 4 && v.size() == 4) {
        char buf[32];
        const auto r = std::to_chars(buf, buf + sizeof buf, std::bit_cast<float>(std::uint32_t(n)));
        type = "float"; text.assign(buf, r.ptr);
    } else if (e.type == 6 && v.size() >= 2 && std::size_t(v[0] | v[1] << 8) == v.size() - 2) {
        type = "str"; text = escape({reinterpret_cast<const char*>(v.data()) + 2, v.size() - 2});
    }
    if (type && decode(escape(e.name), type, text).value == v) return line(e.name, type, text);

    static constexpr char digits[] = "0123456789abcdef";
    string hex;
    for (auto b : v) { hex += digits[b >> 4]; hex += digits[b & 15]; }
    return line(e.name, (std::to_string(e.type) + ":hex").c_str(), hex);
}

void decryptCmd(const char* in, const char* out) {
    const string raw = readFile(in);
    const a8::Save save = a8::decrypt({reinterpret_cast<const std::uint8_t*>(raw.data()), raw.size()});

    // First line records which format to write back.
    string text = save.kind == a8::Kind::Settings ? "#settings\n" : "#profile\n";
    for (const Entry& e : a8::parse(save.payload)) text += encode(e) + '\n';
    writeFile(out, text);
}

void encryptCmd(const char* in, const char* out) {
    const string text = readFile(in);
    std::vector<Entry> entries;
    a8::Kind kind{};
    std::size_t lineNo = 0;

    for (string_view rest = text; !rest.empty();) {
        const auto end = rest.find('\n');
        string_view row = rest.substr(0, end);
        rest.remove_prefix(end == string_view::npos ? rest.size() : end + 1);
        if (row.ends_with('\r')) row.remove_suffix(1);   // edited on Windows

        try {
            if (++lineNo == 1) {
                if (row.starts_with("\xEF\xBB\xBF")) row.remove_prefix(3);   // Notepad BOM
                if (row == "#settings") kind = a8::Kind::Settings;
                else if (row == "#profile") kind = a8::Kind::Profile;
                else fail("first line must be #settings or #profile");
                continue;
            }
            if (row.empty()) continue;
            const auto a = row.find('\t');
            const auto b = a == string_view::npos ? a : row.find('\t', a + 1);
            if (b == string_view::npos) fail("expected name<TAB>type<TAB>value");
            entries.push_back(decode(row.substr(0, a), row.substr(a + 1, b - a - 1), row.substr(b + 1)));
        } catch (const std::exception& e) {
            fail("line " + std::to_string(lineNo) + ": " + e.what());
        }
    }
    if (!lineNo) fail("empty input");

    const Bytes save = a8::encrypt(a8::serialize(entries), kind);
    writeFile(out, {reinterpret_cast<const char*>(save.data()), save.size()});
}

}  // namespace

int main(int argc, char** argv) {
    const string_view cmd = argc == 4 ? argv[1] : "";
    if (cmd != "d" && cmd != "e") { std::fputs(kUsage, stderr); return 2; }
    try {
        (cmd == "d" ? decryptCmd : encryptCmd)(argv[2], argv[3]);
    } catch (const std::exception& e) {
        std::fprintf(stderr, "a8tool: %s\n", e.what());
        return 1;
    }
}
