// bgm_paths.h -- where the plugin's files live: <SD>/wiiu/apps/sdbgm/ (settings, saved session, favorites, play counts, log).
// The music itself is in <SD>/<musicFolder> ("music" by default, see Settings::musicFolder).
//
// BGM_SD_ROOT is how a WUPS plugin reaches the SD card through wut's devoptab ("fs:/vol/external01"). Override with
// -DBGM_SD_ROOT=\"...\" if your setup mounts it differently.
#pragma once

#include <string>

#ifndef BGM_SD_ROOT
#define BGM_SD_ROOT "fs:/vol/external01"
#endif

#define BGM_DIR BGM_SD_ROOT "/wiiu/apps/sdbgm"

namespace bgm {
constexpr const char* kSdRoot = BGM_SD_ROOT;
constexpr const char* kPluginSettingsPath = BGM_DIR "/sdbgm_plugin.json";   // the plugin's settings
constexpr const char* kPluginStatePath = BGM_DIR "/sdbgm_state.json";       // the saved session (what was queued, where it stopped)
constexpr const char* kFavoritesPath = BGM_DIR "/sdbgm_favorites.json";
constexpr const char* kPlaysPath = BGM_DIR "/sdbgm_plays.json";

// The full path of the music folder for a Settings::musicFolder ("music" -> "fs:/vol/external01/music").
inline std::string musicRoot(const std::string& folder) { return std::string(kSdRoot) + "/" + folder; }
} // namespace bgm
