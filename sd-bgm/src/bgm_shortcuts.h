// bgm_shortcuts.h -- the plugin's button shortcuts as plain logic (no wut: tested on a PC by test_bgm_shortcuts.cpp).
//
// Every action (play/pause, next, previous, volume up/down) has its OWN button combination, chosen freely in the menu by
// pressing the buttons (default: ZL + ZR + A / Right / Left / Up / Down). A combination fires when all its buttons are
// held and one of them has just been pressed.
//
// What the game gets is a setting (Settings::shortcuts / shortcutsBlockGame):
//   off                    nothing happens
//   on, game gets them too the pad data of the game is not touched (the default)
//   on, hidden from game   while a combination is held, its buttons are removed from the pad data the game receives and
//                          stay hidden until they are let go; the game is told that a button it already saw going down
//                          was released, so it never gets stuck.
//
// The Capture is the "press the buttons you want" helper of the menu: the pad hook feeds it the raw buttons.
#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <string>

#include "bgm_config.h"

namespace bgm {
namespace shortcuts {

// The GamePad's button bits (the same values as VPAD_BUTTON_* in wut's vpad/input.h).
constexpr uint32_t kA = 0x8000, kB = 0x4000, kX = 0x2000, kY = 0x1000;
constexpr uint32_t kLeft = 0x0800, kRight = 0x0400, kUp = 0x0200, kDown = 0x0100;
constexpr uint32_t kZL = 0x0080, kZR = 0x0040, kL = 0x0020, kR = 0x0010;
constexpr uint32_t kPlus = 0x0008, kMinus = 0x0004;
constexpr uint32_t kStickR = 0x00020000, kStickL = 0x00040000;
constexpr uint32_t kTV = 0x00010000;

constexpr uint32_t kCapturable = kA | kB | kX | kY | kLeft | kRight | kUp | kDown | kZL | kZR | kL | kR | kPlus | kMinus | kStickR | kStickL | kTV;
constexpr uint32_t kMenuCombo = kL | kDown | kMinus;   // opens the Aroma plugin menu: a shortcut made only of these would break it
constexpr int kMaxButtons = 4;

constexpr uint32_t kDefaultPlayPause = kZL | kZR | kA;
constexpr uint32_t kDefaultNext = kZL | kZR | kRight;
constexpr uint32_t kDefaultPrevious = kZL | kZR | kLeft;
constexpr uint32_t kDefaultVolumeUp = kZL | kZR | kUp;
constexpr uint32_t kDefaultVolumeDown = kZL | kZR | kDown;
constexpr uint32_t kDefaultSeekBack = kZL | kZR | kL;
constexpr uint32_t kDefaultSeekForward = kZL | kZR | kR;
constexpr uint32_t kDefaultFavorite = kZL | kZR | kY;

inline int countBits(uint32_t v) { int n = 0; for (; v; v &= v - 1) n++; return n; }

// A usable combination: only buttons that can be read, 1 to 4 of them, and not made only of the buttons that open the menu.
inline bool validCombo(uint32_t m) {
    return m != 0 && (m & ~kCapturable) == 0 && countBits(m) <= kMaxButtons && (m & ~kMenuCombo) != 0;
}

struct Name { uint32_t bit; const char* text; };
// In the order they are written: modifiers first, then the face buttons, then the D-pad.
constexpr Name kNames[] = {
    {kZL, "ZL"}, {kZR, "ZR"}, {kL, "L"}, {kR, "R"}, {kTV, "TV"}, {kPlus, "+"}, {kMinus, "-"},
    {kStickL, "Left stick click"}, {kStickR, "Right stick click"},
    {kX, "X"}, {kY, "Y"}, {kA, "A"}, {kB, "B"}, {kUp, "Up"}, {kDown, "Down"}, {kLeft, "Left"}, {kRight, "Right"},
};

// "ZL + ZR + A"; "(none)" for no buttons.
inline std::string comboName(uint32_t m) {
    std::string out;
    for (const Name& n : kNames)
        if (m & n.bit) { if (!out.empty()) out += " + "; out += n.text; }
    return out.empty() ? std::string("(none)") : out;
}

enum class Action { None, PlayPause, Next, Previous, VolumeUp, VolumeDown, SeekBack, SeekForward, Favorite };
constexpr int kActionCount = 8;

// The combinations in force (settings -> makeConfig).
struct Config {
    bool enabled = false;
    bool blockFromGame = false;
    struct Entry { uint32_t combo = 0; Action action = Action::None; } entries[kActionCount];
};

// Does any shortcut in force use the TV button? Then the system's TV menu (which the TV button opens) must be switched off.
inline bool usesTvButton(const Config& c) {
    if (!c.enabled) return false;
    for (const Config::Entry& e : c.entries) if (e.action != Action::None && (e.combo & kTV)) return true;
    return false;
}

inline void sanitizeShortcuts(Settings& s) {
    if (!validCombo((uint32_t)s.shortcutComboPlayPause)) s.shortcutComboPlayPause = (int)kDefaultPlayPause;
    if (!validCombo((uint32_t)s.shortcutComboNext)) s.shortcutComboNext = (int)kDefaultNext;
    if (!validCombo((uint32_t)s.shortcutComboPrevious)) s.shortcutComboPrevious = (int)kDefaultPrevious;
    if (!validCombo((uint32_t)s.shortcutComboVolumeUp)) s.shortcutComboVolumeUp = (int)kDefaultVolumeUp;
    if (!validCombo((uint32_t)s.shortcutComboVolumeDown)) s.shortcutComboVolumeDown = (int)kDefaultVolumeDown;
    if (!validCombo((uint32_t)s.shortcutComboSeekBack)) s.shortcutComboSeekBack = (int)kDefaultSeekBack;
    if (!validCombo((uint32_t)s.shortcutComboSeekForward)) s.shortcutComboSeekForward = (int)kDefaultSeekForward;
    if (!validCombo((uint32_t)s.shortcutComboFavorite)) s.shortcutComboFavorite = (int)kDefaultFavorite;
}

// Two actions with exactly the same combination: only the first keeps it.
inline Config makeConfig(const Settings& s) {
    Config c;
    c.enabled = s.shortcuts;
    c.blockFromGame = s.shortcutsBlockGame;
    const uint32_t wanted[kActionCount] = {(uint32_t)s.shortcutComboPlayPause, (uint32_t)s.shortcutComboNext, (uint32_t)s.shortcutComboPrevious,
                                           (uint32_t)s.shortcutComboVolumeUp, (uint32_t)s.shortcutComboVolumeDown,
                                           (uint32_t)s.shortcutComboSeekBack, (uint32_t)s.shortcutComboSeekForward, (uint32_t)s.shortcutComboFavorite};
    const Action acts[kActionCount] = {Action::PlayPause, Action::Next, Action::Previous, Action::VolumeUp, Action::VolumeDown,
                                       Action::SeekBack, Action::SeekForward, Action::Favorite};
    for (int i = 0; i < kActionCount; i++) {
        bool dup = false;
        for (int k = 0; k < i; k++) if (c.entries[k].combo == wanted[i]) dup = true;
        if (!validCombo(wanted[i]) || dup) continue;
        c.entries[i].combo = wanted[i];
        c.entries[i].action = acts[i];
    }
    return c;
}

struct Filter {
    uint32_t blocked = 0;                // buttons hidden from the game until they are let go
    uint32_t gameDown = 0;               // buttons the game currently sees as held

    struct Result {
        Action action = Action::None;    // what to do (at most one per sample: the combination with the most buttons)
        uint32_t hideHold = 0;           // remove these bits from `hold` and `trigger` of this sample ...
        uint32_t hideTrigger = 0;
        uint32_t releaseHide = 0;        // ... remove these from `release` (the game never saw them go down) ...
        uint32_t releaseAdd = 0;         // ... and add these (the game saw them go down, now they are hidden)
    };

    // Feed the samples of one read, OLDEST first.
    Result step(const Config& c, uint32_t hold, uint32_t trigger, uint32_t release) {
        const uint32_t prevBlocked = blocked, prevDown = gameDown;
        blocked &= hold;                                   // a button that was let go is visible again
        Result r;
        if (c.enabled) {
            uint32_t engaged = 0;
            int bestBits = 0;
            for (const Config::Entry& e : c.entries) {
                if (e.action == Action::None || (hold & e.combo) != e.combo) continue;
                engaged |= e.combo;
                const int bits = countBits(e.combo);
                if ((trigger & e.combo) && bits > bestBits) { bestBits = bits; r.action = e.action; }
            }
            if (c.blockFromGame) blocked |= hold & engaged;
        }
        const uint32_t visible = hold & ~blocked;
        r.hideHold = hold & blocked;
        r.hideTrigger = trigger & blocked;
        r.releaseHide = release & ~prevDown & (prevBlocked | blocked);
        r.releaseAdd = prevDown & ~visible & hold & ~release;
        gameDown = visible;
        return r;
    }

    // Applies a result to one sample of the game's pad data.
    static void apply(const Result& r, uint32_t& hold, uint32_t& trigger, uint32_t& release) {
        hold &= ~r.hideHold;
        trigger &= ~r.hideTrigger;
        release = (release & ~r.releaseHide) | r.releaseAdd;
    }
};

// "Press the buttons you want": the menu starts it, the pad hook feeds it every sample, the menu collects the result.
class Capture {
public:
    enum State { Idle = 0, WaitRelease, Armed, Recording, Done };

    void begin() { pressed_ = 0; result_ = 0; feeds_ = 0; state_ = WaitRelease; }
    void cancel() { state_ = Idle; }
    State state() const { return (State)state_.load(); }
    bool listening() const { const int s = state_.load(); return s == WaitRelease || s == Armed || s == Recording; }
    uint32_t pressed() const { return pressed_.load(); }
    // The finished combination (0 if there is none yet); ends the capture.
    uint32_t takeResult() {
        if (state_.load() != Done) return 0;
        const uint32_t r = result_.load();
        state_ = Idle;
        return r;
    }

    // Raw buttons of one sample. Returns true while capturing: the caller hides every button from everybody then.
    bool feed(uint32_t hold) {
        const int st = state_.load();
        if (st == Idle || st == Done) return false;
        if (++feeds_ > 20000) { state_ = Idle; return false; }            // never stay on for ever (the menu was closed ...)
        const uint32_t v = hold & kCapturable;
        if (st == WaitRelease) { if (v == 0) state_ = Armed; return true; }   // the A press that started it is still down
        if (st == Armed) { if (v != 0) { pressed_ = v; state_ = Recording; } return true; }
        pressed_ = pressed_.load() | v;                                   // Recording: everything touched counts
        if (v == 0) { result_ = pressed_.load(); state_ = Done; }
        return true;
    }

private:
    std::atomic<int> state_{Idle};
    std::atomic<uint32_t> pressed_{0}, result_{0};
    std::atomic<int> feeds_{0};
};

inline Capture& capture() { static Capture c; return c; }

} // namespace shortcuts
} // namespace bgm
