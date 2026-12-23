// bgm_library.h -- what the "Pick music" menu asks the SD card: the albums (every folder with songs), the most played songs
// and the songs of one album. Folders are walked on demand and the album list is remembered for a few minutes, so reopening
// the menu is instant. All calls block until the answer is there; they never throw.
#pragma once

#include <string>
#include <vector>

#include "bgm_picker.h"

namespace bgm {
namespace musiclib {

struct Overview {
    std::vector<picker::Album> albums;   // every folder with songs, sorted by name
    std::vector<picker::Song> top;       // the most played songs (at most picker::kTopCount, each played at least once)
    bool albumsFromCache = false;
};

// `root` = the full path of the music folder (see musicRoot()). false + `error` (one short line) on failure.
bool loadOverview(const std::string& root, Overview& out, std::string& error);

// The songs of one album in track order.
bool loadAlbumSongs(const std::string& root, const std::string& albumId, const std::string& albumName, std::vector<picker::Song>& out, std::string& error);

// The menu closed: give the album list back, unless it is kept on purpose (see bgm_library.cpp).
void releaseCache();

// Forget what was remembered (the music folder changed).
void forgetCache();

} // namespace musiclib
} // namespace bgm
