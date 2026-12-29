#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# windows.media.playback.mediaplayer (teams/0276): a source taken away while the player's worker thread decodes
# a picture. The decoder was closed on the caller's thread, and the worker went on in freed memory. A guard
# allocator watches the heap.
#   WINE=/opt/wine-sg/bin/wine test/videoclose-gate.sh
set -u
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
for need in "$MINGW" cc python3 Xvfb; do command -v "$need" >/dev/null || { echo "SKIP: $need missing"; exit 77; }; done
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-videoclose.XXXXXX); SP=; XP=
trap 'WINEPREFIX="$T/prefix" "$WINESERVER" -k 2>/dev/null; for p in $SP $XP; do kill "$p" 2>/dev/null; done; rm -rf "$T"' EXIT INT TERM
TMPDIR=/var/tmp "$MINGW" -O1 -o "$T/probe.exe" "$HERE/videoclose-probe.c" -lole32 -luuid -lruntimeobject 2>/dev/null ||
    { echo "FAIL  the probe did not build"; exit 1; }
TMPDIR=/var/tmp cc -O2 -g -shared -fPIC -o "$T/guard.so" "$HERE/guard-malloc.c" || { echo "FAIL  the allocator did not build"; exit 1; }
mkdir -p "$T/home"
export HOME="$T/home" WINEPREFIX="$T/prefix" WINEDEBUG="-all${GATE_DEBUG:+,$GATE_DEBUG}" WINESERVER
export WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d"
unset WAYLAND_DISPLAY
Xvfb -displayfd 3 -screen 0 1024x768x24 -nolisten tcp 3>"$T/display" >/dev/null 2>&1 & XP=$!
i=0; while [ ! -s "$T/display" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
DISPLAY=":$(cat "$T/display")"; export DISPLAY
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1; "$WINESERVER" -w
python3 -I "$HERE/videoloop-server.py" "$HERE/videoloop" "$T/port" 2>/dev/null & SP=$!
i=0; while [ ! -s "$T/port" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
GUARD_MB=64 LD_PRELOAD="$T/guard.so" timeout -s KILL 60 "$WINE" "$T/probe.exe" "$(cat "$T/port")" >"$T/raw" 2>"$T/log" </dev/null
[ -z "${GATE_LOG:-}" ] || cp "$T/log" "$GATE_LOG"
tr -d '\r' <"$T/raw" >"$T/out"; cat "$T/out"
rc=0
set -- $(sed -n 's/^done //p' "$T/out")
if [ $# != 2 ]; then echo "FAIL  the probe did not finish"; rc=1
elif [ "$1" -lt 100 ] || [ "$2" -lt 10 ]; then echo "FAIL  too little was played"; rc=1
else echo "PASS  $1 sources taken away, $2 while pictures were shown"; fi
if grep -aq '^HG:' "$T/log"; then
    echo "FAIL  $(grep -am1 '^HG:' "$T/log")"; grep -a -A40 '^HG now' "$T/log" | sed 's/^/    /'; rc=1
else echo "PASS  the heap is whole"; fi
[ $rc = 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $rc
