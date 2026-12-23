// bgm_scan.cpp -- see bgm_scan.h.
#include "bgm_scan.h"

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cctype>

#include "bgm_audiofile.h"

namespace bgm {
namespace scan {

namespace {

bool isDigit(char c) { return c >= '0' && c <= '9'; }
char lower(char c) { return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c; }

std::string stripExtension(const std::string& n) {
    const size_t dot = n.find_last_of('.');
    return dot == std::string::npos || dot == 0 ? n : n.substr(0, dot);
}

std::string lastPart(const std::string& rel) {
    const size_t s = rel.find_last_of('/');
    return s == std::string::npos ? rel : rel.substr(s + 1);
}

struct Entry { std::string name; bool dir = false; };

// Lists a folder: names (no "." / ".." / hidden), and whether each is a folder.
bool listDir(const std::string& path, std::vector<Entry>& out) {
    DIR* d = opendir(path.c_str());
    if (!d) return false;
    while (dirent* e = readdir(d)) {
        const std::string n = e->d_name;
        if (n.empty() || n[0] == '.') continue;
        struct stat st;
        if (stat((path + "/" + n).c_str(), &st) != 0) continue;
        Entry en; en.name = n; en.dir = S_ISDIR(st.st_mode);
        if (!en.dir && !S_ISREG(st.st_mode)) continue;
        out.push_back(std::move(en));
    }
    closedir(d);
    return true;
}

} // namespace

NameParts parseTrackName(const std::string& fileName) {
    NameParts p;
    std::string s = stripExtension(fileName);
    size_t i = 0;
    while (i < s.size() && isDigit(s[i])) i++;
    if (i > 0 && i <= 3) {                                              // "01" ... "999"
        size_t j = i;
        int num = std::atoi(s.substr(0, i).c_str());
        if (j < s.size() && s[j] == '-' && j + 1 < s.size() && isDigit(s[j + 1])) {   // disc-track: "1-02 Song": the track number is after the dash
            size_t k = j + 1;
            while (k < s.size() && isDigit(s[k])) k++;
            if (k - (j + 1) <= 3) { num = std::atoi(s.substr(j + 1, k - (j + 1)).c_str()); j = k; }
        }
        size_t t = j;
        while (t < s.size() && (s[t] == ' ' || s[t] == '.' || s[t] == '_' || s[t] == '-')) t++;
        if (t > j && t < s.size()) { p.index = num; s = s.substr(t); }   // there was a separator and a title after it
    }
    while (!s.empty() && s.back() == ' ') s.pop_back();
    while (!s.empty() && s.front() == ' ') s.erase(s.begin());
    for (char& c : s) if (c == '_') c = ' ';
    p.title = s.empty() ? stripExtension(fileName) : s;
    return p;
}

bool naturalLess(const std::string& a, const std::string& b) {
    size_t i = 0, j = 0;
    while (i < a.size() && j < b.size()) {
        if (isDigit(a[i]) && isDigit(b[j])) {
            size_t ie = i, je = j;
            while (ie < a.size() && isDigit(a[ie])) ie++;
            while (je < b.size() && isDigit(b[je])) je++;
            size_t is = i, js = j;
            while (is + 1 < ie && a[is] == '0') is++;                  // ignore leading zeros
            while (js + 1 < je && b[js] == '0') js++;
            const size_t la = ie - is, lb = je - js;
            if (la != lb) return la < lb;
            const int c = a.compare(is, la, b, js, lb);
            if (c != 0) return c < 0;
            i = ie; j = je;
            continue;
        }
        const char x = lower(a[i]), y = lower(b[j]);
        if (x != y) return x < y;
        i++; j++;
    }
    if (i < a.size() != j < b.size()) return j < b.size() ? true : false;   // the shorter one first
    return a < b;                                                          // equal ignoring case: a fixed order
}

std::string albumNameOf(const std::string& relDir) { return relDir.empty() ? std::string("(music folder)") : lastPart(relDir); }

std::string artistOf(const std::string& relDir) {
    const size_t s = relDir.find_last_of('/');
    if (s == std::string::npos) return std::string();                  // "Album" or the root: no artist folder
    return lastPart(relDir.substr(0, s));                              // the folder above the album's
}

Track makeTrack(const std::string& relDir, const std::string& fileName) {
    Track t;
    t.id = relDir.empty() ? fileName : relDir + "/" + fileName;
    const NameParts np = parseTrackName(fileName);
    t.name = np.title;
    t.album = albumNameOf(relDir);
    t.artist = artistOf(relDir);
    return t;
}

bool walk(const std::string& root, const FolderFn& onFolder, std::string& error) {
    struct Item { std::string rel; int depth; };
    std::vector<Entry> probe;
    if (!listDir(root, probe)) { error = "cannot open the music folder"; return false; }
    std::vector<Item> stack;
    stack.push_back({"", 0});
    size_t dirs = 0, files = 0;
    while (!stack.empty()) {
        const Item it = stack.back();
        stack.pop_back();
        if (++dirs > kMaxDirs) break;
        std::vector<Entry> entries;
        if (!listDir(it.rel.empty() ? root : root + "/" + it.rel, entries)) continue;
        std::vector<std::string> songs, subs;
        for (const Entry& e : entries) {
            if (e.dir) { if (it.depth < kMaxDepth) subs.push_back(e.name); }
            else if (AudioFile::isSupported(e.name)) songs.push_back(e.name);
        }
        std::sort(songs.begin(), songs.end(), naturalLess);
        std::sort(subs.begin(), subs.end(), naturalLess);
        files += songs.size();
        if (!songs.empty() && !onFolder(it.rel, songs)) return true;
        if (files > kMaxFiles) break;
        for (size_t k = subs.size(); k > 0; k--)                       // pushed in reverse: the first sub-folder is visited first
            stack.push_back({it.rel.empty() ? subs[k - 1] : it.rel + "/" + subs[k - 1], it.depth + 1});
    }
    return true;
}

bool listFolder(const std::string& root, const std::string& relDir, std::vector<Track>& out, std::string& error) {
    out.clear();
    std::vector<Entry> entries;
    if (relDir.find("..") != std::string::npos || !listDir(relDir.empty() ? root : root + "/" + relDir, entries)) { error = "cannot open the folder"; return false; }
    std::vector<std::string> songs;
    for (const Entry& e : entries) if (!e.dir && AudioFile::isSupported(e.name)) songs.push_back(e.name);
    std::sort(songs.begin(), songs.end(), naturalLess);
    for (const std::string& s : songs) out.push_back(makeTrack(relDir, s));
    return true;
}

bool listAlbums(const std::string& root, std::vector<AlbumInfo>& out, std::string& error) {
    out.clear();
    const bool ok = walk(root, [&](const std::string& rel, const std::vector<std::string>& songs) {
        AlbumInfo a;
        a.id = rel; a.name = albumNameOf(rel); a.artist = artistOf(rel); a.songs = songs.size();
        out.push_back(std::move(a));
        return true;
    }, error);
    std::stable_sort(out.begin(), out.end(), [](const AlbumInfo& x, const AlbumInfo& y) {
        if (x.name != y.name) return naturalLess(x.name, y.name);
        return naturalLess(x.artist, y.artist);
    });
    return ok;
}

bool sampleTracks(const std::string& root, size_t count, uint32_t seed, std::vector<Track>& out, std::string& error) {
    out.clear();
    uint32_t state = seed ? seed : 0x9E3779B9u;
    auto next = [&]() { state ^= state << 13; state ^= state >> 17; state ^= state << 5; return state; };
    size_t seen = 0;
    const bool ok = walk(root, [&](const std::string& rel, const std::vector<std::string>& songs) {
        for (const std::string& s : songs) {
            seen++;
            if (out.size() < count) out.push_back(makeTrack(rel, s));
            else { const size_t j = next() % seen; if (j < count) out[j] = makeTrack(rel, s); }   // each song has an equal chance
        }
        return true;
    }, error);
    // the sample is in folder order: shuffle it, so that "all my music" does not play one album after the other
    for (size_t i = out.size(); i > 1; i--) std::swap(out[i - 1], out[next() % i]);
    return ok;
}

} // namespace scan
} // namespace bgm
