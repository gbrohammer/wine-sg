#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# NtCreateToken makes tokens as Windows does: which owner and primary group are valid, the label, the
# elevation type, and what makes TokenIsElevated 1. The expected lines are Windows 11's (26300).
#   WINE=/opt/wine-sg/bin/wine test/createtoken-gate.sh
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
WINESERVER="${WINESERVER:-$(dirname "$WINE")/wineserver}"
[ -x "$WINESERVER" ] || WINESERVER="$(dirname "$WINE")/server/wineserver"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
command -v "$MINGW" >/dev/null || { echo "SKIP: $MINGW not installed"; exit 77; }
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
T=$(mktemp -d /var/tmp/sg-createtoken.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG=-all WINEDLLOVERRIDES="mscoree,mshtml=;winemenubuilder.exe=d" WINESERVER
unset DISPLAY WAYLAND_DISPLAY
cleanup() { "$WINESERVER" -k 2>/dev/null; rm -rf "$T"; }
trap cleanup EXIT INT TERM
TMPDIR=/var/tmp "$MINGW" -O1 -o "$T/probe.exe" "$HERE/createtoken-probe.c" -ladvapi32 -lnetapi32 -lole32 -lwtsapi32 || { echo "FAIL  the probe did not build"; exit 1; }
mkdir -p "$WINEPREFIX"
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1
"$WINESERVER" -w
timeout -s KILL 60 "$WINE" "$T/probe.exe" direct 2>/dev/null </dev/null | tr -d '\r' | grep -v '^adjust ' > "$T/out"
cat > "$T/expected" <<'EOF'
guests,create-priv: 00000000 type=1 elevated=1 owner=S-1-5-18 primary=S-1-5-32-546 label=S-1-16-0 groups=S-1-5-32-546:e,
guests,no-priv: 00000000 type=1 elevated=0 owner=S-1-5-18 primary=S-1-5-32-546 label=S-1-16-0 groups=S-1-5-32-546:e,
guests,changenotify: 00000000 type=1 elevated=0 owner=S-1-5-18 primary=S-1-5-32-546 label=S-1-16-0 groups=S-1-5-32-546:e,
primary=user: 00000000 type=1 elevated=1 owner=S-1-5-18 primary=S-1-5-18 label=S-1-16-0 groups=S-1-5-32-546:e,
system-service: 00000000 type=1 elevated=1 owner=S-1-5-32-544 primary=S-1-5-18 label=S-1-16-16384 groups=S-1-5-32-544:e,S-1-1-0:7,S-1-5-11:7,S-1-16-16384:60,
system-service,owner=user: 00000000 type=1 elevated=1 owner=S-1-5-18 primary=S-1-5-18 label=S-1-16-16384 groups=S-1-5-32-544:e,S-1-1-0:7,S-1-5-11:7,S-1-16-16384:60,
admins,no-priv: 00000000 type=1 elevated=1 owner=S-1-5-32-544 primary=S-1-5-18 label=S-1-16-0 groups=S-1-5-32-544:e,
admins-deny-only: 00000000 type=1 elevated=0 owner=S-1-5-18 primary=S-1-5-18 label=S-1-16-0 groups=S-1-5-32-544:10,
owner=guests: 00000000 type=1 elevated=0 owner=S-1-5-32-546 primary=S-1-5-18 label=S-1-16-0 groups=S-1-5-32-546:e,
owner=guests-not-ownable: c000005a
owner=absent: c000005a
primary=absent: c000005b
other-user: 00000000 type=1 elevated=0 owner=S-1-5-21-1-2-3-1001 primary=S-1-5-21-1-2-3-1001 label=S-1-16-0 groups=S-1-5-32-546:6,
other-user,debug: 00000000 type=1 elevated=1 owner=S-1-5-21-1-2-3-1001 primary=S-1-5-21-1-2-3-1001 label=S-1-16-0 groups=S-1-5-32-546:6,
other-user,low: 00000000 type=1 elevated=0 owner=S-1-5-21-1-2-3-1001 primary=S-1-5-32-545 label=S-1-16-4096 groups=S-1-5-32-545:6,S-1-16-4096:60,
elevating privileges (enabled): 2=SeCreateTokenPrivilege 7=SeTcbPrivilege 9=SeTakeOwnershipPrivilege 10=SeLoadDriverPrivilege 17=SeBackupPrivilege 18=SeRestorePrivilege 20=SeDebugPrivilege 29=SeImpersonatePrivilege 32=SeRelabelPrivilege 36=SeDelegateSessionUserImpersonatePrivilege
elevating privileges (disabled): 2=SeCreateTokenPrivilege 7=SeTcbPrivilege 9=SeTakeOwnershipPrivilege 10=SeLoadDriverPrivilege 17=SeBackupPrivilege 18=SeRestorePrivilege 20=SeDebugPrivilege 29=SeImpersonatePrivilege 32=SeRelabelPrivilege 36=SeDelegateSessionUserImpersonatePrivilege
elevating groups (enabled): S-1-5-32-544 S-1-5-32-547 S-1-5-32-548 S-1-5-32-549 S-1-5-32-550 S-1-5-32-551 S-1-5-32-554 S-1-5-32-556 S-1-5-32-569 S-1-5-21-1-2-3-512 S-1-5-21-1-2-3-516 S-1-5-21-1-2-3-517 S-1-5-21-1-2-3-518 S-1-5-21-1-2-3-519 S-1-5-21-1-2-3-520 S-1-5-21-1-2-3-521 S-1-5-21-1-2-3-498 S-1-5-21-1-2-3-553
elevating groups (not enabled): S-1-5-32-544 S-1-5-32-547 S-1-5-32-548 S-1-5-32-549 S-1-5-32-550 S-1-5-32-551 S-1-5-32-554 S-1-5-32-556 S-1-5-32-569 S-1-5-21-1-2-3-512 S-1-5-21-1-2-3-516 S-1-5-21-1-2-3-517 S-1-5-21-1-2-3-518 S-1-5-21-1-2-3-519 S-1-5-21-1-2-3-520 S-1-5-21-1-2-3-521 S-1-5-21-1-2-3-498 S-1-5-21-1-2-3-553
EOF
if diff "$T/expected" "$T/out"; then echo "RESULT: PASS"; exit 0; fi
echo "RESULT: FAIL"; exit 1
