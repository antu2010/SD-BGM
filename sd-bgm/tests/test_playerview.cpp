// Host tests for the in-menu player texts and the permanent notification text.
#include "../src/bgm_playerview.h"
#include "check.h"

using namespace bgm;
using namespace bgm::view;

static PlayerStatus status(PlayerStatus::State st, const char* title, const char* artist, const char* msg = "") {
    PlayerStatus s; s.state = st; s.title = title; s.artist = artist; s.message = msg; return s;
}

static void testTime() {
    CHECK_STR(formatTime(0), "0:00");
    CHECK_STR(formatTime(999), "0:00");
    CHECK_STR(formatTime(83000), "1:23");
    CHECK_STR(formatTime(600000), "10:00");
    CHECK_STR(formatTime(3723000), "1:02:03");
    CHECK_STR(formatTime(-5), "0:00");
}

static void testBar() {
    CHECK_STR(progressBar(0, 0, 8), "[........]");
    CHECK_STR(progressBar(0, 1000, 8), "[........]");
    CHECK_STR(progressBar(500, 1000, 8), "[====>...]");
    CHECK_STR(progressBar(1000, 1000, 8), "[========]");
    CHECK_STR(progressBar(5000, 1000, 8), "[========]");        // past the end is clamped
    CHECK_EQ(progressBar(123, 1000, 16).size(), (size_t)18);
    CHECK_EQ(progressBar(10, 100, 1).size(), (size_t)6);          // width has a minimum of 4
}

static void testStatus() {
    using S = PlayerStatus::State;
    CHECK_STR(describeStatus(status(S::Playing, "Song", "Band")), "Playing: Song - Band");
    CHECK_STR(describeStatus(status(S::Paused, "Song", "")), "Paused: Song");
    CHECK_STR(describeStatus(status(S::Connecting, "", "", "Finding your music...")), "Finding your music...");
    CHECK_STR(describeStatus(status(S::Idle, "Old", "Old", "End of queue")), "End of queue");   // the old title is not shown when idle
    CHECK_STR(describeStatus(PlayerStatus()), "Not running");
}

static void testNotification() {
    using S = PlayerStatus::State;
    PlayerStatus p = status(S::Playing, "Song", "Band");
    p.positionMs = 83000; p.durationMs = 225000;
    const int all = kNotifyTitle | kNotifyArtist | kNotifyState | kNotifyTime | kNotifyBar;
    CHECK_STR(notificationText(p), "Playing: Song - Band  1:23 / 3:45");                     // the default parts
    CHECK_STR(notificationText(p, all), "Playing: Song - Band  1:23 / 3:45 [===>......]");
    CHECK_STR(notificationText(p, kNotifyTitle), "Song");                                     // just the title
    CHECK_STR(notificationText(p, kNotifyTitle | kNotifyArtist), "Song - Band");
    CHECK_STR(notificationText(p, kNotifyState), "Playing");                                  // just the playback info
    CHECK_STR(notificationText(p, kNotifyState | kNotifyTime), "Playing  1:23 / 3:45");
    CHECK_STR(notificationText(p, kNotifyTime | kNotifyBar), "1:23 / 3:45 [===>......]");
    CHECK_STR(notificationText(p, kNotifyBar), "[===>......]");
    CHECK_STR(notificationText(p, kNotifyTitle | kNotifyTime), "Song  1:23 / 3:45");
    CHECK_STR(notificationText(p, kNotifyArtist), "Band");
    PlayerStatus q = status(S::Paused, "Song", "Band"); q.positionMs = 5000;                   // length unknown
    CHECK_STR(notificationText(q, kNotifyState | kNotifyTitle | kNotifyTime), "Paused: Song  0:05 / ?:??");
    CHECK_STR(notificationText(status(S::Connecting, "", "", "Connecting..."), all), "Music: Connecting...");
    CHECK_STR(notificationText(PlayerStatus(), all), "Music: off");
    // too long: the song is cut, the state and the time stay
    PlayerStatus l = status(S::Playing, std::string(200, 'x').c_str(), "Band"); l.positionMs = 83000; l.durationMs = 225000;
    const std::string longText = notificationText(l, all);
    CHECK(longText.size() <= 96);
    CHECK(longText.find("...") != std::string::npos);
    CHECK(longText.rfind("1:23 / 3:45 [===>......]") == longText.size() - 24);
    CHECK(longText.find("Playing: ") == 0);
    CHECK_STR(notificationText(status(S::Playing, "A\nB", ""), kNotifyTitle | kNotifyState), "Playing: A B");     // never a line break
}

int main() {
    testTime(); testBar(); testStatus(); testNotification();
    return check::finish("test_playerview");
}
