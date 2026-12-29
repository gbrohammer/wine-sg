#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# A key made in a named key container is there for other handles, other processes and schannel while
# the container is open, and closing an older handle brings nothing back (test/keystore.windows).
#   WINE=/opt/wine-sg/bin/wine test/keystore-gate.sh
set -u
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
command -v "$MINGW" >/dev/null || { echo "SKIP: $MINGW missing"; exit 77; }
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-keystore.XXXXXX)
trap 'WINEPREFIX="$T/prefix" "$WINESERVER" -k 2>/dev/null; rm -rf "$T"' EXIT INT TERM
TMPDIR=/var/tmp "$MINGW" -O1 -o "$T/probe.exe" "$HERE/keystore-probe.c" -lcrypt32 -lsecur32 -ladvapi32 || { echo "FAIL  the probe did not build"; exit 1; }
unset DISPLAY WAYLAND_DISPLAY
export WINEPREFIX="$T/prefix" WINEDEBUG="${GATE_DEBUG:--all}" WINESERVER
export WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d"
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1; "$WINESERVER" -w
timeout -s KILL 30 "$WINE" "$T/probe.exe" 2>/dev/null | tr -d '\r' >"$T/out"
if diff "$HERE/keystore.windows" "$T/out" >"$T/diff"; then echo "PASS  $(wc -l <"$T/out") answers as on Windows"; echo "RESULT: PASS"
else head -20 "$T/diff"; echo "FAIL  $(grep -c '^<' "$T/diff") lines differ from Windows"; echo "RESULT: FAIL"; exit 1; fi
