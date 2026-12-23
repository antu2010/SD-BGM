// bgm_picker.h -- the pure logic behind the plugin's "Pick music" menu (no wut: tested on a PC by tests/test_picker.cpp).
// The menu itself is in bgm_picker_ui.cpp, the SD card scan in bgm_library.cpp.
//
//   * Album / Song: what the menu needs to know about one album / one song.
//   * topPlayed(): the three most played songs (play count > 0, no duplicates, ties broken by title).
//   * stepIndex(): moving through a list with Left/Right (wraps around at both ends).
//   * the one-line texts shown by the menu items (the system menu has an 80-byte buffer for them).
#pragma once

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#include "bgm_track.h"

namespace bgm {
namespace picker {

struct Album {
    std::string id, name, artist;
    int year = 0;
};

struct Song {
    std::string id, name, artist, album;
    int64_t durationMs = 0;
    int index = -1;        // track number in the album, -1 = unknown
    int disc = -1;
    int playCount = 0;
};

constexpr size_t kTopCount = 3;
constexpr size_t kValueBytes = 60;     // one menu line; the system's buffer is 80 bytes including the end marker

// ---- text ----

// Control characters (a stray newline would break the menu's one-line layout) become spaces; runs of spaces collapse.
inline std::string cleanText(const std::string& in) {
    std::string out;
    for (char c : in) {
        const char o = ((unsigned char)c < 0x20 || c == 0x7f) ? ' ' : c;
        if (o == ' ' && (out.empty() || out.back() == ' ')) continue;
        out += o;
    }
    while (!out.empty() && out.back() == ' ') out.pop_back();
    return out;
}

// Can the menu's font draw this character? Aroma's menu uses the Wii U's standard font: Latin (with accents), Greek, Cyrillic and
// common punctuation are there, but Japanese / Chinese / Korean and emoji are NOT: they would be drawn as empty boxes, and
// those boxes are wide, so a title full of them overruns its line.
inline bool glyphOk(uint32_t cp) {
    return (cp >= 0x20 && cp < 0x7F) || (cp >= 0xA0 && cp <= 0x17F) || (cp >= 0x370 && cp <= 0x52F) ||
           (cp >= 0x2010 && cp <= 0x2027) || cp == 0x20AC || cp == 0x2122;
}

// cleanText() plus: every run of characters the font cannot draw becomes one "?". "\u65e5\u672c\u8a9e Song" -> "? Song".
inline std::string displayText(const std::string& in) {
    const std::string s = cleanText(in);
    std::string out;
    size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = (unsigned char)s[i];
        uint32_t cp = c;
        size_t len = 1;
        bool valid = true;
        if (c >= 0xF0 && c < 0xF8) { len = 4; cp = c & 0x07; }
        else if (c >= 0xE0) { len = 3; cp = c & 0x0F; if (c >= 0xF0) valid = false; }
        else if (c >= 0xC2) { len = 2; cp = c & 0x1F; }
        else if (c >= 0x80) valid = false;                              // a stray continuation byte or an overlong lead
        if (valid && len > 1) {
            if (i + len > s.size()) valid = false;
            else for (size_t k = 1; k < len; k++) {
                const unsigned char cc = (unsigned char)s[i + k];
                if ((cc & 0xC0) != 0x80) { valid = false; break; }
                cp = (cp << 6) | (cc & 0x3F);
            }
        }
        if (!valid) { len = 1; cp = 0xFFFFFFFFu; }
        if (valid && glyphOk(cp)) out.append(s, i, len);
        else out += '?';
        i += len;
    }
    // "? ? ?" (several words the font cannot draw) -> "?", and "??" -> "?"
    for (size_t pos = out.find("??"); pos != std::string::npos; pos = out.find("??")) out.erase(pos, 1);
    for (size_t pos = out.find("? ?"); pos != std::string::npos; pos = out.find("? ?")) out.erase(pos + 1, 2);
    return out;
}

// At most `maxBytes` bytes, cut on a UTF-8 character boundary, "..." appended when something was cut.
inline std::string clip(const std::string& in, size_t maxBytes) {
    if (in.size() <= maxBytes) return in;
    if (maxBytes <= 3) return in.substr(0, maxBytes);
    size_t cut = maxBytes - 3;
    while (cut > 0 && (((unsigned char)in[cut]) & 0xC0) == 0x80) cut--;
    return in.substr(0, cut) + "...";
}

inline std::string joinTitle(const std::string& name, const std::string& artist) {
    const std::string n = displayText(name.empty() ? std::string("Unknown") : name);
    const std::string a = displayText(artist);
    return a.empty() ? n : n + " - " + a;
}

// "< 3/41  Maple Treeway - Artist >" while the item is highlighted (so the user sees that Left/Right work), the same
// without the arrows otherwise. The counter comes first, so a long title is the part that gets cut.
inline std::string listLine(int index, int total, const std::string& text, bool highlighted, size_t maxBytes = kValueBytes) {
    char head[32];
    std::snprintf(head, sizeof(head), "%s%d/%d  ", highlighted ? "< " : "", index + 1, total);
    const std::string tail = highlighted ? " >" : "";
    const size_t fixed = std::string(head).size() + tail.size();
    const size_t room = maxBytes > fixed ? maxBytes - fixed : 0;
    return std::string(head) + clip(cleanText(text), room) + tail;
}

// ---- scrolling long text ----

// The text split into UTF-8 characters.
inline std::vector<std::string> splitChars(const std::string& s) {
    std::vector<std::string> out;
    for (size_t i = 0; i < s.size();) {
        const unsigned char c = (unsigned char)s[i];
        size_t len = c >= 0xF0 ? 4 : c >= 0xE0 ? 3 : c >= 0xC0 ? 2 : 1;
        if (i + len > s.size()) len = s.size() - i;
        out.push_back(s.substr(i, len));
        i += len;
    }
    return out;
}

// A text that is too long for its line scrolls: a window of `cols` characters (and at most `maxBytes` bytes) that rests
// for a moment at the start and then moves along the text, which is followed by a gap and itself again. The window
// depends only on `nowMs`, so every call in the same moment gives the same picture. A text that fits is returned as it is.
inline std::string marquee(const std::string& text, size_t cols, int64_t nowMs, size_t maxBytes = kValueBytes) {
    std::vector<std::string> cps = splitChars(text);
    if (cps.size() <= cols && text.size() <= maxBytes) return text;
    if (cols == 0) return std::string();
    for (int i = 0; i < 3; i++) cps.push_back(" ");                      // the gap before the text comes round again
    const int64_t len = (int64_t)cps.size();
    const int64_t pause = 6;                                              // steps of rest at the start (1.5 s)
    const int64_t step = (nowMs < 0 ? 0 : nowMs) / 250;                   // four steps a second
    const int64_t s = step % (len + pause);
    const int64_t offset = s < pause ? 0 : s - pause;
    std::string out;
    size_t n = 0;
    for (int64_t i = 0; i < len && n < cols; i++) {
        const std::string& cp = cps[(size_t)((offset + i) % len)];
        if (out.size() + cp.size() > maxBytes) break;
        out += cp;
        n++;
    }
    return out;
}

// Like listLine(), but a long title scrolls instead of being cut.
inline std::string scrollLine(int index, int total, const std::string& text, bool highlighted, int64_t nowMs, size_t maxBytes = kValueBytes) {
    char head[32];
    std::snprintf(head, sizeof(head), "%s%d/%d  ", highlighted ? "< " : "", index + 1, total);
    const std::string tail = highlighted ? " >" : "";
    const size_t fixed = std::string(head).size() + tail.size();
    const size_t room = maxBytes > fixed ? maxBytes - fixed : 0;
    const size_t kLineCols = 40;                                       // what fits in one menu line, the counter included
    const size_t cols = std::min(room, kLineCols > fixed ? kLineCols - fixed : (size_t)8);
    return std::string(head) + marquee(displayText(text), cols, nowMs, room) + tail;
}

inline std::string albumText(const Album& a) { return joinTitle(a.name, a.artist); }

inline std::string songText(const Song& s) {
    std::string t = displayText(s.name.empty() ? std::string("Unknown") : s.name);
    if (s.index >= 0) t = std::to_string(s.index) + ". " + t;     // track number: the album's own order
    return t;
}

// The name of a Top item: "1. Title - Artist (12 plays)"; the menu cuts it itself when it is too long for the screen.
inline std::string topName(int rank, const Song& s) {
    std::string n = std::to_string(rank) + ". " + joinTitle(s.name, s.artist);
    n += " (" + std::to_string(s.playCount) + (s.playCount == 1 ? " play)" : " plays)");
    return clip(n, 120);
}

// ---- lists ----

// Moves `delta` places through a list of `n`, wrapping around at both ends. An empty list stays at 0.
inline int stepIndex(int current, int delta, int n) {
    if (n <= 0) return 0;
    int v = (current + delta) % n;
    if (v < 0) v += n;
    return v;
}

inline std::string foldCase(const std::string& s) {
    std::string o = s;
    for (char& c : o) if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return o;
}

// Albums in the order the menu shows them: by title (case-insensitive), then artist; duplicates (same id) dropped.
inline void sortAlbums(std::vector<Album>& albums) {
    std::stable_sort(albums.begin(), albums.end(), [](const Album& a, const Album& b) {
        const std::string x = foldCase(a.name), y = foldCase(b.name);
        if (x != y) return x < y;
        return foldCase(a.artist) < foldCase(b.artist);
    });
    std::vector<Album> unique;
    for (const Album& a : albums) {
        bool seen = false;
        for (const Album& u : unique) if (u.id == a.id) { seen = true; break; }
        if (!seen) unique.push_back(a);
    }
    albums.swap(unique);
}

// The `n` most played songs: only songs that were played at least once, each id once, most played first, ties by title.
inline std::vector<Song> topPlayed(std::vector<Song> all, size_t n = kTopCount) {
    std::vector<Song> played;
    for (Song& s : all) {
        if (s.playCount <= 0 || s.id.empty()) continue;
        bool seen = false;
        for (const Song& p : played) if (p.id == s.id) { seen = true; break; }
        if (!seen) played.push_back(std::move(s));
    }
    std::stable_sort(played.begin(), played.end(), [](const Song& a, const Song& b) {
        if (a.playCount != b.playCount) return a.playCount > b.playCount;
        return foldCase(a.name) < foldCase(b.name);
    });
    if (played.size() > n) played.resize(n);
    return played;
}

// ---- turning a choice into a play queue ----

inline Track toTrack(const Song& s) {
    Track t;
    t.id = s.id; t.name = s.name; t.artist = s.artist; t.album = s.album; t.durationMs = s.durationMs;
    return t;
}

inline std::vector<Track> toTracks(const std::vector<Song>& songs) {
    std::vector<Track> out;
    for (const Song& s : songs) if (!s.id.empty()) out.push_back(toTrack(s));
    return out;
}

// Hold-to-repeat for Left/Right: the first press moves one step; after `delayFrames` held, one step every
// `everyFrames`. `heldFrames` is how many frames the button has been held (1 on the frame of the press).
inline bool repeatStep(int heldFrames, int delayFrames = 24, int everyFrames = 4) {
    if (heldFrames <= 1) return heldFrames == 1;
    return heldFrames > delayFrames && ((heldFrames - delayFrames) % everyFrames) == 0;
}

} // namespace picker
} // namespace bgm
