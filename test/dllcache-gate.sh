#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# COM's cache of in-process server DLLs used from several apartments at once (combase
# apartment.c). Threads of single-threaded apartments get a class object and leave their
# apartment, which frees the DLLs it loaded that may unload; threads of the multithreaded
# apartment get the same class object and free unused libraries. A record of the shared list
# that one apartment's last release was freeing could be taken by another apartment's lookup,
# which then compared names in, and called through, freed memory (a page fault reading
# 0xffffffffffffffff in _wcsicmp_l from apartment_getclassobject, or in
# apartment_freeunusedlibraries). test/dllcache-probe.c with test/dllcache-server.c; heap
# free checking (warn+heap) makes freed memory fault at once. Three runs of 5 s with four
# threads of each kind (each run faulted before the fix); on Windows 11 the probe ends with
# "done" and no failures.
#   WINE=/opt/wine-sg/bin/wine test/dllcache-gate.sh
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
command -v "$MINGW" >/dev/null || { echo "SKIP: $MINGW missing"; exit 77; }
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-dllcache.XXXXXX)
cleanup() { WINEPREFIX="$T/prefix" "$WINESERVER" -k 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
TMPDIR=/var/tmp "$MINGW" -O2 -shared -o "$T/dllcache-server.dll" "$HERE/dllcache-server.c" -luuid || { echo "FAIL  the server did not build"; exit 1; }
TMPDIR=/var/tmp "$MINGW" -O2 -o "$T/dllcache-probe.exe" "$HERE/dllcache-probe.c" -lole32 -luuid -ladvapi32 || { echo "FAIL  the probe did not build"; exit 1; }
mkdir -p "$T/home" "$T/prefix"
export HOME="$T/home" WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
unset DISPLAY WAYLAND_DISPLAY
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1
"$WINESERVER" -w
rm -f "$WINEPREFIX/dosdevices/z:"
cp "$T/dllcache-server.dll" "$T/dllcache-probe.exe" "$WINEPREFIX/drive_c/"
RC=0
for run in 1 2 3; do
    out=$(cd "$WINEPREFIX/drive_c" && WINEDEBUG=warn+heap timeout -s KILL 60 "$WINE" dllcache-probe.exe 'C:\dllcache-server.dll' 5 2>"$T/err$run" </dev/null | tr -d '\r')
    "$WINESERVER" -k 2>/dev/null; "$WINESERVER" -w
    printf '%s\n' "$out" | sed 's/^/      /'
    faults=$(grep -c 'Unhandled\|page fault' "$T/err$run")
    if [ "$faults" = 0 ]; then printf 'PASS  run %s: no fault\n' $run
    else printf 'FAIL  run %s: %s faults\n' $run "$faults"; grep -m4 'page fault\|^wine: *[0-9] ' "$T/err$run" | sed 's/^/      /'; RC=1; fi
    if printf '%s\n' "$out" | grep -q '^done sta=[1-9][0-9]* mta=[1-9]'; then printf 'PASS  run %s: both kinds of apartment ran to the end\n' $run
    else printf 'FAIL  run %s: the probe did not finish\n' $run; RC=1; fi
    if printf '%s\n' "$out" | grep -q '^failures=0$'; then printf 'PASS  run %s: every class object was got\n' $run
    else printf 'FAIL  run %s: CoGetClassObject failed\n' $run; RC=1; fi
done
[ $RC = 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $RC
