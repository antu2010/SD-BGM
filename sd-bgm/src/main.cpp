// main.cpp -- SD Background Music: a WUPS plugin that plays the music files on your SD card through the AudioBridge module
// while another game runs. See README.md (installation) and HELP.md (every option and key).
#include <wups.h>

#include <coreinit/title.h>
#include <vpad/input.h>

#include <cstdio>
#include <string>

#include <audiobridge/audiobridge.h>
#include <notifications/notifications.h>

#include "bgm_config.h"
#include "bgm_log.h"
#include "bgm_paths.h"
#include "bgm_player.h"
#include "bgm_shortcuts.h"
#ifndef BGM_NO_UI
#include "bgm_ui.h"
#endif

WUPS_PLUGIN_NAME("SD Background Music");
WUPS_PLUGIN_DESCRIPTION("Plays the music files (MP3, FLAC, WAV, OGG) on your SD card in the background while you play other games. Needs the AudioBridge module.");
WUPS_PLUGIN_VERSION("v1.0.0");
WUPS_PLUGIN_AUTHOR("SD Background Music");
WUPS_PLUGIN_LICENSE("MIT");

// The plugin reads files on the SD card: it asks WUPS to set up wut's file system for it. (Sockets need no line here:
// WUPS_PLUGIN_NAME already pulls in WUPS_USE_WUT_SOCKETS -- verified by a real compile.)
WUPS_USE_WUT_DEVOPTAB();

namespace {

bool g_active = false;          // is the plugin doing anything in this application?
bool g_notifyReady = false;
bool g_notifyTried = false;
NotificationModuleHandle g_statusHandle = 0;   // the permanent status notification, while it is on screen
bool g_statusShown = false;
bgm::shortcuts::Filter g_filter;                // which pad buttons are being kept from the game
bool g_tvMenuOff = false;                       // did WE switch the system's TV menu off (a shortcut uses the TV button)?

bool notifyInit() {
    if (!g_notifyTried) {       // initialised on first use; a missing NotificationModule just means no pop-ups
        g_notifyTried = true;
        g_notifyReady = NotificationModule_InitLibrary() == NOTIFICATION_MODULE_RESULT_SUCCESS;
        if (!g_notifyReady) BGM_LOG("NotificationModule not installed: no pop-up notifications");
    }
    return g_notifyReady;
}

void notify(const char* text) {
    if (notifyInit()) NotificationModule_AddInfoNotification(text);
}

// The permanent notification: text = create or update it, nullptr = take it away.
void statusNotify(const char* text) {
    if (!notifyInit()) return;
    if (!text) {
        if (g_statusShown) NotificationModule_FinishDynamicNotification(g_statusHandle, 0.0f);
        g_statusShown = false;
        return;
    }
    if (g_statusShown) {
        if (NotificationModule_UpdateDynamicNotificationText(g_statusHandle, text) == NOTIFICATION_MODULE_RESULT_SUCCESS) return;
        g_statusShown = false;      // it is gone (the module restarted?): make a new one below
    }
    NotificationModuleHandle h = 0;
    if (NotificationModule_AddDynamicNotification(text, &h) == NOTIFICATION_MODULE_RESULT_SUCCESS) { g_statusHandle = h; g_statusShown = true; }
}

// System applications (Wii U Menu, Mii Maker / Homebrew Launcher, eShop, Browser ...) have title ids 00050010-xxxxxxxx.
bool shouldStayOutOf(const bgm::Settings& s) {
    const uint64_t tid = OSGetTitleID();
    if ((tid >> 32) == 0x00050010u) return true;
    char hex[17];
    snprintf(hex, sizeof(hex), "%016llx", (unsigned long long)tid);
    for (const std::string& ignored : s.ignoreTitles) if (ignored == hex) return true;
    return false;
}

} // namespace

INITIALIZE_PLUGIN() {
    BGM_LOG("=== SD Background Music v1.0.0 loaded, built %s %s ===", __DATE__, __TIME__);
#ifndef BGM_NO_UI
    bgm::initConfigMenu();
#endif
}

ON_APPLICATION_START() {
    bgm::Settings s = bgm::loadSettings(bgm::kPluginSettingsPath);
    BGM_LOG("application started: title id %016llx, enabled=%d, volume=%d", (unsigned long long)OSGetTitleID(), s.enabled ? 1 : 0, s.volume);
    if (shouldStayOutOf(s)) { BGM_LOG("system or ignored title: staying silent"); g_active = false; return; }
    g_active = true;
    g_notifyTried = false;
    g_notifyReady = false;
    g_statusShown = false;
    g_filter = bgm::shortcuts::Filter();
    g_tvMenuOff = false;
    bgm::Player::instance().setNotifier(notify);
    bgm::Player::instance().setStatusNotifier(statusNotify);
    bgm::Player::instance().start(s);
}

ON_APPLICATION_REQUESTS_EXIT() {
    if (g_active) bgm::Player::instance().stop();
}

ON_APPLICATION_ENDS() {
    if (g_active) bgm::Player::instance().stop();
    if (g_notifyReady) { NotificationModule_DeInitLibrary(); g_notifyReady = false; }
    g_active = false;
}

// ---- button shortcuts ---------------------------------------------------------------------------------------------
// A hook on the system's VPADRead: it calls the real function, looks at the buttons and starts the action of a shortcut.
// Depending on the setting it also takes the shortcut's buttons out of the data the game receives (bgm_shortcuts.h).
// And it feeds the menu's "press the buttons you want" helper, which needs the raw buttons (also the TV button, which the
// plugin menu itself does not offer) and hides them from everybody while it listens.
// Only the GamePad is covered (a Pro Controller is read through other functions).
DECL_FUNCTION(int32_t, VPADRead, VPADChan chan, VPADStatus* buffer, uint32_t bufferSize, VPADReadError* outError) {
    VPADReadError realError = VPAD_READ_SUCCESS;
    const int32_t result = real_VPADRead(chan, buffer, bufferSize, &realError);
    if (outError) *outError = realError;
    const bool active = g_active;
    const bgm::shortcuts::Config cfg = (active && chan == VPAD_CHAN_0) ? bgm::Player::instance().shortcutConfig() : bgm::shortcuts::Config();
    if (chan == VPAD_CHAN_0) {
        // The TV button opens the system's TV menu, which the pad data we hide cannot stop. So the TV menu is switched off
        // while a shortcut uses the TV button (and while the menu listens for a new shortcut), and back on afterwards.
        const bool wantOff = bgm::shortcuts::capture().listening() || bgm::shortcuts::usesTvButton(cfg);
        if (wantOff != g_tvMenuOff) {
            VPADSetTVMenuInvalid(VPAD_CHAN_0, wantOff ? TRUE : FALSE);
            g_tvMenuOff = wantOff;
        }
    }
    if (result > 0 && realError == VPAD_READ_SUCCESS && chan == VPAD_CHAN_0 && buffer) {
        for (int32_t i = result - 1; i >= 0; i--) {                 // oldest sample first
            if (bgm::shortcuts::capture().feed(buffer[i].hold)) {   // the menu is listening: nobody else sees the buttons
                buffer[i].hold = 0; buffer[i].trigger = 0; buffer[i].release = 0;
                continue;
            }
            if (!active) continue;
            const bgm::shortcuts::Filter::Result r = g_filter.step(cfg, buffer[i].hold, buffer[i].trigger, buffer[i].release);
            bgm::shortcuts::Filter::apply(r, buffer[i].hold, buffer[i].trigger, buffer[i].release);
            using bgm::Command;
            using bgm::shortcuts::Action;
            switch (r.action) {
                case Action::PlayPause: bgm::Player::instance().post(Command::PlayPause); break;
                case Action::Next: bgm::Player::instance().post(Command::Next); break;
                case Action::Previous: bgm::Player::instance().post(Command::Previous); break;
                case Action::VolumeUp: bgm::Player::instance().post(Command::VolumeUp); break;
                case Action::VolumeDown: bgm::Player::instance().post(Command::VolumeDown); break;
                case Action::SeekBack: bgm::Player::instance().post(Command::SeekBack); break;
                case Action::SeekForward: bgm::Player::instance().post(Command::SeekForward); break;
                case Action::Favorite: bgm::Player::instance().post(Command::ToggleFavorite); break;
                case Action::None: break;
            }
        }
    }
    return result;
}
WUPS_MUST_REPLACE(VPADRead, WUPS_LOADER_LIBRARY_VPAD, VPADRead);
