// Host tests: the plugin's favourites (a file on the SD card, never sent to the server).
#include "../src/bgm_favorites.h"
#include "check.h"

#include <cstdio>

using namespace bgm;

static picker::Song song(const char* id, const char* name) {
    picker::Song s; s.id = id; s.name = name; s.artist = "Band"; s.album = "LP"; s.durationMs = 1234; s.playCount = 9; s.index = 3; return s;
}

int main() {
    const std::string path = "/tmp/bgm_fav_test.json";
    std::remove(path.c_str());
    {
        Favorites f(path);
        CHECK_EQ(f.count(), (size_t)0);                                   // no file: no favourites
        CHECK(f.list().empty());
        const uint32_t v0 = f.version();
        CHECK(f.toggle(song("a", "Alpha")));                              // added
        CHECK(f.version() != v0);
        CHECK(f.contains("a"));
        CHECK(f.toggle(song("b", "Beta")));
        CHECK(f.toggle(song("c", "Gamma")));
        CHECK(f.add(song("a", "Alpha")));                                 // already there: no duplicate
        CHECK_EQ(f.count(), (size_t)3);
        auto l = f.list();
        CHECK_STR(l[0].id, "c");                                          // newest first
        CHECK_STR(l[2].id, "a");
        CHECK_EQ(l[0].playCount, 0);                                      // the picker's extras are not stored
        CHECK(!f.toggle(song("b", "Beta")));                              // toggled off
        CHECK(!f.contains("b"));
        CHECK_EQ(f.count(), (size_t)2);
        CHECK(!f.remove("zzz"));                                          // not a favourite
        CHECK(!f.add(song("", "no id")));                                 // ignored
    }
    {
        Favorites f(path);                                                // a new object reads what was saved
        CHECK_EQ(f.count(), (size_t)2);
        const auto l = f.list();
        CHECK_STR(l[0].id, "c");
        CHECK_STR(l[0].name, "Gamma");
        CHECK_STR(l[0].artist, "Band");
        CHECK_STR(l[0].album, "LP");
        CHECK_EQ(l[0].durationMs, (int64_t)1234);
    }
    {   // a damaged file: starts empty, and the next change repairs it
        FILE* fp = std::fopen(path.c_str(), "wb"); std::fputs("{ not json", fp); std::fclose(fp);
        Favorites f(path);
        CHECK_EQ(f.count(), (size_t)0);
        CHECK(f.add(song("x", "X")));
        Favorites g(path);
        CHECK_EQ(g.count(), (size_t)1);
    }
    {   // the limit: the oldest makes room
        std::remove(path.c_str());
        Favorites f(path);
        for (size_t i = 0; i < Favorites::kMax + 5; i++) f.add(song(std::to_string(i).c_str(), "S"));
        CHECK_EQ(f.count(), Favorites::kMax);
        CHECK(!f.contains("0"));
        CHECK(f.contains(std::to_string(Favorites::kMax + 4)));
    }
    std::remove(path.c_str());
    return check::finish("test_favorites");
}
