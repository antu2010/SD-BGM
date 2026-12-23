// bgm_player_ui.h -- the in-menu music player: what is playing, a progress bar and the controls.
//
//   Music player
//     Song      title (updates live while the menu is open)
//     Artist    artist - album
//     Time      1:23 / 3:45  [=====>..........]
//     Controls  A = play / pause, Left = previous song, Right = next song
//     Seek      Left / Right = back / forward by the seek step (10 s)
//     Favorite  A = add / remove the song from the plugin's favourites
//     Sleep timer  Left / Right = off, 15 ... 120 min, end of song, end of album
//   (the menu adds Volume, Shuffle and Repeat below, they are normal items)
#pragma once

#include <wups/config/WUPSConfigCategory.h>

namespace bgm {
// Adds the four lines above to `cat`. Throws like WUPSConfigCategory (the caller has a try/catch).
void addPlayerLines(WUPSConfigCategory& cat);
// The "Up next" screen: the songs you added, then what the queue plays after the current song.
void addUpNextLines(WUPSConfigCategory& cat);
}
