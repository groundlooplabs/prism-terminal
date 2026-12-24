#!/usr/bin/env bash
# Install the package from ./dist in a fresh container, with only its declared
# dependencies, and smoke-test it. Usage: packaging/container-test.sh <kind>
set -euo pipefail
# shellcheck source=packaging/retry.sh
source "$(dirname "${BASH_SOURCE[0]}")/retry.sh"

case "$1" in
  deb)
    export DEBIAN_FRONTEND=noninteractive
    retry apt-get update
    retry apt-get install -y --no-install-recommends ./dist/*.deb
    ;;
  rpm)
    retry dnf install -y --setopt=install_weak_deps=False ./dist/*.rpm
    ;;
  arch)
    retry pacman -Syu --noconfirm
    retry pacman -U --noconfirm dist/*.pkg.tar.zst
    ;;
esac
bash packaging/smoke-test.sh
