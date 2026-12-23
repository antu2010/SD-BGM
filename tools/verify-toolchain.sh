#!/usr/bin/env bash
# Checks dependencies used by AudioBridge and SD-BGM. Does not compile anything.
set -u
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
DEVKITPRO="${DEVKITPRO:-/opt/devkitpro}"
status=0
need() { if [ -e "$1" ]; then printf '  ok       %s\n' "$1"; else printf '  MISSING  %s   (%s)\n' "$1" "$2"; status=1; fi; }
anyof() { for f in "$@"; do [ -e "$f" ] && { printf '  ok       %s\n' "$f"; return; }; done; printf '  MISSING  %s   (libnotifications: build and install github.com/wiiu-env/libnotifications)\n' "$1"; status=1; }
if ! bash "$ROOT/audiobridge/tools/verify-toolchain.sh"; then status=1; fi
need "$DEVKITPRO/wups/include/wups/config_api.h" "WUPS >= 0.8 configuration API headers"
echo
echo "Checking SD-BGM-specific dependencies under $DEVKITPRO"
anyof "$DEVKITPRO/wums/include/notifications/notifications.h" "$DEVKITPRO/portlibs/wiiu/include/notifications/notifications.h"
anyof "$DEVKITPRO/wums/lib/libnotifications.a" "$DEVKITPRO/portlibs/wiiu/lib/libnotifications.a"
if [ "$status" -eq 0 ]; then echo "All AudioBridge + SD-BGM build dependencies found."; else exit 1; fi
