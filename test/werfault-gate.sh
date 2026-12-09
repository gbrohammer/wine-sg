#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# Windows Error Reporting's fault reports (programs/werfault): an unhandled
# exception and a fail-fast each give an "Application Error" event 1000 in
# the Application log with Windows' fifteen strings, and, with the LocalDumps
# key, a dump <exe>.<pid>.dmp in %LOCALAPPDATA%\CrashDumps; a process that
# set SEM_NOGPFAULTERRORBOX gets neither. Expected values are what Windows 11
# 24H2 gave the same cases.
#
#   WINE=/opt/wine-sg/bin/wine test/werfault-gate.sh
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
T=$(mktemp -d /var/tmp/sg-werfault.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINESERVER
cleanup() { "$WINESERVER" -k 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
TMPDIR=/var/tmp "$MINGW" -O1 -o "$T/werfault-probe.exe" "$HERE/werfault-probe.c" || { fail "probe did not build"; exit 1; }
mkdir -p "$WINEPREFIX"
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1
"$WINESERVER" -w
# no crash dialog from the debugger that follows the report
"$WINE" reg add 'HKCU\Software\Wine\WineDbg' /v ShowCrashDialog /t REG_DWORD /d 0 /f >/dev/null 2>&1
"$WINE" reg add 'HKLM\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps' /reg:64 /f >/dev/null 2>&1
out=$(timeout -s KILL 200 "$WINE" "$T/werfault-probe.exe" 2>/dev/null | tr -d '\r')
printf '%s\n' "$out" | sed 's/^/      /'
expect() { if printf '%s\n' "$out" | grep -qx "$1"; then pass "$2"; else fail "$2 ($(printf '%s\n' "$out" | grep "^${1%%=*}=" || echo none))"; fi; }
expect "av.event=1" "an access violation is logged as Application Error 1000"
expect "av.code=c0000005" "  with its code, as Windows writes it"
expect "av.module=werfault-probe.exe" "  the faulting module"
expect "av.offset_in_fault_here=in" "  the fault offset inside the faulting function"
expect "av.offset_digits=16" "  as sixteen hex digits"
expect "av.path_is_self=1" "  the application and module paths"
expect "av.report_id_len=36" "  and a report id"
expect "av.start_hex=1" "  and the start time in hexadecimal, as ReadEventLog shows it on Windows"
expect "av.dump=1" "  and LocalDumps gets <exe>.<pid>.dmp"
expect "av.exit=0xc0000005" "  and the process ends with the exception's code"
expect "nogp.event=0" "SEM_NOGPFAULTERRORBOX: no event"
expect "nogp.dump=0" "  and no dump"
expect "ff.event=1" "a fail-fast is logged"
expect "ff.code=c0000602" "  as STATUS_FAIL_FAST_EXCEPTION without a record"
expect "ff.dump=1" "  with a dump"
expect "ffrec.code=80004002" "a fail-fast with a record keeps its code"
expect "ffrec.offset_in_fault_here=in" "  and its address"
expect "ffrec.exit=0x80004002" "  and the process ends with that code"
[ $RC = 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $RC
