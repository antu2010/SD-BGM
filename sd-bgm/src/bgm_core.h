// bgm_core.h -- the plugin's decision logic, free of wut so it can be tested on a PC:
//   * where a session starts from (where the last one stopped, or all the music);
//   * building the play queue from a list of songs (order, shuffle and repeat come from PlayQueue);
//   * "the song actually changed" detection, so a toast appears when the new track is HEARD, not when it was put into the
//     audio buffer a second earlier;
//   * toast text.
#pragma once

#include <cstdint>
#include <deque>
#include <memory>
#include <string>
#include <vector>

#include "bgm_config.h"
#include "bgm_queue.h"
#include "bgm_track.h"

namespace bgm {

// ---- the saved session (sdbgm_state.json): what was queued and where it stopped ----
struct Session {
    std::vector<Track> tracks;        // in play order
    int index = 0;                    // the song that was playing
    int64_t positionMs = 0;           // how far into it
};
bool loadSession(const std::string& path, Session& out);
bool saveSession(const std::string& path, const Session& s);   // written to a temporary file and renamed: never half a file

// The part of the queue that gets saved: at most `keep` songs around the one being read, without copying the rest.
// `audibleId` (may be empty) is the song that is heard, at most a few places behind; it becomes `index`.
constexpr size_t kSessionKeep = 300;
Session windowSession(const PlayQueue& q, const std::string& audibleId, size_t keep = kSessionKeep);

// ---- where does this session start? ----
enum class StartKind { None, OwnSession, AllMusic };
// The saved session is used when the setting asks for it ("Where I stopped") and "Continue where I left off" is on and a
// usable session exists; otherwise the plugin starts with a random mix of all the music.
StartKind chooseStart(const Settings& settings, bool haveOwnSession);

// Builds the queue for a list of songs in play order starting at `index`; `settings.shuffle` shuffles from the current song
// on, `settings.repeat` applies. Returns nullptr when the list is empty.
std::unique_ptr<PlayQueue> buildQueue(std::vector<Track> tracks, int index, const Settings& settings, uint32_t seed);

// ---- "now playing" bookkeeping ----
struct TrackInfo {
    std::string id, name, artist, album;
    int64_t durationMs = 0;
    int64_t startOffsetMs = 0;   // the track was started this far into the song (resume / seek)
};

class NowPlaying {
public:
    // The first sample of `t` was just handed to the audio module as sample number `submittedFrames` overall.
    void trackQueued(uint64_t submittedFrames, const TrackInfo& t);
    // `playedFrames` = how many frames the audio module has played so far. Returns true (and the track) once per
    // track, when the first sample of a newly queued track has been played.
    bool poll(uint64_t playedFrames, TrackInfo& nowAudible);
    // Milliseconds into the current (audible) track; 0 if none yet.
    int64_t positionMs(uint64_t playedFrames) const;
    bool hasCurrent() const { return haveCurrent_; }
    const TrackInfo& current() const { return current_; }
    void reset();

private:
    struct Pending { uint64_t at; TrackInfo track; };
    std::deque<Pending> pending_;
    TrackInfo current_;
    uint64_t currentStart_ = 0;
    bool haveCurrent_ = false;
};

// "Now playing: Title - Artist", cut to at most `maxBytes` bytes on a UTF-8 character boundary.
std::string toastText(const TrackInfo& t, size_t maxBytes = 60);

} // namespace bgm
