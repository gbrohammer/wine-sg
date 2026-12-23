#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# The edges of a window, sizable or not, that draws its own title bar (WM_NCCALCSIZE) are a thin grey line around the
# light or dark background, not a raised 3D edge. On Windows 11 the line is 0x757575 at 40% over the
# desktop, the same for active and inactive windows, in light and dark mode.
#   WINE=/opt/wine-sg/bin/wine test/ownframe-gate.sh
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
for need in xvfb-run "$MINGW"; do command -v "$need" >/dev/null || { echo "SKIP: $need missing"; exit 77; }; done
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-ownframe.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
cleanup() { "$WINESERVER" -k 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
unset WAYLAND_DISPLAY
TMPDIR=/var/tmp "$MINGW" -O1 -w -o "$T/probe.exe" "$HERE/ownframe-probe.c" -ldwmapi -lgdi32 || { echo "FAIL  the probe did not build"; exit 1; }
mkdir -p "$WINEPREFIX"
(unset DISPLAY; timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1; timeout 60 "$WINESERVER" -w)
timeout -s KILL 60 xvfb-run -a -s '-screen 0 1024x768x24' "$WINE" "$T/probe.exe" 2>/dev/null | tr -d '\r' > "$T/out"
# each edge: only the line's grey, the background, the window behind (green) and the client (magenta)
bad=$(awk '/^dark/ {ok = $2 ? "424242 202020" : "c1c1c1 f3f3f3"; n++}
     /^  (left|right|bottom)/ {split(ok, c, " "); a = b = 0; for (i = 2; i <= NF; i++) {
         if ($i == c[1]) a = 1; else if ($i == c[2]) b = 1; else if ($i != "00ff00" && $i != "ff00ff") print "dark/state " n ": " $1 " has " $i }
         if (!a || !b) print "dark/state " n ": " $1 " lacks the line or the background"}
     END {if (n != 8) print "the probe did not finish"}' "$T/out")
if [ -z "$bad" ]; then echo "RESULT: PASS"; else cat "$T/out"; echo "$bad"; echo "RESULT: FAIL"; exit 1; fi
