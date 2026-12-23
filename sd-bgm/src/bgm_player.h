// bgm_player.h -- the plugin's playback engine: one worker thread that builds the queue from the SD card's music, reads each
// song (MP3, FLAC, WAV, OGG), converts it to 48 kHz stereo and hands it to the AudioBridge module, which mixes it into the
// game's own audio. The plugin's input hook and menus talk to it only through the thread-safe calls below.
#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <thread>

#include <vector>

#include "bgm_config.h"
#include "bgm_track.h"
#include "bgm_playback_ext.h"
#include "bgm_shortcuts.h"

namespace bgm {

struct PlayerStatus {
    enum class State { Off, Idle, Connecting, Playing, Paused, Waiting, Problem };
    State state = State::Off;
    std::string message;   // one short line for the menu ("Playing", "No songs found", ...)
    std::string title;
    std::string artist;
    std::string album;
    int64_t positionMs = 0;   // into the audible track (refreshed about twice a second)
    int64_t durationMs = 0;   // 0 = unknown
    std::vector<std::string> upNext;   // "Song - Artist" of what comes next (the songs you added first)
    size_t addedCount = 0;             // songs added with "play next" / "add to queue" that have not played yet
    bool favorite = false;             // the song that is playing is one of the plugin's favourites
    int sleepMode = 0;                 // playback::SleepMode
    int sleepMinutes = 0;
    int64_t sleepRemainingMs = 0;
};

enum class Command { PlayPause, Play, Pause, Next, Previous, VolumeUp, VolumeDown, SeekBack, SeekForward, ToggleFavorite };

class Player {
public:
    static Player& instance();

    void start(const Settings& initial);        // application started
    void stop();                                 // application ending: joins the thread, saves the session
    void updateSettings(const Settings& s);      // from the config menu / shortcuts (thread-safe)
    Settings settings() const;
    shortcuts::Config shortcutConfig() const;     // for the input hook: cheap (a few integers), called every frame
    void post(Command c);                        // from the input hook (thread-safe, never blocks)
    // From the "Pick music" menu: play `tracks` starting at `startIndex`, replacing whatever is queued. Thread-safe, never
    // blocks. The request is picked up by the worker within a few milliseconds. Does nothing while the player is not
    // running (system titles, plugin switched off).
    void playTracks(std::vector<Track> tracks, size_t startIndex);
    // "Play next" (they come right after the song that is playing) or "add to queue" (after the songs added before them).
    // With nothing playing they simply start. Thread-safe, never blocks.
    void enqueue(std::vector<Track> tracks, bool playNext);
    void clearAdded();                           // forget the songs added with enqueue()
    // The sleep timer (not kept between games): pauses the music after `minutes`, at the end of the song, or at the end of
    // the album. Off = playback::SleepMode::Off.
    void setSleepTimer(playback::SleepMode mode, int minutes);
    PlayerStatus status() const;
    bool running() const { return running_.load(); }

    // Set by the plugin so that shortcut feedback and track changes can be shown (a notification); may be empty.
    void setNotifier(void (*fn)(const char* text)) { notifier_ = fn; }
    // The permanent status notification: called with the text to show (create or update), or with nullptr to remove it.
    void setStatusNotifier(void (*fn)(const char* textOrNull)) { statusNotifier_ = fn; }

private:
    Player() = default;
    void run();
    struct Impl;
    void setStatus(PlayerStatus::State st, const std::string& msg);

    std::thread thread_;
    std::atomic<bool> running_{false};
    std::atomic<bool> quit_{false};
    mutable std::mutex mu_;           // guards settings_ and status_
    Settings settings_;
    PlayerStatus status_;
    std::atomic<unsigned> settingsGen_{0};
    std::atomic<unsigned> commandBits_{0};
    std::vector<Track> requestTracks_;     // guarded by mu_: the pending playTracks() request
    size_t requestIndex_ = 0;
    struct EnqueueRequest { std::vector<Track> tracks; bool next = false; };
    std::vector<EnqueueRequest> requestEnqueue_;  // guarded by mu_
    int requestSleepMode_ = 0, requestSleepMinutes_ = 0;   // guarded by mu_
    void (*notifier_)(const char*) = nullptr;
    void (*statusNotifier_)(const char*) = nullptr;
    friend struct Impl;
};

} // namespace bgm
