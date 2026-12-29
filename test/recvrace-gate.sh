#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# ntdll's socket receives (teams/0275): once a receive is queued, another thread may complete it and free
# its state. The thread that asked for it still wrote the socket's control message options there, into
# freed memory, which broke the heap ("corrupted double-linked list"). A guard allocator watches.
#   WINE=/opt/wine-sg/bin/wine test/recvrace-gate.sh
set -u
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
for need in "$MINGW" cc; do command -v "$need" >/dev/null || { echo "SKIP: $need missing"; exit 77; }; done
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-recvrace.XXXXXX)
trap 'WINEPREFIX="$T/prefix" "$WINESERVER" -k 2>/dev/null; rm -rf "$T"' EXIT INT TERM
TMPDIR=/var/tmp "$MINGW" -O1 -o "$T/probe.exe" "$HERE/recvrace-probe.c" -lws2_32 || { echo "FAIL  the probe did not build"; exit 1; }
TMPDIR=/var/tmp cc -O2 -g -shared -fPIC -o "$T/guard.so" "$HERE/guard-malloc.c" || { echo "FAIL  the allocator did not build"; exit 1; }
unset WAYLAND_DISPLAY DISPLAY
export WINEPREFIX="$T/prefix" WINEDEBUG="${GATE_DEBUG:--all}" WINESERVER
export WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d"
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1
rc=0
for n in 1 2 3; do
    GUARD_MB=4 LD_PRELOAD="$T/guard.so" timeout -s KILL 30 "$WINE" "$T/probe.exe" 6 >"$T/out" 2>"$T/err" </dev/null; r=$?
    if [ $r = 0 ] && ! grep -aq '^HG:' "$T/err"; then tr -d '\r' <"$T/out"
    else echo "FAIL  run $n: exit $r $(tr -d '\r' <"$T/out") $(grep -am1 '^HG:' "$T/err")"; grep -a -A22 '^HG allocated' "$T/err" | sed 's/^/    /'; rc=1; fi
done
[ $rc = 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $rc
