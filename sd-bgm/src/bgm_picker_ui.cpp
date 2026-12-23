// bgm_picker_ui.cpp -- see bgm_picker_ui.h.
#include "bgm_picker_ui.h"

#include <wups.h>
#include <wups/config.h>
#include <wups/config/WUPSConfigCategory.h>
#include <wups/config_api.h>

#include <cstdint>
#include <cstring>
#include <functional>
#include <new>
#include <string>
#include <vector>

#include "bgm_library.h"
#include "bgm_log.h"
#include "bgm_favorites.h"
#include "bgm_menu_line.h"
#include "bgm_picker.h"
#include "bgm_paths.h"
#include "bgm_player.h"

namespace bgm {

namespace {

// What the open menu knows. Reset every time the menu opens (addPickerCategory), so a fresh visit always reloads the
// most played songs; the album list itself is cached for a while inside bgm_library.cpp.
struct State {
    enum Load { NotLoaded, Loaded, Failed } load = NotLoaded;
    musiclib::Overview ov;
    std::string error;
    int albumIdx = 0;
    std::vector<picker::Song> songs;     // the songs of the album that was opened with A ...
    std::string songsAlbumId;            // ... and which album that was
    int songIdx = 0;
    std::string note;                    // the result of the last action ("Playing: ...", "Start a game first ...")
    int heldDir = 0, heldFrames = 0;     // hold-to-repeat for Left/Right
    std::vector<picker::Song> favs;      // the plugin's favourites (newest first), refreshed when the list changes
    uint32_t favVersion = 0;
    int favIdx = 0;
};
State g;

using menu::has;
using menu::Line;
using menu::addLine;
using menu::newLine;

const picker::Album* currentAlbum() {
    return (g.load == State::Loaded && g.albumIdx >= 0 && g.albumIdx < (int)g.ov.albums.size()) ? &g.ov.albums[(size_t)g.albumIdx] : nullptr;
}
bool songsMatchAlbum() {
    const picker::Album* a = currentAlbum();
    return a && !g.songs.empty() && g.songsAlbumId == a->id;
}

void ensureLoaded(bool force = false) {
    if (g.load == State::Loaded) return;
    if (g.load == State::Failed && !force) return;
    std::string err;
    musiclib::Overview ov;
    if (musiclib::loadOverview(musicRoot(Player::instance().settings().musicFolder), ov, err)) { g.ov = std::move(ov); g.load = State::Loaded; g.error.clear(); g.albumIdx = 0; }
    else { g.load = State::Failed; g.error = err; }
}

void playList(const std::vector<picker::Song>& list, size_t start) {
    Player& p = Player::instance();
    if (start >= list.size()) return;
    if (!p.running()) { g.note = "Start a game first: music plays inside games"; return; }
    if (!p.settings().enabled) { g.note = "Switch Background music on first"; return; }
    p.playTracks(picker::toTracks(list), start);
    g.note = "Playing: " + picker::clip(picker::joinTitle(list[start].name, list[start].artist), 44);
}

// X = "play next", Y = "add to queue": the songs go into the queue without stopping what plays (see Player::enqueue).
void queueSongs(const std::vector<picker::Song>& songs, bool playNext) {
    Player& p = Player::instance();
    if (songs.empty()) return;
    if (!p.running()) { g.note = "Start a game first: music plays inside games"; return; }
    if (!p.settings().enabled) { g.note = "Switch Background music on first"; return; }
    p.enqueue(picker::toTracks(songs), playNext);
    g.note = std::string(playNext ? "Playing next: " : "Added to queue: ") + picker::clip(picker::joinTitle(songs[0].name, songs[0].artist), 36) +
             (songs.size() > 1 ? " (+" + std::to_string(songs.size() - 1) + ")" : std::string());
}
void queueOne(const std::vector<picker::Song>& list, size_t i, const WUPSConfigSimplePadData& in) {
    if (i >= list.size()) return;
    if (has(in.buttons_d, WUPS_CONFIG_BUTTON_X)) queueSongs({list[i]}, true);
    else if (has(in.buttons_d, WUPS_CONFIG_BUTTON_Y)) queueSongs({list[i]}, false);
}

void refreshFavs() {
    Favorites& f = Favorites::instance();
    const uint32_t v = f.version();
    if (v == g.favVersion && g.favVersion != 0) return;
    g.favs = f.list();
    g.favVersion = v;
    if (g.favIdx >= (int)g.favs.size()) g.favIdx = g.favs.empty() ? 0 : (int)g.favs.size() - 1;
}

// Left/Right browse (hold to run), L/R jump by `big`. Moves `idx` through a list of `n`.
void browse(const WUPSConfigSimplePadData& in, int& idx, int n, int big) {
    const int dir = has(in.buttons_h, WUPS_CONFIG_BUTTON_LEFT) ? -1 : (has(in.buttons_h, WUPS_CONFIG_BUTTON_RIGHT) ? 1 : 0);
    if (dir != g.heldDir) { g.heldDir = dir; g.heldFrames = 0; }
    if (dir) {
        g.heldFrames++;
        if (picker::repeatStep(g.heldFrames)) idx = picker::stepIndex(idx, dir, n);
    }
    if (has(in.buttons_d, WUPS_CONFIG_BUTTON_L)) idx = picker::stepIndex(idx, -big, n);
    if (has(in.buttons_d, WUPS_CONFIG_BUTTON_R)) idx = picker::stepIndex(idx, big, n);
}

void resetHold(bool) { g.heldDir = 0; g.heldFrames = 0; }

} // namespace

void releasePickerMemory() {
    g = State();                 // (assigning a new State frees the vectors; clear() would keep their capacity)
    musiclib::releaseCache();
}

void addPickerCategory(WUPSConfigCategory& root) {
    g = State();
    WUPSConfigCategory cat = WUPSConfigCategory::Create("Pick music");
    const WUPSConfigCategoryHandle h = cat.getHandle();

    // Library: the status line. Also what loads everything the first time something is highlighted.
    if (Line* l = newLine()) {
        l->text = [](bool) -> std::string {
            if (g.load == State::NotLoaded) return "Loading...";
            if (g.load == State::Failed) return g.error + " (A: try again)";
            if (!g.note.empty()) return g.note;
            return std::to_string(g.ov.albums.size()) + " albums";
        };
        l->input = [](const WUPSConfigSimplePadData& in) {
            ensureLoaded();
            if (has(in.buttons_d, WUPS_CONFIG_BUTTON_A) && g.load == State::Failed) ensureLoaded(true);
        };
        addLine(h, "Library", l);
    }

    // Top 1..3: always the first things in the list.
    for (int rank = 1; rank <= (int)picker::kTopCount; rank++) {
        if (Line* l = newLine()) {
            const int i = rank - 1;
            l->text = [i](bool) -> std::string {
                if (g.load != State::Loaded) return "";
                if (g.ov.top.empty()) return i == 0 ? "No plays counted yet" : "";
                if (i >= (int)g.ov.top.size()) return "-";
                const picker::Song& s = g.ov.top[(size_t)i];
                return picker::marquee(picker::joinTitle(s.name, s.artist), 32, menu::nowMs(), picker::kValueBytes - 12) + " (" + std::to_string(s.playCount) + ")";
            };
            l->input = [i](const WUPSConfigSimplePadData& in) {
                ensureLoaded();
                if (g.load != State::Loaded || i >= (int)g.ov.top.size()) return;
                if (has(in.buttons_d, WUPS_CONFIG_BUTTON_A)) playList(g.ov.top, (size_t)i);   // then the other most played ones follow
                else queueOne(g.ov.top, (size_t)i, in);
            };
            addLine(h, "Top " + std::to_string(rank), l);
        }
    }

    // Favorites: the plugin's own list (kept on the SD card), right under the most played songs.
    if (Line* l = newLine()) {
        l->text = [](bool highlighted) -> std::string {
            refreshFavs();
            if (g.favs.empty()) return highlighted ? "None yet: Favorite in Music player" : "None yet";
            return picker::scrollLine(g.favIdx, (int)g.favs.size(), picker::joinTitle(g.favs[(size_t)g.favIdx].name, g.favs[(size_t)g.favIdx].artist), highlighted, menu::nowMs());
        };
        l->input = [](const WUPSConfigSimplePadData& in) {
            refreshFavs();
            if (g.favs.empty()) return;
            browse(in, g.favIdx, (int)g.favs.size(), 5);
            if (has(in.buttons_d, WUPS_CONFIG_BUTTON_A)) playList(g.favs, (size_t)g.favIdx);   // the other favourites follow
            else if (has(in.buttons_d, WUPS_CONFIG_BUTTON_MINUS)) {
                const picker::Song s = g.favs[(size_t)g.favIdx];
                Favorites::instance().remove(s.id);
                g.note = "Removed from favorites: " + picker::clip(picker::cleanText(s.name), 36);
                refreshFavs();
            } else queueOne(g.favs, (size_t)g.favIdx, in);
        };
        l->selected = resetHold;
        addLine(h, "Favorite", l);
    }

    // Album: every album of the library.
    if (Line* l = newLine()) {
        l->text = [](bool highlighted) -> std::string {
            if (g.load != State::Loaded) return "";
            const picker::Album* a = currentAlbum();
            if (!a) return "";
            return picker::scrollLine(g.albumIdx, (int)g.ov.albums.size(), picker::albumText(*a), highlighted, menu::nowMs());
        };
        l->input = [](const WUPSConfigSimplePadData& in) {
            ensureLoaded();
            if (g.load != State::Loaded || g.ov.albums.empty()) return;
            browse(in, g.albumIdx, (int)g.ov.albums.size(), 10);
            if (has(in.buttons_d, WUPS_CONFIG_BUTTON_A)) {            // open the album: load its songs, then pick one in "Song"
                const picker::Album& a = g.ov.albums[(size_t)g.albumIdx];
                std::vector<picker::Song> songs;
                std::string err;
                if (musiclib::loadAlbumSongs(musicRoot(Player::instance().settings().musicFolder), a.id, a.name, songs, err)) {
                    g.songs = std::move(songs); g.songsAlbumId = a.id; g.songIdx = 0;
                    g.note = "Opened: now pick a song below";
                } else {
                    g.songs.clear(); g.songsAlbumId.clear();
                    g.note = err;
                }
            } else if (has(in.buttons_d, WUPS_CONFIG_BUTTON_X) || has(in.buttons_d, WUPS_CONFIG_BUTTON_Y)) {   // the whole album into the queue
                const picker::Album& a = g.ov.albums[(size_t)g.albumIdx];
                std::vector<picker::Song> songs;
                std::string err;
                if (musiclib::loadAlbumSongs(musicRoot(Player::instance().settings().musicFolder), a.id, a.name, songs, err)) queueSongs(songs, has(in.buttons_d, WUPS_CONFIG_BUTTON_X));
                else g.note = err;
            }
        };
        l->selected = resetHold;
        addLine(h, "Album", l);
    }

    // Song: the songs of the opened album.
    if (Line* l = newLine()) {
        l->text = [](bool highlighted) -> std::string {
            if (g.load != State::Loaded) return "";
            if (!songsMatchAlbum()) return highlighted ? "Open an album first (A on Album)" : "Open an album first";
            const picker::Song& s = g.songs[(size_t)g.songIdx];
            return picker::scrollLine(g.songIdx, (int)g.songs.size(), picker::songText(s), highlighted, menu::nowMs());
        };
        l->input = [](const WUPSConfigSimplePadData& in) {
            ensureLoaded();
            if (!songsMatchAlbum()) return;
            browse(in, g.songIdx, (int)g.songs.size(), 5);
            if (has(in.buttons_d, WUPS_CONFIG_BUTTON_A)) playList(g.songs, (size_t)g.songIdx);   // the rest of the album follows
            else queueOne(g.songs, (size_t)g.songIdx, in);
        };
        l->selected = resetHold;
        addLine(h, "Song", l);
    }

    if (Line* l = newLine()) {      // the keys of this screen, in one line
        l->text = [](bool) -> std::string { return "A: play   X: play next   Y: add to queue"; };
        addLine(h, "Keys", l);
    }

    root.add(std::move(cat));
}

} // namespace bgm
