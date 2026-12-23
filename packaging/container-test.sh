#!/usr/bin/env bash
# Install the package from ./dist in a fresh container, with only its declared
# dependencies, and smoke-test it. Usage: packaging/container-test.sh <kind>
set -euo pipefail

case "$1" in
  deb)
    export DEBIAN_FRONTEND=noninteractive
    apt-get update
    apt-get install -y --no-install-recommends ./dist/*.deb
    ;;
  rpm)
    if command -v zypper >/dev/null; then
      zypper --non-interactive refresh
      zypper --non-interactive install --no-recommends --allow-unsigned-rpm ./dist/*.rpm
    else
      dnf install -y --setopt=install_weak_deps=False ./dist/*.rpm
    fi
    ;;
  arch)
    pacman -Syu --noconfirm
    pacman -U --noconfirm dist/*.pkg.tar.zst
    ;;
esac
bash packaging/smoke-test.sh
