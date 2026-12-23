// bgm_shortcuts_ui.cpp -- see bgm_shortcuts_ui.h.
#include "bgm_shortcuts_ui.h"

#include <memory>
#include <string>

#include "bgm_menu_line.h"
#include "bgm_shortcuts.h"

namespace bgm {

namespace {
constexpr int64_t kListenMs = 15000;         // gives up after this long without a finished combination
constexpr int64_t kNoteMs = 4000;            // how long "Saved ..." stays on the line
}

void cancelComboCapture() { shortcuts::capture().cancel(); }

void addComboLine(WUPSConfigCategory& cat, const char* name, int* value, unsigned defaultCombo, std::function<void()> changed) {
    struct Local { bool listening = false; int64_t started = 0; std::string note; int64_t noteAt = 0; };
    auto st = std::make_shared<Local>();
    menu::Line* l = menu::newLine();
    if (!l) return;
    const int64_t noNote = -kNoteMs;
    st->noteAt = noNote;

    l->text = [st, value](bool highlighted) -> std::string {
        using shortcuts::Capture;
        if (st->listening) {
            switch (shortcuts::capture().state()) {
                case Capture::WaitRelease: return "Let go of every button first...";
                case Capture::Armed: return "Now hold the buttons you want, then let go";
                default: return "Holding: " + shortcuts::comboName(shortcuts::capture().pressed());
            }
        }
        if (!st->note.empty() && menu::nowMs() - st->noteAt < kNoteMs) return st->note;
        const std::string combo = shortcuts::comboName((uint32_t)*value);
        return highlighted ? picker::marquee(combo + "     A: change   X: default", 40, menu::nowMs()) : combo;
    };

    l->canMove = [st]() { return !st->listening; };

    l->input = [st, value, defaultCombo, changed](const WUPSConfigSimplePadData& in) {
        auto note = [&](const std::string& t) { st->note = t; st->noteAt = menu::nowMs(); };
        shortcuts::Capture& cap = shortcuts::capture();
        if (st->listening) {
            const uint32_t result = cap.takeResult();
            if (result) {
                st->listening = false;
                if (shortcuts::validCombo(result)) {
                    *value = (int)result;
                    changed();
                    note("Saved: " + shortcuts::comboName(result));
                } else if ((result & ~shortcuts::kMenuCombo) == 0) {
                    note("Not allowed: that is how this menu is opened");
                } else {
                    note("Not allowed: use at most 4 buttons");
                }
            } else if (cap.state() == shortcuts::Capture::Idle || menu::nowMs() - st->started > kListenMs) {
                cap.cancel();
                st->listening = false;
                note("Nothing was pressed");
            }
            return;
        }
        if (menu::has(in.buttons_d, WUPS_CONFIG_BUTTON_A)) {
            cap.begin();
            st->listening = true;
            st->started = menu::nowMs();
        } else if (menu::has(in.buttons_d, WUPS_CONFIG_BUTTON_X)) {
            *value = (int)defaultCombo;
            changed();
            note("Back to the default: " + shortcuts::comboName(defaultCombo));
        }
    };

    l->selected = [st](bool selected) {
        if (!selected && st->listening) { shortcuts::capture().cancel(); st->listening = false; }
    };

    menu::addLine(cat.getHandle(), name, l);
}

} // namespace bgm
