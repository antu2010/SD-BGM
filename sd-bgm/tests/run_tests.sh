#!/bin/bash
# Runs the plugin's tests on the PC (g++ needed; test_audiofile also needs ffmpeg to make its test songs and skips most
# checks without it). Usage: tests/run_tests.sh   (from anywhere)
set -e
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
SRC="$HERE/../src"
OUT="$(mktemp -d)"
trap 'rm -rf "$OUT"' EXIT
CXX="${HOSTCXX:-g++}"
FLAGS="-std=c++20 -O1 -Wall -Wextra -Wno-unused-parameter -Wno-unused-function -I$SRC -I$HERE/.. -I$HERE/../vendor"
fail=0
run() {                                       # run NAME source.cpp [more sources / objects]
    local name=$1; shift
    if $CXX $FLAGS "$@" -o "$OUT/$name" 2>"$OUT/$name.err"; then
        "$OUT/$name" || fail=1
    else
        echo "$name: DID NOT COMPILE"; cat "$OUT/$name.err"; fail=1
    fi
}
# the C decoder is compiled once
gcc -c -O1 -w "$HERE/../vendor/stb_vorbis.c" -o "$OUT/stb_vorbis.o"
CJSON="$HERE/../vendor/cJSON.c"
run test_queue        "$HERE/test_queue.cpp"
run test_picker       "$HERE/test_picker.cpp"
run test_playerview   "$HERE/test_playerview.cpp"
run test_playback_ext "$HERE/test_playback_ext.cpp"
run test_config       "$HERE/test_config.cpp" "$SRC/bgm_config.cpp" "$CJSON"
run test_shortcuts    "$HERE/test_shortcuts.cpp" "$SRC/bgm_config.cpp" "$CJSON"
run test_help         "$HERE/test_help.cpp" "$SRC/bgm_config.cpp" "$CJSON"
run test_core         "$HERE/test_core.cpp" "$SRC/bgm_core.cpp" "$SRC/bgm_config.cpp" "$CJSON"
run test_favorites    "$HERE/test_favorites.cpp" "$SRC/bgm_favorites.cpp" "$CJSON"
run test_plays        "$HERE/test_plays.cpp" "$SRC/bgm_plays.cpp" "$CJSON"
# The upstream test omits <algorithm> despite using std::sort; supply the header here without editing the test source.
run test_scan         -include algorithm "$HERE/test_scan.cpp" "$SRC/bgm_scan.cpp" "$SRC/bgm_audiofile.cpp" "$OUT/stb_vorbis.o"
run test_audiofile    "$HERE/test_audiofile.cpp" "$SRC/bgm_audiofile.cpp" "$OUT/stb_vorbis.o"
if [ "$fail" = 0 ]; then echo "ALL TESTS PASSED"; else echo "SOME TESTS FAILED"; exit 1; fi
