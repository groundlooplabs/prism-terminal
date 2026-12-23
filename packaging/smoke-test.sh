#!/usr/bin/env bash
# Check an installed Prism package: CLI, installed files, and that the UI loads.
set -euo pipefail

prism --version
prism --help >/dev/null
test -f /usr/share/applications/prism.desktop
test -f /usr/share/icons/hicolor/scalable/apps/prism.svg

work="$(mktemp -d)"
trap 'rm -rf "$work"' EXIT
mkdir -m 700 "$work/run"
rc=0
HOME="$work" XDG_RUNTIME_DIR="$work/run" LANG=C.UTF-8 SHELL=/bin/bash \
  QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software \
  timeout 8 prism >"$work/log" 2>&1 || rc=$?
cat "$work/log"
# 124: still running when the timeout stopped it.
if [ "$rc" -ne 124 ]; then
  echo "prism exited early with status $rc" >&2
  exit 1
fi
if grep -E 'is not installed|failed to load|Type .* unavailable' "$work/log"; then
  echo "QML failed to load" >&2
  exit 1
fi
