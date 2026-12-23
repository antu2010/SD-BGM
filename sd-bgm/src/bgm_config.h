// bgm_config.h -- the plugin's settings (<SD>/wiiu/apps/sdbgm/sdbgm_plugin.json).
//
// Guarantees (all covered by tests/test_config.cpp):
//   * loadSettings never fails and never throws: a missing, empty, malformed or wrongly-typed file yields defaults
//     (and a note saying why); every value is clamped to its valid range.
//   * the file is only written when the user changes a setting. A malformed file is moved aside to
//     sdbgm_plugin.json.bad first, never silently overwritten.
//   * unknown keys in the file (a newer plugin version, hand-added notes) survive a save.
#pragma once

#include <string>
#include <vector>

namespace bgm {

enum class Output { Tv = 0, GamePad = 1, Both = 2 };
// Bits of Settings::notificationParts.
enum NotifyPart { kNotifyTitle = 1, kNotifyArtist = 2, kNotifyState = 4, kNotifyTime = 8, kNotifyBar = 16, kNotifyAll = 31 };

// What starts playing when there is nothing queued: where the last session stopped, or all your music in random order.
enum class Source { LastSession = 0, AllMusic = 1 };

struct Settings {
    bool enabled = true;                 // master switch for the whole plugin
    int volume = 70;                     // 0..100 (percent of full scale)
    bool shuffle = false;
    int repeat = 0;                      // 0 off, 1 all, 2 one
    bool startOnGameLaunch = false;      // begin playing by itself when a game starts
    bool resumePreviousSession = true;   // carry on from the track / position where the last session stopped
    bool duckingEnabled = false;         // turn the music down while a voice stream (e.g. a call) is active
    int duckingVolume = 35;              // 0..100: the music's level while ducked
    Output output = Output::Both;        // which speakers
    bool trackToast = false;             // show a notification when the song changes
    bool shortcuts = true;               // button shortcuts inside games
    bool statusNotification = false;     // a notification that stays on screen and shows the playback status and song
    // Which parts the permanent notification shows (NotifyPart bits).
    int notificationParts = 15;          // title + artist + state + time
    // Button shortcuts (GamePad). Every action has its own button combination (button bits, see bgm_shortcuts.h): the
    // default is ZL + ZR held plus A / Right / Left / Up / Down. They are chosen in the menu by pressing the buttons.
    bool shortcutsBlockGame = false;     // true: while a shortcut is held, its buttons are hidden from the game
    int shortcutComboPlayPause = 0x80C0;     // ZL + ZR + A
    int shortcutComboNext = 0x04C0;          // ZL + ZR + Right
    int shortcutComboPrevious = 0x08C0;      // ZL + ZR + Left
    int shortcutComboVolumeUp = 0x02C0;      // ZL + ZR + Up
    int shortcutComboVolumeDown = 0x01C0;    // ZL + ZR + Down
    int shortcutComboSeekBack = 0x00E0;      // ZL + ZR + L
    int shortcutComboSeekForward = 0x00D0;   // ZL + ZR + R
    int shortcutComboFavorite = 0x10C0;      // ZL + ZR + Y
    int seekSeconds = 10;                    // how far the seek buttons jump (5 - 60)
    Source source = Source::LastSession;
    // The folder with your music, relative to the SD card's root ("music" = sd:/music). Advanced: set in the file.
    std::string musicFolder = "music";
    // Title ids (16 hex digits) of applications in which the plugin stays silent, e.g. a game you do not
    // want music in. System applications (the Wii U Menu, Mii Maker / Homebrew Launcher ...) are always
    // skipped. Advanced: set in the file.
    std::vector<std::string> ignoreTitles;
};

// Never fails. `note` (optional) gets a short human-readable remark when defaults were used because of a problem.
Settings loadSettings(const char* path, std::string* note = nullptr);
Settings parseSettings(const std::string& json, std::string* note = nullptr);
// Writes `s`, keeping unknown keys. Returns false on an I/O error.
bool saveSettings(const char* path, const Settings& s);
// "music/Rock" style folder name, safe to append to the SD root (see the implementation).
std::string cleanMusicFolder(const std::string& in);
// Clamps every field into its valid range (also used for values coming from the config menu).
void sanitize(Settings& s);
std::string toJsonText(const Settings& s, const std::string& existingJson = "");

} // namespace bgm
