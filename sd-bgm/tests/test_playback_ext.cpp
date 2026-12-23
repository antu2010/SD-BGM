// Host tests: seeking, the added-songs queue, the up-next list, the sleep timer.
#include "../src/bgm_playback_ext.h"
#include "check.h"

using namespace bgm;
using namespace bgm::playback;

static Track item(const char* id, const char* name, const char* artist = "", const char* album = "") {
    Track i; i.id = id; i.name = name; i.artist = artist; i.album = album; return i;
}

static void testSeek() {
    SeekResult r = seekTarget(60000, 200000, 10000);
    CHECK(r.kind == SeekResult::Seek); CHECK_EQ(r.ms, (int64_t)70000);
    r = seekTarget(60000, 200000, -10000);
    CHECK(r.kind == SeekResult::Seek); CHECK_EQ(r.ms, (int64_t)50000);
    r = seekTarget(5000, 200000, -10000);                         // before the start: the start
    CHECK(r.kind == SeekResult::Seek); CHECK_EQ(r.ms, (int64_t)0);
    r = seekTarget(195000, 200000, 10000);                        // past the end: the next song
    CHECK(r.kind == SeekResult::NextTrack);
    r = seekTarget(188000, 200000, 10000);                        // lands in the last 2 s: the next song too
    CHECK(r.kind == SeekResult::NextTrack);
    r = seekTarget(150000, 200000, 40000);                        // lands at 190 s: still inside
    CHECK(r.kind == SeekResult::Seek); CHECK_EQ(r.ms, (int64_t)190000);
    r = seekTarget(60000, 0, 10000);                              // unknown length: just seek
    CHECK(r.kind == SeekResult::Seek); CHECK_EQ(r.ms, (int64_t)70000);
    r = seekTarget(199000, 200000, -1000);                        // going back never turns into "next"
    CHECK(r.kind == SeekResult::Seek); CHECK(r.ms <= 198000);
    r = seekTarget(1000, 1500, -5000);                            // a tiny song
    CHECK(r.kind == SeekResult::Seek); CHECK_EQ(r.ms, (int64_t)0);
}

static void testUserQueue() {
    UserQueue q;
    CHECK(q.empty());
    q.addToEnd({item("a", "A"), item("b", "B")});
    q.addToEnd({item("c", "C")});
    q.playNext({item("x", "X"), item("y", "Y")});                 // before everything, in the order given
    std::string order;
    Track it;
    while (q.popFront(it)) order += it.id;
    CHECK_STR(order, "xyabc");
    CHECK(!q.popFront(it));
    q.playNext({item("1", "1")});
    q.playNext({item("2", "2")});                                 // the newest "play next" is first
    q.popFront(it); CHECK_STR(it.id, "2");
    q.clear(); CHECK(q.empty());
    std::vector<Track> many;
    for (int i = 0; i < 300; i++) many.push_back(item(std::to_string(i).c_str(), "S"));
    q.addToEnd(many);
    CHECK_EQ(q.size(), UserQueue::kMax);                          // capped
    q.popFront(it); CHECK_STR(it.id, "0");
}

static void testUpNext() {
    UserQueue q;
    std::vector<Track> base = {item("1", "One", "A"), item("2", "Two", "A"), item("3", "Three", "B"), item("4", "Four", "B")};
    auto n = upNext(q, base, 0, 6);
    CHECK_EQ(n.size(), (size_t)3);
    CHECK_STR(n[0], "Two - A");
    CHECK_STR(n[2], "Four - B");
    q.addToEnd({item("p", "Added", "Z")});
    n = upNext(q, base, 1, 6);                                    // the added song first, then what follows song #2
    CHECK_STR(n[0], "Added - Z");
    CHECK_STR(n[1], "Three - B");
    CHECK_EQ(n.size(), (size_t)3);
    CHECK_EQ(upNext(q, base, 0, 2).size(), (size_t)2);            // limited
    CHECK_EQ(upNext(UserQueue(), base, 3, 6).size(), (size_t)0);  // at the last song: nothing follows
    CHECK_EQ(upNext(UserQueue(), {}, 0, 6).size(), (size_t)0);    // no queue at all
    CHECK(upNext(q, {item("1", std::string(200, 'x').c_str())}, 0, 6, 20)[0].size() <= 20);
}

static void testSleepChoices() {
    CHECK(sleepChoice(0).mode == SleepMode::Off);
    CHECK(sleepChoice(1).mode == SleepMode::Minutes); CHECK_EQ(sleepChoice(1).minutes, 15);
    CHECK_EQ(sleepChoice(kSleepMinuteCount).minutes, 120);
    CHECK(sleepChoice(kSleepMinuteCount + 1).mode == SleepMode::EndOfSong);
    CHECK(sleepChoice(kSleepMinuteCount + 2).mode == SleepMode::EndOfAlbum);
    for (int i = 0; i < kSleepChoiceCount; i++) {                 // index -> choice -> index
        const SleepChoice c = sleepChoice(i);
        CHECK_EQ(sleepChoiceIndex(c.mode, c.minutes), i);
    }
    CHECK_EQ(sleepChoiceIndex(SleepMode::Minutes, 7), 0);         // an unknown number of minutes: off
    // stepping through them with wrap-around
    CHECK_EQ(picker::stepIndex(kSleepChoiceCount - 1, 1, kSleepChoiceCount), 0);
    CHECK_STR(sleepLabel(SleepMode::Off, 0, 0), "Off");
    CHECK_STR(sleepLabel(SleepMode::EndOfSong, 0, 0), "End of song");
    CHECK_STR(sleepLabel(SleepMode::EndOfAlbum, 0, 0), "End of album");
    CHECK_STR(sleepLabel(SleepMode::Minutes, 30, 24 * 60000), "30 min (24 min left)");
    CHECK_STR(sleepLabel(SleepMode::Minutes, 30, 1000), "30 min (1 min left)");     // rounded up
    CHECK_STR(sleepLabel(SleepMode::Minutes, 30, 0), "30 min (0 min left)");
}

static void testSleepTimer() {
    SleepTimer t;
    CHECK(!t.expired(1000000));
    t.set(SleepMode::Minutes, 30, 1000);
    CHECK(!t.expired(1000 + 29 * 60000));
    CHECK(t.expired(1000 + 30 * 60000));
    CHECK_EQ(t.remainingMs(1000 + 10 * 60000), (int64_t)20 * 60000);
    CHECK_EQ(t.remainingMs(1000 + 99 * 60000), (int64_t)0);
    CHECK(!t.pauseAfterSong("A", "A", false));                    // a timer does not wait for a song to end
    t.clear();
    CHECK(!t.expired(99999999));
    t.set(SleepMode::EndOfSong, 0, 0);
    CHECK(!t.expired(99999999));
    CHECK(t.pauseAfterSong("A", "A", false));
    t.set(SleepMode::EndOfAlbum, 0, 0);
    CHECK(!t.pauseAfterSong("A", "A", false));                    // the album goes on
    CHECK(t.pauseAfterSong("A", "B", false));                     // the next song is from another album
    CHECK(t.pauseAfterSong("A", "A", true));                      // nothing is left
    CHECK(!t.expired(99999999));
}

int main() {
    testSeek(); testUserQueue(); testUpNext(); testSleepChoices(); testSleepTimer();
    return check::finish("test_playback_ext");
}
