// bgm_library.cpp -- see bgm_library.h.
#include "bgm_library.h"

#include <chrono>

#include "bgm_log.h"
#include "bgm_plays.h"
#include "bgm_scan.h"

namespace bgm {
namespace musiclib {

namespace {

using Clock = std::chrono::steady_clock;
constexpr auto kCacheLife = std::chrono::minutes(5);

struct Cache {
    std::string root;
    std::vector<picker::Album> albums;
    Clock::time_point at;
    bool valid = false;
};
Cache g_cache;

// Keep the album list after the menu closes (5 minutes)? Reopening is then instant, but the list stays in the plugin's
// memory during the game. Off: the memory goes back, and the SD card is walked again at the next opening.
constexpr bool kKeepAlbumsBetweenOpenings = false;

picker::Song toSong(const Track& t) {
    picker::Song s;
    s.id = t.id; s.name = t.name; s.artist = t.artist; s.album = t.album; s.durationMs = t.durationMs;
    const size_t slash = t.id.find_last_of('/');
    s.index = scan::parseTrackName(slash == std::string::npos ? t.id : t.id.substr(slash + 1)).index;
    return s;
}

} // namespace

void forgetCache() { g_cache = Cache(); }
void releaseCache() { if (!kKeepAlbumsBetweenOpenings) forgetCache(); }

bool loadOverview(const std::string& root, Overview& out, std::string& error) {
    out = Overview();
    const bool cacheOk = g_cache.valid && g_cache.root == root && (Clock::now() - g_cache.at) < kCacheLife;
    if (cacheOk) {
        out.albums = g_cache.albums;
        out.albumsFromCache = true;
    } else {
        std::vector<scan::AlbumInfo> found;
        std::string err;
        if (!scan::listAlbums(root, found, err)) { error = "Can't open the music folder (" + err + ")"; BGM_LOG("picker: %s: %s", root.c_str(), err.c_str()); return false; }
        for (const scan::AlbumInfo& a : found) {
            picker::Album al;
            al.id = a.id; al.name = a.name; al.artist = a.artist;
            out.albums.push_back(std::move(al));
        }
        if (kKeepAlbumsBetweenOpenings) { g_cache.root = root; g_cache.albums = out.albums; g_cache.at = Clock::now(); g_cache.valid = true; }
    }
    out.top = Plays::instance().top(picker::kTopCount);
    BGM_LOG("picker: %u albums (%s), %u most played", (unsigned)out.albums.size(), out.albumsFromCache ? "cached" : "scanned", (unsigned)out.top.size());
    if (out.albums.empty()) { error = "No songs found (MP3, FLAC, WAV, OGG)"; return false; }
    return true;
}

bool loadAlbumSongs(const std::string& root, const std::string& albumId, const std::string&, std::vector<picker::Song>& out, std::string& error) {
    out.clear();
    std::vector<Track> tracks;
    std::string err;
    if (!scan::listFolder(root, albumId, tracks, err)) { error = "Can't open the album folder"; return false; }
    for (const Track& t : tracks) out.push_back(toSong(t));
    if (out.empty()) { error = "This album has no songs"; return false; }
    return true;
}

} // namespace musiclib
} // namespace bgm
