// bgm_player_ui.cpp -- see bgm_player_ui.h.
#include "bgm_player_ui.h"

#include <memory>
#include <string>

#include "bgm_menu_line.h"
#include "bgm_picker.h"
#include "bgm_playback_ext.h"
#include "bgm_player.h"
#include "bgm_playerview.h"

namespace bgm {

namespace {

using menu::addLine;
using menu::has;
using menu::Line;
using menu::newLine;

constexpr size_t kCols = 36;     // characters that fit next to the name of a line; longer texts scroll

bool playing(const PlayerStatus& st) { return st.state == PlayerStatus::State::Playing; }

} // namespace

void addPlayerLines(WUPSConfigCategory& cat) {
    const WUPSConfigCategoryHandle h = cat.getHandle();

    if (Line* l = newLine()) {
        l->text = [](bool) -> std::string {
            const PlayerStatus st = Player::instance().status();
            if (view::hasTrack(st)) return picker::marquee(picker::displayText(st.title), kCols, menu::nowMs());
            return picker::marquee(st.message.empty() ? std::string("Not running") : st.message, kCols, menu::nowMs());
        };
        addLine(h, "Song", l);
    }

    if (Line* l = newLine()) {
        l->text = [](bool) -> std::string {
            const PlayerStatus st = Player::instance().status();
            if (!view::hasTrack(st)) return "";
            std::string t = picker::displayText(st.artist);
            if (!st.album.empty()) t += (t.empty() ? "" : " - ") + picker::displayText(st.album);
            return picker::marquee(t, kCols, menu::nowMs());
        };
        addLine(h, "Artist", l);
    }

    if (Line* l = newLine()) {
        l->text = [](bool) -> std::string {
            const PlayerStatus st = Player::instance().status();
            if (!view::hasTrack(st)) return "";
            return view::formatTime(st.positionMs) + " / " + (st.durationMs > 0 ? view::formatTime(st.durationMs) : std::string("?:??")) + "  " +
                   view::progressBar(st.positionMs, st.durationMs, 16);
        };
        addLine(h, "Time", l);
    }

    if (Line* l = newLine()) {
        l->text = [](bool highlighted) -> std::string {
            Player& p = Player::instance();
            if (!p.running()) return "Start a game first: music plays inside games";
            const PlayerStatus st = p.status();
            if (!highlighted) return playing(st) ? "Playing" : (st.state == PlayerStatus::State::Paused ? "Paused" : (st.message.empty() ? std::string("Stopped") : st.message));
            return std::string("< Previous    A: ") + (playing(st) ? "Pause" : "Play") + "    Next >";
        };
        l->input = [](const WUPSConfigSimplePadData& in) {
            Player& p = Player::instance();
            if (!p.running()) return;
            if (has(in.buttons_d, WUPS_CONFIG_BUTTON_A)) p.post(Command::PlayPause);
            else if (has(in.buttons_d, WUPS_CONFIG_BUTTON_RIGHT)) p.post(Command::Next);
            else if (has(in.buttons_d, WUPS_CONFIG_BUTTON_LEFT)) p.post(Command::Previous);
        };
        addLine(h, "Controls", l);
    }

    // Seek: Left / Right jump back / forward by the "seek step" (10 s by default).
    if (Line* l = newLine()) {
        l->text = [](bool highlighted) -> std::string {
            const PlayerStatus st = Player::instance().status();
            if (!view::hasTrack(st)) return "";
            if (!highlighted) return "Left / Right to seek";
            const int step = Player::instance().settings().seekSeconds;
            return "< -" + std::to_string(step) + " s    " + view::formatTime(st.positionMs) + "    +" + std::to_string(step) + " s >";
        };
        l->input = [](const WUPSConfigSimplePadData& in) {
            Player& p = Player::instance();
            if (!p.running()) return;
            if (has(in.buttons_d, WUPS_CONFIG_BUTTON_RIGHT)) p.post(Command::SeekForward);
            else if (has(in.buttons_d, WUPS_CONFIG_BUTTON_LEFT)) p.post(Command::SeekBack);
        };
        addLine(h, "Seek", l);
    }

    // Favorite: the plugin's own list (shown under the most played songs in "Pick music").
    if (Line* l = newLine()) {
        l->text = [](bool highlighted) -> std::string {
            const PlayerStatus st = Player::instance().status();
            if (!view::hasTrack(st)) return "";
            if (st.favorite) return highlighted ? "In your favorites   (A: remove)" : "In your favorites";
            return highlighted ? "Not a favorite   (A: add)" : "Not a favorite";
        };
        l->input = [](const WUPSConfigSimplePadData& in) {
            Player& p = Player::instance();
            if (p.running() && has(in.buttons_d, WUPS_CONFIG_BUTTON_A)) p.post(Command::ToggleFavorite);
        };
        addLine(h, "Favorite", l);
    }

    // Sleep timer: pauses the music after a while, at the end of the song, or at the end of the album.
    if (Line* l = newLine()) {
        struct Local { int choice = 0; int64_t changedAt = -100000; };
        auto st = std::make_shared<Local>();
        l->text = [st](bool highlighted) -> std::string {
            Player& p = Player::instance();
            if (!p.running()) return "Start a game first: music plays inside games";
            const PlayerStatus ps = p.status();
            const playback::SleepMode mode = (playback::SleepMode)ps.sleepMode;
            // follow the player when it changed by itself (the timer ran out); right after our own change it is not up to date yet
            if (menu::nowMs() - st->changedAt > 2000) st->choice = playback::sleepChoiceIndex(mode, ps.sleepMinutes);
            const playback::SleepChoice c = playback::sleepChoice(st->choice);
            const int64_t left = (c.mode == mode && c.minutes == ps.sleepMinutes) ? ps.sleepRemainingMs : (int64_t)c.minutes * 60000;
            const std::string label = playback::sleepLabel(c.mode, c.minutes, left);
            return highlighted ? "< " + label + " >" : label;
        };
        l->input = [st](const WUPSConfigSimplePadData& in) {
            Player& p = Player::instance();
            if (!p.running()) return;
            int dir = 0;
            if (has(in.buttons_d, WUPS_CONFIG_BUTTON_RIGHT)) dir = 1;
            else if (has(in.buttons_d, WUPS_CONFIG_BUTTON_LEFT)) dir = -1;
            if (!dir) return;
            st->choice = picker::stepIndex(st->choice, dir, playback::kSleepChoiceCount);
            st->changedAt = menu::nowMs();
            const playback::SleepChoice c = playback::sleepChoice(st->choice);
            p.setSleepTimer(c.mode, c.minutes);
        };
        addLine(h, "Sleep timer", l);
    }
}

// "Up next": what plays after the current song. The songs you added come first. A on the first line forgets them.
void addUpNextLines(WUPSConfigCategory& cat) {
    const WUPSConfigCategoryHandle h = cat.getHandle();
    if (Line* l = newLine()) {
        l->text = [](bool highlighted) -> std::string {
            const size_t n = Player::instance().status().addedCount;
            if (n == 0) return "No songs added (X / Y in Pick music)";
            return std::to_string(n) + (n == 1 ? " song" : " songs") + (highlighted ? "   (A: clear them)" : "");
        };
        l->input = [](const WUPSConfigSimplePadData& in) {
            Player& p = Player::instance();
            if (p.running() && has(in.buttons_d, WUPS_CONFIG_BUTTON_A)) p.clearAdded();
        };
        addLine(h, "Added by you", l);
    }
    for (int i = 0; i < 6; i++) {
        if (Line* l = newLine()) {
            l->text = [i](bool) -> std::string {
                const PlayerStatus st = Player::instance().status();
                if (i >= (int)st.upNext.size()) return i == 0 ? "Nothing queued" : "";
                return picker::marquee(picker::displayText(st.upNext[(size_t)i]), kCols, menu::nowMs());
            };
            addLine(h, "Next " + std::to_string(i + 1), l);
        }
    }
}

} // namespace bgm
