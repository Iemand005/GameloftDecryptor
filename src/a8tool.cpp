// CLI for asphalt8.cpp.
#include "a8text.hpp"

#include <cstdio>

int main(int argc, char** argv) {
    using namespace a8::text;
    const string_view cmd = argc == 4 ? argv[1] : "";
    if (cmd != "d" && cmd != "e") {
        std::fputs("usage: a8tool d <save> <text>   decrypt to editable text\n"
                   "       a8tool e <text> <save>   encrypt back\n", stderr);
        return 2;
    }
    try {
        const string in = readFile(argv[2]);
        writeFile(argv[3], cmd == "d" ? toText(fromSave(in)) : toSave(fromText(in)));
    } catch (const std::exception& e) {
        std::fprintf(stderr, "a8tool: %s\n", e.what());
        return 1;
    }
}