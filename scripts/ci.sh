#!/usr/bin/env bash
# Local CI entry point ("just ci" equivalent): configure, build, and test.
# Usage: scripts/ci.sh [debug|release|asan|tsan|all]
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"

PRESETS=("$@")
if [ "${#PRESETS[@]}" -eq 0 ]; then PRESETS=(debug asan); fi
if [ "${PRESETS[0]}" = "all" ]; then PRESETS=(debug release asan tsan); fi

QML_BIN=""
for candidate in qmllint /usr/lib/qt6/bin/qmllint; do
  if command -v "$candidate" >/dev/null 2>&1; then QML_BIN="$(command -v "$candidate")"; break; fi
done

for preset in "${PRESETS[@]}"; do
  echo "=== Prism CI: $preset ==="
  cmake --preset "$preset"
  cmake --build "build/$preset" -j"$(nproc)"
  ctest --preset "$preset"
  if [ "$preset" = "debug" ]; then
    cmake --build build/debug --target check_no_qt
    if [ -n "$QML_BIN" ]; then
      while IFS= read -r -d '' f; do
        "$QML_BIN" -I /usr/lib/qt6/qml "$f"
      done < <(find qml -name '*.qml' -print0)
    fi
  fi
done
