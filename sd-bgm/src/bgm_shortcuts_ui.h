// bgm_shortcuts_ui.h -- the "press the buttons you want" lines of the Shortcuts screen.
//
// One line per action, showing its combination ("ZL + ZR + A"). With the cursor on it: A = change (then hold the buttons you
// want, e.g. TV and A, and let go), X = back to the default. Everything pressed while it listens is kept from the game and
// from the menu, so no other menu item reacts. The combination is checked (see shortcuts::validCombo) before it is taken.
#pragma once

#include <functional>

#include <wups/config/WUPSConfigCategory.h>

namespace bgm {
// `value` points at the setting being edited; `changed` is called after it was changed.
void addComboLine(WUPSConfigCategory& cat, const char* name, int* value, unsigned defaultCombo, std::function<void()> changed);
// Stops listening (the menu opens / closes).
void cancelComboCapture();
}
