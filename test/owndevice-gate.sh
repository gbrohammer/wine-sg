#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# Direct2D targets that are on no device of the program's (WIC bitmaps, DCs), whatever their factory, share
# one Direct3D device, and so do DirectComposition's own pictures (surfaces of a surface handle, targets of
# a program that gave no device) (teams/0260). Each had one: tens of MB, some 28 threads and 50 ms.
# Eight targets drawn from eight threads at once keep their own pictures.
# DXVK_DIR names a build of our DXVK branch (dxgi.dll, d3d11.dll and d3d10core.dll for x64).
#   WINE=/opt/wine-sg/bin/wine DXVK_DIR=... test/owndevice-gate.sh
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
RC=0
pass() { printf 'PASS  %s\n' "$*"; }
fail() { printf 'FAIL  %s\n' "$*"; RC=1; }
for need in xvfb-run "$MINGW"; do command -v "$need" >/dev/null || { echo "SKIP: $need missing"; exit 77; }; done
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
for f in dxgi d3d11 d3d10core; do [ -f "${DXVK_DIR:-}/$f.dll" ] || { echo "SKIP: DXVK_DIR names no DXVK build"; exit 77; }; done
T=$(mktemp -d /var/tmp/sg-owndevice.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe,winedbg.exe=d" WINESERVER
export MESA_VK_WSI_DEBUG=sw DXVK_LOG_LEVEL=none
cleanup() { "$WINESERVER" -k 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
unset WAYLAND_DISPLAY
TMPDIR=/var/tmp "$MINGW" -O1 -o "$T/probe.exe" "$HERE/owndevice-probe.c" -lole32 -luuid -ld2d1 -lwindowscodecs -ldcomp \
    || { echo "FAIL  the probe did not build"; exit 1; }
mkdir -p "$WINEPREFIX"
(unset DISPLAY; timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1; timeout 60 "$WINESERVER" -w)
cp "$DXVK_DIR/dxgi.dll" "$DXVK_DIR/d3d11.dll" "$DXVK_DIR/d3d10core.dll" "$WINEPREFIX/drive_c/windows/system32/"
export WINEDLLOVERRIDES="$WINEDLLOVERRIDES;dxgi,d3d11,d3d10core=n"
timeout -s KILL 90 xvfb-run -a -s '-screen 0 1024x768x24' "$WINE" "$T/probe.exe" 2>/dev/null | tr -d '\r' > "$T/out"
sed 's/^/  /' "$T/out"
set -- $(sed -n 's/^wic //p' "$T/out")
[ $# = 3 ] && [ "$3" -le $(($2 + 3)) ] && pass "eight factories' targets share a device" || fail "each factory has a device: ${*:-no output}"
grep -qx 'pixels 8' "$T/out" && pass "drawn from eight threads, each target has its own picture" || fail "the targets' pictures are mixed up"
set -- $(sed -n 's/^handle //p' "$T/out")
[ $# = 3 ] && [ "$3" -le $(($2 + 3)) ] && pass "eight surface handles' surfaces share a device" || fail "each surface has a device: ${*:-no output}"
[ $RC = 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $RC
