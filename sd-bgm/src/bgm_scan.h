// bgm_scan.h -- finds the songs on the SD card: the music folder is walked, every MP3 / FLAC / WAV / OGG becomes a Track.
// Layout it understands (anything works, this is only used to fill in artist and album):
//     music/Artist/Album/01 - Song.mp3     -> artist "Artist", album "Album", title "Song"
//     music/Album/Song.flac                -> album "Album"
//     music/Song.ogg                       -> album "(music folder)"
// The walk keeps no list of all songs in memory (an SD card can hold tens of thousands): it only reports folders and files
// as it goes. Tested on a PC by tests/test_scan.cpp.
#pragma once

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "bgm_track.h"

namespace bgm {
namespace scan {

constexpr int kMaxDepth = 8;                 // folders below the music folder
constexpr size_t kMaxDirs = 6000;            // folders visited
constexpr size_t kMaxFiles = 60000;          // song files counted

// "01 - Song.mp3" -> index 1, title "Song". Handles "01. x", "01_x", "01 x", "1-02 x" (disc-track), "Song.mp3" (no number).
struct NameParts { int index = -1; std::string title; };
NameParts parseTrackName(const std::string& fileName);

// Case-insensitive, and numbers inside names count by value ("Track 2" before "Track 10").
bool naturalLess(const std::string& a, const std::string& b);

// Builds the Track for a song file `fileName` that lies in the folder `relDir` ("" = the music folder itself).
Track makeTrack(const std::string& relDir, const std::string& fileName);
// The album name and artist a folder stands for.
std::string albumNameOf(const std::string& relDir);
std::string artistOf(const std::string& relDir);

// Walks `root` (a full path like "fs:/vol/external01/music"). `onFolder` is called for every folder that holds songs, with the
// folder relative to `root` ("" for the root) and its song files in natural order; return false to stop the walk.
// Returns false if `root` cannot be opened (then `error` says why).
using FolderFn = std::function<bool(const std::string& relDir, const std::vector<std::string>& songFiles)>;
bool walk(const std::string& root, const FolderFn& onFolder, std::string& error);

// The songs of ONE folder (not its sub-folders), in natural order.
bool listFolder(const std::string& root, const std::string& relDir, std::vector<Track>& out, std::string& error);

struct AlbumInfo { std::string id, name, artist; size_t songs = 0; };
// Every folder with songs, sorted by album name (then artist).
bool listAlbums(const std::string& root, std::vector<AlbumInfo>& out, std::string& error);

// `count` songs picked at random from everywhere (reservoir sampling: the whole library is never held in memory).
bool sampleTracks(const std::string& root, size_t count, uint32_t seed, std::vector<Track>& out, std::string& error);

} // namespace scan
} // namespace bgm
