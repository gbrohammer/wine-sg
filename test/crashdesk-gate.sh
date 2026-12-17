#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# A crash of the process that owns the desktop window (explorer.exe /desktop) must not stop the
# session. The automatic debugger (winedbg --auto) attaches, which stops every thread of the
# crashed process, and then opened its crash dialog: the dialog's first use of the desktop, as
# every new process's (win32u load_desktop_driver), waited for the stopped desktop thread to
# answer a message, so the debugger, and with it the crashed shell, never finished, and every
# program that started or talked to the shell from then on hung too. Now a process does not wait
# for a desktop that is already set up, and the desktop's own process gets no crash dialog: the
# report is written and the process ends. A program's crash still gets its dialog.
# test/crashdesk-probe.c crashes a process with a thread that starts at an unmapped address.
#   WINE=/opt/wine-sg/bin/wine test/crashdesk-gate.sh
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
command -v xvfb-run >/dev/null || { echo "SKIP: needs xvfb-run"; exit 77; }
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-crashdesk.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
cleanup() { "$WINESERVER" -k 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
unset WAYLAND_DISPLAY
TMPDIR=/var/tmp "$MINGW" -O2 -o "$T/crashdesk-probe.exe" "$HERE/crashdesk-probe.c" || { fail "the probe did not build"; exit 1; }
mkdir -p "$WINEPREFIX"
(unset DISPLAY; timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1; "$WINESERVER" -w)
cp "$T/crashdesk-probe.exe" "$WINEPREFIX/drive_c/"
cat > "$T/session.sh" <<EOF
#!/bin/sh
cd "$WINEPREFIX/drive_c"
P() { echo "\$*" >> "$T/log"; timeout -s KILL 20 "$WINE" crashdesk-probe.exe "\$@" 2>/dev/null | tr -d '\r' | paste -sd' ' >> "$T/log"; }
# this prefix's processes named \$1
mine() { for p in \$(pgrep -f "\$1"); do tr '\0' '\n' </proc/\$p/environ 2>/dev/null | grep -qx "WINEPREFIX=$WINEPREFIX" && echo \$p; done | wc -l; }
"$WINE" notepad >/dev/null 2>&1 &
sleep 5
P check Notepad
# a program's crash: its dialog, the desktop answering
P crash - notepad.exe
sleep 5
P check Desktop
echo "app debuggers \$(mine 'winedbg --auto')" >> "$T/log"
# end that debugger, and with it the program (a debugger's exit ends what it debugs)
for p in \$(pgrep -f 'winedbg --auto'); do tr '\0' '\n' </proc/\$p/environ 2>/dev/null | grep -qx "WINEPREFIX=$WINEPREFIX" && kill \$p; done
sleep 2
# the shell's crash, with a program open
"$WINE" notepad >/dev/null 2>&1 &
sleep 5
P crash
sleep 8
P check Notepad
echo "debuggers \$(mine 'winedbg --auto')" >> "$T/log"
echo "shells \$(mine 'explorer.exe /desktop')" >> "$T/log"
EOF
chmod +x "$T/session.sh"
timeout -s KILL 240 xvfb-run -a -s '-screen 0 1024x768x24' "$T/session.sh"
sed 's/^/      /' "$T/log"
after() { awk -v c="$1" '$0 == c { n++; if (n == '"${2:-1}"') { getline; print; exit } }' "$T/log"; }
case "$(after 'check Notepad' 1)" in *"desktop=answers window=answers"*) pass "before: the desktop and the program answer";; *) fail "before: $(after 'check Notepad' 1)";; esac
case "$(after 'check Desktop' 1)" in *"desktop=answers"*) pass "a program's crash leaves the desktop answering";; *) fail "after a program's crash: $(after 'check Desktop' 1)";; esac
grep -qx 'app debuggers 1' "$T/log" && pass "a program's crash still gets the debugger's dialog" || fail "after a program's crash: $(grep '^app debuggers' "$T/log")"
case "$(after 'crash' 1)" in *"thread=1"*) pass "a thread of the desktop's process crashed";; *) fail "crash: $(after 'crash' 1)";; esac
case "$(after 'check Notepad' 2)" in
    *"window=answers"*) pass "after the shell's crash a new process starts and the program still answers";;
    "") fail "after the shell's crash a new process hangs";;
    *) fail "after the shell's crash: $(after 'check Notepad' 2)";;
esac
grep -qx 'debuggers 0' "$T/log" && pass "the debugger finished with the desktop's process" || fail "the debugger still holds the desktop's process: $(grep '^debuggers' "$T/log")"
grep -qx 'shells 0' "$T/log" && pass "the crashed shell ended" || fail "the crashed shell is still there: $(grep '^shells' "$T/log")"
[ $RC = 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $RC
