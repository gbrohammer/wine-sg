#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# TrackMouseEvent works from the window and hit-test code recorded for the
# last mouse message the process processed, as on Windows: it sends no
# WM_NCHITTEST (a window procedure that calls it while handling a mouse
# message is not entered again from inside the call), it tracks from the
# recorded area even when the window would answer differently now, and when
# the recorded window or area is not the one asked for, TME_LEAVE posts the
# leave message at once. test/trackmouse-probe.c under Xvfb; the expected
# lines are what Windows 11 24H2 gave the probe.
#
#   WINE=/opt/wine-sg/bin/wine test/trackmouse-gate.sh
# Mutants (win32u, -D): SG_MUTANT_TME_HITTEST (hit-test the window again, as
# before), SG_MUTANT_TME_LEAVE_NOW (track whatever was recorded).
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
command -v x86_64-w64-mingw32-gcc >/dev/null || { echo "SKIP: x86_64-w64-mingw32-gcc not installed"; exit 77; }
command -v Xvfb >/dev/null || { echo "SKIP: needs Xvfb"; exit 77; }
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-trackmouse.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
DISP=:392
Xvfb "$DISP" -screen 0 1024x768x24 >"$T/xvfb.log" 2>&1 &
XPID=$!
cleanup() { "$WINESERVER" -k 2>/dev/null; kill "$XPID" 2>/dev/null; rm -rf "$T" "${SG_GATE_HOME:-$T}"; }
trap cleanup EXIT INT TERM
TMPDIR=/var/tmp x86_64-w64-mingw32-gcc -O1 -o "$T/probe.exe" "$HERE/trackmouse-probe.c" -luser32 \
    || { echo "FAIL  probe did not build"; exit 1; }
mkdir -p "$WINEPREFIX"
timeout -s KILL 300 env DISPLAY="$DISP" "$WINE" wineboot -i >/dev/null 2>&1
"$WINESERVER" -w
RC=0
pass() { printf 'PASS  %s\n' "$*"; }
fail() { printf 'FAIL  %s\n' "$*"; RC=1; }
out=$(cd "$T" && timeout -s KILL 60 env DISPLAY="$DISP" "$WINE" "$T/probe.exe" 2>/dev/null </dev/null | tr -d '\r')
printf '%s\n' "$out" | sed 's/^/      /'
expect() { if printf '%s\n' "$out" | grep -qxF "$1"; then pass "$2"; else fail "$2 (want $1)"; fi; }
expect "Moves=1"                  "the probe's window gets the mouse move"
expect "InMoveNestedHitTest=0"    "called while handling WM_MOUSEMOVE: no WM_NCHITTEST from inside the call"
expect "InMoveTracked=1"          "called while handling WM_MOUSEMOVE: tracking starts"
expect "InMoveLeaves=0"           "called while handling WM_MOUSEMOVE: no leave"
expect "DirectNestedHitTest=0"    "called outside any message: no WM_NCHITTEST"
expect "DirectNestedAny=0"        "called outside any message: no message at all"
expect "DirectTracked=1"          "called outside any message: tracking starts"
expect "StaleTracked=1"           "window now answers HTCAPTION, recorded HTCLIENT: tracked"
expect "StaleLeaves=0"            "window now answers HTCAPTION, recorded HTCLIENT: no leave"
expect "CaptionClientLeaves=1"    "recorded over the caption: client tracking posts WM_MOUSELEAVE at once"
expect "CaptionNonClientTracked=1" "recorded over the caption: non-client tracking starts"
expect "CaptionNestedHitTest=0"   "recorded over the caption: no WM_NCHITTEST"
expect "CaptionNcLeaves=0"        "recorded over the caption: no WM_NCMOUSELEAVE"
expect "Done=1"                   "probe ran to the end"
exit $RC
