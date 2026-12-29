#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# A COM call returns when the method did, whatever signals the event its caller waits for (test/callwait-probe.c).
# Windows 11 fails such a call without crashing; here it is waited for. The caller's message is on its stack: a caller that returned early left
# the method's thread with freed memory.
#   WINE=/opt/wine-sg/bin/wine test/callwait-gate.sh
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
command -v "$MINGW" >/dev/null || { echo "SKIP: $MINGW missing"; exit 77; }
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-callwait.XXXXXX)
cleanup() { WINEPREFIX="$T/prefix" "$WINESERVER" -k 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
TMPDIR=/var/tmp "$MINGW" -O2 -o "$T/probe.exe" "$HERE/callwait-probe.c" -lole32 -luuid || { echo "FAIL  the probe did not build"; exit 1; }
mkdir -p "$T/prefix"
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
unset DISPLAY WAYLAND_DISPLAY
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1; timeout 60 "$WINESERVER" -w
timeout -s KILL 60 "$WINE" "$T/probe.exe" 2>/dev/null </dev/null | tr -d '\r' > "$T/out"
{ for w in mta sta; do echo "$w unmarshal=0"; for i in 1 2 3 4; do echo "$w call=0x1 still_running=0"; done; done; echo done; } > "$T/expected"
if diff "$T/expected" "$T/out"; then echo "PASS  each call returned after its method"; echo "RESULT: PASS"
else echo "FAIL  a call returned before its method did, or failed"; echo "RESULT: FAIL"; exit 1; fi
