// gen_help.cpp -- writes HELP.md from the help text in src/bgm_help.h. Built and run by `make` on the PC (not for the Wii U):
//   g++ -std=c++17 -Isrc tools/gen_help.cpp -o build/gen_help && build/gen_help HELP.md
#include <cstdio>

#include "bgm_help.h"

int main(int argc, char** argv) {
    const char* path = argc > 1 ? argv[1] : "HELP.md";
    const std::string md = bgm::help::markdown();
    FILE* f = std::fopen(path, "wb");
    if (!f) { std::fprintf(stderr, "gen_help: cannot write %s\n", path); return 1; }
    const bool ok = std::fwrite(md.data(), 1, md.size(), f) == md.size();
    return (std::fclose(f) == 0 && ok) ? 0 : 1;
}
