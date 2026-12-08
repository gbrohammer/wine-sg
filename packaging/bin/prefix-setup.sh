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

ensure_prefix() {
    release=$(cat "$ROOT/share/wine-sg/release")
    stamp="$WINEPREFIX/.wine-sg-release"
    [ -f "$stamp" ] && [ "$(cat "$stamp")" = "$release" ] && return 0
    if [ -f "$WINEPREFIX/system.reg" ]; then
        # a newer release: wait until nothing runs in the prefix
        prefix_in_use && return 0
        echo "wine-sg: updating $WINEPREFIX" >&2
        WINEDEBUG=-all "$WINE" wineboot -u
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
REG
    WINEDEBUG=-all "$WINE" reg import 'C:\windows\temp\wine-sg-setup.reg' >/dev/null 2>&1
    rm -f "$reg"
    # the registry reaches the disk when the server ends
    WINEDEBUG=-all "$ROOT/bin/wineserver" -w
    echo "$release" > "$stamp"
}
