// Tests for the music folder scan: file name parsing, natural sorting, albums, artists, limits, random sampling.
#include "../src/bgm_scan.h"
#include "check.h"

#include <cstdio>
#include <cstdlib>
#include <set>
#include <sys/stat.h>

using namespace bgm;
using namespace bgm::scan;

static const std::string R = "/tmp/sdbgm_scan_test";

static void touch(const std::string& rel) {
    const std::string full = R + "/" + rel;
    for (size_t i = R.size() + 1; i < full.size(); i++) if (full[i] == '/') mkdir(full.substr(0, i).c_str(), 0777);
    if (FILE* f = std::fopen(full.c_str(), "wb")) { std::fputs("x", f); std::fclose(f); }
}

static void testNames() {
    CHECK_STR(parseTrackName("01 - Song.mp3").title, "Song");   CHECK_EQ(parseTrackName("01 - Song.mp3").index, 1);
    CHECK_STR(parseTrackName("02. Another One.flac").title, "Another One"); CHECK_EQ(parseTrackName("02. Another One.flac").index, 2);
    CHECK_STR(parseTrackName("03_Under_Score.ogg").title, "Under Score");   CHECK_EQ(parseTrackName("03_Under_Score.ogg").index, 3);
    CHECK_STR(parseTrackName("04 Song Four.wav").title, "Song Four");       CHECK_EQ(parseTrackName("04 Song Four.wav").index, 4);
    CHECK_STR(parseTrackName("1-07 Disc Two.mp3").title, "Disc Two");       CHECK_EQ(parseTrackName("1-07 Disc Two.mp3").index, 7);
    CHECK_STR(parseTrackName("Song.mp3").title, "Song");                    CHECK_EQ(parseTrackName("Song.mp3").index, -1);
    CHECK_STR(parseTrackName("99 Luftballons.mp3").title, "Luftballons");   // a number then a space: a track number
    CHECK_STR(parseTrackName("1979.mp3").title, "1979");                    // only a number: that IS the title
    CHECK_EQ(parseTrackName("1979.mp3").index, -1);
    CHECK_STR(parseTrackName("2 Unlimited - No Limit.mp3").title, "Unlimited - No Limit");
    CHECK_STR(parseTrackName("12345 Song.mp3").title, "12345 Song");        // too many digits for a track number
    CHECK_STR(parseTrackName("  spaced  .mp3").title, "spaced");
    CHECK_STR(parseTrackName(".mp3").title, ".mp3");                        // never an empty title
    CHECK_STR(parseTrackName("No Extension").title, "No Extension");
    CHECK_STR(parseTrackName("Dotted.Name.With.Dots.mp3").title, "Dotted.Name.With.Dots");
}

static void testSorting() {
    CHECK(naturalLess("Track 2", "Track 10"));
    CHECK(!naturalLess("Track 10", "Track 2"));
    CHECK(naturalLess("a", "B"));                                           // case-insensitive
    CHECK(naturalLess("01", "2"));                                          // leading zeros ignored
    CHECK(naturalLess("abc", "abcd"));
    CHECK(!naturalLess("same", "same"));
    CHECK(naturalLess("File 007", "File 8"));
    std::vector<std::string> v = {"10 x.mp3", "2 x.mp3", "1 x.mp3", "Alpha.mp3", "alpha b.mp3"};
    std::sort(v.begin(), v.end(), naturalLess);
    CHECK_STR(v[0], "1 x.mp3"); CHECK_STR(v[1], "2 x.mp3"); CHECK_STR(v[2], "10 x.mp3");
    // a consistent order: never both a<b and b<a
    for (const auto& a : v) for (const auto& b : v) CHECK(!(naturalLess(a, b) && naturalLess(b, a)));
}

static void testPaths() {
    CHECK_STR(albumNameOf(""), "(music folder)");
    CHECK_STR(albumNameOf("Band/LP"), "LP");
    CHECK_STR(artistOf("Band/LP"), "Band");
    CHECK_STR(artistOf("LP"), "");
    CHECK_STR(artistOf("Genre/Band/LP"), "Band");
    CHECK_STR(artistOf(""), "");
    const Track t = makeTrack("Band/LP", "01 - Hello.mp3");
    CHECK_STR(t.id, "Band/LP/01 - Hello.mp3"); CHECK_STR(t.name, "Hello"); CHECK_STR(t.album, "LP"); CHECK_STR(t.artist, "Band");
    CHECK_STR(makeTrack("", "Loose.ogg").id, "Loose.ogg");
}

static void testWalk() {
    std::system(("rm -rf " + R).c_str());
    mkdir(R.c_str(), 0777);
    touch("Loose.mp3");
    touch("Band One/Album B/10 - Ten.mp3"); touch("Band One/Album B/2 - Two.mp3"); touch("Band One/Album B/1 - One.FLAC");
    touch("Band One/Album B/cover.jpg"); touch("Band One/Album B/notes.txt"); touch("Band One/Album B/song.m4a");
    touch("Band One/Album A/x.wav");
    touch("Solo Album/s.ogg");
    touch(".hidden/h.mp3");                                                  // hidden folders are skipped
    touch("Empty Folder/readme.txt");                                        // no songs: not an album
    touch("Deep/a/b/c/d/e/f/g/ok.mp3"); touch("Deep/a/b/c/d/e/f/g/h/too-deep.mp3");   // 8 levels down is found, 9 is not

    std::vector<AlbumInfo> albums;
    std::string err;
    CHECK(listAlbums(R, albums, err));
    std::vector<std::string> names;
    for (const auto& a : albums) names.push_back(a.name);
    CHECK_EQ(albums.size(), 5u);                                             // (music folder), Album A, Album B, g, Solo Album
    CHECK_STR(names[0], "(music folder)");                                   // sorted by name: "(" first
    CHECK_STR(names[1], "Album A"); CHECK_STR(names[2], "Album B"); CHECK_STR(names[3], "g"); CHECK_STR(names[4], "Solo Album");
    CHECK_STR(albums[2].artist, "Band One"); CHECK_EQ(albums[2].songs, 3u);   // jpg, txt and m4a are not songs
    CHECK_STR(albums[2].id, "Band One/Album B");
    CHECK_STR(albums[4].artist, "");

    std::vector<Track> tracks;
    CHECK(listFolder(R, "Band One/Album B", tracks, err));
    CHECK_EQ(tracks.size(), 3u);
    CHECK_STR(tracks[0].name, "One"); CHECK_STR(tracks[1].name, "Two"); CHECK_STR(tracks[2].name, "Ten");   // natural order, not 1, 10, 2
    CHECK_STR(tracks[0].id, "Band One/Album B/1 - One.FLAC");
    CHECK(listFolder(R, "", tracks, err)); CHECK_EQ(tracks.size(), 1u);      // the root holds just Loose.mp3 (sub-folders are not included)
    CHECK(!listFolder(R, "does/not/exist", tracks, err));
    CHECK(!listFolder(R, "../escape", tracks, err));                         // never leaves the music folder
    CHECK(!listAlbums(R + "/nope", albums, err));
    CHECK(!err.empty());

    // walking stops when asked to
    int calls = 0;
    CHECK(walk(R, [&](const std::string&, const std::vector<std::string>&) { calls++; return false; }, err));
    CHECK_EQ(calls, 1);
}

static void testSampling() {
    std::system(("rm -rf " + R).c_str());
    mkdir(R.c_str(), 0777);
    for (int a = 0; a < 10; a++) for (int s = 0; s < 10; s++) touch("Artist/Album" + std::to_string(a) + "/" + std::to_string(s) + " Song.mp3");
    std::vector<Track> out;
    std::string err;
    CHECK(sampleTracks(R, 30, 12345, out, err));
    CHECK_EQ(out.size(), 30u);
    std::set<std::string> ids;
    for (const Track& t : out) ids.insert(t.id);
    CHECK_EQ(ids.size(), 30u);                                               // no song twice
    std::set<std::string> albums;
    for (const Track& t : out) albums.insert(t.album);
    CHECK(albums.size() >= 5);                                               // spread over the library, not one album
    std::vector<Track> again;
    CHECK(sampleTracks(R, 30, 12345, again, err));
    CHECK(again[0].id == out[0].id && again[29].id == out[29].id);           // the same seed gives the same picks
    std::vector<Track> other;
    CHECK(sampleTracks(R, 30, 999, other, err));
    bool differs = false;
    for (size_t i = 0; i < 30; i++) if (other[i].id != out[i].id) differs = true;
    CHECK(differs);
    CHECK(sampleTracks(R, 500, 1, out, err)); CHECK_EQ(out.size(), 100u);    // asking for more than there is: all of them
    CHECK(sampleTracks(R, 0, 1, out, err)); CHECK_EQ(out.size(), 0u);
    CHECK(!sampleTracks(R + "/missing", 5, 1, out, err));
}

int main() {
    testNames(); testSorting(); testPaths(); testWalk(); testSampling();
    std::system(("rm -rf " + R).c_str());
    return check::finish("test_scan");
}
