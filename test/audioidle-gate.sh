#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# A stream that a program stopped and kept goes idle and costs no thread (teams/0259).
#
# Programs keep a stopped stream for good (a player keeps one per track, for its session
# control). Its timer thread waited, was woken with every period of the streams that played,
# and kept its realtime priority, of which RealtimeKit grants a user 25 in all: after a few
# dozen tracks the playing stream's thread got none, and sound broke up under load.
#
# On a private PipeWire, test/audioidle-probe.c plays 12 streams, stops them, counts its
# threads, and starts them again, also around the time a stream goes idle.
#
#   WINE=/opt/wine-sg/bin/wine test/audioidle-gate.sh
#   AUDIOIDLE_PROBE=audioidle-probe.exe  a probe built elsewhere (no mingw here)
# Skips (77) without PipeWire, WirePlumber, pactl or mingw.
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="$(sg_wineserver)"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
RC=0
PROBE="${AUDIOIDLE_PROBE:-}"
pass() { printf 'PASS  %s\n' "$*"; }
fail() { printf 'FAIL  %s\n' "$*"; RC=1; }
for need in pipewire wireplumber pactl awk ${PROBE:-"$MINGW"}; do
    command -v "$need" >/dev/null || { echo "SKIP: $need missing"; exit 77; }
done
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
case "$XDG_RUNTIME_DIR" in /run/user/*|'') echo "refusing: XDG_RUNTIME_DIR is '$XDG_RUNTIME_DIR'"; exit 1 ;; esac

T=$(mktemp -d /var/tmp/sg-audioidle.XXXXXX)
PIDS=""
cleanup() {
    WINEPREFIX="$T/prefix" "$WINESERVER" -k 2>/dev/null; sg_kill_prefix "$T/prefix"
    for p in $PIDS; do kill "$p" 2>/dev/null; done
    rm -rf "$T"
}
trap cleanup EXIT INT TERM

if [ -n "$PROBE" ]; then cp "$PROBE" "$T/audioidle-probe.exe"
else "$MINGW" -O1 -o "$T/audioidle-probe.exe" "$HERE/audioidle-probe.c" -lole32 -luuid \
    || { echo "FAIL  probe did not build"; exit 1; }
fi

# WirePlumber keeps programs' volumes (restore-stream) under XDG_STATE_HOME: the gate's own
export XDG_STATE_HOME="$T/state"
# --- the private sound server ---------------------------------------------------------
mkdir -p "$T/pw" "$T/wp/wireplumber.conf.d"
cat > "$T/pw/pipewire.conf" <<'EOF'
context.properties = { core.daemon = true core.name = pipewire-0 default.clock.rate = 48000
    default.clock.quantum = 1024 default.clock.min-quantum = 32 default.clock.max-quantum = 2048 }
context.spa-libs = { audio.convert.* = audioconvert/libspa-audioconvert audio.adapt = audioconvert/libspa-audioconvert
    support.* = support/libspa-support }
context.modules = [
    { name = libpipewire-module-rt args = { nice.level = -11 rt.prio = 88 } flags = [ ifexists nofail ] }
    { name = libpipewire-module-protocol-native } { name = libpipewire-module-profiler }
    { name = libpipewire-module-metadata } { name = libpipewire-module-spa-node-factory }
    { name = libpipewire-module-client-node } { name = libpipewire-module-access }
    { name = libpipewire-module-adapter } { name = libpipewire-module-link-factory }
    { name = libpipewire-module-protocol-pulse }
]
pulse.properties = { server.address = [ "unix:native" ] }
context.objects = [
    { factory = metadata args = { metadata.name = default } }
    { factory = spa-node-factory args = { factory.name = support.node.driver node.name = Dummy-Driver
        node.group = pipewire.dummy priority.driver = 20000 } }
    { factory = adapter args = { factory.name = support.null-audio-sink node.name = sgnull
        media.class = Audio/Sink object.linger = true audio.position = [ FL FR ] audio.rate = 48000
        node.driver = true priority.driver = 30000 priority.session = 3000 } }
]
EOF
cat > "$T/wp/wireplumber.conf.d/90-gate.conf" <<'EOF'
wireplumber.profiles = { main = { monitor.alsa = disabled monitor.alsa-midi = disabled monitor.bluez = disabled
    monitor.bluez.seat-monitoring = disabled monitor.v4l2 = disabled monitor.libcamera = disabled
    support.logind = disabled support.reserve-device = disabled support.portal-permissionstore = disabled } }
EOF
export PIPEWIRE_RUNTIME_DIR="$XDG_RUNTIME_DIR" PULSE_RUNTIME_PATH="$XDG_RUNTIME_DIR/pulse"
export PULSE_SERVER="unix:$XDG_RUNTIME_DIR/pulse/native" DBUS_SESSION_BUS_ADDRESS=disabled:
PIPEWIRE_CONFIG_DIR="$T/pw" pipewire > "$T/pw.log" 2>&1 & PIDS="$PIDS $!"
i=0; while [ ! -S "$XDG_RUNTIME_DIR/pipewire-0" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
WIREPLUMBER_CONFIG_DIR="$T/wp:/usr/share/wireplumber" XDG_CONFIG_HOME="$T/wpcfg" wireplumber > "$T/wp.log" 2>&1 & PIDS="$PIDS $!"
i=0; while ! pactl info >/dev/null 2>&1 && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
pactl set-default-sink sgnull 2>/dev/null
pactl list short sinks 2>/dev/null | grep -q sgnull || { echo "FAIL  the private sound server did not start"; tail -5 "$T/pw.log"; exit 1; }
pactl load-module module-null-sink sink_name=sgnull2 sink_properties=device.description=SGnull2 >/dev/null

# --- the program and the mixer ----------------------------------------------------------
export WINEPREFIX="$T/prefix" WINEDLLOVERRIDES="$WINEDLLOVERRIDES;mscoree,mshtml=" DISPLAY= WAYLAND_DISPLAY=sg-gate-no-wayland
DISPLAY= timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1
"$WINESERVER" -w
cp "$T/audioidle-probe.exe" "$WINEPREFIX/drive_c/"
C="$WINEPREFIX/drive_c"
# the host threads of the probe, which hold the sound threads whichever side of Wine runs them
host_threads() {
    for d in /proc/[0-9]*; do
        # no program per process: with many of them the count would take longer than a stage
        name=; { read -r name < "$d/comm"; } 2>/dev/null
        case "$name" in audioidle-prob*) ;; *) continue ;; esac
        tr '\0' '\n' < "$d/environ" 2>/dev/null | grep -qxF "WINEPREFIX=$WINEPREFIX" && { ls "$d/task" | wc -l; return; }
    done
}
(cd "$C" && WINEDEBUG=-all timeout -s KILL 60 "$WINE" audioidle-probe.exe > "$T/probe.out" 2>/dev/null) &
RUN=$!; COUNTS=
for stage in base playing idle; do
    i=0; while ! grep -q "^stage $stage" "$T/probe.out" 2>/dev/null && [ $i -lt 200 ]; do sleep 0.1; i=$((i + 1)); done
    sleep 0.3; COUNTS="$COUNTS $(host_threads)"
done
wait $RUN
{ echo "threads$COUNTS"; tr -d '\r' < "$T/probe.out"; } > "$T/out"; sed 's/^/  /' "$T/out"
set -- $(sed -n 's/^threads //p' "$T/out")
[ $# = 3 ] && [ "$2" -ge $(($1 + 12)) ] && pass "12 playing streams have their threads ($1 -> $2)" || fail "playing: ${*:-no output}"
[ $# = 3 ] && [ "$3" -le $(($1 + 1)) ] && pass "stopped streams have none ($3)" || fail "stopped streams keep threads: ${*:-no output}"
grep -qx 'again 12' "$T/out" && pass "idle streams play again" || fail "idle streams do not all play again"
grep -qx 'edge 40 0' "$T/out" && pass "started again as they go idle, they play" || fail "a stream started as it went idle is silent"
grep -qx released "$T/out" && pass "the streams are released" || fail "the program did not end"
[ $RC = 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $RC
