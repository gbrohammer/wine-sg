#!/usr/bin/env bash
# Build a wine-sg release for the distribution this runs on (Ubuntu or Fedora): this
# repository's Wine, DXVK and the Microsoft sign-in helper from the forks named in
# packaging/sources, Wine's Gecko and Mono add-ons, and the wine-sg and wine-sg-install
# commands, all under /opt/wine-sg. Writes to $OUT (default build-release/out):
#
#   wine-sg_VERSION-1_amd64.deb             Ubuntu (apt install ./...)
#   wine-sg-VERSION-1.DISTRO.x86_64.rpm     Fedora (dnf install ./...)
#
# Usage: VERSION=10.0.1 packaging/build.sh   (after packaging/build-deps.sh, as root)
# Nothing goes to /usr but three links in /usr/bin and the package's own files; the prefix
# is ~/.local/share/wine-sg/prefix, so a distribution's Wine and ~/.wine are untouched.
set -euo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
REPO=$(dirname "$HERE")
. "$HERE/sources"
# only these two: os-release also sets VERSION, which would replace ours
ID=$(. /etc/os-release && echo "$ID")
VERSION_ID=$(. /etc/os-release && echo "${VERSION_ID:-}")

VERSION=${VERSION:-$(git -C "$REPO" describe --tags --always 2>/dev/null | sed 's/^v//')}
VERSION=${VERSION#v}
[[ $VERSION =~ ^[0-9][A-Za-z0-9.+~]*$ ]] || { echo "VERSION must start with a digit: $VERSION" >&2; exit 1; }
DISTRO=$ID${VERSION_ID:-}
WORK=${WORK:-$REPO/build-release}
OUT=${OUT:-$WORK/out}
JOBS=${JOBS:-$(nproc)}
P=/opt/wine-sg
STAGE=$WORK/stage
R=$STAGE$P
log() { echo "[release] $*"; }
# no debug information: it is stripped anyway, and it would double the build tree
export CFLAGS=${CFLAGS:--O2} CROSSCFLAGS=${CROSSCFLAGS:--O2}

rm -rf "$STAGE"
mkdir -p "$WORK" "$OUT" "$R"

# --- Wine ---------------------------------------------------------------------------
log "Wine"
PREFIX=$P DESTDIR=$STAGE DO_INSTALL=1 BUILD_DIR=$WORK/wine JOBS=$JOBS "$REPO/build.sh"
# wine-sg-redirect belongs to Stained Glass OS's package (a system wineserver); not here
rm -rf "$R/lib/wine-sg"

# Each Unix module must use what the tested runner's does: a missing -dev package makes
# configure quietly leave the support out (no sound, no camera...).
libs() { strings "$1" | grep -oE '^lib[A-Za-z0-9_+-]+\.so' | sort -u; }
bad=0
while IFS=: read -r mod want; do
    [[ -z $mod || $mod == \#* ]] && continue
    f=$R/lib/wine/x86_64-unix/$mod
    [[ -f $f ]] || { echo "module missing: $mod" >&2; bad=1; continue; }
    # the C library's parts are named or not depending on the toolchain: not a missing feature
    missing=$(comm -23 <(tr ' ' '\n' <<< "$want" | grep . | grep -vxE 'lib(c|m|dl|rt|pthread|resolv)\.so' | sort -u) \
        <(libs "$f") | tr '\n' ' ')
    [[ -z $missing ]] || { echo "$mod lacks: $missing" >&2; bad=1; }
done < "$HERE/expected-libs"
(( bad == 0 )) || { echo "install the missing -dev packages (packaging/build-deps.sh)" >&2; exit 1; }

# --- DXVK ---------------------------------------------------------------------------
log "DXVK $DXVK_COMMIT"
D=$WORK/dxvk
if [[ ! -d $D/.git ]]; then git clone -q "$DXVK_REPO" "$D"; fi
git -C "$D" fetch -q origin "$DXVK_COMMIT"
git -C "$D" checkout -q --force "$DXVK_COMMIT"
git -C "$D" submodule update -q --init --recursive
for a in 64:x64 32:x32; do
    bits=${a%%:*} dir=${a#*:}
    rm -rf "$D/build.$bits"
    meson setup "$D/build.$bits" "$D" --cross-file "$D/build-win$bits.txt" --buildtype release \
        --prefix "$R/lib/dxvk/$dir" --bindir "" --libdir "" -Dbuild_id=false >/dev/null
    ninja -C "$D/build.$bits" -j"$JOBS" install >/dev/null
done
for d in d3d9 d3d10core d3d11 dxgi; do
    [[ -f $R/lib/dxvk/x64/$d.dll && -f $R/lib/dxvk/x32/$d.dll ]] || { echo "DXVK: $d.dll not built" >&2; exit 1; }
done
rm -f "$R"/lib/dxvk/*/*.a
x86_64-w64-mingw32-strip "$R"/lib/dxvk/x64/*.dll
i686-w64-mingw32-strip "$R"/lib/dxvk/x32/*.dll

# --- the sign-in helper ---------------------------------------------------------------
log "sg-wam-msal $SESSION_COMMIT"
S=$WORK/sg-session
if [[ ! -d $S/.git ]]; then git clone -q --filter=blob:none --no-checkout "$SESSION_REPO" "$S"; fi
git -C "$S" fetch -q origin "$SESSION_COMMIT"
H=$R/lib/wam-helper
mkdir -p "$H/bin" "$H/lib/sg-wam-msal/python"
for f in sg-wam-msal sg-wam-redirect; do
    git -C "$S" show "$SESSION_COMMIT:bin/$f" > "$H/bin/$f"
    chmod 755 "$H/bin/$f"
done
# pure-Python wheels only, for python3 >= 3.10 on any machine
rm -rf "$WORK/venv"
python3 -m venv "$WORK/venv"
"$WORK/venv/bin/pip" install -q --no-deps --only-binary :all: --implementation py --python-version 3.10 \
    --platform any --target "$H/lib/sg-wam-msal/python" $HELPER_PACKAGES
find "$H" -name __pycache__ -prune -exec rm -rf {} +
if find "$H" -name '*.so' | grep -q .; then echo "the helper bundle must be pure Python" >&2; exit 1; fi
echo '{"mode":"accounts","authority":"https://login.microsoftonline.com/consumers","client_id":"8ec6bc83-69c8-4392-8f08-b3c986009232","scopes":[]}' |
    env -i HOME="$WORK/helper-home" PATH=/usr/bin:/bin "$H/bin/sg-wam-msal" | grep -q '^SGWAM-RESULT:{"ok": true' ||
    { echo "the sign-in helper does not run" >&2; exit 1; }
rm -rf "$WORK/helper-home"

# --- Wine's add-ons, unpacked where Wine looks first ------------------------------------
log "Gecko $GECKO_VERSION, Mono $MONO_VERSION"
fetch() { # URL SHA256 -> path in $WORK/downloads
    local f=$WORK/downloads/${1##*/}
    mkdir -p "$WORK/downloads"
    if [[ ! -f $f ]]; then
        curl -fsSL --retry 5 --retry-delay 10 -o "$f.tmp" "$1"
        mv "$f.tmp" "$f"
    fi
    echo "$2  $f" | sha256sum -c - >/dev/null || { echo "checksum mismatch: $f" >&2; rm -f "$f"; exit 1; }
    echo "$f"
}
mkdir -p "$R/share/wine/gecko" "$R/share/wine/mono"
tar -C "$R/share/wine/gecko" -xJf "$(fetch "https://dl.winehq.org/wine/wine-gecko/$GECKO_VERSION/wine-gecko-$GECKO_VERSION-x86_64.tar.xz" "$GECKO_X86_64_SHA256")"
tar -C "$R/share/wine/gecko" -xJf "$(fetch "https://dl.winehq.org/wine/wine-gecko/$GECKO_VERSION/wine-gecko-$GECKO_VERSION-x86.tar.xz" "$GECKO_X86_SHA256")"
tar -C "$R/share/wine/mono" -xJf "$(fetch "https://dl.winehq.org/wine/wine-mono/$MONO_VERSION/wine-mono-$MONO_VERSION-x86.tar.xz" "$MONO_SHA256")"

# --- the commands ---------------------------------------------------------------------
log "commands"
mkdir -p "$R/lib/wine-sg" "$R/share/wine-sg" "$STAGE/usr/bin"
# PackageManager's AddPackageAsync, as Windows' Add-AppxPackage calls it
x86_64-w64-mingw32-gcc -O2 -o "$R/lib/wine-sg/msix-install.exe" "$REPO/test/msix-probe.c" -lruntimeobject -lshlwapi
x86_64-w64-mingw32-strip "$R/lib/wine-sg/msix-install.exe"
install -m 644 "$HERE/bin/prefix-setup.sh" "$R/lib/wine-sg/"
install -m 755 "$HERE/bin/store-download.py" "$R/lib/wine-sg/"
install -m 644 "$HERE/certs/MicRooCerAut2011.pem" "$R/share/wine-sg/"
install -m 755 "$HERE/bin/wine-sg" "$HERE/bin/wine-sg-install" "$HERE/bin/wine-sg-update" "$R/bin/"
ln -sf "$P/bin/wine-sg" "$STAGE/usr/bin/wine-sg"
ln -sf "$P/bin/wine-sg-install" "$STAGE/usr/bin/wine-sg-install"
ln -sf "$P/bin/wine-sg-update" "$STAGE/usr/bin/wine-sg-update"
# what this release is made of; a prefix set up by another release is set up again
{
    echo "wine-sg $VERSION"
    echo "wine-sg $(git -C "$REPO" rev-parse HEAD)"
    echo "dxvk $DXVK_COMMIT"
    echo "sg-session $SESSION_COMMIT"
} > "$R/share/wine-sg/release"
install -m 644 "$REPO/LICENSE" "$R/share/wine-sg/LICENSE.wine"
install -m 644 "$D/LICENSE" "$R/share/wine-sg/LICENSE.dxvk"
git -C "$S" show "$SESSION_COMMIT:LICENSE" > "$R/share/wine-sg/LICENSE.sg-wam-msal"

# --- packages -------------------------------------------------------------------------
# Libraries Wine loads at run time (not linked, so no tool finds them): the sonames its
# modules name. Those configure found (config.h's SONAME_*) are required; the rest
# (speech, spelling, HEIF, keyring...) are recommended.
CONFIG_H=$WORK/wine/obj/include/config.h
required=$(sed -n 's/^#define SONAME_[A-Z0-9_]* "\(.*\)"$/\1/p' "$CONFIG_H" | sort -u)
recommended=$(for f in "$R"/lib/wine/x86_64-unix/*.so; do strings "$f"; done |
    grep -oE '^lib[A-Za-z0-9_+-]+\.so\.[0-9]+(\.[0-9]+)*$' | sort -u | comm -23 - <(echo "$required"))

case $ID in
ubuntu|debian)
    log "deb"
    so_pkgs() { # sonames -> the packages that ship them here (unknown ones skipped)
        local so path
        for so in "$@"; do
            path=$(ldconfig -p | awk -v s="$so" '$1 == s && /x86-64/ { print $NF; exit }')
            [[ -n $path ]] && dpkg -S "$(readlink -f "$path")" 2>/dev/null | head -1 | cut -d: -f1
        done | sort -u | paste -sd, | sed 's/,/, /g'
    }
    DEB=$WORK/deb
    rm -rf "$DEB"
    mkdir -p "$DEB/DEBIAN"
    cp -a "$STAGE/opt" "$STAGE/usr" "$DEB/"
    # linked libraries, from dpkg-shlibdeps (Unix modules and programs only, not PE files)
    mkdir -p "$WORK/debian-shlibs/debian" && : > "$WORK/debian-shlibs/debian/control"
    elfs=$(find "$DEB/opt/wine-sg/bin" "$DEB/opt/wine-sg/lib/wine/x86_64-unix" -type f -exec sh -c 'head -c4 "$1" | grep -q ELF && echo "$1"' _ {} \;)
    linked=$(cd "$WORK/debian-shlibs" && dpkg-shlibdeps -O --ignore-missing-info $elfs 2>/dev/null | sed -n 's/^shlibs:Depends=//p')
    loaded=$(so_pkgs $required)
    recs=$(so_pkgs $recommended)
    size=$(du -sk "$DEB" | cut -f1)
    cat > "$DEB/DEBIAN/control" <<CONTROL
Package: wine-sg
Version: $VERSION-1
Architecture: amd64
Maintainer: wine-sg builds <noreply@github.com>
Installed-Size: $size
Depends: $linked${loaded:+, $loaded}, python3 (>= 3.10), curl
Recommends: ${recs:+$recs, }gstreamer1.0-plugins-base, gstreamer1.0-plugins-good, mesa-vulkan-drivers, libnotify-bin, libglib2.0-bin
Section: otherosfs
Priority: optional
Homepage: https://github.com/gbrohammer/wine-sg
Description: Wine with fixes for Microsoft Teams and other modern Windows apps
 wine-sg (Wine 10 with the Stained Glass OS series and further fixes), DXVK and
 a Microsoft account sign-in helper, installed under /opt/wine-sg. It uses its
 own prefix (~/.local/share/wine-sg/prefix) and never touches another Wine.
 .
 wine-sg runs a Windows program; wine-sg-install teams installs Microsoft Teams.
CONTROL
    dpkg-deb --root-owner-group -Zzstd -b "$DEB" "$OUT/wine-sg_${VERSION}-1_amd64.deb" >/dev/null
    ;;
fedora)
    log "rpm"
    RPMTOP=$WORK/rpm
    rm -rf "$RPMTOP"
    mkdir -p "$RPMTOP"/{SPECS,BUILD,RPMS,BUILDROOT}
    rpmver=${VERSION//-/.}
    {
        cat <<SPEC
Name:           wine-sg
Version:        $rpmver
Release:        1.$DISTRO
Summary:        Wine with fixes for Microsoft Teams and other modern Windows apps
License:        LGPL-2.1-or-later AND Zlib AND AGPL-3.0-or-later AND MPL-2.0
URL:            https://github.com/gbrohammer/wine-sg
ExclusiveArch:  x86_64
Requires:       python3 >= 3.10
Requires:       curl
Recommends:     gstreamer1-plugins-base
Recommends:     gstreamer1-plugins-good
Recommends:     mesa-vulkan-drivers
Recommends:     libnotify
Recommends:     glib2
SPEC
        for so in $required; do echo "Requires:       $so()(64bit)"; done
        for so in $recommended; do echo "Recommends:     $so()(64bit)"; done
        cat <<'SPEC'
# PE files are Windows binaries: no stripping, debuginfo or build-id links
%global debug_package %{nil}
%global __os_install_post %{nil}
%global _build_id_links none
# the PE DLLs are not ELF, and the bundled Python is the helper's own
%global __requires_exclude_from ^/opt/wine-sg/lib/(wine/.*-windows|wam-helper)/.*$
%global __provides_exclude_from ^/opt/wine-sg/.*$

%description
wine-sg (Wine 10 with the Stained Glass OS series and further fixes), DXVK and
a Microsoft account sign-in helper, installed under /opt/wine-sg. It uses its
own prefix (~/.local/share/wine-sg/prefix) and never touches another Wine.

wine-sg runs a Windows program; wine-sg-install teams installs Microsoft Teams.

%install
cp -a %{stage}/. %{buildroot}/

%files
/opt/wine-sg
/usr/bin/wine-sg
/usr/bin/wine-sg-install
/usr/bin/wine-sg-update
SPEC
    } > "$RPMTOP/SPECS/wine-sg.spec"
    rpmbuild -bb --quiet --define "_topdir $RPMTOP" --define "stage $STAGE" \
        --define "_binary_payload w19T0.zstdio" "$RPMTOP/SPECS/wine-sg.spec"
    cp "$RPMTOP"/RPMS/x86_64/*.rpm "$OUT/"
    ;;
esac
log "done:"
ls -l "$OUT"
