#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# abort() ends a program as Windows' runtimes do: the UCRT (ucrtbase abort
# and terminate) with __fastfail(FAST_FAIL_FATAL_APP_EXIT), reported as an
# Application Error c0000409 in ucrtbase.dll, also after a SIGABRT handler
# returns; msvcrt.dll with a STATUS_FATAL_APP_EXIT report at the caller and
# exit code 3; nothing reported with _CALL_REPORTFAULT cleared. Expected
# lines are what Windows 11 24H2 gave the probe.
#
#   WINE=/opt/wine-sg/bin/wine test/abort-gate.sh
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
T=$(mktemp -d /var/tmp/sg-abort.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINESERVER
cleanup() { "$WINESERVER" -k 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
TMPDIR=/var/tmp "$MINGW" -O1 -o "$T/abort-probe.exe" "$HERE/abort-probe.c" || { fail "probe did not build"; exit 1; }
mkdir -p "$WINEPREFIX"
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1
"$WINESERVER" -w
# no crash dialog from the debugger that follows the report
"$WINE" reg add 'HKCU\Software\Wine\WineDbg' /v ShowCrashDialog /t REG_DWORD /d 0 /f >/dev/null 2>&1
out=$(timeout -s KILL 200 "$WINE" "$T/abort-probe.exe" 2>/dev/null | tr -d '\r')
printf '%s\n' "$out" | sed 's/^/      /'
expect() { if printf '%s\n' "$out" | grep -qxF "$1"; then pass "$2"; else fail "$2"; fi; }
expect "ucrt-abort: exit 0xc0000409, event code c0000409 module ucrtbase.dll" "ucrtbase abort: a reported fail-fast"
expect "ucrt-terminate: exit 0xc0000409, event code c0000409 module ucrtbase.dll" "ucrtbase terminate: the same"
expect "msvcrt-abort: exit 0x3, event code 40000015 module abort-probe.exe" "msvcrt abort: STATUS_FATAL_APP_EXIT reported at the caller, exit code 3"
expect "ucrt-abort-handler: exit 0xc0000409, event code c0000409 module ucrtbase.dll" "a SIGABRT handler that returns: still a fail-fast"
expect "ucrt-abort-nofault: exit 0x3, no event" "_CALL_REPORTFAULT cleared: exit code 3, no report"
expect "msvcr120-abort: exit 0xc0000409, event code c0000409 module msvcr120.dll" "msvcr120 abort: a fail-fast, like the UCRT"
expect "msvcr120-abort-handler: exit 0xc0000409, event code c0000409 module msvcr120.dll" "msvcr120, after a handler: the same"
expect "msvcr120-abort-nofault: exit 0x3, no event" "msvcr120, _CALL_REPORTFAULT cleared: exit code 3"
[ $RC = 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $RC
