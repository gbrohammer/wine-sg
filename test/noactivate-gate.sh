#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# A window shown without being activated asks the window manager for no focus (EWMH: a _NET_WM_USER_TIME of
# 0 when it is mapped). Without it, a notification with a frame took the keyboard from the program the user
# was typing in. A window shown to be activated keeps the process's user time (_NET_WM_USER_TIME_WINDOW).
#   WINE=/opt/wine-sg/bin/wine test/noactivate-gate.sh
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
RC=0
for need in xvfb-run xdotool xprop "$MINGW"; do command -v "$need" >/dev/null || { echo "SKIP: $need missing"; exit 77; }; done
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-noactivate.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
cleanup() { "$WINESERVER" -k 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
unset WAYLAND_DISPLAY
TMPDIR=/var/tmp "$MINGW" -O1 -mwindows -o "$T/probe.exe" "$HERE/noactivate-probe.c" || { echo "FAIL  the probe did not build"; exit 1; }
mkdir -p "$WINEPREFIX"
(unset DISPLAY; timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1; timeout 60 "$WINESERVER" -w)
cat > "$T/session.sh" <<EOF
#!/bin/sh
for how in 0 1 2 3; do timeout -s KILL 30 "$WINE" "$T/probe.exe" \$how >/dev/null 2>&1 & done
sleep 5
for how in 0 1 2 3; do
    id=\$(xdotool search --name "^noactivate\$how\\$" | tail -n1)
    echo "\$how \$(xprop -id "\$id" _NET_WM_USER_TIME _NET_WM_USER_TIME_WINDOW | tr '\n' ' ')" >> "$T/log"
done
EOF
chmod +x "$T/session.sh"
timeout -s KILL 60 xvfb-run -a -s '-screen 0 1024x768x24' "$T/session.sh"
for how in 0 1 2; do
    case $how in 0) n=SW_SHOWNOACTIVATE ;; 1) n=SW_SHOWNA ;; 2) n=SWP_NOACTIVATE ;; esac
    if grep -q "^$how _NET_WM_USER_TIME(CARDINAL) = 0 _NET_WM_USER_TIME_WINDOW: *not found" "$T/log"; then echo "PASS  $n: asks for no focus"
    else echo "FAIL  $n: $(grep "^$how" "$T/log")"; RC=1; fi
done
if grep -q "^3 _NET_WM_USER_TIME: *not found.*_NET_WM_USER_TIME_WINDOW(WINDOW)" "$T/log"; then echo "PASS  SW_SHOW: the process's user time"
else echo "FAIL  SW_SHOW: $(grep '^3' "$T/log")"; RC=1; fi
exit $RC
