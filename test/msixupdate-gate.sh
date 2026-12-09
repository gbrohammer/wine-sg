#!/bin/sh
. "$(dirname "$0")/scratch-home.sh"
# Updating a running packaged application, as an updater does it: version 2 is staged while
# version 1 runs, then RegisterPackageByFamilyNameAndOptionalPackagesAsync registers the family's
# highest version.  Without ForceTargetApplicationShutdown the call fails with
# ERROR_PACKAGES_IN_USE; with it, the old version's windows get WM_QUERYENDSESSION and
# WM_ENDSESSION with ENDSESSION_CLOSEAPP, its processes without windows are ended, version 2
# replaces version 1, and what registered itself for restart starts again from version 2.  The
# caller may release the operation and exit at once (fire and forget): the update still finishes.
# A lower version is refused without ForceUpdateFromAnyVersion.  A child outside the package has
# the application's identity, and so is ended with it, only when PROC_THREAD_ATTRIBUTE_DESKTOP_APP_POLICY
# keeps it in the package (BREAKAWAY_DISABLE_PROCESS_TREE, also for its own children, as WebView2
# starts its browser; BREAKAWAY_OVERRIDE, for itself alone).  GetPackagesByPackageFamily lists the
# user's registered version, not a staged one.  The application, started in its package's folder
# as a shortcut does, comes back in the system directory, not the updater's.  The old version's
# folder goes even while a process that outlives it (no identity) has it as its current directory:
# that handle is closed (its handles to files stay open), the folder is moved to WindowsApps\Deleted
# and deleted there.  Measured on Windows 11 26100 with the same packages, signed there
# (experiments/msixupdate-windows.cmd in the wine-teams project).
#
#   WINE=/opt/wine-sg/bin/wine test/msixupdate-gate.sh
# Mutants: SG_MUTANT_AX_IN_PROCESS, SG_MUTANT_AX_FAMILY_UPDATE, SG_MUTANT_AX_CALLER_CWD,
# SG_MUTANT_AX_KEEP_HANDLES (dlls/appxdeploymentclient), SG_MUTANT_GETPKG_STAGED (kernelbase),
# SG_MUTANT_PACKAGE_INHERIT_ALWAYS (server).
set -u
HERE=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
WINE="${WINE:-/opt/wine-sg/bin/wine}"
MINGW="${MINGW:-x86_64-w64-mingw32-gcc}"
RC=0
pass() { printf 'PASS  %s\n' "$*"; }
fail() { printf 'FAIL  %s\n' "$*"; RC=1; }

for t in "$MINGW" python3 openssl osslsigncode; do
    command -v "$t" >/dev/null || { echo "SKIP: $t not installed"; exit 77; }
done
[ -x "$WINE" ] || { echo "SKIP: no wine at $WINE"; exit 77; }
sg_gate_display || exit 77   # the application's window needs one

T=$(mktemp -d /var/tmp/sg-msixupd.XXXXXX)
export WINEPREFIX="$T/prefix" WINEDEBUG="${GATE_WINEDEBUG:--all}" WINEDLLOVERRIDES="mscoree,mshtml,winemenubuilder.exe=" LANG=en_US.UTF-8 LC_ALL=en_US.UTF-8
cleanup() {
    "$(sg_wineserver)" -k 2>/dev/null
    [ -n "${KEEP:-}" ] || rm -rf "$T"
}
trap cleanup EXIT INT TERM
mkdir -p "$WINEPREFIX" "$T/b"

B="$T/b"
"$MINGW" -O1 -o "$B/msix2-probe.exe" "$HERE/msix2-probe.c" -lruntimeobject -lshlwapi || { fail "msix2-probe did not build"; exit 1; }
"$MINGW" -O2 -o "$B/trust-probe.exe" "$HERE/trust-probe.c" -lwintrust -lcrypt32 || { fail "trust-probe did not build"; exit 1; }
"$MINGW" -O2 -o "$B/msixupdate-app.exe" "$HERE/msixupdate-app.c" || { fail "msixupdate-app did not build"; exit 1; }
timeout -s KILL 300 "$WINE" wineboot -i >/dev/null 2>&1
C="$WINEPREFIX/drive_c"
cp "$B/msix2-probe.exe" "$B/trust-probe.exe" "$C/"

MK="python3 $HERE/mkmsix.py"
for v in 1 2 3; do
    $MK package "$B/v$v.msix" --name StainedGlass.UpdateTest --version $v.0.0.0 --display-name "Update test" \
        --stored --app "App:msixupdate-app.exe:sgupdtest.exe:Update test app" --file "$B/msixupdate-app.exe:msixupdate-app.exe"
done

openssl req -x509 -newkey rsa:2048 -nodes -keyout "$T/ca.key" -out "$T/ca.pem" -days 2 \
    -subj "/CN=Stained Glass Gate Root" -addext "basicConstraints=critical,CA:TRUE" \
    -addext "keyUsage=critical,keyCertSign,cRLSign" 2>/dev/null
openssl req -newkey rsa:2048 -nodes -keyout "$T/signer.key" -out "$T/signer.csr" \
    -subj "/CN=Stained Glass Test Publisher" 2>/dev/null
printf 'basicConstraints=CA:FALSE\nkeyUsage=critical,digitalSignature\nextendedKeyUsage=codeSigning\n' > "$T/ext.cnf"
openssl x509 -req -in "$T/signer.csr" -CA "$T/ca.pem" -CAkey "$T/ca.key" -CAcreateserial \
    -out "$T/signer.pem" -days 2 -extfile "$T/ext.cnf" 2>/dev/null
openssl x509 -in "$T/ca.pem" -outform DER -out "$C/ca.der"
for f in v1 v2 v3; do
    osslsigncode sign -certs "$T/signer.pem" -key "$T/signer.key" -h sha256 -in "$B/$f.msix" -out "$C/$f.msix" >/dev/null 2>&1 \
        || { fail "osslsigncode could not sign $f"; exit 1; }
done
# GUEST_OUT=DIR: the unsigned packages and the probe, for the same steps on Windows (signed there by
# Windows' SignerSignEx2: Windows refuses osslsigncode's signature on these packages, see the log)
[ -n "${GUEST_OUT:-}" ] && cp "$B/v1.msix" "$B/v2.msix" "$B/v3.msix" "$B/msix2-probe.exe" "$GUEST_OUT/"

run() { (cd "$C" && timeout -s KILL 180 "$WINE" "$@" 2>>"$T/wine.log" | tr -d '\r'); }
expect() {   # expect OUTPUT KEY VALUE WHAT
    if printf '%s\n' "$1" | grep -qxF "$2=$3"; then pass "$4"
    else fail "$4: wanted '$2=$3', got: $(printf '%s' "$1" | tr '\n' ' ')"; fi
}
P=./msix2-probe.exe
PUBID=$(python3 -c "
import hashlib
h=hashlib.sha256('CN=Stained Glass Test Publisher'.encode('utf-16-le')).digest()[:8]
n=int.from_bytes(h,'big')<<1; a='0123456789abcdefghjkmnpqrstvwxyz'
print(''.join(a[(n>>(60-5*i))&31] for i in range(13)))")
V1="StainedGlass.UpdateTest_1.0.0.0_x64__$PUBID"
V2="StainedGlass.UpdateTest_2.0.0.0_x64__$PUBID"
V3="StainedGlass.UpdateTest_3.0.0.0_x64__$PUBID"
FAMILY="StainedGlass.UpdateTest_$PUBID"
LOG="$C/upd/log.txt"
mkdir -p "$C/upd"
loc() { find "$C" -type d -name "$1" 2>/dev/null | head -1; }
# start the application through its alias, as a user does, in its package's folder (as a shortcut to
# it does); it keeps running, with three helpers
start_app() {
    (cd "$(loc "$V1")" && "$WINE" cmd /c start "" sgupdtest.exe run 'C:\upd\log.txt' >/dev/null 2>>"$T/wine.log" </dev/null)
    wait_line ' helper-' "$1" 10
}
wait_line() {   # wait_line PATTERN COUNT SECONDS
    for i in $(seq $(($3 * 5))); do n=$(grep -cE "$1" "$LOG" 2>/dev/null); [ "${n:-0}" -ge "$2" ] && return 0; sleep 0.2; done
    return 1
}
has() { grep -qxE "$1" "$LOG"; }   # has LINE-PATTERN
# whether the helper that logged "PACKAGE helper-KIND pid=N" last is still running
helper_runs() {
    pid=$(grep -E "^$1 helper-$2 pid=" "$LOG" | tail -1 | sed "s/.*pid=//; s/ .*//")
    [ -n "$pid" ] && run tasklist | grep -qE "^msixupdate-helper\.exe +$pid "
}
log() { tr '\n' '|' < "$LOG"; }

out=$(run trust-probe.exe --root 'C:\ca.der')
expect "$out" root added "the test publisher's root is trusted on this machine"

out=$(run $P add 'C:\v1.msix')
expect "$out" AddStatus 1 "version 1 is installed"
start_app 5 && pass "version 1 runs and starts its helpers" || fail "version 1 did not start: $(log)"
grep -qixF "$V1 run cwd=C:\\Program Files\\WindowsApps\\$V1" "$LOG" && pass "in its package's folder" || fail "log: $(log)"
has "$V1 run restart=0" && pass "with version 1's identity, registered for restart" || fail "log: $(log)"
has "\(none\) helper-plain pid=[0-9]+ cwd=.*" && pass "a child outside the package, started without a policy, has no package identity" || fail "log: $(log)"
has "$V1 helper-tree pid=[0-9]+ cwd=.*" && pass "one started with BREAKAWAY_DISABLE_PROCESS_TREE has the parent's" || fail "log: $(log)"
has "$V1 helper-grandchild pid=[0-9]+ cwd=.*" && pass "and so does its own child" || fail "log: $(log)"
has "$V1 helper-override pid=[0-9]+ cwd=.*" && pass "one started with BREAKAWAY_OVERRIDE has the parent's" || fail "log: $(log)"
has "\(none\) helper-override-child pid=[0-9]+ cwd=.*" && pass "but not its own child" || fail "log: $(log)"

out=$(run $P stage 'C:\v2.msix')
expect "$out" StageStatus 1 "version 2 is staged while version 1 runs"
out=$(run $P family "$FAMILY")
expect "$out" Packages "$V1" "the user's package of the family is still version 1"

# without ForceTargetApplicationShutdown
out=$(run $P regfamily "$FAMILY" 0)
expect "$out" RegisterExtended 0x80073d02 "registering the family while version 1 runs: ERROR_PACKAGES_IN_USE"
out=$(run $P family "$FAMILY")
expect "$out" Packages "$V1" "version 1 stays the user's"
grep -q 'ENDSESSION' "$LOG" && fail "the application was asked to end without a forced shutdown" || pass "and the application was left alone"

# with it, fired and forgotten as an updater does (ForceTargetApplicationShutdown | ForceUpdateFromAnyVersion)
# from version 1's folder, as an updater the application started is (it inherits the directory)
out=$( (cd "$(loc "$V1")" && timeout -s KILL 180 "$WINE" 'C:\msix2-probe.exe' regfamilynowait "$FAMILY" 0x40040 2>>"$T/wine.log" | tr -d '\r') )
expect "$out" RegisterPackageByFamilyNameAndOptionalPackagesAsync 0x00000000 "the caller asks for the family with a forced shutdown and exits"
wait_line "^$V2 restarted" 1 20 && pass "the application starts again from version 2" || fail "no restart: $(log)"
has "$V1 WM_QUERYENDSESSION wparam=0 lparam=0x1" && pass "version 1's window got WM_QUERYENDSESSION with ENDSESSION_CLOSEAPP" || fail "log: $(log)"
has "$V1 WM_ENDSESSION wparam=1 lparam=0x1" && pass "and WM_ENDSESSION(TRUE, ENDSESSION_CLOSEAPP)" || fail "log: $(log)"
has "$V2 restarted restart=0" && pass "started with the command line it registered" || fail "log: $(log)"
grep -qixF "$V2 restarted cwd=C:\\windows\\system32" "$LOG" && pass "in the system directory, not the updater's" || fail "log: $(log)"
wait_line "^$V2 helper-grandchild" 1 10 && pass "its new helpers run with version 2's identity" || fail "log: $(log)"
sleep 1
out=$(run $P family "$FAMILY")
expect "$out" Packages "$V2" "the user's package of the family is version 2"
[ -z "$(loc "$V1")" ] && pass "version 1's files are gone" || fail "version 1's folder is still there"
helper_runs "$V1" tree && fail "version 1's helper with its identity still runs" || pass "version 1's helper with its identity was ended"
helper_runs "$V1" grandchild && fail "and its child still runs" || pass "and its child"
helper_runs "$V1" override && fail "version 1's helper started with BREAKAWAY_OVERRIDE still runs" || pass "and the one started with BREAKAWAY_OVERRIDE"
helper_runs '\(none\)' override-child && pass "the latter's child without an identity was left running" || fail "the override helper's child was ended"
helper_runs '\(none\)' plain && pass "the helper without an identity was left running" || fail "the helper without an identity was ended"

# a lower version is refused while version 2 is registered
out=$(run $P add 'C:\v1.msix')
expect "$out" AddExtended 0x80073d06 "adding a lower version: ERROR_INSTALL_PACKAGE_DOWNGRADE"
out=$(run $P family "$FAMILY")
expect "$out" Packages "$V2" "version 2 stays"

# ForceTargetApplicationShutdown alone, waited for
out=$(run $P stage 'C:\v3.msix')
expect "$out" StageStatus 1 "version 3 is staged"
out=$(run $P regfamily "$FAMILY" 0x40)
expect "$out" RegisterStatus 1 "registering the family with ForceTargetApplicationShutdown, waiting for it, completes"
wait_line "^$V3 restarted" 1 20 && pass "the application starts again from version 3" || fail "no restart into version 3: $(log)"
out=$(run $P family "$FAMILY")
expect "$out" Packages "$V3" "the user's package of the family is version 3"

# version 1's helpers that outlived it had its folder as their current directory: the update closed
# that handle (so the folder could be moved away), and left their handles to files open; they report
# 25 s after they started
wait_line "^\(none\) helper-(plain|override-child) later cwd-handle" 2 30
first() { grep -m1 "^(none) helper-$1 later $2" "$LOG"; }
first plain cwd-handle | grep -q '=? (6)$' && pass "the surviving helper's current-directory handle into version 1's folder was closed" || fail "log: $(log)"
first override-child cwd-handle | grep -q '=? (6)$' && pass "and the other survivor's" || fail "log: $(log)"
first plain file-handle | grep -qi 'AppxManifest.xml (0)$' && pass "its handle to a file there stays open" || fail "log: $(log)"

"$(sg_wineserver)" -k 2>/dev/null
exit $RC
