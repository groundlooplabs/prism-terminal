#!/usr/bin/env bash
# Clean Arch container install test (T7.2): build prism-0.8.0.tar.gz from the
# mounted repository, build/install with makepkg, verify files and CLI.
set -euo pipefail
repo="${1:-/workspace}"
ver="0.8.0"
work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
cd "$work"
tar -C "$repo" --exclude=.git --exclude=build --exclude='build-*' \
    --transform "s,^,prism-${ver}/," -czf "prism-${ver}.tar.gz" .
cp "$repo/packaging/PKGBUILD" .
makepkg --noconfirm --cleanbuild --nocheck
# The stock archlinux image sets pacman NoExtract for usr/share/man/*; the man
# page is verified in the package database below instead of on disk.
sudo pacman -U --noconfirm "prism-${ver}-1-$(uname -m).pkg.tar.zst"
test -x /usr/bin/prism
test -f /usr/share/applications/prism.desktop
test -f /usr/share/icons/hicolor/scalable/apps/prism.svg
pacman -Ql prism | grep -q '^prism /usr/share/man/man1/prism\.1'
test -f /usr/share/licenses/prism/LICENSE
desktop-file-validate /usr/share/applications/prism.desktop
prism --version | grep -q "0\\.8\\.0"
prism --help | grep -q "prism msg <command>"
if prism --no-such-option >/dev/null 2>&1; then
  echo "invalid option unexpectedly succeeded" >&2
  exit 1
fi
set +e
prism --no-such-option >/dev/null 2>&1
rc=$?
set -e
test "$rc" -eq 2
# Offscreen GUI smoke (timeout 124 == stayed alive).
mkdir -p "$work/run"
chmod 700 "$work/run"
set +e
LIBGL_ALWAYS_SOFTWARE=1 xvfb-run -a env \
  XDG_CONFIG_HOME="$work/cfg" XDG_STATE_HOME="$work/state" XDG_RUNTIME_DIR="$work/run" \
  QT_QPA_PLATFORM=offscreen QSG_RENDER_LOOP=basic QT_QUICK_BACKEND=opengl \
  QSG_RHI_BACKEND=opengl timeout 2 prism >"$work/smoke.log" 2>&1
smoke_rc=$?
set -e
if [ "$smoke_rc" -ne 124 ]; then
  echo "offscreen GUI smoke failed with rc=$smoke_rc" >&2
  cat "$work/smoke.log" >&2
  exit 1
fi
echo "Arch install test passed"
