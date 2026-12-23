#!/usr/bin/env bash
# Build a distribution package from a checkout into ./dist.
# Usage: packaging/build-package.sh <deb|rpm|arch> <label>
set -euo pipefail

kind="$1"
label="$2"
root="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
version="$(sed -n 's/^project(Prism VERSION \([0-9.]*\).*/\1/p' "$root/CMakeLists.txt")"
dist="$root/dist"
mkdir -p "$dist"

if [ "$kind" = arch ]; then
  work="$(mktemp -d)"
  trap 'rm -rf "$work"' EXIT
  tar -C "$root" --exclude=./.git --exclude=./build --exclude=./dist \
    --transform "s,^\\.,prism-$version," -czf "$work/prism-$version.tar.gz" .
  cp "$root/packaging/PKGBUILD" "$work/"
  (cd "$work" && PKGDEST="$work" makepkg --nocheck)
  cp "$work/prism-$version-1-$(uname -m).pkg.tar.zst" "$dist/"
  exit 0
fi

build="$root/build/package-$label"
cmake -S "$root" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_INSTALL_PREFIX=/usr -DPRISM_BUILD_TESTS=OFF -DPRISM_BUILD_TOOLS=OFF
cmake --build "$build"

args=(--config "$build/CPackConfig.cmake" -B "$dist"
      -D "CPACK_PACKAGE_FILE_NAME=prism-$version-$label-$(uname -m)")
# QML modules and the Wayland plugin are loaded at run time, so dependency
# scanners cannot find them.
case "$kind" in
  deb)
    args+=(-G DEB -D "CPACK_DEBIAN_PACKAGE_DEPENDS=qml6-module-qtquick, qml6-module-qtquick-controls, qml6-module-qtquick-layouts, qml6-module-qtquick-templates, qml6-module-qtquick-window, qml6-module-qtqml-workerscript, qt6-wayland")
    ;;
  rpm)
    case "$label" in
      opensuse*) requires="qt6-declarative-imports, qt6-wayland" ;;
      *) requires="qt6-qtdeclarative, qt6-qtwayland" ;;
    esac
    args+=(-G RPM -D "CPACK_RPM_PACKAGE_REQUIRES=$requires")
    ;;
  *) echo "unknown package kind: $kind" >&2; exit 2 ;;
esac
cpack "${args[@]}"
rm -rf "$dist/_CPack_Packages"
