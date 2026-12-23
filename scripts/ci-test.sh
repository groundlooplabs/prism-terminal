#!/usr/bin/env bash
# Run a CTest preset on a CI machine: under a virtual X display (the UI tests
# need OpenGL), reporting failures as GitHub annotations.
# Usage: scripts/ci-test.sh <preset>
set -euo pipefail

preset="$1"
log="$(mktemp)"
trap 'rm -f "$log"' EXIT
export LIBGL_ALWAYS_SOFTWARE=1 QT_FORCE_STDERR_LOGGING=1
if ! xvfb-run -a ctest --preset "$preset" 2>&1 | tee "$log"; then
  echo "::error title=tests ($preset)::$(grep -E 'FAILED|\*\*\*|ERROR: |SUMMARY|\.cpp:[0-9]+' -A3 "$log" |
    tail -n 60 | cut -c1-300 | sed 's/%/%25/g' | awk '{printf "%s%%0A", $0}')"
  exit 1
fi
