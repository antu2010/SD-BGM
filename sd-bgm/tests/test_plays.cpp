// Tests for the play counts ("most played"): counting, the 30-second rule, the saved file, limits.
#include "../src/bgm_plays.h"
#include "check.h"

#include <cstdio>
#include <fstream>

using namespace bgm;

static Track track(const std::string& id, const std::string& name = "N") {
    Track t; t.id = id; t.name = name; t.artist = "Ar"; t.album = "Al"; t.durationMs = 200000; return t;
}

int main() {
    const std::string path = "/tmp/sdbgm_plays_test.json";
    std::remove(path.c_str());
    // when does a song count?
    CHECK(!Plays::counts(29999, 200000));
    CHECK(Plays::counts(30000, 200000));
    CHECK(Plays::counts(30000, 0));                  // length unknown: 30 s
    CHECK(!Plays::counts(10000, 30000));             // a 30 s song: half = 15 s
    CHECK(Plays::counts(15000, 30000));
    CHECK(Plays::counts(5000, 10000));
    CHECK(!Plays::counts(0, 10000));
    {
        Plays p(path);
        CHECK(p.top(3).empty());                     // nothing yet
        CHECK_EQ(p.count("a"), 0);
        p.record(track("a", "Alpha")); p.record(track("b", "Beta")); p.record(track("a", "Alpha")); p.record(track("a", "Alpha"));
        p.record(track("c", "Gamma")); p.record(track("b", "Beta"));
        CHECK_EQ(p.count("a"), 3); CHECK_EQ(p.count("b"), 2); CHECK_EQ(p.count("c"), 1);
        const auto top = p.top(2);
        CHECK_EQ(top.size(), 2u);
        CHECK_STR(top[0].id, "a"); CHECK_EQ(top[0].playCount, 3);
        CHECK_STR(top[1].id, "b");
        CHECK_STR(top[0].name, "Alpha"); CHECK_STR(top[0].artist, "Ar"); CHECK_EQ(top[0].durationMs, (int64_t)200000);
        CHECK_EQ(p.top(10).size(), 3u);
        p.record(track(""));                         // no id: ignored
        CHECK_EQ(p.top(10).size(), 3u);
    }
    {   // the next start of the plugin remembers
        Plays p(path);
        CHECK_EQ(p.count("a"), 3);
        CHECK_STR(p.top(1)[0].id, "a");
        p.record(track("c")); p.record(track("c")); p.record(track("c"));       // c overtakes a
        CHECK_STR(p.top(1)[0].id, "c");
    }
    {   // a damaged file: starts from nothing and repairs itself
        { std::ofstream(path) << "{ not json"; }
        Plays p(path);
        CHECK(p.top(3).empty());
        p.record(track("x"));
        Plays q(path);
        CHECK_EQ(q.count("x"), 1);
    }
    {   // a file with odd entries
        { std::ofstream(path) << "{\"plays\":[{\"id\":\"ok\",\"count\":2},{\"id\":\"\",\"count\":5},{\"id\":\"zero\",\"count\":0},{\"id\":\"nocount\"},7]}"; }
        Plays p(path);
        CHECK_EQ(p.top(10).size(), 1u);
        CHECK_EQ(p.count("ok"), 2);
    }
    {   // the limit: the least played makes room
        std::remove(path.c_str());
        Plays p(path);
        for (size_t i = 0; i < Plays::kMax; i++) { p.record(track("s" + std::to_string(i))); }
        p.record(track("s0"));                       // s0 has 2 plays, every other 1
        p.record(track("new"));                      // full: a once-played song goes
        CHECK_EQ(p.count("new"), 1);
        CHECK_EQ(p.count("s0"), 2);                  // the most played is never the one dropped
        CHECK_EQ(p.top(1000).size(), Plays::kMax);
    }
    std::remove(path.c_str());
    return check::finish("test_plays");
}
