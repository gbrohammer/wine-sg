#!/bin/bash
. "$(dirname "$0")/scratch-home.sh"
# The toast notification objects answer as on Windows: ToastNotification,
# ScheduledToastNotification and ToastNotifier give weak references
# (IWeakReferenceSource) that resolve to the object while it lives and to
# nothing after its last release -- C++/WinRT's make_weak and auto-revoking
# event handlers QueryInterface for it without checking -- and the agile
# ToastNotification and XmlDocument aggregate the free-threaded marshaler.
# test/toastweak-probe.c; test/toastweak-expected.txt is what Windows 11 24H2
# gave it.
#
# Known differences, not checked: Windows' ScheduledToastNotification,
# ToastNotifier and ToastNotificationHistory are not agile; Wine's are, because
# Wine has no proxies for their interfaces.
#
#   WINE=/opt/wine-sg/bin/wine test/toastweak-gate.sh
# Mutants (windows.ui/weakref.c, -D): SG_MUTANT_TOAST_NO_WEAKREF, SG_MUTANT_TOAST_NO_FTM.
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
command -v x86_64-w64-mingw32-gcc >/dev/null || { echo "SKIP: x86_64-w64-mingw32-gcc not installed"; exit 77; }
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-toastweak.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
unset DISPLAY WAYLAND_DISPLAY
cleanup() { "$WINESERVER" -k 2>/dev/null; rm -rf "$T" "${SG_GATE_HOME:-$T}"; }
trap cleanup EXIT INT TERM
TMPDIR=/var/tmp x86_64-w64-mingw32-gcc -std=gnu17 -O1 -o "$T/probe.exe" "$HERE/toastweak-probe.c" \
    || { echo "FAIL  probe did not build"; exit 1; }
mkdir -p "$WINEPREFIX"
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1
"$WINESERVER" -w
(cd "$T" && timeout -s KILL 60 "$WINE" "$T/probe.exe" 2>/dev/null </dev/null | tr -d '\r') >"$T/out.txt"
RC=0
pass() { printf 'PASS  %s\n' "$*"; }
fail() { printf 'FAIL  %s\n' "$*"; RC=1; }
part() {
    if diff <(grep -E "$1" "$HERE/toastweak-expected.txt") <(grep -E "$1" "$T/out.txt") >"$T/diff" 2>&1; then
        pass "$2"
    else
        fail "$2"; sed 's/^/      /' "$T/diff" | head -12
    fi
}
part '^(XmlDocument|LoadXml|ToastFactory|ScheduledFactory|ManagerStatics|[A-Za-z]+\.Created)=' "the objects are created"
for o in Toast Scheduled Notifier History Xml; do
    part "^$o\.IWeakReferenceSource=" "$o: IWeakReferenceSource as on Windows"
    part "^$o\.IMarshal=" "$o: IMarshal (free-threaded marshaler) as on Windows"
done
for o in Toast Scheduled Notifier; do
    part "^$o\.(GetWeakReference|ResolveAlive|LastRelease|ResolveGone)" "$o: the weak reference resolves while it lives, to nothing after"
done
part '^Toast\.ResolveAgile' "Toast: the weak reference resolves to IAgileObject"
part '^Done=' "the probe ran to its end"
exit $RC
