#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# ALPC ports within one process (patches/sg/6126): the Windows App SDK's CoreMessagingXP (WinUI 3)
# creates its registrar port and connects to it from the same process; App Installer died at
# NtAlpcCreatePort. test/alpc-probe.c: connection request and accept (with a port context),
# synchronous request and reply, datagrams (release flag) and requests in both directions with
# their replies and releases, an id-less send on the connection port, a client that does not
# allow requests, waitable ports, disconnect, message attributes. The expected values are those
# of Windows 11 (the probe run there).
#   WINE=/opt/wine-sg/bin/wine test/alpc-gate.sh
# Mutants (dlls/ntdll/alpc.c): SG_MUTANT_ALPC_REPLY_LOST, SG_MUTANT_ALPC_DATAGRAM_DROPPED,
# SG_MUTANT_ALPC_REQUESTS_ALLOWED.
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
command -v "$MINGW" >/dev/null || { echo "SKIP: $MINGW missing"; exit 77; }
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-alpc.XXXXXX)
cleanup() { WINEPREFIX="$T/prefix" "$WINESERVER" -k 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
TMPDIR=/var/tmp "$MINGW" -O2 -o "$T/alpc-probe.exe" "$HERE/alpc-probe.c" -lntdll || { echo "FAIL  the probe did not build"; exit 1; }
mkdir -p "$T/home" "$T/prefix"
export HOME="$T/home" WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
unset DISPLAY WAYLAND_DISPLAY
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1
"$WINESERVER" -w
rm -f "$WINEPREFIX/dosdevices/z:"
cp "$T/alpc-probe.exe" "$WINEPREFIX/drive_c/"
out=$(cd "$WINEPREFIX/drive_c" && timeout -s KILL 120 "$WINE" alpc-probe.exe 2>/dev/null </dev/null | tr -d '\r')
printf '%s\n' "$out" | sed 's/^/      /'
RC=0
chk() { if printf '%s\n' "$out" | grep -q "$1"; then printf 'PASS  %s\n' "$2"; else printf 'FAIL  %s\n' "$2"; RC=1; fi; }
chk '^exports=1$' "ntdll exports the ALPC calls and attribute helpers"
chk '^attr_size=72$' "attributes security+context+work-on-behalf need 72 bytes (header 8, 24, 32, 8)"
chk '^attr_init=0x00000000$' "the attribute buffer is initialised"
chk '^attr_ctx_offset=32$' "the context attribute follows the security one"
chk '^attr_absent=1$' "an attribute not allocated is not there"
chk '^create=0x00000000$' "a named server port is created"
chk '^create_again=0xc0000035$' "a second port of that name: STATUS_OBJECT_NAME_COLLISION"
chk '^srv_conn=hello$' "the server receives the connection request with its data"
chk '^srv_accept_hello=0x00000000$' "and accepts it"
chk '^connect=0x00000000$' "the client is connected"
chk '^srv_req=ping ctx=0*c0ffee valid=1$' "the server receives the request, with the port context it accepted with"
chk '^srv_reply=0x00000000$' "the reply is sent (with the release flag)"
chk '^request=0x00000000 reply_type=2 reply=pong$' "the client's synchronous request gets that reply"
chk '^srv_self=0x00000000$' "an id-less send on the connection port succeeds"
chk '^srv_dgram=self id=1$' "and comes back to that port as a datagram"
chk '^after_reply=none$' "the client gets nothing of it"
chk '^srv_req=note ctx=0*c0ffee valid=1$' "a client's message without the release flag is a request"
chk '^client_recv1=0x00000000 type=3 id=1 data=srv-datagram$' "the server's message with the release flag reaches the client as a datagram"
chk '^client_recv2=0x00000000 type=1 id=1 data=srv-request$' "the server's message without it as a request"
chk '^client_recv3=0x00000000 type=2 id=1 data=noted$' "the reply to the client's request is queued on its port"
chk '^client_release_request=0x00000000$' "the client releases the server's request"
chk '^srv_type=2 ctx=0*c0ffee$' "which the server gets as an empty reply"
chk '^srv_dgram=relnote id=1$' "a client's message with the release flag is a datagram"
chk '^srv_release_datagram=0xc0000702$' "a datagram cannot be released: STATUS_INVALID_MESSAGE"
chk '^client_recv5=0x00000000 type=2 id=1 data=$' "a request released by the server: an empty reply"
chk '^srv_release_request_again=0xc0000022$' "a request is answered once: STATUS_ACCESS_DENIED"
chk '^srv_type=5 ctx=0*c0ffee$' "the client's disconnect reaches the server"
chk '^srv_plain_datagram=0xc0000707$' "a client that does not allow requests gets no datagram: STATUS_LPC_REQUESTS_NOT_ALLOWED"
chk '^srv_plain_request=0xc0000707$' "and no request"
chk '^client_recv6=0x00000102$' "a port that is not waitable waits for a message (here: until the timeout)"
chk '^srv_recv_empty=0xc0000001$' "a waitable port's receive does not wait: STATUS_UNSUCCESSFUL"
chk '^connect_missing=0xc0000034$' "a port that does not exist: STATUS_OBJECT_NAME_NOT_FOUND"
if printf '%s\n' "$out" | grep -q '^late_reused=1$'; then
    chk '^late_datagram=0xc0000037$' "a message to a client whose port handle was closed: STATUS_PORT_DISCONNECTED"
    chk '^late_event_signaled=0$' "which does not signal the event that has the handle's value now"
    chk '^late_send_on_event=0xc0000024$' "and that event is no port: STATUS_OBJECT_TYPE_MISMATCH"
else echo "FAIL  no event got the closed port's handle value"; RC=1; fi
[ $RC = 0 ] && echo "RESULT: PASS" || echo "RESULT: FAIL"
exit $RC
