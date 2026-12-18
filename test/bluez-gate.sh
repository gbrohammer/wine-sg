#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# The Bluetooth driver's watcher queued every BlueZ event without a pending call (an
# adapter's property changed with nothing invalidated: its class when a media player
# registers, Powered, Discovering...) by handing libdbus a NULL pending call to notify on.
# libdbus treats that as a fatal check failure and aborts; Wine then spun the driver host's
# thread at full CPU in the abort's unwinding, and the radio got no more events. An event that
# did have a pending call never got its notify set, so invalidated properties were never read
# back. Interfaces and invalidated property lists were also read up to, but not including,
# their last element.
# A stand-in BlueZ (test/bluez-stub.c) on a private system bus has one adapter and changes it
# on command; test/bluez-probe.c lists the radios as a program sees them.
#   WINE=/opt/wine-sg/bin/wine test/bluez-gate.sh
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
T=$(mktemp -d /var/tmp/sg-bluez.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
BUS_PID= STUB_PID=
cleanup() { "$WINESERVER" -k 2>/dev/null; exec 3>&-; [ -n "$STUB_PID" ] && kill "$STUB_PID" 2>/dev/null
            [ -n "$BUS_PID" ] && kill "$BUS_PID" 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
unset DISPLAY WAYLAND_DISPLAY
TMPDIR=/var/tmp "$MINGW" -O2 -o "$T/bluez-probe.exe" "$HERE/bluez-probe.c" || { fail "the probe did not build"; exit 1; }
cc -O2 -o "$T/bluez-stub" "$HERE/bluez-stub.c" $(pkg-config --cflags --libs dbus-1) || { fail "the stand-in did not build"; exit 1; }

dbus-daemon --session --nofork --address="unix:path=$T/bus" >/dev/null 2>&1 &
BUS_PID=$!
for i in 1 2 3 4 5 6 7 8 9 10; do [ -S "$T/bus" ] && break; sleep 0.2; done
export DBUS_SYSTEM_BUS_ADDRESS="unix:path=$T/bus"
mkfifo "$T/cmd"
"$T/bluez-stub" "$T/log" < "$T/cmd" &
STUB_PID=$!
exec 3> "$T/cmd"
for i in 1 2 3 4 5 6 7 8 9 10; do grep -q ready "$T/log" 2>/dev/null && break; sleep 0.2; done
grep -q ready "$T/log" || { fail "the stand-in did not start"; exit 1; }

mkdir -p "$WINEPREFIX"
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1
timeout -s KILL 60 "$WINESERVER" -w
cp "$T/bluez-probe.exe" "$WINEPREFIX/drive_c/"
cd "$WINEPREFIX/drive_c"
# the driver host's messages (libdbus prints its own) go where the first process's do
timeout -s KILL 60 "$WINE" bluez-probe.exe wait 45 > "$T/host.err" 2>&1 &
probe() { timeout -s KILL 20 "$WINE" bluez-probe.exe 2>/dev/null | tr -d '\r'; }
waitfor() { i=0; while [ $i -lt 40 ]; do probe > "$T/radios"; grep -q "$1" "$T/radios" && return 0; sleep 0.25; i=$((i+1)); done; return 1; }

waitfor ' 0x104 00:11:22:33:44:55' && pass "the stand-in's adapter is a radio" ||
    { fail "no radio: $(tr '\n' ';' < "$T/radios") bus: $(grep call "$T/log" | sort -u | tr '\n' ';')"; exit 1; }
grep -q '^radio gate-radio 0x104 ' "$T/radios" && pass "the radio has the adapter's name" ||
    fail "the radio's name: $(tr '\n' ';' < "$T/radios")"

echo class >&3
waitfor 'radio gate-radio 0x6c0104 00:11:22:33:44:55' && pass "an adapter's changed class reaches the radio, which keeps its name and address" ||
    fail "after the class change: $(tr '\n' ';' < "$T/radios")"
grep -q 'dbus.*assertion' "$T/host.err" && fail "libdbus: $(grep -m1 assertion "$T/host.err")" ||
    pass "no libdbus check fails on an event without a pending call"
busy=0
for p in $(for q in $(pgrep -f winedevice.exe); do tr '\0' '\n' < /proc/$q/environ 2>/dev/null | grep -qx "WINEPREFIX=$WINEPREFIX" && echo $q; done 2>/dev/null); do
    a=$(awk '{print $14+$15}' /proc/$p/stat); sleep 2; b=$(awk '{print $14+$15}' /proc/$p/stat)
    [ $((b-a)) -gt 50 ] && busy=$((b-a))
done
[ $busy = 0 ] && pass "the driver hosts stay idle" || fail "a driver host used $busy ticks in 2 s"

echo name >&3
waitfor 'radio gate-radio-renamed ' && pass "an invalidated name is read back" ||
    fail "after the name was invalidated: $(tr '\n' ';' < "$T/radios")"

echo add >&3
waitfor 'radios 2' && pass "an adapter added as the last of its interfaces is a radio" ||
    fail "after the second adapter: $(tr '\n' ';' < "$T/radios")"
sed 's/^/      /' "$T/log" | sort -u
[ $RC = 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $RC
