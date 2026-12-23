// Tests for the plugin's decision logic (bgm_core): start choice, queue building, the saved session, now-playing, toast.
#include "../src/bgm_core.h"
#include "check.h"

#include <cstdio>
#include <fstream>
#include <sstream>

static std::vector<bgm::Track> tracks(int n) {
    std::vector<bgm::Track> v;
    for (int i = 0; i < n; i++) { bgm::Track t; t.id = "A/t" + std::to_string(i) + ".mp3"; t.name = "N" + std::to_string(i); t.artist = "Ar"; t.album = "Al"; t.durationMs = 1000 * (i + 1); v.push_back(t); }
    return v;
}

static void testChooseStart() {
    bgm::Settings s;                                                        // defaults: "Where I stopped", continue = on
    CHECK(bgm::chooseStart(s, false) == bgm::StartKind::AllMusic);          // nothing saved: a random mix
    CHECK(bgm::chooseStart(s, true) == bgm::StartKind::OwnSession);
    s.resumePreviousSession = false;                                        // "don't continue": the saved session is ignored
    CHECK(bgm::chooseStart(s, true) == bgm::StartKind::AllMusic);
    s.resumePreviousSession = true;
    s.source = bgm::Source::AllMusic;                                       // "all my music": never the saved session
    CHECK(bgm::chooseStart(s, true) == bgm::StartKind::AllMusic);
}

static void testQueue() {
    bgm::Settings s;
    auto q = bgm::buildQueue(tracks(5), 2, s, 7);
    CHECK(q != nullptr);
    CHECK_EQ(q->current().id, std::string("A/t2.mp3"));
    CHECK(q->next()); CHECK_EQ(q->current().id, std::string("A/t3.mp3"));
    s.repeat = 1;
    auto r = bgm::buildQueue(tracks(2), 1, s, 7);
    CHECK(r->repeat() == bgm::PlayQueue::Repeat::All);
    CHECK(r->next());                                                       // wraps
    s.shuffle = true; s.repeat = 0;
    auto sh = bgm::buildQueue(tracks(20), 5, s, 99);
    CHECK_EQ(sh->current().id, std::string("A/t5.mp3"));                    // shuffling keeps the current song first
    CHECK(sh->shuffled());
    CHECK(bgm::buildQueue({}, 0, s, 1) == nullptr);
    CHECK(bgm::buildQueue(tracks(3), 99, bgm::Settings(), 1)->current().id == "A/t0.mp3");   // a bad index starts at the first
    CHECK(bgm::buildQueue(tracks(3), -4, bgm::Settings(), 1)->current().id == "A/t0.mp3");
    std::vector<bgm::Track> withEmpty = tracks(3);
    withEmpty[1].id.clear();                                                // entries without an id are dropped
    CHECK_EQ(bgm::buildQueue(withEmpty, 0, bgm::Settings(), 1)->size(), 2u);
}

static void testSession() {
    const std::string p = "/tmp/sdbgm_session_test.json";
    std::remove(p.c_str());
    bgm::Session none;
    CHECK(!bgm::loadSession(p, none));                                      // no file
    bgm::Session s;
    s.tracks = tracks(4); s.index = 2; s.positionMs = 83000;
    CHECK(bgm::saveSession(p, s));
    bgm::Session back;
    CHECK(bgm::loadSession(p, back));
    CHECK_EQ(back.tracks.size(), 4u);
    CHECK_EQ(back.index, 2);
    CHECK_EQ(back.positionMs, (int64_t)83000);
    CHECK_EQ(back.tracks[3].id, std::string("A/t3.mp3"));
    CHECK_EQ(back.tracks[3].durationMs, (int64_t)4000);
    CHECK_EQ(back.tracks[1].artist, std::string("Ar"));
    // a bad index / position is cleaned up, damaged files are refused, nothing crashes
    { std::ofstream(p) << "{\"tracks\":[{\"id\":\"a.mp3\"},{\"id\":\"\"},{\"name\":\"x\"}],\"index\":9,\"positionMs\":-5}"; }
    CHECK(bgm::loadSession(p, back));
    CHECK_EQ(back.tracks.size(), 1u);                                        // only the entry with an id
    CHECK_EQ(back.index, 0);
    CHECK_EQ(back.positionMs, (int64_t)0);
    for (const char* bad : {"", "{", "[]", "null", "{\"tracks\":5}", "{\"tracks\":[]}", "\xff\xfe\x00junk"}) {
        { std::ofstream(p, std::ios::binary) << bad; }
        CHECK(!bgm::loadSession(p, back));
    }
    // a huge session is cut
    bgm::Session big;
    big.tracks = tracks(1000); big.index = 5;
    CHECK(bgm::saveSession(p, big));
    CHECK(bgm::loadSession(p, back));
    CHECK(back.tracks.size() <= 400);
    CHECK(!bgm::saveSession("/nonexistent-dir/x/y.json", s));
    std::remove(p.c_str());
}

static void testNowPlaying() {
    bgm::NowPlaying np;
    bgm::TrackInfo a; a.id = "a"; a.name = "A";
    bgm::TrackInfo b; b.id = "b"; b.name = "B"; b.startOffsetMs = 5000;
    bgm::TrackInfo out;
    np.trackQueued(0, a);
    CHECK(np.poll(0, out)); CHECK_EQ(out.id, std::string("a"));              // first track audible at once
    CHECK(!np.poll(10, out));
    np.trackQueued(480000, b);                                               // 10 s of A are buffered ahead
    CHECK(!np.poll(100000, out));                                            // B is fetched but not yet heard
    CHECK_EQ(np.positionMs(96000), 2000);
    CHECK(np.poll(480000, out)); CHECK_EQ(out.id, std::string("b"));         // announced when it is heard
    CHECK_EQ(np.positionMs(480000 + 48000), 5000 + 1000);                    // resume offset is added
    CHECK(!np.poll(999999, out));                                            // once per track
    // two very short tracks heard between polls: the latest is reported
    bgm::TrackInfo c; c.id = "c"; bgm::TrackInfo d; d.id = "d";
    np.trackQueued(1000000, c); np.trackQueued(1000100, d);
    CHECK(np.poll(1000200, out)); CHECK_EQ(out.id, std::string("d"));
    np.reset();
    CHECK(!np.hasCurrent()); CHECK_EQ(np.positionMs(5), 0);
}

static void testToast() {
    bgm::TrackInfo t; t.name = "Song"; t.artist = "Band";
    CHECK_EQ(bgm::toastText(t), std::string("Now playing: Song - Band"));
    t.artist.clear();
    CHECK_EQ(bgm::toastText(t), std::string("Now playing: Song"));
    t.name = "";
    CHECK_EQ(bgm::toastText(t), std::string("Now playing: Unknown"));
    t.name = "A\nB";
    CHECK_EQ(bgm::toastText(t), std::string("Now playing: A B"));
    t.name = std::string(200, 'x');
    CHECK(bgm::toastText(t).size() <= 60);
    CHECK(bgm::toastText(t).substr(bgm::toastText(t).size() - 3) == "...");
    // a multi-byte character straddling the cut is dropped whole, never split
    t.name = std::string(44, 'x') + "\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9\xC3\xA9";
    const std::string s = bgm::toastText(t, 60);
    bool valid = true;
    for (size_t i = 0; i < s.size(); i++) {
        unsigned char c = (unsigned char)s[i];
        if (c >= 0xC0) { if (i + 1 >= s.size() || ((unsigned char)s[i + 1] & 0xC0) != 0x80) valid = false; }
    }
    CHECK(valid);
}

// The saved session: a window around the audible song, taken without copying the queue.
static void testWindowSession() {
    using namespace bgm;
    std::vector<Track> list;
    for (int i = 0; i < 1000; i++) { Track t; t.id = "t" + std::to_string(i); list.push_back(t); }
    Settings st;
    auto q = buildQueue(list, 700, st, 1);
    Session s = windowSession(*q, "t698");
    CHECK(s.tracks.size() == kSessionKeep);
    CHECK(s.tracks[(size_t)s.index].id == "t698");
    s = windowSession(*buildQueue(list, 999, st, 1), "");
    CHECK(s.tracks[(size_t)s.index].id == "t999");
    list.resize(5);
    s = windowSession(*buildQueue(list, 3, st, 1), "");
    CHECK(s.tracks.size() == 5 && s.index == 3);
}

int main() {
    testWindowSession();
    testChooseStart(); testQueue(); testSession(); testNowPlaying(); testToast();
    return check::finish("test_core");
}
