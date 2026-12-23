// bgm_picker_ui.h -- the "Pick music" screen inside the plugin's menu.
//
//   Pick music
//     Library   status line (loading / "41 albums" / what is playing / a problem); A = load again
//     Top 1..3  your three most played songs, always at the top; A plays it (then the other two)
//     Album     Left/Right = previous/next album, L/R = 10 at a time, hold to run; A opens the album
//     Song      Left/Right = songs of the opened album, L/R = 5 at a time; A plays the album from that song
//
// Built from custom items of WUPS's config API (WUPSConfigAPIItemOptionsV2 -- the same call WUPS's own items use), because
// the stock items cannot show a list that is read from the SD card while the menu is open.
#pragma once

#include <wups/config/WUPSConfigCategory.h>

namespace bgm {
// Adds the "Pick music" category to `root`. Throws like WUPSConfigCategory::Create (the caller has a try/catch).
void addPickerCategory(WUPSConfigCategory& root);
// The menu closed: frees the album / song / favourites lists it was showing.
void releasePickerMemory();
}
