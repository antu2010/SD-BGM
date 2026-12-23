// bgm_plays.h -- how often each song was played, kept on the SD card (sdbgm_plays.json) so that "Top 1 - 3" can show your most
// played songs. A song counts as played once 30 seconds of it (or half of a shorter song) have been heard.
#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

#include "bgm_picker.h"
#include "bgm_track.h"

namespace bgm {

class Plays {
public:
    static constexpr size_t kMax = 1000;              // songs remembered; when it is full the least played one makes room

    explicit Plays(std::string path = std::string()); // empty path: the plugin's file on the SD card
    static Plays& instance();

    void record(const Track& t);                      // one more play; saved at once
    int count(const std::string& id) const;
    std::vector<picker::Song> top(size_t n) const;    // most played first, ties by title; only songs played at least once

    // When has a song been heard enough to count? (pure, tested)
    static bool counts(int64_t heardMs, int64_t durationMs) {
        const int64_t need = (durationMs > 0 && durationMs < 60000) ? durationMs / 2 : 30000;
        return heardMs >= need;
    }

private:
    void ensureLoaded() const;
    bool save() const;
    mutable std::mutex mu_;
    mutable bool loaded_ = false;
    mutable std::vector<picker::Song> items_;
    std::string path_;
};

} // namespace bgm
