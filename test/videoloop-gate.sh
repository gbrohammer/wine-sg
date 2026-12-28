#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# windows.media.playback.mediaplayer: a looping HLS video plays to its end in every round, also when the
# connection breaks: FFmpeg then goes on with a later segment, or ends as at the end of the stream, and the
# short part was kept as the whole video. While the server is down the rounds may be short, later ones not.
#   WINE=/opt/wine-sg/bin/wine test/videoloop-gate.sh
set -u
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
for need in "$MINGW" python3 Xvfb; do command -v "$need" >/dev/null || { echo "SKIP: $need missing"; exit 77; }; done
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-videoloop.XXXXXX); SP=; XP=
trap 'WINEPREFIX="$T/prefix" "$WINESERVER" -k 2>/dev/null; for p in $SP $XP; do kill "$p" 2>/dev/null; done; rm -rf "$T"' EXIT INT TERM
TMPDIR=/var/tmp "$MINGW" -O1 -o "$T/probe.exe" "$HERE/videoloop-probe.c" -lole32 -luuid -lruntimeobject 2>/dev/null ||
    { echo "FAIL  the probe did not build"; exit 1; }
mkdir -p "$T/home"
export HOME="$T/home" WINEPREFIX="$T/prefix" WINEDEBUG="-all,warn+mediaplayer${GATE_DEBUG:+,$GATE_DEBUG}" WINESERVER
export WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d"
unset WAYLAND_DISPLAY
Xvfb -displayfd 3 -screen 0 1024x768x24 -nolisten tcp 3>"$T/display" >/dev/null 2>&1 & XP=$!
i=0; while [ ! -s "$T/display" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
DISPLAY=":$(cat "$T/display")"; export DISPLAY
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1; "$WINESERVER" -w
python3 -I "$HERE/videoloop-server.py" "$HERE/videoloop" "$T/port" 2>/dev/null & SP=$!
i=0; while [ ! -s "$T/port" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
timeout -s KILL 60 "$WINE" "$T/probe.exe" "$(cat "$T/port")" >"$T/raw" 2>"$T/log" </dev/null
[ -z "${GATE_LOG:-}" ] || cp "$T/log" "$GATE_LOG"
tr -d '\r' <"$T/raw" >"$T/out"; cat "$T/out"
rc=0
grep -qx done "$T/out" || { echo "FAIL  the probe did not finish"; rc=1; }
# the clip has 180 pictures, the last one at 5966 ms
for mode in ok cut twice down; do
    set -- $(sed -n "s/^$mode round //p" "$T/out")
    [ $# -ge 2 ] || { echo "FAIL  $mode: $# rounds"; rc=1; continue; }
    [ $mode != down ] || while [ $# -gt 1 ]; do shift; done     # the last round only
    short=; for end; do [ "$end" -ge 5900 ] || short="$short $end"; done
    if [ -n "$short" ]; then echo "FAIL  $mode: rounds ended early, at$short ms"; rc=1
    else echo "PASS  $mode: every round to the end"; fi
done
# FFmpeg puts the bytes of a later segment where the lost ones belong
n=$(grep -c "decoding error" "$T/log")
if [ "$n" = 0 ]; then echo "PASS  no damaged pictures"; else echo "FAIL  $n damaged pictures"; rc=1; fi
[ $rc = 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $rc
