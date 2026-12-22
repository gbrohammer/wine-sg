#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# Background tasks that come due in the same check all run, and run again when they are next due.
# The broker kept its per-task running counts in an array that moved as it grew, while a running
# task's thread held a pointer to its count: the count then went down in freed memory. The task
# counted as running for good and never ran again, and whatever had the memory next was changed
# (a list entry of combase's, whose next reader crashed the desktop's process).
# No task here has a server to start: the broker starts them, records the time and is done.
#   WINE=/opt/wine-sg/bin/wine test/bgbroker-gate.sh
set -u
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
RC=0
pass() { printf 'PASS  %s\n' "$1"; }
fail() { printf 'FAIL  %s\n' "$1"; RC=1; }
command -v xvfb-run >/dev/null || { echo "SKIP: needs xvfb-run"; exit 77; }
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-bgbroker.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
cleanup() { "$WINESERVER" -k 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
unset WAYLAND_DISPLAY
mkdir -p "$WINEPREFIX"
(unset DISPLAY; timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1; timeout 60 "$WINESERVER" -w)
KEY='HKEY_CURRENT_USER\Software\Wine\BackgroundTasks\Gate_test'
N=4
{
    printf 'Windows Registry Editor Version 5.00\r\n\r\n'
    for i in $(seq $N); do
        printf '[%s\\{07A87757-643E-4FC3-8E4D-0CB04CF59F0%d}]\r\n' "$KEY" "$i"
        printf '"Name"="Task%d"\r\n"AppId"="Gate_test!App"\r\n"EntryPoint"="Gate.Task"\r\n' "$i"
        printf '"EntryPointClsid"="{B8C1DCAE-5020-4F5D-BA2A-85292744E33%d}"\r\n' "$i"
        printf '"Trigger"="Time"\r\n"FreshnessTime"=dword:0000000f\r\n"OneShot"=dword:00000000\r\n'
        printf '"Conditions"=hex:\r\n"Registered"=hex(b):00,00,00,00,dc,8b,dd,01\r\n\r\n'
    done
} > "$WINEPREFIX/drive_c/tasks.reg"
cat > "$T/session.sh" <<EOF
#!/bin/sh
W() { timeout -s KILL 20 "$WINE" "\$@" 2>/dev/null | tr -d '\r'; }
ran() { W reg query '$KEY' /s /v LastRun | grep -c 'LastRun.*REG'; }
W reg import 'C:\\tasks.reg'
"$WINE" notepad >/dev/null 2>&1 &
sleep 5
echo "first \$(ran)" >> "$T/log"
# due again
for i in \$(seq $N); do W reg delete "$KEY\\\\{07A87757-643E-4FC3-8E4D-0CB04CF59F0\$i}" /v LastRun /f; done
sleep 3
echo "again \$(ran)" >> "$T/log"
EOF
chmod +x "$T/session.sh"
timeout -s KILL 120 xvfb-run -a -s '-screen 0 1024x768x24' "$T/session.sh" >/dev/null
sed 's/^/      /' "$T/log"
grep -qx "first $N" "$T/log" && pass "all $N due tasks ran" || fail "due tasks: $(grep first "$T/log")"
grep -qx "again $N" "$T/log" && pass "all $N ran again when due again" || fail "due again: $(grep again "$T/log")"
exit $RC
