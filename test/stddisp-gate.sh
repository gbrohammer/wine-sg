#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# ITypeInfo::Invoke through a coclass: CreateDispTypeInfo's coclass (what
# CreateStdDispatch is usually given) invokes its interface's members, a type
# library's coclass answers E_NOTIMPL. Expected lines are what Windows 11
# 24H2 gave the probe.
#
#   WINE=/opt/wine-sg/bin/wine test/stddisp-gate.sh
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
RC=0
pass() { printf 'PASS  %s\n' "$*"; }
fail() { printf 'FAIL  %s\n' "$*"; RC=1; }
command -v "$MINGW" >/dev/null || { echo "SKIP: $MINGW not installed"; exit 77; }
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-stddisp.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINESERVER
cleanup() { "$WINESERVER" -k 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
TMPDIR=/var/tmp "$MINGW" -O1 -o "$T/stddisp-probe.exe" "$HERE/stddisp-probe.c" -loleaut32 -lole32 -luuid \
    || { fail "probe did not build"; exit 1; }
mkdir -p "$WINEPREFIX"
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1
"$WINESERVER" -w
out=$(timeout -s KILL 100 "$WINE" "$T/stddisp-probe.exe" 2>/dev/null | tr -d '\r')
printf '%s\n' "$out" | sed 's/^/      /'
expect() { if printf '%s\n' "$out" | grep -qxF "$1"; then pass "$2"; else fail "$2"; fi; }
expect "coclass Invoke id 1 flags 1: 0 calls 1 vt 8" "a method through CreateDispTypeInfo's coclass"
expect "coclass Invoke id 1 flags 2: 0x80020003 calls 0 vt 0" "a method is not a property"
expect "coclass Invoke id 1 flags 3: 0 calls 1 vt 8" "method-or-property flags call the method"
expect "coclass Invoke id 2 flags 2: 0 calls 1 vt 3" "a property get through the coclass"
expect "coclass Invoke id 3 flags 1: 0x80020003 calls 0 vt 0" "an unknown member"
expect "coclass DispInvoke id 1 flags 1: 0 calls 1 vt 8" "DispInvoke (CreateStdDispatch's Invoke) through the coclass"
expect "interface Invoke id 1 flags 1: 0 calls 1 vt 8" "the interface itself"
expect "StdFont coclass Invoke Name: 0x80004001 vt 0" "a type library's coclass: E_NOTIMPL"
exit $RC
