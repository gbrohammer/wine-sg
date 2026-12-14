# Sourced by wine-sg and wine-sg-install: the prefix and its one-time setup.
#
# ROOT is the installation (/opt/wine-sg, or wherever a tarball was unpacked). The prefix is
# $WINEPREFIX, by default ~/.local/share/wine-sg/prefix: never ~/.wine, so a distribution's
# Wine and its prefix are left alone. Once per release the prefix gets DXVK (Direct3D 9-11
# through Vulkan) and the Microsoft sign-in helper's path; Wine itself upgrades the rest.

export WINEPREFIX="${WINEPREFIX:-${XDG_DATA_HOME:-$HOME/.local/share}/wine-sg/prefix}"
WINE="$ROOT/bin/wine"

# Is a program running in this prefix? Replacing a DLL it has mapped would crash it.
prefix_in_use() {
    want=$(readlink -f "$WINEPREFIX" 2>/dev/null || echo "$WINEPREFIX")
    for pid in $(pgrep -u "$(id -u)" -x wineserver 2>/dev/null); do
        p=$(tr '\0' '\n' < "/proc/$pid/environ" 2>/dev/null | sed -n 's/^WINEPREFIX=//p')
        [ -n "$p" ] && [ "$(readlink -f "$p" 2>/dev/null || echo "$p")" = "$want" ] && return 0
    done
    return 1
}

# app_pids EXE: this prefix's processes running EXE (by its file name, any case)
app_pids() {
    want=$(readlink -f "$WINEPREFIX" 2>/dev/null || echo "$WINEPREFIX")
    exe=$(printf '%s' "$1" | tr '[:upper:]' '[:lower:]')
    for pid in $(pgrep -u "$(id -u)" -i -f "$1" 2>/dev/null); do
        a0=$(tr '\0' '\n' 2>/dev/null < "/proc/$pid/cmdline" | head -n 1)
        a0=$(printf '%s' "${a0##*[\\/]}" | tr '[:upper:]' '[:lower:]')
        [ "$a0" = "$exe" ] || continue
        p=$(tr '\0' '\n' 2>/dev/null < "/proc/$pid/environ" | sed -n 's/^WINEPREFIX=//p')
        [ -n "$p" ] && [ "$(readlink -f "$p" 2>/dev/null || echo "$p")" = "$want" ] && echo "$pid"
    done
    return 0
}

# close_app EXE: close this prefix's EXE as its window's close button would, then end it
# if it is still there after 10 seconds
close_app() {
    [ -n "$(app_pids "$1")" ] || return 0
    WINEDEBUG=-all "$WINE" taskkill /im "$1" >/dev/null 2>&1 || true
    i=0
    while [ -n "$(app_pids "$1")" ] && [ $i -lt 10 ]; do sleep 1; i=$((i + 1)); done
    [ -z "$(app_pids "$1")" ] || WINEDEBUG=-all "$WINE" taskkill /f /im "$1" >/dev/null 2>&1 || true
    i=0
    while [ -n "$(app_pids "$1")" ] && [ $i -lt 10 ]; do sleep 1; i=$((i + 1)); done
    return 0
}

ensure_prefix() {
    release=$(cat "$ROOT/share/wine-sg/release")
    stamp="$WINEPREFIX/.wine-sg-release"
    [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$release" ] && return 0
    if [ -f "$WINEPREFIX/system.reg" ]; then
        # a newer release: wait until nothing runs in the prefix
        prefix_in_use && return 0
        echo "wine-sg: updating $WINEPREFIX" >&2
        # without starting its startup programs: the server must end below
        SG_SIGN_IN_SCREEN=1 WINEDEBUG=-all "$WINE" wineboot -u
    else
        echo "wine-sg: creating $WINEPREFIX" >&2
        mkdir -p "$WINEPREFIX"
        WINEDEBUG=-all "$WINE" wineboot -i
    fi
    sys="$WINEPREFIX/drive_c/windows"
    for d in d3d9 d3d10core d3d11 dxgi; do
        cp -f "$ROOT/lib/dxvk/x64/$d.dll" "$sys/system32/$d.dll"
        cp -f "$ROOT/lib/dxvk/x32/$d.dll" "$sys/syswow64/$d.dll"
    done
    reg="$WINEPREFIX/drive_c/windows/temp/wine-sg-setup.reg"
    helper=$(printf '%s' "$ROOT/lib/wam-helper/bin/sg-wam-msal" | sed 's/\\/\\\\/g')
    cat > "$reg" <<REG
Windows Registry Editor Version 5.00

[HKEY_CURRENT_USER\\Software\\Wine\\DllOverrides]
"d3d9"="native"
"d3d10core"="native"
"d3d11"="native"
"dxgi"="native"

[HKEY_CURRENT_USER\\Software\\Wine\\WebAuth]
"Helper"="$helper"

[HKEY_CURRENT_USER\\Software\\Wine\\MenuBuilder]
"SystemPrograms"="N"
REG
    WINEDEBUG=-all "$WINE" reg import 'C:\windows\temp\wine-sg-setup.reg' >/dev/null 2>&1
    rm -f "$reg"
    # Wine's own tools in the all-users Start menu (regedit, the administrative tools) are
    # not applications on this desktop: take back the menu entries wineboot made for them
    find "$WINEPREFIX/drive_c/ProgramData/Microsoft/Windows/Start Menu/Programs" -name '*.lnk' 2>/dev/null |
    while IFS= read -r lnk; do
        WINEDEBUG=-all "$WINE" winemenubuilder -w "$(WINEDEBUG=-all "$WINE" winepath -w "$lnk")" >/dev/null 2>&1 || true
    done
    # the registry reaches the disk when the server ends
    # the update can leave a program running that never ends on its own (an idle updater): wait
    # a while for the prefix to go, then end what is left
    timeout 20 "$ROOT/bin/wineserver" -w 2>/dev/null || "$ROOT/bin/wineserver" -k 2>/dev/null || true
    echo "$release" > "$stamp"
}
