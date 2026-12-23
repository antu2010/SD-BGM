// bgm_playerview.h -- the texts of the in-menu music player and of the permanent notification (pure, tested on a PC by
// test_bgm_playerview.cpp).
#pragma once

#include <cstdint>
#include <cstdio>
#include <string>

#include "bgm_picker.h"
#include "bgm_player.h"

namespace bgm {
namespace view {

// 83000 ms -> "1:23", 3723000 ms -> "1:02:03". Negative / unknown -> "0:00".
inline std::string formatTime(int64_t ms) {
    if (ms < 0) ms = 0;
    const int64_t total = ms / 1000;
    const int h = (int)(total / 3600), m = (int)((total / 60) % 60), s = (int)(total % 60);
    char buf[24];
    if (h > 0) std::snprintf(buf, sizeof(buf), "%d:%02d:%02d", h, m, s);
    else std::snprintf(buf, sizeof(buf), "%d:%02d", m, s);
    return buf;
}

// "[=====>..........]" -- `width` cells; an unknown length (0) shows an empty bar.
inline std::string progressBar(int64_t positionMs, int64_t durationMs, int width = 16) {
    if (width < 4) width = 4;
    int filled = 0;
    if (durationMs > 0 && positionMs > 0) {
        const int64_t p = positionMs > durationMs ? durationMs : positionMs;
        filled = (int)((p * width) / durationMs);
    }
    std::string bar = "[";
    for (int i = 0; i < width; i++) bar += i < filled ? '=' : (i == filled && durationMs > 0 && positionMs > 0 ? '>' : '.');
    return bar + "]";
}

inline std::string titleLine(const PlayerStatus& st) {
    return st.artist.empty() ? st.title : st.title + " - " + st.artist;
}

inline bool hasTrack(const PlayerStatus& st) {
    return !st.title.empty() && (st.state == PlayerStatus::State::Playing || st.state == PlayerStatus::State::Paused);
}

// The one-line status of the menu: "Playing: Song - Artist", "Paused: ...", or the plain message.
inline std::string describeStatus(const PlayerStatus& st) {
    if (hasTrack(st)) return std::string(st.state == PlayerStatus::State::Paused ? "Paused: " : "Playing: ") + titleLine(st);
    return st.message.empty() ? std::string("Not running") : st.message;
}

// The permanent notification. `parts` (NotifyPart bits) chooses what it shows:
//   state  "Playing" / "Paused"      title  the song      artist  its artist      time  "1:23 / 3:45"      bar  "[===>....]"
// e.g. "Playing: Song - Artist  1:23 / 3:45 [===>......]". When the text is too long only the song and artist are cut, never
// the state or the time. Without a song (connecting, nothing queued ...) it is "Music: <what is going on>".
inline std::string notificationText(const PlayerStatus& st, int parts = kNotifyTitle | kNotifyArtist | kNotifyState | kNotifyTime, size_t maxBytes = 96) {
    if (!hasTrack(st)) return picker::clip(picker::cleanText("Music: " + (st.message.empty() ? std::string("off") : st.message)), maxBytes);
    std::string title;
    if (parts & kNotifyTitle) title = picker::cleanText(st.title);
    if ((parts & kNotifyArtist) && !st.artist.empty()) title += (title.empty() ? "" : " - ") + picker::cleanText(st.artist);
    std::string tail;
    if (parts & kNotifyTime) tail = formatTime(st.positionMs) + " / " + (st.durationMs > 0 ? formatTime(st.durationMs) : std::string("?:??"));
    if (parts & kNotifyBar) tail += (tail.empty() ? "" : " ") + progressBar(st.positionMs, st.durationMs, 10);
    std::string head;
    if (parts & kNotifyState) head = st.state == PlayerStatus::State::Paused ? "Paused" : "Playing";
    if (!head.empty() && !title.empty()) head += ": ";
    const std::string suffix = tail.empty() ? std::string() : ((head.empty() && title.empty()) ? tail : "  " + tail);
    const size_t used = head.size() + suffix.size();
    const size_t room = maxBytes > used + 8 ? maxBytes - used : 8;
    return head + picker::clip(title, room) + suffix;
}

} // namespace view
} // namespace bgm
