#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# Sound under CPU load: a player's stream plays on while every CPU is busy, as with a build
# beside it. On Windows a multimedia (MMCSS) thread runs in the real-time priority range,
# ahead of every normal thread, and waits are the kernel's; under Wine each period goes
# through the program's thread, the wineserver and Wine's audio thread, and under a full
# build those queued for a CPU long enough that the stream ran dry (gaps of 5-30 ms).
#
# On a private PipeWire, test/audioload-probe.c plays a 1 kHz tone (shared, event driven,
# 20 ms buffer) into a null sink for SECONDS (default 15); from second 3 to SECONDS-2 every
# CPU thread runs short-lived processes, as a build does. The sink's monitor is recorded
# and every break in the tone counted.
#  quiet:  no load, no breaks (the recording and the analysis work)
#  plain:  a thread at normal priority: reported, not judged (Windows drops it too)
#  mmcss:  a "Pro Audio" thread: at most a short break a run under load, and never woken later
#          than its buffer lasts
#  server: while a "Pro Audio" thread plays, the wineserver runs at a raised priority too
#  spin:   two time-critical threads that never block for 2 s each: the program lives on
#          (with host realtime scheduling, past RLIMIT_RTTIME the kernel ends the process)
#
#   WINE=/opt/wine-sg/bin/wine test/audioload-gate.sh
#   AUDIOLOAD_PROBE=audioload-probe.exe AUDIOLOAD_PROBE32=...  probes built elsewhere (no mingw here)
#   AUDIOLOAD_WINEDEBUG=warn+pulse AUDIOLOAD_LOG=FILE  the probe's Wine log, FILE.MODE.LOADED
# Skips (77) without PipeWire, WirePlumber, pactl, pw-record, python3 or mingw.
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="$(sg_wineserver)"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
MINGW32="${MINGW32:-i686-w64-mingw32-gcc}"
SECONDS_RUN="${SECONDS_RUN:-15}"
RC=0
pass() { printf 'PASS  %s\n' "$*"; }
fail() { printf 'FAIL  %s\n' "$*"; RC=1; }
PROBE="${AUDIOLOAD_PROBE:-}"
PROBE32="${AUDIOLOAD_PROBE32:-}"
for need in pipewire wireplumber pactl pw-record python3 awk ${PROBE:+true} ${PROBE:-"$MINGW"}; do
    command -v "$need" >/dev/null || { echo "SKIP: $need missing"; exit 77; }
done
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
case "$XDG_RUNTIME_DIR" in /run/user/*|'') echo "refusing: XDG_RUNTIME_DIR is '$XDG_RUNTIME_DIR'"; exit 1 ;; esac

T=$(mktemp -d /var/tmp/sg-audioload.XXXXXX)
PIDS=""
LOAD=""
cleanup() {
    for p in $LOAD; do kill "$p" 2>/dev/null; done
    WINEPREFIX="$T/prefix" "$WINESERVER" -k 2>/dev/null; sg_kill_prefix "$T/prefix"
    for p in $PIDS; do kill "$p" 2>/dev/null; done
    rm -rf "$T"
}
trap cleanup EXIT INT TERM
if [ -n "$PROBE" ]; then cp "$PROBE" "$T/audioload-probe.exe"
else "$MINGW" -O1 -o "$T/audioload-probe.exe" "$HERE/audioload-probe.c" -lole32 -luuid -lavrt -lm \
    || { echo "FAIL  probe did not build"; exit 1; }
fi
if [ -n "$PROBE32" ]; then cp "$PROBE32" "$T/audioload-probe32.exe"
else "$MINGW32" -O1 -o "$T/audioload-probe32.exe" "$HERE/audioload-probe.c" -lole32 -luuid -lavrt -lm \
    || { echo "FAIL  32-bit probe did not build"; exit 1; }
fi

export XDG_STATE_HOME="$T/state"
# --- the private sound server (as test/audioevent-gate.sh) ------------------------------
mkdir -p "$T/pw" "$T/wp/wireplumber.conf.d"
cat > "$T/pw/pipewire.conf" <<'EOF'
context.properties = { core.daemon = true core.name = pipewire-0 default.clock.rate = 48000
    default.clock.quantum = 256 default.clock.min-quantum = 32 default.clock.max-quantum = 2048 }
context.spa-libs = { audio.convert.* = audioconvert/libspa-audioconvert audio.adapt = audioconvert/libspa-audioconvert
    support.* = support/libspa-support }
context.modules = [
    { name = libpipewire-module-rt args = { nice.level = -11 rt.prio = 20 } flags = [ ifexists nofail ] }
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
# scratch-home.sh keeps gates off the machine's system bus. RealtimeKit is what this gate measures:
# a bus of its own passes on calls to it and to nothing else there (no logind, NetworkManager, UDisks).
if command -v xdg-dbus-proxy >/dev/null && [ -S /run/dbus/system_bus_socket ]; then
    xdg-dbus-proxy unix:path=/run/dbus/system_bus_socket "$T/rtkit-bus" --filter --talk=org.freedesktop.RealtimeKit1 \
        >/dev/null 2>&1 & PIDS="$PIDS $!"
    i=0; while [ ! -S "$T/rtkit-bus" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
    export DBUS_SYSTEM_BUS_ADDRESS="unix:path=$T/rtkit-bus"
fi
PIPEWIRE_CONFIG_DIR="$T/pw" pipewire > "$T/pw.log" 2>&1 & pw=$!; PIDS="$PIDS $pw"
# Its main thread answers the PulseAudio protocol (flow control); it is not realtime, and under
# this load it alone left 1-5 ms gaps a run. Wine's part is what is measured: raise it.
prlimit --pid $pw --rttime=200000:200000 2>/dev/null
gdbus call --system --dest org.freedesktop.RealtimeKit1 --object-path /org/freedesktop/RealtimeKit1 \
    --method org.freedesktop.RealtimeKit1.MakeThreadRealtimeWithPID $pw $pw -- 5 >/dev/null 2>&1 \
    || echo "NOTE  the private sound server's main thread is not realtime: breaks may be its own"
i=0; while [ ! -S "$XDG_RUNTIME_DIR/pipewire-0" ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
WIREPLUMBER_CONFIG_DIR="$T/wp:/usr/share/wireplumber" XDG_CONFIG_HOME="$T/wpcfg" wireplumber > "$T/wp.log" 2>&1 & PIDS="$PIDS $!"
i=0; while ! pactl info >/dev/null 2>&1 && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
pactl set-default-sink sgnull 2>/dev/null
pactl list short sinks 2>/dev/null | grep -q sgnull || { echo "FAIL  the private sound server did not start"; tail -5 "$T/pw.log"; exit 1; }

export WINEPREFIX="$T/prefix" WINEDLLOVERRIDES="$WINEDLLOVERRIDES;mscoree,mshtml=" DISPLAY= WAYLAND_DISPLAY=sg-gate-no-wayland
DISPLAY= timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1
"$WINESERVER" -w
cp "$T/audioload-probe.exe" "$T/audioload-probe32.exe" "$WINEPREFIX/drive_c/"
C="$WINEPREFIX/drive_c"

# a build's load: on every CPU thread, short-lived processes that compute
start_load() {
    n=$(nproc)
    while [ "$n" -gt 0 ]; do
        sh -c 'end=$(( $(date +%s) + $1 )); while [ "$(date +%s)" -lt "$end" ]; do
                   awk "BEGIN { for (i = 0; i < 300000; i++) s += i * i }"; done' sh "$1" &
        LOAD="$LOAD $!"; n=$((n - 1))
    done
}

# run MODE LOADED: the probe's numbers and the recording's breaks, one line
run() {
    rm -f "$T/rec.raw"
    pw-record -P '{ stream.capture.sink = true }' --target sgnull --format s16 --rate 48000 --channels 2 \
        "$T/rec.raw" 2>/dev/null & rec=$!
    # the recorder takes the sink's silence once it is linked: start the tone after that
    i=0; while [ "$(stat -c %s "$T/rec.raw" 2>/dev/null || echo 0)" -lt 19200 ] && [ $i -lt 50 ]; do sleep 0.1; i=$((i + 1)); done
    log=/dev/null; [ -z "${AUDIOLOAD_LOG:-}" ] || log="$AUDIOLOAD_LOG.$1.$2"
    (cd "$C" && WINEDEBUG="${AUDIOLOAD_WINEDEBUG:--all}" timeout -s KILL $((SECONDS_RUN + 15)) "$WINE" audioload-probe.exe \
        "$SECONDS_RUN" "$1" > "$T/probe.out" 2>"$log") & probe=$!
    if [ "$2" = 1 ]; then sleep 3; start_load $((SECONDS_RUN - 5)); fi
    # the wineserver's nice value while the stream plays
    sleep 1; for q in /proc/[0-9]*; do
        [ "$(cat $q/comm 2>/dev/null)" = wineserver ] || continue
        [ "$({ tr '\0' '\n' < $q/environ; } 2>/dev/null | sed -n 's/^WINEPREFIX=//p')" = "$WINEPREFIX" ] || continue
        awk '{ sub(/^.*\) /, ""); split($0, f, " "); print f[17] }' $q/stat > "$T/server.nice.$1"
    done
    # how many of the program's threads the host schedules as realtime (policy 2, SCHED_RR)
    for q in /proc/[0-9]*; do
        case "$(cat $q/comm 2>/dev/null)" in audioload-prob*) ;; *) continue ;; esac
        [ "$({ tr '\0' '\n' < $q/environ; } 2>/dev/null | sed -n 's/^WINEPREFIX=//p')" = "$WINEPREFIX" ] || continue
        cat $q/task/*/stat 2>/dev/null | awk '{ sub(/^.*\) /, ""); split($0, f, " "); n += f[39] == 2 } END { print n + 0 }' > "$T/realtime.$1"
    done
    wait $probe; LOAD=""
    kill $rec 2>/dev/null; wait $rec 2>/dev/null
    tr -d '\r' < "$T/probe.out" | grep -q '^DONE' || { echo "ERROR $(tr -d '\r' < "$T/probe.out" | tr '\n' ' ')"; return; }
    breaks=$(python3 -I - "$T/rec.raw" <<'PY'
import sys, array, math
d = array.array('h', open(sys.argv[1], 'rb').read())[0::2]   # left channel
# the tone's level, from the loudest part; then where it starts and ends
peak = max((abs(v) for v in d), default=0)
on = [i for i in range(0, len(d) - 48, 48) if max(map(abs, d[i:i + 48])) > peak / 4] if peak else []  # 1 ms blocks
if not on or peak < 4000:
    print(f"BREAKS -1 MISSING 0 (no tone recorded: {len(d)} samples, peak {peak})"); sys.exit()
a, b = on[0] + 4800, on[-1] - 4800          # skip the stream's start and end
k = 2 * math.cos(2 * math.pi * 1000 / 48000)
bad, last, breaks, missing = 0, -10**9, 0, 0
for i in range(a, b):
    r = d[i] - (k * d[i - 1] - d[i - 2])     # zero for a continuous sine
    if abs(r) > peak * 0.05:
        if i - last > 480: breaks += 1        # a new break: 10 ms after the last
        last = i; bad += 1
# silence inside the tone: 1 ms blocks with no sample above an eighth of the peak
for i in range(a, b - 48, 48):
    if max(abs(v) for v in d[i:i + 48]) < peak / 8: missing += 1
print(f"BREAKS {breaks} MISSING {missing}")
PY
)
    echo "$breaks $(tr -d '\r' < "$T/probe.out" | awk '/^(WAKES|EMPTY|LATE|MAXGAP) / { printf "%s %s ", $1, $2 }')"
}

q=$(run plain 0); echo "  quiet, normal priority: $q"
# the host may be busy with other things: a break without load is tried once more
case "$q" in "BREAKS 0 MISSING 0"*) ;; *) q=$(run plain 0); echo "  quiet again: $q" ;; esac
case "$q" in "BREAKS 0 MISSING 0"*) pass "no load: the tone is recorded without a break" ;;
    *) fail "no load: the tone breaks or the recording fails ($q)"; echo "RESULT: FAIL"; exit 1 ;; esac
# the loaded runs AUDIOLOAD_REPEAT times (default 1), counts summed: a break is a matter of chance
sum() { awk '{ for (i = 1; i < NF; i += 2) if ($i ~ /^[A-Z]+$/) { if ($i == "MAXGAP") { if ($(i + 1) > v[$i]) v[$i] = $(i + 1) } else v[$i] += $(i + 1); if (!($i in o)) o[$i] = n++ } }
             END { for (k in o) out[o[k]] = k " " v[k]; for (i = 0; i < n; i++) printf "%s ", out[i]; print "" }'; }
p=""; m=""; r=0
while [ $r -lt "${AUDIOLOAD_REPEAT:-1}" ]; do
    p="$p$(run plain 1)
"; m="$m$(run mmcss 1)
"; r=$((r + 1))
done
p=$(printf '%s' "$p" | sum); m=$(printf '%s' "$m" | sum)
echo "  loaded, normal priority: $p"
echo "  loaded, Pro Audio: $m"
# A break or two of a millisecond may come from elsewhere on the host (the sound server's own
# main thread is not realtime); before the fix, every loaded run lost 5-120 ms of the tone.
runs=${AUDIOLOAD_REPEAT:-1}
miss=$(echo "$m" | awk '{ for (i = 1; i < NF; i++) if ($i == "MISSING") print $(i + 1) }')
brk=$(echo "$m" | awk '{ for (i = 1; i < NF; i++) if ($i == "BREAKS") print $(i + 1) }')
gap=$(echo "$m" | awk '{ for (i = 1; i < NF; i++) if ($i == "MAXGAP") print int($(i + 1)) }')
if [ "${brk:-99}" -ge 0 ] && [ "${brk:-99}" -le "$runs" ] && [ "${miss:-99}" -le $((2 * runs)) ]; then
    pass "a Pro Audio stream plays on under full CPU load ($m)"
else fail "a Pro Audio stream breaks under full CPU load ($m)"; fi
if [ "${gap:-99}" -lt 20 ]; then pass "a Pro Audio thread is never woken later than its 20 ms buffer lasts (longest ${gap} ms)"
else fail "a Pro Audio thread woke later than its buffer lasts under load ($m)"; fi

# the server answers the time-critical thread's waits: it runs at that thread's nice value
srv=$(cat "$T/server.nice.mmcss" 2>/dev/null)
if [ -n "$srv" ] && [ "$srv" -lt 0 ]; then pass "the wineserver serves a Pro Audio thread at nice $srv"
elif gdbus introspect --system --dest org.freedesktop.RealtimeKit1 --object-path /org/freedesktop/RealtimeKit1 >/dev/null 2>&1 \
     || [ "$(ulimit -e)" -gt 20 ]; then fail "the wineserver stayed at nice ${srv:-?} while a Pro Audio thread played"
else echo "SKIP  neither RealtimeKit nor RLIMIT_NICE: the wineserver cannot be raised"; fi

# the program's own thread, and the two of Wine's sound driver (main loop and the stream's timer),
# which may be threads of the Unix side without a TEB: without them realtime the sound breaks up
rt=$(cat "$T/realtime.mmcss" 2>/dev/null)
if [ "${rt:-0}" -ge 3 ]; then pass "the Pro Audio thread and Wine's sound threads are realtime ($rt)"
elif gdbus introspect --system --dest org.freedesktop.RealtimeKit1 --object-path /org/freedesktop/RealtimeKit1 >/dev/null 2>&1; then
    fail "only ${rt:-no} realtime threads: Wine's sound threads run at normal priority"
else echo "SKIP  no RealtimeKit: no realtime threads"; fi

# a time-critical thread that keeps its CPU: back to normal scheduling, the process lives on
# (the 32-bit one: the signal comes while a WoW64 thread runs 32-bit code)
for exe in audioload-probe.exe audioload-probe32.exe; do
    (cd "$C" && WINEDEBUG=-all timeout -s KILL 30 "$WINE" $exe 4 spin > "$T/probe.out" 2>/dev/null); rc=$?
    o=$(tr -d '\r' < "$T/probe.out" | tr '\n' ' ')
    case "$o" in *"SPUN 2 DONE"*) pass "$exe: two time-critical threads that never block each kept a CPU 2 s, and the program lived on" ;;
        *) fail "$exe: a time-critical thread that never blocks ended the program (exit $rc: $o)" ;; esac
done
[ $RC = 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $RC
