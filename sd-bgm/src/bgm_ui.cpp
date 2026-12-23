// bgm_ui.cpp -- see bgm_ui.h. Uses WUPS's configuration API (wups/config_api.h and wups/config/*.h, WUPS >= 0.8):
// the menu callbacks below are the only place that API is touched. Every item applies its value immediately (so the
// music reacts while the menu is open) and the settings file is written once, when the menu closes.
#include "bgm_ui.h"

#include <wups.h>
#include <wups/config/WUPSConfigItemBoolean.h>
#include <wups/config/WUPSConfigItemIntegerRange.h>
#include <wups/config/WUPSConfigItemMultipleValues.h>
#include <wups/config/WUPSConfigItemStub.h>
#include <wups/config/WUPSConfigCategory.h>
#include <wups/config_api.h>

#include <span>
#include <string>

#include "bgm_config.h"
#include "bgm_log.h"
#include "bgm_paths.h"
#include "bgm_picker_ui.h"
#include "bgm_player.h"
#include "bgm_player_ui.h"
#include "bgm_playerview.h"
#include "bgm_menu_line.h"
#include "bgm_shortcuts.h"
#include "bgm_shortcuts_ui.h"

namespace bgm {

namespace {

// The option lists for the drop-down items. WUPS takes them as a std::span of ValuePair, so they must be real arrays.
using VP = WUPSConfigItemMultipleValues::ValuePair;
const VP kRepeatChoices[] = {{0, "Off"}, {1, "All songs"}, {2, "This song"}};
const VP kOutputChoices[] = {{(uint32_t)Output::Both, "TV and GamePad"}, {(uint32_t)Output::Tv, "TV only"}, {(uint32_t)Output::GamePad, "GamePad only"}};
const VP kShortcutModes[] = {{0, "Off"}, {1, "On, the game gets the buttons too"}, {2, "On, hide the buttons from the game"}};
const VP kSourceChoices[] = {{(uint32_t)Source::LastSession, "Where I stopped"}, {(uint32_t)Source::AllMusic, "All my music, in random order"}};

Settings g_edit;          // the values being edited while the menu is open
bool g_dirty = false;

// One bit of the notification's parts: set / cleared from its toggle.
void setNotifyPart(int bit, bool on);

void changed() {
    sanitize(g_edit);
    Player::instance().updateSettings(g_edit);
    g_dirty = true;
}

void setNotifyPart(int bit, bool on) {
    if (on) g_edit.notificationParts |= bit; else g_edit.notificationParts &= ~bit;
    changed();                       // sanitize() puts the default back if nothing at all is left to show
}

std::string statusLine() { return view::describeStatus(Player::instance().status()); }

WUPSConfigAPICallbackStatus onMenuOpened(WUPSConfigCategoryHandle rootHandle) {
    try {
        g_edit = Player::instance().settings();
        g_dirty = false;
        WUPSConfigCategory root(rootHandle);

        // 1. the music player (with volume, shuffle and repeat), 2. picking music, 3. shortcuts, 4. more options, then the basics
        auto player = WUPSConfigCategory::Create("Music player");
        addPlayerLines(player);
        player.add(WUPSConfigItemIntegerRange::Create("volume", "Volume", 70, g_edit.volume, 0, 100,
                   [](ConfigItemIntegerRange*, int v) { g_edit.volume = v; changed(); }));
        player.add(WUPSConfigItemBoolean::Create("shuffle", "Shuffle", false, g_edit.shuffle,
                   [](ConfigItemBoolean*, bool v) { g_edit.shuffle = v; changed(); }));
        player.add(WUPSConfigItemMultipleValues::CreateFromValue("repeat", "Repeat", 0, g_edit.repeat,
                   std::span<const VP>(kRepeatChoices),
                   [](ConfigItemMultipleValues*, uint32_t v) { g_edit.repeat = (int)v; changed(); }));
        root.add(std::move(player));

        auto upNext = WUPSConfigCategory::Create("Up next");
        addUpNextLines(upNext);
        root.add(std::move(upNext));

        addPickerCategory(root);          // "Pick music": most played, favorites, albums, songs

        cancelComboCapture();
        auto keys = WUPSConfigCategory::Create("Shortcuts");
        keys.add(WUPSConfigItemMultipleValues::CreateFromValue("shortcutmode", "Button shortcuts", 1, g_edit.shortcuts ? (g_edit.shortcutsBlockGame ? 2 : 1) : 0,
                 std::span<const VP>(kShortcutModes),
                 [](ConfigItemMultipleValues*, uint32_t v) { g_edit.shortcuts = v != 0; g_edit.shortcutsBlockGame = v == 2; changed(); }));
        addComboLine(keys, "Play / pause", &g_edit.shortcutComboPlayPause, shortcuts::kDefaultPlayPause, changed);
        addComboLine(keys, "Next song", &g_edit.shortcutComboNext, shortcuts::kDefaultNext, changed);
        addComboLine(keys, "Previous song", &g_edit.shortcutComboPrevious, shortcuts::kDefaultPrevious, changed);
        addComboLine(keys, "Volume up", &g_edit.shortcutComboVolumeUp, shortcuts::kDefaultVolumeUp, changed);
        addComboLine(keys, "Volume down", &g_edit.shortcutComboVolumeDown, shortcuts::kDefaultVolumeDown, changed);
        addComboLine(keys, "Seek back", &g_edit.shortcutComboSeekBack, shortcuts::kDefaultSeekBack, changed);
        addComboLine(keys, "Seek forward", &g_edit.shortcutComboSeekForward, shortcuts::kDefaultSeekForward, changed);
        addComboLine(keys, "Favorite / unfavorite", &g_edit.shortcutComboFavorite, shortcuts::kDefaultFavorite, changed);
        keys.add(WUPSConfigItemStub::Create("Pick a line, press A, then hold the buttons you want. A shortcut with the TV button turns the TV menu off until you change it"));
        root.add(std::move(keys));

        auto notif = WUPSConfigCategory::Create("Status notification");
        notif.add(WUPSConfigItemBoolean::Create("statusnotif", "Always show it", false, g_edit.statusNotification,
                  [](ConfigItemBoolean*, bool v) { g_edit.statusNotification = v; changed(); }));
        notif.add(WUPSConfigItemBoolean::Create("npstate", "Show: Playing / Paused", true, (g_edit.notificationParts & kNotifyState) != 0,
                  [](ConfigItemBoolean*, bool v) { setNotifyPart(kNotifyState, v); }));
        notif.add(WUPSConfigItemBoolean::Create("nptitle", "Show: song title", true, (g_edit.notificationParts & kNotifyTitle) != 0,
                  [](ConfigItemBoolean*, bool v) { setNotifyPart(kNotifyTitle, v); }));
        notif.add(WUPSConfigItemBoolean::Create("npartist", "Show: artist", true, (g_edit.notificationParts & kNotifyArtist) != 0,
                  [](ConfigItemBoolean*, bool v) { setNotifyPart(kNotifyArtist, v); }));
        notif.add(WUPSConfigItemBoolean::Create("nptime", "Show: time (1:23 / 3:45)", true, (g_edit.notificationParts & kNotifyTime) != 0,
                  [](ConfigItemBoolean*, bool v) { setNotifyPart(kNotifyTime, v); }));
        notif.add(WUPSConfigItemBoolean::Create("npbar", "Show: progress bar", false, (g_edit.notificationParts & kNotifyBar) != 0,
                  [](ConfigItemBoolean*, bool v) { setNotifyPart(kNotifyBar, v); }));
        notif.add(WUPSConfigItemStub::Create("Example: Playing: Song - Artist  1:23 / 3:45 [===>......]"));
        root.add(std::move(notif));

        if (menu::Line* l = menu::newLine()) {
            l->text = [](bool) -> std::string { return picker::marquee(picker::displayText(statusLine()), 36, menu::nowMs()); };
            menu::addLine(root.getHandle(), "Status", l);
        }
        root.add(WUPSConfigItemBoolean::Create("enabled", "Background music", true, g_edit.enabled,
                 [](ConfigItemBoolean*, bool v) { g_edit.enabled = v; changed(); }));
        root.add(WUPSConfigItemMultipleValues::CreateFromValue("output", "Play on", (int)Output::Both, (int)g_edit.output,
                 std::span<const VP>(kOutputChoices),
                 [](ConfigItemMultipleValues*, uint32_t v) { g_edit.output = (Output)v; changed(); }));
        root.add(WUPSConfigItemBoolean::Create("toast", "Show the song name when it changes", false, g_edit.trackToast,
                 [](ConfigItemBoolean*, bool v) { g_edit.trackToast = v; changed(); }));

        auto more = WUPSConfigCategory::Create("More options");
        more.add(WUPSConfigItemBoolean::Create("autostart", "Start music when a game starts", false, g_edit.startOnGameLaunch,
                 [](ConfigItemBoolean*, bool v) { g_edit.startOnGameLaunch = v; changed(); }));
        more.add(WUPSConfigItemBoolean::Create("resume", "Continue where I left off", true, g_edit.resumePreviousSession,
                 [](ConfigItemBoolean*, bool v) { g_edit.resumePreviousSession = v; changed(); }));
        more.add(WUPSConfigItemMultipleValues::CreateFromValue("source", "What to play", (int)Source::LastSession, (int)g_edit.source,
                 std::span<const VP>(kSourceChoices),
                 [](ConfigItemMultipleValues*, uint32_t v) { g_edit.source = (Source)v; changed(); }));
        more.add(WUPSConfigItemIntegerRange::Create("seekstep", "Seek step (seconds)", 10, g_edit.seekSeconds, 5, 60,
                 [](ConfigItemIntegerRange*, int v) { g_edit.seekSeconds = v; changed(); }));
        more.add(WUPSConfigItemBoolean::Create("ducking", "Lower the music during voice chat", false, g_edit.duckingEnabled,
                 [](ConfigItemBoolean*, bool v) { g_edit.duckingEnabled = v; changed(); }));
        more.add(WUPSConfigItemIntegerRange::Create("duckvol", "Music volume during voice chat", 35, g_edit.duckingVolume, 0, 100,
                 [](ConfigItemIntegerRange*, int v) { g_edit.duckingVolume = v; changed(); }));
        more.add(WUPSConfigItemBoolean::Create("sdlog", "Write a log file to the SD card", false, absl::fileExists(absl::kMarkerFile),
                 [](ConfigItemBoolean*, bool v) { if (!absl::setEnabled(v)) BGM_LOG("could not change the log switch"); }));
        root.add(std::move(more));
    } catch (...) {
        return WUPSCONFIG_API_CALLBACK_RESULT_ERROR;
    }
    return WUPSCONFIG_API_CALLBACK_RESULT_SUCCESS;
}

void onMenuClosed() {
    cancelComboCapture();
    releasePickerMemory();           // the album / song lists are only needed while the menu is open
    if (!g_dirty) return;
    g_dirty = false;
    if (!saveSettings(kPluginSettingsPath, g_edit)) BGM_LOG("could not save settings");
}

} // namespace

void initConfigMenu() {
    WUPSConfigAPIOptionsV1 options = {.name = "SD Background Music"};
    if (WUPSConfigAPI_Init(options, onMenuOpened, onMenuClosed) != WUPSCONFIG_API_RESULT_SUCCESS)
        BGM_LOG("config menu could not be registered");
}

} // namespace bgm
