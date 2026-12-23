// Host tests for the button shortcuts: combinations, the three modes, hiding buttons from the game, press-to-assign.
#include "../src/bgm_shortcuts.h"
#include "check.h"

using namespace bgm;
using namespace bgm::shortcuts;

static Config withMode(bool on, bool block) { Settings s; s.shortcuts = on; s.shortcutsBlockGame = block; return makeConfig(s); }

// Feeds one sample and applies the result to what the game would get; returns the action.
struct Game { uint32_t hold = 0, trigger = 0, release = 0; Action action = Action::None; };
static Game feed(Filter& f, const Config& c, uint32_t hold, uint32_t trigger, uint32_t release = 0) {
    Game g; g.hold = hold; g.trigger = trigger; g.release = release;
    const Filter::Result r = f.step(c, hold, trigger, release);
    Filter::apply(r, g.hold, g.trigger, g.release);
    g.action = r.action;
    return g;
}

static void testFiresInEveryMode() {
    for (int mode = 1; mode <= 2; mode++) {
        Config c = withMode(true, mode == 2);
        Filter f;
        CHECK(feed(f, c, kZL | kZR | kA, kA).action == Action::PlayPause);
        CHECK(feed(f, c, kZL | kZR | kRight, kRight).action == Action::Next);
        CHECK(feed(f, c, kZL | kZR | kLeft, kLeft).action == Action::Previous);
        CHECK(feed(f, c, kZL | kZR | kUp, kUp).action == Action::VolumeUp);
        CHECK(feed(f, c, kZL | kZR | kDown, kDown).action == Action::VolumeDown);
        CHECK(feed(f, c, kZL | kZR | kL, kL).action == Action::SeekBack);
        CHECK(feed(f, c, kZL | kZR | kR, kR).action == Action::SeekForward);
        CHECK(feed(f, c, kZL | kZR | kY, kY).action == Action::Favorite);
        CHECK(feed(f, c, kA, kA).action == Action::None);             // A alone: not a shortcut
        CHECK(feed(f, c, kZL | kA, kA).action == Action::None);
    }
}

static void testPassThrough() {                       // mode "the game gets the buttons too": the pad data is not touched
    Config c = withMode(true, false);
    Filter f;
    Game g = feed(f, c, kZL | kZR | kA, kA);
    CHECK(g.action == Action::PlayPause);
    CHECK_EQ(g.hold, (uint32_t)(kZL | kZR | kA));
    CHECK_EQ(g.trigger, (uint32_t)kA);
    g = feed(f, c, 0, 0, kZL | kZR | kA);
    CHECK_EQ(g.release, (uint32_t)(kZL | kZR | kA));
}

static void testBlocked() {                           // mode "hide the buttons from the game"
    Config c = withMode(true, true);
    Filter f;
    feed(f, c, kZL, kZL);                             // ZL alone is still seen by the game
    Game g = feed(f, c, kZL | kZR | kA, kZR | kA);
    CHECK(g.action == Action::PlayPause);
    CHECK_EQ(g.hold, (uint32_t)0);                    // nothing of the shortcut is visible any more
    CHECK_EQ(g.trigger, (uint32_t)0);
    CHECK((g.release & kZL) != 0);                    // the game saw ZL go down: it is told ZL is released (no stuck button)
    CHECK((g.release & (kZR | kA)) == 0);             // it never saw ZR / A go down: no release for them
    // ZR is let go first; A and ZL are still down and stay hidden
    g = feed(f, c, kZL | kA, 0, kZR);
    CHECK_EQ(g.hold, (uint32_t)0);
    CHECK_EQ(g.release, (uint32_t)0);
    // everything let go: nothing to report to the game
    g = feed(f, c, 0, 0, kZL | kA);
    CHECK_EQ(g.release, (uint32_t)0);
    // normal play again
    g = feed(f, c, kA, kA);
    CHECK_EQ(g.hold, (uint32_t)kA);
    CHECK_EQ(g.trigger, (uint32_t)kA);
}

static void testOtherButtonsUntouched() {
    Config c = withMode(true, true);
    Filter f;
    Game g = feed(f, c, kZL | kZR | kA | kX, kZL | kZR | kA);
    CHECK_EQ(g.hold, (uint32_t)kX);
}

static void testOff() {
    Config c = withMode(false, true);
    Filter f;
    Game g = feed(f, c, kZL | kZR | kA, kA);
    CHECK(g.action == Action::None);
    CHECK_EQ(g.hold, (uint32_t)(kZL | kZR | kA));
}

static void testCustomCombo() {                       // e.g. "TV + A"
    Settings s;
    s.shortcutsBlockGame = true;
    s.shortcutComboPlayPause = (int)(kTV | kA);
    Config c = makeConfig(s);
    Filter f;
    CHECK(feed(f, c, kZL | kZR | kA, kA).action == Action::None);     // the old default is gone
    Game g = feed(f, c, kTV | kA, kTV | kA);
    CHECK(g.action == Action::PlayPause);
    CHECK_EQ(g.hold, (uint32_t)0);
    // order does not matter: A first, then TV
    Filter f2;
    feed(f2, c, kA, kA);
    g = feed(f2, c, kA | kTV, kTV);
    CHECK(g.action == Action::PlayPause);
    CHECK((g.release & kA) != 0);                      // the game saw A going down, so it sees it released
    // a single button works as well
    s.shortcutComboNext = (int)kTV;
    c = makeConfig(s);
    Filter f3;
    CHECK(feed(f3, c, kTV, kTV).action == Action::Next);
}

static void testLargestComboWins() {
    Settings s;
    s.shortcutComboPlayPause = (int)(kTV | kA);
    s.shortcutComboNext = (int)(kTV | kA | kX);
    Config c = makeConfig(s);
    Filter f;
    CHECK(feed(f, c, kTV | kA | kX, kX).action == Action::Next);
    Filter g;
    CHECK(feed(g, c, kTV | kA, kA).action == Action::PlayPause);
}

static void testDuplicatesAndInvalid() {
    Settings s;
    s.shortcutComboNext = (int)s.shortcutComboPlayPause;                // the same combination twice: the first keeps it
    s.shortcutComboVolumeUp = (int)(kL | kDown | kMinus);               // opens the Aroma menu: not allowed
    sanitizeShortcuts(s);
    CHECK_EQ(s.shortcutComboVolumeUp, (int)kDefaultVolumeUp);           // put back to the default
    Config c = makeConfig(s);
    CHECK(c.entries[0].action == Action::PlayPause);
    CHECK(c.entries[1].action == Action::None);
}

static void testValid() {
    CHECK(validCombo(kA));
    CHECK(validCombo(kTV | kA));
    CHECK(validCombo(kZL | kZR | kA | kB));
    CHECK(!validCombo(0));
    CHECK(!validCombo(kZL | kZR | kA | kB | kX));                       // five buttons
    CHECK(!validCombo(0x2));                                            // HOME: not readable
    CHECK(!validCombo(kL | kDown | kMinus));
    CHECK(!validCombo(kMinus));                                         // only buttons of the menu combination
    CHECK(!validCombo(kL | kDown));
    CHECK(validCombo(kL | kR));
    CHECK(validCombo(kMinus | kPlus));
    CHECK_STR(comboName(kZL | kZR | kA), "ZL + ZR + A");
    CHECK_STR(comboName(kTV | kA), "TV + A");
    CHECK_STR(comboName(kRight | kStickR), "Right stick click + Right");
    CHECK_STR(comboName(0), "(none)");
    CHECK_EQ(countBits(kZL | kZR | kA), 3);
}

static void testTvButton() {
    Settings s;
    CHECK(!usesTvButton(makeConfig(s)));                               // the defaults do not use it: the TV menu is left alone
    s.shortcutComboPlayPause = (int)(kTV | kA);
    CHECK(usesTvButton(makeConfig(s)));                                // a shortcut with TV: the TV menu goes off
    s.shortcuts = false;
    CHECK(!usesTvButton(makeConfig(s)));                               // shortcuts switched off: back on
    s.shortcuts = true;
    s.shortcutComboPlayPause = (int)kDefaultPlayPause;                 // reset to the default: back on
    CHECK(!usesTvButton(makeConfig(s)));
    s.shortcutComboVolumeDown = (int)kTV;                              // any of the five counts
    CHECK(usesTvButton(makeConfig(s)));
    Capture c;
    CHECK(!c.listening());
    c.begin();
    CHECK(c.listening());                                              // while the menu listens for a new shortcut too
    c.feed(0); c.feed(kTV); c.feed(0);
    CHECK(!c.listening());                                             // finished: the TV menu is allowed again
}

static void testCapture() {
    Capture c;
    CHECK(!c.feed(kA));                                                // idle: not listening
    c.begin();
    CHECK(c.feed(kA));                                                 // the A that started it is still down: ignored
    CHECK(c.state() == Capture::WaitRelease);
    CHECK(c.feed(0));
    CHECK(c.state() == Capture::Armed);
    CHECK(c.feed(0));
    CHECK(c.feed(kTV));                                                // TV goes down ...
    CHECK(c.feed(kTV | kA));                                           // ... then A
    CHECK(c.state() == Capture::Recording);
    CHECK_EQ(c.pressed(), (uint32_t)(kTV | kA));
    CHECK(c.feed(kA));                                                 // TV let go first: A still counts, nothing is lost
    CHECK_EQ(c.takeResult(), (uint32_t)0);                             // not finished yet
    CHECK(c.feed(0));                                                  // all let go: finished
    CHECK(c.state() == Capture::Done);
    CHECK_EQ(c.takeResult(), (uint32_t)(kTV | kA));
    CHECK(c.state() == Capture::Idle);
    CHECK(!c.feed(kA));
    // buttons that cannot be read (HOME, SYNC) are ignored
    c.begin(); c.feed(0); c.feed(0);
    c.feed(0x2 | kB); c.feed(0);
    CHECK_EQ(c.takeResult(), (uint32_t)kB);
    // cancel
    c.begin();
    c.cancel();
    CHECK(c.state() == Capture::Idle);
    CHECK(!c.feed(kA));
    // it never listens for ever
    c.begin();
    for (int i = 0; i < 20005; i++) c.feed(kA);
    CHECK(c.state() == Capture::Idle);
}

static void testSettingsFile() {
    Settings s;
    s.shortcutsBlockGame = true;
    s.shortcutComboPlayPause = (int)(kTV | kA);
    s.notificationParts = kNotifyTitle | kNotifyBar;
    const Settings back = parseSettings(toJsonText(s));
    CHECK(back.shortcutsBlockGame);
    CHECK_EQ(back.shortcutComboPlayPause, (int)(kTV | kA));
    CHECK_EQ(back.notificationParts, (int)(kNotifyTitle | kNotifyBar));
    const Settings def;
    CHECK(def.shortcuts);
    CHECK(!def.shortcutsBlockGame);                                    // the default: the game gets the buttons too
    CHECK(!def.statusNotification);
    CHECK_EQ(def.notificationParts, 15);
    const Settings bad = parseSettings("{\"shortcutComboNext\": 7, \"notificationParts\": 0, \"shortcutComboPlayPause\": \"A\"}");
    CHECK_EQ(bad.shortcutComboNext, (int)kDefaultNext);                // invalid values fall back
    CHECK_EQ(bad.shortcutComboPlayPause, (int)kDefaultPlayPause);
    CHECK(bad.notificationParts != 0);
    CHECK_EQ(parseSettings("{\"notificationParts\": 9999}").notificationParts, (int)(9999 & kNotifyAll));
}

int main() {
    testFiresInEveryMode(); testPassThrough(); testBlocked(); testOtherButtonsUntouched(); testOff();
    testCustomCombo(); testLargestComboWins(); testDuplicatesAndInvalid(); testValid(); testTvButton(); testCapture(); testSettingsFile();
    return check::finish("test_shortcuts");
}
