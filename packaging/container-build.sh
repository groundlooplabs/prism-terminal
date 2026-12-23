#!/usr/bin/env bash
# Install build dependencies in a fresh distribution container and build the
# package. Usage: packaging/container-build.sh <deb|rpm|arch> <label>
set -euo pipefail
# shellcheck source=packaging/retry.sh
source "$(dirname "${BASH_SOURCE[0]}")/retry.sh"

kind="$1"
label="$2"
case "$kind" in
  deb)
    export DEBIAN_FRONTEND=noninteractive
    retry apt-get update
    retry apt-get install -y --no-install-recommends \
      cmake ninja-build g++ pkg-config file dpkg-dev \
      qt6-base-dev qt6-declarative-dev libfreetype-dev libfontconfig-dev \
      libharfbuzz-dev libtomlplusplus-dev libxcb1-dev
    ;;
  rpm)
    if command -v zypper >/dev/null; then
      retry zypper --non-interactive refresh
      retry zypper --non-interactive install --no-recommends \
        cmake ninja gcc-c++ pkgconf-pkg-config rpm-build file tar gzip \
        qt6-base-devel qt6-declarative-devel 'pkgconfig(freetype2)' \
        'pkgconfig(fontconfig)' 'pkgconfig(harfbuzz)' \
        'pkgconfig(tomlplusplus)' 'pkgconfig(xcb)'
    else
      retry dnf install -y --setopt=install_weak_deps=False \
        cmake ninja-build gcc-c++ pkgconf-pkg-config rpm-build file \
        qt6-qtbase-devel qt6-qtdeclarative-devel freetype-devel \
        fontconfig-devel harfbuzz-devel tomlplusplus-devel libxcb-devel
    fi
    ;;
  arch)
    retry pacman -Syu --noconfirm --needed base-devel cmake ninja pkgconf \
      qt6-base qt6-declarative qt6-wayland freetype2 fontconfig harfbuzz tomlplusplus
    # makepkg refuses to run as root.
    useradd -m builder
    install -d -o builder dist
    runuser -u builder -- bash packaging/build-package.sh arch "$label"
    exit 0
    ;;
esac
bash packaging/build-package.sh "$kind" "$label"
