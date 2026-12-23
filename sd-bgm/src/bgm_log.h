// bgm_log.h -- logging for the plugin: the Aroma log (OSReport) AND the optional SD-card log (ab_sdlog.h).
// The SD log is on while <SD>/wiiu/apps/sdbgm/audiobridge_log.on exists (the plugin menu has a switch for it); it is written
// to audiobridge_log.txt in the same folder.
#pragma once
#include <coreinit/debug.h>

#include "../../audiobridge/core/ab_sdlog.h"

#define BGM_LOG(fmt, ...)                                    \
    do {                                                     \
        OSReport("[sd-bgm] " fmt "\n", ##__VA_ARGS__);        \
        absl::log("sd-bgm", fmt, ##__VA_ARGS__);              \
    } while (0)
