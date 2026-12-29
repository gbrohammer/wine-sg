#!/usr/bin/env bash
# Install what packaging/build.sh needs, as root, in a fresh Ubuntu or Fedora container.
# The -dev packages decide which Wine modules get their library support: a missing one
# is caught by build.sh's check against expected-libs. The runtime libraries Wine only
# loads when needed (speech, spelling, HEIF, the keyring) are installed too, so build.sh
# can name the packages that provide them.
set -euo pipefail
. /etc/os-release

case $ID in
ubuntu|debian)
    export DEBIAN_FRONTEND=noninteractive
    apt-get update
    apt-get install -y --no-install-recommends \
        build-essential git curl ca-certificates xz-utils zstd patch file procps make perl autoconf \
        python3 python3-venv flex bison gettext \
        gcc-mingw-w64-i686 gcc-mingw-w64-x86-64 g++-mingw-w64-i686 g++-mingw-w64-x86-64 mingw-w64-tools \
        meson ninja-build glslang-tools \
        librsvg2-bin icoutils imagemagick fontforge libxml-libxml-perl \
        libasound2-dev libpulse-dev libpipewire-0.3-dev libdbus-1-dev libudev-dev libusb-1.0-0-dev \
        libfreetype-dev libfontconfig-dev libgnutls28-dev libgmp-dev libkrb5-dev libcups2-dev \
        libsane-dev libpcsclite-dev libgphoto2-dev libv4l-dev libpcap-dev libunwind-dev \
        libavahi-client-dev libicu-dev ocl-icd-opencl-dev unixodbc-dev libldap-dev libssl-dev \
        libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxcomposite-dev \
        libxinerama-dev libxrender-dev libxfixes-dev libxxf86vm-dev libxkbcommon-dev libxkbregistry-dev \
        libwayland-dev wayland-protocols libegl-dev libgl-dev libosmesa6-dev libvulkan-dev libsdl2-dev \
        libgstreamer1.0-dev libgstreamer-plugins-base1.0-dev \
        libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libavfilter-dev libxcb1-dev libxcb-present-dev libva-dev \
        libsecret-1-0 libespeak-ng1 libheif1 libhunspell-1.7-0 \
        dpkg-dev fakeroot
    ;;
fedora)
    # an image older than its updates repository mixes versions (zstd 1.5.7 on libzstd 1.6.0)
    dnf upgrade -y --refresh
    dnf install -y --setopt=install_weak_deps=False \
        gcc gcc-c++ glibc-static git curl ca-certificates xz zstd patch file procps-ng make perl autoconf \
        python3 flex bison gettext-devel \
        mingw32-gcc mingw64-gcc mingw32-gcc-c++ mingw64-gcc-c++ mingw32-winpthreads-static mingw64-winpthreads-static \
        meson ninja-build glslang \
        librsvg2-tools icoutils ImageMagick fontforge perl-XML-LibXML \
        alsa-lib-devel pulseaudio-libs-devel pipewire-devel dbus-devel systemd-devel libusb1-devel \
        freetype-devel fontconfig-devel gnutls-devel gmp-devel krb5-devel cups-devel \
        sane-backends-devel pcsc-lite-devel libgphoto2-devel libv4l-devel libpcap-devel libunwind-devel \
        avahi-devel libicu-devel OpenCL-ICD-Loader-devel unixODBC-devel openldap-devel openssl-devel \
        libX11-devel libXext-devel libXrandr-devel libXcursor-devel libXi-devel libXcomposite-devel \
        libXinerama-devel libXrender-devel libXfixes-devel libXxf86vm-devel libxkbcommon-devel \
        wayland-devel wayland-protocols-devel mesa-libEGL-devel mesa-libGL-devel mesa-compat-libOSMesa-devel \
        vulkan-loader-devel sdl2-compat-devel \
        gstreamer1-devel gstreamer1-plugins-base-devel \
        ffmpeg-free-devel libxcb-devel \
        libsecret espeak-ng libheif hunspell libva-devel \
        rpm-build
    ;;
*)
    echo "unsupported distribution: $ID" >&2
    exit 1
    ;;
esac
