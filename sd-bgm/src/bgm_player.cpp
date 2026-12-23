// bgm_player.cpp -- see bgm_player.h. The worker thread reads song files from the SD card (bgm_audiofile.h), converts them to
// 48 kHz stereo (bgm_resample.h) and hands them to the AudioBridge module, which mixes them into the game's audio.
#include "bgm_player.h"
#include "bgm_favorites.h"
#include "bgm_playback_ext.h"
#include "bgm_playerview.h"

#include <sys/stat.h>

#include <chrono>
#include <cmath>
#include <cstdio>
#include <memory>

#include <audiobridge/audiobridge.h>

#include "bgm_audiofile.h"
#include "bgm_core.h"
#include "bgm_log.h"
#include "bgm_paths.h"
#include "bgm_plays.h"
#include "bgm_resample.h"
#include "bgm_scan.h"

namespace bgm {

namespace {

using Clock = std::chrono::steady_clock;
constexpr int kOutRate = 48000;
constexpr uint32_t kStreamBufferMs = 1300;      // AudioBridge rounds the ring up to a power of two (65536 frames = 256 KiB)
constexpr size_t kReadFrames = 2048;           // frames read from a file at a time
constexpr unsigned kSaveIntervalSeconds = 20;

enum Bits : unsigned {
    kPlayPause = 1u << 0, kPlay = 1u << 1, kPause = 1u << 2, kNext = 1u << 3, kPrev = 1u << 4, kVolUp = 1u << 5, kVolDown = 1u << 6,
    kPlayRequest = 1u << 7,     // a "Pick music" request is waiting in Player::requestTracks_
    kSeekBack = 1u << 8, kSeekFwd = 1u << 9, kFavorite = 1u << 10,
    kEnqueueRequest = 1u << 11, // Player::requestEnqueue_
    kClearAdded = 1u << 12, kSleepRequest = 1u << 13
};

float volumeToGain(int percent) { const float v = (float)percent / 100.0f; return v * v; } // quadratic: a more usable slider

void sleepMs(int ms) { std::this_thread::sleep_for(std::chrono::milliseconds(ms)); }



} // namespace

// Everything the worker thread owns lives here, so no other thread can touch it.
struct Player::Impl {
    enum class End { Finished, Skipped, Previous, Replaced, Seek, Failed, Quit };
    explicit Impl(Player& p) : self(p) {}
    Player& self;
    Settings settings;
    unsigned seenSettingsGen = 0;

    AB_Stream stream = 0;
    bool abOk = false;

    std::unique_ptr<PlayQueue> queue;
    NowPlaying now;
    int64_t resumeMs = 0;                  // where the next stream of the current track starts
    int failures = 0, consecutiveSkips = 0;
    bool wantPlay = false;                 // the user's intent: music on / off
    bool wasEnabled = true;
    bool userPaused = false;
    uint64_t submittedTotal = 0;
    Clock::time_point lastSave = Clock::now();
    End pendingNav = End::Finished;        // a Next / Previous / Replaced request that has not been acted on yet
    std::unique_ptr<PlayQueue> pendingQueue;   // from the "Pick music" menu: becomes `queue` at the top of playLoop
    bool playCounted = false;              // the audible song was already counted as "played" (Plays)
    int64_t heardMs = 0;                   // how much of the audible song has been listened to
    std::string audibleId;                 // the song that is audible now
    Clock::time_point lastProgressTick{};  // status position refresh (twice a second)
    Clock::time_point lastHeardAt = Clock::now();
    std::string shownNotification;         // the permanent notification as it is on screen
    bool notificationShown = false;
    // songs added with "play next" / "add to queue": they play after the current song, before the rest of the queue
    playback::UserQueue userQueue;
    bool playingInjected = false;          // `injected` (one of those) is what plays now; `queue` still points at the song before it
    Track injected;
    int64_t seekTargetMs = 0;
    bool seekPending = false;              // the track that becomes audible next is the same one, restarted by a seek
    bool upNextDirty = true;               // the "up next" list must be rebuilt
    playback::SleepTimer sleep;

    // ---- plumbing ----
    bool quit() const { return self.quit_.load(); }
    void status(PlayerStatus::State st, const std::string& msg) { self.setStatus(st, msg); }
    void notify(const std::string& text) { if (self.notifier_) self.notifier_(text.c_str()); }

    void pullSettings() {
        const unsigned gen = self.settingsGen_.load();
        if (gen == seenSettingsGen) return;
        seenSettingsGen = gen;
        const Settings s = self.settings();
        const bool shuffleChanged = s.shuffle != settings.shuffle;
        settings = s;
        applyStreamSettings();
        if (queue) {
            queue->setRepeat((PlayQueue::Repeat)settings.repeat);
            if (shuffleChanged) queue->setShuffle(settings.shuffle, (uint32_t)Clock::now().time_since_epoch().count());
        }
        // Switching the master switch off pauses everything; switching it back on starts the music.
        if (!settings.enabled && wantPlay) wantPlay = false;
        if (settings.enabled && !wasEnabled) { wantPlay = true; userPaused = false; if (abOk && stream) AB_Audio_SetPaused(stream, false); }
        wasEnabled = settings.enabled;
    }

    void applyStreamSettings() {
        if (!abOk || !stream) return;
        AB_Audio_SetVolume(stream, volumeToGain(settings.volume));
        uint32_t route = settings.output == Output::Tv ? AB_ROUTE_TV : (settings.output == Output::GamePad ? AB_ROUTE_GAMEPAD : AB_ROUTE_BOTH);
        AB_Audio_SetRoute(stream, route);
        AB_Audio_SetDucking(stream, settings.duckingEnabled, volumeToGain(settings.duckingVolume));
    }

    bool createStream() {
        AB_StreamConfig cfg;
        AB_StreamConfig_Default(&cfg);
        cfg.sample_rate = kOutRate;
        cfg.channels = 2;
        cfg.kind = AB_STREAM_MUSIC;
        cfg.buffer_ms = kStreamBufferMs;
        cfg.prebuffer_ms = 200;
        cfg.volume = volumeToGain(settings.volume);
        cfg.duck_for_voice = settings.duckingEnabled ? 1 : 0;
        cfg.duck_volume = volumeToGain(settings.duckingVolume);
        cfg.route = settings.output == Output::Tv ? AB_ROUTE_TV : (settings.output == Output::GamePad ? AB_ROUTE_GAMEPAD : AB_ROUTE_BOTH);
        const AB_Result r = AB_Audio_CreateStream(&cfg, &stream);
        if (r < 0) { BGM_LOG("CreateStream failed: %s", AB_ResultToString(r)); stream = 0; return false; }
        return true;
    }

    End takeNav() { const End n = pendingNav; pendingNav = End::Finished; return n; }

    // Handles the mailbox; a Next / Previous press is parked in pendingNav for whoever is streaming.
    void pollCommands() {
        const unsigned bits = self.commandBits_.exchange(0);
        if (bits) BGM_LOG("command bits 0x%x (wantPlay=%d userPaused=%d)", bits, wantPlay ? 1 : 0, userPaused ? 1 : 0);
        if (bits & (kPlayPause | kPlay | kPause)) {
            bool play = (bits & kPlay) || ((bits & kPlayPause) && !(wantPlay && !userPaused));
            if (bits & kPause) play = false;
            if (play) {
                wantPlay = true; userPaused = false;
                if (abOk && stream) AB_Audio_SetPaused(stream, false);
                notify("Music: playing");
            } else {
                userPaused = true;
                if (abOk && stream) AB_Audio_SetPaused(stream, true);
                notify("Music: paused");
            }
            if (play && !wantPlay) wantPlay = true;
        }
        if (bits & (kVolUp | kVolDown)) {
            Settings s = self.settings();
            s.volume += (bits & kVolUp) ? 5 : -5;
            sanitize(s);
            self.updateSettings(s);
            pullSettings();
            notify("Music volume: " + std::to_string(s.volume) + "%");
        }
        if (bits & kNext) pendingNav = End::Skipped;
        if (bits & kPrev) pendingNav = End::Previous;
        if (bits & kPlayRequest) takePlayRequest();
        if (bits & kSeekBack) requestSeek(-(int64_t)settings.seekSeconds * 1000);
        if (bits & kSeekFwd) requestSeek((int64_t)settings.seekSeconds * 1000);
        if (bits & kFavorite) toggleFavorite();
        if (bits & kEnqueueRequest) takeEnqueueRequests();
        if (bits & kClearAdded) { userQueue.clear(); upNextDirty = true; }
        if (bits & kSleepRequest) takeSleepRequest();
    }

    // "Stopped. Press <your play / pause shortcut> to play" (the buttons are the ones you chose)
    std::string stoppedMessage() const {
        if (!settings.shortcuts) return "Stopped. Open the menu to play";
        return "Stopped. Press " + shortcuts::comboName((uint32_t)settings.shortcutComboPlayPause) + " to play";
    }

    static int64_t steadyMs() { return (int64_t)std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count(); }

    // Seek forward / back by `deltaMs`; past the end of the song it means "next song".
    void requestSeek(int64_t deltaMs) {
        if (!abOk || !stream || !now.hasCurrent() || !wantPlay) return;
        const playback::SeekResult r = playback::seekTarget(currentPositionMs(), now.current().durationMs, deltaMs);
        if (r.kind == playback::SeekResult::NextTrack) { pendingNav = End::Skipped; return; }
        seekTargetMs = r.ms;
        pendingNav = End::Seek;
    }

    // The plugin's own favourites (kept on the SD card).
    void toggleFavorite() {
        if (!now.hasCurrent()) { notify("Nothing is playing"); return; }
        const TrackInfo& t = now.current();
        picker::Song s;
        s.id = t.id; s.name = t.name; s.artist = t.artist; s.album = t.album; s.durationMs = t.durationMs;
        const bool isFavorite = Favorites::instance().toggle(s);
        { std::lock_guard<std::mutex> lock(self.mu_); self.status_.favorite = isFavorite; }
        notify(std::string(isFavorite ? "Added to favorites: " : "Removed from favorites: ") + picker::clip(picker::cleanText(t.name), 48));
    }

    void takeEnqueueRequests() {
        std::vector<Player::EnqueueRequest> reqs;
        { std::lock_guard<std::mutex> lock(self.mu_); reqs.swap(self.requestEnqueue_); }
        if (!settings.enabled) return;
        for (Player::EnqueueRequest& r : reqs) {
            std::vector<Track> items;
            for (Track& t : r.tracks) if (!t.id.empty()) items.push_back(std::move(t));
            if (items.empty()) continue;
            if (!queue && !pendingQueue) {                      // nothing is queued at all: simply start with these
                std::unique_ptr<PlayQueue> q = buildQueue(items, 0, settings, (uint32_t)Clock::now().time_since_epoch().count());
                if (q) adoptRequestedQueue(std::move(q));
                continue;
            }
            if (r.next) userQueue.playNext(items); else userQueue.addToEnd(items);
            notify(std::string(r.next ? "Playing next: " : "Added to queue: ") + picker::clip(picker::joinTitle(items[0].name, items[0].artist), 44) +
                   (items.size() > 1 ? " (+" + std::to_string(items.size() - 1) + ")" : std::string()));
        }
        upNextDirty = true;
    }

    void takeSleepRequest() {
        int mode, minutes;
        { std::lock_guard<std::mutex> lock(self.mu_); mode = self.requestSleepMode_; minutes = self.requestSleepMinutes_; }
        sleep.set((playback::SleepMode)mode, minutes, steadyMs());
        notify("Sleep timer: " + playback::sleepLabel(sleep.mode, sleep.minutes, sleep.remainingMs(steadyMs())));
    }

    // The sleep timer ran out (or the song / album ended): pause, so that pressing play carries on.
    void pauseForSleep() {
        sleep.clear();
        userPaused = true;
        if (abOk && stream) AB_Audio_SetPaused(stream, true);
        notify("Sleep timer: music paused");
    }

    // What plays after a song that ended by itself (or could not be played): an added song, else the queue goes on.
    bool advanceAfterEnd() {
        upNextDirty = true;
        if (popAdded()) return true;
        playingInjected = false;
        return queue->advanceAfterEnd();
    }
    bool advanceAfterSkip() {
        upNextDirty = true;
        if (popAdded()) return true;
        playingInjected = false;
        return queue->next();
    }
    bool popAdded() {
        Track next;
        if (!userQueue.popFront(next)) return false;
        injected = std::move(next);
        playingInjected = true;
        return true;
    }

    // The "Pick music" menu asked for a song / album: build its queue now, switch to it at the next safe point.
    void takePlayRequest() {
        std::vector<Track> tracks;
        int index = 0;
        {
            std::lock_guard<std::mutex> lock(self.mu_);
            tracks.swap(self.requestTracks_);
            index = (int)self.requestIndex_;
        }
        if (!settings.enabled) { BGM_LOG("pick music: the plugin is switched off, request ignored"); return; }
        std::unique_ptr<PlayQueue> q = buildQueue(std::move(tracks), index, settings, (uint32_t)Clock::now().time_since_epoch().count());
        if (!q) { BGM_LOG("pick music: nothing playable in the request"); return; }
        BGM_LOG("pick music: %u tracks, starting with '%s'", (unsigned)q->size(), q->current().name.c_str());
        adoptRequestedQueue(std::move(q));
    }

    void adoptRequestedQueue(std::unique_ptr<PlayQueue> q) {
        pendingQueue = std::move(q);
        wantPlay = true; userPaused = false;
        if (abOk && stream) AB_Audio_SetPaused(stream, false);
        pendingNav = End::Replaced;         // makes the track that is streaming now stop
    }

    // ---- where we are in the audible song ----
    int64_t currentPositionMs() {
        if (!abOk || !stream || !now.hasCurrent()) return 0;
        AB_StreamInfo info; info.struct_size = sizeof(info);
        return AB_Audio_GetInfo(stream, &info) >= 0 ? now.positionMs(info.played_frames) : 0;
    }
    // Called from every wait: keeps the settings fresh, announces songs when they are HEARD, saves the session.
    void tick() {
        pullSettings();
        pollCommands();
        if (abOk && stream) {
            AB_StreamInfo info;
            info.struct_size = sizeof(info);
            if (AB_Audio_GetInfo(stream, &info) >= 0) {
                TrackInfo t;
                if ((info.played_frames > 0 || info.playing) && now.poll(info.played_frames, t)) onAudible(t);   // only once something really plays
                if (Clock::now() - lastSave > std::chrono::seconds(kSaveIntervalSeconds)) { saveSession(info.played_frames); }
            }
        }
        updateProgress();
    }

    // Twice a second: the position for the in-menu player, the play count (a song counts once it was heard for 30 seconds),
    // the sleep timer, and the permanent notification.
    void updateProgress() {
        const Clock::time_point t = Clock::now();
        if (t - lastProgressTick < std::chrono::milliseconds(500)) return;
        lastProgressTick = t;
        const int64_t pos = currentPositionMs();
        const bool paused = userPaused || !wantPlay;
        const int64_t clockMs = steadyMs();
        if (now.hasCurrent() && !paused && !playCounted) {            // listening time of the audible song
            heardMs += (int64_t)std::chrono::duration_cast<std::chrono::milliseconds>(t - lastHeardAt).count();
            if (Plays::counts(heardMs, now.current().durationMs)) {
                playCounted = true;
                Track c;
                c.id = now.current().id; c.name = now.current().name; c.artist = now.current().artist; c.album = now.current().album; c.durationMs = now.current().durationMs;
                Plays::instance().record(c);
            }
        }
        lastHeardAt = t;
        if (sleep.expired(clockMs)) pauseForSleep();
        std::vector<std::string> upNextNow;
        const bool rebuildUpNext = upNextDirty;
        if (rebuildUpNext) {
            upNextDirty = false;
            upNextNow = queue ? playback::upNext(userQueue, queue->size(), [this](size_t i) -> const Track& { return queue->at(i); }, queue->position(), 6)
                              : playback::upNext(userQueue, std::vector<Track>(), 0, 6);
        }
        const bool favorite = now.hasCurrent() && Favorites::instance().contains(now.current().id);
        {
            std::lock_guard<std::mutex> lock(self.mu_);
            self.status_.positionMs = pos;
            self.status_.durationMs = now.hasCurrent() ? now.current().durationMs : 0;
            self.status_.favorite = favorite;
            self.status_.addedCount = userQueue.size();
            self.status_.sleepMode = (int)sleep.mode;
            self.status_.sleepMinutes = sleep.minutes;
            self.status_.sleepRemainingMs = sleep.remainingMs(clockMs);
            if (rebuildUpNext) self.status_.upNext = std::move(upNextNow);
        }
        publishNotification();
    }

    void publishNotification() {
        if (!self.statusNotifier_) return;
        const bool want = settings.statusNotification && settings.enabled;
        if (!want) { removeNotification(); return; }
        const std::string text = view::notificationText(self.status(), settings.notificationParts);
        if (!notificationShown || text != shownNotification) {
            self.statusNotifier_(text.c_str());
            notificationShown = true;
            shownNotification = text;
        }
    }
    void removeNotification() {
        if (!notificationShown) return;
        if (self.statusNotifier_) self.statusNotifier_(nullptr);
        notificationShown = false;
        shownNotification.clear();
    }

    void onAudible(const TrackInfo& t) {
        BGM_LOG("now playing (audible): %s", t.name.c_str());
        {
            std::lock_guard<std::mutex> lock(self.mu_);
            self.status_.title = t.name;
            self.status_.artist = t.artist;
            self.status_.album = t.album;
            self.status_.positionMs = 0;
            self.status_.durationMs = t.durationMs;
            self.status_.state = PlayerStatus::State::Playing;
            self.status_.message = "Playing";
            self.status_.favorite = Favorites::instance().contains(t.id);
        }
        upNextDirty = true;
        // The same song audible again after a seek is not a new song and not a new play.
        const bool sameTrackAgain = t.id == audibleId && (t.startOffsetMs > 0 || seekPending);
        seekPending = false;
        audibleId = t.id;
        if (settings.trackToast && !sameTrackAgain) notify(toastText(t));
        if (!sameTrackAgain) { playCounted = false; heardMs = 0; lastHeardAt = Clock::now(); }
        saveSession(0);
    }

    // The plugin's state file: the queue around the audible song and the position in it.
    void saveSession(uint64_t playedFrames) {
        lastSave = Clock::now();
        if (!queue) return;
        Session s = windowSession(*queue, now.hasCurrent() ? now.current().id : std::string());
        if (s.tracks.empty()) return;
        if (now.hasCurrent()) {
            AB_StreamInfo info; info.struct_size = sizeof(info);
            uint64_t played = playedFrames;
            if (!played && abOk && stream && AB_Audio_GetInfo(stream, &info) >= 0) played = info.played_frames;
            s.positionMs = now.positionMs(played);
        }
        bgm::saveSession(kPluginStatePath, s);
    }

    // Sleeps `ms` in short slices, staying responsive. Returns false if the thread should stop.
    bool wait(int ms) {
        for (int left = ms; left > 0 && !quit(); left -= 50) {
            sleepMs(left < 50 ? left : 50);
            tick();
        }
        return !quit();
    }


    // Chooses what to play when nothing is queued: where the last session stopped, or a random mix of all the music.
    bool loadQueue() {
        const std::string root = musicRoot(settings.musicFolder);
        Session own;
        const bool haveOwn = loadSession(kPluginStatePath, own);
        const uint32_t seed = (uint32_t)Clock::now().time_since_epoch().count();
        const StartKind kind = chooseStart(settings, haveOwn);
        BGM_LOG("queue source: %d (saved session %d)", (int)kind, haveOwn ? 1 : 0);
        resumeMs = 0;
        if (kind == StartKind::OwnSession) {
            queue = buildQueue(std::move(own.tracks), own.index, settings, seed);
            resumeMs = own.positionMs;
        }
        if (!queue) {
            std::vector<Track> tracks;
            std::string err;
            if (!scan::sampleTracks(root, 300, seed, tracks, err)) {
                BGM_LOG("music folder '%s': %s", root.c_str(), err.c_str());
                status(PlayerStatus::State::Problem, "Can't open the folder \"" + settings.musicFolder + "\" on the SD card");
                return false;
            }
            queue = buildQueue(std::move(tracks), 0, settings, seed);
            resumeMs = 0;
        }
        if (!queue) {
            status(PlayerStatus::State::Problem, "No songs found in \"" + settings.musicFolder + "\" (MP3, FLAC, WAV, OGG)");
            return false;
        }
        return true;
    }

    End streamTrack(TrackInfo track) {
        BGM_LOG("track: '%s' (start at %lld ms)", track.name.c_str(), (long long)track.startOffsetMs);
        AudioFile file;
        std::string err;
        if (!file.open(musicRoot(settings.musicFolder) + "/" + track.id, err)) {
            BGM_LOG("could not open '%s': %s", track.name.c_str(), err.c_str());
            return quit() ? End::Quit : End::Failed;
        }
        if (file.durationMs() > 0) track.durationMs = file.durationMs();      // only known once the file was opened
        if (track.startOffsetMs > 0 && !file.seekMs(track.startOffsetMs)) track.startOffsetMs = 0;
        BGM_LOG("opened: %d Hz, %d ch, %lld ms", file.sampleRate(), file.channels(), (long long)file.durationMs());
        StereoResampler resampler;
        resampler.configure(file.sampleRate(), file.channels(), kOutRate);
        std::vector<int16_t> raw(kReadFrames * (size_t)file.channels());
        std::vector<int16_t> pcm;
        pcm.reserve(kReadFrames * 2 * 2);
        int64_t decodedFrames48 = 0;       // frames produced for this song (at 48 kHz)
        bool announced = false;
        bool wasPaused = false;
        End result = End::Finished;

        auto elapsedMs = [&]() { return track.startOffsetMs + decodedFrames48 * 1000 / kOutRate; };
        Clock::time_point lastProgress = Clock::now();
        bool loggedFirstSubmit = false;

        for (;;) {
            tick();
            const End c = takeNav();
            if (quit()) { result = End::Quit; break; }
            if (c == End::Skipped || c == End::Previous || c == End::Replaced || c == End::Seek) { result = c; break; }
            if (!wantPlay || userPaused || !settings.enabled) {
                if (!wasPaused) { wasPaused = true; status(PlayerStatus::State::Paused, "Paused"); }
                sleepMs(50);
                continue;
            }
            if (wasPaused) { wasPaused = false; status(PlayerStatus::State::Playing, "Playing"); }

            const size_t got = file.read(raw.data(), kReadFrames);
            if (got == 0) break;                                   // the end of the song
            pcm.clear();
            resampler.process(raw.data(), got, pcm);
            const int outFrames = (int)(pcm.size() / 2);
            if (outFrames <= 0) continue;

            if (!announced) {                       // the first samples of this song: remember where it starts in the stream of audio
                AB_StreamInfo info; info.struct_size = sizeof(info);
                if (AB_Audio_GetInfo(stream, &info) >= 0) {
                    now.trackQueued(info.played_frames + info.queued_frames, track);
                    announced = true;
                }
            }
            const int16_t* data = pcm.data();
            int left = outFrames;
            while (left > 0 && !quit()) {            // back-pressure: the ring is the buffer, wait for room
                uint32_t took = 0;
                const AB_Result r = AB_Audio_Submit(stream, data, (uint32_t)left, &took);
                if (r == AB_ERR_BAD_HANDLE || r == AB_ERR_UNAVAILABLE) { BGM_LOG("audio stream is gone (application ending): stopping"); result = End::Quit; left = 0; break; }
                if (r < 0) { BGM_LOG("Submit failed: %s", AB_ResultToString(r)); result = End::Failed; left = 0; break; }
                data += (size_t)took * 2;
                left -= (int)took;
                submittedTotal += took;
                if (!loggedFirstSubmit && took > 0) { loggedFirstSubmit = true; BGM_LOG("first audio handed to AudioBridge (%u frames accepted)", (unsigned)took); }
                if (Clock::now() - lastProgress > std::chrono::seconds(2)) {     // progress line: is the audio actually being consumed?
                    lastProgress = Clock::now();
                    AB_StreamInfo pi; pi.struct_size = sizeof(pi);
                    AB_Status ps; ps.struct_size = sizeof(ps);
                    if (AB_Audio_GetInfo(stream, &pi) >= 0 && AB_GetStatus(&ps) >= 0) {
                        if (ps.output_state != AB_OUTPUT_RUNNING) status(PlayerStatus::State::Waiting, "Waiting for the game's audio");
                        BGM_LOG("progress: decoded %lld ms, ring queued=%u free=%u played=%llu playing=%u underruns=%u | output_state=%u",
                                (long long)elapsedMs(), (unsigned)pi.queued_frames, (unsigned)pi.free_frames,
                                (unsigned long long)pi.played_frames, (unsigned)pi.playing, (unsigned)pi.underruns, (unsigned)ps.output_state);
                    }
                }
                if (left > 0) {
                    tick();
                    const End c2 = takeNav();
                    if (c2 == End::Skipped || c2 == End::Previous || c2 == End::Replaced || c2 == End::Seek) { result = c2; left = 0; break; }
                    sleepMs(15);
                }
            }
            decodedFrames48 += outFrames;
            if (result != End::Finished) break;
        }
        return result;
    }

    void flushAudio() {
        if (!abOk || !stream) return;
        AB_Audio_Flush(stream);
        for (int i = 0; i < 20; i++) {              // wait for the mixer to carry it out (it only runs while the game's audio is up)
            AB_StreamInfo info; info.struct_size = sizeof(info);
            if (AB_Audio_GetInfo(stream, &info) >= 0 && info.queued_frames == 0) break;
            sleepMs(10);
        }
        now.reset();
    }

    void playLoop() {
        while (!quit()) {
            tick();
            pullSettings();
            if (!wantPlay) pendingNav = End::Finished;     // Next / Previous only mean something while playing
            if (!settings.enabled || !wantPlay) { status(PlayerStatus::State::Idle, settings.enabled ? stoppedMessage() : std::string("Off")); sleepMs(100); continue; }
            if (pendingQueue) {
                queue = std::move(pendingQueue);
                pendingQueue.reset();
                userQueue.clear(); playingInjected = false; upNextDirty = true;   // "play now" replaces everything
                resumeMs = 0; failures = consecutiveSkips = 0;
                pendingNav = End::Finished;
            }
            if (!queue) {
                status(PlayerStatus::State::Connecting, "Finding your music...");
                if (!loadQueue()) { if (!wait(15000)) return; continue; }
            }
            const Track& it = playingInjected ? injected : queue->current();
            const std::string finishedAlbum = it.album;     // (a copy: `it` changes when the queue moves on)
            TrackInfo ti;
            ti.id = it.id; ti.name = it.name; ti.artist = it.artist; ti.album = it.album; ti.durationMs = it.durationMs;
            ti.startOffsetMs = resumeMs;
            status(PlayerStatus::State::Connecting, "Loading " + it.name);
            const End e = streamTrack(ti);
            switch (e) {
                case End::Quit: return;
                case End::Finished:
                    failures = consecutiveSkips = 0; resumeMs = 0;
                    if (!advanceAfterEnd()) {
                        wantPlay = false; queue.reset(); sleep.clear();
                        status(PlayerStatus::State::Idle, "End of queue");
                    } else if (sleep.pauseAfterSong(finishedAlbum, playingInjected ? injected.album : queue->current().album, false)) {
                        pauseForSleep();       // the next song is loaded and waits: play carries on from there
                    }
                    break;
                case End::Seek:
                    failures = consecutiveSkips = 0;
                    resumeMs = seekTargetMs;
                    seekPending = true;
                    flushAudio();              // the same song goes on at the new place (not a new play)
                    break;
                case End::Replaced:
                    failures = consecutiveSkips = 0; resumeMs = 0;
                    flushAudio();      // the picked queue is adopted at the top of the loop
                    break;
                case End::Skipped:
                    failures = consecutiveSkips = 0; resumeMs = 0;
                    flushAudio();
                    if (!advanceAfterSkip()) { /* last track: restart the queue */ queue.reset(); }
                    break;
                case End::Previous: {
                    int64_t pos = 0;
                    AB_StreamInfo info; info.struct_size = sizeof(info);
                    if (abOk && stream && AB_Audio_GetInfo(stream, &info) >= 0) pos = now.positionMs(info.played_frames);
                    failures = consecutiveSkips = 0; resumeMs = 0;
                    flushAudio();
                    if (!playingInjected && pos <= 3000) { queue->previous(); upNextDirty = true; }   // within 3 s: the previous song; later: restart this one
                    break;
                }
                case End::Failed:                                  // the file could not be opened or read: try the next song
                    consecutiveSkips++;
                    resumeMs = 0;
                    if (consecutiveSkips >= 10) {                  // everything fails: the card was taken out, or the files are not songs
                        status(PlayerStatus::State::Problem, "None of the songs can be played");
                        wantPlay = false; queue.reset(); consecutiveSkips = 0;
                    } else {
                        status(PlayerStatus::State::Waiting, "Skipped a song that can't be played");
                        if (!advanceAfterEnd()) queue.reset();
                    }
                    break;
            }
        }
    }

    void waitForGameAudio() {
        // Do not compete with the game while it is loading: begin only once its audio engine is up (plus a short grace).
        for (int i = 0; !quit() && i < 7200; i++) {
            AB_Status st; st.struct_size = sizeof(st);
            if (AB_GetStatus(&st) >= 0 && st.output_state == AB_OUTPUT_RUNNING) break;
            tick();
            sleepMs(500);
        }
        wait(3000);
    }

    void run() {
        settings = self.settings();
        seenSettingsGen = self.settingsGen_.load();
        // While the plugin is switched off it holds no audio resources at all; switching it on in the menu wakes it up.
        bool wokeFromOff = false;
        while (!quit() && !self.settings().enabled) { status(PlayerStatus::State::Off, "Off"); sleepMs(500); wokeFromOff = true; }
        if (quit()) return;
        settings = self.settings();
        seenSettingsGen = self.settingsGen_.load();
        const AB_Result r = AB_Init("SD background music");
        if (r < 0) {
            BGM_LOG("AudioBridge unavailable: %s", AB_ResultToString(r));
            status(PlayerStatus::State::Problem, r == AB_ERR_UNAVAILABLE ? "AudioBridge module not installed" : "AudioBridge: incompatible version");
            return;
        }
        abOk = true;
        BGM_LOG("AudioBridge ok (module %u.%u); plugin enabled=%d volume=%d", AB_VERSION_MAJOR(AB_GetVersion()), AB_VERSION_MINOR(AB_GetVersion()), settings.enabled ? 1 : 0, settings.volume);
        if (!createStream()) { status(PlayerStatus::State::Problem, "Audio stream could not be created"); AB_Shutdown(); return; }
        wasEnabled = settings.enabled;
        wantPlay = settings.enabled && (settings.startOnGameLaunch || wokeFromOff);
        BGM_LOG("ready: autostart=%d, waiting for play or autostart", wantPlay ? 1 : 0);
        status(PlayerStatus::State::Idle, settings.enabled ? stoppedMessage() : std::string("Off"));
        if (wantPlay) waitForGameAudio();
        playLoop();
        removeNotification();
        saveSession(0);
        if (stream) AB_Audio_DestroyStream(stream);
        AB_Shutdown();
    }
};

Player& Player::instance() { static Player p; return p; }

shortcuts::Config Player::shortcutConfig() const {
    std::lock_guard<std::mutex> lock(mu_);
    return shortcuts::makeConfig(settings_);
}

void Player::setStatus(PlayerStatus::State st, const std::string& msg) {
    std::lock_guard<std::mutex> lock(mu_);
    status_.state = st;
    status_.message = msg;
    if (st == PlayerStatus::State::Off || st == PlayerStatus::State::Idle) { /* keep the last title visible */ }
}

void Player::start(const Settings& initial) {
    if (running_.load()) return;
    if (thread_.joinable()) thread_.join();      // a worker that ended by itself (application ended first) must be joined
    { std::lock_guard<std::mutex> lock(mu_); settings_ = initial; status_ = PlayerStatus(); status_.state = PlayerStatus::State::Idle; }
    quit_ = false;
    running_ = true;
    thread_ = std::thread([this] {
        Impl impl(*this);
        impl.run();
        running_ = false;
    });
}

void Player::stop() {
    if (!thread_.joinable()) return;
    quit_ = true;
    thread_.join();
    running_ = false;
}

void Player::updateSettings(const Settings& s) {
    { std::lock_guard<std::mutex> lock(mu_); settings_ = s; }
    settingsGen_++;
}

Settings Player::settings() const { std::lock_guard<std::mutex> lock(mu_); return settings_; }
PlayerStatus Player::status() const { std::lock_guard<std::mutex> lock(mu_); return status_; }

void Player::post(Command c) {
    unsigned bit = 0;
    switch (c) {
        case Command::PlayPause: bit = kPlayPause; break;
        case Command::Play: bit = kPlay; break;
        case Command::Pause: bit = kPause; break;
        case Command::Next: bit = kNext; break;
        case Command::Previous: bit = kPrev; break;
        case Command::VolumeUp: bit = kVolUp; break;
        case Command::VolumeDown: bit = kVolDown; break;
        case Command::SeekBack: bit = kSeekBack; break;
        case Command::SeekForward: bit = kSeekFwd; break;
        case Command::ToggleFavorite: bit = kFavorite; break;
    }
    commandBits_.fetch_or(bit);
}

void Player::enqueue(std::vector<Track> tracks, bool playNext) {
    if (!running_.load() || tracks.empty()) return;
    {
        std::lock_guard<std::mutex> lock(mu_);
        EnqueueRequest r;
        r.tracks = std::move(tracks);
        r.next = playNext;
        requestEnqueue_.push_back(std::move(r));
        if (requestEnqueue_.size() > 20) requestEnqueue_.erase(requestEnqueue_.begin());
    }
    commandBits_.fetch_or(kEnqueueRequest);
}

void Player::clearAdded() {
    if (running_.load()) commandBits_.fetch_or(kClearAdded);
}

void Player::setSleepTimer(playback::SleepMode mode, int minutes) {
    if (!running_.load()) return;
    {
        std::lock_guard<std::mutex> lock(mu_);
        requestSleepMode_ = (int)mode;
        requestSleepMinutes_ = minutes;
    }
    commandBits_.fetch_or(kSleepRequest);
}

void Player::playTracks(std::vector<Track> tracks, size_t startIndex) {
    if (!running_.load() || tracks.empty()) return;
    {
        std::lock_guard<std::mutex> lock(mu_);
        requestTracks_ = std::move(tracks);
        requestIndex_ = startIndex;
    }
    commandBits_.fetch_or(kPlayRequest);
}

} // namespace bgm
