#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# win32u: creating, showing and moving a window asks no other window for a hit test (WM_NCHITTEST), as on
# Windows. The guess at a popup's owner did, and a UI framework that was creating a child in its maximized
# window ended the process over the message.
#   WINE=/opt/wine-sg/bin/wine test/cornerhit-gate.sh
set -u
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
for need in "$MINGW" Xvfb; do command -v "$need" >/dev/null || { echo "SKIP: $need missing"; exit 77; }; done
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-cornerhit.XXXXXX); XP=
trap 'WINEPREFIX="$T/prefix" "$WINESERVER" -k 2>/dev/null; [ -z "$XP" ] || kill "$XP" 2>/dev/null; rm -rf "$T"' EXIT INT TERM
TMPDIR=/var/tmp "$MINGW" -O1 -o "$T/probe.exe" "$HERE/cornerhit-probe.c" || { echo "FAIL  the probe did not build"; exit 1; }
Xvfb -displayfd 3 -screen 0 1024x768x24 -nolisten tcp 3>"$T/display" >/dev/null 2>&1 & XP=$!
i=0; while [ ! -s "$T/display" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
unset WAYLAND_DISPLAY
export DISPLAY=":$(cat "$T/display")" WINEPREFIX="$T/prefix" WINEDEBUG="${GATE_DEBUG:--all}" WINESERVER
export WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d"
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1; "$WINESERVER" -w
timeout -s KILL 30 "$WINE" "$T/probe.exe" 2>/dev/null </dev/null | tr -d '\r' >"$T/out"; cat "$T/out"
if [ "$(grep -c ': created 1 hits 0$' "$T/out")" = 7 ] && [ "$(wc -l <"$T/out")" = 7 ]; then echo "RESULT: PASS"
else echo "RESULT: FAIL"; exit 1; fi
