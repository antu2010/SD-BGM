// Tests for the plugin's settings file (bgm_config): defaults, clamping, the music folder, saving without losing anything.
#include <cstdio>
#include <fstream>
#include <sstream>
#include <sys/stat.h>

#include "../src/bgm_config.h"
#include "check.h"

static void writeFile(const std::string& path, const std::string& text) { std::ofstream(path, std::ios::binary) << text; }
static std::string readFile(const std::string& path) { std::ifstream in(path, std::ios::binary); std::stringstream ss; ss << in.rdbuf(); return ss.str(); }
static const std::string D = "/tmp/sdbgm_config_test";

static void testDefaults() {
    std::string note;
    bgm::Settings s = bgm::loadSettings((D + "/none.json").c_str(), &note);   // a missing file: defaults, no complaint
    CHECK(s.enabled && s.volume == 70 && !s.shuffle && s.repeat == 0 && !s.startOnGameLaunch && s.resumePreviousSession);
    CHECK(!s.duckingEnabled && s.duckingVolume == 35 && s.output == bgm::Output::Both && !s.trackToast && s.shortcuts);
    CHECK(s.source == bgm::Source::LastSession);
    CHECK_STR(s.musicFolder, "music");
    CHECK_EQ(s.seekSeconds, 10);
    CHECK(!s.statusNotification);
    CHECK(note.empty());
}

static void testParsing() {
    bgm::Settings s = bgm::parseSettings("{\"volume\":500,\"duckingVolume\":-9,\"repeat\":\"one\",\"outputDevice\":\"gamepad\",\"enabled\":\"yes\",\"trackToast\":true}");
    CHECK_EQ(s.volume, 100); CHECK_EQ(s.duckingVolume, 0); CHECK_EQ(s.repeat, 2);
    CHECK(s.output == bgm::Output::GamePad); CHECK(s.enabled);              // "yes" is not a bool: the default is kept
    CHECK(s.trackToast);
    s = bgm::parseSettings("{\"outputDevice\":\"headphones\"}");
    CHECK(s.output == bgm::Output::Both);                                    // an unknown value: the default
    s = bgm::parseSettings("{\"source\":\"all_music\"}");
    CHECK(s.source == bgm::Source::AllMusic);
    s = bgm::parseSettings("{\"source\":\"playlist\"}");                    // a source that does not exist here
    CHECK(s.source == bgm::Source::LastSession);
    CHECK_EQ(bgm::parseSettings("{\"seekSeconds\":1}").seekSeconds, 5);
    CHECK_EQ(bgm::parseSettings("{\"seekSeconds\":500}").seekSeconds, 60);
    // ignoreTitles: only well-formed 16-digit hex ids survive (lower-cased)
    s = bgm::parseSettings("{\"ignoreTitles\":[\"0005000013374842\",\"00050000ABCDEF12\",\"nope\",42,\"123\"]}");
    CHECK_EQ(s.ignoreTitles.size(), 2u);
    CHECK_EQ(s.ignoreTitles[1], std::string("00050000abcdef12"));
    // garbage never crashes
    for (const char* bad : {"", "{", "[]", "null", "42", "{\"volume\":{}}", "\xff\xfe\x00garbage", "{\"repeat\":[1]}"}) {
        std::string n2;
        bgm::Settings g = bgm::parseSettings(bad, &n2);
        CHECK(g.volume >= 0 && g.volume <= 100);
        CHECK_STR(g.musicFolder, "music");
    }
    std::string note;
    bgm::parseSettings("{{{", &note);
    CHECK(!note.empty());
}

static void testMusicFolder() {
    CHECK_STR(bgm::cleanMusicFolder("music"), "music");
    CHECK_STR(bgm::cleanMusicFolder("Music/Rock"), "Music/Rock");
    CHECK_STR(bgm::cleanMusicFolder("/music/"), "music");                    // slashes at the ends are dropped
    CHECK_STR(bgm::cleanMusicFolder("my songs/2020"), "my songs/2020");      // spaces are fine
    // anything that could leave the music area, or is not a path, becomes the default
    for (const char* bad : {"", "/", "..", "../secret", "a/../b", "a//b", "./a", "a/.", "C:\\x", "a\\b", "x:y", "a*b", "a?b", "a|b", "a<b", "a\"b", "with\nnewline"})
        CHECK_STR(bgm::cleanMusicFolder(bad), "music");
    CHECK_STR(bgm::cleanMusicFolder(std::string(200, 'a')), "music");        // too long
    bgm::Settings s = bgm::parseSettings("{\"musicFolder\":\"../../etc\"}");
    CHECK_STR(s.musicFolder, "music");
    s = bgm::parseSettings("{\"musicFolder\":\"Tunes/Best Of\"}");
    CHECK_STR(s.musicFolder, "Tunes/Best Of");
    s = bgm::parseSettings("{\"musicFolder\":42}");
    CHECK_STR(s.musicFolder, "music");
}

static void testSaving() {
    mkdir(D.c_str(), 0777);
    const std::string p = D + "/sdbgm_plugin.json";
    std::remove(p.c_str());
    writeFile(p, "{\"volume\":10,\"futureKey\":{\"a\":[1,2,3]},\"note\":\"hand written\"}");
    bgm::Settings t = bgm::loadSettings(p.c_str());
    CHECK_EQ(t.volume, 10);
    t.volume = 55; t.trackToast = true; t.output = bgm::Output::GamePad; t.repeat = 1; t.musicFolder = "Tunes"; t.source = bgm::Source::AllMusic;
    CHECK(bgm::saveSettings(p.c_str(), t));
    const std::string after = readFile(p);
    CHECK(after.find("futureKey") != std::string::npos);                      // unknown keys are kept
    CHECK(after.find("hand written") != std::string::npos);
    bgm::Settings u = bgm::loadSettings(p.c_str());
    CHECK_EQ(u.volume, 55); CHECK(u.trackToast); CHECK(u.output == bgm::Output::GamePad); CHECK_EQ(u.repeat, 1);
    CHECK_STR(u.musicFolder, "Tunes"); CHECK(u.source == bgm::Source::AllMusic);
    writeFile(p, "{ this is not json");                                       // a malformed file is set aside, not destroyed
    CHECK(bgm::saveSettings(p.c_str(), t));
    CHECK_EQ(readFile(p + ".bad"), std::string("{ this is not json"));
    CHECK_EQ(bgm::loadSettings(p.c_str()).volume, 55);
    CHECK(!bgm::saveSettings("/nonexistent-dir/x/y.json", t));
    t.ignoreTitles = {"0005000013374842"};
    CHECK(bgm::saveSettings(p.c_str(), t));
    CHECK_EQ(bgm::loadSettings(p.c_str()).ignoreTitles.size(), 1u);
}

int main() {
    mkdir(D.c_str(), 0777);
    testDefaults(); testParsing(); testMusicFolder(); testSaving();
    return check::finish("test_config");
}
