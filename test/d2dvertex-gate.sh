#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# A custom effect that brings its own triangles draws them (ID2D1EffectContext::CreateVertexBuffer with a
# layout, ID2D1DrawInfo::SetVertexProcessing): SetVertexProcessing was a stub, so such an effect could not
# be created, and a program that did not check drew with a null effect and crashed.
# test/d2dvertex-probe.cpp, the same results on Windows 11.
#   WINE=/opt/wine-sg/bin/wine test/d2dvertex-gate.sh
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
MINGW="${MINGWXX:-x86_64-w64-mingw32-g++}"
for need in xvfb-run "$MINGW"; do command -v "$need" >/dev/null || { echo "SKIP: $need missing"; exit 77; }; done
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-d2dvertex.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
cleanup() { "$WINESERVER" -k 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
unset WAYLAND_DISPLAY
TMPDIR=/var/tmp "$MINGW" -O1 -w -fpermissive -static -o "$T/probe.exe" "$HERE/d2dvertex-probe.cpp" \
    -ld2d1 -ld3d11 -ld3dcompiler_47 -luuid || { echo "FAIL  the probe did not build"; exit 1; }
mkdir -p "$WINEPREFIX"
(unset DISPLAY; timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1; timeout 60 "$WINESERVER" -w)
timeout -s KILL 90 xvfb-run -a -s '-screen 0 1024x768x24' "$WINE" "$T/probe.exe" 2>/dev/null | tr -d '\r' > "$T/out"
cat "$T/out"
[ "$(grep -c '^PASS' "$T/out")" = 16 ] && ! grep -q '^FAIL' "$T/out"
