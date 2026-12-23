// bgm_ui.h -- the plugin's settings screen, shown in Aroma's plugin configuration menu
// (GamePad: L + D-Pad Down + Minus, then pick "SD Background Music").
//
// Design goals: plain words, a handful of items, the common ones on the first page and the rest under "More
// options". The menu is drawn by the system's own plugin-menu code, so the plugin adds no rendering, no textures and
// no per-frame work: building the menu allocates a few small objects when it is opened and frees them when it closes.
#pragma once

namespace bgm {
// Registers the menu with the plugin system. Call once from INITIALIZE_PLUGIN().
void initConfigMenu();
}
