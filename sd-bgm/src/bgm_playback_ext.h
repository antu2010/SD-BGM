// bgm_playback_ext.h -- the pure logic of seeking, the "added songs" queue, the "up next" list and the sleep timer
// (no wut: tested on a PC by tests/test_playback_ext.cpp). The player (bgm_player.cpp) and the menu use it.
#pragma once

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "bgm_picker.h"
#include "bgm_track.h"

namespace bgm {
namespace playback {

// ---- seeking ----

struct SeekResult {
    enum Kind { Seek, NextTrack } kind = Seek;
    int64_t ms = 0;                      // where to start (Seek)
};

// `deltaMs` from the current position. Before the start: 0. Within 2 s of the end (or beyond): going forward means the next
// song; going backward stays inside the song.
inline SeekResult seekTarget(int64_t positionMs, int64_t durationMs, int64_t deltaMs) {
    SeekResult r;
    int64_t t = positionMs + deltaMs;
    if (t < 0) t = 0;
    if (durationMs > 0 && t >= durationMs - 2000) {
        if (deltaMs > 0) { r.kind = SeekResult::NextTrack; return r; }
        t = durationMs - 2000 > 0 ? durationMs - 2000 : 0;
    }
    r.ms = t;
    return r;
}

// ---- the songs added with "play next" / "add to queue" ----
// They play after the song that is playing now, before the rest of the album / list it came from.

class UserQueue {
public:
    static constexpr size_t kMax = 200;

    // "Play next": these come first (in the order given), before what was added earlier.
    void playNext(const std::vector<Track>& items) {
        for (size_t i = items.size(); i > 0; i--) q_.push_front(items[i - 1]);
        trim();
    }
    // "Add to queue": these come last.
    void addToEnd(const std::vector<Track>& items) {
        for (const Track& it : items) q_.push_back(it);
        trim();
    }
    bool popFront(Track& out) {
        if (q_.empty()) return false;
        out = std::move(q_.front());
        q_.pop_front();
        return true;
    }
    void clear() { q_.clear(); }
    bool empty() const { return q_.empty(); }
    size_t size() const { return q_.size(); }
    const std::deque<Track>& items() const { return q_; }

private:
    void trim() { while (q_.size() > kMax) q_.pop_back(); }
    std::deque<Track> q_;
};

// "Song - Artist" lines of what comes next: first the added songs, then the rest of the play order after the current
// position. `base(i)` is the song at place i of the play order (the queue is never copied), `baseOrder` the same as a list, and `baseCurrent` the place of the song that is (or just was) playing.
template <class Base>
std::vector<std::string> upNext(const UserQueue& added, size_t baseSize, const Base& base, size_t baseCurrent, size_t n, size_t maxBytes = 60) {
    std::vector<std::string> out;
    for (const Track& it : added.items()) {
        if (out.size() >= n) return out;
        out.push_back(picker::clip(picker::joinTitle(it.name, it.artist), maxBytes));
    }
    for (size_t i = baseCurrent + 1; i < baseSize && out.size() < n; i++)
        out.push_back(picker::clip(picker::joinTitle(base(i).name, base(i).artist), maxBytes));
    return out;
}
inline std::vector<std::string> upNext(const UserQueue& added, const std::vector<Track>& baseOrder, size_t baseCurrent, size_t n, size_t maxBytes = 60) {
    return upNext(added, baseOrder.size(), [&](size_t i) -> const Track& { return baseOrder[i]; }, baseCurrent, n, maxBytes);
}

// ---- the sleep timer ----

enum class SleepMode { Off = 0, Minutes = 1, EndOfSong = 2, EndOfAlbum = 3 };

constexpr int kSleepMinutes[] = {15, 30, 45, 60, 90, 120};
constexpr int kSleepMinuteCount = (int)(sizeof(kSleepMinutes) / sizeof(kSleepMinutes[0]));
constexpr int kSleepChoiceCount = 1 + kSleepMinuteCount + 2;      // off, the minutes, end of song, end of album

struct SleepChoice { SleepMode mode = SleepMode::Off; int minutes = 0; };

// The choices in the order the menu steps through them.
inline SleepChoice sleepChoice(int index) {
    SleepChoice c;
    if (index <= 0) return c;
    if (index <= kSleepMinuteCount) { c.mode = SleepMode::Minutes; c.minutes = kSleepMinutes[index - 1]; return c; }
    c.mode = index == kSleepMinuteCount + 1 ? SleepMode::EndOfSong : SleepMode::EndOfAlbum;
    return c;
}
inline int sleepChoiceIndex(SleepMode mode, int minutes) {
    if (mode == SleepMode::Minutes) {
        for (int i = 0; i < kSleepMinuteCount; i++) if (kSleepMinutes[i] == minutes) return i + 1;
        return 0;
    }
    if (mode == SleepMode::EndOfSong) return kSleepMinuteCount + 1;
    if (mode == SleepMode::EndOfAlbum) return kSleepMinuteCount + 2;
    return 0;
}

// "Off", "30 min (24 min left)", "End of song", "End of album"
inline std::string sleepLabel(SleepMode mode, int minutes, int64_t remainingMs) {
    switch (mode) {
        case SleepMode::Minutes: {
            const int64_t left = remainingMs < 0 ? 0 : (remainingMs + 59999) / 60000;     // rounded up: never "0 min left" while it runs
            return std::to_string(minutes) + " min (" + std::to_string((long long)left) + " min left)";
        }
        case SleepMode::EndOfSong: return "End of song";
        case SleepMode::EndOfAlbum: return "End of album";
        default: return "Off";
    }
}

struct SleepTimer {
    SleepMode mode = SleepMode::Off;
    int minutes = 0;
    int64_t deadlineMs = 0;               // on the caller's clock

    void set(SleepMode m, int mins, int64_t nowMs) {
        mode = m; minutes = mins;
        deadlineMs = m == SleepMode::Minutes ? nowMs + (int64_t)mins * 60000 : 0;
    }
    void clear() { mode = SleepMode::Off; minutes = 0; deadlineMs = 0; }
    bool expired(int64_t nowMs) const { return mode == SleepMode::Minutes && nowMs >= deadlineMs; }
    int64_t remainingMs(int64_t nowMs) const { return mode == SleepMode::Minutes ? (deadlineMs > nowMs ? deadlineMs - nowMs : 0) : 0; }

    // A song ended by itself: should the music pause now (instead of going on)? `nextAlbum` is the album of what would
    // play next, `nothingNext` is true when the queue is over.
    bool pauseAfterSong(const std::string& finishedAlbum, const std::string& nextAlbum, bool nothingNext) const {
        if (mode == SleepMode::EndOfSong) return true;
        if (mode == SleepMode::EndOfAlbum) return nothingNext || nextAlbum != finishedAlbum;
        return false;
    }
};

} // namespace playback
} // namespace bgm
