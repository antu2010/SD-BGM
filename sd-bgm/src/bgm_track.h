// bgm_track.h -- one song on the SD card, as the player, the queue, the favorites and the menus all see it.
#pragma once

#include <cstdint>
#include <string>

namespace bgm {

struct Track {
    std::string id;           // the file, relative to the music folder, with "/" (e.g. "Band/Album/01 - Song.mp3"): the same on every run
    std::string name;         // title (from the file name)
    std::string artist;       // from the folders (Band/Album/song -> "Band"); may be empty
    std::string album;        // the folder the song is in
    int64_t durationMs = 0;   // 0 = not known (it is only known once the file was opened)
};

} // namespace bgm
