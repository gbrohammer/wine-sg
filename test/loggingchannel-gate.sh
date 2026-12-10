#!/bin/bash
. "$(dirname "$0")/scratch-home.sh"
# Windows.Foundation.Diagnostics.LoggingChannel is an ETW provider, as on
# Windows: a channel registers its id (or its name's EventSource hash; a
# Windows 8.1 channel the shared Microsoft-Windows-Diagnostics-LoggingChannel
# provider) with its name and group as provider traits; Enabled, Level and the
# LoggingEnabled handler follow the sessions that enable it; LogMessage,
# LogValuePair, LogEvent and activities write TraceLogging events (schema and
# traits as extended data, levels, keywords, tags, task, opcodes, activity and
# related ids). A private in-process session with a NEWFILE "%d" name writes
# its events to file 1, keeps writing to it when it is renamed, and OpenTrace
# reads it back. test/loggingchannel-probe.c; test/loggingchannel-expected.txt
# is what Windows 11 24H2 gave the probe, line for line.
#
#   WINE=/opt/wine-sg/bin/wine test/loggingchannel-gate.sh
# Mutants (-D): winrttracing SG_MUTANT_CHANNEL_NO_PROVIDER (no ETW provider),
# SG_MUTANT_TL_HEX_INTYPE (Hex keeps the integer in-type),
# SG_MUTANT_ACTIVITY_STOP_ON_RELEASE; ntdll SG_MUTANT_ETW_METADATA_AS_DATA,
# SG_MUTANT_ETW_REOPEN (the file reopened by name for each write),
# SG_MUTANT_ETW_SMALL_FILES (a file smaller than one buffer),
# SG_MUTANT_ETW_SHARED_PRIVATE (also in sechost).
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
command -v x86_64-w64-mingw32-gcc >/dev/null || { echo "SKIP: x86_64-w64-mingw32-gcc not installed"; exit 77; }
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-loggingchannel.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
unset DISPLAY WAYLAND_DISPLAY
cleanup() { "$WINESERVER" -k 2>/dev/null; rm -rf "$T" "${SG_GATE_HOME:-$T}"; }
trap cleanup EXIT INT TERM
TMPDIR=/var/tmp x86_64-w64-mingw32-gcc -std=gnu17 -O1 -o "$T/probe.exe" "$HERE/loggingchannel-probe.c" -ladvapi32 \
    || { echo "FAIL  probe did not build"; exit 1; }
mkdir -p "$WINEPREFIX"
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1
"$WINESERVER" -w
(cd "$T" && timeout -s KILL 60 "$WINE" "$T/probe.exe" 2>/dev/null </dev/null | tr -d '\r') >"$T/out.txt"
RC=0
pass() { printf 'PASS  %s\n' "$*"; }
fail() { printf 'FAIL  %s\n' "$*"; RC=1; }
# the lines of one part of the output (by prefix pattern), compared with Windows'
part() {
    if diff <(grep -E "$1" "$HERE/loggingchannel-expected.txt") <(grep -E "$1" "$T/out.txt") >"$T/diff" 2>&1; then
        pass "$2"
    else
        fail "$2"; sed 's/^/      /' "$T/diff" | head -12
    fi
}
part '^(Channel|OtherChannel|NamedChannel|OldChannel|ChannelFactory)' "channels are created; their ids are Windows' (EventSource name hash, the 8.1 provider)"
part '^(BeforeSession|AddLoggingEnabled|SessionNotEnabling|EnableTraceEx2|Enabled|Other\.)' "Enabled, Level and LoggingEnabled follow the session"
part '^(Target|EnableNamed|Named\.|EnableOld|OldTarget)' "IsEnabled with levels and keywords, as ETW decides"
part '^(Fields|Options|EndStructOutside)' "LoggingFields and LoggingOptions"
part '^(StartActivity|StopActivity|StopAgain|StartWithOptions|Close)' "activities: stop once, close"
part '^(Disable|Disabled)' "disabling: Enabled off, the handler called again"
part '^(Running|Stop|File|Files|OpenTrace|ProcessTrace|HeaderEvents|Events|Done)' "the session's file: number 1, written after a rename, read back"
part '^Event[0-9]+\.(Provider|Descriptor|ActivityId)' "events: providers, descriptors, activity ids"
part '^Event[0-9]+\.(Flags|Pointer64|EventProperty|Ext\.Related)' "events: header flags and related activity ids"
part '^Event[0-9]+\.Ext\.Type12' "events: provider traits (name, group)"
part '^Event[0-9]+\.Ext\.Type11' "events: TraceLogging schemas"
part '^Event[0-9]+\.UserData' "events: field data"
if cmp -s "$HERE/loggingchannel-expected.txt" "$T/out.txt"; then pass "the whole output is Windows'"; else fail "the whole output is Windows'"; fi
exit $RC
