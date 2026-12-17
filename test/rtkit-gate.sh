#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# RealtimeKit (the host's grantor of realtime scheduling and negative nice values, used
# without RLIMIT_RTPRIO/RLIMIT_NICE, a desktop user's default) grants each user a few threads
# at a time and a few requests in 20 seconds, shared with the sound server and the
# compositor. The server asked it for every thread above normal priority, twice for a
# time-critical one (a nice value, then realtime), and never asked again after a refusal: a
# browser engine's raised threads used the user's share up, and an audio thread started
# later ran at normal priority and broke up under load. Now only time-critical threads are
# taken to it, with one request, and a refused one is asked for again.
# A stand-in RealtimeKit (test/rtkit-stub.c) on a private system bus records the requests and
# refuses the first; test/rtkit-probe.c raises two time-critical threads and two others.
#   WINE=/opt/wine-sg/bin/wine test/rtkit-gate.sh
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
RC=0
pass() { printf 'PASS  %s\n' "$1"; }
fail() { printf 'FAIL  %s\n' "$1"; RC=1; }
command -v "$MINGW" >/dev/null || { echo "SKIP: $MINGW missing"; exit 77; }
command -v dbus-daemon >/dev/null || { echo "SKIP: needs dbus-daemon"; exit 77; }
pkg-config --exists dbus-1 || { echo "SKIP: needs dbus-1 development files"; exit 77; }
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-rtkit.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
BUS_PID=
cleanup() { "$WINESERVER" -k 2>/dev/null; [ -n "$BUS_PID" ] && kill "$BUS_PID" 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
unset DISPLAY WAYLAND_DISPLAY
TMPDIR=/var/tmp "$MINGW" -O2 -o "$T/rtkit-probe.exe" "$HERE/rtkit-probe.c" || { fail "the probe did not build"; exit 1; }
cc -O2 -o "$T/rtkit-stub" "$HERE/rtkit-stub.c" $(pkg-config --cflags --libs dbus-1) || { fail "the stand-in did not build"; exit 1; }

# a private bus the server takes for the system bus, with the stand-in on it
dbus-daemon --session --nofork --address="unix:path=$T/bus" >/dev/null 2>&1 &
BUS_PID=$!
for i in 1 2 3 4 5 6 7 8 9 10; do [ -S "$T/bus" ] && break; sleep 0.2; done
export DBUS_SYSTEM_BUS_ADDRESS="unix:path=$T/bus"
"$T/rtkit-stub" "$T/log" 1 &
for i in 1 2 3 4 5 6 7 8 9 10; do grep -q ready "$T/log" 2>/dev/null && break; sleep 0.2; done
grep -q ready "$T/log" || { fail "the stand-in did not start"; exit 1; }

# as a desktop user: no realtime or negative nice values without RealtimeKit
run() { prlimit --rtprio=0:0 --nice=0:0 -- "$@"; }
mkdir -p "$WINEPREFIX"
run timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1
"$WINESERVER" -w
: > "$T/log.boot"; grep -v ready "$T/log" > "$T/log.boot"; : > "$T/log"
cp "$T/rtkit-probe.exe" "$WINEPREFIX/drive_c/"
(cd "$WINEPREFIX/drive_c" && run timeout -s KILL 30 "$WINE" rtkit-probe.exe 8 > "$T/probe.out" 2>&1) &
PROBE=$!
sleep 6
# the probe's threads by name
# the probe's process, from the stand-in's record of its threads' requests
pid=$(awk '$1 == "realtime" { print $2; exit }' "$T/log")
[ -n "$pid" ] && for t in /proc/$pid/task/*; do echo "$(basename "$t") $(cat "$t/comm")"; done > "$T/threads"
wait "$PROBE"
tid() { awk -v n="$1" '$2 == n { print $1 }' "$T/threads"; }
lines() { awk -v t="$1" -v k="$2" '$1 == k && $3 == t' "$T/log"; }
sed 's/^/      /' "$T/log"
grep -q done "$T/probe.out" && pass "the probe ran" || fail "the probe: $(cat "$T/probe.out")"
sed "s/^/      thread /" "$T/threads"
for n in tc-one tc-two above highest; do [ -n "$(tid $n)" ] || fail "no thread named $n"; done
one=$(tid tc-one) two=$(tid tc-two)
quiet=1; for n in above highest; do t=$(tid $n); [ -n "$t" ] && [ -n "$(awk -v t="$t" '$3 == t' "$T/log")" ] && quiet=0; done
[ $quiet = 1 ] && pass "threads only above normal take nothing from RealtimeKit" || fail "an above-normal thread asked RealtimeKit: $(grep -E " ($(tid above)|$(tid highest)) " "$T/log" | tr '\n' ';')"
[ -n "$one" ] && [ "$(lines "$one" realtime | head -1 | awk '{print $5}')" = refused ] &&
    [ "$(lines "$one" realtime | sed -n 2p | awk '{print $5}')" = granted ] &&
    pass "a refused time-critical thread is asked for again, and granted" ||
    fail "the refused thread: $(lines "$one" realtime | tr '\n' ';')"
[ -n "$two" ] && [ "$(lines "$two" realtime | wc -l)" = 1 ] && [ -z "$(lines "$two" nice)" ] &&
    pass "a granted time-critical thread takes one request" ||
    fail "the granted thread: $(awk -v t="$two" '$3 == t' "$T/log" | tr '\n' ';')"
[ "$(lines "$one" nice | wc -l)" -le 1 ] && pass "a refused thread asks for its nice value at most once" ||
    fail "nice requests for the refused thread: $(lines "$one" nice | wc -l)"
awk '$1 == "nice" && $2 == $3' "$T/log" | grep -q granted && pass "the server takes the time-critical threads' nice value" ||
    fail "no nice value for the server"
[ $RC = 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $RC
