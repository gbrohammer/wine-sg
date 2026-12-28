#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# winex11: threads that create their first window at the same moment. Each opens an X input method, and
# libX11 keeps the process's open ones in a list that it grows without a lock: the heap broke ("double
# free or corruption"), which ended the process.
#   WINE=/opt/wine-sg/bin/wine test/ximthreads-gate.sh
set -u
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
for need in "$MINGW" Xvfb; do command -v "$need" >/dev/null || { echo "SKIP: $need missing"; exit 77; }; done
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-ximthreads.XXXXXX); XP=
trap 'WINEPREFIX="$T/prefix" "$WINESERVER" -k 2>/dev/null; [ -z "$XP" ] || kill "$XP" 2>/dev/null; rm -rf "$T"' EXIT INT TERM
TMPDIR=/var/tmp "$MINGW" -O1 -o "$T/probe.exe" "$HERE/ximthreads-probe.c" || { echo "FAIL  the probe did not build"; exit 1; }
Xvfb -displayfd 3 -maxclients 2048 -screen 0 1024x768x24 -nolisten tcp 3>"$T/display" >/dev/null 2>&1 & XP=$!
i=0; while [ ! -s "$T/display" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
unset WAYLAND_DISPLAY
export DISPLAY=":$(cat "$T/display")" WINEPREFIX="$T/prefix" WINEDEBUG="${GATE_DEBUG:--all}" WINESERVER
export WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d"
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1; "$WINESERVER" -w
rc=0; bad=0; n=0
while [ $n -lt 15 ]; do
    n=$((n + 1))
    timeout -s KILL 20 "$WINE" "$T/probe.exe" >"$T/out" 2>"$T/err" </dev/null; r=$?
    [ $r = 0 ] || { bad=$((bad + 1)); echo "run $n: exit $r $(tr -d '\r' <"$T/out") $(grep -am1 -iE 'corrupt|free\(\)|malloc|realloc' "$T/err")"; }
done
if [ $bad = 0 ]; then echo "PASS  $n runs, every thread got its window"; else echo "FAIL  $bad of $n runs"; rc=1; fi
[ $rc = 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $rc
