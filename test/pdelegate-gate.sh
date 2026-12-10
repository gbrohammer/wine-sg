#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# A specialized parameterized delegate (AsyncOperationCompletedHandler<String>,
# TypedEventHandler<A, B> ...) is marshaled with its own IID, not the
# template's PIID: widl wrote the template's PIID into the format strings of
# the generated proxies, so put_Completed through WinTypes' proxy asked the
# handler for an interface nothing implements and failed with E_NOINTERFACE.
# test/pdelegate-probe.c calls an IAsyncOperation<String> of the MTA from an
# STA: GetResults, then put_Completed with the STA's own handler, which the
# operation calls back. The expected lines are what Windows 11 24H2 gave.
#
#   WINE=/opt/wine-sg/bin/wine test/pdelegate-gate.sh
# Mutant (tools/widl/typegen.c, -D): SG_MUTANT_WIDL_DELEGATE_PIID.
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
command -v x86_64-w64-mingw32-gcc >/dev/null || { echo "SKIP: x86_64-w64-mingw32-gcc not installed"; exit 77; }
command -v Xvfb >/dev/null || { echo "SKIP: needs Xvfb"; exit 77; }
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-pdelegate.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
DISP=:393
Xvfb "$DISP" -screen 0 1024x768x24 >"$T/xvfb.log" 2>&1 &
XPID=$!
cleanup() { "$WINESERVER" -k 2>/dev/null; kill "$XPID" 2>/dev/null; rm -rf "$T" "${SG_GATE_HOME:-$T}"; }
trap cleanup EXIT INT TERM
TMPDIR=/var/tmp x86_64-w64-mingw32-gcc -O1 -o "$T/probe.exe" "$HERE/pdelegate-probe.c" -lole32 -luuid \
    || { echo "FAIL  probe did not build"; exit 1; }
mkdir -p "$WINEPREFIX"
timeout -s KILL 300 env DISPLAY="$DISP" "$WINE" wineboot -i >/dev/null 2>&1
"$WINESERVER" -w
RC=0
pass() { printf 'PASS  %s\n' "$*"; }
fail() { printf 'FAIL  %s\n' "$*"; RC=1; }
out=$(cd "$T" && timeout -s KILL 60 env DISPLAY="$DISP" "$WINE" "$T/probe.exe" 2>/dev/null </dev/null | tr -d '\r')
printf '%s\n' "$out" | sed 's/^/      /'
expect() { if printf '%s\n' "$out" | grep -qxF "$1"; then pass "$2"; else fail "$2 (want $1)"; fi; }
expect "Marshal=0"        "the operation is marshaled"
expect "Unmarshal=0"      "the STA gets a proxy"
expect "IsProxy=1"        "it is a proxy, not the object"
expect "GetResults=0"     "GetResults through the proxy"
expect "Result=result"    "the result string arrives"
expect "PutCompleted=0"   "put_Completed with the STA's handler succeeds"
expect "HandlerCalls=1"   "the handler is called back once"
expect "HandlerStatus=1"  "with status Completed"
expect "TemplateQI=0"     "nobody asks the handler for the template's PIID"
expect "Finished=1"       "the call finishes"
expect "Done=1"           "probe ran to the end"
exit $RC
