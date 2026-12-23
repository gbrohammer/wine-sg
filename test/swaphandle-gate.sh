#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# A swap chain for composition gives its surface handle (the private interface every swap chain answers), and
# a DirectComposition surface made from it shows the frames with their source size and matrix. The swap
# chains are DXVK's: DXVK_DIR names a build of our DXVK branch (dxgi.dll and d3d11.dll for x64).
# test/swaphandle-expected.txt is the probe's output on Windows 11.
#   WINE=/opt/wine-sg/bin/wine DXVK_DIR=... test/swaphandle-gate.sh
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
MINGW="${MINGWXX:-x86_64-w64-mingw32-g++}"
for need in xvfb-run "$MINGW"; do command -v "$need" >/dev/null || { echo "SKIP: $need missing"; exit 77; }; done
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
[ -f "${DXVK_DIR:-}/dxgi.dll" ] && [ -f "$DXVK_DIR/d3d11.dll" ] || { echo "SKIP: DXVK_DIR names no DXVK build"; exit 77; }
T=$(mktemp -d /var/tmp/sg-swaphandle.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
export MESA_VK_WSI_DEBUG=sw DXVK_LOG_LEVEL=none
cleanup() { "$WINESERVER" -k 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
unset WAYLAND_DISPLAY
TMPDIR=/var/tmp "$MINGW" -O1 -w -static -o "$T/probe.exe" "$HERE/swaphandle-probe.cpp" \
    -ld3d11 -ldxgi -luuid -lgdi32 || { echo "FAIL  the probe did not build"; exit 1; }
mkdir -p "$WINEPREFIX"
(unset DISPLAY; timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1; timeout 60 "$WINESERVER" -w)
cp "$DXVK_DIR/dxgi.dll" "$DXVK_DIR/d3d11.dll" "$WINEPREFIX/drive_c/windows/system32/"
export WINEDLLOVERRIDES="$WINEDLLOVERRIDES;dxgi,d3d11=n"
timeout -s KILL 60 xvfb-run -a -s '-screen 0 1024x768x24' "$WINE" "$T/probe.exe" handle 2>/dev/null | tr -d '\r' | grep -v '^X connection to ' > "$T/out"
if diff "$HERE/swaphandle-expected.txt" "$T/out"; then echo "PASS  as on Windows"; else echo "FAIL  differs from Windows"; exit 1; fi
