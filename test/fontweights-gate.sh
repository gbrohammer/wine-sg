#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# Windows.UI.Text.FontWeights answers in a program that Windows.UI.Xaml is not switched on for (SgXaml).
#   WINE=/opt/wine-sg/bin/wine test/fontweights-gate.sh
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
command -v "$MINGW" >/dev/null || { echo "SKIP: $MINGW missing"; exit 77; }
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-fontweights.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
cleanup() { "$WINESERVER" -k 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
unset WAYLAND_DISPLAY DISPLAY WINE_SG_XAML
TMPDIR=/var/tmp "$MINGW" -O1 -w -o "$T/probe.exe" "$HERE/fontweights-probe.c" -lruntimeobject || { echo "FAIL  the probe did not build"; exit 1; }
mkdir -p "$WINEPREFIX"
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1; timeout 60 "$WINESERVER" -w
timeout -s KILL 60 "$WINE" "$T/probe.exe" 2>/dev/null | tr -d '\r' > "$T/out"
cat "$T/out"
[ "$(grep -c '^PASS' "$T/out")" = 12 ] && echo "RESULT: PASS" || { echo "RESULT: FAIL"; exit 1; }
