#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# Maximized windows under a window manager, on a monitor without a panel (teams/0273).
#  caption: a normal window stays maximized. It lies over the monitor's edges with its frame, which was
#           taken for a fullscreen window that cannot be resized, and the window manager undid it.
#  own:     a window that draws its own title bar shows its client area from edge to edge. Its frame, which
#           lies outside the monitor, was drawn inside it, and the content beside its coordinates; and it
#           gets no title bar of the window manager's.
#   WINE=/opt/wine-sg/bin/wine test/maxwm-gate.sh
# Skips (77) without mingw, Xvfb or openbox.
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="$(sg_wineserver)"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
RC=0; XP=; WP=
pass() { printf 'PASS  %s\n' "$*"; }
fail() { printf 'FAIL  %s\n' "$*"; RC=1; }
for need in "$MINGW" Xvfb openbox; do command -v "$need" >/dev/null || { echo "SKIP: $need missing"; exit 77; }; done
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-maxwm.XXXXXX)
trap 'WINEPREFIX="$T/prefix" "$WINESERVER" -k 2>/dev/null; for p in $WP $XP; do kill "$p" 2>/dev/null; done; rm -rf "$T"' EXIT INT TERM
TMPDIR=/var/tmp "$MINGW" -O1 -o "$T/probe.exe" "$HERE/maxwm-probe.c" -lgdi32 -luser32 || { echo "FAIL  the probe did not build"; exit 1; }
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d"
DISPLAY= timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1; "$WINESERVER" -w
Xvfb -displayfd 3 -screen 0 1280x800x24 -nolisten tcp 3>"$T/display" >/dev/null 2>&1 & XP=$!
i=0; while [ ! -s "$T/display" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
DISPLAY=":$(cat "$T/display")"; export DISPLAY
openbox --sm-disable >/dev/null 2>&1 & WP=$!
sleep 1
for how in show start; do
    out=$(timeout -s KILL 30 "$WINE" "$T/probe.exe" caption $how 2>/dev/null | tr -d '\r'); echo "  caption, $how: $out"
    case "$out" in "zoomed 1 overhang 1 "*) pass "a normal window is maximized ($how)" ;; *) fail "a normal window does not stay maximized ($how)" ;; esac
    out=$(timeout -s KILL 30 "$WINE" "$T/probe.exe" own $how 2>/dev/null | tr -d '\r'); echo "  own title bar, $how: $out"
    case "$out" in "zoomed 1 overhang 1 client 0,0 edges 0") pass "a window with its own title bar fills the monitor ($how)" ;;
        *) fail "a window with its own title bar shows its frame or a second title bar ($how)" ;; esac
    out=$(timeout -s KILL 30 "$WINE" "$T/probe.exe" own1 $how 2>/dev/null | tr -d '\r'); echo "  own title bar, a pixel lower, $how: $out"
    # the row above the client area is the window's: one of the twelve pixels
    case "$out" in "zoomed 1 overhang 1 client 0,1 edges "[01]) pass "so does one whose client area starts a pixel lower ($how)" ;;
        *) fail "a client area a pixel lower brings the frame back ($how)" ;; esac
done
[ $RC = 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $RC
